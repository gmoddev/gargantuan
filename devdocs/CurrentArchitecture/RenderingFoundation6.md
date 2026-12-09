---
status: implementation-candidate
owner: rendering
related_code:
  - include/gargantuan/render/RenderEffects.hpp
  - include/gargantuan/render/PlayerEffectsQuality.hpp
  - src/render/passes/SceneResolvePass.cpp
  - src/render/passes/SkyPass.cpp
  - src/render/passes/OpaquePass.cpp
---

# Rendering Foundation 6 composition

The [December renderer architecture audit](../Validation/RendererArchitectureAudit20261203.md)
preserves qualified Native09 and all authored/visual/performance evidence, then
consolidates eight independent reviews before bounded current-owner corrections.
It is the current assessment of architecture and scaling at2307247c; historical
remaining-work inventories below or in older foundation documents do not imply
that cached shadows, tiled lights, immutable publication or PBR are absent.
Its local execution packet keeps correction qualification and remaining limits
separate from the frozen earlier Foundation6 results.

The integration candidate starts at `9139dec79`, the frozen production input
set used by Groundwork Native47. It includes Foundation 5 and subsequent Terrain
material/palette, logical BlockGrid and publication recovery contracts. This is
an isolated branch, not a promotion of Terrain's still-open acceptance campaign.
No active Groundwork/showcase project, build, save or worker is modified.

## Ownership and dependencies

Lighting remains authored world intent, reflected through the canonical schema,
validated mutation gateway, persistence and supported replication. New effects
default disabled; grading defaults to identity. The publisher and compatibility
extractor copy effect settings into immutable render values. Projection validates
the entire candidate before mutation. Render passes retain no Instance pointers.

Runtime and EditorViewport each own their existing pass stack and independent
GPU derivatives. There is no backend replacement, general RHI, general render
graph or new render thread. Existing publication identities and Terrain resource
ownership remain unchanged. The small fixed dependency chain is:

1. Existing directional/spot shadows and sky, with an optional cached sky LUT.
2. Optional reduced-resolution geometry depth and screen visibility evaluation.
3. Existing forward opaque/masked/transparent shading, with indirect AO,
   direct-sun contact visibility and analytic atmosphere/height fog.
4. Optional HDR bloom pyramid and independent GPU luminance/adaptation chain.
5. Fused exposure, HDR bloom composite, tone mapping, grading, optional FXAA and
   output encoding; then existing GUI composition.

The AO prepass has its own depth attachment and does not alter the main pass's
strict LESS, publication order or coplanar winner. Shader layouts include terrain,
portable and instanced variants. It is extra traversal/raster work and must be
included in measured cost. It does not prove hidden/offscreen visibility.

Each optional resource owner checks formats, dimensions, bounded logical texel
storage and enable state. Disabled paths release their intermediate textures and
skip their expensive passes. Lazy shader/sampler/pipeline caches may survive
until view teardown. SDL resource release defers physical destruction for submitted
uses. Cache/history commits occur on successful submit; canceled recording never
acknowledges unexecuted work. Runtime mutation/resize and independent views are
explicit qualification axes.

Detailed models, bounds, failure behavior and limitations are in
[post-processing](RenderingFoundation6PostProcessing.md),
[atmosphere](RenderingFoundation6Atmosphere.md) and
[screen occlusion](RendererFoundation6Occlusion.md).

The Visual Maturity continuation adds independently controlled
[coverage-filtered foliage](RendererFoliageFiltering.md),
[world-projected surface variation](RendererSurfaceVariation.md) and an
[offline scene-radiance producer](RendererFoundation6Indirect.md). It reuses
existing material/probe owners rather than introducing a new runtime lighting
architecture or Terrain publication path. Surface variation defaults Off;
FoliageFiltering defaults Authored and remains independent of the effect preset.
These shader/material preparation paths do not add a render pass or history.
The five frozen original showcases remain the permanent comparison corpus;
authored changes are evaluated separately from renderer-only changes.

## Local quality and Studio boundary

`PlayerGraphicsSettings` is host-owned local policy. It is never a Lighting
Instance, world-save field, replicated property or network/account requirement.
The existing ApplicationService partial-table settings path exposes preset and
effect overrides. Existing scalar preferences can persist accepted choices using
their revision/CAS contract; this campaign adds no preference store.

`GetPlayerEffectsQuality` resolves authored intent separately from the local
computational ceiling. Off skips optional passes, atmosphere, height fog and
reflection preparation; fused authored grading remains visual intent. Low
disables AO/contact work and reduces bloom levels and atmospheric
integration. Medium, High and Ultra change actual sample/resolution budgets.
Custom allows independent overrides. Unsupported shader/format paths degrade to
ordinary shading; policy support does not promise every GPU feature is available.
AO and contact shadows share depth/visibility targets, so the higher enabled
quality among the effects actually executing selects their shared sample count
and internal resolution. Authored-disabled/zero-strength AO and night-disabled
contacts do not increase the other effect's cost.

EditorHost advertises `ViewportEffectsQualityV1`. ConfigureViewport accepts an
optional closed `EffectsQuality` object with `RenderQuality`, `BloomQuality`,
`AmbientOcclusionQuality`, `AtmosphereQuality`, `ContactShadowQuality`,
`ReflectionQuality`, and `AutoExposure`. Invalid values/unknown fields reject
before changing viewport state. Omission preserves the current local policy.
The existing ViewportControl capability and dimension bounds still apply. This
does not alter project revision, history, saved Lighting, or authoritative Play
state. Native `EditorViewportRenderer::SetEffectsQuality` takes a bounded neutral
value. Studio should discover support from its actual host handshake rather than
infer it from package names. GUI ViewportFrame retains its existing opaque SDR
renderer; no post-processing support is claimed for those secondary views.

The optional `ViewportGraphicsQualityV1` capture extension additionally accepts
AA and shadow quality, reusing PlayerGraphicsSettings, PlayerGraphicsOverlay and
the real SDL flags. It leaves EffectsQualityV1 unchanged; absence defaults to AA
Off and authored shadows. See the
[bounded capture contract](EditorHostProtocol.md#optional-viewport-graphics-capture-quality-v1)
for the nine-field object, null clear, generation/resync behavior and effective
CaptureGraphics reporting. No runtime or authored preference is changed.

## Evidence and limits

The active [authored showcase extension](RenderingFoundation6Showcases.md)
records its creator workflow, actual-project workload instrumentation and
pending qualification separately from the frozen NativeCandidate05 evidence.

The pinned SDL public API does not expose GPU execution timestamps. Existing
host phase clocks, submit clocks, presentation waits and whole-frame fence
completion remain separately named. No fence or CPU clock is called a GPU pass
time. `tests/RenderingFoundation6Workload.cpp` retains raw per-frame clocks,
logical texel residency, pass counts, allocation counts and matched-camera PPMs.
Its synthetic outdoor/interior/masked fixtures attribute effect cost; actual
Groundwork and Landscape copies remain separate representative workloads.

No genuine shadowed volumetric lighting, TAA/motion vectors, dynamic GI, point
cube shadows, LUT asset grading or automatic atmosphere IBL is implemented.
Those are explicit limitations. Existing shadow cascades/spot caches, material
semantics and display-space FXAA remain in place. Quality/performance claims
require the composed candidate's recorded native and physical evidence, not
shader compilation or earlier Foundation 5 results.

Final scoped execution is frozen as NativeCandidate05, source `a45413124`:
15 native checks pass, exact final feature binaries pass both physical GPU
vendors, 58 cases retain raw measured costs and 14 disabled-image controls match
the frozen renderer. See [qualification](../Validation/RenderingFoundation6Qualification.md),
[costs and quality](../Validation/RenderingFoundation6Costs.md) and
[Groundwork/Studio handoff](../Validation/RenderingFoundation6Integration.md).
These records preserve residual disabled overhead and representative-scene
limits; they do not promote this candidate to a mainline or game release.
