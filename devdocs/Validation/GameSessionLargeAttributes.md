---
status: validation
owner: networking
date: 2026-12-28
source_base: 2634a982693953cac76b8e0a6ffabccde3f6d116
---

# Catalog templates with large Attribute maps

## Scope and source contract

The [Attribute refresh follow-up](GameSessionAttributeRefresh.md) measured one
changed Attribute per RemoteEvent. The [Instance Attribute contract](../../docs/src/content/docs/developing/instance-attributes.mdx)
allows 64 keys and 16 KiB aggregate per Instance. This pass measures 16- and
64-key maps, sparse replacement, alternating removal/reinsertion, and half
Name/half Attribute edits. The original one-key graph mode is the control.
The workload changes 128 events per bulk or mixed tick, for 120 ticks in each
of six modes. Values and names stay within the documented bounds. Setup,
mutation, output and client application are outside the reported server Step
timer. The fixture still checks session health, Character movement and a
following callback in bulk modes.

The [coordinator](../../src/network/ReplicationCoordinator.cpp) builds a new
immutable template from the previous validated publication when the caught-up
journal batch changes only Attributes or Name. A diagnostic copy of #54,
used only in an isolated remote profile volume, measured the four larger-map
scenarios. It recorded 29,948–30,972 large-map template constructions per
run, most through the publication-copy path. Durations below are aggregate
diagnostic spans in milliseconds over setup and all six modes; template
construction includes validation and sizing, so its columns must not be
added together.

| Scenario | Prior publication copy | Live Attribute read | Template construction | Full validation within template | Reference index |
| --- | ---: | ---: | ---: | ---: | ---: |
| 16 keys sparse | 16.21 | 38.59 | 233.34 | 225.91 | 3.51 |
| 64 keys sparse | 57.98 | 178.94 | 850.90 | 836.51 | 5.15 |
| 64 keys remove/reinsert | 75.71 | 227.36 | 887.50 | 859.03 | 6.35 |
| 64 keys half Name/Attribute | 74.55 | 89.18 | 863.77 | 840.66 | 5.50 |

[Publish validation](../../src/network/Replication.cpp) traverses
the complete Attribute map through
[attribute collection validation](../../src/runtime/AttributeValidation.cpp),
which measures every encoded value. The index is therefore a small part of
this workload.

The candidate reuses the validation of the prior immutable publication for
Attribute-only revisions. `Instance` owns a private Attribute map, validates
the complete candidate at each admitted mutation, and returns a copy through
`GetAttributeValues`. The candidate still constructs a new template and
computes its retained-size estimate. Name changes continue through full
publication validation because a Name may exceed the protocol string bound.
New, retired, structural and backlogged objects retain the full snapshot and
validation path. Receiver preflight, wire format, encoding and peer admission
are unchanged. The [64-key replication regression](../../tests/ReplicationTests.cpp)
compares prepared and uncached frame bytes after sparse update, removal,
reinsertion, mixed Name/Attribute history and another Attribute update;
it retains each prior immutable publication for comparison.

## Matched remote measurements

The baseline was #54 tip `2634a9826`. An identical opt-in
[GameSession fixture](../../tests/GameSessionTests.cpp) was compiled into
isolated baseline and candidate Ubuntu 24.04 / Clang 19 volumes on the remote
worker, with 3 build jobs, 4 CPU / 10 GiB run limits and network disabled.
The fixture blob `43f75fd9b` was byte-matched in both volumes; the candidate
coordinator `0018a83b3` and expanded replication test `d1152f246` were
byte-matched against their task-owned remote source copies. Three rotating
baseline/candidate pairs per scenario used the ordinary executable with
tracing disabled. Every one of the 30 six-mode invocations passed and logged
720 graph rows. Each run checked for competing containers before starting.
The table gives medians of 120-tick Step totals and within-run tick p99, plus
the median of paired percentage improvements. All three pairs improved in
each row.

| Scenario | Mode | Baseline total | Candidate total | Paired gain | Tick p99 baseline → candidate |
| --- | --- | ---: | ---: | ---: | ---: |
| One key control | Bulk | 32.742 ms | 22.823 ms | 30.6% | 0.311 → 0.227 ms |
| One key control | Mixed movement | 34.123 ms | 24.612 ms | 28.4% | 0.375 → 0.243 ms |
| 16 keys sparse | Bulk | 159.373 ms | 44.082 ms | 72.5% | 1.646 → 0.513 ms |
| 16 keys sparse | Mixed movement | 164.405 ms | 52.649 ms | 67.2% | 1.606 → 0.702 ms |
| 64 keys sparse | Bulk | 626.051 ms | 181.218 ms | 70.9% | 6.060 → 1.899 ms |
| 64 keys sparse | Mixed movement | 626.966 ms | 195.656 ms | 69.1% | 6.444 → 2.188 ms |
| 64 keys remove/reinsert | Bulk | 635.669 ms | 195.575 ms | 69.2% | 6.168 → 2.166 ms |
| 64 keys remove/reinsert | Mixed movement | 664.944 ms | 217.108 ms | 67.9% | 6.284 → 2.359 ms |
| 64 keys half Name/Attribute | Bulk | 587.727 ms | 367.616 ms | 37.7% | 5.773 → 3.696 ms |
| 64 keys half Name/Attribute | Mixed movement | 592.874 ms | 389.355 ms | 34.8% | 5.709 → 3.858 ms |

Three additional rotating Name-only control pairs passed. Bulk median
Step totals were 20.054 ms baseline and 20.130 ms candidate; mixed movement
was 21.078 and 20.804 ms. Paired bulk changes ranged from 6.0% slower to
1.1% faster, so there is no supported Name-only timing change. Callback
counts and logical template/index bytes matched.
All 36 ordinary invocations logged 720 complete graph rows, zero encode
retries and zero post-service journal lag; callback counts matched within
each baseline/candidate pair.

The process peak RSS median, measured with Linux `RUSAGE_CHILDREN` in an
external wrapper, was 34,404 → 32,876 KiB in the one-key control,
37,020 → 35,032 KiB with 16 sparse keys, and 44,064 → 42,292 KiB with 64
sparse keys. This is a whole-process high-water mark, not retained heap
attribution. End-of-mode logical template bytes were identical on both
versions: 81,736, 299,359 and 999,055 bytes for those three scenarios.
The reference-index estimate remained 3,720 bytes. Bulk/mixed callback
counts matched within every pair, as did zero final journal lag and zero
encode retries.

Separate scalar-new detail runs count allocation requests inside
`CatalogRefresh`. In 64-key sparse bulk, they fell from 18,723,960 to
2,012,280 calls and from 1,344,430,080 to 274,882,560 requested bytes per
120 ticks. In 16-key sparse bulk, they fell from 4,715,640 to 537,720 calls
and from 341,729,280 to 74,342,400 bytes. The one-key control fell from
337,912 to 76,792 calls and from 28,367,872 to 11,656,192 bytes. These
counters also fell in 64-key removal bulk from 18,578,040 to 1,996,920
calls and 1,333,985,280 to 272,793,600 bytes. In half Name/half Attribute
bulk, they fell from 18,232,440 to 9,876,600 calls and 1,277,583,360 to
742,809,600 bytes; Name-edited objects still take full validation. These
counters omit custom allocators and retained memory. Detail-run timings are
attribution evidence only; the untraced pairs above establish timing.

The candidate's full replication, replication relevance and GameSession test
binaries passed remotely. The focused test was rebuilt and rerun after adding
the bounded 3000-byte string case. Two rotating baseline/candidate paced
32-peer Package100 differentials passed baseline, load, evict and reload with
`phaseHealthy=1`, `serviceHealthy=1`, 100 event acknowledgments, zero final
journal backlog, a 12-tick worst Character/root gap and a four-tick worst
planning service gap. Convergence maxima matched at 1/4/2/3 ticks across the
four phases. Load tick p95 was 1.456 → 1.595 ms in the first pair but
1.679 → 1.480 ms in the second; reload similarly reversed from
1.510 → 1.643 to 1.976 → 1.560 ms. This confirms progress under that
content workload but does not establish a content-throughput change.

## Qualification limits and next priority

The fixture uses integer Attributes for timing and one 3000-byte string in
the focused correctness test. It does not model every valid value type, a
multi-hour session or another peer topology. Peak RSS is indicative; exact
heap residency is not measured. The timed workload
includes client work in the same process, but reports the server Step scope
and rotates version order. The next justified target is the two map copies
on Attribute-only catalog refresh (prior publication and live map), after
confirming their remaining cost on the optimized build. The measured
reference-index work does not justify an index refactor.

Worker artifacts are retained under
`C:\Sandbox\Codex\Artifacts\GameSessionLargeAttributes`, including the
baseline/profile build logs, diagnostic instrumentation script, all 30
ordinary logs and their analyzer, detail logs, focused/full test logs and
paced-32 logs. A separate short-lived worker job appeared when the first
allocation trace pass began; that pass was stopped and its logs are excluded
from timing evidence. Later trace and content-repeat passes stopped before
starting when the worker was busy. No code was compiled on the controlling PC.
