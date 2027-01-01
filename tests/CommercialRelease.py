# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at http://mozilla.org/MPL/2.0/.

"""Private synthetic publishing controls using the real CLI, EditorHost and native validator."""
import argparse
import copy
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import wave

import RuntimeDistributionQualification as Fixture

Repository = Path(__file__).resolve().parents[1]
Distribution = Repository / "tools/distribution"
sys.path.insert(0, str(Distribution))
from commercial_content import AssetPaths, EngineSources, ManifestName, Request, ScriptPath, Targets
from commercial_export import Editor, ExportEditor, ToolPaths
from release_inventory import Digest, Inventory
from runtime_source import Marker, ReadArchive


def Check(Condition, Detail):
    if not Condition:
        raise RuntimeError(Detail)


def Passed(Name):
    print("[Commercial:Test] PASS " + Name, flush=True)


def Run(Arguments, Expected=True, Message=None):
    Process = subprocess.run(Arguments, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             env=Fixture.Environment(), timeout=150, creationflags=Fixture.CreateFlags)
    Output = Process.stdout.decode("utf-8", errors="replace")
    Check((Process.returncode == 0) == Expected and (Message is None or Message in Output),
          f"Unexpected return {Process.returncode} or missing {Message!r}: {Output[-800:]}")
    return Output


def Proof(Directory, Text):
    Data = ("TEST ONLY. No distribution grant. " + Text).encode()
    Identity = hashlib.sha256(Data).hexdigest()
    (Directory / (Identity + ".proof")).write_bytes(Data)
    return Identity


def FixtureApproval(Area, Installed, Draft, Evidence):
    # Synthetic stand-in for a separate human review system. No production operation fills these fields.
    Review = copy.deepcopy(Draft)
    Notice = (Installed / "notices/Gargantuan.txt").read_text(encoding="utf-8")
    Archive = Area / "Recovered.zip"
    if Marker in Notice:
        Revision = re.search(r"Gargantuan Engine build revision ([0-9a-f]+)", Notice)[1]
        Archive.write_bytes(ReadArchive(Notice, Revision))
    else:
        Revision = "0" * 40
        Archive.write_bytes(b"missing source")
    Review["Source"] = {"Revision": Revision, "ArchiveSha256": Digest(Archive),
                        "RecipientDirections": "Recover the ZIP offline from this file.",
                        "RetrievalEvidence": Proof(Evidence, "Synthetic archive retrieval")}
    Review.update(Decision="Approved", ReviewedBy="FixtureOnly",
                  BuildEvidenceSha256=Proof(Evidence, "Synthetic build provenance"))
    Review["Components"] = [{
        "Name": "Test fixture", "Version": "1", "Origin": "Local test", "License": "Synthetic",
        "DistributionBasis": "Automated regression only", "Files": sorted(Review["Files"]),
        "Notices": Review["Content"]["Notices"], "RightsEvidenceSha256": Proof(Evidence, "Synthetic rights record"),
        "Scripts": [Item["Id"] for Item in Review["Content"]["Scripts"]],
        "Assets": [Item["AssetId"] for Item in Review["Content"]["Assets"]],
    }]
    return Review, Archive, Marker in Notice


class Trial:
    def __init__(self, Root, Tools, Project, ProjectId, Name, Target):
        self.Area = Root / Name
        self.Area.mkdir()
        self.Work = self.Area / "Pair"
        self.Package = self.Area / "Relocated"
        self.Evidence = self.Area / "Evidence"
        self.Evidence.mkdir()
        self.Project, self.Tools, self.Target = Project, Tools, Target
        self.Command = [sys.executable, "-B", Distribution / "commercial_release.py"]
        self.Options = ["--target", Target, "--channel", "FixtureOnly", "--project-id", ProjectId,
                        "--tools", Tools, "--project", Project, "--workspace", self.Work]
        Run([*self.Command, "prepare", *self.Options], Message="Review required")
        self.Draft = Fixture.ReadJson(self.Work / "Review.DRAFT.json")
        Check(self.Draft["Decision"] == "Draft" and not self.Draft["Components"], "Builder filled its own approval")
        shutil.copytree(self.Work / "CLI", self.Package)
        self.Review, self.Archive, self.Covered = FixtureApproval(self.Area, self.Package, self.Draft, self.Evidence)
        self.Files = self.Review["Files"]
        self.Content = self.Review["Content"]
        Plan = self.Review["Build"]["Plan"]
        Check(len(Plan) > 128 and self.Content["EngineSources"] == sorted(EngineSources) and
              all(Row["Representation"] == "Compiled" for Row in self.Content["Scripts"]), "Incomplete policy review")
        PrivateId = Fixture.ResourceId("RD1AuthoritativeInventory")
        Check((ScriptPath(PrivateId) in self.Files) == (Target != "DistributedPlayer"), "Wrong script audience")
        Check(any(Item.get("PreparedContentId") for Item in self.Content["Assets"]), "Missing prepared asset witness")
        Passed(f"{Name} both exporters identical, {len(self.Files)} files, "
               f"{len(self.Content['Scripts'])}/{len(Plan)} scripts, {len(self.Content['Assets'])} assets")

    def Verify(self, Review=None, Error=None, Pin=None, Installed=None, Options=None):
        Approval = self.Area / "TestApproval.json"
        Fixture.WriteJson(Approval, self.Review if Review is None else Review)
        Command = [*self.Command, "verify", *(Options or self.Options), "--review", Approval,
                   "--review-sha256", Pin or Digest(Approval), "--package", Installed or self.Package,
                   "--evidence", self.Evidence, "--retrieved-source", self.Archive]
        return Run(Command, Error is None, Error or "[Commercial:Verify]")

    def Trust(self):
        return ["--expected-manifest-sha256", self.Files[ManifestName]]

    def Install(self, Destination):
        Run([ToolPaths(self.Tools)["CLI"], "build", "--project", self.Project, "--output", Destination,
             "--configuration", "Release", "--distribution", self.Work / "Request.json"])
        Check(Inventory(Destination) == self.Files, "Replacement differs from clean install")
        if self.Covered:
            self.Verify(Installed=Destination)
            Fixture.Startup(Destination, "relocated", self.Area, Fixture.Environment(), self.Trust())
            Check(Inventory(Destination) == self.Files, "Startup modified the approved installation")


def RejectionControls(First):
    Hold = "[Commercial:Hold]"
    First.Verify(First.Draft, "Missing independent decision")
    for Missing in ("Source", "Components", "BuildEvidenceSha256"):
        Bad = copy.deepcopy(First.Review)
        del Bad[Missing]
        First.Verify(Bad, "unexpected review fields")
    First.Verify(Error="digest mismatch", Pin="1" * 64)
    for Option, Value in (("--channel", "Other"), ("--target", "DedicatedServer"), ("--project-id", "1" * 32)):
        Options = First.Options.copy()
        Options[Options.index(Option) + 1] = Value
        First.Verify(Error=Hold, Options=Options)
    Passed("draft, incomplete review, wrong external digest, channel, role and game held")

    for Key in ("Scripts", "Assets", "Notices", "EngineSources", "SavedSourceSha256"):
        Bad = copy.deepcopy(First.Review)
        if Key == "SavedSourceSha256":
            Bad["Content"][Key].popitem()
        else:
            Bad["Content"][Key].pop()
        First.Verify(Bad, "Approval differs at Content")
    Bad = copy.deepcopy(First.Review)
    Bad["Build"]["EditorHost"]["Producer"] = "CLI"
    First.Verify(Bad, "Approval differs at Build")
    Receipt = First.Work / "Build.json"
    Saved = Receipt.read_bytes()
    Bad = Fixture.ReadJson(Receipt)
    Bad["Plan"].pop()
    Fixture.WriteJson(Receipt, Bad)
    First.Verify(Error="Unreviewed plan entries")
    Receipt.write_bytes(Saved)
    InputFile = First.Project / ".gargantuan/assets/catalog.json"
    Saved = InputFile.read_bytes()
    InputFile.write_bytes(Saved + b" ")
    First.Verify(Error="Different policy, inputs or producers")
    InputFile.write_bytes(Saved)
    PairFile = First.Work / "EditorHost" / "unreleased.log"
    PairFile.write_text("fixture")
    First.Verify(Error="staged different files")
    PairFile.unlink()
    Passed("unapproved script, asset, notice, Engine module, incomplete plan and producer drift held")

    for Key in ("Scripts", "Assets", "Notices", "Files"):
        Bad = copy.deepcopy(First.Review)
        Bad["Components"][0][Key].pop()
        First.Verify(Bad, Hold)
    Bad = copy.deepcopy(First.Review)
    Derivative = next(Item for Item in First.Content["Assets"] if Item.get("PreparedContentId"))
    PathName = next(Name for Name in AssetPaths(Derivative) if Derivative["PreparedContentId"] in Name)
    Bad["Components"][0]["Files"].remove(PathName)
    First.Verify(Bad, "derivative")
    for Hash in (First.Review["BuildEvidenceSha256"], First.Review["Source"]["RetrievalEvidence"],
                 First.Review["Components"][0]["RightsEvidenceSha256"]):
        File = First.Evidence / (Hash + ".proof")
        Bytes = File.read_bytes()
        File.unlink()
        First.Verify(Error=Hold)
        File.write_bytes(b"changed")
        First.Verify(Error="Private evidence")
        File.write_bytes(Bytes)
    Passed("missing rights, evidence substitution, uncovered files, notices and derivative held")

    for Extra in ("game.pdb", "runtime/Old.luau", "review.json", "launch.log", "unreleased.wav"):
        Item = First.Package / Extra
        Check(not Item.exists(), "Unexpected test path conflict")
        Item.write_bytes(b"fixture")
        First.Verify(Error="exact delivered files differ")
        Item.unlink()
    for Name in (ManifestName, First.Content["Executable"], "notices/Gargantuan.txt", "notices/Luau.txt", PathName,
                 First.Content["EngineSources"][0], ScriptPath(First.Content["Scripts"][0]["Id"])):
        File = First.Package / Name
        Saved = File.read_bytes()
        File.write_bytes(Saved + b"changed")
        First.Verify(Error="exact delivered files differ")
        File.write_bytes(Saved)
    if First.Covered:
        Bad = copy.deepcopy(First.Review)
        Bad["Source"]["Revision"] = "0" * 40
        First.Verify(Bad, "retrieval evidence")
        Saved = First.Archive.read_bytes()
        First.Archive.write_bytes(b"wrong")
        First.Verify(Error="Retrieved source archive differs")
        First.Archive.write_bytes(Saved)
    Passed("extra payloads, changed executable, manifest, code, notices, prepared files and stale install held")


def RequestControls(TrialCase):
    Tools, Project = TrialCase.Tools, TrialCase.Project
    Settings = Project / ".gargantuan"
    File = Settings / "runtime-distribution.json"
    Saved = File.read_bytes()
    Policy = Request("OfflinePlayer", "FixtureOnly")
    CLI = ToolPaths(Tools)["CLI"]
    Transaction = TrialCase.Area / "Rejected"
    RequestFile = TrialCase.Area / "Denied.json"

    def Deny(Attempt, Code, Configuration="Release"):
        Fixture.WriteJson(RequestFile, Attempt)
        Run([CLI, "build", "--project", Project, "--distribution", RequestFile, "--configuration", Configuration,
             "--output", Transaction], False, Code)
        Check(not Transaction.exists(), "Denied request created an output")

    for Change in ({"CommercialCandidate": None}, {"CommercialCandidate": {"Version": 1, "Channel": ""}},
                   {"CommercialCandidate": {"Version": 2, "Channel": "Future"}}, {"Preset": "Open"},
                   {"Preset": "Hybrid"}, {"Diagnostics": "PrivateSymbols"}, {"PolicyTarget": "Elsewhere"}):
        Deny(dict(Policy, **Change), "InvalidPolicy")
    Deny(Policy, "CommercialPolicy", "Development")
    File.unlink()
    Deny(Policy, "InvalidPolicy")
    # A normal offline Release retains the legacy project semantics.
    Legacy = TrialCase.Area / "Legacy"
    Run([CLI, "build", "--project", Project, "--output", Legacy, "--configuration", "Release"])
    Check(Fixture.ReadJson(Legacy / ManifestName)["PackageFormatVersion"] == 2 and
          Fixture.ReadMarker in (Legacy / "content/game.instance.json").read_text(encoding="utf-8"),
          "Missing legacy readable source control")
    Example = json.loads(Saved)
    Id = Fixture.ResourceId("RD1Controller0144")
    Example["Groups"] = {"Training": {"Members": [Id], "Representation": "Source"}}
    Fixture.WriteJson(File, Example)
    Deny(Policy, "CommercialPolicy")
    Plan = TrialCase.Review["Build"]["Plan"]
    Check(next(Index for Index, Row in enumerate(Plan) if Row["SourceId"] == Id) >= 128, "Exception was visible")
    (TrialCase.Area / "DeniedEditor").mkdir()
    try:
        ExportEditor(ToolPaths(Tools)["EditorHost"], Project, TrialCase.Area / "DeniedEditor", Policy)
    except ValueError as Error:
        Check("Export failed" in str(Error), "Expected terminal EditorHost denial")
    else:
        raise RuntimeError("EditorHost accepted the hidden source exception")
    Check(not (TrialCase.Area / "DeniedEditor/EditorHost").exists(), "Failed job published a package")
    File.write_bytes(Saved)
    Passed("legacy source preserved, missing role, malformed request and exception past row 128 held on both routes")


def AddFutureAsset(Tools, Project):
    Cue = Project / "assets/Unreleased.wav"
    Cue.parent.mkdir(exist_ok=True)
    with wave.open(str(Cue), "wb") as Audio:
        Audio.setnchannels(1)
        Audio.setframerate(24000)
        Audio.setsampwidth(2)
        Audio.writeframes(b"\x00\x00\x05\x00" * 3000)
    with Editor(ToolPaths(Tools)["EditorHost"]) as Host:
        Host.Call("Handshake")
        Host.Call("OpenProject", Root=Project.as_posix())
        Result = Host.Call("ImportAsset", Source="assets/Unreleased.wav", Kind="Audio", Name="Unreleased")
        Check(Result["OperationSucceeded"], "Failed to import future asset")
        Host.Call("SaveProject")
    Assets = Fixture.ReadJson(Project / ".gargantuan/assets/catalog.json")["Assets"]
    return next(Item["AssetId"] for Item in Assets if Item["Name"] == "Unreleased")


def ExerciseChanges(Root, Tools, Project, ProjectId, Original):
    Updated = Root / "Changed"
    shutil.copytree(Project, Updated)
    Document = Updated / ".gargantuan/project.instance.json"
    World = Fixture.ReadJson(Document)
    Children = next(Node for Node in World["Children"] if Node["Name"] == "GameScripts")["Children"]
    Removed = next(Child for Child in Children if Child["Name"] == "RD1Controller0144")
    Children.remove(Removed)
    Fixture.WriteJson(Document, World)
    Future = AddFutureAsset(Tools, Updated)
    Patch = Trial(Root, Tools, Updated, ProjectId, "Patch", "OfflinePlayer")
    Check(Future in Patch.Review["Components"][0]["Assets"], "Missing trusted future asset control")
    Withheld = copy.deepcopy(Patch.Review)
    Withheld["Components"][0]["Assets"].remove(Future)
    Patch.Verify(Withheld, "Missing component coverage")
    OldCode = ScriptPath(Removed["Properties"]["SourceId"]["String"])
    Check(OldCode in Original.Files and OldCode not in Patch.Files, "No retired script to test")
    Destination = Root / "Installed"
    Saved = Root / "SeparateSave"
    Saved.write_bytes(b"fixture")
    Original.Install(Destination)
    Patch.Install(Destination)
    Check(not (Destination / OldCode).exists(), "Stale script survived upgrade")
    Original.Install(Destination)
    Check((Destination / OldCode).is_file() and Saved.read_bytes() == b"fixture", "Reversal changed sibling data")
    Passed("real replacement, withdrawn script, rollback and sibling preservation")

    return Updated, Future


def NetworkControls(Root, Tools, Project, ProjectId, Future):
    Server = Trial(Root, Tools, Project, ProjectId, "Authority", "DedicatedServer")
    Client = Trial(Root, Tools, Project, ProjectId, "Client", "DistributedPlayer")
    Check(Future in Server.Review["Components"][0]["Assets"] and
          Future not in Client.Review["Components"][0]["Assets"], "Incorrect visibility of unshared asset")
    Check(Server.Content["Runtime"]["ClientCodeIdentity"] == Client.Content["Runtime"]["ClientCodeIdentity"],
          "Client projection identity mismatch")
    for Case in (Server, Client):
        if Case.Covered:
            Case.Verify()
        Case.Verify(Installed=Client.Package if Case is Server else Server.Package, Error="exact delivered files differ")
    if Server.Covered and Client.Covered:
        Fixture.Startup(Server.Package, "authority", Server.Area, Fixture.Environment(), Server.Trust(), Server=True)
        Fixture.Loopback(Server.Package, Client.Package, Server.Area, Fixture.Environment(), Fixture.Environment(),
                         ServerTrust=Server.Trust(), PlayerTrust=Client.Trust())
        Check(Inventory(Server.Package) == Server.Files and Inventory(Client.Package) == Client.Files,
              "Loopback modified an installed package")
        Passed("installed server authority, client and GUI scripts, loopback join and reconnect")
    Shared = Root / "Shared"
    shutil.copytree(Project, Shared)
    File = Shared / ".gargantuan/package-audience.json"
    Policy = Fixture.ReadJson(File)
    Policy["SharedAssets"].append(Future)
    Fixture.WriteJson(File, Policy)
    Premature = Trial(Root, Tools, Shared, ProjectId, "SharedFuture", "DistributedPlayer")
    Check(Future in Premature.Review["Components"][0]["Assets"] and
          Premature.Content["Runtime"]["ClientCodeIdentity"] == Client.Content["Runtime"]["ClientCodeIdentity"],
          "Expected asset-only change without script identity change")
    Client.Verify(Installed=Premature.Package, Error="exact delivered files differ")
    Passed("full server, projected client, wrong role and new shared asset under unchanged client code identity")


def Main():
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument("--tools", type=Path, required=True)
    Parser.add_argument("--network", action="store_true")
    Parser.add_argument("--require-covered-source", action="store_true")
    Args = Parser.parse_args()
    Tools = Args.tools.absolute()
    with tempfile.TemporaryDirectory(prefix="Gcr") as Temp:
        Root = Path(Temp)
        Project = Root / "Game"
        ProjectId, Doc = Fixture.MakeFixture(Repository / "samples/FirstCompleteGame", Project, 145)
        Fixture.WriteJson(Doc.parent / "runtime-distribution.json", {
            "Version": 1, "SessionIdentity": Fixture.ResourceId("CommercialTestSession"),
            "Targets": {Target: {"Representation": "Compiled", "Diagnostics": "Minimal"} for Target in Targets},
        })
        First = Trial(Root, Tools, Project, ProjectId, "Original", "OfflinePlayer")
        if First.Covered:
            First.Verify()
            Passed("recipient-recovered source, synthetic rights and verified native admission")
        else:
            Check(not Args.require_covered_source, "Expected covered source in the actual stage")
            First.Verify(Error="[Commercial:Hold]")
            Passed("development notice held")
        RequestControls(First)
        RejectionControls(First)
        Changed, Future = ExerciseChanges(Root, Tools, Project, ProjectId, First)
        if Args.network:
            NetworkControls(Root, Tools, Changed, ProjectId, Future)
        Check(Inventory(First.Package) == First.Files, "Checks changed the installed package")
        Passed("complete, no publication")


if __name__ == "__main__":
    Main()
