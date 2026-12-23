"""Opt-in Windows process check. Runs an isolated Play project using a Release Engine."""
import argparse
import ctypes
import ctypes.wintypes as Win
import json
import os
import secrets
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

Source = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(Source / "samples" / "TerrainQuarry"))
from BuildProject import EditorHost

Times = ctypes.WinDLL("kernel32", use_last_error=True).GetProcessTimes
Times.argtypes = [Win.HANDLE] + [ctypes.POINTER(Win.FILETIME)] * 4
Times.restype = Win.BOOL


def Cpu(Process):
    Values = [Win.FILETIME() for _ in range(4)]
    if not Times(int(Process._handle), *[ctypes.byref(V) for V in Values]):
        raise ctypes.WinError(ctypes.get_last_error())
    return sum((V.dwHighDateTime << 32) + V.dwLowDateTime for V in Values[2:]) / 1e4


def Measure(Host):
    Started, Before = time.perf_counter(), Cpu(Host.Process)
    time.sleep(.75)
    After, Ended = Cpu(Host.Process), time.perf_counter()
    return {"ProcessCpuMs": After - Before, "WallMs": 1000 * (Ended - Started)}


def Make(Engine, Project):
    with EditorHost(Engine) as Host:
        Host.Call("CreateProject", Destination=Project.as_posix(), Name="Quit check")
        Objects = Host.Call("GetSnapshot")["Snapshot"]["Objects"]
        Root = next(Row["Id"] for Row in Objects if Row["ClassName"] == "DataModel")
        Schema = {Row["Name"]: Row for Row in Host.Call("GetSchema")["Definitions"]
                  if Row["Kind"] == "Class" and Row["Namespace"] == "Engine"}
        Folder, Script, Model = (Schema[Name] for Name in ("Folder", "Script", "DataModel"))
        App = Host.Call("CreateInstance", ClassSchemaId=Folder["SchemaId"], DefinitionVersion=Folder["DefinitionVersion"],
                        Parent=Root, Name="Application")["Object"]
        Host.Call("CreateInstance", ClassSchemaId=Script["SchemaId"], DefinitionVersion=Script["DefinitionVersion"],
                  Parent=App, Name="Entry", InitialSource=(
                      'local Menu = Instance.new("ScreenGui")\n'
                      'Menu.Parent = script.Parent\n'
                      'assert(game:SetMainMenu(Menu).Ok)\n'
                      'assert(game:GetService("ApplicationService"):Quit().Ok)'
                  ),
                  InitialProperties=[dict(DeclaringClassSchemaId=Script["SchemaId"],
                                          DeclaringDefinitionVersion=Script["DefinitionVersion"], Property="RunContext",
                                          Value=dict(Type="EnumItem", Enum="RunContext", Value="Client"))])
        Host.Call("SaveProject")
        Scene = json.loads((Project / ".gargantuan" / "project.instance.json").read_bytes())
        Entry = next(Item for Item in Scene["Children"] if Item["Name"] == "Application")["Children"][0]
        Host.Call("SetProperty", Object=Root, Property="ApplicationEntry",
                  Value=dict(Type="String", Value=Entry["Properties"]["SourceId"]["String"]),
                  ClassSchemaId=Model["SchemaId"], ClassDefinitionVersion=Model["DefinitionVersion"],
                  DeclaringClassSchemaId=Model["SchemaId"], DeclaringDefinitionVersion=Model["DefinitionVersion"])
        Host.Call("SaveProject")


def AwaitQuit(Host, Id):
    for _ in range(75):
        State = Host.Call("GetPlaySessionState")
        if State["State"] != "Running":
            break
        time.sleep(.03)
    if State["State"] != "Stopped" or not State["Active"] or State["PlaySessionId"] != Id:
        raise RuntimeError("Application did not retain its terminal session")
    return State


def Surface(Engine, Project):
    """Leave a mailbox linked through Quit. Retained Play cannot authorize Edit images."""
    with EditorHost(Engine) as Host:
        Host.Call("OpenProject", Root=Project.as_posix())
        Host.Call("OpenViewportTransport", Transport="LatestFrameMailbox", Version=2, PixelFormat="BGRA8")
        Host.Call("ConfigureViewport", Width=640, Height=360)
        Host.Call("StartViewportPresentation", FrameRateMode="60")

        def State():
            Full = Host.Call("GetViewportPresentationState")
            return {Key: Full[Key] for Key in ("Active", "Generation", "ProducedFrames", "PresentationFailures")}

        def Progress(Previous):
            Until = time.monotonic() + 10
            while time.monotonic() < Until:
                Result = State()
                if Result["ProducedFrames"] > Previous and Result["Active"] and Result["PresentationFailures"] == 0:
                    return Result
                time.sleep(.02)
            raise RuntimeError("Viewport did not produce a valid Edit frame")

        Before = Progress(0)
        Id = Host.Call("StartPlaySession", LaunchMode="Application", PersistenceMode="Disabled")["PlaySessionId"]
        AwaitQuit(Host, Id)
        Retained = State()
        Timing = Measure(Host)
        Later = State()
        if not Later["Active"] or Later["Generation"] == Before["Generation"]:
            raise RuntimeError("Quit retired the transport or retained its old generation")
        try:
            Capture = Host.Call("CaptureViewport")["Mode"]
        except RuntimeError as Error:
            if "(PlaySessionExited)" not in str(Error):
                raise
            Capture = "PlaySessionExited"
        Host.Call("StopPlaySession", PlaySessionId=Id)
        After = Progress(Later["ProducedFrames"])
        if After["Generation"] == Retained["Generation"] or Host.Call("CaptureViewport")["Mode"] != "Edit":
            raise RuntimeError("Edit did not recover after Stop")
        Host.Call("StopViewportPresentation")
        return dict(Before=Before, Retained=Retained, Later=Later, After=After, Timing=Timing,
                    Published=Later["ProducedFrames"] - Retained["ProducedFrames"], Capture=Capture)


def Run(Engine, Project):
    with EditorHost(Engine) as Host:
        Host.Call("OpenProject", Root=Project.as_posix())
        time.sleep(.15)
        Before = Measure(Host)
        Started = Host.Call("StartPlaySession", LaunchMode="Application", PersistenceMode="Disabled")
        Id = Started["PlaySessionId"]
        State = AwaitQuit(Host, Id)
        time.sleep(.1)
        Retained = Measure(Host)
        if Host.Call("GetPlaySessionState") != State:
            raise RuntimeError("Terminal state changed before explicit Stop")
        Host.Call("StopPlaySession", PlaySessionId=Id)
        if Host.Call("GetPlaySessionState")["Active"]:
            raise RuntimeError("Explicit Stop left a Play session")
        After = Measure(Host)
        return dict(Before=Before, Retained=Retained, After=After, State=State)


def Request(Token, Id):
    return json.dumps({"Version": 1, "RequestId": str(Id), "SessionToken": Token,
                       "Method": "GetPlaySessionState", "Params": {}}, separators=(",", ":"))


def Pipe(Engine):
    Results = []
    with EditorHost(Engine) as Host:
        Host.Call("GetPlaySessionState")
        # Pad one cheap, valid command with JSON whitespace. The timing includes
        # Python, pipe transfer, parsing and reply. It is not a GAS import clock.
        for Length, Count in [(256, 250), (65536, 32), (1048576, 8), (1048577, 4), (256, 50)]:
            Samples = []
            for Index in range(Count):
                Text = Request(Host.Token, Index).ljust(Length) + "\n"
                Start = time.perf_counter_ns()
                Host.Process.stdin.write(Text)
                Host.Process.stdin.flush()
                Reply = Host.Replies.get(timeout=10)
                Samples.append((time.perf_counter_ns() - Start) / 1e6)
                if Length <= 1048576:
                    if not Reply["Ok"] or Reply["RequestId"] != str(Index):
                        raise RuntimeError("Valid request rejected or reordered")
                elif Reply["Ok"] or Reply["Error"]["Code"] != "RequestTooLarge":
                    raise RuntimeError("Oversized request was not denied")
            Results.append(dict(Bytes=Length, Count=Count, MedianMs=statistics.median(Samples), SamplesMs=Samples))
    return Results


def OutputLoss(Engine):
    # Leave input open when the owner loses output. It must exit without
    # waiting for a new request or an EOF from a disconnected peer.
    Token = secrets.token_hex(16)
    with subprocess.Popen([Engine, "--editor-host", "--editor-token", Token], cwd=Engine.parent,
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                          creationflags=subprocess.CREATE_NO_WINDOW) as Process:
        try:
            Process.stdout.close()
            Process.stdin.write((Request(Token, 1) + "\n").encode("utf-8"))
            Process.stdin.flush()
            Code = Process.wait(timeout=5)
            return {"Exited": True, "Code": Code}
        except subprocess.TimeoutExpired:
            return {"Exited": False}
        finally:
            if Process.poll() is None:
                Process.kill()
                Process.wait(timeout=5)


def Main():
    Args = argparse.ArgumentParser(description=__doc__)
    Args.add_argument("Engine", type=Path)
    Args.add_argument("Output", type=Path)
    Args.add_argument("--control", action="store_true", help="Record failures on the unmodified baseline")
    Values = Args.parse_args()
    Engine = Values.Engine.resolve(strict=True)
    with tempfile.TemporaryDirectory() as Home:
        os.environ["GARGANTUAN_STUDIO_PLAY_DATA_ROOT"] = str(Path(Home) / "Play")
        Project = Path(Home) / "Quit"
        Make(Engine, Project)
        Samples = [Run(Engine, Project) for _ in range(3)]
        Medians = {Key: statistics.median(Item[Key]["ProcessCpuMs"] for Item in Samples)
                   for Key in ("Before", "Retained", "After")}
        Viewport = Surface(Engine, Project)
        Timings = Pipe(Engine)
        Closed = OutputLoss(Engine)
    Values.Output.write_text(json.dumps(dict(Quit=Samples, CpuMs=Medians, Surface=Viewport,
                                            Request=Timings, Closed=Closed),
                                       indent=2), encoding="utf-8")
    print("[EditorHost:Loop]", Medians, Closed, [(Row["Bytes"], Row["MedianMs"]) for Row in Timings])
    print("[EditorHost:Surface] Retained frames", Viewport["Published"], "capture", Viewport["Capture"])
    if not Values.control and (Viewport["Published"] != 0 or Viewport["Capture"] != "PlaySessionExited"):
        raise SystemExit("An Edit image crossed a retained Play session")
    # A coarse busy-loop tripwire, not a sub-millisecond performance threshold.
    if not Values.control and (Medians["Retained"] > max(Medians["Before"], Medians["After"]) + 250 or
                               not Closed["Exited"] or Closed["Code"] != 1):
        raise SystemExit("EditorHost failed to sleep or retire")


if __name__ == "__main__":
    Main()
