---
title: WorldRoot
description: Public creator reference for WorldRoot.
---

Declaration source `WORKTREE`. Declaration coverage establishes structure. Runtime authority and behavioral qualification remain specific to each API and its recorded test receipts.

Abstract class for a physical 3D world.

Kind `Class`. Abstract `True`. Service policy `Default`.

Abstract status describes the declaration. Constructibility can also depend on native restrictions and capabilities.

Inherited members from [Instance](./instance.md).

## Properties

### WorldRoot.FluidDensity

Flat-provider mass per world volume. The ordinary Part density is 0.7.

```json
{
  "Type": "t.Float",
  "Unmodified": "1.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Fluid",
  "Range": "{ minimum = 0.000001, maximum = 1000 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.FluidEnabled

Enables native buoyancy for opted-in dynamic boxes. Explicit WaterBody surfaces remain visible and queryable with buoyancy off.

```json
{
  "Type": "t.Bool",
  "Unmodified": "false",
  "Serializable": true,
  "Replicated": true,
  "Category": "Fluid"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.FluidSurfaceHeight

Fallback flat water level when FluidEnabled is true and there are no WaterBody instances or native overrides.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Fluid",
  "Range": "{ minimum = -100000, maximum = 100000 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.FluidVelocity

World-space flow velocity of the authored flat fluid provider.

```json
{
  "Type": "t.Vector3",
  "Unmodified": "glm::vec3(0.0f)",
  "Serializable": true,
  "Replicated": true,
  "Category": "Fluid",
  "Range": "{ minimum = -10000, maximum = 10000 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.Gravity

Determines the acceleration due to gravity applied to falling BaseParts.

```json
{
  "Type": "t.Float",
  "Unmodified": "196.2f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Simulation"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.RigidSubsteps

Authoritative rigid solver subdivisions per fixed 60 Hz step, from 1 to 16. Higher counts increase contact and joint work; this is independent of client rendering quality.

```json
{
  "Type": "t.Integer",
  "Unmodified": "4",
  "Serializable": true,
  "Replicated": true,
  "Category": "Simulation",
  "Range": "{ minimum = 1, maximum = 16 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.WindVelocity

Authoritative uniform air velocity in this world's coordinate space, independent of rendering quality. Each component is finite and bounded to 1000 units per second.

```json
{
  "Type": "t.Vector3",
  "Unmodified": "glm::vec3(0.0f)",
  "OverrideRead": "GetWindVelocity",
  "OverrideWrite": "SetWindVelocity",
  "Serializable": true,
  "Replicated": true,
  "Category": "Environment"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

## Methods

### WorldRoot.BoxCast

Sweeps an oriented box along Direction.

```text
(self: WorldRoot, Transform: CFrame, Size: Vector3, Direction: Vector3, Params: RaycastParams?) -> { Instance: BasePart | Terrain | BlockGrid, GridHit: { Cell: Vector3, Block: { Definition: string, Orientation: { Up: string, Front: string } }, Position: Vector3, Normal: Vector3, FaceNormal: Vector3, AdjacentCell: Vector3?, Revision: string }?, Position: Vector3, Normal: Vector3, Distance: number }?
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.CapsuleCast

Sweeps a capsule along Direction. Height includes both caps; the local axis is Y.

```text
(self: WorldRoot, Transform: CFrame, Radius: number, Height: number, Direction: Vector3, Params: RaycastParams?) -> { Instance: BasePart | Terrain | BlockGrid, GridHit: { Cell: Vector3, Block: { Definition: string, Orientation: { Up: string, Front: string } }, Position: Vector3, Normal: Vector3, FaceNormal: Vector3, AdjacentCell: Vector3?, Revision: string }?, Position: Vector3, Normal: Vector3, Distance: number }?
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.ConfigureVisuals

Configures bounded native visual residency and derived LOD for this world from an authoritative offline server Script. Omitted fields use defaults. Geometry budgets are whole bytes: total resident1-1024MiB and prepared1-192MiB; optional Terrain preparation is at most128MiB. Terrain partitions default0 for equal halves; explicit values guarantee at least1MiB each for Terrain and BlockGrid, without borrowing. Does not grant collision or movement readiness. Reapply during session startup; this runtime policy is not saved in world geometry.

```text
(self: WorldRoot, Options: { Enabled: boolean?, TerrainLod: boolean?, BlockGridLod: boolean?, MaterialBlending: boolean?, HierarchicalTerrain: boolean?, TerrainSurfaceView: string?, TerrainSurfaceErrorPixels: number?, BlockGridLodErrorPixels: number?, MaximumDistance: number?, DetailedDistance: number?, LodEnterDistance: number?, LodExitDistance: number?, ResidentGeometryBudget: number?, PreparedGeometryBudget: number?, TerrainResidentGeometryBudget: number?, TerrainPreparedGeometryBudget: number? }) -> ()
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.GetDeformableInfo

Returns bounded read-only counts and current simulation status for a descendant deformable body, or nil when unavailable.

```text
(self: WorldRoot, Body: DeformableBody) -> { VertexCount: number, ConstraintCount: number, AttachmentCount: number, TopologyRevision: number, VertexRevision: number, Enabled: boolean, Simulated: boolean }?
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.GetDeformableVertex

Returns one zero-based world-space vertex position from the latest accepted state, or nil when unavailable or out of bounds.

```text
(self: WorldRoot, Body: DeformableBody, VertexIndex: number) -> Vector3?
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.GetFluidStepInfo

Returns bounded read-only native fluid work and failure counters for the last fixed step.

```text
(self: WorldRoot) -> { CandidateBodies: number, AppliedBodies: number, UnsupportedBodies: number, FailedBodies: number, UnavailableBodies: number, DeferredBodies: number, SampleCount: number, ProviderFailed: boolean }?
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.GetPartsInBox

Returns overlaps for an oriented box, with bounded immutable results.

```text
(self: WorldRoot, Transform: CFrame, Size: Vector3, Params: RaycastParams?, MaxResults: number?) -> { Parts: {BasePart}, Truncated: boolean, Terrain: Terrain?, BlockGrids: {BlockGrid}?, GridCells: {{ Grid: BlockGrid, Cell: Vector3, Revision: string }}? }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.GetPartsInCapsule

Returns overlaps for a local-Y capsule; Height includes both caps.

```text
(self: WorldRoot, Transform: CFrame, Radius: number, Height: number, Params: RaycastParams?, MaxResults: number?) -> { Parts: {BasePart}, Truncated: boolean, Terrain: Terrain?, BlockGrids: {BlockGrid}?, GridCells: {{ Grid: BlockGrid, Cell: Vector3, Revision: string }}? }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.GetPartsInSphere

Returns collidable overlapping parts in stable identity order with explicit truncation; MaxResults is 1 through 256.

```text
(self: WorldRoot, Origin: Vector3, Radius: number, Params: RaycastParams?, MaxResults: number?) -> { Parts: {BasePart}, Truncated: boolean, Terrain: Terrain?, BlockGrids: {BlockGrid}?, GridCells: {{ Grid: BlockGrid, Cell: Vector3, Revision: string }}? }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.GetSoftBodyStepInfo

Returns bounded read-only counters from the last completed deformable fixed step for this world.

```text
(self: WorldRoot) -> { SimulatedBodies: number, SimulatedVertices: number, JobsDispatched: number, ColliderQueries: number, CandidateColliders: number, FrozenBodies: number, BacklogDrops: number, StaleResults: number }?
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.GetWaterHeight

Returns the simulation waterline at world X/Z and a status. A dry or unavailable column has no height.

```text
(self: WorldRoot, Position: Vector3) -> (number?, "Ready" | "Dry" | "Unavailable")
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "ReadDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.MoveKinematicCapsule

Moves a bounded capsule through real world geometry and returns neutral collision resolution data.

```text
(self: WorldRoot, Position: Vector3, Radius: number, Height: number, Translation: Vector3, Velocity: Vector3) -> { Position: Vector3, AppliedTranslation: Vector3, Velocity: Vector3, ContactNormal: Vector3, FloorNormal: Vector3, Collided: boolean, HasFloor: boolean, PlanesTruncated: boolean }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.Raycast

Casts a bounded rigid-physics ray whose Direction magnitude is its maximum distance.

```text
(self: WorldRoot, Origin: Vector3, Direction: Vector3, Params: RaycastParams?) -> { Instance: BasePart | Terrain | BlockGrid, GridHit: { Cell: Vector3, Block: { Definition: string, Orientation: { Up: string, Front: string } }, Position: Vector3, Normal: Vector3, FaceNormal: Vector3, AdjacentCell: Vector3?, Revision: string }?, Position: Vector3, Normal: Vector3, Distance: number }?
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.RaycastWorld

Casts from absolute metre coordinates with a local direction and returns the ordinary local Raycast result. Both ends must be inside the active frame.

```text
(self: WorldRoot, X: number, Y: number, Z: number, Direction: Vector3, Params: RaycastParams?) -> { Instance: BasePart | Terrain | BlockGrid, GridHit: { Cell: Vector3, Block: { Definition: string, Orientation: { Up: string, Front: string } }, Position: Vector3, Normal: Vector3, FaceNormal: Vector3, AdjacentCell: Vector3?, Revision: string }?, Position: Vector3, Normal: Vector3, Distance: number }?
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "ReadDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.RequestCollisionArea

Holds an observation of applied collision for this world in an authorized running server Script. Each Script execution owns its handles. Seconds defaults to five.

```text
(self: WorldRoot, Minimum: Vector3, Maximum: Vector3, Seconds: number?, Priority: ("Background" | "Normal" | "Interactive")?) -> ({ GetStatus: (self: unknown) -> { Life: "Active" | "Released" | "Expired" | "Stale", Collision: "Pending" | "Ready" | "Unavailable", Revision: string }, SetArea: (self: unknown, Minimum: Vector3, Maximum: Vector3) -> boolean, SetPriority: (self: unknown, Priority: "Background" | "Normal" | "Interactive") -> boolean, Renew: (self: unknown, Seconds: number) -> boolean, Release: (self: unknown) -> () }?, string?)
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.SampleWater

Samples the current simulation surface and local fluid motion. SignedImmersion is measured from the surface. IsSubmerged also checks the bed.

```text
(self: WorldRoot, Position: Vector3) -> { Status: "Ready" | "Dry" | "Unavailable", Reason: string?, WorldEpoch: string, Step: number, WaterRevision: string, SimulationTime: number, TimeKind: "Simulation", BodyId: string?, BodyKind: string?, BodyRevision: string?, BaseHeight: number?, SurfaceHeight: number?, SurfaceNormal: Vector3?, SurfaceVerticalRate: number?, SignedImmersion: number?, IsSubmerged: boolean?, Density: number?, CurrentVelocity: Vector3?, FluidVelocity: Vector3?, BedStatus: ("Unbounded" | "Known")?, BedHeight: number?, BaseDepth: number?, ColumnDepth: number? }
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "ReadDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.SampleWaterBatch

Samples a dense array of 1 to 128 world points in order at one simulation boundary. The result and each sample are read-only. Check each status for unavailable terrain.

```text
(self: WorldRoot, Positions: { Vector3 }) -> { Status: "Ready" | "Unavailable", Reason: string?, WorldEpoch: string, Step: number, WaterRevision: string, SimulationTime: number, TimeKind: "Simulation", Samples: { { Status: "Ready" | "Dry" | "Unavailable", Reason: string?, WorldEpoch: string, Step: number, WaterRevision: string, SimulationTime: number, TimeKind: "Simulation", BodyId: string?, BodyKind: string?, BodyRevision: string?, BaseHeight: number?, SurfaceHeight: number?, SurfaceNormal: Vector3?, SurfaceVerticalRate: number?, SignedImmersion: number?, IsSubmerged: boolean?, Density: number?, CurrentVelocity: Vector3?, FluidVelocity: Vector3?, BedStatus: ("Unbounded" | "Known")?, BedHeight: number?, BaseDepth: number?, ColumnDepth: number? } } }
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "ReadDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.SphereCast

Sweeps a sphere; Direction magnitude is distance. Initial overlaps are ignored.

```text
(self: WorldRoot, Origin: Vector3, Radius: number, Direction: Vector3, Params: RaycastParams?) -> { Instance: BasePart | Terrain | BlockGrid, GridHit: { Cell: Vector3, Block: { Definition: string, Orientation: { Up: string, Front: string } }, Position: Vector3, Normal: Vector3, FaceNormal: Vector3, AdjacentCell: Vector3?, Revision: string }?, Position: Vector3, Normal: Vector3, Distance: number }?
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.ToLocalPosition

Projects three absolute metre coordinates into this world's local Vector3. Requires an active coordinate frame and rejects points outside its supported extent.

```text
(self: WorldRoot, X: number, Y: number, Z: number) -> Vector3
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "ReadDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldRoot.ToWorldPosition

Expands a local Vector3 into three absolute metre coordinates. Requires an active coordinate frame.

```text
(self: WorldRoot, Local: Vector3) -> (number, number, number)
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "ReadDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

## Signals

## Behavioral guides

Use the [creator API guides](../../api/index.mdx) for lifecycle, authority and subsystem limits.
