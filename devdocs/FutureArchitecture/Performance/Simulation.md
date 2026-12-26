---
status: planned
authority: non-normative
---

# Physics, animation and AI

[Engine performance roadmap](../PerformanceRoadmap.md) · [Ranking and evidence](../PerformanceRoadmap.md#ranked-work)

Keep authoritative simulation, worker time, presentation and time to useful
gameplay distinct. A fixed-step test can issue less work when it slows down.
Always record simulated time, actual throughput and completed work.

## S1. Reduce the cost of gameplay anchors in crowds

The [semantic anchor matrix](../../CurrentArchitecture/AnimationFoundation2SemanticAnchors.md) measured
6.4275 ms at 500 rigs with no anchors and 35.3031 ms with 64 anchors each.
CPU skinning was already zero. The dense case stresses transform resolution
as well as pose solving. The later [root motion sample](../../CurrentArchitecture/AnimationFoundation3RootMotion.md)
uses different work. Reproduce the anchor sweep on the integrated runtime.

Run the [animation benchmark](../../../tests/AnimationFoundationBenchmark.cpp) at 0/1/4/16/64
anchors with no flags. `--quick` omits 500 rigs and 64 anchors. Run
`--policy-scenarios` separately. Include sparse joints in deep skeletons,
hidden rigs and moving owners. Split sampling, ancestor solve, attachment resolution, Sound, Prompt,
palette and draw. Compare dirty anchor recomposition with solving only the
union of required joints and ancestors. A dense union should use the full
solver. Gate crowd palette or draw batching on separate upload evidence.
Keep [visual cadence](../../CurrentArchitecture/AnimationFoundation2UpdatePolicy.md) for visual-only rigs.
Require the same current semantic pose offscreen and headless, root collision,
events, loop transitions, worker retirement and visible re-entry.

## S2. Avoid repeated route intent and measure time to readiness

In the [AI2D factor sweep](../../Validation/AI2DRuntimeMeasurements.md), 100 targets × 1,000
writes cost 557.513 ms of producer time versus 1.317 ms for one write
each. Ready p95 was 543.406 versus 61.998 ms. These are single stress
observations. [AI2C](../../Validation/AI2CRuntimeMeasurements.md) already coalesces requests
downstream. In games with repeated intent, test a bounded producer helper
that submits only changed or due intent. Preserve expiry, refresh, owner
epoch, cancellation, retry, priority and progress. Compare constant, partial
and fully changing inputs. Drop it if producers already avoid duplicate calls.

Separately, the AI2D continuous 100K-record, 100-activity, 100-body,
100-query summary trial had 214.311 ms ready p95 and 27.1 µs worker p95.
Trace scheduling, native queue, adoption, polling and actual movement before
adding workers. Compare equal completions, outstanding work, expired demand,
distance and oldest age per priority in the [runtime](../../../tests/PopulationRuntimeBenchmark.cpp),
[demand](../../../tests/PopulationDemandBenchmark.cpp) and [read](../../../tests/PopulationNavigationReadTests.cpp)
fixtures. Preserve [summary reads](../../CurrentArchitecture/AI2DNavigationReads.md) and change only
one of dormant records, active service, bodies, queries and producer rate
at a time. Use the [AI1 physical series](../../Validation/AI1RuntimeResume.md) as a control.
Keep [new geometry and streaming](../AI2ENavigationScope.md) separately gated.

## S3. Reduce rigid body and constraint tails

The [advanced comparison](../../Validation/AdvancedPhysics20261202.md#matched-performance-comparison)
retains a 15.551 ms candidate p99 for 512 bodies with 511 legacy welds.
The 512 representative body median rose from 2.5180 to 3.3077 ms while
its p99 fell slightly. Separate fixed-step preparation, commands, joint
updates, broadphase, contact islands, solve, readback and ordinary Instance
publication. Compare skipping unchanged control work and sleeping-island
maintenance with exact wake and callback controls.

Run [activation](../../../tests/PhysicsActivationBenchmark.cpp), [expansion](../../../tests/PhysicsExpansionBenchmark.cpp)
and [synchronization](../../../tests/Runtime6PhysicsSyncBenchmark.cpp) for sparse/dense
motion, CCD, stacked contacts, cables, vehicle joints, substeps and churn.
Retain the [ordinary Workspace control](../../Validation/SpatialOrdinaryOptimized.md), existing
static shortcuts and sparse readback fallback. Sweep both sides of readback
hysteresis before retuning. Verify touch order, break limits, endpoint
identity, deterministic motion and missed-contact counts. A different solver
or iteration count requires the [comparison matrix](../../Validation/PhysicsExpansionComparisonMatrix.md)
at equivalent accuracy and integration cost.

## S4. Scale single deformables

Four independent 4K cloth jobs reached 3.7680 ms step p50 with four workers
and 3.7843 ms with eight in the [worker sweep](../../Validation/AdvancedPhysics20261202.md#existing-worker-scaling).
[XPBD](../../CurrentArchitecture/SoftBodyPhysicsFoundation2.md) still maps one body to one job. For one
16K or 64K body, isolate constraint phases, collider search, contact reuse,
barrier time and render publication. Compare deterministic constraint coloring
or bounded intra-body partitions against serial and existing body jobs in
the [soft body benchmark](../../../tests/SoftBodyPhysicsBenchmark.cpp). Include stale
results, cancellation, pins, deformation error, high-speed contacts and
sustained thermal load. Reject changed stability or multi-body throughput loss.
A Jolt comparison belongs behind the same backend boundary. Self-collision,
tearing and two-way coupling change the workload.

## S5. Reduce spatial query and compound amplification

[Provider filtering](../../CurrentArchitecture/SpatialQueryProviderFiltering.md), [mesh partitioning](../../Validation/DenseMeshContactKI2B001.md)
and [compound merging](../../Validation/SpatialMovingCompounds.md) already remove specific
scans and misses. In the 128-cell control, contact p95 fell from 189.5 to
7.4 µs for a solid but stayed near 232 µs for separated cells. Vary layout,
moving supports, actors, filters, negative coordinates, transfers and edits
in [queries](../../../tests/PhysicsQueryBenchmark.cpp) and [mesh contacts](../../../tests/MeshCollisionBenchmark.cpp).
Measure candidate visits and repeated shape work across locomotion, ray,
overlap and controller sweeps. Try conservative spatial rejection or reuse of
immutable filter preparation. Keep exact nearest hits, gaps, normals, current
domain, stable identities, explicit overflow and movement budgets. Include
ordinary empty regions in the control. Never enlarge limits to hide saturation.

## S6. Avoid unnecessary fluid work and depth refresh

[Water depth](../../Validation/WaterDepth20261217.md) measured a single 21.09 ms cold capture
and 10.55 ms half reload in an enlarged dense-field fixture. Guarded hit
p95 was 0.131 ms with a trivial readiness check. Replay actual providers and
count changed columns, retained tiles, synchronous scans and paused ships.
Compare local invalidation and bounded preparation with [depth tests](../../../tests/WaterDepthTests.cpp).
Only skip sleeping-body sampling if waves, currents, gravity, floor edits
and coverage changes wake in time. Unknown or ambiguous support stays unavailable.

Use [surface measurements](../../Validation/WaterSurface20261217.md#measured-costs) to compare
batched samples at equal checksums. Keep the existing limits of 128 boxes
and 1,024 samples per step. Measure force submission and full solve separately
from water shading with [wet/dry frames](../../../tests/WaterSurfaceGpuTests.cpp).
The historical 1080p wet-minus-dry p99 around 1.5 ms includes host waits.
