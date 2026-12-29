---
status: validation
owner: networking
date: 2026-12-28
source_base: 9349f06798a3c76016075247e1a43d8e68a4ef52
---

# Catalog refresh during GameSession Step

## Scope and method

The [Step attribution](GameSessionStepAttribution.md) identified catalog refresh
as 47–50% of exclusive Step time in the bulk and mixed fixtures. Each fixture
runs 120 ticks; bulk renames 128 RemoteEvents per tick, and mixed adds owner
movement. RefreshCatalog was capturing every touched live object as a complete
snapshot, including every replicated property, attribute, extension, custom
property and tag. For batches containing only replicated `Name` updates, that
repeated a full snapshot when the immutable publication already held the other
fields.

The candidate copies the last immutable publication and changes its `Name` and
structural revision. It uses that path only for an existing, unretired object
in the same replication scope, with exclusively `Name` changes for that object,
and only after the bounded journal read reaches the current tail. New objects,
mixed structural changes, and backlogged reads retain the full snapshot path.
The journal and peer admission rules are unchanged. The targeted
[replication regression](../../tests/ReplicationTests.cpp) checks coalesced
renames, prior-template immutability, retained attribute and tag data, mixed
rename plus attribute invalidation, encoded equivalence with uncached
publication, and existing-peer progress. The existing seeded structural
differential also passed.

The baseline is reviewed stack tip `9349f0679`; the candidate differs in
`ReplicationCoordinator.cpp` and `ReplicationTests.cpp`. Both ran in separate
task-owned remote Docker volumes from the same cached source/build tree on an
Ubuntu 24.04, Clang 19 worker. The worker had 16.8 GiB free and only two idle
service containers at preflight. Containers had no network and were limited
to 3–4 CPUs and 8–10 GiB. No local compilation occurred. Seven alternating
baseline/candidate runs used ordinary `--replica-graph`, with detailed tracing
disabled. Each emitted all 720 rows and passed workload assertions.

## Results

| 120 tick mode | Baseline median Step total | Candidate median Step total | Change |
| --- | ---: | ---: | ---: |
| Bulk | 27.181 ms | 23.158 ms | 14.8% lower |
| Mixed | 29.011 ms | 24.050 ms | 17.1% lower |

The single diagnostic trace is for attribution, not timing. Bulk catalog
refresh exclusive time fell from 12.994 to 10.122 ms over 260 calls; mixed
fell from 13.147 to 9.973 ms. Captured scalar-new count stayed at 46,200 per
mode, while requested bytes rose from 7,372,800 to 7,495,680 (1.7%). The
copy therefore improves execution time in this fixture but does not reduce
allocation count or requested bytes. The scalar-new counter excludes other
allocators and does not measure retention. Both traces had zero final journal
lag and 41 paired callbacks in each mode.

The paced 32-peer Package100 content differential passed baseline, load,
evict and reload phases with `phaseHealthy=1` and `serviceHealthy=1` on both
builds. In each phase, worst Character/root progress gap was 12 ticks (about
200–201 ms), maximum planning service gap was four ticks, and final journal
backlog was zero. Event acknowledgments and convergence tick maxima matched
baseline by phase. This checks progress under a separate workload; it does
not establish a 32-peer speedup.

Remote artifacts in `C:\Sandbox\Codex\Artifacts\GameSessionCatalogRefresh`
include `Build-Candidate-3.log`, `Candidate-Focused.log`,
`Paired-{Baseline,Candidate}-{1..7}.log`, `{Baseline,Candidate}-Detail-1.json`,
and `{Baseline,Candidate}-Paced32-1.log`. These are generated evidence, not
repository inputs. Host scheduling noise remained visible in some p99 samples;
the median improvement is supported by seven paired repetitions, while the
effect on other content mixes and long-lived memory remains unmeasured.
