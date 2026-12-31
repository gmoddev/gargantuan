# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Exercise authored lifecycle scripts through the negotiated Studio Play boundary."""
import argparse
import json
import os
import re
from pathlib import Path
import sys
import tempfile
import time

from StandaloneLifecyclePlayer import PrepareProject

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "samples" / "TerrainQuarry"))
from BuildProject import EditorHost


def Main():
    Parser = argparse.ArgumentParser()
    Parser.add_argument("--engine", type=Path, required=True)
    Parser.add_argument("--project", type=Path, required=True)
    Options = Parser.parse_args()
    Options.cycles = 2
    with tempfile.TemporaryDirectory(prefix="gls-") as Scratch:
        Project = PrepareProject(Options, Path(Scratch), "Menu")
        ScenePath = Project / ".gargantuan" / "project.instance.json"
        Scene = json.loads(ScenePath.read_bytes())
        EntryId = Scene["Properties"].pop("ApplicationEntry")["String"]
        Controller = next(Node for Node in Scene["Children"] if Node["Name"] == "Application")["Children"][0]
        Source = Controller["Properties"]["Source"]["String"]
        Source = Source.replace("local Previous =", """
    local Saves = game:GetService("WorldSaveService")
    local Page = Saves:List():Await()
    assert(Page.Ok)
    local Slot = Page.Value.Items[1]
    if not Slot then
        local Created = Saves:Create({Name="Studio world", Seed="Studio seed"}):Await()
        assert(Created.Ok)
        Slot = Created.Value
    end
    print("[Lifecycle:StudioSlot] " .. Slot.SaveId)
    print("[Lifecycle:StudioBaseline] " .. Slot.CompatibilityFingerprint)
    local Previous =""").replace("local Operation = Sessions:StartLocal()", """
        -- MarkPlayed can still own the catalog when the next cycle starts.
        -- Only retry an immediate refusal, never an admitted operation.
        local Operation
        for Attempt = 1, 100 do
            Operation = Sessions:StartLocal({SaveId=Slot.SaveId})
            local Refused = Operation:GetResult()
            if not Refused then break end
            assert(Refused.Code == "Busy" and Cycle > 1, Refused.Code)
            task.wait(0.02)
        end
        assert(Operation:GetState() == "Pending", "Studio world selection remained busy")""")
        Source = Source.replace("local Started = Operation:Await()", """local Started = Operation:Await()
        assert(Started.Ok and Started.Value.WorldId == Slot.WorldId and Started.Value.SaveId == Slot.SaveId)
        print("[Lifecycle:StudioWorld] " .. Started.Value.SaveId)""")
        Controller["Properties"]["Source"]["String"] = Source
        Gameplay = next(Node for Node in Scene["Children"] if Node["Name"] == "GameScripts")
        Observer = next(Node for Node in Gameplay["Children"] if Node["Name"] == "GameplayObserver")
        Observer["Properties"]["Source"]["String"] += """
local Checked = false
game:GetService("RunService").PostSimulation:Connect(function()
    if Checked then return end
    Checked = true
    local Enabled = game:GetService("InteractionService").DefaultPresentationEnabled
    local Root = game:FindFirstChild("DefaultInteractionGui")
    assert((Root ~= nil) == Enabled)
    if Root then assert(Root:IsA("ScreenGui") and not Root.Archivable and Root:FindFirstChild("Prompt")) end
    print("[Lifecycle:Interaction] " .. tostring(Enabled))
end)
"""
        ScenePath.write_text(json.dumps(Scene), encoding="utf-8")
        DataRoot = Path(Scratch) / "PlayData"
        DataRoot.mkdir()
        os.environ["GARGANTUAN_STUDIO_PLAY_DATA_ROOT"] = str(DataRoot)
        with EditorHost(Options.engine.resolve()) as Host:
            assert "ApplicationPlay" in Host.Call("Handshake")["Capabilities"]
            Host.Call("OpenProject", Root=Project.as_posix())
            Authored = Host.Call("GetSnapshot")["Snapshot"]
            Root = next(Row["Id"] for Row in Authored["Objects"] if Row["ClassName"] == "DataModel")
            Definition = next(Row for Row in Host.Call("GetSchema")["Definitions"] if Row["Kind"] == "Class" and
                              Row["Namespace"] == "Engine" and Row["Name"] == "DataModel")
            def SetRoot(Property, Value):
                Host.Call("SetProperty", Object=Root, Property=Property, Value={"Type": "String", "Value": Value},
                          ClassSchemaId=Definition["SchemaId"], ClassDefinitionVersion=Definition["DefinitionVersion"],
                          DeclaringClassSchemaId=Definition["SchemaId"], DeclaringDefinitionVersion=Definition["DefinitionVersion"])

            SetRoot("ApplicationEntry", EntryId)
            Before = Host.Call("GetSnapshot")["Snapshot"]
            Previous = None
            PersistentSlot = None
            for Mode, Declared, Viewport in (("Disposable", False, False), ("Persistent", False, False),
                                             ("Persistent", False, True), ("Disposable", True, True)):
                if Viewport:
                    Host.Call("ConfigureViewport", Width=640, Height=360)
                if Declared:
                    assert Host.Call("GetSnapshot")["Snapshot"] == Before
                    SetRoot("WorldDataVersion", "StudioData1")
                    try:
                        Host.Call("StartPlaySession", LaunchMode="Application", PersistenceMode=Mode)
                    except RuntimeError as Error:
                        assert "(PlayStartFailed)" in str(Error), Error
                    else:
                        raise AssertionError("An incomplete world declaration started Play")
                    Failed = Host.Call("GetPlaySessionState")
                    assert Failed["State"] == "Failed" and not Failed["Active"] and Failed["PlaySessionId"] != Previous
                    Previous = Failed["PlaySessionId"]
                    SetRoot("WorldGeneratorVersion", "StudioGenerator1")
                    Before = Host.Call("GetSnapshot")["Snapshot"]
                Launch = Host.Call("StartPlaySession", LaunchMode="Application", PersistenceMode=Mode)
                Session = Launch["PlaySessionId"]
                assert Session != Previous
                Previous = Session
                Messages = [Row["Message"] for Row in Launch["Diagnostics"]]
                States = []
                Deadline = time.monotonic() + 15
                while time.monotonic() < Deadline:
                    State = Host.Call("GetPlaySessionState")
                    assert State["PlaySessionId"] == Session
                    if "Application" in State:
                        States.append(State["Application"])
                    Messages.extend(Row["Message"] for Row in Host.Call("PollPlayDiagnostics", PlaySessionId=Session)["Diagnostics"])
                    if State["State"] == "Stopped":
                        break
                    time.sleep(0.005)
                else:
                    raise RuntimeError(f"Application Play did not stop in {Mode}, last state {States[-1:]}: "
                                       + str([Message for Message in Messages if "Gameplay tick" not in Message][-20:]))
                assert State["Active"], "Quit must leave the terminal session owned until explicit Stop"
                Host.Call("StopPlaySession", PlaySessionId=Session)
                Log = "\n".join(Messages)
                assert "[Lifecycle:Acceptance] Offline cycles complete" in Log, Log[-2200:]
                assert Log.count("[Lifecycle:Acceptance] Gameplay startup") == Options.cycles, Log[-2200:]
                Expected = "true" if Viewport else "false"
                assert Log.count("[Lifecycle:Interaction] " + Expected) == Options.cycles, Log[-2200:]
                Slot = next(Message.split("[Lifecycle:StudioSlot] ")[1].split()[0] for Message in Messages
                            if "[Lifecycle:StudioSlot] " in Message)
                assert Log.count("[Lifecycle:StudioWorld] " + Slot) == Options.cycles, Log[-2200:]
                Baseline = next(Message.split("[Lifecycle:StudioBaseline] ")[1].split()[0] for Message in Messages
                                if "[Lifecycle:StudioBaseline] " in Message)
                Pattern = r"world-v2/[0-9a-f]{64}" if Declared else r"[0-9a-f]{64}/[0-9a-f]{64}/[0-9a-f]{64}"
                assert re.fullmatch(Pattern, Baseline), Baseline
                if Mode == "Persistent":
                    assert PersistentSlot is None or Slot == PersistentSlot
                    PersistentSlot = Slot
                assert any(Row["MenuVisible"] and not Row["WorldActive"] for Row in States)
                assert any(Row["MenuVisible"] and Row["GameplayPaused"] for Row in States)
            Launch = Host.Call("StartPlaySession", LaunchMode="Application", PersistenceMode="Disposable")
            Session = Launch["PlaySessionId"]
            assert Session != Previous
            Deadline = time.monotonic() + 15
            while time.monotonic() < Deadline:
                State = Host.Call("GetPlaySessionState")
                assert State["PlaySessionId"] == Session
                if State["State"] == "Running" and State.get("Application", {}).get("WorldActive"):
                    break
                time.sleep(0.005)
            else:
                raise RuntimeError("Explicit Stop did not find an active application world")
            Stopped = Host.Call("StopPlaySession", PlaySessionId=Session)
            assert Stopped["State"] == "Stopped"
            assert Host.Call("GetPlaySessionState")["State"] == "Stopped"
            After = Host.Call("GetSnapshot")["Snapshot"]
            assert Before == After, "Play changed the authoritative authoring snapshot"
        print("[Lifecycle:Studio] Legacy and declared worlds, failed launch recovery, Quit and active Stop preserved authoring state")


if __name__ == "__main__":
    Main()
