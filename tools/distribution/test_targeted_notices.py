"""Check complete targeted notice preservation through immutable source extraction."""
import hashlib
from pathlib import Path
import subprocess
import unittest

from build_runtime_source import SourceFiles

Root = Path(__file__).resolve().parents[2]
Pins = {
    "BoatTween": "102f5a69d7bbbb4a2e843f1a6c3a917f38e4dfb54bdaccd922990439b9a01259",
    "JQueryPenner": "e25cc274542ecfeb2d3a301d35873f9cfa8198311c9965aee57bff0d06a19243",
    "Lute": "6c1c70f3e28401cec34877847a119dbb3c1663d9971a759ed7267a3766a1434d",
    "Fusion": "3308e71d4639e47e8d129e2c9af3cd1f0ca3cb720ed27f886c1b577b3d5609ed",
}


class TargetedNotices(unittest.TestCase):
    def test_immutable_source_kit_preserves_complete_notices(self):
        Revision = subprocess.check_output(["git", "-C", str(Root), "rev-parse", "HEAD"], text=True).strip()
        Files = SourceFiles(Root, Revision)
        for Name in Pins:
            PathValue = "cmake/notices/" + Name + ".txt"
            self.assertEqual(Files[PathValue].replace(b"\r\n", b"\n"),
                             (Root / PathValue).read_bytes().replace(b"\r\n", b"\n"))
            self.assertEqual(hashlib.sha256(Files[PathValue].replace(b"\r\n", b"\n")).hexdigest(), Pins[Name])
            Text = Files[PathValue].decode()
            self.assertIn("Copyright", Text)
            self.assertIn("SOFTWARE", Text)
            self.assertIn("LIABILITY", Text)
        self.assertIn("Robert Penner", Files["cmake/notices/JQueryPenner.txt"].decode())
        self.assertIn("Roblox Corporation", Files["cmake/notices/Lute.txt"].decode())
        self.assertIn("cmake/notices/Provenance.md", Files)
        self.assertIn("tools/batteries/README.md", Files)


if __name__ == "__main__":
    unittest.main()
