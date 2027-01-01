const c, t = require("@tools/classes").unpack()

return c({
	name = "WorldRoot",
	description = "Abstract class for a physical 3D world.",
	abstract = true,
	since = "0.1.0",

	properties = {
		RigidSubsteps = {
			description = "Authoritative rigid solver subdivisions per fixed 60 Hz step, from 1 to 16. Higher counts increase contact and joint work; this is independent of client rendering quality.",
			type = t.Integer, unmodified = "4", serializable = true, replicated = true,
			category = "Simulation", range = { minimum = 1, maximum = 16 },
		},
		FluidEnabled = {
			description = "Enables native buoyancy for opted-in dynamic boxes. Explicit WaterBody surfaces remain visible and queryable with buoyancy off.",
			type = t.Bool, unmodified = "false", serializable = true, replicated = true, category = "Fluid",
		},
		FluidSurfaceHeight = {
			description = "Fallback flat water level when FluidEnabled is true and there are no WaterBody instances or native overrides.",
			type = t.Float, unmodified = "0.0f", serializable = true, replicated = true, category = "Fluid",
			range = { minimum = -100000, maximum = 100000 },
		},
		FluidDensity = {
			description = "Flat-provider mass per world volume. The ordinary Part density is 0.7.",
			type = t.Float, unmodified = "1.0f", serializable = true, replicated = true, category = "Fluid",
			range = { minimum = 0.000001, maximum = 1000 },
		},
		FluidVelocity = {
			description = "World-space flow velocity of the authored flat fluid provider.",
			type = t.Vector3, unmodified = "glm::vec3(0.0f)", serializable = true, replicated = true, category = "Fluid",
			range = { minimum = -10000, maximum = 10000 },
		},
		WindVelocity = {
			description = "Authoritative uniform air velocity in this world's coordinate space, independent of rendering quality. Each component is finite and bounded to 1000 units per second.",
			type = t.Vector3,
			unmodified = "glm::vec3(0.0f)",
			overrideRead = "GetWindVelocity",
			overrideWrite = "SetWindVelocity",
			serializable = true,
			replicated = true,
			category = "Environment",
		},
		Gravity = {
			description = "Determines the acceleration due to gravity applied to falling BaseParts.",
			type = t.Float,
			unmodified = "196.2f",
			serializable = true,
			replicated = true,
			category = "Simulation",
		},
	},

	methods = {
		ConfigureVisuals = {
			description = "Configures bounded native visual residency and derived LOD for this world from an authoritative offline server Script. Omitted fields use defaults. Geometry budgets are whole bytes: total resident1-1024MiB and prepared1-192MiB; optional Terrain preparation is at most128MiB. Terrain partitions default0 for equal halves; explicit values guarantee at least1MiB each for Terrain and BlockGrid, without borrowing. Does not grant collision or movement readiness. Reapply during session startup; this runtime policy is not saved in world geometry.",
			asLuau = true,
			luauSignature = "(self: WorldRoot, Options: { Enabled: boolean?, TerrainLod: boolean?, BlockGridLod: boolean?, MaterialBlending: boolean?, HierarchicalTerrain: boolean?, TerrainSurfaceView: string?, TerrainSurfaceErrorPixels: number?, BlockGridLodErrorPixels: number?, MaximumDistance: number?, DetailedDistance: number?, LodEnterDistance: number?, LodExitDistance: number?, ResidentGeometryBudget: number?, PreparedGeometryBudget: number?, TerrainResidentGeometryBudget: number?, TerrainPreparedGeometryBudget: number? }) -> ()",
		},
		GetWaterHeight = {
			description = "Returns the simulation waterline at world X/Z and a status. A dry or unavailable column has no height.",
			asLuau = true,
			requiredCapability = "ReadDataModel",
			luauSignature = [=[(self: WorldRoot, Position: Vector3) -> (number?, "Ready" | "Dry" | "Unavailable")]=],
		},
		SampleWater = {
			description = "Samples the current simulation surface and local fluid motion. SignedImmersion is measured from the surface. IsSubmerged also checks the bed.",
			asLuau = true,
			requiredCapability = "ReadDataModel",
			luauSignature = [=[(self: WorldRoot, Position: Vector3) -> { Status: "Ready" | "Dry" | "Unavailable", Reason: string?, WorldEpoch: string, Step: number, WaterRevision: string, SimulationTime: number, TimeKind: "Simulation", BodyId: string?, BodyKind: string?, BodyRevision: string?, BaseHeight: number?, SurfaceHeight: number?, SurfaceNormal: Vector3?, SurfaceVerticalRate: number?, SignedImmersion: number?, IsSubmerged: boolean?, Density: number?, CurrentVelocity: Vector3?, FluidVelocity: Vector3?, BedStatus: ("Unbounded" | "Known")?, BedHeight: number?, BaseDepth: number?, ColumnDepth: number? }]=],
		},
		SampleWaterBatch = {
			description = "Samples a dense array of 1 to 128 world points in order at one simulation boundary. The result and each sample are read-only. Check each status for unavailable terrain.",
			asLuau = true,
			requiredCapability = "ReadDataModel",
			luauSignature = [=[(self: WorldRoot, Positions: { Vector3 }) -> { Status: "Ready" | "Unavailable", Reason: string?, WorldEpoch: string, Step: number, WaterRevision: string, SimulationTime: number, TimeKind: "Simulation", Samples: { { Status: "Ready" | "Dry" | "Unavailable", Reason: string?, WorldEpoch: string, Step: number, WaterRevision: string, SimulationTime: number, TimeKind: "Simulation", BodyId: string?, BodyKind: string?, BodyRevision: string?, BaseHeight: number?, SurfaceHeight: number?, SurfaceNormal: Vector3?, SurfaceVerticalRate: number?, SignedImmersion: number?, IsSubmerged: boolean?, Density: number?, CurrentVelocity: Vector3?, FluidVelocity: Vector3?, BedStatus: ("Unbounded" | "Known")?, BedHeight: number?, BaseDepth: number?, ColumnDepth: number? } } }]=],
		},
		GetFluidStepInfo = {
			description = "Returns bounded read-only native fluid work and failure counters for the last fixed step.",
			asLuau = true,
			luauSignature = "(self: WorldRoot) -> { CandidateBodies: number, AppliedBodies: number, UnsupportedBodies: number, FailedBodies: number, UnavailableBodies: number, DeferredBodies: number, SampleCount: number, ProviderFailed: boolean }?",
		},
		RequestCollisionArea = {
			description = "Holds an observation of applied collision for this world in an authorized running server Script. Each Script execution owns its handles. Seconds defaults to five.",
			asLuau = true,
			luauSignature = [=[(self: WorldRoot, Minimum: Vector3, Maximum: Vector3, Seconds: number?, Priority: ("Background" | "Normal" | "Interactive")?) -> ({ GetStatus: (self: unknown) -> { Life: "Active" | "Released" | "Expired" | "Stale", Collision: "Pending" | "Ready" | "Unavailable", Revision: string }, SetArea: (self: unknown, Minimum: Vector3, Maximum: Vector3) -> boolean, SetPriority: (self: unknown, Priority: "Background" | "Normal" | "Interactive") -> boolean, Renew: (self: unknown, Seconds: number) -> boolean, Release: (self: unknown) -> () }?, string?)]=],
		},
		SphereCast = {
			description = "Sweeps a sphere; Direction magnitude is distance. Initial overlaps are ignored.", asLuau = true,
			luauSignature = "(self: WorldRoot, Origin: Vector3, Radius: number, Direction: Vector3, Params: RaycastParams?) -> { Instance: BasePart | Terrain | BlockGrid, GridHit: { Cell: Vector3, Block: { Definition: string, Orientation: { Up: string, Front: string } }, Position: Vector3, Normal: Vector3, FaceNormal: Vector3, AdjacentCell: Vector3?, Revision: string }?, Position: Vector3, Normal: Vector3, Distance: number }?",
		},
		CapsuleCast = {
			description = "Sweeps a capsule along Direction. Height includes both caps; the local axis is Y.", asLuau = true,
			luauSignature = "(self: WorldRoot, Transform: CFrame, Radius: number, Height: number, Direction: Vector3, Params: RaycastParams?) -> { Instance: BasePart | Terrain | BlockGrid, GridHit: { Cell: Vector3, Block: { Definition: string, Orientation: { Up: string, Front: string } }, Position: Vector3, Normal: Vector3, FaceNormal: Vector3, AdjacentCell: Vector3?, Revision: string }?, Position: Vector3, Normal: Vector3, Distance: number }?",
		},
		BoxCast = {
			description = "Sweeps an oriented box along Direction.", asLuau = true,
			luauSignature = "(self: WorldRoot, Transform: CFrame, Size: Vector3, Direction: Vector3, Params: RaycastParams?) -> { Instance: BasePart | Terrain | BlockGrid, GridHit: { Cell: Vector3, Block: { Definition: string, Orientation: { Up: string, Front: string } }, Position: Vector3, Normal: Vector3, FaceNormal: Vector3, AdjacentCell: Vector3?, Revision: string }?, Position: Vector3, Normal: Vector3, Distance: number }?",
		},
		GetPartsInSphere = {
			description = "Returns collidable overlapping parts in stable identity order with explicit truncation; MaxResults is 1 through 256.", asLuau = true,
			luauSignature = "(self: WorldRoot, Origin: Vector3, Radius: number, Params: RaycastParams?, MaxResults: number?) -> { Parts: {BasePart}, Truncated: boolean, Terrain: Terrain?, BlockGrids: {BlockGrid}?, GridCells: {{ Grid: BlockGrid, Cell: Vector3, Revision: string }}? }",
		},
		GetPartsInCapsule = {
			description = "Returns overlaps for a local-Y capsule; Height includes both caps.", asLuau = true,
			luauSignature = "(self: WorldRoot, Transform: CFrame, Radius: number, Height: number, Params: RaycastParams?, MaxResults: number?) -> { Parts: {BasePart}, Truncated: boolean, Terrain: Terrain?, BlockGrids: {BlockGrid}?, GridCells: {{ Grid: BlockGrid, Cell: Vector3, Revision: string }}? }",
		},
		GetPartsInBox = {
			description = "Returns overlaps for an oriented box, with bounded immutable results.", asLuau = true,
			luauSignature = "(self: WorldRoot, Transform: CFrame, Size: Vector3, Params: RaycastParams?, MaxResults: number?) -> { Parts: {BasePart}, Truncated: boolean, Terrain: Terrain?, BlockGrids: {BlockGrid}?, GridCells: {{ Grid: BlockGrid, Cell: Vector3, Revision: string }}? }",
		},
		GetDeformableInfo = {
			description = "Returns bounded read-only counts and current simulation status for a descendant deformable body, or nil when unavailable.",
			asLuau = true,
			luauSignature = "(self: WorldRoot, Body: DeformableBody) -> { VertexCount: number, ConstraintCount: number, AttachmentCount: number, TopologyRevision: number, VertexRevision: number, Enabled: boolean, Simulated: boolean }?",
		},
		GetDeformableVertex = {
			description = "Returns one zero-based world-space vertex position from the latest accepted state, or nil when unavailable or out of bounds.",
			asLuau = true,
			luauSignature = "(self: WorldRoot, Body: DeformableBody, VertexIndex: number) -> Vector3?",
		},
		GetSoftBodyStepInfo = {
			description = "Returns bounded read-only counters from the last completed deformable fixed step for this world.",
			asLuau = true,
			luauSignature = "(self: WorldRoot) -> { SimulatedBodies: number, SimulatedVertices: number, JobsDispatched: number, ColliderQueries: number, CandidateColliders: number, FrozenBodies: number, BacklogDrops: number, StaleResults: number }?",
		},
		ToLocalPosition = {
			description = "Projects three absolute metre coordinates into this world's local Vector3. Requires an active coordinate frame and rejects points outside its supported extent.",
			asLuau = true,
			requiredCapability = "ReadDataModel",
			luauSignature = "(self: WorldRoot, X: number, Y: number, Z: number) -> Vector3",
		},
		ToWorldPosition = {
			description = "Expands a local Vector3 into three absolute metre coordinates. Requires an active coordinate frame.",
			asLuau = true,
			requiredCapability = "ReadDataModel",
			luauSignature = "(self: WorldRoot, Local: Vector3) -> (number, number, number)",
		},
		RaycastWorld = {
			description = "Casts from absolute metre coordinates with a local direction and returns the ordinary local Raycast result. Both ends must be inside the active frame.",
			asLuau = true,
			requiredCapability = "ReadDataModel",
			luauSignature = "(self: WorldRoot, X: number, Y: number, Z: number, Direction: Vector3, Params: RaycastParams?) -> { Instance: BasePart | Terrain | BlockGrid, GridHit: { Cell: Vector3, Block: { Definition: string, Orientation: { Up: string, Front: string } }, Position: Vector3, Normal: Vector3, FaceNormal: Vector3, AdjacentCell: Vector3?, Revision: string }?, Position: Vector3, Normal: Vector3, Distance: number }?",
		},
		Raycast = {
			description = "Casts a bounded rigid-physics ray whose Direction magnitude is its maximum distance.",
			asLuau = true,
			luauSignature = "(self: WorldRoot, Origin: Vector3, Direction: Vector3, Params: RaycastParams?) -> { Instance: BasePart | Terrain | BlockGrid, GridHit: { Cell: Vector3, Block: { Definition: string, Orientation: { Up: string, Front: string } }, Position: Vector3, Normal: Vector3, FaceNormal: Vector3, AdjacentCell: Vector3?, Revision: string }?, Position: Vector3, Normal: Vector3, Distance: number }?",
		},
		MoveKinematicCapsule = {
			description = "Moves a bounded capsule through real world geometry and returns neutral collision resolution data.",
			asLuau = true,
			luauSignature = "(self: WorldRoot, Position: Vector3, Radius: number, Height: number, Translation: Vector3, Velocity: Vector3) -> { Position: Vector3, AppliedTranslation: Vector3, Velocity: Vector3, ContactNormal: Vector3, FloorNormal: Vector3, Collided: boolean, HasFloor: boolean, PlanesTruncated: boolean }",
		},
	},
})
