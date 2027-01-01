# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""One bounded hidden Ember Basin test in an unused output folder. Use from the unpacked kit."""
import argparse
import csv
import ctypes as C
from ctypes import wintypes as W
import datetime
import hashlib
import json
import math
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import time
import zlib

sys.dont_write_bytecode = True
from HardwareGuard import Amd, Nvidia, Guard, Kernel, Require, System32


def Digest(File):
    return hashlib.sha256(File.read_bytes()).hexdigest()


def Validate(Kit):
    Manifest = Kit / "Files.json"
    Files = json.loads(Manifest.read_bytes())
    Require({"ember_basin.exe", "SDL3.dll", "Run.py", "HardwareGuard.py"} <= set(Files), "missing kit elements")
    Require(any(Name.endswith(".spv") for Name in Files), "worker shaders missing")
    Require({File.relative_to(Kit).as_posix() for File in Kit.rglob("*") if File.is_file()} ==
            set(Files) | {"Files.json"}, "keep data and saves outside the kit")
    for Name, Expected in Files.items():
        File = (Kit / Name).resolve(strict=True)
        Require(File.is_relative_to(Kit) and Digest(File) == Expected, "kit mismatch " + Name)
    return Digest(Manifest)


def NoOverlap():
    Start = subprocess.run([str(System32 / "tasklist.exe"), "/fo", "csv", "/nh"],
                           capture_output=True, timeout=12, check=True, creationflags=subprocess.CREATE_NO_WINDOW)
    Names = [Line[0] for Line in csv.reader(Start.stdout.decode(errors="replace").splitlines()) if Line]
    Require(Names and not any(re.match(
        r"^(ember_basin|gargantuan.*|RobloxPlayer.*|FortniteClient.*|cs2|VALORANT.*|GTA5.*|Overwatch|"
        r"League of Legends|r5apex.*|RainbowSix.*|RDR2|RustClient|cod|Minecraft.*|RocketLeague|eldenring|"
        r"Dota2|EscapeFromTarkov|helldivers2|BaldursGate.*|Cyberpunk2077|Warframe.*|BlackOps.*|bf[0-9].*|"
        r"Fallout4|Starfield|destiny2|HogwartsLegacy|javaw|VRChat|vrserver|obs64)\.exe$", N, re.I) for N in Names),
        "another game, capture or qualification is active")


def Cpu():
    Times = [C.c_ulonglong() for _ in range(3)]
    Require(Kernel.GetSystemTimes(*(C.byref(T) for T in Times)), "CPU counters unavailable")
    return Times[0].value, Times[1].value + Times[2].value


def Observe(Probe):
    Data = Probe.Read()
    Idle, Total = Cpu()
    LastIdle, LastTotal = Probe.TotalTime
    if Total > LastTotal:
        Data["HostBusy"] = round(100 * (1 - (Idle - LastIdle) / (Total - LastTotal)), 2)
    Probe.TotalTime = Idle, Total
    return Data


def Preflight(Probe, Background, Log):
    # The explicit background option applies only to ambient utilization and input.
    # Other-process utilization, fullscreen 3D, temperatures and memory still stop the test.
    NoOverlap()
    Counter = 0
    Probe.TotalTime = Cpu()
    for _ in range(36):
        time.sleep(.4)
        Data = Observe(Probe)
        Log.append(Data)
        Guard(Probe, Data, False)
        if Background:
            Require(Data["SystemCopy"] < 18 and Data["Edge"] < 66 and
                    Data["Hot"] < 80 and Data["VramTemp"] < 80, "copy load or warm GPU")
        elif ((isinstance(Probe, Amd) and Data["Busy"] >= 16)
              or (isinstance(Probe, Nvidia) and (Data["Busy"] >= 40 or Data["Power"] >= 35))):
            Counter = 0
            continue
        else:
            Guard(Probe, Data, True)
        Counter += 1
        if Counter >= 3:
            NoOverlap()
            return
    raise RuntimeError("no settled window")


def Png(File, Width):
    # Lossless container only. No color, orientation or pixel changes.
    Height = Width * 9 // 16
    Rgb = File.read_bytes()
    Row = Width * 3
    Require(len(Rgb) == Row * Height, "invalid capture")
    def Chunk(Kind, Body):
        return struct.pack(">I", len(Body)) + Kind + Body + struct.pack(">I", zlib.crc32(Kind + Body))
    Data = b"".join(b"\0" + Rgb[Y:Y + Row] for Y in range(0, len(Rgb), Row))
    Header = struct.pack(">IIBBBBB", Width, Height, 8, 2, 0, 0, 0)
    File.with_suffix(".png").write_bytes(b"\x89PNG\r\n\x1a\n" + Chunk(b"IHDR", Header)
                                          + Chunk(b"IDAT", zlib.compress(Data, 4)) + Chunk(b"IEND", b""))


def Check(Opts, Output, Result):
    Text = (Output / "Test.log").read_text(errors="replace")
    if Opts.Reference is not None:
        Require(f"[Basin:Coordinates] reference={Opts.Reference}" in Text.splitlines(), "reference missing")
    if Opts.Mode in ("peers", "coop"):
        Require("[Basin:Peers] ready=4 reconnect=1" in Text, "network test incomplete")
        with (Output / "Receipts.csv").open() as F:
            Rows = list(csv.DictReader(F))
        Require(len(Rows) == 264 and len({(R["Round"], R["From"], R["To"]) for R in Rows}) == 264,
                "missing peer witness")
        with (Output / "Rejoin.csv").open() as F:
            Replacement = list(csv.DictReader(F))
        Require(len(Replacement) == 4 and {R["To"] for R in Replacement} == {"0", "1", "2", "3"},
                "missing replacement witness")
        if Opts.Mode == "coop":
            Require("[Basin:PeerView]" in Text and "matchedLuid=1" in Text, "no peer GPU")
            with (Output / "PeerFrames.csv").open() as File:
                Values = sorted(float(R["ServiceMs"]) for R in csv.DictReader(File))
            Require(len(Values) >= 60 and Values[math.ceil(.95 * len(Values)) - 1] < 100 and Values[-1] < 500,
                    "peer frame ceiling or incomplete trial")
        return
    if Opts.Mode == "verify":
        Require("[Basin:Persistence]" in Text, "persistence test incomplete")
        return
    Require("[Grid:Vulkan]" in Text and "matchedLuid=1" in Text, "unverified adapter")
    if Opts.Mode == "capture":
        Images = list(Output.glob("*.rgb"))
        Require(len(Images) == 20, "readback incomplete")
        for File in Images:
            Png(File, Opts.Width)
        return
    Count, Warm = (24, 32) if Opts.Mode == "probe" else (2400, 192)
    with (Output / "Frames.csv").open() as File:
        Rows = list(csv.DictReader(File))
    Require([int(R["Tick"]) for R in Rows] == list(range(-Warm, Count)) and
            f"uncapped={int(Opts.Uncapped)}" in Text and f"simulationSteps={Count + Warm + 2} " in Text and
            "[Basin:Complete]" in Text, "incomplete or incorrectly paced trace")
    Values = sorted(float(R["ServiceMs"]) for R in Rows[Warm:])
    Result.update(Service95=Values[math.ceil(.95 * Count) - 1], ServiceMax=Values[-1])
    Require(Result["Service95"] < 100 and Result["ServiceMax"] < 500, "frame ceiling, review before proceeding")


def Execute(Opts, Probe, Kit, Result, Log):
    Output = Opts.Out.resolve()
    Probe.Attended = Opts.Attended or Opts.Background
    Initial = Result["Preflight"] = []
    Preflight(Probe, Opts.Background, Initial)
    Args = [str(Kit / "ember_basin.exe"), "--uncapped" if Opts.Uncapped else "--" + Opts.Mode]
    if Opts.Mode not in ("verify", "peers"):
        Args.extend([Opts.Device, str(Opts.Width), "auto" if Opts.Auto else "fixed"])
        if Probe.Attended:
            Args.append("--attended")
    if Opts.Reference is not None:
        Args.extend(["--reference", str(Opts.Reference)])
    Startup = subprocess.STARTUPINFO()
    Startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    Startup.wShowWindow = subprocess.SW_HIDE
    Env = dict(os.environ, SDL_GPU_DRIVER="vulkan", SDL_ASSERT="abort", TEMP=str(Output), TMP=str(Output))
    Start = time.monotonic()
    Limit = {"probe": 45, "peers": 70, "coop": 80, "capture": 90, "verify": 80, "benchmark": 180}[Opts.Mode]
    with (Output / "Test.log").open("xb") as Stream:
        Child = subprocess.Popen(Args, stdin=subprocess.DEVNULL, stdout=Stream, stderr=Stream, cwd=Output,
                                 env=Env, creationflags=subprocess.CREATE_NO_WINDOW, startupinfo=Startup)
        Probe.Child = Child.pid
        try:
            while Child.poll() is None:
                time.sleep(.25)
                Data = Observe(Probe)
                Data["Elapsed"] = round(time.monotonic() - Start, 4)
                Log.append(Data)
                Guard(Probe, Data, False)
                Require(Data["Elapsed"] < Limit, "case deadline")
                if len(Log) % 20 == 0:
                    with (Output / "Progress.log").open("a") as F:
                        print(json.dumps(Data), file=F)
        finally:
            if Child.poll() is None:
                (Output / "StopGrid.flag").touch()
                try:
                    Child.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    Child.terminate()
                    Child.wait(timeout=5)
            Result.update(Exit=Child.returncode, Seconds=round(time.monotonic() - Start, 3))
    Require(Child.returncode == 0, "test failed " + (Output / "Test.log").read_text(errors="replace")[-520:])
    Check(Opts, Output, Result)
    Result["Status"] = "complete"


def Main():
    Cli = argparse.ArgumentParser(description=__doc__)
    Cli.add_argument("Device", choices=["Nvidia", "Amd"])
    Cli.add_argument("Mode", choices=["verify", "peers", "coop", "capture", "probe", "benchmark"])
    Cli.add_argument("Width", type=int, choices=[640, 1920, 2560, 3840])
    Cli.add_argument("Out", type=Path)
    Cli.add_argument("--reference", dest="Reference", type=int, choices=(0, 10000000, -10000000),
                     help="qualify a solo run at a signed world reference, on all three axes")
    Cli.add_argument("--auto", dest="Auto", action="store_true")
    Cli.add_argument("--uncapped", dest="Uncapped", action="store_true",
                     help="run the same fixed 120 Hz simulation steps without frame pacing")
    Permission = Cli.add_mutually_exclusive_group()
    Permission.add_argument("--attended", dest="Attended", action="store_true")
    Permission.add_argument("--background", dest="Background", action="store_true",
                            help="RX only with express permission for background activity")
    Opts = Cli.parse_args()
    Require(Opts.Device == "Amd" or not (Opts.Attended or Opts.Background), "unexpected option on worker")
    Require(Opts.Width != 640 or Opts.Mode == "probe", "diagnostic width only")
    Require(Opts.Mode == "benchmark" or not (Opts.Auto or Opts.Uncapped), "unexpected benchmark option")
    Require(Opts.Reference is None or Opts.Mode in ("benchmark", "capture", "probe"), "solo reference only")
    Kit = Path(__file__).resolve().parent
    Require(not Opts.Out.resolve().is_relative_to(Kit), "output folder overlaps kit")
    Identity = Validate(Kit)
    Kernel.CreateMutexW.restype = W.HANDLE
    Mutex = Kernel.CreateMutexW(None, True, "Local\\EmberBasinTrial")
    Require(Mutex and Kernel.GetLastError() != 183, "another trial is open")
    Opts.Out.mkdir(parents=True, exist_ok=False)
    Result = dict(Kit=Identity, Mode=Opts.Mode, Device=Opts.Device, Width=Opts.Width, Reference=Opts.Reference,
                  Background=Opts.Background, Attended=Opts.Attended, Automatic=Opts.Auto, Uncapped=Opts.Uncapped,
                  Time=datetime.datetime.now(datetime.timezone.utc).isoformat(), Status="stopped")
    Log = []
    Probe = None
    try:
        Probe = Amd() if Opts.Device == "Amd" else Nvidia()
        Result["Name"] = Probe.Name
        Execute(Opts, Probe, Kit, Result, Log)
    except BaseException as E:
        Result["Error"] = str(E)
        raise
    finally:
        (Opts.Out / "Sensors.json").write_text(json.dumps(Log))
        (Opts.Out / "Result.json").write_text(json.dumps(Result, indent=2))
        print("[Basin:Trial]", Result["Status"], Opts.Out.name, Result.get("Seconds"), Result.get("Service95"),
              "peak edge", max((S["Edge"] for S in Log), default=None), flush=True)
        if Probe:
            Probe.Close()
        Kernel.CloseHandle(W.HANDLE(Mutex))


if __name__ == "__main__":
    try:
        Main()
    except Exception as Error:
        sys.exit("[Basin:Stopped] " + str(Error))
