---
status: planned
authority: non-normative
---

# Rendering and GPU resources

[Engine performance roadmap](../PerformanceRoadmap.md) · [Ranking and evidence](../PerformanceRoadmap.md#ranked-work)

Follow the [rendering assumptions](../../../docs/architecture/rendering/Assumptions.md)
and [diagnostics](../../Validation/RendererAuditDiagnostics.md). Capture publication, projection,
recording, submission, fence, mailbox and display separately. Mark hardware
counters unavailable where necessary. Preserve scene, viewport, camera path,
selected geometry, quality and visible output in cost comparisons.

## G1. Choose visibility work by scene and motion

In the [7B comparisons](../../Validation/RenderingFoundation7BQualification.md#performance-decisions),
linear → indexed cost 32.28 → 35.21 ms fully moving at 10K and
8.63 → 15.64 ms all-visible static at 10K. Sparse static 10K/50K and
10K with 1% movement benefited. The [index](../../CurrentArchitecture/RendererFoundation7Visibility.md)
already supports a fallback. An object-count threshold misses density,
churn, ordering and maintenance costs.

Replay fixed-visible scenes while increasing world size, then sweep density,
structural edits, reinsertion, large coordinates, camera cuts and multiple
views. Count bounds work, candidate sort, reserve/reindex and fallback.
Compare a hysteretic choice based on recent measured costs in shadow mode.
Validate conservative completeness and exact legacy order against
[linear traversal](../../../tests/RendererVisibilityIndexTests.cpp), including unknown bounds.
Retain only with lower complete frame tails after switching and rebuild cost.
Gate GPU occlusion, indirect draws or a new hierarchy on a residual bottleneck
and a conservative disocclusion path. The [older BVH](../../CurrentArchitecture/RendererFoundation5VisibilityExperiment.md)
lost its mixed case.

## G2. Cut dynamic submission and shadow work

In [Runtime 6 real Parts](../../Validation/RuntimeFoundation6Qualification.md), 50K dense
contiguous drawing reduced total draws from 100,002 to 50,100, including
50,000 individual shadow casters. Draw/wait p99 rose from 44.661 to
53.456 ms. [7B](../../Validation/RenderingFoundation7BQualification.md) improved some reuse,
but camera and pose changes still break coarse grouping. Static cache hits
are a control.

- Sweep fragmented 1% changes alongside zero and full rewrites in the
  [record cache](../../../src/render/sdl/SDLInstanceRecordCache.hpp). Measure sparse range
  count, fallback to full upload, staging liveness and CPU submission. A
  sparse win cannot excuse static or dense regressions.
- Compare updating only changed ordered runs, reducing record uploads, and
  conservative caster selection as **separate** experiments. Trace group
  rebuilds, upload bytes, atlas invalidations and draws per pass on static,
  sparse and fully moving Parts, MASK, skins, deformables and edited terrain.
- Check [instance records](../../../tests/RendererInstanceRecordCacheTests.cpp),
  [shadow visibility](../../../tests/SDLShadowVisibilityTests.cpp) and
  [depth reuse](../../../tests/DirectionalShadowCacheTests.cpp). Keep transparent order,
  coverage, exact pose/material invalidation, resource generations and
  conservative fallback. Require matching pixels and lower total tails
  on representative adapters. Leave instancing opt-in.
- Consider tiled shadow updates or caster batching only after isolating
  shadow pressure. Include invalidation storms, teleport and retained depth.
  The [six-layer probe](../../CurrentArchitecture/RendererFoundation5Shadows.md) models cost for a
  hypothetical point shadow. It cannot justify enabling one.

## G3. Recover camera and resize latency

[Async readback](../../Validation/EditorViewportAsyncReadback.md#actual-host-result) removed the
routine synchronous wait but the initial 720p Edit median went from
30.745 to 58.439 ms. Later work changed admission and
[recovered the 8B resize case](../../Validation/RenderingFoundation8BResizeRecovery.md).
Separate [F9 and F10 observations](../../../KNOWN_ISSUES.md) remain. F9 camera
median-of-run p95 was 36.06 → 39.97 ms. Woodland resize with TAA **disabled**
was 81.99 → 93.82 ms against F9. [F12](../../Validation/RenderingFoundation12.md) did not
settle either cause.

Join input, camera revision, configuration, render, readback ticket, mailbox,
consumer copy and displayed image where observable. Compare admission depth,
ready-frame prioritization, unchanged-pixel copies and staging reuse separately.
Run held orbit, alternating resize, pick, Play, stop and reopen with the
[viewport fixture](../../../tests/EditorViewportPresentationBenchmark.cpp) and actual Host.
Report oldest pending age, unmatched, superseded and censored requests.
Keep picking bound to the presented frame, explicit capture exact, and
mailbox and fence ownership bounded. Reject lower waiting time with older images.

## G4. Attribute device memory and texture traffic

[F12](../../Validation/RenderingFoundation12.md#measurements-and-dispositions) reports Gallery
prepared-view bytes falling from 29,709,628 to 15,029,872. At 4K, TAA
history alone is 189.84 MiB. Track source, encoded, staging, resident,
simultaneous old and new targets, deferred release and actual device
allocation separately across resize, hot reload, eviction and nested
[viewport views](../../CurrentArchitecture/ViewportFrameFoundation9.md). Include allocation failures
and lower-memory devices. Count shared backing once.

[F8B](../../CurrentArchitecture/RenderingFoundation8Resources.md) already checks warm compatibility
before charging new work. Compare cold cook, warm reuse, first useful mip,
upload stalls, distribution size and peak residency on real packages.
Try less intermediate copying or a narrower transient target only after
identifying a costly lifetime. Verify alpha coverage, color space, normals,
fallback, cancellation and [texture parity](../../../tests/RendererPreparedTextureGpuTests.cpp).
A partial upload does not establish sparse physical residency. Gate new
formats, atlas paging and precision changes on complete quality and device
evidence. Keep depth and world-coordinate precision intact.
For compressed distribution wrappers, charge the extra warm decode and
retained copies through last use. For compact metering, require actual
bandwidth or frame savings before narrowing channels.

## G5. Reduce pass cost at equivalent quality

The [F12 Woodland recipes](../../Validation/RenderingFoundation12.md) gave 6.74 / 12.29 /
12.66 ms medians of run Draw p50 for Performance / Balanced / High,
including completion wait. **Quality changes between recipes.** Use the
[F6 attribution fixture](../../Validation/RenderingFoundation6Costs.md) to isolate AO, contact
shadows, exposure, atmosphere, bloom, HDR resolve and AA. Measure cold
pipelines, overdraw, intermediate bandwidth and sustained pacing at 720p,
1080p and 4K. Test pass reuse, selective resolution and fewer intermediate
writes one by one. Require a quality reference in motion, including foliage,
thin geometry, GUI, cuts, transparency and disocclusion.

Keep [native TAA](../../CurrentArchitecture/RendererFoundation10.md) opt-in. Reopen motion vectors,
previous skin palettes, reduced histories or [upscaling](../../Research/Rendering10/TemporalUpscalingDecision.md)
only with trustworthy motion and reset coverage. Automatic quality needs a
real pressure signal, hysteresis, bounded transitions and measured retirement.
Retain static recipes until then.

## G6. Pay for useful geometry and lighting only

The [F9 observations](../../../KNOWN_ISSUES.md) show Gallery camera/depth triangles
falling 39,596 → 31,244 with 828 draws unchanged. Woodland had no useful
coarse selection in F12. Instrument content eligibility, error thresholds,
fine/coarse overlap, cook failures, upload, transitions and shadow choice.
Try content-specific or foliage LOD where geometry is limiting. Preserve
silhouettes, alpha coverage and package compatibility in the
[geometry tests](../../../tests/RendererGeometryLodTests.cpp). Keep Off cheap.

For overlapping local lights and [reflection probes](../../CurrentArchitecture/RendererFoundation5SpatialLighting.md),
measure list saturation, discarded influence, repeated prefilter work and
peak storage. Compare device-wide BRDF and pipeline sharing before widening
lists or changing light assignment. [Array copies](../../CurrentArchitecture/RenderingFoundation7ProbeCopies.md)
already preserve untouched slots. Verify generation, cancellation, recovery
and image parity with [probe controls](../../../tests/ReflectionProbeGpuTests.cpp).
Keep the [rejected screen-diffuse work](../../Research/Rendering11/Handoffs.md) retired.
Do not revive a fixed-scale reconstruction that loses thin foliage, or an
AO color correction that trades away grounding and bright-surface accuracy.
A new lighting proposal needs different information and independent quality
evidence.

## G7. Overlap only measured independent work

After G1 and G2, use the [execution experiment](../../../tests/RendererExecutionExperiment.cpp)
and [actual Engine comparison](../../CurrentArchitecture/RenderingFoundation7ActualEngineAttribution.md#bounded-execution-overlap-alternatives).
If serial CPU preparation still dominates, compare coarse immutable jobs for
classification or separate views, private scratch and an ordered merge.
Count worker wait, barrier, retained publications, image age, cancellation,
resize and teardown. Keep GPU commands with the authorized owner. A dedicated
thread, pipelined queue, render graph or backend replacement needs a win
after backpressure and input latency. Component throughput alone is insufficient.
