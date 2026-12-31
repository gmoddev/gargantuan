# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Summarize complete Ember Basin runs. Never pool different kits, paths, or background categories."""
import argparse
import csv
import json
from collections import Counter, defaultdict
from pathlib import Path
from statistics import fmean
from math import ceil, isfinite


def Require(Value, Reason):
    if not Value:
        raise ValueError(Reason)


def Rows(File):
    with File.open(newline="") as Stream:
        return list(csv.DictReader(Stream))


def Stats(Values):
    S = sorted(Values)
    Require(S and all(isfinite(X) for X in S), "nonfinite samples")
    P = lambda Fraction: round(S[ceil(Fraction * len(S)) - 1], 5)
    return dict(Median=P(.5), Mean=round(fmean(S), 5), P95=P(.95), P99=P(.99), Max=P(1))


def Budget(Values):
    S = sorted(Values)
    Worst = S[-ceil(.01 * len(S)):]
    return dict(**Stats(S), Low1=round(1000 / fmean(Worst), 2), Fps=round(1000 / fmean(S), 2),
                Miss60=sum(V > 1000 / 60 for V in S), Miss120=sum(V > 1000 / 120 for V in S))


def Summary(Data):
    def Values(Key):
        return [float(R[Key]) for R in Data]
    Result = dict(Count=len(Data), Service=Budget(Values("ServiceMs")), Completion=Budget(Values("CompletionMs")))
    for Name in ("CpuMs", "GpuMs", "StepMs", "RecordMs", "FenceMs", "StreamMs", "TransferMs", "EditMs", "SubmitMs",
                 "AutoMs", "CopyMs", "HudMs", "MeshApplyMs", "HudBytes", "Triangles", "Variants", "Draws", "VisibleLights", "GridPages", "TerrainPages",
                 "UploadBytes", "CopyBytes", "StreamBytes"):
        Result[Name] = Stats(Values(Name))
    for Name in ("StreamBytes", "UploadBytes", "CopyBytes", "HudBytes", "Load", "Retire", "Submitted", "Committed", "Cells",
                 "Full", "Creates", "Removes", "Updates", "DroppedLights"):
        Result[Name + "Total"] = int(sum(Values(Name)))
    for Name in ("Center", "Ring", "Attachments", "GridPages", "Triangles", "TerrainPages"):
        Result[Name + "Missing"] = Values(Name).count(0)
    Result["Decisions"] = dict(Counter(R["Decision"] for R in Data))
    Result["Budgets"] = dict(Counter("/".join(R[K] for K in ("Page", "Lod", "Batch")) for R in Data))
    for Name in ("LocalBytes", "BudgetBytes", "RssBytes", "PrivateBytes", "NonLocalBytes"):
        Result[Name] = int(max(Values(Name)))
    Result["LocalBudgetMax"] = round(max(int(R["LocalBytes"]) / int(R["BudgetBytes"]) for R in Data), 5)
    return Result


def Read(Folder):
    Info = json.loads((Folder / "Result.json").read_bytes())
    Require(Info["Status"] == "complete" and Info["Exit"] == 0, "stopped trial " + Folder.name)
    Mode = Info["Mode"]
    Data = json.loads((Folder / "Sensors.json").read_bytes())
    Info["Ambient"] = {}
    for Source, Series in (("Before", Info.pop("Preflight")), ("During", Data)):
        Info["Ambient"][Source] = {}
        for Key in ("Busy", "HostBusy", "OtherGpu", "SystemCopy", "OwnGpu", "Edge", "Hot", "VramTemp", "UsedMiB",
                    "Power", "Clock", "HostFreeMiB"):
            Values = [S[Key] for S in Series if S.get(Key) is not None]
            if Values:
                Info["Ambient"][Source][Key] = (min(Values), round(fmean(Values), 3), max(Values))
    if Mode in ("peers", "coop"):
        if Mode == "coop":
            PeerFrames = Rows(Folder / "PeerFrames.csv")
            for Category, Frames in (("Active", [R for R in PeerFrames if int(R["Round"]) <= 18]),
                                     ("Rejoin", [R for R in PeerFrames if int(R["Round"]) > 18])):
                Info[Category] = {K: Stats(float(R[K]) for R in Frames) for K in PeerFrames[0]}
                Info[Category]["Frames"] = len(Frames)
                Info[Category]["Upload"] = sum(int(R["UploadBytes"]) for R in Frames)
                Info[Category]["MissingGeometry"] = sum(int(R["Triangles"]) == 0 for R in Frames)
                for K in ("ServiceMs", "IntervalMs"):
                    Info[Category][K] = Budget(float(R[K]) for R in Frames)
        Receipts = Rows(Folder / "Receipts.csv")
        Expected = {(Wave, Source, Target) for Wave in range(1, 19)
                    for Source in range(4 if Wave <= 16 else 1) for Target in range(4)}
        Observed = {(int(R["Round"]), int(R["From"]), int(R["To"])) for R in Receipts}
        Require(len(Receipts) == len(Expected) and Observed == Expected, "missing or duplicate receipts")
        for R in Receipts:
            Wave = int(R["Round"])
            Kind = "Tree" if Wave == 17 else "Terrain" if Wave == 18 else "Mine" if Wave % 2 else "Place"
            Require(R["Kind"] == Kind and int(R["Sent"]) < int(R["Applied"]) <= int(R["Seen"]),
                    "incorrect receipt kind or order")
        Steps = Rows(Folder / "Session.csv")
        Require([int(R["Tick"]) for R in Steps] == list(range(1, len(Steps) + 1)), "incomplete session")
        Require(Steps[-1]["Ready"] == "4", "replacement did not become ready")
        Info["Ticks"] = len(Steps)
        Info["Server"] = {K: Stats(float(R[K]) for R in Steps)
                          for K in ("ServerMs", "ClientsMs", "HostMs", "QueueBytes")}
        Groups = defaultdict(list)
        for R in Receipts:
            Groups["All"].append(R)
            Groups["Peer" + R["To"]].append(R)
            Groups[R["Kind"]].append(R)
            Groups[R["Kind"] + R["To"]].append(R)
        Info["Peers"] = {}
        for Key, Group in Groups.items():
            Result = {K: Stats(float(R[K]) for R in Group) for K in ("InputMs", "EditMs", "ReplicaMs", "TotalMs")}
            Result["Ticks"] = Stats(int(R["Seen"]) - int(R["Sent"]) for R in Group)
            Result["Count"] = len(Group)
            Info["Peers"][Key] = Result
        Info["Slowest"] = max(Receipts, key=lambda R: float(R["TotalMs"]))
        Replacements = Rows(Folder / "Rejoin.csv")
        Require(len(Replacements) == 4 and {int(R["To"]) for R in Replacements} == set(range(4)) and
                all(int(R["Sent"]) < int(R["Applied"]) <= int(R["Seen"]) and
                    int(R["Round"]) == 19 and R["Kind"] == "Rejoin" for R in Replacements),
                "missing or unordered replacement")
        Info["Replacements"] = {R["To"]: R for R in Replacements}
        return Info, []
    Require(Mode == "benchmark", "select benchmark, peers or coop trials")
    Frames = Rows(Folder / "Frames.csv")
    Require([int(R["Tick"]) for R in Frames] == list(range(-192, 2400)), "incomplete trace")
    Previous = float(Frames[191]["ServiceMs"])
    Frames = Frames[192:]
    Submitted = sum(int(R["Submitted"]) for R in Frames)
    Require(Submitted > 0 and Submitted == sum(int(R["Committed"]) for R in Frames),
            "missing terrain commit")
    for R in Frames:
        Service = float(R["ServiceMs"])
        Gap = float(R["IntervalMs"]) + Service - Previous
        Require(Gap > 0 and Service > 0 and float(R["GpuMs"]) > 0, "clock or timestamp")
        R["CompletionMs"] = round(Gap, 6)
        R["Trial"] = Folder.name
        Previous = Service
    return Info, Frames


def Combine(Data):
    Groups = defaultdict(list)
    for R in Data:
        Groups["Total"].append(R)
        Groups[R["Phase"]].append(R)
        if any(int(R[K]) for K in ("Cells", "Submitted")):
            Groups["Action"].append(R)
        if any(int(R[K]) for K in ("Load", "Retire")):
            Groups["Boundary"].append(R)
        if not any(int(R[K]) for K in ("Load", "Retire", "Cells", "Submitted", "Committed")):
            Groups["Background"].append(R)
        if int(R["Committed"]):
            Groups["Receipt"].append(R)
    return {Key: Summary(Frames) for Key, Frames in Groups.items()}


def Compare(Folders):
    Bins = defaultdict(list)
    Document = {"Runs": {}, "Groups": {}}
    Witness = None
    for Directory in Folders:
        Key = Directory.name
        Require(Key not in Document["Runs"], "duplicate run name")
        Info, Data = Read(Directory)
        Document["Runs"][Key] = Info
        if not Data:
            continue
        Identity = (Info["Kit"], Info["Device"], Info["Background"], Info["Attended"], Info["Width"], Info["Automatic"],
                    "Uncapped" if Info.get("Uncapped") else "Paced")
        Bins[Identity].extend(Data)
        Path = [tuple(R[K] for K in ("Phase", "X", "Y", "Z", "Cells", "Submitted", "Load", "Retire", "StreamBytes"))
                for R in Data]
        if Witness is None:
            Witness = Path
        Require(Witness == Path, "unmatched movement or logical edits")
        Info["Results"] = Combine(Data)
        Info["Worst"] = sorted(Data, key=lambda R: -float(R["ServiceMs"]))[:12]
        Info["LongestGaps"] = sorted(Data, key=lambda R: -R["CompletionMs"])[:12]
    for Identity, Data in Bins.items():
        Label = "-".join(map(str, Identity))
        Document["Groups"][Label] = Combine(Data)
    return Document


if __name__ == "__main__":
    Cli = argparse.ArgumentParser(description=__doc__)
    Cli.add_argument("Output", type=Path)
    Cli.add_argument("Directories", type=Path, nargs="+")
    Args = Cli.parse_args()
    Report = Compare(Args.Directories)
    with Args.Output.open("x") as File:
        json.dump(Report, File, indent=1)
        File.write("\n")
    for Key, Group in Report["Groups"].items():
        print(Key, Group["Total"]["Service"])
