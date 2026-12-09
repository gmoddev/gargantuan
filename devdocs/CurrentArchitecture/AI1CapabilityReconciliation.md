---
status: source-reconciliation
owner: engine-population
reviewed_on: 2026-12-04
base_revision: 6aa752a1470620ec50fed10d62a64916eb598747
---

> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `ea91eff8109ed1cabf969dfc3a4d595e5bb9416aa9393ccb0cf296f5ee5f879f`.


# AI Foundation 1 current-source reconciliation

## Source and evidence boundaries

AI Foundation 1 is isolated in `foundation/AI1-Population-20261204`, worktree
`[retained private locator]`. Its pinned base is
`6aa752a1470620ec50fed10d62a64916eb598747`, the November 30 Groundwork stabilization
promotion candidate. It does not track moving Rendering, Regional Execution, or
Studio worktrees. Their refs below were inspected read-only; no campaign was
merged, rewritten, or adopted merely because it was newer.

The original population proposal reviewed `eb2ce26ab` on an older 3L branch.
Its absence findings were valid only for that source. In particular, absent
gameplay persistence, absent SpatialRegion, absent collision leases, and blocked
3M are not current-base conclusions. Preserve that historical context rather
than rewriting it as if the original review examined today's base.

This ledger records source inspection and prior scoped evidence. It is not an
AI implementation test receipt, a new execution of the historical suites, or
qualification of the whole integrated base. Current-source tests and measured
population workloads must establish AI Foundation 1 behavior separately.

## Recovered capability inventory

| Boundary | Verified base evidence | AI integration consequence |
| --- | --- | --- |
| Character identity and movement | `Character`, `KinematicCharacter`, optional Player association; `Character:Move`, transient runtime transforms, neutral capsule movement; [Character architecture](CharacterRuntimeFoundation.md) | NPCs require no fake Player. Keep accepted physical pose on Character; logical record position is not another transform writer. Physical promotion/demotion remains AI Foundation 2 scope. |
| Replaceable locomotion | `assets/runtime/DefaultLocomotion.luau`, `DefaultNetworkLocomotion.luau`, CharacterControlService and Luau motion policy | Shipped defaults are policy, not mandatory native behavior. Do not add Humanoid, AICharacter, or a competing controller. |
| Spatial domains | Actual `SpatialRegion : WorldRoot` in `include/gargantuan/classes/SpatialRegion.hpp` and `assets/classes/SpatialRegion.luau`; [spatial movement admission](SpatialMovementAdmission.md) | A semantic gameplay zone is not a new physics domain. Initial AI fixture uses fully resident ordinary default space; no cross-domain movement/topology claim. |
| Spatial acceleration | `SpatialRegionIndex`, `SpatialRuntimeProjectionStore`, strong generation-safe space/cell values; [3K ownership](SpatialRuntimeProjectionFoundation3K.md) | Existing live-object indexing is derived from Instance authority. Do not fabricate ObjectIds for record-only individuals or let AI mutate replication's store. A population-local index must own typed population identities. |
| Physics queries | Public WorldRoot Raycast, SphereCast, CapsuleCast, BoxCast, GetPartsInSphere/Capsule/Box and MoveKinematicCapsule; [query contract](PhysicsQueryFoundation1.md), `tests/PhysicsBackendTests.cpp` | The old proposal's raycast-only inventory is stale here. These are bounded physical queries, not semantic population queries or proof that missing collision is empty. |
| Collision readiness | WorldRoot RequestCollisionArea and Script-run-owned observation handles; [admission contract](SpatialMovementAdmission.md) | Reuse exact observation identities/revisions for later physical readiness. A cached Ready result is not final movement admission. Foundation 1 logical movement asserts no collision traversal. |
| Worker jobs | `JobSystem`, deferred startup, groups, exception capture, explicit shutdown; `tests/FoundationTests.cpp` | Fixed worker capacity is available. Generic queue still expands geometrically; caller admission must bound submissions/completions. Do not introduce another worker runtime. |
| Tasks and lifecycle | ThreadEngine `CancelPendingTasks`, `RetireOwner`, `ShutdownRuntime`, owned queued argument references; `src/scripting/LibTask.cpp` | Task cancellation and teardown now exist. The old not-implemented statement is stale. No per-person coroutine is needed. |
| Script execution | `ExecutionBudget.cpp`, `GameplayResumeBudget`, `CallGameplay`, `ResumeGameplay`; [10B evidence](../Validation/Foundation10BDeveloperRuntime.md) | Existing configurable outer-entry VM deadline and nested-call rules remain authoritative. Use those paths for policies. A per-operation count or elapsed check between policies is cooperative service, not hard preemption of native calls. |
| Aggregate ready work | ThreadEngine Step drains ready scheduled tasks, then deferred work until empty; 65,536 queued-task admission cap | Owner cancellation improvements do not establish a frame-wide service cap. AI needs its own finite admitted due-work batch and cannot rely on that queue's count as a CPU guarantee. |
| Structured game data | Foundation 10 structured Remote values, buffers and bounded provider documents; reflection property schema remains separate | Extensible individual data need not create a new universal schema registry. Bound game-data bytes/shape and Lua/native batches separately. Do not automatically replicate hidden records. |
| Gameplay persistence | `DataStoreService`, `IPersistenceProvider`, memory/local SQLite/optional Node adapters; [provider architecture](GameplayPersistence.md), [Foundation 11 receipt](../Validation/Foundation11Persistence.md) | There is an existing persistence boundary. Do not add another provider/database. Durable record schemas and checkpoint consistency remain game-level work; Foundation 1 round trips cannot claim crash-safe population persistence. |
| Save slots and migration | `WorldSaveService`, catalog, compatibility/migration machinery and standalone selection; [standalone evidence](../Validation/StandaloneLifecycle.md) | World identity/profile lifetime already exists. Runtime population handles must not become saved individual IDs. Reuse future world save context rather than naming another independent save system. |
| Pause and session time | `SimulationTimeline.hpp`, RunService PauseGameplay/ResumeGameplay/IsGameplayPaused; standalone Player/Server/PlaySession clock holds | Advance population by admitted simulation delta, not elapsed host wall time. Pause/debugger holds park gameplay time; app/UI clock and provider deadlines remain separate. No offline progression or universal time-scaling contract is inferred. |
| Authoring | Frozen schemas, custom classes/extensions, Attributes/Tags, project persistence and native history | Authored population/template/zone configuration belongs to actual authored objects using normal history. Generated individuals are runtime records, not thousands of hierarchy children. |
| EditorHost | Revision-aware commands, stable DTO identities, bounded replies and runtime inspection | Non-Instance record selection requires explicit record identity and generation, not ObjectId imitation. Runtime inspection must remain separate from authored mutation. |

Source inventory is not blanket feature qualification. Schema, implementation,
tests and exact receipts must agree on the narrower boundary being changed.

## Qualification recovery and active candidates

| Campaign / frozen reference | Recovered evidence and retained limits | Foundation 1 dependency decision |
| --- | --- | --- |
| Gameplay 10B candidate `b960c091a`; independent review `2d7058014` | Base includes the integrated changes. The [10B receipt](../Validation/Foundation10BDeveloperRuntime.md) identifies runtime qualification source `0ea0b4a047c6fe1c6e78008604d82dd1de8a6a65`, Windows MSVC Release and Linux Clang sanitizer scopes. It explicitly excludes hostile-code isolation, total-frame budgets and memory quotas from the outer-entry deadline claim. | Reuse existing VM/security/structured-data boundaries. Do not claim a replacement or completed aggregate scheduler. |
| Foundation 11 source branch `c8aa46a0b`; integrated candidate `7184b9a90` | `7184b9a90` is an ancestor of this base. [Persistence qualification](../Validation/Foundation11Persistence.md) records source-scoped provider, cancellation, quota and platform evidence. Record-level CAS and UnknownOutcome are part of the contract; cross-record transactions and automatic retries are not. | Persistence compatibility can be established now. Complete checkpoint/crash qualification remains later. |
| 3L main merge `81fca069c`; 3M measured source `1cacc5ac200d209ef4a2c126e98127876b4273dd` | [3M receipt](../Validation/TrustedResidencyDemand3M.md) qualifies bounded trusted default-space demand over completed 3L core; physical/provider certification stays separately deferred. [Current streaming startup](TrustedResidencyStreamingReadiness3M.md) distinguishes subsequent shared-snapshot ownership from earlier measurements. | The old unconditional no-3M gate is historical. AI1 needs no streaming demand on its resident fixture; later AI demand must enter existing trusted owners. Do not infer ancestry solely from current branch names. |
| Advanced Physics source `e19ee0d69` / ordinary physics `6f84237a2` | Casts, overlaps, collision masks, body controls, constraints/motors and copied diagnostics are present. [Expansion inventory](../Validation/PhysicsFoundationExpansion20261107.json) itself labels some final-source qualification pending; [comparison contract](../Validation/PhysicsExpansionComparisonMatrix.md) is not a Jolt migration acceptance. | Reuse narrow queries and Character authority. Mechanical capability is unrelated to semantic zone geometry and cannot certify an AI workload. No solver adoption. |
| Standalone lifecycle integration | [Installed lifecycle receipt](../Validation/StandaloneLifecycle.md) identifies specific Windows/Linux distributions, holds, replacement, storage-full/uncertain-write handling and Studio isolation. It distinguishes 100 replacement observations from a memory plateau. | Bind population lifetime to its world/session, not outer app lifetime. Shutdown and replacement must invalidate all population work. |
| Studio Foundation 12 and Foundation 13 `694ccfb` | Separate Studio repository was inspected read-only. Foundation 13 starts from `048a7b3`; its ledger identifies installed Studio `240b7fcb85ed118d1da732b10b39befde514b370`, Engine `b054ecfbf377796e03556078b82a2aadab9717ee`, LUI `d02c32984cea56a59111863cfacca48e0bc405da`. It retains Foundation 12's exact source/pairing scopes. | Provide a bounded Engine record-query/mutation contract and a handoff to existing Explorer/Properties/selection/command owners. Do not edit their worktree or claim native Studio qualification from DTO tests. |
| Groundwork promotion `6aa752a14` (chosen base) | [Stabilization receipt](../Validation/GroundworkStabilization.md) retains focused native input, scroll, Terrain preparation and matched game observations. Loading hitches and unresolved visual findings remain; no broad foreground/GPU acceptance follows. | This base supplies integrated runtime/persistence/lifecycle APIs; AI workloads remain independent fully resident fixtures. |
| Regional Execution `1df958745` | Read-only `devdocs/Validation/IntegratedTerrainConvergence.md` at this exact ref retains failed stimuli Native82/83, unrelated-continuation reproduction and stricter composed acceptance. Actual107 remains Far0/9 FAIL; later edited travel/reopen are UNREACHED in that ledger. | Not an AI dependency. Borrow exact dependency-identity, revalidation and meaningful-wakeup lessons; do not adopt its moving implementation or repeat disconnected qualification. |
| Rendering 7B `9a55706e0` | Read-only `devdocs/Validation/RenderingFoundation7BQualification.md` records 38 native commands, scoped MSVC ASan index controls, balanced CPU comparisons, exact pixels and installed bitmap/protocol boundaries. Linear/ordinary defaults remain, and dynamic/all-visible adverse cases remain. | No renderer changes for AI1. Record count must be varied independently from live render/physics participants. Camera invisibility never owns semantic population fidelity. |
| Rendering 8 | No Rendering8/renderer-8 local head or corresponding qualification record was recovered during this inventory. No fetch or moving-worktree adoption was performed. | Status is unrecovered, not proved absent or unqualified globally. AI1 requires no Rendering 8 contract. Reconcile an exact supplied pin before any later dependency. |

## Studio handoff constraints

Foundation 13 retains the existing LUI application, project documents, command
catalog, EditorHost mutations, native history, Explorer and schema Properties.
Existing Instance selection is ordered live ObjectIds. It is not authorization
to push non-Instance records into that set.

The population handoff must name a population/world generation, durable
individual key, runtime handle generation and record revision. Page/filter
positions are not selection identity. Replies need finite record and byte caps,
query/record revision checks, and an explicit stale/restart outcome. Authored
template edits return through normal authored commands; runtime-record edits
must be explicitly authorized, expected-revision operations on the population
owner. Inspect-only projections cannot dirty the project. A Character link may
be displayed as a separate live ObjectId without changing individual identity.

No new Explorer, PropertyInspector or UI row owner is justified. Full native
Studio proof belongs to the Studio owner; an Engine-side bounded protocol proof
must be labeled as such. A 100,000-record page source cannot require a 100,000-row
snapshot, per-person Instances, or complete polling every frame.

## Architectural consequences

1. Use a narrow compact population facility, separate durable keys from scoped
   runtime handles, and leave game fields/behavior extensible. It is not an ECS
   migration, Instance replacement, or automatic replication source.
2. A population service allowance must bound admission, retained queue metadata,
   selection, callback batching, cancellation and cleanup. Current workers and
   tasks do not supply that aggregate guarantee on their own.
3. Scheduled deadlines use simulation time; elapsed service measurement uses a
   monotonic host clock. State exactly which delayed discrete work is retained,
   replaced, rejected, canceled or terminally failed.
4. Domain identity, cell address, gameplay-zone membership, exclusive simulation
   partition and content demand remain different concepts. Overlap cannot
   produce two authoritative simulations of one individual.
5. Current persistence and pause facilities remove false prerequisites from the
   old proposal; they do not remove the need for actual population lifecycle,
   restoration, pause, fairness and overload measurements.
6. Freeze exact dependency refs. Independent newer experiments remain evidence
   to assess, not permission to integrate moving campaign state.

## Verification performed for this reconciliation

Inspected the pinned tree's schemas, native scheduling/clock/storage sources,
relevant tests and qualification ledgers; inspected selected other refs with
`git show`/`git ls-tree` and the separate Studio ref read-only. No native test,
benchmark, installed Studio run, sanitizer run, remote fetch, branch merge or
release certification was performed by this documentation lane. Other lanes'
execution receipts must supply those claims at the final implementation source.
