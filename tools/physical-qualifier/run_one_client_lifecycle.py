"""One bounded Foundation 2B lifecycle orchestration of the physical qualifier."""

# Explicit operator-owned physical machine binding; no endpoint discovery.
import hashlib as _BindingHashlib
import ipaddress as _BindingIp
import json as _BindingJson
import os as _BindingOs
from pathlib import Path as _BindingPath, PureWindowsPath as _BindingWinPath
import re as _BindingRe
import stat as _BindingStat
import sys as _BindingSys


def _BindingOptions():
    Options = ('--machine-binding', '--machine-binding-sha256')
    Found = {}
    for Option in Options:
        if _BindingSys.argv.count(Option) > 1:
            raise ValueError('[Qualification:Binding] Duplicate selector')
        if Option in _BindingSys.argv:
            Index = _BindingSys.argv.index(Option)
            if Index + 1 == len(_BindingSys.argv):
                raise ValueError('[Qualification:Binding] Missing selector value')
            Found[Option] = _BindingSys.argv[Index + 1]
            del _BindingSys.argv[Index:Index + 2]
    if Found:
        if set(Found) != set(Options):
            raise ValueError('[Qualification:Binding] Both binding selectors required')
        _BindingOs.environ['GARGANTUAN_PHYSICAL_BINDING_FILE'] = Found[Options[0]]
        _BindingOs.environ['GARGANTUAN_PHYSICAL_BINDING_SHA256'] = Found[Options[1]]


def _BindingRemotePath(Value):
    if not isinstance(Value, str) or not _BindingRe.fullmatch(r'[A-Za-z]:[/\\][A-Za-z0-9_./\\-]+', Value):
        raise ValueError('[Qualification:Binding] Simple absolute Windows path required')
    Name = _BindingWinPath(Value)
    if not Name.is_absolute() or Name.as_posix() != Value.replace('\\', '/') or any(Part in ('.', '..') for Part in Value.replace('\\', '/').split('/')):
        raise ValueError('[Qualification:Binding] Relative/traversing path refused')
    return Value


def GetMachineBinding():
    FileName = _BindingOs.environ.get('GARGANTUAN_PHYSICAL_BINDING_FILE', '')
    Expected = _BindingOs.environ.get('GARGANTUAN_PHYSICAL_BINDING_SHA256', '')
    if not FileName or not _BindingRe.fullmatch('[a-f0-9]{64}', Expected):
        raise ValueError('[Qualification:Binding] Explicit binding file and SHA256 required')
    File = _BindingPath(FileName).absolute()
    for Part in (File, *File.parents):
        Info = Part.lstat()
        if _BindingStat.S_ISLNK(Info.st_mode) or getattr(Info, 'st_file_attributes', 0) & 0x400:
            raise ValueError('[Qualification:Binding] Reparse binding ancestry refused')
    if not File.is_file() or File.stat().st_size > 1048576:
        raise ValueError('[Qualification:Binding] Bounded regular binding required')
    Raw = File.read_bytes()
    if _BindingHashlib.sha256(Raw).hexdigest() != Expected:
        raise ValueError('[Qualification:Binding] Binding digest changed')
    Value = _BindingJson.loads(Raw.decode('utf-8-sig'))
    if not isinstance(Value, dict) or set(Value) != {'Schema', 'RootApproved', 'ReviewReason', 'OriginalSourceCommit', 'SshAlias', 'Endpoints', 'Paths', 'Tools'}:
        raise ValueError('[Qualification:Binding] Closed machine roles required')
    if Value['Schema'] != 'PhysicalQualifierMachineBinding1' or Value['RootApproved'] is not True or not isinstance(Value['ReviewReason'], str) or not Value['ReviewReason'].strip() or not _BindingRe.fullmatch('[a-f0-9]{40}', Value['OriginalSourceCommit']):
        raise ValueError('[Qualification:Binding] Reviewed provenance required')
    if not isinstance(Value['SshAlias'], str) or not _BindingRe.fullmatch('[A-Za-z0-9_][A-Za-z0-9_.-]{0,95}', Value['SshAlias']):
        raise ValueError('[Qualification:Binding] Explicit SSH alias required')
    if not isinstance(Value['Endpoints'], dict) or set(Value['Endpoints']) != {'Client', 'Worker'}:
        raise ValueError('[Qualification:Binding] Two explicit endpoint roles required')
    Sids = []
    Addresses = []
    for Endpoint in Value['Endpoints'].values():
        if not isinstance(Endpoint, dict) or set(Endpoint) != {'Address', 'RestrictedSid', 'InteractiveSid', 'InteractiveAccount', 'Hostname'}:
            raise ValueError('[Qualification:Binding] Closed endpoint identity required')
        Address = _BindingIp.IPv4Address(Endpoint['Address'])
        if Address.is_loopback or Address.is_multicast or Address.is_unspecified or Address.packed[0] == 0 or Address.packed[0] >= 224 or Address in _BindingIp.IPv4Network('10.253.3.0/30'):
            raise ValueError('[Qualification:Binding] Explicit normal LAN endpoint required')
        Addresses.append(Address)
        for Role in ('RestrictedSid', 'InteractiveSid'):
            Sid = Endpoint[Role]
            if not isinstance(Sid, str) or not _BindingRe.fullmatch(r'S-1-5-21-[0-9]+-[0-9]+-[0-9]+-[0-9]+', Sid):
                raise ValueError('[Qualification:Binding] Exact user SID required')
            Sids.append(Sid)
        if not isinstance(Endpoint['InteractiveAccount'], str) or not _BindingRe.fullmatch(r'[A-Za-z0-9_.-]+\\[A-Za-z0-9_.-]+', Endpoint['InteractiveAccount']) or not isinstance(Endpoint['Hostname'], str) or not _BindingRe.fullmatch('[A-Za-z0-9_.-]{1,255}', Endpoint['Hostname']):
            raise ValueError('[Qualification:Binding] Explicit account and hostname required')
    if len(set(Addresses)) != 2 or len(set(Sids)) != 4:
        raise ValueError('[Qualification:Binding] Distinct endpoint identities required')
    Paths = Value['Paths']
    if not isinstance(Paths, dict) or set(Paths) != {'ClientWorkspace', 'WorkerWorkspace', 'ClientPrivateRoot', 'ClientBindingFile', 'WorkerBindingFile'}:
        raise ValueError('[Qualification:Binding] Closed directory/binding roles required')
    for Name in Paths.values():
        _BindingRemotePath(Name)
    if _BindingWinPath(str(File)) not in (_BindingWinPath(Paths['ClientBindingFile']), _BindingWinPath(Paths['WorkerBindingFile'])):
        raise ValueError('[Qualification:Binding] Binding locator is not a declared endpoint copy')
    if _BindingWinPath(Paths['ClientWorkspace']) == _BindingWinPath(Paths['WorkerWorkspace']):
        raise ValueError('[Qualification:Binding] Distinct workspace roles required')
    Tools = Value['Tools']
    if not isinstance(Tools, dict) or set(Tools) != {'ClientCodex', 'WorkerCodex', 'ClientPython', 'WorkerInteractivePython', 'WorkerPython'}:
        raise ValueError('[Qualification:Binding] Closed executable roles required')
    for Pin in Tools.values():
        if not isinstance(Pin, dict) or set(Pin) != {'Path', 'Sha256'} or not _BindingRe.fullmatch('[a-f0-9]{64}', Pin['Sha256']):
            raise ValueError('[Qualification:Binding] Exact executable path/hash required')
        _BindingRemotePath(Pin['Path'])
    return Value


def GetBoundTool(Role):
    Pin = GetMachineBinding()['Tools'][Role]
    File = _BindingPath(Pin['Path'])
    for Part in (File.absolute(), *File.absolute().parents):
        Info = Part.lstat()
        if _BindingStat.S_ISLNK(Info.st_mode) or getattr(Info, 'st_file_attributes', 0) & 0x400:
            raise ValueError('[Qualification:Binding] Reparse executable ancestry refused')
    if not File.is_file() or _BindingHashlib.sha256(File.read_bytes()).hexdigest() != Pin['Sha256']:
        raise ValueError('[Qualification:Binding] Declared executable changed')
    return File


def BoundToolPath(Role):
    return _BindingPath(MachineBinding['Tools'][Role]['Path'])


def BindingArguments(Remote=False, PowerShell=False):
    Value = GetMachineBinding()
    File = Value['Paths']['WorkerBindingFile'] if Remote else _BindingOs.environ['GARGANTUAN_PHYSICAL_BINDING_FILE']
    return ['-MachineBindingFile' if PowerShell else '--machine-binding', File,
            '-MachineBindingSHA256' if PowerShell else '--machine-binding-sha256',
            _BindingOs.environ['GARGANTUAN_PHYSICAL_BINDING_SHA256']]


def BindCommand(Arguments, BindingAware=False):
    # Preserve original argv; selectors are consumed before the callee's parser.
    Names = {'worker_evidence_preflight_launcher.py', 'worker_interactive_preflight_launcher.py',
             'worker_socket_preflight_launcher.py', 'worker_tunnel_preflight_launcher.py',
             'worker_socket_preflight.py', 'worker_tunnel_preflight.py', 'worker_socket_broker.py',
             'run_one_client_lifecycle.py', 'farm_outer_endpoint.py', 'StandaloneAuthenticatedSpatialPhysical.py',
             'Start-WorkerEvidencePreflight.ps1', 'Start-WorkerInteractivePreflight.ps1',
             'Start-WorkerSocketPreflight.ps1', 'Start-WorkerTunnelPreflight.ps1',
             'Start-WorkerSocketBroker.ps1', 'Stop-WorkerSocketBroker.ps1'}
    Result = list(Arguments)
    if Result and str(Result[0]).lower() not in ('ssh', 'scp', 'sftp'):
        for Role, Pin in MachineBinding['Tools'].items():
            if any(str(Item) == str(_BindingPath(Pin['Path'])) for Item in Result):
                GetBoundTool(Role)
    if Result and str(Result[0]).lower() not in ('scp', 'sftp') and (BindingAware or any(_BindingWinPath(str(Item)).name in Names for Item in Result)):
        PowerShell = any(_BindingWinPath(str(Item)).name in Names and str(Item).endswith('.ps1') for Item in Result)
        Selectors = BindingArguments(Remote=str(Result[0]).lower() == 'ssh', PowerShell=PowerShell)
        if '--machine-binding' in Result or '-MachineBindingFile' in Result:
            if Result[-4:] != Selectors or Result.count(Selectors[0]) != 1:
                raise ValueError('[Qualification:Binding] Conflicting child binding')
        else:
            Result.extend(Selectors)
    return Result


_BindingOptions()
MachineBinding = GetMachineBinding()
# End explicit machine binding.



import json
import hashlib
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
import threading
import time
import uuid

ROOT = Path(MachineBinding['Paths']['ClientWorkspace'])
CLIENT_CODEX = Path(BoundToolPath('ClientCodex'))
CLIENT_PYTHON = Path(BoundToolPath('ClientPython'))
WORKER_ARTIFACT = "C:/Sandbox/Codex/Artifacts/gargantuan-3l-physical"
sys.path.insert(0, str(Path(__file__).resolve().parent))
from evidence_gate import CLIENT_SID, WORKER_SID, RequireProof, RequireEvidenceReady
from lifecycle_tunnel import TunnelSession

INTERACTIVE_PROFILE = "PHYSICAL_QUALIFICATION_INTERACTIVE"
CLIENT_INTERACTIVE_SID = MachineBinding['Endpoints']['Client']['InteractiveSid']
WORKER_INTERACTIVE_SID = MachineBinding['Endpoints']['Worker']['InteractiveSid']


def IsInteractive(Stage):
    Profile = Stage.get("QualificationProfile", "RESTRICTED")
    if Profile not in ("RESTRICTED", INTERACTIVE_PROFILE):
        raise ValueError("unknown physical qualification profile")
    return Profile == INTERACTIVE_PROFILE
sys.path.insert(0, str(ROOT))
from agent_coordinator.control import Assignments, Host
from agent_coordinator.lifecycle.policy import Bootstrap
from agent_coordinator.lifecycle.service import Client
from agent_coordinator.lifecycle.secret import LoadKey, Restrict
from agent_coordinator.transport import Journal
from agent_coordinator.workflow import Workflow


def RunClientPreflight(Stage, Artifact):
    Physical = Path(Stage["Physical"])
    if IsInteractive(Stage):
        Command = [str(CLIENT_PYTHON), "-B",
                   str(Path(__file__).with_name("evidence_preflight.py")),
                   "CLIENT", str(Physical), Stage["RunId"], CLIENT_INTERACTIVE_SID]
        Sid = CLIENT_INTERACTIVE_SID
    else:
        Command = [str(CLIENT_CODEX), "sandbox", "-P", ":workspace", "-p",
                   "foundation-2-endpoint", "-C", str(ROOT), str(CLIENT_PYTHON),
                   "-B", str(Path(__file__).with_name("evidence_preflight.py")),
                   "CLIENT", str(Physical), Stage["RunId"], CLIENT_SID]
        Sid = CLIENT_SID
    Process = subprocess.run(BindCommand(Command), text=True, capture_output=True, timeout=20)
    try:
        Proof = json.loads(Process.stdout.strip().splitlines()[-1])
    except (IndexError, ValueError) as Error:
        raise RuntimeError("client evidence preflight produced no proof: " +
                           Process.stderr[-300:]) from Error
    (Artifact / "client-evidence-preflight.json").write_text(
        json.dumps(Proof, indent=2) + "\n", encoding="utf-8")
    if Process.returncode:
        raise RuntimeError("client evidence preflight failed before wake")
    RequireProof(Proof, Stage["RunId"], "CLIENT", Sid)
    return Proof


def RunInteractiveWorkerPreflight(Stage, Artifact):
    Label, RunId = Stage["Label"], Stage["RunId"]
    if not re.fullmatch(r"[0-9a-f]{16}", Label) or str(uuid.UUID(RunId)) != RunId:
        raise ValueError("invalid interactive preflight identity")
    Source = Path(__file__).parent
    Names = ("evidence_preflight.py", "worker_interactive_preflight_launcher.py",
             "Start-WorkerInteractivePreflight.ps1", "Check-WorkerPhysicalIdle.ps1",
             "Check-WorkerControlTunnel.ps1")
    Remote = (MachineBinding['SshAlias'] + ':') + WORKER_ARTIFACT + "/" + Label + "/"
    subprocess.run(BindCommand(["scp", "-q", *(str(Source / Name) for Name in Names), Remote]),
                   check=True, capture_output=True, text=True, timeout=20)
    TaskName = "Gargantuan3L-InteractivePreflight-" + Label
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as Listener:
        Listener.bind(((MachineBinding['Endpoints']['Client']['Address']), 39451))
        Listener.listen(1)
        Listener.settimeout(35)
        try:
            Start = ["ssh", "-o", "BatchMode=yes", MachineBinding['SshAlias'], "powershell",
                     "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                     WORKER_ARTIFACT + "/" + Label + "/Start-WorkerInteractivePreflight.ps1",
                     "-Label", Label, "-RunId", RunId]
            subprocess.run(BindCommand(Start), check=True, capture_output=True, text=True, timeout=20)
            Connection, Peer = Listener.accept()
            with Connection:
                Connection.settimeout(5)
                Challenge = json.loads(Connection.makefile("rb").readline(512))
                if (Peer[0] != (MachineBinding['Endpoints']['Worker']['Address']) or Challenge.get("Label") != Label or
                        Challenge.get("RunId") != RunId or
                        not re.fullmatch(r"[0-9a-f]{32}", Challenge.get("Nonce", ""))):
                    raise ValueError("interactive worker LAN challenge mismatch")
                Connection.sendall((json.dumps({"Nonce": Challenge["Nonce"]}) + "\n").encode("ascii"))
            LocalProof = Artifact / "worker-interactive-preflight.json"
            Deadline = time.monotonic() + 35
            while time.monotonic() < Deadline:
                Copy = subprocess.run(BindCommand(["scp", "-q", Remote + LocalProof.name,
                                       str(LocalProof)]), capture_output=True,
                                      text=True, timeout=5)
                if Copy.returncode == 0:
                    break
                time.sleep(0.25)
            else:
                raise TimeoutError("interactive worker preflight proof timed out")
        finally:
            subprocess.run(BindCommand(["ssh", "-o", "BatchMode=yes", MachineBinding['SshAlias'], "schtasks",
                            "/Delete", "/TN", TaskName, "/F"]),
                           capture_output=True, text=True, timeout=10)
    Proof = json.loads(LocalProof.read_text(encoding="utf-8"))
    RequireProof(Proof, RunId, "WORKER", WORKER_INTERACTIVE_SID)
    if (Proof.get("ExitCode") != 0 or Proof.get("Label") != Label or
            Proof.get("Lan") != {"Bind": [(MachineBinding['Endpoints']['Worker']['Address']), 0],
                                 "Connect": [(MachineBinding['Endpoints']['Client']['Address']), 39451],
                                 "Nonce": Challenge["Nonce"], "Success": True}):
        raise RuntimeError("interactive worker LAN preflight failed")
    return Proof


def RunWorkerPreflight(Stage, Artifact):
    Label = Stage["Label"]
    RunId = Stage["RunId"]
    if not re.fullmatch(r"[0-9a-f]{16}", Label) or str(uuid.UUID(RunId)) != RunId:
        raise ValueError("invalid staged physical identity")
    Source = Path(__file__).parent
    Files = ("evidence_preflight.py", "worker_evidence_preflight_launcher.py",
             "Start-WorkerEvidencePreflight.ps1")
    Copy = ["scp", "-q", *(str(Source / Name) for Name in Files),
            (MachineBinding['SshAlias'] + ':') + WORKER_ARTIFACT + "/"]
    subprocess.run(BindCommand(Copy), check=True, capture_output=True, text=True, timeout=20)
    TaskName = "Gargantuan3L-Evidence-" + Label
    Start = ["ssh", "-o", "BatchMode=yes", MachineBinding['SshAlias'], "powershell", "-NoProfile",
             "-ExecutionPolicy", "Bypass", "-File",
             r"C:\Sandbox\Codex\Artifacts\gargantuan-3l-physical\Start-WorkerEvidencePreflight.ps1",
             "-Label", Label, "-RunId", RunId]
    subprocess.run(BindCommand(Start), check=True, capture_output=True, text=True, timeout=20)
    LocalProof = Artifact / "worker-evidence-preflight.json"
    RemoteProof = ((MachineBinding['SshAlias'] + ':') + WORKER_ARTIFACT + "/" + Label +
                   "/worker-evidence-preflight.json")
    try:
        Deadline = time.monotonic() + 35
        while time.monotonic() < Deadline:
            CopyProof = subprocess.run(BindCommand(["scp", "-q", RemoteProof, str(LocalProof)]),
                                       capture_output=True, text=True, timeout=5)
            if CopyProof.returncode == 0:
                break
            time.sleep(0.5)
        else:
            raise RuntimeError("worker restricted evidence preflight timed out before wake")
    finally:
        subprocess.run(BindCommand(["ssh", "-o", "BatchMode=yes", MachineBinding['SshAlias'], "schtasks",
                        "/Delete", "/TN", TaskName, "/F"]),
                       capture_output=True, text=True, timeout=10)
    Proof = json.loads(LocalProof.read_text(encoding="utf-8"))
    if Proof.get("ExitCode") != 0:
        raise RuntimeError("worker restricted evidence preflight failed before wake: " +
                           str(Proof.get("Error", Proof.get("Stderr", "")))[:300])
    RequireProof(Proof, RunId, "WORKER", WORKER_SID)
    return Proof


def Digest(File):
    with Path(File).open("rb") as Stream:
        return hashlib.file_digest(Stream, "sha256").hexdigest().upper()


def StopWorkerBroker(Stage):
    Label, RunId = Stage["Label"], Stage["RunId"]
    Command = ["ssh", "-o", "BatchMode=yes", MachineBinding['SshAlias'], "powershell",
               "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
               WORKER_ARTIFACT + "/" + Label + "/Stop-WorkerSocketBroker.ps1",
               "-Label", Label, "-RunId", RunId]
    return subprocess.run(BindCommand(Command), capture_output=True, text=True, timeout=20)


def RunWorkerSocketPreflight(Stage, Artifact):
    Label, RunId = Stage["Label"], Stage["RunId"]
    if not re.fullmatch(r"[0-9a-f]{16}", Label) or str(uuid.UUID(RunId)) != RunId:
        raise ValueError("invalid worker socket identity")
    Source = Path(__file__).parent
    Config = Path(Stage["Physical"]) / "server.json"
    BrokerConfig = Artifact / "server-broker.json"
    shutil.copy2(Config, BrokerConfig)
    Restrict(BrokerConfig)
    Manifest = Artifact / "broker-manifest.json"
    Manifest.write_text(json.dumps({"Label": Label, "RunId": RunId,
                                    "ToolSHA256": Stage["ToolSHA256"],
                                    "ConfigSHA256": Digest(BrokerConfig),
                                    "PackageSHA256": Stage["PackageSHA256"]},
                                   indent=2) + "\n", encoding="utf-8")
    Restrict(Manifest)
    Files = ("worker_socket_broker.py", "worker_socket_preflight.py",
             "worker_socket_preflight_launcher.py", "Start-WorkerSocketBroker.ps1",
             "Start-WorkerSocketPreflight.ps1", "Stop-WorkerSocketBroker.ps1",
             "Check-WorkerControlTunnel.ps1", "Check-WorkerPhysicalIdle.ps1")
    Remote = (MachineBinding['SshAlias'] + ':') + WORKER_ARTIFACT + "/" + Label + "/"
    subprocess.run(BindCommand(["scp", "-q", *(str(Source / Name) for Name in Files),
                    str(BrokerConfig), str(Manifest), Remote]),
                   check=True, capture_output=True, text=True, timeout=20)
    PreflightTask = "Gargantuan3L-SocketPreflight-" + Label
    BrokerStarted = False
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as Listener:
        Listener.bind(((MachineBinding['Endpoints']['Client']['Address']), 39451))
        Listener.listen(1)
        Listener.settimeout(30)
        try:
            Start = ["ssh", "-o", "BatchMode=yes", MachineBinding['SshAlias'], "powershell",
                     "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                     WORKER_ARTIFACT + "/" + Label + "/Start-WorkerSocketBroker.ps1",
                     "-Label", Label, "-ManifestSHA256", Digest(Manifest),
                     "-BrokerSHA256", Digest(Source / "worker_socket_broker.py")]
            BrokerStarted = True
            subprocess.run(BindCommand(Start), check=True, capture_output=True, text=True, timeout=20)
            Preflight = ["ssh", "-o", "BatchMode=yes", MachineBinding['SshAlias'], "powershell",
                         "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                         WORKER_ARTIFACT + "/" + Label + "/Start-WorkerSocketPreflight.ps1",
                         "-Label", Label, "-RunId", RunId]
            subprocess.run(BindCommand(Preflight), check=True, capture_output=True, text=True, timeout=20)
            LocalProof = Artifact / "worker-socket-restricted-proof.json"
            RemoteProof = Remote + "worker-socket-restricted-proof.json"
            Deadline = time.monotonic() + 35
            while time.monotonic() < Deadline:
                Copy = subprocess.run(BindCommand(["scp", "-q", RemoteProof, str(LocalProof)]),
                                      capture_output=True, text=True, timeout=5)
                if Copy.returncode == 0:
                    break
                time.sleep(0.25)
            else:
                raise TimeoutError("restricted worker socket proof timed out")
            Connection, Peer = Listener.accept()
            Connection.close()
            if Peer[0] != (MachineBinding['Endpoints']['Worker']['Address']):
                raise ValueError("unexpected socket preflight peer")
            BrokerProof = Artifact / "worker-socket-broker-proof.json"
            subprocess.run(BindCommand(["scp", "-q", Remote + BrokerProof.name, str(BrokerProof)]),
                           check=True, capture_output=True, text=True, timeout=5)
            Proof = json.loads(LocalProof.read_text(encoding="utf-8"))
            Broker = json.loads(BrokerProof.read_text(encoding="utf-8"))
            if (Proof.get("ExitCode") != 0 or not Proof.get("Success") or
                    Proof.get("Sid") != WORKER_SID or Proof.get("IsAdmin") or
                    Proof.get("RunId") != RunId or Proof.get("Label") != Label or
                    Proof.get("Socket") != Broker or not Broker.get("Success") or
                    Broker.get("Bind") != [(MachineBinding['Endpoints']['Worker']['Address']), 0] or
                    Broker.get("Connect") != [(MachineBinding['Endpoints']['Client']['Address']), 39451]):
                raise RuntimeError("worker restricted socket capability preflight failed")
            return {"Restricted": Proof, "Broker": Broker}
        except BaseException:
            if BrokerStarted:
                StopWorkerBroker(Stage)
            raise
        finally:
            subprocess.run(BindCommand(["ssh", "-o", "BatchMode=yes", MachineBinding['SshAlias'], "schtasks",
                            "/Delete", "/TN", PreflightTask, "/F"]),
                           capture_output=True, timeout=10)


def ReadStage(Artifact):
    Setup = json.loads((Artifact / "setup.json").read_text(encoding="utf-8"))
    Stage = json.loads((Artifact / "stage.json").read_text(encoding="utf-8"))
    ControlOnly = Stage.get("ControlPreflight", False)
    if type(ControlOnly) is not bool:
        raise ValueError("invalid control preflight stage mode")
    if ControlOnly:
        if not IsInteractive(Stage):
            raise ValueError("control preflight requires the interactive child profile")
        WorkflowItem = Workflow(json.loads(Path(Setup["WorkflowFile"]).read_text(encoding="utf-8")))
        if (WorkflowItem.Value["SchemaId"] != "gargantuan.four-client-control-preflight" or
                WorkflowItem.Hash != Stage["WorkflowHash"]):
            raise ValueError("lifecycle workflow does not match control preflight mode")
        ClientPhysical = json.loads((Artifact / "client-physical.json").read_text(encoding="utf-8"))
        if ClientPhysical.get("Role") != "CLIENT" or ClientPhysical.get("ControlOnly") is not True:
            raise ValueError("client physical adapter is not control-only")
    if IsInteractive(Stage):
        Expected = "physical-qualification-interactive"
        ClientConfig = json.loads(Path(Stage["ClientConfig"]).read_text(encoding="utf-8"))
        WorkerConfig = json.loads((Artifact / "server-daemon.json").read_text(encoding="utf-8"))
        WorkerPhysical = json.loads((Artifact / "server-physical.json").read_text(encoding="utf-8"))
        if (ClientConfig.get("Profile") != Expected or ClientConfig.get("EndpointId") != "CLIENT" or
                WorkerConfig.get("Profile") != Expected or WorkerConfig.get("EndpointId") != "SERVER" or
                WorkerPhysical.get("Role") != "SERVER" or "BrokerLabel" in WorkerPhysical or
                (WorkerPhysical.get("ControlOnly") is True) != ControlOnly or
                WorkerPhysical.get("RunId") != Stage["RunId"]):
            raise ValueError("interactive stage still depends on a restricted endpoint")
    Physical = Path(Stage["Physical"])
    if (Physical.parent != Path(r"C:\Sandbox\Codex\Evidence\physical-qualifier") or
            Physical.name != "lifecycle-" + Stage["Label"]):
        raise ValueError("unapproved physical evidence directory")
    return Setup, Stage


def Preflight(Artifact):
    _, Stage = ReadStage(Artifact)
    if IsInteractive(Stage):
        ClientProof = RunClientPreflight(Stage, Artifact)
        WorkerProof = RunInteractiveWorkerPreflight(Stage, Artifact)
        Proofs = {"CLIENT": ClientProof, "WORKER": WorkerProof}
        SocketProof = WorkerProof["Lan"]
    else:
        Proofs = RequireEvidenceReady(Stage, Artifact, RunClientPreflight, RunWorkerPreflight)
        SocketProof = RunWorkerSocketPreflight(Stage, Artifact)
    Ready = {"RunId": Stage["RunId"], "TimestampUnixMs": time.time_ns() // 1000000,
             "QualificationProfile": Stage.get("QualificationProfile", "RESTRICTED"),
             "Proofs": Proofs, "Socket": SocketProof}
    (Artifact / "evidence-ready.json").write_text(
        json.dumps(Ready, indent=2) + "\n", encoding="utf-8")
    print("[Qualification:Evidence] Both evidence and worker LAN preflights PASS before lifecycle daemon start", flush=True)


def VerifyReady(Artifact, Stage):
    Ready = json.loads((Artifact / "evidence-ready.json").read_text(encoding="utf-8"))
    AgeMs = time.time_ns() // 1000000 - Ready["TimestampUnixMs"]
    if Ready["RunId"] != Stage["RunId"] or not 0 <= AgeMs <= 300000:
        raise ValueError("evidence readiness proof missing, stale or mismatched")
    if Ready.get("QualificationProfile") != Stage.get("QualificationProfile", "RESTRICTED"):
        raise ValueError("qualification profile changed after preflight")
    Sids = (("CLIENT", CLIENT_INTERACTIVE_SID), ("WORKER", WORKER_INTERACTIVE_SID)) if IsInteractive(Stage) else (("CLIENT", CLIENT_SID), ("WORKER", WORKER_SID))
    for Role, Sid in Sids:
        RequireProof(Ready["Proofs"][Role], Stage["RunId"], Role, Sid)
    Socket = Ready.get("Socket", {})
    if IsInteractive(Stage):
        if (Ready["Proofs"]["WORKER"].get("Lan") != Socket or
                Socket.get("Success") is not True or
                Socket.get("Connect") != [(MachineBinding['Endpoints']['Client']['Address']), 39451]):
            raise ValueError("interactive worker LAN readiness proof missing")
    else:
        Restricted, Broker = Socket.get("Restricted", {}), Socket.get("Broker", {})
        if (not Restricted.get("Success") or Restricted.get("IsAdmin") or
                Restricted.get("Sid") != WORKER_SID or Restricted.get("RunId") != Stage["RunId"] or
                Restricted.get("Socket") != Broker or not Broker.get("Success") or
                Broker.get("Connect") != [(MachineBinding['Endpoints']['Client']['Address']), 39451]):
            raise ValueError("worker socket readiness proof missing or mismatched")
    Physical = Path(Stage["Physical"])
    ClientStamp = json.loads((Physical / "preflight.json").read_text(encoding="utf-8"))
    if ClientStamp != Ready["Proofs"]["CLIENT"]:
        raise ValueError("client evidence stamp changed after preflight")
    WorkerRun = (r"C:\GargantuanQualification\physical-qualifier-service-evidence\lifecycle-" +
                 Stage["Label"])
    WorkerPresence = subprocess.run(
        BindCommand(["ssh", "-o", "BatchMode=yes", MachineBinding['SshAlias'], "powershell", "-NoProfile",
         "-Command", "Test-Path -LiteralPath " + WorkerRun]),
        check=True, capture_output=True, text=True, timeout=10)
    if WorkerPresence.stdout.strip() != "False":
        raise ValueError("worker evidence directory was used after preflight")
    return Ready


def RequireWorkerPhysicalIdle(Stage, Artifact):
    Command = ["ssh", "-o", "BatchMode=yes", MachineBinding['SshAlias'], "powershell",
               "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
               WORKER_ARTIFACT + "/" + Stage["Label"] + "/Check-WorkerPhysicalIdle.ps1"]
    Result = subprocess.run(BindCommand(Command), capture_output=True, text=True, timeout=15)
    if Result.returncode:
        raise RuntimeError("worker physical idle preflight failed: " + Result.stderr[-300:])
    try:
        Report = json.loads(Result.stdout.strip().splitlines()[-1])
    except (ValueError, IndexError) as Error:
        raise RuntimeError("worker physical idle report malformed") from Error
    if (Report.get("CaptureService") != "Running" or Report.get("CaptureActiveRun") is not False or
            Report.get("PacketMonitor") != "Stopped" or Report.get("PacketFilters") != "None" or
            Report.get("WindowsTrace") != "Stopped" or
            Report.get("Udp39450") != "Unbound" or
            not 0 <= time.time_ns() // 1000000 - Report.get("TimestampUnixMs", -1) <= 30000):
        raise ValueError("worker physical prerequisite is not idle")
    (Artifact / "worker-physical-idle.json").write_text(
        json.dumps(Report, indent=2) + "\n", encoding="utf-8")
    return Report


def RunLifecycle(Setup, Stage, Artifact, Tunnel):
    WorkflowItem = Workflow(json.loads(Path(Setup["WorkflowFile"]).read_text(encoding="utf-8")))
    NowMs = time.time_ns() // 1000000
    Notices = {Role: {"Version": 1, "EndpointId": Item["EndpointId"],
                      "RunId": str(uuid.uuid4()), "Generation": str(uuid.uuid4()),
                      "ExpiresUnixMs": NowMs + WorkflowItem.Value["RegistrationTimeout"] * 1000}
               for Role, Item in Setup["Endpoints"].items()}
    Keys = {Role: LoadKey(Item["KeyFile"]) for Role, Item in Setup["Endpoints"].items()}
    Local = {Role: {"EndpointId": Item["EndpointId"], "PeerIp": "127.0.0.1",
                    **Bootstrap(Notices[Role], Keys[Role])}
             for Role, Item in Setup["Endpoints"].items()}
    Assignment = Assignments(WorkflowItem, Local, {})
    for Role, Item in Setup["Endpoints"].items():
        Notices[Role]["RunId"] = Assignment.RunId
        Assignment.Entries[Item["EndpointId"]]["Local"].update(Bootstrap(Notices[Role], Keys[Role]))
    Clients = {Role: Client("127.0.0.1", Item["LifecyclePort"], Item["EndpointId"], Keys[Role])
               for Role, Item in Setup["Endpoints"].items()}
    Evidence = Path(Setup["Evidence"]) / Assignment.RunId
    Evidence.mkdir(parents=True, exist_ok=False)
    Ready = threading.Event()
    Codes = {}
    Samples = []

    def Coordinator():
        Codes["Host"] = Host("127.0.0.1", Setup["ControlPort"], Assignment,
                             Journal(Evidence / "host"), lambda Port: Ready.set())

    Thread = threading.Thread(target=Coordinator, name="PhysicalLifecycleHost")
    Thread.start()
    try:
        if not Ready.wait(3):
            raise RuntimeError("Agent Coordinator host did not listen")
        for Role, Item in Clients.items():
            Presence = Item.GetPresence()
            Samples.append({"Role": Role, "Stage": "before", "Presence": Presence})
            if Presence["Status"] != "OFFLINE":
                raise ValueError("physical endpoint agent is not offline")
        Tunnel.RequireAlive()
        for Role, Item in Clients.items():
            Item.StartAgent(Notices[Role])
        Deadline = time.monotonic() + 250
        Final = {}
        while time.monotonic() < Deadline and len(Final) < len(Clients):
            for Role, Item in Clients.items():
                if Role in Final:
                    continue
                Presence = Item.GetAgentStatus(Notices[Role]["Generation"])
                if Presence["Status"] in ("IDLE", "FAILED", "NEEDS_USER"):
                    Final[Role] = Presence
                Samples.append({"Role": Role, "Stage": "observed", "Presence": Presence})
            if Codes.get("Host") == 1 and all(Role in Final for Role in Clients):
                break
            time.sleep(0.5)
        Thread.join(5)
        Success = (not Thread.is_alive() and Codes.get("Host") == 0 and
                   all(Final.get(Role, {}).get("Status") == "IDLE" for Role in Clients))
        Report = {"Success": Success, "LifecycleRunId": Assignment.RunId,
                  "Codes": Codes, "Final": Final, "Samples": Samples}
        if Stage.get("ControlPreflight"):
            Report["Classification"] = "CONTROL_PREFLIGHT_ONLY"
        (Evidence / "qualification.json").write_text(json.dumps(Report, indent=2) + "\n", encoding="utf-8")
        print("[Coordinator:Lifecycle] " + ("PASS" if Success else "FAIL") + " " + str(Evidence), flush=True)
        return 0 if Success else 1
    finally:
        for Role, Item in Clients.items():
            try:
                Item.StopAgent(Notices[Role]["Generation"])
            except (OSError, ValueError):
                pass
        Thread.join(WorkflowItem.Value["RegistrationTimeout"] + 2)


def Main(Artifact):
    Setup, Stage = ReadStage(Artifact)
    try:
        VerifyReady(Artifact, Stage)
        RequireWorkerPhysicalIdle(Stage, Artifact)
        ClientItem = Setup["Endpoints"]["CLIENT"]
        ClientPresence = Client("127.0.0.1", ClientItem["LifecyclePort"],
                                ClientItem["EndpointId"], LoadKey(ClientItem["KeyFile"])).GetPresence()
        if (ClientPresence.get("EndpointId") != ClientItem["EndpointId"] or
                ClientPresence.get("Status") != "OFFLINE"):
            raise ValueError("client lifecycle endpoint is not ready before assignment")
        with TunnelSession(Setup, Stage, Artifact) as Tunnel:
            ServerKey = LoadKey(Setup["Endpoints"]["SERVER"]["KeyFile"])
            Tunnel.Preflight(ServerKey, Client)
            print("[Qualification:Tunnel] Forward and reverse handshakes PASS before assignment", flush=True)
            return RunLifecycle(Setup, Stage, Artifact, Tunnel)
    finally:
        if not IsInteractive(Stage):
            Clean = StopWorkerBroker(Stage)
            if Clean.returncode:
                if sys.exc_info()[0] is None:
                    raise RuntimeError("worker broker cleanup failed: " + Clean.stderr[-300:])
                print("[Qualification:Socket] Worker broker cleanup failed: " +
                      Clean.stderr[-300:], flush=True)


if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[1] not in ("preflight", "run"):
        raise SystemExit("usage: run_one_client_lifecycle.py preflight|run STAGED_ARTIFACT_DIRECTORY")
    Artifact = Path(sys.argv[2]).resolve(strict=True)
    raise SystemExit(Preflight(Artifact) if sys.argv[1] == "preflight" else Main(Artifact))
