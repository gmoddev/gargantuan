---
status: engine-handoff-contract
owner: engine-population
reviewed_on: 2026-12-04
related_studio_candidate: 694ccfb
---

# AI1 authored population, virtual inspection and persistence contract

## Status and owners

This document defines the selected Foundation 1 representation and a bounded
handoff to Studio Foundation 13. Native population record operations live in
`include/gargantuan/population/PopulationRuntime.hpp`; authoring uses existing
Folder, Attributes and Tags machinery. New native population classes, a second
Explorer, another PropertyInspector and per-generated-person Instances are not
required for this slice.

The request/reply vocabulary below is the versioned integration contract. It
does not claim that a production Studio consumer or every named EditorHost
adapter is already implemented. The qualification ledger must separately name
native record-query tests, authored save/reopen tests, actual Engine/Luau proof,
and installed Studio proof. An adapter that has not been executed cannot be
reported as a native Studio qualification.

Studio source `foundation/studio-13-creator-tooling` at `694ccfb` was inspected
read-only. It retains the current LUI application, project-generation and
document owners, command catalog, Explorer/selection, schema Properties, native
history, and Play diagnostics. No AI1 lane modifies that active worktree.

## Authored objects versus generated records

The first authoring representation is a versioned data convention over real
saved Folder Instances. The existing canonical schema, Attributes/Tags
validation, project persistence and EditorHost history remain the owners.
An actual authored individual can have a real Folder; procedurally generated
individuals do not acquire one for inspection. Runtime individuals may retain a
stable template key without retaining a live authored Instance pointer.

| Authored concept | Ordinary representation | Required meaning |
| --- | --- | --- |
| Population definition | Folder tagged `PopulationDefinition` | Versioned configuration and a stable population key. Does not contain every generated individual. |
| Template | Folder tagged `PopulationTemplate` beneath a definition | Stable template key and creator-defined scalar/default fields. No native behavior callbacks. |
| Explicit individual | Optional Folder tagged `PopulationIndividual` | A finite authored initial individual definition, not the mutable runtime record itself. |
| Group | Optional Folder tagged `PopulationGroup` | Stable group key and game policy configuration; not a scheduler/authority owner by implication. |
| Initial placement | Explicit individual attributes or a bounded game-authored placement definition | Initial logical location, template/group/partition and fidelity. No claim of physical spawn clearance. |
| Gameplay zone | Folder tagged `GameplayZone` | Stable zone key and bounded sphere/box membership geometry. No new WorldRoot or independent physics world. |

Convention version 1 uses PascalCase attribute names. Definition fields are
`PopulationSchemaVersion = 1` and `PopulationKey`. Template/group entries use
`TemplateKey`/`GroupKey`. Explicit entries use `IndividualKey`, `TemplateKey`,
`GroupKey`, `Partition`, `Fidelity` and `LogicalPosition`. Zone entries use
`ZoneKey`, `Shape`, `Position`, and either `HalfSize` or `Radius`. The importer
must validate finite geometry, positive extents, recognized fidelity/shape,
duplicate keys and all cross-references before runtime admission. Missing
optional fields must have documented defaults, never an implicit name/path key.

These are data-convention names, not new reflected classes or a second schema
registry. A future native authoring class is justified only when canonical
schema metadata, reference editing or validation cannot reasonably be supplied
by this bounded convention. Do not install runtime native hooks through custom
class registration. Game behavior remains ordinary Luau.

Use exact opaque stable keys at serialized/editor boundaries. Native uint64
identities, scope and record revisions are represented as exactly 16 lowercase
hexadecimal characters, never rounded through Luau/JSON double. A durable
IndividualId has separately encoded `World` and `Value` fields. `PopulationKey`
maps to World; `IndividualKey`, `TemplateKey`, `GroupKey` and `ZoneKey` use the
same 16-character form. Runtime handles encode `Scope16:Slot8:Generation8`.
Partition is an integer in the configured range (initial maximum 64 partitions,
indices 0..63); fidelity is one of Full, Reduced, Abstract or Dormant. Initial
authored zone admission is capped at 64 static boxes/spheres. Project/template
keys and runtime handles have different meaning;
neither paths nor display names define identity. No hashing rule is implicitly
authorized by this convention. A converter must explicitly map and validate
authored stable keys into the population's chosen identity namespace.

Authored edits use ordinary EditorHost commands on the actual Folder ObjectId
with the current project generation/revision, capability checks and normal
history. Undoing authored configuration changes the initial definition; it is
not retroactive mutation of a running Play population. Save/reopen must preserve
configuration and stable key values through existing project persistence.

## Virtual selection identity

A projected population entry is discriminated from an Instance row. Its ticket
contains:

```text
Kind = PopulationIndividual
ProjectGeneration
RuntimeGeneration
PopulationScope
Handle = { Scope, Slot, Generation }
IndividualId = { World, Value }
RecordRevision
```

The EditorHost/Studio session owns project and runtime generations. Population
owns scope, handle generation, durable identity and record revision. All fields
participate in validation; `RecordRevision` is an optimistic mutation precondition,
not an immutable selection lifetime. Refreshing an existing selected individual
can update its displayed revision only after validating the same live identity.

Do not place a synthetic ObjectId in existing Instance SelectionService, map a
population handle to an invented hierarchy path, or use page/row index as
selection identity. Extend the existing selection owner with a discriminated
record reference when Studio implements this handoff. A linked Character is a
separate nullable live ObjectId, displayed as an association and validated in
its real DataModel scope. Removing/replacing that Character does not replace
the person. Population shutdown, world replacement and handle reuse invalidate
old tickets even if display names and slot indices match.

## Bounded inspection surface, version 1

The authoritative adapter must offer the following semantics over the native
population owner. Operation names below are handoff names; they are not claims
of existing ordinary Instance RPCs.

| Operation | Input / admission | Output |
| --- | --- | --- |
| QueryPopulation | Exact project/runtime/population binding; filter; optional cursor; requested limit 1..256; requested scan allowance 1..4096 | Bounded records, `Scanned`, `Complete`, next cursor and catalog revision; a partial page can be empty when the scan budget is exhausted. |
| InspectIndividual | Full live selection ticket, with current identity and optional expected record revision | One owned record snapshot, current revision, next-activity summary if available, current memberships with completeness, and nullable Character association. |
| GetPopulationDiagnostics | Exact live binding | Bounded counters/service ages and owned-capacity bytes. These are not process-private memory or GPU memory. |
| QueryIndividualZones / QueryZoneIndividuals | Exact binding plus zone/record identity and revision-aware cursor | Bounded membership/result page with completeness and zone/catalog revisions. |
| MutateRuntimeIndividual | Explicit runtime-edit authority, live ticket, expected record revision, closed bounded field patch | Updated record/revision or a typed rejection. This is not SetProperty on an invented ObjectId. |

Supported initial filters are finite closed fields: partition, group, fidelity
and physical-association presence. Zone filtering uses the zone owner rather
than arbitrary executable predicates. Display-name/text search or game-specific
predicate evaluation needs a separately bounded game projection; it cannot
scan all game data on every UI keystroke. Do not add unrestricted regex, query
code or native-pointer exposure.

Native `QueryCursor` binds `Scope`, `CatalogRevision` and `NextSlot`. The adapter
also binds the full project/runtime generation and exact normalized filter and
query version. A changed population catalog returns `CursorStale`, with no
mixed-revision continuation; the caller restarts. A cursor cannot be reused
against another population, generation or filter. Results own copied values,
not storage references. An Inspect result may be stale immediately after reply;
all later mutation revalidates current state.

The protocol hard cap is 256 records and 4096 visited slots per operation.
The adapter additionally caps encoded bytes before publication and must return
a smaller page or explicit Capacity result if even one projected row exceeds
that byte allowance. It may not silently omit required identity or revision
fields. The initial row projection excludes full game-data blobs; it reports
their byte count and an explicitly authorized bounded display summary only.
The ordinary EditorHost frame/response limit remains in force; these caps do
not authorize a larger frame. No total-count promise may hide a full population
scan on every page. Counts should come from maintained counters or be explicitly
bounded/incomplete.

Studio requests only visible pages plus a small bounded prefetch window.
Collapsed populations request no individual pages. Container recycling and
filter changes cancel old requests and compare project/query generations on
arrival. List expansion does not mean complete snapshot creation. Selection
survives paging only through its identity ticket and a bounded targeted refresh.
If the row is filtered out, the existing selection owner determines display
policy; it cannot redirect selection to the next row at the same index.

## Runtime mutation and diagnostics

Read-only inspection is the default. Runtime-edit operations must be explicitly
enabled for a disposable local Play/authorized server context. Ordinary clients
cannot query hidden populations or write records. A read-only attachment is not
a mutation capability. The runtime record owner validates Main affinity,
scope/generation, expected revision, ranges, totals and field bounds before
committing. Record deletion rejects late activity/inspection replies and frees
owned resources according to the bounded retirement contract.

Typed errors include InvalidArgument, Capacity, StaleHandle, RevisionConflict,
CursorStale, NotFound, Paused and Stopped where applicable. Authoring-generation
and authorization rejection are adapter failures before native record mutation.
An unexpected error becomes a bounded `[AI:Population]` diagnostic, not a modal
dialog, focus change or silent fallback mutation. App inspection cannot resume
or advance paused gameplay; next due time and service lateness remain snapshots
of the authoritative simulation clock.

No full game-data replication is implied. Private memories, relationships,
faction or narrative values stay game-owned. A creator display exporter must
be explicitly installed, bounded in output and execution, and run through the
existing Luau deadline/security boundary. Its name or shipped location grants
no extra authority.

## Persistence compatibility

Foundation 11 already owns provider-neutral DataStore admission, byte/document
limits, record revisions/CAS, deadlines, cancellation and UnknownOutcome.
WorldSaveService already owns save/world selection and compatibility. Population
must reuse these boundaries; it does not choose credentials, host filesystem
paths, another database or an automatic client-publication channel.

A future durable population payload must version its schema and include:

- world/population identity and durable individual IDs;
- stable template/group/partition references and logical location;
- logical fidelity and the game-owned versioned data payload;
- simulation time, pending meaningful activities and their semantic IDs;
- the exact checkpoint/event policy needed to distinguish completed, pending
  and ambiguous irreversible outcomes.

Runtime population scope/handle slots and generations, native pointers,
Character ObjectIds, query cursors, worker state, temporary activity delivery
attempts and Studio row tickets are not persisted durable references. Reload
allocates fresh runtime identity and explicitly rebuilds derived indexes and
due queues. A pending activity cannot be restored by deserializing a closure.
The later storage owner must define code/policy/template compatibility and
migration before interpreting its payload.

Foundation 1 may demonstrate bounded serialization/restoration into a fresh
runtime at fixed schema and simulation time. Such a proof establishes exact
field round-trip and stale-runtime rejection only. It does not establish atomic
whole-world checkpoints, multi-record transactions, crash recovery, offline
progression, save-slot migration or production capacity. Runtime record revision
is not a DataStore revision: store CAS uses the provider's exact opaque revision.
Never automatically replay a write whose result is UnknownOutcome.

Provider limits are independent of population counts. Current provider values
are bounded to 64 KiB, and local profiles default to 10,000 records/32 MiB
accounted payload. A one-record-per-person layout cannot simply promise 100,000
durable people. Future chunk/manifest or game-level record packing must respect
those limits and qualify its own coherent commit protocol. Authoring project
saves persist Folder definitions, not the live native population automatically.

## Handoff acceptance and remaining work

Engine-side acceptance must check actual authored definition save/reopen;
template reference validation; explicit versus generated individual behavior;
bounded pagination and stale cursors; per-record revision conflicts; removal and
scope/slot reuse; paused runtime inspection; and isolation from project dirty
state/history. Persistence controls must report exactly which fields and which
existing provider were exercised.

Studio Foundation 13 or its successor owns adoption into its existing Explorer,
Properties, selection, command and project-generation architecture. A native
Studio proof must identify the exact Studio/Engine/LUI pins and show virtual
selection/property display, page/filter churn, removed-record rejection, project
replacement and no 100,000-row allocation. Until then this is an explicit
Engine-side handoff, not completed production Studio integration.
