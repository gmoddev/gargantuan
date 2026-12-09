---
title: Terrain
description: Public creator reference for Terrain.
---

Declaration source `WORKTREE`. Declaration coverage establishes structure. Runtime authority and behavioral qualification remain specific to each API and its recorded test receipts.

The protected volumetric terrain of the Workspace.

Kind `Class`. Abstract `True`. Service policy `Default`.

Abstract status describes the declaration. Constructibility can also depend on native restrictions and capabilities.

Inherited members from [Instance](./instance.md).

## Properties

## Methods

### Terrain.CancelEdit

Requests cancellation of a pending edit ticket before commit.

```text
(self: Terrain, Ticket: string) -> boolean
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Terrain.ClearRegion

Admits a semantic replacement of a bounded lattice region with canonical air. This changes world contents; it is not a nondestructive unload. Collision-ready completion retires replaced collision, while boundary version metadata and immutable render consumers may outlive the edit. GetResourceInfo reports local accounting.

```text
(self: Terrain, Min: Vector3, MaxExclusive: Vector3) -> string
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Terrain.CompleteSourceRequest

Copies a bounded packed result for native validation and preparation. Acceptance is not collision readiness. Stale, canceled, foreign-execution and oversized results are rejected. Observe readiness through the existing collision-area request.

```text
(self: Terrain, Token: string, Samples: buffer) -> (boolean, string?)
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Terrain.ConfigureSource

Configures one authoritative offline logical source with separate automatic demand policy. Authored captures the current small warm Field; larger authored maps use offline export-authored-source. Procedural requires an empty Field and a server Luau request loop. Requires a configured host key/value provider; provider acknowledgements do not upgrade an explicitly disposable provider to disk durability. Slot is unique across the world; incompatible saved bindings are rejected. ClearRegion remains a semantic edit.

```text
(self: Terrain, Configuration: { Kind: string, Slot: string, Version: string, Seed: string?, Configuration: string?, AutomaticDemand: boolean? }) -> ()
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Terrain.FailSourceRequest

Marks this execution's pending request failed, never successful air. Read, query and movement coverage remains closed.

```text
(self: Terrain, Token: string) -> boolean
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Terrain.FillBall

Admits an asynchronous solid sphere brush and returns a ticket.

```text
(self: Terrain, Center: Vector3, Radius: number, Material: number) -> string
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Terrain.FillBlock

Admits an axis-aligned solid box brush and returns a ticket.

```text
(self: Terrain, Center: Vector3, Size: Vector3, Material: number) -> string
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Terrain.GetEditStatus

Returns the pending or terminal receipt of a recent edit ticket. Capacity denials retain Status LimitExceeded and may include a Resource category and Diagnostic explaining field, render or collision admission.

```text
(self: Terrain, Ticket: string) -> { Status: string, Revision: string?, CollisionReady: boolean, Diagnostic: string?, Resource: string? }?
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Terrain.GetGridInfo

Returns the sampling configuration and committed field revision of this world.

```text
(self: Terrain) -> { SampleSpacing: number?, Revision: string?, FieldAvailable: boolean, EditingAvailable: boolean, MaximumSampleCoordinate: number, MaximumRegionSamples: number }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Terrain.GetResourceInfo

Returns a read-only local Terrain accounting snapshot and actual admission ceilings. Prepared bytes count completed worker results only; retained version entries are live boundary metadata, not pending reclamation. Render bytes are renderer-neutral admission bytes, not GPU memory or process memory. Network clients receive availability flags only.

```text
(self: Terrain) -> { FieldAvailable: boolean, RuntimeAvailable: boolean, GpuRetirementObserved: boolean, FieldBytes: number?, FieldEntries: number?, FieldPages: number?, MaximumFieldBytes: number?, MaximumFieldEntries: number?, ActiveChunks: number?, PendingEdits: number?, PreparedEdits: number?, PreparedFieldBytes: number?, PreparedGeometryBytes: number?, ResidentGeometryBytes: number?, RetainedVersionEntries: number?, ReclaimableFieldEntries: number?, MaximumActiveChunks: number?, MaximumPendingEdits: number?, MaximumPreparedFieldBytesPerEdit: number?, MaximumPreparedGeometryBytesPerEdit: number?, MaximumResidentGeometryBytes: number?, RenderBytes: number?, RenderChunks: number?, MaximumRenderBytes: number?, MaximumRenderChunks: number?, CollisionChunks: number?, MaximumCollisionChunks: number?, UnretiredCollisionChunks: number?, CollisionHealthy: boolean? }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Terrain.GetSourceInfo

Returns local source availability, logical and durable revisions, bounded provider state and failure counters. Activity never increments logical Revision. Dirty or uncertain overrides retain eviction demand; durability failure is distinct from collision readiness. Network clients receive SourceAvailable false.

```text
(self: Terrain) -> { SourceAvailable: boolean, Kind: string?, Slot: string?, Version: string?, Seed: string?, Configuration: string?, Revision: string?, DurableRevision: string?, DurableReady: boolean?, Dirty: boolean?, PersistenceStatus: string?, AutomaticDemand: boolean?, Required: number?, Requested: number?, Generating: number?, Loading: number?, Admitting: number?, Ready: number?, Retiring: number?, Failed: number?, PreparedBytes: number?, Jobs: number?, Admissions: number?, Retirements: number?, VerifiedFineChunks: number?, SupportFineChunks: number?, RetainedFineRenderBytes: number?, FinePresentationMaskBytes: number?, Canceled: number?, StaleResults: number?, Failures: number?, DemandBudgetExceeded: boolean?, LastAdmissionFailure: string?, OverrideRegions: number?, OverrideBytes: number?, RetainedWriteBytes: number?, MaximumRegions: number?, MaximumJobs: number?, MaximumPreparedBytes: number?, VisualTargets: number?, VisualLeaves: number?, VisualReady: number?, VisualBytes: number?, VisualJobs: number?, VisualEmptyTargets: number?, VisualEffectiveDistance: number?, VisualPublications: number?, VisualRetirements: number?, VisualStaleResults: number?, VisualFailures: number?, AggregateSourcePreparationBytes: number?, VisualCapacityLimited: boolean?, VisualPreparationUnsupported: boolean?, VisualConfigured: boolean?, VisualAvailable: boolean?, VisualHierarchical: boolean?, VisualCollarUnavailable: boolean?, VisualCollarTargets: number?, VisualCollarReady: number?, VisualProofTerminals: number?, VisualProofBytes: number?, VisualCoveredTiles: number?, VisualCoverageRoots: number?, VisualCoveredRoots: number? }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Terrain.IsAreaReady

Returns whether a finite world-space axis-aligned area has installed source content and dependency coverage. Unknown, failed and nonresident source contents return false. Fully resident offline Terrain preserves its existing complete-content behavior. This is Terrain coverage only; use RequestCollisionArea for a combined Terrain/BlockGrid collision proof.

```text
(self: Terrain, Minimum: Vector3, Maximum: Vector3) -> boolean
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Terrain.PaintBall

Admits an asynchronous material brush and returns a ticket.

```text
(self: Terrain, Center: Vector3, Radius: number, Material: number) -> string
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Terrain.ReadRegion

Reads a bounded half-open region addressed by integer lattice coordinates. Samples are packed in X, Y, Z order with X varying fastest.

```text
(self: Terrain, Min: Vector3, MaxExclusive: Vector3) -> (buffer, string)
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Terrain.RemoveBall

Admits an asynchronous excavation brush and returns a ticket.

```text
(self: Terrain, Center: Vector3, Radius: number) -> string
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Terrain.RetrySourceFailures

Explicitly retries currently demanded source failures with fresh activity tokens. Does not overwrite or retry uncertain durable writes.

```text
(self: Terrain) -> number
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Terrain.SmoothRegion

Admits one bounded signed-field smoothing pass at the given strength.

```text
(self: Terrain, Min: Vector3, MaxExclusive: Vector3, Strength: number) -> string
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Terrain.TakeSourceRequest

Claims one bounded procedural request for this server Script execution. Generate on the normal Luau thread and complete before the 30-second deadline. Nil means backpressure or no work. Result coordinates are half-open lattice samples, X fastest, six bytes per sample as WriteRegion. No worker executes creator Luau.

```text
(self: Terrain) -> { Token: string, Min: Vector3, MaxExclusive: Vector3, Version: string, Seed: string, Configuration: string }?
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Terrain.WriteRegion

Admits a bounded lattice region replacement from a packed buffer.

```text
(self: Terrain, Min: Vector3, MaxExclusive: Vector3, Samples: buffer, ExpectedRevision: string?) -> string
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

## Signals

## Behavioral guides

Use the [creator API guides](../../api/index.mdx) for lifecycle, authority and subsystem limits.
