# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Reproduce GW-CREATOR-026 using an isolated actual GroundworkHybrid copy.

Requires explicit old and current distributions. Retains all project/source IDs,
assets and actual game modules. Acceptance-only bootstrap replacements avoid
terrain generation/input and drive public saves plus actual GH1 region data.
The fixture does not claim to migrate the owner's historical pre-release slot.
All packages, profiles, logs and receipts are retained beneath a new --output.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess

from ReleaseReceipt import ManifestPin
from SpatialConstructionPackageSession import ConsoleCapture, ManagedEnvironment


Entry = '''
local Menu = Instance.new("ScreenGui")
Menu.Parent = script.Parent
assert(game:SetMainMenu(Menu).Ok)
local App = game:GetService("ApplicationService")
local Saves = game:GetService("WorldSaveService")
local Sessions = game:GetService("SessionService")
task.defer(function()
    local Listed = Saves:List():Await()
    assert(Listed.Ok, Listed.Code)
    local Slot = Listed.Value.Items[1]
    if not Slot then
        assert(MODE == "Create")
        local Created = Saves:Create({Name = "Groundwork retained", Seed = "GH1|Mixed|groundwork|Creative"}):Await()
        assert(Created.Ok, Created.Code)
        Slot = Created.Value
    end
    print("[Groundwork:UpdateAcceptance] Identity " .. Slot.SaveId .. " " .. Slot.WorldId)
    if MODE == "Reject" then
        assert(Slot.Compatibility == "RequiresMigration")
        assert(Sessions:StartLocal({SaveId = Slot.SaveId}):Await().Code == "Incompatible")
        print("[Groundwork:UpdateAcceptance] Incompatible rejected")
    else
        if MODE == "Adopt" then
            local Adopted = Saves:AdoptCompatibility({SaveId = Slot.SaveId, ExpectedBaseline = Slot.CompatibilityFingerprint}):Await()
            assert(Adopted.Ok, Adopted.Code)
            assert(Adopted.Value.PreviousCompatibilityFingerprint == Slot.CompatibilityFingerprint)
        end
        local Started = Sessions:StartLocal({SaveId = Slot.SaveId}):Await()
        assert(Started.Ok, Started.Code)
        task.wait(3)
        assert(Sessions:Leave():Await().Ok)
        print("[Groundwork:UpdateAcceptance] Returned to title")
    end
    assert(App:Quit().Ok)
end)
'''

World = '''
local Store = game:GetService("DataStoreService"):GetDocumentStore("GroundworkRegionsV2")
local Persistence = require("@game/Server/Managers/RegionPersistenceManager")
task.defer(function()
    assert(Persistence.Start(function() end))
    -- Qualify the actual GH1 persistence contract without terrain generation.
    -- Geometry application is the only suppressed manager callback.
    assert(Persistence.LoadRegion({}, 0, 0, function() end))
    if CREATE then
        assert(Persistence.Count() == 0)
        assert(Persistence.Record({Kind = "Place", X = 1, Y = 8, Z = 1, Definition = "project:stone", Rotation = 1}, function() end))
    end
    assert(Persistence.Count() == 1)
    local Operation = Store:GetAsync("Region_0_0", 2000)
    local Read = Operation:Poll()
    for _ = 1, 120 do
        if Read.Status ~= "Pending" then break end
        task.wait(0.01)
        Read = Operation:Poll()
    end
    assert(Read.Status == "Ok", Read.Status)
    local Document = Read.Record.Value
    assert(Document.Version == 2 and Document.RegionX == 0 and Document.RegionZ == 0 and #Document.Rows == 1)
    local Cell = Document.Rows[1]
    assert(#Cell == 5 and Cell[1] == 1 and Cell[2] == 8 and Cell[3] == 1 and Cell[4] == "project:stone" and Cell[5] == 1)
    print("[Groundwork:UpdateAcceptance] GH1 region retained revision " .. Read.Record.Revision)
    Persistence.Stop()
end)
'''


def Digest(File):
    return hashlib.sha256(File.read_bytes()).hexdigest()


def TreeDigest(Root):
    return {File.relative_to(Root).as_posix(): Digest(File) for File in sorted(Root.rglob("*")) if File.is_file()}


def Child(Node, Name):
    return next(Item for Item in Node["Children"] if Item["Name"] == Name)


def Prepare(Source, Output):
    Output.mkdir(parents=True, exist_ok=False)
    Project = Output / "Project"
    Project.mkdir()
    Before = {}
    for Name in (".gargantuan", "Assets", "Game"):
        Before[Name] = TreeDigest(Source / Name)
        shutil.copytree(Source / Name, Project / Name)
    Scene = json.loads((Project / ".gargantuan/project.instance.json").read_bytes())
    Identity = json.loads((Project / ".gargantuan/project.json").read_bytes())["ProjectId"]
    Application = Child(Scene, "Application")
    Server = Child(Scene, "Server")
    Managers = Child(Child(Child(Scene, "ReplicatedStorage"), "Groundwork"), "Client")
    Gameplay = Child(Child(Managers, "Managers"), "GameplayManager")
    Original = Gameplay["Properties"]["Source"]["String"]
    if Original.count("Camera.Pitch = -20") != 1 or Original.count('local Message = "Preparing your valley…"') != 1:
        raise ValueError("Actual Groundwork camera/arrival source changed; review the fixture before running")
    if any(Name in Scene["Properties"] for Name in ("WorldDataVersion", "WorldGeneratorVersion", "WorldCompatibleBaselines")):
        raise ValueError("Groundwork already declares a compatibility policy; review its actual baseline")
    return Project, Scene, Identity, Before, Child(Application, "Bootstrap"), Child(Server, "Bootstrap"), Gameplay, Original


def Main():
    Parser = argparse.ArgumentParser(description=__doc__)
    for Name in ("project", "packager", "runtime", "previous-packager", "previous-runtime"):
        Parser.add_argument("--" + Name, type=lambda Value: Path(Value).resolve(strict=True), required=True)
    Parser.add_argument("--output", type=lambda Value: Path(Value).resolve(), required=True)
    Parser.add_argument("--prepare-only", action="store_true")
    Options = Parser.parse_args()
    Root = Options.output
    if Root == Options.project or Root.is_relative_to(Options.project):
        Parser.error("output must be outside the supplied game")
    Project, Scene, Identity, Before, App, Server, Gameplay, Original = Prepare(Options.project, Root)
    Receipt = dict(Version=1, ProjectId=Identity, Source=str(Options.project), SourceHashes=Before,
                   Scope="Acceptance-only bootstraps; actual Groundwork identity/modules/assets and GH1 region public datastore",
                   HistoricalSlotReproduced=False, Executed=False, Passed=False, Packages={}, Runs={})
    for Name in ("packager", "runtime", "previous_packager", "previous_runtime"):
        File = getattr(Options, Name)
        if File.is_dir():
            File = File / ("GargantuanPlayer.exe" if os.name == "nt" else "GargantuanPlayer")
        Receipt[Name] = dict(Path=str(File), Sha256=Digest(File))

    def Invoke(Name, Arguments, Timeout):
        Receipt["LastAction"] = Name
        with (Root / (Name + ".log")).open("wb") as Log:
            Result = subprocess.run([str(Value) for Value in Arguments], cwd=Root,
                env=ManagedEnvironment(), stdout=Log, stderr=subprocess.STDOUT, timeout=Timeout, **ConsoleCapture())
        Text = (Root / (Name + ".log")).read_text(errors="replace")
        if Result.returncode or "Reached requested frame limit" in Text:
            raise RuntimeError(Name + " failed; see retained log")
        return Text

    def Build(Name, Mode, Updated, Packager, Runtime):
        App["Properties"]["Source"]["String"] = "local MODE = " + json.dumps(Mode) + "\n" + Entry
        Server["Properties"]["Source"]["String"] = World.replace("CREATE", "true" if Mode == "Create" else "false")
        Gameplay["Properties"]["Source"]["String"] = Original.replace("Camera.Pitch = -20", "Camera.Pitch = -25") \
            .replace('local Message = "Preparing your valley…"', 'local Message = "Ready to arrive…"') if Updated else Original
        (Project / ".gargantuan/project.instance.json").write_text(json.dumps(Scene), encoding="utf-8")
        if Options.prepare_only:
            Receipt["Prepared"] = True
            return None
        Stage = Root / (Name + "-Staging")
        BuildLog = Invoke(Name + "-Build", [Packager, "build", "--project", Project, "--runtime", Runtime,
            "--output", Stage, "--configuration", "Release"], 120)
        Installed = Root / Name
        Stage.rename(Installed)
        # The explicitly supplied pre-migration Packager may predate build receipts.
        OldTool = Packager == Options.previous_packager and '"ManifestSha256"' not in BuildLog
        Pin = [] if OldTool else ManifestPin(BuildLog)
        Invoke(Name + "-Validate", [Packager, "validate", Installed, *Pin], 30)
        Manifest = json.loads((Installed / "game.package.json").read_bytes())
        assert Manifest["ProjectId"] == Identity
        Receipt["Packages"][Name] = dict(ManifestSha256=Digest(Installed / "game.package.json"),
            PlayerSha256=Digest(Installed / Manifest["Player"]), WorldContract=Manifest.get("WorldCompatibility"))
        return Installed

    def Play(Name, Package, Required):
        Player = Package / ("GargantuanPlayer.exe" if os.name == "nt" else "GargantuanPlayer")
        Output = Invoke(Name, [Player, "--headless", "--profile-root", Root / "Profile", "--max-frames", "1800"], 45)
        for Marker in Required:
            assert Marker in Output, Name + " missing " + Marker
        Found = re.search(r"Identity ([0-9a-f]{32}) ([0-9a-f]{32})", Output)
        assert Found, Name + " missing stable world identity"
        Receipt["Runs"][Name] = dict(SaveId=Found[1], WorldId=Found[2], LogSha256=Digest(Root / (Name + ".log")))
        return Found.group(0)

    try:
        Old = Build("OldPublished", "Create", False, Options.previous_packager, Options.previous_runtime)
        if Options.prepare_only:
            Receipt["PreparedSceneSha256"] = Digest(Project / ".gargantuan/project.instance.json")
            return
        Root.joinpath("Profile").mkdir()
        OriginalIdentity = Play("OldCreate", Old, ("GH1 region retained revision", "Returned to title"))
        Manifest = json.loads((Old / "game.package.json").read_bytes())
        Gameplay = Manifest.get("RuntimeDistribution", {}).get("LegacyWorldProjectSha256") or Digest(Old / Manifest["Startup"]["Project"])
        Previous = Gameplay + "/" + "/".join(Digest(Old / Manifest["Startup"][Name]) if Manifest["Startup"].get(Name)
            else hashlib.sha256(b"").hexdigest() for Name in ("AssetCatalog", "ContentManifest", "PreRun"))
        Strict = Build("CurrentStrictUpdate", "Reject", True, Options.packager, Options.runtime)
        assert Play("StrictRejected", Strict, ("Incompatible rejected",)) == OriginalIdentity
        Scene["Properties"].update(WorldDataVersion={"String": "GroundworkWorldV1"},
            WorldGeneratorVersion={"String": "GH1"}, WorldCompatibleBaselines={"String": json.dumps([Previous])})
        Compatible = Build("DeclaredCompatible", "Adopt", True, Options.packager, Options.runtime)
        assert Play("AdoptRetained", Compatible, ("GH1 region retained revision", "Returned to title")) == OriginalIdentity
        Scene["Properties"]["WorldCompatibleBaselines"] = {"String": ""}
        Current = Build("OrdinaryUpdate", "Accept", True, Options.packager, Options.runtime)
        for Index in (1, 2):
            assert Play("FreshRetained" + str(Index), Current, ("GH1 region retained revision", "Returned to title")) == OriginalIdentity
        Receipt.update(Executed=True, Passed=True, PreviousBaseline=Previous)
    finally:
        assert all(TreeDigest(Options.project / Name) == Hashes for Name, Hashes in Before.items()), "source game changed"
        (Root / "Receipt.json").write_text(json.dumps(Receipt, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    Main()
