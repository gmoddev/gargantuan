---
status: accepted
owner: runtime
date: 2026-12-04
scope: AI Foundation 1 candidate
---

# AI1: compact population records and bounded cooperative service

## Context and decision scope

Persistent people need neither one Instance nor one coroutine each. Engine
Instances remain the authoring, schema, live Character, and ordinary replication
model. AI Foundation 1 adds a narrow Main-owned population mechanism, not a
general ECS or an alternative object graph. This decision selects a candidate
architecture; qualification results remain separately scoped and do not become
an unconditional capacity or hard real-time claim.

The implementation is `population/PopulationRuntime.hpp` and `.cpp`. The owning
runtime composes it, assigns a unique nonzero runtime scope, and controls access
at the existing script and editor authority boundaries. The primitive does not
spawn workers, access a VM, retain an Instance, operate physics, publish clients,
or choose gameplay policy. It is intentionally not generally thread-safe.

## Identity and storage

`IndividualId {World, Value}` is a pair of nonzero 64-bit durable game-assigned
values. `PopulationHandle {Scope, Slot, Generation}` is an unrelated runtime
binding. Runtime scope must be unique across simultaneously or successively
addressable population owners. Zero is invalid. Public serialization uses exact
representations, never floating-point conversion of arbitrary 64-bit values.

The C++ constructor requires an explicit scope; it supplies no shared default
that could accidentally alias independently constructed owners. Slots increment
generation on removal. A slot at maximum generation retires
permanently. Handle validation occurs before every native operation. Removing
and recreating the same durable identity creates a fresh handle; a stale
delivery cannot resolve to it. Whether a removed person can be recreated is
game policy, not an implicit resurrection mechanism.

Records use contiguous fixed-width slot storage and a preallocated open-address
durable-identity index. Slot free lists and activity indexes are native value
arrays. Identity deletion backshifts its affected probe cluster rather than
retaining tombstones, so long unique-identity churn cannot turn an otherwise
empty table into a full-table miss scan. The table stays below half occupancy.
Probe visits and relocation counters expose this work. Cluster deletion has a
finite table-size bound, not hard constant-time or preemptible execution under
adversarial collisions. No mandatory per-person string, hash node, signal, timer closure,
animation, physics body, or Character is constructed. Eight fixed activity
indexes per record identify sparse scheduler entries. Optional game-owned bytes
live in a separate sparse store with per-record and aggregate byte limits;
empty records allocate no game-data payload. Native fields identify template,
group, partition, schema version, fidelity, logical location, and optional live
Character association; they do not define infection, needs, or relationships.

Revisions advance once for a successful changed logical record operation.
Rejected updates leave semantic state unchanged; equal value/data updates do
not manufacture revisions. Schema and enum/range validation precede commit.
Revision exhaustion rejects work instead of wrapping. Creating, changing,
removing, scheduling, canceling, and resolving activities invalidate the
catalog revision used by queries. Claims alone do not change semantic records.

The initial capacity arrays reserve from explicit configuration. This chooses
predictable admitted storage and cheap hot paths over the lowest possible
empty-owner footprint. Measurements must distinguish reserved native capacity,
live records, optional payload bytes, C++ allocations, and process-private
memory. `OwnedCapacityBytes` counts the primary native arrays and heap arrays;
it is not total process memory, allocator overhead, or sparse STL game-data
storage. Benchmarking a record is not benchmarking complete AI behavior.

## Time and bounded due work

Simulation time advances only through accepted `Advance(DeltaSeconds, Paused)`.
Delta is finite, nonnegative, bounded by the configured maximum advance, and
must not overflow the supported absolute range. Excessive delta rejects rather
than silently dropping elapsed simulation time. Pausing neither advances time
nor services already due activities. A zero-delta unpaused turn may service due
work. Time scale, if used, is applied by the authoritative caller to gameplay
delta. Steady wall time measures service duration only. There is no offline
progression and no replay of all missed periodic ticks after a long frame.

Activities have an explicit kind (one of eight), absolute due time, opaque
numeric payload, urgency, and replaceability. At most one pending activity per
kind exists for a person. A nonreplaceable pending activity rejects duplicate
admission. Replacing is permitted only when both old and new requests explicitly
allow replacement. Replacement receives a fresh activity ID, invalidates an
old claim, and increments a replacement counter. It never silently replaces a
discrete accepted event. Cancellation is an explicit disposition. Delayed public
cancellation commands must carry the exact expected ActivityId, so intent for a
replaced event cannot cancel its successor. Native code can deliberately target
the current kind by supplying the zero sentinel; that is not the public delayed
command contract.

Each partition has ordinary and urgent due heaps with indexed removal. Global
service rotates partitions. Within a partition, up to three preferred urgent
services are followed by an ordinary-preferred service. If the preferred queue
has no due work, the other queue can use the turn. This prevents a perpetual
urgent stream from eliminating ordinary service under finite feasible demand.
It is not earliest-deadline ordering across different partitions: fairness owns
the outer selection, and due time plus unique activity ID orders each queue.

`Acquire` is bounded by event count, partition-selection visits, retained claim
capacity, and elapsed wall-time allowance. Selection visits include empty
partitions. It never traverses the population to find work, so a dormant person
with no activity adds no recurring service operation. Maximum partitions is
256; the default is 64. Configured activity and record ceilings are at most
one million each. Returned batch sizes, query scans/results, optional bytes,
and all retained activity metadata have separate limits. No worker submissions
exist in this foundation.

Due-heap retained capacity has an aggregate ceiling of twice the admitted
activity limit plus eight entries per configured partition. Heap allocation
or metadata-capacity failure rejects admission/transfer without moving an
individual or losing the old activity. In particular, a transfer can fail even
if record capacity remains: historical heap capacity and current distribution
are part of the admitted resource envelope. A later refinement can replace
this conservative allocation policy if measured transfer churn justifies it.

A cooperative duration check between native operations is not hard preemption.
Native allocation, heap maintenance, and callback execution have indivisible
costs. Lua policies execute under the existing script execution budget; this
store does not create a scheduler that can bypass it. Service reservations are
not promises of finite latency during arbitrarily sustained overload. Under
finite feasible demand, acknowledged claims, and recurring service, partition
rotation and ordinary service guarantee eventual selection of due work.

## Claims, mutation, and exclusive ownership

An acquired activity remains retained and consumes claim capacity. A delivery
contains exact handle, durable identity, activity ID, attempt, ownership epoch,
partition, observed record revision, and due/service times. The caller must
explicitly complete, retry, or cancel it. An error does not automatically
destroy a discrete event. Retry preserves the activity ID, chooses a new due
time, and receives a new attempt when next acquired. Attempts and activity IDs
refuse exhaustion. Unacknowledged claims eventually block further acquisitions
at a finite configured ceiling; the owner must resolve them or shut down.

Completion validates the live handle, durable identity, exact activity ID,
claim attempt, ownership epoch, and partition. An accepted completion can occur
at most once. The observed record revision is available for revision-aware
game commands, but ordinary data mutation does not invalidate acknowledgment:
a policy may update its own data before completing its claim. This is not an
atomic transaction over arbitrary Lua side effects or durable exactly-once
execution. Policies that retry must make their own nontransactional effects
idempotent or use game-owned state to record a causal disposition.

One individual has one partition owner, independent of overlapping gameplay
zones. Transfer first reserves destination metadata, then unqueues old entries,
invalidates claimed attempts, changes the one owner, and requeues the same
activity identities. The ownership epoch advances once. Old partition claims
cannot commit. Fidelity changes preserve identity, pending activity IDs, game
data, and owner. Dormant is a fidelity state, not deletion; it does not itself
invent periodic maintenance. Game policy explicitly schedules meaningful wakes.

## Bounded inspection and retirement

Queries scan at most the requested/configured slot budget and return at most
the requested/configured result count. Filters include partition, group,
fidelity, and physical association. The cursor includes runtime scope and
catalog revision and exact captured filter; mutation or a changed continuation
filter makes it stale instead of silently mixing views.
An empty page may be incomplete when its scan budget is exhausted. Query output
is copied value data and never exposes mutable storage or native pointers.
Stable selection uses individual identity/handle, never row number or cursor.

Shutdown closes admission and immediately invalidates record access and
completion. Bounded `Retire(MaximumRecords)` inspects at most that many slots
and releases corresponding activities/data. Final destruction releases native
capacity and performs no script callbacks. The host owns orchestration so a
retired owner cannot keep receiving service. Runtime state is not automatically
authored project data or replicated state.

## Compatibility and excluded facilities

Existing Foundation 11 persistence remains the storage boundary. Future
population checkpoints may store durable IDs, record schema, logical values,
simulation time, and declarative activity state through it. Runtime handles,
claims, heap indexes, Character ObjectIds, and cursors are not durable identity.
This foundation does not add a provider, checkpoint transaction protocol,
navigation mesh, perception engine, distributed ownership, physical promotion,
or replacement Luau/worker runtime. Dependency readiness in implemented work is
the exact due time and current identity/ownership; future external dependencies
require revision-stamped admission rather than a universal dependency graph.
