# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at http://mozilla.org/MPL/2.0/.

"""Create a private review draft or verify one installed, deterministic commercial candidate. Never publish."""
import argparse
from pathlib import Path
import re
import subprocess
import sys
import zipfile

from build_runtime_source import SourceKit
from commercial_content import (
    AssetPaths, Fields, Inspect, IsDigest, IsId, ManifestName, Names, Read, Regular, Request, Require, Role, Same,
    ReviewError, SavedScripts, ScriptPath, Targets,
)
from commercial_export import CheckBuild, ExportCLI, ExportEditor, Inputs, RunPackager, ToolPaths, Write
from release_inventory import Digest, Inventory, Verify
from runtime_source import Marker


def Separate(Left, Right):
    First, Second = Left.resolve(), Right.resolve()
    Require(not First.is_relative_to(Second) and not Second.is_relative_to(First),
            "Keep the project, tools, private review workspace and deliverable separate")


def Capture(Args, Build):
    Target = Args.target
    Policy = Request(Target, Args.channel)
    Snapshot = Inputs(Args.project, Args.tools, Target, Args.project_id)
    Included = CheckBuild(Build, Policy, Args.project, Args.project_id, Snapshot)
    Work = Args.workspace
    Require(Same(Read(Work / "Request.json", 8192), Policy), "Export request changed")
    CLI, EditorHost = Work / "CLI", Work / "EditorHost"
    Files = Inventory(CLI)
    Require(Files == Inventory(EditorHost), "CLI and EditorHost staged different files")
    Content = Inspect(CLI, Files, Target, Args.project_id, Included)
    Content["SavedSourceSha256"] = SavedScripts(Args.project, Snapshot["Saved"]["project.instance.json"], Build["Plan"])
    Envelope = Build["CLI"]
    Require(Same(Envelope["Revision"], Content["Revision"]) and Envelope["ManifestSha256"] == Files[ManifestName]
            and Envelope["ExecutableSha256"] == Files[Content["Executable"]], "Build receipt and package disagree")
    return {"Version": 1, "ProjectId": Args.project_id, "Channel": Args.channel, "Target": Target,
            "Role": Role(Target), "Build": Build, "Content": Content, "Files": Files}


def Prepare(Args):
    Policy = Request(Args.target, Args.channel)
    Work = Args.workspace
    Binaries = ToolPaths(Args.tools)
    Snapshot = Inputs(Args.project, Args.tools, Args.target, Args.project_id)
    Work.mkdir(exist_ok=False)
    CLI = ExportCLI(Binaries["CLI"], Args.project, Work, Policy)
    Require(Snapshot == Inputs(Args.project, Args.tools, Args.target, Args.project_id), "Inputs changed during CLI export")
    EditorHost, Plan = ExportEditor(Binaries["EditorHost"], Args.project, Work, Policy)
    Build = {"Inputs": Snapshot, "Request": Policy, "CLI": CLI, "EditorHost": EditorHost, "Plan": Plan}
    Candidate = Capture(Args, Build)
    # The builder cannot fill in a decision, provenance, rights or any human approval.
    Draft = dict(Candidate, Decision="Draft", ReviewedBy="", BuildEvidenceSha256="", Components=[],
                 Source={"Revision": "", "ArchiveSha256": "", "RecipientDirections": "", "RetrievalEvidence": ""})
    Write(Work / "Build.json", Build)
    Write(Work / "Review.DRAFT.json", Draft)
    print("[Commercial:Prepare] Review required. No approval or publication.")


def Evidence(Directory, Identity):
    Require(IsDigest(Identity), "A private evidence digest is required")
    Item = Directory / (Identity + ".proof")
    Require(Regular(Item) > 0 and Digest(Item) == Identity, "Private evidence is empty or differs from its approval")


def CheckRights(Review, Directory):
    Regular(Directory, Directory=True)
    Evidence(Directory, Review["BuildEvidenceSha256"])
    Evidence(Directory, Review["Source"]["RetrievalEvidence"])
    Content = Review["Content"]
    Scripts = {Row["Id"] for Row in Content["Scripts"]}
    Assets = {Row["AssetId"]: AssetPaths(Row) for Row in Content["Assets"]}
    Notices = set(Content["Notices"])
    Credited, AuthorizedScripts, AuthorizedAssets = set(), set(), set()
    Require(type(Review["Components"]) is list and Review["Components"], "Missing component rights review")
    for Item in Review["Components"]:
        Fields(Item, "Name Version Origin License DistributionBasis Files Notices Scripts Assets RightsEvidenceSha256")
        Evidence(Directory, Item["RightsEvidenceSha256"])
        Paths = Names(Item["Files"])
        Credits = Names(Item["Notices"])
        Code, Art = Names(Item["Scripts"]), Names(Item["Assets"])
        Require(Credits <= Notices and Code <= Scripts and Art <= Assets.keys(), "Unknown component coverage")
        Require(all(ScriptPath(Id) in Paths for Id in Code) and all(Assets[Id] <= Paths for Id in Art),
                "Rights review omits the corresponding script, asset or derivative")
        Credited.update(Credits)
        AuthorizedScripts.update(Code)
        AuthorizedAssets.update(Art)
    Require(Credited == Notices and AuthorizedScripts == Scripts and AuthorizedAssets == Assets.keys(),
            "Missing component coverage for notices, authored scripts or assets")


def CheckSource(Archive, Revision):
    # The existing archive checker verifies recovery, format and MPL. Also require the
    # exact allowlisted editable source and dependency pins from the reviewed Git commit.
    Expected = SourceKit(Path(__file__).resolve().parents[2], Revision)
    with zipfile.ZipFile(Archive) as Recovered:
        Require(sorted(Recovered.namelist()) == sorted(Expected), "Unexpected matching-source archive membership")
        for Item in Recovered.infolist():
            Data = Expected[Item.filename]
            Require(Item.file_size == len(Data) and Recovered.read(Item) == Data, "Source differs from build revision")


def CheckApproval(Args):
    Work, Installed = Args.workspace, Args.package
    for Private in (Args.review, Args.evidence, Args.retrieved_source):
        for Folder in (Work, Installed, Args.project, Args.tools):
            Separate(Private, Folder)
    for Folder in (Work, Args.project, Args.tools):
        Separate(Folder, Installed)
    Require(IsDigest(Args.review_sha256), "An independent review digest is required")
    Review = Read(Args.review, 64 << 20, Args.review_sha256)
    Require(Review["Decision"] == "Approved" and type(Review["ReviewedBy"]) is str and Review["ReviewedBy"].strip(),
            "Missing independent decision or reviewer")
    Regular(Work, Directory=True)
    Build = Read(Work / "Build.json", 16 << 20)
    Candidate = Capture(Args, Build)
    Fields(Review, " ".join(Candidate) + " Decision ReviewedBy Components Source BuildEvidenceSha256")
    for Key, Expected in Candidate.items():
        Require(Same(Review[Key], Expected), "Approval differs at " + Key)
    Source = Review["Source"]
    Fields(Source, "Revision RecipientDirections RetrievalEvidence ArchiveSha256")
    Require(type(Source["Revision"]) is str and re.fullmatch(r"(?:[a-f0-9]{40}|[a-f0-9]{64})", Source["Revision"])
            and type(Source["RecipientDirections"]) is str and Source["RecipientDirections"].strip()
            and IsDigest(Source["ArchiveSha256"]), "Incomplete matching-source review")
    CheckRights(Review, Args.evidence)
    Regular(Args.retrieved_source)
    # Reuse the release inventory's exact file, component, notice, prerequisite and recovered-source checks.
    Verify(Installed, Review["Role"], Review, Args.retrieved_source)
    Notice = (Installed / "notices/Gargantuan.txt").read_text(encoding="utf-8")
    Require(Marker in Notice, "Commercial v1 requires the verified embedded matching-source route")
    CheckSource(Args.retrieved_source, Source["Revision"])

    # Only now ask the separately reviewed native tool to admit the installed bytecode with the external pin.
    Packager = ToolPaths(Args.tools)["CLI"]
    Require(Digest(Packager) == Review["Build"]["Inputs"]["Tools"]["CLI"], "Validator changed")
    Audience = "DistributedPlayer" if Args.target == "DistributedPlayer" else "Trusted"
    Pin = Review["Files"][ManifestName]
    RunPackager(Packager, ["validate", Installed, "--audience", Audience, "--expected-manifest-sha256", Pin])
    Require(Inventory(Installed) == Review["Files"], "Installation changed during validation")
    print(f"[Commercial:Verify] Verified {Args.target}, {len(Review['Files'])} files, manifest {Pin}. No publication.")


def HoldReason(Error):
    if isinstance(Error, ReviewError):
        return str(Error)
    # General inventory and archive helpers may include private path names.
    # Return only a known reason, never their per-file detail.
    if type(Error) is ValueError:
        for Reason in ("Review role or exact delivered files differ", "Incomplete component review",
                       "Unreviewed payload files", "Component paths or notice destinations differ",
                       "Incomplete release notice", "Missing or changed component license",
                       "Missing matched-source recipient retrieval evidence", "Retrieved source archive differs",
                       "The delivered source differs", "Missing release-specific Windows prerequisite directions"):
            if str(Error).startswith(Reason):
                return Reason
    return "Missing, malformed or unreadable input"


def Main():
    Parser = argparse.ArgumentParser(description=__doc__)
    Commands = Parser.add_subparsers(required=True)
    for Name, Function in (("prepare", Prepare), ("verify", CheckApproval)):
        Command = Commands.add_parser(Name, allow_abbrev=False)
        Command.set_defaults(Run=Function)
        Command.add_argument("--target", choices=Targets, required=True)
        Command.add_argument("--channel", required=True)
        Command.add_argument("--project-id", required=True, help="Independent expected game identity")
        for Option in ("project", "tools", "workspace"):
            Command.add_argument("--" + Option, required=True, type=Path)
        if Name == "verify":
            Command.add_argument("--review-sha256", required=True, help="Approved digest from private release control")
            for Option in ("package", "review", "evidence", "retrieved-source"):
                Command.add_argument("--" + Option, required=True, type=Path)
    Args = Parser.parse_args()
    for Key, Value in vars(Args).items():
        if isinstance(Value, Path):
            setattr(Args, Key, Value.absolute())
    Require(IsId(Args.project_id), "Expected a persisted ProjectId")
    for Root in (Args.tools, Args.project):
        Regular(Root, Directory=True)
        Separate(Root, Args.workspace)
    Separate(Args.project, Args.tools)
    Args.Run(Args)


if __name__ == "__main__":
    try:
        Main()
    except (OSError, ValueError, TypeError, KeyError, AttributeError, OverflowError, RecursionError,
            RuntimeError, subprocess.CalledProcessError, zipfile.BadZipFile) as Error:
        # Keep raw replies, package contents, machine paths and private evidence out of release logs.
        sys.exit("[Commercial:Hold] " + HoldReason(Error))
