# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Collect an existing Windows Release build. No build, dependency download or telemetry library."""
import argparse
import hashlib
import json
from pathlib import Path
import zipfile


def Package(Build, Output):
    Source = Path(__file__).resolve().parent
    Hardware = Source.parents[1] / "tests/blockgrid/hardware"
    Entries = {
        "ember_basin.exe": Build / "ember_basin.exe",
        # Ninja can relink a DLL without relinking the executable or rerunning its POST_BUILD.
        "SDL3.dll": Build / "vendor/sdl/SDL3.dll",
        "HardwareGuard.py": Hardware / "HardwareGuard.py",
        "Run.py": Source / "Run.py",
    }
    Shaders = sorted((Build / "shaders").glob("*.spv"))
    if not Shaders:
        raise RuntimeError("no worker-built shaders")
    for Shader in Shaders:
        Entries[Shader.relative_to(Build).as_posix()] = Shader
    Manifest = {}
    with zipfile.ZipFile(Output, "x", zipfile.ZIP_DEFLATED, compresslevel=4) as Archive:
        for Name, File in Entries.items():
            Data = File.read_bytes()
            if Name.endswith(".spv") and Data[:4] != bytes.fromhex("03022307"):
                raise RuntimeError(f"bad SPIR-V header in {Name}")
            Manifest[Name] = hashlib.sha256(Data).hexdigest()
            Archive.writestr(Name, Data)
        Archive.writestr("Files.json", json.dumps(Manifest, indent=2, sort_keys=True))
    print("[Basin:Package]", len(Manifest), "files", hashlib.sha256(Output.read_bytes()).hexdigest())


if __name__ == "__main__":
    Cli = argparse.ArgumentParser(description=__doc__)
    Cli.add_argument("Build", type=Path)
    Cli.add_argument("Output", type=Path)
    Options = Cli.parse_args()
    Package(Options.Build, Options.Output)
