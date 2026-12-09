"""Task-scoped SSH transport; worker leases are never emitted to the console."""

import argparse
import base64
import json
import subprocess
import hashlib
import zipfile
import tempfile
from pathlib import Path, PureWindowsPath
import ipaddress
import re
import stat


Campaign = 'AI2C'
Binding = None
BindingFile = None
BindingSHA256 = None
Ssh = None
LeaseTool = None
Python = None


def ConfigureBinding(File, ExpectedSHA256):
    global Binding, BindingFile, BindingSHA256, Ssh, LeaseTool, Python
    File = File.absolute()
    for Part in (File, *File.parents):
        Info = Part.lstat()
        if stat.S_ISLNK(Info.st_mode) or getattr(Info, 'st_file_attributes', 0) & 0x400:
            raise RuntimeError('[Population:WorkerBinding] Redirected binding input refused')
    if not File.is_file() or File.stat().st_size > 1024*1024:
        raise RuntimeError('[Population:WorkerBinding] Bounded regular binding required')
    Raw = File.read_bytes()
    if not re.fullmatch('[a-f0-9]{64}', ExpectedSHA256) or hashlib.sha256(Raw).hexdigest() != ExpectedSHA256:
        raise RuntimeError('[Population:WorkerBinding] Exact external binding digest required')
    Value = json.loads(Raw.decode('utf-8-sig'))
    Keys = {'Schema','Campaign','RootApproved','ReviewReason','OriginalProducerCommit','ChatId','Owner','Host',
            'HostKeyAlias','ClientBind','SshAlias','RemoteSandboxRoot','RemoteSourceRoot','ArtifactRoot','Python','LeaseTool'}
    if set(Value) != Keys or Value['Schema'] != 'AI2CampaignWorkerBinding1' or Value['Campaign'] != Campaign or Value['RootApproved'] is not True or not isinstance(Value['ReviewReason'],str) or not Value['ReviewReason'].strip():
        raise RuntimeError('[Population:WorkerBinding] Explicit reviewed campaign roles required')
    if not re.fullmatch('[a-f0-9]{40}', Value['OriginalProducerCommit']) or not re.fullmatch('[a-f0-9]{8}(?:-[a-f0-9]{4}){3}-[a-f0-9]{12}',Value['ChatId']):
        raise RuntimeError('[Population:WorkerBinding] Original source provenance and explicit chat identity required')
    for Key in ('Owner','SshAlias'):
        if not re.fullmatch('[A-Za-z0-9_][A-Za-z0-9_.-]{0,95}',Value[Key]):
            raise RuntimeError('[Population:WorkerBinding] Invalid explicit owner/SSH identity')
    for Key in ('Host','HostKeyAlias','ClientBind'):
        Address = ipaddress.IPv4Address(Value[Key])
        if Address.is_unspecified or Address.is_multicast or Address.is_loopback:
            raise RuntimeError('[Population:WorkerBinding] Explicit distinct LAN/fiber endpoint roles required')
    if Value['Host'] == Value['ClientBind']:
        raise RuntimeError('[Population:WorkerBinding] Worker and controlling endpoint must differ')
    def RemotePath(Name):
        if not isinstance(Name,str) or any(Character in Name for Character in "\"'`$\r\n\0"):
            raise RuntimeError('[Population:WorkerBinding] Unsafe remote path')
        PathName = PureWindowsPath(Name)
        if not PathName.is_absolute() or not re.fullmatch('[A-Za-z]:',PathName.drive) or '..' in PathName.parts or PathName.as_posix() != Name:
            raise RuntimeError('[Population:WorkerBinding] Canonical absolute Windows remote path required')
        return PathName
    Sandbox = RemotePath(Value['RemoteSandboxRoot'])
    if Sandbox == PureWindowsPath(Sandbox.anchor):
        raise RuntimeError('[Population:WorkerBinding] Drive root is not an owned sandbox')
    Paths = [Value['RemoteSourceRoot'],Value['ArtifactRoot']]
    for Role in ('Python','LeaseTool'):
        Pin = Value[Role]
        if not isinstance(Pin,dict) or set(Pin) != {'Path','Sha256'} or not re.fullmatch('[a-f0-9]{64}',Pin['Sha256']):
            raise RuntimeError('[Population:WorkerBinding] Exact declared tool path/hash role required')
        Paths.append(Pin['Path'])
    if any(not RemotePath(Name).is_relative_to(Sandbox) or RemotePath(Name) == Sandbox for Name in Paths):
        raise RuntimeError('[Population:WorkerBinding] Every declared path must remain inside owned remote sandbox')
    SourcePath,ArtifactPath = RemotePath(Value['RemoteSourceRoot']),RemotePath(Value['ArtifactRoot'])
    if SourcePath.is_relative_to(ArtifactPath) or ArtifactPath.is_relative_to(SourcePath):
        raise RuntimeError('[Population:WorkerBinding] Source and artifact roles must not overlap')
    if any(RemotePath(Value[Role]['Path']).is_relative_to(Directory) for Role in ('Python','LeaseTool') for Directory in (SourcePath,ArtifactPath)):
        raise RuntimeError('[Population:WorkerBinding] Original tools must remain outside mutable source/artifact roles')
    Binding, BindingFile, BindingSHA256 = Value, File, ExpectedSHA256
    Python, LeaseTool = Value['Python']['Path'],Value['LeaseTool']['Path']
    Ssh = ['ssh','-o','BatchMode=yes','-o','ConnectTimeout=8','-o','Hostname='+Value['Host'],
           '-o','HostKeyAlias='+Value['HostKeyAlias'],'-b',Value['ClientBind'],Value['SshAlias'],
           'C:/Windows/System32/WindowsPowerShell/v1.0/powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-EncodedCommand']


def CheckBinding():
    if Binding is None or hashlib.sha256(BindingFile.read_bytes()).hexdigest() != BindingSHA256:
        raise RuntimeError('[Population:WorkerBinding] Configure exact external binding before transport; preserve its bytes')


def ToolGuard():
    CheckBinding()
    Commands = []
    for Role in ('Python','LeaseTool'):
        Pin = Binding[Role]
        Commands.append("if((Get-FileHash -ErrorAction Stop -Algorithm SHA256 -LiteralPath '"+Pin['Path']+"').Hash.ToLowerInvariant() -cne '"+Pin['Sha256']+"'){throw 'Declared worker tool differs'};")
    return ''.join(Commands)


def Run(Text, Data=None, Stream=False):
    Text = "$ProgressPreference='SilentlyContinue';& {\n" + Text + "\n}"
    Text = ToolGuard()+Text
    return subprocess.run(Ssh + [base64.b64encode(Text.encode("utf-16le")).decode()],
                          input=Data, stdout=None if Stream else subprocess.PIPE,
                          stderr=None if Stream else subprocess.PIPE)


def Upload(Local, Destination):
    Safe = Destination.replace("'", "''")
    Prepared = Run("$ErrorActionPreference='Stop';"
                   f"[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName('{Safe}'))|Out-Null")
    if Prepared.returncode:
        return Prepared
    Transport = Path(__file__).resolve().parents[2] / ".validation/ai2c-runtime/transport"
    Transport.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", suffix=".sftp", dir=Transport, delete=False) as Batch:
        BatchPath = Path(Batch.name)
        Source = Local.resolve().as_posix().replace('"', '\\"')
        Target = Destination.replace('"', '\\"')
        Batch.write(f'put "{Source}" "{Target}"\n')
    try:
        Result = subprocess.run(["sftp", "-q", "-o", "BatchMode=yes", "-o", "ConnectTimeout=8",
                                 "-o", "Hostname="+Binding["Host"], "-o", "HostKeyAlias="+Binding["HostKeyAlias"],
                                 "-b", str(BatchPath), "-o", "BindAddress="+Binding["ClientBind"],
                                 "-s", "C:/Windows/System32/OpenSSH/sftp-server.exe", Binding["SshAlias"]],
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=120)
        if Result.returncode:
            return Result
    finally:
        BatchPath.unlink(missing_ok=True)
    Result = Run(f"(Get-FileHash -Algorithm SHA256 -LiteralPath '{Safe}').Hash")
    if not Result.returncode and Result.stdout.decode("utf-8-sig").strip().lower() != hashlib.sha256(Local.read_bytes()).hexdigest():
        raise RuntimeError("SFTP source/destination hash mismatch")
    return Result


def PythonRun(Code):
    # Windows PowerShell's legacy native quoting strips embedded double quotes.
    # Hex keeps the transported source independent of both shell parsers.
    return Run(f"& '{Python}' -c \"exec(bytes.fromhex('{Code.encode('utf-8').hex()}'))\"")


def Sync(Root):
    """Copy changed bytes only; retain and report equivalent CRLF worker inputs."""
    Paths = subprocess.check_output(["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard"], cwd=Root).decode().split("\0")
    Index = subprocess.check_output(["git", "ls-files", "-s", "-z"], cwd=Root).decode().split("\0")
    Links = {Entry.split("\t", 1)[1] for Entry in Index if Entry.startswith("120000 ")}
    Manifest = []
    Contents = {}
    for Relative in sorted(set(Paths)):
        Parts = Path(Relative).parts
        if (not Relative or Relative.startswith((".validation/", ".codexlock", ".env"))
                or Relative in Links or "__pycache__" in Parts or Relative.endswith((".pyc", ".secret.json"))):
            continue
        PathName = Root / Relative
        if not PathName.is_file():
            continue
        Data = PathName.read_bytes()
        Contents[Relative] = Data
        Normalized = Data.replace(b"\r\n", b"\n") if b"\0" not in Data else Data
        Manifest.append({"Path": Relative, "Bytes": len(Data), "SHA256": hashlib.sha256(Data).hexdigest(),
                         "NewlineSHA256": hashlib.sha256(Normalized).hexdigest()})
    Reports = Root / ".validation/ai2c-runtime/reports"
    Reports.mkdir(parents=True, exist_ok=True)
    LocalManifest = Reports / "source-local.json"
    LocalManifest.write_text(json.dumps({"Revision": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=Root).decode().strip(), "Files": Manifest, "MachineBindingSHA256": BindingSHA256, "OriginalProducerCommit": Binding["OriginalProducerCommit"]}, indent=2), encoding="utf-8")
    RemoteManifest = Binding["ArtifactRoot"]+"/source-local.json"
    Result = Upload(LocalManifest, RemoteManifest)
    if Result.returncode:
        raise RuntimeError(Result.stderr.decode(errors="replace"))
    Compare = '''import pathlib,json,hashlib
Root=pathlib.Path(@SOURCE_ROOT@)
Manifest=json.loads(pathlib.Path(@SOURCE_MANIFEST@).read_text(encoding="utf-8"))
Updates=[];Equivalent=[]
for Entry in Manifest["Files"]:
 P=Root/Entry["Path"]
 if not P.is_file():Updates.append(Entry["Path"]);continue
 Data=P.read_bytes();Sha=hashlib.sha256(Data).hexdigest()
 if Sha==Entry["SHA256"]:continue
 Normalized=Data.replace(b"\\r\\n",b"\\n") if b"\\0" not in Data else Data
 if hashlib.sha256(Normalized).hexdigest()==Entry["NewlineSHA256"]:
  Equivalent.append({"Path":Entry["Path"],"LocalSHA256":Entry["SHA256"],"WorkerSHA256":Sha})
 else:Updates.append(Entry["Path"])
print(json.dumps({"Updates":Updates,"NewlineEquivalent":Equivalent}))
'''
    Compare = Compare.replace('@SOURCE_ROOT@',repr(Binding['RemoteSourceRoot'])).replace('@SOURCE_MANIFEST@',repr(RemoteManifest))
    Result = PythonRun(Compare)
    if Result.returncode:
        raise RuntimeError(Result.stderr.decode(errors="replace"))
    Delta = json.loads(Result.stdout.decode("utf-8-sig"))
    (Reports / "source-pre-sync.json").write_text(json.dumps(Delta, indent=2), encoding="utf-8")
    Archive = Reports.parent / "source-delta.zip"
    with zipfile.ZipFile(Archive, "w", zipfile.ZIP_DEFLATED) as Zip:
        for Relative in Delta["Updates"]:
            Zip.writestr(Relative, Contents[Relative])
    if Delta["Updates"]:
        Result = Upload(Archive, Binding["ArtifactRoot"]+"/source-delta.zip")
        if Result.returncode:
            raise RuntimeError(Result.stderr.decode(errors="replace"))
        Extract = 'import zipfile; zipfile.ZipFile('+repr(Binding['ArtifactRoot']+'/source-delta.zip')+').extractall('+repr(Binding['RemoteSourceRoot'])+')'
        Result = PythonRun(Extract)
        if Result.returncode:
            raise RuntimeError(Result.stderr.decode(errors="replace"))
    Result = PythonRun(Compare)
    if Result.returncode:
        raise RuntimeError(Result.stderr.decode(errors="replace"))
    Final = json.loads(Result.stdout.decode("utf-8-sig"))
    (Reports / "source-equivalence.json").write_text(json.dumps(Final, indent=2), encoding="utf-8")
    if Final["Updates"]:
        raise RuntimeError("Worker source content mismatch after synchronization")
    print(json.dumps({"Updated": len(Delta["Updates"]), "NewlineEquivalent": len(Final["NewlineEquivalent"]), "Files": len(Manifest)}))
    return 0


def Main():
    Parser = argparse.ArgumentParser()
    Parser.add_argument("--binding",type=Path,required=True)
    Parser.add_argument("--binding-sha256",required=True)
    Parser.add_argument("Action", choices=["script", "upload", "sync", "download", "acquire", "renew", "release"])
    Parser.add_argument("Path")
    Parser.add_argument("Destination", nargs="?")
    Args = Parser.parse_args()
    ConfigureBinding(Args.binding,Args.binding_sha256)
    Local = Path(Args.Path)
    if Args.Action == "sync":
        return Sync(Local.resolve())
    if Args.Action == "script":
        Remote = Binding["ArtifactRoot"]+"/Scripts/" + Local.name
        Result = Upload(Local, Remote)
        if Result.returncode:
            raise RuntimeError(Result.stderr.decode(errors="replace"))
        return Run("$ErrorActionPreference='Stop'; & '" + Remote.replace("'", "''") + "'; if(-not $?) {exit 1}; exit 0", Stream=True).returncode
    elif Args.Action == "upload":
        Result = Upload(Local, Args.Destination)
    elif Args.Action == "download":
        Source = Args.Destination.replace("'", "''")
        Result = Run(f"[Console]::Write([Convert]::ToBase64String([IO.File]::ReadAllBytes('{Source}')))")
        if Result.returncode:
            raise RuntimeError(Result.stderr.decode(errors="replace"))
        Local.parent.mkdir(parents=True, exist_ok=True)
        Local.write_bytes(base64.b64decode(Result.stdout))
        print(json.dumps({"Path": str(Local), "Bytes": Local.stat().st_size, "SHA256": hashlib.sha256(Local.read_bytes()).hexdigest()}))
        return 0
    else:
        if Args.Action == "acquire":
            Command = "acquire --chat-id "+Binding["ChatId"]+" --owner "+Binding["Owner"]+" --mode build --ttl 900"
        else:
            Lease = json.loads(Local.read_text(encoding="utf-8-sig"))
            Token = Lease.get("Token", Lease.get("token"))
            if not Token:
                raise RuntimeError("Lease token is missing")
            Command = f"{Args.Action} --token '{Token}'"
            if Args.Action == "renew":
                Command += " --ttl 900"
            else:
                Command += " --acknowledge-idle"
        Result = Run(f"& '{Python}' '{LeaseTool}' {Command}; exit $LASTEXITCODE")
        if Result.returncode == 0:
            Local.parent.mkdir(parents=True, exist_ok=True)
            Lease = json.loads(Result.stdout.decode("utf-8-sig"))
            if Args.Action == "renew" and "Token" not in Lease:
                Lease["Token"] = Token
            Local.write_text(json.dumps(Lease), encoding="utf-8")
            print(json.dumps({Key: Value for Key, Value in Lease.items() if "token" not in Key.lower()}))
            return Result.returncode
    print(Result.stdout.decode("utf-8-sig", errors="replace"), end="")
    print(Result.stderr.decode("utf-8-sig", errors="replace"), end="")
    return Result.returncode


if __name__ == "__main__":
    raise SystemExit(Main())
