---
status: validation
owner: networking
date: 2026-12-28
source_base: 09fb899f19e21b550321436914f2425141139f8f
---

# Attribute map copies in catalog refresh

## Contract and measured cause

The [large Attribute follow-up](GameSessionLargeAttributes.md) retained one
prior-publication map copy and one live-map copy for a caught-up Attribute
revision. The [Attribute contract](../../docs/src/content/docs/developing/instance-attributes.mdx)
allows up to 64 keys and 16 KiB per Instance. A template must own an immutable
complete publication while prepared frames hold its prior revision; the
[3I catalog contract](../CurrentArchitecture/ReplicationFoundation3I.md#ownership-and-lifetime)
does not permit mutation of a published template. The live `Instance` map is
private and its complete candidate is validated at admission.

A diagnostic build of #55 measured copy spans on the remote worker. These are
aggregate milliseconds across setup and six modes, including 120 ticks per
mode. Template construction and index spans are separate; their time is not
added to the copy spans to derive a Step total. The 64-key sparse profile
covered 29,817 caught-up publications.

| Workload | Prior publication copy | Live Attribute copy | Template construction | Reference index |
| --- | ---: | ---: | ---: | ---: |
| One-key Name control | 1.09 | 0 | 4.93 | 2.68 |
| 16-key sparse edit | 10.06 | 24.19 | 6.04 | 3.14 |
| 64-key sparse edit | 59.31 | 187.64 | 16.23 | 5.82 |

The candidate copies unchanged publication fields and inserts the one live
Attribute map directly into the new template. Name-only revisions retain the
previous complete-copy path. Name plus Attribute changes retain full
publication validation; new, structural, retired and backlogged entries retain
their existing snapshot path. No live `Instance` reference, mutable map alias,
wire change or authority path is introduced. The prior template remains
immutable for prepared frames.

## Verification

The [replication regression](../../tests/ReplicationTests.cpp) compares
prepared versus uncached GRPL frame bytes for a 64-key map through sparse
replacement, removal, reinsertion, mixed Name/Attribute history, a bounded
string and a journal read boundary. It retains prior template pointers and
checks their values. A native `WeldConstraint.Part0` reference case checks that
the unchanged property map and its object reference survive an Attribute-only
publication. Existing peer progress is exercised as well. The ordinary
GameSession fixture checks callback progress and session health.

Remote validation uses the Ubuntu 24.04 / Clang 19
`codex-gargantuan-3l-toolchain:clang19-cmake331` image in network-disabled
Docker containers on the worker. Incremental Ninja builds reused each
volume's `/work/MainBuild` and existing dependency state, with two or three
compile jobs. Timed runs were limited to four CPU and 10 GiB. The #55
baseline and candidate use separate isolated volumes. No native code was
compiled on the controlling PC. Worker artifacts are retained under
`C:\Sandbox\Codex\Artifacts\GameSessionAttributeMapCopies`; no task container
remains running.

## Matched timing, allocations and limits

Three rotating pairs of the ordinary untraced six-mode executable completed
for each small-map control. The table gives medians of 120-tick server Step
totals, within-run tick p95, and paired percentage changes. Both versions
logged 720 graph rows per invocation, identical callback counts within each
pair, identical logical template/index bytes, zero encode retries and zero
post-service journal lag. The Name-only control has no consistent change.

| Workload | Mode | #55 Step total | Candidate Step total | Paired change | Tick p95 #55 → candidate |
| --- | --- | ---: | ---: | ---: | ---: |
| One-key Attribute | Bulk | 24.022 ms | 22.903 ms | 4.7% faster, 3/3 pairs | 0.222 → 0.212 ms |
| One-key Attribute | Mixed movement | 25.547 ms | 24.541 ms | 4.1% faster, 3/3 pairs | 0.239 → 0.230 ms |
| 16-key sparse | Bulk | 51.398 ms | 52.347 ms | 1.8% slower, 1/3 faster | 0.582 → 0.600 ms |
| 16-key sparse | Mixed movement | 66.587 ms | 65.325 ms | 11.2% faster, 2/3 pairs | 0.788 → 0.819 ms |
| Name only | Bulk | 20.479 ms | 20.789 ms | 0.0% median, 2/3 faster | 0.191 → 0.197 ms |
| Name only | Mixed movement | 21.305 ms | 21.492 ms | 1.8% faster, 2/3 pairs | 0.196 → 0.204 ms |

The 16-key paired bulk changes ranged from 3.4% slower to 26.3% faster and
mixed-movement changes from 37.7% slower to 12.1% faster. These samples do
not establish a reliable 16-key Step gain. The one-key control's process peak
RSS median was 32,276 → 32,248 KiB; 16-key sparse was 34,464 → 34,620 KiB.
These whole-process high-water marks do not isolate retained catalog memory.

For longer maps, an identical temporary remote-only fixture runs the ordinary
`bulk` mode for 64 ticks, so each comparison contains the same 128 RemoteEvents,
64-key map seeding, sparse mutation pattern, server Step scope and callback
assertion. It is byte-identical in the isolated baseline and candidate volumes
(`fbd52052024f` SHA-256 prefix) and is absent from this review branch. The
ordinary executable has no phase tracing enabled. Three rotating pairs per
scenario completed with no competing container start in any timing window.
All 36 invocations passed, logged exactly 64 graph rows, matched callback
counts within each pair, had zero encode retries and post-service journal lag,
and ended with identical logical template and index sizes.

| Workload | #55 Step total | Candidate Step total | Paired improvement | Tick p95 #55 → candidate | Peak RSS KiB #55 → candidate |
| --- | ---: | ---: | ---: | ---: | ---: |
| One-key Attribute | 11.885 ms | 12.042 ms | 0.8%, 2/3 pairs | 0.209 → 0.222 ms | 30,380 → 30,212 |
| 16-key sparse | 25.597 ms | 20.087 ms | 22.7%, 3/3 pairs | 0.639 → 0.437 ms | 33,220 → 33,044 |
| 64-key sparse | 94.535 ms | 79.302 ms | 14.5%, 3/3 pairs | 1.747 → 1.446 ms | 41,764 → 41,464 |
| 64-key removal/reinsertion | 97.604 ms | 83.769 ms | 14.2%, 3/3 pairs | 1.766 → 1.619 ms | 41,604 → 41,580 |
| 64-key half Name/Attribute | 190.012 ms | 175.780 ms | 7.5%, 3/3 pairs | 3.211 → 2.970 ms | 42,004 → 41,868 |
| Name only | 10.657 ms | 10.044 ms | 6.2%, 2/3 pairs | 0.185 → 0.178 ms | 30,436 → 30,388 |

Paired improvement ranges were 21.5–23.8%, 13.8–19.4%, 11.4–17.8% and
3.3–8.6% for 16-key sparse through half Name/Attribute in table order. The
one-key changes ranged from 4.7% slower to 1.7% faster and Name-only from
1.7% slower to 12.3% faster; the short control does not establish a timing
change in either path. Peak RSS is a whole-process high-water mark and its
small changes are not evidence of exact retained catalog savings. The
64-key sparse and removal runs each retained 999,055 logical template bytes
and a 3,720-byte reference index on both versions; half Name/Attribute
retained 998,982 and 3,720 bytes. A separate clean 120-tick bulk-only sparse
pair measured 198.895 → 155.766 ms Step total and 2.056 → 1.629 ms tick p95;
it is one corroborating pair, not an independent distribution estimate.

A separate scalar-`new` instrumented executable counted `CatalogRefresh`
allocation requests for the same 64-tick bulk workloads. This target is
separate from the untraced timing binary.

| Workload | Allocation calls #55 → candidate | Requested bytes #55 → candidate |
| --- | ---: | ---: |
| One-key Attribute | 40,896 → 32,832 | 6,208,512 → 5,111,808 |
| 16-key sparse | 286,784 → 155,712 | 39,649,280 → 21,823,488 |
| 64-key sparse | 1,073,216 → 548,928 | 146,604,032 → 75,300,864 |
| 64-key removal/reinsertion | 1,065,024 → 544,832 | 145,489,920 → 74,743,808 |
| 64-key half Name/Attribute | 5,267,520 → 5,005,376 | 396,165,120 → 360,513,536 |

The 64-key sparse reduction is exactly 524,288 calls, matching one discarded
64-node map copy for 128 events across 64 ticks. Two baseline sparse traces,
one overlapping an unrelated container, returned the same allocation counts;
the candidate trace was clear. All other detail pairs were clear. These
counters omit custom allocators and retained heap. Instrumented durations
are not ordinary Step timing evidence.

The paced 32-peer Package100 differential passed on the #55 baseline and in
two candidate runs. All four phases (`baseline`, `load`, `evict`, `reload`)
reported `phaseHealthy=1` and `serviceHealthy=1`, 100 event acknowledgments,
zero final journal backlog, 12-tick worst Character/root progress gaps and a
four-tick worst planning service gap. Maximum convergence was 1/3/2/3 ticks
on the candidate's second run and the baseline. The candidate's two runs
overlapped unrelated worker jobs, so their tick p95 values are not used
to claim a content throughput change. Both runs completed `CONTENT_SCALE_OK`
and `CONTENT_DIFFERENTIAL_OK`. The focused replication, replication relevance,
and full GameSession binaries passed on the candidate; the focused replication
binary was rebuilt and rerun after the bounded-journal regression was added.

## Limits and next priority

The timed fixture uses integer Attributes and a single client topology; the
focused regression adds a bounded long string and native object reference.
It does not cover multi-hour heap residency, every valid Attribute value type,
or another hardware platform. Scalar-`new` counters omit custom allocators,
and peak RSS does not attribute retained heap. The 64-tick sparse replacement
fixture touches all 64 keys once; removal/reinsertion alternates over 32 keys.
Both are shorter than a production session. The original
six-mode 16-key timing was noisy despite no competing container starts; its
mixed-movement results therefore remain exploratory. Docker event timestamps
identified unrelated containers overlapping the initial six-mode 64-key
samples and one 120-tick candidate sample. Those logs are retained and
excluded from timing conclusions.

The candidate still takes one owned copy of live Attributes per publication.
Reprofile its remaining copy cost before proposing shared immutable Attribute
storage or a mutation-path change; those would require a wider ownership and
invalidation review. The reference index was only 5.82 ms across the profiled
64-key run and is not a supported optimization priority here. No network wire,
peer ownership, snapshot semantics or public API changed.
