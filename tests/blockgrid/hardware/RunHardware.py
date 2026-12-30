# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Run a bounded list of monitored offscreen hardware samples. No window, automatic retry or tuning."""
import argparse
import csv
import datetime
import hashlib
import json
import math
import os
from pathlib import Path
import re
import statistics
import subprocess
import sys
import time

from HardwareGuard import Amd, Guard, Nvidia, Require


def Digest(File):
    return hashlib.sha256(File.read_bytes()).hexdigest()


def Verify(Directory):
    Entries = json.loads((Directory / "Files.json").read_bytes())
    for Name in ("SDL3.dll", "gargantuan_grid_hardware_tests.exe"):
        Require(Name in Entries, "incomplete build")
    Require(any(Name.endswith(".spv") for Name in Entries), "missing worker shaders")
    for Name, Expected in Entries.items():
        Target = (Directory / Name).resolve(strict=True)
        Require(Target.is_relative_to(Directory) and Digest(Target) == Expected, f"mismatched {Name}")
    Require({F.relative_to(Directory).as_posix() for F in Directory.rglob("*") if F.is_file()}
            == set(Entries) | {"Files.json"}, "unexpected file in test build")
    return Digest(Directory / "Files.json")


def Percentile(Values, Fraction):
    return sorted(Values)[math.ceil(len(Values) * Fraction) - 1]


def Summary(Root, Mode, Cycles, Timing):
    if Mode == "view":
        Require(len(list(Root.glob("*.ppm"))) == 6, "incomplete pixel checks")
        return {}
    with (Root / "Frames.csv").open() as Data:
        Samples = list(csv.DictReader(Data))
    Frames = [Row for Row in Samples if int(Row["Frame"]) >= 0]
    Require(len(Frames) == (4 if Mode == "probe" else Cycles * 128), "incomplete frames")
    Wall = [float(Row["WallMs"]) for Row in Frames]
    Gpu = [float(Row["GpuMs"]) for Row in Frames]
    Require(min(Wall) > 0 and (min(Gpu) > 0 if Timing == "stamps" else max(Gpu) == 0), "bad timing")
    return dict(Frames=len(Wall), Wall95=round(Percentile(Wall, .95), 3), Gpu95=round(Percentile(Gpu, .95), 3),
                Cpu95=round(Percentile([float(Row["CpuMs"]) for Row in Frames], .95), 3),
                WallMax=round(max(Wall), 3), Median=round(statistics.median(Wall), 3),
                ProcessMiB=round(max(int(Row["LocalBytes"]) for Row in Samples) / 1048576, 1))


def Ready(Probe):
    # Reject sustained background load. The worker can show high reported
    # utilization in its idle P-state, hence the independent power check.
    Count = 0
    for _ in range(36):
        Data = Probe.Read()
        if ((isinstance(Probe, Nvidia) and (Data["Busy"] >= 40 or Data["Power"] >= 35))
                or (isinstance(Probe, Amd) and Data["Busy"] >= 16)):
            Count = 0
            Guard(Probe, Data, False)
        else:
            Guard(Probe, Data, True)
            Count += 1
            if Count == 3:
                return Data
        time.sleep(.35)
    raise RuntimeError("worker did not settle")


def Sample(Probe, Kit, KitHash, Device, Destination, Row):
    if len(Row) == 8:
        Row = [*Row, 1, 0]
    Label, Scene, Mode, Width, Side, Lod, Cycles, Timing, Columns, Lights = Row
    Require(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_-]{0,90}", Label), "invalid sample label")
    Root = Destination / Label
    Require(not Root.exists(), f"refusing to overwrite {Label}")
    Before = Ready(Probe)
    Root.mkdir(parents=True)
    Started = datetime.datetime.now(datetime.timezone.utc).isoformat()
    Log = [{"Elapsed": 0, **Before}]
    Result = dict(KitHash=KitHash, Device=Device, Name=Probe.Name, Started=Started, Args=Row, Attended=Probe.Attended)
    Start = time.monotonic()
    Env = dict(os.environ, SDL_GPU_DRIVER="vulkan", SDL_ASSERT="abort", TEMP=str(Root), TMP=str(Root))
    Startup = subprocess.STARTUPINFO()
    Startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    Startup.wShowWindow = subprocess.SW_HIDE
    Args = [str(Kit / "gargantuan_grid_hardware_tests.exe"), Device, *map(str, Row[1:])]
    if Probe.Attended:
        Args.append("--attended")
    try:
        with (Root / "Test.log").open("wb") as Output:
            Child = subprocess.Popen(Args, stdin=subprocess.DEVNULL, stdout=Output, stderr=Output, cwd=Root,
                                     env=Env, creationflags=subprocess.CREATE_NO_WINDOW, startupinfo=Startup)
            Probe.Child = Child.pid
            try:
                while Child.poll() is None:
                    time.sleep(.12 if Device == "Amd" else .18)
                    Data = Probe.Read()
                    Elapsed = time.monotonic() - Start
                    Log.append({"Elapsed": round(Elapsed, 4), **Data})
                    Guard(Probe, Log[-1], False)
                    Require(Elapsed < 45, "case deadline")
            finally:
                if Child.poll() is None:
                    (Root / "StopGrid.flag").touch()
                    try:
                        Child.wait(timeout=2)
                    except subprocess.TimeoutExpired:
                        Child.terminate()
                        Child.wait()
                Result["Exit"] = Child.returncode
        time.sleep(.12)
        End = Probe.Read()
        Log.append({"Elapsed": round(time.monotonic() - Start, 4), **End})
        Require(Child.returncode == 0, f"exit {Child.returncode} " + (Root / "Test.log").read_text(errors="replace")[-480:])
        Guard(Probe, End, False)
        Probe.Child = None
        Result.update(Summary(Root, Mode, Cycles, Timing))
        Result["Status"] = "complete"
    except BaseException as Error:
        Result.update(Status="stopped", Error=str(Error))
        raise
    finally:
        Result.update(Seconds=round(time.monotonic() - Start, 3), PeakEdge=max(S["Edge"] for S in Log))
        (Root / "Sensors.json").write_text(json.dumps(Log))
        (Root / "Result.json").write_text(json.dumps(Result, indent=2))
        print(f"[Grid:Sample] {Label} {Result.get('Status')} p95 wall/gpu/cpu "
              f"{Result.get('Wall95')}/{Result.get('Gpu95')}/{Result.get('Cpu95')} "
              f"peak={Result['PeakEdge']}C process={Result.get('ProcessMiB')}MiB", flush=True)
    if Mode != "view":
        Require(Result["Wall95"] < 100 and Result["WallMax"] < 500, "frame ceiling reached, review before progressing")


def Main():
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument("Device", choices=["Amd", "Nvidia"])
    Parser.add_argument("Kit", type=Path)
    Parser.add_argument("Results", type=Path)
    Parser.add_argument("Plan", type=Path)
    Parser.add_argument("--attended", action="store_true",
                        help="Allow ordinary input with the desktop user's explicit permission")
    Args = Parser.parse_args()
    Kit = Args.Kit.resolve(strict=True)
    Identity = Verify(Kit)
    Plan = json.loads(Args.Plan.read_bytes())
    Require(1 <= len(Plan) <= 24, "expected one to 24 cases")
    Probe = Amd() if Args.Device == "Amd" else Nvidia()
    Probe.Attended = Args.attended and Args.Device == "Amd"
    try:
        print(f"[Grid:Hardware] {Probe.Name} manifest={Identity}", flush=True)
        if Args.Device == "Amd":
            time.sleep(.4)  # Initial rate counters require a nontrivial sampling interval.
        Start = time.monotonic()
        for Index, Row in enumerate(Plan):
            if Index:
                time.sleep(2)
            Require(time.monotonic() - Start < 300, "group deadline")
            Sample(Probe, Kit, Identity, Args.Device, Args.Results.resolve(), Row)
    finally:
        Probe.Close()


if __name__ == "__main__":
    try:
        Main()
    except Exception as Error:
        sys.exit("[Grid:Stopped] " + str(Error))
