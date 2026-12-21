# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Run only the no-network controller suites with synthetic machine identities."""
import hashlib
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock


def Endpoint(Name, Index):
    return dict(Address=f"198.51.100.{Index}", Hostname=Name,
                InteractiveAccount=f"EXAMPLE\\{Name}",
                RestrictedSid=f"S-1-5-21-1-2-3-{Index}01",
                InteractiveSid=f"S-1-5-21-1-2-3-{Index}02")


def Main(Suite):
    Tests = Path(__file__).resolve().parent
    Directory, Pattern = {
        "spatial": (Tests, "test_installed_spatial_physical.py"),
        "farm": (Tests.parent / "tools/physical-qualifier/tests", "test_farm_*.py"),
    }[Suite]
    # The adapters validate bindings at import. Use TEST-NET addresses, distinct
    # fictional SIDs and nonexistent tools. No operator file or endpoint is used.
    with tempfile.TemporaryDirectory(prefix="Controller-") as Scratch:
        File = Path(Scratch).resolve() / "Binding.json"
        Binding = dict(
            Schema="PhysicalQualifierMachineBinding1", RootApproved=True,
            ReviewReason="Isolated controller unit test only", OriginalSourceCommit="0" * 40,
            SshAlias="worker.invalid",
            Endpoints=dict(Client=Endpoint("CLIENTEXAMPLE", 1), Worker=Endpoint("WORKEREXAMPLE", 2)),
            Paths=dict(ClientWorkspace="C:/Mock/Client", WorkerWorkspace="C:/Mock/Worker",
                       ClientPrivateRoot="C:/Mock/Private", ClientBindingFile=str(File),
                       WorkerBindingFile="C:/Mock/Worker/Binding.json"),
            Tools={Role: dict(Path=f"C:/Mock/{Role}.exe", Sha256="0" * 64)
                   for Role in ("ClientCodex", "WorkerCodex", "ClientPython", "WorkerInteractivePython", "WorkerPython")})
        Raw = json.dumps(Binding).encode()
        File.write_bytes(Raw)
        with mock.patch.dict(os.environ, GARGANTUAN_PHYSICAL_BINDING_FILE=str(File),
                             GARGANTUAN_PHYSICAL_BINDING_SHA256=hashlib.sha256(Raw).hexdigest()):
            Cases = unittest.defaultTestLoader.discover(str(Directory), pattern=Pattern)
            if not Cases.countTestCases():
                raise RuntimeError("No controller tests discovered")
            return 0 if unittest.TextTestRunner(verbosity=2).run(Cases).wasSuccessful() else 1


if __name__ == "__main__":
    sys.exit(Main(sys.argv[1]))
