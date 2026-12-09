# Bounded Terrain publication fallback and recovery

The parent-owned unchanged Native45 crash capture identifies
FAST_FAIL_FATAL_APP_EXIT (subcode7), abort/terminate while unwinding an escaped
RenderPublisher publication-byte failure through the existing EditorHost reader
thread owner. It does not identify a stack-buffer overwrite or GPU driver fault.
This change corrects the demonstrated publisher fallback; the host/session
failure boundary is a separate parent-owned slice. Historical failed receipts
are retained and no64MiB publication limit is raised here.

AppendBoundedTerrain previously retried only when VisualVariants was nonempty.
GetFineTerrainRenderState swaps those legacy variants but leaves hierarchical
VisualTiles intact. Consequently a hierarchy-only optional overflow had no
usable physical fallback. Native WorldRoot now exposes an optional immutable
physical snapshot: nullopt means unknown/capture failure, an engaged null pointer
means verified-empty. Source-backed capture uses the same verified fine mask;
fully resident physical-family snapshots can still hold legacy variants, which
the helper reduces to their exact fine side only when fallback is required.
Capture allocation failure is unknown. Engine, PlaySession, spatial viewport and live
domain viewport publishers copy this owner-provided snapshot. Default authoring
preview/old one-argument setters retain legacy variant derivation; no provenance
is invented from arbitrary Chunk or VisualTile keys.

The helper snapshots the prior create/remove vector sizes and Terrain draw list.
It tries the requested cohort, rolls those three channels back, then tries the
CURRENT physical snapshot if available. Final denial rolls back too. It does
not replace unrelated scene/texture/UI/BlockGrid payload, use stale published
physical geometry, admit over-budget results or acknowledge partial dirtiness.
The existing successful transaction commits exactly the chosen Terrain baseline.
Nonterrain-only or physical-over-budget results still reach the same explicit
publication failure, for the separately corrected host/session error boundary.

Suppression is scoped to requested identity, known/unknown physical identity,
published delta baseline, publication limit and base-payload bytes. An unchanged
truly oversized cohort does not retry every frame. A changed baseline can require
one new delta attempt; decreased base pressure re-evaluates the SAME immutable
cohort. Full resync also re-evaluates. This fixes permanent pointer-only
suppression after a transient scene/texture upload. Only constant weak identity
and scalar metadata are retained; no queue, worker, new service or extra byte
authority is added. Explicit physical snapshots share existing immutable
resources and remain bounded by physical/current-state ownership.
Weak provenance comparisons use owner identity, distinguishing an expired
nonempty snapshot from verified-empty. A normalized legacy fine snapshot can be
reused only when both requested and physical owner provenance still match and
the published state has no optional tiles/variants. This avoids per-frame clone
identity churn without retaining stale physical geometry or a new cache.

New bounded trace attribution on actual attempts/fatal fallback failures:

| Event | id | related | x | y | z | units |
| --- | --- | --- | --- | --- | --- | --- |
| RenderTerrainPublicationBudget | physical available | base publication bytes | requested total bytes | physical total bytes (0 if unknown) | limit | full-resync flag |
| RenderTerrainPublicationCounts | 0 | pre-Terrain mesh creates | requested Chunk count | requested VisualTile count | physical Chunk count | physical new mesh creates |

Byte totals use the existing conservative EstimatePublicationBytes, including
all pre-Terrain payload. Base can include viewport-scene terrain; it is not a
global memory or GPU allocation measurement. Requested/physical totals include
base, so they are not additive. Suppressed successful fallback frames do not
repeat diagnostics. If a suppressed fallback later fails, its requested estimate
is recomputed for exact attribution before rollback. Counts are native maps and
new-resource transfer counts, not promised actual complete rendered geography.

`gargantuan_renderer_publication_tests --terrain-budget-recovery` adds an actual
publisher/projection control at a deliberately small32KiB budget. It covers
mixed hierarchy without legacy variants, stable oversize, changed physical
identity at the same requested pointer, pure hierarchy with verified-empty,
unknown-vs-empty denial, temporary nonterrain pressure followed by quiet recovery
of the same cohort, full-resync fallback/recovery, removals and hard nonterrain
failure preserving prior ID/projection. The existing legacy variant control now
requires quiet recovery when transient pressure clears, while retaining its
original fine fallback/full-resync/hard-failure checks.

Native compilation, focused execution, exact observed whole-publication deficit
and unchanged actual Journey acceptance remain parent-owned and pending. A
successful fine fallback prevents this routine budget failure from escaping; it
does not prove the requested distant cohort fits64MiB or relabel the managed
journey complete. Legitimate remaining publication-capacity calibration requires
the new exact stage measurements, rather than inferring bytes from the crash.

## Native46 observed omission, copied witness and bounded graph envelope

The parent-owned Native46 Journey25 elevated image shows trees floating beyond
the fine Terrain square. Its old managed predicate inspected logical BlockGrid
coverage, so CPU Terrain preparation could pass while the renderer publisher
correctly chose physical-only fallback. The raw verdict remains retained; that
image is not qualified as complete visual coverage. At175.309s the exact budget
event has Base1,408 bytes, Requested71,106,340, Physical1,408 and Limit67,108,864;
the requested closure is9 fine plus451 optional records. This is a measured
publication graph-capacity gap, separate from source generation and GPU readiness.

Immutable frames now carry TerrainPublicationAvailable/Complete and
TerrainRequestedDraws/TerrainChosenDraws. The publisher compares the requested
and chosen actual draw vectors by value (mesh, item transform/shadow, material,
visibility, primitive bindings, geometry variants and logical identity), not
snapshot pointer or count alone. Equal-count changed material bindings are
incomplete; equivalent copied vectors and legacy resource-only warm variants
remain complete. Every successful preparation computes it, including quiet,
binding, fallback and removal publications. Projection checks bounded counters
and consistency with the installed/retained chosen closure before mutation,
then copies the values. EditorViewport VisualDiagnostics and EditorHost's
additive Version1 result expose the same four names. Compatibility snapshots
without this contract are unavailable. There is no new owner, queue or cache.

This witness certifies producer publication intent only. It does NOT prove
source-plan completion, GPU mesh/material upload, allocator readiness, visible
pixels, frustum coverage or collision. The parent separately updates the game
predicate to require it alongside the existing unchanged gates; this native
checkpoint does not change gameplay scripts or managed timing.

For an explicitly selected valid hierarchical profile, the total publication
graph budget is OriginalBaseBudget plus
GetCombinedTerrainRenderLimit(Policy)-RenderStage::MaximumBytes. This reuses the
existing converted-envelope policy: at most96MiB above unchanged64MiB base,
so High has160MiB total. Implicit/disabled/nonhierarchical policies have no
extra allowance. The pre-Terrain base must still fit OriginalBaseBudget; later
BlockGrid work receives only its original remaining budget. A final total check
precedes ACK/reconciliation. The original hard nonterrain failure remains even
when the extended total could hold it. Saturating addition preserves overflow
behavior. Source/native geometry, GPU upload/queues, process leases, historical
resources and all existing byte/lifetime owners remain independently bounded.
This copies references to already-admitted immutable buffers, not a global
process/GPU allocation or memory-plateau guarantee, and does not guarantee every
possible combination fits the finite effective limit.

RenderTerrainPublicationLimits records related=original base budget,
x=effective total, y=derived allowance, z=actual pre-Terrain base and
units=full-resync. The existing Budget event now uses the effective total in z.
RenderTerrainPublicationExtension records related=actual base, x=requested
total, y=original base budget, z=effective total, units=allowance when an
otherwise successful requested transfer exceeds the old base budget. Values
are the existing publication-graph estimate, not additive unique memory.

The focused --terrain-budget-recovery controls additionally check copied
fallback=false, physical-only=true, equal-count changed-binding=false,
equivalent-vector=true, legacy warm fallback=true, changed fine, quiet recovery,
full resync, removal, malformed-counter atomic denial and projection copy.
An explicit small profile is installed through the normal mutation gateway;
it carries already-admitted Terrain above the tiny base while still denying
base-only excess. The96MiB maximum and unchanged legacy/default base are checked.
Native execution and actual held-renderer acceptance remain parent-owned.
