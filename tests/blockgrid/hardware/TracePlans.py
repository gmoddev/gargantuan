# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Emit short independent trace groups. Inspect the preceding tier before running a larger one."""
import argparse
import json
from pathlib import Path


def Trace(Tag, Scene="mixed", Mode="burst", Width=1920, Side=64, Lod=1, Cycles=3,
          Timing="stamps", Across=1, Lights=0, Round=1):
    Shape = f"{Side}" if Across == 1 and not Lights else f"C{Across}_P{Lights}"
    Label = f"{Tag}_{Scene}_{Mode}_{Width}_{Shape}_L{Lod}_R{Round}"
    if Timing == "control":
        Label += "_off"
    return [Label, Scene, Mode, Width, Side, Lod, Cycles, Timing, Across, Lights]


def Paired(Round, Arms):
    # Reverse scene order and alternate the first LOD setting between repeats.
    Ordered = list(Arms)
    if not Round % 2:
        Ordered.reverse()
    for Index, Arm in enumerate(Ordered):
        for Lod in ((0, 1) if (Round + Index) % 2 else (1, 0)):
            yield Trace(**Arm, Lod=Lod, Round=Round)


def Plans(Extended):
    yield "Visual", [Trace("View", Mode="view", Width=W, Side=32, Cycles=1) for W in (1920, 2560, 3840)]
    for Round in range(1, 4):
        for Width in (1920, 2560, 3840):
            yield f"Core{Width}R{Round}", Paired(Round, (
                dict(Tag="Core", Scene=Scene, Mode=Mode, Width=Width)
                for Scene in ("flat", "volume", "mixed") for Mode in ("motion", "burst")))
        yield f"DensityR{Round}", Paired(Round, (dict(Tag="Scale", Side=N) for N in (16, 32, 48, 80, 96)))
        yield f"LargeR{Round}", [Trace("Scale", Side=N, Round=Round) for N in (128, 160, 192)]
        yield f"BoundaryR{Round}", [Trace("Edit", Mode=Mode, Side=Side, Round=Round)
                                    for Side in (64, 96, 128) for Mode in ("inside", "seam")]
        yield f"FarR{Round}", Paired(Round, (
            dict(Tag="Far", Mode="far", Width=3840, Scene=Scene, Side=128)
            for Scene in ("flat", "volume", "mixed")))
        yield f"TracingR{Round}", [Trace("Stamp", Mode=Mode, Width=3840, Round=Round, Timing=T)
                                  for Mode in ("motion", "burst") for T in
                                  (("stamps", "control") if Round % 2 else ("control", "stamps"))]
        for Name, Points in (
            ("Lit", [(1, 0), (1, 6), (1, 24), (2, 24), (3, 24), (4, 24), (6, 24), (7, 24), (8, 24)]),
            ("Geo", [(N, 0) for N in (4, 8, 9, 10, 12)]),
            ("Dense", [(N, 0) for N in (14, 15, 16, 17)]),
        ):
            yield f"{Name}R{Round}", [Trace("Wall", Mode="pan", Width=3840, Lod=0, Across=N, Lights=L,
                                           Cycles=2, Round=Round) for N, L in Points]
        yield f"CrowdR{Round}", Paired(Round, (
            dict(Tag="Crowd", Mode=Mode, Width=3840, Across=N, Cycles=2)
            for N in (4, 8) for Mode in ("motion", "burst")))
    # Long continuous sampling is gated separately after short runs of these configurations.
    yield "Hold", [Trace("Hold", Mode="pan", Width=3840, Lod=0, Across=N, Lights=L, Cycles=C)
                    for N, L, C in ((4, 0, 32), (4, 24, 14), (6, 24, 10), (14, 0, 10))]
    yield "HoldEdit", [Trace("Hold", Mode="burst", Width=3840, Lod=L, Cycles=24) for L in (1, 0)]
    yield "HoldBoundary", [Trace("Hold", Mode="pan", Width=3840, Lod=0, Across=N, Lights=L, Cycles=C)
                           for N, L, C in ((2, 24, 16), (9, 0, 16), (15, 0, 9), (16, 0, 9))]

    # RX only, after reviewing host RAM, device memory and previous tiers.
    # The 4 GiB board already crossed both target budgets in the common set.
    if Extended:
        for Round in range(1, 4):
            for Stage, Points in (
                ("Lights", [(N, 24) for N in (10, 12, 14, 15, 16, 17)]),
                ("Across", [(N, L) for N in (18, 19) for L in (0, 24)]),
                ("Detail", [(N, L) for N in (20, 21) for L in (0, 24)]),
                ("Upper", [(N, L) for N in (22, 23) for L in (0, 24)]),
            ):
                yield f"Radeon{Stage}R{Round}", [
                    Trace("Extra", Mode="pan", Width=3840, Lod=0, Cycles=2, Across=N, Lights=L, Round=Round)
                    for N, L in Points]
        yield "RadeonHold", [Trace("Stable", Mode="pan", Width=3840, Lod=0, Across=N, Lights=L, Cycles=C)
                             for N, L, C in ((15, 24, 14), (18, 0, 12), (22, 24, 6))]
        # Check the last sampled walls that passed 1% lows in all three
        # short trials. Repeat the original holds with queries disabled
        # to distinguish tail latency from measurement overhead.
        yield "RadeonMargins", [Trace("Margin", Mode="pan", Width=3840, Lod=0, Across=N, Lights=L, Cycles=C)
                                for N, L, C in ((8, 24, 32), (17, 0, 12), (18, 24, 9))]
        yield "RadeonControl", [
            Trace("Stable", Mode="pan", Width=3840, Lod=0, Across=N, Lights=L, Cycles=C, Timing="control")
            for N, L, C in ((15, 24, 14), (18, 0, 12), (22, 24, 6))]


def MeshPlans():
    # Separate guarded processes for edit-only timings, controls and long residency.
    for Round in range(1, 4):
        yield f"Edit4KR{Round}", Paired(Round, (
            dict(Tag="Mesh", Mode=Mode, Width=3840, Cycles=8)
            for Mode in ("inside", "seam", "motion", "burst")))
        yield f"ControlR{Round}", Paired(Round, (
            *[dict(Tag="Owner", Scene=Scene, Mode="seam", Width=3840)
              for Scene in ("flat", "volume")],
            *[dict(Tag="Screen", Mode=Mode, Width=W)
              for W in (1920, 2560) for Mode in ("inside", "seam")],
            dict(Tag="Dense", Mode="burst", Width=1920, Side=96),
        ))
    yield "Point", [Case for R in (1, 2, 3) for Case in
                    Paired(R, [dict(Tag="Cell", Mode="point", Width=3840, Cycles=8)])]
    yield "Pictures", [Trace("Read", Mode="view", Width=W, Side=S, Lod=L, Cycles=1)
                       for W in (1920, 2560, 3840) for S, L in ((32, 1), (64, 0), (64, 1))]
    yield "Restarts", [Trace("Recovery", Mode="restart", Width=3840, Cycles=16)]
    for Tag, ActiveMinutes in (("EnduranceProbe", 1), ("FourHours", 240)):
        yield Tag, [[Tag, "mixed", "endurance", 3840, 64, 1, ActiveMinutes, "stamps", 1, 0]]
    for Name, Minutes in (("GTX", 36), ("RX", 6)):
        yield Name, [[f"Workload{Name}", "mixed", "soak", 3840, 64, 1, Minutes, "stamps", 1, 0]]


def CalibrationPlans():
    # Each arm uses the same two scenes and its own output folder. Absence,
    # installed-but-disabled, consent, refusal and old ABI use different kits.
    def Case(Name, Trial=None, Mode="burst", N=32, Lod=1, Timing="stamps"):
        Data = [Name, "mixed", Mode, 3840, 64, Lod, N, Timing, 1, 0]
        return Data + [Trial] if Trial else Data

    yield "TiledViews", [["DenseViewFull", "mixed", "view", 1920, 64, 1, 1, "stamps", 4, 0]]
    yield "PageViews", [Case("Default", Mode="view", N=1), Case("Learned", "pages", "view", 1),
                        Case("Compact", "compact", "view", 1)]
    yield "BarePair", [Case("Mixed", N=16), Case("Junction", Mode="seam", N=16),
                       Case("Untraced", N=16, Timing="control"),
                       Case("Plain", Mode="seam", N=16, Timing="control")]
    for Trial in ("fixed", "local", "share", "tight", "pinned", "pages", "revoke"):
        Pair = [Case("Mixed", Trial), Case("Junction", Trial, "seam")]
        yield f"Scene{Trial}A", Pair
        yield f"Scene{Trial}B", Pair[::-1]
    for Trial in ("fixed", "share", "pinned"):
        yield "Untraced" + Trial, [Case("Mixed", Trial, Timing="control"),
                                   Case("Junction", Trial, "seam", Timing="control")]
        if Trial != "pinned":
            yield "Disabled" + Trial, [Case("Mixed", Trial, Lod=0), Case("Junction", Trial, "seam", Lod=0)]
    yield "ProfileTrial", [Case("Cache", "profile")]
    yield "SteadyFixed", [Case("Repeated", "steady-fixed", N=320)]
    yield "SteadyShare", [Case("Repeated", "steady-share", N=320)]
    yield "CutTrial", [Case("Withdraw", "revoke"), Case("NoMargin", "tight"), Case("Opted", "share")]


if __name__ == "__main__":
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument("Output", type=Path)
    Profile = Parser.add_mutually_exclusive_group()
    Profile.add_argument("--radeon-walls", action="store_true", help="Also emit the high-memory RX-only groups")
    Profile.add_argument("--mesh", action="store_true", help="Emit grid edit comparisons and single-process soaks")
    Profile.add_argument("--calibration", action="store_true", help="Emit matched grid calibration arms")
    Args = Parser.parse_args()
    Args.Output.mkdir(parents=True, exist_ok=True)
    Seen = set()
    Groups = CalibrationPlans() if Args.calibration else MeshPlans() if Args.mesh else Plans(Args.radeon_walls)
    for Name, Cases in Groups:
        Cases = list(Cases)
        assert 1 <= len(Cases) <= 24
        for Row in Cases:
            Key = (Name, Row[0]) if Args.calibration else Row[0]
            assert Key not in Seen
            Seen.add(Key)
        with (Args.Output / (Name + ".json")).open("x") as Out:
            json.dump(Cases, Out, indent=1)
    print(f"[Grid:Plans] {len(Seen)} independent cases including matched repeats")
