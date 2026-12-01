# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""One installed application host/guest attempt over the existing private SSH pipe.

Plan is read-only. Run starts worker host + local guest; remote is SSH-internal.
No admission frame, raw role pipe, proof environment or grant is persisted.
"""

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


import argparse
import hashlib
import json
import os
from pathlib import Path
import queue
import re
import socket
import subprocess
import sys
import threading
import time

import StandaloneAuthenticatedSpatial as Spatial


HostAddress, GuestAddress = (MachineBinding['Endpoints']['Worker']['Address']), (MachineBinding['Endpoints']['Client']['Address'])
Scope = "PhysicalNonLoopback"
SourceFiles = ("StandaloneAuthenticatedSpatialPhysical.py", "StandaloneAuthenticatedSpatial.py",
               "StandalonePhysicalHost.py", "StandaloneHostInvitations.py",
               "SpatialConstructionPackageSession.py", "RuntimeDistributionQualification.py")
TerminalControl = {"ControllerTerminal": True}


def ListenerPort(Value):
    if not Value.isascii() or not Value.isdecimal() or len(Value) > 5 or int(Value) > 65535:
        raise argparse.ArgumentTypeError("listener port must be 0..65535")
    return int(Value)


def Digest(File):
    return hashlib.sha256(Path(File).read_bytes()).hexdigest()


def SourceHashes():
    return {Name: Digest(Path(__file__).parent / Name) for Name in SourceFiles}


def RemotePath(Value):
    # These strings enter cmd.exe through OpenSSH. Keep the worker's trusted
    # fixed-root argv free of shell metacharacters, whitespace and traversal.
    if not re.fullmatch(r"C:/Sandbox/Codex/[A-Za-z0-9_./-]+", Value) or any(Part in (".", "..") for Part in Value.split("/")):
        raise ValueError("worker path must be a simple absolute sandbox path")
    return Value


def LocalPath(Value):
    Root = Path(MachineBinding['Paths']['ClientPrivateRoot']).resolve()
    Result = Path(Value).resolve()
    if not Result.is_relative_to(Root) or Result == Root:
        raise ValueError("local evidence must remain inside the creator maturity task root")
    return Result


def BoundAddress(Address):
    # Verifies this endpoint owns the expected normal-LAN address. This does not
    # claim packet capture or establish a particular physical NIC route.
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as Probe:
        Probe.bind((Address, 0))


def ReadFixture(File):
    if Path(File).stat().st_size > 65_536:
        raise RuntimeError("fixture metadata exceeds its bound")
    Value = json.loads(Path(File).read_bytes())
    if Value.get("Profile") != "AuthenticatedSpatialGSES22" or Value.get("Configuration") != "Release":
        raise RuntimeError("expected the admitted Release spatial fixture")
    for Name in ("ServerManifestSha256", "GuestManifestSha256"):
        if not re.fullmatch(r"[0-9a-f]{64}", Value.get(Name, "")):
            raise RuntimeError("fixture manifest identity is invalid")
    return Value


class ControllerInput:
    """One persistent bounded reader makes EOF observable during role waits."""
    def __init__(self, Pipe):
        self.Frames = queue.Queue(maxsize=4)
        self.Closed, self.Invalid = threading.Event(), threading.Event()
        self.Retiring, self.Terminal = threading.Event(), threading.Event()
        def Read():
            try:
                while Line := Pipe.readline(4097):
                    Frame = Spatial.DecodePrivateFrame(Line)
                    if "ControllerTerminal" in Frame:
                        if (not self.Retiring.is_set() or set(Frame) != set(TerminalControl)
                                or Frame["ControllerTerminal"] is not True):
                            raise RuntimeError("unexpected controller terminal")
                        self.Terminal.set()
                        return  # Never issue another buffered read after terminal.
                    if self.Retiring.is_set():
                        raise RuntimeError("non-terminal input during controller retirement")
                    self.Frames.put(Frame, timeout=0.2)
            except Exception:
                self.Invalid.set()
            finally:
                self.Closed.set()
        self.Thread = threading.Thread(target=Read, daemon=True)
        self.Thread.start()

    def BeginRetirement(self):
        self.Retiring.set()
        if self.Invalid.is_set() or self.Closed.is_set() or not self.Frames.empty():
            raise RuntimeError("controller retirement state rejected")

    def JoinTerminal(self, Seconds=2):
        self.Thread.join(timeout=Seconds)
        if self.Thread.is_alive() or self.Invalid.is_set() or not self.Terminal.is_set():
            raise RuntimeError("controller terminal reader did not retire")

    def Check(self, Deadline):
        if self.Invalid.is_set():
            raise RuntimeError("private controller input rejected")
        if self.Closed.is_set():
            raise EOFError("private controller input closed")
        if time.monotonic() >= Deadline:
            raise TimeoutError("physical controller deadline expired")

    def Receive(self, Deadline):
        while True:
            self.Check(Deadline)
            try:
                return self.Frames.get(timeout=min(0.05, max(0.001, Deadline - time.monotonic())))
            except queue.Empty:
                pass


class JobWatch:
    """Retire native children even if the main thread blocks writing a pipe."""
    def __init__(self, Job, Deadline, Input=None):
        self.Cancel = threading.Event()
        def Watch():
            while not self.Cancel.wait(0.05):
                if time.monotonic() >= Deadline or (Input and (Input.Closed.is_set() or Input.Invalid.is_set())):
                    if Job.Handle:
                        Job.Terminate(Job.Handle, 1)
                    return
        self.Thread = threading.Thread(target=Watch, daemon=True)
        self.Thread.start()

    def Stop(self):
        self.Cancel.set()
        self.Thread.join(timeout=1)
        if self.Thread.is_alive():
            raise RuntimeError("owned job watchdog did not retire")


def ReceiveRole(Role, Input, Deadline):
    while True:
        Input.Check(Deadline)
        if not Input.Frames.empty():
            raise RuntimeError("out-of-state controller input")
        try:
            Valid, Line = Role.Frames.get(timeout=0.05)
        except queue.Empty:
            continue
        if not Valid:
            raise RuntimeError("private installed role output closed")
        return Spatial.DecodePrivateFrame(Line)


def ReadyValue(Package, Evidence):
    Fixture = ReadFixture(Package / "HostFixture.json")
    if Digest(Package / "Server/game.package.json") != Fixture["ServerManifestSha256"]:
        raise RuntimeError("worker Server manifest differs from fixture")
    return dict(Type="RemoteReady", Host=socket.gethostname(), Address=HostAddress,
                FixtureSha256=Digest(Package / "HostFixture.json"), SourceHashes=SourceHashes(),
                ServerManifestSha256=Fixture["ServerManifestSha256"],
                GuestManifestSha256=Fixture["GuestManifestSha256"], Evidence=str(Evidence))


def CheckReady(Value, Fixture, FixtureFile, ExpectedHost, ExpectedEvidence):
    Keys = {"Type", "Host", "Address", "FixtureSha256", "SourceHashes", "ServerManifestSha256", "GuestManifestSha256", "Evidence"}
    if not isinstance(Value, dict) or set(Value) != Keys or Value.get("Type") != "RemoteReady":
        raise RuntimeError("worker readiness schema differs")
    if (Value["Host"].casefold() != ExpectedHost.casefold() or Value["Host"].casefold() == socket.gethostname().casefold()
            or Value["Address"] != HostAddress or Value["SourceHashes"] != SourceHashes()
            or Value["FixtureSha256"] != Digest(FixtureFile)
            or Value["ServerManifestSha256"] != Fixture["ServerManifestSha256"]
            or Value["GuestManifestSha256"] != Fixture["GuestManifestSha256"]
            or Value["Evidence"].replace("\\", "/").casefold() != ExpectedEvidence.casefold()):
        raise RuntimeError("worker source/package/endpoint identity differs")


def CheckPublish(Value, Fixture, ExpectedHost, ExpectedPort=0):
    if (not isinstance(Value, dict) or Value.get("Action") != "Publish" or Value.get("Source") != "LAN"
            or Value.get("HostName", "").casefold() != ExpectedHost.casefold()
            or Value.get("PackageSHA256") != Fixture["ServerManifestSha256"]
            or not re.fullmatch(r"[0-9a-f]{32}", Value.get("SessionID", ""))):
        raise RuntimeError("native publish identity differs")
    Address, Port = Value.get("Endpoint", "").rsplit(":", 1)
    if Address != HostAddress or not Port.isdecimal() or not 0 < int(Port) <= 65535:
        raise RuntimeError("native endpoint differs from normal LAN")
    if ExpectedPort and int(Port) != ExpectedPort:
        raise RuntimeError("native endpoint differs from the explicitly selected port")


def CheckGuest(Value, Fixture, SessionId, Hostname):
    Result = Spatial.PublicReceipt("Guest", Value, Scope)
    if (Result["SessionID"] != SessionId or Result["GuestManifestSha256"] != Fixture["GuestManifestSha256"]
            or Result["Guest"].casefold() != Hostname.casefold()):
        raise RuntimeError("physical guest identity differs")
    return Result


def CheckHost(Value, Fixture, SessionId, Endpoint, Hostname, Guest):
    Result = Spatial.PublicReceipt("Host", Value, Scope)
    if (Result["SessionID"] != SessionId or Result["Endpoint"] != Endpoint
            or Result["Host"].casefold() != Hostname.casefold() or Result["Guest"].casefold() != Guest.casefold()
            or Result["GuestManifestSha256"] != Fixture["GuestManifestSha256"]
            or Result["ServerManifestSha256"] != Fixture["ServerManifestSha256"]):
        raise RuntimeError("physical host identity differs")
    return Result


def FinishRole(Role):
    if Role is None:
        return
    Done, Failed = threading.Event(), []
    def Finish():
        try:
            Role.Finish()
        except BaseException:
            Failed.append(True)
        finally:
            Done.set()
    # Closing a redirected pipe can contend with its reader's IO lock. Keep
    # that operation outside the controller thread after owned-job retirement.
    threading.Thread(target=Finish, daemon=True).start()
    if not Done.wait(10):
        raise TimeoutError("owned role handle retirement exceeded its bound")
    if Failed:
        raise RuntimeError("owned role handle retirement failed")


def FinishAcceptedRoles(RemoteRole, GuestRole, Deadline, Evidence):
    # RemoteComplete + Host have been validated; the worker is now armed for
    # one exact terminal frame. Unlike SSH EOF, this data ends the buffered
    # reader without another read and is explicitly joined before remote exit.
    RemoteRole.Send(TerminalControl)
    RemoteRole.Process.stdin.close()
    for Name, Role in (("Guest", GuestRole), ("RemoteSsh", RemoteRole)):
        Code = Role.Process.wait(timeout=min(7, max(0.001, Deadline - time.monotonic())))
        Evidence.setdefault("RoleExitCodes", {})[Name] = Code
        if Code:
            raise RuntimeError("installed physical " + Name + " process exited unsuccessfully")


def CleanupConfirmation(Value):
    if (not isinstance(Value, dict) or set(Value) != {"Type", "Succeeded", "CleanupEmpty", "Host", "FailurePhase"}
            or Value.get("Type") != "RemoteComplete" or type(Value.get("Succeeded")) is not bool
            or type(Value.get("CleanupEmpty")) is not bool):
        raise RuntimeError("remote cleanup schema differs")
    return Value["CleanupEmpty"]


def ReceiveRemote(Role, Deadline, Evidence):
    Value = Role.Receive(Deadline)
    if Value.get("Type") == "RemoteComplete":
        # A failure can finish the worker while we await Publish or Refresh.
        # Preserve its scoped cleanup acknowledgment before failing that phase.
        Evidence["RemoteCleanupConfirmed"] = CleanupConfirmation(Value)
        if not Value["Succeeded"]:
            Role.Send(TerminalControl)
            Role.Process.stdin.close()
            raise RuntimeError("worker stopped before physical acceptance")
    return Value


def Remote(Options):
    Deadline = time.monotonic() + Options.timeout
    Evidence = Path(Options.output)
    Evidence.mkdir(parents=True, exist_ok=False)
    Package = Path(Options.package)
    Job, Role, Watch, Input = None, None, None, None
    Result = dict(Version=1, TransportScope=Scope, Succeeded=False, CleanupEmpty=False, Host=socket.gethostname())
    Phase = "ControllerBarrier"
    try:
        Job = Spatial.RoleJob()
        Input = ControllerInput(sys.stdin.buffer)
        Watch = JobWatch(Job, Deadline, Input)
        if Input.Receive(Deadline) != {"ControllerReady": True}:
            raise RuntimeError("remote controller barrier rejected")
        if socket.gethostname().casefold() != Options.hostname.casefold():
            raise RuntimeError("unexpected worker hostname")
        BoundAddress(HostAddress)
        Ready = ReadyValue(Package, Evidence)
        Spatial.Physical.Send(Ready)
        if Input.Receive(Deadline) != {"Start": True}:
            raise RuntimeError("remote start barrier rejected")
        Phase = "NativePublish"
        Script = Path(__file__).with_name("StandaloneAuthenticatedSpatial.py")
        Role = Spatial.PrivateRole([sys.executable, "-B", Script, "host", "--controller-barrier",
            "--package", Package, "--profile", Evidence / "HostProfile", "--address", HostAddress,
            "--port", str(Options.host_port)], Job)
        Fixture = ReadFixture(Package / "HostFixture.json")
        Publish = ReceiveRole(Role, Input, Deadline)
        CheckPublish(Publish, Fixture, Options.hostname, Options.host_port)
        Spatial.Physical.Send(Publish)
        Phase = "NativeRefresh"
        Fresh = ReceiveRole(Role, Input, Deadline)
        if Fresh.get("Action") != "Refresh" or Fresh.get("SessionID") != Publish["SessionID"]:
            raise RuntimeError("native reconnect identity differs")
        Spatial.Physical.Send(Fresh)
        Phase = "GuestAcceptance"
        Guest = CheckGuest(Input.Receive(Deadline), Fixture, Publish["SessionID"], Options.guest_hostname)
        Role.Send(Guest)
        Phase = "HostReplayAndRetirement"
        Host = CheckHost(ReceiveRole(Role, Input, Deadline), Fixture, Publish["SessionID"], Publish["Endpoint"], Options.hostname, Guest["Guest"])
        Result.update(HostReceipt=Host, GuestReceipt=Guest, SourceHashes=Ready["SourceHashes"],
                      ServerManifestSha256=Fixture["ServerManifestSha256"], GuestManifestSha256=Fixture["GuestManifestSha256"])
        Code = Role.Process.wait(timeout=min(7, max(0.001, Deadline - time.monotonic())))
        Result["RoleExitCodes"] = {"Host": Code}
        if Code:
            raise RuntimeError("worker installed role failed")
        Phase = "NativeTeardown"
        Result["NaturalDrain"] = Spatial.NaturalDrain(Job, Deadline)
        if not Result["NaturalDrain"]["NaturalEmpty"]:
            raise RuntimeError("worker installed descendants remained active")
        Result["Succeeded"] = True
    except BaseException as Failure:
        Result.update(FailurePhase=Phase, FailureType=type(Failure).__name__)
    finally:
        if Role:
            Result.setdefault("RoleExitCodes", {}).setdefault("Host", Role.Process.poll())
        try:
            if Watch:
                Watch.Stop()
            Result["CleanupEmpty"] = Job.Shutdown() if Job else True
            FinishRole(Role)
        except BaseException:
            Result.update(CleanupEmpty=False, CleanupFailure=True)
        Result["Succeeded"] = Result["Succeeded"] and Result["CleanupEmpty"]
        try:
            if Input is None:
                raise RuntimeError("controller reader was not created")
            Input.BeginRetirement()
            Spatial.Physical.Send(dict(Type="RemoteComplete", Succeeded=Result["Succeeded"], CleanupEmpty=Result["CleanupEmpty"],
                                      Host=Result.get("HostReceipt"), FailurePhase=Result.get("FailurePhase")))
            Input.JoinTerminal()
            Result["ControllerReaderJoined"] = True
        except (OSError, ValueError, RuntimeError):
            Result.update(Succeeded=False, ControllerReaderJoined=False, ControllerRetirementFailure=True)
        Spatial.WriteJson(Evidence / "RemoteEvidence.json", Result)
    return 0 if Result["Succeeded"] else 1


def SshArguments(Options, GuestHostname):
    Script = RemotePath(Options.remote_source + "/StandaloneAuthenticatedSpatialPhysical.py")
    Command = [RemotePath(Options.remote_python), "-B", Script, "remote", "--package", RemotePath(Options.remote_package),
               "--output", RemotePath(Options.remote_output), "--hostname", Options.remote_hostname,
               "--guest-hostname", GuestHostname, "--timeout", str(Options.timeout),
               "--host-port", str(Options.host_port)]
    Command.extend(BindingArguments(Remote=True))
    for Text in (Options.remote_hostname, GuestHostname):
        if not re.fullmatch(r"[A-Za-z0-9_.-]{1,255}", Text):
            raise ValueError("endpoint hostname cannot enter remote argv")
    return ["ssh", "-4", "-T", "-o", "BatchMode=yes", "-o", "ConnectTimeout=10",
            "-o", "ServerAliveInterval=5", "-o", "ServerAliveCountMax=2", "-o", "Hostname=" + HostAddress,
            "-o", "HostKeyAlias=" + HostAddress, "-b", GuestAddress, MachineBinding['SshAlias'], " ".join(Command)]


def Run(Options):
    Root = LocalPath(Options.output)
    Root.mkdir(parents=True, exist_ok=False)
    Deadline = time.monotonic() + Options.timeout
    Job, RemoteRole, GuestRole, Watch = None, None, None, None
    Evidence = dict(Version=1, TransportScope=Scope, Succeeded=False, LocalCleanupEmpty=False,
                    RemoteCleanupConfirmed=False, HostAddress=HostAddress, GuestAddress=GuestAddress,
                    GuestHostname=socket.gethostname(), ExpectedHost=Options.remote_hostname,
                    RemoteEvidence=Options.remote_output + "/RemoteEvidence.json", SourceHashes=SourceHashes(),
                    PacketCaptureMeasured=False, InternetMeasured=False, VisualPresentationMeasured=False)
    Phase = "SourcePreflight"
    try:
        Fixture = ReadFixture(Options.fixture)
        if Digest(Options.guest_package / "game.package.json") != Fixture["GuestManifestSha256"]:
            raise RuntimeError("local guest manifest differs from staged fixture")
        BoundAddress(GuestAddress)
        Job = Spatial.RoleJob()
        Watch = JobWatch(Job, Deadline)
        Phase = "WorkerReady"
        RemoteRole = Spatial.PrivateRole(SshArguments(Options, socket.gethostname()), Job)
        Ready = ReceiveRemote(RemoteRole, Deadline, Evidence)
        CheckReady(Ready, Fixture, Options.fixture, Options.remote_hostname, Options.remote_output)
        RemoteRole.Send({"Start": True})
        Phase = "NativePublish"
        Publish = ReceiveRemote(RemoteRole, Deadline, Evidence)
        CheckPublish(Publish, Fixture, Options.remote_hostname, Options.host_port)
        Evidence["PublishedEndpoint"] = Publish["Endpoint"]
        Script = Path(__file__).with_name("StandaloneAuthenticatedSpatial.py")
        GuestRole = Spatial.PrivateRole([sys.executable, "-B", Script, "guest", "--controller-barrier",
            "--package", Options.guest_package, "--profile", Root / "GuestProfile", "--address", HostAddress], Job)
        GuestRole.Send(Publish)
        Phase = "NativeRefresh"
        Fresh = ReceiveRemote(RemoteRole, Deadline, Evidence)
        if (Fresh.get("Action") != "Refresh" or Fresh.get("SessionID") != Publish["SessionID"]
                or Fresh.get("GuestProof") in Publish.get("GuestProofs", [])):
            raise RuntimeError("fresh reconnect grant identity differs")
        GuestRole.Send(Fresh)
        Phase = "GuestAcceptance"
        Guest = CheckGuest(GuestRole.Receive(Deadline), Fixture, Publish["SessionID"], socket.gethostname())
        RemoteRole.Send(Guest)
        Phase = "RemoteRetirement"
        Complete = ReceiveRemote(RemoteRole, Deadline, Evidence)
        Evidence["RemoteCleanupConfirmed"] = CleanupConfirmation(Complete)
        if Complete["Succeeded"] is not True or not Evidence["RemoteCleanupConfirmed"]:
            raise RuntimeError("remote cleanup was not confirmed")
        Host = CheckHost(Complete["Host"], Fixture, Publish["SessionID"], Publish["Endpoint"], Options.remote_hostname, Guest["Guest"])
        Evidence.update(Host=Host, Guest=Guest, RemoteReady=Ready, FixtureSha256=Digest(Options.fixture))
        FinishAcceptedRoles(RemoteRole, GuestRole, Deadline, Evidence)
        Phase = "NativeTeardown"
        Evidence["NaturalDrain"] = Spatial.NaturalDrain(Job, Deadline)
        if not Evidence["NaturalDrain"]["NaturalEmpty"]:
            raise RuntimeError("local physical descendants remained active")
        Evidence["Succeeded"] = True
    except BaseException as Failure:
        Evidence.update(FailurePhase=Phase, FailureType=type(Failure).__name__)
    finally:
        # Public numeric dispositions only: no role output or admission frames.
        # None means the root had not exited before forced-cleanup admission.
        for Name, Role in (("Guest", GuestRole), ("RemoteSsh", RemoteRole)):
            if Role:
                Evidence.setdefault("RoleExitCodes", {}).setdefault(Name, Role.Process.poll())
        # Closing SSH stdin explicitly requests remote EOF cleanup before we
        # retire the local SSH job. A broken transport still has its own hard
        # remote deadline and kill-on-close job; absent confirmation stays unknown.
        if RemoteRole is not None:
            try:
                RemoteRole.Process.stdin.close()
                RemoteRole.Process.wait(timeout=10)
            except (OSError, ValueError, TimeoutError, subprocess.TimeoutExpired):
                pass
            # EOF failure cleanup can acknowledge an empty worker job even
            # though application acceptance failed. Persist only this boolean.
            for _ in range(4):
                if RemoteRole.Frames.empty():
                    break
                try:
                    Valid, Line = RemoteRole.Frames.get_nowait()
                    Value = Spatial.DecodePrivateFrame(Line) if Valid else {}
                    if Value.get("Type") == "RemoteComplete":
                        Evidence["RemoteCleanupConfirmed"] = CleanupConfirmation(Value)
                except (RuntimeError, queue.Empty):
                    pass
        try:
            if Watch:
                Watch.Stop()
            Evidence["LocalCleanupEmpty"] = Job.Shutdown() if Job else True
        except BaseException:
            Evidence["LocalCleanupEmpty"] = False
        for Role in (GuestRole, RemoteRole):
            try:
                FinishRole(Role)
            except BaseException:
                Evidence["LocalCleanupEmpty"] = False
        Evidence["Succeeded"] = Evidence["Succeeded"] and Evidence["LocalCleanupEmpty"] and Evidence["RemoteCleanupConfirmed"]
        Spatial.WriteJson(Root / "PhysicalEvidence.json", Evidence)
    print("[Spatial:Physical] " + ("Passed" if Evidence["Succeeded"] else "Failed") + "; receipt=" + str(Root / "PhysicalEvidence.json"))
    return 0 if Evidence["Succeeded"] else 1


def Main():
    Parser = argparse.ArgumentParser(description=__doc__)
    Modes = Parser.add_subparsers(dest="mode", required=True)
    for Name in ("plan", "run"):
        Command = Modes.add_parser(Name)
        Command.add_argument("--fixture", type=lambda Value: Path(Value).resolve(strict=True), required=True)
        Command.add_argument("--guest-package", type=lambda Value: Path(Value).resolve(strict=True), required=True)
        Command.add_argument("--output", required=True)
        Command.add_argument("--remote-source", type=RemotePath, required=True, help="worker directory containing the six source files")
        Command.add_argument("--remote-python", type=RemotePath, default="C:/Sandbox/Codex/Tools/python-3.12.6-controlled-v1/python.exe")
        Command.add_argument("--remote-package", type=RemotePath, required=True)
        Command.add_argument("--remote-output", type=RemotePath, required=True)
        Command.add_argument("--remote-hostname", default=MachineBinding['Endpoints']['Worker']['Hostname'])
        Command.add_argument("--timeout", type=int, choices=range(30, 181), default=120)
        Command.add_argument("--host-port", type=ListenerPort, default=0,
                             help="Optional exact UDP listener port; zero selects a free port")
    Internal = Modes.add_parser("remote", help=argparse.SUPPRESS)
    for Name in ("package", "output"):
        Internal.add_argument("--" + Name, type=RemotePath, required=True)
    Internal.add_argument("--hostname", required=True)
    Internal.add_argument("--guest-hostname", required=True)
    Internal.add_argument("--timeout", type=int, choices=range(30, 181), required=True)
    Internal.add_argument("--host-port", type=ListenerPort, default=0)
    Options = Parser.parse_args()
    if os.name != "nt":
        Parser.error("installed physical role ownership requires Windows")
    if Options.mode == "plan":
        LocalPath(Options.output)
        ReadFixture(Options.fixture)
        print(json.dumps(dict(Scope=Scope, Executed=False, HostAddress=HostAddress, GuestAddress=GuestAddress,
            GuestHostname=socket.gethostname(), ExpectedHost=Options.remote_hostname, SourceHashes=SourceHashes(),
            Command=SshArguments(Options, socket.gethostname())), indent=2))
        return 0
    return Remote(Options) if Options.mode == "remote" else Run(Options)


if __name__ == "__main__":
    sys.exit(Main())
