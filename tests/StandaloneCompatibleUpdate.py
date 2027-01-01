"""Install successive packages and retain one world's actual durable record.

Optional --previous-packager/--previous-runtime exercise a real older Engine
distribution; without them a readable snapshot and Standard share a legacy world.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re

from SpatialConstructionPackageSession import ManagedEnvironment, WriteJson
from InstalledWorldAcceptance import Run, Workspace
from StandaloneLifecyclePlayer import PrepareProject


Menu = '''
local Menu = Instance.new("ScreenGui")
Menu.Parent = script.Parent
assert(game:SetMainMenu(Menu).Ok)
local App = game:GetService("ApplicationService")
local Saves = game:GetService("WorldSaveService")
local Sessions = game:GetService("SessionService")
task.defer(function()
    print("[WorldSave:UpdateAcceptance] Listing worlds")
    local Listed = Saves:List():Await()
    if not Listed.Ok then
        print("[WorldSave:UpdateAcceptance] CatalogDenied " .. Listed.Code)
        assert(App:Quit().Ok)
        return
    end
    local Slot = Listed.Value.Items[1]
    if not Slot then
        print("[WorldSave:UpdateAcceptance] Creating world")
        assert(MODE == "Create")
        local Created = Saves:Create({Name = "Preserved", Seed = "572"}):Await()
        assert(Created.Ok, Created.Code)
        Slot = Created.Value
    end
    print("[WorldSave:UpdateAcceptance] Identity " .. Slot.SaveId .. " " .. Slot.WorldId)
    if MODE == "Create" and Slot.Compatibility == "RequiresMigration" then
        print("[WorldSave:UpdateAcceptance] Downgrade rejected")
        assert(App:Quit().Ok)
        return
    end
    if MODE == "Reject" then
        assert(Slot.Compatibility == "RequiresMigration")
        assert(Sessions:StartLocal({SaveId = Slot.SaveId}):Await().Code == "Incompatible")
        print("[WorldSave:UpdateAcceptance] Incompatible update safely rejected")
    else
        if MODE == "Adopt" then
            local Adopted = Saves:AdoptCompatibility({SaveId = Slot.SaveId, ExpectedBaseline = Slot.CompatibilityFingerprint}):Await()
            assert(Adopted.Ok, Adopted.Code)
            assert(Adopted.Value.PreviousCompatibilityFingerprint == Slot.CompatibilityFingerprint)
        end
        print("[WorldSave:UpdateAcceptance] Starting world")
        local Started = Sessions:StartLocal({SaveId = Slot.SaveId}):Await()
        assert(Started.Ok, Started.Code)
        task.wait(0.5)
        print("[WorldSave:UpdateAcceptance] Leaving world")
        assert(Sessions:Leave():Await().Ok)
        print("[WorldSave:UpdateAcceptance] World reopened")
    end
    assert(App:Quit().Ok)
end)
'''

Gameplay = '''
-- Representative harmless update: shared-bootstrap camera/arrival defaults.
local InitialCameraPitch = CAMERA_PITCH
local ArrivalStatus = "ARRIVAL_STATUS"
local Store = game:GetService("DataStoreService"):GetKeyValueStore("UpdateAcceptance")
local function Wait(Operation)
    for _ = 1, 240 do
        local Result = Operation:Poll()
        if Result.Status ~= "Pending" then return Result end
        task.wait(0.01)
    end
    Operation:Cancel()
    error("[WorldSave:UpdateAcceptance] World operation did not settle")
end
task.defer(function()
    local Read = Wait(Store:GetAsync("World"))
    if Read.Status == "Missing" then
        assert(Wait(Store:PutAsync("World", buffer.fromstring("Persistent world marker"), "0")).Status == "Ok")
        print("[WorldSave:UpdateAcceptance] Record written")
    else
        assert(Read.Status == "Ok", Read.Status)
        assert(buffer.tostring(Read.Record.Value) == "Persistent world marker")
        print("[WorldSave:UpdateAcceptance] Record retained")
    end
end)
'''


def Main():
    Parser = argparse.ArgumentParser(description=__doc__)
    for Name in ("project", "packager", "runtime"):
        Parser.add_argument("--" + Name, type=lambda Value: Path(Value).resolve(strict=True), required=True)
    Parser.add_argument("--previous-packager", type=lambda Value: Path(Value).resolve(strict=True))
    Parser.add_argument("--previous-runtime", type=lambda Value: Path(Value).resolve(strict=True))
    Options = Parser.parse_args()
    if bool(Options.previous_packager) != bool(Options.previous_runtime):
        Parser.error("previous packager and runtime must be supplied together")
    Options.cycles = 1
    with Workspace("CompatibleUpdate-") as Scratch:
        Root = Path(Scratch)
        Project = PrepareProject(Options, Root, "Menu")
        File = Project / ".gargantuan/project.instance.json"
        Scene = json.loads(File.read_bytes())
        Application = next(Item for Item in Scene["Children"] if Item["Name"] == "Application")["Children"][0]
        Observer = next(Item for Item in Scene["Children"] if Item["Name"] == "GameScripts")["Children"][0]
        Observer["Properties"]["RunContext"] = {"EnumItem": ["RunContext", "Server"]}

        def Build(Name, Mode, Pitch, Arrival, Packager=None, Runtime=None, *, Source=False):
            Application["Properties"]["Source"]["String"] = "local MODE = " + json.dumps(Mode) + "\n" + Menu
            Observer["Properties"]["Source"]["String"] = Gameplay.replace("CAMERA_PITCH", str(Pitch)).replace("ARRIVAL_STATUS", Arrival)
            WriteJson(File, Scene)
            Stage = Root / (Name + "-Staging")
            Run([Packager or Options.packager, "build", "--project", Project, "--runtime", Runtime or Options.runtime,
                "--output", Stage, "--configuration", "Release", *(["--release-mode", "Source"] if Source else [])], Root)
            Installed = Root / Name
            Stage.rename(Installed)
            return Installed

        def Play(Package):
            Player = Package / ("GargantuanPlayer.exe" if os.name == "nt" else "GargantuanPlayer")
            Output = Run([Player, "--headless", "--profile-root", Root, "--max-frames", "600"], Root, ManagedEnvironment())
            if "Reached requested frame limit" in Output:
                raise RuntimeError(Output[-4000:])
            return Output

        Legacy = Build("Legacy", "Create", 0.15, "Original arrival", Options.previous_packager, Options.previous_runtime,
                       Source=Options.previous_packager is None)
        First = Play(Legacy)
        assert "Record written" in First and "World reopened" in First, First[-3000:]
        Identity = re.search(r"Identity ([0-9a-f]{32}) ([0-9a-f]{32})", First).group(0)
        Manifest = json.loads((Legacy / "game.package.json").read_bytes())
        Startup = Manifest["Startup"]
        def Digest(Name):
            return hashlib.sha256((Legacy / Startup[Name]).read_bytes() if Startup.get(Name) else b"").hexdigest()
        Previous = "/".join(Digest(Name) for Name in ("Project", "AssetCatalog", "ContentManifest", "PreRun"))
        if not Options.previous_packager:
            # Independent control. The raw gameplay digest came from a legacy snapshot.
            # Switching delivery modes and editing only the application must preserve it.
            SameWorld = Build("MenuOnly", "Accept", 0.15, "Original arrival")
            Standard = json.loads((SameWorld / "game.package.json").read_bytes())
            assert Standard["RuntimeDistribution"]["LegacyWorldProjectSha256"] == Digest("Project")
            Output = Play(SameWorld)
            assert Identity in Output and "Record retained" in Output and "World reopened" in Output, Output[-3000:]
        HarmlessLegacy = Build("StrictLegacyUpdate", "Reject", 0.25, "Ready to arrive")
        assert "Incompatible update safely rejected" in Play(HarmlessLegacy)
        Scene["Properties"].update(WorldDataVersion={"String": "world-1"}, WorldGeneratorVersion={"String": "generator-1"},
            WorldCompatibleBaselines={"String": json.dumps([Previous])})
        Adopted = Build("DeclaredCompatible", "Adopt", 0.25, "Ready to arrive")
        assert "LegacyWorldProjectSha256" not in json.loads((Adopted / "game.package.json").read_bytes())["RuntimeDistribution"]
        Output = Play(Adopted)
        assert Identity in Output and "Record retained" in Output and "World reopened" in Output, Output[-3000:]
        Scene["Properties"]["WorldCompatibleBaselines"] = {"String": ""}
        Updated = Build("OrdinaryUpdate", "Accept", 0.35, "Updated menu presentation")
        Output = Play(Updated)
        assert Identity in Output and "Record retained" in Output and "World reopened" in Output, Output[-3000:]
        Scene["Properties"]["WorldGeneratorVersion"] = {"String": "generator-2"}
        Rejected = Build("IncompatibleGenerator", "Reject", 0.35, "Updated menu presentation")
        assert "Incompatible update safely rejected" in Play(Rejected)
        assert "Record retained" in Play(Updated), "failed incompatible update damaged the previous valid world"
        Downgrade = Play(Legacy)
        if Options.previous_packager:
            assert "CatalogDenied Incompatible" in Downgrade, Downgrade[-3000:]
        else:
            assert "World reopened" not in Downgrade, Downgrade[-3000:]
        print("[WorldSave:UpdateAcceptance] Installed compatible updates retain identity/data; incompatibility and downgrade fail safely")


if __name__ == "__main__":
    Main()
