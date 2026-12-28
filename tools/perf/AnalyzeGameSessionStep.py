"""Summarize complete --replica-graph-detail logs without adding nested durations.

Usage: python tools/perf/AnalyzeGameSessionStep.py Trial1.log [Trial2.log ...]
"""

import json
import math
import pathlib
import sys
from collections import defaultdict


Modes = ("steady", "property", "churn", "bulk", "movement", "mixed")
TicksPerMode = 120


def Fields(Line):
    return dict(Item.split("=", 1) for Item in Line.split()[1:] if "=" in Item)


def Percentile(Values, Fraction):
    Ordered = sorted(Values)
    return Ordered[max(0, math.ceil(Fraction * len(Ordered)) - 1)]


def ReadTrial(Path):
    Rows = defaultdict(dict)
    GraphRows = defaultdict(dict)
    ModeRows = {}
    Capture = None
    Text = Path.read_text(encoding="utf-8")
    if "FAIL:" in Text:
        raise ValueError(f"{Path}: workload assertion failed")
    for Line in Text.splitlines():
        if Line.startswith("[Replication:StepDetail]"):
            Capture = Fields(Line).get("allocationCapture")
        elif Line.startswith("[Replication:StepPhase]"):
            Values = Fields(Line)
            Key = (Values["mode"], int(Values["tick"]))
            Phase = Values["phase"]
            if Phase in Rows[Key]:
                raise ValueError(f"{Path}: duplicate {Key} {Phase}")
            Rows[Key][Phase] = {Name: int(Values[Name]) for Name in
                                ("calls", "ns", "exclusiveNs", "allocations", "allocatedBytes", "units")}
        elif Line.startswith("[Replication:Graph]"):
            Values = Fields(Line)
            Key = (Values["mode"], int(Values["tick"]))
            if Key in GraphRows:
                raise ValueError(f"{Path}: duplicate graph row {Key}")
            GraphRows[Key] = Values
        elif Line.startswith("[Replication:Mode]"):
            Values = Fields(Line)
            ModeRows[Values["mode"]] = Values
    if Capture not in ("scalar-new", "disabled"):
        raise ValueError(f"{Path}: missing allocation capture declaration")
    if len(GraphRows) != len(Modes) * TicksPerMode or len(ModeRows) != len(Modes):
        raise ValueError(f"{Path}: incomplete graph or mode rows")
    Result = {"Path": str(Path), "AllocationCapture": Capture, "Modes": {}}
    for Mode in Modes:
        Keys = [(Mode, Tick) for Tick in range(TicksPerMode)]
        if any(Key not in Rows or "SessionStep" not in Rows[Key] or Key not in GraphRows for Key in Keys):
            raise ValueError(f"{Path}: incomplete {Mode} Step trace")
        Durations = [Rows[Key]["SessionStep"]["ns"] for Key in Keys]
        CallbackDelays = [int(GraphRows[Key]["callbackNs"]) for Key in Keys
                          if int(GraphRows[Key]["callbackNs"]) > 0]
        Totals = defaultdict(lambda: defaultdict(int))
        for Key in Keys:
            for Phase, Values in Rows[Key].items():
                for Name, Value in Values.items():
                    Totals[Phase][Name] += Value
        PhaseTotals = {Phase: dict(Values) for Phase, Values in Totals.items()}
        Ranked = sorted(((Phase, Values["exclusiveNs"]) for Phase, Values in Totals.items()
                         if Phase != "SessionStep"), key=lambda Pair: Pair[1], reverse=True)
        Result["Modes"][Mode] = {
            "StepP50Ns": Percentile(Durations, 0.50),
            "StepP99Ns": Percentile(Durations, 0.99),
            "StepMaxNs": max(Durations),
            "StepTotalNs": sum(Durations),
            "UnscopedStepExclusiveNs": Totals["SessionStep"]["exclusiveNs"],
            "TopExclusivePhases": Ranked[:12],
            "PhaseTotals": PhaseTotals,
            "PairedCallbacks": int(ModeRows[Mode]["paired"]),
            "PairedCallbackTicks": len(CallbackDelays),
            "CallbackP50Ns": Percentile(CallbackDelays, 0.50) if CallbackDelays else None,
            "CallbackP99Ns": Percentile(CallbackDelays, 0.99) if CallbackDelays else None,
            "CallbackMaxNs": max(CallbackDelays, default=None),
            "MaximumJournalLag": max(int(GraphRows[Key]["journalLag"]) for Key in Keys),
        }
    return Result


def Main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    print(json.dumps([ReadTrial(pathlib.Path(Name)) for Name in sys.argv[1:]], indent=2))


if __name__ == "__main__":
    Main()
