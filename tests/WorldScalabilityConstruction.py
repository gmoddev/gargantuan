# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Measure real Groundwork construction requests in a fresh-identity scene clone.

Run separately for preserved Classic/Hybrid baseline and candidate scenes, using
the corresponding --engine and --revision. This starts full game generation;
admit it through the native worker gate first. No canonical scene is changed.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import shutil
import sys
import time


Prefix = "[WorldScalability:Construction]"
Columns = ["Phase", "Pair", "Case", "Kind", "X", "Y", "Z", "Accepted",
           "GameLogicalGrids", "WorldLogicalGrids", "FieldsMutated",
           "NativeFieldMutationSeconds", "ApplySeconds", "SaveAckSeconds",
           "RequestSeconds", "DeferredTurnSeconds", "TotalSeconds", "Message"]
NumericColumns = set(Columns[1:2] + Columns[4:7] + Columns[8:17])
Targets = [("Interior", 4, 20, 4), ("Edge", 0, 20, 4),
           ("Corner", 0, 20, 0), ("UpperCorner", 0, 32, 0)]
RequiredModules = {"RegionGenerationManager", "ConstructionAim", "Blocks", "WorldConfig",
                   "GameplayManager", "WorldManager"}

# This exact helper is shared by the retained Classic and Hybrid generators.
# Fail closed if an adapted scene changes it: do not substitute manual writes.
Helper = '''\tlocal function ApplyTo(Grid)
\t\tif Event.Kind == "Remove" then Grid:RemoveBlock(Cell)
\t\telse Grid:SetBlock(Cell, Event.Definition, Rotation) end
\tend'''
MeasuredHelper = '''\tlocal function ApplyTo(Grid)
\t\tlocal Measurement = Manager.ConstructionMeasurement
\t\tlocal Started = if Measurement then os.clock() else 0
\t\tif Event.Kind == "Remove" then Grid:RemoveBlock(Cell)
\t\telse Grid:SetBlock(Cell, Event.Definition, Rotation) end
\t\tif Measurement then
\t\t\tMeasurement.NativeSeconds += os.clock() - Started
\t\t\ttable.insert(Measurement.Fields, Grid)
\t\tend
\tend'''

Probe = r'''
local World=game:GetService("Workspace")
local Players=game:GetService("Players")
local Regions=require("@game/Server/Managers/RegionGenerationManager")
local Saves=require("@game/Server/Managers/RegionPersistenceManager")
local Construction=require("@game/Server/Managers/ConstructionManager")
local V=Vector3.new
local Active=nil
local OriginalRecord=Saves.Record
-- Preserve the original journal, polling cadence, validation and acknowledgement.
-- The callback boundary occurs only after the real save succeeds.
Saves.Record=function(Event,Apply)
    local Measurement=Active
    if not Measurement then return OriginalRecord(Event,Apply) end
    local Started=os.clock()
    local Accepted,Message=OriginalRecord(Event,function(Canonical)
        Measurement.SaveAckSeconds=os.clock()-Started
        local Before=os.clock()
        Apply(Canonical)
        Measurement.ApplySeconds=os.clock()-Before
    end)
    return Accepted,Message
end
local function Clean(Value)
    return (string.gsub(tostring(Value),"[\t\r\n]"," "))
end
local function WorldGrids()
    local Count=0
    for _,Item in World:GetDescendants() do if Item:IsA("BlockGrid") then Count+=1 end end
    return Count
end
local function RunRetainedServerEntry()
--[[RETAINED_SERVER_BOOTSTRAP]]
end
RunRetainedServerEntry()
assert(World:GetAttribute("GroundworkReady"),"Retained server bootstrap did not become ready: "..tostring(World:GetAttribute("GroundworkStatus")))
assert(World:GetAttribute("GroundworkProfile")=="Mixed" and World:GetAttribute("GroundworkSeed")=="groundwork",
    "Fixed matched targets require the retained Mixed/groundwork workload")
-- Y20 stays in populated render page Y[0,32), unlike a floating block in an
-- otherwise empty upper page. Verify representative geometry is actually there.
local Witnesses=if World:GetAttribute("GroundworkVariant")=="GH1 Hybrid" then
    {V(26,13,21),V(-14,18,20),V(31,12,-21)} else
    {V(4,11,4),V(-4,11,4),V(4,11,-4)}
for _,Cell in Witnesses do
    local Grid=Regions.GetGrid(Cell)
    assert(Grid and Grid.CellSize==2 and Grid:GetBlock(Cell),"Expected populated world page is missing")
    print("[WorldScalability:Construction] PAGE_WITNESS",Cell.X,Cell.Y,Cell.Z,Grid.Name)
end
if ExpectedGameGrids then
    local ActualGameGrids=#Regions.GetGrids()
    assert(ActualGameGrids==ExpectedGameGrids,"Generated game logical-grid count: expected "..ExpectedGameGrids..", got "..ActualGameGrids)
end
local Player=Players.LocalPlayer
assert(Player and Player.Character and Player.Character.RootPart,"Normal player assembly is unavailable")
print("[WorldScalability:Construction] SCENE",World:GetAttribute("GroundworkVersion"),
    World:GetAttribute("GroundworkSeed"),World:GetAttribute("GroundworkProfile"),#Regions.GetGrids(),WorldGrids())
local Failure=false
local function Edit(Phase,Pair,Case,Kind,Cell)
    local Grid=Regions.GetGrid(Cell)
    assert(Grid,"Target generation region is missing")
    if Kind=="Place" then assert(not Grid:GetBlock(Cell),"Matched target is occupied; do not alter the fixture to obtain a timing") end
    local Center=Grid:CellToWorld(Cell)
    Player.Character.Position=Center+V(0,4,8)
    Player.Character.Velocity=V(0,0,0)
    local Measurement={NativeSeconds=0,ApplySeconds=-1,SaveAckSeconds=-1,Fields={}}
    local GameCount,WorldCount=#Regions.GetGrids(),WorldGrids()
    Active=Measurement Regions.ConstructionMeasurement=Measurement
    local Started=os.clock()
    local Called,Accepted,Message=pcall(Construction.Request,Player,{Kind=Kind,X=Cell.X,Y=Cell.Y,Z=Cell.Z,
        Definition=if Kind=="Place" then "project:planks" else nil,Rotation=1})
    local RequestSeconds=os.clock()-Started
    Active=nil Regions.ConstructionMeasurement=nil
    local Before=os.clock()
    task.wait()
    local DeferredTurnSeconds=os.clock()-Before
    local TotalSeconds=os.clock()-Started
    if not Called then Message=Accepted Accepted=false end
    print("[WorldScalability:Construction] EDIT",Phase,Pair,Case,Kind,Cell.X,Cell.Y,Cell.Z,
        Accepted==true,GameCount,WorldCount,#Measurement.Fields,Measurement.NativeSeconds,
        Measurement.ApplySeconds,Measurement.SaveAckSeconds,RequestSeconds,DeferredTurnSeconds,TotalSeconds,Clean(Message))
    if Accepted then
        assert(Measurement.SaveAckSeconds>=0 and #Measurement.Fields>0,"Accepted request did not traverse acknowledged persistence and measured field helper")
        for Index,Field in Measurement.Fields do
            local Block=Field:GetBlock(Cell)
            assert((Kind=="Remove" and not Block) or (Kind=="Place" and Block and Block.Definition=="project:planks"
                and Block.Orientation.Front=="-X"),"Acknowledged edit did not reach every mutated field")
            print("[WorldScalability:Construction] FIELD",Phase,Pair,Case,Kind,Index,Clean(Field.Name),Field.CanQuery,Field.Visible)
        end
    else Failure=true end
    task.wait(.05)
    return Accepted==true
end
for Pair=1,WarmupPairs+MeasuredPairs do
    local Phase=if Pair<=WarmupPairs then "Warmup" else "Measured"
    local Number=if Phase=="Warmup" then Pair else Pair-WarmupPairs
    -- Rotate case order across pairs; each placement/removal is a matched pair.
    for Offset=0,#Targets-1 do
        local Target=Targets[(Pair+Offset-1)%#Targets+1]
        local Cell=V(Target[2],Target[3],Target[4])
        local Placed=Edit(Phase,Number,Target[1],"Place",Cell)
        if Placed then Edit(Phase,Number,Target[1],"Remove",Cell) end
    end
end
assert(not Failure,"Normal construction denied one or more requests; inspect EDIT rows")
print("[WorldScalability:Construction] PASS",MeasuredPairs*#Targets*2)
'''


def Digest(PathValue):
    Hasher = hashlib.sha256()
    with PathValue.open("rb") as Stream:
        for Chunk in iter(lambda: Stream.read(1024 * 1024), b""):
            Hasher.update(Chunk)
    return Hasher.hexdigest()


def Manifest(Root):
    return {File.relative_to(Root).as_posix(): Digest(File)
            for File in sorted(Root.rglob("*")) if File.is_file()}


def Distribution(Values):
    Values = sorted(Values)
    return {"Count": len(Values), "Minimum": Values[0], "P50": Values[math.ceil(.5*len(Values))-1],
            "P95": Values[math.ceil(.95*len(Values))-1], "P99": Values[math.ceil(.99*len(Values))-1],
            "Maximum": Values[-1]}


def CompareSources(Game, Sources):
    """Compare public GetScriptSource results to unambiguous disk module stems."""
    Disk = {}
    for File in sorted((Game / "Game").rglob("*.luau")):
        Disk.setdefault(File.stem, []).append(File)
    Modules = [Row for Row in Sources if Row["ClassName"] == "ModuleScript"]
    StructuralErrors = []
    for Name in sorted(RequiredModules):
        SceneCount = sum(Row["Name"] == Name for Row in Modules)
        DiskCount = len(Disk.get(Name, []))
        if SceneCount < 1 or DiskCount != 1:
            StructuralErrors.append(f"Required module {Name}: scene matches={SceneCount}, disk matches={DiskCount}; expected at least one authored instance and one disk source")
    Compared, Unchecked, Mismatches = [], [], []
    for Row in Modules:
        Files = Disk.get(Row["Name"], [])
        if len(Files) != 1:
            Unchecked.append(dict(Name=Row["Name"], Object=Row["Object"],
                Reason="No unique disk module stem", DiskMatches=[File.relative_to(Game).as_posix() for File in Files]))
            continue
        Scene = Row["Source"].replace("\r\n", "\n")
        Text = Files[0].read_bytes().decode("utf-8").replace("\r\n", "\n")
        Entry = dict(Name=Row["Name"], Object=Row["Object"], DiskPath=Files[0].relative_to(Game).as_posix(),
            AuthoredNormalizedSHA256=hashlib.sha256(Scene.encode()).hexdigest(),
            DiskNormalizedSHA256=hashlib.sha256(Text.encode()).hexdigest(), Matches=Scene == Text)
        Compared.append(Entry)
        if not Entry["Matches"]:
            Mismatches.append(Entry["Name"] + " (" + Entry["DiskPath"] + ")")
    return dict(SourceConsistent=not StructuralErrors and not Mismatches,
        StructuralErrors=StructuralErrors, Mismatches=Mismatches, Compared=Compared, Unchecked=Unchecked,
        Normalization="CRLF to LF only; no whitespace or content substitution")


def Entrypoints(Objects):
    """Resolve exact normal entry owners; never guess from a duplicate script name."""
    def One(Rows, Description):
        if len(Rows) != 1:
            raise RuntimeError(f"Expected exactly one {Description}; found {len(Rows)}")
        return Rows[0]
    Root = One([Row for Row in Objects if Row["ClassName"] == "DataModel"], "DataModel root")
    Server = One([Row for Row in Objects if Row["ClassName"] == "Folder" and
                  Row["Name"] == "Server" and Row.get("Parent") == Root["Id"]], "root Server folder")
    Application = One([Row for Row in Objects if Row["ClassName"] == "Folder" and
                       Row["Name"] == "Application" and Row.get("Parent") == Root["Id"]], "root Application folder")
    def Bootstrap(Parent, Description):
        return One([Row for Row in Objects if Row["ClassName"] == "Script" and
                    Row["Name"] == "Bootstrap" and Row.get("Parent") == Parent["Id"]], Description)
    return Server, Bootstrap(Server, "Server/Bootstrap Script"), Bootstrap(Application, "Application/Bootstrap Script")


def MakeProbe(ServerSource, Pairs, WarmupPairs, ExpectedGrids):
    Anchor = "--[[RETAINED_SERVER_BOOTSTRAP]]"
    if Probe.count(Anchor) != 1:
        raise RuntimeError("Retained server entry placeholder must occur exactly once")
    TargetSource = "{" + ",".join("{"+json.dumps(Name)+f",{X},{Y},{Z}"+"}" for Name,X,Y,Z in Targets) + "}"
    Expected = "nil" if ExpectedGrids is None else str(ExpectedGrids)
    return (f"local MeasuredPairs={Pairs}\nlocal WarmupPairs={WarmupPairs}\nlocal Targets={TargetSource}\nlocal ExpectedGameGrids={Expected}\n"
            + Probe.replace(Anchor, ServerSource, 1))


def Main():
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument("--game-root", type=Path, required=True, help="Already authored isolated/preserved game scene")
    Parser.add_argument("--engine", type=Path, required=True)
    Parser.add_argument("--revision", required=True, help="Declared Engine source revision; binary hash is independently retained")
    Parser.add_argument("--output", type=Path, required=True, help="New exclusive output directory")
    Parser.add_argument("--pairs", type=int, default=3)
    Parser.add_argument("--warmup-pairs", type=int, default=1)
    Parser.add_argument("--timeout", type=float, default=240)
    Parser.add_argument("--max-request-ms", type=float)
    Parser.add_argument("--max-deferred-turn-ms", type=float)
    Parser.add_argument("--max-total-ms", type=float)
    Parser.add_argument("--expected-game-grids", type=int, help="Fail before edits unless actual Regions.GetGrids count matches")
    Parser.add_argument("--allow-scene-source-mismatch", action="store_true",
        help="Explicit historical scene-only measurement; record source divergence and disqualify candidate acceptance")
    Args = Parser.parse_args()
    if not 1 <= Args.pairs <= 20 or not 0 <= Args.warmup_pairs <= 3 or not 30 <= Args.timeout <= 600:
        Parser.error("Bounds: pairs 1..20, warmup-pairs 0..3, timeout 30..600 seconds")
    if not re.fullmatch(r"[0-9a-f]{40}", Args.revision):
        Parser.error("--revision must be the full 40-character Engine source revision")
    Limits = {"RequestSeconds": Args.max_request_ms, "DeferredTurnSeconds": Args.max_deferred_turn_ms,
              "TotalSeconds": Args.max_total_ms}
    if any(Value is not None and (not math.isfinite(Value) or Value <= 0) for Value in Limits.values()):
        Parser.error("Latency limits must be finite positive milliseconds")
    if Args.expected_game_grids is not None and not 1 <= Args.expected_game_grids <= 256:
        Parser.error("--expected-game-grids must be between 1 and 256")
    Game = Args.game_root.resolve(strict=True)
    Engine = Args.engine.resolve(strict=True)
    Output = Args.output.resolve()
    if Output == Game or Output.is_relative_to(Game) or Game.is_relative_to(Output):
        Parser.error("--output must be separate from, and cannot contain, --game-root")
    SourceProject = Game / ".gargantuan"
    if not (SourceProject / "project.instance.json").is_file():
        Parser.error("--game-root must contain an authored .gargantuan/project.instance.json")
    sys.path.insert(0, str(Game / "Tools"))
    from EditorHost import EditorHost
    Output.mkdir(parents=True, exist_ok=False)
    Project = Output / "Project"
    Receipt = dict(Passed=False, Scope="Full generated game, ordinary server Construction.Request and actual durable save acknowledgement; headless next-turn observation, not GPU present/collision-ready latency.",
                   DeclaredEngineRevision=Args.revision, Engine=str(Engine), EngineSHA256=Digest(Engine),
                   RunnerSHA256=Digest(Path(__file__)), ProtocolHelperSHA256=Digest(Game / "Tools/EditorHost.py"),
                   GameRoot=str(Game), Targets=Targets,
                   Bounds=dict(Pairs=Args.pairs, WarmupPairs=Args.warmup_pairs, TimeoutSeconds=Args.timeout),
                   ExpectedGameGrids=Args.expected_game_grids, AllowSceneSourceMismatch=Args.allow_scene_source_mismatch,
                   CandidateAcceptanceEligible=False,
                   LimitsMilliseconds=Limits, Diagnostics=[], Rows=[], Errors=[])
    try:
        Receipt["InputSceneManifest"] = Manifest(SourceProject)
        Receipt["InputDiskSources"] = Manifest(Game / "Game")
        Receipt["InputExternalAssets"] = Manifest(Game / "Assets")
        OriginalIdentity = json.loads((SourceProject / "project.json").read_text())["ProjectId"]
        with EditorHost(Engine) as Host:
            Receipt["Handshake"] = Host.Call("Handshake")
            Host.Call("CreateProject", Destination=Project.as_posix(), Name="Construction latency isolated clone")
            Host.Call("SaveProject")
        CloneIdentity = json.loads((Project / ".gargantuan/project.json").read_text())["ProjectId"]
        if OriginalIdentity == CloneIdentity:
            raise RuntimeError("Clone did not receive a fresh project identity")
        Receipt["OriginalProjectId"], Receipt["CloneProjectId"] = OriginalIdentity, CloneIdentity
        # Copy only authoring scene/assets. Fresh project identity selects separate
        # persistent storage; no user saves or external world directories are copied.
        for Item in SourceProject.iterdir():
            if Item.name == "project.json":
                continue
            Target = Project / ".gargantuan" / Item.name
            if Item.is_dir():
                shutil.copytree(Item, Target, dirs_exist_ok=True)
            else:
                shutil.copy2(Item, Target)
        for Name in ("Game", "Assets", "Tools"):
            if (Game / Name).exists():
                shutil.copytree(Game / Name, Project / Name)
        Receipt["ClonedSceneManifest"] = Manifest(Project / ".gargantuan")
        with EditorHost(Engine) as Host:
            Host.Call("OpenProject", Root=Project.as_posix())
            Objects = Host.Call("GetSnapshot")["Snapshot"]["Objects"]
            Schema = {Row["Name"]: Row for Row in Host.Call("GetSchema")["Definitions"]
                      if Row["Kind"] == "Class" and Row["Namespace"] == "Engine"}
            Script = Schema["Script"]
            Server, ServerEntry, ApplicationEntry = Entrypoints(Objects)
            Sources = []
            for Row in Objects:
                if Row["ClassName"] in ("Script", "ModuleScript"):
                    Source = Host.Call("GetScriptSource", Object=Row["Id"])
                    Sources.append(dict(Name=Row["Name"], Object=Row["Id"], ClassName=Row["ClassName"],
                        Source=Source["Source"], SourceVersion=Source["SourceVersion"]))
            Receipt["AuthoredSourcesBefore"] = [dict(Name=Row["Name"], Object=Row["Object"],
                SHA256=hashlib.sha256(Row["Source"].encode()).hexdigest(), SourceVersion=Row["SourceVersion"])
                for Row in Sources]
            Retained = next(Row for Row in Sources if Row["Object"] == ServerEntry["Id"])
            Receipt["RetainedServerEntry"] = dict(Object=ServerEntry["Id"], Parent=Server["Id"],
                Path="Server/Bootstrap", SourceVersion=Retained["SourceVersion"],
                SHA256=hashlib.sha256(Retained["Source"].encode()).hexdigest(),
                Invocation="Exact authored source inside one local function; probe parent is original Server folder")
            (Output / "ServerBootstrap.Retained.luau").write_bytes(Retained["Source"].encode("utf-8"))
            Receipt["SourcePreflight"] = CompareSources(Game, Sources)
            Preflight = Receipt["SourcePreflight"]
            if Preflight["StructuralErrors"]:
                raise RuntimeError("Source preflight structure failed: " + "; ".join(Preflight["StructuralErrors"]))
            if Preflight["Mismatches"] and not Args.allow_scene_source_mismatch:
                raise RuntimeError("Authored scene differs from disk modules; reauthor the isolated scene before measuring: "
                    + "; ".join(Preflight["Mismatches"]))
            Receipt["MeasurementSourceMode"] = "MatchedAuthoredAndDiskSources" if Preflight["SourceConsistent"] else "HistoricalSceneOnlyDivergentDisk"
            Modules = [Row for Row in Objects if Row["Name"] == "RegionGenerationManager" and Row["ClassName"] == "ModuleScript"]
            if len(Modules) != 1:
                raise RuntimeError("Expected exactly one real RegionGenerationManager")
            Module = Modules[0]
            Current = next(Row for Row in Sources if Row["Object"] == Module["Id"])
            Before = Current["Source"].replace("\r\n", "\n")
            if Before.count(Helper) != 1:
                raise RuntimeError("Field helper instrumentation anchor differs; inspect adapted source rather than bypassing normal Apply")
            After = Before.replace(Helper, MeasuredHelper, 1)
            (Output / "RegionGenerationManager.Before.luau").write_text(Before, encoding="utf-8")
            (Output / "RegionGenerationManager.Measured.luau").write_text(After, encoding="utf-8")
            Receipt["DisabledScriptEntries"] = [dict(Object=Row["Id"], Parent=Row["Parent"], Name=Row["Name"])
                                                 for Row in (ServerEntry, ApplicationEntry)]
            Receipt["UnmodifiedScriptEntries"] = [dict(Object=Row["Id"], Parent=Row.get("Parent"), Name=Row["Name"])
                for Row in Objects if Row["ClassName"] == "Script" and Row["Id"] not in (ServerEntry["Id"], ApplicationEntry["Id"])]
            for Row in (ServerEntry, ApplicationEntry):
                Host.Call("SetProperty", Object=Row["Id"], Property="Enabled", Value=dict(Type="Bool", Value=False),
                    ClassSchemaId=Script["SchemaId"], ClassDefinitionVersion=Script["DefinitionVersion"],
                    DeclaringClassSchemaId=Script["SchemaId"], DeclaringDefinitionVersion=Script["DefinitionVersion"])
            Host.Call("SetScriptSource", Object=Module["Id"], Source=After, ExpectedSourceVersion=Current["SourceVersion"])
            Body = MakeProbe(Retained["Source"], Args.pairs, Args.warmup_pairs, Args.expected_game_grids)
            Receipt["ProbeSHA256"] = hashlib.sha256(Body.encode()).hexdigest()
            (Output / "Probe.luau").write_bytes(Body.encode("utf-8"))
            Host.Call("CreateInstance", ClassSchemaId=Script["SchemaId"], DefinitionVersion=Script["DefinitionVersion"],
                Parent=Server["Id"], Name="WorldScalabilityConstruction", InitialSource=Body,
                InitialProperties=[dict(DeclaringClassSchemaId=Script["SchemaId"], DeclaringDefinitionVersion=Script["DefinitionVersion"],
                    Property="RunContext", Value=dict(Type="EnumItem", Enum="RunContext", Value="Server"))])
            Host.Call("SaveProject")
            Receipt["MeasuredSceneManifest"] = Manifest(Project / ".gargantuan")
            Receipt["InstrumentationHashes"] = {Name: Digest(Output / Name) for Name in
                ("RegionGenerationManager.Before.luau", "RegionGenerationManager.Measured.luau", "Probe.luau")}
            Started = time.monotonic()
            Launch = Host.Call("StartPlaySession", PersistenceMode="Persistent")
            Session = Launch["PlaySessionId"]
            Receipt["Diagnostics"].extend(Launch.get("Diagnostics", []))
            try:
                while time.monotonic() - Started < Args.timeout:
                    Packet = Host.Call("PollPlayDiagnostics", PlaySessionId=Session)
                    Receipt["Diagnostics"].extend(Packet.get("Diagnostics", []))
                    for Row in Packet.get("Diagnostics", []):
                        if Prefix in Row.get("Message", ""):
                            print(Row["Message"], flush=True)
                    if any(Prefix+" PASS" in Row.get("Message", "") or Row.get("Severity") == "Error" for Row in Receipt["Diagnostics"]):
                        break
                    time.sleep(.05)
            finally:
                Stop = Host.Call("StopPlaySession", PlaySessionId=Session)
                Receipt["Diagnostics"].extend(Stop.get("Diagnostics", []))
                Receipt["ElapsedSeconds"] = time.monotonic() - Started
        for Diagnostic in Receipt["Diagnostics"]:
            Message = Diagnostic.get("Message", "")
            Marker = Prefix + " EDIT\t"
            if Marker not in Message:
                continue
            Values = Message.split(Marker, 1)[1].split("\t")
            if len(Values) != len(Columns):
                raise RuntimeError("Malformed measurement row; inspect retained diagnostics")
            Row = dict(zip(Columns, Values))
            for Name in NumericColumns:
                Row[Name] = float(Row[Name])
                if not math.isfinite(Row[Name]):
                    raise RuntimeError("Non-finite measurement")
            Row["Accepted"] = Row["Accepted"] == "true"
            Receipt["Rows"].append(Row)
        Measured = [Row for Row in Receipt["Rows"] if Row["Phase"] == "Measured"]
        Receipt["DistributionsSeconds"] = {}
        for Case, *_ in Targets:
            for Kind in ("Place", "Remove"):
                Group = [Row for Row in Measured if Row["Case"] == Case and Row["Kind"] == Kind and Row["Accepted"]]
                if len(Group) != Args.pairs:
                    Receipt["Errors"].append(f"Incomplete accepted matched distribution: {Case}/{Kind}")
                if Group:
                    Receipt["DistributionsSeconds"][Case+"/"+Kind] = {Name: Distribution([Row[Name] for Row in Group])
                        for Name in ("NativeFieldMutationSeconds", "ApplySeconds", "SaveAckSeconds", "RequestSeconds", "DeferredTurnSeconds", "TotalSeconds")}
        for Row in Measured:
            for Name, Limit in Limits.items():
                if Limit is not None and Row[Name]*1000 > Limit:
                    Receipt["Errors"].append(f"{Row['Case']}/{Row['Kind']} pair {Row['Pair']}: {Name} exceeds declared {Limit} ms limit")
        if any(not Row["Accepted"] for Row in Receipt["Rows"]):
            Receipt["Errors"].append("A normal request was denied; denial reasons are retained per edit")
        if any(Row.get("Severity") == "Error" for Row in Receipt["Diagnostics"]):
            Receipt["Errors"].append("Runtime error in retained diagnostics")
        if not any(Prefix+" PASS" in Row.get("Message", "") for Row in Receipt["Diagnostics"]):
            Receipt["Errors"].append("Probe did not complete within its deadline")
        Receipt["InputSceneUnchanged"] = Receipt["InputSceneManifest"] == Manifest(SourceProject)
        Receipt["InputDiskSourcesUnchanged"] = Receipt["InputDiskSources"] == Manifest(Game / "Game")
        Receipt["EngineUnchanged"] = Receipt["EngineSHA256"] == Digest(Engine)
        if not Receipt["InputSceneUnchanged"] or not Receipt["InputDiskSourcesUnchanged"] or not Receipt["EngineUnchanged"]:
            Receipt["Errors"].append("Input scene, disk sources or Engine changed during the run; comparison is not qualified")
        Receipt["Passed"] = not Receipt["Errors"]
        Receipt["CandidateAcceptanceEligible"] = Receipt["Passed"] and Receipt["SourcePreflight"]["SourceConsistent"]
    except Exception as Error:
        Receipt["Errors"].append(f"{type(Error).__name__}: {Error}")
    finally:
        (Output / "Receipt.json").write_text(json.dumps(Receipt, indent=2), encoding="utf-8")
    if not Receipt["Passed"]:
        raise SystemExit("Construction qualification failed; see " + str(Output / "Receipt.json"))
    print("Construction qualification receipt: " + str(Output / "Receipt.json"), flush=True)


if __name__ == "__main__":
    Main()
