---
status: current
owner: repository
last_verified: 2026-08-14
---

# Gargantuan architecture documentation

This index classifies Gargantuan's engineering documentation and routes readers
to the smallest relevant set. It establishes documentation authority; it is not
a complete description of every subsystem.

The [developer entry point](../src/content/docs/index.mdx),
[Engine overview](../src/content/docs/developing/engine-architecture.mdx) and
[complete inventory](../../devdocs/DocumentationReconstruction/Inventory.json)
target integrated Engine `b5df1e7b1b80da27158ea794626f90a8ebd8a6d2`.
[Reconciliation](../../devdocs/DocumentationReconstruction/AccuracyReport.md)
records integrated Renderer 3–5/Runtime 6, merged Studio and separate Node
source identities, with the original qualification limits preserved.

## Documentation authority

### Current architecture

Current architecture documents describe implementation that has been verified
against reachable code and tests. They contain no unmarked aspirations. When a
current document mentions deferred work, that section is explicitly
non-normative.

### Invariants

Invariant documents define properties that changes must preserve regardless of
implementation. Tests should enforce them where practical. A change that intends
to violate an invariant requires architecture review and usually an ADR.

### Architecture decision records

ADRs explain why a consequential architecture decision was accepted. They are
append-only history: later decisions supersede earlier ADRs rather than rewriting
them. An accepted ADR may lead implementation, so it is not evidence that every
described facility already exists.

The Foundation 3L [D01 pooled service-curve decision](../adr/D01-pooled-service-curve.md)
starts the canonical `docs/adr/` series. Its historical F1 amendment governed finite
accepted-grant drain capacity and supersedes D01's earlier cross-grant
deficit and the short-window POOLED_SERVICE health/qualification models.
The [D02 product-contract review](../adr/D02-pooled-service-product-contract-review.md)
preserves the reviewed proposal and its deterministic capacity failures.
The accepted [D03 hybrid service and permit ownership decision](../adr/D03-hybrid-pooled-service-and-permit-ownership.md)
is the current D01 amendment. Its final `POOLED_CORRECTNESS_V1` revision keeps
exact ownership, native-positive attribution, FIFO, bounded resources,
algorithmic fairness and causal recovery mandatory. Elapsed service, gameplay,
turnover and recovery targets remain measured nonfatal diagnostics. Funding is
separate from delivered capacity. Core correctness qualification and deferred
physical/provider certification have separate acceptance scopes; historical
failures retain their original contracts and verdicts.
Other documents explicitly
labeled accepted design direction, including the game networking architecture,
retain ADR-like authority until migrated into that series.

### Protocol specifications

Protocol documents define exact versions, fields, limits, ordering, malformed
input behavior, and compatibility rules. Product motivation belongs in an ADR or
architecture document instead. Existing EditorHost, snapshot, and journal
documents are interim protocol sources until moved into `docs/protocols/`.

### Roadmaps and proposals

Roadmaps, future architecture, research, and proposals describe work that may
change. They do not define current engine behavior. An implementation task must
not treat an example interface from a proposal as an accepted public contract
unless an ADR or current document says so.

### Historical evidence

Audits and deprecated documents describe a particular revision or an obsolete
design. They remain useful for provenance and risk discovery, but never override
verified current architecture. The original `devdocs` audit is anchored to
commit `e4fca3575cc84c0d5fa4a946b88bf528aac2223b` from August 12, 2026.

## Conflict handling

Use this evidence order when sources agree:

1. tests and mechanically enforced invariants;
2. verified current architecture and invariant documents;
3. accepted ADRs;
4. versioned protocol specifications within their protocol scope;
5. source implementation evidence;
6. roadmaps, proposals, and research; and
7. historical audits.

This is not permission to ignore a conflict. Source and tests may reveal stale
documentation, while an ADR may reveal that current source is transitional or
violates an accepted boundary. Identify discrepancies explicitly and resolve
them in scope rather than silently selecting one source.

## Subsystem ownership map

| Subsystem | Owns | Must not own |
| --- | --- | --- |
| DataModel | Live object graph, services, hierarchy, identity scope | GPU resources, Studio UI state, transport policy |
| Runtime schema | Stable class/member identity, reflection metadata, persistence/replication/editing policy | Live Instance state, implicit privilege |
| Mutation | Validated authoritative commands and committed changes | Network transport, Studio projections, rendering |
| Change journal | Ordered committed authoritative history per scope | Peer relevance, packet ordering, transport acknowledgement |
| Persistence | Versioned bounded project state and schema-aware references | Pointer identity, runtime-only GPU/native handles |
| Replication | State projection and transfer to a receiver or peer | Authoritative gameplay decisions, direct unvalidated mutation |
| Scripting | Luau VMs, execution contexts, native bindings, scheduling | Ambient host authority not explicitly granted |
| Rendering | Immutable extracted render state, renderer-owned GPU resources | DataModel traversal or mutation, retained Instance pointers |
| Physics | Neutral rigid and deformable semantics, safe-point updates, backend identities, owned step results and events | Backend-native handles or writable solver storage outside its adapter |
| EditorHost | Versioned editor-facing engine boundary, commands, snapshots, journals, viewport transport | First-party Studio UX state, private engine pointer exposure |
| Studio | Editor UX and non-authoritative document projections | Authoritative DataModel state, raw engine/GPU ownership |
| Game networking | Connection, scheduling, delivery, remotes, peer-specific replication intent | Authoritative source history or platform-service policy |
| Hosted node | Discovery, authentication, matchmaking, persistence and platform services | Per-frame authoritative simulation state |

## Current architecture routing

- [Native reactive state](../../devdocs/CurrentArchitecture/ReactiveRuntime.md)
  defines VM-local graph ownership, tracking, native property sources/bindings,
  declarative Instances, deferred effects and scope retirement.
  [Creator API](../src/content/docs/developing/reactive-state.mdx) and
  [subsystem assumptions](reactive/Assumptions.md) retain the RX1/RX2/RX3/RX4 boundaries.

- [Rendering Foundation 12 composed renderer and static quality recipes](../../devdocs/CurrentArchitecture/RenderingFoundation12.md)
  records isolated consolidation, settings authority, opt-in dispositions and
  exact gameplay/resource/viewport qualification boundaries.

- [Rendering Foundation 6 implementation candidate](../../devdocs/CurrentArchitecture/RenderingFoundation6.md)
- [Rendering Foundation 7 execution](../../devdocs/CurrentArchitecture/RenderingFoundation7.md)
- [Rendering Foundation 7B dynamic execution and Edit admission](../../devdocs/CurrentArchitecture/RenderingFoundation7B.md)
- [Rendering Foundation 8 prepared resources](../../devdocs/CurrentArchitecture/RenderingFoundation8Resources.md)
  records optional effects, local quality and isolated integration boundaries;
  source implementation is distinct from final physical qualification.

- [Optional creator platform candidate](../../devdocs/CurrentArchitecture/CreatorPlatformProvider.md)
  records real SDK-backed lobby/content operations and trusted session admission boundaries.

- [Native player settings candidate](../../devdocs/CurrentArchitecture/NativePlayerSettings.md)
  records host-owned display/pacing/audio configuration and explicit qualification limits.

- [Terrain Foundation 1 development implementation](../../devdocs/CurrentArchitecture/TerrainFoundation1.md)
  describes world-owned terrain, private active metadata, and development
  qualification boundaries. [Terrain ownership decision](../adr/TerrainFoundation1.md).

- [Source-backed Terrain foundation](../../devdocs/CurrentArchitecture/SourceBackedTerrain.md)
  separates logical authored/procedural sources from resident resources in the
  isolated offline candidate; qualification and unsupported integration axes are
  explicit. [Source ownership decision](../adr/SourceBackedSpatialResidency.md).

- [Cross-foundation package spatial integration](../../devdocs/CurrentArchitecture/CrossFoundationPackageSpatialIntegration.md)
  records the accepted producer/consumer composition being implemented and
  qualified; its dependency ledger preserves exact geometry/streaming sources.

- [Trusted residency demand Foundation 3M](../../devdocs/CurrentArchitecture/TrustedResidencyDemandFoundation3M.md)
  documents bounded default-space policy layered over the existing 3L lifecycle;
  qualification scope is stated separately from physical/provider certification.
- [Trusted residency streaming readiness 3M](../../devdocs/CurrentArchitecture/TrustedResidencyStreamingReadiness3M.md)
  documents exact shared-manifest startup, detached metadata compatibility and
  bounded Engine/EditorHost diagnostics. KI-3M-001 remains open.

The following documents describe recently implemented, source-verified slices:

- [AI2A persistent-individual embodiment candidate](../../devdocs/CurrentArchitecture/AI2AEmbodiment.md)
  records sparse body lifecycle, collision-authoritative movement and replaceable
  Luau policy; qualification remains separately scoped in its acceptance ledger.
- [AI2A Population API](../../devdocs/CurrentArchitecture/AI2ALuauAPI.md) and
  [existing-owner Studio handoff](../../devdocs/CurrentArchitecture/AI2AStudioHandoff.md).
- [AI2B resident navigation](../../devdocs/CurrentArchitecture/AI2BNavigation.md),
  [API](../../devdocs/CurrentArchitecture/AI2BLuauAPI.md),
  [decision](../adr/AI2B-resident-navigation.md),
  [qualification ledger](../../devdocs/Validation/AI2BQualification.md) and
  [existing-owner Studio extension](../../devdocs/CurrentArchitecture/AI2BStudioHandoff.md).
- [AI2C bounded route demand](../../devdocs/CurrentArchitecture/AI2CRouteDemand.md),
  [API](../../devdocs/CurrentArchitecture/AI2CLuauAPI.md),
  [decision](../adr/AI2C-route-demand.md),
  [qualification](../../devdocs/Validation/AI2CQualification.md) and
  [existing-owner Studio handoff](../../devdocs/CurrentArchitecture/AI2CStudioHandoff.md).
- [AI2D targeted navigation reads](../../devdocs/CurrentArchitecture/AI2DNavigationReads.md)
  with [API](../../devdocs/CurrentArchitecture/AI2DLuauAPI.md),
  [qualification](../../devdocs/Validation/AI2DQualification.md)
  and [decision](../adr/AI2D-navigation-reads.md) retain current-value validation and
  separate execution qualification from source implementation.

- [Runtime schema](../src/content/docs/developing/runtime-schema.mdx)
- [Concrete-class property default foundation](../../devdocs/CurrentArchitecture/ConcreteClassPropertyDefaults.md)
- [Render extraction](../src/content/docs/developing/render-extraction.mdx)
- [Renderer Foundation 5](../../devdocs/CurrentArchitecture/RendererFoundation5.md)
  records qualified experimental spatial lighting, shadows, HDR/residency and
  workload-specific instancing, with separate physical and hosted evidence.
- [Platform and input boundary](../../devdocs/CurrentArchitecture/PlatformInputBoundary.md)
- [Player runtime](../../devdocs/CurrentArchitecture/PlayerRuntime.md)
- [Persistent input actions](../../devdocs/CurrentArchitecture/InputActions.md)
- [Entitlement service](../../devdocs/CurrentArchitecture/EntitlementService.md)
- [Backend Provider Integration Foundation 1](../../devdocs/CurrentArchitecture/BackendProviderIntegration1.md)
- [Foundation 11 gameplay persistence](../../devdocs/CurrentArchitecture/GameplayPersistence.md)
- [Renderer backend boundary](../../devdocs/CurrentArchitecture/RendererBackendBoundary.md)
- [Renderer Foundation 2 accepted architecture](../../devdocs/CurrentArchitecture/RendererFoundation2.md)
- [Renderer Foundation 2C final backend decision](../../devdocs/CurrentArchitecture/RendererFoundation2C.md)
- [Renderer Foundation 3 experiment and qualification](../../devdocs/CurrentArchitecture/RendererFoundation3.md)
- [Physics backend](../../devdocs/CurrentArchitecture/PhysicsBackend.md)
- [Water surfaces, sampling and rendering](../../devdocs/CurrentArchitecture/WaterSurface.md)
- [Distributed box buoyancy](../../devdocs/CurrentArchitecture/FluidForcesFoundation.md)
- [Asset collision and solid compiler decisions](../../devdocs/CurrentArchitecture/AssetCollisionGeometryDecisions.md)
- [Canonical mesh collision](../../devdocs/CurrentArchitecture/AssetCollisionFoundation2B.md)
- [Headless solid geometry compiler](../../devdocs/CurrentArchitecture/SolidGeometryFoundation1A.md)
- [Soft-body Physics Foundation 2](../../devdocs/CurrentArchitecture/SoftBodyPhysicsFoundation2.md)
- [Soft-body Physics Foundation 1](../../devdocs/CurrentArchitecture/SoftBodyPhysicsFoundation.md)
- [Instance attributes](../src/content/docs/developing/instance-attributes.mdx)
- [Instance tags](../src/content/docs/developing/instance-tags.mdx)
- [EditorHost and Studio boundary](../src/content/docs/developing/editor-host.mdx)
- [Durable Script document bindings](../../devdocs/CurrentArchitecture/ScriptDocumentBindings.md)
- [Runtime foundation](../../devdocs/CurrentArchitecture/FoundationRuntime.md)
- [Mutation gateway](../../devdocs/CurrentArchitecture/MutationGateway.md)
- [Authoritative reset-to-default](../../devdocs/CurrentArchitecture/AuthoritativePropertyResetToDefault.md)
- [Snapshot baseline](../../devdocs/CurrentArchitecture/SnapshotBaseline.md)
- [Loopback replication](../../devdocs/CurrentArchitecture/LoopbackReplication.md)
- [Networking contracts](../../devdocs/CurrentArchitecture/NetworkingContracts.md)
- [Deterministic simulated transport](../../devdocs/CurrentArchitecture/SimulatedTransport.md)
- [Network scheduler contract](../../devdocs/CurrentArchitecture/NetworkSchedulerContract.md)
- [Networking foundation validation](../../devdocs/CurrentArchitecture/NetworkingFoundationValidation.md)
- [Real game transport](../../devdocs/CurrentArchitecture/RealGameTransport.md)
- [Character networking foundation](../../devdocs/CurrentArchitecture/CharacterNetworkingFoundation.md)
- [Character networking foundation 3G](../../devdocs/CurrentArchitecture/CharacterNetworkingFoundation3G.md)
- [Character / replication foundation 3H](../../devdocs/CurrentArchitecture/CharacterReplicationFoundation3H.md)
- [Replication foundation 3I](../../devdocs/CurrentArchitecture/ReplicationFoundation3I.md)
- [Replication foundation 3J](../../devdocs/CurrentArchitecture/ReplicationFoundation3J.md)
- [Serialization codec boundary](../../devdocs/CurrentArchitecture/SerializationCodecBoundary.md)
- [GAS v1 binary specification](../protocols/GAS-v1.md)
- [GAS authoring and package input](../protocols/GAS-Authoring-v1.md)
- [GAS Foundation 1 inventory](GASFoundationInventory.md)
- [GAS Foundation 1 qualification](../../devdocs/Validation/GASFoundation1.md)
- [GAS and Gameplay 7 integration and Studio handoff](../../devdocs/Validation/GasGameplayIntegration.md)
- [Engine Foundation 8 capability inventory and scope](EngineFoundation8Inventory.md)
- [Foundation 9 runtime presentation and creator integration](Foundation9Presentation.md)
- [Protected GAS export proposal](../adr/GAS-Protected-Exports.md)
- [Runtime Distribution Foundation 1 candidate](../adr/Runtime-Distribution-1.md)
- [Runtime distribution format 4](../protocols/Runtime-Distribution-Package-v4.md)
- [Script security](../../devdocs/CurrentArchitecture/ScriptSecurity.md)
- [SourceMount and FileLink compatibility](../../devdocs/CurrentArchitecture/SourceMount.md)
- [Continuous native build and test contract](../../devdocs/CurrentArchitecture/ContinuousIntegration.md)
- [Physical agent coordination ownership and migration](../../devdocs/CurrentArchitecture/PhysicalAgentCoordination.md)
  routes the project adapter to the pinned GantriaEngine implementation.
- [Optional telemetry host integration](../../devdocs/CurrentArchitecture/TelemetryIntegration.md)
- [EditorHost protocol](../../devdocs/CurrentArchitecture/EditorHostProtocol.md)
- [Editor viewport](../../devdocs/CurrentArchitecture/EditorViewport.md)

These files are candidates for gradual migration into `docs/architecture/` and
`docs/protocols/` when their subsystem is next changed. Moving files alone is not
a goal; each migration must verify claims against current code and tests.

## Accepted and future direction

- The proposed [First-class planar Mirror ADR](../adr/PlanarMirror.md) defines
  the finite surface, clipped reflected camera, rendering budget, and Studio
  workflow for a future campaign. Foundation 9 supplies shared offscreen
  infrastructure through [ViewportFrame](../../devdocs/CurrentArchitecture/ViewportFrameFoundation9.md).

- [Gargantuan physical readiness profile](../../tools/physical-qualifier/docs/PROTOCOL.md)
  retains project-specific probe/capture/evidence policy; generic coordination is
  owned by [GantriaEngine Agent Coordinator](https://github.com/GantriaEngine/agent-coordinator).
  Production transport and Foundation 3L acceptance gates are unchanged.

- [Gargantuan Studio Authoring and UX Architecture](https://github.com/gmoddev/gargantuan-studio/blob/docs/studio-authoring-ux-architecture/devdocs/AcceptedArchitecture/StudioAuthoringAndUXArchitecture.md)
  is an accepted Studio-owned product/ownership decision (private repository
  access required), not a claim that generalized documents, PreRun editing or
  multi-client testing are implemented. The public
  [Studio checkpoint and order](../src/content/docs/developing/roadmap.mdx#studio-authoring-checkpoint)
  routes implementation status; Engine retains EditorHost/schema/history authority.
- [Future architecture](../src/content/docs/developing/future-architecture.mdx)
  is the broad accepted direction, with implementation status stated per section.
- [Future architecture concerns](../src/content/docs/developing/future-architecture-concerns.mdx)
  is a non-normative, evidence-backed risk register for the five-repository system.
- [Game networking architecture](../src/content/docs/developing/networking-architecture.mdx)
  records accepted boundaries and the evidence-backed GNS transport selection;
  read its original future scope alongside the implemented
  [current networking](../src/content/docs/developing/current-networking.mdx)
  and D03 qualification contracts.
- [Roadmap](../src/content/docs/developing/roadmap.mdx) is non-normative ordering.
- [Oversized-file audit and staged plan](../../devdocs/FutureArchitecture/OversizedFileAuditRoadmap.md)
  ranks source and test ownership risks at `21ffd12168c` and routes the approved
  Foundation baseline; later fixture and production slices require separate review.
- [Architectural discipline and subsystem boundaries](../../devdocs/FutureArchitecture/ArchitecturalDisciplineAndSubsystemBoundaries.md)
  is future design input for dependency enforcement, admission, service/resource
  envelopes, trusted 3M demand policy, and later hardening/topology.
- [Cross-repository roadmap evidence review](../../devdocs/FutureArchitecture/RoadmapEvidence20260912.md)
  records the 2026-09-12 source/test basis for completed and partial roadmap
  slices across main, Node, MCP, Telemetry, and Studio; it is not release qualification.
- Files under `devdocs/FutureArchitecture/` are design input and must be
  reconciled with newer accepted documents before implementation.

## Invariants

Start with [Core invariants](../invariants/Core.md). Subsystem-specific invariant
files should be added only when a subsystem has enough independent constraints
to justify them.

## Document metadata

New engineering documents should begin with small machine-readable metadata.

Current architecture:

```yaml
---
status: current
owner: runtime
last_verified: 2026-08-14
related_code:
  - include/gargantuan/runtime/
  - src/runtime/
related_adrs: []
---
```

ADR:

```yaml
---
status: accepted
date: 2026-08-14
supersedes: null
superseded_by: null
---
```

Roadmap or proposal:

```yaml
---
status: planned
authority: non-normative
---
```

Only update `last_verified` after comparing the complete document with current
implementation and tests. A date changed mechanically without verification is
worse than no date.

## Documentation lifecycle

```text
Research or proposal
    -> accepted ADR
    -> bounded implementation
    -> current architecture update
    -> tests enforce invariants
    -> superseded design remains as history
```

Architecture-affecting code and its documentation are one change. If another
engineer could make an incorrect future implementation because a new ownership,
lifecycle, protocol, authority, capability, or failure rule is undocumented,
the change is not complete.
