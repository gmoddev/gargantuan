# Foundation 7 residual execution component experiment

Status: draft, not compiled or run. Parent owns installation, two-job build and
qualification. This adds no production execution boundary. The F7 user brief's
Alternatives A/B/C/D remain separate decisions.

Source scope: Lane B `301087e38e5e9cca3ad53d0ed96d78fd354ad186` supplies the
renderer-owned index; root integrated B as `4bbf00df1`. Runtime evidence was read
at the same base: `include/gargantuan/runtime/JobSystem.hpp` (`Submit`, `JobGroup`,
`Drain`, `Shutdown`); `src/runtime/JobSystem.cpp` (64 initial ring slots, geometric
queue expansion, configured native worker count, group exception capture and
blocking drain); `src/runtime/ExecutionDomain.cpp` (thread-local Main default and
Worker scope); `tests/FoundationTests.cpp::TestJobSystem` (group completion,
exceptions, affinity, shutdown and deferred startup controls).
`devdocs/CurrentArchitecture/FoundationRuntime.md` describes current Main/Worker
behavior; Render/Simulation/IO names do not create an implemented renderer owner.
`docs/invariants/Core.md`, Rendering, still requires neutral immutable input and
renderer-owned device resources. Animation 2C's bounded batch policy is caller
policy over this generic queue, not a queue limit imposed on every subsystem.

The proposed target compiles the existing JobSystem/ExecutionDomain sources and
the experiment, linking glm and platform threads. It calls neither Engine nor
SDL and owns no Instance, GPU handle, semantic work or render commands. The
private pool has exactly 2 or 4 configured native workers; only one pool exists
at a time. At most four jobs form one outstanding group. Each group waits and
drains before any input mutation, index update, snapshot retirement or teardown.
Partial submission and worker exceptions also drain through the local guard.
There is no cancellation/work-stealing contract, timeout or producer backlog.
No generic JobSystem queue maximum is invented: its initial64 slots can grow.

## Compared work

- A uses one improved serial dynamic index and serially queries the same views.
- B-reused owns one exclusive index copy per view. Main applies the accepted
  world-bound delta to every copy before dispatch, then waits for independent
  queries. This exposes update fanout and retained copy cost.
- B-frame-cloned copies the current owner index for each view every measured
  frame, queries the independent copies, drains, then explicitly retires them.
  This exposes immutable acquisition/retention costs. It is still Alternative B,
  not cross-frame pipelining (Alternative C).

The shared input is a frozen vector of neutral object IDs and matrices for each
query interval. Copies share no index entry/node/stack/result storage. The
existing index has mutable lazy/reusable scratch; this experiment never calls
one index from concurrent jobs. Each view has its own result vector and the
index copy's own stack. The production RenderProjection cached query remains
owner-thread only. This experiment does not prove a shared immutable-index API.
The duplicated-copy result cannot rule out every form of Alternative B: a
future explicitly immutable shared tree with separate query scratch or a
different batching policy would have different acquisition/retention costs and
would need separate justification and qualification.

Default runs 100/1K/10K/100K objects, fixed100 visible and fully-visible controls,
0/1/100% changed records, four independent views and three repetitions. Each
case is repeated with 2 and4 workers; `--views=2` changes both A and B to two
views. All queried near objects stay inside these view frusta. At100 objects,
fixed100 and fully-visible intentionally coincide. Values and full selected
legacy-order hashes must match the unchanged local-box oracle; candidate counts
and candidate-order hashes must match A across all modes. A/B recording order
rotates per repetition. Static and dynamic data are identical across modes.
The pool-count sweep is 2 then4, so balance whole process invocations externally
when a consequential timing conclusion depends on thermal/order effects.

`--motion=reinsert` (default1 world unit per step) exercises fat-bound escape;
`--motion=retained` uses0.01 units. `--quick` limits population to100/1K.
Repetitions are explicitly bounded1..7. Suggested parent commands:

```text
gargantuan_renderer_execution_experiment --quick --repetitions=1
gargantuan_renderer_execution_experiment --views=4 --repetitions=3 --motion=reinsert
gargantuan_renderer_execution_experiment --views=2 --repetitions=3 --motion=retained
```

## Reading the CSV

`FrameTotalNs` is owner update + copy fanout/frame clone + serial query or
dispatch/wait + per-frame clone retirement. Dispatch wall time already includes
Submit and WaitAndDrain; do not sum those nested times again. SumIndexQueryNs
and SumOracleAndHashNs sum job-local elapsed intervals, not CPU thread clocks;
parallel sums can exceed elapsed wall time. Oracle/hash work is included in
serial/worker paths and reported separately from spatial discovery. Linear
oracle verification and synthetic input/delta generation are outside measured
work. Input extraction, publication, GPU command recording and a real complete
frame are not measured.

PoolStartNs and CaseColdBuildNs/CaseInitialCloneNs/CaseWarmupNs/
CasePersistentRetireNs are **one-time costs repeated as metadata on case rows**.
Do not sum them once per repetition. For persistent B amortization, add its
initial clone/warmup and final retirement once per case; compare its sample
totals with A plus the applicable one-time costs. Per-frame B cloning already
includes fresh clone and retirement in each sample. Its first dispatch also
includes initially cold result-vector capacity. Scheduling-only rows measure a
group of2/4 trivial scalar writes, with the same group allocation/submit/wait/
drain and Worker-domain check. Pool startup is separate and not amortized away
without an explicit chosen lifetime.
Workers is zero for A; PoolWorkers identifies the same comparison's idle native
pool (2 or4), so paired A rows remain distinguishable. Pool contention from
other Engine workloads is not represented by this private-pool component run.

IndexPayloadEstimateBytes includes the owner index plus the selected B copies;
vectors use actual payload capacity, hashes are logical value-plus-bucket
estimates from Lane B. ResultVectorCapacityBytes is exact payload capacity for
that mode's scratch (including embedded result structs). InputPayloadBytes is
the one neutral query input vector. The harness also retains an original model
vector, delta buffers, all control-mode scratch and rows for validation; these
are excluded from the selected-mode projection and **not process peak memory**.
Native thread stacks, pool queue/std::function allocations, allocator metadata,
working set and driver VRAM are not measured. A process-level allocation/RAM
capture is required before claiming a complete ownership ledger.

## Decision boundary

Retain A if B's total critical path, copy/update dependencies or extra retention
are worse, even if a worker kernel or scheduling-only number looks favorable.
Root's previously reported static fixed100 query cost of roughly0.04–0.06ms at
100K is prior lane context, not a new result from this draft. That small residual
does not itself justify renderer threading. Fully dynamic maintenance may be
the dominating adverse workload; this experiment reports its dependencies
rather than hiding them behind query-only speedups.

Alternative C would additionally need immutable published frame identity,
bounded in-flight backlog, accepted-frame/picking currentness, producer overlap,
retirement and input-to-display latency qualification. Alternative D would need
those facts plus device-affinity/owner handoff and shutdown proof. Neither C nor
D is implemented or measured here. There is no actual Engine/simulation/GPU
overlap or frame-rate conclusion, and no production promotion is authorized by
the component target merely passing.
