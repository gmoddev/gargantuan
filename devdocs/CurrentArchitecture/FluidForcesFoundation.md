---
status: current
owner: physics
last_verified: 2026-12-02
related_code:
  - include/gargantuan/physics/FluidForces.hpp
  - src/physics/FluidForces.cpp
  - src/classes/WorldRootFluid.cpp
  - tests/FluidForcesTests.cpp
related_adrs: []
---

# Fluid force foundation

The existing WorldRoot rigid safe point now supports optional provider-neutral
fluid sampling and native distributed box buoyancy. It uses the existing
PhysicsWorld force and torque operations. Box3D remains the rigid solver; there
is no additional body identity, ownership registry, physics executor, renderer
dependency or fluid solver.

## Authored configuration and authority

WorldRoot exposes serializable/replicated `FluidEnabled` (default false),
`FluidSurfaceHeight` (default 0, range -100000 to 100000), `FluidDensity` (default
1, range 0.000001 to 1000) and `FluidVelocity` (default zero, each component in
[-10000,10000]). Ordinary Part density is 0.7 mass per cubic world unit, so a
default box in density-1 fluid rests at approximately 70 percent displacement
when GravityScale is 1. These are engine units, not an implicit SI conversion.

BasePart exposes serializable/replicated `BuoyancyEnabled` (default false) and
`FluidDrag` (default 1, finite [0,100]). They travel through the ordinary class
schema, reflection, validation, authoritative mutation, project persistence and
configuration replication paths. Generic Studio property authoring can discover
them without dedicated water tooling. No client graphics preference selects
these values. Existing authority checks still determine who may edit them.

The native response accepts dynamic bodies whose **accepted collision shape is
Box**. Anchored and kinematic bodies do not participate. Balls, cylinders,
wedges, convex assemblies and triangle meshes are explicitly unsupported and
counted; their bounding boxes are not silently treated as displaced volume.
MeshParts whose accepted collision shape is the existing Box fallback use that
Box's volume, not visual triangle volume. Setting opt-in before parenting,
runtime opt-out, anchoring, destruction and reconstruction all follow the
existing generation-safe body map. Spatial-transfer reservations suppress fluid
forces just as they suppress queued direct body controls.

`WorldRoot:GetFluidStepInfo()` returns an immutable read-only table with
`CandidateBodies`, `AppliedBodies`, `UnsupportedBodies`, `FailedBodies`,
`DeferredBodies`, `SampleCount` and `ProviderFailed`. It requires ReadDataModel.
The counters describe the most recent fixed-step fluid stage, not per-render
frame history. Disabled fluid work clears these counters at the next step.

## Provider contract and future water handoff

`IFluidProvider::SampleBatch` accepts copied positions and one simulation time
and fills an equally sized caller-owned span of `FluidSample` values. A sample
contains an influence bit, surface height at queried X/Z, unit outward surface
normal, positive density, local fluid velocity and exact requested simulation
time. Submersion is derived from the signed surface plane and box cell extent.
Flow direction is the normalized velocity when nonzero; it is not another
independently authored authority. Surface normals must point upward with Y
greater than 0.0001. This surface-height contract represents a single-valued
surface, not caves, overhangs or a volumetric CFD field.

The native `FlatFluidProvider` has immutable density, height, velocity and finite
inclusive X/Z bounds. The authored provider covers [-100000,100000] on X and Z
and extends downward. A future native wave/river provider can supply different
samples through the same contract without exposing renderer geometry. The query
clock is world-local completed fixed simulation time starting at zero. The same
clock advances while fluid response is disabled, so enabling fluid does not
restart a future provider's phase.

Trusted native code can install one shared immutable provider with
`WorldRoot::SetFluidProvider`; nullptr restores authored flat samples. Installation
requires Main mutation capability, a live world, and a non-stepping safe point.
The world owns the provider's shared lifetime; no request, worker or callback
queue exists. The provider is runtime host state, not serialized pointer data or
a script-supplied callback. Provider code must be synchronous, bounded and
read-only, must not access Instances or renderer state, and must neither retain
the spans nor invoke callbacks or mutate the graph. Future expensive wave
computation should publish immutable sample state in advance, not block Main on
render work or I/O. No provider is selected by a network client message.

## Force model, bounds and operating envelope

Immediately before each existing rigid fixed step, WorldRoot captures up to
128 opted-in accepted dynamic Box bodies in existing Part traversal order.
There is exactly one provider call for up to 1024 sample positions, eight per
box. Additional eligible bodies receive no fluid response in that step and are
reported in `DeferredBodies`; there is no hidden queue or approximate promise
that over-cap bodies are supported. Native creators should stay within the
128-body envelope. Part enumeration remains O(tracked Parts); sampling and
response computation have the explicit cap. Temporary arrays use bounded stack
storage, not retained per-body histories.

Each box is divided into eight equal-volume local cells. Cell centers are
transformed to world space. A cell's projected half-depth along the sampled
surface normal bounds a linear submerged fraction, clamped to [0,1]. This gives
exact displaced volume for an axis-aligned box in flat fluid and approximate
displacement for rotated boxes, curved surfaces and shorelines. It does not
exactly clip arbitrary submerged polyhedra. Buoyancy is
`-worldGravity * fluidDensity * displacedVolume`. It acts against world gravity,
independently of the body's custom GravityScale. Point velocity includes angular
velocity about the backend's actual center of mass. Resistance is
`-FluidDrag * displacedFluidMass * (pointVelocity - fluidVelocity)`.
Forces sum at the center of mass; their moments sum into torque. Distributed drag
therefore resists translation and rotation without a separate angular drag knob.

The response follows existing 60 Hz/four-substep simulation. Drag is an explicit
force law; very high drag, unusual mass ratios, severe impact, fast changes to
surface height or coarse eight-cell displacement can oscillate or require a
smaller authored drag. The tested equilibrium fixture uses a 2-unit box,
density ratio 0.7, gravity 10 and drag 3. This fixture does not qualify arbitrary
boats, large waves or engineering-grade hydrodynamics. There is no added
undocumented stabilization damping.

Batch size, positive geometry, rigid transforms, finite inputs, sample time,
unit normal, density and force/torque bounds are validated before any fluid
force from the batch reaches the backend. Unwritten sample times are detected
using prefilled invalid sentinels. Provider exceptions, returned failure,
malformed/stale samples or a computed response exceeding the existing 1e6
force/torque magnitude ceiling reject the complete batch and report failure.
The rigid step still runs with gravity, contacts and independently queued
creator forces. There is no invalid value injection or silent force clamping.
Backend failures during actual force application are counted per body; this is
not a transactional cross-backend force API.

Applying a nonzero fluid force wakes a sleeping body. Opted-in floating bodies
are not guaranteed to settle into native sleep because buoyancy is continually
applied against gravity. Sleeping optimization needs a separately measured
equilibrium/wind/flow activation policy; no rendering setting freezes gameplay
buoyancy here.

## Evidence and remaining qualification

`FluidForcesTests.cpp` checks analytic horizontal displaced volume, relative flow,
rotational resistance, offset-center torque, rotated full displacement, a tilted
restoring moment, native equilibrium, sleep activation, opted-in birth, runtime
disable/opt-out, anchor/shape transitions, destruction/replacement, bounded batched
queries, stale/invalid/throwing/unwritten providers, response persistence and Luau
capability/validation paths. Execution results belong to the campaign ledger.

The reusable authored demonstration is
`assets/examples/physics-fluid-laboratory.luau`. Its water-colored plane is only a
surface marker; the dynamic boxes use native forces. It is a flat test fluid,
not an ocean renderer, swimming controller, production boat model or network
vehicle qualification. Configuration uses existing schema serialization and
replication, but multiplayer body authority, interpolation and late-join behavior
must be qualified in actual sessions before making broader claims.
