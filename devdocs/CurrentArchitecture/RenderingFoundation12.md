---
status: current-isolated-foundation
owner: rendering
last_verified: 2026-12-08
---

# Composed renderer and quality recipes

Foundation 12 continues accepted F10 `7e82bfd17` through the documentation-only
F11 checkpoint `d41759307`. F11 remains rejected. Its two lighting-accuracy
failures and mottling are preserved; no indirect-lighting implementation,
44-shader distribution or new lighting API is composed here. The closed current
distribution has the same 31 SPIR-V images as accepted F10.

The bounded production correction moves the 2048-square D32 legacy shadow image
from the runtime/editor constructors into existing `SDLShadowResources`. A view
admits it for actual legacy shadows, releases it for Off/cascades, and binds
initialized tiny depth fallbacks in every mode. Fresh admission and release
invalidate the existing cache even if a native address is reused. Optional
legacy admission failure keeps direct/local lighting and latches a bounded
diagnostic until policy or owner reset; mandatory fallback failure retains the
existing frame-abort behavior. Submission, cancellation and SDL deferred-release
ownership are unchanged. This is the only substantive architectural correction.

Current metrics distinguish legacy, cascade, spotlight and shared fallback
logical image owners, plus allocation/release/denial events. The full legacy
image is 16,777,216 bytes; inactive views retain zero legacy bytes and eight
fallback bytes. Removing this full image is not proof of immediate physical
VRAM release or lower Draw time. Multiple views remain independent owners.
No budgets, shadow equations, shader variants or default settings changed.

The native Character qualifier now waits for existing prepared texture admission
using bounded ordinary render publications while positions and animation time
remain held. It then runs every original twelve-live-frame buffer, palette,
semantic socket, root-motion collision and renderer-restart assertion. Its
optional arm additionally checks each actual Character RootPart's own current
GPU palette, TAA submissions and articulated joint transforms. The existing rig
is one triangle/two joints. Framed Editor snapshots are diagnostic evidence,
not a production humanoid, runtime framebuffer movie or physical display proof.

## Settings authority and selected recipes

The three profiles below are documented recipes over existing settings, not a
new `Profile` enum, native resolver, preferences store or automatic controller.
Names are application/UI labels. Select one atomically through the existing
`ApplicationService:SetPlayerSettings` table, then apply explicit overrides.
The [machine-readable definitions](../Validation/Rendering12QualityProfiles.json)
are documentation data, not an installed runtime policy module.

| Owned field | Performance | Balanced | High Quality |
| --- | --- | --- | --- |
| RenderQuality | Low | Medium | High |
| ShadowQuality | Low | Medium | High |
| Antialiasing | FXAA | FXAA | FXAA |
| BloomQuality | Low | Medium | High |
| AmbientOcclusionQuality | Off | Medium | High |
| ContactShadowQuality | Off | Medium | High |
| AtmosphereQuality | Low | Medium | High |
| ReflectionQuality | Authored | Authored | Authored |
| AutoExposure | Authored | Authored | Authored |
| SurfaceVariation | Off | Off | Off |
| FoliageFiltering | Authored | Authored | Authored |

Low/Medium/High retain native 32/128/512-light ceilings. A customized UI label
must not silently select native `Custom`, which lifts those ceilings. Recipe
reselection resets all eleven owned fields; display, pacing, audio, Fog and
RenderDistance are unowned. Authored settings remain bounded by the chosen
native policy. A requested effect may have no pass when the scene has no source.
The typed ApplicationService AA declarations now include already-supported TAA.

These recipes are useful explicit starting configurations on the measured
RX 7900 XT/Vulkan system, not automatic hardware suitability guarantees.
Performance sacrifices AO/contact and shadow detail. High's Gallery shadow is
visibly more coherent than Medium's striped edge. Woodland High mainly adds
stronger ground patterns; accuracy superiority is not established. Balanced
keeps Medium limits and effects without an unconditional visual or speed claim.
Measurements and exact scopes are in the [qualification record](../Validation/RenderingFoundation12.md).

TAA stays an independent opt-in override: its foliage/detail tradeoffs and
history cost do not justify universal profile inclusion. Geometry LOD remains
trusted publisher policy and default Off. Prepared content is a trusted offline
asset/package derivative, not a profile Boolean or collision/readiness grant.
Spatial traversal and instancing controls retain their existing native owners.
No production default promotion is included.

## Persistence and creator handoff

Authored Lighting/material/project state remains world authority. Player local
requests belong to the current application entry, outside gameplay VM authority.
SetPlayerSettings itself does not persist. An application explicitly reads,
validates/migrates, writes requested scalar values through existing preferences
schema/ExpectedRevision CAS, and reapplies them on startup. Persist requested
values, not effective fallback, DisplayId, frame identities or resource counters.
Conflict, recovery, unknown-outcome and pending platform semantics remain those
of the existing broker; successful restart evidence does not newly qualify all
conflict/recovery paths.

Studio may offer the same labels using the existing supported
`ConfigureViewport.GraphicsQuality` subset. It must persist editor preferences
in its own user settings and reapply them; Engine viewport overrides remain
session-only, with omission preserving and null clearing. Fog/RenderDistance and
Player display/audio controls are outside that viewport subset. Preserve request
generation, exact presented-frame camera/sequence, frame leases, independent
explicit capture and stale-pick rejection. No active Studio checkout or installed
Studio/Engine pairing was changed or qualified here.

Prepared GPU readiness does not grant Terrain chosen coverage, collision,
durability or AI template readiness. Frozen TV1/TV2 remain independent/off with
their recorded negative adoption outcomes. AI body/Animator epoch retirement
and renderer submission/fence retirement remain separate. Future animated NPC,
Terrain and Studio integration require exact source/asset pairings and fresh
game-driven evidence; no moving branch was adopted.

## Accounting, execution and next work

Reuse the existing immutable CPU-backing inventory and primary backend caches.
Measured-end mesh/texture gauges are taken before the harness diagnostic full
resync; the latter has its own explicitly labeled snapshot. Do not sum shared
index references twice or combine these snapshots into a fictitious live total.
Logical image/buffer payload, retained staging, canonical/prepared CPU backing,
whole-process private peaks, device allocations and physical VRAM are different.
Nested-view mesh ownership, instance-record capacity and physical retirement
remain incompletely exposed. No second resource manager was added.

Gallery LOD reduces selected camera/depth triangles by 21.09% while retaining
fine/coarse geometry and extra staging; it is not a universal performance feature.
Prepared BC7 is useful only for exact admitted supported semantic/format views.
Woodland's unchanged geometry and bounded cook failures remain in the evidence.
TAA history costs 24 bytes/pixel, with mask/staging and sampleable-depth replacement
reported separately. GPU timestamps, bandwidth and physical VRAM are unavailable.

Preserve F9 camera tails, F10's unattributed Woodland disabled-path resize
regression and detail softening as historical controls. F12's reversed mailbox
pairs do not establish their causes or statistical elimination. All camera
figures end at current mailbox publication, not Studio display or user input.

Static recipes are the delivery. Adaptive quality is deferred: these measurements
do not establish a robust pressure signal, hysteresis and bounded transitions
that justify an automatic owner. Subsequent work should prioritize exact Engine
games, real animated assets, Terrain publication/resource cost, maintained Studio
pairings and missing device/retirement observations. No new numbered visual
feature, GI experiment, scheduler or renderer rewrite follows automatically.
