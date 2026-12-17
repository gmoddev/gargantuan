---
status: maintained-integration-register
owner: engine-integration
date: 2026-12-08
---

# Engine assumptions hierarchy

This index preserves subsystem evidence and identifies cross-subsystem gates.
It is not a declaration of composed runtime or public production readiness.
Core invariants remain normative; measured subsystem observations retain their
own exact workload, source, hardware, authority and qualification boundaries.

## Detailed registers and contracts

| Area | Authoritative recovery | Applicability |
| --- | --- | --- |
| Reactive state | [Native graph and runtime](../../devdocs/CurrentArchitecture/ReactiveRuntime.md), [subsystem register](reactive/Assumptions.md) | RX1 source and scoped successor qualification; VM-local state is not a property-binding, replication or persistence mechanism. |
| Property animation | [Native TweenService](../../devdocs/CurrentArchitecture/TweenRuntime.md) | Consolidated source includes working Tween playback. Explicit property eligibility, generation-checked cached descriptors and creation-owned lifetimes extend it; exact qualification scope remains in the successor record. |
| Rendering | [Maintained register](rendering/Assumptions.md), [F12](../../devdocs/CurrentArchitecture/RenderingFoundation12.md) | Accepted ddb68a650 baseline; defaults unchanged, TAA/LOD independent opt-ins, F11 rejected. |
| Groundwork | [Maintained successor](groundwork/Assumptions.md), with complete original register and final Legacy handoff | Preserve all 52 original entries and successors. Composed05 selected Legacy passed its 512 m visual-horizon / 2048 m Flight functional journey, same-path saved reopen, private package and relocated fresh-profile Player at runtime source 84fce4fa6. Strict distant-quality, 1024 m, broad old-save migration and aggregate performance remain open. |
| Population | [AI1](../../devdocs/CurrentArchitecture/AI1PopulationFoundation.md), [embodiment](../../devdocs/CurrentArchitecture/AI2AEmbodiment.md), [navigation](../../devdocs/CurrentArchitecture/AI2BNavigation.md), [demand](../../devdocs/CurrentArchitecture/AI2CRouteDemand.md), [reads](../../devdocs/CurrentArchitecture/AI2DNavigationReads.md) | Exact c191 authored subset, corrected at 063cacc23; composed native and focused actual Engine sanitizer controls passed at runtime source 84fce4fa6. Broader product/performance gates remain separate. |
| Physics | [Backend](../../devdocs/CurrentArchitecture/PhysicsBackend.md), [advanced scope](../../devdocs/CurrentArchitecture/AdvancedPhysicsMechanicalFoundation.md), [soft bodies](../../devdocs/CurrentArchitecture/SoftBodyPhysicsFoundation2.md) | e19ee0d/merge5b6782 inherited baseline; later b7313088/6cc58ecc authored subset composed. Historical combined 1499ef069 is not composed qualification. Box3D/XPBD owners; separate Jolt experiment excluded. |
| Product | [EditorHost](../../devdocs/CurrentArchitecture/EditorHostProtocol.md), [viewport](../../devdocs/CurrentArchitecture/EditorViewport.md), [distribution](../protocols/Runtime-Distribution-Package-v4.md) | Exact Engine84/Studio d314/native LUI d02 bounded source/draft/layout workspace and separate private relocated Player controls passed. Their raw receipts and final installed product binding remain required for the final seal; broader creator and hosted claims remain open. Historical kits are separate. |
| Execution and resources | [Maintained resource register](ResourceLimits.md), [composed ownership](../../devdocs/CurrentArchitecture/EngineIntegration1.md) | Native limits, reservations, optional targets and aggregate capacity have different meanings. No universal scheduler or summed allowance guarantee. |

The exact original registers, source/runtime hashes and applicability are recovered
in the integration campaign's Inventory artifacts. Do not replace them with this
index. Add successor evidence without erasing failed results.

## Cross-subsystem register

| Area | Classification | Evidence and boundary | Revalidation trigger |
| --- | --- | --- | --- |
| Mutation | Invariant | DataModel/Main and MutationGateway retain authority; rendering, navigation workers, Compute VMs and Studio consume derived values. Core.md. | New command, callback, thread or VM seam |
| Identity | Invariant | ObjectId, individual ID, body epoch, job/request, region, frame and durable revision are distinct; stale identities cannot bind replacements. | Materialization, reuse, replacement or serialization change |
| Shutdown | Observed | AI02 callback/reentry/drain and Composed05 native lifecycle controls passed. Sanitizer05 actual composed AI/physics/lifecycle controls and full traced source-residency passed at runtime source 84fce4fa6; the Windows collar test passed after a test-only stack fix at ab3581114. These are selected controls, not whole-Engine coverage. EngineIntegration1.md. | Callback, pool, pinned VM or owner lifetime change |
| Execution | Open | Independent subsystem allowances/worker counts are not an aggregate capacity guarantee. The matched 1000/100000-record composed mode-3 planning pair passed with identical delivered work, but serial GPU, demand and Groundwork passes do not establish a simultaneous frame-time, memory or device-residency envelope. | Composed demand, worker allocation or service policy change |
| Resources | Invariant | Shared backing counted once; charged pending/draining owners remain until actual release. Logical payload, scratch, upload traffic, device allocation, private memory and physical VRAM are nonadditive. | Cache/backing/retirement ownership change |
| Physical readiness | Observed | Legacy physical256 includes required unions/retiring/edit-created air; visual512/1024 is no collision/air permit. Keep exact physical-current/pending-edit/mixed witnesses and unavailable-query outcomes. | Demand, source publication, edit or retirement change |
| Dynamic source worlds | Open | Accepted source-world unanchored rigid/soft/assembly restrictions remain fail-closed; no silent streamed dynamic-body support. | Separate physical-demand architecture qualification |
| Navigation | Observed | Current AI tier rejects source/nonemptyTerrain, BlockGrid and unsupported world colliders; dynamic/rotated/nonBox colliders can reject a resident-grid capture even outside its raster. | Geometry/profile/read-stencil or filter change |
| Persistence | Invariant | Authored state, durable records, runtime bodies and derived caches retain separate owners; uncertain outcomes/recovery cannot be replaced by optimistic success. | Codec, schema, save/reopen or provider change |
| Population privacy | Invariant | Logical records/private intent are not structural client state; ordinary embodied Character replication does not publish the store. | Inspection, replication or packaging projection change |
| Compatibility | Observed | Studio b054 eighteen-shader and Renderer12 thirty-one-shader kits cannot mix merely because format/RuntimeCompatibility integers match. Node approved formats2/5 are not blanket6/7 acceptance. | Runtime, package closure, app, dependency or verifier change |
| Qualification | Invariant | Head/compiled input/package identity and CPU/fence/mailbox/display scopes differ; retain failures and actual evidence epochs. Focused sanitizer is not whole-Engine proof. | Toolchain, helper, driver, fixture, pairing or measurement boundary change |
| Rejected experiments | Rejected | F11GI, Progressive service, unselected overlap and TV2 adoption are not integration dependencies. Preserve research without promoting it through ancestry. | Separately authorized replacement with new evidence |

Proposed/Open entries are not qualified guarantees. Resolved/Superseded successors
must cite actual new evidence and retain the original applicability and verdict.
