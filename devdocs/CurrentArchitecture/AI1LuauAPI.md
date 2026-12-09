---
status: implemented-candidate
owner: scripting-runtime
reviewed_on: 2026-12-04
---

# Population Lua API

`Population.new(MaximumRecords, MaximumActivities, MaximumPartitions)` creates
an authoritative runtime owner in ordinary Server gameplay. All calls require
Main, a live owner run, ReadDataModel and MutateDataModel. Clients cannot create
or inspect a population. At most four owners and 100,000 reserved records exist
per VM. Each owner has up to 64 partitions, eight activity kinds (0..7), and at
most min(256, MaximumActivities) retained claims. Zero capacities are invalid.
The first successful Create binds that owner's durable World namespace. It
cannot mix namespaces or share the same World with another live owner in the
same VM; use groups and partitions within the canonical owner. This prevents
creating two simulations of the same durable person through separate owners.

All uint64 identities/revisions/payloads are exactly 16 lowercase hex characters.
Handles are `Scope16:Slot8:Generation8`; they are never Instance ObjectIds.
Partitions and kinds are bounded ordinary integers. Coordinates and times are
finite numbers. Data is an opaque byte string of at most 4,096 bytes/person and
16 MiB aggregate/owner; use a versioned game encoding. No schema fields for
needs, faction, health, infection or relationships are built into the native core.

| Method | Arguments and result |
| --- | --- |
| Create | `(World, Individual, Record)` -> `Status, Handle?, Revision?`; keys must be nonzero. |
| Get | `(Handle)` -> record or nil for stale/foreign handle. |
| Update | `(Handle, ExpectedRevision, Patch)` -> `Status, Handle?, Revision?, EnteredZones?, LeftZones?`; omitted fields retain their values; partition changes require Transfer. |
| Remove | `(Handle, ExpectedRevision)` -> mutation result; removes pending work/data, not a game-defined death event. |
| Transfer | `(Handle, ExpectedRevision, Partition)` -> mutation result; preserves activities and invalidates old-owner claims on actual transfer. |
| SetData / GetData | `(Handle, ExpectedRevision, Bytes)` -> mutation result; `(Handle)` -> byte string or nil. |
| Schedule | `(Handle, ExpectedRevision, Kind, DueTime, Payload, Replaceable, Urgent)` -> `Status, ActivityId`; DueTime is absolute population simulation time. |
| Cancel | `(Handle, Kind, ExpectedActivityId)` -> Status; cannot cancel a newer replacement. |
| Acquire | `(MaximumEvents, MaximumNanoseconds)` -> `Status, Events`; retains claims and consumes the aggregate turn allowance. |
| Process | `(Policy, MaximumEvents, MaximumNanoseconds)` -> Status and optional error message; invokes one nonyielding batched policy only when events are acquired. |
| Complete | `(Token, 'Complete'/'Retry'/'Cancel', RetryDueTime?)` -> Status; repeated/stale tokens reject. |
| GetOutstanding | `()` -> at most 256 retained tokens for explicit disposition after policy/projection failure. |
| Query | `(Filter, CursorOrNil, Limit, MaximumScans)` -> `Status, Page`; Limit1..256, Scans1..4096. |
| PutZone | `(Id, 'Box'/'Sphere', Center, Extents, ExpectedZoneRevision)` -> `Status, ZoneRevision`; Extents is box half-size or sphere radius in X (all extent fields finite/positive). |
| RemoveZone | `(Id, ExpectedZoneRevision)` -> `Status, ZoneRevision`. |
| GetDiagnostics | `()` -> bounded scalar diagnostic table; does not enumerate records. |
| Close | `()` -> closes admission immediately; storage retires in bounded later turns; weak handles expire after release. |

`Record`/`Patch` fields are Template, Group (hex keys), Partition, SchemaVersion,
Position `{X,Y,Z}`, and Fidelity `'Full'/'Reduced'/'Abstract'/'Dormant'`.
Read records also return World, Individual, Handle, Revision, OwnershipEpoch,
ZoneRevision, Zones and optional native Character association. The Lua adapter
does not assign Character association in Foundation 1. Actual authored template
resolution is a game/importer responsibility; native keys do not install behavior.

`Filter` accepts Partition, Group, Fidelity, HasCharacter, Zone. `Page` contains
Records, Complete, Scanned and optional Cursor. CursorStale requires a fresh
query. Filter changes, zone edits and catalog mutation invalidate continuation.
Scanning is capped independently of matches; zero matching records can still
produce a continuation. There is no unbounded `GetAllIndividuals`.

Events contain Token, Handle, Revision (observed record revision), ActivityId,
Payload, Kind, Partition, DueTime and ServiceTime. A policy can update its current
record then acknowledge the claim; transfer/removal/replacement invalidates old
claims. Read the latest revision before each subsequent record mutation.
Completing one event does not implicitly reschedule it. Dormant records need no
periodic activity; explicitly schedule only meaningful future work.

Errors, task.wait/yield, existing VM deadline interruption, nested Process and
nested acquisition are failures. Process returns PolicyError for a protected
policy failure when the outer VM remains able to return. The outer deadline may
instead terminate the calling script. Claims remain discoverable and are not
automatically replayed. An Ok return with no events does not mean a policy ran.
Replacing a policy function affects future calls; it cannot replace an already
executing callback. Mutating another person requires its current handle/revision.
Removing the serviced person invalidates that claim rather than applying it to
a recycled slot. Immediate rescheduling uses the remaining turn allowance.

Native scheduling and Lua policy effects are not one transaction. After a
partially applied policy, choose explicit disposition using game-level
ActivityId idempotency. The supplied sample demonstrates successful ordering;
it is not a durable transaction or arbitrary-error recovery framework.

Service is cooperative. The Engine adapter withholds work on a zero-delta/held
turn, shares admission across owners and stops further service after its measured
allowance is consumed. A running callback still uses the existing gameplay
execution deadline, not hard 2 ms preemption. See the
[foundation contract](AI1PopulationFoundation.md) and
[sample](../../samples/PopulationSimulation/Server.luau).
