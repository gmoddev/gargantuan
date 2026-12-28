#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Validate the frozen inventory and run one isolated process per selected case."""

import argparse
import collections
import concurrent.futures
import csv
import datetime
import hashlib
import json
import os
import pathlib
import platform
import re
import subprocess
import sys
import tempfile
import time

Here = pathlib.Path(__file__).resolve().parent
Root = Here.parents[1]
Columns = ("ID", "Group", "Trial", "Result", "Exit", "Milliseconds", "Evidence")
Quotas = dict(Lifecycle=60, Multiplayer=60, Physics=45, Persistence=40, Scheduling=40,
              Terrain=35, GuiInput=30, Lifetime=30, Interaction=40, Extreme=20)


def Digest(Path):
    Hash = hashlib.sha256()
    with Path.open("rb") as Stream:
        for Chunk in iter(lambda: Stream.read(1024 * 1024), b""):
            Hash.update(Chunk)
    return Hash.hexdigest()


def Inventory():
    for Name in ("Plan.tsv", "Sources.md"):
        Record = Digest(Here / Name).upper() + "  " + Name
        if Record not in (Here / "Freeze.txt").read_text(encoding="utf-8").splitlines():
            raise ValueError("Frozen input changed " + Name)
    with (Here / "Plan.tsv").open(newline="", encoding="utf-8-sig") as Data:
        Rows = list(csv.DictReader(Data, delimiter="\t"))
    if [Row["ID"] for Row in Rows] != [f"{N:03}" for N in range(1, 401)]:
        raise ValueError("Expected exactly the original 400 IDs in order")
    if collections.Counter(Row["Group"] for Row in Rows) != Quotas:
        raise ValueError("Group totals changed")
    Bodies = {}
    for Group in Quotas:
        Text = (Here / (Group + ".luau")).read_text(encoding="utf-8")
        Parts = re.split(r"^-- @(\d{3})\n", Text, flags=re.MULTILINE)
        if Parts[1::2] != [R["ID"] for R in Rows if R["Group"] == Group]:
            raise ValueError("Missing, duplicated or misplaced ID in " + Group)
        for ID, Body in zip(Parts[1::2], Parts[2::2]):
            Normal = " ".join(Line.strip() for Line in Body.splitlines()
                              if Line.strip() and not Line.lstrip().startswith("--"))
            if not Normal or Normal in Bodies:
                raise ValueError(f"Empty or repeated case {ID} {Bodies.get(Normal, '')}")
            Bodies[Normal] = ID
            Spec = Rows[int(ID) - 1]
            Seed = re.search(r"Seed (\d+)", Spec["Exercise"])
            if Seed and f"Sequence({Seed[1]})" not in Body:
                raise ValueError("Missing frozen seed in " + ID)
    return Rows


def Select(Rows, Expression):
    Chosen = set()
    for Term in Expression.split(","):
        if Term == "all" or Term in Quotas:
            Chosen.update(R["ID"] for R in Rows if Term in ("all", R["Group"]))
        else:
            Span = re.fullmatch(r"(\d{1,3})(?:-(\d{1,3}))?", Term)
            if not Span:
                raise ValueError("Unknown case selection " + Term)
            Start, End = int(Span[1]), int(Span[2] or Span[1])
            if not 1 <= Start <= End <= 400:
                raise ValueError("Bad range " + Term)
            Chosen.update(f"{N:03}" for N in range(Start, End + 1))
    return [R for R in Rows if R["ID"] in Chosen]


def Trial(Args, Row, Index):
    ID, Group = Row["ID"], Row["Group"]
    Log = Args.Output / f"{ID}-{Index}.log"
    Start = time.monotonic()
    WithId = lambda Tag: f"[Edge:{Tag}] {ID} "
    Code, Result, Reason = "", "BLOCKED", "missing result"
    with tempfile.TemporaryDirectory(prefix=f"edge-{ID}-") as Temp:
        Env = dict(os.environ, TMPDIR=Temp, TMP=Temp, TEMP=Temp,
                   SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy")
        with Log.open("wb") as Sink:
            try:
                Command = [str(Args.Binary), ID]
                if Args.Repro:
                    Command.append("--repro")
                Code = subprocess.run(Command, cwd=Root, env=Env, stdin=subprocess.DEVNULL,
                                      stdout=Sink, stderr=subprocess.STDOUT, timeout=Args.Timeout).returncode
            except subprocess.TimeoutExpired:
                Reason = f"timeout after {Args.Timeout}s"
            except OSError as Problem:
                Reason = str(Problem)
    Lines = Log.read_text(encoding="utf-8", errors="replace").splitlines()
    if Code != "":
        Begun = Lines.count(WithId("Begin") + Group) == 1
        Passes = [Line for Line in Lines if Line.startswith(WithId("Pass"))]
        Failures = [Line for Line in Lines if Line.startswith(WithId("Fail"))]
        Safety = [Line for Line in Lines if re.search(r"ERROR: (?:Address|Leak)Sanitizer:|: runtime error: ", Line)]
        if not Begun:
            Reason = "startup failure " + " ".join(Lines[-3:])
        elif Safety:
            Result, Reason = "FAIL", "sanitizer " + Safety[0]
        elif Code == 0 and len(Passes) == 1 and not Failures and re.search(r"\bchecks=[1-9]\d*", Passes[0]):
            Result, Reason = "PASS", Passes[0][len(WithId("Pass")):]
        elif Code != 0:
            Result = "FAIL"
            Reason = Failures[0][len(WithId("Fail")):] if Failures else "abnormal exit " + " ".join(Lines[-3:])
        else:
            Reason = "ambiguous completion marker"
    Elapsed = round(1000 * (time.monotonic() - Start))
    return ID, Group, Index, Result, Code, Elapsed, " ".join(Reason.split())[:1024]


def Main():
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument("--binary", dest="Binary", type=pathlib.Path, help="built gargantuan_edge_cases")
    Parser.add_argument("--output", dest="Output", type=pathlib.Path, help="new results directory")
    Parser.add_argument("--only", dest="Only", default="all", help="group names, IDs or ranges, e.g. 3,42-47,Terrain")
    Parser.add_argument("--repeat", dest="Repeat", type=int, default=1)
    Parser.add_argument("--jobs", dest="Jobs", type=int, default=1)
    Parser.add_argument("--timeout", dest="Timeout", type=int, default=60)
    Parser.add_argument("--inventory", dest="Inventory", action="store_true", help="check plan and case mapping only")
    Parser.add_argument("--repro", dest="Repro", action="store_true", help="run reduced witnesses only")
    Args = Parser.parse_args()
    Rows = Select(Inventory(), Args.Only)
    if Args.Repro:
        Witness = (Here / "Repros.luau").read_text(encoding="utf-8")
        Available = re.findall(r"^-- @(\d{3})$", Witness, flags=re.MULTILINE)
        if len(Available) != len(set(Available)) or not all(1 <= int(ID) <= 400 for ID in Available):
            Parser.error("duplicate or out-of-range witness ID")
        Rows = [Row for Row in Rows if Row["ID"] in Available]
        if not Rows:
            Parser.error("no reduced witnesses for this selection")
    print(f"[Edge:Inventory] {len(Rows)} selected out of 400 verified IDs", flush=True)
    if Args.Inventory:
        return 0
    if not Args.Binary or not Args.Binary.is_file() or not Args.Output:
        Parser.error("supply --binary and --output")
    if min(Args.Repeat, Args.Jobs, Args.Timeout) < 1:
        Parser.error("repeat, jobs and timeout must be positive")
    Args.Binary = Args.Binary.resolve()
    Args.Output.mkdir(parents=True, exist_ok=False)
    Metadata = {
        "UTC": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "Platform": platform.system() + " " + platform.machine(), "Python": platform.python_version(),
        "Reduced": Args.Repro,
        "Arguments": sys.argv[1:], "BinarySHA256": Digest(Args.Binary),
        "Inputs": {P.name: Digest(P) for P in sorted(Here.iterdir())
                   if P.suffix in (".luau", ".cpp", ".hpp", ".py", ".cmake") or P.name == "Plan.tsv"},
    }
    (Args.Output / "Run.json").write_text(json.dumps(Metadata, indent=2) + "\n", encoding="utf-8")
    Totals = collections.Counter()
    Start = time.monotonic()
    with (Args.Output / "Results.tsv").open("w", newline="", encoding="utf-8") as File:
        Writer = csv.writer(File, delimiter="\t", lineterminator="\n")
        Writer.writerow(Columns)
        with concurrent.futures.ThreadPoolExecutor(max_workers=Args.Jobs) as Pool:
            for Index in range(1, Args.Repeat + 1):
                Futures = [Pool.submit(Trial, Args, Row, Index) for Row in Rows]
                for Future in Futures:
                    Record = Future.result()
                    Writer.writerow(Record)
                    File.flush()
                    Result = Record[3]
                    Totals[Result] += 1
                    if Result != "PASS":
                        print(f"[Edge:{Result}] {Record[0]} trial={Index} {Record[-1]}", flush=True)
    print(f"[Edge:Summary] {dict(Totals)} elapsed={time.monotonic() - Start:.3f}s", flush=True)
    return 2 if Totals["BLOCKED"] else int(Totals["FAIL"] != 0)


if __name__ == "__main__":
    sys.exit(Main())
