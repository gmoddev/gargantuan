---
status: validation
owner: networking
date: 2026-12-28
source_base: 6178a0769cd072c5786be7a3e2668cff8c8cf7d8
---

# Attribute-heavy catalog refresh

## Finding and change

The [combined GameSession measurements](GameSessionIncrementalPreparation.md)
identified Attribute-heavy edits as the remaining expensive graph pattern.
On #53, one scalar-new detail run per pattern attributed 30.429 of 43.780 ms
of bulk Step time and 35.881 of 51.404 ms of mixed Step time to exclusive
`CatalogRefresh`, across 120 ticks per mode. `IncrementalPreparation` took
3.185 and 3.877 ms respectively. A temporary, uncommitted profiling build
split large-batch catalog work into journal read, scan, publication capture,
template construction and indexing. Across bulk and mixed Attribute patterns,
capture and template construction used 27.115 and 21.425 ms, versus 6.080 ms
for journal reads and 4.433 ms for indexing. Large-batch incremental reads,
preflight and selection used 1.018, 1.386 and 3.466 ms. These diagnostic
spans exclude small batches and are used only to choose the target.

The [coordinator](../../src/network/ReplicationCoordinator.cpp) now extends
the existing Name-only immutable-publication reuse to a touched object whose
entire journal batch contains only replicated Name and Attribute changes.
At the caught-up journal tail, it copies the previous publication, reads the
current authoritative Name and/or Attribute map, and constructs a new
validated template. New, retired, structural, mixed-schema, and backlogged
objects retain the full snapshot path. The Attribute map is read from the
live object, so the catalog does not rely on a possibly coalesced journal
value. The existing incremental encoder, admission limits and retry logic
are unchanged.

The [replication regression](../../tests/ReplicationTests.cpp) checks an
Attribute update and removal after a mixed Name/Attribute revision. It
compares prepared and uncached peer frames byte-for-byte and checks that
earlier immutable publications keep their original Attribute value. It also
checks the update and removal intents sent to an existing peer. The
existing 4,097-rename plus Attribute boundary and structural differential
tests also passed. Two opt-in detail flags in the [six-mode graph fixture](../../tests/GameSessionTests.cpp)
allow the same Attribute and mixed-property workloads to emit phase and
scalar-new counters without altering the ordinary timing path.

## Remote method and results

The baseline was #53 tip `6178a0769`. Task-owned isolated Docker volumes on
the remote worker used Ubuntu 24.04 / Clang 19, no network, 3 build jobs,
and 3–4 CPU and 8–10 GiB limits. Source and test blob hashes were checked
against the remote candidate; the two idle worker services were the only
other containers before testing. Nothing was compiled on the controlling PC.
Nine alternating baseline/candidate pairs per pattern used the same ordinary,
untraced 720-row graph fixture. All 54 runs passed their fixture assertions.
Times are medians of each trial's 120-tick `serverStepNs` total; p95 is the
median per-trial tick p95. Paired improvement ranges include all nine pairs.

| Pattern and mode | Baseline total | Candidate total | Paired improvement | Tick p95 baseline → candidate |
| --- | ---: | ---: | ---: | ---: |
| Attributes bulk | 43.717 ms | 33.130 ms | 24.4% median, 18.5–27.2%, 9/9 wins | 0.389 → 0.304 ms |
| Attributes mixed | 45.051 ms | 34.477 ms | 21.8% median, 20.0–27.4%, 9/9 wins | 0.403 → 0.312 ms |
| Mixed properties bulk | 32.430 ms | 26.124 ms | 18.7% median, 15.1–22.7%, 9/9 wins | 0.299 → 0.241 ms |
| Mixed properties mixed | 33.829 ms | 27.794 ms | 17.7% median, 13.4–19.8%, 9/9 wins | 0.307 → 0.258 ms |
| Names bulk control | 19.439 ms | 19.957 ms | −2.3% median, −8.5–5.9%, 2/9 wins | 0.182 → 0.186 ms |
| Names mixed control | 20.624 ms | 20.391 ms | −0.7% median, −2.1–9.7%, 4/9 wins | 0.193 → 0.194 ms |

Separate scalar-new detail runs attribute the gain to catalog work. In
Attributes bulk, catalog exclusive time fell from 30.429 to 19.463 ms,
catalog allocations from 583,800 to 337,912, and requested bytes from
43,008,000 to 28,367,872 per 120 ticks. Mixed properties bulk fell from
21.483 to 14.526 ms, 315,000 to 192,056 allocations, and 25,251,840 to
17,931,776 requested bytes. Incremental exclusive time stayed near 3.2 ms
for Attributes bulk. Name control allocation counts were identical. These
traced timings are attribution evidence, not the timing comparison above;
scalar-new excludes custom allocators and retained memory.

The candidate's full replication, relevance and GameSession test binaries
passed. A matched, paced 32-peer Package100 content differential passed
baseline, load, evict and reload on both versions, with `phaseHealthy=1`,
`serviceHealthy=1`, 100 event acknowledgments, no final journal backlog,
12-tick maximum Character/root progress gap and four-tick maximum planning
service gap in every phase. Content load tick p95 was 1.48405 ms baseline
and 1.48485 ms candidate; reload was 1.52126 and 1.57681 ms. One content
run per version is a progress regression check, not a throughput claim.

Generated build and run logs remain only on the worker under
`C:\Sandbox\Codex\Artifacts\GameSessionAttributeRefresh`. The 54 ordinary
logs, detail logs, diagnostic `Profile.patch` and profile logs, focused/full
test logs and matched paced-32 logs are retained there. The first profiling
script attempt failed at PowerShell stderr handling; the successful rerun
produced the figures above. No diagnostic source was included in the diff.

## Limits and next priority

The benchmark changes 128 RemoteEvents on each bulk/mixed tick and does not
measure a long-lived Attribute map with many keys, custom allocator totals,
or retained memory. The Name-only control shows no supported gain. The next
profiling target is the remaining `CatalogRefresh` template and index work
under larger Attribute maps, with a matched correctness fixture before any
further change.
