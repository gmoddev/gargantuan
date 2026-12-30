# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Compare exact guarded grid traces. Never drop outliers, stops or warmup parity checks."""
import argparse
import csv
import json
from collections import defaultdict
from pathlib import Path
from statistics import mean

from AnalyzeHardware import Analyze, Check, Statistic


Parity = ("Frame", "Distance", "CellsChanged", "Seam", "Draws", "Triangles", "DepthTriangles", "VariantDraws",
          "VariantTriangles", "MeshCreates", "MeshRemoves", "VertexUpdates", "Resync", "Passes", "VisibleLights")
Timings = ("WallMs", "CpuMs", "GpuMs", "CopyMs", "EditMs", "PublishMs", "RecordMs", "TransferMs", "SubmitMs",
           "FenceMs", "ProjectMs")
Counts = ("UploadBytes", "CopyBytes", "Copies", "NewVertex", "NewIndex", "NewTransfer", "MeshCreates",
          "MeshRemoves", "VertexUpdates", "Draws", "Triangles", "VariantDraws", "VariantTriangles")


def Load(Root, Expected):
    Result = json.loads((Root / "Result.json").read_bytes())
    Check(Result["Args"] == Expected and Result["Status"] == "complete", f"incomplete or different trace {Root}")
    Row = Analyze(Root)
    if Row["Mode"] == "view":
        return Row, []
    with (Root / "Frames.csv").open() as File:
        Samples = [{K: float(V) for K, V in F.items()} for F in csv.DictReader(File)]
    for F in Samples:
        Check(abs(F["CopyTicks"] * float(Row["TickNs"]) / 1e6 - F["CopyMs"]) < .000001, "copy clock")
        Check(F["UploadBytes"] == F["CopyBytes"] and bool(F["Copies"]) == bool(F["CopyBytes"]),
              "renderer counters and native mesh copies disagree")
    return Row, Samples


def Matched(Dirs, Expected):
    Label = Expected[0]
    Pair = [Load(Root / Label, Expected) for Root in Dirs]
    (A, Left), (B, Right) = Pair
    for Key in ("Card", "Vendor", "Device", "Driver", "Api", "Family", "ValidBits", "TickNs", "Cells", "MeshBytes",
                "Readbacks", "Near", "Far", "PixelCut", "BothCut", "Junction", "Replaced", "Returned",
                "Interior", "InteriorFar", "Placed", "PlacedFar"):
        Check(A.get(Key) == B.get(Key), f"{Label} changed {Key}")
    for X, Y in zip(Left, Right, strict=True):
        for Key in Parity:
            Check(X[Key] == Y[Key], f"{Label} frame {X['Frame']} changed {Key}")
    return Pair


def Summarize(Key, Frames):
    Row = dict(zip(("Card", "Build", "Scene", "Mode", "Width", "Side", "Lod", "Subset"), Key))
    Row["Frames"] = len(Frames)
    for Name in Timings:
        Statistic(Row, Name.removesuffix("Ms"), [F[Name] for F in Frames])
    for Name in Counts:
        Row[Name] = mean(F[Name] for F in Frames)
    for Rate in (30, 60, 120):
        Row["Miss" + str(Rate)] = sum(F["WallMs"] * Rate > 1000 for F in Frames)
    Row["LocalPeak"] = max(F["LocalBytes"] for F in Frames)
    Row["Changed"] = sum(abs(F["CellsChanged"]) for F in Frames)
    return Row


def Compare(Dirs, Plans, Output):
    Seen, Kits, Groups = set(), defaultdict(set), defaultdict(list)
    Images = Frames = Warm = 0
    for Plan in Plans:
        for Expected in json.loads(Plan.read_bytes()):
            Label, Scene, Mode, Width, Side, Lod = Expected[:6]
            Check(Label not in Seen and Mode not in ("soak", "restart", "endurance"), "duplicate or long trace")
            Seen.add(Label)
            Pair = Matched(Dirs, Expected)
            Frames += Pair[0][0].get("Frames", 0)
            Warm += Pair[0][0].get("Warm", 0)
            Images += Pair[0][0].get("Readbacks", 0)
            for Name, (Row, Samples) in zip(("Before", "After"), Pair):
                Kits[Name].add(Row["Kit"])
                Key = (Row["Card"], Name, Scene, Mode, Width, Side, Lod)
                for F in Samples:
                    if F["Frame"] < 0:
                        continue
                    Groups[Key + ("All",)].append(F)
                    if F["CellsChanged"]:
                        Groups[Key + ("Edit",)].append(F)
                        Groups[Key + ("Mine" if F["CellsChanged"] < 0 else "Place",)].append(F)
                    else:
                        Groups[Key + ("Clean",)].append(F)
    Check(Seen and all(len(K) == 1 for K in Kits.values()), "missing or mixed kits within a comparison")
    if Groups:
        Rows = [Summarize(K, V) for K, V in sorted(Groups.items())]
        with Output.open("x", newline="") as Out:
            Table = csv.DictWriter(Out, fieldnames=Rows[0].keys())
            Table.writeheader()
            Table.writerows(Rows)
    print(f"[Grid:Parity] cases={len(Seen)} frames={Frames} warm={Warm} images={Images} "
          f"before={next(iter(Kits['Before']))} after={next(iter(Kits['After']))}")


if __name__ == "__main__":
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument("Before", type=Path)
    Parser.add_argument("After", type=Path)
    Parser.add_argument("Output", type=Path)
    Parser.add_argument("Plans", type=Path, nargs="+")
    Args = Parser.parse_args()
    Compare((Args.Before, Args.After), Args.Plans, Args.Output)
