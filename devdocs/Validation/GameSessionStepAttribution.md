---
status: validation
owner: networking
date: 2026-12-28
source_base: d42d045664b4d719214fd0b0b8b5ac17d3ea4198
source_candidate: ca67ded78ad27eeeea8fb8ef8b0144bfbcb02f79
---

# GameSession Step cost attribution

## Method

This investigation starts at merged main `d42d04566`, independently of the
ownership work in PRs #47 and #48. It uses the existing six-mode
`MeasureReplicaGraph` fixture in [GameSessionTests](../../tests/GameSessionTests.cpp).
Each mode runs 120 simulation ticks after a real authenticated admission. Bulk
renames 128 RemoteEvents per tick; mixed adds owner movement. The opt-in
`--replica-graph-detail` entry point retains that workload and emits each
entered `WorkPhase` with inclusive time, exclusive time, calls, work units, and
allocation counters. The ordinary `--replica-graph` output remains available.

The separate `gargantuan_gameplay_allocation_workload` target enables the
fixture's thread-local scalar `operator new` counter. It measures scalar-new
count and requested bytes on the server capture thread; it is not a complete
process allocator or retained-memory measurement. Phases nest. Exclusive time
may be ranked within one capture; inclusive phases cannot be summed. The
deterministic [trace summarizer](../../tools/perf/AnalyzeGameSessionStep.py)
requires all 720 workload ticks and rejects logs with assertion failures.

The existing [content-scale benchmark](../../tests/GameSessionBenchmark.cpp)
provides a distinct 32-peer check. It has per-peer materialization convergence,
Character publication gaps, root-motion delivery, and gameplay health checks
during local content load, eviction and reload. Its workload is not equivalent
to the one-peer RemoteEvent rename fixture; timings must not be compared as if
they were the same experiment.

The current [networking architecture](../CurrentArchitecture/NetworkSchedulerContract.md)
keeps scheduler admission, flush and transport delivery distinct. The
[replication contract](../CurrentArchitecture/ReplicationFoundation3J.md)
requires pending work to remain pending until accepted admission, and the
[core invariants](../../docs/invariants/Core.md) require bounded queues and
peer-specific progress. This measurement does not alter these contracts.

## Remote evidence

The user authorized an override of the shared worker lease for this campaign.
The other task and its lease record were left intact. Before each measurement
group, the Windows worker's 24 logical CPUs showed 0–6.2% sampled total CPU
use, 14.6–17.7 GiB free memory, and only two idle service containers. No
competing build container was observed. Task containers were limited to three
or four CPUs and 8–10 GiB, with no network. This is an idle-host preflight,
not proof of zero OS scheduling noise during every sample.

The task-owned `codex-gamesession-step-main-clang19-v1` volume copied the
earlier cache read-only and overlaid hash-verified candidate files. The
target's production `GameSession.cpp` and test-access header match main
`d42d04566`; only opt-in test diagnostics and the trace parser differ.
The old CMake registration cache predates PR #46's edge suite, so this is a
targeted GameSession build, not a full main build. The remote image was Ubuntu
24.04, Clang 19.1.1, CMake 3.31.10, image ID
`sha256:4eeae307153445eff9e085c872580bc65ee05b43d80c9561ddd3e9a20d269f2d`.
The three measurement targets built successfully with three Ninja jobs. Two
pre-existing switch-enum warnings arose from `FarmAdmissionEvidence.hpp`.
No code was compiled on the controlling PC.

From `/work/MainBuild` in that image, the measurement commands were:

```sh
./gargantuan_gameplay_allocation_workload --replica-graph-detail
./gargantuan_game_session_tests --replica-graph-detail
./gargantuan_game_session_benchmark --write-content-scale /artifacts/Package50 50
GARGANTUAN_CONTENT_TRACE=1 GARGANTUAN_JOINED_LATENCY=1 \
  ./gargantuan_game_session_benchmark --content-scale 32 /artifacts/Package50 local
GARGANTUAN_JOINED_LATENCY=1 \
  ./gargantuan_game_session_benchmark --content-scale 32 /artifacts/Package50 local
./gargantuan_game_session_benchmark --write-content-scale /artifacts/Package1 1
GARGANTUAN_JOINED_LATENCY=1 \
  ./gargantuan_game_session_benchmark --content-scale 32 /artifacts/Package1 local
```

The task artifact directory is mounted at `/artifacts`. The trace summaries
run `AnalyzeGameSessionStep.py` on each complete graph log.

| Source | Git blob |
| --- | --- |
| `src/network/GameSession.cpp` | `01cfd98675c84f6fcc36d4960b06f4bb09fdb1dc` |
| `src/network/GameSessionTestAccess.hpp` | `9d9c3b296cc26f151187d4cfb2be1fc6bbfe7699` |
| `tests/GameSessionTests.cpp` | `8554c8eb2f98e5426ff3b677d4e77f2898d46aec` |
| `tests/GameSessionBenchmark.cpp` | `647e5f843f16ee1460099bee0981fe13d3d9358a` |
| `tools/perf/AnalyzeGameSessionStep.py` | `89cad64843b963ecaf9958972d1d8730c519997b` |

### One-peer bulk and mixed Step

Five independent allocation-enabled runs and three ordinary runs of
`--replica-graph-detail` completed. All six modes had exactly 120 tick rows
per run, no fixture assertion failure, and no post-service journal lag. Bulk
and mixed each had 41 paired GRPL-to-GCHR callback observations per run.
The table reports the median of trial percentiles, followed by the trial
range. Durations are milliseconds. The single allocation-enabled mixed
trial with 0.546 ms Step p99 was repeated twice; the repeats were 0.284 and
0.280 ms. It is retained as a noisy tail, not discarded or assigned to a
specific competitor.

| Executable / mode | Step p50 median (trial range) | Step p99 median (trial range) |
| --- | ---: | ---: |
| Ordinary / bulk | 0.223 (0.218–0.223) | 0.281 (0.274–0.300) |
| Ordinary / mixed | 0.229 (0.226–0.234) | 0.333 (0.301–0.358) |
| Scalar-new counter / bulk | 0.218 (0.213–0.220) | 0.270 (0.257–0.312) |
| Scalar-new counter / mixed | 0.233 (0.223–0.235) | 0.284 (0.278–0.546) |

Across the five allocation-enabled runs, the share of **exclusive** Step
duration was 47.2–50.3% in `CatalogRefresh`, 30.3–33.0% in
`IncrementalPreparation`, 0.37–0.44% in graph synchronization, 0.18–0.21%
in scheduler flush and 0.08–0.09% in structural acceptance. The two dominant
phases are separate exclusive scopes. `CatalogRefresh` rebuilds changed
templates for the 128 renamed RemoteEvents; `IncrementalPreparation` also
contains catalog work in its inclusive duration. In one representative bulk
trial, total Step time was 26.988 ms across 120 ticks, with exclusive catalog
13.306 ms and exclusive incremental preparation 8.684 ms. Structural encode
was 1.091 ms, Character simulation 1.173 ms, accepted metadata commit
0.780 ms, graph synchronization 0.108 ms, and scheduler flush 0.052 ms.
Unscoped Step exclusive time was 0.740 ms. These are observed costs in this
one-peer fixture, not a universal engine cost ranking.

The scalar-new counter measured exactly 111,482 calls / 18,021,288 requested
bytes in bulk and 111,722 / 18,028,008 in mixed, per 120 Step captures, in
all five runs. Catalog refresh owned 46,200 calls / 7,372,800 bytes in each
mode in the representative run. Inclusive allocation counts overlap nested
scopes and must not be summed. The ordinary binary has no allocation counter.

For the 41 positive paired callbacks per mode, ordinary-run GRPL-to-GCHR
callback delay p50 was 0.550–0.570 ms. Its maximum was 0.634–0.685 ms in
bulk and 0.769–0.776 ms in mixed. Allocation-enabled mixed run two had one
1.179 ms maximum; its two repeats were 0.717 and 0.694 ms. This measures
the interval between those two callbacks within the client Poll, not a
server-to-client network latency or a worst-peer gap.

### 32-peer progress and blocked completion

The existing `--content-scale 32 <package> local` fixture used its generated
50-object package. One traced and two untraced runs each completed the
301-tick baseline and 301-tick load phases. The load result means all 32
peers converged; worst convergence was 6–9 ticks. Each run selected and
committed exactly 3,136 structural transitions, ended with zero journal
backlog and zero Character scheduler rejections, and accepted 86,848–86,854
Character states. The worst peer's observed Character callback gap was 12
simulation ticks and 37.8–39.8 ms wall time. These are separate clocks:
the benchmark advances simulated ticks faster than real time. Remote and
action health checks completed in all three load phases.

All three 50-object invocations then failed the pre-existing root-motion
assertion in eviction. The diagnostic run recorded `acceptedBefore=5720`,
`acceptedAfter=5720`, `rejectedBefore=0`, `rejectedAfter=0`: no new root-motion
commit or rejection during that phase. A smaller one-object package moved the
same failure to reload (`acceptedBefore=6050`, `acceptedAfter=6050`, no
rejections). Thus the full four-phase 32-peer qualification is blocked by a
reproducible root-motion progression failure; the completed load-phase
progress and gap measurements remain valid. The cause could be the animation
fixture's long-lived loop or animation behavior. This evidence does not
establish a GameSession defect, and the existing assertion was not weakened.
The failing invocations are separately runnable using the commands above and
their retained package directories.

`ctest -R GameSessionTests` passed 1/1 in 3.74 s and
`ctest -R gargantuan_authenticated_spatial_protocol` passed 1/1 in 0.05 s.
There were eight passing graph invocations, two passing CTests, five failing
content-scale invocations (one traced, two untraced, one exact-counter
diagnostic and one minimized package), and one blocked full four-phase
qualification. The load phases in the first three failed invocations are
measurements, not passing full tests.

Raw outputs, packages and `SHA256SUMS.txt` are retained under
`C:\Sandbox\Codex\Artifacts\GameSessionStepAttribution` on the worker.
The SHA-256 of the checksum manifest is
`ADD0B8FB03D2C59612F72CFA75A171E9AEB635A57DC17C975D107F5A18F81A32`.
The logs and JSON summaries are generated evidence and are excluded from Git.

## Conclusion

Graph synchronization is not the bottleneck in the measured bulk/mixed
workload. The next narrow investigation is template rebuilding in catalog
refresh, followed by the exclusive remainder of incremental preparation.
Inspection found that each of the 128 rename events changes a live template;
there is no demonstrated redundant template rebuild to remove without
changing replication semantics. The 32-peer load does not show scheduler
starvation, while the later animation gate prevents a full four-phase claim.
No production optimization was made from this evidence. A candidate change
would require the same exact workload baseline and tests, plus peer-progress
comparison, before a performance claim.
