# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Socket/process-free checks for installed two-PC control boundaries."""
import io
import socket
import threading
import time
import unittest
from unittest import mock

import StandaloneAuthenticatedSpatial as Spatial
import StandaloneAuthenticatedSpatialPhysical as Physical


class PhysicalControlTests(unittest.TestCase):
    def test_failed_worker_preserves_cleanup_ack_before_expected_refresh(self):
        Role = mock.Mock()
        Role.Receive.return_value = dict(Type="RemoteComplete", Succeeded=False, CleanupEmpty=True,
                                         Host=None, FailurePhase="NativeRefresh")
        Evidence = {"RemoteCleanupConfirmed": False, "Succeeded": False}
        with self.assertRaisesRegex(RuntimeError, "before physical acceptance"):
            Physical.ReceiveRemote(Role, 1, Evidence)
        self.assertTrue(Evidence["RemoteCleanupConfirmed"])
        self.assertFalse(Evidence["Succeeded"])
        Role.Receive.return_value["CleanupEmpty"] = "true"
        with self.assertRaisesRegex(RuntimeError, "cleanup schema"):
            Physical.ReceiveRemote(Role, 1, Evidence)

    def test_shell_paths_are_fixed_root_and_non_executable(self):
        Good = "C:/Sandbox/Codex/Artifacts/Physical-1128/Packages"
        self.assertEqual(Physical.RemotePath(Good), Good)
        for Bad in ("C:/Sandbox/Codex/../Other", "C:/Sandbox/Codex/A & calc", "C:/Other/A",
                    "C:/Sandbox/Codex/A;B", "C:/Sandbox/Codex/A\nB", "C:/Sandbox/Codex/A$(x)"):
            with self.assertRaises(ValueError):
                Physical.RemotePath(Bad)

    def test_physical_public_receipt_requires_explicit_scope_and_denies_secrets(self):
        Receipt = dict(SessionID="1" * 32, Guest="CLIENTEXAMPLE", GuestManifestSha256="a" * 64,
                       Spatial=True, TransportScope=Physical.Scope, GuestComplete=True, Reconnected=True,
                       AuthorityAdvanced=True, TerrainCollision=True, GridQueryAndEdit=True, PrivateDisclosureDenied=True)
        with self.assertRaises(RuntimeError):
            Spatial.PublicReceipt("Guest", Receipt)
        self.assertEqual(Spatial.PublicReceipt("Guest", Receipt, Physical.Scope), Receipt)
        with self.assertRaises(RuntimeError) as Failure:
            Spatial.PublicReceipt("Guest", Receipt | {"GuestProof": "private-secret"}, Physical.Scope)
        self.assertNotIn("private-secret", str(Failure.exception))

    def test_native_publish_rejects_fiber_loopback_and_wrong_host(self):
        Fixture = {"ServerManifestSha256": "a" * 64}
        Publish = dict(Action="Publish", Source="LAN", HostName="WORKEREXAMPLE", PackageSHA256="a" * 64,
                       SessionID="1" * 32, Endpoint="198.51.100.2:39450")
        Physical.CheckPublish(Publish, Fixture, "WORKEREXAMPLE")
        Physical.CheckPublish(Publish, Fixture, "WORKEREXAMPLE", 39450)
        with self.assertRaisesRegex(RuntimeError, "selected port"):
            Physical.CheckPublish(Publish, Fixture, "WORKEREXAMPLE", 39451)
        for Patch in ({"Endpoint": "10.253.3.2:39450"}, {"Endpoint": "127.0.0.1:39450"},
                      {"Endpoint": "198.51.100.2:0"}, {"HostName": "CLIENTEXAMPLE"}, {"PackageSHA256": "b" * 64}):
            with self.assertRaises((RuntimeError, ValueError)):
                Physical.CheckPublish(Publish | Patch, Fixture, "WORKEREXAMPLE")

    def test_ready_pins_independent_hostname_source_and_manifests(self):
        Fixture = dict(ServerManifestSha256="a" * 64, GuestManifestSha256="b" * 64)
        Value = dict(Type="RemoteReady", Host="WORKEREXAMPLE", Address=Physical.HostAddress,
                     FixtureSha256="c" * 64, SourceHashes={"known": "hash"},
                     **Fixture, Evidence="C:\\Sandbox\\Codex\\Artifacts\\Run1")
        with mock.patch.object(socket, "gethostname", return_value="CLIENTEXAMPLE"), \
                mock.patch.object(Physical, "SourceHashes", return_value={"known": "hash"}), \
                mock.patch.object(Physical, "Digest", return_value="c" * 64):
            Physical.CheckReady(Value, Fixture, "fixture.json", "WORKEREXAMPLE", "C:/Sandbox/Codex/Artifacts/Run1")
            for Patch in ({"Host": "CLIENTEXAMPLE"}, {"SourceHashes": {}}, {"GuestManifestSha256": "d" * 64},
                          {"Evidence": "C:/Sandbox/Codex/Artifacts/Other"}, {"Unexpected": True}):
                with self.assertRaises(RuntimeError):
                    Physical.CheckReady(Value | Patch, Fixture, "fixture.json", "WORKEREXAMPLE", "C:/Sandbox/Codex/Artifacts/Run1")

    def test_eof_and_malformed_frames_abort_without_secret_echo(self):
        for Stream in (b"", b'{"GuestProof":"private-secret",broken}\n'):
            Input = Physical.ControllerInput(io.BytesIO(Stream))
            self.assertTrue(Input.Closed.wait(1))
            with self.assertRaises((EOFError, RuntimeError)) as Failure:
                Input.Check(time.monotonic() + 1)
            self.assertNotIn("private-secret", str(Failure.exception))

    def test_watchdog_retires_owned_job_on_eof_or_deadline(self):
        class Job:
            Handle = object()
            Called = threading.Event()
            def Terminate(self, Handle, Code):
                self.Called.set()
        for Cause in ("EOF", "Deadline"):
            Job.Called.clear()
            Input = type("Input", (), {"Closed": threading.Event(), "Invalid": threading.Event()})()
            if Cause == "EOF":
                Input.Closed.set()
            Watch = Physical.JobWatch(Job(), time.monotonic() + (0 if Cause == "Deadline" else 5), Input)
            try:
                self.assertTrue(Job.Called.wait(1))
            finally:
                Watch.Stop()


if __name__ == "__main__":
    unittest.main()
