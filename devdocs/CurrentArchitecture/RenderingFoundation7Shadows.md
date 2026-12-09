---
status: current-qualified-scope
owner: rendering
related_code:
  - src/render/passes/ShadowPass.cpp
  - src/render/sdl/SDLShadowVisibility.hpp
  - tests/SDLShadowVisibilityTests.cpp
  - tests/ShadowFoundation5GpuTests.cpp
related_adrs: []
---

# Foundation 7 independent shadow discovery

`EnableShadowVisibilityIndex` is an opt-in backend experiment. Existing cascade,
spot and legacy dependency caches, depth shaders, caster material semantics,
resolution, distance, update cadence and alpha masking remain the owners of
shadow quality. The legacy directional map retains its full ordinary scan.

Dirty cascade and spot passes may query the existing renderer-owned ordinary
index using the actual light matrix, origin and four-texel footprint guard.
Queries use double world-space planes and deliberately omit clip-depth rejection,
matching the existing `SDLShadowCasterMayAffect` contract. Perspective queries
union the nonpositive-W half-space: the existing oracle conservatively retains
any bound that crosses or lies behind W=0. Camera candidate lists never determine
shadow candidates.

All posed objects are unioned by generation-safe identity and original legacy
ordinal. This includes CPU fallback poses: the camera index can bound those
meshes, while the shadow oracle deliberately retains every pose. Lookups use an
already prepared current ordinal inventory without an O(world-size) rescan.
Missing/currentness failures return to the existing linear pass. The old
light-space oracle still runs for every candidate; broad queries cannot replace
resource, material, pose or dependency validation. Terrain and BlockGrid remain
independent loops with their original ownership and chosen geometry.

Origins outside the index's qualified absolute domain (any component beyond
1e6) retain linear discovery. Independent review found that a huge origin with
a small otherwise-indexable object can cancel the translation in the old
relative-model oracle while a translated world plane retains it. A mixed-scale
1e30-origin regression requires the original oracle's retained object and a
pre-query fallback. This preserves the oracle contract; a visible GPU defect
was not demonstrated. The ordinary 900k-origin control still uses the index.

The existing small-scene automatic threshold applies to this experiment. Private
native test access forces indexing on tiny fixtures to prove the consumer path.
Five scratch vectors retain capacity, bounded by index admission/object count;
they contain derived pointers/ordinals only and are never a new publication,
resource authority or in-flight frame queue. Index/candidate memory is a CPU
tradeoff. `ShadowCandidateCapacityBytes` counts these vectors' retained capacity,
not index storage, allocator overhead, SDL deferred backing or VRAM.

`ShadowVisitedObjects` includes ordinary, Terrain and BlockGrid pass visits;
`ShadowIndexCandidates` includes ordinary broad candidates only. Index queries,
node visits and complete query/pose/order-union CPU nanoseconds are cumulative.
Those host timings are nested inside shadow recording and are not GPU time.
Allocation/query failure preserves linear discovery. This is discovery work
reduction; depth draws still use existing per-object submission. No compatible
shadow instancing, universal dirty-layer regrouping or quality reduction is
claimed by this change.

The CPU fixture compares an exact existing shadow-oracle selected list/order
against indexed candidates across origins, rotations, scales, shear, W-crossing,
poses, generation replacement and recovery. Native pairs independently enable
indexing for cascades and spots with an actually off-camera masked caster that
casts a visible shadow in the local-coordinate control. Warm reuse, alpha
replacement/restore, movement and large coordinates require exact pixels.
At 900k, float camera projection can move that narrow-view caster into the
frustum; the large-coordinate control asserts parity rather than off-camera
placement. These CPU/native controls pass in the corrected composition. Actual
moving-sun/spot ABBA controls preserve per-frame light fingerprints and shadow
pass/caster work. Fewer visited objects do not guarantee lower recording time:
the bounded moving-light controls are adverse or neutral after query/order-union overhead.
Shadow indexing remains opt-in. Raw per-run tails and resource identities in the
qualification packet define the performance scope; no default promotion follows
from structural discovery reductions alone.
