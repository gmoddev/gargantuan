---
status: current
owner: physics
last_verified: 2026-12-02
related_code:
  - src/classes/WorldRoot.cpp
  - src/classes/WorldRootFluid.cpp
  - src/classes/SoftBodyAttachment.cpp
  - src/physics/Box3DPhysicsBackend.cpp
  - src/physics/XpbdSoftBodyBackend.cpp
  - src/physics/FluidForces.cpp
  - tests/PhysicsBackendTests.cpp
  - tests/PhysicsQualityTests.cpp
  - tests/FluidForcesTests.cpp
  - tests/MechanicalVehicleTests.cpp
  - tests/MechanicalReplicationTests.cpp
related_adrs: []
---

# Advanced physics and mechanical systems

This foundation extends the existing WorldRoot -> PhysicsWorld -> Box3D rigid
boundary and sibling XPBD soft world. It adds no solver replacement, object
identity system, physical worker pool, renderer authority or network ownership
path. Test execution and hardware coverage are recorded separately in the
campaign validation receipt; source presence and an authored fixture are not
platform qualification.

## Source-backed inventory

The starting published checkpoint was
`2d6a87917e1d2fb6e4486eb614c7c914fe4e21f1`. Main-PC development also includes
Groundwork and Rendering 6 changes beyond that checkpoint. The integration
receipt records the immutable candidate parent and the active boundaries
actually inspected. Active external worktrees/builds and mirrored project
`sources/` are not campaign output destinations.

| Capability | Current supported path and implementation status |
| --- | --- |
| Rigid bodies and physical material | Existing BasePart/Part static, dynamic and kinematic bodies; friction/restitution, damping, gravity scale, force/torque/impulse, velocities and sleep controls. Public density/COM/inertia overrides are not added; Part projection currently uses density 0.7. |
| Collision and compounds | Existing primitives, static mesh collision and bounded convex/BlockGrid assemblies; collision groups/masks, sensors and body-level touch aggregation. Native cylinder radius and centering now agree with Size. |
| Queries and CCD | Existing bounded ray/shape casts and overlaps, kinematic capsule motion and moving-body CCD. Query contracts and terrain provider readiness remain unchanged. |
| Fixed, spherical, hinge, slider and distance joints | Existing neutral primitives; explicit attachment-frame `JointConstraint.JointType="Weld"` now exposes a correct authored fixed connection without changing legacy WeldConstraint compatibility. |
| Motors and position servos | Existing velocity motors now tune in place. New native hinge/slider position springs use EnableServo, TargetPosition, SpringFrequency and SpringDamping. Structural edits remain candidate-first replacements; resource denial retains a retry intent. |
| Breakage | Optional native reported-reaction thresholds retire joints and commit Enabled=false on Main. Hinge/slider axial servo-spring impulses are absent from the pinned backend reaction metric: these are not total spring-overload fuses. |
| Cylindrical and universal mechanisms | A slider, hinge and intermediary body can compose linear/axial motion; the vehicle uses this composition. No redundant special class or new universal/gear/pulley solver is added. The pinned native wheel joint remains a future comparative option. |
| Vehicles | A real four-wheel, ten-joint authored mechanism uses suspension servos, steering hinges, motor axles and replaceable Luau attributes/control. Spherical tires avoid a renderer-cylinder geometry mismatch. Qualification is bounded to measured course/contacts, not production automotive simulation. |
| Character motion and moving surfaces | Existing kinematic capsule authority and creator controller remain. This campaign does not add moving-platform velocity metadata, possession authority or a native character motor. |
| Cloth and rubber | Existing fixed-topology XPBD grids/lattices, material compliance, impulse/force queues, bounded jobs and immutable mesh publication. New rigid Attachment targets refresh after each rigid step; destroyed targets disable and clear their pins through committed lifecycle changes. |
| Wind and flexible forces | Authoritative uniform WindVelocity plus native triangle-area/orientation/air-relative pressure, opt-in AirDrag. One global Luau gust policy can update the field. Spatial wind volumes and rigid aerodynamic/lift surfaces are not implemented. |
| Ropes and flexible topology | A qualified authored segmented cable reuses rigid links and ball sockets for a hanging/tethered structure. Cost is one body per link and one joint per connection; self contact is disabled. A narrow cloth ribbon remains a surface. Dedicated centerline rope simulation/rendering, self tangling, tearing and two-way soft/rigid reaction remain separate work. |
| Fluids and buoyancy | New bounded, synchronous immutable provider samples plus a flat provider and eight-cell native Box buoyancy/drag. Surface, normal, density, velocity, time and influence are values independent of water rendering. |
| Lifecycle and authoring | Existing Main safe points, generation-safe native IDs, reflection, mutation, schema discovery, project persistence and supported structural replication. Parameter tuning preserves native joint identity; failure paths retain prior valid state. |
| Scheduling and performance | Existing serialized Main rigid step and bounded XPBD JobSystem. Native rigid parallel task callbacks are not wired by this campaign. No custom solver executor is introduced. Existing stage traces/benchmarks remain, with vehicle and fluid diagnostics added. |
| Quality and authority | New saved/reflected RigidSubsteps controls authoritative rigid work independently of client graphics. Existing soft topology/quality controls and explicit freeze/budget diagnostics remain authoritative configuration. |
| Multiplayer | Existing GameSession, scheduler, codec and replica application carry configuration and poses. Simulated two-client plus late-join tests cover server servo motion, accepted pose propagation and rejected upstream mutation; real vehicle driving/prediction/GNS and networked soft vertices remain separate qualification. |
| Studio | Generic schema property/reference authoring discovers new fields. No dedicated limit, force, COM or fluid-sample visualization is implemented here. |

Detailed contracts are [constraints](PhysicsFoundationConstraints.md),
[body controls](PhysicsFoundationBodyControls.md),
[soft forces and rigid pins](PhysicsWindAndRigidSoftAttachments.md),
[fluid forces](FluidForcesFoundation.md),
[vehicle composition](MechanicalVehicleFoundation.md) and
[replication](AdvancedPhysicsReplication.md).
The [articulated cable](ArticulatedCableFoundation.md) is an explicit rigid-link
approximation rather than a new deformable solver.

## Authoritative configuration and operating envelopes

`WorldRoot.RigidSubsteps` accepts integers 1 through 16; four preserves the
previous default. More subdivisions repeat native contact/constraint work per
60 Hz interval. This can improve difficult mechanisms at additional CPU cost;
it does not raise the four-fixed-step catch-up ceiling or guarantee arbitrary
mass ratios, speeds or spring stiffness. It does not change XPBD resolution,
continuous-collision policy or networking clocks. Start at four and measure the
actual scene's P95/P99 and correctness before increasing it. One or two are
creator choices requiring their own mechanism acceptance, not automatic graphics
presets. Saved state and replicated configuration use normal mutation authority.

`WorldRoot.Gravity` now also uses the ordinary saved/replicated property path.
Previously a nondefault server value could leave clients at 196.2 and was omitted
on save. Old documents without this property retain that existing default; new
nondefault authoring round-trips. Two-client physical servo tests reproduce the
former gravity divergence and check exact delivered server poses after the fix.

Velocity motor MaximumMotorForce is a hinge torque or slider force limit.
Native position springs have no independent force cap in the selected backend;
EnableMotor and EnableServo are mutually exclusive. Native threshold events
report solver reaction components, with the documented axial spring omission.
No undocumented damping is added to make fixtures pass.

Cloth defaults to AirDrag=0, preserving previous force behavior. Rigid targets
provide one-way pin motion, not sail propulsion of the carrier. Fluid response
defaults off globally and per body. The supported fluid envelope is at most
128 opted-in dynamic Box bodies and 1,024 samples per fixed step. Malformed or
unwritten provider batches reject before applying provider-derived force.
Rotated or shoreline displacement is approximate; persistent buoyancy can keep
a body awake. Work beyond the fluid envelope is observable as DeferredBodies.

## Creator workflow and integration handoffs

[`samples/PhysicsMechanicalSystems/README.md`](../../samples/PhysicsMechanicalSystems/README.md)
describes the EditorHost-built GASP laboratory. It contains native mechanics,
vehicle, cloth and fluid stations, replaceable creator control policies and an
optional bounded mixed-workload verification script. Create the Instance's world
membership before assigning references to objects already scoped to that world.

Studio can use existing schema categories, ranges, references, Undo/Redo and
property inspection. Dedicated axis/limit/COM/contact/suspension/force/sample
overlays remain a Studio-owned tooling handoff, using semantic values rather
than backend handles. Rendering owns the inherited Cylinder mesh-provider
fallback to Block geometry; this campaign corrects rigid geometry only.

Groundwork integration must retain its newer prepared collision/mesh admission,
Terrain/BlockGrid readiness, spatial transfer protection, residency and visual
publication rules. The changes here affect constraints, soft targets, optional
forces and solver subdivision; they do not authorize changing terrain generation,
streaming budgets, active saves or physical workers. The composed candidate must
be tested on its exact integrated source.

Future water providers implement IFluidProvider::SampleBatch with bounded,
owned-value outputs in the world's physical chart at the supplied simulation
time. No Instance, retained span, renderer mesh or per-sample Luau callback may
cross that interface. A wave provider must qualify its normals, height/velocity
coherence, submersion approximation and failure behavior. The flat provider is a
physical test volume, not an ocean system. Custom boats/swimming policies remain
creator-authored and must retain server authority.
