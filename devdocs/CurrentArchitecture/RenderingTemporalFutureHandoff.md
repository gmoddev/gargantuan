---
status: proposed-handoff-not-foundation11-implementation
owner: rendering
last_verified: 2026-12-07
---

# Temporal infrastructure handoff for subsequent rendering foundations

This handoff describes reusable seams in isolated Rendering Foundation 10 from
qualified `5d0d73e37`, and the additional contracts a future stochastic lighting,
reflection or ambient-occlusion implementation would need. It implements no
Foundation 11 effect and grants no default enablement. Foundation 9 geometry LOD
remains independently opt-in/Off; its mixed economics are not reopened here.

## Existing reusable seams

`src/render/sdl/SDLTemporalState.hpp` stages camera/source witnesses in `Begin`,
commits them after a successful native submission, and discards uncertain state
on abort. The clock is the exact view's submitted rendering sequence. It is not
the latest simulation tick, publication ID, camera acknowledgement, capture
delivery or compositor image. A busy/skipped/rejected candidate does not advance
that clock. A submitted image later superseded in the mailbox still belongs to
the ordered rendered chain. Asynchronous success means accepted native command
submission, not a claim that the GPU or physical display has completed.

The current view already supplies current/previous submitted cameras, jittered
and unjittered projections, an eight-phase subpixel sequence, history validity
and bounded local rejection. Jitter is raster-local; culling, geometry-LOD policy
and picking use the original camera. The reconstruction output grid is canonical
unjittered pixels, preserving the existing captured-frame picking meaning.
Frame, view-lifetime, resize, project and Play/Edit discontinuities remain with
the existing native view owners and submission/abort callbacks. A future effect
must extend those owners rather than create another camera clock or transform
authority.

The existing linear-HDR scene precedes exposure, bloom, grading, tone mapping
and GUI. Current TAA reconstructs that radiance before the existing post chain.
This is a useful color-space and pass-order seam for a future effect; it does
not mean every future quantity should accumulate with TAA's settings. See the
existing [post-processing contract](RenderingFoundation6PostProcessing.md) and
[indirect-lighting record](RendererFoundation6Indirect.md) before proposing a
lighting change.

## Current limits that a future consumer must preserve

The current motion path is camera reprojection for unchanged supported rendered
witnesses, with local old/new-footprint rejection for changes. It is not a full
rigid/skinned/deformed motion-vector stream. Skin/vertex changes, transparency
and geometry variants can require current-only reconstruction. A stable
canonical asset, rigid transform or geography does not prove stable rendered
positions, material sampling or chosen representation. Sky currently uses its
unchanged canonical grid and rejects temporal history.

The TAA history depth is the nearest foreground depth in a small reconstruction
footprint. That proxy helps subpixel coverage; it is **not canonical per-pixel
surface position, an authoritative G-buffer, physical coverage or collision
availability**. A future ray/effect must obtain the actual current depth and
whatever normals/material/roughness evidence its algorithm needs. It must not
trace, intersect or certify visibility using the AA proxy as source truth.

`SDLTemporalAA` privately owns its color/depth ping-pong images, rejection-mask
upload, ping-pong read index and pending writes beside the existing scene-resolve pass.
Those images are not a universal effects-history cache or public resource API.
Native depth sampling support is admitted explicitly; unsupported optional
resources retain the established non-temporal fallback. GPU resource release is
deferred through SDL. Logical texture/staging counters do not prove immediate
physical driver reclamation or aggregate VRAM savings.

Current lighting/environment/post-processing signature changes conservatively
reject history. This includes changes that could theoretically retain raw
radiance, such as exposure-only changes. Retaining history across such changes
would require a separately justified interpretation/qualification; preserving
invalid accumulation merely to improve a convergence plot is unacceptable.
Unrelated source changes outside a known conservative footprint can retain
local history. Unknown bounds or unavailable identity proof fail closed.

## Proposed Foundation 11 contract

A future effect should specify its quantity and dependency closure before
requesting history resources. The following are proposed requirements for that
future design, not evidence that the facilities already exist:

| Topic | Required decision/evidence |
| --- | --- |
| Frame identity | Exact native view/epoch and actual previous submitted sequence; no retagging old samples to a new camera or source |
| Coordinates | Current/previous raster and canonical projection conventions; explicit jitter inclusion, dimensions and depth range |
| Signal | Radiance, irradiance, visibility or another named quantity; scene/display color space and exposure interpretation |
| Surface | Actual rendered geometry/sample/material witness, current and previous positions or explicit rejection; normals/roughness as needed |
| Disocclusion | Actual depth/visibility and effect-specific validity; no blanket trust in the TAA foreground-depth proxy |
| Resources | Bounded per-view retained images and scratch under existing owners; pending/retired coexistence charged until release |
| Failure | Missing/unsupported history yields the qualified current-frame or existing effect fallback; no extra authority or indefinite wait |
| Lighting changes | Which illumination revisions invalidate or reduce confidence; explicit response to rapid local lights and emissive changes |
| Quality | Consecutive camera and object motion, newly exposed surfaces, cuts, edits, detail retention and stale-light/ghost inspection |
| Economics | Complete producer/resolve frame cost, uploads, transitions, CPU work, memory and resize coexistence; no GPU-time claims from host Draw alone |

History for stochastic indirect light, reflections or AO may have a different
resolution, confidence, signal distribution and spatial support than AA color.
It therefore needs effect-specific retained data and rejection, integrated with
the same view clock. Share actual immutable inputs where correct; do not reuse
TAA-owned images merely because their dimensions happen to match. Any change to
this private ownership seam requires its own reviewed bounded interface.

The [Terrain temporal contract](RenderingTemporalTerrainContract.md) is the
renderer-facing requirement for TV1/TV2 or future regional surface producers.
It binds the actual selected template/sample/palette/mask interpretation and
previous submitted representation. No Groundwork, TV1 or TV2 implementation is
a dependency of this foundation. Temporal accumulation cannot certify coarse
coverage, physical readiness or gameplay convergence.

## Decision and revalidation triggers

Foundation 10's useful opt-in TAA and lifecycle mechanisms are a starting point,
not qualification of a new stochastic effect. Defer effect implementation to its
own campaign. Revisit this handoff when an actual producer needs previous
positions/illumination, independent render/output resolution, shared history
resources, new native format support or a change to submission/retirement.
The [upscaling decision](../Research/Rendering10/TemporalUpscalingDecision.md)
records the separate deferred reconstruction scope. Default promotion, external
SDK adoption, a dedicated render thread and a general render-graph replacement
are not consequences of this handoff.
