---
status: rejected-research
owner: rendering
date: 2026-12-08
---

# Rejected current-frame diffuse transport experiment

The two bounded implementations were rejected. No new indirect-lighting setting,
pass, resource owner, temporal policy, shader closure or test is delivered in the
production renderer. All42 affected production paths were restored to accepted
F10 `7e82bfd17d465b147114962d6ebb8126641d9de8`:25 tracked files match both Git
blobs and original working-byte hashes, and17 new files are absent. Only
documentation/research changes remain. The exact failed source and both native
epochs are retained outside production in the campaign's rejected research ZIP.
See [findings and disposition](../../devdocs/Research/Rendering11/README.md).

The following contract records the historical attempted design. Present-tense
descriptions below concern the archived candidate, not current Engine behavior.

## Historical attempted contract

Iteration1 extends the existing optional screen-visibility owner and forward
material consumer. E/pi diffuse IBL, local probes and an offline scene-radiance
producer already exist. This decision targets current visible source-to-receiver
transport and local visibility, not a missing ambient multiplier or another bake
producer. Four bounded alternatives and source/research evidence are retained in
the campaign's Lane A assessment; no external implementation is imported.

When requested, the existing signed-depth prepass adds an optional scene-linear
RGBA16F MRT containing outgoing **direct diffuse plus supported emissive only**.
It excludes ambient, probe/global IBL, direct specular, fog and display transforms.
Actual material/MASK, light/shadow and current raster geometry semantics apply.
Legacy sources/receivers retain existing lighting; their opaque depth can stop a
ray without inventing supported radiance. The producer excludes screen-contact
visibility because current contact evaluation follows it; main direct/contact
lighting remains unchanged and no previous visibility image is consumed.
Half-resolution producer coordinates must map to the original full-view local
light grid. Transparent sources/receivers are excluded. Actual current depth and
reconstructed geometric normals support tracing; F10's proxy history depth is
not a G-buffer or intersection witness.

A deterministic cosine-weighted bounded hemisphere gather emits accepted
incoming E/pi and coverage C. Misses/offscreen/unknown/invalid/backfacing support
have zero accepted coverage and retain existing lighting. One small depth/normal
filter and existing forward receiver reconstruction preserve edges. Current-only
execution has no lighting history, feedback or final-TAA requirement.

For physical materials, new diffuse is
`MaterialAO * DiffuseFactor * ((1-C) * ScreenAO * BaselineIncomingDiffuse + BounceEOverPi)`.
Screen AO does not attenuate the accepted transport a second time. Existing
ambient/specular retain their old material/screen AO; direct lighting is unchanged.
The baseline is the existing selected probe/global diffuse, not the beauty image.
This covered-fraction replacement is an explicit one-layer approximation, not an
unbiased world GI estimator. Baked probes remain fallback, not recursive sources.
Legacy diffuse response must use its existing material interpretation explicitly.

`IndirectLightingQuality` uses the existing settings owner: default Off, Low and
High opt-ins. Global RenderQuality Off suppresses the effect. ReflectionQuality
Off still disables its existing global/probe IBL but does not prevent independent
visible direct/emissive transport. Initial fixed budgets are Low4 directions ×6
steps/radius2.5 and High8×8/radius4; these are internal presets, not a new general
quality policy. No adaptive executor, probe scheduler or resource manager is added.

The existing AO/contact extent is preserved. Source MRT matches that extent;
gather/filter use half view dimensions. With AO/contact disabled the supporting
depth/visibility/source extent is half resolution, their AO/contact factors one.
New optional images cap at128MiB and combined occlusion+new images at256MiB per
view; GI dimensions cap at4096 per axis. Worst4K full-AO case estimates94.92MiB
new plus126.56MiB existing; all-half estimates79.10MiB combined. These are logical
texels, excluding other owners, in-flight retirement and driver allocation.
Unsupported/admission/shader/allocation failure retains existing lighting and
AO/contact rather than blocking visibility or direct rendering. Off adds no
ongoing source traversal, transport passes, history or uploads.

One extra sampler fits base15/Terrain16 layouts. Storage bindings shift only for
the new consumers: base15/16/17, Terrain16/17/18. Producer layouts remain14/15
samplers with existing storage positions. Portable, skinned and selected-LOD
geometry must retain their actual interpretation; no GL-only binding assumption.

Final TAA is a separate consumer. Changed emitters/geometry/materials can affect
receivers beyond the source's own screen footprint. The existing submitted-frame
witness must conservatively reject old/new radius-expanded support, or invalidate
uncertain scope, when the diffuse feature is active. Existing global illumination
signature changes already reset TAA. This is dependency rejection, not another
history owner or an excuse to accumulate stale lighting. Ordinary Off behavior
and raw canonical CaptureRadiance semantics remain intact.

Before adoption require a causal colored-source/neutral-receiver/occluder reference,
blocked/backface/dark/offscreen negatives, dynamic light/material/geometry response,
useful authored indoor/transition motion, correct material/direct isolation and
bounded viewport/package/resource lifecycle. All five saved scenes and original
F9/F10 adverse controls remain visible; increased brightness alone is no gate.
Initial economic stop guards are primary Architecture1080p RX7900XT additional
median complete Draw <=5ms, and representative720p GTX1650SUPER <=8ms, alongside
the explicit resource caps. These are scoped investigation/adoption guards, not
universal timing promises or GPU timestamp measurements. Outdoor/no-benefit arms
can remain unrecommended while a useful indoor opt-in is qualified.

Only two substantive architecture iterations are permitted. A second correction
needs a consequential measured deficiency. Reject/narrow if leakage, view-edge
pumping, stale color, mandatory final TAA or source/frame cost overwhelms benefit;
do not expand into grids, dynamic capture scheduling or a backend rewrite. SSR
and F12 policy remain deferred. No production default, merge/push/publish or
experimental Terrain dependency follows. Distant Terrain never waits for lighting
preparation, and missing optional information retains bounded existing fallback.

## Final bounded iteration — rejected

The first native causal fixture (Focus11Diffuse, Indirect09) fails seven locked
reference gates: High energy ratio0.45218, normalizedL1 0.55455 and six-bin spatial
correlation -0.59563; Low also fails its positive guard. Independent analytic
rectangle integration agrees with the reference; source corners are onscreen and
within radius. The fixed global hemisphere pattern provides about one robust
High source direction across the planar receiver. Its correlated angular aliasing
cannot represent the reference's solid-angle falloff. Interpolating view-depth
deltas across different sampled surfaces is a separate unreliable hit estimator.
Passing causal negatives, current-state changes and equal-radiance invariance do
not supersede these failed usefulness gates.

Iteration2 is the final substantive attempt: deterministic per-pixel angular
phase, with no frame-varying noise, plus four bounded first-crossing depth
bisections. Counts, coarse steps, radii, energy units, coverage weights, resource
caps, passes and spatial filter stay fixed. An actual clear origin depth witness
replaces the invented initial negative delta; unknown bracket support falls back.
No gain, extra ray count, wider blur or lighting history is authorized to make
the fixture pass. The original reference/ROI/bounds remain unchanged. Native
reference, TAA-Off motion/noise and complete economics decide acceptance. Failure
leads to a bounded negative/narrow handoff, not a third architecture iteration.

The sealed final repeat Focus14Diffuse (Indirect13/Candidate13/Build13) failed
four unchanged energy/error gates: emissive ratio0.410836, normalizedL1 0.589224;
direct diffuse ratio0.410825, normalizedL1 0.589208. Shape improved to0.83326
correlation and Low became positive. Causal negatives,16 current-state changes
and equal-radiance invariance passed, but did not establish sufficient transport.
Five authored scene/motion pairs also retained mottled darkening without a
consequential coherent lighting improvement. The two-iteration cap was reached;
no gain, extra samples, phase tuning or third implementation followed. This
rejects these two bounded estimators, not screen-space GI as a whole. Conditional
SSR was deferred. Package/Character/lower-hardware adoption gates were not run
after the core rejection; they must not be inferred from historical F10 results.
