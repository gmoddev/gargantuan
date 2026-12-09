---
status: current
owner: physics-integration
last_verified: 2026-12-02
related_code:
  - assets/classes/WorldRoot.luau
  - include/gargantuan/classes/WorldRoot.hpp
  - src/classes/WorldRoot.cpp
  - src/physics/Box3DPhysicsBackend.cpp
  - include/gargantuan/physics/FluidForces.hpp
  - samples/PhysicsMechanicalSystems/BuildProject.py
related_adrs: []
---

> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `b4b530b5fa41fb00cdd1177a0fbcfb709c494c102bafaf39b0d0e0835f94d525`.


# Advanced physics integration handoff

The review branch is `foundation/AdvancedPhysics-20261202` in
`E:\GargantuanPhysics\engine`. Implementation commit
`b7313088cea57449f3e83da9e81fbc71f6853721` has published parent
`2d6a87917e1d2fb6e4486eb614c7c914fe4e21f1`. A second commit carries qualification
evidence and this handoff. No main merge, release, deployment or edit of active
main-PC worktrees/builds is part of this campaign. The project mirror's synced
`sources/` remains read-only.

The [qualification receipt](AdvancedPhysics20261202.md) identifies exact tested
sources, binaries, numerical and native Play evidence, performance results and
limits. Source-backed capabilities are in the
[foundation inventory](../CurrentArchitecture/AdvancedPhysicsMechanicalFoundation.md).
The editable GASP sample is at `E:\GargantuanPhysics\PhysicsLab`; rebuild it with
the ordinary checked-in builder against the eventual composed executable.

## Groundwork and Rendering source boundaries

The initial main-PC read observed Rendering checkpoint
`f7faf40d71505c43cd1c59076c1ae371981fabd6` and Groundwork checkpoint
`5ceebfa44f71ec04c2299503feed9be81a825de6`. Both already had newer prepared
collision/mesh work beyond the published parent in the shared physics files.
The later fetched immutable Groundwork checkpoint was
`7472377887a77cf0c865e7fba821f5394032fd9e`; the branch had advanced between reads.
These identities must not be conflated. No claim is made about a later moving
owner head.

A read-only `git merge-tree` preview used the published base, frozen candidate
tree and that later Groundwork checkpoint. The
[compact preview record](AdvancedPhysics20261202/shared-source-compatibility.json)
contains all 12 paths changed in both and the exact conflict blocks. The complete
3.58 MB preview remains at `E:\GargantuanPhysics\shared-source-compatibility.txt`,
bound by SHA-256 in the compact record. It was not applied or compiled as a
combined source. Textual merging alone does not qualify semantic compatibility.

Three files require textual conflict resolution:

| File | Intended composition |
| --- | --- |
| `assets/classes/WorldRoot.luau` | Preserve both complete method entries: physics `GetFluidStepInfo` and owner `ConfigureVisuals`. Each needs its own closing table delimiter. Keep the owner's collision-area method and all added physics properties. |
| `include/gargantuan/classes/WorldRoot.hpp` | Preserve the physics fluid provider/profile/time/method fields and the owner's visual policy/application/revision fields. They are separate state with separate lifetime responsibilities. |
| `docs/src/data/PublicApi.json` | Regenerate from the resolved declarations; do not select one conflicting source hash manually. Refresh documentation Inventory as well. |

The other shared paths are `CMakeLists.txt`, `KNOWN_ISSUES.md`, current
`PhysicsBackend.md`, generated `Inventory.json`, `PhysicsBackend.hpp`,
`PhysicsTypes.hpp`, `WorldRoot.cpp`, `Box3DPhysicsBackend.cpp` and
`PhysicsBackend.cpp`. Their preview lacked textual conflict markers, but each
requires owner review. Preserve prepared mesh/native shape admission, readiness
and query behavior, collision ownership, terrain/BlockGrid residency, visual
publication and spatial transfer protection. Preserve both sets of new CMake
sources/tests and Windows runtime staging targets. Physics force application stays
at the existing fixed-step safe point; rigid target publication precedes soft pin
refresh; neither becomes a terrain streaming or visual readiness signal.

The integration owner should compose against explicit immutable owner heads in
an isolated worktree, resolve additive declarations, regenerate classes/API data,
and rerun the 20 affected suites plus the owner-specific terrain, prepared mesh,
residency, rendering and authoring acceptance gates. Repeat the native showcase
and scene-specific performance checks on that exact composed executable.
This candidate's receipts cannot be relabeled as receipts for that future tree.

## Studio handoff

New properties use ordinary reflection/schema, committed mutation, persistence
and applicable replication. Existing property/reference authoring therefore
discovers the fields. RigidSubsteps is authoritative integer 1 through 16 with
default four; it is independent of client graphics. Gravity now persists and
replicates through its ordinary metadata, preserving the default for old saves.
JointConstraint exposes explicit Weld, native hinge/slider springs and bounded
reaction breakage. Wind, AirDrag, rigid soft targets and fluid opt-in are ordinary
creator data, with finite input validation.

Studio can add semantic attachment axes, limits, motor/servo targets, suspension
travel, contact/force/COM and fluid sample overlays. This candidate supplies no
dedicated overlay or standalone vehicle authoring tool. Keep backend handles and
implementation details out of creator controls. Destroyed target references are
cleared through committed state, so inspection, snapshots and save/reload agree.
Read-only replicas continue to reject untrusted local writes.

The sample provides editable mechanics, four-wheel suspension/steering, pinned
wind cloth, a loaded segmented cable and floating boxes/platform. Input and
single-driver leases are replaceable Luau policies. Actual multi-client driving,
prediction, latency and disconnect handling require physical transport acceptance
before a networked vehicle product claim. The deterministic simulated test covers
mechanism state/configuration and pose transport, not that complete game flow.

## Future water provider contract

`IFluidProvider::SampleBatch` receives bounded owned sample positions and the
world's simulation time, returning height, normal, density, velocity, timestamp
and influence values. Providers own their lifetime through immutable shared
ownership and are installed outside stepping. They may not retain caller spans,
access Instances on a worker, borrow renderer meshes or call Luau for each sample.
The current path is synchronous and limited to 128 eligible Box bodies and eight
cells each (1,024 samples); malformed, stale, incomplete and throwing batches
fail before any provider forces are applied.

A real wave provider must qualify chart/units, normal-height-velocity coherence,
sampling time, failures, boundaries and approximation error. It must respect the
force safe point and total resource budgets, with no assumption that rendering a
surface makes physics ready. The current flat provider is not an ocean renderer,
general CFD, shoreline solver, swimming controller or production boat model.
Continuous buoyancy may keep bodies awake. Rotated/partially submerged boxes use
a coarse volume estimate; global physical gravity determines buoyancy separately
from a body's custom GravityScale.

## Main-PC transfer and skills

The user authorized fetching prerequisites over the existing direct fiber link
and bringing over skills. The vendor archive and needed build tools were copied
and hash-checked; active external builds and source were not changed. Fourteen
missing custom skills were installed under `[retained private locator]`.
Existing `physical-qualifier` and system skills were preserved. Seventy-six
staged custom skill files were checked against the remote SHA-256 manifest.
Installation details remain in
`E:\GargantuanPhysics\skill-transfer\installation.json`. Imported skills can be
discovered in a subsequent turn. Credential helper code was copied as part of
the requested skill bundle; it was not executed, and private SSH keys were not
transferred.

Final patch and prerequisite-bearing Git bundle are prepared outside the source
tree for review transfer. Importing that bundle into an owner's review worktree
does not authorize main merge or deployment. Preserve this campaign's evidence
and the unrelated owner histories when constructing the eventual integration.
