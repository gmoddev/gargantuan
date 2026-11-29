# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Retain installed-world failure evidence and bounded native child output."""
from contextlib import contextmanager
from pathlib import Path
import shutil
import subprocess
import tempfile

from SpatialConstructionPackageSession import ConsoleCapture


@contextmanager
def Workspace(Prefix):
    Root = Path(tempfile.mkdtemp(prefix=Prefix))
    try:
        yield str(Root)
        shutil.rmtree(Root)
    except BaseException:
        print("[WorldSave:Acceptance] Retained failed workspace " + str(Root), flush=True)
        raise


def Run(Arguments, Directory, Environment=None, Expected=0):
    Number = len(list(Path(Directory).glob("Acceptance-*.log"))) + 1
    Log = Path(Directory) / f"Acceptance-{Number:03d}-{Path(Arguments[0]).stem}.log"
    print("[WorldSave:Acceptance] Running " + str(Log), flush=True)
    try:
        with Log.open("wb") as Stream:
            Process = subprocess.run([str(Argument) for Argument in Arguments], cwd=Directory, env=Environment,
                stdout=Stream, stderr=subprocess.STDOUT, timeout=45, **ConsoleCapture())
    except subprocess.TimeoutExpired as Failure:
        Output = Log.read_text(errors="replace")
        raise RuntimeError(f"{Path(Arguments[0]).name} timed out; retained {Log}\n{Output[-8000:]}") from Failure
    Output = Log.read_text(errors="replace")
    if Process.returncode != Expected:
        raise RuntimeError(f"{Path(Arguments[0]).name} exited {Process.returncode}; retained {Log}\n{Output[-8000:]}")
    return Output
