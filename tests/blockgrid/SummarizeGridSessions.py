#!/usr/bin/env python3
# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Turn separate MixedGridSessionTests profile logs into one CSV row per trial."""
import argparse
import csv
import itertools
import math
import sys
from collections import defaultdict
from pathlib import Path


def P95(Values):
    Ordered = sorted(Values)
    return Ordered[math.ceil(.95 * len(Ordered)) - 1] if Ordered else 0


def Summarize(Pathname):
    Rows = defaultdict(list)
    for Line in Pathname.read_text(encoding="utf-8").splitlines():
        if not Line.startswith("[Grid:"):
            continue
        Tag, *Fields = Line.split()
        Data = (Item.split("=", 1) for Item in Fields)
        Rows[Tag[6:-1]].append({K: int(V) if V.isdecimal() else V for K, V in Data})
    Summary, = Rows["Mixed"]
    Frames = Rows["Frame"]
    if [F["i"] for F in Frames] != list(range(120)) or [P["peer"] for P in Rows["Peer"]] != [0, 1, 2]:
        raise ValueError("expected a complete 120-frame, three-peer profile")
    Owners = {"block": [0], "pixel": [1], "mixed": [0, 1]}[Summary["kind"]]
    Edits = [F["i"] for F in Frames if F["edit"]]
    Receipts = Rows["Receipt"]
    if len(Edits) != Summary["edits"] or len(Receipts) != Summary["observations"]:
        raise ValueError("edit or observation count mismatch")

    # A superseded serial still waited until an equal or newer edit became visible.
    Delays, Gaps, Runs = [], [], []
    for Peer in range(3):
        Times = [M["at"] for M in Rows["Motion"] if M["peer"] == Peer]
        if not Times or Times != sorted(Times):
            raise ValueError("missing or unordered motion callbacks")
        Gaps.extend(B - A for A, B in zip(Times, Times[1:]))
        Waits = []
        for Owner in Owners:
            Mask = 1 << (Peer * 2 + Owner)
            Missing = (bool(F["unavailable"] & Mask) for F in Frames)
            Runs.extend(sum(Group) for Gap, Group in itertools.groupby(Missing) if Gap)
            Seen = 0
            for R in Receipts:
                if R["peer"] != Peer or R["owner"] != Owner:
                    continue
                Serial = R["serial"]
                if not Seen < Serial <= len(Edits):
                    raise ValueError("invalid or reordered marker")
                At = Edits[Serial - 1] + R["ticks"]
                Waits.extend(At - Start for Start in Edits[Seen:Serial])
                Seen = Serial
            if Seen != len(Edits):
                raise ValueError(f"peer {Peer} owner {Owner} never reached the last edit")
        Delays.append(Waits)
    AllWaits = list(itertools.chain.from_iterable(Delays))
    Travel = Rows["Travel"][0] if Rows["Travel"] else {}
    return dict(
        Trial=Pathname.name, Kind=Summary["kind"], Heavy=Summary["heavy"],
        Socket=Travel.get("socket"), Fast=Travel.get("fast"), Distance=Travel.get("distance"),
        MissingFrames=sum(bool(F["unavailable"]) for F in Frames), LongestRun=max(Runs, default=0),
        Canceled=sum(P["cancels"] for P in Rows["Peer"]), Markers=len(Receipts), Possible=len(AllWaits),
        CatchUpP95Ticks=P95(AllWaits), WorstPeerP95Ticks=max(map(P95, Delays)),
        MaxCatchUpTicks=max(AllWaits, default=0), MaxCallbackGapMs=max(Gaps, default=0) / 1e6,
        MaxObservedDelayMs=max((R["ns"] for R in Receipts), default=0) / 1e6,
        EditP95Us=P95(F["edit"] for F in Frames if F["edit"]) / 1000,
        StepP95Us=P95(F["server"] for F in Frames) / 1000,
        PublishP95Us=P95(F["extract"] for F in Frames) / 1000,
        ActiveP95Us=P95(F["active"] for F in Frames) / 1000,
        MeshBytes=sum(F["mesh"] for F in Frames), GridBytes=sum(F["grid"] for F in Frames),
        ExceededFrameBudget=sum(F["active"] * 60 > 1_000_000_000 for F in Frames),
    )


if __name__ == "__main__":
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument("Logs", nargs="+", type=Path, help="One standard-output file per --profile run")
    Results = []
    for Log in Parser.parse_args().Logs:
        try:
            Results.append(Summarize(Log))
        except (KeyError, OSError, TypeError, ValueError) as Error:
            Parser.error(f"{Log} {Error}")
    Output = csv.DictWriter(sys.stdout, fieldnames=Results[0].keys(), lineterminator="\n")
    Output.writeheader()
    Output.writerows(Results)
