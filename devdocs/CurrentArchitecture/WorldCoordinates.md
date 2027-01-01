---
status: current
owner: runtime
last_verified: 2027-01-01
related_code:
  - include/gargantuan/runtime/WorldCoordinates.hpp
  - include/gargantuan/assets/CoordinateScene.hpp
  - src/classes/Character.cpp
  - src/classes/WorldRoot.cpp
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
The unmodified physics profile still integrates ordinary dynamic rigid bodies
locally. Do not infer arbitrary-range rigid-body precision from Character tests.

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
axis. Other primitives retain their existing shape intersection rules. At an
equal distance a physical blocker wins, then the first grid by ObjectId.

The coordinate path visits at most 4,096 grid owners. It retains 4,096 cell
visits per grid and shares an aggregate 65,536 visits and 32,768 triangles
across the request. An unavailable grid or exhausted budget fails the query.
Ordinary local ray and single-grid APIs keep their previous behavior. Local
physical queries and the returned hit point still have float precision. Use
the returned owner and integer cell for edits.

Each immutable render publication carries its frame. Reject a mismatched
incremental publication before mutating projection state. A complete publication
re-establishes the frame after a domain switch. GPU object layout stays local.

## Persistence

Use `SerializeCoordinateScene` and `DeserializeCoordinateScene` on the native
owner. The JSON root version is 9. `WorldCoordinates` holds `BaseVersion`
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
Refuse
mismatch and insufficient frame budgets before allocating a gameplay Player.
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

Run CTest cases `gargantuan_world_coordinates`, `gargantuan_ember_coordinates`,
`gargantuan_character_networking`, `gargantuan_coordinate_session`,
`gargantuan_spatial_transfer`, `gargantuan_spatial_session_transfer`,
`gargantuan_spatial_session_transfer_gns`, `gargantuan_authenticated_spatial_protocol`
and `GameSessionTests`.
Check signed ±10, ±100, ±1,000 and ±10,000 km, the zero reference, 1,000
steps in each direction, blocked motion, signed power boundaries and 64 signed
1 mm probes per nonzero magnitude across both signs and independent grid owners. Exercise activation
changes, stale publications, precise pose loading, invalid documents, malformed
frames and rejected peers. Ember Basin requires identical active sectors,
per-tick edits and saved bytes to the compact control.
