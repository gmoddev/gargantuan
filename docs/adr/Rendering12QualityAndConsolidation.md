---
status: accepted-isolated-foundation
owner: rendering
date: 2026-12-08
---

# Composed renderer qualification and static quality recipes

Continue accepted F10 production7e82bfd17 with the documentation-only F11
checkpointd41759307. The rejected F11 implementation remains excluded; no GI,
backend rewrite, executor, quality controller or resource manager is added.
Preserve current defaults, including AAOff and LODOff. Any default promotion
requires separate authorization. Native/composed evidence is recorded in
`devdocs/Validation/RenderingFoundation12.md`; final independent review and source
identity are retained in the separate delivery. This is isolated acceptance.

The first bounded correction consolidates legacy shadow-image ownership under
existing SDLShadowResources. Both runtime and Editor keep their established
native view/command/cache owners. They no longer eagerly allocate a2048² D32
legacy map when Off or using cascades. The existing shadow owner admits it only
for actual legacy policy and releases it when inactive. Initialized tiny2D/array
fallback descriptors remain mandatory; failed optional legacy admission preserves
direct/local lighting and reports bounded denial until request/owner reset.
Release and fresh admission explicitly invalidate the legacy cache, even if a
native address is reused. Resize alone does not recreate a compatible legacy
target. Shadow mathematics, material semantics, quotas and default policy do not
change. Private native test hooks do not become creator settings.

Report current legacy/cascade/local/shared-fallback logical image owners and
allocation/release/denial events through existing metrics. The shared fallback
counts once. SDL deferred release, physical driver allocations and VRAM remain
separate and unmeasured; fewer handles/logical bytes do not establish physical
release or a frame-time improvement. Preserve existing texture/geometry unique
CPU-backing inventory rather than adding another ledger manager.

Static profiles are small documented tables passed through existing
ApplicationService:SetPlayerSettings, not a new Profile field or native policy
authority. Low/Medium/High retain their actual32/128/512-light ceilings. Initial
measurement holds FXAA fixed; TAA is separately evaluated before any selected
recipe recommendation. Explicit effects obey native preset ceilings. A UI may
mark a recipe customized without silently changing native RenderQuality to
Custom and lifting those ceilings. Recipe selection resets its documented owned
fields; independent overrides follow, and existing preference CAS explicitly
persists/reapplies accepted requests. Authored project state, local Player
preferences and Editor session GraphicsQuality remain distinct. Preparation/LOD/
spatial settings are separate trusted source/publisher policy, not profile fields.
The typed API's inherited TAA omission is reconciled with existing native support.

Layered Gallery/Woodland controls compare canonicalFXAA, preparedFineFXAA,
preparedLODFXAA and preparedLODTAA in predetermined repeated order. Actual ready
storage, chosen variants and submitted TAA witnesses are required. Cold cooking,
warm readiness, host Draw/fence, captures, current mailbox and process-private
boundaries remain explicit. Do not infer speed from reduced texture bytes or
triangles, or quality from brightness/similarity alone. Preserve F8B residual
adverses, F9 camera tails, F10 Woodland resize and TAA detail softening.

Qualify targeted runtime/editor shadow lifecycle, default images, relevant
prepared/history/LOD transitions, multiple views/resize, effective settings,
compatible real gameplay, package relocation and available lower hardware.
Actual NPC pose/current GPU evidence is distinct from synthetic skin and aggregate
palette counters; diagnostic framed captures do not establish the actual Player
framebuffer or physical display latency. Existing frozen Terrain/AI/Studio
fixtures retain their own qualified pairings; no moving branch is adopted.

At most two substantive correction iterations are allowed. This shadow move is
iteration1. Narrow/reject economically unsuccessful profiles or optional feature
combinations rather than tune indefinitely. Adaptation is conditional after static
profiles, requires actual pressure/hysteresis evidence, and is deferred if it
needs disproportionate architecture or delays the core delivery. Final acceptance
and future integrated-Engine recommendations follow the measured complete system.
