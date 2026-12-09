---
status: current-isolated-foundation
owner: rendering
last_verified: 2026-12-07
---

# Native temporal reconstruction

Foundation 10 continues qualified Foundation 9 `5d0d73e37` in an isolated
checkout. Native-resolution `TAA` is opt-in through existing graphics settings;
Off/FXAA and default-Off mesh LOD remain selectable. No render thread, secondary
camera authority, global history owner, external framework or Studio dependency
is introduced. See the [ADR](../../docs/adr/Rendering10TemporalReconstruction.md).

## Ownership and frame clock

`SDLTemporalState` is private disposable state within the existing runtime or
EditorViewport owner. It stages camera/representation witnesses and advances only
after native submission succeeds. Busy targets and skipped opportunities consume
no jitter/history; abort invalidates uncertainty. A submitted image later dropped
by the mailbox still belongs to rendered history. Commit precedes downstream
readback/fence/presentation failure. Existing host generation resets scene,
project and Play ownership; no wire camera is retagged. Actual displayed-frame
picking remains canonical and independent.

The existing SceneResolve pass owns optional ping-pong HDR/depth and rejection
mask resources. Preflight must obtain those resources and optional sampleable
D32 scene depth before world jitter. Unsupported or failed preflight selects
unjittered FXAA. GUI ViewportFrame's opaque-only SDR path remains excluded.
CaptureRadiance remains unjittered, explicitly invalidates TAA, and keeps its
existing 256-axis bound. Explicit SDR captures may use the selected TAA path;
mailbox consumption is not its history clock.

The closed F10 distribution and verifier require all 31 shaders, including
`temporal-resolve.frag.spv`. They reject the F9 30-shader closure despite unchanged
format/RuntimeCompatibility integers. Use the matched F10 Player/packager kit;
the separately frozen F9 packages retain their own verifier/runtime pairing.

## Reconstruction and motion

Eight centered Halton(2,3) samples index successful submissions. Only world raster
uses jitter; culling, LOD, shadows, picks and GUI use the canonical camera.
AO/contact depth reconstruction receives the actual jittered projection.
Resolve samples current HDR/depth at jittered coordinates and projects to previous
**unjittered** history coordinates. It writes canonical output before existing
metering/bloom, exposure/tone mapping/grading and GUI. YCoCg neighborhood/variance
clipping, depth disocclusion, eligibility alpha and motion/luminance weighting
bound accumulation. Clear sky remains canonical without temporal accumulation.
A nearest-foreground 3x3 depth anchor improves thin coverage but is a silhouette
proxy with possible one-pixel inflation and reveal error.

Camera motion of unchanged geometry is reconstructed analytically; no full-size
velocity image exists. Old/current transforms are witnesses, not transform
authority. Changed rigid, skin/palette, dynamic vertices, mesh revision,
material/source textures, creation/removal and transparency reject conservative
old and new 16-pixel tiles. Uncertain bounds fail closed. Variant-bearing objects
reject each frame because actual chosen LOD history is not retained. Terrain keys
include namespace, owner and actual mesh identity. Native sampling-view generation
changes can invalidate a whole view, including changes to unused cached views;
ordinary unrelated scene mutation alone does not reset history. Significant
lighting/environment/exposure-policy discontinuities reset rather than conceal
instability. Full object/skin velocities and arbitrary wind/displacement are open.

## Bounds and retirement

Two RGBA16F and two R32F histories cost 24 B/pixel. They are direct MRT ping-pong
outputs; there is no extra full-size history copy. R8 tile mask payload and
256-row-aligned staging are separate. Image/staging admission is capped at
4096 per axis and 256 MiB per view. CPU witnesses cap at 65536 draws and 16384
textures; overflow rejects. Weak primitive/blend witnesses do not retain source
buffers or canonical history. Container capacity remains after disable and is
reported as logical capacity, excluding allocator/control-block overhead.

Sampleable D32 replaces the ordinary depth attachment rather than permanently
adding another scene depth. Deferred release keeps in-flight old allocations
alive through SDL lifetime rules. Simultaneous views and resize retirement can
coexist; neither logical accounting nor process-private peaks prove driver
physical memory release. No GPU timestamp or physical bandwidth counter is added.

## Verified scope and disposition

Candidate15 Focus32 on RX7900XT/Vulkan and Lower25 on GTX1650SUPER/Vulkan pass
state, actual native lifecycle, quality and ten representation controls. These
include continuous rigid/synthetic skin, source/material replacement and actual
F9 fine/coarse transitions. They do not certify a full animated Character game,
particles, arbitrary material displacement, driver-loss recovery or experimental
TV1/TV2 runtime pairing. Held/repeated render opportunities cover a pause-like
history clock; a complete Studio pause/resume interaction was not measured.

Five authored scenes have matched stationary and 32-pose FXAA/TAA evidence.
Focus32's proper linear-HDR 4x reference improves selected static MAE
9.4004/12.2815/5.7691 for Off/FXAA/TAA; moving reference-subtracted residual is
18.0827/12.0222/11.3547. Residual can reward blur. Consecutive image inspection
retains fine-detail softening and thin dashes; no universal zero-ghost guarantee.
Original failures and the single substantive correction remain in the packet.

The Host34 baseline/FXAA/TAA crossed cohort has 24 runs, 48 ready stages and zero
unmatched images. Woodland resize medians are 81.9852/93.81635/109.5764 ms;
the disabled-path +11.83115 ms remains adverse and unattributed. G's source/raw
receipt review found no substantial unintended ongoing disabled temporal work.
Small overlapping ranges do not prove universal timing preservation. Historical
F9 HostOff21 tails and Host18 resize remain separate findings.

Current offline package assertions and original/relocated graphical Player
qualification pass with the canonical31-shader kit. Both120-frame private-desktop
runs start a local world, report effective TAA after rendering, and submit the
later authored red-to-green probe; original sources/runtime/packages remain
unchanged. This is package/runtime composition, not gameplay completion or
physical display timing. Focused CPU ASan state and weak-owner/overflow controls
pass on localMSVC14.42, separately from the worker14.44 native build; full-engine,
GPU and leak sanitization are unqualified.

TAA remains **opt-in**. Temporal upscaling is
[deferred](../Research/Rendering10/TemporalUpscalingDecision.md). Future effects
and independent Terrain integration are handoffs, not implemented F11 or TV
dependencies: [F11](RenderingTemporalFutureHandoff.md),
[Terrain](RenderingTemporalTerrainContract.md). Exact execution epochs, package
qualification, resource/host statistics and limitations are recorded in
[the validation index](../Validation/RenderingFoundation10.md).
