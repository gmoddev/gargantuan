# Current architecture

- [Baked exterior-height archives](ExteriorHeightArchives.md) defines the optional
  token-free derived map closure, current request reframing and versioned source
  sidecar; source checkpoint validation is explicitly separate from gameplay.

- [Source-backed preparation throughput](ProceduralThroughput.md) describes the
  isolated November 30 bounded cohort, exact preparation reuse, host publication
  safe point and opt-in diagnostics candidate; its validation scope is separate
  from source-residency correctness and released performance claims.

Start with the [source-verified Engine overview](../../docs/src/content/docs/developing/engine-architecture.mdx)
and [developer entry points](../../docs/src/content/docs/index.mdx). This directory
contains current contracts **and historical receipts**. The
[complete inventory](../DocumentationReconstruction/Inventory.json) classifies
each file; unverified legacy prose is not promoted by this directory name.

- [Trusted residency demand Foundation 3M](TrustedResidencyDemandFoundation3M.md)
  defines Engine-owned default-space policy, bounded resumable queries,
  deterministic priorities, revision-safe demand and its existing 3L integration.
  The [3M receipt](../Validation/TrustedResidencyDemand3M.md) records separate
  correctness and scale evidence; physical/provider certification stays separate.

- [Foundation3L core acceptance](../../tests/Foundation3LFinalAcceptance.md#current-core-contract--2026-10-20)
  records the2026-10-21 `POOLED_CORRECTNESS_V1` PASS on draftPR6, exact source
  and analyzer receipts, KI-006 CLOSED and core3L COMPLETE. Physical Local32,
  real-TLS Node32 and deployment/resource/performance certification remain
  deferred. Earlier3L reports below retain their original scoped verdicts.

- [Physical agent coordination ownership and migration](PhysicalAgentCoordination.md)
  records the pinned GantriaEngine library, local Gargantuan adapter, validation
  scope and preservation of installed physical-PC tooling.
- [Persistent input actions](InputActions.md) defines canonical schema-backed
  contexts/actions/bindings, one indexed native evaluator, the ActionMap facade,
  chord and cancellation semantics, local diagnostics, and qualification bounds.

- [Foundation 3L security closure](ContentAvailabilitySecurityClosure3L.md)
  preserves SEC-3L-001's raw-address lifetime ABA finding and records full-ObjectId
  package ownership, deterministic address-reuse regression, bounded metadata,
  affected validation and the focused security verdict.
- [Content Availability Foundation 3L.3 runtime work isolation](ContentAvailabilityFoundation3L_3.md)
  records compiled server/client phase attribution, the CPU fan-out and reliable
  delivery regressions, and the still-open non-starvation gate. Its
  [validation ledger](ContentAvailabilityFoundation3L_3Validation.md) distinguishes
  current checks from retained evidence and uncompleted acceptance criteria.
- [Content Availability Foundation 3L.2 final correctness](ContentAvailabilityFoundation3L_2Closure.md)
  separates corrected lifetime/client CPU defects from the remaining measured
  critical-service and healthy-baseline streaming degradation, with the expanded
  acceptance report and exact-source validation status.
- [Content Availability Foundation 3L.2 validation](ContentAvailabilityFoundation3L_2Validation.md)
  records bounded-memory and content-coupled peer-scale measurements, explicit
  gameplay/materialization blockers and the historical Foundation 3M gate at
  that checkpoint. The core closeout above supersedes that gate disposition.
- [Content Availability Foundation 3L](ContentAvailabilityFoundation3L.md)
  defines deterministic immutable package content units, provider-neutral local
  and private Node acquisition, bounded asynchronous residency, transactional
  authoritative admission, dependency-safe eviction, and the unchanged
  3K/3H/3E/3J authority chain.
- [Runtime Host Foundation 1](RuntimeHostFoundation1.md) separates the official
  packaged Player and dedicated Server composition roots while retaining one
  Engine, package model, GameSession, and ContentAvailability implementation.
- [Native coordinate precision profile](WorldCoordinates.md) documents explicit
  local and absolute position boundaries, native save and loopback versions,
  compatible defaults and qualification limits.
- [Spatial Runtime Projection Foundation 3K](SpatialRuntimeProjectionFoundation3K.md)
  defines the semantic Instance/projection/acceleration boundary, strong
  generation-safe spaces, explicit DefaultSpace compatibility, transactional
  projection transfer, and isolated per-space candidate queries.
- [Replication Foundation 3J](ReplicationFoundation3J.md) defines bounded
  dependency-safe structural transition work, deterministic peer fairness,
  critical bootstrap ordering, compact pending state, and exact
  scheduler-accepted materialization commit.
- [Replication Foundation 3I](ReplicationFoundation3I.md) defines immutable
  revisioned per-object structural publication templates, peer-specific
  materialization plans/reference patches, transactional invalidation, and the
  unchanged GRPL v1/reliable scheduler boundary.
- [Character / Replication Foundation 3H](CharacterReplicationFoundation3H.md)
  defines canonical derived SpatialCellAddress semantics, sparse bounded
  multi-region membership, large-object fallback, dirty-driven movement,
  conservative peer candidates, and the unchanged 3E policy boundary.
- [Character Networking Foundation 3G](CharacterNetworkingFoundation3G.md)
  defines bounded fair actual publication of replaceable Character state.
- [Character Networking Foundation 3F](CharacterNetworkingFoundation3F.md)
  defines peer-specific Character importance and desired cadence.
- [Character Networking Foundation 3E.1](CharacterNetworkingFoundation3E1.md)
  defines one-shot transactional GameSession ownership, scoped runtime callback
  leases, peer/session failure atomicity, reliable scheduler commit rules,
  per-request action results, complete root-motion intervals, 64-bit
  materialization epochs, and loopback-only DevelopmentLocal defaults.
- [Character / Replication Foundation 3E](CharacterReplicationFoundation3E.md)
  defines server-owned peer relevance, the bounded replaceable spatial grid,
  dependency closure, stable remote Player/Character-shell semantics,
  structural enter/leave/reentry, and the shared GCHR materialization lifetime.
- [Character Networking Foundation 3D](CharacterNetworkingFoundation3D.md)
  defines the packaged client/server game-session owner, accepted-peer and
  trusted LocalPlayer bootstrap, authoritative Player/Character control
  lifetime, replaceable Luau movement/action policy, and GSES/GCHR boundary.
- [Animation Foundation 1](AnimationFoundation1.md) defines canonical glTF
  skeleton/clip assets, asset-owned Bones, schema-backed Animator plus
  runtime-only tracks, deterministic blending, CPU skinning, renderer-neutral
  pose publication, packaging/headless behavior, limits, and benchmarks.
- [Animation Foundation 2B semantic anchors](AnimationFoundation2SemanticAnchors.md)
  defines canonical Attachment joint paths, renderer-independent animated
  world transforms, bind/static fallback, indexed transient updates, shared
  Sound/Interaction consumption, package/headless behavior, and scaling bounds.
- [Standalone Packaging Foundation 1](StandalonePackagingFoundation1.md) defines
  ProjectId, immutable GamePayload capture, the canonical RuntimeDistribution,
  strict hashed directory packages, GargantuanPlayer, CLI/EditorHost workflows,
  atomic replacement, and current Windows validation scope.
- [Player runtime](PlayerRuntime.md) defines semantic gameplay input,
  Players/LocalPlayer and character lifetimes, the bounded kinematic query,
  engine-shipped Luau defaults, and custom-controller replacement path.
- [Script security](ScriptSecurity.md) defines enforceable execution domains
  and explicit native-boundary capabilities.
- [Runtime schema](RuntimeSchema.md) defines stable native schema identity, the
  canonical class/member registry, compatibility reflection views, and current
  validation rules.
- [Render extraction](RenderExtraction.md) defines the immutable frame snapshot,
  runtime/editor extraction timing, picking identity, and renderer-owned
  primitive resources.
- [Renderer Foundation 2C](RendererFoundation2C.md) records the two-hardware
  deformable/GUI evaluation, final SDL GPU selection, and GUI start contract.
- [Editor Viewport Presentation Foundation 2](EditorViewportPresentation2.md)
  defines continuous latest-frame production, bounded shared-memory transport,
  generation-safe Edit/Play presentation, and explicit capture fallback.
- [GUI Foundation 1](GuiFoundation1.md) defines the retained screen-space object
  model, deterministic committed layout, text/image resources, routed input,
  accessibility projection, renderer publication, limits, and benchmark.
- [GUI Foundation 2](GuiFoundation2.md) defines epoch-based incremental
  invalidation, sibling stacking contexts, retained display spans, scrolling,
  editable text/IME state, and the measured Foundation 2 performance contract.
- [Asset Foundation 1](AssetFoundation1.md) defines the single public
  `AssetService`, strict stable references, content-addressed image/mesh/font
  artifacts, bounded import/cache behavior, GUI/render residency, persistence,
  Play cloning, and Studio/EditorHost commands.
- [Asset 2B and Geometry 1A decisions](AssetCollisionGeometryDecisions.md) define
  canonical collision ownership, persistent MeshPart policy, offline solid
  compilation and atomic Mesh/Collision publication. The
  [collision](AssetCollisionFoundation2B.md) and
  [compiler](SolidGeometryFoundation1A.md) contracts provide formats, APIs and
  bounds; the [campaign report](../Validation/AssetGeometryCampaignValidation.md)
  records exact-source qualification and remaining limitations.
- [Physics backend](PhysicsBackend.md) defines neutral rigid-body semantics,
  generation-safe physics identity, safe-point updates, and Box3D confinement.
- [Soft-body Physics Foundation 2](SoftBodyPhysicsFoundation2.md) defines the
  bounded independent-body job boundary, deterministic merge/backpressure,
  deformable collider broadphase, improved primitive contacts, rotation-aware
  rubber/volume behavior, and two-machine evidence. [Foundation 1](SoftBodyPhysicsFoundation.md)
  remains the semantic and renderer-integration baseline.
- [Instance attributes](InstanceAttributes.md) defines bounded dynamic state,
  authority, persistence, journal, replication, and Studio contracts.
- [Instance tags](InstanceTags.md) defines scoped indexed membership,
  lifecycle cleanup, deterministic queries, and state-transfer contracts.
- [Attributes + Tags evaluation](AttributesTagsEvaluation.md) records the
  end-to-end decision gate, representative profiles, fixes, and accepted follow-up.
- [Protocol input hardening](ProtocolInputHardening.md) defines the implemented
  bounds, same-scope reference checks, host-owned command origin, atomic batch
  preflight, and notification safe points beneath future networking.
- [Networking foundation validation](NetworkingFoundationValidation.md) maps and
  adversarially revalidates the identity, lifecycle, bounds, sequencing,
  accounting, simulator, and scheduler contracts before a real transport.
- [Real game transport](RealGameTransport.md) defines the optional pinned
  GameNetworkingSockets adapter, handle isolation, lifecycle mapping, private
  compatibility envelope, limits, polling, statistics, and authority boundary.
- [Bounded Luau remotes](LuauRemotes.md) defines schema-backed application
  events and requests, the binary protocol, visibility/deadline/resource
  policy, Luau coroutine boundary, and simulator/GNS verification.
- [SourceMount and FileLink compatibility](SourceMount.md) defines the canonical
  project-root ownership, backend boundary, confinement policy, import limits,
  and transactional replacement lifecycle.
- [Continuous native build and test contract](ContinuousIntegration.md) defines
  the Windows x64 toolchain, fresh-checkout bootstrap, headless CTest gate, and
  explicit CI exclusions.

See [Runtime foundation](./FoundationRuntime.md) for the implemented ownership,
ObjectId, JobSystem, execution-domain, reflection-schema, and committed-change
contracts introduced after the architecture audit.

See [Snapshot baseline](./SnapshotBaseline.md) and
[loopback replication](./LoopbackReplication.md) for the implemented versioned
identity/value formats, snapshot cursor transition, wire journal, and separate
in-process receiver.

See [EditorHost v0](./EditorHostProtocol.md) for the implemented process boundary
between the public MPL-2.0 engine and independently authored Studio clients.

See [Editor viewport capture and picking](./EditorViewport.md) for the explicit
screenshot fallback, camera commands, ObjectId picking, and the Luau Studio UI
service boundary.

See [minimal local Play](./PlaySession.md) for the EditorHost-owned isolated runtime
graph, exact lifecycle identity, diagnostics/input boundary, and teardown contract.

## Scope and headline

The normal runtime is one C++23 executable. It owns an SDL window/GPU device (or
a no-op headless renderer), one DataModel, one Luau VM, one Box3D world, and a
single-threaded frame loop. EditorHost normally owns only its authoring DataModel;
during explicit local Play it additionally owns one separately deserialized runtime
DataModel/VM/Engine until Stop. See `CMakeLists.txt`, `src/Main.cpp`,
`src/Engine.cpp`, and `src/editor/PlaySession.cpp`.

```mermaid
flowchart TD
    CLI["gargantuan CLI"] --> Target{"--project / --script / --instance"}
    Target --> Loader["Project or source loader"]
    Loader --> DataModel["DataModel / service tree"]
    DataModel --> Engine["Engine coordinator"]
    Engine --> Input["SDL events + UserInputService + ActionMap"]
	Engine --> GUI["GuiRuntime layout, input, accessibility, and UI publication"]
    Engine --> Physics["WorldRoot + Box3D + sibling XPBD deformables"]
    Engine --> Render["SDL GPU renderer"]
    Engine --> Script["ScriptEngine + one Luau VM"]
    Script --> Tasks["ThreadEngine task queues"]
    Script --> Signals["Native/Luau Signals"]
    DataModel --> ProjectFilesystem["BaseFilesystem + canonical project root"]
    ProjectFilesystem --> SourceMount["bounded root-confined SourceMount"]
    SourceMount --> FileLink["FileLink compatibility import"]
	SourceMount --> Assets["AssetService importer registry"]
	Assets --> GUI
	Assets --> Render
    FileLink --> Script
```

## Application lifecycle

The [development CLI](../../src/Main.cpp) selects a project, standalone
script or Instance file. EditorHost uses a separate entry path. The game
loop uses SDL events and a headless renderer with `--headless`, or SDL
video and an SDL renderer for graphical play.

1. Load the DataModel. [Engine](../../src/Engine.cpp) obtains the services
   and the project's [SourceMount](SourceMount.md) when available.
2. Subscribe to additions and removals before activating the initial
   descendants. Synchronize initial FileLinks after the walk so imported
   Scripts enter through the same live subscription as later additions.
3. Poll events while `ProcessService.Alive` is true. Route normalized input
   through UserInputService and GUI before gameplay actions and camera.
   [Frame order](FoundationRuntime.md#frame-ownership-and-order) places
   simulation signals and `PreRender` before draw. The [scheduler](ScriptSecurity.md#scheduler-turn)
   runs after draw and carries excess ready tasks across turns.
4. Stop script dispatch and release runtime services before retiring the
   renderer and Workspace. The host retains the borrowed renderer until
   Engine destruction.

EditorHost tracks the [Play session](../../include/gargantuan/editor/PlaySession.hpp)
lifecycle separately from a [root Script debug pause](../../src/editor/EditorPlayCommands.cpp).
A paused root suspends ordinary scheduler dispatch until it resumes or
the session ends.

## Runtime object topology

```mermaid
classDiagram
    Instance <|-- ServiceProvider
    ServiceProvider <|-- DataModel
    Instance <|-- WorldRoot
    WorldRoot <|-- Workspace
    Instance <|-- BasePart
    BasePart <|-- Part
    Instance <|-- LuaSourceContainer
    LuaSourceContainer <|-- Script
    LuaSourceContainer <|-- ModuleScript
    Instance <|-- FileLink
    Instance <|-- GuiBase
    GuiBase <|-- GuiBase2d
    GuiBase2d <|-- GuiObject
    GuiObject <|-- Frame
	GuiObject <|-- TextLabel
	TextLabel <|-- TextButton
	TextLabel <|-- TextBox
	GuiObject <|-- ImageLabel
	Frame <|-- ScrollingFrame
	GuiBase2d <|-- LayerCollector
	LayerCollector <|-- ScreenGui
    DataModel o-- Instance : Children
    Instance o-- Signal : Events
    WorldRoot o-- BasePart : Rigid physics registry
    WorldRoot o-- DeformableBody : Soft-body registry
```

`DataModel` inherits `ServiceProvider`. Built-in service classes and their public
API are supplied by the generated Luau schema, while the DataModel's canonical
registration map owns lazy singleton construction and scope. Direct registered
service members and `GetService` share that path; `FindService` only observes an
already-live canonical singleton. The present DataModel registers
`ActionMap`, `AssetService`, `Players`, `ProcessService`, `RunService`, `Tags`,
`UserInputService`, `CharacterControlService`, and `Workspace`.
`Workspace` creates a current Camera. A `ReplicatedStorage` class/source scaffold
exists but is not registered. Basic reliable client replication, the production
scheduler, and bounded Luau application remotes now exist as networking
subsystem components. `GargantuanPlayer --connect` and
`GargantuanServer --bind` compose them through the same production
`GameSession`, including authoritative Players and Character control. Engine
depends on neither process host. External account authentication, discovery,
matchmaking, and spatial interest remain deferred. The deterministic simulator
and optional real GNS adapter exercise the same coordinator.

## Frame execution model

```mermaid
sequenceDiagram
    participant Main
    participant SDL
    participant Input as UserInputService
    participant Actions as ActionMap
	participant GUI as GuiRuntime
    participant Run as RunService signals
    participant Physics as WorldRoot
    participant Camera
    participant Renderer
    participant Luau as ScriptEngine

    Main->>SDL: Poll all events
    SDL->>Input: Update physical state
	Input->>GUI: Route against committed layout
	GUI->>Actions: Continue only when GUI does not consume
    Actions->>Camera: Continue only when unconsumed
    Main->>Run: PreSimulation(delta)
    Main->>Physics: StepPhysics(delta)
    Main->>Camera: Step(delta)
    Main->>Run: PostSimulation(delta)
    Main->>Run: PreRender(delta)
	Main->>GUI: Reconcile and publish UI
    Main->>Renderer: Publish and draw world + UI
    Main->>Luau: Step tasks and Scripts
```

Everything shown except bounded asset decode and independent soft-body jobs
executes on the main thread. `AssetService` owns two `JobSystem` workers for
decode/validation, then commits on the authoritative caller domain; its current
EditorHost request waits synchronously for that bounded worker result. There is
no render thread, async I/O worker, or deterministic simulation lane. When the optional real transport is enabled,
GNS may run its internal service thread; Gargantuan observes its callbacks only
during explicit transport polling.

## Current service set

| Service | Present behavior | Reality check |
|---|---|---|
| `Workspace` | Owns current Camera, neutral rigid physics, the bounded kinematic capsule query, and sibling cloth/rubber deformable physics. | No streaming, broad raycast/overlap API, terrain, soft/self collision, or networked deformation. |
| `RunService` | Signal container used by `Engine`. | `src/services/RunService.cpp` is empty; semantics are hard-coded in the frame loop. |
| `UserInputService` | Owns physical key/button state, pointer delta, focus reset, and mouse/text-input host synchronization, then feeds the retained GUI router. | SDL touch and preedit/committed-text adaptation feed GUI Foundation 2; gamepad publication, candidate UI, complete bidi editing, and physical mobile validation remain incomplete. |
| `ActionMap` | Maps bounded keyboard, mouse-button, and pointer-delta bindings to semantic action state. | Default gamepad bindings and a persisted remapping UI are deferred. |
| `AssetService` | Owns strict stable image/mesh/font references, versioned content-addressed artifacts, bounded import/cache state, runtime resolution, and renderer-neutral residency changes. | Explicit reimport exists; watching, LRU/pins, glTF/materials/audio, packaging, and a full asset browser are deferred. |
| `Players` | Owns one local runtime Player, character relation, and replaceable engine-shipped Luau defaults. | Final server/client membership, transport association, and replication are deferred. |
| `ProcessService` | Controls process lifetime and stdout/stderr. | Process operations require explicit `ProcessControl`; ordinary player runtime scripts are not granted it. |
| `ReplicatedStorage` | Class/source scaffold only. | Not registered in `DataModel`; the name promises replication that does not exist. |
| `TweenService` | Native property playback on the existing Engine phase. | Registered service; see [TweenRuntime.md](TweenRuntime.md) for eligibility, ownership, conflicts and qualification. |

## Architectural characteristics

- **One process, one world, one VM.** There is no client/server separation.
- **Inheritance plus generated reflection.** Luau files in `assets/classes` and
  `assets/services` are executable build metadata consumed by
  `tools/classgen.luau`; generated headers are expected under
  `include/gargantuan/**/generated` but are not committed.
- **Shared ownership downward, raw ownership upward.** Parents own children with
  `shared_ptr`; children store raw `ParentPointer` (`include/gargantuan/classes/Instance.hpp:19-24`).
- **Synchronous events.** Signals resume callbacks immediately; tasks and Scripts
  share the same VM and host thread.
- **Bounded subsystem coupling.** `Engine` knows concrete services. Rigid physics
  publishes post-step transforms through the authoritative setter path, while
  deformables publish engine-owned position/topology values through the immutable
  render-publication path. Box3D and XPBD mechanics remain behind the documented
  [physics backend](PhysicsBackend.md) and
  [soft-body](SoftBodyPhysicsFoundation.md) boundaries.
- **Project filesystem and source policy are separate layers.** `BaseFilesystem`
  is the engine backend. FileLink source access is confined by one canonical,
  bounded `SourceMount`; project trust prompts and a capability-oriented asset
  layer remain deferred.

## Readiness conclusion

Do not begin a feature-rich Studio on this architecture. A minimal editor shell
may be used as a test client only after Phase 1 contracts exist. Serious Studio
work requires stable object IDs, safe hierarchy transactions, schema-backed
serialization, undoable commands, project trust policy, deterministic change
notifications, a functioning GUI, an asset resolver, and separate edit/play
worlds. These gates are defined in
[`FutureArchitecture/GuiAndStudio.md`](../FutureArchitecture/GuiAndStudio.md).
