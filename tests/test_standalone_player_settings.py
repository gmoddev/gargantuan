# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
import unittest
from pathlib import Path
from unittest.mock import patch

import StandalonePlayerSettings as Settings


class ExclusiveQualificationTests(unittest.TestCase):
    def test_default_requires_advertised_exclusive_and_return(self):
        Rows = [{"Event": "Capabilities", "Exclusive": "true"}]
        for Cases in ((), ("Exclusive",), ("ExclusiveReturn",)):
            with self.subTest(Cases=Cases), self.assertRaises(RuntimeError):
                Settings.ExclusiveQualification(Rows + [{"Event": "Settled", "Case": Case} for Case in Cases], False, True)
        Passed = Rows + [{"Event": "Settled", "Case": Case} for Case in ("Exclusive", "ExclusiveReturn")]
        self.assertEqual(Settings.ExclusiveQualification(Passed, False, True)["Disposition"], "Passed")

    def test_private_desktop_requires_honest_not_measured_receipt(self):
        Rows = [{"Event": "Capabilities", "Exclusive": "true"},
                {"Event": "NotMeasured", "Case": "Exclusive", "Code": "PrivateNonInputDesktop", "Advertised": "true"}]
        self.assertEqual(Settings.ExclusiveQualification(Rows, True, True), {
            "Disposition": "NotMeasured", "Reason": "PrivateNonInputDesktop", "Advertised": True})
        for Value in (Rows[:1], Rows + [{"Event": "Settled", "Case": "Exclusive"}],
                      Rows[:1] + [Rows[1] | {"Advertised": "false"}]):
            with self.subTest(Rows=Value), self.assertRaises(RuntimeError):
                Settings.ExclusiveQualification(Value, True, True)
        with self.assertRaises(RuntimeError):
            Settings.ExclusiveQualification(Rows, False, True)

    def test_unavailable_and_headless_remain_separate(self):
        Rows = [{"Event": "Capabilities", "Exclusive": "false"},
                {"Event": "Unsupported", "Case": "Exclusive", "Code": "NotAdvertised"}]
        self.assertEqual(Settings.ExclusiveQualification(Rows, False, True)["Disposition"], "NotAdvertised")
        self.assertEqual(Settings.ExclusiveQualification([], False, False)["Reason"], "HeadlessProvider")

    def test_stage_embeds_explicit_policy_only(self):
        self.assertIn("local PrivateDesktop = false", Settings.ApplicationEntry(False))
        self.assertIn("local PrivateDesktop = true", Settings.ApplicationEntry(True))
        self.assertNotIn("local PrivateDesktop = false", Settings.ApplicationEntry(True))

    def test_cli_requires_explicit_private_desktop_option(self):
        File = str(Path(__file__).resolve())
        Arguments = ["StandalonePlayerSettings.py", "stage", "--project", File, "--packager", File,
                     "--runtime", File, "--output", "unused-owned-output"]
        for PrivateDesktop in (False, True):
            with self.subTest(PrivateDesktop=PrivateDesktop), patch("sys.argv", Arguments + (["--private-desktop"] if PrivateDesktop else [])), patch.object(Settings, "Stage") as Stage:
                Settings.Main()
                self.assertIs(Stage.call_args.args[0].private_desktop, PrivateDesktop)


if __name__ == "__main__":
    unittest.main()
