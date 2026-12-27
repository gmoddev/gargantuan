---
status: planned
authority: non-normative
---

# Runtime, scripts and user interfaces

[Engine performance roadmap](../PerformanceRoadmap.md) · [Ranking and evidence](../PerformanceRoadmap.md#ranked-work)

Use the [runtime architecture](../../CurrentArchitecture/FoundationRuntime.md) and
[mutation gateway](../../CurrentArchitecture/MutationGateway.md) as controls. Separating implementation
files can make costs easier to isolate. Line count cannot establish a speedup.

## R1. Reduce ordinary mutation and publication cost

The [Runtime 6 qualification](../../Validation/RuntimeFoundation6Qualification.md) records
50K dense native setters at 98.797 → 103.150 ms mean, publication at
84.203 → 53.352 ms and the three-stage sum at 192.806 → 166.031 ms.
In a **different**, physical RX 7900 XT ordinary drawing comparison,
mutation-to-completion wall time was 153.801 → 156.665 ms. Resolve the
setter cost and measure all consumers before claiming a frame win.

The [integration pass](../../Validation/RuntimeNetworkIntegration.md#stabilizing-property-publication)
reused one DataModel lookup within an ordinary replicated write. In the
10K follow-up, setter plus drain averaged 19.94 ms on main and 20.52 ms
on the candidate. Drain accounted for 0.40 ms of the difference. The
longer 120-frame headless loop averaged 23.32 → 22.89 ms for mutation
through completion. Keep physics, listener and physical draw comparisons
separate. Measure the drain and maximum frame before adding a cache.

- Run `gargantuan_runtime_foundation6_benchmark 12 --count=10000 --density-matrix --group-width=256`
  from the [native fixture](../../../tests/RendererFoundation2Benchmark.cpp). Repeat for
  1K and 50K Parts. Include zero, 500 and all changed where applicable.
  Separate repeated distinct writes, reentrant callbacks and physics.
  In the [Luau benchmark](../../../tests/Runtime6LuauMutationBenchmark.cpp),
  stay within its 10K limit and compare `--listeners=0` with `--listeners=2`.
  Cross-check the [listener probe](../../../tests/Runtime6PhysicsListenerProbe.cpp) and
  [publication probe](../../../tests/Runtime6RealisticPublicationProbe.cpp).
- Separate schema and permission checks, conversion, value ownership,
  [journal append](../../../src/runtime/ChangeJournal.cpp), synchronous signal delivery,
  dirty drain, extraction, projection and render completion. Test one change
  at a time, starting with repeated metadata lookup and temporary value
  allocation. Reuse data only within the correct schema generation. Count
  bytes and missed frames as well as setter time.
- Preserve ordinary revision and callback order, exact history, nested
  mutation and failure semantics. Coalesce only a consumer's final values.
  Keep [prepared commits](../../CurrentArchitecture/PreparedPropertyCommitValidation.md) explicit and
  atomic. Repeat dense **and** sparse cases through draw and physics drain.

Typed CFrame encoding alone, a signal fast path and a dirty-registration
cache failed complete-path comparisons. Selective readback and typed
publication already exist. Reopen SoA storage only if a measured set of
consumers repays synchronization, recovery and lifecycle costs in the
[alternatives probe](../../../tests/Runtime6ExtractionAlternativesProbe.cpp).

## R2. Cut construction and hierarchy costs

Runtime 6 cut the recorded 50K initial adoption mean from 56,146 to
1,326 ms through combined changes. This bulk operation excludes detached
transform initialization. Isolate residual admission from first publication,
[Instance traversal](../../../src/classes/InstanceQueries.cpp), userdata conversion, attachment,
clone, reparent, tag adoption, destruction and full resync. Compare wide and
deep trees, repeated names, cold creation and churn. Count sibling searches,
walks, allocations and tail latency at first usable frame.

Try exact capacity reservation or reuse within one validated walk before
adding persistent indices. Verify duplicate-name resolution, ancestry order,
in-callback moves, generation reuse, reference remapping, ownership and
[persistence round trips](../../../tests/InstanceReferencePersistenceTests.cpp). For dense
[tag intersections](../../CurrentArchitecture/AttributesTagsEvaluation.md), the earlier Debug profile
implicated live registry checks. Repeat [in Release](../../../tests/AttributesTagsProfile.cpp)
with sparse attributes, small and large intersections and removals. Retain
smallest-set lookup and scope checks. Gate compact membership storage on a
measured reduction in bytes or lookup time after maintenance.

## R3. Make sparse GUI changes cheaper

[GUI Foundation 2](../../CurrentArchitecture/GuiFoundation2.md#measured-effect) already made static reuse
cheap. With 10K Frames and 1% layout dirty, snapshot commit consumed about
3.93 ms of a 5.50 ms mean. One 10K-child scrolling frame reached 15.31 ms
p99. A button press still copies the flat accessibility snapshot.

In the [GUI benchmark](../../../tests/GuiFoundationBenchmark.cpp), compare sharing unchanged
immutable layout, accessibility and vertex ranges, then visible-range work
for large scrolls. Charge retained old frames, final flattening, upload and
input-to-pixel time. Require identical paint order, hit testing, clipping,
keyboard focus, accessible state and edited text, including offscreen changes.
Replay dense relayout, resize and renderer restart. Check [glyph atlas](../../CurrentArchitecture/GuiFoundation1.md)
pressure and recovery separately before changing page allocation.

## R4. Reduce reactive creation and retirement overhead

The [reactive register](../../../docs/architecture/reactive/Assumptions.md) records
72.90 MiB growth after lazy adjacency versus 48.97 MiB in the comparison
at 100K values. A 500-row edit already takes 3.49 ms versus 50.30 ms for
full rebuild. The 3.9% RX3 micro-update change remains unattributed.

Measure per-node metadata, registry captures, animation adapter storage,
collection sort and snapshot allocation. Try compact cold state and reuse
of unchanged row records before moving [keyed matching](../../../docs/adr/ReactiveCollections.md)
to native code. Compare creation, one edit, full reorder, teardown and
repeated remount in the [interface](../../../tests/ReactiveInterfaceBenchmark.cpp),
[collection](../../../tests/ReactiveCollectionBenchmark.cpp), [animation](../../../tests/ReactiveAnimationBenchmark.cpp)
and [memory](../../../tests/ReactiveMemoryProbe.cpp) fixtures. Keep deterministic key order,
immediate reads, safe-point delivery, bounded cleanup, paused-track behavior
and [scope retirement](../../CurrentArchitecture/ReactiveRuntime.md). Report Lua heap, native traffic,
registry roots and process growth separately.

## R5. Prune dense interaction candidates

With 16 synthetic origins and line of sight enabled, the
[10K prompt stress test](../../CurrentArchitecture/InteractionFoundation1.md#release-benchmark-evidence)
measured 13.252 ms p99 dense versus 0.189 ms sparse. Check density in real
scenes first. Count cell occupancy, candidates, ordered comparisons and rays
in the [interaction benchmark](../../../tests/InteractionFoundationBenchmark.cpp). Try
tighter conservative range rejection and bounded nearest selection before
raycasts. Preserve tie order, occlusion, disabled prompts, hold cancellation
and final authoritative revalidation. Drop the change if sparse cost rises.

## R6. Control script and worker bursts

The [script deadline](../../Validation/Foundation10BDeveloperRuntime.md) bounds a VM entry at
safepoints. Measure time spent in native calls, resumptions, queue age,
GC, cancellation and deferred callback delivery over a whole frame. Separate
idle, self-deferral, module reload, observer storms and close. If scans
dominate, compare a bounded ready set against [current scheduling](../../../src/scripting/TaskScheduler.cpp).
Keep the same turn boundaries, order, execution context and retirement in
[scheduler](../../../tests/RuntimeSchedulingTests.cpp) and [frame](../../../tests/EngineFrameTests.cpp) tests.

[Compute](../../CurrentArchitecture/ComputeRuntime.md) already has isolated VMs and heap pacing. Compare
one and multiple workers at equal useful output. Charge input and output
copies, queued and uncollected slots, cache roots, cancellation, peak
aggregate memory and shutdown. Try reusing immutable module preparation
or batching small numerical jobs only after attribution. Keep allocator and
deadline limits, isolated state and issuer checks in [Compute tests](../../../tests/ComputeRuntimeTests.cpp).
The heap replay alone cannot qualify a streaming journey.

## R7. Avoid unnecessary input recompilation

The [compiled action map](../../CurrentArchitecture/InputActionsValidation.md#performance-comparison)
paid 529 µs p99 for a dense 512-binding edit in a native fixture. Retain its
fast event path. If frequent rebinding matters, compare rebuilding just
affected partitions with one rebuild per explicit edit transaction in the
[input benchmark](../../../tests/InputActionBenchmark.cpp). Include extraction, contexts,
subscriber dispatch, held actions, disconnect and focus loss. Preserve
transition order and immediate cancellation. Reject a larger hot lookup
cost to save rare edits.
