# Source-backed Terrain foundation

This opt-in offline foundation separates logical Terrain contents from the
resident Field and its render/collision resources. The accepted design is
[Source-backed spatial residency](../../docs/adr/SourceBackedSpatialResidency.md).
Qualification receipts are recorded separately; implementation presence does
not qualify every target, transport or performance claim.

`ClearRegion` still changes logical contents to canonical air. Releasing native
collision-area demand retires physical pages without editing the source. The
ordinary fully resident Terrain path and its startup limits are unchanged.

## Ownership

The Terrain owns `RegionSource`, its logical revision and modified-leaf overlay.
WorldRoot owns its representation-specific `SourceResidency` provider. Existing
world collision-area holders aggregate demand, including independent overlapping
holders. There is no second public residency registry. Opt-in automatic demand
uses native local-player KinematicCharacter poses;
other controlled characters can use explicit area holders.

Main owns requests, creator Luau, edits, admission and publication. Two existing
native preparation workers retrieve and decode immutable bounded results. They
never execute creator Luau or mutate the live Field. Unresolved source addresses
are unavailable, including ray/capsule paths and required halo content; they are
not successful air. The shipped walking controller waits for coverage and uses
bounded next steps on source worlds. Its physical velocity is retained while
source demand catches up.

Area readiness preserves the original requested min/max bounds through native
source coverage. Reconstructing bounds through float center/extents can cross
an exact lattice plane and require a leaf outside the held demand. Swept query
bounds remain conservative, and no-source/network admission retains its existing
checks.

Source slots are unique within the host-selected persistence runtime. The source
definition binds kind, lattice, version, seed, configuration and resolved material
content. Authored sources additionally bind the sorted complete baseline index.
Logical revision, provider CAS revision, source lifetime, Script/run token and
physical Field/activity generations remain distinct.

## Public creator API

These methods are declared in `assets/classes/Terrain.luau`; generated schema and
reference tooling consume those declarations. Generation controls require a live
offline authoritative server Script on Main with normal mutation capabilities.

| Method | Meaning |
| --- | --- |
| `ConfigureSource({Kind, Slot, Version, Seed?, Configuration?, AutomaticDemand?})` | Configure once on idle Terrain. Procedural requires an empty initial Field. Kind is `Authored` or `Procedural`. |
| `ConfigureVisualSource(Definition)` | Attach one source-bound `ExteriorHeightfieldV1`/`SurfaceLayersV1`/`ClosedOuterEnvelopeV1` render descriptor. This is not density, physical readiness, or an empty-volume certificate. Runtime configuration is reattached at startup; baked archive/package lifecycle is separately staged. |
| `TakeSourceRequest()` | Pull an optional frozen `{Token, Min, MaxExclusive, Version, Seed, Configuration}` request. Coordinates are lattice samples, not metres. |
| `CompleteSourceRequest(Token, Samples)` | Submit the exact packed result; returns success and an optional denial reason. |
| `FailSourceRequest(Token)` | Explicitly fail a current request. |
| `RetrySourceFailures()` | Reissue required failed addresses with fresh generations. |
| `IsAreaReady(MinWorld, MaxWorld)` | Terrain source coverage for finite ordered world-space bounds. This is not a general BlockGrid readiness receipt. |
| `GetSourceInfo()` | Frozen source, revision, durability, state, resource reservation and counter diagnostics. |

A request contains one 32³ native leaf. Write six little-endian bytes per sample:
signed 16-bit density followed by unsigned 32-bit material ID, X fastest, then Y,
then Z. Canonical air is `(32767, 0)`. Existing sample validation applies. A full
result is 196,608 bytes. A creator should yield cooperatively while generating.
Requests expire after 30 seconds and bind issuing Script/run, source lifetime,
address and request generation. Canceled, replaced and late results are stale.

The native exterior integration uses the same public Take/Complete/Fail transport.
`Representation="VolumeV1"` retains the original density frame and Min/MaxExclusive.
`ExteriorHeightfieldV1` instead exposes PatchX/PatchZ, MinX/MinZ, Level/Stride,
35 samples per XZ axis, exact u32 halves of epoch/generation and source/visual/
override digests. Its GEH1 result is15,880bytes with no density/Y slabs. The
registered descriptor and explicit `TerrainSurfaceView="HybridExterior"` policy
do not themselves grant exterior coverage: `VisualCoverageKind` and separate
exterior ready/fallback/interface counters report the actual selected path.
The owner publishes a complete mixed cohort only after exterior observer,
geometry, material, dependency and current-camera error checks succeed. Eligible
distant surfaces use direct height meshes; canonical contacts and explicit
three-dimensional fallback domains retain volumetric preparation, including
coarse deeper siblings. Neighbor and diagonal plans share immutable geometry and
material proofs. Main revalidates captured source/override generations, physical
resources and complete membership before atomic publication. Unknown topology
uses strict contour capture; a level-zero address alone cannot authorize
canonical component omission. No volume completion or canonical air is derived
from omitted vertical addresses.

The existing source owner, worker slots and resource accounting own this work.
Cancellation retains captured resources until actual drain; old coverage is
retained only while its inputs and camera error remain valid. Source-info
queries share exact currentness results and a conservative domain index in at
most128KiB of query-local metadata (at most two nested contexts,256KiB total);
they retain no cross-query cache or authority. Native procedural/baked lifecycle
qualification and its retained failures are recorded in
[mixed admission](../Validation/ExteriorMixedOwnerAdmission.md). This does not
establish actual-game performance or foreground qualification.

Physical-work scheduling reads the same native region-state counters through
`GetPhysicalInfo`, without evaluating the optional visual-currentness graph.
Public full source diagnostics still compose those physical counters with the
current visual query. No readiness predicate, status or authority changes.

Source visual Work records its immutable worker completion time before publishing
Done with release/acquire ordering. Pending work expires by current time; finished
work expires by its completion time, so delayed Main collection after pause does
not cancel an otherwise timely candidate. Late completion still rejects, and
all independent source/issuer/epoch/override/physical/cancellation fences remain.

At a Terrain reservation of at least128MiB, mixed exterior planning permits a
bounded combined1536 leaves/2304 records/2048 certificates. Each pure height or
volume planner still receives at most1024 leaves/1536 records, with its original
validation and charged scratch. Smaller profiles and ordinary volumetric
planning retain their previous counts. This metadata calibration follows the
actual512m case where537 height leaves left487 slots and blocked the next
486-leaf volume-plan split despite byte headroom. It increases no renderer,
converted-byte, preparation, physical or collision allowance. All retained graph
metadata and replacement scratch remain charged before allocation; a numeric
metadata allowance is not a coverage or performance promise.

Runtime density relations bind an override digest to a verified baseline density
comparison. Material-only semantic edits carry an existing Unchanged fact;
geometry changes revoke it to Unknown (an edit may also undo a prior edit).
These facts are not GTCH/CAS data, and reopened overrides start Unknown. When an
exterior descriptor is configured, restored procedural overrides can use the
ordinary32³ generation claim for a baseline, followed by native exact override
composition and density comparison. Authored sources compare their native
baseline. Results are fenced by current override digest before admission. The
existing16MiB physical preparation quota includes a second encoded leaf plus
8KiB bitset/control in each captured worker reservation; no pool or claim cap is
added. Observer readers require current Ready source content or verified authored
air, not an unqualified sparse Field read. Paint data remain exact volume islands.

The throughput candidate first admits one leaf as a bounded native-only cohort:
at most 32³ writes, 27 affected contour chunks and 125 dependency keys. Ordinary
creator edits retain their eight-chunk cap and Luau `WriteRegion` retains its
4,096-sample bound. A capacity denial falls back to the existing eight internal
16³ packets for that generation; denial is never readiness. Coverage remains
closed until the required core and halo are ready. One materialization is pending,
with at most 128 provider records, two source jobs and 16 MiB source preparation
reservations. Field/geometry/collision byte ceilings remain enforced. Retirement
is prioritized before replacement when the working set is full. These are
backpressure limits, not a promise to cover an arbitrarily large area or body in
one request. See [throughput scheduling](ProceduralThroughput.md) for the exact
changed cohort/input bounds and measured qualification scope.

## Authored map authoring

An already small resident map can opt into `Kind="Authored"`. A large authored
GTMF map must be converted before live runtime construction:

```text
gargantuan-packager export-authored-source --project <project-root> --output <new.gasp> --slot <stable-slot> --version <version>
```

The native Project authoring path loads the complete verified directory with an
empty resident Field, validates all referenced leaves, and exports a separate GAS
variant using the existing immutable artifact store. The original project scene
is preserved. Build the variant through the ordinary packager `--gasp` path.
Disk-backed project/package readers own their confined roots and recheck typed
digests. Deferred source readers for arbitrary custom filesystem implementations
are explicitly unsupported. Runtime package metadata does not retain every
authored GTCH payload after admission.

## Save and reopen

GTMF v1 and GTCH v1 are unchanged. A `GTS1` envelope in the existing manifest
namespace contains the versioned definition, complete authored directory and
all modified-leaf references, including explicit-air overrides. Authored leaf
reads and override restoration verify the digest and run the GTCH decoder
without building Field writes. It still checks every brick and rejects non-air
samples outside the sample domain. A stored leaf must contain at least one
non-air sample. Explicit air uses the index entry without a payload. Complete capture
includes nonresident baseline and override artifacts. Raw serialization cannot
silently omit an empty resident Field with a logical source. Cloning a source
domain is denied until a distinct source-slot policy exists.

Native semantic edits reserve a complete overlay/root candidate before Field
commit. The logical overlay installs with that commit, including exceptional
post-commit physical-provider quarantine. Ordinary edit completion certifies
native publication, not durability.

`SourceDurability` uses the existing host-selected `PersistenceRuntime`, without
opening a profile or SQLite itself. The provider must support key/value records.
An explicitly disposable memory provider remains disposable. Groundwork uses its
normal managed world slot and durable provider. Initialization reads the complete
source root before readiness. Immutable leaf parts precede a compare-and-swap
root; only provider-confirmed root success acknowledges the included revision.
Conflict and unknown outcome retain dirty content and block a saved leave.
Normal Pump and the existing session drain progress retired native writers.

The overlay supports at most 512 modified leaves and 16 MiB encoded leaf content.
The CAS root remains within 64 KiB; document envelopes are bounded at 128 KiB.
Source capture remains within the existing 256 MiB aggregate document closure.
Capacity denial must preserve the prior state, never truncate a snapshot.

Existing coordinate limits also remain: Field addresses are bounded to
`+/-((1<<20)-1)` samples, and physical mesh admission has its separate existing
coordinate limits. The authored acceptance map's distant landmark is at65.5km;
an earlier131km fixture was correctly rejected by physical admission. No floating
origin or mathematically unbounded coordinate space is implemented. Groundwork
retains its existing+/-16,384m travel guard.

Post-CAS garbage collection reclaims superseded parts scoped to that source slot.
A crash before CAS can leave unindexed immutable parts. No crash-orphan journal
or indefinite durable-storage plateau is claimed. Quota exhaustion fails closed.

## Deliberate boundaries

This foundation qualifies authoritative offline source worlds. Source-backed
network packages and network runtime activation are denied; authenticated
multiplayer streaming and shared client generation need separate admission,
interest, disclosure and replay qualification. Distant visual-only presentation
has a separate opt-in [bounded candidate](SourceVisualResidency.md). Its sparse
target limits and pending qualification do not broaden collision readiness or
promise complete distant coverage.

General BlockGrid logical source storage is not implemented. Existing present
BlockGrid collision participates in the shared area receipt, while Groundwork
still owns discrete feature reconstruction and construction persistence. Moving
BlockGrid assemblies, unanchored rigid Parts and soft/deformable bodies suspend
source-world rigid simulation until their actual swept motion, impulses and
constraints participate in bounded source demand. Character's explicit native
query/movement path remains available. Arbitrary controller policies require
explicit qualification; automatic demand is not a universal physics streamer.

Old Groundwork worlds retain their original contracts. The source-backed game
variant has a distinct project and `GWIS1` save envelope; it does not reinterpret
GWI1/Classic saves. Existing slope, material-blending and Studio defects remain
separate findings.

### Bounded completed-source admission

A valid procedural completion that encounters an existing native preparation or
publication records one of at most two bounded admission-handoff identities
(source epoch, tile, generation and issuer), in first-observation FIFO order.
No sample buffer is retained. After actual native work
drains, and only when the current plan/physical collar could otherwise schedule
another optional owner, Main can leave that slot free through a strict 8 ms grace
from the FIRST actual free and eligible native slot, followed by one due producer
retry opportunity. Busy observations record identity only; they start no clock.
This covers the game's 5 ms task wait under fast hosted ticks. It rechecks token
state, issuer lifetime, generation, epoch and the unchanged deadline. Repeated
Busy calls cannot extend that clock or rearm the identity's consumed offer; a
provider that does not retry consumes its offer once. Two fixed nonretrying
identities can delay optional scheduling by at most two grace intervals and two
due source scheduling steps. This is not a hard real-time native-call bound.
Physical preemption and reset clear both; acceptance or failure removes only
its identity. Expired/revoked identities are pruned before new observations can
occupy either fixed slot. Source/override, resource, stale and collision guards remain.
This is opportunity scheduling, not readiness or an elapsed-time completion
guarantee. See [Journey06 evidence](../Validation/VisualPreparationCoverProgress.md#journey06-completed-source-admission).

### Exact publication neighbor lookup

The publication owner retains one prepared variant per tile. A selected actual
renderer resource may remain while that variant targets a different future
neighborhood, provided its recorded source epoch/generation/revision, renderer
mesh identity, clipping/physical dependency identities and exact ordered
published neighbor signature are all still current. Dirty cache state alone
cannot authorize this reuse. The same predicate runs during cover construction
and pending collection; actual retained stamps keep their existing source,
override, resource and lifetime fences. This avoids overwriting future work
merely to recreate a compatible already-published tile, without adding a mesh
cache or changing exact contour requirements. See the
[Journey05 evidence and qualification limits](../Validation/VisualPreparationCoverProgress.md#journey05-exact-tail-observations-and-current-resource-reuse).

The Native21 High192/worker1 trace recorded 3,502 Main
`SourceHierarchyPublish` spans (4.663 seconds cumulative elapsed, 34.523 ms
maximum). The slowest span contained cover rollback gates, with 681 to 667
wanted tiles, rather than renderer conversion or commit. Each rollback had
repeated six full wanted-set scans per drawable tile to locate next-level
coarse neighbors. A dyadic face has at most one such covering neighbor.

Publication now derives that neighbor from the adjacent same-level coordinate
and floor division by two, then performs a set lookup. The original plane,
coverage, empty-proof, transition signature and whole-root rollback checks
still run. Negative coordinates use mathematical floor, and invalid faces or
maximum-level keys produce no neighbor. Level-gap filtering now precedes
the unchanged touching predicate in balance scans. There is no new cache,
extra source work, change to contour extraction, or readiness grant.

`gargantuan_sourceresidencytests --visual-neighbors` compares this lookup
against the original ordered brute-force relationships over mixed levels,
negative coordinates, coordinate-envelope edges and overlapping candidate
sets. Existing rejected-transition rollback controls also compare the actual
old/new covers. Native execution and matched gameplay measurements remain
required before claiming a performance improvement.
