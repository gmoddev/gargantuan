---
status: qualified-with-explicit-scope
owner: runtime
last_verified: 2026-12-04
related_code:
  - include/gargantuan/population/Embodiment.hpp
  - src/population/Embodiment.cpp
  - src/scripting/LibPopulation.cpp
  - assets/runtime/PopulationLocomotion.luau
  - assets/runtime/PopulationEmbodimentPolicy.luau
related_adrs:
  - docs/adr/AI2A-embodiment-lifecycle.md
---

# AI Foundation 2A: temporary physical representations

This foundation extends final qualified AI1 `bb2e2564d`. Qualification receipts,
measured capacity and remaining gates belong in the separate validation ledger;
source presence is not a passing qualification result. AI1's records, scheduler,
zones, public authority and exact identity formats remain the population owner.
Read the [qualification verdict](../Validation/AI2AQualification.md) before treating
the measured headless tier as a broader performance or presentation guarantee.

## Ownership and admission

`EmbodimentManager` is a Main-owned sparse projection of one `PopulationRuntime`
and one DataModel. A population record is the individual; a `KinematicCharacter`
is an optional temporary representation. It needs no Player or possession lease.
There is no native NPC controller, replacement replication system or new store.

| Identity or state | Owner and meaning |
| --- | --- |
| Durable World/Individual | Existing game-assigned AI1 identity. Survives body replacement. |
| Population handle | Existing scope/slot/generation; removal invalidates it. |
| Record revision | Existing optimistic mutation contract; ordinary activity changes can advance it. |
| Embodiment epoch | Monotonic owner-local representation lifetime; delayed work must match it. |
| Character ObjectId | Actual DataModel object slot/generation, distinct from the individual. |
| Logical position | Population owner; physical admission owns synchronization while preparing, embodied or retiring. |
| Physical pose | Accepted Character transform under existing Character movement admission. |
| Intent | Sparse epoch-conditional Stop/Direction/Destination request; game policy interprets it. |
| Fidelity, activities, game bytes | Existing population record and scheduler; embodiment does not redefine them. |

Promotion checks the current record revision at request admission and again
before installing the body. A changed record can explicitly deny pending work;
the caller inspects fresh state and decides whether to retry. No old preparation
result can overwrite new state. Exactly one manager entry exists per live handle.
The physical association commits only after template validation, bounded placement,
clone assembly and attachment to the intended live world succeed. Failure destroys
any candidate body and preserves the individual, game bytes and activities.

The initial authored convention places reusable Character definitions in an
ordinary Folder under existing ReplicatedStorage, outside every WorldRoot in the
same DataModel. The sample uses `game.ReplicatedStorage.PopulationAssets`.
The inherited replicated-service policy keeps these templates structural rather
than runtime Character candidates. This is neither a new service nor an identity mechanism.
Games resolve the definition from their authored template convention and pass the
actual Instance. Clone uses existing schema-aware serialization/reference repair;
each live clone has independent mutable state. Script and Remote descendants are
not admitted as template behavior. Policy is composed separately.

Authored definitions use ordinary Project serialization and document-local
reference repair, including the Character's actual RootPart reference. Packaging
uses the existing PackageBuilder, compiled-code catalog and packaged content
provider. It introduces no population-specific scene codec or loader authority.
The qualification includes a real trusted compiled package, relocation with its
captured disposable authoring path unavailable, reference resolution and execution
of the loaded saved settlement in the headless Server-domain Engine. That proof
does not launch a graphical Player or hide every other source asset on the host.
Runtime population records and physical bodies are not durable checkpoints.

CapsuleRadius and CapsuleHeight are existing runtime-only Character fields. Native
assembly captures their validated values and explicitly sets them on the detached
clone before parenting; the saved-property clone codec does not copy them. Both
placement passes use that captured geometry and reject callback dimension changes
before another physics query. Games reconstruct runtime tuning from their own
saved configuration after reopen. This changes neither native persistence nor
replication schema. Custom dimensions are qualified for authoritative NPC movement;
the narrow client/network proof uses defaults, without a custom prediction claim.

## Lifecycle and continuity

The observable states are Abstract, Preparing, Embodied, Retiring and Denied.
Requests enqueue explicit bounded work. Denials carry a typed reason and are not
automatically retried each frame. Pending cancellation, record removal, unexpected
body destruction and owner shutdown use the same retirement mechanism. A stale
epoch cannot change a successor body. Denied entries retain their typed outcome
until retry, removal or owner retirement within the sparse-entry ceiling.
Abstract Stop entries can expire after residence; this is not a durable event log.

`Population:Update` refuses a changed logical position while Preparing, Embodied
or Retiring. Game policy may still update fidelity, opaque data and activities;
there is no second logical movement owner. Native synchronization reads the latest
record revision and copies accepted physical position without overwriting unrelated
fields. Zone membership continues to derive from current logical position and the
existing overlapping-zone definitions. It is sampled, not a swept zone-crossing
history. Partitions remain exclusive simulation ownership, independent of zones.

Normal retirement captures the accepted Character pose, destroys the body, clears
its exact association and preserves movement intent for an explicit abstract policy
to resume. Actual velocity is reset; no unexecuted displacement becomes debt.
Cancellation, removal and shutdown clear movement intent. Interactions can pin
an epoch to prevent ordinary policy demotion; games own interaction completion
and release. Minimum residence and distinct promote/demote distance thresholds
prevent ordinary threshold flapping. Fidelity alone never forces a body.

Opaque game bytes remain with the individual. Games project selected state onto
the newly observed Character before starting its movement, and recover selected
gameplay state before requesting retirement. The Engine does not automatically
copy health, relationships or arbitrary properties between representations, and
these explicit game operations are not a transaction over arbitrary Luau effects.
If a game projects opaque bytes onto ordinary replicated Character Attributes,
that is an explicit game publication choice; private population storage does not
automatically publish those bytes.

## Placement boundary

Initial admission targets fully resident ordinary Workspace geometry. Missing or
unsupported collision providers are unavailable, not empty space. The manager
validates a capped scene traversal, performs a neutral capsule ground cast and
clearance query using the definition's dimensions, and rejects missing support,
occupied positions or excessive vertical correction. A separate bounded capsule
occupancy check includes existing Characters whose visual RootPart is noncolliding.
Sequential admission sees earlier accepted bodies in the same burst.

The owning WorldRoot confirms current accepted collision for all required resident
Parts after its existing safe point. Failed body creation/update is unavailable.
Placement queries use the existing Character mover's collidable/controller-group
semantics. A successful convex support downcast permits excluding that exact
support body from tolerance-sensitive overlap; child colliders remain included.
An overlap preflight rejects known starting obstruction before the backend cast;
the existing neutral capsule mover supplies final accepted contact correction.
After attaching a provisional clone, ordinary hierarchy callbacks can cancel,
destroy/reparent it, change the record or alter geometry. Promotion rechecks the
current transition, record, body and placement before association. Provisional
graphs stay owned during bounded cleanup. Owner service pins a snapshot across
callbacks so newly created owners begin service on the next Engine turn.

It does not search an unrelated spawn point. Placement rechecks the live world at
admission; a template or geometry mutation may deny preparation. Abstract travel
and direct destination steering provide no route-clearance proof. Streamed Terrain,
navigation, crowd avoidance and cross-space ownership belong to later foundations.

Initial controller facts are zero-velocity provisional defaults (up floor normal
and Grounded=true). The first ordinary movement policy call refreshes actual
contact/floor facts. Current execution qualification uses flat resident support;
it does not establish initial sloped-support facts or a general walkability policy.

## Scheduling and replaceable movement

Each owner has finite sparse metadata and physical-body ceilings. Native transition
and synchronization service runs in `StepPopulationBindings` before PreSimulation,
using count, visit and cooperative elapsed budgets separate from AI1 due activities.
The binding reserves equal per-owner shares of 1,024 active visits, eight transitions
and 2 ms of native service per Engine turn. A separate 1,024-visit/2 ms allowance
charges batched Luau movement processing. AI1 retains its independent 256-event,
4,096-selection-visit and 2 ms category. These are cooperative checks between
operations, not preemption of cloning, allocation, physics or a Lua callback.

No service searches all persistent people for bodies. It visits the sparse explicit
intent/transition/physical set. Promotion policy consumes caller-supplied bounded
candidates and bounded active pages; AI1 zone queries remain capped slot scans,
not a nearest-neighbor spatial index. No automatic full-population proximity scan
or periodic dormant maintenance is added.

`PopulationLocomotion` is an ordinary replaceable ModuleScript. One batch computes
direct horizontal steering and gravity and calls the existing `Character:Move`.
Requested motion, accepted motion, obstruction and arrival remain distinct.
`StepAbstract` explicitly updates logical position only under abstract ownership.
There is no per-person coroutine. Public Process callbacks retain Server/Main
capability checks, disallow task yields/reentry and use the existing gameplay
deadline. Movement error handling does not roll back prior accepted moves.

The modules are distributed as ordinary runtime resources and copied into the
authored sample as ordinary ModuleScripts. They do not depend on default Player
assembly being enabled and gain no special privilege from shipped provenance.

## Animation, networking and creator boundaries

Existing Animator, immutable canonical assets and Character presentation own
animation. Tracks and GPU resources are not serialized population state. Template
admission does not imply a GPU-present frame or Rendering8 prepared-resource
qualification. Complexity and animation measurements must identify their exact tier.
Extra anchored Part descendants measure hierarchy/assembly complexity; Character
motion synchronizes only RootPart, so that tier is not a multipart moving accessory
assembly. The skinned RootPart tier measures a coherent moving rig separately.

A body in Workspace uses existing structural relevance and Character publication.
Population records, private game bytes, intent and virtual individual identities
are not automatically client publications. Character network cadence does not
reduce authoritative population or movement simulation frequency.

The [Studio handoff](AI2AStudioHandoff.md) is an explicit bounded DTO/selection
contract. No new Explorer or Properties implementation is part of this change.
The individual remains the primary selection across body replacement; locate is
a separately generation-validated read-only action on the current real body.

## Navigation successor seam

AI2B may compute routes asynchronously from immutable captured inputs. Results
must carry population scope/handle, record or intent revision, embodiment epoch,
target/world and geometry dependency versions. Main revalidates before updating
intent. Arrival, obstruction and stale/canceled results remain explicit. No worker
may retain a live Character pointer or become a second movement authority.
