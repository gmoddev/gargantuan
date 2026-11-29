# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
from pathlib import Path
import struct
import tempfile
import unittest

import StandalonePackageAudio as Audio


class PcmInputDenialTests(unittest.TestCase):
    def test_empty_and_truncated_output_cannot_qualify(self):
        with tempfile.TemporaryDirectory() as Directory:
            File = Path(Directory) / "invalid.pcm"
            for Data in (b"", b"\0" * 7):
                File.write_bytes(Data)
                with self.subTest(Size=len(Data)), self.assertRaisesRegex(RuntimeError, "missing, truncated"):
                    Audio.AnalyzePcm(File)

    def test_nonfinite_and_out_of_range_output_cannot_qualify(self):
        with tempfile.TemporaryDirectory() as Directory:
            File = Path(Directory) / "invalid.pcm"
            for Sample in (float("nan"), float("inf"), 1.5):
                File.write_bytes(struct.pack("<ff", Sample, 0))
                with self.subTest(Sample=Sample), self.assertRaisesRegex(RuntimeError, "nonfinite or out-of-range"):
                    Audio.AnalyzePcm(File)

    def test_no_source_output_cannot_qualify(self):
        with tempfile.TemporaryDirectory() as Directory:
            File = Path(Directory) / "invalid.pcm"
            File.write_bytes(b"\0" * (960 * 4 * 6))
            with self.assertRaisesRegex(RuntimeError, "did not complete stage MenuOnly"):
                Audio.AnalyzePcm(File)


if __name__ == "__main__":
    unittest.main()
