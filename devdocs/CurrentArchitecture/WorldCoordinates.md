---
status: current
owner: runtime
last_verified: 2027-01-01
related_code:
  - include/gargantuan/runtime/WorldCoordinates.hpp
  - include/gargantuan/assets/CoordinateScene.hpp
  - src/classes/Character.cpp
  - src/classes/WorldRoot.cpp
  - include/gargantuan/physics/PhysicsBackend.hpp
  - src/physics/Box3DPhysicsBackend.cpp
  - tests/ContinuousPhysicsTests.cpp
  - tests/AnimationFoundationTests.cpp
  - src/network/CharacterProtocol.cpp
  - src/network/GameSession.cpp
  - src/assets/InstanceSerialization.cpp
  - tests/WorldCoordinatesTests.cpp
  - tests/EmberCoordinateTests.cpp
---

# Native coordinate precision profile

This branch implements an opt-in qualification path. See the
[proposed decision](../../docs/adr/WorldCoordinatePrecision.md).
An absent reference is the compact profile. An explicitly selected zero
reference uses the precision profile. The distinction matters for input,
save and protocol compatibility.

## Coordinates and authority

Call `DataModel::InitializeWorldOrigin` before publishing its identity or
creating children. The reference is a signed integer triple in metres, at most
2²⁴ per axis in magnitude. Local points admitted by the coordinate APIs must
be within ±2,048 m on each axis. These are admission bounds. Accuracy varies
with solver, contact span, camera zoom and the interaction being tested.

`WorldOrigin::Near` chooses a reference on a 128 m lattice for a new capture.
The interval is half open from −64 inclusive to +64 exclusive. This operation
cannot move a live body. Position differences use double before the local
projection. Spatial regions can overlap. A `WorldFrame` contains the reference,
DataModel ObjectId, WorldRoot ObjectId and spatial activation. Reattachment
invalidates previous receipts. The object and its effective domain still own
movement and edits. A camera switch cannot change that domain.

In an opted-in world, Character movement uses its exact local translation
plus the displacement accepted by the swept capsule and contact corrections.
Collision queries use local shape data. A projected CFrame change fires the
existing simulation notifications. A change below the projection resolution
still participates in state publication, with no synthetic property change.
An intentional local placement that changes position replaces the previous
translation. Presentation corrections never become authoritative coordinates.
A detached Character with a precise translation must retain its explicit
source reference. On first adoption, check the entire subtree against the
destination before changing ownership. Reject a missing, incompatible or
oversized translation. Compact projects retain their original placement range.

The unmodified physics profile still integrates ordinary dynamic rigid bodies
locally. Do not infer arbitrary-range rigid-body precision from Character tests.

## Continuous physics qualification

Configure a **separate build directory** with `BOX3D_DOUBLE_PRECISION=ON`.
The pinned library then keeps solver positions as binary64 and vectors as
binary32. This is a binary-wide library choice. Do not mix its headers,
objects or static libraries with the ordinary build. The default remains off.

`PhysicsWorld::GetWorldTranslation` borrows the optional synchronous
`IPhysicsTranslation` capability. The ordinary solver returns null.
Small body movement retains the ordinary CFrame signal threshold. If a
motion leaves a different rounded position in the graph, the owning world
records that projection in the current mixed-solver body. A material edit
that carries the retained graph position cannot replace solver motion.
A different authored position is honored even below the signal threshold.
A successful body update, a new motion or body destruction retires the
previous hint. Compact worlds do not report withheld projections.

A reference supplied to this interface is in **solver coordinates**. A solver
in a WorldRoot already uses coordinates relative to the DataModel reference.
An independent solver can operate directly in absolute metres.

- `CreateBodyIn` and `UpdateBodyIn` take one reference, an exact local point
  and a matching float projection. The supported primitive sizes are 0.01 to
  256 m per component. Mesh and compound creation keep their earlier path.
  A referenced body rejects an ordinary descriptor update and an ordinary
  point impulse. `ApplyImpulseIn` requires the body and application point in
  the same local window. Existing force, velocity, CCD, sleep and joint rules
  continue to apply to one native body.
- `GetBodyPosition` reads that body's current point directly in solver
  coordinates. Motion notifications and `GetBodyState` remain projected.
  Never reconstruct a precise position from a motion notification.
- `RaycastIn` and `MoveKinematicCapsuleIn` validate both ends and the input
  projection. The caller can choose a fresh reference for the next call and
  project the result into another view. A reference choice makes no pose
  writes, replacements, joint changes or hierarchy edits. Coverage tests use
  local coordinates. Keep ordinary physics, terrain and ownership validation
  when moving a gameplay actor.
- The solver entry points use the same ±2,048 m local envelope and cap the
  requested solver point at ±2²⁴ m per axis. The integrator does not install a
  boundary wall. A body outside this range has no qualified position read.
  Callers must bound motion and reject missing data. This interface does not
  extend terrain, water, mesh cooking, streaming or gameplay acceptance bounds.

For an ordinary synchronized rigid part, `WorldRoot::ReadPhysicsWorldPosition`
checks scope, domain, activation, body ownership and synchronization before it
returns a global point. A pending edit requires the ordinary synchronization
pass. Precision world rays use the exact start on the mixed backend.
For a moving view, use `WorldRoot::ProjectPhysicsBody` on the owning thread.
When several views need the same pose, take one `CapturePhysicsBody` sample
per body and call `Project` for each view. A sample owns only values. Its
projection never contacts the live world or subtracts rounded CFrames.
Keep the frame, ObjectId and chosen view with the observed point, local
CFrame, velocities and sleep state. This read can follow a synchronized rigid
body beyond the fixed gameplay window. The solver displacement must remain in
its own range. The combination of that displacement and the difference of the
two integer references must fit in the view. Read the pose again for the next
tick. A held value describes a past observation and grants no write authority.

These operations do not extend the fixed gameplay window. The coordinate
scene describes the authored rigid pose. It does not checkpoint the mixed
solver, its velocities, residuals, contacts or constraint state.

## Scripting, rendering and discrete edits

Luau keeps Vector3 and CFrame local. The following methods require
`ReadDataModel` on a live precision world. Coordinates passed as three numbers
are absolute metres. Local projections and ray results retain the existing
types and units.

| Call | Result |
| --- | --- |
| `World:ToWorldPosition(Local)` | Three numbers computed from the local Vector3 and active reference |
| `World:ToLocalPosition(X, Y, Z)` | A Vector3 after checked subtraction |
| `World:RaycastWorld(X, Y, Z, Direction, Params?)` | The ordinary local hit record or nil |
| `Actor:GetWorldPosition()` | Three numbers from the authoritative translation |

These methods add no property write or gameplay authority. Terrain coverage,
ray filtering, current cell admission and revision checks still apply. The
Ember Basin replay carries absolute tool positions to the active frame,
then checks reach, occupancy and the live hit before the same edit gateway.
Its recipe already saves discrete cells relative to the authored map. The
recipe format stays unchanged.

For a coordinate ray including grids, synchronize collision and build the
ordinary filter. Query physical blockers separately. Traverse each admitted
grid with the original double ray in cell space, checking the installed page
coverage. For cubes a stationary axis uses the half-open interval `[min,max)`.
The positive cell owns the exact seam. A signed axis-aligned face can lose
the side of a neighboring number even after a double subtraction. Compare the
original coordinate to that face before accepting an exact integer on that
axis. Other primitives retain their existing shape intersection rules.

Resolve the physical hit under its existing filter. If that hit and a grid
cell both exist, compare the distances at the resolution returned by the
physics API. A physical blocker wins a tie. For an axis-aligned box face,
compute its plane distance from the synchronized solver and the same double
segment used for the grid. This avoids ordering a coincident face by a rounded
ray start or by the native float fraction. Other surfaces use their reported
distance. Compare two grid distances in double, then prefer the first grid by
ObjectId.

The coordinate path visits at most 4,096 grid owners. It retains 4,096 cell
visits per grid and shares an aggregate 65,536 visits and 32,768 triangles
across the request. A fully installed grid with up to eight occupied leaves
can rule out a segment by checking the closed bounds of those leaves first.
This uses at most 32,768 leaf checks across all owners. Touching and
uncertain cases keep the ordinary traversal. A partial replica always
checks traversed pages, including air. An unavailable grid or exhausted
budget fails the query. Ordinary local ray and single-grid APIs keep their
previous behavior. Local physical queries and the returned hit point still
have float precision. Use the returned owner and integer cell for edits.

Each immutable render publication carries its frame. Reject a mismatched
incremental publication before mutating projection state. A complete publication
re-establishes the frame after a domain switch. GPU object layout stays local.
The ordinary renderer, animated attachments and audio listener consume the
same fixed local projection. A moving rigid-body view is a separate native
observation. It does not recenter the renderer or listener.

## Persistence

Use `SerializeCoordinateScene` and `DeserializeCoordinateScene` on the native
owner. To discover external dependencies, `InspectCoordinateScene` checks
the bounded header, terrain bindings and grid requirements before object
construction. Supply the same document bytes to the reader. Resolve each
dependency with the existing project or package owner's admission and size
checks. The inspection does not grant access, validate scene properties or
prove that the dependencies exist. The JSON root version is 9. `WorldCoordinates` holds `BaseVersion`
(5 through 8), `MetresPerUnit` (integer 1) and `Origin` (three signed integer
metres). The underlying [document rules](ProjectPersistenceV5.md), terrain
callbacks and grid closure checks still apply. Each serialized Character node
has `LocalPosition64`, 48 lowercase hexadecimal digits. Each group of 16 is
the IEEE 754 binary64 bit pattern, high digit first, in X, Y, Z order.
The local projection must agree with the admitted CFrame. References use
the existing document-local NodeIds. Reopening allocates fresh ObjectIds.

The explicit reader rejects repeated JSON keys after escape decoding.
The ordinary project reader rejects this version. The ordinary JSON and GAS
writers reject an opted-in root. Local template cloning cannot silently drop a
precise actor translation. Standalone snapshot v6 and individual object capture
reject an opted-in DataModel. The internal structural session path requires a
matching session reference. The precision path does not convert packages,
EditorHost history, general-purpose player data or a game's own storage scheme.

## Development loopback protocol

Both native endpoints must select the same valid `GameSessionConfiguration::Origin`.
The server's DataModel must agree. GSES 23 appends three little-endian signed
32-bit coordinates to the v2 hello, acceptance and ready shapes. GSES 24
appends the same coordinates to the v17 spatial shapes, preserving the terrain
binding and authorized audience. Both sides must agree on the spatial bit.
Refuse mismatch and insufficient frame budgets before allocating a gameplay
Player.
The receiver sets the admitted reference before constructing the initial
structural graph, including preflight and rollback. The structural projection
keeps local CFrames. Character state carries the precise translation.

GCHR 6 is for state frames only. The 34-byte v4 header is followed by the
three signed coordinates. For every state the three local float32 position
components become binary64, making 86 bytes per state plus 72 for an active
action. At 1,200 bytes, 13 ordinary states or 7 active-action states fit.
A frame must use one profile throughout. The receiver checks the reference
before processing any state. Materialization epoch, channel, state sequence,
control, action and correction checks remain in force. Legacy unframed states
are refused in precision sessions. Compact frames retain the 34-byte header
and 74-byte states.

A spatial offer and its replies retain the GST2 tag and use version 4 in a
precision session. After the optional controller facts, before the collision
digest, add the three signed coordinates and, for a controller only, three
little-endian binary64 components of its exact local source position. Rigid
transfers use their existing local poses. All destination poses use the admitted
local CFrame. Match the precise controller position to its rounded projection
and to the held offer. Install a correction only under the existing checkpoint
guard. Recheck the source, landing, epoch and authority at commit. A change
smaller than one local float step can invalidate an offer. Compact transfers
keep version 3.

The development profiles exclude authenticated, packaged, external, pooled
service and shared grid asset sessions. Terrain bootstrap requires the spatial
profile and its existing limits. Do not substitute a development session for
hosted admission.

## Repeatable checks

Run `gargantuan_continuous_physics` on both builds. The default must report
the capability unavailable. The other build exercises moving references,
impulses, projections, signed rays, thin-wall CCD, constraints, sleeping stacks
and readback after material edits. Run the 40,000 km out-and-back sweep
twice. The ungated route must be exact. In the other run, stop at each thin
gate, verify the owner and remove that gate. Every free sweep must match its
actual binary32 command. Check the completed route against the intended
metres within the rounding of the remaining distance after a contact.
Follow a live body in two views on a 200 km round trip plus 1,000
one-millimetre steps in each direction at the far end. Update friction during
the fine steps. Check the view even when the legacy CFrame stays unchanged.
Run `gargantuan_animation_foundation` to compare the actual semantic joint,
socket and captured stereo output at nine placements. The optional
[Ember Basin worker](../../samples/EmberBasin/README.md) checks offscreen
rendering and the reference on every publication.

Run CTest cases `gargantuan_world_coordinates`, `gargantuan_ember_coordinates`,
`gargantuan_character_networking`, `gargantuan_coordinate_session`,
`gargantuan_spatial_transfer`, `gargantuan_spatial_session_transfer`,
`gargantuan_spatial_session_transfer_gns`, `gargantuan_authenticated_spatial_protocol`
and `GameSessionTests`.
Check signed ±10, ±100, ±1,000 and ±10,000 km, the zero reference, 1,000
steps in each direction, blocked motion, signed power boundaries and 64 signed
1 mm probes per nonzero magnitude across both signs and independent grid owners. Exercise activation
changes, stale publications, precise pose loading, invalid documents, malformed
frames and rejected peers. Reopen a scene with separate Workspace and
SpatialRegion terrain manifests and a segmented grid. Reject partial,
corrupt or foreign dependencies without returning a graph or pending links.
Ember Basin requires identical active sectors,
per-tick edits and saved bytes to the compact control. Verify physical
priority at coincident grid and box faces, a 1 mm gap in either order and
the difference between an admitted last cell and a one-cell overrun.
Exercise a 512 m pick across 128 independent owners, a hit at a negative
leaf boundary and an absent replica page on a ray that misses known solids.
