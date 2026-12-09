---
status: accepted
owner: runtime
date: 2026-12-04
scope: AI Foundation 2A; execution qualification recorded separately
---

# AI2A: sparse physical embodiment of persistent individuals

## Decision and authority

`EmbodimentManager` composes one existing `PopulationRuntime` with the owning
DataModel. It is a Main-owned lifecycle projection, not a second population store,
object registry, physics controller, replication authority, or general ECS.
The individual survives body creation, failed preparation and body destruction.
Its existing activities, exclusive partition, fidelity, group, template identity
and opaque game bytes stay in PopulationRuntime. Fidelity and embodiment remain
independent. The manager never manufactures a Player.

The live body is an ordinary authored `KinematicCharacter` clone in the selected
Workspace. Existing Instance setters/hierarchy admission own construction and
destruction. Character motion continues through `Character:Move`; the manager
does not integrate velocity, teleport live bodies, call an alternative AI
controller, or bypass Character transform authority. The public boundary must
admit only the current live Server/Main owner with normal DataModel capabilities.
Native callers share that Main-only precondition. No worker receives a live graph.

## Sparse identity and state

Only explicit intent/embodiment demand allocates an entry. Neither construction
nor steady service visits dormant population slots. Entry capacity defaults to
1,024 and physical capacity to 512; admission fails explicitly when full. Entry
maps contain population scope/slot/generation and a monotonically allocated
nonzero embodiment epoch. Epoch exhaustion rejects admission. A live body also
carries its exact generation-safe ObjectId and shared Character reference. No
stale epoch or replaced population slot can control a successor body.
Sparse admission allocates both map nodes before replacing previous demand;
allocation failure rolls back the new node and retains the old indexes/intent.
Consumed epochs are never reused after failed allocation.

The states are `Abstract`, `Preparing`, `Embodied`, `Retiring`, and `Denied`.
Promotion captures the exact record revision and revalidates it before assembly.
An intervening record mutation cancels stale preparation with RevisionConflict.
Only successful complete assembly publishes the association into the existing
population row. Existing associations reject duplicate assembly. Per-manager
lookup prevents concurrent duplicate requests; the association check also rejects
another manager's already admitted body for the same row.

Physical-authority states include Preparing, Embodied and Retiring. The scripting
boundary refuses logical position writes in these states. Bounded service copies
the actual accepted Character position into the latest record revision while
preserving all other current fields. It changes no population activity claim.
Unchanged positions produce no revision. This native synchronization is the
physical-to-logical authority seam; game policy remains unable to overwrite the
body by moving its record.

## Bounded template and placement admission

The template must be a live, Archivable, authored KinematicCharacter in the same
DataModel, under inherited ReplicatedStorage service policy outside every WorldRoot,
with a descendant RootPart. Admission walks
at most 64 template nodes by default (configured maximum 128) and serializes
through the existing `InstanceSerialization::SerializeClone` /
`DeserializeClone` path. The resulting bytes are checked against a default
256 KiB limit (configured maximum 1 MiB). Unknown classes and script/remote
subtrees fail explicitly. Parts must be anchored and noncolliding: the capsule
is the movement collider; no second independently simulated body is introduced.
The clone root is non-Archivable and cannot be reused as an admitted authored
definition. Existing serialization includes a non-Archivable node while omitting
its descendants; this flag does not promise complete exclusion from an explicitly
serialized runtime graph. Authoring save uses the separate authoring DataModel.
Runtime population/body checkpoints are unsupported in this foundation.

Two template tiers are implemented. Simple Part/Folder composition needs no
external asset readiness. MeshPart additionally needs a resolved canonical CPU
mesh and optional material; Ready catalog dependencies are traversed under a
64-reference default cap (maximum 128). Animator is admitted only as a direct
child of a resolved skinned MeshPart with skeleton and skin influences.
Geometry-free Attachment/ProximityPrompt composition retains its existing
semantic owner; joint-bound prompts may request ordinary pose evaluation.
Tracks are runtime state and are started by ordinary game animation policy; cloning an
Animator does not preserve playing tracks or validate arbitrary clip attributes.
These checks prove CPU asset availability at assembly time. They do not prove
GPU upload, visible presentation, clip compatibility, or future asset lifetime.
Missing, importing, failed and unsupported resources deny promotion; no fallback
cube or fabricated ready state substitutes for a required asset.

Capsule dimensions are existing runtime-only fields, not saved/replicated schema
properties. Assembly captures validated dimensions, explicitly applies them to the
detached clone and uses the same captured geometry for both placement passes.
Callback changes are rejected before a subsequent query. Games reconstruct tuning
from their own saved configuration; this foundation changes no Character codec or
custom-dimension client prediction semantics.

The initial geometry scope is a resident Workspace containing ordinary Parts,
the empty built-in Terrain, supported Character/mesh/attachment composition and nonspatial
folders/scripts/camera. Nonempty/source-backed Terrain, nested world routes,
BlockGrid, collidable MeshPart and unknown providers fail WorldNotReady. The
bounded traversal defaults to 8,192 world nodes (maximum 16,384); exceeding it
fails rather than interpreting omitted geometry as empty space.

Placement sweeps the template's actual vertical capsule down through a bounded
ground tolerance (default 0.25 units, maximum 1). It requires an upward support
normal, limits the resulting displacement to that tolerance, and performs a
capsule clearance overlap. Failed or truncated physics queries deny admission.
A separate capsule-to-capsule occupancy check includes all resident supported
Characters discovered by that bounded traversal, including player/unmanaged
Characters whose noncolliding visual RootParts are absent from physics overlap.
There is no search for a distant spawn point or unrelated teleport.

Any failed detached clone or partial parenting attempt retains its provisional
graph until owned cleanup succeeds and leaves the individual without an admitted
body. A denied destruction remains explicit Retiring work. Physics/backend calls and
serialization remain finite, nonpreemptible operations inside cooperative service.
The encoded byte limit is checked after serialization; it is not a streaming
serializer or a hard transient-allocation/wall-clock limit.

## Demotion, cancellation and retirement

Game and policy use the same request API. Normal demotion refuses a pinned
interaction and applies the minimum residence interval (default 0.25 simulation
seconds). The body remains authoritative until actual retirement. Retirement
copies its last accepted pose into the existing record, resets controller facts/velocity,
destroys the Character graph, and clears the exact body association. If existing
native spatial ownership denies destruction, retirement remains Busy and retains
the association for a bounded later retry; it never exposes a live unassociated body.
Normal demotion preserves generic Direction/Destination intent as sparse abstract
demand. It executes no movement while abstract or retiring. Cancellation, forced
removal and owner shutdown clear intent. Game data and scheduled activities are
never reconstructed from a Character or discarded on demotion.

Cancel targets only the exact Preparing/Retiring epoch; cancellation of an
Embodied individual returns Busy and requires the demotion API. Removed-record
notification marks its sparse entry for bounded retirement. Service also detects
missing population rows and unexpected body destruction/reparenting using the
handle, ObjectId and owning Workspace. No old operation can reclaim a replacement
body. Lost bodies retain the last successfully synchronized logical position.

Shutdown closes admission immediately. Bounded Retire bypasses pause, clears
intents/pins and drains entries. The owner should retire embodiment before
stopping PopulationRuntime when surviving-row association cleanup is required;
an already stopped/removed population still allows live body destruction.
Normal shutdown drains before destroying the manager. Its capacity-bounded
destructor fallback prevents orphan bodies if exceptional teardown skipped the
normal cooperative drain; that fallback is not a frame-budget guarantee.

## Scheduling and inspection

Service defaults to 256 sparse-entry visits, eight transitions and a 1 ms
cooperative elapsed target. All cleanup consumes the same transition quota.
An epoch-ordered rotating cursor ensures bounded fair visits under overload;
there is no full-population catch-up, busy wait or worker dispatch. Elapsed time
is checked between entries, so one assembly/physics/destruction operation can
overrun the elapsed target. Paused service neither advances simulation time nor
executes transitions/synchronization. Retire remains available during pause.

Stop, Direction and Destination are generic intent values. Bounded active
inspection returns sparse entries, exact epochs, record revisions, Character
identity/reference and intent. A generation-bound exclusive epoch cursor rejects
membership changes with StaleEpoch; pages expose scanned count, including pending
and denied entries, so a caller cannot hide work behind sparse results. Abstract
intent admission is sparse and bounded, and stale conditional writes reject.
Inspection refreshes the current record revision without scanning other rows.
A missing record or destroyed/reparented body produces a failed copied view with
no Character reference/identity, even before the next service retires stored state.

Diagnostics report transition/service counts, actual assembly, placement,
synchronization and destruction wall-clock nanoseconds, maximum service sample,
simulation-time pending age and transition latency. MetadataBytes/
OwnedCapacityBytes are conservative explicit container/node accounting, not an
allocator heap census or total process/private/physics/render asset memory.
Assembly includes template serialization and clone/adoption; placement is a
separate stage. Normal demotion synchronization is charged to synchronization;
body reset/destruction is charged to destruction. End-to-end elapsed service is
reported separately. Qualification must keep these distinct from actual process
memory, engine-object count, animation cost and renderer/EngineStep measurements.

## Qualification and deferred scope

Independent review corrections remain part of the same candidate contract:

- Service pins the BindingState and a snapshot of owner shared pointers across
  hierarchy callbacks. New owners begin service on the next Engine turn.
- A provisional Candidate stays privately owned through attachment and cleanup.
  The current transition, epoch, record and actual body/placement are revalidated
  after callbacks; accepted cancellation/removal/shutdown cannot be overwritten.
- WorldRoot proves current accepted resident Part collision after its existing
  pending safe point. Native placement uses the existing controller's collidable
  and group semantics, plus exact support-body exclusion without excluding children.
  An overlap preflight handles known initial obstruction; the existing neutral
  capsule primitive supplies accepted contact correction before association.
- Definitions inherit existing ReplicatedStorage service policy and remain outside
  every WorldRoot. A plain DataModel Folder does not confer that policy and can
  make a Character a runtime networking candidate; it is not admitted as a definition.

These corrections do not change public Luau RaycastParams, Character movement,
replication roles or physics ownership. Execution closure is recorded separately.

This ADR describes the implementation contract, not a passing campaign verdict.
Native/Server execution, placement edge cases, pause/overload/churn, asset-backed
animation, persistent authoring round trips, scalability and owner integration
require their own retained evidence. Studio consumes this through its existing
bounded query/selection/property owners; generated persons never become fake
per-person authored Folders or fabricated ObjectIds. AI2B navigation, crowd
avoidance, arbitrary physical promotion, streamed-world readiness and renderer
presentation certification remain outside this slice.
