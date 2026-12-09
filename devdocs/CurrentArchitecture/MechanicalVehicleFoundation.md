---
status: current
owner: physics
last_verified: 2026-12-02
related_code:
  - assets/examples/physical-vehicle.luau
  - tests/MechanicalVehicleTests.cpp
  - src/physics/Box3DPhysicsBackend.cpp
related_adrs: []
---

# Composed physical vehicle fixture

`assets/examples/physical-vehicle.luau` authors one four-wheel vehicle and a
ground/curb/ramp/dynamic-obstacle course through the ordinary public API. The
vehicle is a `Folder` containing Parts, Attachments and ten `JointConstraint`s:
four spring-controlled sliders supply suspension, two position-controlled
hinges steer the front wheels, and four velocity-controlled hinges drive the
wheels. All tires are spherical physical colliders of radius 0.8 world units.
No callback assigns an authoritative Part transform during simulation.

The example intentionally supplies replaceable gameplay policy rather than a
mandatory native Vehicle class. Its `PhysicsVehicle` folder has these attributes:

| Attribute | Meaning |
| --- | --- |
| `Throttle` | Clamped [-1,1] drive command; zero requests torque-limited wheel braking |
| `Steering` | Clamped [-1,1] front-wheel command, scaled to +/-0.4 radians |
| `DriveSpeed` | Maximum requested wheel angular speed, default 12 radians/second |
| `DriveTorque` | Per-wheel velocity motor torque cap, default 25 engine torque units |
| `AutoDemo` | Optional single drive/turn/brake demonstration; defaults false |

Forward is +X. The course and initial vehicle are centered at z=-24. Each
suspension axis is local x rotated to chassis up, with travel limits +/-0.45,
4 Hz frequency and damping ratio 0.8. Each steering hinge's local z-axis is
rotated to chassis up. Vehicle collision group 1 excludes itself using mask
65533 while accepting ordinary group-0 scenery. This is mechanism-specific
filtering; it prevents internal wheel/hub/chassis contact without globally
disabling vehicle collisions.

Creators can drive the attributes from their chosen input/controller policy.
An authoritative multiplayer game must admit player requests on the server
before changing physical targets. The example adds no client-authority grant,
prediction, drivetrain, gear differential, traction controller or new protocol.
Position springs remain compliant and are not independently torque capped;
the wheel velocity motors use the documented motor torque cap.

## Validation fixture

`gargantuan_mechanical_vehicle_tests` executes the actual example Luau, fires
the normal `PreSimulation` control signal and advances the live WorldRoot.
It checks four-wheel support under gravity, acceleration through physical
wheel-ground contact, suspension travel, drive/steering identity retention,
heading/path change, motor braking, and complete body/joint retirement. Five
reconstruction cycles check bounded resource census and generation retirement.
The executable accepts the example file path as its single argument so the
authored workload and regression cannot drift into different implementations.

The fixture emits actual chassis poses, speed, suspension min/max travel and
wall-clock P50/P99 for the combined controller/safe-point/physics/publication
step. These timings are a small representative vehicle workload and include
Luau/Engine overhead; they do not isolate backend solve cost. Record exact
source/build/host and numerical output with campaign qualification evidence.
The test does not qualify high-speed driving, arbitrary mass/size changes,
off-road Terrain/BlockGrid contact, multiplayer vehicles or production handling.

The vehicle's `Destroying` signal disconnects its simulation controller and
clears a local liveness guard before any later callback can read destroyed
Instance properties. The regression compares the `PreSimulation` connection
census before setup and after every destroy/fire cycle, and treats script
signal errors as test failures even when the signal dispatcher logs and
contains them. Native resource counts alone do not prove controller teardown.

## Cylinder correction and rendering handoff

The rigid cylinder adapter now calls the pinned `b3CreateCylinder` with full
`Size.y` height, `min(Size.x, Size.z)/2` radius and `-Size.y/2` y-offset. The
backend constructor builds vertices from y-offset to y-offset+height, so a zero
offset incorrectly shifted both collision and center of mass. The old radius
expression also halved the z-derived radius again. Cardinal ray and mass-center
regressions exercise both corrections. This matches the existing XPBD cylinder
semantics and retains the established 24-sided hull approximation.

The SDL renderer's `src/render/MeshProvider.cpp` currently maps
`RenderGeometry::Cylinder` to `PrimitiveMeshes::Block()`. The separate Filament
backend has its own cylinder builder. Rendering 6 owns any graphical primitive
correction; this campaign leaves those renderer interfaces untouched and uses
ball tires to keep this fixture's visible primitive consistent with collision.
