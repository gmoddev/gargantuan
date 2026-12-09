"""Replay the actual pinned Windows build graph into isolated outputs.

Recompiles every Engine/core translation unit, not an ABI-unsafe changed-object
overlay. Reuses only immutable third-party build products and generated build
configuration from the declared base. Never edits the base workspace/build.
Run on the admitted worker, with a task-owned source tree and output directory.
"""
from pathlib import Path
import argparse
import concurrent.futures
import ctypes
import hashlib
import json
import os
import re
import shutil
import subprocess
import time

BindingHarness='BuildNative.py'
BindingRoles={'SandboxRoot': 'Directory', 'Python': 'Tool', 'LeaseTool': 'Tool', 'Ninja': 'Tool', 'Glslc': 'Tool'}

def ReadMachineBinding(File, ExpectedSHA256):
    File=Path(File).absolute()
    for Part in (File,*File.parents):
        Info=Part.lstat()
        if Part.is_symlink() or getattr(Info,'st_file_attributes',0)&0x400:
            raise RuntimeError('[Renderer:MachineBinding] Redirected binding input refused')
    if not File.is_file() or File.stat().st_size>1024*1024:
        raise RuntimeError('[Renderer:MachineBinding] Bounded regular binding required')
    Raw=File.read_bytes()
    if len(ExpectedSHA256)!=64 or any(Character not in '0123456789abcdef' for Character in ExpectedSHA256) or hashlib.sha256(Raw).hexdigest()!=ExpectedSHA256:
        raise RuntimeError('[Renderer:MachineBinding] Exact external binding digest required')
    Value=json.loads(Raw.decode('utf-8-sig'))
    if set(Value)!={'Schema','Harness','RootApproved','ReviewReason','OriginalProducerCommit','Roles'} or Value['Schema']!='Rendering6MachineBinding1' or Value['Harness']!=BindingHarness or Value['RootApproved'] is not True or not isinstance(Value['ReviewReason'],str) or not Value['ReviewReason'].strip():
        raise RuntimeError('[Renderer:MachineBinding] Explicit reviewed harness binding required')
    if not isinstance(Value['OriginalProducerCommit'],str) or len(Value['OriginalProducerCommit'])!=40 or any(Character not in '0123456789abcdef' for Character in Value['OriginalProducerCommit']) or set(Value['Roles'])!=set(BindingRoles):
        raise RuntimeError('[Renderer:MachineBinding] Exact source context and closed role set required')
    def Ordinary(Name,Directory):
        if not isinstance(Name,str):raise RuntimeError('[Renderer:MachineBinding] Explicit absolute role path required')
        Item=Path(Name)
        if not Item.is_absolute() or '..' in Item.parts:raise RuntimeError('[Renderer:MachineBinding] Noncanonical role path')
        for Part in (Item,*Item.parents):
            Info=Part.lstat()
            if Part.is_symlink() or getattr(Info,'st_file_attributes',0)&0x400:raise RuntimeError('[Renderer:MachineBinding] Redirected role path')
        if not (Item.is_dir() if Directory else Item.is_file()):raise RuntimeError('[Renderer:MachineBinding] Role path type differs')
        return Item
    for Role,Kind in BindingRoles.items():
        Pin=Value['Roles'][Role]
        if Kind=='Tool':
            if not isinstance(Pin,dict) or set(Pin)!={'Path','Sha256'} or not isinstance(Pin['Sha256'],str) or len(Pin['Sha256'])!=64 or any(Character not in '0123456789abcdef' for Character in Pin['Sha256']):
                raise RuntimeError('[Renderer:MachineBinding] Exact declared tool path/hash required')
            Item=Ordinary(Pin['Path'],False)
            if Item.stat().st_size>1024**3:
                raise RuntimeError('[Renderer:MachineBinding] Tool byte bound')
            with Item.open('rb') as Stream:Actual=hashlib.file_digest(Stream,'sha256').hexdigest()
            if Actual!=Pin['Sha256']:raise RuntimeError('[Renderer:MachineBinding] Declared tool bytes differ')
        elif Kind=='Directories':
            if not isinstance(Pin,list) or not 1<=len(Pin)<=16:raise RuntimeError('[Renderer:MachineBinding] Explicit bounded project roots required')
            Items=[Ordinary(Name,True) for Name in Pin]
            if len(set(Items))!=len(Items) or any(Item==Path(Item.anchor) for Item in Items):raise RuntimeError('[Renderer:MachineBinding] Aliased or drive project root refused')
        else:
            Item=Ordinary(Pin,True)
            if Item==Path(Item.anchor):raise RuntimeError('[Renderer:MachineBinding] Drive root is not an owned role')
    return Value['Roles']


Parser = argparse.ArgumentParser()
Parser.add_argument("--source", required=True)
Parser.add_argument("--base-source", required=True)
Parser.add_argument("--base-build", required=True)
Parser.add_argument("--output", required=True)
Parser.add_argument("--chat-id", required=True)
Parser.add_argument("--jobs", type=int, default=4, choices=range(1, 5))
Parser.add_argument("--baseline", action="store_true")
Parser.add_argument("--showcases", action="store_true", help="Include creator persistence, asset-budget, packaging and saved-project workload targets")
Parser.add_argument("--machine-binding",type=Path,required=True)
Parser.add_argument("--machine-binding-sha256",required=True)
Args = Parser.parse_args()
Binding=ReadMachineBinding(Args.machine_binding,Args.machine_binding_sha256)
ctypes.windll.kernel32.SetErrorMode(0x8003)
Source, BaseSource, BaseBuild, Output = map(Path, [Args.source, Args.base_source, Args.base_build, Args.output])
for Owned in [Source, Output]:
    if not Owned.resolve().is_relative_to(Path(Binding["SandboxRoot"]).resolve()):
        raise RuntimeError("[Renderer:Build] Task-owned paths must remain inside the worker sandbox")
Python = Binding["Python"]["Path"]
Lease = subprocess.run([Python, Binding["LeaseTool"]["Path"], "status"], capture_output=True, check=True)
Owner = json.loads(Lease.stdout)
if Owner.get("State") != "Held" or Owner.get("ChatId") != Args.chat_id:
    raise RuntimeError("[Renderer:Build] This chat does not hold the heavy-worker lease")
Output.mkdir(parents=True, exist_ok=True)
Objects = Output / "Objects"
Objects.mkdir(exist_ok=True)
VC = Path("C:/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/VC/Tools/MSVC/14.51.36231")
Kit = Path("C:/Program Files (x86)/Windows Kits/10")
Env = dict(os.environ, PYTHONIOENCODING="utf-8", SDL_ASSERT="abort", SDL_AUDIODRIVER="dummy")
Temporary = Output / "Temp"
Temporary.mkdir(exist_ok=True)
Env.update(TEMP=str(Temporary), TMP=str(Temporary))
Env["INCLUDE"] = str(VC / "include") + ";" + ";".join(str(Kit / "Include/10.0.26100.0" / Name) for Name in ["ucrt", "um", "shared", "winrt", "cppwinrt"])
Env["LIB"] = str(VC / "lib/x64") + ";" + ";".join(str(Kit / "Lib/10.0.26100.0" / Name / "x64") for Name in ["ucrt", "um"])
Env["PATH"] = str(VC / "bin/Hostx64/x64") + ";" + str(Kit / "bin/10.0.26100.0/x64") + ";C:/Windows/System32;" + str(Output) + ";" + Env.get("PATH", "")
Ninja = Binding["Ninja"]["Path"]
Rows = json.loads(subprocess.run([Ninja, "-C", str(BaseBuild), "-t", "compdb", "-x"], capture_output=True, check=True).stdout)
Normalize = lambda Value: str(Value).replace("\\", "/")
DigestCache = {}
def Digest(File):
    File = Path(File)
    Stat = File.stat()
    Key = (str(File.resolve()), Stat.st_size, Stat.st_mtime_ns)
    if Key not in DigestCache:
        DigestCache[Key] = hashlib.sha256(File.read_bytes()).hexdigest()
    return DigestCache[Key]
ReplaceSource = lambda Text: Text.replace(str(BaseSource).replace("/", "\\"), str(Source).replace("/", "\\")).replace(BaseSource.as_posix(), Source.as_posix())
Core = [Row for Row in Rows if Normalize(Row.get("output", "")).startswith("CMakeFiles/gargantuan_core.dir/") and Normalize(Row.get("file", "")).endswith(".cpp")]
if not Core:
    raise RuntimeError("[Renderer:Build] No production Engine translation units in the base graph")
Selected = []
Replacement = {}
for Row in Core:
    Relative = Path(Normalize(Row["file"])).relative_to(Path(BaseSource.as_posix()))
    if not (Source / Relative).is_file():
        raise RuntimeError("[Renderer:Build] Base graph source absent in frozen candidate: " + str(Relative))
    Selected.append((str(Relative), Row, Source / Relative))
if not Args.baseline:
    Selected.append(("src/render/Atmosphere.cpp", next(Row for Row in Core if Normalize(Row["file"]).endswith("src/render/Renderer.cpp")), Source / "src/render/Atmosphere.cpp"))

Targets = {
    "gargantuan.exe": "src/Main.cpp",
    "gargantuan_foundation_tests.exe": "tests/FoundationTests.cpp",
    "gargantuan_renderer_publication_tests.exe": "tests/RendererPublicationTests.cpp",
    "gargantuan_player_settings_tests.exe": "tests/PlayerSettingsTests.cpp",
    "gargantuan_player_graphics_overlay_tests.exe": "tests/PlayerGraphicsOverlayTests.cpp",
    "gargantuan_renderer_depth_tests.exe": "tests/RendererDepthTests.cpp",
}
if not Args.baseline:
    Targets.update({"gargantuan_gui_foundation_tests.exe": "tests/GuiFoundationTests.cpp", "gargantuan_reflection_probe_gpu_tests.exe": "tests/ReflectionProbeGpuTests.cpp", "gargantuan_ibl_gpu_tests.exe": "tests/ImageBasedLightingGpuTests.cpp", "gargantuan_shadow_foundation5_gpu_tests.exe": "tests/ShadowFoundation5GpuTests.cpp"})
    if Args.showcases:
        Targets.update({"gargantuan_gas_authoring_tests.exe": "tests/GasAuthoringTests.cpp",
            "gargantuan_asset_foundation_tests.exe": "tests/AssetFoundationTests.cpp", "gargantuan_packaging_tests.exe": "tests/PackagingTests.cpp"})
TargetNames = {}
HostGroups = ["gargantuan_runtime_host", "gargantuan_player_host", "gargantuan_server_host", "gargantuan_steamworks"]
if not Args.baseline:
    Targets.update({"GargantuanPlayer.exe": "src/player/PlayerMain.cpp", "GargantuanServer.exe": "src/server/ServerMain.cpp", "gargantuan-packager.exe": "tools/PackagerMain.cpp"})
    TargetNames.update({"GargantuanPlayer.exe": "gargantuan_player", "GargantuanServer.exe": "gargantuan_server", "gargantuan-packager.exe": "gargantuan_packager"})
    for Group in HostGroups:
        for Row in Rows:
            if Normalize(Row.get("output", "")).startswith("CMakeFiles/" + Group + ".dir/") and Normalize(Row.get("file", "")).endswith(".cpp"):
                Relative = Path(Normalize(Row["file"])).relative_to(Path(BaseSource.as_posix()))
                Selected.append((str(Relative), Row, Source / Relative))
Extras = {"gargantuan_rendering_foundation6_gpu_tests.exe": "tests/RenderingFoundation6Workload.cpp"}
if not Args.baseline:
    Extras.update({"gargantuan_atmosphere_gpu_tests.exe": "tests/AtmosphereGpuTests.cpp", "gargantuan_screen_occlusion_gpu_tests.exe": "tests/ScreenOcclusionGpuTests.cpp", "gargantuan_post_processing_gpu_tests.exe": "tests/PostProcessingGpuTests.cpp"})
    if Args.showcases: Extras["gargantuan_project_workload.exe"] = "tools/rendering-foundation6/ProjectWorkload.cpp"
LinkRows = {Name: next(Row for Row in Rows if Row.get("output") == Name) for Name in Targets}
for Name, File in Targets.items():
    for Row in Rows:
        if Normalize(Row.get("output", "")).startswith("CMakeFiles/" + TargetNames.get(Name, Name.removesuffix(".exe")) + ".dir/") and Normalize(Row.get("file", "")).endswith(".cpp"):
            Relative = Path(Normalize(Row["file"])).relative_to(Path(BaseSource.as_posix()))
            Selected.append((str(Relative), Row, Source / Relative))
Template = next(Row for Row in Rows if Normalize(Row.get("file", "")).endswith("tests/RendererDepthTests.cpp"))
for Name, File in Extras.items():
    Selected.append((File, Template, Source / File))

def Compile(Item):
    Name, Row, File = Item
    Key = hashlib.sha256((Name + Row["output"]).encode()).hexdigest()[:16]
    Object = Objects / (Key + ".obj")
    Command = ReplaceSource(Row["command"])
    if Args.showcases and Name == "tests/PackagingTests.cpp":
        # This replay owns a separate distribution; never test an unrelated
        # baseline distribution through the original graph's absolute macros.
        for Key, Value in {"GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT": (Output / "RuntimeDistribution").as_posix(),
                           "GARGANTUAN_SERVER_RUNTIME_DISTRIBUTION_ROOT": (Output / "ServerRuntimeDistribution").as_posix(),
                           "GARGANTUAN_PACKAGE_BUILD_ROOT": Output.as_posix()}.items():
            Command = re.sub(r"(?<!\S)[-/]D" + Key + r"=\S+", "", Command)
            Command += " -D" + Key + '=\\"' + Value + '\\"'
    Input = re.search(r'(?<= -c )("[^"]+"|\S+)', Command)
    if not Input:
        raise RuntimeError("[Renderer:Build] Unrecognized compile command input")
    # CMake uses different slash spelling in `file` and `command`. Compare
    # paths, then replace the actual command token only for a cloned source.
    if Path(Input.group(1).strip('"')).resolve() != File.resolve():
        Command = Command[:Input.start(1)] + str(File) + Command[Input.end(1):]
    Command = re.sub(r" /Fo\S+", lambda _: " /Fo" + str(Object), Command)
    Command = re.sub(r" /Fd\S+", "", Command)
    Dependencies = Objects / (Key + ".deps.json")
    Command += " /sourceDependencies " + str(Dependencies)
    Stamp = Objects / (Key + ".stamp.json")
    CommandHash = hashlib.sha256(Command.encode()).hexdigest()
    if Stamp.exists() and Object.exists():
        Previous = json.loads(Stamp.read_text())
        if Previous["Command"] == CommandHash and all(Path(P).is_file() and Digest(P) == Hash for P, Hash in Previous["Inputs"].items()):
            return dict(Source=Name, Object=str(Object), Exit=0, Cached=True)
    Started = time.monotonic()
    with (Objects / (Key + ".log")).open("wb") as Log:
        Result = subprocess.run(Command, cwd=BaseBuild, env=Env, stdout=Log, stderr=subprocess.STDOUT, timeout=240, creationflags=subprocess.CREATE_NO_WINDOW)
    if Result.returncode == 0:
        Data = json.loads(Dependencies.read_text(encoding="utf-8-sig"))["Data"]
        if Path(Data["Source"]).resolve() != File.resolve():
            raise RuntimeError("[Renderer:Build] Compiler consumed a different source: " + Name)
        Includes = Data["Includes"]
        Stamp.write_text(json.dumps(dict(Command=CommandHash, Inputs={str(P): Digest(P) for P in [File, *map(Path, Includes)]})))
    return dict(Source=Name, Object=str(Object), Exit=Result.returncode, Cached=False, Seconds=time.monotonic() - Started, Log=str(Objects / (Key + ".log")))

Started = time.monotonic()
with concurrent.futures.ThreadPoolExecutor(max_workers=Args.jobs) as Pool:
    Compiled = list(Pool.map(Compile, Selected))
(Output / "Compile.json").write_text(json.dumps(Compiled, indent=2))
if any(Row["Exit"] for Row in Compiled):
    for Row in Compiled:
        if Row["Exit"]:
            print(Row["Source"], Path(Row["Log"]).read_text(errors="replace")[-4000:], flush=True)
    raise SystemExit(1)
BySource = {}
for Item, Result in zip(Selected, Compiled):
    Name, Row, File = Item
    BySource[Normalize(File)] = Result["Object"]
    if Name != "src/render/Atmosphere.cpp" and Name not in Extras.values():
        Replacement[Normalize(Row["output"])] = Result["Object"]
NewCore = [] if Args.baseline else [BySource[Normalize(Source / "src/render/Atmosphere.cpp")]]
HostLibraries = {}
if not Args.baseline:
    for Group in HostGroups:
        Members = [Result["Object"] for Item, Result in zip(Selected, Compiled) if Normalize(Item[1]["output"]).startswith("CMakeFiles/" + Group + ".dir/")]
        if Members:
            HostLibraries[Group + ".lib"] = " ".join(Members)
Links = []
for Name in [*Targets, *Extras]:
    Row = LinkRows[Name] if Name in Targets else LinkRows["gargantuan_renderer_depth_tests.exe"]
    # Strip all CMake post-link deployment commands. They belong to the base
    # build and must never execute or become arguments to this isolated link.
    Command = Row["command"].split(" -- ", 1)[1].split(" && ", 1)[0]
    Linker, Options = Command.split(" ", 1)
    UsesCore = "gargantuan_core.dir" in Options
    if Name in Extras:
        OriginalObject = Normalize(Template["output"])
        CommandObject = BySource[Normalize(Source / Extras[Name])]
        Options = Options.replace(OriginalObject.replace("/", "\\"), CommandObject).replace(OriginalObject, CommandObject)
    for Old, New in Replacement.items():
        Options = Options.replace(Old.replace("/", "\\"), New).replace(Old, New)
    for Library, Members in HostLibraries.items():
        Options = Options.replace(str(BaseBuild / Library), Members).replace((BaseBuild / Library).as_posix(), Members).replace(Library, Members)
    if UsesCore:
        Options += " " + " ".join(NewCore)
    for Flag, File in [("out", Output / Name), ("implib", Output / (Name + ".lib")), ("pdb", Output / (Name + ".pdb"))]:
        Options = re.sub("/" + Flag + r":\S+", lambda _: "/" + Flag + ":" + str(File), Options)
    Response = Output / (Name + ".rsp")
    Response.write_text(Options)
    LinkInputs = {}
    for Match in re.finditer(r'"([^"]+\.(?:obj|lib))"|([^\s"]+\.(?:obj|lib))', Options, re.IGNORECASE):
        File = Path(Match.group(1) or Match.group(2))
        if not File.is_absolute(): File = BaseBuild / File
        if File.is_file(): LinkInputs[str(File)] = Digest(File)
    Signature = dict(Options=Options, Inputs=LinkInputs, Linker=Digest(Linker))
    LinkStamp = Output / (Name + ".link-inputs.json")
    if (Output / Name).is_file() and LinkStamp.exists() and json.loads(LinkStamp.read_text()) == Signature:
        Links.append(dict(Name=Name, Exit=0, Cached=True))
        print("[Renderer:Build] Reused", Name, flush=True)
        continue
    with (Output / (Name + ".link.log")).open("wb") as Log:
        Result = subprocess.run([Linker, "@" + str(Response)], cwd=BaseBuild, env=Env, stdout=Log, stderr=subprocess.STDOUT, timeout=120, creationflags=subprocess.CREATE_NO_WINDOW)
    Links.append(dict(Name=Name, Exit=Result.returncode))
    if Result.returncode:
        print((Output / (Name + ".link.log")).read_text(errors="replace")[-6000:], flush=True)
        raise SystemExit(Result.returncode)
    LinkStamp.write_text(json.dumps(Signature))
    print("[Renderer:Build] Linked", Name, flush=True)
for File in BaseBuild.glob("*.dll"):
    shutil.copy2(File, Output / File.name)
shutil.copytree(BaseBuild / "runtime", Output / "runtime", dirs_exist_ok=True)
shutil.copytree(Source / "assets/runtime", Output / "runtime", dirs_exist_ok=True)
Shaders = Output / "shaders"
Shaders.mkdir(exist_ok=True)
for Shader in sorted((Source / "assets/shaders").iterdir()):
    if Shader.suffix in [".vert", ".frag", ".comp"]:
        subprocess.run([Binding["Glslc"]["Path"], str(Shader), "-o", str(Shaders / (Shader.name + ".spv"))], check=True, env=Env, creationflags=subprocess.CREATE_NO_WINDOW)
Receipt = dict(Seconds=time.monotonic() - Started, Jobs=Args.jobs, FullCoreTranslationUnits=len(Core), NewCoreTranslationUnits=len(NewCore), Source=str(Source), BaseGraph=str(BaseBuild), Baseline=Args.baseline, Links=Links, BinarySha256={Name:Digest(Output / Name) for Name in [*Targets, *Extras]})
(Output / "BuildReceipt.json").write_text(json.dumps(Receipt, indent=2))
print(json.dumps(Receipt), flush=True)
