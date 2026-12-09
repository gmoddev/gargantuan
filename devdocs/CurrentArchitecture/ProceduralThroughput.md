---
status: implementation candidate
owner: procedural-streaming-throughput campaign
last_verified: 2026-11-30
---

# Source-backed preparation throughput

This preparation slice optimizes the existing
[source-backed Terrain](SourceBackedTerrain.md) boundary. The slice itself adds
no Luau native generator, worker-VM API, storage format or authority exemption.
The later composed candidate also contains the separately documented
[isolated Compute runtime](ComputeRuntime.md) and
[source-backed visual residency](SourceVisualResidency.md). The
[validation ledger](../Validation/ProceduralThroughput.md) separates executed
evidence from open qualification; historical deferrals below describe this
slice's original decision, not the whole composed candidate.

## Bounded source admission

`SourceResidency` still owns at most 128 records, two source read/decode jobs,
16 MiB of prepared-source reservations and one pending materialization. Source
tokens, issuing Script/run, lifetime/generation, deadlines, cancellation and
logical override identity remain unchanged. Known air is resolved without a Field
page. Materialization and retirement do not create logical edits.

The first attempt for one native 32³ leaf uses
`EditCoordinator::SubmitSourceMaterialization`. It validates every write belongs
to that leaf, admits at most 32,768 writes, at most 27 contour targets and at most
125 immutable halo dependency keys under the existing 128-key snapshot ceiling.
The source builds a vector reserved for 32,768 `SampleWrite` records (about 1 MiB
on this target), replacing the old 4,096-record packet vector. This is a deliberate
internal input/cohort increase, not an increase to ordinary authoring limits.
Ordinary cohorts remain at eight targets; public Luau `WriteRegion` remains at
4,096 samples. Runtime PhysicsStage accepts up to 27 source candidates while
ordinary coordinator admission continues to enforce eight.

The existing per-candidate Field, geometry and collision byte ceilings (16 MiB),
active-chunk and resident renderer/provider ceilings are still checked. A source
leaf denied for capacity retries using the old 16³ packets for that generation;
this does not reinterpret unavailable/quarantined publication as success. Full
coverage stays closed through partial preparation. No-op checks compare exact
density AND material, never just sign. Main examines at most 32,768 samples per
scheduling call. Absent retired records can be discarded in the bounded record
walk. A completed publication immediately refills the single slot after its
leases are released, preserving generation checks.

## Preparation and publication

The large-world rendering candidate adds
[detached collision preparation](../FutureArchitecture/DetachedCollisionPreparation.md)
for source-backed publication only. Its count-based backend permit precedes
canonical conversion allocation and immutable native BVH cooking on the existing
two-worker JobSystem. Main retains final source/activity/revision validation,
cache adoption, all live-body creation and atomic Field/content/physical install.
There is no early collision readiness or cross-frame live Stage. Reservation
denial retains the existing bounded packet fallback. Qualification and measured
frame-time benefit are pending in that candidate, separate from the throughput
evidence below.

`Snapshot::ReadRow` reads at most 35 contiguous X samples with the same exact page
representation as scalar reads. It batches directory/brick lookup and rejects
uncaptured dependencies and invalid ranges. The destination is scratch and can
be partially written on failure. Halo extraction preserves exterior canonical
air. A uniformly solid or uniformly air complete halo cannot contain an MC33
surface and skips extraction. No interior density/material value is discarded.

Prepared geometry is compared using exact spacing, indices, edge identity and
positions, matching the existing replica conditioning contract. Unchanged
collision geometry reuses the installed body. Normals/materials can still update
the visual. Only fully identical visual vertices/geometry skip visual publication;
the Field candidate still commits. There is no welding, topology approximation,
new meshing algorithm, reduced cave support or feature removal.

Hosted rendering occurs outside `Engine::Step`. Trusted hosts call
`Engine::PollSourcePreparation` after capture/draw, before pacing. This Main-only
safe point consumes finished work without waiting for workers or advancing
simulation, Luau, storage or demand. `PollTerrainWork(false)` does not rediscover
demand or reset producer claims. Existing transfer reservations still guard the
domain. PlaySession and standalone paths retain application pause/leaving/debug
and gameplay-hold guards. No public script ability to call this helper is added.

## Observability

`GARGANTUAN_WORK_TRACE` builds bounded diagnostic scopes. Without
`GARGANTUAN_TERRAIN_TRACE_FILE`, no record buffer is allocated. The optional
capacity is 1..1,048,576 records (maximum 92,274,688 bytes on measured Windows);
overflow increments the dropped count. The process exports JSONL after owned
workers have joined, refuses to overwrite an existing output, and contains
diagnostic allocation/export failures. Names are static literals. Writers reserve
distinct fixed slots; a join, not an atomic count alone, makes their writes ready
for export.

The larger opt-in ceiling supports a complete bounded multi-kilometre journey:
earlier 262,144-record captures dropped events before the relevant failure or
required delayed, partial windows. The default remains 131,072 records; disabled
diagnostics still allocate no buffer. The explicit maximum is 88 MiB on this
target, remains charged in process-memory observations, and changes no runtime
admission or visual resource budget. Matched journey arms must use the same
capacity. Historical truncated traces retain their original scope and verdicts.

`GARGANTUAN_TERRAIN_TRACE_START_SECONDS` optionally delays capture by a whole
number of monotonic seconds from the trace owner's creation (0..3600; default0).
Invalid values disable this diagnostic without allocating its record buffer.
Before-window traffic consumes no slots and does not increment dropped records.
Spans are included only when their start is inside the window; an earlier span
that ends later is omitted rather than clipped or assigned a partial duration.
Nested spans after opening can therefore lack their pre-window parent ID;
the window contains incomplete stage history and must be interpreted as such.
The JSONL header retains `origin_ns` and adds `start_delay_ns`, absolute monotonic
`capture_start_ns`, and export-time `capture_end_ns`. Event `at_ns` stays relative
to the original origin, so a delayed file is not mistaken for startup coverage.
An owner retired before the scheduled start can have end earlier than start and
zero records. The capacity ceiling and output overwrite protection are unchanged.

Source generations and native edit tickets correlate demand, dispatch, decode,
admission, retirement and readiness. Nested stages include exact Field
materialization, halo traversal, surface/conditioning, mesh/material preparation,
collision preparation, publication and CPU GPU-upload submission. Monotonic elapsed
and thread CPU are distinct. Windows CPU accounting has coarse scheduling quanta;
zero short-scope CPU does not prove no work. Nested/overlapping spans must not be
added into a critical-path total. GPU device execution/fences and durable provider
IO/mutex/fsync are not exposed by these scopes. Multi-domain ticket IDs require
domain context; the retained measurements contain one source world.

## Historical deferrals of the original preparation slice

The following records the original throughput decision. Later implementation of
Compute and source-backed visual residency does not retroactively qualify their
performance or close the current campaign's remaining coverage and gameplay gates.

The measured dominant path was serial small-cohort preparation/publication and
frame opportunities, with repeated work, rather than a saturated VM worker pool.
The game reuses deterministic numerical terms and yields on a shared bounded
active budget. The measured optimized route supports walking and substantially
faster flight without a new computation authority boundary. Isolated worker VMs
are therefore deferred, not declared impossible or proven unnecessary for all
workloads. A future general facility would need pinned pure module graphs,
immutable bounded inputs/results, owner/run/version identity, cancellation,
memory/deadline enforcement and Main admission; it must expose no DataModel
access from workers. Existing authoring/schema VMs are not that facility.

Distant visual-only source residency is also deferred. Existing visual-density
LOD operates over available fine source data and does not make source generation
or collision admission free. General coordinated BlockGrid source retirement
remains absent. Neither gap is concealed by a larger default near-world footprint.
