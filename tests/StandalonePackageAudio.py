# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Measure rendered PCM from two authored Sounds in a relocated graphical Player."""
import argparse
from array import array
import copy
import hashlib
import json
import math
import os
from pathlib import Path
import sys
import statistics
import subprocess
import tempfile
import wave

from StandaloneLifecyclePlayer import PrepareProject
from ReleaseReceipt import ManifestPin
from SpatialConstructionPackageSession import ConsoleCapture, ManagedEnvironment, Run, WriteJson

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "samples" / "TerrainQuarry"))
from BuildProject import EditorHost


StageNames = ("MenuOnly", "UnityBoth", "WorldOnly", "MasterSilent", "ScaledBoth", "PausedMenu", "ResumedBoth", "RetiredMenu")
ApplicationSource = '''
local App = game:GetService("ApplicationService")
local Mix = game:GetService("AudioMixService")
assert(Mix:GetMasterGain() == 1 and not Mix:GetMasterMuted())
assert(Mix:GetCategoryGain(Enum.SoundMixCategory.Music) == 1)
assert(not Mix:GetCategoryMuted(Enum.SoundMixCategory.Music))
assert(App:GetPlayerSettingsCapabilities().Value.Available)
local Title = Instance.new("ScreenGui")
Title.Parent = script.Parent
assert(game:SetMainMenu(Title).Ok)
local function Select(Options)
    local Reply = App:SetPlayerSettings(Options)
    assert(Reply.Ok, Reply.Code)
    for Key, Value in Options do assert(Reply.Value[Key] == Value, Key) end
end
local function Hold(Name)
    print("[Audio:Acceptance] Stage=" .. Name)
    task.wait(0.65)
end
task.defer(function()
    local Run = game:GetService("RunService")
    local Sessions = game:GetService("SessionService")
    Select({MasterVolume = 1, MenuMusicVolume = 1, GameplayMusicVolume = 1, EffectsVolume = 1})
    script.Parent.Tone:Play()
    Hold("MenuOnly")
    assert(Sessions:StartLocal():Await().Ok)
    Hold("UnityBoth")
    Select({MenuMusicVolume = 0})
    Hold("WorldOnly")
    Select({MasterVolume = 0})
    Hold("MasterSilent")
    Select({MasterVolume = 1, MenuMusicVolume = 0.5, GameplayMusicVolume = 0.25})
    Hold("ScaledBoth")
    assert(Run:PauseGameplay():Await().Value)
    Hold("PausedMenu")
    assert(Run:ResumeGameplay():Await().Ok)
    Hold("ResumedBoth")
    assert(Sessions:Leave():Await().Ok)
    Hold("RetiredMenu")
    print("[Lifecycle:Sound] Retired")
    assert(App:Quit().Ok)
end)
'''


def AnalyzePcm(File):
    Size = File.stat().st_size
    if not 0 < Size <= 64 * 1024 * 1024 or Size % 8:
        raise RuntimeError("Rendered stereo float PCM is missing, truncated or exceeds its 64 MiB bound")
    Samples = array("f")
    Samples.frombytes(File.read_bytes())
    if sys.byteorder != "little":
        Samples.byteswap()
    if not all(math.isfinite(Value) and abs(Value) <= 1.001 for Value in Samples):
        raise RuntimeError("Rendered PCM contains nonfinite or out-of-range samples")
    Receipts, Consecutive, Baseline = [], [], None
    for Block, Offset in enumerate(range(0, len(Samples) - 959, 960)):
        # Independent authored sources occupy opposite stereo channels. Five
        # 10ms blocks cover 24 tone periods; RMS ratios measure actual gain.
        Left = math.sqrt(sum(Value * Value for Value in Samples[Offset:Offset + 960:2]) / 480)
        Right = math.sqrt(sum(Value * Value for Value in Samples[Offset + 1:Offset + 960:2]) / 480)
        Stage = StageNames[len(Receipts)]
        if Stage == "MenuOnly":
            Matches = Left > 0.01 and Right < 0.0001
        elif Stage == "UnityBoth":
            Matches = Left > 0.01 and Right > 0.01
        elif Stage == "WorldOnly":
            Matches = Left < 0.0001 and abs(Right / Baseline[1] - 1) <= 0.10
        elif Stage == "MasterSilent":
            Matches = Left < 0.0001 and Right < 0.0001
        else:
            Matches = abs(Left / Baseline[0] - 0.5) <= 0.05 and (
                abs(Right / Baseline[1] - 0.25) <= 0.035 if Stage in ("ScaledBoth", "ResumedBoth") else Right < 0.0001)
        Consecutive = Consecutive + [(Block, Left, Right)] if Matches else []
        # Reject boundary/ramp blocks by requiring 50ms of consecutive stable
        # source-isolated output for every stage, in order.
        if len(Consecutive) < 5:
            continue
        Measured = [statistics.median(Item[Channel] for Item in Consecutive) for Channel in (1, 2)]
        if Stage == "UnityBoth":
            Baseline = Measured
            if abs(Baseline[0] / Receipts[0]["LeftRms"] - 1) > 0.10:
                raise RuntimeError("Adding gameplay changed the unity application source gain")
        Receipts.append({"Stage": Stage, "StartBlock": Consecutive[0][0], "EndBlock": Block,
                         "StableBlocks": len(Consecutive), "LeftRms": Measured[0], "RightRms": Measured[1]})
        Consecutive = []
        if len(Receipts) == len(StageNames):
            for Receipt in Receipts[2:]:
                Receipt.update(MenuRelativeRms=Receipt["LeftRms"] / Baseline[0],
                               GameplayRelativeRms=Receipt["RightRms"] / Baseline[1])
            return {"Format": "F32LE", "Channels": 2, "Frequency": 48000, "Bytes": Size,
                    "BlockMilliseconds": 10, "Stages": Receipts}
    raise RuntimeError("Rendered PCM did not complete stage " + StageNames[len(Receipts)] +
                       "; completed=" + str(len(Receipts)) + "; bytes=" + str(Size) + "; measured=" + json.dumps(Receipts))


def MakeTone(File, Channel):
    Samples = array("h")
    for Frame in range(4800):
        Pair = [0, 0]
        Pair[Channel] = int(2800 * math.sin(Frame * math.tau / 100))
        Samples.extend(Pair)
    if sys.byteorder != "little":
        Samples.byteswap()
    with wave.open(str(File), "wb") as Stream:
        Stream.setparams((2, 2, 48000, 0, "NONE", "not compressed"))
        Stream.writeframes(Samples.tobytes())


def Main():
    Parser = argparse.ArgumentParser()
    for Name in ("packager", "runtime", "engine", "project"):
        Parser.add_argument("--" + Name, type=lambda Arg: Path(Arg).resolve(), required=True)
    Parser.add_argument("--output", type=Path, help="Fresh owned directory retaining package, native log, rendered PCM and receipt, including failure")
    Options = Parser.parse_args()
    Options.cycles = 1
    if Options.output:
        Root = Options.output.resolve()
        Root.mkdir(parents=True, exist_ok=False)
        Exercise(Options, Root)
    else:
        with tempfile.TemporaryDirectory(prefix="gpa-") as Scratch:
            Exercise(Options, Path(Scratch))


def Exercise(Options, Root):
    Evidence = {"Version": 1, "Succeeded": False, "Output": "RenderedSdlDiskPcm",
                "PhysicalSpeakerMeasured": False, "FixtureSha256": hashlib.sha256(Path(__file__).read_bytes()).hexdigest()}
    try:
        Project = PrepareProject(Options, Root, "Menu")
        # PrepareProject duplicates the application/gameplay folder. Give each
        # node a unique persisted identity before EditorHost admits the copy.
        File = Project / ".gargantuan" / "project.instance.json"
        Scene = json.loads(File.read_bytes())
        Pending, Nodes = [Scene], []
        while Pending:
            Node = Pending.pop()
            Nodes.append(Node)
            Pending.extend(Node["Children"])
        NextId = max(Node.get("NodeId", 0) for Node in Nodes) + 1
        Seen = set()
        for Node in Nodes:
            if "NodeId" not in Node or Node["NodeId"] in Seen:
                Node["NodeId"], NextId = NextId, NextId + 1
            Seen.add(Node["NodeId"])
        WriteJson(File, Scene)
        Refs = []
        with EditorHost(Options.engine) as Host:
            Host.Call("OpenProject", Root=Project.as_posix())
            for Channel, Name in enumerate(("MenuTone", "WorldTone")):
                Source = "assets/" + Name + ".wav"
                MakeTone(Project / Source, Channel)
                Result = Host.Call("ImportAsset", Source=Source, Kind="Audio")
                assert Result["OperationSucceeded"], Result["Diagnostic"]
                Refs.append(Result["Asset"]["Reference"])
            Host.Call("SaveProject")
        File = Project / ".gargantuan" / "project.instance.json"
        Scene = json.loads(File.read_bytes())
        App = next(Node for Node in Scene["Children"] if Node["Name"] == "Application")
        Game = next(Node for Node in Scene["Children"] if Node["Name"] == "GameScripts")
        Original = json.loads((Options.project / ".gargantuan" / "project.instance.json").read_bytes())
        Pending = [Original]
        while Pending:
            Prototype = Pending.pop()
            if Prototype["ClassName"] == "Sound":
                break
            Pending.extend(Prototype["Children"])
        assert Prototype["ClassName"] == "Sound"
        Nodes = [Scene]
        NodeIds = []
        while Nodes:
            Node = Nodes.pop()
            NodeIds.append(Node.get("NodeId", 0))
            Nodes.extend(Node["Children"])
        NextId = max(NodeIds) + 1
        for Folder, Ref in zip((App, Game), Refs):
            Sound = copy.deepcopy(Prototype)
            if Scene["Version"] >= 5:
                Sound["NodeId"] = NextId
                NextId += 1
            Sound.update(Name="Tone", Children=[])
            Sound["Properties"].update(SoundId={"String": Ref}, Looped={"Bool": True},
                                       Volume={"Float": 0.7}, PlaybackSpeed={"Float": 1.0},
                                       MixCategory={"EnumItem": ["SoundMixCategory", "Music"]})
            Folder["Children"].append(Sound)
        App["Children"][0]["Properties"]["Source"] = {"String": ApplicationSource}
        Game["Children"][0]["Properties"]["Source"] = {"String": "script.Parent.Tone:Play()"}
        WriteJson(File, Scene)
        Stage = Root / "Stage"
        BuildLog = Run([Options.packager, "build", "--project", Project, "--runtime", Options.runtime,
             "--output", Stage, "--configuration", "Release"], Root)
        Installed = Root / "Installed"
        Stage.rename(Installed)
        Run([Options.packager, "validate", Installed, *ManifestPin(BuildLog)], Root)
        Player = Installed / ("GargantuanPlayer.exe" if os.name == "nt" else "GargantuanPlayer")
        Evidence.update(PlayerSha256=hashlib.sha256(Player.read_bytes()).hexdigest(),
                        ManifestSha256=hashlib.sha256((Installed / "game.package.json").read_bytes()).hexdigest())
        Pcm = Root / "output.pcm"
        Env = ManagedEnvironment()
        Env.update(SDL_AUDIO_DRIVER="disk", SDL_AUDIODRIVER="disk", SDL_AUDIO_DISK_OUTPUT_FILE=str(Pcm),
                   SDL_AUDIO_FORMAT="F32LE", SDL_AUDIO_CHANNELS="2", SDL_AUDIO_FREQUENCY="48000")
        # Eight 0.65 s stages must finish even on an uncapped display. Keep the wall-clock
        # timeout and PCM requirements independent of how fast the renderer runs.
        with (Root / "Player.log").open("xb") as Log:
            Process = subprocess.run([str(Value) for Value in (Player, "--profile-root", Root / "Profile", "--max-frames", "30000")],
                                     cwd=Root, env=Env, stdout=Log, stderr=subprocess.STDOUT, timeout=45, **ConsoleCapture())
        Output = (Root / "Player.log").read_text(errors="replace")
        if Process.returncode:
            raise RuntimeError("Installed audio Player exited " + str(Process.returncode) + "\n" + Output[-4000:])
        assert "[Lifecycle:Sound] Retired" in Output, Output[-2000:]
        Stages = [Line.split("Stage=", 1)[1] for Line in Output.splitlines() if Line.startswith("[Runtime:Luau] [Audio:Acceptance] Stage=")]
        if tuple(Stages) != StageNames:
            raise RuntimeError("Installed application did not complete the exact bounded public-control sequence")
        Evidence.update(Pcm=AnalyzePcm(Pcm), Succeeded=True)
        print("[Audio:Acceptance] Eight source-isolated rendered PCM stages passed; physical speakers not measured")
    except Exception as Failure:
        Evidence.update(FailureType=type(Failure).__name__, Diagnostic=str(Failure)[-6000:])
        raise
    finally:
        Captured = Root / "output.pcm"
        if Captured.is_file():
            Evidence["CapturedPcmBytes"] = Captured.stat().st_size
            if Evidence["CapturedPcmBytes"] <= 64 * 1024 * 1024:
                Evidence["CapturedPcmSha256"] = hashlib.sha256(Captured.read_bytes()).hexdigest()
        WriteJson(Root / "Evidence.json", Evidence)


if __name__ == "__main__":
    Main()
