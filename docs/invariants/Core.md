---
status: current
owner: engine
last_verified: 2026-09-03
related_code:
  - include/gargantuan/
  - src/
related_adrs: []
---

# Core architecture invariants

These invariants are the cross-subsystem constraints that Gargantuan changes
must preserve. They describe required properties, not preferred class layouts.
Tests should enforce them where practical.

## Authority and ownership

1. A DataModel is the authoritative owner of its live Instance graph, mutation
   scope, object registry, and committed change stream.
2. Studio, render snapshots, replication receivers, document caches, and future
   clients are projections. None becomes a second authority over the source
   DataModel.
3. Authoritative external changes pass type/bound validation, capability and
   authority checks, and the mutation gateway before commit.
4. Subsystems consume committed state or explicit commands. They do not gain
   mutation authority by retaining an Instance pointer.
5. Ownership of native resources is explicit. GPU, physics, filesystem, process,
   transport, and platform handles do not cross public boundaries implicitly.
6. A local Play runtime is a separately owned DataModel/VM graph captured from a
   committed authoritative state. Runtime mutation never aliases or commits into
   authoring state, revision, dirty state, or history.

## Object identity and lifecycle

1. `ObjectId` identifies a live object only within its defined scope and uses a
   generation-safe representation.
2. Zero or otherwise invalid identity never denotes a live object.
3. Reusing storage cannot cause a stale ID to resolve to a replacement object.
4. Identity does not depend on memory address, display name, or hierarchy path.
5. Destruction and scope exit invalidate identity and remove reverse-index state
   before storage or slots can be reused.
6. Serialization, snapshots, journals, replication, picking, and EditorHost use
   stable identity representations, never native pointers.
7. Authoritative create/destroy is distinct from per-receiver publish/unpublish.
   Interest changes must not falsify authoritative lifecycle history.

## Mutation and committed changes

1. Rejected mutation produces no partial state, journal record, or success signal.
2. A committed logical change is published only after its validation and state
   transition succeed.
3. No-op writes do not invent change records solely to imitate activity.
4. Ordered journal sequence describes authoritative committed history within its
   scope. It is not a universal packet, peer-replication, render, or RPC sequence.
5. Consumers may project, filter, or coalesce committed history without mutating
   the source journal or treating omitted entries as transport loss.

## Runtime schema

1. Stable `SchemaId` is deterministic and independent of address, registration
   order, and process randomness.
2. Definition version expresses persisted semantic evolution. Registry generation
   is session-local cache invalidation. They are not interchangeable.
3. Schema registration builds and validates a candidate registry. Runtime sees
   either one complete frozen registry or no replacement; partial publication is forbidden.
4. The active runtime registry is immutable. Runtime construction never proceeds
   against a partially registered schema.
5. Duplicate identity, invalid inheritance, member conflicts, and invalid access
   metadata fail validation rather than resolving by load order.
6. Schema metadata describes required domains/capabilities but never grants
   privilege based on namespace, provenance, class name, script name, path, or parentage.
7. Persistence, replication selection, reflection, Studio discovery, and generated
   typing derive from the same canonical definitions rather than parallel policy tables.
8. A class extension has its own kind-separated identity and targets a stable
   class identity. It never replaces that class, changes `IsA`, or grants runtime
   authority from its namespace, provenance, or target.
9. Extension property meaning is frozen schema; per-Instance extension values are
   bounded runtime state mutated only through authoritative capability-checked paths.
   They remain distinct from Attributes and do not mutate registry generation.
10. A project custom class is a canonical class definition with stable identity,
    a stable class base, and a native-owned construction policy. Its C++ host type
    never replaces its public schema identity, and missing/incompatible persisted
    identity must not fall back to a native base.
11. Custom class properties are frozen declarative schema with bounded sparse
    per-Instance state. They remain distinct from Attributes and extensions, and
    project registration can never supply native callbacks or behavior hooks.
12. A native inherited property default override changes only its value for the
    owning concrete class and descendants. Declaring property identity, access,
    validation and prepared eligibility remain unchanged. One class declaration
    generates raw construction initialization and sparse schema metadata;
    effective resolution selects the nearest override or declaring fallback.

## Security and execution

1. Execution domains identify context; they are not an implicit privilege hierarchy.
2. Capabilities are assigned by the native host and enforced at native/reflection
   boundaries. Trusted Core Luau remains capability-checked.
3. Copying or renaming privileged source does not copy privilege.
4. Plugin code never executes with a first-party Studio capability set, including
   when both share a VM or process.
5. Project source access remains root-confined unless a separately granted host
   capability authorizes more.
6. Untrusted client, project, plugin, IPC, persistence, and network input is
   bounded and validated before it reaches authoritative state or privileged resources.
7. Isolated computation receives immutable native module snapshots and copied
   bounded data, never a live gameplay VM, DataModel or authority-bearing
   userdata. Main revalidates owner lifetime and remains the sole admission
   authority. Cancellation retains resource ownership until actual worker drain.

## Dynamic Instance state

1. Attributes and tags are bounded dynamic state; they do not mutate the frozen
   class schema.
2. Attribute and tag writes use authoritative mutation and capability paths.
3. Attribute types, names, per-object counts, encoded values, and aggregate bytes
   remain bounded by explicit policy.
4. Tag names, per-object membership, and active distinct-name counts remain bounded.
5. Destroy and scope exit remove all tag reverse-index entries before identity reuse.
6. Queries return deterministic live identity order and never retain or return dead IDs.

## Terrain ownership and publication

1. The canonical Workspace Terrain is the public identity. The world owns
   bulk scalar data and authoritative revisions. Private active chunk tickets
   are scoped derived metadata and have no Instance or persistent identity.
2. A lattice sample has one owner. Immutable captured neighbors carry halo
   dependencies. Workers may construct candidates from captured values.
   Main validates both the complete field dependencies and the active
   generation before any candidate becomes authoritative or queryable.
3. A routine reservation or provider denial leaves the prior committed field
   and collision available. Provider staging and final installation stay
   inside a Main safe point. Renderer consumption uses immutable values and
   device-owned resources. Visual LOD and camera position do not determine
   authoritative collision.
4. Empty data, unavailable data and unread captured dependencies have
   distinct semantics. Persistence and network admission must preserve those
   distinctions and verify the exact revision and artifact closure.

## Rendering

1. Renderer and pass code consume immutable extracted render state and do not
   traverse the DataModel or read mutable Instances.
2. A published render snapshot contains no Instance, Camera, WorldRoot, callback,
   or runtime-owned container pointer.
3. Runtime mutation or object destruction cannot invalidate an already published frame.
4. Picking uses stable identity from the displayed snapshot and validates it
   against the live registry before authoritative use.
5. GPU resources are renderer/backend-owned and never stored in or exposed by Instances.

## Physics

1. Engine systems depend on Gargantuan physics semantics; backend-native types,
   handles, callbacks, and ownership primitives remain inside the backend adapter.
2. Physics body and constraint IDs are generation-safe engine values independent
   of `ObjectId`, native pointers, and backend handles.
3. Committed authoritative Part changes become physics intents and are applied on
   Main at an explicit non-stepping safe point.
4. Backend events are copied into engine-owned values and validated against live
   physics and object identities before they reach Instances.
5. Backend-internal body or shape reconstruction does not unexpectedly change
   Gargantuan physics identity or leave dangling constraint identity.

## Character and gameplay actors

1. `Character` is Gargantuan's canonical type for its Character runtime.
   `KinematicCharacter : Character` is the current native movement
   specialization, `Player.Character` is an optional `Character` reference,
   and an NPC never requires a fake `Player`.
2. Gargantuan will not introduce `Humanoid`, `HumanoidController`,
   `HumanoidStateMachine`, or an equivalent health/traversal/combat/locomotion
   aggregate under another name. Character behavior remains composed from
   narrow native authority primitives and replaceable game Luau policy.
3. Native Character code may own identity, validation, control lifetimes,
   movement admission, physics/controller facts, bounded prediction and
   reconciliation, and protocol bookkeeping. Walk/run/jump/attack/vault state,
   action selection, animation selection, health, traversal, combat, and other
   game semantics remain Luau or game-owned composition.
4. A client may request bounded semantic movement or actions, but never supplies
   an authoritative Character transform, velocity, collision result, or
   root-motion displacement. The server derives and admits those values.
5. Runtime Character movement and network correction are transient simulation
   state. They must not create authoring journal records, structural replication
   property streams, save dirtying, or document reconciliation work.
6. Character interpolation and correction smoothing are presentation-only.
   They never alter semantic Character/RootPart transforms, physics, collision,
   gameplay queries, Attachment/Sound/Prompt anchors, action admission, or
   server authority, and remote presentation never reapplies root motion.
7. Generic possession is a separate server-assigned, non-owning relationship
   between a live Player and a live Instance in its Workspace. Each target
   has at most one possessing Player. Entity invalidation, exit from Workspace
   or Player teardown revokes the relationship. Its local revision changes
   across release and reacquisition, even when the entity generation stays
   the same. Client projection is limited to materialized entity references.

## Persistent population and physical representations

1. A persistent individual's durable identity is independent of any temporary
   Character ObjectId, runtime population handle, record revision or embodiment epoch.
2. Physical representation mechanisms compose population and Character owners;
   they do not create a second population store, NPC controller or physics authority.
3. One individual has at most one authoritative body association. Delayed work must
   revalidate the current population lifetime and embodiment epoch before admission.
4. Preparing, physical movement and retirement have exclusive location ownership.
   Abstract policy cannot independently advance the same individual's logical pose.
5. Failed or canceled representation preparation preserves the individual and its
   activities/game data; provisional graphs remain owned until destroyed or retired.
6. Ordinary hierarchy callbacks can supersede transitions. Attachment/destruction
   must revalidate authority, association and current state after callback dispatch.
7. Authored graph presence does not establish collision availability. Admission must
   distinguish current accepted collision from missing, failed or unavailable data.
8. Persistent dormant records create no mandatory body, coroutine or recurring
   representation scan. Explicit sparse demand and bounded service own transitions.
9. Population records and private game state are not automatic client publications.
   A relevant body uses existing structural and Character replication ownership.
10. Individual selection and inspection never fabricate Instance identities. Actual
    body resolution remains separately scoped and generation-validated.
11. Navigation workers consume immutable copied geometry and request values, never
    live Instances, population owners or VMs. Main revalidates individual ownership,
    body epoch, same-body intent revision, geometry generation and current start
    before admitting a result. A route never bypasses Character movement authority.
12. Cancellation retains physical draining owners until bounded jobs finish. An
    unchanged unavailable navigation dependency cannot cause an unbounded retry storm.
13. Game-owned demand coalesces replaceable targets without manufacturing durable
    identity or dropping required interactions. Route-availability deadlines use
    population simulation time and do not advance during pause. Newer external
    movement intent cannot be silently reclaimed by stale demand.
14. Navigation latency evidence includes upstream policy waiting, admitted native
    queueing and Main completion adoption. Expired or outstanding demand is not
    completed route work; native queue reduction alone is not an end-to-end win.
15. Targeted navigation summaries are copied current observations, not cached
    authority. They share full inspection's exact lifetime validation, omit full
    paths/live Instance references, and cannot advance paused simulation or adopt
    worker results. Historical body/route identities never redirect to replacements.

## EditorHost and Studio

1. EditorHost is the versioned public process boundary between Studio and the engine.
2. Studio receives DTOs, stable IDs, schema, journals, commands, and viewport
   pixels; it never receives raw engine pointers, private headers, or GPU handles.
3. Studio's document model is a non-authoritative snapshot/journal projection.
4. Studio mutations return through validated EditorHost commands and the engine
   mutation path.
5. Opening an editor document does not implicitly execute project scripts or
   grant filesystem, process, network, or raw-engine authority.

## Persistence, replication, and networking

1. External formats are explicitly versioned, bounded, schema-aware, and fail
   safely on malformed or unsupported input.
2. Object references validate identity generation, scope, visibility, and
   authority as appropriate to the boundary.
3. The debug/EditorHost snapshot and journal representation is not automatically
   the optimized game-network representation.
4. Authoritative history, receiver-specific replication intent, and wire delivery
   remain distinct layers.
5. Engine replication and application remotes may share scheduling and transport
   primitives but never share authority or semantics.
6. Reliable queues, decode queues, pending requests, and replication backlogs are
   bounded. Congestion cannot cause unbounded memory growth.
7. Runtime schema is frozen before gameplay replication begins, and clients never
   receive runtime schema-definition authority.
8. The authoritative server owns peer relevance. Client Luau cannot force an
   arbitrary Instance, Character, focus, region, or pin into materialization.
9. Desired relevance, dependency closure, queued structural work, and known
   client materialization are distinct states. GCHR publication uses the same
   Character relevance result and stale materialization lifetimes cannot apply
   after leave/reentry.
10. A relevant child retains valid ancestry. Only schema-declared hard or
    non-nullable references expand dependency closure; nullable soft references
    may be unresolved without retaining arbitrary reference graphs.
11. Peer unpublish is not server destruction. Reentry publishes current
    authoritative state, never historical off-interest backlog, and ObjectId
    generation rules remain authoritative in both cases.
12. Every externally registered session callback has explicit scoped ownership.
    `Failed` and `Closed` sessions own no live external callback, peer, trusted
    LocalPlayer, exposed client replica, or runtime attachment.
13. Peer and session failure are distinct. One peer's terminal reliable
    scheduler, protocol, Remote, GCHR, or materialization failure cannot leave
    that peer active and does not terminate unrelated server peers.
14. A reliable replication view may advance before local scheduler admission
    only when rejection immediately destroys the affected peer. No live peer
    can derive later work from an undelivered cursor, KnownObjects, or
    RelevantObjects state.
15. Remote and Character materialization follow accepted structural
    materialization. Registry membership implies successful owning-subsystem
    registration; a failed registration cannot precommit live session state.
16. Local prediction and replay history change only after the corresponding
    outbound semantic input was admitted by the local scheduler. A lossy drop
    does not move the predicted Character.
17. Every admitted Character action request has at most one authoritative
    semantic result. Rejection does not cancel an unrelated active action, and
    root motion integrates every interval in `[StartTick, StartTick + Duration)`.
18. Client runtime attachment is an atomic Ready commit. Failed bootstrap leaves
    no control callback, gameplay manager, pending action, prediction history,
    scheduler peer, trusted LocalPlayer, or falsely visible accepted replica.
19. Character materialization generations are 64-bit monotonic values that
    refuse exhaustion instead of wrapping. Exhaustion is terminal only for the
    affected peer (or the client's one session).
20. `GameSession` is one-shot: `Start` is valid only from `Created`, `Stop` is
    idempotent and terminal, and restart after `Closed` or `Failed` is rejected.
    Status values describe lifecycle but never substitute for resource truth.
21. `DevelopmentLocal` accepts parsed loopback endpoints only unless the native
    host explicitly enables the insecure-development override. That override
    is not authentication or identity proof.
22. Replication relevance is the sole owner of whether a peer knows a
    Character. Network importance applies only to an already-materialized
    Character relationship.
23. Network importance changes replaceable publication cadence only. It never
    changes authoritative simulation cadence, grants control, or creates
    relevance.
24. Every locally controlled Character receives the full correction tier,
    including prediction-disabled server-authoritative control.
25. Reliable semantic Character state, control, materialization, replacement,
    action result, and teleport transitions never wait for replaceable-state
    cadence.
26. Adaptive Character cadence preserves bounded GCHR batching and uses actual
    authoritative sample ticks for variable-spacing interpolation.
27. Every healthy relevant Character relationship has a bounded maximum state
    age, and tier changes cannot starve publication indefinitely.
28. Character publication scheduling is peer-specific; one Character may have
    different cadences for different peers.
29. Character cadence state is destroyed on relevance leave, Character
    replacement/destruction, and peer disconnect. It cannot survive reconnect.
30. Remote extrapolation is bounded and presentation-only. Low importance never
    stops NPC, physics, action, or Luau simulation.
31. Clients cannot select a Character publication tier or force arbitrary
    high-rate publication.
32. Runtime Character state, publication metadata, and presentation samples
    remain outside structural replication and the authoring journal.
33. Admission optimization cannot change Player visibility, trusted
    `LocalPlayer`, `Player.Character`, identity, or generation semantics.
34. Character publication budget applies only to recurring replaceable GCHR
    state after materialization. It cannot unmaterialize a Character, reduce
    authoritative simulation/input work, delay reliable semantics, or create a
    structural runtime CFrame fallback.
35. Character publication selection is deterministic and bounded by trusted
    native state-count limits. Peer rotation, owner priority, accepted-state
    age, and absolute deadlines prevent fixed-order starvation where configured
    capacity is feasible; deadline metrics report when it is not.
36. Selecting, snapshotting, encoding, or attempting a Character state does not
    advance publication history. Only scheduler acceptance commits that peer's
    relationship, and rejected replaceable work retains only compact newest-wins
    scheduling metadata.
37. Ordinary Character scheduling membership is generation-safe and lifecycle
    scoped. Relevance leave/re-entry, replacement, destruction, disconnect, and
    terminal peer failure cannot leave a publishable stale wheel or due entry.
38. `SpatialCellAddress` is deterministic, server-derived acceleration metadata, not
    `ObjectId`, transport identity, persistence state, or authority. Moving
    across a region cannot change object/control identity or grant mutation.
39. The runtime region index is sparse, bounded, generation-safe, and owned by
    one authoritative world/session. Empty buckets are reclaimed; large bounds
    use a bounded conservative fallback; query-limit failure cannot return a
    silently truncated candidate set.
40. Region queries produce candidates only. 3E remains the sole relevance
    owner, and structural ancestor/hard-reference closure remains separate. A
    region crossing alone cannot unpublish an object; owner/global/mandatory
    reasons bypass locality.
41. Region membership observes committed authoritative transforms at the
    server relevance safe point. It cannot change simulation cadence, invoke
    game Luau, write the authoring journal, depend on renderer/physics indexes,
    or modify 3F/3G scheduling history.
42. Structural materialization templates contain only peer-independent
    authoritative state. Peer relevance, known-object state, materialization
    epoch, frame sequence, LocalPlayer, and scheduler outcome remain outside.
43. Template existence implies neither peer relevance nor peer materialization;
    3E selection and accepted reliable publication remain the respective owners.
44. A reliable scheduler rejection cannot leave a live peer with advanced
    structural cursor, KnownObjects, or materialization-dependent Remote/GCHR
    state. Existing terminal peer failure remains the commit safeguard.
45. Character materialization epochs remain peer-specific, and trusted
    LocalPlayer selection remains GameSession metadata rather than shared
    structural state.
46. Full ObjectId generation and authoritative world/scope identity participate
    in template identity. Slot reuse or a new world cannot reuse a stale
    structural revision.
47. Relevance enter/leave and region movement do not invalidate an authoritative
    structural template unless replicated structure itself changed.
48. Shared structural templates are immutable. Replaced revisions may remain
    alive only through bounded in-flight users; no unbounded historical revision
    cache is permitted.
49. Template construction/invalidation failure cannot publish stale state or a
    partially refreshed catalog. The uncached owning publication path remains
    wire-equivalent and available for deterministic verification.
50. Runtime Character CFrame remains outside structural templates and GRPL;
    client mutation cannot build, revise, select, or patch a server template.
51. Peer-specific soft-reference patches may alter only that peer's encoded
    publication and can never mutate or leak through the shared description.
52. Instance identity, hierarchy, and reflected properties remain semantic
    authority. Orthogonal runtime participation may use subsystem-owned
    projections, but a projection cannot replace or outlive its full ObjectId
    generation.
53. Semantic `SpatialPose`, generation-safe `SpatialSpaceId`, and rebuildable
    `SpatialCellAddress` are distinct. Equal local coordinates in different
    space generations cannot alias queries, identity, relevance, or authority.
54. Spatial projection creation, mutation, transfer, and removal preserve a
    complete projection/index transaction. Failed work leaves the previous
    committed state, and production consistency checks detect semantic drift.
55. DefaultSpace preserves current single-space package, protocol, physics,
    renderer, animation, Character, and replication behavior. Space/projection/
    cell state is native, transient, non-authoritative, and unavailable to
    ordinary Luau or client input.
56. `PackageContentNamespace { ProjectId, PackageVersion }` plus a logical
    content key is immutable package identity, not a live `ObjectId`, runtime
    `SpatialSpaceId`, or derived `SpatialCellAddress`.
57. A package content digest verifies bytes but does not replace their stable
    logical key. Equal bytes may occur under distinct package semantics.
58. Content acquisition makes immutable bytes available; it does not create,
    parent, simulate, index, publish, or replicate authoritative Instances.
59. Only the Engine-owned admission path may turn validated content bytes into
    authoritative runtime Instances and allocate their runtime identities.
60. Local-package and private Node content providers converge through the same
    Engine validation, detached preparation, and admission path.
61. A content provider selects where trusted host configuration obtains bytes.
    It does not select residency policy or gain live DataModel authority.
62. Streaming is optional. Fully resident local compatibility and bounded
    on-demand residency are policies independent of the chosen provider.
63. Local on-demand residency requires neither Gargantuan Node nor a network.
64. Node content delivery is an optional server-infrastructure path and is not
    a client asset/content API.
65. Direct and dependency demand are aggregate server state. Repeated peer
    demand for one content key cannot create per-peer payload copies or
    concurrent duplicate acquisitions.
66. Provider work runs outside the simulation thread. Main consumes only a
    bounded number and bounded bytes of completed work per tick.
67. `Available` immutable payload and `Resident` authoritative hierarchy are
    distinct states. Neither implies 3J peer materialization.
68. Detached prepared content cannot simulate, execute Luau, enter physics,
    create runtime spatial projection, become relevant, expose Remotes, or
    materialize to peers before its single authoritative parent commit.
69. Resident content enters normal Instance lifecycle hooks; 3K derives its
    projection, 3H indexes live projections, 3E selects peer relevance, and 3J
    schedules bounded structural materialization.
70. Unloaded package content owns no live `ObjectId`, projection, physics body,
    Remote registration, or peer materialization state.
71. Eviction ends the authoritative runtime hierarchy by normal destruction.
    Reload deserializes a fresh hierarchy and receives fresh runtime identities.
72. An old runtime identity, provider completion, or peer materialization epoch
    cannot bind to a reloaded content lifetime.
73. Manifest and payload SHA-256, namespace, key, byte count, instance schema,
    decoded object count, and detached hierarchy shape are verified before
    authoritative admission.
74. Corrupt, oversized, mismatched, malformed, or stale content never becomes
    authoritative and transitions only to bounded failure state.
75. Manifest bytes, unit count, key/reference/space lengths, per-unit and total
    dependency counts, payload bytes, decoded objects, coarse-cell overlap,
    request queue, in-flight work, completion bytes, and cache bytes have hard
    native bounds.
76. Content dependency traversal is iterative and bounded. Missing targets,
    duplicate or unsorted edges, self-edges, and cycles reject the manifest.
77. A dependent unit may admit only after all declared hard dependencies are
    Resident, and a dependency may not evict while a dependent remains Resident.
78. Package construction partitions only bounded independently serializable
    Workspace subtrees. Bootstrap-sensitive Scripts, ModuleScripts, Remotes,
    Characters, Players, Camera, Terrain, and FileLink content stay bootstrap.
    A distributed Player package projects client code and explicitly shared
    asset dependencies before staging. Trusted project graphs, schema source,
    source mounts and content units belong only to the trusted package path.
79. Runtime mutation of an immutable package baseline is ephemeral unless a
    separate authoritative state owner persists it. Foundation 3L performs no
    write-back or package patching.
80. A runtime-created child pins its package-owned root against automatic
    eviction. Foundation 3L never silently destroys unowned runtime state.
81. Content cache entries, where retained, are immutable source bytes only.
    Live Instances and mutated runtime state are never cache values.
82. Exact package namespace validation prevents package-version mixing across
    manifest, provider response, payload, cache, and active session.
83. Session stop cancels provider work, advances generation, joins its jobs,
    clears completions, and prevents late results from entering a replacement
    session.
84. Package coarse bounds are optional bounded authored metadata in a logical
    package space. They are neither ghost Instances nor persisted 3H cells.
85. The package coarse index provides bounded candidate content keys only. It
    cannot create residency demand or authoritative objects by itself.
86. Package space `default` maps through host/runtime policy to the existing
    runtime DefaultSpace after admission; no `SpatialSpaceId {Slot,Generation}`
    is serialized in package content.
87. Ordinary clients cannot select Local versus Node, change a Node endpoint,
    fabricate a package version, request arbitrary provider keys, or pin
    content. Those are trusted native host/runtime operations.
88. Node may return immutable package bytes only. It cannot allocate ObjectIds,
    assign LocalPlayer, grant Character control, choose relevance, or mutate 3J
    Known state.
89. Node filesystem lookup is an exact pre-indexed namespace/key lookup rooted
    in trusted configuration; request input never becomes a filesystem path,
    URL, endpoint, provider name, or tenant authority.
90. Node content RPCs require authenticated tenant-bearing node or game-server
    principals and separate manifest/blob read capabilities. Operators and
    unauthenticated callers have no implicit content authority.
91. Node outage or remote provider failure cannot revoke or mutate an already
    Resident authoritative hierarchy; only trusted residency demand can begin
    eviction.
92. Streamed Script and Remote instances, when future partition policy permits
    them, must still use their normal post-commit lifecycle and security
    contexts. Provider completion itself can never execute or expose them.
93. Package content admission and 3J structural materialization remain distinct
    bounded schedulers with distinct completion points and ownership.
94. Content availability cannot alter Character simulation/publication cadence
    or Remote scheduling; overload applies bounded content backpressure instead.
95. Default packaged offline and server runtimes compose the local fully
    resident provider, preserving no-Node behavior through the same admission
    implementation used by on-demand and remote modes.
96. Engine depends on neither official packaged host. `GargantuanPlayer` and
    `GargantuanServer` depend on Engine through an internal native composition
    seam; that seam is not a stable public ABI.
97. Official runtime role is explicit trusted native construction state.
    Engine does not inspect executable identity, command-line state, package
    data, or client input to infer `RuntimeMode`.
98. Player is offline/client composition only. Server is authoritative/headless
    composition only; server provider state cannot enter through package data,
    ordinary Luau, or client protocol.
99. GameSession and ContentAvailability semantics remain Engine infrastructure.
    Hosts select roles/providers but do not define wire, acquisition, admission,
    eviction, cache, or authority semantics.
100. Dedicated Server does not initialize video, window, renderer presentation,
    input, graphical frame pacing, or audio output. Binary graphical linkage is
    distinct from runtime initialization.
101. Host separation does not alter package semantic versions, GRPL, GCHR,
    ordinary Luau authority, EditorHost trust, or generation-safe teardown.
102. Standalone MeshPart peer relevance uses derived canonical geometry bounds
    for both candidates and exact hysteresis; Character-rooted descendants and
    ordinary Parts keep their owning policy. Unqualified geometry is an
    explicit bounded conservative reason only for focused peers. Canonical
    asset lookup for observation never creates services or changes the live
    graph, and shared vertex validation is cached outside peer evaluation.

## Trusted residency demand

1. Foundation 3M owns desired/grace reasons only. ContentAvailability owns all
   acquisition, dependency, admission, residency and eviction state. 3E relevance
   and 3J accepted materialization remain independent downstream authorities.
2. Default policy focus derives from committed server Character state and its
   full Player ObjectId lifetime. Client messages and ordinary Luau cannot name
   content keys, select providers or directly force policy acquisition.
3. Package coarse queries have explicit cell, membership, candidate and aggregate
   storage ceilings. An incomplete or failed query cannot masquerade as a complete
   empty spatial result. Unloaded metadata never becomes a ghost ObjectId.
4. Current native requirements and bounded current-valid spatial candidates
   determine deterministic semantic/deadline/distance/cost/identity ordering.
   Moving bounded approximations remain observable and converge after quiescence.
5. Superseded focus work cannot publish a new request from obsolete facts.
   Evaluation, candidate revalidation and request/release deltas have per-tick
   bounds; equivalent demand coalesces to one policy-owned 3L request per key.
6. Policy release retires only its accepted direct-demand contribution. Other
   native owners, hard dependencies, pins and ordinary 3L lifecycle remain intact.
7. Policy work is bound to one immutable manifest and service lifetime. Engine
   joins immutable policy preparation before the content owner stops; stopped or
   replacement lifetimes cannot accept an old policy result. Official shared
   binding requires pointer and shared ownership equivalence. The native value
   compatibility path verifies complete manifest contents once before binding.
8. Detached spatial metadata inspection is evidence about compatibility only.
   Missing, mismatched or underbounded evidence cannot create conservative
   geometry, publish manifest bounds or close KI-3M-001 without a qualified
   producer and package integration.
9. Streaming diagnostics are opt-in bounded value projections. Reading them
   cannot advance policy, acquire/release content, mutate the DataModel or expire
   an unrelated editor transaction. Observer work is outside policy phase timing;
   logical payload estimates do not claim complete process memory accounting.
10. Automatic package partitioning may publish spatial units only after every
    supported static member is covered by a finite conservative aggregate from
    the exact captured canonical geometry. Missing, dynamic, skinned, malformed
    or unindexable coverage retains the whole subtree in bootstrap. Full package
    validation rederives coverage from bytes bound to the verified manifest and
    asset catalog; file integrity alone never proves conservative geometry.

## Qualification and evidence

Foundation3L's accepted D03 `POOLED_CORRECTNESS_V1` separates correctness from
performance. Exact native/ACK ownership, conservation, FIFO, bounded resources,
generation-safe cleanup, security, causal recovery and absence of software-created
indefinite starvation under continuing eligible execution remain mandatory.
Networking latency, Main opportunity, throughput/fairness-time and convergence-time
thresholds are measured nonfatal optimization targets under that explicit contract.
This does not alter historical contract identities, forgive missing completion or
certify physical/provider deployment behavior.

1. Qualify the qualifier only as far as needed to establish the actual
   acceptance fact with reasonable confidence. Qualification tooling is a
   means of obtaining trustworthy acceptance evidence, not a separate product
   requiring recursively complete qualification.
2. Preserve canonical production, safety, recovery, provider, client-identity,
   TLS, fairness, resource, service and convergence requirements. Limiting
   tooling scope never permits weakening an acceptance gate.
3. Prefer direct measurements and bounded, reproducible provenance: exact
   hashes/manifests, run and actual-client identities, required raw evidence,
   canonical metrics, cleanup state census and retained failure evidence.
4. Add another tooling verifier, auditor, finalizer or replay layer only when
   the current tool cannot establish a required acceptance fact, a real failure
   demonstrates the need, or repository policy explicitly requires it. Identify
   that concrete need before expanding tooling; evidence about evidence alone
   is not sufficient justification.
5. Distinguish harness failure from production failure. For an attributable
   harness defect, identify the first cause, make the smallest adequate
   correction, run focused regression checks and required CI/preflight, then
   return to the actual production measurement. Investigate production failures
   against their canonical contract.
6. Retain useful existing infrastructure and historical failures. Once the
   acceptance fact has sufficient trustworthy evidence, proceed to the next
   canonical gate rather than continuing redundant tooling qualification.

## Runtime distribution

1. Native audience projection precedes script selection, compilation and
   encryption. Package protection never expands replication authority.
2. Compiled bytes reach Luau only through explicit native compiler-origin
   trust, bounded package admission and exact stored-byte verification.
3. Managed game sessions source entitled client code from the admitted Player
   package. Server cannot publish the same script as clear source. Late
   replica binding cannot replace a retired authored source identity.
4. Publisher verification roots and decryption provider selection come from
   trusted deployment state. Signing seeds and private diagnostic content
   remain outside the distributed package.
5. A Strict Commercial receipt records a candidate only. Its release check
   requires a separately controlled review for the exact game, target,
   channel and installed files. Approval records and rights evidence stay
   outside the game and confer no runtime authority.
6. Release defaults to Standard in both authoring producers. Eligible Luau
   compiles at O0 with minimal diagnostics. Readable authored scripts or
   PreRun require explicit Source mode. No policy or compilation error may
   trigger a source fallback or a downgrade from Strict Commercial.
7. Standard binds its build to the trusted native export template in private
   staging. Only the running host reads this value as compiler-origin trust.
   Independently requested pins and publisher checks remain mandatory.
   A generic validator must never grant trust from installed package data.

## Changes requiring architecture review

Architecture review and usually an ADR are required before:

- changing identity width, scope, generation, or reuse semantics;
- moving authoritative ownership outside DataModel or bypassing the mutation gateway;
- introducing another runtime schema or policy registry;
- allowing post-freeze schema mutation;
- changing privilege assignment or capability enforcement boundaries;
- allowing renderer access to mutable runtime objects or storing GPU resources in Instances;
- exposing raw engine state across EditorHost;
- changing snapshot, journal, persistence, IPC, or network compatibility semantics;
- coupling authoritative journal sequence to a receiver or transport sequence;
- adding a process, VM, thread, transport, or host-authority boundary; or
- replacing bounded failure/backpressure with unbounded buffering or indefinite waits.
