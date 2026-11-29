# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Stage a real short-path package pair, then test native long-profile staging."""
import argparse
from pathlib import Path
import tempfile
from uuid import uuid4

from StandaloneAuthenticatedSpatial import Stage
from SpatialConstructionPackageSession import Run


def Main():
    Parser = argparse.ArgumentParser(description=__doc__)
    for Name in ("fixture", "packager", "player-runtime", "server-runtime", "probe"):
        Parser.add_argument("--" + Name, type=lambda Value: Path(Value).resolve(strict=True), required=True)
    Parser.add_argument("--output", type=Path, default=Path(tempfile.gettempdir()) / "gss")
    Options = Parser.parse_args()
    Root = Options.output.resolve() / uuid4().hex
    Root.mkdir(parents=True, exist_ok=False)
    Options.output = Root / "Packages"
    Stage(Options)
    print(Run([Options.probe, Options.output / "Server", Options.output / "SharedHost", Root / "NativeProfile"], Root).strip())


if __name__ == "__main__":
    Main()
