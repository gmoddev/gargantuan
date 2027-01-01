# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Stage and qualify installed native settings using only public creator APIs."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import socket
import subprocess
import time
from uuid import uuid4

from ReleaseReceipt import ManifestPin
from SpatialConstructionPackageSession import ConsoleCapture, ManagedEnvironment, Run, WriteJson
from StandaloneLifecyclePlayer import PrepareProject


Entry = r'''
local PrivateDesktop = false
local App = game:GetService("ApplicationService")
local Saves = game:GetService("WorldSaveService")
local Sessions = game:GetService("SessionService")
local Run = game:GetService("RunService")
local Menu = Instance.new("ScreenGui")
Menu.Parent = script.Parent
assert(game:SetMainMenu(Menu).Ok)
local Label = Instance.new("TextLabel")
Label.Text = "Installed native settings acceptance"
Label.Parent = Menu
local SettingKeys = {"WindowMode", "Width", "Height", "PresentationMode", "FrameRateLimit",
    "MasterVolume", "MenuMusicVolume", "GameplayMusicVolume", "EffectsVolume", "RenderQuality", "ShadowQuality", "RenderDistance"}
local Caps, Initial
local function Emit(Event, Fields)
    local Items = {"[Settings:Acceptance]", "Event=" .. Event}
    local Keys = {}
    for Key in Fields do table.insert(Keys, Key) end
    table.sort(Keys)
    for _, Key in Keys do table.insert(Items, Key .. "=" .. tostring(Fields[Key])) end
    print(table.concat(Items, " "))
end
local function Current()
    local Read = App:GetPlayerSettings()
    assert(Read.Ok and table.isfrozen(Read.Value) and table.isfrozen(Read.Timing), Read.Code)
    assert(Read.Timing.GpuMeasurementAvailable == false)
    return Read.Value, Read.Timing
end
local function Settle(Options, Name)
    local Reply = App:SetPlayerSettings(Options)
    assert(Reply.Ok, Name .. ":" .. tostring(Reply.Code))
    assert(table.isfrozen(Reply.Value))
    local Deadline = os.clock() + 8
    repeat
        Run.PreRender:Wait()
        local Value = Current()
        local Matches = not Value.Pending
        for Key, Expected in Options do
            if not (Options.WindowMode == "Borderless" and (Key == "Width" or Key == "Height")) then
                Matches = Matches and Value[Key] == Expected
            end
        end
        if Matches then
            Emit("Settled", {Case = Name, WindowMode = Value.WindowMode, Width = Value.Width, Height = Value.Height,
                PresentationMode = Value.PresentationMode, Pending = Value.Pending, EffectiveCap = Value.FrameRateLimit,
                RenderQuality = Value.RenderQuality, ShadowQuality = Value.ShadowQuality,
                EffectiveShadowQuality = Value.EffectiveShadowQuality, RenderDistance = Value.RenderDistance})
            return Value
        end
    until os.clock() >= Deadline
    error("Native setting transition did not settle: " .. Name)
end
local function Denied(Options, Code, Name)
    local Before = Current()
    local Reply = App:SetPlayerSettings(Options)
    assert(not Reply.Ok and Reply.Code == Code and Reply.Effective, Name .. ":" .. tostring(Reply.Code))
    local After = Current()
    for _, Key in SettingKeys do assert(After[Key] == Before[Key], "Invalid request mutated " .. Key) end
    Emit("Denied", {Case = Name, Code = Reply.Code})
end
local function Sample(Name, Cap, Seconds, Gameplay)
    Settle({FrameRateLimit = Cap}, Name .. "Cap")
    task.wait(0.35)
    Run.PreRender:Wait()
    local Started = os.clock()
    local Count, Steps, Intervals, Cpu, Sim, Present, Pace = 0, 0, 0, 0, 0, 0, 0
    local MaximumSteps, MaximumInterval = 0, 0
    repeat
        Run.PreRender:Wait()
        local Value, Timing = Current()
        assert(Value.FrameRateLimit == Cap and not Value.Pending)
        assert(Timing.SimulationSteps >= 0 and Timing.SimulationSteps <= 4)
        Count += 1
        Steps += Timing.SimulationSteps
        Intervals += Timing.FrameIntervalNanoseconds
        Cpu += Timing.CpuWorkNanoseconds
        Sim += Timing.SimulationNanoseconds
        Present += Timing.PresentationWaitNanoseconds
        Pace += Timing.PacingWaitNanoseconds
        MaximumSteps = math.max(MaximumSteps, Timing.SimulationSteps)
        MaximumInterval = math.max(MaximumInterval, Timing.FrameIntervalNanoseconds)
        assert(Count <= 20000, "Unbounded host opportunities in timing window")
    until os.clock() - Started >= Seconds
    local Elapsed = os.clock() - Started
    assert(Count >= 10 and Intervals > 0)
    local SimHz = Steps / Elapsed
    if Gameplay then
        assert(math.abs(SimHz - 60) <= 6, "Simulation cadence differs from 60Hz: " .. SimHz)
    else
        assert(Steps == 0, "Menu consumed gameplay simulation")
        assert(Count / Elapsed <= Cap * 1.25 + 2, "Menu cap does not bound host opportunities")
    end
    Emit("Timing", {Case = Name, RequestedCap = Cap, EffectiveCap = Current().FrameRateLimit,
        Gameplay = Gameplay, Samples = Count, Seconds = string.format("%.6f", Elapsed), SimulationSteps = Steps,
        HostHz = string.format("%.3f", Count / Elapsed), SimulationHz = string.format("%.3f", SimHz),
        IntervalMeanNs = math.floor(Intervals / Count), CpuMeanNs = math.floor(Cpu / Count),
        SimulationMeanNs = math.floor(Sim / Count), PresentationWaitMeanNs = math.floor(Present / Count),
        PacingWaitMeanNs = math.floor(Pace / Count), MaximumSteps = MaximumSteps, MaximumIntervalNs = MaximumInterval,
        PresentedFramesMeasured = false, GpuMeasured = false})
end
local function ExerciseModes()
    assert(Caps.Windowed)
    Settle({WindowMode = "Windowed", Width = 320, Height = 200, FrameRateLimit = 60}, "WindowMinimum")
    Settle({Width = 800, Height = 450}, "WindowResize")
    if Caps.Borderless then
        Settle({WindowMode = "Borderless"}, "Borderless")
        Settle({WindowMode = "Windowed", Width = 800, Height = 450}, "BorderlessReturn")
    else Emit("Unsupported", {Case = "Borderless", Code = "NotAdvertised"}) end
    if PrivateDesktop then
        Emit("NotMeasured", {Case = "Exclusive", Code = "PrivateNonInputDesktop", Advertised = Caps.Exclusive})
    elseif Caps.Exclusive then
        local Qualified = false
        for _, Display in Caps.Displays do
            if Display.Width >= 320 and Display.Width <= 16384 and Display.Height >= 200 and Display.Height <= 16384 then
                local Options = {WindowMode = "Exclusive", DisplayId = Display.Id, Width = Display.Width, Height = Display.Height}
                local Reply = App:SetPlayerSettings(Options)
                if Reply.Ok then
                    Settle(Options, "Exclusive")
                    Qualified = true
                    break
                end
                assert(Reply.Code == "UnsupportedDisplayMode", Reply.Code)
                Emit("Unsupported", {Case = "ExclusiveDesktopResolution", Code = Reply.Code})
            end
        end
        assert(Qualified, "Exclusive advertised but no exposed desktop dimensions admitted; mode remains unqualified")
        Settle({WindowMode = "Windowed", Width = 800, Height = 450}, "ExclusiveReturn")
    else Emit("Unsupported", {Case = "Exclusive", Code = "NotAdvertised"}) end
    for _, Mode in {"VSync", "Immediate", "Mailbox"} do
        if Caps[Mode] then Settle({PresentationMode = Mode}, Mode)
        else Denied({PresentationMode = Mode}, "UnsupportedPresentationMode", Mode) end
    end
    Settle({PresentationMode = "VSync"}, "BaselinePresentation")
    if Caps.RenderQuality then
        for _, Quality in {"Low", "Medium", "High"} do Settle({RenderQuality = Quality}, "Render" .. Quality) end
    else Denied({RenderQuality = "Low"}, "UnsupportedSetting", "RenderQuality") end
    if Caps.ShadowQuality then
        for _, Quality in {"Off", "Low", "Medium", "High", "Authored"} do Settle({ShadowQuality = Quality}, "Shadow" .. Quality) end
        if Caps.RenderQuality then
            local Low = Settle({RenderQuality = "Low", ShadowQuality = "High"}, "ShadowCeilingLow")
            assert(Low.EffectiveShadowQuality == "Low")
            local Medium = Settle({RenderQuality = "Medium", ShadowQuality = "High"}, "ShadowCeilingMedium")
            assert(Medium.EffectiveShadowQuality == "Medium")
            Settle({RenderQuality = "High", ShadowQuality = "Authored"}, "AuthoredShadows")
        end
    else Denied({ShadowQuality = "Off"}, "UnsupportedSetting", "ShadowQuality") end
    if Caps.RenderDistance then
        Settle({RenderDistance = 128}, "Distance128")
        Settle({RenderDistance = 0}, "AuthoredDistance")
    else Denied({RenderDistance = 128}, "UnsupportedSetting", "RenderDistance") end
    Denied({Width = 319}, "InvalidResolution", "WidthBelowBound")
    Denied({Height = 16385}, "InvalidResolution", "HeightAboveBound")
    Denied({FrameRateLimit = 14}, "InvalidFrameRateLimit", "CapBelowBound")
    Denied({MasterVolume = 1.1}, "InvalidVolume", "VolumeAboveBound")
    Denied({RenderDistance = 15}, "InvalidRenderDistance", "DistanceBelowBound")
    Denied({RenderQuality = "Extreme"}, "InvalidRenderQuality", "UnknownQuality")
    Denied({UnknownOption = true}, "UnknownOption", "UnknownOption")
    local Sparse = table.create(4096, true)
    Sparse.MasterVolume = 0.5
    for Index = 1, 4096 do Sparse[Index] = nil end
    Denied(Sparse, "InvalidOptions", "SparseStorage")
end
local function Main()
    local Capabilities = App:GetPlayerSettingsCapabilities()
    assert(Capabilities.Ok and table.isfrozen(Capabilities.Value) and table.isfrozen(Capabilities.Value.Displays))
    Caps = Capabilities.Value
    Initial = Current()
    Emit("Capabilities", {Available = Caps.Available, Windowed = Caps.Windowed, Borderless = Caps.Borderless,
        Exclusive = Caps.Exclusive, VSync = Caps.VSync, Immediate = Caps.Immediate, Mailbox = Caps.Mailbox,
        RenderQuality = Caps.RenderQuality, ShadowQuality = Caps.ShadowQuality, RenderDistance = Caps.RenderDistance,
        Displays = #Caps.Displays})
    local Read = App:GetPreferences():Await()
    assert(Read.Ok, Read.Code)
    local Preferences = Read.Value
    local Phase = Preferences.SchemaVersion == 0 and 1 or Preferences.Values.Phase + 1
    assert(Phase == 1 or Phase == 2, "Use a fresh fixture profile for each qualification")
    local Scope = Caps.Available and "Graphical" or "Headless"
    local Saved = {}
    if Phase == 2 then
        assert(Preferences.SchemaVersion == 1 and Preferences.Values.Scope == Scope)
        for _, Key in SettingKeys do if Preferences.Values[Key] ~= nil then Saved[Key] = Preferences.Values[Key] end end
        if Caps.Available then Settle(Saved, "RestoredPreferences") end
        Emit("Restart", {Phase = Phase, Scope = Scope, PreferencesRestored = true})
    end
    if not Caps.Available then
        assert(not Caps.Windowed and not Caps.Borderless and not Caps.Exclusive and not Caps.VSync and #Caps.Displays == 0)
        Denied({FrameRateLimit = 30, MasterVolume = 0.625}, "Unavailable", "HeadlessProvider")
        Emit("Headless", {NativeProvider = "Unavailable", DisplayClaim = false})
    elseif Phase == 1 then
        ExerciseModes()
        Settle({MasterVolume = 0, MenuMusicVolume = 0, GameplayMusicVolume = 0, EffectsVolume = 0}, "VolumesZero")
        Settle({MasterVolume = 1, MenuMusicVolume = 1, GameplayMusicVolume = 1, EffectsVolume = 1}, "VolumesOne")
        local Desired = {WindowMode = "Windowed", Width = 640, Height = 360, PresentationMode = "VSync", FrameRateLimit = 30,
            MasterVolume = 0.625, MenuMusicVolume = 0.25, GameplayMusicVolume = 0.75, EffectsVolume = 0.5}
        if Caps.RenderQuality then Desired.RenderQuality = "Medium" end
        if Caps.ShadowQuality then Desired.ShadowQuality = "Low" end
        if Caps.RenderDistance then Desired.RenderDistance = 128 end
        Settle(Desired, "SavedSelection")
        Saved = Desired
        Sample("Menu15", 15, 1.5, false)
        Sample("Menu30", 30, 1.5, false)
        Settle(Saved, "MenuRestored")
    end
    local SaveId, WorldId = Preferences.Values.SaveId, Preferences.Values.WorldId
    if Phase == 1 then
        local Created = Saves:Create({Name = "Settings acceptance", Seed = "321"}):Await()
        assert(Created.Ok, Created.Code)
        SaveId, WorldId = Created.Value.SaveId, Created.Value.WorldId
    end
    local Resolved = Saves:ResolveCreate(SaveId):Await()
    assert(Resolved.Ok and Resolved.Value.WorldId == WorldId, "Persisted world identity changed")
    local PreviousGeneration = Sessions:GetSession().Generation
    for Cycle = 1, 2 do
        local Started = Sessions:StartLocal({SaveId = SaveId}):Await()
        assert(Started.Ok and Started.Value.Generation ~= PreviousGeneration, Started.Code)
        PreviousGeneration = Started.Value.Generation
        if Caps.Available then
            local Before = Current()
            for Key, Value in Saved do assert(Before[Key] == Value, "Gameplay replacement reset " .. Key) end
            if Phase == 1 and Cycle == 1 then
                for _, Cap in {15, 30, 144} do Sample("Gameplay" .. Cap, Cap, 3, true) end
            else Sample("Replacement" .. Phase .. "Cycle" .. Cycle, Saved.FrameRateLimit, 2, true) end
            Settle(Saved, "GameplayRestored")
        else task.wait(0.2) end
        assert(Sessions:Leave():Await().Ok)
        if Caps.Available then
            local After = Current()
            for Key, Value in Saved do assert(After[Key] == Value, "Leave reset " .. Key) end
        end
        Emit("Replacement", {Phase = Phase, Cycle = Cycle, Generation = PreviousGeneration, SettingsRetained = true})
    end
    local Values = {Phase = Phase, Scope = Scope, SaveId = SaveId, WorldId = WorldId}
    for Key, Value in Saved do Values[Key] = Value end
    local Written = App:SetPreferences({SchemaVersion = 1, ExpectedRevision = Preferences.Revision, Values = Values}):Await()
    assert(Written.Ok and Written.Value.Values.Phase == Phase, Written.Code)
    Emit("Complete", {Phase = Phase, Scope = Scope, PreferencesWritten = true, AudioOutputMeasured = false})
end
task.defer(function()
    local Success, Failure = pcall(Main)
    if Caps and Caps.Available then
        pcall(function()
            Settle({WindowMode = "Windowed", Width = Initial.Width, Height = Initial.Height, PresentationMode = "VSync", FrameRateLimit = 30}, "Cleanup")
        end)
    end
    if not Success then
        Emit("Failure", {Code = "AssertionOrNativeTransition"})
        print("[Settings:Acceptance] Detail " .. tostring(Failure))
    end
    assert(App:Quit().Ok)
end)
'''

Gameplay = r'''
local Available, App = pcall(function() return game:GetService("ApplicationService") end)
if Available then
    assert(App:GetPlayerSettingsCapabilities().Code == "Unavailable")
    assert(App:GetPlayerSettings().Code == "Unavailable")
    assert(App:SetPlayerSettings({FrameRateLimit = 30}).Code == "Unavailable")
else
    assert(string.find(tostring(App), "Unknown service named 'ApplicationService'", 1, true))
end
print("[Settings:Gameplay] ApplicationSettingsDenied")
local Count, Elapsed = 0, 0
game:GetService("RunService").PostSimulation:Connect(function(Delta)
    Count += 1
    Elapsed += Delta
    if Count % 60 == 0 then
        print("[Settings:Gameplay] Ticks=" .. Count .. " SimulationSeconds=" .. string.format("%.6f", Elapsed))
    end
end)
'''


def Digest(File):
    return hashlib.sha256(File.read_bytes()).hexdigest()


def ApplicationEntry(PrivateDesktop):
    return Entry.replace("local PrivateDesktop = false", "local PrivateDesktop = " + str(PrivateDesktop).lower(), 1)


def Stage(Options):
    Root = Options.output.resolve()
    if Root.exists():
        raise RuntimeError("Staging output must be a fresh, explicitly owned directory")
    Root.mkdir(parents=True)
    Options.cycles = 1
    Project = PrepareProject(Options, Root, "Menu")
    File = Project / ".gargantuan/project.instance.json"
    Scene = json.loads(File.read_bytes())
    Application = next(Item for Item in Scene["Children"] if Item["Name"] == "Application")["Children"][0]
    Observer = next(Item for Item in Scene["Children"] if Item["Name"] == "GameScripts")["Children"][0]
    Application["Properties"]["Source"] = {"String": ApplicationEntry(Options.private_desktop)}
    Observer["Properties"].update(Source={"String": Gameplay}, SourceId={"String": uuid4().hex},
                                  RunContext={"EnumItem": ["RunContext", "Server"]})
    Nodes = []

    def Visit(Node):
        Nodes.append(Node)
        for Child in Node.get("Children", []):
            Visit(Child)

    Visit(Scene)
    NextId = max(Item.get("NodeId", 0) for Item in Nodes) + 1
    Seen = set()
    for Node in Nodes:
        if "NodeId" not in Node or Node["NodeId"] in Seen:
            Node["NodeId"] = NextId
            NextId += 1
        Seen.add(Node["NodeId"])
    WriteJson(File, Scene)
    Staged = Root / "Staging"
    BuildLog = Run([Options.packager, "build", "--project", Project, "--runtime", Options.runtime,
         "--output", Staged, "--configuration", "Release"], Root)
    Installed = Root / "Installed"
    Staged.rename(Installed)
    Run([Options.packager, "validate", Installed, *ManifestPin(BuildLog)], Root)
    Player = Installed / ("GargantuanPlayer.exe" if os.name == "nt" else "GargantuanPlayer")
    WriteJson(Root / "Fixture.json", {"Version": 1, "Player": Player.name, "ManifestSHA256": Digest(Installed / "game.package.json"),
                                    "PlayerSHA256": Digest(Player), "FixtureSHA256": Digest(Path(__file__)),
                                    "PrivateDesktop": Options.private_desktop,
                                    "GraphicalExecuted": False, "HeadlessExecuted": False})
    print("[Settings:Fixture] Staged=" + str(Root), flush=True)


def Records(Output):
    Result = []
    for Line in Output.splitlines():
        if "[Runtime:Luau] [Settings:Acceptance] Event=" in Line:
            Result.append(dict(re.findall(r"([A-Za-z]+)=([^\s]+)", Line)))
    return Result


def ExclusiveQualification(Rows, PrivateDesktop, Graphical):
    if not Graphical:
        return {"Disposition": "NotMeasured", "Reason": "HeadlessProvider", "Advertised": False}
    Capabilities = [Row for Row in Rows if Row.get("Event") == "Capabilities"]
    if len(Capabilities) != 1 or Capabilities[0].get("Exclusive") not in ("true", "false"):
        raise RuntimeError("Missing exclusive capability disposition")
    Advertised = Capabilities[0]["Exclusive"] == "true"
    Skipped = [Row for Row in Rows if Row.get("Event") == "NotMeasured" and Row.get("Case") == "Exclusive"]
    Settled = {Row.get("Case") for Row in Rows if Row.get("Event") == "Settled"}
    if PrivateDesktop:
        if len(Skipped) != 1 or Skipped[0].get("Code") != "PrivateNonInputDesktop" or Skipped[0].get("Advertised") != str(Advertised).lower():
            raise RuntimeError("Private desktop must explicitly record exclusive fullscreen as not measured")
        if "Exclusive" in Settled or "ExclusiveReturn" in Settled:
            raise RuntimeError("Private desktop fixture attempted exclusive qualification")
        return {"Disposition": "NotMeasured", "Reason": "PrivateNonInputDesktop", "Advertised": Advertised}
    if Skipped:
        raise RuntimeError("Default fixture cannot skip exclusive fullscreen qualification")
    if Advertised:
        if not {"Exclusive", "ExclusiveReturn"} <= Settled:
            raise RuntimeError("Advertised exclusive fullscreen did not settle and return")
        return {"Disposition": "Passed", "Advertised": True}
    if not any(Row.get("Event") == "Unsupported" and Row.get("Case") == "Exclusive" and Row.get("Code") == "NotAdvertised" for Row in Rows):
        raise RuntimeError("Unadvertised exclusive fullscreen disposition is missing")
    return {"Disposition": "NotAdvertised", "Advertised": False}


def Exercise(Options):
    Root = Options.fixture.resolve(strict=True)
    Metadata = json.loads((Root / "Fixture.json").read_bytes())
    Installed = Root / "Installed"
    Player = Installed / Metadata["Player"]
    if Digest(Player) != Metadata["PlayerSHA256"] or Digest(Installed / "game.package.json") != Metadata["ManifestSHA256"]:
        raise RuntimeError("Installed runtime/package identity differs from the staged fixture")
    if Digest(Path(__file__)) != Metadata["FixtureSHA256"]:
        raise RuntimeError("Runner source differs from the source embedded in the staged application")
    if Options.graphical and (not Options.desktop_host or Options.desktop_host.casefold() != socket.gethostname().casefold()):
        raise RuntimeError("Graphical execution requires --desktop-host matching this explicitly selected private worker desktop")
    Scope = "Graphical" if Options.graphical else "Headless"
    PrivateDesktop = Metadata.get("PrivateDesktop", False)
    if type(PrivateDesktop) is not bool:
        raise RuntimeError("Invalid staged desktop policy")
    Profile = Root / (Scope + "Profile")
    if Profile.exists():
        raise RuntimeError("Use a fresh staged fixture for a new scope run; prior profile must remain reviewable")
    Profile.mkdir()
    Environment = ManagedEnvironment()  # Dummy audio: this fixture asserts gain state only.
    Runs = []
    Exclusive = None
    for Phase in (1, 2):
        Arguments = [Player, "--profile-root", Profile, "--max-frames", "30000",
                     "--expected-manifest-sha256", Metadata["ManifestSHA256"]]
        if not Options.graphical:
            Arguments.append("--headless")
        Started = time.monotonic()
        Process = subprocess.run([str(Item) for Item in Arguments], cwd=Installed, env=Environment,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=180, **ConsoleCapture())
        Output = Process.stdout.decode(errors="replace")
        (Root / f"{Scope}-Phase{Phase}.log").write_text(Output, encoding="utf-8")
        Rows = Records(Output)
        Complete = [Row for Row in Rows if Row.get("Event") == "Complete" and Row.get("Phase") == str(Phase) and Row.get("Scope") == Scope]
        if Process.returncode or not Complete or any(Row.get("Event") == "Failure" for Row in Rows) or "Reached requested frame limit" in Output:
            raise RuntimeError(f"{Scope} phase{Phase} did not complete: exit={Process.returncode}\n{Output[-6000:]}")
        if Phase == 1:
            Exclusive = ExclusiveQualification(Rows, PrivateDesktop, Options.graphical)
        RuntimeOutput = "\n".join(Line for Line in Output.splitlines() if Line.startswith("[Runtime:Luau] "))
        if RuntimeOutput.count("[Settings:Gameplay] ApplicationSettingsDenied") != 2:
            raise RuntimeError("Both replacement gameplay graphs must deny application-owned settings")
        if len([Row for Row in Rows if Row.get("Event") == "Replacement"]) != 2:
            raise RuntimeError("Two gameplay replacements were not observed")
        if Phase == 2 and not any(Row.get("Event") == "Restart" for Row in Rows):
            raise RuntimeError("The second process did not restore profile preferences")
        GameplayTicks = [{"Ticks": int(Count), "SimulationSeconds": float(Elapsed)} for Count, Elapsed in
                         re.findall(r"\[Settings:Gameplay\] Ticks=(\d+) SimulationSeconds=([0-9.]+)", RuntimeOutput)]
        if Options.graphical and not GameplayTicks:
            raise RuntimeError("No authoritative gameplay simulation counter was observed")
        for Sample in GameplayTicks:
            if not 55 <= Sample["Ticks"] / Sample["SimulationSeconds"] <= 65:
                raise RuntimeError("Gameplay PostSimulation time and tick counts disagree with the 60Hz timeline")
        Runs.append({"Phase": Phase, "ExitCode": Process.returncode, "ElapsedSeconds": time.monotonic() - Started,
                     "Records": Rows, "GameplayTicks": GameplayTicks})
    Receipt = {"Version": 1, "Scope": Scope, "Host": socket.gethostname(), "ManifestSHA256": Metadata["ManifestSHA256"],
               "PlayerSHA256": Metadata["PlayerSHA256"], "FixtureSHA256": Digest(Path(__file__)), "Runs": Runs,
               "PrivateDesktop": PrivateDesktop, "ExclusiveFullscreen": Exclusive,
               "PresentedFrameCountMeasured": False, "GpuDurationMeasured": False,
               "PhysicalAudioMeasured": False, "PerceptualLatencyMeasured": False}
    WriteJson(Root / (Scope + "Receipt.json"), Receipt)
    print("[Settings:Fixture] Scope=" + Scope + " InstalledSettingsAndRestart=Passed ExclusiveFullscreen=" + Exclusive["Disposition"], flush=True)


def Main():
    Parser = argparse.ArgumentParser(description=__doc__)
    Commands = Parser.add_subparsers(dest="command", required=True)
    Staging = Commands.add_parser("stage")
    for Name in ("project", "packager", "runtime"):
        Staging.add_argument("--" + Name, type=lambda Value: Path(Value).resolve(strict=True), required=True)
    Staging.add_argument("--output", type=Path, required=True)
    Staging.add_argument("--private-desktop", action="store_true",
                         help="Stage non-input desktop coverage with Exclusive explicitly NotMeasured; default requires advertised Exclusive")
    Running = Commands.add_parser("run")
    Running.add_argument("--fixture", type=Path, required=True)
    Running.add_argument("--graphical", action="store_true")
    Running.add_argument("--desktop-host", help="Exact hostname of the owner-selected private worker desktop")
    Options = Parser.parse_args()
    Stage(Options) if Options.command == "stage" else Exercise(Options)


if __name__ == "__main__":
    Main()
