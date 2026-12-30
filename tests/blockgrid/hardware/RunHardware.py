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


def Summary(Root, Mode, Cycles, Timing, Side):
    if Mode == "restart":
        with (Root / "Restarts.csv").open() as File:
            Runs = list(csv.DictReader(File))
        Require([int(R["Cycle"]) for R in Runs] == list(range(1, Cycles + 1)), "missing restart")
        Require(f"[Grid:Restarts] completed={Cycles}" in (Root / "Test.log").read_text(), "incomplete restart")
        return dict(Frames=Cycles * 128, Edits=Cycles * 16,
                    ProcessMiB=round(max(int(R["LiveLocal"]) for R in Runs) / 1048576, 1),
                    **{Key: max(float(R[Key]) for R in Runs) for Key in ("Wall95", "WallMax", "Cpu95", "Gpu95")})
    if Mode in ("soak", "endurance"):
        with (Root / "Minutes.csv").open() as File:
            Rows = list(csv.DictReader(File))
        with (Root / "Residency.csv").open() as File:
            Inventory = list(csv.DictReader(File))
        Require([int(R["Minute"]) for R in Rows] == list(range(1, Cycles + 1)), "incomplete soak")
        Require(f"[Grid:SoakDone] minutes={Cycles} " in (Root / "Test.log").read_text(), "incomplete teardown")
        Require(sum(R["Phase"] == "Drained" for R in Inventory) == math.ceil(Cycles / 3), "missing drain")
        Require(all(int(R["Frames"]) == 8 * int(R["Edits"]) and float(R["ActiveSeconds"]) >= 54
                    and int(R["CopyBytes"]) > 0 for R in Rows), "missing workload")
        if Mode == "endurance":
            with (Root / "Cumulative.csv").open() as File:
                All = list(csv.DictReader(File))
            Require(len(All) == Cycles and float(All[-1]["ActiveSeconds"]) >= 60 * Cycles and
                    int(All[-1]["Frames"]) == sum(int(R["Frames"]) for R in Rows) and
                    all(float(R["ActiveSeconds"]) >= 60 for R in Rows), "short endurance run")
        # Preserve each minute. Overall fields are conservative per-minute maxima.
        return dict(Frames=sum(int(R["Frames"]) for R in Rows), Edits=sum(int(R["Edits"]) for R in Rows),
                    ProcessMiB=round(max(int(R["Local"]) for R in Inventory) / 1048576, 1),
                    **{Key: max(float(R[Key]) for R in Rows) for Key in ("Wall95", "WallMax", "Cpu95", "Gpu95")})
    if Mode == "view":
        Require(len(list(Root.glob("*.ppm"))) == (11 if Side == 64 else 6), "incomplete pixel checks")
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
    Require(len(Row) == 10 or (len(Row) == 11 and Row[10] in
            ("fixed", "local", "profile", "compact", "share", "tight", "pages", "limited", "revoke", "pinned",
             "steady-fixed", "steady-share")), "unsupported hardware trial")
    Label, Scene, Mode, Width, Side, Lod, Cycles, Timing, Columns, Lights = Row[:10]
    Require(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_-]{0,90}", Label), "invalid sample label")
    Limit = 45
    Sustained = len(Row) == 11 and Row[10] in ("steady-fixed", "steady-share")
    if Sustained:
        # A single continuous 40,960-frame workload at 120 Hz, with no
        # extra allowance for stalling. Short tests retain their 45 s limit.
        Require(Row[1:10] == ["mixed", "burst", 3840, 64, 1, 320, "stamps", 1, 0], "continuous trial bounds")
        Limit, LastProgress, LastBytes = 360, 0, 0
    if Mode == "soak":
        Require(type(Cycles) is int and 1 <= Cycles <= 36, "soak minutes")
        Limit += 60 * Cycles
    if Mode == "endurance":
        Require(type(Cycles) is int and Cycles in (1, 240), "unsupported endurance length")
        Limit += 66 * Cycles
        Bucket, LastFlush, LastProgress, LastBytes = {}, 0, 0, 0
    Root = Destination / Label
    Require(not Root.exists(), f"refusing to overwrite {Label}")
    Before = Ready(Probe)
    Root.mkdir(parents=True)
    Started = datetime.datetime.now(datetime.timezone.utc).isoformat()
    Log = [{"Elapsed": 0, **Before}]
    Result = dict(KitHash=KitHash, Device=Device, Name=Probe.Name, Started=Started, Args=Row, Attended=Probe.Attended)
    Start = time.monotonic()
    Env = dict(os.environ, SDL_GPU_DRIVER="vulkan", SDL_ASSERT="abort", TEMP=str(Root), TMP=str(Root))
    if len(Row) == 11 and Row[10] == "profile":
        Env["LOCALAPPDATA"] = str(Root / "ProfileFixture")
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
                if Mode == "endurance":
                    (Root / "Launch.json").write_text(json.dumps(dict(Pid=Child.pid, **Result), indent=2))
                while Child.poll() is None:
                    time.sleep(.12 if Device == "Amd" else .18)
                    Data = Probe.Read()
                    Elapsed = time.monotonic() - Start
                    if Mode == "endurance":
                        # Guard every live poll. Persist only three-second extrema
                        # plus sample count. No growing raw sensor series.
                        try:
                            Guard(Probe, Data, False)
                        except BaseException:
                            Log.append({"Elapsed": round(Elapsed, 4), **Data})
                            raise
                        Bucket["Polls"] = Bucket.get("Polls", 0) + 1
                        for Key, Value in Data.items():
                            if isinstance(Value, (int, float)):
                                Pick = min if Key == "HostFreeMiB" else max
                                Bucket[Key] = Pick(Value, Bucket.get(Key, Value))
                        if Elapsed - LastFlush >= 3:
                            Log.append({"Elapsed": round(Elapsed, 4), **Bucket})
                            Bucket, LastFlush = {}, Elapsed
                            with (Root / "Checkpoints.log").open("a") as Progress:
                                print(json.dumps(Log[-1]), file=Progress)
                            Report = Root / "Minutes.csv"
                            Size = Report.stat().st_size if Report.exists() else 0
                            if Size > LastBytes:
                                LastProgress, LastBytes = Elapsed, Size
                            Require(Elapsed - LastProgress < 110, "endurance workload stopped advancing")
                    else:
                        Log.append({"Elapsed": round(Elapsed, 4), **Data})
                        Guard(Probe, Log[-1], False)
                    Require(Elapsed < Limit, "case deadline")
                    if Sustained and len(Log) % 8 == 0:
                        Report = Root / "Frames.csv"
                        Size = Report.stat().st_size if Report.exists() else 0
                        if Size > LastBytes:
                            LastProgress, LastBytes = Elapsed, Size
                        Require(Elapsed - LastProgress < 10, "continuous calibration stopped advancing")
                    if (Mode == "soak" or Sustained) and len(Log) % 24 == 0:
                        with (Root / "Checkpoints.log").open("a") as Progress:
                            print(json.dumps(Log[-1]), file=Progress)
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
        if Mode == "endurance" and Bucket:
            Log.append({"Elapsed": round(time.monotonic() - Start, 4), **Bucket})
        End = Probe.Read()
        Log.append({"Elapsed": round(time.monotonic() - Start, 4), **End})
        Require(Child.returncode == 0, f"exit {Child.returncode} " + (Root / "Test.log").read_text(errors="replace")[-480:])
        Guard(Probe, End, False)
        Probe.Child = None
        Result.update(Summary(Root, Mode, Cycles, Timing, Side))
        if len(Row) == 11 and Mode != "view":
            with (Root / "Calibration.csv").open() as File:
                Observations = list(csv.DictReader(File))
            Require([int(R["Frame"]) for R in Observations] == list(range(-128, Cycles * 128)),
                    "incomplete calibration observations")
            Require(all(int(R["Decision"]) == 0 for R in Observations if int(R["Forced"])),
                    "unwanted observer activity under pressure")
            Require("[Grid:Calibration] reads=" in (Root / "Test.log").read_text(), "missing calibration summary")
        if Mode != "view":
            Require(Result["Wall95"] < 100 and Result["WallMax"] < 500, "frame ceiling reached, review before progressing")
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
    # No subsequent case can consume a failed timing check.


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
    Require(len(Plan) == 1 or all(R[2] not in ("soak", "endurance") and
                                  not (len(R) == 11 and R[10] in ("steady-fixed", "steady-share"))
                                  for R in Plan), "run each soak separately")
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
