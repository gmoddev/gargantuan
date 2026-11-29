# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Stage installed authenticated spatial roles and run a bounded loopback gate.

Roles exchange private launcher frames through controller-owned local pipes or
an external physical orchestrator's encrypted SSH pipes. Never print/persist those
frames. Loopback evidence does not establish a physical or internet qualification.
"""
import argparse
from contextlib import ExitStack
import ctypes
from ctypes import wintypes
import hashlib
import ipaddress
import json
import math
import os
from pathlib import Path
import queue
import socket
import subprocess
import sys
import tempfile
import threading
import time
from uuid import uuid4

from RuntimeDistributionQualification import CodeNode, Node
from SpatialConstructionPackageSession import Build, Run, WriteJson
from StandaloneHostInvitations import InvitationChannel
import StandalonePhysicalHost as Physical


def DecodePrivateFrame(Line):
    # Error text must never contain a malformed frame or its one-use grant.
    if not isinstance(Line, bytes) or not Line.endswith(b"\n") or len(Line) > 4096:
        raise RuntimeError("private frame length or termination rejected")
    def Object(Pairs):
        Value = {}
        for Key, Item in Pairs:
            if Key in Value:
                raise ValueError("duplicate field")
            Value[Key] = Item
        return Value
    def Constant(_):
        raise ValueError("invalid numeric constant")
    try:
        Frame = json.loads(Line, object_pairs_hook=Object, parse_constant=Constant)
    except (UnicodeError, ValueError):
        raise RuntimeError("private frame encoding rejected") from None
    if not isinstance(Frame, dict):
        raise RuntimeError("private frame object required")
    return Frame


class RoleJob:
    """Own only this controller's role/Player/Server descendants on Windows."""
    def __init__(self):
        if os.name != "nt":
            raise RuntimeError("installed loopback roles require Windows job ownership")
        Native = ctypes.WinDLL("kernel32", use_last_error=True)
        def Bind(Name, Return, *Arguments):
            Method = getattr(Native, Name)
            Method.restype, Method.argtypes = Return, Arguments
            return Method
        H, D, P = wintypes.HANDLE, wintypes.DWORD, ctypes.c_void_p
        self.Create = Bind("CreateJobObjectW", H, P, wintypes.LPCWSTR)
        self.Assign = Bind("AssignProcessToJobObject", wintypes.BOOL, H, H)
        self.Set = Bind("SetInformationJobObject", wintypes.BOOL, H, ctypes.c_int, P, D)
        self.Query = Bind("QueryInformationJobObject", wintypes.BOOL, H, ctypes.c_int, P, D, P)
        self.Terminate = Bind("TerminateJobObject", wintypes.BOOL, H, wintypes.UINT)
        self.Close = Bind("CloseHandle", wintypes.BOOL, H)
        self.OpenProcess = Bind("OpenProcess", H, D, wintypes.BOOL, D)
        self.InJob = Bind("IsProcessInJob", wintypes.BOOL, H, H, ctypes.POINTER(wintypes.BOOL))
        self.Image = Bind("QueryFullProcessImageNameW", wintypes.BOOL, H, D, wintypes.LPWSTR, ctypes.POINTER(D))
        self.ExitCode = Bind("GetExitCodeProcess", wintypes.BOOL, H, ctypes.POINTER(D))
        class Limits(ctypes.Structure):
            _fields_ = [("ProcessTime", ctypes.c_int64), ("JobTime", ctypes.c_int64), ("Flags", D),
                        ("MinimumWorkingSet", ctypes.c_size_t), ("MaximumWorkingSet", ctypes.c_size_t),
                        ("ActiveLimit", D), ("Affinity", ctypes.c_size_t), ("Priority", D), ("Scheduling", D)]
        class Io(ctypes.Structure):
            _fields_ = [(Name, ctypes.c_uint64) for Name in ("Reads", "Writes", "Other", "ReadBytes", "WriteBytes", "OtherBytes")]
        class Extended(ctypes.Structure):
            _fields_ = [("Basic", Limits), ("Io", Io), ("ProcessMemory", ctypes.c_size_t), ("JobMemory", ctypes.c_size_t),
                        ("PeakProcessMemory", ctypes.c_size_t), ("PeakJobMemory", ctypes.c_size_t)]
        class Accounting(ctypes.Structure):
            _fields_ = [(Name, ctypes.c_int64) for Name in ("User", "Kernel", "PeriodUser", "PeriodKernel")] + [
                (Name, D) for Name in ("Faults", "Total", "Active", "Terminated")]
        self.Accounting = Accounting
        self.Handle = self.Create(None, None)
        self.Empty = False
        if not self.Handle:
            raise RuntimeError("owned role job could not be created")
        Value = Extended()
        Value.Basic.Flags = 0x2000  # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
        if not self.Set(self.Handle, 9, ctypes.byref(Value), ctypes.sizeof(Value)):
            self.Close(self.Handle)
            self.Handle = None
            raise RuntimeError("owned role job limits could not be installed")

    def Attach(self, Process):
        # The role waits for ControllerReady before it may create native children.
        if not self.Assign(self.Handle, int(Process._handle)):
            raise RuntimeError("owned role could not enter its cleanup job")

    def Active(self):
        Value = self.Accounting()
        if not self.Query(self.Handle, 1, ctypes.byref(Value), ctypes.sizeof(Value), None):
            raise RuntimeError("owned role job accounting unavailable")
        return Value.Active

    def Members(self):
        # Query only this owned job. Never enumerate system processes, argv or
        # environments; recheck membership before reading a process basename.
        for Capacity in (64, 256, 1024):
            class Ids(ctypes.Structure):
                _fields_ = [("Assigned", wintypes.DWORD), ("Count", wintypes.DWORD),
                            ("Values", ctypes.c_size_t * Capacity)]
            Value = Ids()
            if self.Query(self.Handle, 3, ctypes.byref(Value), ctypes.sizeof(Value), None):
                break
            if ctypes.get_last_error() != 234 or Capacity == 1024:
                raise RuntimeError("owned job process inventory unavailable")
        if Value.Count > Capacity:
            raise RuntimeError("owned job process inventory exceeded its bound")
        Result = []
        for Pid in Value.Values[:Value.Count]:
            Row = {"Pid": Pid}
            Process = self.OpenProcess(0x1000, False, Pid)
            if Process:
                try:
                    Owned = wintypes.BOOL()
                    if self.InJob(Process, self.Handle, ctypes.byref(Owned)) and Owned.value:
                        Buffer, Size = ctypes.create_unicode_buffer(32768), wintypes.DWORD(32768)
                        if self.Image(Process, 0, Buffer, ctypes.byref(Size)):
                            Row["Image"] = Path(Buffer.value).name[:255]
                        Code = wintypes.DWORD()
                        if self.ExitCode(Process, ctypes.byref(Code)):
                            Row["Exited"] = Code.value != 259
                    else:
                        Row["NoLongerInJob"] = True
                finally:
                    self.Close(Process)
            else:
                Row["ExitedOrUnavailable"] = True
            Result.append(Row)
        return Result

    def Shutdown(self):
        if self.Handle is None:
            return self.Empty
        try:
            if self.Active() and not self.Terminate(self.Handle, 1):
                raise RuntimeError("owned role job termination failed")
            Deadline = time.monotonic() + 6
            while self.Active() and time.monotonic() < Deadline:
                time.sleep(0.02)
            self.Empty = self.Active() == 0
            return self.Empty
        finally:
            self.Close(self.Handle)
            self.Handle = None


def NaturalDrain(Job, Deadline):
    """Observe an empty owned tree before forced cleanup can mask a leak."""
    Started = time.monotonic()
    Stop = min(Deadline, Started + 2)
    Active = Job.Active()
    Result = {"InitialActive": Active, "Samples": 1}
    def Snapshot():
        try:
            return Job.Members()
        except Exception:
            Result["MemberInventoryUnavailable"] = True
            return []
    Result["InitialMembers"] = Snapshot() if Active else []
    while Active and time.monotonic() < Stop:
        time.sleep(min(0.02, max(0, Stop - time.monotonic())))
        Active = Job.Active()
        Result["Samples"] += 1
    Result.update(NaturalEmpty=Active == 0, FinalActive=Active,
                  FinalMembers=Snapshot() if Active else [], Seconds=round(time.monotonic() - Started, 6))
    return Result


class PrivateRole:
    def __init__(self, Arguments, Job, PublicDiagnostics=None):
        self.Frames = queue.Queue(maxsize=4)
        self.DiagnosticBytes = 0
        # Staging never handles invitations or proof environments. Retain only
        # its bounded public output; host/guest pipes remain private by default.
        self.PublicDiagnostics = PublicDiagnostics
        self.PublicTail = bytearray()
        self.DiagnosticLock = threading.Lock()
        self.Process = subprocess.Popen([str(Value) for Value in Arguments], stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE if PublicDiagnostics is None else subprocess.STDOUT,
            creationflags=subprocess.CREATE_NO_WINDOW)
        try:
            Job.Attach(self.Process)
        except BaseException:
            self.Process.kill()
            self.Process.wait(timeout=5)
            for Pipe in (self.Process.stdin, self.Process.stdout, self.Process.stderr):
                if Pipe is not None:
                    Pipe.close()
            raise
        def ReadFrames():
            try:
                while Line := self.Process.stdout.readline(4097):
                    if not Line.endswith(b"\n") or len(Line) > 4096:
                        self.Frames.put((False, None), timeout=1)
                        return
                    self.Frames.put((True, Line), timeout=1)
            except (OSError, ValueError, queue.Full):
                pass
            finally:
                try:
                    self.Frames.put((False, None), timeout=1)
                except queue.Full:
                    pass
        def DrainDiagnostics(Pipe):
            # Never persist role stderr or private stdout. Public native Player
            # logs and typed receipts remain under the owned role profiles.
            try:
                while Data := Pipe.read(4096):
                    with self.DiagnosticLock:
                        self.DiagnosticBytes = min(1_048_577, self.DiagnosticBytes + len(Data))
                        if self.PublicDiagnostics is not None:
                            self.PublicTail.extend(Data)
                            del self.PublicTail[:-65_536]
            except (OSError, ValueError):
                pass
        self.Readers = [threading.Thread(target=ReadFrames, daemon=True) if PublicDiagnostics is None else
                        threading.Thread(target=DrainDiagnostics, args=(self.Process.stdout,), daemon=True)]
        if PublicDiagnostics is None:
            self.Readers.append(threading.Thread(target=DrainDiagnostics, args=(self.Process.stderr,), daemon=True))
        for Reader in self.Readers:
            Reader.start()
        self.Send({"ControllerReady": True})

    def Send(self, Frame):
        Bytes = json.dumps(Frame, allow_nan=False).encode("ascii") + b"\n"
        if len(Bytes) > 4096:
            raise RuntimeError("private relay frame exceeds its bound")
        try:
            self.Process.stdin.write(Bytes)
            self.Process.stdin.flush()
        except (OSError, ValueError):
            raise RuntimeError("private role input closed") from None

    def Receive(self, Deadline):
        try:
            Valid, Line = self.Frames.get(timeout=max(0.001, Deadline - time.monotonic()))
        except queue.Empty:
            raise TimeoutError("private role output deadline expired") from None
        if not Valid:
            raise RuntimeError("private role output closed or exceeded its bound")
        return DecodePrivateFrame(Line)

    def Finish(self):
        try:
            self.Process.wait(timeout=7)
        finally:
            # Drain completed public staging output before closing its handles.
            if self.PublicDiagnostics is not None:
                for Reader in self.Readers:
                    Reader.join(timeout=1)
            for Pipe in (self.Process.stdin, self.Process.stdout, self.Process.stderr):
                if Pipe is not None:
                    Pipe.close()
            for Reader in self.Readers:
                Reader.join(timeout=1)
            if self.PublicDiagnostics is not None:
                self.PublicDiagnostics.write_bytes(self.PublicTail)


def PublicReceipt(Role, Value, TransportScope="LoopbackProcesses"):
    Common = {"SessionID", "Guest", "GuestManifestSha256", "Spatial", "TransportScope", "Seconds"}
    Host = {"Endpoint", "Host", "ServerManifestSha256", "ReplayDenied", "Withdrawn", "DurableReplay"}
    Guest = {"GuestComplete", "Reconnected", "AuthorityAdvanced", "TerrainCollision", "GridQueryAndEdit", "PrivateDisclosureDenied"}
    Allowed = Common | (Host if Role == "Host" else Guest)
    if (TransportScope not in ("LoopbackProcesses", "PhysicalNonLoopback") or not isinstance(Value, dict)
            or set(Value) - Allowed or Value.get("TransportScope") != TransportScope):
        raise RuntimeError("unexpected public role receipt")
    Required = ("Spatial", "ReplayDenied", "Withdrawn", "DurableReplay") if Role == "Host" else (
        "Spatial", "GuestComplete", "Reconnected", "AuthorityAdvanced", "TerrainCollision", "GridQueryAndEdit", "PrivateDisclosureDenied")
    if any(Value.get(Name) is not True for Name in Required):
        raise RuntimeError("public role acceptance disposition failed")
    Identities = [("SessionID", 32), ("GuestManifestSha256", 64)]
    if Role == "Host":
        Identities.append(("ServerManifestSha256", 64))
    for Name, Length in Identities:
        Text = Value.get(Name)
        if not isinstance(Text, str) or len(Text) != Length or any(Character not in "0123456789abcdef" for Character in Text):
            raise RuntimeError("public role identity rejected")
    for Name in ("Guest", "Host") if Role == "Host" else ("Guest",):
        Text = Value.get(Name)
        if not isinstance(Text, str) or not 0 < len(Text) <= 255 or not Text.isascii() or any(ord(Character) < 32 or ord(Character) == 127 for Character in Text):
            raise RuntimeError("public endpoint identity rejected")
    if "Seconds" in Value and (type(Value["Seconds"]) not in (int, float) or not math.isfinite(Value["Seconds"]) or not 0 <= Value["Seconds"] <= 3600):
        raise RuntimeError("public role timing rejected")
    return Value


def Loopback(Options):
    Parent = Options.output if Options.output is not None else Path(tempfile.gettempdir()) / "gas"
    Root = Parent.resolve() / uuid4().hex
    Root.mkdir(parents=True, exist_ok=False)
    Packages = Root / "Packages"
    Started = time.monotonic()
    Deadline = Started + Options.timeout
    Evidence = {"Version": 1, "Test": "AuthenticatedSpatialGns", "TransportScope": "LoopbackProcesses",
                "NativeTransport": "GNS", "Succeeded": False, "CleanupEmpty": False}
    Roles, Job = [], None
    Phase = "Stage"
    try:
        Job = RoleJob()
        Script = Path(__file__).resolve()
        StageArguments = [sys.executable, "-B", Script, "stage", "--controller-barrier", "--output", Packages]
        for Name in ("fixture", "packager", "player_runtime", "server_runtime"):
            StageArguments.extend(("--" + Name.replace("_", "-"), getattr(Options, Name)))
        StageRole = PrivateRole(StageArguments, Job, PublicDiagnostics=Root / "Stage.log")
        Evidence["StageLog"] = "Stage.log"
        Roles.append(StageRole)
        if StageRole.Process.wait(timeout=max(0.001, Deadline - time.monotonic())) != 0:
            raise RuntimeError("isolated fixture staging failed")
        Fixture = json.loads((Packages / "HostFixture.json").read_bytes())
        Phase = "StartRoles"
        Base = [sys.executable, "-B", Script]
        HostRole = PrivateRole([*Base, "host", "--controller-barrier", "--package", Packages,
            "--profile", Root / "HostProfile", "--address", "127.0.0.1", "--allow-loopback"], Job)
        Roles.append(HostRole)
        GuestRole = PrivateRole([*Base, "guest", "--controller-barrier", "--package", Packages / "SharedGuest",
            "--profile", Root / "GuestProfile", "--address", "127.0.0.1", "--allow-loopback"], Job)
        Roles.append(GuestRole)
        Phase = "Publish"
        Invitation = HostRole.Receive(Deadline)
        if Invitation.get("Action") != "Publish" or Invitation.get("Source") != "LAN":
            raise RuntimeError("expected native Publish frame")
        Endpoint = Invitation.get("Endpoint", "")
        Address, Port = Endpoint.rsplit(":", 1)
        if Address != "127.0.0.1" or not Port.isdecimal() or not 0 < int(Port) <= 65535:
            raise RuntimeError("native endpoint is outside the loopback gate")
        SessionId = Invitation.get("SessionID")
        GuestRole.Send(Invitation)
        Phase = "FreshGrant"
        Fresh = HostRole.Receive(Deadline)
        if Fresh.get("Action") != "Refresh" or Fresh.get("SessionID") != SessionId:
            raise RuntimeError("expected native reconnect refresh")
        GuestRole.Send(Fresh)
        Phase = "GuestAcceptance"
        GuestReceipt = PublicReceipt("Guest", GuestRole.Receive(Deadline))
        if GuestReceipt["SessionID"] != SessionId or GuestReceipt["GuestManifestSha256"] != Fixture["GuestManifestSha256"] or GuestReceipt["Guest"] != socket.gethostname():
            raise RuntimeError("guest acceptance identity differs")
        HostRole.Send(GuestReceipt)
        Phase = "HostReplayAndRetirement"
        HostReceipt = PublicReceipt("Host", HostRole.Receive(Deadline))
        if HostReceipt["SessionID"] != SessionId or HostReceipt["ServerManifestSha256"] != Fixture["ServerManifestSha256"] or HostReceipt["Endpoint"] != Endpoint or HostReceipt["Host"] != socket.gethostname() or HostReceipt["GuestManifestSha256"] != GuestReceipt["GuestManifestSha256"] or HostReceipt["Guest"] != GuestReceipt["Guest"]:
            raise RuntimeError("host acceptance identity differs")
        Phase = "NativeTeardown"
        # Preserve the independently validated functional results even if
        # subsequent natural retirement fails. Succeeded remains false here.
        Evidence.update(Host=HostReceipt, Guest=GuestReceipt)
        for Role in (GuestRole, HostRole):
            if Role.Process.wait(timeout=max(0.001, Deadline - time.monotonic())) != 0:
                raise RuntimeError("installed role process failed")
        Evidence["NaturalDrain"] = NaturalDrain(Job, Deadline)
        if not Evidence["NaturalDrain"]["NaturalEmpty"]:
            raise RuntimeError("role exited while a native descendant remained active")
        # Persist only independently validated public receipts. Never serialize
        # Invitation/Fresh, raw role stdout/stderr, environment or grant fields.
        Evidence.update(Host=HostReceipt, Guest=GuestReceipt, Succeeded=True,
                        HostRolePid=HostRole.Process.pid, GuestRolePid=GuestRole.Process.pid,
                        FixtureManifestSha256=hashlib.sha256((Packages / "HostFixture.json").read_bytes()).hexdigest(),
                        ControllerSourceSha256=hashlib.sha256(Script.read_bytes()).hexdigest())
    except Exception as Failure:
        Evidence.update(FailurePhase=Phase, FailureType=type(Failure).__name__)
    finally:
        try:
            Evidence["CleanupEmpty"] = Job.Shutdown() if Job else True
        except Exception:
            Evidence.update(CleanupEmpty=False, CleanupFailure=True)
        for Role in Roles:
            try:
                Role.Finish()
            except Exception:
                Evidence.update(CleanupEmpty=False, CleanupFailure=True)
        Evidence["RoleExitCodes"] = [Role.Process.returncode for Role in Roles]
        Evidence["Seconds"] = round(time.monotonic() - Started, 3)
        Evidence["Succeeded"] = Evidence["Succeeded"] and Evidence["CleanupEmpty"]
        WriteJson(Root / "Evidence.json", Evidence)
    print("[Spatial:Acceptance] Installed authenticated GNS loopback " + ("passed" if Evidence["Succeeded"] else "failed") + "; receipt=" + str(Root / "Evidence.json"))
    return 0 if Evidence["Succeeded"] else 1


def Receive():
    Result = queue.Queue(maxsize=1)
    def Read():
        try:
            Result.put(sys.stdin.buffer.readline(4097))
        except Exception as Failure:
            Result.put(Failure)
    threading.Thread(target=Read, daemon=True).start()
    try:
        Line = Result.get(timeout=30)
    except queue.Empty:
        raise TimeoutError("private launcher barrier timed out") from None
    if isinstance(Line, Exception):
        raise Line
    if not Line.endswith(b"\n") or len(Line) > 4096:
        raise RuntimeError("missing or oversized private launcher frame")
    return json.loads(Line)


Authority = '''
local World = game.Workspace
local Grid = World.WestGrid
local Cell = Vector3.new(-2, 0, 3)
assert(World.NestedRegion.EastGrid:GetBlock(Vector3.new(1, 0, 1)).Definition == "project:private_sealed_package_tile")
local Inside = World.NestedRegion.EastGrid
assert(Grid:GetAttribute("PublicFaceDefinition") == "project:public_face_package_tile")
assert(Grid:GetBlock(Vector3.new(-1, 0, 3)).Definition == Grid:GetAttribute("PublicFaceDefinition"))
assert(Grid:GetDefinitionDigest(Grid:GetAttribute("PublicFaceDefinition")) == Grid:GetAttribute("PublicFaceDigest"))
assert(Inside:GetBlock(Vector3.new(1, 1, 1)).Definition == Inside:GetAttribute("PrivateFaceDefinition"))
assert(Inside:GetDefinitionDigest(Inside:GetAttribute("PrivateFaceDefinition")) == Inside:GetAttribute("PrivateFaceDigest"))
print("[Spatial:PackageAuthority] Public and private per-face digests verified")
Grid:DefineChannel("private_damage", {Kind = "UInt8", Default = 0, Persistent = true})
Grid:DefineChannel("signal", {Kind = "Bool", Default = false, Audience = "RelevantPeers"})
local Initial = Grid:BeginEdit()
Initial:SetValue(Cell, "private_damage", 91)
Initial:SetValue(Cell, "signal", true)
assert(type(Initial:Commit()) == "string")
assert(Grid:GetValue(Cell, "private_damage") == 91 and Grid:GetValue(Cell, "signal") == true,
    "initial channel edit did not commit")
print("[Spatial:PackageAuthority] Initial channel values verified")
local function ApplySavedBlock()
    -- Changing a definition resets its channel overrides by contract. Publish
    -- the replacement and the intended game-owned state in the same edit.
    local Edit = Grid:BeginEdit()
    Edit:SetBlock(Cell, "Brick")
    Edit:SetValue(Cell, "private_damage", 91)
    Edit:SetValue(Cell, "signal", true)
    assert(type(Edit:Commit()) == "string")
    assert(Grid:GetBlock(Cell).Definition == "Brick" and Grid:GetValue(Cell, "signal") == true
        and Grid:GetValue(Cell, "private_damage") == 91, "saved block/state edit did not commit")
end
local Store = game:GetService("DataStoreService"):GetDocumentStore("AuthenticatedSpatialAcceptance")
local function Await(Operation)
    for _ = 1, 120 do
        local Result = Operation:Poll()
        if Result.Status ~= "Pending" then return Result end
        task.wait(0.025)
    end
    Operation:Cancel()
    error("bounded spatial persistence operation did not finish")
end
local Loaded = Await(Store:GetAsync("Edit", 2000))
assert(Loaded.Status == "Missing" or Loaded.Status == "Ok", Loaded.Status)
local Revision = "0"
local Saved = Loaded.Status == "Ok"
if Saved then
    assert(Loaded.Record.Value.Version == 1 and Loaded.Record.Value.Definition == "Brick")
    Revision = Loaded.Record.Revision
    ApplySavedBlock()
    Grid:SetAttribute("DurableReplay", true)
end
local Writing = false
game.SpatialPackageProof.OnServerEvent:Connect(function(_, Stage)
    if Stage == "baseline" and not Saved and not Writing then
        Writing = true
        local Result = Await(Store:PutAsync("Edit", {Version = 1, Definition = "Brick"}, Revision, 2000))
        assert(Result.Status == "Ok", Result.Status)
        Revision = Result.Revision
        Saved = true
        ApplySavedBlock()
        Grid:SetAttribute("DurableCommit", true)
        print("[Spatial:PackageAuthority] Durable block and typed state committed")
        Writing = false
    end
end)
Grid:SetAttribute("AuthorityReady", true)
print("[Spatial:PackageAuthority] Authority ready")
local Beat = 0
game:GetService("RunService").PostSimulation:Connect(function()
    Beat += 1
    if Beat % 4 == 0 then script.Parent:SetAttribute("PeerBeat", Beat) end
end)
'''

Observer = '''
local World = game.Workspace
local Cell = Vector3.new(-2, 0, 3)
local Done = false
local LastBeat = nil
local ReportedBeat = false
local Phases = {}
local function Phase(Name, Detail)
    if not Phases[Name] then
        Phases[Name] = true
        print("[Spatial:PackagePhase] " .. Name)
        if Detail then
            local Public = string.sub(tostring(Detail), 1, 384):gsub("[%c]", " ")
            print("[Spatial:PackagePhase] " .. Name .. " Reason=" .. Public)
        end
    end
end
local Sent, SendAttempts, NextSend = false, 0, 0
Phase("ObserverStarted")
game:GetService("RunService").PostSimulation:Connect(function()
    local Beat = script.Parent:GetAttribute("PeerBeat")
    if Beat and not LastBeat then LastBeat = Beat end
    if Beat and LastBeat and Beat - LastBeat >= 8 and not ReportedBeat then
        ReportedBeat = true
        print("[Lifecycle:Multiplayer] Remote beat advanced")
    end
    if Done then return end
    local Grid = World:FindFirstChild("WestGrid")
    local Event = game:FindFirstChild("SpatialPackageProof")
    if not Grid or not Event then Phase("WaitingGridOrRemote") return end
    if not Grid:GetAttribute("AuthorityReady") then Phase("WaitingAuthority") return end
    if not Grid:GetAttribute("PublicFaceDefinition") then Phase("WaitingFaceAttributes") return end
    local Ready, Block = pcall(function() return Grid:GetBlock(Cell) end)
    if not Ready or not Block then
        Phase("WaitingPublicCell", if Ready then "No block returned" else Block)
        return
    end
    local ChannelReady, Signal = pcall(function() return Grid:GetValue(Cell, "signal") end)
    if not ChannelReady then Phase("WaitingChannelSchema") return end
    if Signal ~= true then Phase("WaitingChannelValue") return end
    Phase("PublicCellAndChannelReady")
    assert(World:FindFirstChild("NestedRegion") == nil, "private region was disclosed")
    assert(not pcall(function() Grid:GetValue(Cell, "private_damage") end), "private channel was disclosed")
    assert(not pcall(function() Grid:SetBlock(Cell, "Brick") end), "client mutated authoritative grid")
    local Far, Reason = pcall(function() return Grid:GetBlock(Vector3.new(160, 0, 0)) end)
    assert(not Far and string.find(tostring(Reason), "[BlockGrid:Unavailable]", 1, true), "distant uninstalled cell was readable")
    local Slab = Vector3.new(-2, 0, 2)
    local SlabReady, SlabBlock = pcall(function() return Grid:GetBlock(Slab) end)
    if not SlabReady or not SlabBlock then Phase("WaitingSlabCell") return end
    assert(SlabBlock.Definition == "project:public_platform_slab", "slab definition differs")
    local Center = Grid:CellToWorld(Slab)
    local Hit = Grid:Raycast(Center + Vector3.new(0, 2, 0), Vector3.new(0, -4, 0))
    assert(Hit and Hit.Cell == Slab and math.abs(Hit.Position.Y - Center.Y) < 0.001, "exact slab ray differs")
    Phase("SlabRayAndDisclosureVerified")
    if Block.Definition == "Stone" then
        if not Sent and os.clock() >= NextSend then
            SendAttempts += 1
            assert(SendAttempts <= 30, "baseline remote did not accept bounded sends")
            NextSend = os.clock() + 0.1
            Sent = Event:TryFireServer("baseline")
            Phase(if Sent then "BaselineSent" else "BaselineSendPending")
        end
    elseif Block.Definition == "Brick" and (Grid:GetAttribute("DurableCommit") or Grid:GetAttribute("DurableReplay")) then
        assert(Grid:GetAttribute("PublicFaceDefinition") == "project:public_face_package_tile")
        assert(Grid:GetBlock(Vector3.new(-1, 0, 3)).Definition == Grid:GetAttribute("PublicFaceDefinition"))
        assert(Grid:GetDefinitionDigest(Grid:GetAttribute("PublicFaceDefinition")) == Grid:GetAttribute("PublicFaceDigest"))
        assert(Grid:GetAttribute("PrivateFaceDefinition") == nil and Grid:GetAttribute("PrivateFaceDigest") == nil)
        print("[Spatial:PackageObserver] Pinned per-face material digest verified")
        local EditedHit = Grid:Raycast(Grid:CellToWorld(Cell) + Vector3.new(0, 3, 0), Vector3.new(0, -6, 0))
        assert(EditedHit and EditedHit.Cell == Cell, "edited cell ray differs")
        Done = true
        print("[Spatial:PackageObserver] Public grid, channel, ray and authoritative edit verified")
        if Grid:GetAttribute("DurableReplay") then print("[Spatial:Acceptance] Durable edit replay verified") end
    elseif Block.Definition == "Brick" then
        Phase("WaitingDurableAttribute")
    else
        assert(Block.Definition == "Stone", "unexpected public cell definition")
    end
end)
'''

Title = '''
local Menu = Instance.new("ScreenGui")
Menu.Parent = script.Parent
assert(game:SetMainMenu(Menu).Ok)
local Sessions = game:GetService("SessionService")
task.defer(function()
BODY
end)
'''

HostBody = '''
    local Saves = game:GetService("WorldSaveService")
    local Created = Saves:Create({Name = "Hosted spatial world", Seed = "0041"}):Await()
    assert(Created.Ok, Created.Code)
    local Hosted = Sessions:Host({SaveId = Created.Value.SaveId, Discovery = "LAN", MaxPlayers = 2}):Await()
    assert(Hosted.Ok and Hosted.Value.Mode == "MultiplayerHost", Hosted.Code)
    assert(game:GetService("RunService"):PauseGameplay():Await().Code == "NotAuthorized")
    local Finished = false
    local CatalogBusy = false
    local CatalogDeadline = os.clock() + 24
    for _ = 1, 600 do
        if os.clock() >= CatalogDeadline then break end
        local Page = Saves:List():Await()
        if Page.Ok then
            for _, Item in Page.Value.Items do if Item.Name == "Guests finished" then Finished = true end end
        else
            assert(Page.Code == "Busy", "host catalog read failed: " .. tostring(Page.Code))
            if not CatalogBusy then
                CatalogBusy = true
                print("[Spatial:HostPhase] Catalog busy; bounded read retry")
            end
        end
        if Finished then break end
        task.wait(0.04)
    end
    assert(Finished, "guest did not complete bounded acceptance")
    assert(Sessions:Leave():Await().Ok)
    local Reopened = Sessions:StartLocal({SaveId = Created.Value.SaveId, PrivateServer = true}):Await()
    assert(Reopened.Ok and Reopened.Value.WorldId == Created.Value.WorldId, Reopened.Code)
    task.wait(2.5)
    assert(Sessions:Leave():Await().Ok)
    print("[Lifecycle:Hosting] Owner retired shared world")
    assert(game:GetService("ApplicationService"):Quit().Ok)
'''

GuestBody = '''
    local Page = Sessions:FindServers("LAN"):Await()
    assert(Page.Ok and #Page.Value.Items == 1)
    print("[Spatial:GuestLifecycle] Begin generation 1")
    local Joined = Sessions:Join({Kind = "Listing", Id = Page.Value.Items[1].Id}):Await()
    assert(Joined.Ok and Joined.Value.Mode == "Remote", Joined.Code)
    assert(game:GetService("RunService"):PauseGameplay():Await().Code == "NotAuthorized")
    task.wait(3)
    assert(Sessions:Leave():Await().Ok)
    print("[Spatial:GuestLifecycle] End generation 1")
    for _ = 1, 120 do
        local Available = Sessions:FindServers("LAN"):Await()
        if Available.Ok and #Available.Value.Items == 1 then break end
        task.wait(0.05)
    end
    print("[Spatial:GuestLifecycle] Begin generation 2")
    local Rejoined = Sessions:Reconnect():Await()
    assert(Rejoined.Ok and Rejoined.Value.Generation ~= Joined.Value.Generation, Rejoined.Code)
    task.wait(3)
    assert(Sessions:Leave():Await().Ok)
    print("[Spatial:GuestLifecycle] End generation 2")
    print("[Lifecycle:Hosting] Reconnected with fresh native admission")
    assert(game:GetService("ApplicationService"):Quit().Ok)
'''

ReplayBody = '''
    local Page = Sessions:FindServers("LAN"):Await()
    assert(Page.Ok and #Page.Value.Items == 1)
    local Joined = Sessions:Join({Kind = "Listing", Id = Page.Value.Items[1].Id}):Await()
    assert(not Joined.Ok and Joined.Code == "NotAuthorized" and Sessions:GetSession().State == "Idle", Joined.Code)
    local Marked = false
    for _ = 1, 100 do
        local Marker = game:GetService("WorldSaveService"):Create({Name = "Guests finished"}):Await()
        if Marker.Ok then Marked = true break end
        -- Busy has no committed create. Unknown outcomes are never replayed.
        assert(Marker.Code == "Busy", "completion marker create failed: " .. tostring(Marker.Code))
        task.wait(0.04)
    end
    assert(Marked, "completion marker remained busy")
    print("[Lifecycle:Hosting] Spent guest invitation denied")
    assert(game:GetService("ApplicationService"):Quit().Ok)
'''


def AddOwnerGui(Scene):
    GuiScript = CodeNode("RawGuiScript", "Script", "assert(require('./RawGuiModule') == 19)\nprint('[Lifecycle:Multiplayer] Owner GUI hydrated')", "Client")
    Starters = [Item for Item in Scene["Children"] if Item["ClassName"] == "StarterGui"]
    if len(Starters) > 1:
        raise RuntimeError("native fixture has ambiguous StarterGui services")
    Starter = Starters[0] if Starters else Node("StarterGui", "StarterGui")
    if not Starters:
        Scene["Children"].append(Starter)
    Starter["Children"].append(Node("GameScreen", "ScreenGui", Children=[GuiScript, CodeNode("RawGuiModule", "ModuleScript", "return 19")]))


def CheckSharedGridPins(Metadata, SharedIds):
    Pins = Metadata.get("SharedGridAssets", {})
    if not isinstance(Pins, dict) or not set(SharedIds) <= set(Pins):
        raise RuntimeError("spatial package metadata omitted declared public asset pins")
    for Id, Digest in Pins.items():
        if not isinstance(Id, str) or not isinstance(Digest, str) or len(Id) != 32 or len(Digest) != 64 or any(
                Character not in "0123456789abcdef" for Character in Id + Digest):
            raise RuntimeError("spatial package metadata has invalid public asset pins")
    return Pins


def Stage(Options):
    Root = Options.output.resolve()
    Root.mkdir(parents=True, exist_ok=False)
    Project = Root / "Project"
    Run([Options.fixture, "--write-terrain-session-project", Project], Root)
    File = Project / ".gargantuan/project.instance.json"
    Scene = json.loads(File.read_bytes())
    def Walk(Item):
        yield Item
        for Child in Item["Children"]:
            yield from Walk(Child)
    Nodes = list(Walk(Scene))
    next(Item for Item in Nodes if Item["Name"] == "SpatialAuthority")["Properties"]["Source"] = {"String": Authority}
    next(Item for Item in Nodes if Item["Name"] == "SpatialObserver")["Properties"]["Source"] = {"String": Observer}
    AddOwnerGui(Scene)
    Entry = CodeNode("SpatialTitleEntry", "Script", Title.replace("BODY", HostBody), "Client")
    Entry["Properties"]["Enabled"] = {"Bool": True}
    Scene["Children"].append(Node("Application", "Folder", Children=[Entry]))
    NextId = max(Item.get("NodeId", 0) for Item in Nodes) + 1
    for Item in Walk(Scene):
        if "NodeId" not in Item:
            Item["NodeId"] = NextId
            NextId += 1
    Scene["Properties"]["ApplicationEntry"] = Entry["Properties"]["SourceId"]
    WriteJson(File, Scene)
    WriteJson(Project / ".gargantuan/runtime-distribution.json", {"Version": 1, "SessionIdentity": uuid4().hex})
    AudiencePolicy = Project / ".gargantuan/package-audience.json"
    if not AudiencePolicy.exists():
        WriteJson(AudiencePolicy, {"Version": 1, "SharedAssets": []})
    SharedIds = json.loads(AudiencePolicy.read_bytes())["SharedAssets"]
    Server, ServerMetadata = Build(Options.packager, Project, Options.server_runtime, "DedicatedServer", Root, "Release")
    SharedPins = CheckSharedGridPins(ServerMetadata, SharedIds)
    Server.rename(Root / "Server")
    ExpectedIdentity = ServerMetadata["ClientCodeIdentity"]
    GuestPin = None
    for Name, Body in (("SharedHost", HostBody), ("SharedGuest", GuestBody), ("SharedReplay", ReplayBody)):
        Entry["Properties"]["Source"] = {"String": Title.replace("BODY", Body)}
        WriteJson(File, Scene)
        Package, Metadata = Build(Options.packager, Project, Options.player_runtime, "DistributedPlayer", Root, "Release")
        if CheckSharedGridPins(Metadata, SharedIds) != SharedPins:
            raise RuntimeError("paired packages disagree on their public asset pins")
        if Metadata["ClientCodeIdentity"] != ExpectedIdentity or Metadata["WorkspaceTerrain"] != ServerMetadata["WorkspaceTerrain"]:
            raise RuntimeError("paired package content identities differ")
        Package.rename(Root / Name)
        if Name == "SharedGuest":
            GuestPin = hashlib.sha256((Root / Name / "game.package.json").read_bytes()).hexdigest()
    Server = Root / "Server"
    if not any((Server / "content").rglob("*.gtch")) or any((Root / "SharedGuest/content").rglob("*.gtch")):
        raise RuntimeError("Terrain chunks crossed the distributed package audience")
    Private = b"project:private_sealed_package_tile"
    def Contains(Package):
        return any(Private in File.read_bytes() for File in (Package / "content").rglob("*") if File.is_file())
    if not Contains(Server) or any(Contains(Root / Name) for Name in ("SharedHost", "SharedGuest", "SharedReplay")):
        raise RuntimeError("server-only tile content crossed the distributed package audience")
    WriteJson(Root / "HostFixture.json", {"Version": 1, "Profile": "AuthenticatedSpatialGSES22", "Configuration": "Release",
        "ServerManifestSha256": hashlib.sha256((Server / "game.package.json").read_bytes()).hexdigest(),
        "GuestManifestSha256": GuestPin, "TerrainBinding": ServerMetadata["WorkspaceTerrain"],
        "RuntimeDistributionIdentity": ExpectedIdentity, "SharedGridAssets": SharedPins})
    print("[Spatial:Acceptance] Staged admitted Release host/guest packages; public asset pins=" +
          str(len(SharedPins)) + "; no network qualification executed")


def Host(Options, Stack):
    Root, Profile = Options.package, Options.profile
    Fixture = json.loads((Root / "HostFixture.json").read_bytes())
    if Fixture.get("Profile") != "AuthenticatedSpatialGSES22":
        raise RuntimeError("wrong acceptance fixture profile")
    Server = Root / "Server"
    Pin = hashlib.sha256((Server / "game.package.json").read_bytes()).hexdigest()
    if Pin != Fixture["ServerManifestSha256"]:
        raise RuntimeError("staged Server manifest differs")
    Args = ["--local-server-root", Server, "--local-server-manifest-sha256", Pin]
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as Probe:
        Probe.bind((Options.address, Options.port))
        Endpoint = Options.address + ":" + str(Probe.getsockname()[1])
    Handle, Capture, GetFrame, _ = Stack.enter_context(InvitationChannel())
    Owner, OwnerLog = Physical.Start(Stack, Root / "SharedHost", [*Args, "--local-host-bind", Endpoint,
        "--local-host-invitations", Handle], Profile, "Owner", Capture=Capture)
    Invitation = GetFrame()
    if Invitation["Action"] != "Publish" or Invitation["Endpoint"] != Endpoint or Invitation["PackageSHA256"] != Pin:
        raise RuntimeError("native host announcement differs from the staged endpoint")
    Physical.Send(Invitation | {"HostName": socket.gethostname()})
    Fresh = GetFrame()
    if Fresh["Action"] != "Refresh" or Fresh["SessionID"] != Invitation["SessionID"] or Fresh["Seat"] != 1:
        raise RuntimeError("host did not issue a fresh reconnect grant")
    Physical.Send(Fresh)
    Done = Receive()
    if (not Done["GuestComplete"] or not Done.get("Spatial") or Done["SessionID"] != Invitation["SessionID"] or
            (not Options.allow_loopback and Done["Guest"].casefold() == socket.gethostname().casefold())):
        raise RuntimeError("guest did not establish the expected independent spatial endpoint")
    if Done["GuestManifestSha256"] != Fixture["GuestManifestSha256"]:
        raise RuntimeError("guest executed a different staged package")
    Join, Environment = Physical.JoinOptions(Invitation)
    Replay, ReplayLog = Physical.Start(Stack, Root / "SharedReplay", [*Args, *Join], Profile, "SpentGuest", Environment)
    if Replay.wait(timeout=12) != 0 or "Spent guest invitation denied" not in ReplayLog.read_text(errors="replace"):
        raise RuntimeError("spent proof was not rejected through the installed application")
    if Owner.wait(timeout=15) != 0:
        raise RuntimeError("host did not retire both owned server generations\n" + OwnerLog.read_text(errors="replace")[-4000:])
    End = GetFrame()
    if End["Action"] == "Refresh":
        End = GetFrame()
    if End["Action"] != "Withdraw" or End["SessionID"] != Invitation["SessionID"]:
        raise RuntimeError("native host listing was not withdrawn")
    Receipt = dict(Endpoint=Endpoint, Host=socket.gethostname(), Guest=Done["Guest"], SessionID=Invitation["SessionID"],
        ServerManifestSha256=Pin, GuestManifestSha256=Done["GuestManifestSha256"], ReplayDenied=True, Withdrawn=True)
    Output = (Options.profile / "Owner.log").read_text(errors="replace")
    if "[Spatial:Acceptance] Durable edit replay verified" not in Output:
        raise RuntimeError("fresh owned Server did not replay the committed persistent edit\n" + Output[-4000:])
    Receipt.update(Spatial=True, DurableReplay=True, TransportScope="LoopbackProcesses" if Options.allow_loopback else "PhysicalNonLoopback")
    return Receipt


GuestProofMarkers = ("Public grid, channel, ray and authoritative edit verified", "Pinned per-face material digest verified",
                     "Streamed Workspace terrain collision verified", "Owner GUI hydrated", "Remote beat advanced")


def CheckGuestGenerations(Output):
    # Diagnostic forwarding can repeat a warning. Require each proof inside
    # each application's explicit generation window, using native Luau records.
    Lines = "\n".join(Line for Line in Output.splitlines() if "[Runtime:Luau] " in Line
                      and "[Runtime:Diagnostic]" not in Line and "[Lifecycle:Application]" not in Line)
    PreviousEnd = -1
    for Generation in (1, 2):
        Begin = "[Spatial:GuestLifecycle] Begin generation " + str(Generation)
        End = "[Spatial:GuestLifecycle] End generation " + str(Generation)
        if Lines.count(Begin) != 1 or Lines.count(End) != 1:
            raise RuntimeError("guest generation boundaries missing or repeated")
        Start, Finish = Lines.index(Begin), Lines.index(End)
        if Start <= PreviousEnd or Finish <= Start:
            raise RuntimeError("guest generation boundary order differs")
        Segment = Lines[Start:Finish]
        for Marker in GuestProofMarkers:
            if Marker not in Segment:
                raise RuntimeError("guest generation " + str(Generation) + " missing " + Marker)
        PreviousEnd = Finish


def Guest(Options, Stack):
    Initial = Receive()
    if Initial["Action"] != "Publish" or Initial["Source"] != "LAN" or Initial["Endpoint"].rsplit(":", 1)[0] != Options.address:
        raise RuntimeError("launcher destination differs from the staged endpoint")
    if not Initial.get("HostName") or (not Options.allow_loopback and Initial["HostName"].casefold() == socket.gethostname().casefold()):
        raise RuntimeError("physical acceptance requires independent endpoint hosts")
    Handle, Capture, _, Deliver = Stack.enter_context(InvitationChannel())
    Join, Environment = Physical.JoinOptions(Initial)
    Player, Log = Physical.Start(Stack, Options.package, [*Join, "--join-refresh-channel", Handle], Options.profile, "Guest", Environment, Capture)
    Fresh = Receive()
    if Fresh["Action"] != "Refresh" or Fresh["SessionID"] != Initial["SessionID"] or Fresh["GuestProof"] == Initial["GuestProofs"][0]:
        raise RuntimeError("reconnect did not receive a fresh native grant")
    Deliver(Fresh)
    if Player.wait(timeout=20) != 0:
        raise RuntimeError("spatial guest process failed\n" + Log.read_text(errors="replace")[-4000:])
    Output = Log.read_text(errors="replace")
    try:
        CheckGuestGenerations(Output)
    except RuntimeError as Failure:
        raise RuntimeError(str(Failure) + "\n" + Output[-4500:]) from None
    if "Reconnected with fresh native admission" not in Output:
        raise RuntimeError("guest did not finish the fresh-grant reconnect")
    Receipt = dict(GuestComplete=True, SessionID=Initial["SessionID"], Guest=socket.gethostname(),
        GuestManifestSha256=hashlib.sha256((Options.package / "game.package.json").read_bytes()).hexdigest(),
        Reconnected=True, AuthorityAdvanced=True, Spatial=True, TerrainCollision=True, GridQueryAndEdit=True,
        PrivateDisclosureDenied=True, TransportScope="LoopbackProcesses" if Options.allow_loopback else "PhysicalNonLoopback")
    Physical.Send(Receipt)
    return Receipt


def Main():
    Parser = argparse.ArgumentParser(description=__doc__)
    Roles = Parser.add_subparsers(dest="role", required=True)
    for Role in ("stage", "loopback"):
        Sub = Roles.add_parser(Role)
        for Name in ("fixture", "packager", "player-runtime", "server-runtime"):
            Sub.add_argument("--" + Name, type=lambda Value: Path(Value).resolve(strict=True), required=True)
        Sub.add_argument("--output", type=Path, required=Role == "stage",
                         help="retained evidence parent; loopback defaults to a short directory in the current temp root")
        if Role == "stage":
            Sub.add_argument("--controller-barrier", action="store_true", help=argparse.SUPPRESS)
        else:
            Sub.add_argument("--timeout", type=int, default=240, help="bounded stage and installed-role deadline, 60..300 seconds")
    for Role in ("host", "guest"):
        Sub = Roles.add_parser(Role)
        Sub.add_argument("--package", type=lambda Value: Path(Value).resolve(strict=True), required=True)
        Sub.add_argument("--profile", type=lambda Value: Path(Value).resolve(), required=True)
        Sub.add_argument("--address", required=True)
        Sub.add_argument("--port", type=int, default=0)
        Sub.add_argument("--allow-loopback", action="store_true", help="component package gate only; never physical evidence")
        Sub.add_argument("--controller-barrier", action="store_true", help=argparse.SUPPRESS)
    Options = Parser.parse_args()
    if getattr(Options, "controller_barrier", False) and Receive() != {"ControllerReady": True}:
        raise RuntimeError("owned controller startup barrier rejected")
    if Options.role == "loopback":
        if os.name != "nt" or not 60 <= Options.timeout <= 300:
            Parser.error("installed loopback controller requires Windows and a 60..300 second deadline")
        return Loopback(Options)
    if Options.role == "stage":
        Stage(Options)
        return
    Address = ipaddress.IPv4Address(Options.address)
    if os.name != "nt" or Address.is_unspecified or Address.is_multicast or (Address.is_loopback and not Options.allow_loopback):
        Parser.error("use a concrete Windows host IPv4; explicit loopback mode is not physical evidence")
    if not 0 <= Options.port <= 65535:
        Parser.error("UDP port must be in range")
    Options.profile.mkdir(parents=True, exist_ok=False)
    Started = time.monotonic()
    with ExitStack() as Stack:
        Receipt = Host(Options, Stack) if Options.role == "host" else Guest(Options, Stack)
    Receipt["Seconds"] = round(time.monotonic() - Started, 3)
    WriteJson(Options.profile / "Result.json", Receipt)
    if Options.role == "host":
        Physical.Send(Receipt)


if __name__ == "__main__":
    raise SystemExit(Main())
