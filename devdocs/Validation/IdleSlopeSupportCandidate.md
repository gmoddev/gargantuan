# Idle slope support candidate — November 30, 2026

## Source-backed cause and scope

Base: `3f45478c28bba79fdc38f7f1073fc0ae3b1f6c13`.
Owner finding: GW-CREATOR-033, continuing idle downhill movement in Groundwork.
The earlier uphill-budget correction did not test idle displacement.

`assets/runtime/DefaultLocomotion.luau` constructs a world-down gravity step
every tick, including grounded ticks without directional input. The neutral
Box3D capsule mover solves the requested translation against contact planes;
on a slope this removes the normal component and leaves downhill tangent
translation. Resetting velocity or setting Grounded afterward does not undo
that accepted translation. Repeating the same request causes drift even though
horizontal input is zero. This is a controller request policy, not missing rigid
body friction: the Character is moved by queries, not simulated as a rigid body.

The candidate changes only the engine-shipped offline Luau controller. With
previously observed walkable support, no directional input and no positive jump
velocity, its gravity increment is projected onto that support normal. The load
still requests contact and the native mover still determines actual displacement
and final support. A floor moving away or disappearing is not a position lock;
lost support restores ordinary airborne gravity on the following update. Moving
input, jumps, unwalkable grades and airborne motion retain world-down gravity.
There is no counter-teleport, unconditional gravity cancellation, new native
controller, position clamp, public API or authority change.

## Focused checks prepared

`TestDefaultSlopeBudget` retains its uphill/downhill and per-tick displacement
envelopes at30/60/120Hz, and adds five-second idle displacement, jump-off-support,
return-to-support and support-removal falling assertions. New
`TestDefaultIdleSupportVariants` adds flat, opposite-sign walkable and steep
unwalkable surfaces at the same cadences. Walkable idle displacement must stay
below2.5cm over five seconds; steep support must still slide/fall. These are
actual shipped-controller/native capsule tests, not mocked solver expectations.

Source review, native compilation and the affected PlayerRuntime regressions
passed under the campaign owner's worker admission. The actual Hybrid Walking
module also required the same game-owned offline correction: changing only the
shipped default would not affect this game. Its real native Terrain fixture
measured zero idle displacement over five simulated seconds at30/60/120Hz and
retained flat walk/run, uphill budgets and jump. The independent exact-module
fixture passed18idle cases plus travel/air/support-loss/steep/network guards.
These are native/synthetic-cadence results, not installed foreground input proof.

## Remaining qualification

The full irregular Terrain/BlockGrid/stair-corner, moving-support, edited-surface
and installed flight/idle/move/jump transition matrix remains open. The focused
Part/native Terrain fixtures do not close every GW-CREATOR-033 observation.

`DefaultNetworkLocomotion.luau` is a separate server movement policy and is
unchanged. Its network cadence/ownership requirements are not qualified by these
offline tests. Current native capsule results expose no moving-support identity
or velocity; the candidate does not implement platform carry or advertise it.
Collision/demand coverage and source-world dynamic-body restrictions remain
unchanged. Preserve that limitation rather than adding platform transport or
controller architecture to this correction.
