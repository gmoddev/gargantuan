---
status: accepted
owner: runtime
date: 2026-12-04
scope: Resident flat ordinary-Part navigation; execution acceptance is separate
---

# AI2B: bounded resident navigation from immutable geometry

Start at qualified AI2A `6e84b82bc`. Its evidence and conditional dormant-tail
verdict remain historical facts. This decision adds route preparation and intent
admission, without replacing population, physics, Character movement or jobs.

## Representation and geometry ownership

The first tier is an explicitly configured finite horizontal grid, at most
128×128 cells, one capsule profile per population. A derived snapshot admits only
fully resident, anchored, axis-aligned ordinary Box Parts with default collision
groups/masks. Empty built-in Terrain is allowed; source Terrain, BlockGrid,
colliding MeshParts, slopes, dynamic rigid geometry and other providers fail closed.
Navigation is not a new collision authority. Main checks WorldRoot's accepted
collision readiness and copies bounded boxes; workers never read live Instances.

Each cell conservatively reserves its entire square plus capsule radius and a
margin, and requires one flat support face covering that footprint. Obstacles
intersecting the capsule's vertical interval block the cell. Four-neighbor travel
through adjoining clear cells is supported by those same conservative footprints.
This deliberately rejects some physically possible narrow passages and seams.
Actual movement still uses Character:Move and can be obstructed by actors.

Main observes bounded world hierarchy/property dependencies. A geometry generation
changes before stale paths can be admitted. Character subtrees are visited only
for bounded exact actor membership and excluded from static rasterization. IDs
survive Parent detachment through removal notifications, so body retirement does
not rebuild navigation. Separate static membership retains real geometry removals.
This is not crowd avoidance. Changed static obstacles invalidate routes; preparation
converges after geometry quiesces. Unsupported Terrain changes remain unavailable.
Preparation visits a bounded number of scene nodes per turn, then uses immutable
worker rasterization with an explicit touched-cell ceiling. Unchanged unavailable
dependencies are not retried each frame.

## Work, identity and lifetime

One lazily started two-worker JobSystem per population binding state provides at
most four admitted jobs, including preparation. Up to128 retained request slots
per configured population include canceled jobs that have not physically completed.
Replacement cannot discard draining ownership and then admit unbounded new jobs.
Worker inputs contain only copied values, immutable grids and cancellation/results
owned independently of Main. Workers cannot retain a DataModel, Character, live
population owner or Lua state. Main polls bounded completion slots; there are no
worker callbacks into game code and no coroutine per person.

Requests capture population handle/scope, durable individual, ownership epoch,
embodiment epoch/real Character identity, movement-intent revision, geometry/profile
generation, target and start. Ordinary data/activity revisions do not cancel an
otherwise valid route. A new native intent revision supplies the stronger seam
required by actual asynchronous results: replacing an intent on the same body
invalidates older navigation work. Main validates before completion and before
each waypoint, and updates the expected intent revision after its own admission.
Moving away from the captured start before initial adoption returns StartChanged.

A* is cardinal, bounded by configured expansion count and256 output waypoints.
Results distinguish Ready, Partial, Unreachable, blocked/out-of-bounds endpoints,
unavailable geometry, changed geometry, stale lifetime/intent, cancellation and
capacity. Partial means a bounded prefix, not successful arrival. Targets are not
silently projected to unrelated positions. Logical queries are possible without
physical bodies; logical traversal is never reported as observed physical travel.

Navigation Main service has count/elapsed budgets separate from due activities,
body transitions and movement. Budgets are cooperative, not hard preemption.
Pause admits no new preparation, dispatch, completion adoption or following;
already dispatched immutable work may finish. Shutdown cancels admission and owns
draining until bounded jobs finish before the existing worker pool is destroyed.

## Game and creator boundary

An ordinary replaceable PopulationNavigation ModuleScript follows bounded routes
through existing epoch-conditional movement intent. Its request/step/stop policy
remains game-owned. The existing PopulationLocomotion policy executes physical or
explicit logical movement. Route status and accepted physical progress are distinct.
No native gameplay controller, automatic rerouting storm, perception or combat is
introduced. A game chooses when changed dependencies justify another request.

Studio receives an extension to its existing stable-individual handoff: route
ticket, geometry/profile generation, intent revision, status and bounded path/
queue observations. Its existing owners retain Explorer, selection, Properties,
Host/Adapter and retirement. No fake Instances, new UI implementation or unqualified
Rendering8 pairing is introduced. Runtime requests are not durable checkpoints.

## Acceptance

Qualify actual Engine/Server-Luau routing around resident obstacles, partial and
unreachable results, cancellation/replacement, same-body intent changes, body and
record reuse, geometry invalidation, pause, pressure/fairness, finite recovery and
complete shutdown. Measure preparation, query/worker/completion costs and ages,
path/scratch/native/Luau/process memory, actual movement and EngineStep tails with
independent record, active-work, request and body counts. Compare direct, authored
and planned routes with delivered work explicit. Preserve adverse results.
Navigation does not certify general walkability, streamed worlds, physical-network
scale, GPU presentation, Studio consumers, checkpoints or distributed ownership.
