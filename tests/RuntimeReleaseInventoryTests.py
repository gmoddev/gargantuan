import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import unittest

Repository = Path(__file__).resolve().parents[1]
Script = Repository / "tools/distribution/release_inventory.py"
Spec = importlib.util.spec_from_file_location("ReleaseInventory", Script)
Release = importlib.util.module_from_spec(Spec)
sys.path.insert(0, str(Script.parent))
try:
    Spec.loader.exec_module(Release)
finally:
    sys.path.pop(0)


class InventoryChecks(unittest.TestCase):
    def test_reviewed_source_and_payload(self):
        for Role in ("Player", "Server"):
            with self.subTest(Role=Role):
                self.CheckRole(Role)

    def CheckRole(self, Role):
        with tempfile.TemporaryDirectory() as Folder:
            Root = Path(Folder) / "Game"
            (Root / "notices").mkdir(parents=True)
            Directions = "Read the accompanying fixture archive."
            Revision = "0" * 40
            Notices = {
                "Transvoxel": ("Gargantuan.txt", "src/terrain/transitions/LICENSE",
                               "Matching covered source\n" + Directions + "\n" + Revision +
                               "\nMozilla Public License Version 2.0\nExhibit B\n"),
                "yuv2rgb": ("SDL3.txt", "vendor/sdl/src/video/yuv2rgb/LICENSE", "SDL\n"),
            }
            for Name, (File, License, Prefix) in Notices.items():
                Terms = (Repository / License).read_text(encoding="utf-8")
                (Root / "notices" / File).write_text(Prefix + f"-----BEGIN {Name} LICENSE-----\n" + Terms +
                                                   f"\n-----END {Name} LICENSE-----\n", encoding="utf-8")
            (Root / "notices/MSVC-Runtime.txt").write_text(
                "requires version 14.1.2\nhttps://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist/")
            (Root / "notices/SDL3_ttf.txt").write_text(
                "FreeType Project LICENSE HarfBuzz Roboto Regular END OF TERMS AND CONDITIONS")
            (Root / "game.package.json").write_text(json.dumps({"Player": "Gargantuan" + Role + ".exe"}))
            Source = Path(Folder) / "fixture-source.zip"
            Source.write_bytes(b"fixture source")
            Files = Release.Inventory(Root)
            Review = {"Role": Role, "Files": Files,
                      "Components": [{"Name": "Fixture", "Version": "1", "Origin": "Local", "License": "Fixture",
                                      "DistributionBasis": "Fixture", "Files": list(Files), "Notices": []}],
                      "Source": {"Revision": Revision, "RetrievalEvidence": "Fixture", "RecipientDirections": Directions,
                                 "ArchiveSha256": Release.Digest(Source)}}
            Release.Verify(Root, Role, Review, Source)
            for Name, (File, License, Prefix) in Notices.items():
                PathName = Root / "notices" / File
                Correct = PathName.read_text(encoding="utf-8")
                for Invalid in (Prefix, Correct.replace("Copyright", "Changed", 1)):
                    PathName.write_text(Invalid, encoding="utf-8")
                    # Re-inventory the fixture so the content check itself must fail.
                    with self.assertRaisesRegex(ValueError, Name):
                        Release.Verify(Root, Role, {**Review, "Files": Release.Inventory(Root)}, Source)
                PathName.write_text(Correct, encoding="utf-8")
            Release.Verify(Root, Role, Review, Source)
            with self.assertRaises(ValueError):
                Release.Verify(Root, "Server" if Role == "Player" else "Player", Review, Source)
            Source.write_bytes(b"other source")
            with self.assertRaises(ValueError):
                Release.Verify(Root, Role, Review, Source)
            (Root / "undeclared").write_bytes(b"extra")
            with self.assertRaises(ValueError):
                Release.Verify(Root, Role, Review, Source)


if __name__ == "__main__":
    unittest.main()
