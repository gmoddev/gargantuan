---
status: implementation candidate
owner: world-scalability campaign
---

# Terrain resource admission diagnostics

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
denial and smaller-cohort recovery. Native build/run qualification is pending
at authoring.
