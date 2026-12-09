const c = require("@tools/classes").unpack()

return c({
	name = "Terrain",
	description = "The protected volumetric terrain of the Workspace.",
	since = "0.2.0",
	abstract = true,

	methods = {
		ConfigureVisualSource = {
			description = "Attaches one versioned render-only exterior height descriptor to an authoritative offline canonical source. SurfaceLayersV1 is a distinct top-material display contract, not a density, air, collision or save acknowledgement. Domain is half-open supported sample coordinates including halo. Unsupported, edited, interior and unknown regions require volume fallback. Source envelope schema2 preserves the descriptor across save/reopen; baked token-free artifacts remain in the confined source/package closure and receive current native request identities when read.",
			asLuau = true, requiredCapability = "MutateDataModel",
			luauSignature = '(self: Terrain, Configuration: { Representation: "ExteriorHeightfieldV1", Provider: "Procedural" | "Baked", Version: string, MaterialModel: "SurfaceLayersV1", ExteriorContract: "ClosedOuterEnvelopeV1", Domain: {MinX: number, MinZ: number, MaxXExclusive: number, MaxZExclusive: number}, MinimumY: number, MaximumY: number, MaximumError: number, ErrorLinear: number, ErrorQuadratic: number, ClosedShellDepth: number, Manifest: string? }) -> ()',
		},
		ConfigureSource = {
			description = "Configures one authoritative offline logical source with separate automatic demand policy. Authored captures the current small warm Field; larger authored maps use offline export-authored-source. Procedural requires an empty Field and a server Luau request loop. Requires a configured host key/value provider; provider acknowledgements do not upgrade an explicitly disposable provider to disk durability. Slot is unique across the world; incompatible saved bindings are rejected. ClearRegion remains a semantic edit.",
			asLuau = true, requiredCapability = "MutateDataModel",
			luauSignature = "(self: Terrain, Configuration: { Kind: string, Slot: string, Version: string, Seed: string?, Configuration: string?, AutomaticDemand: boolean? }) -> ()",
		},
		TakeSourceRequest = {
			description = "Claims one bounded procedural request for this server Script execution, due within 30 seconds. AllowVisual defaults true; false offers physical requests only, leaving optional tokens unclaimed so a producer can reserve physical slots. Nil means backpressure or no work. VolumeV1 uses half-open lattice bounds and X-fast six-byte density/material samples. ExteriorHeightfieldV1 uses XZ patch coordinates and a fixed GEH1 height/material/eligibility frame, never collision data. The Terrain source API does not run creator callbacks on its native workers; projects may explicitly use isolated Compute jobs for pure generation and admit their results on Main.",
			asLuau = true, requiredCapability = "MutateDataModel",
			luauSignature = '(self: Terrain, AllowVisual: boolean?) -> { Token: string, Representation: "VolumeV1" | "ExteriorHeightfieldV1", Visual: boolean, Level: number, Stride: number, SamplesPerAxis: number, SampleSpacing: number, Min: Vector3?, MaxExclusive: Vector3?, PatchX: number?, PatchZ: number?, MinX: number?, MinZ: number?, EpochLow: number?, EpochHigh: number?, GenerationLow: number?, GenerationHigh: number?, SourceBinding: string?, VisualBinding: string?, OverrideDigest: string?, VisualVersion: string?, Version: string, Seed: string, Configuration: string }?',
		},
		CompleteSourceRequest = {
			description = "Copies a bounded packed result for native validation and preparation. Acceptance is not collision readiness. Stale, canceled, foreign-execution and oversized results are rejected. Observe readiness through the existing collision-area request.",
			asLuau = true, requiredCapability = "MutateDataModel",
			luauSignature = "(self: Terrain, Token: string, Samples: buffer) -> (boolean, string?)",
		},
		FailSourceRequest = {
			description = "Marks this execution's pending request failed, never successful air. Read, query and movement coverage remains closed.",
			asLuau = true, requiredCapability = "MutateDataModel",
			luauSignature = "(self: Terrain, Token: string) -> boolean",
		},
		RetrySourceFailures = {
			description = "Explicitly retries currently demanded source failures with fresh activity tokens. Does not overwrite or retry uncertain durable writes.",
			asLuau = true, requiredCapability = "MutateDataModel",
			luauSignature = "(self: Terrain) -> number",
		},
		GetSourceInfo = {
			description = "Returns local source availability, logical and durable revisions, bounded provider state and failure counters. Activity never increments logical Revision. Dirty or uncertain overrides retain eviction demand; durability failure is distinct from collision readiness. Network clients receive SourceAvailable false.",
			asLuau = true,
			luauSignature = "(self: Terrain) -> { SourceAvailable: boolean, ExteriorConfigured: boolean?, ExteriorAvailable: boolean?, VisualCoverageKind: string?, ExteriorTargets: number?, ExteriorReady: number?, ExteriorFallback: number?, ExteriorFallbackDomains: number?, ExteriorFallbackDomainsReady: number?, ExteriorInterfaces: number?, ExteriorInterfacesReady: number?, ExteriorBinding: string?, ExteriorVersion: string?, Kind: string?, Slot: string?, Version: string?, Seed: string?, Configuration: string?, Revision: string?, DurableRevision: string?, DurableReady: boolean?, Dirty: boolean?, PersistenceStatus: string?, AutomaticDemand: boolean?, Required: number?, Requested: number?, Generating: number?, Loading: number?, Admitting: number?, Ready: number?, Retiring: number?, Failed: number?, PreparedBytes: number?, Jobs: number?, Admissions: number?, Retirements: number?, VerifiedFineChunks: number?, SupportFineChunks: number?, RetainedFineRenderBytes: number?, FinePresentationMaskBytes: number?, Canceled: number?, StaleResults: number?, Failures: number?, DemandBudgetExceeded: boolean?, LastAdmissionFailure: string?, OverrideRegions: number?, OverrideBytes: number?, RetainedWriteBytes: number?, MaximumRegions: number?, MaximumJobs: number?, MaximumPreparedBytes: number?, VisualTargets: number?, VisualLeaves: number?, VisualReady: number?, VisualBytes: number?, VisualJobs: number?, VisualEmptyTargets: number?, VisualEffectiveDistance: number?, VisualPublications: number?, VisualRetirements: number?, VisualStaleResults: number?, VisualFailures: number?, AggregateSourcePreparationBytes: number?, VisualCapacityLimited: boolean?, VisualPreparationUnsupported: boolean?, VisualConfigured: boolean?, VisualAvailable: boolean?, VisualHierarchical: boolean?, VisualCollarUnavailable: boolean?, VisualCollarTargets: number?, VisualCollarReady: number?, VisualProofTerminals: number?, VisualProofBytes: number?, VisualCoveredTiles: number?, VisualCoverageRoots: number?, VisualCoveredRoots: number? }",
		},
		GetSourceStatus = {
			description = "Returns a fresh read-only local physical source, descriptor and durability status without evaluating optional visual coverage. Visual, exterior-display and aggregate visual resource fields are omitted; use GetSourceInfo for complete diagnostics. Activity never changes logical Revision. This status does not replace IsAreaReady or a combined collision-area proof. Network clients and unconfigured Terrain receive only SourceAvailable false.",
			asLuau = true,
			luauSignature = "(self: Terrain) -> { SourceAvailable: boolean, Kind: string?, Slot: string?, Version: string?, Seed: string?, Configuration: string?, Revision: string?, DurableRevision: string?, DurableReady: boolean?, Dirty: boolean?, PersistenceStatus: string?, AutomaticDemand: boolean?, Required: number?, Requested: number?, Generating: number?, Loading: number?, Admitting: number?, Ready: number?, Retiring: number?, Failed: number?, PreparedBytes: number?, Jobs: number?, Admissions: number?, Retirements: number?, VerifiedFineChunks: number?, SupportFineChunks: number?, RetainedFineRenderBytes: number?, FinePresentationMaskBytes: number?, Canceled: number?, StaleResults: number?, Failures: number?, DemandBudgetExceeded: boolean?, LastAdmissionFailure: string?, OverrideRegions: number?, OverrideBytes: number?, RetainedWriteBytes: number?, MaximumRegions: number?, MaximumJobs: number?, MaximumPreparedBytes: number?, ProgressiveServiceEnabled: boolean?, VisualDispatchWaiting: number?, VisualDispatchSubmitted: number?, VisualDispatchMetadataBytes: number? }",
		},
		IsAreaReady = {
			description = "Returns whether a finite world-space axis-aligned area has installed source content and dependency coverage. Unknown, failed and nonresident source contents return false. Fully resident offline Terrain preserves its existing complete-content behavior. This is Terrain coverage only; use RequestCollisionArea for a combined Terrain/BlockGrid collision proof.",
			asLuau = true,
			luauSignature = "(self: Terrain, Minimum: Vector3, Maximum: Vector3) -> boolean",
		},
		GetGridInfo = {
			description = "Returns the sampling configuration and committed field revision of this world.",
			asLuau = true,
			luauSignature = "(self: Terrain) -> { SampleSpacing: number?, Revision: string?, FieldAvailable: boolean, EditingAvailable: boolean, MaximumSampleCoordinate: number, MaximumRegionSamples: number }",
		},
		GetResourceInfo = {
			description = "Returns a read-only local Terrain accounting snapshot and actual admission ceilings. Prepared bytes count completed worker results only; retained version entries are live boundary metadata, not pending reclamation. Render bytes are renderer-neutral admission bytes, not GPU memory or process memory. Network clients receive availability flags only.",
			asLuau = true,
			luauSignature = "(self: Terrain) -> { FieldAvailable: boolean, RuntimeAvailable: boolean, GpuRetirementObserved: boolean, FieldBytes: number?, FieldEntries: number?, FieldPages: number?, MaximumFieldBytes: number?, MaximumFieldEntries: number?, ActiveChunks: number?, PendingEdits: number?, PreparedEdits: number?, PreparedFieldBytes: number?, PreparedGeometryBytes: number?, ResidentGeometryBytes: number?, RetainedVersionEntries: number?, ReclaimableFieldEntries: number?, MaximumActiveChunks: number?, MaximumPendingEdits: number?, MaximumPreparedFieldBytesPerEdit: number?, MaximumPreparedGeometryBytesPerEdit: number?, MaximumResidentGeometryBytes: number?, RenderBytes: number?, RenderChunks: number?, MaximumRenderBytes: number?, MaximumRenderChunks: number?, CollisionChunks: number?, MaximumCollisionChunks: number?, UnretiredCollisionChunks: number?, CollisionHealthy: boolean? }",
		},
		ReadRegion = {
			description = "Reads a bounded half-open region addressed by integer lattice coordinates. Samples are packed in X, Y, Z order with X varying fastest.",
			asLuau = true,
			luauSignature = "(self: Terrain, Min: Vector3, MaxExclusive: Vector3) -> (buffer, string)",
		},
		FillBall = {
			description = "Admits an asynchronous solid sphere brush and returns a ticket.",
			asLuau = true,
			requiredCapability = "MutateDataModel",
			luauSignature = "(self: Terrain, Center: Vector3, Radius: number, Material: number) -> string",
		},
		RemoveBall = {
			description = "Admits an asynchronous excavation brush and returns a ticket.",
			asLuau = true,
			requiredCapability = "MutateDataModel",
			luauSignature = "(self: Terrain, Center: Vector3, Radius: number) -> string",
		},
		PaintBall = {
			description = "Admits an asynchronous material brush and returns a ticket.",
			asLuau = true,
			requiredCapability = "MutateDataModel",
			luauSignature = "(self: Terrain, Center: Vector3, Radius: number, Material: number) -> string",
		},
		FillBlock = {
			description = "Admits an axis-aligned solid box brush and returns a ticket.",
			asLuau = true,
			requiredCapability = "MutateDataModel",
			luauSignature = "(self: Terrain, Center: Vector3, Size: Vector3, Material: number) -> string",
		},
		WriteRegion = {
			description = "Admits a bounded lattice region replacement from a packed buffer.",
			asLuau = true,
			requiredCapability = "MutateDataModel",
			luauSignature = "(self: Terrain, Min: Vector3, MaxExclusive: Vector3, Samples: buffer, ExpectedRevision: string?) -> string",
		},
		ClearRegion = {
			description = "Admits a semantic replacement of a bounded lattice region with canonical air. This changes world contents; it is not a nondestructive unload. Collision-ready completion retires replaced collision, while boundary version metadata and immutable render consumers may outlive the edit. GetResourceInfo reports local accounting.",
			asLuau = true,
			requiredCapability = "MutateDataModel",
			luauSignature = "(self: Terrain, Min: Vector3, MaxExclusive: Vector3) -> string",
		},
		SmoothRegion = {
			description = "Admits one bounded signed-field smoothing pass at the given strength.",
			asLuau = true,
			requiredCapability = "MutateDataModel",
			luauSignature = "(self: Terrain, Min: Vector3, MaxExclusive: Vector3, Strength: number) -> string",
		},
		GetEditStatus = {
			description = "Returns the pending or terminal receipt of a recent edit ticket. Capacity denials retain Status LimitExceeded and may include a Resource category and Diagnostic explaining field, render or collision admission.",
			asLuau = true,
			luauSignature = "(self: Terrain, Ticket: string) -> { Status: string, Revision: string?, CollisionReady: boolean, Diagnostic: string?, Resource: string? }?",
		},
		CancelEdit = {
			description = "Requests cancellation of a pending edit ticket before commit.",
			asLuau = true,
			requiredCapability = "MutateDataModel",
			luauSignature = "(self: Terrain, Ticket: string) -> boolean",
		},
	},
})
