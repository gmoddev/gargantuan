# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
import json
import os
import sys
from pathlib import Path
import tempfile
import time
import unittest
from unittest import mock

import StandaloneAuthenticatedSpatial as Spatial


class ControllerTests(unittest.TestCase):
    def test_natural_drain_never_turns_forced_cleanup_into_acceptance(self):
        Job = mock.Mock()
        Job.Active.side_effect = [1, 1, 0]
        Job.Members.return_value = [{"Pid": 123, "Image": "owned-child.exe", "Exited": False}]
        Clock = iter((0, 0, 0, 0.02, 0.02, 0.04))
        with mock.patch.object(Spatial.time, "monotonic", side_effect=lambda: next(Clock)), \
                mock.patch.object(Spatial.time, "sleep"):
            Result = Spatial.NaturalDrain(Job, 10)
        self.assertTrue(Result["NaturalEmpty"])
        self.assertEqual(Result["InitialActive"], 1)
        self.assertEqual(Result["FinalActive"], 0)
        Job.Terminate.assert_not_called()
        Job.Shutdown.assert_not_called()
        Job.reset_mock()
        Job.Active.side_effect = None
        Job.Active.return_value = 1
        with mock.patch.object(Spatial.time, "monotonic", side_effect=(0, 0.1, 0.1)):
            Result = Spatial.NaturalDrain(Job, 0.05)
        self.assertFalse(Result["NaturalEmpty"])
        self.assertEqual(Result["FinalMembers"][0]["Pid"], 123)
        Job.Terminate.assert_not_called()
        Job.Shutdown.assert_not_called()

    @unittest.skipUnless(os.name == "nt", "native role jobs are Windows-only")
    def test_natural_drain_waits_for_child_after_role_exit(self):
        Code = '''import json, subprocess, sys
assert json.loads(sys.stdin.buffer.readline()) == {"ControllerReady": True}
ChildCode = "import pathlib,sys,time; Gate=pathlib.Path(sys.argv[1]); End=time.monotonic()+20\\nwhile not Gate.exists() and time.monotonic()<End: time.sleep(0.01)"
Child = subprocess.Popen([sys.executable, "-c", ChildCode, sys.argv[1]], creationflags=subprocess.CREATE_NO_WINDOW)
print(json.dumps({"ChildPid": Child.pid}), flush=True)
'''
        with tempfile.TemporaryDirectory(prefix="SpatialNaturalDrain-") as Directory:
            Gate = Path(Directory) / "Release"
            Job, Role = Spatial.RoleJob(), None
            try:
                Role = Spatial.PrivateRole([sys.executable, "-u", "-c", Code, str(Gate)], Job)
                Frame = Role.Receive(time.monotonic() + 5)
                self.assertEqual(Role.Process.wait(timeout=5), 0)
                self.assertIn(Frame["ChildPid"], [Row["Pid"] for Row in Job.Members()])
                with mock.patch.object(Job, "Terminate", wraps=Job.Terminate) as Kill:
                    Pending = Spatial.NaturalDrain(Job, time.monotonic() + 0.03)
                    self.assertFalse(Pending["NaturalEmpty"])
                    self.assertGreater(Job.Active(), 0)
                    Kill.assert_not_called()
                    # Release only the test-owned child; it must exit itself.
                    Gate.touch()
                    Finished = Spatial.NaturalDrain(Job, time.monotonic() + 3)
                    self.assertTrue(Finished["NaturalEmpty"], Finished)
                    self.assertEqual(Job.Active(), 0)
                    Kill.assert_not_called()
                Role.Finish()
            finally:
                Job.Shutdown()
                if Role and Role.Process.poll() is None:
                    Role.Finish()

    def test_package_metadata_requires_declared_shared_grid_pins(self):
        Id, Digest = "1" * 32, "a" * 64
        Pins = {Id: Digest}
        self.assertEqual(Spatial.CheckSharedGridPins({"SharedGridAssets": Pins}, [Id]), Pins)
        for Metadata in ({}, {"SharedGridAssets": {}}, {"SharedGridAssets": []},
                         {"SharedGridAssets": {Id: "invalid"}}):
            with self.subTest(Metadata=Metadata), self.assertRaises(RuntimeError):
                Spatial.CheckSharedGridPins(Metadata, [Id])

    def test_owner_gui_uses_existing_unique_service(self):
        Starter = Spatial.Node("StarterGui", "StarterGui")
        Scene = {"Children": [Starter]}
        Spatial.AddOwnerGui(Scene)
        self.assertEqual(len(Scene["Children"]), 1)
        self.assertEqual(Starter["Children"][0]["Name"], "GameScreen")
        self.assertEqual([Item["Name"] for Item in Starter["Children"][0]["Children"]], ["RawGuiScript", "RawGuiModule"])
        with self.assertRaises(RuntimeError):
            Spatial.AddOwnerGui({"Children": [Starter, Spatial.Node("Other", "StarterGui")]})

    def test_generation_proofs_cannot_be_satisfied_by_duplicate_diagnostics(self):
        def Generation(Number, Markers):
            return "\n".join("[Runtime:Luau] " + Text for Text in (
                "[Spatial:GuestLifecycle] Begin generation " + str(Number), *Markers,
                "[Spatial:GuestLifecycle] End generation " + str(Number)))
        Complete = Spatial.GuestProofMarkers
        Spatial.CheckGuestGenerations(Generation(1, Complete) + "\n" + Generation(2, Complete))
        Missing = Generation(1, Complete) + "\n" + Generation(2, Complete[:-1])
        # Both a repeated native warning and its forwarded diagnostic belong to
        # generation one; neither establishes the missing generation-two proof.
        Missing = Missing.replace(Complete[-1], Complete[-1] + "\nWARNING: [Runtime:Luau] " + Complete[-1]
                                  + "\n[Runtime:Diagnostic] [Warning] " + Complete[-1], 1)
        with self.assertRaisesRegex(RuntimeError, "generation 2 missing Remote beat advanced"):
            Spatial.CheckGuestGenerations(Missing)
        with self.assertRaisesRegex(RuntimeError, "boundary order"):
            Spatial.CheckGuestGenerations(Generation(2, Complete) + "\n" + Generation(1, Complete))

    @unittest.skipUnless(os.name == "nt", "native role jobs are Windows-only")
    def test_public_stage_failure_retains_bounded_output(self):
        Code = '''import json, sys
assert json.loads(sys.stdin.buffer.readline()) == {"ControllerReady": True}
sys.stdout.write("x" * 100000)
sys.stdout.flush()
sys.stderr.write("[Package:Progress] Snapshot\\nUnsupportedTerrainTarget\\n")
raise RuntimeError("staging failed")
'''
        with tempfile.TemporaryDirectory() as Directory:
            Log = Path(Directory) / "Stage.log"
            Job, Role = Spatial.RoleJob(), None
            try:
                Role = Spatial.PrivateRole([sys.executable, "-u", "-c", Code], Job, PublicDiagnostics=Log)
                self.assertEqual(Role.Process.wait(timeout=5), 1)
                self.assertTrue(Job.Shutdown())
                Role.Finish()
                Output = Log.read_bytes()
                self.assertLessEqual(len(Output), 65_536)
                self.assertIn(b"UnsupportedTerrainTarget", Output)
                self.assertIn(b"RuntimeError: staging failed", Output)
                self.assertTrue(Role.Frames.empty())
            finally:
                Job.Shutdown()
                if Role and Role.Process.poll() is None:
                    Role.Finish()

    def test_private_frames_reject_invalid_data_without_echo(self):
        Secret = "private-admission-proof-must-not-appear"
        for Frame in (b"{}", b"[]\n", b"{\"Action\":1,\"Action\":2}\n", b"{\"Field\":NaN}\n",
                      ("{\"GuestProof\":\"" + Secret + "\",broken}\n").encode(), b" " * 4096 + b"\n"):
            with self.subTest(Size=len(Frame)):
                with self.assertRaises(RuntimeError) as Failure:
                    Spatial.DecodePrivateFrame(Frame)
                self.assertNotIn(Secret, str(Failure.exception))
        self.assertEqual(Spatial.DecodePrivateFrame(b'{"Action":"Refresh"}\n'), {"Action": "Refresh"})

    def test_public_receipts_reject_secret_and_nested_fields(self):
        Receipt = dict(SessionID="1" * 32, Guest="host", GuestManifestSha256="a" * 64,
                       Spatial=True, TransportScope="LoopbackProcesses", GuestComplete=True, Reconnected=True,
                       AuthorityAdvanced=True, TerrainCollision=True, GridQueryAndEdit=True, PrivateDisclosureDenied=True)
        self.assertEqual(Spatial.PublicReceipt("Guest", Receipt), Receipt)
        for Addition in ({"GuestProof": "secret"}, {"Guest": {"GuestProof": "secret"}}, {"TransportScope": "PhysicalNonLoopback"}, {"Seconds": float("nan")}):
            with self.assertRaises(RuntimeError):
                Spatial.PublicReceipt("Guest", Receipt | Addition)

    @unittest.skipUnless(os.name == "nt", "native role jobs are Windows-only")
    def test_job_cleanup_owns_role_and_descendant(self):
        Code = '''import json, subprocess, sys, time
assert json.loads(sys.stdin.buffer.readline()) == {"ControllerReady": True}
Child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"], creationflags=subprocess.CREATE_NO_WINDOW)
sys.stdout.write(json.dumps({"ChildPid": Child.pid}) + "\\n")
sys.stdout.flush()
time.sleep(60)
'''
        Job, Role = Spatial.RoleJob(), None
        try:
            Role = Spatial.PrivateRole([sys.executable, "-u", "-c", Code], Job)
            Frame = Role.Receive(time.monotonic() + 5)
            self.assertGreater(Frame["ChildPid"], 0)
            # A managed Python command can have a launcher shim as well as
            # the interpreter; all descendants belong to the same owned job.
            self.assertGreaterEqual(Job.Active(), 2)
            self.assertTrue(Job.Shutdown())
            Role.Finish()
            self.assertIsNotNone(Role.Process.returncode)
        finally:
            Job.Shutdown()
            if Role and Role.Process.poll() is None:
                Role.Finish()


if __name__ == "__main__":
    unittest.main()
