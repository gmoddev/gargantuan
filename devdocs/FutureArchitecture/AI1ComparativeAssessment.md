---
status: research-input
authority: non-normative
owner: engine-population
reviewed_on: 2026-12-04
---

# AI Foundation 1 comparative architecture assessment

## Scope and decision

This focused comparison examines public primary documentation, not source
transplants or equal-hardware benchmarks. The architectural conclusions below
are Gargantuan inferences. No external framework or dependency is selected.
The Engine's existing DataModel, Character, Luau, provider, EditorHost and
generation-safe lifecycle boundaries remain authoritative.

The useful common idea is to pay for requested behavior and representation
rather than instantiate an expensive actor for every durable individual.
Compact storage alone does not establish low complete-frame cost. The actual
AI1 implementation must report its own record memory, service latency,
allocation/boundary costs and integrated progression measurements.

## Comparison

| Approach | Documented mechanism | Work it avoids | Gargantuan inference / limitation |
| --- | --- | --- | --- |
| Unreal MassEntity | Data-only fragments, archetypes/chunks, batch processors and deferred structural changes | Per-object behavior objects and arbitrary composition mutation during a batch | Batch homogeneous work and defer invalidating structural operations. A universal archetype/component registry is unnecessary for this narrower population facility. |
| Unreal MassGameplay | Separate representation, simulation and replication LOD; high/low Actor, instanced mesh or no representation; signals wake work | Expensive actors for every entity and identical update rates for every purpose | Keep durable record, physical Character, thinking, presentation and replication independent. Do not copy a distance-only fidelity rule or import StateTree. |
| Unreal ZoneGraph | Authored shapes, connected/tagged lanes, compact lane locations and lane A* | Repeated free-space route discovery for authored corridor-like networks | An authored coarse logical route graph may suit abstract travel later. A route lane is different from overlapping district/hospital membership; Foundation 1 zones do not require a full navigation graph. |
| Unity Entities | Archetype chunks with packed component arrays; queries select archetypes/chunks; structural changes move storage | Object-heavy iteration and per-record predicate discovery where layouts are uniform | Evaluate packed native records or arrays against compact Luau data. Dense layout is useful without adopting Unity's object model, baking pipeline, jobs or compiler. |
| Godot NavigationServer | Server-owned maps/regions/agents with RID handles; mutation synchronization at a physics boundary; reusable source parsing and asynchronous baking | Repeated geometry parsing and uncoordinated immediate updates | Generation-safe handles, exact dependency revisions and boundary commits are useful. A returned prior-frame read is not final authority; expensive synchronization and unreachable searches still need budget/lifecycle treatment. |
| Mesa discrete-event / hybrid ABM | Simulation-time event list, absolute/relative scheduling, cancellation and priorities; optional recurring steps | Uniform agent polling when nothing changes | Dormant records need no automatic periodic work. Event scheduling still requires bounded delivery, cancellation ownership, missed-event policy, overload fairness and no catch-up storm in a real-time host. |
| Recast/Detour | Navigation-mesh generation and path/crowd toolset | Hand-authoring every local obstacle route | Relevant only to later bounded native navigation. It supplies neither durable identity nor population scheduling, checkpoints or Studio authoring. Do not add it for Foundation 1 logical travel. |

### MassEntity and MassGameplay

Epic documents data-only entities grouped in chunks and stateless processors
that operate on query batches. Its command buffer postpones composition changes
until a batch boundary. This supports the narrow choice of bounded batches
with generation/revision revalidation; it does not justify a second semantic
object model. [MassEntity overview](https://dev.epicgames.com/documentation/unreal-engine/overview-of-mass-entity-in-unreal-engine)

MassGameplay explicitly separates representation, simulation and replication
LOD. A record can have no visual representation, and signals can wake behavior.
The direct lesson is to avoid tying population existence to a spawned Character
or a client's publication tier. Actor pooling may be investigated during future
physical representation work, with Gargantuan lifecycle/identity semantics
preserved. [MassGameplay overview](https://dev.epicgames.com/documentation/en-us/unreal-engine/overview-of-mass-gameplay-in-unreal-engine)

ZoneGraph's lane/shape/tag concepts describe a route substrate, not an exclusive
simulation owner or general semantic membership system. Its existence does not
mean every zone should own a scheduler. [ZoneGraph API](https://dev.epicgames.com/documentation/unreal-engine/API/Plugins/ZoneGraph)

### Unity Entities

Unity documents fixed-size chunks containing packed arrays for component types
and entity IDs. Composition changes can move an entity, and frequent movement
between archetypes is costly. Querying cached matching archetypes avoids
reexamining every individual for type membership. These are reasons to measure
layout and churn separately, not reasons to promise that a small `sizeof`
record equals total memory. [Archetype/chunk concepts](https://docs.unity3d.com/Packages/com.unity.entities@1.3/manual/concepts-archetypes.html)

For Gargantuan, compare the actual mix: lookup, sequential work, sparse random
mutation, cancellation and partition transfer. A packed array can improve
scanning but needs stable handle indirection when removal swaps a row. No
public handle may be a raw row index or native pointer. The chosen representation
should be the smallest one justified by AI1 measurements, not an unmeasured
attempt to reproduce an entire ECS. [EntityQuery overview](https://docs.unity3d.com/Packages/com.unity.entities@1.3/manual/systems-entityquery.html)

### Godot navigation server

Godot groups navigation mutations at synchronization and exposes server-owned
resources through handles. Reads can reflect the last synchronized state.
Gargantuan should likewise distinguish observation from final validated
admission, while retaining its own Main authority and full generation checks.
No Godot threading behavior is assumed for Gargantuan physics queries.
[NavigationServer synchronization](https://docs.godotengine.org/en/4.4/tutorials/navigation/navigation_using_navigationservers.html)

The navigation documentation warns about path resets each frame and expensive
unreachable searches; it also separates reusable geometry parsing from baking.
The population implication is dependency-driven wakeup and bounded path
preparation rather than repeatedly retrying unchanged unavailable inputs.
[Navigation performance](https://docs.godotengine.org/en/4.4/tutorials/navigation/navigation_optimizing_performance.html),
[source parsing and asynchronous baking](https://docs.godotengine.org/en/stable/tutorials/navigation/navigation_using_navigationmeshes.html)

### Event-driven simulation

Mesa supports hybrid step/event models and one-off simulation-time events.
Current public documentation is transitioning from experimental simulator
classes to Model-owned scheduling methods; this review does not depend on
either Python API. The useful mechanism is event-driven progression when state
changes at known times. A dormant individual can wait for one meaningful event
without deciding every tick. [Mesa scheduling migration](https://mesa.readthedocs.io/stable/migration_guide.html),
[discrete-event model](https://mesa.readthedocs.io/latest/tutorials/11_discrete_event_simulation.html)

An offline simulator can jump to its next event. A real-time game must still
coordinate physics, input, peers and service turns. Do not jump the complete
Engine clock or drain an arbitrary due burst synchronously. Retain causal event
identity, bounded work and explicit delay/error outcomes; priority alone does
not prevent ordinary work from starving.

## Alternatives to measure in Foundation 1

| Choice | Why it may help | Cost/risk to measure |
| --- | --- | --- |
| Luau compact arrays | Direct game policy access and no new binding model | Table/GC bytes, packed field limits, random access, removal and boundary cost. |
| Native compact records + sparse Luau data | Stable native schedule/handle bookkeeping with extensible game semantics | Extra identity/index metadata, Lua/native batching, copy/allocation cost and teardown. |
| Full archetype ECS | Rich layout specialization for many independent systems | Universal registry, migration, creator semantics and authority complexity exceed demonstrated AI1 needs; rejected for this campaign. |
| Binary heap / partition-local due queues | Sparse due work and precise absolute deadlines | Cancellation position maps, fairness, tombstone growth, simultaneous wakeups. |
| Timing wheel | Cheap bounded-resolution periodic scheduling | Resolution/horizon policies, long-range storage and burst buckets. Do not select solely from asymptotic claims. |
| Continuous per-individual callback | Simple policy ergonomics | At least one callback boundary per serviced person, allocation and runaway immediate rescheduling. Compare against bounded batched policies. |

These are benchmark questions. This research does not claim a measured winner
or supported population size. Dormant-count growth at fixed active work,
active-work growth at fixed population, and record-only versus Character-heavy
workloads must remain independent axes.

## Licensing and dependency disposition

No code or assets are copied from these technologies. This campaign introduces
no third-party notices or binary dependency. Public documentation is used to
compare mechanisms, not to assume reuse rights.

Unreal code remains governed by Epic's Engine license; it is not an unrestricted
source library for a separate Engine. Review the applicable terms before any
future code proposal. [Unreal Engine EULA](https://www.unrealengine.com/eula/unreal)

Unity package licensing must be checked in the exact proposed package and its
third-party notices before reuse. This lane did not recover an exact Entities
license artifact, so no permissive reuse claim is made. Unity's package
documentation calls out LICENSE and Third Party Notices files explicitly.
[Unity package legal requirements](https://docs.unity3d.com/es/current/Manual/cus-legal.html)

Godot is MIT-licensed and includes separately licensed dependencies; Mesa's
current repository license is Apache-2.0. Any actual reuse would require a pinned
source, its complete notices and a dependency review. Neither runtime is added.
[Godot license guidance](https://docs.godotengine.org/en/stable/about/complying_with_licenses.html),
[Mesa license](https://github.com/mesa/mesa/blob/main/LICENSE)

Recast/Detour uses zlib terms in its upstream notice. It remains only a candidate
for a later navigation campaign; license suitability does not establish ABI,
build cost, geometry ownership, cancellation or workload suitability.
[Upstream license](https://github.com/recastnavigation/recastnavigation/blob/main/License.txt)

## Consequence for the AI1 design

Preserve durable identity separately from optional embodiment; batch compact
work; let meaningful events wake dormant people; expose creator definitions as
real authored objects and runtime individuals as bounded projections. Commit
record/partition/fidelity changes through one owner with exact revisions.
Choose storage and due structures from the integrated workload, while reporting
unmeasured dimensions honestly. Full navigation, crowd solvers, representation
pooling, universal ECS and complete persistent-world databases remain outside
Foundation 1.
