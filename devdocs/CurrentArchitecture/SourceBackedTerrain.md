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
all modified-leaf references, including explicit-air overrides. Complete capture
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
