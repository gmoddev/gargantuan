"""Capture an isolated frozen Groundwork startup slice; never game acceptance.

Run on the Windows build worker only under the supervisor's worker lease.
The wrapper stages its own project, native runtime and fresh PlayData, patches
only its copied harness, and executes the existing public EditorHost workflow.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time


BindingHarness='CaptureGroundwork.py'
BindingRoles={'SandboxRoot': 'Directory', 'FrozenSourceRoot': 'Directory'}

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

FrozenHashes = {
    ".gargantuan/project.instance.json": "50ff1c444fc1aa7e43bee1bd514c4a1fdcfb76d0519fe0b5460874dd93f779ca",
    "Game/Shared/Infinite/Config.luau": "6a402db1794ed259b733db9ecc90f2bd761a0642ae3f9165f9f166088dcfefb4",
    "Tests/InfiniteNative.py": "5be822ed626708563cac95818c8c69174453143e0dd2b48cb6b3a2496e3ab96d",
    "Tools/EditorHost.py": "c5aa31592fda9ae3ecb29ccbf3efaf0cd31200d5ac3bdaf5412e96a89f2f465a",
}

ClientObserver = r'''
do
 local Reported=false
 game:GetService("RunService").PreRender:Connect(function()
  local W=game:GetService("Workspace")
  local Position=W:GetAttribute("Rendering6ViewPosition") local Target=W:GetAttribute("Rendering6ViewTarget")
  if Position and Target then
   local Camera=W.CurrentCamera
   Camera.CameraType=Enum.CameraType.Scriptable Camera.FieldOfView=70
   Camera.CFrame=CFrame.new(Position,Target)
   if not Reported then
    Reported=true local Actual=Camera.CFrame.Position
    print("[Renderer:GroundworkCapture]","CAMERA",Actual.X,Actual.Y,Actual.Z,Target.X,Target.Y,Target.Z,Camera.Yaw,Camera.Pitch,Camera.FieldOfView)
   end
  end
 end)
end
'''

ServerObserver = r'''
task.defer(function()
 local W=game:GetService("Workspace") local End=os.clock()+115
 while not W:GetAttribute("GroundworkReady") do
  assert(os.clock()<End,"Rendering6 safe-spawn deadline")
  assert(not W:GetAttribute("GroundworkLoadFailed"),tostring(W:GetAttribute("GroundworkStatus")))
  task.wait(.02)
 end
 local P=game:GetService("Players").LocalPlayer assert(P and P.Character,"Rendering6 actor unavailable")
 local Origin=P.Character.Position
 local Position=Origin+Vector3.new(0,12,24) local Target=Origin+Vector3.new(0,2,-32)
 local Lighting=game:GetService("Lighting") local Mode="RENDERING6_EFFECTS"
 local Settings={
  BloomEnabled=false,BloomIntensity=.08,BloomThreshold=1,BloomSpread=.7,
  ColorSaturation=1,ColorContrast=1,ColorBalance=Vector3.new(1,1,1),
  AutoExposureEnabled=false,AutoExposureKey=.18,AutoExposureMinimum=.25,AutoExposureMaximum=4,AutoExposureAdaptation=1.5,
  AtmosphereEnabled=false,AtmosphereDensity=1,AtmosphereRayleigh=1,AtmosphereMie=1,AtmosphereAnisotropy=.8,
  HeightFogDensity=0,HeightFogFalloff=.035,HeightFogBase=Origin.Y,
  AmbientOcclusionEnabled=false,AmbientOcclusionRadius=2,AmbientOcclusionStrength=1,AmbientOcclusionBias=.03,
  ContactShadowsEnabled=false,ContactShadowDistance=.6,ContactShadowStrength=1,
 }
 if Mode=="combined" then
  Settings.BloomEnabled=true Settings.AtmosphereEnabled=true Settings.HeightFogDensity=.0015
  Settings.AmbientOcclusionEnabled=true Settings.ContactShadowsEnabled=true Settings.AutoExposureEnabled=true
 end
 local Supported=0
 for Name,Value in Settings do
  local Ok=pcall(function() Lighting[Name]=Value end)
  if Ok then Supported+=1 else assert(Mode=="off","Rendering6 requested effect is unsupported: "..Name) end
 end
 if Mode=="combined" then
  assert(Lighting.BloomEnabled and Lighting.AtmosphereEnabled and Lighting.AmbientOcclusionEnabled and
   Lighting.ContactShadowsEnabled and Lighting.AutoExposureEnabled,"Rendering6 gameplay effects were not committed")
 end
 print("[Renderer:GroundworkCapture]","EFFECTS",Mode,Supported,W:GetAttribute("GroundworkSeed"),Origin.X,Origin.Y,Origin.Z)
 W:SetAttribute("Rendering6ViewPosition",Position) W:SetAttribute("Rendering6ViewTarget",Target)
end)
'''


def Hash(File: Path) -> str:
    Digest = hashlib.sha256()
    with File.open("rb") as Stream:
        for Block in iter(lambda: Stream.read(1024 * 1024), b""):
            Digest.update(Block)
    return Digest.hexdigest()


def Inventory(Root: Path, Files: list[Path], ByteLimit: int) -> dict[str, str]:
    if len(Files) > 8192 or sum(File.stat().st_size for File in Files) > ByteLimit:
        raise ValueError("[Renderer:GroundworkCapture] staging exceeds the bounded file/byte allowance")
    return {File.relative_to(Root).as_posix(): Hash(File) for File in sorted(Files)}


def WriteJson(PathValue: Path, Value: object) -> None:
    with PathValue.open("x", encoding="utf-8") as Stream:
        json.dump(Value, Stream, indent=2)
        Stream.write("\n")


def ReplaceOnce(Source: str, Old: str, New: str) -> str:
    if Source.count(Old) != 1:
        raise ValueError("[Renderer:GroundworkCapture] frozen harness boundary changed: " + Old[:120])
    return Source.replace(Old, New)


def PrepareHarness(Source: str, Effects: str) -> str:
    # The copied original harness keeps its 120s READY assertion, fresh storage,
    # native diagnostic error checks, persistence setup, Stop and owned cleanup.
    Start = "try:\n with EditorHost(A.engine,EvidenceDirectory=A.output) as H:"
    Hook = r'''
from collections import deque
Rendering6CaptureStates=deque(maxlen=128)
Rendering6CaptureCount=0
Rendering6OriginalCall=EditorHost.Call
def Rendering6Call(Self,Method,**Params):
 global Rendering6CaptureCount
 Result=Rendering6OriginalCall(Self,Method,**Params)
 if Method=='CaptureViewport':
  Rendering6CaptureCount+=1
  State=Rendering6OriginalCall(Self,'GetViewportPresentationState')
  Rendering6CaptureStates.append(dict(Ordinal=Rendering6CaptureCount,WallSeconds=time.time(),Width=Result.get('Width'),Height=Result.get('Height'),Mode=Result.get('Mode'),PlaySessionId=Result.get('PlaySessionId'),Presentation=State))
 return Result
EditorHost.Call=Rendering6Call
'''
    Source = ReplaceOnce(Source, Start, "Probe=" + repr(ServerObserver.replace("RENDERING6_EFFECTS", Effects)) + "+'\\n'+Probe\n" + Hook + "\n" + Start)
    Save = "   H.Call('SaveProject')"
    Inject = "\n".join([
        "   Rendering6Root=next(R['Id']for R in Rows if R['ClassName']=='DataModel')",
        "   Rendering6Client=next(R['Id']for R in Rows if R['Name']=='Client'and R.get('Parent')==Rendering6Root)",
        "   Rendering6Entry=next(R['Id']for R in Rows if R['Name']=='Bootstrap'and R.get('Parent')==Rendering6Client)",
        "   Rendering6Source=H.Call('GetScriptSource',Object=Rendering6Entry)",
        "   H.Call('SetScriptSource',Object=Rendering6Entry,ExpectedSourceVersion=Rendering6Source['SourceVersion'],Source=Rendering6Source['Source']+'\\n'+" + repr(ClientObserver) + ")",
        Save,
    ])
    Source = ReplaceOnce(Source, Save, Inject)
    Ready = "    if any('[Groundwork:InfiniteProof] READY' in R.get('Message','')or '[Groundwork:InfiniteProof]\\tREADY' in R.get('Message','')for R in Receipt['Diagnostics']):Ready=True;break"
    Pinned = Ready.replace(":Ready=True;break", " and any('[Renderer:GroundworkCapture]\\tCAMERA\\t' in R.get('Message','')for R in Receipt['Diagnostics']):Ready=True;break")
    Source = ReplaceOnce(Source, Ready, Pinned)
    for Name in ["Spawn.rgb", "Settled.rgb"]:
        Capture = "Receipt['Captures'].append(dict(File=" + repr(Name) + ",Width=F['Width'],Height=F['Height']))"
        Source = ReplaceOnce(Source, Capture, Capture[:-2] + ",CaptureState=Rendering6CaptureStates[-1]))")
    Finalize = " (A.output/'Receipt.json').write_text(json.dumps(Receipt,indent=2)+'\\n',encoding='utf-8')"
    Supplement = "\n".join([
        " Receipt['Rendering6VisualSlice']=dict(Effects=" + repr(Effects) + ",Seed='871904',CameraPinned=True,CameraMarkerObserved=any('[Renderer:GroundworkCapture]\\tCAMERA\\t' in R.get('Message','')for R in Receipt['Diagnostics']),CaptureCount=Rendering6CaptureCount,RecentCaptureStates=list(Rendering6CaptureStates),Scope='Actual near-spawn renderer slice; not integrated game acceptance or exact geometry equivalence')",
        Finalize,
    ])
    Source = ReplaceOnce(Source, Finalize, Supplement)
    compile(Source, "<Rendering6 copied frozen startup>", "exec")
    return Source


def Main() -> int:
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument("--engine", type=Path, required=True, help="Editor executable with adjacent runtime/shaders closure")
    Parser.add_argument("--source", type=Path, default=None, help="Immutable Witness47Auth Hybrid input or an exact copy")
    Parser.add_argument("--output", type=Path, required=True, help="New task-owned RenderingFoundation6 directory under the declared sandbox")
    Parser.add_argument("--effects", choices=["off", "combined"], default="off")
    Parser.add_argument("--machine-binding",type=Path,required=True)
    Parser.add_argument("--machine-binding-sha256",required=True)
    Args = Parser.parse_args()
    Binding=ReadMachineBinding(Args.machine_binding,Args.machine_binding_sha256)
    if Args.source is None:Args.source=Path(Binding["FrozenSourceRoot"])
    if os.name != "nt":
        raise ValueError("[Renderer:GroundworkCapture] this frozen workload requires Windows")
    import ctypes
    ctypes.windll.kernel32.SetErrorMode(0x8003)
    Source = Args.source.resolve(strict=True)
    Engine = Args.engine.resolve(strict=True)
    Output = Args.output.resolve()
    Sandbox = Path(Binding["SandboxRoot"]).resolve(strict=True)
    if not Output.is_relative_to(Sandbox) or not any(Part.lower().startswith(("renderingfoundation6", "rendering6")) for Part in Output.parts):
        raise ValueError("[Renderer:GroundworkCapture] output must belong to RenderingFoundation6 under the worker sandbox")
    if Output.is_relative_to(Source) or Output.is_relative_to(Engine.parent) or Output.exists():
        raise ValueError("[Renderer:GroundworkCapture] output must be new and outside immutable input trees")
    for Name, Expected in FrozenHashes.items():
        if Hash(Source / Name) != Expected:
            raise ValueError("[Renderer:GroundworkCapture] incompatible frozen source: " + Name)
    for Directory in ["runtime", "shaders"]:
        if not (Engine.parent / Directory).is_dir():
            raise ValueError("[Renderer:GroundworkCapture] missing native runtime closure: " + Directory)
    SourceFiles = [File for File in Source.rglob("*") if File.is_file()]
    SourceMap = Inventory(Source, SourceFiles, 1024 ** 3)
    RuntimeFiles = [Engine, *Engine.parent.glob("*.dll")]
    for Name in ["GargantuanPlayer.exe", "GargantuanServer.exe", "gargantuan-packager.exe", "SHA256.json"]:
        if (Engine.parent / Name).is_file() and Engine.parent / Name != Engine:
            RuntimeFiles.append(Engine.parent / Name)
    for Name in ["runtime", "shaders", "RuntimeDistribution", "ServerRuntimeDistribution"]:
        if (Engine.parent / Name).is_dir():
            RuntimeFiles.extend(File for File in (Engine.parent / Name).rglob("*") if File.is_file())
    RuntimeMap = Inventory(Engine.parent, RuntimeFiles, 2 * 1024 ** 3)
    Output.mkdir(parents=True, exist_ok=False)
    StagedSource, StagedRuntime, Run = Output / "Source", Output / "Runtime", Output / "Run"
    Receipt = dict(CaptureCompleted=False, AcceptanceClaim=False, Effects=Args.effects, Seed="871904",
                   Preset="Compact", Prefetch="On", Source=str(Source), InputSceneSHA256=FrozenHashes[".gargantuan/project.instance.json"],
                   Engine=str(Engine), EngineSHA256=Hash(Engine), MatchedGeometryProven=False,
                   UnmatchedGeometryReason="Fresh asynchronous sessions expose readiness/counts, not a complete geometry identity hash; compare camera/cohort records before claiming matched geometry.",
                   Scope="Managed near-spawn Groundwork visual slice, without journey, edits or travel acceptance")
    try:
        shutil.copytree(Source, StagedSource)
        for Name, Digest in SourceMap.items():
            if Hash(StagedSource / Name) != Digest:
                raise ValueError("[Renderer:GroundworkCapture] project staging mismatch: " + Name)
        for Name, Digest in RuntimeMap.items():
            Destination = StagedRuntime / Name
            Destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(Engine.parent / Name, Destination)
            if Hash(Destination) != Digest:
                raise ValueError("[Renderer:GroundworkCapture] runtime staging mismatch: " + Name)
        WriteJson(Output / "InputIdentity.json", dict(ProjectFiles=SourceMap, RuntimeFiles=RuntimeMap))
        Original = (StagedSource / "Tests/InfiniteNative.py").read_text(encoding="utf-8")
        Prepared = PrepareHarness(Original, Args.effects)
        Harness = StagedSource / "Tests/Rendering6Startup.py"
        with Harness.open("x", encoding="utf-8", newline="\n") as Stream:
            Stream.write(Prepared)
        Receipt["PreparedHarnessSHA256"] = Hash(Harness)
        Command = [sys.executable, str(Harness), "--project", str(StagedSource), "--engine", str(StagedRuntime / Engine.name),
                   "--output", str(Run), "--seed", "871904", "--preset", "Compact", "--prefetch", "On", "--settle", "2"]
        Receipt["Command"] = Command
        Start = time.monotonic()
        try:
            with (Output / "Startup.log").open("xb") as Log:
                Result = subprocess.run(Command, cwd=StagedSource, stdout=Log, stderr=subprocess.STDOUT,
                                        timeout=180, creationflags=subprocess.CREATE_NO_WINDOW,
                                        env=dict(os.environ, PYTHONIOENCODING="utf-8", PYTHONUNBUFFERED="1", SDL_ASSERT="abort"))
            Receipt["ExitCode"] = Result.returncode
        except subprocess.TimeoutExpired:
            Receipt["TimedOut"] = True
            Receipt["ExitCode"] = None
        Receipt["WallSeconds"] = time.monotonic() - Start
        NativeReceipt = Run / "Receipt.json"
        if NativeReceipt.is_file():
            Native = json.loads(NativeReceipt.read_text(encoding="utf-8"))
            Receipt["NativeReceiptSHA256"] = Hash(NativeReceipt)
            Receipt["NativePassedStartup"] = Native.get("Passed")
            Slice = Native.get("Rendering6VisualSlice") or {}
            Receipt["Rendering6VisualSlice"] = Slice
            Receipt["ReadyAndCameraDiagnostics"] = [Row for Row in Native.get("Diagnostics", [])
                if "[Renderer:GroundworkCapture]" in Row.get("Message", "") or "READY" in Row.get("Message", "")]
            Receipt["HostExitEvidence"] = Native.get("HostExitEvidence")
            Receipt["CaptureCompleted"] = (Receipt.get("ExitCode") == 0 and Native.get("Passed") is True
                and Slice.get("CameraMarkerObserved") is True and len(Native.get("Captures", [])) == 2)
            Receipt["Captures"] = []
            for Capture in Native.get("Captures", []):
                File = Run / Capture["File"]
                Raw = File.read_bytes()
                W, H = Capture["Width"], Capture["Height"]
                if len(Raw) != W * H * 3:
                    raise ValueError("[Renderer:GroundworkCapture] raw frame byte count mismatch")
                Image = File.with_suffix(".ppm")
                with Image.open("xb") as Stream:
                    Stream.write(f"P6\n{W} {H}\n255\n".encode("ascii")); Stream.write(Raw)
                Receipt["Captures"].append(dict(File=File.relative_to(Output).as_posix(), Width=W, Height=H,
                    RGBSHA256=Hash(File), PPM=Image.relative_to(Output).as_posix(), CaptureState=Capture.get("CaptureState")))
        if (Run / "Project/.gargantuan/project.instance.json").is_file():
            Receipt["AuthoredCopySHA256"] = Hash(Run / "Project/.gargantuan/project.instance.json")
    except Exception as Error:
        Receipt["Failure"] = type(Error).__name__ + ": " + str(Error)[:4096]
        Receipt["CaptureCompleted"] = False
    finally:
        WriteJson(Output / "Rendering6Receipt.json", Receipt)
    print("[Renderer:GroundworkCapture] CaptureCompleted=" + str(Receipt["CaptureCompleted"]) + " AcceptanceClaim=False Output=" + str(Output))
    return 0 if Receipt["CaptureCompleted"] else 1


if __name__ == "__main__":
    try:
        raise SystemExit(Main())
    except Exception as Error:
        print("[Renderer:GroundworkCapture] " + type(Error).__name__ + ": " + str(Error), file=sys.stderr)
        raise SystemExit(1)
