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
    Label, Scene, Mode, Width, Side, Lod, Cycles, Timing, Columns, Lights = Result["Args"]
    Row = dict(Label=Label, Card=Result["Device"], Kit=Result["KitHash"], Scene=Scene, Mode=Mode,
               Width=Width, Height=Width * 9 // 16, Side=Side, Lod=Lod, Cycles=Cycles, Timing=Timing,
               Columns=Columns, Lights=Lights, Status=Result["Status"], Started=Result["Started"],
               Seconds=Result["Seconds"], Error=Result.get("Error", ""))
    for Field in ("Edge", "Hot", "VramTemp", "Busy", "Power", "Clock", "UsedMiB", "OtherGpu", "OwnGpu", "SystemCopy"):
        Values = [Item[Field] for Item in Samples if Item.get(Field) is not None]
        if Values:
            Row[Field + "Max"] = max(Values)
    Row["Sensors"] = len(Samples)
    Row["HostFreeMin"] = min(Item["HostFreeMiB"] for Item in Samples if "HostFreeMiB" in Item)
    return Row


def Pictures(Root, Row, Text):
    Expected = ["Near", "Far", "PixelCut", "BothCut", "Replaced", "Returned"]
    Controls = re.findall(r"frame=(\w+) variants=(\d+) differentChannels=0 maxDelta=0", Text)
    Check([Name for Name, _ in Controls] == Expected, "incomplete readback checks")
    Check(all((int(Count) > 0) == (0 < I < 5) for I, (_, Count) in enumerate(Controls)), "wrong LOD tier")
    Width, Height = Row["Width"], Row["Height"]
    Header = f"P6\n{Width} {Height}\n255\n".encode()
    for Name in Expected:
        Data = (Root / (Name + ".ppm")).read_bytes()
        Check(Data.startswith(Header) and len(Data) == len(Header) + Width * Height * 3, "bad RGB extent")
        Row[Name] = hashlib.sha256(Data).hexdigest()
    Check(Row["Near"] == Row["Returned"] and Row["Far"] == Row["Replaced"], "restoration mismatch")
    Check(len({Row["Near"], Row["Far"], Row["PixelCut"], Row["BothCut"]}) == 4, "missing edit or camera change")
    Row["Readbacks"] = len(Expected)


def Frames(Root, Row, Text):
    Identity = re.search(r"vendor=(\d+) device=(\d+) type=2 driver=(\d+) api=(\d+) family=(\d+) bits=(\d+) "
                         r"periodNs=([\d.]+) dedicated=(\d+) matchedLuid=1", Text)
    Check(Identity, "missing hardware identity")
    Vendor, Device, Driver, Api, Family, Bits, Period, Physical = Identity.groups()
    Check(int(Vendor) == (0x1002 if Row["Card"] == "Amd" else 0x10de), "wrong vendor")
    Row.update(Vendor=Vendor, Device=Device, Driver=Driver, Api=Api, Family=Family, ValidBits=Bits, TickNs=Period,
               DedicatedBytes=Physical)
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
    for V in All:
        Check(all(math.isfinite(Value) for Value in V.values()), "nonfinite measurement")
        Check(abs(V["WallMs"] - V["CpuMs"] - V["FenceMs"]) < .000004, "fence accounting")
        Check(abs(V["CpuMs"] - V["EditMs"] - V["PublishMs"] - V["RecordMs"]) < .000004, "CPU accounting")
        Check(V["Triangles"] > 0 and V["Draws"] > 0 and V["VisibleLights"] == Row["Lights"], "empty or incomplete draw")
        Check(V["LocalBytes"] > 0 and V["LocalBytes"] < V["BudgetBytes"] * .71, "VRAM reading")
        Check(0 <= V["VariantTriangles"] <= V["Triangles"], "geometry stats")
        Check(Row["Lod"] or not V["VariantDraws"], "unexpected LOD")
        Check((V["Ticks"] > 0 and V["Passes"] > 0) == Stamps and
              abs(V["GpuMs"] - V["Ticks"] * float(Period) / 1e6) < .000001, "timestamp integrity")
        Expected = 0
        if Row["Mode"] in ("burst", "inside", "seam") and V["Frame"] % 8 == 0:
            Expected = (128 if Row["Scene"] == "mixed" else 64) * (1 if V["Frame"] % 16 else -1)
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
