# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at http://mozilla.org/MPL/2.0/.

"""Run both supported export routes on one trusted, immutable authoring snapshot."""
import hashlib
import json
import os
import queue
import secrets
import subprocess
import threading
import time

from commercial_content import Decode, Fields, IsDigest, IsId, Names, Read, Regular, Require, ReviewError, Same
from release_inventory import Digest


Quiet = getattr(subprocess, "CREATE_NO_WINDOW", 0)
Prefix = b"GARGANTUAN_EDITOR/1 "


def Write(PathName, Value):
    with PathName.open("x", encoding="utf-8", newline="\n") as Stream:
        json.dump(Value, Stream, ensure_ascii=False, indent=2, allow_nan=False)
        Stream.write("\n")


def ToolPaths(Tools):
    Suffix = ".exe" if os.name == "nt" else ""
    return {"CLI": Tools / ("gargantuan-packager" + Suffix), "EditorHost": Tools / ("gargantuan" + Suffix)}


def Inputs(Project, Tools, Target, ProjectId):
    Settings = Project / ".gargantuan"
    Regular(Settings, Directory=True)
    Require(not any(os.path.lexists(Settings / Name) for Name in ("prerun.luau", "project.instance.bin")),
            "Commercial v1 requires a saved JSON project without PreRun")
    Require(Read(Settings / "project.json", 1 << 20)["ProjectId"] == ProjectId, "Wrong project origin")
    Files = {}
    for Name in ("project.json", "project.instance.json", "runtime-distribution.json", "assets/catalog.json",
                 "package-audience.json"):
        Item = Settings / Name
        if not os.path.lexists(Item) and (Name == "assets/catalog.json" or
                                         (Name == "package-audience.json" and Target != "DistributedPlayer")):
            Files[Name] = None
            continue
        Regular(Item.parent, Directory=True)
        Require(Regular(Item) > 0, "Missing required saved input")
        Files[Name] = Digest(Item)
    Binaries = ToolPaths(Tools)
    for Binary in Binaries.values():
        Regular(Binary)
    return {"Saved": Files, "Tools": {Key: Digest(Value) for Key, Value in Binaries.items()}}


def RunPackager(Binary, Arguments):
    # Never echo raw process output, paths, project contents or environment settings.
    try:
        Result = subprocess.run([Binary, *Arguments], cwd=Binary.parent, stdin=subprocess.DEVNULL,
                                stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=300, creationflags=Quiet)
    except subprocess.TimeoutExpired:
        raise ReviewError("Packager timed out") from None
    Require(Result.returncode == 0, "Native packager rejected " + Arguments[0])
    return Result.stdout


def ExportCLI(Binary, Project, Work, Policy):
    Selected = Work / "Request.json"
    Write(Selected, Policy)
    Output = RunPackager(Binary, ["build", "--project", Project, "--configuration", "Release",
                                  "--release-mode", "StrictCommercial", "--distribution", Selected, "--output", Work / "CLI"])
    Receipts = [Decode(Line) for Line in Output.splitlines() if Line.startswith(b"{")]
    Require(len(Receipts) == 1, "Expected one CLI receipt")
    return Receipt(Receipts[0], "CLI")


class Editor:
    """One sequential, private EditorHost session. Discard unrelated logs and bound each reply and wait."""
    def __init__(self, Binary):
        self.Binary = Binary
        self.Replies = queue.Queue(maxsize=2)
        self.Token = secrets.token_hex(24)
        self.Sequence = 0

    def __enter__(self):
        self.Host = subprocess.Popen([self.Binary, "--editor-host", "--editor-token", self.Token],
                                     cwd=self.Binary.parent, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=subprocess.DEVNULL, creationflags=Quiet)
        self.Reader = threading.Thread(target=self.Receive, daemon=True)
        self.Reader.start()
        return self

    def Receive(self):
        Limit = 1 << 20
        with self.Host.stdout as Stream:
            while True:
                Line = Stream.readline(Limit + 1)
                if not Line or len(Line) > Limit:
                    Line = None
                if Line is None or Line.startswith(Prefix):
                    try:
                        self.Replies.put_nowait(Line)
                    except queue.Full:
                        return
                if Line is None:
                    return

    def Call(self, Method, **Params):
        self.Sequence += 1
        RequestId = str(self.Sequence)
        Message = {"Version": 1, "RequestId": RequestId, "SessionToken": self.Token, "Method": Method, "Params": Params}
        self.Host.stdin.write(json.dumps(Message, separators=(",", ":")).encode() + b"\n")
        self.Host.stdin.flush()
        try:
            Line = self.Replies.get(timeout=60)
        except queue.Empty:
            raise ReviewError("EditorHost timed out during " + Method) from None
        Require(Line is not None, "EditorHost closed or exceeded the reply limit")
        Reply = Decode(Line[len(Prefix):])
        Require(Same(Reply["Version"], 1) and Reply["RequestId"] == RequestId, "Unexpected EditorHost reply")
        if Reply["Ok"] is not True:
            Code = Reply["Error"]["Code"]
            if Code in ("InvalidPolicy", "CommercialPolicy", "PolicyChanged", "InvalidReleaseMode", "SaveScriptIds",
                        "AudienceViolation", "UnsupportedRuntime", "InvalidReleaseScript", "ReadableSource",
                        "PackageCaptureFailed", "MalformedRequest", "InvalidConfiguration", "ReleaseAsset"):
                raise ReviewError("EditorHost rejected " + Method + " with " + Code)
            raise ReviewError("EditorHost rejected " + Method)
        return Reply["Result"]

    def __exit__(self, Kind, Error, Trace):
        try:
            self.Host.stdin.close()
            self.Host.wait(timeout=15)
        except (OSError, subprocess.TimeoutExpired):
            self.Host.kill()
            self.Host.wait()
        finally:
            self.Token = ""
            self.Reader.join(timeout=5)
        if Kind is None:
            Require(self.Host.returncode == 0 and not self.Reader.is_alive(), "EditorHost did not close cleanly")


def Receipt(Result, Producer):
    if Producer == "EditorHost" and Result["Ok"] is False and any(
            Item["Severity"] == "Error" and Item["Code"] == "CommercialPolicy" for Item in Result["Diagnostics"]):
        raise ReviewError("EditorHost export failed with CommercialPolicy")
    Require(Result["Ok"] is True and Result["ReleaseMode"] == "StrictCommercial" and
            "PrivateDiagnosticsPath" not in Result, "Export failed, changed modes or produced private symbols")
    Envelope = Result["CommercialCandidate"]
    Fields(Envelope, "Version Status Producer Channel Target ProjectId Revision PolicySha256 TotalScripts "
                     "IncludedScripts PlanSha256 ManifestSha256 ExecutableSha256")
    EditorHost = Producer == "EditorHost"
    Executable = "PlayerExecutableSha256" if EditorHost else "ExecutableSha256"
    Require(Envelope["Producer"] == Producer and Envelope["Target"] == Result["Target"] and
            Envelope["ManifestSha256"] == Result["ManifestSha256"] and Envelope["ExecutableSha256"] == Result[Executable],
            "Inconsistent commercial receipt")
    if EditorHost:
        Require(Result["Complete"] is True and Result["Phase"] == "Complete" and Result["Cancelled"] is False
                and Result["CapturedUnsavedChanges"] is False and Result["CapturedRevision"] == Envelope["Revision"],
                "EditorHost did not complete a saved export")
    return Envelope


def ExportEditor(Binary, Project, Work, Policy):
    with Editor(Binary) as Host:
        Capabilities = Host.Call("Handshake")["Capabilities"]
        Require({"CommercialCandidateV1", "PackagePolicyPaging", "StandardReleaseV1"} <= set(Capabilities), "Incompatible EditorHost")
        Host.Call("OpenProject", Root=Project.as_posix())
        Revision = Host.Call("GetProjectState")["AuthoritativeRevision"]
        Params = {"ExpectedRevision": Revision, "Configuration": "Release",
                  "ReleaseMode": "StrictCommercial", "RuntimeDistribution": Policy}
        Plan, Pin, Count = [], None, None
        while True:
            Page = Host.Call("InspectPackagePolicy", ScriptOffset=len(Plan), **Params)
            if Pin is None:
                Pin, Count = Page["PolicySha256"], Page["TotalScripts"]
            Require(Page["ReleaseMode"] == "StrictCommercial" and Page["Target"] == Policy["Target"] and
                    IsDigest(Pin) and Page["PolicySha256"] == Pin and Count == Page["TotalScripts"] and
                    Page["CapturedRevision"] == Revision and Page["CapturedUnsavedChanges"] is False and
                    0 <= Count <= 4096 and len(Page["Rows"]) <= 128, "Unstable or unbounded policy preview")
            Plan.extend(Page["Rows"])
            if Page["NextScriptOffset"] is None:
                Require(len(Plan) == Count and Page["Truncated"] is False, "Incomplete policy preview")
                break
            Require(Page["Rows"] and len(Plan) == Page["NextScriptOffset"] < Count and Page["Truncated"] is True,
                    "Invalid policy continuation")
        Job = Host.Call("StartPackageBuild", OutputDirectory=(Work / "EditorHost").as_posix(),
                        ExpectedPolicySha256=Pin, **Params)
        Deadline = time.monotonic() + 300
        while time.monotonic() < Deadline:
            Result = Host.Call("GetPackageBuildState", JobId=Job["JobId"])
            Require(Result["JobId"] == Job["JobId"], "EditorHost package job changed")
            if Result["Complete"]:
                Envelope = Receipt(Result, "EditorHost")
                Require(Envelope["PolicySha256"] == Pin and Envelope["Revision"] == Revision,
                        "Policy changed between inspection and export")
                return Envelope, Plan
            time.sleep(0.05)
        Host.Call("CancelPackageBuild", JobId=Job["JobId"])
        raise ReviewError("EditorHost export timed out")


def JsonDigest(Value):
    Encoded = json.dumps(Value, ensure_ascii=False, separators=(",", ":"), allow_nan=False).encode()
    return hashlib.sha256(Encoded).hexdigest()


def CheckBuild(Build, Policy, Project, ProjectId, Snapshot):
    Fields(Build, "Inputs Request CLI EditorHost Plan")
    Require(Same(Build["Request"], Policy) and Same(Build["Inputs"], Snapshot), "Different policy, inputs or producers")
    Target = Policy["Target"]
    Envelope = Build["CLI"]
    Require(Envelope["Producer"] == "CLI" and Same(Build["EditorHost"], dict(Envelope, Producer="EditorHost")),
            "CLI and EditorHost did not agree on the same snapshot and output")
    Fields(Envelope, "Version Status Producer Channel Target ProjectId Revision PolicySha256 TotalScripts "
                     "IncludedScripts PlanSha256 ManifestSha256 ExecutableSha256")
    Saved = Read(Project / ".gargantuan/runtime-distribution.json", 256 << 10,
                 Snapshot["Saved"]["runtime-distribution.json"])
    Require(Same(Envelope["Version"], 1) and Envelope["Status"] == "ReviewRequired" and
            Envelope["Channel"] == Policy["CommercialCandidate"]["Channel"] and Envelope["Target"] == Target
            and Envelope["ProjectId"] == ProjectId and Envelope["PolicySha256"] == JsonDigest(Saved),
            "Candidate receipt differs from the saved role request")
    Rows = Build["Plan"]
    Require(type(Rows) is list and len(Rows) <= 4096 and Same(len(Rows), Envelope["TotalScripts"]),
            "Unreviewed plan entries")
    Included, Decisions = {}, []
    Names([Row["SourceId"] for Row in Rows])
    for Row in Rows:
        Fields(Row, "SourceId Class Audience Origin Path Representation Diagnostics")
        Id = Row["SourceId"]
        Require(IsId(Id) and Row["Class"] in ("Script", "ModuleScript"), "Unexpected script identity or class")
        Eligible = Row["Audience"] == Target
        if Eligible:
            Require(Row["Representation"] == "Compiled" and Row["Diagnostics"] == "Minimal" and
                    Row["Origin"] in ("Target", "Group", "Script"), "Unapproved source or diagnostic exception")
            Included[Id] = Row
        else:
            Require(Row["Audience"] == Row["Representation"] == "Excluded" and Row["Origin"] == "Audience",
                    "Script role mismatch")
        Decisions.append([Id, Row["Class"], Eligible, Row["Origin"], Row["Representation"], Row["Diagnostics"]])
    Require(Envelope["PlanSha256"] == JsonDigest(Decisions) and Same(Envelope["IncludedScripts"], len(Included)),
            "Resolved plan and exporter receipt differ")
    return Included
