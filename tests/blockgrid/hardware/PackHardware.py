# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Package the worker-built offscreen test and its prebuilt shaders. No builds or downloads."""
import argparse
import hashlib
import json
from pathlib import Path
import zipfile


def Package(Build, Output, CalibrationLibrary=None):
    Executable = "gargantuan_grid_hardware_tests.exe"
    Shaders = sorted((Build / "shaders").glob("*.spv"))
    if not Shaders:
        raise RuntimeError("missing precompiled shaders")
    Entries = [Build / Executable, Build / "SDL3.dll", *Shaders]
    if CalibrationLibrary is not None:
        if CalibrationLibrary.suffix.lower() != ".dll" or not CalibrationLibrary.is_file():
            raise RuntimeError("expected a worker-built calibration test library")
        Entries.append(CalibrationLibrary)
    Manifest = {}
    with zipfile.ZipFile(Output, "x", compression=zipfile.ZIP_DEFLATED, compresslevel=4) as Bundle:
        for Source in Entries:
            Name = ("gargantuan_telemetry.dll" if Source == CalibrationLibrary else Source.relative_to(Build).as_posix())
            Data = Source.read_bytes()
            if Source.suffix == ".spv" and Data[:4] != bytes.fromhex("03022307"):
                raise RuntimeError(f"bad SPIR-V header in {Name}")
            Manifest[Name] = hashlib.sha256(Data).hexdigest()
            Bundle.writestr(Name, Data)
        Bundle.writestr("Files.json", json.dumps(Manifest, sort_keys=True, indent=2))
    print(f"[Grid:Package] {len(Manifest)} files sha256={hashlib.sha256(Output.read_bytes()).hexdigest()}")
    print(f"[Grid:Package] executable={Manifest[Executable]} sdl={Manifest['SDL3.dll']}")


if __name__ == "__main__":
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument("Build", type=Path)
    Parser.add_argument("Output", type=Path)
    Parser.add_argument("--calibration-library", type=Path, help="optional test DLL for offscreen qualification only")
    Args = Parser.parse_args()
    Package(Args.Build, Args.Output, Args.calibration_library)
