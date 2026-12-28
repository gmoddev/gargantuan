---
status: working validation
owner: networking
date: 2026-12-28
source_base: d42d045664b4d719214fd0b0b8b5ac17d3ea4198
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

At 2026-12-28 02:23 UTC, the shared worker reported a valid `worker-heavy`
lease held by another task. Its owner had renewed the lease. The diagnostic
source and parser were downloaded into the task-owned worker workspace and
verified against Git blobs, but no volume copy, build, test, or benchmark was
started. Current remote validation count: zero pass, zero fail, two blocked
workload groups (six-mode Step trace and 32-peer content-scale check).

## Conclusion

No phase ranking or optimization claim is possible until the normal lease is
released and the two workload groups run. No production code has changed.
