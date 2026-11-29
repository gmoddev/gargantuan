"""Plan, or explicitly execute, bounded trials of actual authored Groundwork scenes.

Default is preflight only. Each executed trial uses public EditorHost CreateProject,
SetScriptSource and Persistent Play in a new identity. Canonical inputs stay read-only.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys
import time

READY = re.compile(r"\[Groundwork:WorldV2\] Ready\s+(\d+)\s+(\d+)\s+(\d+)\s+(\d+)\s+([\d.eE+-]+)")
PATHS = {
    "WorldConfig": "Game/Shared/WorldV2/WorldConfig.luau",
    "Vegetation": "Game/Shared/WorldV2/Vegetation.luau",
    "Landscape": "Game/Shared/WorldV2/Landscape.luau",
    "RegionOverrides": "Game/Shared/RegionOverrides.luau",
    "RegionGenerationManager": "Game/Server/Managers/RegionGenerationManager.luau",
    "WorldManager": "Game/Server/Managers/WorldManager.luau",
    "NaturalTerrainManager": "Game/Server/Managers/NaturalTerrainManager.luau",
}


def Hash(Bytes):
    return hashlib.sha256(Bytes).hexdigest()


def ObjectKey(Value):
    # EditorHost identities are structured Slot/Generation values. Preserve the
    # complete identity when indexing a snapshot; a Slot-only key can alias a
    # retired object, and the raw dictionary itself is not hashable in Python.
    return json.dumps(Value, sort_keys=True, separators=(",", ":")) if isinstance(Value, dict) else Value


def Write(File, Value):
    File.write_text(json.dumps(Value, indent=2), encoding="utf-8")


def Git(Root, *Arguments):
    try:
        Result = subprocess.run(["git", "-C", str(Root), *Arguments], capture_output=True,
                                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    except FileNotFoundError:
        return None
    return Result.stdout.decode("utf-8", errors="replace").strip() if Result.returncode == 0 else None


def SceneSources(Scene):
    Sources = {}
    def Walk(Node, Prefix):
        Current = Prefix + [Node["Name"]]
        Value = Node.get("Properties", {}).get("Source", {}).get("String")
        if Value is not None:
            Sources["/".join(Current[1:])] = Value
        for Child in Node.get("Children", []):
            Walk(Child, Current)
    Walk(Scene, [])
    return Sources


def ObjectPath(File):
    Relative = File.removeprefix("Game/").removesuffix(".luau")
    return "ReplicatedStorage/Groundwork/Shared/" + Relative[7:] if Relative.startswith("Shared/") else Relative


def Prepare(Project, Kind, Size):
    Baseline = 256 if Kind == "Hybrid" else 384
    if Size not in ((256, 384, 512, 1024) if Kind == "Hybrid" else (384, 512, 1024)):
        raise ValueError("Unsupported explicit scale; shrinking a baseline is not this qualification")
    Radius, OldRadius = Size // 4, Baseline // 4
    SceneFile = Project / ".gargantuan/project.instance.json"
    SceneBytes = SceneFile.read_bytes()
    Authored = SceneSources(json.loads(SceneBytes))
    Sources, Edits, Changes = {}, [], []
    # Validate all authored runtime sources which have a corresponding Game file,
    # not just the modules changed by this scale adapter.
    for File in sorted((Project / "Game").rglob("*.luau")):
        Relative = File.relative_to(Project).as_posix()
        Target = ObjectPath(Relative)
        Source = File.read_text(encoding="utf-8")
        if Target in Authored and Authored[Target] != Source:
            raise ValueError(f"Authored/source mismatch: {Relative}; sourceSHA256={Hash(Source.encode())} "
                             f"authoredSHA256={Hash(Authored[Target].encode())}; author through supported builder first")
    for Name, Relative in PATHS.items():
        if Name == "NaturalTerrainManager" and Kind != "Hybrid":
            continue
        Source = (Project / Relative).read_text(encoding="utf-8")
        if Authored.get(ObjectPath(Relative)) != Source:
            raise ValueError(f"Authored/source mismatch: {Relative}; sourceSHA256={Hash(Source.encode())} "
                             f"authoredSHA256={Hash(Authored.get(ObjectPath(Relative), '').encode())}; author through supported builder first")
        Sources[Name] = Source
    if f"Radius = {OldRadius}, RegionSize = 32, CellSize = 2" not in Sources["WorldConfig"]:
        raise ValueError("Baseline radius, region size or cell size changed")
    if Sources["RegionGenerationManager"].count('NativeGrid.Name = "ConstructionWorld"') != 1:
        raise ValueError("Expected the actual one-grid acceptance generator")
    def Replace(Name, Old, New, Count=1):
        if Sources[Name].count(Old) != Count:
            raise ValueError(f"Scale anchor mismatch: {Name}: {Old!r}, expected {Count}")
        Sources[Name] = Sources[Name].replace(Old, New)
        Changes.append(dict(Module=Name, Anchor=Old, Replacement=New, Count=Count))
    if Kind == "Hybrid":
        Replace("NaturalTerrainManager", 'tostring(Receipt and Receipt.Status)',
                'tostring(Receipt and Receipt.Status).." Resource="..tostring(Receipt and Receipt.Resource).." Diagnostic="..tostring(Receipt and Receipt.Diagnostic)')
    if Size != Baseline:
        Replace("WorldConfig", f"Radius = {OldRadius},", f"Radius = {Radius},")
        Low, High, OldLow, OldHigh = -Radius // 32, Radius // 32 - 1, -OldRadius // 32, OldRadius // 32 - 1
        RegionCount = 2 if Kind == "Hybrid" else 3
        for Axis in ("RX", "RZ"):
            Replace("RegionGenerationManager", f"for {Axis} = {OldLow}, {OldHigh} do",
                    f"for {Axis} = {Low}, {High} do", RegionCount)
        Replace("RegionGenerationManager", f'"/{(Baseline // 64) ** 2}', f'"/{(Size // 64) ** 2}', 3)
        Replace("RegionOverrides", f"MinXZ = {-OldRadius},", f"MinXZ = {-Radius},")
        Replace("RegionOverrides", f"MaxXZ = {OldRadius - 1},", f"MaxXZ = {Radius - 1},")
        Replace("RegionOverrides", f"RX >= {OldLow} and RX <= {OldHigh} and RZ >= {OldLow} and RZ <= {OldHigh}",
                f"RX >= {Low} and RX <= {High} and RZ >= {Low} and RZ <= {High}")
        for Axis in ("TileX", "TileZ"):
            Replace("Vegetation", f"for {Axis} = {-OldRadius // 8 + 1}, {OldRadius // 8 - 2} do",
                    f"for {Axis} = {-Radius // 8 + 1}, {Radius // 8 - 2} do")
        Replace("WorldManager", f"{Baseline} m finite world", f"{Size} m finite world")
        # Recovery boundary is part of the finite scenario envelope, not locomotion policy.
        Replace("WorldManager", f"> {Baseline // 2 - 2}", f"> {Size // 2 - 2}", 2)
        if Kind == "Hybrid":
            for Axis in ("X0", "Z0"):
                Replace("NaturalTerrainManager", f"for {Axis}=-128,112,16 do",
                        f"for {Axis}={-Size // 2},{Size // 2 - 16},16 do")
            Replace("NaturalTerrainManager", "(Z0+144)/256*0.7", f"(Z0+{Size // 2 + 16})/{Size}*0.7")
        else:
            # Keep original globally anchored mineral/cave lattice, spacing and margins.
            for Axis in ("X", "Z"):
                Replace("Landscape", f"for {Axis} = -88, 88, 8 do", f"for {Axis} = {-Radius + 8}, {Radius - 8}, 8 do")
                Cave = ((Radius - 24) // 24) * 24
                Replace("Landscape", f"for {Axis} = -72, 72, 24 do", f"for {Axis} = {-Cave}, {Cave}, 24 do")
            # Obsolete halo accounting is still evaluated before its result is reset.
            # Extend its bounds coherently without introducing any halo writes.
            Replace("RegionGenerationManager", "X > -96", f"X > {-Radius}")
            Replace("RegionGenerationManager", "X < 95", f"X < {Radius - 1}")
            Replace("RegionGenerationManager", "Z > -96", f"Z > {-Radius}")
            Replace("RegionGenerationManager", "Z < 95", f"Z < {Radius - 1}")
            Replace("RegionGenerationManager", "math.max(-96,", f"math.max({-Radius},", 2)
            Replace("RegionGenerationManager", "math.min(96,", f"math.min({Radius},", 2)
    for Name, Source in Sources.items():
        Before = Authored[ObjectPath(PATHS[Name])]
        if Source != Before:
            Edits.append(dict(Module=Name, Path=ObjectPath(PATHS[Name]), BeforeSHA256=Hash(Before.encode()),
                              AfterSHA256=Hash(Source.encode()), Source=Source,
                              Anchors=[Row for Row in Changes if Row["Module"] == Name]))
    return dict(Kind=Kind, SizeMetres=Size, BaselineMetres=Baseline, ExpectedRegions=(Size // 64) ** 2,
                ExpectedColumns=(Size // 2) ** 2, SourceSceneSHA256=Hash(SceneBytes), SourceEdits=Edits,
                SourceModules={Name: Hash(Source.encode()) for Name, Source in Authored.items()},
                Scenario="Original baseline" if Size == Baseline else
                "Extended terrain/vegetation/mineral/cave envelopes; original finite four-settlement policy. Settlement density is not constant.")


def Classify(Diagnostics, Plan):
    Text = "\n".join(Row.get("Message", "") for Row in Diagnostics)
    Resources = re.findall(r"Resource=([^\s]+)", Text)
    Resources = [Value for Value in Resources if Value not in ("nil", "None", "")]
    if Resources:
        return dict(Outcome="NativeResourceFailure", Resources=Resources)
    AdmissionMarkers = ("[BlockGrid:Admission] Provider capacity denied", "[BlockGrid:Replica] Collision capacity denied",
                        "[BlockGrid:Admission] Reason=")
    Admission = next((Row.get("Message", "") for Row in Diagnostics
                      if any(Marker in Row.get("Message", "") for Marker in AdmissionMarkers)), None)
    if Admission:
        return dict(Outcome="NativeSpatialAdmissionFailure", AdmissionMessage=Admission,
                    Note="Explicit native admission denial; only a recorded diagnostic Reason attributes its guard.")
    if "exceeds the native occupied-cell budget" in Text:
        return dict(Outcome="ScenarioBudgetDenial", Resource="GroundworkOccupiedCellUpperBound",
                    Note="Game preflight estimate, not a native allocator denial")
    if any(Row.get("Severity", "").lower() == "error" or "[Groundwork:Bootstrap]" in Row.get("Message", "") for Row in Diagnostics):
        return dict(Outcome="NativeGameplayFailure", Resource=None)
    Match = READY.search(Text)
    if Match:
        Observed = dict(Regions=int(Match[1]), Columns=int(Match[2]), Trees=int(Match[3]), Houses=int(Match[4]),
                        ScriptGenerationAndCollisionSeconds=float(Match[5]))
        Valid = Observed["Regions"] == Plan["ExpectedRegions"] and Observed["Columns"] == Plan["ExpectedColumns"]
        return dict(Outcome="NativeReady" if Valid else "ReadinessExtentMismatch", Observed=Observed)
    return None


def Worker(ConfigFile):
    Config = json.loads(ConfigFile.read_text())
    Root, Directory, Engine = (Path(Config[Key]) for Key in ("Project", "Directory", "Engine"))
    Plan = Config["Plan"]
    sys.path.insert(0, str(Root / "Tools"))
    from EditorHost import EditorHost
    Receipt = dict(Outcome="HarnessFailure", Diagnostics=[], SourceMutations=[], StopCompleted=False)
    Session, Started = None, time.monotonic()
    Clone = Directory / "Project"
    try:
        if Hash(Engine.read_bytes()) != Config["EngineSHA256"]:
            raise ValueError("Engine executable changed after manifest capture")
        with EditorHost(Engine) as Host:
            Write(Directory / "Progress.json", dict(Phase="CreateProject", EnginePid=Host.Process.pid))
            Host.Call("CreateProject", Destination=Clone.as_posix(), Name="Groundwork isolated scale measurement")
            Identity = json.loads((Clone / ".gargantuan/project.json").read_text())["ProjectId"]
            Original = json.loads((Root / ".gargantuan/project.json").read_text())["ProjectId"]
            if Identity == Original:
                raise ValueError("Public CreateProject reused the source identity")
            Receipt["FreshProjectId"] = Identity
            for Source in (Root / ".gargantuan").iterdir():
                if Source.name == "project.json":
                    continue
                Destination = Clone / ".gargantuan" / Source.name
                if Source.is_dir():
                    shutil.copytree(Source, Destination, dirs_exist_ok=True)
                else:
                    shutil.copy2(Source, Destination)
            for Relative, Expected in Config["SourceProjectFiles"].items():
                if Relative != ".gargantuan/project.json" and Hash((Clone / Relative).read_bytes()) != Expected:
                    raise ValueError("Cloned input changed after manifest capture: " + Relative)
            Host.Call("OpenProject", Root=Clone.as_posix())
            Objects = Host.Call("GetSnapshot")["Snapshot"]["Objects"]
            ById = {ObjectKey(Row["Id"]): Row for Row in Objects}
            def PathOf(Row):
                Parts = []
                while ObjectKey(Row.get("Parent")) in ById:
                    Parts.append(Row["Name"])
                    Row = ById[ObjectKey(Row["Parent"])]
                return "/".join(reversed(Parts))
            ByPath = {PathOf(Row): Row for Row in Objects}
            for Edit in Plan["SourceEdits"]:
                Object = ByPath[Edit["Path"]]["Id"]
                Current = Host.Call("GetScriptSource", Object=Object)
                if Hash(Current["Source"].encode()) != Edit["BeforeSHA256"]:
                    raise ValueError("Live source differs from preflight: " + Edit["Path"])
                Host.Call("SetScriptSource", Object=Object, Source=Edit["Source"], ExpectedSourceVersion=Current["SourceVersion"])
                Verified = Host.Call("GetScriptSource", Object=Object)
                if Hash(Verified["Source"].encode()) != Edit["AfterSHA256"]:
                    raise ValueError("Public source readback mismatch")
                Receipt["SourceMutations"].append({Key: Value for Key, Value in Edit.items() if Key != "Source"})
            Entry = ByPath["Application/Bootstrap"]["Id"]
            Script = next(Row for Row in Host.Call("GetSchema")["Definitions"] if
                          Row["Kind"] == "Class" and Row["Namespace"] == "Engine" and Row["Name"] == "Script")
            Host.Call("SetProperty", Object=Entry, Property="Enabled", Value=dict(Type="Bool", Value=False),
                      ClassSchemaId=Script["SchemaId"], ClassDefinitionVersion=Script["DefinitionVersion"],
                      DeclaringClassSchemaId=Script["SchemaId"], DeclaringDefinitionVersion=Script["DefinitionVersion"])
            Receipt["ApplicationEntryDisabled"] = True
            Host.Call("SaveProject")
            Receipt["ClonedSceneSHA256"] = Hash((Clone / ".gargantuan/project.instance.json").read_bytes())
            PlayStarted = time.monotonic()
            Write(Directory / "Progress.json", dict(Phase="NativePlay", EnginePid=Host.Process.pid))
            try:
                Launch = Host.Call("StartPlaySession", PersistenceMode="Persistent")
                Session = Launch["PlaySessionId"]
                Receipt["Diagnostics"].extend(Launch.get("Diagnostics", []))
                while True:
                    Receipt["Diagnostics"].extend(Host.Call("PollPlayDiagnostics", PlaySessionId=Session).get("Diagnostics", []))
                    Decision = Classify(Receipt["Diagnostics"], Plan)
                    if Decision:
                        Receipt.update(Decision)
                        break
                    if time.monotonic() - PlayStarted >= Config["Timeout"]:
                        Receipt["Outcome"] = "NativeReadinessTimeout"
                        break
                    Write(Directory / "Diagnostics.json", Receipt["Diagnostics"])
                    time.sleep(0.1)
            finally:
                Receipt["PlayWallSeconds"] = time.monotonic() - PlayStarted
                if Session is not None:
                    Stop = Host.Call("StopPlaySession", PlaySessionId=Session)
                    Receipt["Diagnostics"].extend(Stop.get("Diagnostics", []))
                    Receipt["StopCompleted"] = True
        Receipt["HostExitCode"] = Host.Process.returncode
        FinalDecision = Classify(Receipt["Diagnostics"], Plan)
        if FinalDecision and (Receipt["Outcome"] == "NativeReady" or FinalDecision["Outcome"] != "NativeReady"):
            Receipt.update(FinalDecision)
        if Host.Process.returncode != 0:
            Receipt["Outcome"] = "NativeHostFailure"
    except Exception as Error:
        Receipt.update(PriorNativeOutcome=Receipt["Outcome"], Outcome="HarnessFailure", Failure=f"{type(Error).__name__}: {Error}")
    Receipt["TrialWallSeconds"] = time.monotonic() - Started
    Write(Directory / "Receipt.json", Receipt)


def Execute(Config, TotalBudget):
    Directory, Engine = Path(Config["Directory"]), Path(Config["Engine"])
    ConfigFile = Directory / "Trial.json"
    Write(ConfigFile, Config)
    try:
        import psutil
    except ImportError:
        psutil = None
    Started, Peak, Samples, EnginePids = time.monotonic(), 0, 0, set()
    with (Directory / "Harness.log").open("wb") as Log:
        Process = subprocess.Popen([sys.executable, str(Path(__file__).resolve()), "--worker-config", str(ConfigFile)],
                                   stdout=Log, stderr=Log, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
                                   start_new_session=os.name != "nt")
        TimedOut = False
        while Process.poll() is None:
            if psutil:
                try:
                    Memory = 0
                    for Child in psutil.Process(Process.pid).children(recursive=True):
                        try:
                            if Path(Child.exe()).resolve() == Engine:
                                EnginePids.add(Child.pid)
                                Memory += Child.memory_info().rss
                        except (psutil.Error, OSError):
                            pass
                    if Memory:
                        Peak, Samples = max(Peak, Memory), Samples + 1
                except psutil.Error:
                    pass
            if time.monotonic() - Started > TotalBudget:
                TimedOut = True
                if os.name == "nt":
                    TaskKill = str(Path(os.environ.get("SystemRoot", "C:/Windows")) / "System32/taskkill.exe")
                    subprocess.run([TaskKill, "/PID", str(Process.pid), "/T", "/F"], stdout=Log, stderr=Log,
                                   creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0), timeout=10)
                else:
                    # This fresh session contains only our worker and its children;
                    # cleanup does not depend on the optional RSS sampler.
                    try:
                        os.killpg(Process.pid, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
                if Process.poll() is None:
                    Process.kill()
                break
            time.sleep(0.1)
        Process.wait(timeout=10)
    File = Directory / "Receipt.json"
    Receipt = json.loads(File.read_text()) if File.exists() else dict(Outcome="HarnessFailure", Failure="Worker produced no receipt")
    if TimedOut:
        Receipt.update(Outcome="TrialTimeout", Failure="Bounded setup/play/stop wall budget exhausted; no resource cause inferred")
    Receipt.update(WorkerExitCode=Process.returncode, TotalWallSeconds=time.monotonic() - Started,
                   EnginePeakObservedRSSBytes=Peak if Samples else None, EngineRSSSamples=Samples,
                   EnginePids=sorted(EnginePids), RSSScope="Sum of sampled owned processes matching exact engine executable; excludes harness. 100ms samples, not an OS high-water mark.",
                   RSSUnavailable=(None if Samples else "No matching owned engine process was sampled") if psutil else
                   "psutil is not installed; no memory measurement was fabricated")
    Write(File, Receipt)
    return Receipt


def Main():
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument("--worker-config", type=Path, help=argparse.SUPPRESS)
    Parser.add_argument("--project", type=Path)
    Parser.add_argument("--kind", choices=("Hybrid", "Classic"))
    Parser.add_argument("--output", type=Path)
    Parser.add_argument("--engine", type=Path)
    Parser.add_argument("--engine-revision", help="Exact executable source revision claimed by its build receipt")
    Parser.add_argument("--build-receipt", type=Path)
    Parser.add_argument("--sizes", type=int, nargs="+", help="Explicit metre widths; default only original256Hybrid/384Classic")
    Parser.add_argument("--timeout", type=float, default=360)
    Parser.add_argument("--setup-budget", type=float, default=90)
    Parser.add_argument("--execute", action="store_true", help="Actually launch native worlds; requires worker admission externally")
    Args = Parser.parse_args()
    if Args.worker_config:
        Worker(Args.worker_config)
        return
    if not Args.project or not Args.kind or not Args.output:
        Parser.error("--project, --kind and --output are required")
    if not 1 <= Args.timeout <= 600 or not 1 <= Args.setup_budget <= 180:
        Parser.error("Bound timeout to1..600s and setup-budget to1..180s")
    if Args.execute and (not Args.engine or not re.fullmatch(r"[0-9a-f]{40}", Args.engine_revision or "")):
        Parser.error("Execution requires --engine and exact40-character --engine-revision")
    Root, Output = Args.project.resolve(strict=True), Args.output.resolve()
    if Output == Root or Root in Output.parents:
        Parser.error("Output must be outside the read-only source project")
    Sizes = Args.sizes or [256 if Args.kind == "Hybrid" else 384]
    if Sizes != sorted(set(Sizes)):
        Parser.error("Sizes must be unique and increasing")
    Engine = Args.engine.resolve(strict=True) if Args.engine else None
    Output.mkdir(parents=True, exist_ok=False)
    Manifest = dict(Version=1, Executed=False, ExecutionRequested=Args.execute, Project=str(Root), SourceCommit=Git(Root, "rev-parse", "HEAD"),
                    SourceGitStatus=Git(Root, "status", "--porcelain"), HarnessSHA256=Hash(Path(__file__).read_bytes()),
                    EditorHostHelperSHA256=Hash((Root / "Tools/EditorHost.py").read_bytes()),
                    EngineExecutable=str(Engine) if Engine else None,
                    EngineExecutableSHA256=Hash(Engine.read_bytes()) if Engine else None,
                    EngineSourceRevisionClaim=Args.engine_revision,
                    BuildReceiptSHA256=Hash(Args.build_receipt.read_bytes()) if Args.build_receipt else None,
                    Provenance="Executable/source association is operator supplied; no attestation is inferred from a revision label.",
                    SourceProjectFiles={File.relative_to(Root).as_posix(): Hash(File.read_bytes())
                                        for File in sorted((Root / ".gargantuan").rglob("*")) if File.is_file()},
                    Profile="Mixed", Seed="groundwork", Plans=[], Results=[],
                    Scope="Native generation/collision-ready marker and sampledRSS only. No visual, edit-latency, save-replay, plateau or multiplayer claim.")
    for Size in Sizes:
        try:
            Manifest["Plans"].append(Prepare(Root, Args.kind, Size))
        except (ValueError, OSError, KeyError) as Error:
            Manifest["Results"].append(dict(SizeMetres=Size, Outcome="PreflightFailure", Failure=str(Error)))
    if Manifest["Results"]:
        Write(Output / "Manifest.json", Manifest)
        print(json.dumps(dict(Executed=False, Results=Manifest["Results"]), indent=2))
        return 2
    Plans = Manifest["Plans"]
    Write(Output / "Manifest.json", Manifest)
    for Plan in Plans:
        if not Args.execute:
            Manifest["Results"].append(dict(SizeMetres=Plan["SizeMetres"], Outcome="NotExecuted"))
            continue
        Directory = Output / str(Plan["SizeMetres"])
        Directory.mkdir()
        Manifest["Executed"] = True
        Config = dict(Project=str(Root), Directory=str(Directory), Engine=str(Engine), Plan=Plan, Timeout=Args.timeout,
                      EngineSHA256=Manifest["EngineExecutableSHA256"], SourceProjectFiles=Manifest["SourceProjectFiles"])
        Receipt = Execute(Config, Args.timeout + Args.setup_budget + 20)
        Manifest["Results"].append(dict(SizeMetres=Plan["SizeMetres"], **Receipt))
        Write(Output / "Manifest.json", Manifest)
        if Receipt["Outcome"] != "NativeReady":
            for Remaining in Plans[len(Manifest["Results"]):]:
                Manifest["Results"].append(dict(SizeMetres=Remaining["SizeMetres"], Outcome="NotExecutedAfterPriorFailure"))
            break
    Write(Output / "Manifest.json", Manifest)
    print(json.dumps(dict(Executed=Args.execute, Results=[dict(SizeMetres=Row["SizeMetres"], Outcome=Row["Outcome"]) for Row in Manifest["Results"]]), indent=2))


if __name__ == "__main__":
    sys.exit(Main())
