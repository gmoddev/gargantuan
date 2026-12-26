---
status: planned
authority: non-normative
---

# Delivery roadmap

Public multiplayer Player distribution requires verified package audience
isolation. Scoped private and standalone qualification remains evidence
for the specific artifacts and usage modes tested.

For performance work after each integration, use the
[ranked Engine performance roadmap](PerformanceRoadmap.md). It links deferred
costs to earlier measurements, regression checks and the next experiment.

## December review

On 2026-12-21 the upstream defaults were Engine `main` at `e946d2380`,
Studio `main` at `048a7b3d`, Node `master` at `de852b2` and MCP `main`
at `508ea24`. Studio and Node still pointed to November revisions. This review
compares implementation and tests. Historical measurements apply only to the
sources and workloads in their receipts. The [September ledger](RoadmapEvidence20260912.md)
retains the earlier baseline, including Telemetry.

The [feature checklist](../../docs/src/content/docs/developing/roadmap.mdx)
tracks individual capabilities. A check covers only the stated implementation.
No phase exit, current CI result, physical deployment or release follows from
the presence of source, tests or a prior qualification.

| Area | Implementation and verification basis | Boundary to retain |
| --- | --- | --- |
| Engine streaming | [3L core](../../tests/Foundation3LFinalAcceptance.md), [3M tests and measurements](../Validation/TrustedResidencyDemand3M.md), [startup integration](../CurrentArchitecture/TrustedResidencyStreamingReadiness3M.md) | 3M requests demand. Only 3L admits content. The earlier timings exclude the later startup changes. |
| Admission and storage | [GameSession tests](../../tests/GameSessionTests.cpp), [authenticated spatial sessions](../CurrentArchitecture/AuthenticatedSpatialSessions.md), [Foundation 11](../Validation/Foundation11Persistence.md) and [standalone lifecycle](../Validation/StandaloneLifecycle.md) | Node tests exercise issue, redemption, denial, replay and storage. Engine validates the session and creates the Player only after approval in authenticated mode. Public rollout and compatibility across all packages remain open. |
| Editor | [PreRun](../CurrentArchitecture/PreRunAuthoring.md), [authoritative reset](../CurrentArchitecture/AuthoritativePropertyResetToDefault.md) and [Team Create tests](../../tests/TeamCreateAuthorityTests.cpp) | Studio checks cover the palette, selection, mixed properties, document switching and source editing. EditorHost remains authoritative. Team authoring and local Play have different lifetimes. |
| Rendering and assets | [Material and visibility paths](../CurrentArchitecture/RendererFoundation3.md), [environment lighting](../CurrentArchitecture/EnvironmentLightingFoundation4.md), [spatial lighting](../CurrentArchitecture/RendererFoundation5SpatialLighting.md), [water](../CurrentArchitecture/WaterSurface.md) | Feature support varies by path and hardware. Preserve the [known limits](../../KNOWN_ISSUES.md) on experimental modes, frame costs and compatibility. |
| Worlds | [Terrain](../CurrentArchitecture/TerrainObject.md), [spatial domains](../../tests/SpatialDomainTests.cpp), [transfer](../../tests/SpatialTransferTests.cpp) and [construction](../Validation/SpatialConstructionQualification.md) | A region owns local coordinates and queries. General portal traversal and cross-domain budgets remain separate work. |

## Population and navigation

- [x] [AI1](../Validation/AI1ResumeSummary.md) stores individual records independently of Characters and schedules bounded Server Luau work across partitions and zones. The headless receipt covers disk reopen and 75 matched benchmark cases.
- [x] [AI2A](../CurrentArchitecture/AI2AEmbodiment.md) gives a record a temporary physical Character. Retiring the body preserves the individual's identity.
- [x] [AI2B](../Validation/AI2BQualification.md) supports a bounded flat grid of resident, unrotated anchored boxes. [AI2C](../Validation/AI2CQualification.md) adds coalesced route demand and [AI2D](../Validation/AI2DQualification.md) adds dependency reads and route summaries.
- [ ] Extend navigation to broader geometry, slopes and streamed terrain. Crowd steering, perception, durable population checkpoints and production capacity remain open.
- [ ] Implement virtual population inspection and editing in Studio. The [Studio handoff](../CurrentArchitecture/AI1StudioAndPersistenceContract.md) and inspection of authored folders establish only the existing authoring boundary.

## Foundation 10B developer runtime

The integrated runtime supports consistent Instance table keys, Player-targeted delivery over the
session mapping, bounded structured messages and buffers, tweened properties
and ordinary script deadline diagnostics. Relay Rescue exercises the
integrated APIs with two clients. The [qualification record](../Validation/Foundation10BDeveloperRuntime.md)
identifies the source, affected subsystem gates and measured runtime costs.
The [independent promotion review](../Validation/Foundation10BIndependentReview.md)
records the reliable-dispatch correction, requalification and promotion decision.

The [persistence handoff](GameplayPersistenceHandoff.md) records the earlier
design. Foundation 11 now includes server-side storage and provider adapters.
[Reactive state](../CurrentArchitecture/ReactiveRuntime.md) supplies scoped
bindings and collections independently of storage.

## Phase status

| Phase | Status | Remaining exit scope |
| --- | --- | --- |
| 0 | Partial; build, security and test foundations exist | Full finding closure/release blocks, complete configuration/tooling matrix and clean-machine safety qualification. |
| 1 | Partial; identity/schema/journal/capabilities/persistence are implemented | Broader migrations, API conformance and end-to-end quota/lifecycle qualification. |
| 2 | Player, retained GUI, audio, animation, imported meshes and static collision | Complete the device matrix and clean-machine minimum-game acceptance. |
| 3 | Authoritative replication, authenticated sessions, 3L lifecycle and 3M demand | Physical/provider certification, scale and public-hosting qualification. |
| 4 | Studio authoring, language tools, PreRun, plugin worker and local Play | External file synchronization, recovery, multi-client orchestration and distribution trust. |
| 5 | Gameplay persistence, private managed hosting and standalone lifecycle | Broader provider and query qualification, operations, signing and external-creator trials. |
| 6 | Terrain, independent spatial domains and water | Evaluate portal traversal, platform expansion and capacity by workload. |

### Subsystem status

Implementation and qualification are independent. **Foundation implemented**
means the stated baseline exists, not that the whole subsystem has shipped.
**Not assessed here** means this review did not establish a subsystem-wide
qualification verdict; it does not invalidate existing scoped tests or reports.
**Qualified** must always identify the revision, platform/workload scope, and
acceptance evidence. Blocked, deferred, and superseded describe planning state.

| Subsystem | Implementation | Qualification | Remaining work / planning state |
| --- | --- | --- | --- |
| Studio | Documents, palette, multi-selection, batch properties and PreRun | Source and scoped checks | Extend recovery, runtime inspection and multi-client orchestration. Studio owns UX and EditorHost owns authoritative edits. |
| Script editing | Foundation implemented | Not assessed here | External two-way file sync, durable mappings and three-way conflict workflow remain. |
| MCP | Bridge and revision-aware tools on main | Incompatible with the upstream LUI handshake | Review method negotiation and the separately gated creator extension. |
| Runtime GUI | Partial | Not assessed here | Retained controls, text editing and scrolling exist; broader controls/layout/accessibility remain. |
| Rendering / assets | Imported metallic-roughness shading, normal maps, image-based lighting, local lights and visibility culling | Path-specific evidence | Broader device, latency and resource qualification remains. |
| Player / physics | Foundation implemented | Not assessed here | Controller/camera and weld baseline exist; mesh collision and broader constraints remain. |
| Packaging | Standalone Player and Server, direct and application launches | Pinned lifecycle and package tests | Cross-platform creator distribution, signing and rollout remain separate gates. |
| Node | PostgreSQL storage, private hosting, join proof issuance and redemption | Scoped provider and integration tests | The managed artifact validator accepts format 2 and Player application format 5. Qualify newer packages and public operations separately. |
| Telemetry | Foundation implemented | Not assessed here | Optional library and host integration exist; ABI/release operations and any new data collection need separate qualification. |
| Foundations 3G / 3H / 3K | Documented slices implemented | Not reassessed here | Retain each milestone's existing scoped evidence; no blanket current-revision or public-hosting qualification claim. |
| Foundation 3L | Content lifecycle and bounded admission | [D03 core](../../tests/Foundation3LFinalAcceptance.md) at `b420a7fd1` under `POOLED_CORRECTNESS_V1` | Physical Local32 and real-TLS Node32, deployment performance and release certification remain deferred. |
| Foundation 3M | Trusted default-space residency demand | [Policy receipt](../Validation/TrustedResidencyDemand3M.md) at `1cacc5ac2` | Measure later startup changes separately. Keep provider and physical deployment gates independent. |
| ECS semantic migration | Superseded | Not applicable | Retain DataModel/Instance authority and subsystem-owned derived stores. |
| ScriptSecurity privilege enum | Superseded | Not applicable | Domains remain separate from host-granted capabilities. |
| Ribbon/plugin-first Studio plan | Superseded | Not applicable | First-party tools use the existing shell/panels; plugin support is additive. |

Studio sends `SupportedMethods` during discovery. The strict MCP decoder at
`508ea24` rejects that field. [MCP PR #1](https://github.com/GantriaEngine/gargantuan-mcp/pull/1)
at `cfa1764` checks each advertised method against Studio capabilities and
local flags. Legacy descriptors without a list retain ordinary capability
discovery only. An empty list offers no tools.

The private creator pairing adds `creator.action`. It requires an explicit
`CreatorAction` offer plus ProjectWrite and CreatorWrite on both sides.
Removal needs separate destructive permission. After discovery, requests
must identify the live document and expected revision. Play can run project
scripts without granting source edits. The private pairing provides no
qualification for other Studio builds or public distribution.

### Future architectural tracks

The full [Architectural Discipline and Subsystem Boundaries](ArchitecturalDisciplineAndSubsystemBoundaries.md)
proposal is non-normative design input. Priorities are scoped per track.

- [ ] Architecture 0A–0C: machine-readable dependency extraction, declared allowed/forbidden edges, reporting, then CI enforcement.
- [ ] **Partial — Architecture 0D/0E:** ~~separate GNS adapter and packaged host targets~~; graph-backed transitive-boundary tightening, neutral protocol/publication extraction, then progressive isolation.
- [x] Close the [3L core correctness gates](../../tests/Foundation3LCoreAcceptance20261021.json) under D03. KI-006 closed within that scope.
- [x] Implement trusted 3M demand with priority, deadlines, bounded lookahead, hysteresis, stale-work rejection and aggregate request/release deltas into 3L.
- [ ] **Partial:** ~~Bound pending authenticated admission, verify remote server identity and redeem provider proofs before Player creation~~. Qualify operational rotation, outage handling and public hosting. GSES compatibility remains a separate check.
- [ ] **Partial:** ~~existing planning/selection/transport budgets~~; finite per-stage service/resource envelopes through discovery, encoding, backend service, client application and cleanup/recovery, including overload and fairness.
- [ ] Bounded subsystem-owned CPU/allocation/residency attribution with static tags; allocator hooks only if needed. Detailed profiling remains local unless a separate telemetry contract permits it.
- [ ] Asset 2B residency accounting for canonical/decoded/GPU/physics/animation bytes, consumers/pins, last use and load/eviction counts before normative general eviction policy.
- [ ] Conditional immutable 3H/3K read epochs and later worker derivation only after measured crossover and Amdahl headroom; neither blocks 3L/3M.
- [ ] **Partial:** ~~Team author attribution and project-scoped Studio extension grants~~. Review wider project trust and author leases. Keep staged external transactions conditional on a demonstrated need.
- [ ] Audit canonical schema coverage for API/tooling metadata; extend the existing registry rather than introduce another.
- [ ] **P2 after reliable-service stabilization:** bounded semantic anti-entropy over receiver-normalized agreed state; mismatches use normal 3J recovery, never direct `Known` mutation.
- [ ] **Partial:** ~~Default-space demand and independent SpatialRegion domains~~. Define portal semantics and consumer-specific traversal budgets.
- [ ] **Partial:** ~~network fuzz harnesses~~; risk-weighted coverage-guided content, snapshot/journal, persistence, artifact/importer, and future admission/topology fuzzing with sanitizer runs and retained corpora.

3L owns content lifecycle, 3E relevance, and 3J accepted materialization. 3M
owns demand only. Generic prediction extraction waits for a second consumer.
Do not reintroduce an ECS semantic conversion, second schema/capability registry,
second history, or duplicate streaming lifecycle as a new foundation.

## Historical milestone evidence

The following entries record cumulative milestone history. A milestone's
original deferrals may be implemented by a later entry; use the reviewed
checklists and evidence ledger above for present status.

- Animation Foundation 3A establishes a canonical non-Humanoid `Character`,
  engine-shipped replaceable Luau assembly/locomotion, renderer-neutral root
  extraction, and collision-authoritative main-thread admission. Headless,
  offscreen semantic scheduling, loop accumulation, stale jobs, package
  closure, and 1/10/100/500 plus mixed-policy benchmarks are covered. Motion
  warping, IK/retargeting, animation graphs, and portal transfer remain future
  work.
- Character / Animation Foundation 3B completes the first dedicated realtime
  Character vertical: connection/control-epoch binding, semantic input and
  action sequences, server-derived movement and pinned root action content,
  reliable action decisions, sequenced authoritative state/acknowledgement,
  64-entry prediction/replay, collision correction, NPC/remote state, custom
  Luau policy, simulated adverse transport, localhost GNS, FirstCompleteGame
  catalog identity, malformed protocol, lifecycle, Release performance/
  bandwidth/allocation, and sanitizer gates. Character state remains separate
  from structural replication and Remote Instances.
- Character Networking Foundation 3C replaces per-Character 60 Hz state
  messages with deterministic bounded GCHR v2 absolute-state frames, a measured
  20 Hz default, compact rotation/controller encoding, unchanged suppression
  with periodic recovery, four-snapshot remote interpolation, and renderer-only
  local correction smoothing. At 500 continuously moving Characters it reduces
  the state stream from 3.36 MB/s and 30,000 state messages/s to 759,040 B/s and
  680 state frames/s. Spatial relevance, adaptive cadence, and deeper Animator
  content-readiness remain future work.
  The non-normative `SpatialRegionsAndPortalTopology.md` is unchanged.
- Character Networking Foundation 3D makes 3A-3C reachable from packaged
  `GargantuanPlayer` client/server entrypoints. One `GameSession` composes GNS,
  scheduling, structural replication, Remotes, GCHR, and Player association on
  one `ConnectionId` lifetime. GSES admits a bounded development-local session,
  creates the server Player, explicitly identifies the trusted LocalPlayer,
  and gates gameplay until client runtime readiness. Engine-shipped Luau owns
  default server assembly and shared movement policy; game Luau can replace
  movement/action policy through `CharacterControlService`. This does not claim
  external account authentication or Node integration.
- Character / Replication Foundation 3E makes one server-owned relevance result
  feed structural materialization and GCHR. It adds a bounded replaceable
  uniform grid, owner-required Character pinning, ancestor/hard-reference
  closure, soft-reference fixups, safe unpublish/reentry, and a GCHR v3
  materialization epoch without changing the 28-byte batch header. Player
  identity remains globally visible; remote Character descendants are spatial.
  Foundations 3F/3G subsequently add adaptive desired cadence and bounded actual
  publication; 3H canonicalizes derived SpatialCellAddress and region candidates.
  Public region APIs and content paging came later. General portal topology
  remains open.
- Character / Replication Foundation 3E.1 makes GameSession acquisition and
  teardown transactional, uses generation-scoped CharacterControl callback
  leases, enforces terminal-peer reliable publication, and bounds transport
  event polling so admission bursts cannot outrun committed journal cursors.
  GCHR v4 widens materialization epochs to 64 bits, returns one reliable result
  per action request, and applies the final root-motion interval.
  DevelopmentLocal networking is loopback-only unless the native host
  explicitly opts into the unauthenticated development override. Adaptive
  cadence remains 3F work.
- Character Networking Foundations 3F and 3G add peer-specific 20/10/5 Hz
  desired cadence and bounded age-aware actual publication without changing
  simulation or reliable semantics. Character / Replication Foundation 3H then
  promotes 3E's private grid into canonical derived `SpatialCellAddress` semantics,
  a bounded sparse multi-region index, large-object fallback, dirty-driven
  membership, and region-assisted candidate discovery. 3E still owns relevance
  and structural dependency closure; no region protocol, persistence field,
  public Luau API, content paging, or portal topology was added.
- Replication Foundation 3I replaces repeated peer-owned structural `Publish`
  deep copies with immutable revisioned per-object descriptions and bounded
  peer-specific reference patches. GRPL v1, 3E relevance, LocalPlayer,
  materialization epochs, GCHR, and reliable scheduler commit remain unchanged.
  Replication Foundation 3J now schedules the remaining peer-specific work with
  deterministic per-peer/global limits, dependency-safe groups, critical
  bootstrap priority, fair peer rotation, compact cancellation, and exact
  scheduler-accepted peer materialization. It adds no generic QoS system or
  public spatial/materialization API.
- Spatial Runtime Projection Foundation 3K separates authoritative semantic
  pose from derived acceleration-cell addressing, adds generation-safe
  subsystem-owned spatial projections and explicit space identity, and proves
  isolated-space query and transfer behavior. Instance semantics, 3H candidate
  discovery, 3E relevance, and 3J materialization authority remain unchanged.
- Environment / Lighting Foundation 1 establishes canonical saved Lighting and
  Sky semantics, renderer-neutral incremental publication, AssetService-owned
  coherent face residency, and the SDL shadow/Sky/opaque/GUI pipeline. Local
  lights, atmosphere, probes, HDR color management, and advanced shadows remain
  Phase 2 renderer expansion rather than implied completion.
- Standalone Packaging Foundation 1 closes the Windows x64 build-tree/CMake
  usability gap for produced games: Studio and CLI share one PackageBuilder,
  FirstCompleteGame packages into a self-contained hashed directory, and the
  relocated player passes headless and real-renderer startup from an unrelated
  working directory. This completes the package/smoke deliverable within Phase 2
  and the package portion of the Phase 4 exit; it does not claim either broader
  phase complete.
- Phase 5 remains the home for Linux/macOS distribution claims, signing,
  provenance/SBOM, installed-tool distribution, and public creator packaging.

## Priority conventions

### Studio authoring track

**High priority · Implemented candidate · EditorHost scheduling.**
The [owner loop](../../src/editor/EditorHostLoop.cpp) now coordinates
one queued command per turn. The [deadline policy](../../src/editor/EditorHostSchedule.hpp)
chooses when each lane is eligible. [Frame production](../../src/editor/EditorViewportPresentation.cpp)
owns asynchronous capture and publication. Project authority, validation,
the wire format, supported rates, Edit coalescing and ordered Play deltas
stay with the same owners. See the [contract](../CurrentArchitecture/EditorViewportPresentation2.md#owner-loop-and-frame-identity)
and [Windows checks](../Validation/EditorViewportAsyncReadback.md#editorhost-scheduling-candidate).

- Keep 60 Hz as Studio's ordinary request and wake on the newest complete
  frame. Independent pickup timing reproduced the earlier roughly 17 ms
  handoff. A higher production rate alone cannot guarantee earlier pickup.
- A retained terminal Play session no longer wakes the loop on a past
  simulation deadline or produces Edit images. Keep explicit Stop as the
  authority boundary. Include the idle CPU, EOF, frame replay and
  [process checks](../../tests/EditorHostLoopChecks.py) in future loop changes.
- **Remaining high priority** is the Studio owner thread during panel work.
  Correlate real gesture admission, delayed UI work and compositor delivery
  on representative documents. Preserve the existing data model and pick
  fences. Require a measured bottleneck before changing default rates,
  moving rendering to another thread or adopting shared textures.

**Implemented candidate · EditorHost command separation.**
[Private handlers](../CurrentArchitecture/EditorHostProtocol.md#command-ownership)
cover project lifecycle and transfer, viewport and GUI commands, object edits,
prepared batches, history, Play launch, storage, debugging, diagnostics and
input, alongside schema discovery, animation and character previews, packaging,
BlockGrid and terrain. EditorHost retains document and Play ownership, Team
admission, transaction expiry and request ordering. The owner loop and frame
producer keep their existing scheduling responsibilities.

Keep [project replacement and Play checks](../../tests/FoundationTests.cpp),
[Application Play lifecycle](../../tests/StandaloneLifecycleStudio.py),
[Play input and inspection](../../tests/InputActionTests.cpp),
[Team author isolation](../../tests/TeamCreateAuthorityTests.cpp),
[post-commit reply checks](../../tests/PreparedPropertyTests.cpp),
[packaging results](../../tests/PackagingEditorHostTests.cpp) and
[terrain exclusion](../../tests/GasAuthoringTests.cpp) together when changing
those boundaries. Future splits should follow independent state ownership.
The Studio input and presentation measurement above remains the priority.

The [Studio authoring checkpoint and implementation order](../../docs/src/content/docs/developing/roadmap.mdx#studio-authoring-checkpoint)
now distinguish the Studio implementation from the original five-step plan.
The private Studio architecture owns editor UX. First-party panels and tools
share the editor shell. PreRun drafts are validated and saved through EditorHost,
with activation on reopen. Multi-client orchestration remains a separate gate.

### Shared priority labels

- **P0:** blocks safe continued development or invalidates higher layers.
- **P1:** required for the minimum usable game or first multiplayer slice.
- **P2:** required before public creator/server use.
- **P3:** expansion after platform contracts are stable.

## Phase 0 — Baseline and containment (P0)

Prerequisite: none beyond an identified supported Windows toolchain and recursive
submodule checkout. Decision: treat current APIs/formats as pre-alpha and allow
breaking fixes. Tests: clean-machine build, CLI smoke, malformed input, path/link
escape, binding misuse, sanitizer regression. The remaining risks include
vendor changes, generated-source coupling and GPU-only initialization.

Deliver:

- [x] Reproducible recursive checkout/build documentation.
- [ ] **Partial:** ~~Windows Release and Linux sanitizer/headless CI~~; complete Debug/Release qualification matrix.
- [x] Core test targets and separate packaged hosts sufficient for headless testing without application startup.
- [ ] **Partial:** ~~ASan/UBSan and malformed-input regressions~~; qualify static analysis, formatting and complete crash-on-error coverage.
- [ ] **Partial:** ~~source-backed current architecture and README status~~; keep a complete release capability matrix verified.
- [ ] **Partial:** ~~hierarchy/input/parser/native-boundary regression work~~; requalify every historical SEC finding against current source and retain explicit release blocks.
- [x] Non-executing EditorHost project open and canonical SourceMount root confinement; persistent plugin/project grant policy remains separate.

Exit: clean CI; all high/medium findings closed or explicitly release-blocked;
malformed/traversal corpus cannot crash, escape roots, or execute before trust.

## Phase 1 — Runtime contracts (P0/P1)

Prerequisite: Phase 0 CI and safety baseline. Decisions: Instance remains the
public model; specialized stores stay internal; IDs are never raw addresses;
mutations publish only after commit; compatibility is an adapter. Tests: property-
based hierarchy/lifecycle, schema conformance, scene round trip/migration, module
graphs, scheduler quotas and domain-denial tests. Historical reflection coupling
is now addressed by frozen canonical schema. Remaining blockers include
remaining public behavior/migration gaps, and cross-subsystem ownership changes.

Deliver:

- [x] `ObjectId`, generation-checked registry and validated hierarchy/lifecycle with committed publication.
- [ ] **Partial:** ~~canonical frozen schema for persistence, replication, access, editability and validation~~; broader migration/tooling coverage.
- [x] Ordered committed change journal and buffered safe-point publication boundaries.
- [ ] **Partial:** ~~Core/PreRun/Studio/Server/Client domains, host capabilities and scoped Studio extension grants~~. Qualify broader project trust and revocation across deployment modes.
- [ ] **Partial:** ~~source-root sandboxing, checked bindings, ModuleScript resolution and scheduler foundations~~; full abuse/quota/cancellation exit qualification.
- [ ] **Partial:** ~~versioned project persistence, stable references, bounds, atomic save and SourceMount~~; broader migration contracts.
- [x] Documented frame phases and neutral physics/immutable render-publication boundaries.

Exit: property-based hierarchy/round-trip tests pass; a saved scene preserves
identity/references; wrong native calls never crash; abusive tasks/signals stay
within configured frame/memory limits.

## Phase 2 — Minimum player runtime (P1)

Prerequisite: stable schemas/IDs, safe scripting, save format and extraction
boundaries from Phase 1. Decisions: one narrow desktop feature slice, a kinematic
character before general network physics, content hashes plus project aliases,
and one retained UI pipeline. Tests: visual/layout goldens, asset corruption,
physics/query correctness, input/focus devices, audio/device loss, long sample
soak and packaged-build smoke. Likely blockers: SDL GPU backend variability,
text shaping scope, physics property semantics, and temptation to expand asset/UI
breadth before the sample closes end-to-end.

Deliver:

- [ ] **Partial:** ~~ActionMap, corrected input boundary and default player camera/controller~~; qualify the complete device/focus matrix.
- [ ] **Partial:** ~~neutral physics synchronization/queries, weld constraints and buffered contacts~~; broader collision-group/constraint acceptance.
- [x] Immutable render extraction, imported PBR materials, environment lighting, camera culling and bounded local lights.
- [ ] Qualify rendering cost and presentation on the full device matrix.
- [x] Content-addressed asset importer/resolver/cache foundations.
- [x] [Asset 2B](../CurrentArchitecture/AssetCollisionFoundation2B.md) binds separate static triangle collision assets to anchored MeshParts. Dense contact limits and general residency accounting remain open.
- [x] [Geometry 1A](../CurrentArchitecture/SolidGeometryFoundation1A.md) compiles bounded solid graphs into mesh and collision candidates. AssetService owns publication. Runtime CSG and the full Studio editor remain separate.
- [x] [WaterBody](../CurrentArchitecture/WaterSurface.md) supports surface queries, finite beds and native buoyancy. The [Harbor review](../Validation/WaterHarborReview20261217.md) records sample scope.
- [x] Basic Audio Foundation 1 and transform/tween/Character animation foundations.
- [x] Retained Screen UI foundation: layout, text, images, TextButtons, clipping, focus/navigation, TextBoxes and scrolling.
- [ ] **Partial:** ~~structured diagnostics and subsystem benchmark/counter surfaces~~; comprehensive local CPU/allocation/residency attribution.
- [x] FirstCompleteGame collect-and-exit sample and Windows standalone package/smoke command; broader clean-machine acceptance remains the phase exit.

Exit: every acceptance test in `MinimumUsableGame.md` passes on a clean machine.

## Phase 3 — Authoritative multiplayer slice (P1/P2)

Prerequisite: the Phase 2 game expressed through server/client-ready domains and
schema journal. Decisions: server truth, asynchronous typed messages, local play
uses the real protocol, network ownership is only a lease, transport is replaceable
and encrypted. Tests: protocol fuzzing, golden vectors/version negotiation,
latency/loss/reorder, malicious clients, bandwidth budgets, multi-process soak and
reconnect/failure. Remaining gates include physics authority,
broader compatibility and physical deployment. In authenticated sessions the
server waits for provider approval before creating a Player. The Node adapter
is optional. DevelopmentLocal provides no authenticated identity.

Deliver:

- [x] Separate packaged Server/Player roles and loopback GameSession orchestration.
- [x] GSES compatibility, bounded codecs, replaceable GNS transport and separate remote server identity checks for authenticated admission.
- [x] Server-to-client structural replication with baselines, recovery and scheduler-accepted materialization.
- [x] Players/session lifecycle and semantic GCHR input/action channel.
- [x] Bounded predicted/reconciled Character controller and remote interpolation.
- [x] Bounded RemoteEvent/RemoteFunction semantics with deadline/rate policy; these are the implemented names for the earlier NetworkEvent/NetworkRequest intent.
- [ ] **Partial:** ~~3E/3H relevance index, per-peer budgets, traffic diagnostics and simulated fault injection~~; complete creator-facing traffic profiler.
- [ ] **Partial:** ~~Malformed inputs, adverse transport, replay, timeout, packaged multi-process tests and 3L core acceptance~~. Retain broader hostile-client, scale and public-hosting qualification.

Exit: two clients complete the sample through one authoritative server under
simulated adverse network conditions; forged state and resource abuse are
rejected without crashes or unauthorized changes.

## Phase 4 — Studio foundation (P1/P2)

Prerequisite: stable engine/editor API, transactions/journal, save/assets, working
GUI and separate play roles. Decisions: command-owned documents, Studio is an API
client, edit and play worlds are isolated, plugins are brokered rather than native
in-process. Tests: undo/redo properties, recovery/conflicts, selection across
mutations, viewport/picking, script diagnostics, restricted projects/plugins, and
multi-client play cleanup. Likely blockers: trying to reproduce visual polish
before document semantics, coupling panels to native pointers, and editor GUI
performance on large hierarchies.

Deliver:

- [ ] **Partial:** ~~authenticated EditorHost launch, non-executing open and structured diagnostics~~; persistent revocable project/plugin trust.
- [x] Studio viewport, virtualized Explorer and schema-driven Properties using versioned EditorHost APIs.
- [ ] **Partial:** ~~selection/picking, transform gizmos, shared commands/history, dirty state and atomic save~~; broader crash/conflict recovery.
- [ ] **Partial:** ~~Revision-checked source tabs, language results and diagnostics~~. Extend debugging, source maps and external synchronization.
- [ ] **Partial:** ~~Assets tool, filtered asset picker and import commands~~; expanded import queue UX and GUI inspector/device emulation.
- [ ] Geometry Foundation 1B solid-model authoring for union, intersection,
  difference, edit/separate, preview, collision inspection, diagnostics, and
  command-backed undo/redo through the headless compiler;
- [ ] **Partial:** ~~one isolated local Play/Stop runtime~~; Studio server/multi-client test orchestration.
- [x] Palette, Explorer filtering and multi-selection, batch properties, local PreRun authoring and terrain tools.
- [ ] **Partial:** ~~Studio extension worker, scoped grants, source edit proposals and opt-in MCP gateway~~. Qualify plugin distribution and broader project trust.

Exit: a creator can construct, script, save, reopen, play-test, diagnose, and
package the minimum game entirely through Studio-supported workflows.

## Phase 5 — Creator alpha (P2)

Prerequisite: external users can finish the Phase 4 workflow and the multiplayer
slice has operational telemetry. Decisions: publish only measured platform/API
support; self-hosting uses replaceable providers; compatibility is versioned;
plugins require declarations/signatures. Tests: clean packages on every claimed
OS, upgrade/rollback/migration, server load/chaos, secret redaction, plugin escape,
and tutorial conformance. Likely blockers: deployment/support ownership, platform
driver differences, dependency licensing/provenance, and compatibility pressure
that conflicts with the coherent core.

Deliver:

- [ ] **Partial:** ~~Linux headless/server evidence~~; verified Linux/macOS creator packages and complete platform matrix.
- [ ] **Partial:** ~~rigged animation, Character/root-motion runtime, Lighting/Sky and material assets~~; expanded animation tools, advanced rendering and particles.
- [ ] **Partial:** ~~3L lifecycle, trusted 3M demand and streaming diagnostics~~. Qualify creator-scale workloads, physical providers and deployment performance.
- [ ] **Partial:** ~~PostgreSQL storage, Engine persistence adapters, approved deployment and provider-backed admission~~. Qualify indexed queries, production identity operations and public rollout.
- [ ] Versioned compatibility adapter and migration report for selected Roblox APIs.
- [ ] **Partial:** ~~documentation and samples~~; sandboxed signed plugin pilot and full tutorial-conformance suite.
- [ ] **Partial:** ~~documented capability/privacy boundaries and optional telemetry integration~~; release security qualification, signed releases, SBOM/provenance and update/rollback operations.

Exit: invited external creators complete projects without routine engine-team
intervention; server operations and security response have owners and runbooks.

## Phase 6 — Platform expansion (P3)

Prerequisite: creator-alpha stability and demand/performance evidence. Decisions
and tests are feature-specific but must preserve capability boundaries, schemas,
budgets, migrations, protocol compatibility, and platform conformance. Likely
blockers are large-world scale, mobile/VR memory and input constraints, moderation/
privacy obligations, and service operating cost.

Prioritize from measured creator demand: larger terrain workloads, hosted collaboration,
mobile, VR, deeper rendering, economy/marketplace integrations, voice/social, and
cloud services. Each new capability requires schemas, budgets, threat modeling,
cross-platform tests, and a deprecation/versioning story.

Non-Euclidean world topology is a possible Phase 6 expansion after semantic
spatial addressing, region streaming, renderer multi-view costs, and
authoritative multiplayer interest are measured. If creator demand justifies
it, follow the staged, bounded design in
[Spatial regions and portal topology](SpatialRegionsAndPortalTopology.md) rather
than introducing renderer-only portals or a second source of spatial authority.

## Cross-phase workstreams

| Workstream | Continuous requirement |
|---|---|
| Correctness | Regression test per fixed defect; property/fuzz tests for state machines and parsers. |
| Security | Threat model updated with each trust boundary; capability/abuse tests; dependency review. |
| Performance | Frame, memory, object, task, signal, GPU, physics, asset, and bandwidth budgets in CI/soak dashboards. |
| Compatibility | Small explicit target matrix, conformance tests, migration tooling; no silent behavior branches. |
| Documentation | API status generated from tested schemas; tutorials run in CI; claims tied to release gates. |
| Observability | Structured categories (`[Network:Replication]`, `[Script:Scheduler]`), trace IDs/ticks/object IDs, privacy controls. |

## Original first 12 engineering tickets — reviewed status

1. **Partial:** ~~CI bootstrap/build/headless tests and dependency checkout checks~~; retain the full Phase 0 configuration/release gate.
2. **Partial:** ~~FileLink/SourceMount canonical-root confinement and non-executing project open~~; persistent project/plugin trust remains open.
3. **Implemented foundation:** ~~checked module resolution and owned/bounded deserialization~~; continue parser regressions.
4. **Implemented foundation:** ~~generation-safe object identity, parent-cycle rejection and monotonic destruction~~.
5. **Partial:** ~~checked native binding/capability boundaries~~; continue auditing full API coverage rather than asserting every historical binding is closed.
6. **Implemented foundation:** ~~host-granted execution capabilities and denial of ambient game ProcessService authority~~.
7. **Partial:** ~~bounded parser/runtime surfaces and network fuzz/sanitizer targets~~; finish boundary-wide coverage and complete scheduler/signal abuse qualification.
8. **Implemented foundation:** ~~stable IDs, canonical schema, mutation journal and authoritative Studio history~~; history is commit-only grouping.
9. **Partial:** ~~versioned bounded serialization and atomic project round trip~~; broader migration/source-diagnostic qualification.
10. **Partial:** ~~ModuleScript identity/resolution and scheduler foundations~~; complete cancellable scheduler/quota exit qualification.
11. **Implemented foundation:** ~~corrected input boundary, ActionMap and default player camera/controller~~.
12. **Implemented foundation:** ~~neutral physics/immutable render boundary and interactive retained Screen UI~~.

These are continuing contracts for networking, Studio and creator content, not
twelve wholly unstarted foundations. Remaining qualification and known-issue
gates still constrain higher-level work; use the track ordering above.
