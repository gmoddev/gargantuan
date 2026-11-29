"""Qualify world management and preferences across actual installed Player restarts."""
import argparse
import json
import os
import shutil
from pathlib import Path
import tempfile

from SpatialConstructionPackageSession import ManagedEnvironment, Run, WriteJson
from StandaloneLifecyclePlayer import PrepareProject


Entry = '''
local Menu = Instance.new("ScreenGui")
Menu.Parent = script.Parent
assert(game:SetMainMenu(Menu).Ok)
local App = game:GetService("ApplicationService")
local Saves = game:GetService("WorldSaveService")
local Sessions = game:GetService("SessionService")
task.defer(function()
    local Read = App:GetPreferences():Await()
    assert(Read.Ok and table.isfrozen(Read.Value) and table.isfrozen(Read.Value.Values))
    local Preferences = Read.Value
    if Preferences.SchemaVersion == 0 then
        assert(Preferences.Revision == "0" and next(Preferences.Values) == nil)
        local Created = Saves:Create({Name = "Original", Seed = "123"}):Await()
        assert(Created.Ok, Created.Code)
        local Id = Created.Value.SaveId
        assert(Saves:Rename({SaveId = Id, Name = "Renamed"}):Await().Ok)
        local Metadata = Saves:UpdateMetadata({SaveId = Id, Metadata = {Difficulty = "Hard", Favorite = true, Hours = 1.5}, Preview = "asset:preview"}):Await()
        assert(Metadata.Ok and Metadata.Value.Metadata.Favorite)
        local Saved = App:SetPreferences({SchemaVersion = 1, ExpectedRevision = Preferences.Revision,
            Values = {Volume = 0.75, Captions = true, SaveId = Id, WorldId = Created.Value.WorldId}}):Await()
        assert(Saved.Ok and Saved.Value.Revision ~= "0", Saved.Code)
        assert(App:SetPreferences({SchemaVersion = 1, ExpectedRevision = "0", Values = {}}):Await().Code == "Conflict")
        assert(App:SetPreferences({SchemaVersion = 1, ExpectedRevision = Saved.Value.Revision, Values = {Invalid = function() end}}):Await().Code == "InvalidOptions")
        assert(App:GetPreferences():Await().Value.Values.Volume == 0.75)
        print("[Application:ProfileAcceptance] Created persistent profile")
    else
        assert(Preferences.SchemaVersion == 1 and Preferences.Values.Volume == 0.75 and Preferences.Values.Captions)
        local Id = Preferences.Values.SaveId
        local Listed = Saves:List():Await()
        assert(Listed.Ok and #Listed.Value.Items == 1)
        local Slot = Listed.Value.Items[1]
        assert(Slot.SaveId == Id and Slot.WorldId == Preferences.Values.WorldId and Slot.Name == "Renamed")
        assert(Slot.Metadata.Difficulty == "Hard" and Slot.Metadata.Hours == 1.5 and Slot.Preview == "asset:preview")
        assert(table.isfrozen(Slot.Metadata) and Slot.RecoveryState == "Ready" and Slot.CompatibilityFingerprint ~= "")
        assert(Sessions:StartLocal({SaveId = Id}):Await().Ok)
        local ActiveDelete
        for Attempt = 1, 120 do
            ActiveDelete = Saves:Delete({SaveId = Id}):Await()
            if ActiveDelete.Code ~= "Busy" then break end
            task.wait(0.01)
        end
        assert(not ActiveDelete.Ok and ActiveDelete.Code == "SaveInUse", ActiveDelete.Code)
        assert(Sessions:Leave():Await().Ok)
        assert(Saves:List():Await().Value.Items[1].LastPlayed > 0)
        assert(Saves:Delete({SaveId = Id}):Await().Value.RecoveryState == "Deleted")
        assert(#Saves:List():Await().Value.Items == 0)
        assert(Sessions:StartLocal({SaveId = Id}):Await().Code == "Deleted")
        assert(Saves:ResolveCreate(Id):Await().Value.RecoveryState == "Deleted")
        local Restored = Saves:Restore({SaveId = Id}):Await()
        assert(Restored.Ok and Restored.Value.WorldId == Preferences.Values.WorldId and Restored.Value.Metadata.Favorite)
        assert(#Saves:List():Await().Value.Items == 1)
        assert(App:GetPreferences():Await().Value.Values.Volume == 0.75)
        print("[Application:ProfileAcceptance] Restart, active deletion rejection and recovery passed")
    end
    assert(App:Quit().Ok)
end)
'''


def Main():
    Parser = argparse.ArgumentParser(description=__doc__)
    for Name in ("project", "packager", "runtime"):
        Parser.add_argument("--" + Name, type=lambda Value: Path(Value).resolve(strict=True), required=True)
    Options = Parser.parse_args()
    Options.cycles = 1
    with tempfile.TemporaryDirectory(prefix="ApplicationProfile-") as Scratch:
        Root = Path(Scratch)
        Project = PrepareProject(Options, Root, "Menu")
        File = Project / ".gargantuan/project.instance.json"
        Scene = json.loads(File.read_bytes())
        Folder = next(Item for Item in Scene["Children"] if Item["Name"] == "Application")
        Folder["Children"][0]["Properties"]["Source"]["String"] = Entry
        WriteJson(File, Scene)
        Stage = Root / "Stage"
        Run([Options.packager, "build", "--project", Project, "--runtime", Options.runtime,
             "--output", Stage, "--configuration", "Release"], Root)
        Installed = Root / "Installed"
        Stage.rename(Installed)
        Player = Installed / ("GargantuanPlayer.exe" if os.name == "nt" else "GargantuanPlayer")
        Args = [Player, "--headless", "--max-frames", "1200", "--profile-root", Root]
        for Marker in ("Created persistent profile", "Restart, active deletion rejection and recovery passed"):
            Output = Run(Args, Root, ManagedEnvironment())
            if "[Application:ProfileAcceptance] " + Marker not in Output or "Reached requested frame limit" in Output:
                raise RuntimeError(Output[-4000:])
        if os.name == "nt":
            ProfileRoot = Root / "LongProfile"
            while len(str(ProfileRoot)) < 300:
                ProfileRoot /= "bounded-profile-segment"
            NativeProfileRoot = Path("\\\\?\\" + str(ProfileRoot))
            NativeProfileRoot.mkdir(parents=True)
            LongArgs = [Player, "--headless", "--max-frames", "1200", "--profile-root", ProfileRoot]
            try:
                for Marker in ("Created persistent profile", "Restart, active deletion rejection and recovery passed"):
                    Output = Run(LongArgs, Root, ManagedEnvironment())
                    if "[Application:ProfileAcceptance] " + Marker not in Output:
                        raise RuntimeError(Output[-4000:])
            finally:
                shutil.rmtree(Path("\\\\?\\" + str(Root / "LongProfile")))
        print("[Application:ProfileAcceptance] Installed process-restart qualification passed")


if __name__ == "__main__":
    Main()
