# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""No-network checks for installed two-PC control and root shutdown boundaries."""
import io
import os
import socket
import subprocess
import sys
import threading
import time
import unittest
from unittest import mock

import StandaloneAuthenticatedSpatial as Spatial
import StandaloneAuthenticatedSpatialPhysical as Physical


class PhysicalControlTests(unittest.TestCase):
    def test_final_acceptance_sends_terminal_before_close_or_either_wait(self):
        Events, Evidence = [], {}
        Remote, Guest = mock.Mock(), mock.Mock()
        Remote.Send.side_effect = lambda Frame: Events.append(("Terminal", Frame))
        Remote.Process.stdin.close.side_effect = lambda: Events.append("Eof")
        Guest.Process.wait.side_effect = lambda **_: Events.append("GuestWait") or 0
        Remote.Process.wait.side_effect = lambda **_: Events.append("RemoteWait") or 0
        Physical.FinishAcceptedRoles(Remote, Guest, time.monotonic() + 1, Evidence)
        self.assertEqual(Events, [("Terminal", {"ControllerTerminal": True}), "Eof", "GuestWait", "RemoteWait"])
        self.assertEqual(Evidence["RoleExitCodes"], {"Guest": 0, "RemoteSsh": 0})

    def test_final_acceptance_preserves_exact_nonzero_role_exit(self):
        for Failed in ("Guest", "RemoteSsh"):
            with self.subTest(Failed=Failed):
                Remote, Guest, Evidence = mock.Mock(), mock.Mock(), {}
                Guest.Process.wait.return_value = 23 if Failed == "Guest" else 0
                Remote.Process.wait.return_value = 29 if Failed == "RemoteSsh" else 0
                with self.assertRaisesRegex(RuntimeError, Failed):
                    Physical.FinishAcceptedRoles(Remote, Guest, time.monotonic() + 1, Evidence)
                Remote.Process.stdin.close.assert_called_once()
                Remote.Send.assert_called_once_with({"ControllerTerminal": True})
                self.assertEqual(Evidence["RoleExitCodes"][Failed], 23 if Failed == "Guest" else 29)

    @unittest.skipUnless(os.name == "nt", "bounded Windows CPython shutdown reproduction")
    def test_buffered_stdin_daemon_shutdown_old_and_eof_order(self):
        # Dummy process/frames only, no native roles, sockets or credentials.
        # Process-local error mode suppresses crash dialogs on the old path.
        Child = """
import ctypes,sys,threading,time
ctypes.WinDLL('kernel32',use_last_error=True).SetErrorMode(0x8003)
Done=threading.Event()
def Read():
    sys.stdin.buffer.readline()
    Done.set()
threading.Thread(target=Read,daemon=True).start()
time.sleep(0.05)
print('DummyReady',flush=True)
time.sleep(0.2)
"""
        for SendEof in (False, True):
            with self.subTest(SendEof=SendEof):
                Process = subprocess.Popen([sys.executable, "-B", "-c", Child], stdin=subprocess.PIPE,
                    stdout=subprocess.PIPE, stderr=subprocess.PIPE, creationflags=subprocess.CREATE_NO_WINDOW)
                try:
                    self.assertEqual(Process.stdout.readline().strip(), b"DummyReady")
                    if SendEof:
                        Process.stdin.close()
                    Code = Process.wait(timeout=8)
                    Error = Process.stderr.read(4096)
                    if SendEof:
                        self.assertEqual(Code, 0)
                    else:
                        self.assertNotEqual(Code, 0)
                        self.assertIn(b"_enter_buffered_busy", Error)
                    print("[Qualification:ControllerEof] Dummy SendEof=" + str(SendEof) + " Exit=" + str(Code))
                finally:
                    if Process.poll() is None:
                        Process.kill()
                        Process.wait(timeout=2)
                    if not Process.stdin.closed:
                        Process.stdin.close()
                    Process.stdout.close()
                    Process.stderr.close()

    def test_failed_worker_preserves_cleanup_ack_before_expected_refresh(self):
        Role = mock.Mock()
        Role.Receive.return_value = dict(Type="RemoteComplete", Succeeded=False, CleanupEmpty=True,
                                         Host=None, FailurePhase="NativeRefresh")
        Evidence = {"RemoteCleanupConfirmed": False, "Succeeded": False}
        with self.assertRaisesRegex(RuntimeError, "before physical acceptance"):
            Physical.ReceiveRemote(Role, 1, Evidence)
        self.assertTrue(Evidence["RemoteCleanupConfirmed"])
        self.assertFalse(Evidence["Succeeded"])
        Role.Send.assert_called_once_with({"ControllerTerminal": True})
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

    def test_terminal_is_denied_before_retirement_and_requires_exact_shape(self):
        for Frame in (b'{"ControllerTerminal":true}\n', b'{"ControllerTerminal":1}\n',
                      b'{"ControllerTerminal":true,"Start":true}\n'):
            Input = Physical.ControllerInput(io.BytesIO(Frame))
            self.assertTrue(Input.Closed.wait(1))
            self.assertTrue(Input.Invalid.is_set())
            with self.assertRaises(RuntimeError):
                Input.BeginRetirement()

    def test_terminal_joins_reader_without_eof_or_another_read(self):
        class Pipe:
            Ready, Release = threading.Event(), threading.Event()
            Reads = 0
            def readline(self, _):
                self.Reads += 1
                self.Ready.set()
                if not self.Release.wait(1):
                    raise RuntimeError("test pipe timeout")
                return b'{"ControllerTerminal":true}\n'
        Stream = Pipe()
        Input = Physical.ControllerInput(Stream)
        self.assertTrue(Stream.Ready.wait(1))
        Input.BeginRetirement()
        Stream.Release.set()
        Input.JoinTerminal(1)
        self.assertTrue(Input.Terminal.is_set())
        self.assertFalse(Input.Thread.is_alive())
        self.assertEqual(Stream.Reads, 1)

    def test_retirement_denies_ordinary_frames(self):
        for Frame in (b'{"Start":true}\n', b'{"ControllerTerminal":1}\n',
                      b'{"ControllerTerminal":false}\n', b'{"ControllerTerminal":true,"Start":true}\n'):
            with self.subTest(Frame=Frame):
                Ready, Release = threading.Event(), threading.Event()
                class Pipe:
                    def readline(self, _):
                        Ready.set()
                        Release.wait(1)
                        return Frame
                Input = Physical.ControllerInput(Pipe())
                self.assertTrue(Ready.wait(1))
                Input.BeginRetirement()
                Release.set()
                self.assertTrue(Input.Closed.wait(1))
                with self.assertRaises(RuntimeError):
                    Input.JoinTerminal(1)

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
