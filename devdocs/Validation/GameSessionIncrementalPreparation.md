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
trial had a noisy 0.470 ms p99; it remains in the evidence. Other content
mixes and long-lived memory effects remain unmeasured.
