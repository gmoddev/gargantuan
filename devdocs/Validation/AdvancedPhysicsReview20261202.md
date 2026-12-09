---
status: current
owner: physics-qualification
last_verified: 2026-12-02
related_code:
  - src/classes/WorldRoot.cpp
  - src/classes/WorldRootFluid.cpp
  - src/classes/SoftBodyAttachment.cpp
  - src/physics/Box3DPhysicsBackend.cpp
  - src/physics/FluidForces.cpp
  - tests/MechanicalReplicationTests.cpp
  - tests/SampleControlLifecycleTests.cpp
related_adrs: []
---

# Advanced physics independent review

Two implementation-lane peers reviewed code outside their own authorship. The
soft-body author reviewed mechanics, breakage, fluid batching, Gravity metadata,
quality, CMake and the composed sample. The mechanics author reviewed fluid,
soft-target lifetime, wind, quality and sample control. The fluid author also
reviewed the intrinsic Target destruction repair. Reviews of each author's own
lane were identified as self-review. The supervisor separately inspected the
composition and ran numerical, authoring, lifecycle, networking, GPU-capture and
performance workloads. Static peer review is not a second hardware execution
receipt.

## Findings and disposition

| Finding | Disposition and regression evidence |
| --- | --- |
| Turning off a servo while retaining positive frequency could reject the update and leave the old native servo powered. | Disabled frequency is dormant configuration. Native and authored disable/re-enable tests preserve the enable flag's meaning. |
| Structural resource denial lost the pending desired constraint edit. | Resource denial retains intent; release of another joint retries without another authored write. Invalid descriptions do not become perpetual retries. Saturated legacy no-op reconciliation separately acknowledges identical admitted state without changing normal-capacity admission history. |
| A destroyed rigid soft target could remain as a dead saved/reference baseline value. | Intrinsic weak-owner Destroying subscription disables and clears the pin through committed setters, preserves reentrant retargeting and completes cleanup after observer failure. Immediate pre-step snapshot/save/reload tests pass. |
| The vehicle read Folder.Parent after destruction and retained its callback. | Destroying disconnects before later callbacks read fields. Exact-source tests check subscription census and fail on hidden signal errors. The original failed output is retained. |
| Sample control read a destroyed retained driver's Parent and could leave stale throttle. | Safe Destroyed guard and PlayerRemoving cleanup; exact-policy native admission/removal/direct-destruction test checks zero controls, no signal errors and subscription retirement. |
| Client physical poses diverged despite correct delivered server poses. | Source/wire/live-graph controls identified missing Gravity persistence/replication metadata. Metadata repaired through the ordinary schema path. Exact received poses and strict live convergence pass for two clients, retargeting and a late third baseline. No codec, authority or tolerance change was used. |
| Newly started late clients received an already advanced server tick and immediately exhausted their handshake allowance. | Harness uses each client's session tick from zero; the existing 180-tick allowance is unchanged. |
| No-GNS broad test target called a simulator-only function hidden inside a GNS guard. | Moved only preprocessor boundaries around the pure simulated admission fixture; both calls and all actual socket guards remain. Full GameSession tests pass. |
| Native hinge/slider threshold reactions omit axial servo spring impulses. | Public descriptions, current architecture, known issues and a native observation fixture disclose the pinned limitation. No total-overload or vendor-correction claim is made. |

## Performance review and limits

The first alternating comparison found median reported P99 of 14.9843 ms for the
baseline versus 16.6084 ms for the candidate in a 512-body/511-legacy-weld stress
case, despite a lower candidate median. That observation remains retained, not
reclassified as a pass or established as scheduling noise. Source review found
no changed weld stiffness/damping/default frames or disabled-threshold reaction
computation. In-place reconciliation did change native admission history.

The candidate therefore preserves candidate-first reconciliation for legacy
WeldConstraint while keeping live tuning on JointConstraint, including its
explicit Weld mode. The capacity-denial no-op path prevents a saturated legacy
world from retaining redundant retries. Repeated controls and the final matched
measurements are reported in the validation receipt with exact binary hashes.
This does not establish bit-identical solver trajectories or a universal speedup.
Large legacy assemblies still have demanding frame tails and need application
acceptance against actual scene budgets.

No remaining blocking architecture/correctness issue was identified in the
reviewed implemented scope. Qualification remains bounded: local Windows,
simulated multiplayer mechanism/configuration transport, and native GPU Play
captures. Physical GNS/internet driving, cross-platform solver behavior,
networked deformable vertices, arbitrary fluid providers, dedicated rope
simulation, self tangling/collision, tearing and two-way rigid/soft feedback are
not certified by these reviews. Read the source-backed operating envelopes in
[the foundation contract](../CurrentArchitecture/AdvancedPhysicsMechanicalFoundation.md).
