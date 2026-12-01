---
status: implementation candidate; focused native and gameplay measurements pending
owner: large-world-rendering publication lane
last_verified: 2026-12-01
---

# Detached hierarchy decode and conversion

The actual Groundwork 256-11 Native12 trace records a 53.8504 ms
SourceHierarchyPublish interval within a 59.8518 ms EngineStep. A 64-tile
publication synchronously decoded packed meshes and converted renderer resources;
decoder intervals totaled approximately 26 ms. The campaign retains the original
trace at `Evidence/Completion/Remote/VisualFollowup/CompletionViews256-11-Terrain.jsonl`.
These are existing measured CPU wall intervals, not a measurement of this change,
not GPU completion time, and not proof that every long frame has this cause.

This implementation starts at Engine `3c3554f41d4d919d7b2649036d2f4724b71892b6`.
It adds a narrow RenderStage preparation seam for immutable visual-tile batches.
It does not alter exact MC33 contours, material contents, seam/coverage policies,
collision readiness, renderer GPU scheduling or the synchronous control path.

## API and ownership

Main calls `ReserveVisualTiles(Grid, Changes, AggregateLimit, OtherChunkCount,
MaximumPreparationBytes)`. It validates sorted keys and exclusive raw/packed input,
then pins all immutable inputs, old RenderState, palette, material mode generation,
owner identity and copied limits before dispatch. It returns a derived existing
PublicationPreparation. The existing TerrainRuntime JobSystem runs its
`Prepare(stop_token)`; there is no new worker pool or public Luau facility.

Worker preparation decodes one input at a time and invokes the same MakeChunk
converter used by synchronous StageVisualTiles. It builds private maps/resources
and the complete sorted draw list. It never reads or mutates live RenderStage
state, Field, DataModel, physics, VM or a source-owner record. The only shared
mutable operations are atomic lifetime checks, trace/accounting observations and
the existing process-wide atomic render identity allocator. Unused identities
from stale work are disposable; content is never published early.

Main calls `StagePreparedVisualTiles` with the same keys, immutable source owners,
grid and limits. It rejects an unfinished/failed/already-admitted result, different
owner, retired lifetime, replaced old Current snapshot, changed material mode
generation/palette or any mismatched parameter. On success it creates the existing
StagedPublication token. Install/discard remains one Main atomic operation, with
the complete old draw cohort retained until install. No packed decoding or
material conversion remains in this Main admission method.

The root Runtime bridge additionally owns policy/source/physical generation
fences. The hierarchy owner must retain its sorted changes, requested coverage,
tile/neighbor generations, override closure and physical-mask identities until
finalization, and revalidate them before installation. Those semantic fences are
not implied merely by a matching RenderStage snapshot. This file documents the
RenderStage seam; composition and gameplay evidence qualify the whole path.

## Retained inputs and bounded transients

The async path deliberately retains every candidate input through Main
finalization/drain. It never calls VisualPublicationTransfer.Consume and never
holds the old synchronous stack-referencing Consume/Restore callbacks. Source
owners do not relinquish inputs or require consumed-derived regeneration on an
async failure. Their ordinary generation fences still prevent restoring stale
records. Synchronous consumed-prefix controls remain unchanged.

Per-stage admission allows one active detached visual conversion. A process-local
ledger admits at most four permits and 256 MiB aggregate conservative transient
reservation. This ledger is specific to immutable hierarchy conversion; it is
**not a global renderer or GPU-memory cap**. The critical fine/legacy stage
retains its 32 MiB converted admission ceiling. Optional hierarchy conversion
uses an independently selected limit up to `RenderStage::MaximumVisualTileBytes`
(128 MiB); that upper bound does not automatically select a larger world budget.

Each permit reserves the old current admission bytes, its captured snapshot
metadata, and an incremental envelope
of `MaximumPreparationBytes + max(0, AggregateLimit - oldCurrentBytes)`.
AggregateLimit is bounded by 128 MiB, while MaximumPreparationBytes remains
separately bounded by 32 MiB. The old
state is never credited as freed before atomic install. Within the incremental
envelope, preparation charges unique raw/packed input allocations (including
shared material fields), copied map/draw/candidate metadata, all converted output
prefix buffers, and the largest simultaneously active decode/converter scratch.
Packed decode uses its existing conservative decoder work bound. Converter scratch
uses the same bounded calculation as the synchronous hierarchy path. Exhaustion
fails the whole private candidate; it never silently falls back to Main conversion.

Old snapshot metadata includes RenderState, map keys/node allowance, the duplicate
fine wrapper in a variant pair, and the old draw vector's actual capacity/header.
This is separate from copied new metadata and old converted payload. It remains
charged when the old Current is replaced or its owner retires; no draw/node
allocation is credited merely because the source edit changes one tile.

The permit's reservation survives cancellation and Main abandonment until the last
actual worker or uninstalled publication-token reference is destroyed. Admission
transfers the lease to the staged token as well as the output; dropping the
Preparation object cannot free that permit while uninstalled converted output
remains. Install transfers output into ordinary current resident ownership;
discard destroys uninstalled output before releasing its lease. A weak stage reference plus shared atomic
lifetime token prevents late worker access to a destroyed owner. A 30-second
elapsed deadline includes queue time and is checked between bounded tile calls;
individual existing conversion calls are not forcibly preempted. Cancellation is
also passed into the packed decoder. No immediate physical-memory release or
allocator-overhead bound is claimed by these capacity reservations.

## Explicit optional conversion capacity

The composed Native15 Balanced256-15 workload made actual ready progress from
64 to 86 tiles but retained 642 prepared-publication denials with
`RenderBytesExceeded`. The recorded accounting was 14,408,528 bytes of fine
converted content and 10,169,686 source geometry bytes. Its selected 40 MiB
Terrain allowance could admit 31,773,354 converted optional bytes, while the
prior combined 32 MiB guard reduced the effective optional ceiling to 19,145,904.
This was a demonstrated capacity mismatch; increasing the cache or generation
throughput cannot remove that independent denial. Native15 remains a failed
76.594-second run, rather than retrospective evidence for this correction.

The bounded correction leaves `MaximumBytes` at 32 MiB for critical fine chunks
and legacy visual variants. `StageVisualTiles` and `ReserveVisualTiles` accept
only an explicit optional aggregate limit up to the separate 128 MiB ceiling.
Neither method increases the selected preparation allowance or the existing
512-tile/object count limit. A greater-than32MiB retained optional snapshot is
included in the same old/input/new-prefix reservation before another worker is
dispatched. Two large reservations may exhaust the unchanged 256 MiB process
ledger before the four-permit count is reached. No old snapshot is credited as
free, and changing a prepared batch's limit from 64 to 32 MiB remains `Stale`.

The fine/legacy entry point explicitly rejects an optional current snapshot
above its own 32 MiB ceiling before subtracting the remaining fine budget, and
enforces that same ceiling at final admission. Sharing the RenderStage type does
not allow an optional hierarchy budget to widen critical fine admission.

The Runtime owner separately selects policy-aware combined fine/optional limits
and physical-priority eviction. Those composition changes are required to use
the wider optional seam; this RenderStage checkpoint alone does not claim that
a large playable world is supported. Current-stage converted accounting also
does not bound retained frames, all source payload, transfer buffers, GPU
resources, SDL retirement, or process memory.

`TestExplicitVisualTileCapacity` constructs an actual converted cohort above
32 MiB under an explicit 64 MiB selection. It covers synchronous and detached
admission, exact-byte boundary/one-byte denial, unchanged complete tile counts,
old wide-snapshot reservation, lowered-limit staleness, unchanged fine32MiB
admission, separate preparation bounds and aggregate256MiB permit exhaustion.
This lane authored the checks but did not run a native workload; root owns the
focused composed build and qualification.

## Diagnostics

Base `GetPreparedRenderBytes()` reports new converted output bytes, excluding the
old snapshot. `RenderStage::GetVisualPreparationInfo` exposes:

- RetainedInputBytes: unique immutable input buffer graph pinned by this permit.
  These are the same objects the source owner may already pin; do not add this
  number again when its unique graph traversal already includes them.
- PreparedRenderBytes: newly constructed converted prefix resources.
- ReservedPreparationBytes: conservative old-payload/old-metadata-plus-incremental
  permit envelope. Old metadata does not increase resident headroom or draw limits.
- PeakPreparationBytes: observed charged old/input/metadata/output/decode/converter
  peak, not measured allocator or GPU usage.
- MetadataBytes and RetainedOldRenderBytes separately expose the permit's copied
  metadata allowance and captured old converted resource charge. Input bytes are
  not metadata. Old render charge is already represented by the current stage
  while CapturedCurrent is true; avoid counting it a second time there.
- OldSnapshotMetadataBytes: captured old snapshot map/draw/header capacity,
  separate from payload and new copied metadata. Existing RenderCharge includes
  converted payload rather than this metadata, so the pending owner charges this
  field even while CapturedCurrent is true. Source observation adds old payload
  only when CapturedCurrent is false.
- CapturedCurrent is a Main-only observation of whether the still-live owner has
  the exact old snapshot. It is false for a retired owner; the permit can still
  retain that old resource graph. This query is never used from a worker.
- Complete: preparation reached a terminal state, including cancellation/failure.
  The caller still uses Prepare's EditStatus to distinguish successful completion.

DetachedVisualTileConversion, DetachedVisualTileDecode,
DetachedVisualTileReservation and DetachedVisualTilePeak traces separate worker
cost from Main admission. Reservation counters and peaks are not frame-time gains.

`DetachedVisualTileEnvelopeDenied` emits at most one event per failed worker
batch, before discarding its private output. The fields are `id=reason`,
`related=unique input bytes`, `x=completed converted prefix bytes`,
`y=copied metadata bytes`, `z=required incremental allowance`,
`units=selected incremental allowance`. Reasons are:

- 1: retained metadata/input/prefix plus next decoder charge.
- 2: vertex/index conversion sizing guard; required allowance is a strict lower
  bound (`selected+1`) rather than a guessed complete output size.
- 3: retained prefix plus decoder and converter charge.
- 4: conversion hit preparation space before resident space; required allowance
  is a strict lower bound rather than a complete unconstructed result size.
- 5: retained prefix, decoder, converter and completed next output charge.

These are conservative admission charges, not actual process/GPU memory or
measurements of an entire batch that did not finish. The event allows a failed
prefix to be distinguished from the successful-only peak event without changing
conversion, admission or cancellation behavior.

## Local allowance versus process-wide pressure

Local metadata/input insufficiency, worker-prefix exhaustion, and an individual
reservation larger than the 256 MiB process ceiling remain
`CohortGeometryBytesExceeded`. Existing process-wide permit count or occupied
byte capacity returns `Unavailable`: another owner's actual drain can restore
admission without changing this world's policy or inputs. The source owner can
memoize deterministic local capacity failures while retrying transient global
occupancy. No rejected lease consumes a count or byte reservation.

Native16 `CompletionViews256-16-Terrain.jsonl` records 76 successful reservations
and 63 later worker `CohortGeometryBytesExceeded` failures. Those particular
failures were local incremental-envelope exhaustion rather than global permit
pressure. Its final charge was:

| Category | Bytes |
| --- | ---: |
| Old converted output | 17,291,966 |
| Old snapshot metadata | 44,176 |
| Selected converted resident limit | 26,943,155 |
| Unused resident headroom | 9,651,189 |
| Selected preparation allowance | 8,388,608 |
| Incremental envelope | 18,039,797 |
| Retained immutable inputs | 6,082,903 |
| New copied metadata | 245,408 |
| Remaining new output and sequential scratch | 11,711,486 |
| Whole old-plus-incremental reservation | 35,375,939 |

A game-selected 24 MiB Terrain preparation share under a 32 MiB combined
preparation policy preserves the existing 8 MiB BlockGrid share. For those
same charges it would provide 28,488,702 bytes for new output plus sequential
scratch and reserve 52,153,155 bytes overall. This is bounded calibration rather
than a universal guarantee: on the observed x64 layout, maximum permitted codec
decode and converter charges total about 2,903,216 bytes. Covering every possible
converted prefix up to this selected resident limit conservatively requires
26,523,493 preparation bytes (about 25.30 MiB). The old trace has no failed-prefix
charge and cannot establish the exact minimum for its actual candidate batch.
This checkpoint changes no numerical policy or game profile. The owner retains
Native16's failed result and qualifies subsequent game configurations separately.

## Focused verification and open evidence

TerrainRenderTests adds exact synchronous-vs-detached expanded-vertex/index,
normal/tangent/tint/material-field and admission parity across tint, PrimitivePbr
and BlendedPbr. It covers aliased input charge, no partial publication, repeated
admission, old-current/config/owner/grid/input/limit mismatches, queued cancellation,
dead owner, late decode failure after a converted prefix, discard rollback and
bounded global permit exhaustion/retirement. Existing synchronous packed and
consumed-prefix tests remain controls.
Sparse replacement against a384-tile old snapshot covers separate metadata
reservation/retirement without changing payload headroom. Four uninstalled tokens
with abandoned Preparation objects still exhaust the four-permit count; install
and discard return those permits at the correct ownership boundary.

At this authored checkpoint no native test or workload has run in this lane.
Root must compile the composed Runtime/source bridge, run focused regression and
sanitizer coverage as applicable, and compare actual publish/EngineStep intervals
and full process/GPU peak on the same gameplay configuration. The extra retained
input envelope can produce a legitimate capacity denial where synchronous prefix
consumption fit; retain and report that result. Do not claim the measured hitch
resolved until the composed gameplay trace demonstrates it.
