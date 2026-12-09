---
status: current
owner: physics
last_verified: 2026-11-07
related_code:
  - include/gargantuan/physics/PhysicsTypes.hpp
  - src/physics/Box3DPhysicsBackend.cpp
  - assets/classes/JointConstraint.luau
  - src/classes/JointConstraint.cpp
  - src/classes/WorldRoot.cpp
  - tests/PhysicsBackendTests.cpp
---

# Physics constraint expansion

`JointConstraint` extends the existing reflected `Constraint` class. The class
can be created by Luau, Studio's schema editor, persistence and replication
through the normal generated class metadata. `Attachment0` and `Attachment1`
must each be direct children of distinct live `BasePart`s in the same
`WorldRoot` as the constraint. Each attachment's local `CFrame` is the local
joint frame. Reparenting an attachment or changing its frame schedules a
pre-step replacement. Endpoints are resolved to generation-safe neutral body
IDs; detached, destroyed, cross-world and identical endpoints cannot create a
joint.

`Constraint.Active` requires the constraint and both attachment Parts to
resolve to the same available world. Detaching a named SpatialRegion makes
the joint inactive even when all three still inherit that chart. Reattaching
the region restores participation when its endpoints still qualify. An active
joint spanning two Parts must be disabled before moving just one endpoint to
another chart. Moving the whole constrained assembly together is also supported.

`JointType` accepts the exact strings `Weld`, `BallSocket`, `Hinge`, `Slider` and
`Distance`; an unsupported value is rejected at the reflected setter before
the authored property changes. An attachment-authored weld fixes the relative
position and orientation of both local frames. Supply frames with the same world
pose to preserve the parts' existing separation and rotation. This explicit
`JointConstraint` path does not change the legacy `WeldConstraint` behavior in
KI-PHY-001. A ball socket fixes the two frame origins and permits free
rotation. A hinge fixes their origins and allows rotation about each frame's
local z-axis. A slider allows translation along frame A's local x-axis without
relative rotation. A distance joint connects the two frame origins at
`RestLength` world units. `SpringFrequency > 0` enables a distance spring;
zero gives a rigid distance. `SpringDamping` is a dimensionless damping ratio.

`EnableLimit` activates `LowerLimit` and `UpperLimit` on hinges (radians),
sliders (world units), and distance springs (world units). Distance limits
require the spring to be enabled. `EnableMotor`, `MotorSpeed` and
`MaximumMotorForce` apply to hinges (radians/second and torque) or sliders
(world units/second and force). Ball sockets and welds accept neither limits
nor motors. Distance motors remain outside this slice.

`EnableServo` selects native position-spring control for a hinge or slider.
`TargetPosition` is the hinge angle in radians about the local z-axis, or the
slider translation in world units along frame A's local x-axis. Zero means the
attachment frames coincide in that coordinate; it does not capture the body's
pose when enabling the servo. Set `SpringFrequency` to a positive value up to
15 Hz and `SpringDamping` to a damping ratio from 0 to 2. `EnableMotor` and
`EnableServo` are mutually exclusive. A target beyond an enabled travel limit
is permitted; the physical limit constrains the response. Hinge targets are
bounded to [-3.1, 3.1] radians, slider targets to +/-100,000 world units.
Disabling `EnableServo` leaves its target/frequency/damping as dormant authored
configuration; the native position spring stops without requiring those fields
to be reset. The same values can be re-enabled later.

The position servo uses the existing backend spring-damper, with no Luau
per-frame control callback or authoritative transform assignment. Its spring
force/torque is **not capped by `MaximumMotorForce`**: that property caps only
the velocity motor. The pinned backend does not expose a separate force limit
for its hinge/prismatic spring. These are compliant position springs, not a
force-limited robotics servo or an acceleration-limited trajectory controller.
Creators needing a force-capped controller can instead author velocity targets
and use `MaximumMotorForce`; they retain policy ownership.

The neutral adapter rejects unknown types, non-finite frames and scalars,
non-rigid local rotations, reversed limits, unsupported option combinations,
zero motor force, out-of-range hinge angles and excessive local offsets. It
never passes these descriptions to Box3D. A rejected authored update leaves
the previous live joint in place and emits at most one
`[Physics:Constraint]` diagnostic for that constraint until a valid update
succeeds. Tuning changes use `PhysicsWorld::UpdateConstraint` at the same safe
point. Motor speed/force/enabled state, limits, spring tuning, servo targets,
distance rest length and connected-body collision update the existing native
joint without consuming another admission slot or changing its neutral ID.
Only changed native fields are written. Motor/servo changes wake the connected
bodies; an identical descriptor leaves sleeping bodies asleep. Native setters
retain their own necessary impulse-reset semantics for changed limits or rest
length, while unrelated tuning changes retain the joint's other solver state.

Changing the joint kind, either body endpoint or either attachment frame still
uses candidate-first replacement. A backend without in-place updates retains
that compatibility path. The complete candidate is validated before any native
tuning write; invalid tuning leaves the previous coherent joint unchanged.
Body destruction invalidates attached IDs before body-slot reuse. Joint
creation, replacement and removal occur on WorldRoot's Main-domain safe point;
generated setters only mark dirty intent.

Joint admission has a hard maximum of 4,096 live native joints per world.
`PhysicsWorldConfig::ConstraintLimit` may reduce it, including to zero.
`TryCreateConstraint` reports `ResourceLimit` without changing any live joint;
the ID-returning `CreateConstraint` remains available to existing callers.
The candidate-first structural replacement path needs a free slot. At the configured
limit structural replacement keeps the old joint and a bounded pending intent.
It retries at later physics safe points, so releasing another joint's capacity
can complete the existing edit without another property write. Invalid
descriptions are not retried until a later authored edit. Destroying a body releases all its attached joint
capacity. The cap bounds live native storage; retired generation slots remain
subject to the existing generation exhaustion rule.
Tuning an existing joint remains available at that capacity ceiling.

## Breakable connections

`BreakForce` and `BreakTorque` opt a `JointConstraint` into independent native
reaction thresholds. Zero disables the corresponding threshold; positive finite
values use mass*world-units/second^2 for force and
mass*world-units^2/second^2 for torque. Either threshold reaching or exceeding
its configured value during an awake native solver pass breaks the connection.
These are solver-estimated reactions at the configured timestep/substeps, not
continuous stress integration, fatigue, or engineering failure models. Sleeping
joints produce no threshold events until they wake. Changing a threshold uses
in-place tuning and wakes the connected bodies.

The pinned backend's `b3GetJointReaction` omits `springImpulse` from the slider's
axial force and the hinge's axial torque. Therefore **these thresholds do not
measure total position-servo spring load**. Distance spring reactions and ordinary
weld/motor/limit/support reactions follow their respective native reported
components. A position servo may carry an axial spring load without producing a
break event. The property descriptions expose this limit; creators must not use
these thresholds as an overload fuse for hinge/slider position springs. The
isolated spring-only fixture records this omission without treating it as a
qualified complete-force contract. A future native dependency correction needs
an explicit source/compatibility decision and overload qualification.

The pinned backend already provides joint threshold events. The adapter copies
at most 4,096 events after a completed step, validates the native identity and
its backend-owned record, sorts/deduplicates neutral IDs, then retires those
native joints. It does not poll every joint or publish native pointers. Event
overflow sets `ConstraintEventsTruncated` and the aggregate `EventsTruncated`;
WorldRoot explicitly reports incomplete breakage history. The normal native
event count is bounded by the same 4,096 admitted joints.

Before ordinary motion/contact publication, Main snapshots the matching
`ObjectId`/joint-generation pairs in stable object order, revalidates each pair,
retires its old mapping and commits `Enabled = false` through the usual setter.
A synchronous observer may destroy or reconstruct a mechanism; an old event
cannot disable its replacement. An observer exception is rethrown after all
still-matching broken objects have been disabled. Re-enabling is an explicit
creator repair action; ordinary reconciliation cannot silently recreate a
disabled broken joint. Thresholds and the resulting disabled state use the
existing saved and replicated schema contract. Multiplayer qualification remains
separate from this native/offline behavior.

`TestNativeAndAuthoredConstraintBreakage` covers disabled thresholds, live
threshold changes at capacity, force and torque reactions, stale generations,
one-shot reporting, callback reconstruction, observer exceptions and save/reopen.

Box3D-specific work remains in `Box3DPhysicsBackend.cpp`: spherical,
revolute, prismatic and distance definition translation, frame and parameter
validation, native joint creation and destruction. The reflected class,
neutral description and WorldRoot lifecycle do not expose Box3D handles. A
later backend comparison must reimplement these four translations and repeat
the native motor, spring, limit, identity and authored-lifecycle tests; this
work does not begin a Jolt evaluation.

The example `assets/examples/constraint-mechanics.luau` creates a hinged door,
driven slider and suspended distance spring through the public authoring path.
The physics backend tests additionally author those three mechanisms from
ordinary Luau, step their live WorldRoot, check bounded motion, and save/reopen
the authored references and parameters.
Saved attachment references use the document-local v5 project persistence
contract, so reopen resolves them to the newly loaded attachment Instances.

## Position-control workflow and qualification scope

`assets/examples/constraint-mechanics.luau` also authors a servo-driven carriage.
For an existing hinge/slider, a gameplay script can change the target through
the ordinary reflected property path:

```luau
Joint.EnableMotor = false
Joint.SpringFrequency = 4
Joint.SpringDamping = 1
Joint.TargetPosition = 0.75 -- radians for a hinge; world units for a slider
Joint.EnableServo = true
```

As with existing motor properties, individual property writes commit authored
state immediately and coalesce for the next physics safe point; a temporarily
inconsistent combination retains the last accepted native joint until a valid
combination is supplied. These saved and replicated schema fields use the
existing authority, reference and project-format contracts. Adding them does
not qualify multiplayer mechanism presentation or grant client authority.

`TestConstraintRuntimeControl` exercises full-capacity motor reversal, invalid
candidate retention, sleeping/retargeting, hinge travel limits, and slider
convergence at 60/120 Hz with one/four substeps. It also measures an isolated
hinge between dynamic equal-size bodies at mass ratios 1 and 100. The authored
Luau fixture switches a live slider from motor to servo, checks native published
motion and stable identity, and saves/reopens the servo configuration. These
fixtures bound only the measured isolated mechanisms. Contact-heavy assemblies,
large chains, arbitrary scale/mass ratios and multiplayer vehicles need separate
qualification; no production vehicle envelope follows from these controls.

The separate [composed physical vehicle fixture](MechanicalVehicleFoundation.md)
uses these same controls for suspension, steering, powered wheels and braking.
