# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Validate measured frames, compute nearest-rank percentiles and keep interruptions separate."""
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import re
from statistics import mean, median


def Check(Value, Why):
    if not Value:
        raise ValueError(Why)


def P(Values, Quantile):
    return sorted(Values)[math.ceil(Quantile * len(Values)) - 1]


def Statistic(Row, Name, Values):
    if Values:
        Row.update({Name + "50": median(Values), Name + "95": P(Values, .95),
                    Name + "99": P(Values, .99), Name + "Max": max(Values)})


def Common(Result, Samples):
    Args = Result["Args"]
    Check(len(Args) in (10, 11), "unexpected arguments")
    Label, Scene, Mode, Width, Side, Lod, Cycles, Timing, Columns, Lights = Args[:10]
    Row = dict(Label=Label, Card=Result["Device"], Kit=Result["KitHash"], Scene=Scene, Mode=Mode,
               Width=Width, Height=Width * 9 // 16, Side=Side, Lod=Lod, Cycles=Cycles, Timing=Timing,
               Columns=Columns, Lights=Lights, Status=Result["Status"], Started=Result["Started"],
               Seconds=Result["Seconds"], Error=Result.get("Error", ""))
    if len(Args) == 11:
        Row["Trial"] = Args[10]
    for Field in ("Edge", "Hot", "VramTemp", "Busy", "Power", "Clock", "UsedMiB", "OtherGpu", "OwnGpu", "SystemCopy"):
        Values = [Item[Field] for Item in Samples if Item.get(Field) is not None]
        if Values:
            Row[Field + "Max"] = max(Values)
    Row["Sensors"] = len(Samples)
    Row["HostFreeMin"] = min(Item["HostFreeMiB"] for Item in Samples if "HostFreeMiB" in Item)
    return Row


def Pictures(Root, Row, Text):
    if Row["Columns"] != 1 or "[Grid:Readback] panels=" in Text:
        Builds = re.findall(r"^\[Grid:Readback\] panels=16 shadowBuilds=(\d+)$", Text, re.MULTILINE)
        Check(Row["Columns"] == 4 and Row["Width"] == 1920 and Row["Scene"] == "mixed" and
              Row["Side"] == 64 and Row["Lod"] == 1 and Row["Cycles"] == 1 and Row["Timing"] == "stamps" and
              Row["Lights"] == 0 and "Trial" not in Row and len(Builds) == 1 and int(Builds[0]) > 1,
              "unverified tiled shadow depth")
    Expected = ["Near", "Far", "PixelCut", "BothCut", "Replaced", "Returned"]
    if Row["Side"] == 64:
        Expected.insert(4, "Junction")
        Expected.extend(("Interior", "InteriorFar", "Placed", "PlacedFar"))
    Controls = re.findall(r"frame=(\w+) variants=(\d+) differentChannels=0 maxDelta=0", Text)
    Check([Name for Name, _ in Controls] == Expected, "incomplete readback checks")
    Far = {"Far", "PixelCut", "BothCut", "Replaced", "InteriorFar", "PlacedFar"}
    Check(all((int(Count) > 0) == bool(Row["Lod"] and Name in Far)
              for Name, Count in Controls), "wrong LOD tier")
    Width, Height = Row["Width"], Row["Height"]
    Header = f"P6\n{Width} {Height}\n255\n".encode()
    for Name in Expected:
        Data = (Root / (Name + ".ppm")).read_bytes()
        Check(Data.startswith(Header) and len(Data) == len(Header) + Width * Height * 3, "bad RGB extent")
        Row[Name] = hashlib.sha256(Data).hexdigest()
    Check(Row["Near"] == Row["Returned"] and Row["Far"] == Row["Replaced"], "restoration mismatch")
    Check(len({Row["Near"], Row["Far"], Row["PixelCut"], Row["BothCut"]}) == 4, "missing edit or camera change")
    if Row["Side"] == 64:
        Check(Row["Near"] == Row["Placed"] and Row["Far"] == Row["PlacedFar"], "interior restoration")
        Check(len({Row["Near"], Row["Junction"], Row["Interior"]}) == 3 and
              Row["Far"] != Row["InteriorFar"], "missing junction or interior edit")
    Row["Readbacks"] = len(Expected)


def Adapter(Row, Text):
    Identity = re.search(r"vendor=(\d+) device=(\d+) type=2 driver=(\d+) api=(\d+) family=(\d+) bits=(\d+) "
                         r"periodNs=([\d.]+) dedicated=(\d+) matchedLuid=1", Text)
    Check(Identity, "missing hardware identity")
    Vendor, Device, Driver, Api, Family, Bits, Period, Physical = Identity.groups()
    Check(int(Vendor) == (0x1002 if Row["Card"] == "Amd" else 0x10de), "wrong vendor")
    Row.update(Vendor=Vendor, Device=Device, Driver=Driver, Api=Api, Family=Family, ValidBits=Bits, TickNs=Period,
               DedicatedBytes=Physical)
    return float(Period)


def Soak(Root, Row, Text):
    Adapter(Row, Text)
    with (Root / "Minutes.csv").open() as File:
        Minutes = list(csv.DictReader(File))
    with (Root / "Residency.csv").open() as File:
        Samples = list(csv.DictReader(File))
    Done = re.search(r"\[Grid:SoakDone\] minutes=(\d+) endPrivate=(\d+) endLocal=(\d+)", Text)
    Check(Done and int(Done[1]) == Row["Cycles"] == len(Minutes), "incomplete soak")
    Row.update(EndPrivate=int(Done[2]), EndLocal=int(Done[3]))
    Check(Samples[0]["Phase"] == "Warm" and Samples[-1]["Phase"] == "Drained", "missing soak boundaries")
    for I, M in enumerate(Minutes, 1):
        N = int(M["Frames"])
        Check(int(M["Minute"]) == I and N % 128 == 0 and N == int(M["Edits"]) * 8 and
              int(M["ChangedCells"]) == N * 16 and float(M["ActiveSeconds"]) >= 54, "bad soak cadence")
        Check(int(M["CopyBytes"]) == int(M["Uploaded"]) > 0 and int(M["Resyncs"]) == 0 and
              bool(int(M["Variants"])) == bool(Row["Lod"]), "bad copy, recovery or LOD accounting")
        Check(N >= int(M["Miss120"]) >= int(M["Miss60"]) >= int(M["Over33"]) >= 0, "bad miss counts")
        for Field in ("Wall", "Cpu", "Gpu", "Copy", "Publish", "Junction", "Interior"):
            Check(0 <= float(M[Field+"95"]) <= float(M[Field+"99"]) <= float(M[Field+"Max"]) + .010001,
                  "bad histogram")
        Phases = [S["Phase"] for S in Samples if int(S["Minute"]) == I]
        Tail = ["Settled", "Idle", "Recovered"]
        if I == len(Minutes) or I % 3 == 0:
            Tail.append("Drained")
            if I != len(Minutes):
                Tail.append("Recreated")
        Check("Active" in Phases and [P for P in Phases if P != "Active"] == Tail, "missing soak phase")
    for Field in ("Frames", "Edits", "ChangedCells", "Uploaded", "Copies", "Miss120", "Miss60", "Over33"):
        Row[Field] = sum(int(M[Field]) for M in Minutes)
    Row["EditsPerSecond"] = Row["Edits"] / sum(float(M["ActiveSeconds"]) for M in Minutes)
    Row["ActiveSeconds"] = sum(float(M["ActiveSeconds"]) for M in Minutes)
    for Field in ("Wall", "Cpu", "Gpu", "Copy", "Publish", "Junction", "Interior"):
        for Q in ("95", "99", "Max"):
            Row["PeakMinute"+Field+Q] = max(float(M[Field+Q]) for M in Minutes)
    for Field in ("Private", "Local", "NonLocal", "Used", "Reserved", "Buffers", "Textures", "Allocations",
                  "Meshes", "PendingBuffers", "PendingTextures", "Submitted"):
        Row[Field+"Peak"] = max(int(S[Field]) for S in Samples)
        Row[Field+"Drained"] = int(Samples[-1][Field])


def CheckHeadroom(Data, All, Warm, Mode):
    """Reconstruct starts from the independent absolute timer, including late wakes.
    A monitor status recorded after submission may be newer than the admission decision.
    Check necessary conditions available on the frame clock without assuming a healthy host.
    """
    Deadline = 10**9 // (120 if Mode == "tight" else 60)
    Limit = Deadline - max(Deadline // 4, 1_000_000)
    Since = LastRead = Previous = None
    for I, A in enumerate(Data):
        F = int(A["Frame"])
        Slot = F - 2048 if F >= 2048 else F + Warm
        Start = Slot * 10**9 // 120 + round(A["LateMs"] * 1e6)
        if not Slot:
            Check(A["Decision"] == 0, "observer during timer restart")
            LastRead = None
        elif A["Decision"]:
            Interval = Start - Previous
            Submit = round(All[I - 1]["SubmitMs"] * 1e6)
            Wait = round(All[I - 1]["FenceMs"] * 1e6)
            Check(0 < Interval <= Limit and 0 < Submit <= Deadline // 8 and 0 <= Wait <= Deadline // 3 and
                  Submit + Wait <= Interval, "unsafe frame admitted")
            if Since is None:
                Since = (F, Start)
            if A["Decision"] >= 2:
                Count = F - Since[0] + 1
                Check(Count >= 35 and Count % 5 == 0 and Start - Since[1] >= 250_000_000, "healthy stride")
                Check(LastRead is None or Start - LastRead >= 2_000_000, "sample rate")
                Check(0 <= A["SampleNs"] <= Interval, "mesh time outside interval")
                LastRead = Start
        if not A["Decision"]:
            Since = None
        Previous = Start


def Calibration(Root, Row, Text, All, Warm):
    """Check a passive trial against the preceding completed frame and its independent slot clock."""
    Mode = Row["Trial"]
    if Mode in ("steady-fixed", "steady-share"):
        Check(Row["Cycles"] == 320 and Row["Mode"] == "burst" and Row["Timing"] == "stamps" and
              Row["Scene"] == "mixed" and Row["Width"] == 3840 and Row["Side"] == 64 and Row["Lod"] == 1 and
              Row["Columns"] == 1 and Row["Lights"] == 0, "invalid continuous trial")
        Mode = Mode.removeprefix("steady-")
    Check(Mode in ("fixed", "local", "profile", "compact", "share", "tight", "pinned", "revoke", "pages", "limited"),
          "unknown trial")
    with (Root / "Calibration.csv").open() as File:
        Data = [{Key: float(Value) for Key, Value in Record.items()} for Record in csv.DictReader(File)]
    Check(len(Data) == len(All), "incomplete observer timeline")
    Fixed = {"fixed": (32, 2, 32768), "pinned": (32, 2, 32768), "pages": (16, 2, 32768),
             "compact": (16, 1, 16384), "limited": (16, 1, 32768)}
    Requests = Mode in ("pinned", "share", "tight", "revoke")
    Reads = Offers = Stable = Forced = 0
    LastDenial = None
    Recovered = False
    for I, (A, V) in enumerate(zip(Data, All)):
        F, Action = V["Frame"], A["Decision"]
        Check(A["Frame"] == F and all(math.isfinite(X) for X in A.values()), "observer order or value")
        Check(Action in range(6) and A["Pressure"] in range(15), "unknown decision or pressure")
        Denied = 384 <= F < 896 or (Mode == "revoke" and 2304 <= F < 2816)
        Check(A["Forced"] == Denied and A["Reload"] == (F == 2048), "pressure or reload schedule")
        if Denied:
            LastDenial = F
            Forced += 1
        if Denied or F == 2048 or (Mode in Fixed and Mode != "pinned"):
            Check(Action == 0, "observer ran while suspended")
        if not Requests or (Mode == "revoke" and F >= 2432):
            Check(Action < 4, "offer without current opt-in")
        if Action >= 2:
            Check(I > 0 and (LastDenial is None or F - LastDenial >= 32), "missing recovery")
            Previous = All[I - 1]
            Check(A["SampleTriangles"] == Previous["Triangles"] and A["SampleBytes"] == Previous["UploadBytes"],
                  "observer sampled a different frame")
            Check(not A["SampleBytes"] or A["SampleNs"] > 0, "unmeasured transfer")
            Reads += 1
            Stable += Action >= 3
            Offers += Action == 4
            Recovered |= LastDenial is not None
        else:
            Check(not any(A[K] for K in ("SampleNs", "SampleBytes", "SampleTriangles", "NarrowSaving")),
                  "measurement during denial or idle")
        Budget = (A["Page"], A["Lod"], A["Shared"])
        Check(Budget[0] in (16, 32) and Budget[1] in (0, 1, 2) and Budget[2] in (8192, 16384, 32768),
              "budget out of bounds")
        if Mode in Fixed:
            Check(Budget == Fixed[Mode], "manual budget changed")
        # The inner observer clock ends before returning to the edit loop. The slot clock
        # includes the return, bookkeeping, both clock calls and any intervening preemption.
        Elapsed = A["EndMs"] - A["LateMs"]
        Before = Elapsed - V["EditMs"] - V["PublishMs"] - V["RecordMs"] - V["FenceMs"]
        Check(abs(Elapsed - V["WallMs"]) < .000004 and 0 <= A["ObserverUs"] <= 1000 * Before + .004,
              "observer exceeded pre-edit interval")
        V["PreEditMs"] = Before
        A["BracketUs"] = 1000 * Before
    CheckHeadroom(Data, All, Warm, Mode)
    Detail = re.search(r"reads=(\d+) stable=(\d+) recovered=(\d) offers=(\d+) revoked=(\d) sink=(\d) mapped=(\d)", Text)
    Check(Detail and tuple(map(int, Detail.groups()[:5])) ==
          (Reads, Stable, int(Recovered), Offers, int(Mode == "revoke" and All[-1]["Frame"] >= 2432)),
          "incorrect summary")
    Sink, Loaded = map(int, Detail.groups()[5:])
    Check(Offers <= 1 and (Requests or not Loaded) and (not Offers or Loaded) and (not Sink or Loaded),
          "discovery or offer policy")
    if Mode == "profile":
        Saved = re.search(r"\[Grid:Profile\] initial=1 savedAndReloaded=([01])", Text)
        Check(Saved and (not int(Saved[1]) or Stable), "missing profile qualification")
        Row["ProfileReload"] = int(Saved[1])
    Measured = Data[Warm:]
    Row.update(ObserverReads=Reads, Offers=Offers, Forced=Forced, Recovered=Recovered, Sink=Sink, Mapped=Loaded,
               SlotMiss120=sum(A["EndMs"] > 1000 / 120 for A in Measured),
               SlotMiss60=sum(A["EndMs"] > 1000 / 60 for A in Measured),
               RssMiB=max(A["Rss"] for A in Measured) / 1048576,
               PrivateMiB=max(A["Private"] for A in Measured) / 1048576)
    for Name in ("ObserverUs", "BracketUs", "EndMs", "LateMs"):
        Statistic(Row, Name, [A[Name] for A in Measured])
    Statistic(Row, "DeniedUs", [A["BracketUs"] for A in Measured if A["Forced"]])


def Frames(Root, Row, Text):
    Period = Adapter(Row, Text)
    Row["ColdWall"] = float(re.search(r"wallMs=([\d.]+)", Text)[1])
    Row["MeshBytes"] = int(re.search(r"logicalBytes=(\d+)", Text)[1])
    Row["Cells"] = int(re.search(r"cells=(\d+)", Text)[1])
    Factor = {"flat": 1, "volume": 8, "mixed": 9}[Row["Scene"]]
    Check(Row["Cells"] == Factor * (Row["Columns"] * Row["Side"]) ** 2, "wrong occupancy")
    with (Root / "Frames.csv").open() as File:
        All = [{Key: float(Value) for Key, Value in Frame.items()} for Frame in csv.DictReader(File)]
    Warm, N = (2, 4) if Row["Mode"] == "probe" else (128, Row["Cycles"] * 128)
    Check([V["Frame"] for V in All] == list(range(-Warm, N)), "warmup, order or frame count")
    Check(f"[Grid:Completed] frames={N} " in Text, "missing completion")
    Stamps = Row["Timing"] == "stamps"
    if "Trial" in Row:
        Calibration(Root, Row, Text, All, Warm)
    for V in All:
        Check(all(math.isfinite(Value) for Value in V.values()), "nonfinite measurement")
        Check(abs(V["WallMs"] - V["CpuMs"] - V["FenceMs"]) < .000004, "fence accounting")
        Check(abs(V["CpuMs"] - V.get("PreEditMs", 0) - V["EditMs"] - V["PublishMs"] - V["RecordMs"]) < .000004,
              "CPU accounting")
        Check(V["Triangles"] > 0 and V["Draws"] > 0 and V["VisibleLights"] == Row["Lights"], "empty or incomplete draw")
        Check(V["LocalBytes"] > 0 and V["LocalBytes"] < V["BudgetBytes"] * .71, "VRAM reading")
        Check(0 <= V["VariantTriangles"] <= V["Triangles"], "geometry stats")
        Check(Row["Lod"] or not V["VariantDraws"], "unexpected LOD")
        Check((V["Ticks"] > 0 and V["Passes"] > 0) == Stamps and
              abs(V["GpuMs"] - V["Ticks"] * float(Period) / 1e6) < .000001, "timestamp integrity")
        Expected = 0
        if Row["Mode"] in ("burst", "inside", "seam") and V["Frame"] % 8 == 0:
            Expected = (128 if Row["Scene"] == "mixed" else 64) * (1 if V["Frame"] % 16 else -1)
        if Row["Mode"] == "point" and V["Frame"] % 8 == 0:
            Expected = 2 if V["Frame"] % 16 else -2
        Check(V["CellsChanged"] == Expected, "unexpected mining cadence")
        Check(V["Seam"] == bool(Expected and Row["Side"] >= 48 and
              (Row["Mode"] == "seam" or (Row["Mode"] == "burst" and V["Frame"] % 32 < 16))), "page alignment")
    Timed = All[Warm:]
    Row.update(Frames=N, Warm=Warm, Resyncs=sum(int(F["Resync"]) for F in Timed),
               EditFrames=sum(1 for F in Timed if F["CellsChanged"]),
               LocalMiB=max(F["LocalBytes"] for F in All) / 1048576,
               SharedMiB=max(F["NonLocalBytes"] for F in All) / 1048576,
               BudgetMiB=min(F["BudgetBytes"] for F in All) / 1048576)
    for Key in ("WallMs", "CpuMs", "GpuMs", "EditMs", "PublishMs", "RecordMs", "FenceMs", "ProjectMs",
                "TransferMs", "SubmitMs", "LightGridMs", "Triangles", "Draws", "VariantDraws", "UploadBytes"):
        Statistic(Row, Key.removesuffix("Ms"), [F[Key] for F in Timed])
    Wall = [F["WallMs"] for F in Timed]
    Row["Low1"] = 1000 / mean(sorted(Wall, reverse=True)[:math.ceil(N / 100)])
    Row["MeanFps"] = 1000 / mean(Wall)
    for Target in (120, 60, 30):
        Row["Miss" + str(Target)] = sum(1 for V in Wall if V > 1000 / Target)
        Row["GpuMiss" + str(Target)] = sum(1 for F in Timed if F["GpuMs"] > 1000 / Target)
    Row["WorstFrame"] = Wall.index(max(Wall))
    for Prefix, Subset in (
            ("Junction", [F for F in Timed if F["Seam"]]),
            ("Interior", [F for F in Timed if F["CellsChanged"] and not F["Seam"]]),
            ("Clean", [F for F in Timed if not F["CellsChanged"]]),
            ("Close", [F for F in Timed if F["Distance"] < 1.5]),
            ("Distant", [F for F in Timed if F["Distance"] > 3])):
        Row[Prefix + "Frames"] = len(Subset)
        if not Subset:
            continue
        for Key in ("WallMs", "GpuMs", "CpuMs", "EditMs", "PublishMs", "RecordMs", "TransferMs", "SubmitMs",
                    "UploadBytes", "Triangles", "VariantTriangles", "VariantDraws", "Draws"):
            Values = [F[Key] for F in Subset]
            Row[Prefix + Key.removesuffix("Ms") + "50"] = median(Values)
            Row[Prefix + Key.removesuffix("Ms") + "95"] = P(Values, .95)
    if Row["Lod"] and Row["DistantFrames"]:
        Check(Row["DistantVariantDraws95"] > 0, "no variant selection")


def Analyze(Root):
    Result = json.loads((Root / "Result.json").read_bytes())
    Row = Common(Result, json.loads((Root / "Sensors.json").read_bytes()))
    if Row["Status"] != "complete":
        return Row
    Text = (Root / "Test.log").read_text()
    Check("RX 7900 XT" in Text if Row["Card"] == "Amd" else "GTX 1650 SUPER" in Text, "wrong graphics device")
    Check(Result["Exit"] == 0 and "[Grid:Failure]" not in Text, "failed graphics test")
    if Row["Mode"] == "view":
        Pictures(Root, Row, Text)
    elif Row["Mode"] == "restart":
        Adapter(Row, Text)
        with (Root / "Restarts.csv").open() as File:
            Runs = list(csv.DictReader(File))
        Check(len(Runs) == Row["Cycles"] == Text.count("matchedLuid=1"), "missing restart identity")
        Check(all(int(R["Cycle"]) == I and int(R["Edits"]) == 16 and int(R["Frames"]) == 128 and
                  int(R["Uploaded"]) > 0 and float(R["Wall95"]) < 100 and float(R["WallMax"]) < 500
                  for I, R in enumerate(Runs, 1)), "bad restart trace")
        Row.update(Frames=len(Runs)*128, Edits=len(Runs)*16, EndPrivate=int(Runs[-1]["EndPrivate"]),
                   EndLocal=int(Runs[-1]["EndLocal"]))
    elif Row["Mode"] in ("soak", "endurance"):
        Soak(Root, Row, Text)
        if Row["Mode"] == "endurance":
            with (Root / "Cumulative.csv").open() as File:
                Totals = list(csv.DictReader(File))
            Check(len(Totals) == Row["Cycles"] and Row["ActiveSeconds"] >= 60 * Row["Cycles"] and
                  int(Totals[-1]["Frames"]) == Row["Frames"] and
                  abs(float(Totals[-1]["ActiveSeconds"]) - Row["ActiveSeconds"]) < .001, "endurance duration")
            Row.update({"Total"+K: float(V) for K, V in Totals[-1].items()})
    else:
        Frames(Root, Row, Text)
    return Row


if __name__ == "__main__":
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument("Output", type=Path)
    Parser.add_argument("Folders", nargs="+", type=Path)
    Args = Parser.parse_args()
    Records = []
    for Folder in Args.Folders:
        for File in sorted(Folder.glob("*/Result.json")):
            try:
                Records.append(Analyze(File.parent))
            except Exception as Error:
                raise RuntimeError(f"{File}: {Error}") from Error
    Check(Records, "no results")
    Check(len({R["Kit"] for R in Records}) == 1, "mixed benchmark kits")
    Fields = dict.fromkeys(Key for Record in Records for Key in Record)
    with Args.Output.open("x", newline="") as Out:
        Table = csv.DictWriter(Out, fieldnames=Fields)
        Table.writeheader()
        for Record in Records:
            Table.writerow({K: round(V, 6) if isinstance(V, float) else V for K, V in Record.items()})
    print(f"[Grid:Evidence] records={len(Records)} stopped={sum(R['Status'] != 'complete' for R in Records)} "
          f"frames={sum(R.get('Frames', 0) for R in Records)} images={sum(R.get('Readbacks', 0) for R in Records)}")
