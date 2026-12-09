---
status: historical-proposal
authority: non-normative
owner: runtime-gameplay
reviewed_on: 2026-12-04
reviewed_revision: eb2ce26ab1455670f4e7b53426cc3521403110c5
---

# Persistent population, AI scheduling, and gameplay zones

> Historical proposal against `eb2ce26ab`. The AI Foundation 1 candidate at
> `foundation/AI1-Population-20261204` reconciles newer capabilities in
> [AI1CapabilityReconciliation](../CurrentArchitecture/AI1CapabilityReconciliation.md).
> Its [current candidate contract](../CurrentArchitecture/AI1PopulationFoundation.md)
> and [qualification ledger](../Validation/AI1PopulationQualification.md) supersede
> the old absence inventory and implementation sequence below. Original review
> context and proposed scale examples are retained as historical input.

## Purpose and decision status

Plan reusable engine support for a persistent population before making the
infected-pack game. The opening is a requirements example: someone infected in
the tutorial remains the same individual after capture, treatment, representation
unload, save/reload, and a later meeting. Infection changes their interpretation
and behavior, not their identity. The engine need not understand infection.

This is a proposal, not an accepted ADR, implemented API, capacity claim, or
permission to bypass existing milestone gates. Names and numbers below are
planning vocabulary. No gameplay, native scheduler, navigation dependency, or
new public schema is introduced by this document.

Review scope: local branch `foundation/3l-content-availability`, HEAD
`eb2ce26ab1455670f4e7b53426cc3521403110c5`, including the working-tree documents
available on the review date. The user's November 29 review cites another
revision, `2d6a87917`; it cannot establish this checkout's capabilities. No
repository switch, merge, build, runtime benchmark, or remote revision comparison
was performed. Reconcile any newer implementation before starting a campaign.

## Engine readiness review

| Area | Evidence in this checkout | Planning implication |
| --- | --- | --- |
| Actor representation | `Character`, `KinematicCharacter`, optional `Player.Character`, headless movement admission | Reuse NPC Characters without fake Players or a new actor class. |
| Locomotion | `DefaultLocomotion.luau` reads LocalPlayer, ActionMap, and camera, then calls `Character:Move()` | Extract reusable intent-to-movement policy; preserve Character movement authority. |
| Physics queries | `WorldRoot` schema exposes Raycast and MoveKinematicCapsule; raycasts are synchronous Main queries | Useful initial visibility and collision primitives; expanded sphere/capsule/box casts and part overlaps from the pasted review are absent here. |
| Spatial acceleration | 3H/3K index, generation-safe spaces, transactional projections, dirty coalescing, bounded candidate queries | Reuse mechanisms through a deliberate consumer seam; current production store is owned by replication relevance. It is not an AI service. |
| Gameplay zones | No SpatialVolume membership API found | Add overlapping semantic membership, distinct from index cells and future topology. |
| Semantic SpatialRegion | No `include/gargantuan/classes/SpatialRegion.hpp` or reflected SpatialRegion class found | The pasted claim of an implemented WorldRoot-derived SpatialRegion does not apply here. Semantic regions/portals remain future work. |
| Scheduling | RunService phases, ThreadEngine queues, JobSystem workers | Foundations exist; they do not provide bounded aggregate AI service. |
| Networking | Authoritative relevance, accepted structural materialization, Character publication tiers; network Character ceiling 4,096 | Publication/relevance do not throttle simulation. Ceiling is a bound on registered network Characters, not a demonstrated population capacity. |
| Content | 3L acquisition/admission/eviction lifecycle exists; validation remains partial | Use resident geometry initially. Roadmap blocks 3M until 3L closes. |
| Gameplay persistence | No DataStoreService, WorldSaveService, IPersistenceProvider, WorldCatalog, or WorldMigration implementation found | A durable population save boundary is a separate prerequisite here. Do not rely on the pasted SQLite/provider limits. |
| Authoring persistence | Project snapshots, revision/dirty tracking, atomic file replacement | Useful infrastructure, but does not save arbitrary Luau tables, runtime timers, or a population checkpoint. |
| Navigation / perception | No dedicated navigation mesh/pathfinding, crowd, batched perception, or stimulus service found in source/schema/tests/CMake searches | New bounded capabilities, with Luau policy layered above. |

Evidence anchors:

- [Core invariants](../../docs/invariants/Core.md), especially Character and
  gameplay actors and persistence/replication constraints.
- [Runtime foundation](../CurrentArchitecture/FoundationRuntime.md),
  [JobSystem implementation](../../src/runtime/JobSystem.cpp), and
  [foundation tests](../../tests/FoundationTests.cpp), including job exception
  containment and worker mutation denial.
- [ThreadEngine](../../src/scripting/ThreadEngine.cpp),
  [task bindings](../../src/scripting/LibTask.cpp), and
  [Engine phases](../../src/Engine.cpp).
- [Character runtime](../CurrentArchitecture/CharacterRuntimeFoundation.md),
  [locomotion policy](../../assets/runtime/DefaultLocomotion.luau),
  [WorldRoot schema](../../assets/classes/WorldRoot.luau),
  [physics-query contract](../CurrentArchitecture/PhysicsQueryFoundation1.md),
  and [physics tests](../../tests/PhysicsBackendTests.cpp).
- [3K spatial ownership](../CurrentArchitecture/SpatialRuntimeProjectionFoundation3K.md),
  [index implementation](../../src/runtime/SpatialRegionIndex.cpp), and
  [spatial tests](../../tests/SpatialRegionIndexTests.cpp).
- [Character network bounds](../../include/gargantuan/network/CharacterNetwork.hpp),
  [3L validation](../CurrentArchitecture/ContentAvailabilityFoundation3L_3Validation.md),
  [known issues](../../KNOWN_ISSUES.md), and
  [project persistence](../CurrentArchitecture/ProjectRevisionAndPersistence.md).

Some broad older inventories, including `LuauRuntimeSurface.md`, also lag newer
slices: its statement that broad raycasting is absent does not override the
WorldRoot schema, implementation, and physics tests. This review uses the
narrow subsystem evidence and does not certify those broad inventories current.

## Ownership and identity

Keep three lifetimes explicit:

```text
IndividualId + versioned game record     durable person
    -> active simulation record         current activity / ownership / due work
    -> optional Character ObjectId      temporary physical representation
```

The game-owned server Luau population registry owns identity, relationships,
health/infection, memories, packs, schedules, and abstract location. It is game
state, not a second engine object model. While embodied, accepted Character
motion owns exact physical position; the population owner reconciles that
position before demotion or checkpointing. Two independent controllers must
never write the same person's position or execute the same activity.

`IndividualId` is a durable game/world-scoped key. Runtime ObjectIds, index cell
addresses, hierarchy paths, and names cannot substitute for it. A transient
binding includes full Character generation and a representation epoch. Death
retires the person according to game policy; ordinary Character destruction
or content eviction does not imply death. Keep bounded death records so old
relationships cannot resurrect a person when records are compacted.

Engine code owns generic bounded scheduling/admission, derived navigation,
semantic spatial query mechanisms, lifecycle validation, and diagnostics. Luau
owns utility scoring, behavior execution, infection progression, pack policy,
and narrative interpretation. Do not add a Humanoid equivalent, native
InfectedService, mandatory behavior tree, generic ECS, or model-provider
dependency. Ordinary authored behavior needs no LLM calls.

All Instance changes retain their existing authority paths. In particular,
transient Character movement stays out of the authoring journal and document
dirty state. External population commands still require validation on the
authoritative simulation owner; being AI-originated grants no privilege.

## Zone review and proposed semantics

The word zone must not combine these different responsibilities:

| Concept | Meaning | Ownership |
| --- | --- | --- |
| SpatialCellAddress | Rebuildable index bucket, currently based on configured cell size | Existing 3H/3K acceleration; no gameplay enter/leave meaning. |
| GameplayZone | Overlapping authored area: district, building, containment boundary | Generic geometric membership; game supplies jurisdiction and meaning. |
| SimulationPartition | Exclusive accounting/ownership unit for an individual's simulation | One population owner; transfers commit exactly once. |
| Content unit | Immutable package acquisition/admission/eviction unit | 3L lifecycle; later 3M supplies trusted demand only. |
| Spatial region / portal | Future coordinate-space/topology semantics | Separate future campaign; unnecessary for initial districts. |

Start with several districts in the existing default space. A district can
contain many index cells and content units. A hospital can overlap a district
and quarantine area. Overlap produces multiple memberships, but never multiple
copies of the agent or multiple simulation updates. Simulation partitions may
initially align with districts; their exclusive ownership is a separate rule.

Proposed first volume slice: static boxes and spheres, point containment at the
agent's semantic root, explicit world/domain ownership, and configurable
boundary tolerance. Bounds-intersection and full-containment queries can follow
as separately named modes. Avoid physical trigger colliders for every zone.
Polygonal, compound, and moving volumes follow measured authoring demand.

Membership processing must:

- narrow changed agent/zone pairs through spatial candidates, then perform exact
  containment; never compare every agent to every zone every frame;
- coalesce multiple moves and compare previous committed membership with final
  membership at a documented Main-safe point;
- publish ordered, bounded membership deltas after commit, so callbacks observe
  coherent state and may queue later changes;
- define initial membership separately from a physical crossing; teleport gives
  final-position exits/entries, not fictitious passage through intermediate zones;
- define boundary inclusion/tolerance and optional hysteresis explicitly;
  scheduling hysteresis must not silently enlarge legal or medical boundaries;
- bound zones, memberships per agent, touched pairs, pending deltas, and delivery
  work; overflow is reported as incomplete/needs resync, never a partial set
  represented as complete;
- handle zone deletion, agent removal, partition changes, and save/reload without
  duplicate application of semantic events.

Stationary-agent membership still changes if a volume is edited: invalidate the
affected spatial range, process it in bounded slices, and expose revision/readiness
rather than publishing a mixed-revision set as complete. District populations are
incremental accounting, not repeated `GetDescendants()` scans. Zone occupancy
is not visibility and cannot reveal people an observer has not detected.

Abstract people have game-owned partition/route membership. The current spatial
index requires live ObjectIds: never fabricate them for record-only individuals.
Use bounded game-owned route/partition lookups keyed by IndividualId for those
records. A generic physical-agent query seam can reuse 3K mechanisms, but cannot
borrow replication's mutable store or redefine 3E relevance. Any shared read
epoch requires an ownership/consistency decision first.

## AI scheduling plan

### Work is admitted by system, not one coroutine per NPC

Begin with one authoritative population driver and retained due queues. Schedule
independently: perception, decision, path requests, steering/movement, abstract
events, representation changes, and checkpoint work. Do not make a Heartbeat
connection or a `task.spawn`/`task.wait` loop for every person.

Current constraints are concrete:

- ThreadEngine caps queued tasks at 65,536, but Step drains due scheduled tasks
  and repeatedly drains deferred batches. Queue capacity does not bound total
  callbacks, callback time, or recursively produced same-step work.
- `task.spawn` resumes immediately. `task.cancel`, `task.synchronize`, and
  `task.desynchronize` currently return not-implemented errors.
- JobSystem uses a growing queue and defaults to hardware-concurrency workers;
  it has neither admission limits nor cooperative job cancellation. Submit only
  bounded, small, owned work through an AI admission envelope. Account for other
  pools, including animation and content, before choosing concurrency.
- Physics queries run synchronously on Main. Their individual safety bounds
  are not a shared frame budget. No arbitrary Luau or live physics world may be
  sent to workers as an optimization.

Scheduling primitives should expose cancellation by owner generation, due time,
bounded admission, measured service cost, and completion status. They must not
become another transport/content resource scheduler. The first game-owned
driver can prove cooperative behavior; a general hard CPU guarantee additionally
requires VM interruption/instruction budgeting and bounded native-call slices.
A wall-clock check between callbacks cannot interrupt a long callback or raycast.

### Separate rates and fidelity

These are initial experiment ranges, not engine defaults or measured capacity:

| Fidelity | Representation | Decision / perception | Movement and progression |
| --- | --- | --- | --- |
| Full | Live Character for a directly interacting person | Decisions 5-10 Hz; routine sight 2-5 Hz; urgent observations wake next admitted slice | Collision-authoritative movement at simulation cadence; immediate safety/action checks. |
| Reduced | Record-only by default; optional live Character with separately funded movement | Decisions 0.5-2 Hz; selective or event-driven observations | Route/waypoint progression; any retained physical body still pays movement/physics costs. |
| Abstract | Individual record plus pack/route/partition state | Due events, with optional 10-60 second maintenance | Analytical needs, travel ETA, group activities and bounded interaction events. |
| Dormant | Individual record and next meaningful event | No routine polling | Wake for treatment deadline, scheduled activity, relevant world event, or promotion. |

Rendering visibility is advisory presentation data. Relevance/publication,
animation, physics, AI, and saving retain independent owners. Offscreen combat
or patient treatment can remain important. Being important need not keep a
Character instantiated: a narrative identity/relationship pin is distinct from
a physical embodiment requirement.

Keep smooth movement between decisions by holding a validated movement intent.
Invalidate or expire it on obstruction, target loss, threat change, control
change, or missed safety deadline. Low thinking frequency never authorizes one
large displacement through walls. Never integrate all missed movement after a
hitch; stop or admit bounded motion according to Character policy.

### Admission, fairness, and overload

At a documented safe point, conceptually:

1. Ingest a bounded batch of committed observations and completed native jobs.
   Validate session, owner, agent/representation epoch, and source revisions.
2. Apply admitted urgent semantic transitions. Reserve service for already
   active movement safety, control, and encounter obligations.
3. Select due perception/decisions using earliest service deadline, weighted
   class/partition quotas, age, and deterministic stable-key ties. Cap both
   service consumption and scheduler selection/discovery overhead.
4. Submit bounded native computation from immutable inputs; continue using a
   valid old result or a safe waiting policy. Do not synchronously Wait/Drain
   for unfinished path jobs in the frame loop.
5. Apply validated intent and bounded physical movement through existing
   Character admission, then commit bounded fidelity/partition changes.
6. Reschedule served work with phase staggering and retain age for deferred
   work. Publish cost, queue age, misses, and degraded-service counters.

An implementation ADR must place observation capture, decisions, movement, and
completion application relative to current PreSimulation/physics/PostSimulation,
animation root motion, and network sampling. This list is not a claim of an
existing new Engine phase or a change to current tick/physics timing.

Use one bounded retained due entry per agent/work kind (heap or timing wheel),
coalesced observation dirtiness, and bounded per-owner jobs. Rescheduling must
replace/tombstone safely and compact within a bound; otherwise canceled entries
can leak. Stagger periodic due times using a stable seed instead of waking a
district at once. Urgent events promote a due entry rather than append unlimited
callbacks. Critical non-coalescible events have a reserved finite queue; reject
new encounter work or enter an explicit failure state before silently dropping
accepted capture/death/treatment transitions.

Reserve service across partitions and classes, with a cap on emergency work so
one noisy pack cannot starve the rest. Measure maximum decision age and abstract
event lateness. A deadline guarantee is valid only within a qualified arrival
and active-agent envelope. Under sustained overload:

- reduce optional look frequency and distant decision detail;
- coalesce equivalent stimuli, share pack routes and broad candidate discovery;
- defer expensive path refreshes while old paths remain valid;
- stop admitting new physical encounters/promotions when their service cannot
  be reserved; provide explicit waiting/blocked results;
- keep active collision, control, and irreversible outcomes correct; report
  infeasible service rather than teleporting actors or deleting identities.

Player focus cannot force an unlimited number of Full agents. In multiplayer
take the union of trusted observer/encounter demands, deduplicate shared agents,
and enforce global as well as partition limits. One person has one authoritative
simulation even when many peers observe them. A scene requiring too many
simultaneously interacting bodies must be simplified or funded at a larger
qualified envelope; it cannot be fixed by lowering their network Hz.

### Time and CPU accounting

Use authoritative simulation time for due events, infection, hunger, and route
ETAs; use monotonic wall time only to measure/service CPU budgets and external
I/O deadlines. Persist simulation time and relevant event offsets. Define pause,
time scale, and offline progression explicitly. Initial policy: a paused or
closed single-player world does not progress offline. Current ThreadEngine
timers use steady wall time, so they are not the population clock.

Analytical updates use elapsed simulation time. Expired treatment or arrival
events must apply once in causal order before an agent is exposed in a new
representation. Bound catch-up events and signal incomplete catch-up; do not
replay every missed AI tick after pause or load. Rebase due work on load so a
fresh session does not receive an immediate population-wide timer storm.

For scale intuition only: 100 Full decisions at 10 Hz + 400 Reduced at 2 Hz +
9,500 Abstract updates per 30 seconds is about 2,117 updates/second, versus
100,000 if everyone decides at 10 Hz. This is approximately 97.9% fewer decision
updates, not 97.9% less total CPU. Costs differ by fidelity, and movement,
candidate discovery, Lua/native crossings, GC, physics, animation, pathfinding,
networking, and saving remain to be measured.

Model cost per second as `sum(Population[Tier] * Rate[Tier] * Cost[Tier])`, plus
those other stages. Service is feasible only if due work and bursts fit reserved
capacity; adding cores cannot remove serial Main costs. Even a hypothetical
100 Characters at 60 movement steps/second produces 6,000 movement admissions
before locomotion previews. Measure that independently from thinking.

Candidate first measurement envelope: 60-Hz host target (16.67 ms/tick), 3 ms of
Main service for population scheduling/queries/decisions/NPC motion/transitions,
and at most two AI workers with a separately accounted 4 core-ms of computation
per tick on average. Whole-frame physics/animation costs remain additional and
must fit the host target. Try 32 visibility rays/tick, two newly admitted paths/
tick, eight outstanding paths, and four representation transitions/tick, all
subject to lower measured time/byte limits. These are benchmark inputs, not
defaults, hard preemption guarantees, or proof that an individual operation fits.
Derive accepted values and maximum indivisible work from AI 0 measurements.

## Navigation, perception, and residency

Navigation owns derived traversability, not Character position. Begin on a
small fully resident static map; use authored waypoint routes for scheduler
experiments before committing to a navmesh backend. A native navigation slice
later needs bounded geometry capture, tiled build/query work, agent dimensions,
slopes/steps, path size/node limits, partial results, and explicit failure.
Evaluate a backend such as Recast/Detour in that campaign; no dependency is
selected here. Moving doors, terrain edits, crowd avoidance, and new traversal
types follow correctness of static paths and lifecycle invalidation.

Path jobs carry world/session identity, agent binding epoch, start/goal revision,
agent profile, and relevant navigation tile revisions. Reject stale completions
after movement, edits, death, demotion, reload, or a changed goal. Do not invalidate
every world path for one local edit. Share immutable pack corridors where valid;
members still require local collision and steering. Group planning avoids N
independent route searches but does not eliminate individual embodiment costs.

Perception uses semantic agent candidates, then distance/FOV/filter checks,
then a small admitted set of occlusion rays. Do not query every pair of people
or every Part. Batch observations across the Lua/native boundary and cache
only bounded revision-stamped results. Raycast results must carry readiness
context when streaming becomes involved; query failure/unknown is not clear
line of sight. Physics currently queries collidable rigid geometry, which is
not an independent visual-occluder semantic contract.

A generic stimulus record has a kind, position, source identity/epoch, simulation
timestamp, radius/intensity, and expiry. Spatial fanout and deliveries have
separate caps. Game logic interprets gunshots or pack calls; a shared spatial
event does not grant every agent knowledge of a hidden source identity. Memory
stores believed observations, confidence, and age, not omniscient world facts.
Infection alters recognition, hostility, and interpretation in game policy;
client audio/language presentation does not change authoritative event truth.

Streaming integration is gated on 3L closure, then accepted 3M work. No
`RequestCollisionArea()` exists in this checkout's public WorldRoot schema.
Do not plan against the pasted collision-lease API until a real contract is
reconciled or added. Future trusted AI residency demand must enter the existing
demand/lifecycle owners, with quotas, cost, lookahead, deadline, release, and
owner-generation rules. Ordinary clients cannot pin arbitrary geometry.

Distinguish `PendingData`, `UnavailableData`, `NoRoute`, and `Ready`; absent
geometry is never empty geometry. An abstract pack may advance on an authored
coarse district graph without loading the route's entire world. A physical
patrol must wait, stop safely, or demote at a legal transition if required
collision is unavailable. Cap residency by active encounters/route windows,
not total population or one content pin per distant individual.

## Promotion, demotion, and cross-zone encounters

Proposed representation transition:

```text
Abstract -> Preparing (reserve service / await data / validate spawn)
         -> Embodied (one committed binding)
Embodied -> Retiring (resolve actions / capture state / invalidate jobs)
         -> Abstract
```

Pending preparation leaves the person owned by the old representation. Reserve
capacity before allocation; create/assemble in bounded stages, and revalidate
location, state, epoch, and collision before exposure. A failed prepare releases
temporary resources and does not duplicate a body or lose the record. Promotion
does not replay old movement as a teleport, spawn inside solid geometry, or
materialize someone contradicting a recent observed position.

Use observer/interaction-based enter/leave thresholds, minimum residency time,
and transition quotas to prevent boundary oscillation. Trigger preparation far
enough ahead for tested acquisition/navigation latency. Defer demotion during
an active tackle, restraint, carried-patient interaction, or other physical
obligation. Demotion snapshots accepted position, current action progress,
health, pack links, and pending semantic events before destroying the Character.
Cancel subscriptions, pending work, and live bindings by full epoch.

A boundary event belongs to one owner: proposed encounter IDs and ordered
partition transfer generations prevent both districts resolving the same
fight, infection, or arrival. Overlapping GameplayZones are not independent
simulators. Local state changes commit on Main; completion of jobs cannot
advance population state directly. Initial scope is one authoritative world
process; partition ownership is not distributed-server handoff.

## Persistence and bounded memory

First develop resettable in-memory records; this checkout cannot promise durable
population continuation through its authoring save path. Before persistence
implementation, specify a host-owned asynchronous gameplay save boundary,
bounded schema/bytes/records/operations, migration, local offline behavior,
capabilities, failure reporting, and shutdown. Investigate reusable filesystem
atomic-replacement infrastructure without granting project Luau raw filesystem
access. Hosted storage is optional and not required for the sample.

A population checkpoint must contain world/simulation identity and time,
IndividualIds, record schema versions, pack/partition/route state, significant
relationships/memories, pending critical event IDs and due times, and committed
transition progress. Runtime ObjectIds, queued closures, worker pointers,
derived cells, network Known state, and cached paths are not durable identity.

Proposed crash-safe publication: capture an immutable coherent generation in
bounded stages, write versioned chunks with counts/hashes, then atomically
publish its manifest only after all chunks are durable. Capturing cannot mix
records from different simulation moments: choose a bounded pause for the first
small sample, then evaluate copy-on-write/revisioned capture if needed. On
recovery select one complete manifest, validate references and schema, rebuild
indexes/due queues, and discard orphan work. Do not assume cross-record backend
transactions. Crash injection must prove the chosen storage protocol first.

Whole-checkpoint rollback is acceptable only if explicitly promised as the save
model. If acknowledged outcomes must survive a crash between checkpoints, add
a bounded durable game-event commit protocol and idempotent replay as part of
the storage contract. The authoring ChangeJournal is not that durable log.

Memory bounds include individuals, bytes per record, total directed relationship
edges, memories, critical events, route data, checkpoint staging, due entries,
stimuli, and worker/completion bytes. Keep a small sparse relationship set per
person and compact insignificant memories into summaries. Never construct an
all-pairs social graph or retain unlimited event history. At a hypothetical
2 KiB/individual, 10,000 records alone are about 19.5 MiB; Luau table/string/GC,
indexes, relationships, and snapshot copies add costs. Measure resident memory
and GC pauses, not only serialized payload bytes.

## Roadmap additions and dependencies

Campaign labels are separate from existing networking Foundations. Work below is
unchecked planned scope; current-source reconciliation is always the first gate.

| Campaign | Bounded deliverable | Exit evidence / dependency |
| --- | --- | --- |
| AI 0: Baseline and contracts | Reconcile branch differences; resettable headless population workload; cost/queue-age/memory attribution; simulation-time and overload contract | Per-stage CPU and burst baseline for fixed seeds; selected service envelope, lifecycle/authority ADRs before new engine contracts. Starts on fully resident default-space maps. |
| AI 1: Scheduling and ownership | One bounded population driver; per-kind due work; quotas/fairness/cancellation; exclusive partitions; abstract/dormant updates | No starvation within the admitted envelope, bounded catch-up/queues, safe overload, zero work after owner teardown; no gameplay dependency. |
| AI 2: Zones and semantic candidates | Static volumes, exact membership/deltas, incremental counts, bounded active-agent discovery | Overlap, edits, teleport, deletion, domain isolation, overflow/resync; no duplicate simulation. Depends on AI 1 ownership. |
| AI 3: Physical-agent slice | Shared locomotion intent policy; promotion/demotion; authored waypoint following | 20-50 active actors as an initial workload target, existing collision authority, no duplicate/lost people; measured motion/physics/animation separately. Depends on AI 1; AI 2 supplies zone cases. |
| AI 4: Native navigation | Resident static geometry, bounded async path work and cancellation, profile/tile revisions | Obstacle/unreachable/partial/stale results, bounded worker/Main costs, deterministic revalidation. Depends on AI 0/3 contracts. |
| AI 5: Perception and packs | Bounded semantic observations/stimuli; Lua behavior/memory; shared pack routes | Sight occlusion and saturation, event expiry, hidden-knowledge limits, group splits and isolated agents; AI 2/3 first, path behaviors use AI 4. |
| AI 6: Durable continuation | Gameplay save boundary and versioned population checkpoints | Capture/treat/reload same IndividualId, complete-checkpoint recovery, crash/migration/failure tests, bounded save/GC work. Storage contract is a prerequisite, not assumed existing. |
| AI 7: Residency and dynamic navigation | Trusted AI demand into existing 3M/3L owners; bounded route windows; invalidation/avoidance | Blocked on 3L closure and accepted/validated 3M plus AI 3/4. Missing geometry never admits movement or visibility. |
| AI 8: Tooling and qualification | Bounded diagnostics through versioned EditorHost; Studio views later; mixed-workload soak | Workload/hardware/build-scoped capacity and recovery receipt, headless/graphical agreement; no new unconditional engine capacity claims. |

Minimal diagnostics belong in AI 0/1, not only at the end. Likewise each campaign
adds its own lifecycle/bounds tests. AI 7 is not a prerequisite for the resident
AI 0-6 fixture, and this proposal does not start 3M or certify 3L ready.

## Qualification plan

Build an independent `PopulationSimulation` fixture when implementation starts:
four simple connected districts, boxes for obstacles/buildings, persistent
individuals, a pack, a recovery team, and a treatment location. No prologue,
cinematics, authored city, or game-specific native APIs are needed.

Vary record count (100, 500, 1,000, 5,000, 10,000) independently from live
Character count (0, 25, 50, 100, 250), observers/peers, zone density, and event
arrival rate. These are experiment points, not promised supported combinations.
Run headless first, then graphical; compare the same semantic outcomes. Use
the remote build-worker workflow for sustained native compilation/tests.

Required scenarios include:

- infection and treatment retain identity/relationships; the same individual
  survives multiple embodiment and save/reload cycles;
- mass activation when a player enters a dense district; bounded preparation
  and no single-frame spawn/callback storm;
- one noisy encounter versus quiet partitions; service-age bounds, overload
  recovery, and no fixed-key starvation;
- rapid district crossing, overlap, teleport, and editing a populated volume;
- a pack crossing an abstract/physical boundary without duplicate combat or
  impossible arrivals; two observers never create two simulations;
- blocked paths, changed doors, stale navigation results, unknown collision,
  and goal changes during pending work;
- pause, time scale, long hitch, load with overdue events, and no offline
  progression under the initial policy;
- teardown/disconnect/reload while jobs and saves are pending; no late mutation
  into a new world or reused Character generation;
- checkpoint failure/crash at every publication stage; no mixed generation,
  duplicated critical outcomes, or silent loss beyond the stated save model;
- concurrent content/network load in the later integrated campaign without
  taking capacity from promised Character/control/reliable service.

Record p50/p95/p99/max whole tick and Main cost, each AI stage, physical movement
and physics, semantic animation, Lua/native crossings, GC pauses, resident and
peak/staging bytes, queue depth and oldest age, deadline misses, worker backlog,
stale-result rejection, transition counts, and save latency. Diagnostics use
bounded categories such as `[AI:Scheduler]`, `[AI:Zones]`, and `[AI:Population]`;
failures appear in logs/inspectors, without modal dialogs or focus stealing.
Report sustainable throughput, overload behavior, and recovery separately.

## First implementation recommendation

Start with AI 0 and AI 1: a resettable headless population driver, a few district
routes, service budgets, individual/pack records, and instrumentation. Then
introduce a small embodied slice. That directly answers how much scheduling and
movement cost before selecting native navigation APIs or building the game.
Keep the opening as the identity/perception acceptance story, not a prerequisite
for validating the engine architecture.
