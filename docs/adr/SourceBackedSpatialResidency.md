---
status: accepted implementation design; production integration and qualification in progress
owner: source-backed-spatial-residency campaign
---

# Source-backed spatial residency foundation

This decision extends the proposed source-provider portion of
[Terrain residency separation](TerrainResidencySeparation.md). It preserves the
accepted adjacent-clear correction and semantic `ClearRegion` contract. Current
qualification remains that of the earlier candidate until new receipts exist.

## Ownership and supported axes

The world-owned Terrain has a logical regional source and a separate resident
Field/runtime. Authored and procedural sources use the same GTCH leaves, Field,
preparation, immutable publication and collision providers. Source identity does
not disappear when native pages are retired. This is an opt-in path; ordinary
fully resident games retain their existing behavior.

Source kind, demand policy and generation authority are independent concerns.
The first implementation targets authoritative server generation and authored
sources with explicit and native actor demand. Shared client generation,
distant presentation and generalized BlockGrid source storage remain subsequent
work. No client-owned content becomes authoritative collision.

The existing spatial collision-area owner/pump aggregates demand. Its independent
audience/run-scoped holders already own bounds, priorities, expiry and release.
Source-backed Terrain strengthens their readiness by materializing required
content before certifying collision. Identical and overlapping reasons preserve
their own lifetimes. Terrain owns representation-specific source retrieval,
preparation and retirement. Existing present BlockGrid collision participates in
the same readiness proof; its page dimensions need not match Terrain.

Foundation 3M's finite immutable package index is not an infinite coordinate
registry. Its package availability and 3E/3J projection contracts remain intact.
This foundation does not invent a second general spatial demand service or
insert arbitrary generator keys into a verified package manifest.

## Persistent and transient identity

A persistent source definition binds a stable logical source slot, source kind,
version, seed/configuration, authored lattice/sample schema and material
contract. Authored identity additionally hashes the sorted content-addressed
baseline leaves. Its document envelope separately binds exact project and
dataset identities. Document namespace rebinding cannot alter the actual
baseline content hash or discard overrides. Each Terrain source slot must be
unique within the authoritative world/provider scope.

The following remain distinct:

- Logical source/override revision, changed only by authoritative content edits.
- Provider CAS revision, identifying one durable source-root record.
- Process-local source lifetime and generator Script/run identity.
- Native Field dependency revisions and residency activity generations.

Prepared overlays bind the exact source lifetime as well as its logical
revision. Replacement at the same coordinates and even with an equal definition
cannot revive old work. Material identity must describe stable definitions and
content, rather than only the integers stored in GTCH samples.

Unresolved, requested, loading/generating, known canonical air, ready and failed
are explicit results. Failure and omission do not produce successful air.
Query and movement coverage must close for unresolved contents, including
intermediate character-solver centers and authoritative-empty certificates.
Boundary halo demands remain held while a dependent region prepares or remains
queryable. Releasing one demand must preserve other owners and dependencies.

## Artifact and snapshot contract

Reuse existing typed Terrain artifact readers and the existing manifest/chunk
content-addressed paths. GTMF v1 directories and GTCH v1 leaves remain unchanged.
A `GTS1` source envelope in the Terrain manifest namespace names the complete
authored baseline directory, persistent definition and complete modified-leaf
index. Procedural sources persist their definition and overrides, not every
generated baseline page. Explicit canonical-air overrides have an index entry
with no leaf, distinct from an untouched source address.

The envelope is bounded at 128 KiB; the gameplay durable CAS root remains bounded
at the existing provider's 64 KiB value ceiling. Up to 512 modified native GTCH
leaves and 16 MiB encoded override content are supported by this foundation.
Native `ChunkSide` is 32: a full packed result has 196,608 sample bytes. These are
logical storage bounds, not increases to resident Field/render/collision limits.
An authored baseline reserves room under the existing 256 MiB closure ceiling
for the full supported overlay and envelope. An edit reserves its overlay and
root before commit; capacity denial leaves both prior semantic states intact.

A complete snapshot includes nonresident baseline artifacts and every override.
Capturing only the current resident Field is forbidden for this path. Loading
the source directory does not require materializing every authored leaf.
Packaging still validates the full referenced artifact closure and exact
project/dataset/lattice binding. Missing or corrupt content cannot become an
empty successful map. Existing fully resident capture and startup bounds retain
their original meaning; they are not silently relaxed.

## Creator generation and native admission

Use an owner/run-scoped Main server pull contract for initial creator generation.
A normal supported Luau Script takes a bounded source request, computes a
regional result and completes or explicitly fails its opaque token. Ordinary
`task.wait` scheduling remains in the existing VM. No callback executes on a
native worker, and no new generation VM is required.

The Engine selects addresses and owns request bounds, demand aggregation,
backpressure, deadlines, cancellation, stale-result checks, publication and
retirement. A token binds source lifetime/content, issuing Script/run, address
and request generation. Completion after disable, replacement, cancellation or
timeout is denied. Claimed/inflight results and retained stale immutable bytes
have explicit bounds. A creator supplies geography, not native preparation
queues or fabricated readiness.

In the initial implementation, one 32-cubed source leaf could not be admitted as one ordinary edit cohort: existing
two-sample expansion would span 27 native keys against the unchanged cap of
eight. That implementation used bounded internal packets and kept public
coverage closed until the required content and halo have committed. Partial
failure remains unavailable and must retire only resources this demand owns.
Internal load/retirement changes physical Field identity, never logical source
content or destructive replication history.

### Bounded source-leaf preparation follow-up (November 30, 2026)

The throughput campaign measured repeated preparation/publication across eight
16-cubed source packets as a consequential bottleneck. A native-only source-leaf
route now validates that all writes belong to one valid 32-cubed leaf (at most
32,768 exact samples). Its existing two-sample expansion has at most27 target
keys and125 captured dependency keys. This exception does not widen ordinary
or semantic creator edit admission, which remains limited to eight target keys.
It introduces no Luau method, format change, generator or second residency owner.

One immutable transaction prepares that leaf and its dependent surfaces. Field,
render and collision still stage before the authoritative atomic commit; coverage
stays closed until its receipt is consumed. Source admission retains one pending
transaction, two preparation/read workers, the16MiB field/geometry/collision
candidate ceilings,512 active keys and existing resident limits. Its input write
vector can retain at most32,768 records (about1MiB), versus4,096 for a compatibility
packet. No GPU memory limit or total process-memory plateau follows from these
local ceilings. Capacity denials select the existing bounded packet path once
for that regional generation; ordinary failure, stale work, cancellation and
provider quarantine are not reported as successful bulk admission.

Exact no-op source writes may complete without creating a transaction. At most
32,768 scalar comparisons run at one Main opportunity. Reuse of exactly equal
surface/edge geometry avoids redundant renderer or collision resources without
changing semantic samples. A trusted host may collect completed source work
after presentation at another nonblocking Main safe point. This does not advance
simulation, Luau, demand discovery or producer claims, and paused/leaving/debugged
gameplay does not receive that extra opportunity. Qualification is recorded in
the throughput campaign rather than inferred from this decision.

## Overrides and durability

Reserve and encode a candidate source overlay before native semantic commit.
Install it with the successful Field commit using a nonthrowing state swap.
Final collision installation can exceptionally fail after Field commit; the
logical override must survive that quarantine rather than disappear because the
terminal receipt is not `Committed`. Earlier staging denial changes neither.
No-op edits must not fabricate logical revisions.

Use the selected session's existing `PersistenceRuntime` and host-selected
provider. Terrain does not open SQLite or select a filesystem/profile. Native
durability ownership survives the generating Script. Ordinary edit
`Committed`/`CollisionReady` remains a native-content receipt, distinct from
durable acknowledgement.

Persist immutable digest-checked leaf parts within the provider's 64 KiB record
bound, then publish one CAS root containing the complete modified-leaf index,
source binding and logical revision. Root lookup uses the stable world/source
slot, not the version hash; otherwise an incompatible source could silently
open an empty namespace. Binding mismatch is rejected before create-only CAS.
Orphan immutable parts are not committed content. One root writer is active at
a time. Only root `Ok` acknowledges its included leaf versions; newer edits
remain dirty. Conflict or `UnknownOutcome` never permits unconditional overwrite
or guessed acknowledgement. Dirty/uncertain overrides remain pinned.

Source-root initialization reconstructs the bounded logical override set before
declaring readiness, independently of resident Field pages. Source replacement
cannot cancel away an uncertain dispatched write. Unsent source durability work
must participate in the existing session drain before leave can report saved;
ordinary per-region eviction must not invoke the session-wide drain. Existing
world compatibility/adoption rules remain in force and cannot silently
reinterpret old edits against changed source or material definitions.

## Review and qualification boundary

An independent read-only architecture review accepted this boundary subject to
the explicit identity, bounds, flush, partial-admission and coverage conditions
above. It also reviewed the initial inert model and found source-lifetime,
numeric-range, envelope-capacity, binding-cost and reader-failure issues. Those
corrections and the subsequent producer, lifetime, persistence-progress and
movement-coverage findings received focused source review before contract commit.
The final review found no remaining consequential blocker in that slice; runtime
qualification is recorded separately. Unanchored rigid simulation, moving grids
and deformables remain unsupported in source worlds until their actual swept
motion and forces participate in native demand. Accepted backend anchoring is
checked after pending changes, before any rigid step.

The exact candidate document/provider representation is specified in
[GTS1](../protocols/Terrain-Source-GTS1.md).

Required new evidence includes authored nonresident landmarks, edit/save/reopen
with a different resident set, versioned procedural reconstruction, overlapping
owners, rapid reversal, provider failure/cancellation/staleness, durable
uncertainty and source-specific resource limits. Compare actual Groundwork
source-backed behavior with the retained corrected write/clear path. No speedup,
indefinite plateau, complete BlockGrid source integration or authenticated
multiplayer streaming is claimed before the corresponding path is exercised.
