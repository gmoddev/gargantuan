---
status: validation
owner: networking
date: 2026-12-28
source_base: d42d045664b4d719214fd0b0b8b5ac17d3ea4198
---

# Content-scale root-motion phase regression

## Finding and contract

The 32-peer content-scale benchmark on clean merged main failed its existing
root-motion commit assertion during eviction. The earlier [Step attribution
PR](https://github.com/gmoddev/gargantuan/pull/49) retained five failing
invocations: three 50-object runs, one counter diagnostic, and a one-object
minimization. This follow-up reproduced the 50-object failure with the exact
main `tests/GameSessionBenchmark.cpp` blob `bc6c576bdf37635dca34bb28c804b62ee4db1b55`.

The fixture creates ten `BeaconLunge` tracks once before its measured phases.
The source [sample asset](../../samples/FirstCompleteGame/assets/animated-beacon.gltf)
has root key times 0, 1, 2 seconds and translations (0,0,0), (2,0,0),
(2,0,0), decoded from its glTF buffer accessors 6 and 9. The second second
is an authored hold. `AnimationTrack::Play()` restarts logical time at zero;
the [root-motion contract](../CurrentArchitecture/AnimationFoundation3RootMotion.md)
allows a looped track to preserve its authored motion and hold. The
[runtime](../../src/animation/AnimationRuntime.cpp) submits a request only
when the sampled interval has motion. There is no contract for a nonzero
commit during every arbitrary wall-time segment of this clip.

The diagnostic run found the first four-tick commit stall at benchmark tick
610, with the first track at time 1.00861 seconds, all ten root-motion
Animators still required, 5,950 cumulative animation requests and zero
request drops. A separate diagnostic run ended eviction with the first track
still playing, looped and root-enabled at time 1.496032 seconds, with ten
required Animators and zero new commit or rejection during that phase.
These observations match the authored hold; they do not establish an engine
defect. The fixture had coupled the phase's commit assertion to elapsed wall
time from earlier phases.

## Bounded correction

At each `RunPhase` entry, the benchmark now calls `Play()` on its ten retained
tracks before measuring. Each phase therefore starts on the clip's authored
motion section. It still uses actual Animator extraction, Character admission,
spatial projection and GCHR publication. The original requirements for a
nonzero root-state count, spatial crossing, an increased accepted root-motion
count, and no new rejection remain. The failure message now includes phase
and before/after counters. No production code, asset, protocol, or public API
changed. The regression is the benchmark's own four-phase 32-peer path, which
failed before the correction and passed afterward without removing a gate.

This is a benchmark setup correction for the measured 32-peer phases. It does
not prove behavior for an arbitrarily long phase or other animation clips.
The asset's hold remains available to gameplay and animation tests.

## Remote method and results

The isolated branch started from `d42d04566`, independently of PRs #47–49.
The worker used Ubuntu 24.04 and Clang 19.1.1 in image
`sha256:4eeae307153445eff9e085c872580bc65ee05b43d80c9561ddd3e9a20d269f2d`.
The task-owned volume `codex-content-root-main-clang19-v1` copied the prior
cache and replaced the benchmark with the hash-verified main source, then
the candidate. This was a target-only build from a cached CMake registration,
not a full current-main configure. Builds used three Ninja jobs, at most
three CPUs and 8 GiB; benchmarks used four CPUs and 10 GiB. Preflight host
samples saw 0–12% CPU and at least 16.4 GiB free memory, with only two idle
service containers and no competing build container. The user authorized
bypassing the shared lease; other lease records and jobs were untouched. No
compilation occurred on the controlling PC.

The cached production files were checked by normalizing their CRLF checkout
bytes to Git blob form: `AnimationRuntime.cpp` was `f37a106189ca`,
`AnimationTrack.cpp` `649b4db2450b`, `Engine.cpp` `db9c75424107`,
`EngineSimulation.cpp` `96aaf25a181a`, and `GameSession.cpp` `01cfd98675c8`.
Each matches the corresponding blob at `d42d04566`. The sample glTF blob
matched `07a7feb717e0`; the corrected benchmark blob was `1760e15c8375`.

From `/work/MainBuild`, with the generated package directories mounted under
`/artifacts` and the earlier 50-object package read-only under `/prior`:

```sh
./gargantuan_game_session_benchmark --write-content-scale /artifacts/Package100 100
GARGANTUAN_JOINED_LATENCY=1 ./gargantuan_game_session_benchmark --content-scale 32 /prior/Package50 local
GARGANTUAN_JOINED_LATENCY=1 ./gargantuan_game_session_benchmark --content-scale 32 /artifacts/Package100 local
ctest --output-on-failure -R '^(gargantuan_animation_foundation|GameSessionTests|gargantuan_authenticated_spatial_protocol)$'
```

| Source / fixture | Result | Evidence |
| --- | --- | --- |
| Clean main, 50 objects | Failed eviction root-motion assertion, 1/1 | `Baseline-Main-50.log` |
| Main with diagnostic counters, 50 objects | Failed same assertion, 2/2 | `Diagnostic-50.log`, `Diagnostic2-50.log` |
| Corrected fixture, 50 objects | Four phases passed, 3/3 | `Candidate-50-{1,2,3}.log.gz` |
| Corrected fixture, documented 100-object package | Four phases passed, 3/3 | `Candidate-100-{1,2,3}.log.gz` |
| Corrected fixture, one-object minimization | All four root-motion phase gates passed; final gameplay health failed, 0/1 | `Candidate-1.log.gz` |
| Animation, GameSession and authenticated spatial CTests | Passed, 3/3 | `Focused-CTest.log` |

All corrected 50- and 100-object runs had 301 ticks in each of baseline,
load, eviction and reload. The 100-object runs converged all 32 peers in at
most 11 load ticks. Their worst observed Character and root-motion callback
gap was 12 simulation ticks and 60.205 ms wall time. For the 50-object runs,
load convergence was at most 9 ticks and the worst wall gap was 40.767 ms.
Every phase in all six runs admitted 3,000–3,010 root-motion requests with
the same number of commits, at least ten cell crossings, nonzero GCHR root
states, zero scheduler rejections, zero journal backlog, completed Remotes,
no Remote errors, and no action/event stall. These are simulated local
transport results; tick counts and wall milliseconds are distinct clocks.

The one-object minimization is outside the documented 100/512-object package
entry points. After the root-motion correction, its eviction phase recorded
zero Remote events and the final `actionEventStalled` health flag was one.
That is a separate fixture-size or gameplay-policy question, not a remaining
root-motion failure or evidence of a production GameSession defect. Its
failing log is retained. No assertion was weakened to make it pass.

Generated logs, the 100-object package, build output and `SHA256SUMS.txt` are
retained at `C:\Sandbox\Codex\Artifacts\ContentRootMotion` on the worker.
The SHA-256 of the 19-entry checksum manifest is
`3F716221AF8A96C78AC8F323B5AD8D3E1A37F849879E2B75A2BB94CCCF066DF3`.
Large passing and one-object logs are gzip-compressed there; the clean-main
and diagnostic failures remain plain logs. Current artifact use is 84.8 MiB.

## Disposition

The original five root-motion mismatches are attributable to the fixture's
clip phase, with high confidence from the asset keys, live track state and
before/after comparison. The corrected 32-peer four-phase benchmark passed
six independent runs across two package sizes. The one-object minimization
now exposes a separate gameplay health failure and is not claimed as a full
pass. No engine defect or production fix was established by this campaign.
