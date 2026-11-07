"""One-use evidence and LAN preflight in the logged-in worker user session."""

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
from pathlib import Path
import re
import socket
import sys
import time
import uuid

from evidence_preflight import Probe


ARTIFACTS = Path(r"C:\Sandbox\Codex\Artifacts\gargantuan-3l-physical")
EVIDENCE = Path(r"C:\GargantuanQualification\physical-qualifier-service-evidence")
CONFIGS = Path(r"C:\Sandbox\Codex\Evidence\physical-qualifier")
WORKER_SID = MachineBinding['Endpoints']['Worker']['InteractiveSid']


def Main(Label, RunId):
    if not re.fullmatch(r"[0-9a-f]{16}", Label) or str(uuid.UUID(RunId)) != RunId:
        raise ValueError("invalid interactive preflight identity")
    Output = ARTIFACTS / Label / "worker-interactive-preflight.json"
    if Output.exists():
        raise ValueError("interactive worker preflight already consumed")
    try:
        Report = Probe(EVIDENCE / ("lifecycle-" + Label), RunId, "WORKER",
                       WORKER_SID, CONFIGS / ("lifecycle-" + Label) / "server.json")
        if not Report["Success"]:
            raise RuntimeError("worker evidence write check failed: " +
                               str(Report.get("FailureStep")))
        Nonce = uuid.uuid4().hex
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as Connection:
            Connection.bind(((MachineBinding['Endpoints']['Worker']['Address']), 0))
            Connection.settimeout(5)
            Connection.connect(((MachineBinding['Endpoints']['Client']['Address']), 39451))
            Connection.sendall((json.dumps({"Label": Label, "RunId": RunId,
                                            "Nonce": Nonce}) + "\n").encode("ascii"))
            Answer = json.loads(Connection.makefile("rb").readline(512))
            if Answer != {"Nonce": Nonce}:
                raise ValueError("main LAN challenge echo mismatch")
        Report["Lan"] = {"Bind": [(MachineBinding['Endpoints']['Worker']['Address']), 0],
                         "Connect": [(MachineBinding['Endpoints']['Client']['Address']), 39451],
                         "Nonce": Nonce, "Success": True}
        Report["Label"] = Label
        Report["CompletedUnixMs"] = time.time_ns() // 1000000
        Report["ExitCode"] = 0
    except Exception as Error:
        Report = {"Success": False, "Label": Label, "RunId": RunId,
                  "Error": str(Error), "ExitCode": 1}
    Output.write_text(json.dumps(Report, indent=2) + "\n", encoding="utf-8")
    return Report["ExitCode"]


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit("usage: worker_interactive_preflight_launcher.py LABEL RUN_ID")
    raise SystemExit(Main(sys.argv[1], sys.argv[2]))
