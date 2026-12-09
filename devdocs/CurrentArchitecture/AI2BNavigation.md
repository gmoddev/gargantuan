---
status: current
owner: runtime
last_verified: 2026-12-05
related_code:
  - src/population/Navigation.cpp
  - src/population/NavigationGrid.cpp
  - src/scripting/LibPopulation.cpp
  - assets/runtime/PopulationNavigation.luau
related_adrs:
  - docs/adr/AI2B-resident-navigation.md
---

# Resident navigation for persistent individuals

AI2B extends qualified AI2A `6e84b82bc` and preserves its recorded limits. The
population remains the individual owner, EmbodimentManager owns temporary bodies,
WorldRoot owns collision readiness and Character:Move owns accepted movement.
Navigation supplies conservative route preparation and conditional intent admission.
Source presence is not qualification; consult the separate execution ledger.

One lazily configured NavigationManager per population owns one bounded grid/profile,
at most128 retained query slots and Main-only world watches. A shared two-worker
JobSystem per binding state admits at most four jobs. Cancellation and replacement
retain draining jobs until they physically finish. Main polls shared completion
objects with acquire/release publication. Workers hold copied values, immutable
grids and cancellation/result objects, never live engine or Lua pointers. They
assert Worker execution domain. Shutdown cancels and drains before releasing jobs.

Main incrementally captures at most8192 scene nodes/1024 colliding boxes. Only
anchored, unrotated ordinary Box Parts with default groups/masks qualify. The empty
built-in Terrain is allowed; source/nonempty Terrain, colliding meshes, BlockGrid,
dynamic bodies and unknown providers remain unavailable. WorldRoot must prove
current accepted Part collision before immutable rasterization. Missing collision
is never treated as open space. Capture visits Character subtrees only to retain
bounded generation-safe actor IDs; their geometry is excluded from rasterization.
Those IDs classify retirement even after Parent detachment without rebuilding the
grid. Separate static membership still invalidates geometry moved into a Character.

At most128×128 cells reserve the whole cell footprint plus capsule radius and
margin, under one flat support face. This conservatively rejects some traversable
seams and narrow gaps. Four-neighbor A* has a finite expansion budget and at most256
waypoints. Partial, unreachable, blocked and out-of-bounds outcomes are explicit;
goals are not projected elsewhere. Actual Character movement remains authoritative
and may encounter actors that the static grid intentionally excludes.

Requests capture durable identity, handle/scope, ownership epoch, body epoch/real
ObjectId, intent revision, geometry/profile generation, start and goal. Ordinary
record data/activity changes are allowed. Same-body intent replacement, body loss,
ownership transfer, removal/reuse, geometry changes or incompatible dimensions
reject stale work. Initial adoption also rejects a changed start. Each native
waypoint revalidates the ticket and prior accepted arrival, then conditionally
sets the existing movement intent and records its new revision. Navigation never
moves Instances. An unconfigured population creates no navigation workers or
per-person metadata, and service never scans dormant population storage.

Main navigation service has its own aggregate1ms cooperative budget,128 capture
visits/64 request visits and two dispatches per Engine turn, with rotating owner
admission. AI1 activities and AI2A transition/movement budgets remain separate.
Neither native operations nor a Lua callback is hard-preempted. Pause makes no
new dispatch/adoption/following; already dispatched immutable work may finish.

PopulationNavigation is ordinary replaceable Luau. AI2D's
[targeted reads](AI2DNavigationReads.md) avoid recurring full path/body projection;
explicit full inspection remains available. It holds physical actors during
planning, follows validated waypoints, observes accepted positions and distinguishes
logical from physical travel. PopulationLocomotion still performs actual movement;
logical movement remains an explicit game-owned operation. Obstruction is an
outcome, not automatic infinite replanning. Games choose retries after dependency
changes and release retained tickets. Runtime routes are not durable checkpoints.

The existing Studio handoff gains route/geometry/intent fields through its owners;
no Explorer, Properties, Host or rendering implementation is replaced. See the
[API](AI2BLuauAPI.md), [decision](../../docs/adr/AI2B-resident-navigation.md) and
[handoff](AI2BStudioHandoff.md). Crowds, arbitrary walkability, streamed Terrain,
behavior frameworks, distributed ownership and game-specific AI remain deferred.

The [execution ledger](../Validation/AI2BQualification.md) records the accepted
resident tier and remaining limits. Metadata diagnostics estimate container/node
ownership, excluding allocator headers, signal objects and thread stacks; process
private observations have broader scope. One profile requires upright physical
capsules at the configured flat height; slopes and rotated supports fail closed.
