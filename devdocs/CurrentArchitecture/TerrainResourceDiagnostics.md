---
status: implementation candidate
owner: world-scalability campaign
---

# Terrain resource admission diagnostics

## Local accounting

`Terrain:GetResourceInfo()` reports one Main-owned, read-only snapshot. Field
bytes/pages/entries include committed owned storage; empty retained versions
count as entries, never dense pages. Active chunks and resident geometry are
coordinator ownership. Pending edits include running workers; prepared edit,
field and geometry counters count **completed immutable worker results only**.
They do not claim total in-flight allocations or snapshot-retained memory.
The respective per-edit ceilings and concurrent-edit ceiling are separate.

`PreparedRenderBytes` is the renderer-neutral conversion subset produced by a
completed publication-preparation worker. It is included in
`PreparedGeometryBytes`, not an independent additional allocation allowance.
Conversion uses the existing per-cohort geometry slack after source/collision
vectors, known physics input copies and conservative temporary conversion work.
The existing Field snapshot leases/reservations and opaque physics permits retain
their own accounting. In-flight, canceled and synchronous-fallback work must not
be interpreted as completed render resources; the counter is not GPU memory.

Render bytes are the current renderer-neutral admission charge, including any
fine rollback floor; render chunks are current bindings. These are neither GPU
bytes nor total retained immutable publication memory. `GpuRetirementObserved`
is false. Collision chunks count installed owned bodies; unretired collision
chunks report provider retirement failures, and `CollisionHealthy` preserves
the existing quarantine distinction. All maximum counters come from actual
admission configuration. Counters do not allocate resources or advance work.
`RenderBlendChunks` counts current chunks carrying a typed derived blend payload;
`RenderBlendPaletteLayers` is the largest referenced palette layer count. These
renderer-neutral counts do not establish that GPU arrays or typed draws are
ready. Viewport visual diagnostics report those separate stages.

For continuous material reconstruction, the renderer-neutral blend payload also
owns a bounded categorical byte field. Its bytes participate in mesh/publication
admission and upload counters. SDL owns the corresponding nearest R8_UNORM3D
texture and sampler under the existing mesh lifetime, including failure cleanup,
removal, full resync and teardown. The `TerrainBlendPaletteBytes` readiness counter
describes the shared five-channel palette arrays; it is not the total byte-field,
transfer, driver allocation or VRAM residency charge. `GpuRetirementObserved`
remains false: a native cleanup path is not an observed physical GPU fence.

The material shader's `FrameProbe04`→`FrameProbe05` timing pair measures CPU
submission and elapsed completion/readback separately. These values are not GPU
execution timestamps, and callback elapsed time includes observer work. Geometry
counts or completed palette arrays alone do not establish foreground smoothness,
mixed-LOD material continuity or temporal antialiasing quality.
`RuntimeAvailable` means an accounting owner is present, including quarantine;
it does not promise editing or healthy collision. An unhealthy owner keeps its
failure counts visible rather than disappearing behind an unavailable flag.

`RetainedVersionEntries` are settled empty records needed by live boundary
owners. `ReclaimableFieldEntries` exclude them and may await snapshot release
or another bounded reclamation pass. Zero reclaimable entries is not a GPU
fence. Field and runtime availability are explicit; unavailable counts are
omitted rather than represented as zero. Network clients get availability
flags only. A source-backed nondestructive unload is not added by this API;
see the [residency decision](../../docs/adr/TerrainResidencySeparation.md).

## Admission denials

Terrain still admits bounded asynchronous edits and commits only after field,
render and collision staging succeeds. The candidate preserves the public
`Status == "LimitExceeded"` contract and adds an optional `Resource` category
to `Terrain:GetEditStatus`. `Diagnostic` explains the denial. Success, pending
and unrelated failures omit `Resource`; an unknown category must not trigger
an automatic retry. A failed submission reports its specific diagnostic through
the existing authoritative mutation failure rather than inventing a ticket.
Known synchronous capacity failures preserve the gateway's `ResourceLimit`
classification and include `Resource=<category>` in the error message. This
also identifies admission failures which occur before an edit ticket exists.
Unclassified failures do not fabricate a resource category.

| Resource | Denied resource |
| --- | --- |
| OutstandingEdits | Concurrent pending edit admission |
| EditFootprint | Affected chunk count for one edit cohort |
| ActiveChunks | Active derived chunk metadata capacity |
| PreparedGeometry | One cohort's prepared surface and collision geometry bytes |
| ResidentGeometry | Retained source surface geometry bytes |
| RenderBytes | Prepared renderer-neutral resource bytes |
| RenderChunks | Drawable chunk binding count |
| FieldBytes | Committed owned density/material storage bytes |
| FieldPages | Committed field directory entries |
| PreparedField | One edit's prepared sample page bytes |
| CollisionFootprint | Chunk candidates in one collision staging cohort |
| PreparedCollision | One cohort's prepared collision position/index bytes |
| CollisionChunks | Resident collision chunk count after atomic replacement |

These categories describe actionable classes of capacity, not permanent ABI
promises about private page layout or constants. Allocation failures and other
unclassified limits retain the generic status and diagnostic. In particular,
collision resource revision exhaustion is not attributed to collision chunk
capacity. These three collision budget checks precede provider allocation;
denial preserves installed bodies, owner revisions and provider resource counts.
Public scene,
field encoding, package and network formats do not change. Internal persistence
adapters continue to project the more precise field denials to their existing
bounded persistence error family.

A tight field byte denial still leaves the revision, pages and prior collision
unchanged, and discards any staged publication. This candidate neither raises
resource limits nor introduces demand-driven residency. The preserved unchanged
Groundwork384m generator now reproduces `RenderBytes` at the same1849-packet
marker as the historical generic denial. Its renderer-neutral render-state
profile is configured to32MiB; the diagnostic receipt alone does not establish
the exact occupied/remaining byte count. It does not demonstrate exhaustion of
active chunks, field storage or collision capacity. The exact executable/source
overlay identities and qualification limits are retained in
[the preserved384m denial record](../Validation/WorldScalability/Terrain384.md).
Subsequent native footprint telemetry measured33,512,900 admitted bytes over388
fine chunks:23,205,260 vertex-capacity bytes and10,074,840 index-capacity bytes.
All2,518,710 retained indices fit16bits. The lossless compact-index implementation
candidate keeps the32MiB ceiling and fine rollback floor, and requires a new
unchanged384m replay before a capacity pass is claimed; see
[renderer index storage](RenderIndexStorage.md).

Focused regressions live in `TerrainFieldTests`, `TerrainCoordinatorTests`,
`TerrainRenderTests` and `TerrainPhysicsStageTests`. The collision budget test
checks distinct categories, unchanged public limit status, atomic pre-provider
denial and smaller-cohort recovery. The
[dynamic retirement qualification](../Validation/DynamicTerrainResidency.md)
records subsequently executed focused native build and regression gates.
