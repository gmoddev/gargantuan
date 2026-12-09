---
status: implemented-candidate
owner: runtime
reviewed_on: 2026-12-04
related_adrs:
  - docs/adr/AI1-population-storage-and-service.md
---

# AI Foundation 1 population mechanisms

## Source and qualification

This isolated candidate builds on pinned Engine `6aa752a14`, not the old 3L
checkout used by the original population proposal. See the
[capability reconciliation](AI1CapabilityReconciliation.md). Implementation,
execution evidence, Studio handoff, and future work have separate status. The
[qualification ledger](../Validation/AI1PopulationQualification.md) is the source
for actual tests and measurements, including any environment-blocked work.
An implemented binding or test target is not proof that it executed successfully.

The [storage/service ADR](../../docs/adr/AI1-population-storage-and-service.md)
selects native identity/lifecycle/scheduling metadata plus ordinary game Luau
behavior and sparse opaque game-owned data. [Measured alternatives](../Validation/AI1StorageComparison.md)
compare table-per-record and parallel-column storage with explicit limits.
No ECS, worker runtime, script scheduler, database provider, behavior tree,
navigation service, or game-specific behavior is added.

## Authority and lifetimes

`PopulationRuntime` is a Main-owned specialized store. It owns no Instance,
Character, VM, physics body, animation controller or replicated hierarchy.
`IndividualId {World,Value}` is a durable game-assigned key. Runtime scope,
slot/generation, record revision, ownership epoch, activity ID/attempt, template,
group and optional Character association have different roles. Native callers
must supply an explicitly unique nonzero scope. The Lua adapter allocates
nonwrapping process-local scopes; all external uint64 values use exact lowercase
hex strings. There are no fabricated ObjectIds for population records.

Actual authored configuration remains ordinary saved Folders, Attributes and
Tags. Native runtime records do not edit those Folders and cannot be targeted by
generic Instance mutation commands. Authored explicit people and generated
people share durable identity rules, but generated people do not acquire an
Instance for inspection. See the [Studio/persistence handoff](AI1StudioAndPersistenceContract.md).

The binding is held by ScriptEngine, with at most four population owners and
100,000 reserved records per VM. A live durable World namespace has one canonical
owner in that VM; groups and partitions subdivide it without duplicating people.
Construction captures the creating Script's
ObjectId/run generation. Every operation revalidates its owner; disable,
destruction, execution replacement or runtime shutdown stops admission. Stopped
owners retire at most 256 record slots per Engine turn; once empty, their native
storage and capacity reservation are released. Userdata retains only a weak
owner binding. Native final runtime destruction releases remaining storage; it
does not promise hard bounded shutdown wall time.

Client runtimes, non-Main calls, non-Server script domains and callers missing
either ReadDataModel or MutateDataModel are denied. Populations are not included
in structural replication, project snapshots, network Character materialization,
or automatic client inspection. Native Character association is descriptive;
Foundation 1 Lua does not assign physical bodies or move Characters.

## Scheduling and simulation time

Each record has eight fixed activity indexes. Activity entries and per-partition
indexed due heaps are sparse and finite. Dormant people with no activity create
no ready-work entries. Acquire visits configured partitions, not every record.
Configured partition count is itself bounded; service still has a small empty
partition cost. Indexed removal avoids accumulating canceled heap tombstones.

Native `Advance` accepts finite nonnegative simulation deltas, with an explicit
pause flag and maximum admitted delta. The Engine adapter advances only from
its existing gameplay delta before PreSimulation. Shipped standalone/Play hosts
retain their existing SimulationTimeline/hold owner; no wall-clock timer drives
population progress. The adapter treats zero or negative deltas as held, so a
zero-delta adapter turn does not service already-due activities. The standalone
native primitive can separately represent an unpaused zero-delta service turn.
Offline progression is unsupported. Long accepted deltas make work overdue;
they never replay every missed periodic tick.
An invalid or over-limit Engine delta stops the population and emits a bounded
clock diagnostic rather than silently dropping elapsed gameplay time.

Per Engine turn, the Lua adapter shares 256 acquired events, 4,096 selection
visits and a 2 ms cooperative measured allowance across owners. Each owner also
has an equal reserved share of each category, preventing the first population
from exhausting all sparse-partition selection visits. Each Process/Acquire
request may ask for a smaller allowance. Consumed work and elapsed policy/
projection cost are charged; repeated same-turn immediate scheduling cannot
reset the allowance. Native service budgets independently bound selection and
returned leases. There are no population worker submissions in Foundation 1.

Partition rotation prevents fixed-order starvation. Within a partition every
fourth selection prefers ordinary work; other selections prefer urgent work,
with earliest due time and activity ID ties inside each class. Liveness assumes
finite feasible demand, recurring admitted service and bounded policy work.
It is not a completion guarantee under arbitrarily sustained overload.

The allowance is cooperative: clocks are checked between native selection
operations and policy invocations. An individual policy or native operation
can overrun it. Policies use existing CallGameplay execution-deadline machinery;
the outer VM deadline remains the interruption boundary. Foundation 1 does not
claim a hard 2 ms whole-frame guarantee or repair ThreadEngine's broader
aggregate-ready-work service. Diagnostic costs, allocation, identity hash-cluster
relocation and final destruction also require measured attribution.

## Delivery and mutation semantics

Acquire moves due work into bounded retained claims. A claim is completed,
retried at a new absolute due time, or explicitly canceled. Delivery tokens bind
the population handle, ActivityId and attempt. Transfers preserve individual
identity and pending ActivityId while changing exclusive owner/epoch and
invalidating old claims. Fidelity changes preserve records and activities;
Dormant does not delete or automatically schedule a person. Full/Reduced do
not implicitly allocate a Character or define a universal thinking rate.

Game policy supplies scheduling frequencies and missed-event rules. A
nonreplaceable activity cannot be silently overwritten; replaceable work may be
coalesced only when both old and new activity declare that policy. Pending
cancellation in Lua requires the expected ActivityId; old cancellation cannot
erase a replacement. Errors, yields and deadline failures leave unacknowledged
claims discoverable for explicit disposition. No automatic callback replay
occurs. Batched Process is nonreentrant and prohibits nested acquisition.

At-most-once accepted lease completion is not a transaction over arbitrary
gameplay side effects. A policy can mutate state and then fail before Complete.
Use ActivityId-based game idempotency where side effects may be retried. Record
mutations require expected revisions; a stale command cannot overwrite a newer
person. A no-op partition transfer does not invalidate an outstanding claim.

There is no universal dependency graph. Scheduled time and explicit retained
delivery/owner identities are the Foundation 1 dependencies. Future navigation,
collision and perception work can supply meaningful event wakeups and exact
revision-stamped completion. Waiting must not block its producer's reserved
service, and cached readiness must not replace final owning admission.

## Gameplay zones and queries

`GameplayZones` supports at most 64 static axis-aligned boxes/spheres in the
ordinary default space. Point membership uses the logical root, inclusive
boundaries, exact finite geometry and no physical Character requirement.
Zones overlap. They are neither exclusive simulation partitions, 3H index
cells, 3L content units nor SpatialRegion physics domains. This first small-set
implementation scans the bounded zone definitions; it does not borrow mutable
replication indexes or add a general spatial framework. Dense moving-zone,
OBB/polygon, many-zone acceleration and multi-space semantics remain future work.

Record location Update returns entered/left zone IDs by comparing old and final
point membership after successful record admission. A teleport has final-position
changes only. Zone create/edit/remove increments a zone revision, invalidating
membership snapshots and query cursors. Consumers resync via bounded queries;
Foundation 1 does not deliver an unsolicited callback for every occupant of a
large edited zone. No polling of all dormant people is required to maintain
current membership: reads evaluate current geometry and logical location.

Queries cap returned records at 256 and scanned slots at 4,096 in Lua. Filters
include partition, group, fidelity, Character presence and zone. Cursors bind
runtime scope, catalog revision, slot offset, zone revision and exact filter
identity. Mutations or filter changes invalidate them explicitly. A partial
page can contain zero matches and still have a continuation. Results are copied
values, never storage pointers. Counts are native diagnostics; a consistent
multi-page snapshot under concurrent mutation is not promised.

## Creator fixture and next foundation

[PopulationSimulation](../../samples/PopulationSimulation/README.md) contains four
saved overlapping zones, template/group definitions, one authored individual,
and 1,000 generated records by default. Game Luau advances a bounded active set
through travel, waiting, dormancy and event wakeup; logical position/partition
changes retain identity. The example is not a physical route-clearance proof.

AI Foundation 2 should qualify physical Character association/promotion,
controller-independent locomotion intent and bounded representation transitions,
then resident navigation and semantic perception as separate slices. It should
finish any outstanding Foundation 1 Engine/Luau/pause/persistence/Studio boundary
qualification first. Full checkpoints, crash consistency, dynamic content
demand, crowd steering, source-backed Terrain navigation, production client
population streaming and distributed ownership are not Foundation 1 deliverables.
