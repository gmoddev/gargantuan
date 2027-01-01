# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Build real old/update/new packages and migrate one retained world between them."""
import argparse
from contextlib import closing
import hashlib
import json
import os
from pathlib import Path
import re
import sqlite3
from uuid import uuid4

from ReleaseReceipt import ManifestPin
from SpatialConstructionPackageSession import ManagedEnvironment, WriteJson
from InstalledWorldAcceptance import Run, Workspace
from StandaloneLifecyclePlayer import PrepareProject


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
        local Created = Saves:Create({Name = "Retained world", Seed = "17"}):Await()
        assert(Created.Ok, Created.Code)
        Slot = Created.Value
    end
    if Slot.RecoveryState == "Migrating" then
        assert(Slot.Compatibility == "RequiresRecovery" and Slot.RecoveryId ~= "")
        local Blocked = Sessions:StartLocal({SaveId = Slot.SaveId}):Await()
        assert(not Blocked.Ok and Blocked.Code == "RequiresRecovery", Blocked.Code)
        print("[WorldSave:MigrationAcceptance] Pending migration blocks startup")
    elseif Slot.Compatibility == "RequiresMigration" then
        local Blocked = Sessions:StartLocal({SaveId = Slot.SaveId}):Await()
        assert(not Blocked.Ok and Blocked.Code == "Incompatible", Blocked.Code)
        print("[WorldSave:MigrationAcceptance] Incompatible package blocks startup")
    else
        print("[WorldSave:MigrationAcceptance] Starting world")
        local Started = Sessions:StartLocal({SaveId = Slot.SaveId}):Await()
        assert(Started.Ok, Started.Code)
        task.wait(1)
        print("[WorldSave:MigrationAcceptance] Leaving world")
        assert(Sessions:Leave():Await().Ok)
        print("[WorldSave:MigrationAcceptance] World returned to menu")
    end
    assert(App:Quit().Ok)
end)
'''

Gameplay = '''
local Store = game:GetService("DataStoreService"):GetDocumentStore("MigrationAcceptance")
local function Await(Operation)
    for _ = 1, 240 do
        local Result = Operation:Poll()
        if Result.Status ~= "Pending" then return Result end
        task.wait(0.01)
    end
    Operation:Cancel()
    error("[WorldSave:MigrationAcceptance] World operation did not settle")
end
task.defer(function()
    local Read = Await(Store:GetAsync("Progress", 2000))
    if Read.Status == "Missing" then
        assert(EXPECTED_SCHEMA == 1)
        local Saved = Await(Store:PutAsync("Progress", {Schema = 1, Count = 7}, "0", 2000))
        assert(Saved.Status == "Ok", Saved.Status)
    else
        assert(Read.Status == "Ok", Read.Status)
        assert(Read.Record.Value.Schema == EXPECTED_SCHEMA and Read.Record.Value.Count == 7)
        if EXPECTED_SCHEMA == 2 then assert(Read.Record.Value.Added == true) end
    end
    print("[WorldSave:MigrationAcceptance] Gameplay schema EXPECTED_SCHEMA retained Count=7")
end)
'''


def ReadCatalog(PathValue):
    with closing(sqlite3.connect(PathValue)) as Database:
        Payload = Database.execute("SELECT payload FROM records WHERE store=? AND key=?", ("ApplicationWorldCatalog", "Slots")).fetchone()[0]
        return json.loads(Payload)["Slots"][0]


def Main():
    Parser = argparse.ArgumentParser(description=__doc__)
    for Name in ("project", "packager", "runtime"):
        Parser.add_argument("--" + Name, type=lambda Value: Path(Value).resolve(strict=True), required=True)
    Options = Parser.parse_args()
    Options.cycles = 1
    with Workspace("WorldMigration-") as Scratch:
        Root = Path(Scratch)
        Project = PrepareProject(Options, Root, "Menu")
        File = Project / ".gargantuan/project.instance.json"
        Scene = json.loads(File.read_bytes())
        Application = next(Item for Item in Scene["Children"] if Item["Name"] == "Application")
        Application["Children"][0]["Properties"]["Source"]["String"] = Entry
        Observer = next(Item for Item in Scene["Children"] if Item["Name"] == "GameScripts")["Children"][0]
        Observer["Properties"]["RunContext"] = {"EnumItem": ["RunContext", "Server"]}
        Scene["Properties"]["WorldGeneratorVersion"] = {"String": "1"}

        def Package(Name, Schema, Harmless=False):
            Scene["Properties"]["WorldDataVersion"] = {"String": str(Schema)}
            Observer["Properties"]["Source"]["String"] = Gameplay.replace("EXPECTED_SCHEMA", str(Schema))
            if Harmless:
                Application["Children"][0]["Properties"]["Source"]["String"] = Entry + "\n-- compatible menu arrival-status update\n"
                Observer["Properties"]["Source"]["String"] += "\nlocal InitialCameraPitch = 0.15\n"
            else:
                Application["Children"][0]["Properties"]["Source"]["String"] = Entry
            WriteJson(File, Scene)
            Stage = Root / (Name + "-Stage")
            BuildLog = Run([Options.packager, "build", "--project", Project, "--runtime", Options.runtime,
                 "--output", Stage, "--configuration", "Release"], Root)
            Installed = Root / Name
            Stage.rename(Installed)
            Run([Options.packager, "validate", Installed, *ManifestPin(BuildLog)], Root)
            return Installed / ("GargantuanPlayer.exe" if os.name == "nt" else "GargantuanPlayer")

        def Play(Player, Marker, Schema=None):
            Output = Run([Player, "--headless", "--max-frames", "1200", "--profile-root", Root], Root, ManagedEnvironment())
            assert "[WorldSave:MigrationAcceptance] " + Marker in Output, Output[-4000:]
            assert "Reached requested frame limit" not in Output, Output[-4000:]
            if Schema is not None:
                assert f"Gameplay schema {Schema} retained Count=7" in Output, Output[-4000:]

        Old = Package("Old", 1)
        Play(Old, "World returned to menu", 1)
        Catalog = next(Root.glob("*/world-catalog.sqlite"))
        Original = ReadCatalog(Catalog)
        OriginalFile = Catalog.parent / (Original["SaveId"] + ".sqlite")
        Update = Package("CompatibleUpdate", 1, True)
        Play(Update, "World returned to menu", 1)
        assert ReadCatalog(Catalog)["WorldId"] == Original["WorldId"]
        Before = hashlib.sha256(OriginalFile.read_bytes()).hexdigest()
        New = Package("NewFormat", 2)
        Play(New, "Incompatible package blocks startup")
        Inspection = Run([New, "--headless", "--inspect-world-contract"], Root, ManagedEnvironment())
        Target = re.search(r"Baseline=(world-v2/[0-9a-f]{64})", Inspection).group(1)
        with closing(sqlite3.connect(OriginalFile)) as Database:
            Revision = Database.execute("SELECT revision FROM records WHERE kind=1 AND store=? AND key=?", ("MigrationAcceptance", "Progress")).fetchone()[0]
        Plan = {"Version": 1, "MigrationId": uuid4().hex, "SaveId": Original["SaveId"],
                "ExpectedBaseline": Original["Baseline"], "TargetBaseline": Target,
                "Operations": [{"Kind": "Document", "Operation": "Put", "Store": "MigrationAcceptance", "Key": "Progress",
                                "ExpectedRevision": Revision + 999, "Value": {"Added": True, "Count": 7, "Schema": 2}}]}
        PlanFile = Root / "Migration.json"
        WriteJson(PlanFile, Plan)
        Maintenance = [New, "--headless", "--migrate-world-plan", PlanFile, "--profile-root", Root]
        Failed = Run(Maintenance, Root, ManagedEnvironment(), Expected=32)
        assert "Status=Conflict" in Failed and "RecoveryId=" in Failed
        Play(New, "Pending migration blocks startup")
        assert ReadCatalog(Catalog)["Baseline"] == Original["Baseline"]
        Run([*Maintenance, "--abort-world-migration"], Root, ManagedEnvironment())
        assert (Catalog.parent / (Plan["MigrationId"] + ".sqlite")).is_file()
        Plan["MigrationId"] = uuid4().hex
        Plan["Operations"][0]["ExpectedRevision"] = Revision
        WriteJson(PlanFile, Plan)
        for _ in range(2):
            Output = Run(Maintenance, Root, ManagedEnvironment())
            assert "Status=Ok" in Output
        After = ReadCatalog(Catalog)
        assert After["SaveId"] == Original["SaveId"] and After["WorldId"] == Original["WorldId"]
        assert After["StorageId"] == Plan["MigrationId"] and After["PreviousStorageId"] == Original["SaveId"]
        assert hashlib.sha256(OriginalFile.read_bytes()).hexdigest() == Before
        Play(New, "World returned to menu", 2)
        Play(New, "World returned to menu", 2)
        Play(Old, "Incompatible package blocks startup")
        print("[WorldSave:MigrationAcceptance] Installed update, failure, abort, migration, replay, restart and downgrade passed")


if __name__ == "__main__":
    Main()
