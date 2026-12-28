---
status: validation
owner: networking
date: 2026-12-28
source_base: 054834e61996dc02bcf41bd7ba4fb26f761fc279
---

# GameSession incremental preparation after catalog refresh

## Finding and change

The [catalog refresh investigation](GameSessionCatalogRefresh.md) left
`IncrementalPreparation` at 8.8–9.1 ms exclusive Step time per 120 bulk or
mixed ticks. An isolated diagnostic build split large incremental calls into
journal read, oversized-Name preflight, and operation selection. Across 240
calls of 128 records each, those regions took 0.714, 6.728 and 6.905 ms
respectively. These spans cover bulk and mixed together, and the latter two
exclude the encoder and other incremental work. None of the 240 preflight
calls proved an oversized Name batch. The diagnostic source was removed from
the candidate and is not part of this change.

The [coordinator](../../src/network/ReplicationCoordinator.cpp) now computes
an upper bound on possible selected Name bytes for an all-Name read of at most
256 records. For each record the bound uses the larger of its journal value
and the current catalog value when Name coalescing could select that value.
If even that bound fits the frame limit, the existing oversized-Name proof
cannot succeed, so the full proof is skipped. Mixed records, larger reads and
potentially oversized Names use the original proof. The bounded encoder and
retry, validation, admission and journal accounting remain unchanged.

The focused [replication test](../../tests/ReplicationTests.cpp) adds 4,097
renames followed by an Attribute change and another rename. It compares the
final prepared publication to the uncached path, checks the final Attribute
and Name, and retains the earlier immutable revision. The existing mixed
rename plus Attribute test also passes. The Name byte preflight A/B fixture
in `ReplicationRelevanceTests` exercises oversized Names, malformed selected
values, retry counts and error precedence; it passed without assertion
changes.

## Remote method and results

The baseline was PR #52 tip `054834e61`; the optimized source and test Git
blob hashes were verified against the remote copies. Task-owned Docker volumes
used the same Ubuntu 24.04 / Clang 19 cached build, with no network and 3–4 CPU
and 8–10 GiB limits. The worker load check found only two idle service
containers. No code was compiled on the controlling PC. Seven alternating
baseline/optimized runs used the ordinary, untraced six-mode graph fixture.
Every run completed 720 rows without assertion failures. Times below are
medians of each run's 120-tick Step total:

| Mode | #52 baseline | Optimized | Change |
| --- | ---: | ---: | ---: |
| Bulk | 23.119 ms | 20.026 ms | 13.4% lower |
| Mixed | 23.773 ms | 20.236 ms | 14.9% lower |

One separate diagnostic trace shows incremental exclusive time falling from
8.839 to 5.488 ms in bulk and from 9.060 to 5.594 ms in mixed. The scalar-new
counter recorded 103,060 to 72,340 calls and 16,309,360 to 15,080,560
requested bytes in that phase per mode. The counter omits other allocators
and retained memory. Both builds had 41 paired callbacks and zero final
journal lag per mode. Detailed traces are used for attribution, not timing.

The optimized replication, replication relevance, and full GameSession tests
passed. A paced 32-peer Package100 differential passed baseline, load, evict
and reload with `phaseHealthy=1` and `serviceHealthy=1`. Each phase matched
the #52 baseline's 12-tick worst Character/root progress gap, four-tick
planning gap, convergence tick maximum, 100 event acknowledgments and zero
final journal backlog. This is a progress check under a different workload,
not evidence of a 32-peer throughput gain.

Generated logs are retained only on the worker at
`C:\Sandbox\Codex\Artifacts\GameSessionIncrementalPrep`, including
`Profile-BuildRun.log`, `Paired-{Baseline,Optimized}-{1..7}.log`,
`Optimized-Relevance.log`, `Optimized-GameSession-Full.log`,
`Optimized-Detail-1.json` and `Optimized-Paced32-1.log`. One optimized bulk
trial had a noisy 0.470 ms p99; it remains in the evidence. The first pass
did not measure other content mixes or long-lived memory effects.

## Combined #51, #52 and #53 validation

A follow-up used the same opt-in [GameSession graph fixture](../../tests/GameSessionTests.cpp)
on three isolated remote volumes. All three builds used the identical fixture
blob `2900b2ec69401e5ff9f78fb385a350a3fcfc0001`. Coordinator blobs were
`d5ccfc885` (#51), `384b65dc3` (#52) and `42bae9a07` (#53), verified from
each volume against Git. The fixture's original names pattern was preserved;
new `--replica-graph-attributes` and `--replica-graph-mixed-properties` modes
change the same 128 RemoteEvents per bulk/mixed tick. The former changes an
Attribute on every event. The latter alternates Name and Attribute changes
across events; its `property` mode changes an Attribute. Steady, churn and
movement remain non-rename controls. Existing readiness, movement, callback
and session-health assertions still run.

Nine ordinary, untraced trials per source and pattern ran in rotating source
order. Three additional scalar-new trials per source and pattern used the
allocation-enabled executable. All 108 invocations passed, each with 720
complete graph rows, zero encode retries and zero post-service journal lag.
The table gives median 120-tick Step total / median within-trial Step p95 in
milliseconds. Allocation counts cover the fixture's full `Advance` window,
which includes more than server Step; they are median scalar-new calls across
three trials and are not retained-memory measurements.

| Edits / mode | #51 total / p95 | #52 total / p95 | #53 total / p95 | Scalar-new #51 / #52 / #53 |
| --- | ---: | ---: | ---: | ---: |
| Names / bulk | 27.116 / 0.2557 | 23.506 / 0.2211 | 19.698 / 0.1853 | 825,104 / 825,104 / 794,384 |
| Names / mixed movement | 27.706 / 0.2580 | 24.579 / 0.2272 | 20.736 / 0.1949 | 825,623 / 825,623 / 794,903 |
| Attributes / bulk | 44.587 / 0.4027 | 44.835 / 0.4120 | 44.395 / 0.4053 | 2,501,420 / 2,501,420 / 2,501,420 |
| Attributes / mixed movement | 46.418 / 0.4171 | 46.273 / 0.4174 | 45.536 / 0.4030 | 2,501,939 / 2,501,939 / 2,501,939 |
| Half Names, half Attributes / bulk | 34.106 / 0.3156 | 33.108 / 0.3091 | 32.324 / 0.2999 | 1,652,780 / 1,652,780 / 1,652,780 |
| Half Names, half Attributes / mixed movement | 35.394 / 0.3180 | 33.408 / 0.3100 | 33.796 / 0.3110 | 1,653,299 / 1,653,299 / 1,653,299 |

The cumulative #51-to-#53 reduction in median Step total is 27.4% for Names
bulk and 25.2% for Names plus movement; #53 won all nine paired trials in
both. Half-Name, half-Attribute totals improved by about 5% versus #51 and
won eight of nine paired trials in each bulk/movement mode. Attribute-only
results were effectively flat: #53 won three of nine bulk and five of nine
movement trials. Steady, churn and movement controls changed by at most
tenths of a millisecond per 120 ticks, without a consistent direction. The
half-mixed #52-to-#53 difference is within trial noise, consistent with the
full preflight remaining active when Attributes occur in the read.

For requested scalar-new bytes over the same `Advance` window, Names bulk
measured 103,964,765 (#51), 104,087,645 (#52) and 102,858,845 (#53).
Attributes bulk measured 224,387,736, 224,510,616 and 224,510,616; half-mixed
bulk measured 166,386,136, 166,509,016 and 166,509,016. Thus the #53
allocation reduction is specific to all-Name reads in this fixture.

The #53 bound was reviewed against mixed changes and bounded reads. It runs
only for at most 256 records containing exclusively native replicated Name
updates. Its sum includes every read record, even ones later filtered by
relevance or transition limits, and takes the larger journal or catalog Name
length wherever coalescing may use the catalog. It therefore cannot
underestimate the selected Name bytes. If the upper bound fits, the old
oversized-Name proof cannot succeed; the existing bounded encoder still
validates values and exact frame size. Other record types and larger reads
take the old proof. The catalog path in #52 also requires a caught-up journal
tail and falls back to full snapshot for a Name plus Attribute change to the
same object. The 4,097-rename regression spans the 4,096-record catalog read
limit, and the existing Name preflight A/B fixture covers oversized,
malformed and mixed selected values without weakened assertions.

The worker retains all ordinary and allocation logs, `GraphPatterns.patch`
and `CombinedSummary.csv` in
`C:\Sandbox\Codex\Artifacts\GameSessionCombinedValidation`. SHA-256 of the
patch is `7B15294FEE4A85E2C07B05A0ABBA1F2553068E540611F4573C4B65AB1E3201BA`;
SHA-256 of the summary is
`D38CE27A232441863B6BFA89D09DC76C20987477EBC9E400244829D8BBAC20EC`.
The next justified performance question is Attribute-heavy catalog capture
and incremental selection, which dominate the non-rename workload. This
validation does not establish a safe optimization there or measure long-lived
retained memory.
