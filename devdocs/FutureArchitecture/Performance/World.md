---
status: planned
authority: non-normative
---

# Terrain and world streaming

[Engine performance roadmap](../PerformanceRoadmap.md) · [Ranking and evidence](../PerformanceRoadmap.md#ranked-work)

Start from the [Legacy decision](../../../docs/adr/EngineIntegration1LegacySelection.md) and
[maintained assumptions](../../../docs/architecture/groundwork/Assumptions.md).
The [last matched campaign](../../Validation/EngineIntegration1/Groundwork/StreamingServiceResults.md)
supersedes earlier open route results for its specific Native30/Authored22
inputs. Neither those inputs nor the pruned integrated source automatically
qualify a new binary.

## W1. Localize terrain demand and publication

See the [source visual hierarchy review](SourceVisualHierarchyReview.md) and
[consolidation roadmap](SourceVisualHierarchyRoadmap.md) for the call paths,
characterization cases and measurements to run before changing selection.

Both 1,024 m runs finished. Legacy traveled outward at 21.23 m/s against
32 requested, with 46.09 ms late CPU step p99. Progressive reached 18.89 m/s,
80.68 ms p99 and 412.37 MiB more peak private memory. Both had zero positive
outward support samples in the sparse triangle test. That probe measures
neither screen coverage nor collision. One serial pair cannot predict a gain.
In Progressive's worst step, 112 ms of 137 ms involved synchronous demand.
**Establish whether the same work dominates Legacy first.**

1. Reproduce the 512/1,024 m edited out-and-back journey at matched settings
   with cold and held views, reversal, remote dig, 35 s pause, return and
   fresh saved reopen. Record useful moving support, actual draws, movement
   guard time, demand-to-current-cover latency, late step tails and peak memory.
   Label an available synthetic route separately if campaign inputs are absent.
2. In [visual residency](../../../src/terrain/SourceVisualResidency.cpp), split synchronous
   demand, exact-currentness checks, refinement waves, physical masks, root
   rollback, collar checks and final publication. Count distinct inputs and
   repeated work per changed leaf. The [neighbor lookup](../../CurrentArchitecture/SourceBackedTerrain.md)
   already replaces a repeated search. Measure remaining scans with the
   [source tests](../../../tests/terrain/SourceResidencyTests.cpp) and
   [frontier tests](../../../tests/terrain/SourceVisualFrontierTests.cpp).
   Run `gargantuan_sourceresidencytests --visual-neighbors` for equivalence
   before timing. This focused test does not exercise the whole journey.
3. Try bounded local dependency proofs and reusable geometry for proven
   regular exteriors. Avoid complete CPU height mesh and packed-output work
   only where a local physical mask and exact mixed boundary permit it.
   Include very thin caves, overhangs, complex edits, changed neighbors and
   unrelated churn. Keep canonical volume, crack-free transitions, collision,
   durable edits and coherent fallback. Require better movement and coverage
   without higher tail latency or unaccounted memory.

Do not restart the rejected Progressive tuning series, physical-busy exceptions
or TV2. TV1 conversion alone leaves upstream preparation and legal publication
unresolved. More workers and larger quotas need their own evidence.

## W2. Shorten edit to usable collision and display

The [procedural comparison](../../Validation/ProceduralThroughput.md) already reduced median
admission-to-ready from 5.55 s to 55.5 ms on a short route. A separate
[detached cook pair](../DetachedCollisionPreparation.md) reduced Main collision
preparation p95 from 25.21 to 0.68 ms. Publication still took 13.50 ms p95,
and worker cook took 25.96 ms p95. These intervals can overlap.

For dig, fill and paint across chunk seams, trace Field commit, halo,
extraction, material grouping, detached cook, installation, GPU submission,
first displayed change and first valid collision separately. Reuse unchanged
topology and material ranges. A density sign pattern alone cannot prove
identical MC33 connectivity. Preserve the magnitude-dependent face and
interior tests in the [surface controls](../../../tests/terrain/surface/TerrainSurfaceTests.cpp). Compare [detached tile conversion](../../CurrentArchitecture/DetachedVisualTileConversion.md)
with synchronous preparation including pinned inputs, worker queues, admission
denial and rollback. Use [coordinator](../../../tests/terrain/TerrainCoordinatorTests.cpp),
[physics](../../../tests/terrain/physics/TerrainPhysicsStageTests.cpp) and
[render](../../../tests/terrain/TerrainRenderTests.cpp) controls. Reject a Main win bought
by slower readiness, stale contacts or unbounded simultaneous representations.

## W3. Rebuild only changed scenery

The [logical grid record](../../../docs/adr/LogicalBlockGridInstances.md#immutable-tile-instance-retention)
describes a 57.723 ms preparation maximum **before** immutable tile retention.
Shared arrays and unchanged draw reuse already address that profile. Split
full, reused and truly changed closures in [publication](../../../src/render/BlockGridPublication.cpp).
Count sorted instances, descriptor walks, rebuilt pages, retained old packets
and uploads while editing and moving through a dense view. Compare merging
changed ordered ranges with rebuilding the full selection.

Use the [logical source controls](../../../tests/blockgrid/LogicalBlockGridSourceTests.cpp)
and [aggregation tests](../../../tests/blockgrid/LogicalVisualAggregationTests.cpp).
Keep deterministic order, pose, clip, configuration and source fences, resync
and fine fallback. Compare distant aggregation with fine rendering across
zoom, clipping and teardown. Count fine plus derived storage. Reduced selected
triangles alone cannot establish a memory or frame win.

## W4. Skip provably uniform generation

The [producer pipeline](../../Validation/EngineIntegration1/Groundwork/SourceProducerPipeline.md)
already distinguishes known air. Count additional exactly uniform leaves,
producer CPU, transferred bytes, decode and final readiness under noisy,
mixed, edited and uniform seeds. Test reusable packed constants in the
generator first. Consider a compact completion representation only if transfer
remains material. Require byte-exact densities, materials, gradients, borders
and equality through [source binding](../../../tests/terrain/SourceBindingTests.cpp),
including ownership, cancellation, overrides and stale completions.
Unknown space never becomes air by prediction. Compare with R6's worker costs.

## W5. Control resident and saved world size

On the [64-page ridge](../../Validation/TerrainRuntimeScale.md), field bytes fell from 8,645,804
to 4,027,110 with columns while native admission went from 442.1 to 443.1 ms.
The 96-page sparse admission scan already improved through active indexing.
Use `gargantuan_terrainruntimetests --measure-scale` and
[column qualification](../../../tests/terrain/storage/HeightColumnQualification.cpp)
to compare existing policies across caves, paint, destructive churn and held
snapshots. Include random reads, fallback frequency, rebuild, codec time,
copy-on-write peaks and total process bytes.

For [terrain persistence](../../Validation/TerrainPersistence.md), measure concurrent edits,
verified unchanged-chunk reuse, save-as, recovery and old-generation cleanup.
Preserve canonical signed values, halo ownership and durable closure. Consider
packed BlockGrid leaves only for measured low-cardinality memory pressure
after edit and random-access costs. Keep the [explicit visual partitions](../../CurrentArchitecture/VisualMemoryPolicy.md)
until reclaim and backpressure work under combined pressure.

## W6. Qualify cheaper distant detail and terrain delivery

The [mixed detail trials](../../Validation/TerrainCampaign.md) saved 6.3% of selected plateau
triangles and 3.5–7.1% in cave views with higher cold upload. Reopen
[terrain LOD](../../Validation/TerrainLodQualification.md) on simultaneous views, camera cuts,
negative coordinates and material edits only with actual GPU timing and
residency. Require matched seams, winding, topology, protected openings,
shadows and immediate fine recovery. Raw 2:1 sampling lost a tunnel.

For multiplayer, the [360-edit fixture](../../Validation/TerrainNetworkBootstrap.md) already
kept distant payload at zero. Test scattered edits, late join and reconnect
before proposing smaller revision deltas or coalesced immutable artifacts.
Count encoded, framed and retained bytes, ACK age and time to active collision.
Preserve authenticated package binding, exact base checks, whole replacement
on mismatch and movement denial until ready. Cross-check N3 and N5.
