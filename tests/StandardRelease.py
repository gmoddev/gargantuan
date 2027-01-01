# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at http://mozilla.org/MPL/2.0/.

"""Paired ordinary Release exports, direct launch, legacy controls and failure atomicity."""
import argparse
import json
from pathlib import Path
import shutil
import tempfile
import time

from CommercialRelease import (AddFutureAsset, Check, Digest, Editor, EngineSources, Fixture,
                               InstalledEnvironment, Inventory, ManifestName, Repository, Request, Run, ToolPaths)
from commercial_content import Compiler, RequiredNotices
from ReleaseReceipt import ManifestPin


def Passed(Description):
    print("[Release:Test] PASS " + Description, flush=True)


class Exports:
    def __init__(self, Tools, Root, Project):
        self.Root = Root
        self.Project = Project
        self.Tools = Tools
        self.Cli = ToolPaths(Tools)["CLI"]
        self.Host = ToolPaths(Tools)["EditorHost"]

    def Build(self, Name, Failure=None, *, LaunchPolicy=None, Mode=None, Target=None, Audience=None,
              Configuration="Release", DefaultCli=False, Exact=True, Preview=False):
        Cli, Studio = (self.Root / (Name + Suffix) for Suffix in ("C", "E"))
        Previous = [Inventory(PathName) if PathName.exists() else None for PathName in (Cli, Studio)]
        Parameters = {"Configuration": Configuration}
        Command = [self.Cli, "build", "--project", self.Project, "--output", Cli]
        if not DefaultCli:
            Command.extend(["--configuration", Configuration])
        for Value, Field, Option in ((Mode, "ReleaseMode", "--release-mode"), (Target, "Target", "--target"),
                                     (Audience, "Audience", "--audience")):
            if Value is not None:
                Parameters[Field] = Value
                Command.extend([Option, Value])
        if LaunchPolicy is not None:
            RequestFile = self.Root / "Request.json"
            Fixture.WriteJson(RequestFile, LaunchPolicy)
            Command.extend(["--distribution", RequestFile])
            Parameters["RuntimeDistribution"] = LaunchPolicy
        Output = Run(Command, Failure is None, Failure)
        with Editor(self.Host) as Host:
            Capabilities = Host.Call("Handshake")["Capabilities"]
            Check("StandardReleaseV1" in Capabilities, "EditorHost omitted Standard support")
            Host.Call("OpenProject", Root=self.Project.as_posix())
            Revision = Host.Call("GetProjectState")["AuthoritativeRevision"]
            if Preview:
                Inspection = Host.Call("InspectPackagePolicy", ExpectedRevision=Revision, **Parameters)
                ExpectedTarget = Target or ("DistributedPlayer" if Audience == "DistributedPlayer" else "OfflinePlayer")
                Check(Inspection["ReleaseMode"] == "Standard" and Inspection["Target"] == ExpectedTarget
                      and Inspection["Rows"] and all(
                    Row["Representation"] == "Compiled" and Row["Diagnostics"] == "Minimal"
                    for Row in Inspection["Rows"] if Row["Audience"] != "Excluded"), "Unexpected default policy")
                Parameters["ExpectedPolicySha256"] = Inspection["PolicySha256"]
            try:
                Job = Host.Call("StartPackageBuild", ExpectedRevision=Revision, OutputDirectory=Studio.as_posix(),
                                **Parameters)
            except ValueError as Error:
                Check(Failure and str(Error).endswith(" with " + Failure), f"EditorHost capture {Error} expected {Failure}")
                Result = None
            else:
                Deadline = time.monotonic() + 60
                while True:
                    Result = Host.Call("GetPackageBuildState", JobId=Job["JobId"])
                    Check(Result["JobId"] == Job["JobId"], "Job changed during export")
                    if Result["Complete"]:
                        break
                    Check(time.monotonic() < Deadline, "Export timeout")
                    time.sleep(.02)
                Codes = [Item["Code"] for Item in Result["Diagnostics"]]
                Check(Result["Ok"] == (not Failure) and (not Failure or Failure in Codes),
                      f"Unexpected EditorHost build result {Result['Ok']} {Codes}, expected {Failure}")
        if Failure:
            Check(Previous == [Inventory(PathName) if PathName.exists() else None for PathName in (Cli, Studio)],
                  "Rejected release changed the destination")
            return
        if Exact:
            Check(Inventory(Cli) == Inventory(Studio), "CLI and EditorHost packages differ for " + Name)
        if Configuration == "Development":
            Check("ReleaseMode" not in Result, "Release mode escaped into Development")
            return Cli, Studio, []
        if Mode in (None, "Standard"):
            self.Pin = ManifestPin(Output)
        Receipt = next(json.loads(Line) for Line in Output.splitlines() if Line.startswith("{"))
        Expected = Mode or "Standard"
        Role = Target or (LaunchPolicy or {}).get("Target") or (
            "DistributedPlayer" if Audience == "DistributedPlayer" else "OfflinePlayer")
        for Record, Folder, Field in ((Receipt, Cli, "ExecutableSha256"), (Result, Studio, "PlayerExecutableSha256")):
            Check(Record["Ok"] and Record["ReleaseMode"] == Expected and Record["Target"] == Role
                  and "CommercialCandidate" not in Record and Record["ManifestSha256"] == Digest(Folder / ManifestName)
                  and Record[Field] == Digest(Fixture.PackageExecutable(Folder)), "Missing native mode, role or digests")
        Check(sorted(Receipt["Diagnostics"]) == sorted(Codes), "Diagnostic codes differ")
        return Cli, Studio, Codes


def CheckProjections(Folder, Listed):
    Regions = 0
    for Name in Listed:
        if Name == "content/client-code.json":
            Code = Fixture.ReadJson(Folder / Name)["Code"]
            Check(all(Entry.get("Source") == "" and "ReplicatedSource" not in Entry for Entry in Code),
                  "Readable client code")
        elif Name.endswith(".instance.json") or Name == "content/application.json":
            Region = Name.startswith("content/regions/")
            Regions += int(Region)
            Root = Fixture.ReadJson(Folder / Name)
            Nodes = [Root["Template"] if Name == "content/application.json" else Root]
            while Nodes:
                Node = Nodes.pop()
                Check(not {"Source", "ReplicatedSource"}.intersection(Node.get("Properties", {})),
                      "Readable source in " + Name)
                if Region:
                    Check(Node.get("ClassName") not in ("Script", "ModuleScript"), "Streamed script in " + Name)
                Nodes.extend(Node.get("Children", []))
    return Regions


def CheckStandard(Folder, Role, Codes, Covered):
    Manifest = Fixture.ReadJson(Folder / ManifestName)
    Runtime = Manifest["RuntimeDistribution"]
    Check(Runtime["Target"] == Role and Runtime["Compiler"] == Compiler,
          "Unexpected role or Luau optimization profile")
    Check(("LegacyWorldProjectSha256" in Runtime) == (Role != "DistributedPlayer"),
          "An undeclared compiled world needs its own gameplay hash, private to the world owner")
    Fixture.CheckPackage(Folder, "Compiled", False, Distributed=Role == "DistributedPlayer")
    Catalog = Fixture.ReadJson(Folder / "content/runtime-scripts.json")["Scripts"]
    Check(Catalog and all(Entry["Representation"] == "Compiled" and Entry["Diagnostics"] == "Minimal"
                          for Entry in Catalog), "Source or private diagnostics present")
    Files = Inventory(Folder)
    Listed = {File["Path"]: File["Sha256"] for File in Manifest["Content"]}
    Check(Listed == {Name: Hash for Name, Hash in Files.items() if Name != ManifestName}, "Unlisted package content")
    Check(EngineSources == {Name for Name in Listed if Name.endswith(".luau")} and RequiredNotices <= Listed.keys(),
          "Engine source and license materials changed")
    Check({Name for Name in Listed if Name.endswith(".luac")} ==
          {"content/scripts/" + Item["Id"] + ".luac" for Item in Catalog}, "Code file set mismatch")
    Check(not any(Name.endswith((".lua", ".pdb", ".log", ".tsv", ".sym")) for Name in Listed),
          "Unexpected source, logs or symbols")
    CheckProjections(Folder, Listed)
    Notice = (Folder / "notices/Gargantuan.txt").read_bytes()
    Expected = "InternalRuntime" if b"Internal build only." in Notice else "KeepNotices"
    Check(Expected in Codes and "CheckRights" in Codes and (not Covered or Expected == "KeepNotices"),
          "Missing licensing directions")
    Passed(f"{Role}, {len(Files)} files, {len(Catalog)} O0 Minimal scripts, 17 Engine modules, {Expected}")


def Main():
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument("--tools", type=Path, required=True)
    Parser.add_argument("--network", action="store_true")
    Parser.add_argument("--require-covered-source", action="store_true")
    Args = Parser.parse_args()
    Tools = Args.tools.resolve()
    with tempfile.TemporaryDirectory(prefix="Gsr") as Temp:
        Root = Path(Temp).resolve()
        Project = Root / "Game"
        _, Document = Fixture.MakeFixture(Repository / "samples/FirstCompleteGame", Project, 145)
        Policy = Document.parent / "runtime-distribution.json"
        Check(not Policy.exists(), "Fixture already has a policy")
        Test = Exports(Tools, Root, Project)
        Inputs = Inventory(Project)
        Cli, Studio, Codes = Test.Build("Base", DefaultCli=True)
        CheckStandard(Cli, "OfflinePlayer", Codes, Args.require_covered_source)
        Check("FullProject" in Codes and Inventory(Project) == Inputs, "Missing scope warning or mutated project")
        Previous = Inventory(Cli)
        Fixture.Startup(Studio, "direct", Root, InstalledEnvironment(), ())
        Fixture.Startup(Cli, "cli", Root, InstalledEnvironment(), ())
        Check(Inventory(Studio) == Previous == Inventory(Cli), "Launch altered the release")
        Run([Test.Cli, "validate", Studio, *Test.Pin])
        Run([Test.Cli, "validate", Cli], False, "UntrustedBytecode")
        Run([Test.Cli, "validate", Cli, "--require-package-publisher"], False, "PublisherRequired")
        Run([Test.Cli, "validate", Cli, "--expected-manifest-sha256", "1" * 64], False, "ManifestDigestMismatch")
        Passed("CLI default and EditorHost direct start with no review, enrollment, policy or external pin")
        Controls(Test, Document, Previous)
        Legacy(Test, Document, Args.network)
        SdkChecks(Test)
        Application(Test, Document, Args.network)
        Installation(Test, Document)
        if Args.network:
            Network(Test, Document, Args.require_covered_source)


def Application(Test, Document, Networked):
    Previous = Document.read_bytes()
    World = Fixture.ReadJson(Document)
    Fixture.AddApplication(World)
    Workspace = next(Node for Node in World["Children"] if Node["ClassName"] == "Workspace")
    # Force a streamable unit and a second anchored subtree that must stay in the bootstrap snapshot.
    Anchor = {"Anchored": {"Bool": True}, "Size": {"Vector3": [2, 2, 2]}}
    Workspace["Children"].append(Fixture.Node("Region", "Part", Anchor))
    Child = Fixture.CodeNode("RegionPrivate", "ModuleScript", "-- region-private-source-marker\nreturn 23")
    Workspace["Children"].append(Fixture.Node("BoundRegion", "Part", Anchor, Children=[Child]))
    Fixture.WriteJson(Document, World)
    Roles = ["OfflinePlayer"] + (["DedicatedServer", "DistributedPlayer"] if Networked else [])
    for Role in Roles:
        Name = "Menu" + Role
        Cli, Studio, _ = Test.Build(Name, Target=Role)
        Files = Inventory(Cli)
        Client = Role != "DedicatedServer"
        Check(("content/application.json" in Files) == Client, "Wrong application template recipient")
        Regions = CheckProjections(Cli, Files)
        Public = Role == "DistributedPlayer"
        Check(Regions == 0 if Public else Regions > 0, "Wrong region projection")
        Catalog = Fixture.ReadJson(Cli / "content/runtime-scripts.json")["Scripts"]
        Menu = {Fixture.ResourceId("TitleController"), Fixture.ResourceId("TitleText")}
        Ids = {Entry["Id"] for Entry in Catalog}
        Check(Menu <= Ids if Client else Menu.isdisjoint(Ids), "Wrong application script recipient")
        Check((Fixture.ResourceId("RegionPrivate") in Ids) != Public, "Wrong scripted region recipient")
        Check(all(Entry["Representation"] == "Compiled" and Entry["Diagnostics"] == "Minimal" for Entry in Catalog),
              "Nonstandard diagnostics or representation in menu release")
        if Client:
            Check(Fixture.ReadJson(Cli / ManifestName)["PackageFormatVersion"] == 6, "Application format")
            _, Log = Fixture.Run([Fixture.PackageExecutable(Studio), "--headless", "--max-frames", "100"],
                                 Name, Studio, Test.Root, InstalledEnvironment())
            Check(b"[Lifecycle:SignedPackage] Title ready" in Log, "Compiled menu and sibling failed to run")
        else:
            Fixture.Startup(Studio, Name, Test.Root, InstalledEnvironment(), (), Server=True)
        Passed(f"{Role} application projection, streamed regions={Regions}, direct launch")
    Document.write_bytes(Previous)


def Installation(Test, Document):
    Earlier = Test.Root / "BaseC"
    Before = Inventory(Earlier)
    Original = Document.read_bytes()
    World = Fixture.ReadJson(Document)
    Script = next(Item for Item, _ in Fixture.WalkNodes(World) if Item["Name"] == "RD1Controller0144")
    Script["Properties"]["Source"]["String"] = "return 995841\n"
    Fixture.WriteJson(Document, World)
    Revised = Document.read_bytes()
    Patch, _, _ = Test.Build("Patch")
    Document.write_bytes(Original)
    Check(Before != Inventory(Patch) and Digest(Fixture.PackageExecutable(Earlier)) !=
          Digest(Fixture.PackageExecutable(Patch)), "An authored update did not change the native binding")
    # Install a complete, relocated build, then exercise both real destination replacement paths.
    # Native publication owns lock handling, cancellation, rollback and refusal of foreign content.
    Installed, EditorInstall = (Test.Root / ("Installed" + Suffix) for Suffix in ("C", "E"))
    for Folder in (Installed, EditorInstall):
        shutil.copytree(Earlier, Folder)
    for Label, Version, Saved in (("clean", Earlier, Original), ("patch", Patch, Revised),
                                  ("rollback", Earlier, Original)):
        if Label != "clean":
            Document.write_bytes(Saved)
            Current, EditorCurrent, _ = Test.Build("Installed")
            Check((Current, EditorCurrent) == (Installed, EditorInstall), "Replacement path changed")
        Expected = Inventory(Version)
        for Folder in (Installed, EditorInstall):
            Check(Inventory(Folder) == Expected, "Replacement did not match the clean build")
            Fixture.Startup(Folder, Label + Folder.name[-1], Test.Root, InstalledEnvironment(), ())
            Check(Inventory(Folder) == Expected, "Installed contents changed")
    # A trusted native program must not accept even a complete *other* valid release.
    Host = Fixture.PackageExecutable(Installed)
    shutil.copyfile(Fixture.PackageExecutable(Patch), Host)
    def Deny(Name, Reason, *Flags):
        _, Log = Fixture.Run([Host, "--headless", "--startup-smoke", *Flags], Name, Installed, Test.Root,
                             InstalledEnvironment(), Deny=True)
        Check(Reason.encode() in Log and Fixture.ClientProof.encode() not in Log, f"Unexpected admission error {Name}: {Log[-500:]!r}")
    Deny("partial-update", "ReleaseBinding")
    shutil.copyfile(Fixture.PackageExecutable(Earlier), Host)
    Deny("explicit-digest", "ManifestDigestMismatch", "--expected-manifest-sha256", "1" * 64)
    Deny("explicit-publisher", "PublisherRequired", "--require-package-publisher")
    Artifact = next((Installed / "content/scripts").glob("*.luac"))
    Artifact.write_bytes(b"interrupted update")
    Fixture.Run([Host, "--headless", "--startup-smoke"], "damaged", Installed, Test.Root,
                InstalledEnvironment(), Deny=True)
    shutil.copyfile(Earlier / Artifact.relative_to(Installed), Artifact)
    Check(Inventory(Installed) == Before, "Recovery was incomplete")
    Fixture.Startup(Installed, "recovered", Test.Root, InstalledEnvironment(), ())
    Passed("clean install, code update, rollback, mixed builds, external requirements, damaged artifact and recovery")


def Legacy(Test, Document, Networked):
    Original = Document.read_bytes()
    World = Fixture.ReadJson(Document)
    Script = next(Item for Item, _ in Fixture.WalkNodes(World) if Item["Name"] == "RD1Controller")
    Text = Script["Properties"]["Source"]["String"]
    Script["Properties"]["Source"]["String"] = "local = invalid -- do-not-release"
    Fixture.WriteJson(Document, World)
    Test.Build("Base", "CompilationFailed")
    Script["Properties"]["Source"]["String"] = Text
    del Script["Properties"]["SourceId"]
    Fixture.WriteJson(Document, World)
    LegacyFile = Document.read_bytes()
    One, Two, Codes = Test.Build("Legacy", Exact=False)
    Check("GeneratedSourceIds" in Codes and Document.read_bytes() == LegacyFile, "Legacy identity warning or mutation")
    for Index, Package in enumerate((One, Two)):
        Check("do-not-release" not in (Package / "content/game.instance.json").read_text("utf-8"), "Leaked example")
        Check(not Fixture.ScanMarkers(Package)[Fixture.CompiledMarker], "Legacy release silently reverted to source")
        Fixture.Startup(Package, "legacy" + str(Index), Test.Root, InstalledEnvironment(), ())
    if Networked:
        Test.Build("Base", "SaveScriptIds", Target="DistributedPlayer")
        Test.Build("Base", "SaveScriptIds", Target="DedicatedServer")
    Policy = Document.parent / "runtime-distribution.json"
    Fixture.WriteJson(Policy, {"Version": 1, "Targets": {"OfflinePlayer": {
        "Representation": "Compiled", "Diagnostics": "Minimal"}}})
    Test.Build("Base", "CommercialPolicy", Mode="StrictCommercial", LaunchPolicy=Request("OfflinePlayer", "Review"))
    Policy.unlink()
    Document.write_bytes(Original)
    Schema = Document.parent / "prerun.luau"
    Check(not Schema.exists(), "Unexpected schema")
    Schema.write_text("-- synthetic authoring schema\n", encoding="utf-8")
    Test.Build("Base", "UnsupportedRuntime")
    Shared, _, _ = Test.Build("SchemaSource", Mode="Source")
    Check((Shared / "content/prerun.luau").read_bytes() == Schema.read_bytes(), "Explicit PreRun changed")
    Schema.unlink()
    Passed("compiler error never fell back, generated IDs warned, strict held, PreRun required explicit source")

def SdkChecks(Test):
    # Keep the original SDK untouched. Both producers in this isolated fixture resolve the same role SDK.
    Tools = Test.Root / "FixtureTools"
    Sdk = Tools / "RuntimeDistribution"
    shutil.copytree(Test.Tools / Sdk.name, Sdk)
    for Executable in ToolPaths(Test.Tools).values():
        shutil.copy2(Executable, Tools / Executable.name)
    for Library in Sdk.glob("*.dll"):
        shutil.copy2(Library, Tools / Library.name)
    for Folder in ("runtime", "shaders"):
        shutil.copytree(Sdk / Folder, Tools / Folder)
    Private = Exports(Tools, Test.Root, Test.Project)
    Good, _, _ = Private.Build("InstalledSdk")
    Check(Inventory(Good) == Inventory(Test.Root / "BaseC"), "Relocated SDK differs")
    Receipt = Sdk / "release-template.json"
    Manifest = Sdk / "runtime-distribution.json"
    Template, Definition = Receipt.read_bytes(), Manifest.read_bytes()
    Receipt.unlink()
    Private.Build("InstalledSdk", "MissingReleaseTemplate")
    Receipt.write_bytes(Template)
    Notice = "notices/Luau.txt"
    Original = (Sdk / Notice).read_bytes()
    (Sdk / Notice).write_bytes(b"not the license")
    Private.Build("InstalledSdk", "ReleaseInventory")
    (Sdk / Notice).write_bytes(Original)
    Missing, Files = json.loads(Template), json.loads(Definition)
    del Missing["Files"][Notice]
    Files["Files"] = [Row for Row in Files["Files"] if Row["Path"] != Notice]
    Fixture.WriteJson(Receipt, Missing)
    Fixture.WriteJson(Manifest, Files)
    Private.Build("InstalledSdk", "MissingReleaseMaterial")
    Extra = "runtime/Unreleased.luau"
    (Sdk / Extra).write_text("-- unexpected source\n", encoding="utf-8")
    Extended, Files = json.loads(Template), json.loads(Definition)
    Extended["Files"][Extra] = ["Runtime", Digest(Sdk / Extra)]
    Files["Files"].append({"Path": Extra, "Category": "Runtime"})
    Files["Files"].sort(key=lambda Row: Row["Path"])
    Fixture.WriteJson(Receipt, Extended)
    Fixture.WriteJson(Manifest, Files)
    Private.Build("InstalledSdk", "ReleaseInventory")
    Receipt.write_bytes(Template)
    Manifest.write_bytes(Definition)
    (Sdk / Extra).unlink()
    Check(Inventory(Sdk) == Inventory(Test.Tools / Sdk.name), "Synthetic SDK was not restored")
    Passed("isolated SDK relocation, missing template, altered and omitted licenses, unexpected readable runtime")


def Network(Test, Document, Covered):
    Future = AddFutureAsset(Test.Tools, Test.Project)
    Policy = Document.parent / "runtime-distribution.json"
    Fixture.WriteJson(Policy, {"Version": 1, "SessionIdentity": ""})
    Test.Build("Base", "InvalidPolicy", Target="DedicatedServer")
    Policy.unlink()
    Audience = Document.parent / "package-audience.json"
    Saved = Audience.read_bytes()
    Audience.unlink()
    Test.Build("Base", "ReleaseAsset", Target="DistributedPlayer")
    Fixture.WriteJson(Audience, {"Version": 1, "SharedAssets": ["0" * 32]})
    Test.Build("Base", "ReleaseAsset", Audience="DistributedPlayer")
    Audience.write_bytes(Saved)
    Server, _, ServerCodes = Test.Build("S", Target="DedicatedServer", Preview=True)
    Client, _, ClientCodes = Test.Build("C", Audience="DistributedPlayer", Preview=True)
    Directed, _, _ = Test.Build("D", Target="DistributedPlayer")
    Check(Inventory(Directed) == Inventory(Client), "Target and legacy audience differ")
    Run([Test.Cli, "build", "--project", Test.Project, "--target", "DistributedPlayer",
         "--runtime", Test.Tools / "ServerRuntimeDistribution", "--output", Test.Root / "WrongRole"],
        False, "AudienceViolation")
    Check(not (Test.Root / "WrongRole").exists(), "An incompatible SDK created a package")
    CheckStandard(Server, "DedicatedServer", ServerCodes, Covered)
    CheckStandard(Client, "DistributedPlayer", ClientCodes, Covered)
    Check("ServerOnly" in ServerCodes and "FullProject" not in ClientCodes, "Role warnings")
    for Package, Expected in ((Server, True), (Client, False)):
        Assets = Fixture.ReadJson(Package / "content/assets/catalog.json")["Assets"]
        Check(any(Item["AssetId"] == Future for Item in Assets) == Expected, "Private asset visibility")
    Fixture.Startup(Server, "server", Test.Root, InstalledEnvironment(), (), Server=True)
    Fixture.Loopback(Server, Client, Test.Root, InstalledEnvironment(), InstalledEnvironment(),
                     ServerTrust=(), PlayerTrust=())
    Inferred = Test.Root / "ServerInferred"
    Run([Test.Cli, "build", "--project", Test.Project, "--runtime", Test.Tools / "ServerRuntimeDistribution",
         "--output", Inferred])
    Check(Inventory(Server) == Inventory(Inferred), "Legacy Server runtime selection differs")
    Passed("policy-free Server, projected Player, private asset, GUI, join and reconnect")


def Controls(Test, Document, Previous):
    Test.Build("Base", "InvalidReleaseMode", Mode="StrictCommercial")
    Test.Build("Base", "InvalidReleaseMode", Mode="Advanced")
    Open = {"Version": 1, "Preset": "Open", "Target": "OfflinePlayer"}
    Compiled = dict(Open, Preset="Compiled", Diagnostics="Minimal")
    Test.Build("Base", "InvalidReleaseMode", LaunchPolicy=dict(Compiled, Diagnostics="LineInfo"))
    Test.Build("Base", "InvalidReleaseMode", Mode="Advanced", LaunchPolicy=Open)
    Test.Build("Base", "InvalidReleaseMode", Mode="StrictCommercial", LaunchPolicy=Compiled)
    Test.Build("Base", "AudienceViolation", Target="DedicatedServer", LaunchPolicy=Compiled)
    Test.Build("Base", "InvalidReleaseMode", Mode="Unrecognized")
    Test.Build("Base", "AudienceViolation", Target="DedicatedServer", Audience="DistributedPlayer")
    Test.Build("Base", "InvalidReleaseMode", Mode="Standard", LaunchPolicy=Request("OfflinePlayer", "Preview"))
    Test.Build("Base", "InvalidReleaseMode", Mode="Standard", Configuration="Development")
    Test.Build("Base", "InvalidReleaseMode", LaunchPolicy=Open)
    Test.Build("Base", "InvalidPolicy", LaunchPolicy=Request("OfflinePlayer", "Preview"), Mode="StrictCommercial")
    Passed("invalid modes, conflicting roles, missing strict policy and attempted downgrade held both destinations")
    Dev, _, _ = Test.Build("Dev", Configuration="Development")
    Source, _, Codes = Test.Build("Source", Mode="Source")
    for Game in (Source, Dev):
        Fixture.CheckPackage(Game, "Open", False, Legacy=True)
    Check("SourceDistribution" in Codes, "Explicit source warning")
    Managed, _, ManagedCodes = Test.Build("Explicit", Mode="Source", LaunchPolicy=Open)
    Fixture.CheckPackage(Managed, "Open", False)
    Check("SourceDistribution" in ManagedCodes, "Explicit managed source warning")
    Advanced, _, _ = Test.Build("Advanced", Mode="Advanced", LaunchPolicy=Compiled)
    Fixture.CheckPackage(Advanced, "Compiled", False)
    Run([Test.Cli, "validate", Advanced], False, "UntrustedBytecode")
    Check(Digest(Fixture.PackageExecutable(Advanced)) == Digest(Test.Tools / "RuntimeDistribution" /
          Fixture.PackageExecutable(Advanced).name), "Advanced modified the generic host")
    # A readable catalog has no removed code to account for. A Development
    # manifest cannot opt into Release-only world metadata either.
    for Folder in (Managed, Advanced):
        File = Folder / ManifestName
        Original = File.read_bytes()
        Manifest = json.loads(Original)
        if Folder == Managed:
            Check("LegacyWorldProjectSha256" not in Manifest["RuntimeDistribution"], "Readable world hash override")
            Manifest["RuntimeDistribution"]["LegacyWorldProjectSha256"] = "a" * 64
        else:
            Check("LegacyWorldProjectSha256" in Manifest["RuntimeDistribution"], "Missing compiled legacy world hash")
            Manifest["Configuration"] = "Development"
        Fixture.WriteJson(File, Manifest)
        Run([Test.Cli, "validate", Folder, "--expected-manifest-sha256", Digest(File)], False, "InvalidPolicy")
        File.write_bytes(Original)
    Passed("Development, explicit legacy and managed Source, Advanced preserved independent admission")
    Policy = Document.parent / "runtime-distribution.json"
    Fixture.WriteJson(Policy, {"Version": 1, "Unrecognized": True})
    Test.Build("Base", "InvalidPolicy")
    Fixture.WriteJson(Policy, {"Version": 1, "Defaults": {"Representation": "Compiled"}})
    Cli, _, _ = Test.Build("Same", Mode="Standard", Preview=True)
    Check(Inventory(Cli) == Previous, "Equivalent explicit Standard and default exports differ")
    Id = Fixture.ResourceId("RD1Controller0144")
    Fixture.WriteJson(Policy, {"Version": 1, "Groups": {"OldRule": {"Members": [Id], "Representation": "Source"}}})
    Test.Build("Base", "ReadableSource")
    Test.Build("Base", "ReadableSource", Mode="Advanced", LaunchPolicy=Compiled)
    Fixture.WriteJson(Policy, {"Version": 1, "Overrides": {Id: {"Diagnostics": "PrivateSymbols"}}})
    Test.Build("Base", "InvalidReleaseScript")
    Policy.unlink()
    Passed("optional preview, explicit Standard, late source and private diagnostics rules")


if __name__ == "__main__":
    Main()
