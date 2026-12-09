---
status: current
owner: physics-qualification
last_verified: 2026-12-02
related_code:
  - tests/PhysicsBackendTests.cpp
  - tests/SoftBodyPhysicsTests.cpp
  - tests/FluidForcesTests.cpp
  - tests/MechanicalVehicleTests.cpp
  - tests/MechanicalReplicationTests.cpp
  - tests/ArticulatedCableTests.cpp
  - samples/PhysicsMechanicalSystems/QualifyProject.py
related_adrs: []
---

> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `b5853705a452b2ae4c93601a6be930a8a219e02e1f19bde748ca1419dc4690f0`.


# Advanced physics qualification receipt

The composed implementation is commit
`b7313088cea57449f3e83da9e81fbc71f6853721`, based on published checkpoint
`2d6a87917e1d2fb6e4486eb614c7c914fe4e21f1`. The following evidence is for this
source and its matching local Windows Release binaries. A later evidence-only
commit does not alter these runtime sources. This is a review candidate, not a
merge into main or qualification of the concurrently developed Groundwork and
Rendering composition.

Read the [source-backed capability inventory](../CurrentArchitecture/AdvancedPhysicsMechanicalFoundation.md),
[independent review](AdvancedPhysicsReview20261202.md) and
[integration handoff](AdvancedPhysicsIntegration20261202.md) alongside this receipt.
The [artifact manifest](AdvancedPhysics20261202/retained-artifacts.json) records
original paths, retained paths, byte lengths and SHA-256 values for 162 artifacts.
Logs are retained byte-for-byte with `.txt` extensions where repository ignore
rules exclude `.log`. Original working receipts remain under
`E:\GargantuanPhysics`; their paths are provenance, not portable dependencies.

## Build and dependency identity

Execution used Windows 10.0.26200, AMD Ryzen 9 5900X (12 cores/24 logical CPUs),
MSVC 19.44.35228, Windows SDK 10.0.26100, CMake 3.31.6 and Ninja. The physical GPU
inventory includes NVIDIA GTX 1650 SUPER, driver 32.0.15.9186. This hardware list
and a successful native GPU capture do not establish other-driver coverage.

Candidate build: `[retained private locator]`.
Baseline build: `[retained private locator]`.
Both use Release, testing enabled, Tracy disabled, GNS disabled, node/SQLite
services disabled and precompiled headers disabled. The latter avoids a local
MSVC/SDL path-map incompatibility and is identical for both profiles. Actual
glslc is supplied; shader compilation is not stubbed. Native sources, EditorHost,
affected tests and all measured benchmarks were compiled locally.

Dependencies came over the existing 10 Gbps direct fiber SSH link from `mainpc`.
The vendor source archive is 563,770,368 bytes with SHA-256
`a0570125239885fbcc9b8aee994d564f02e100d65b072f94b1f4e085c5a67fe4`.
Both builds use this same pinned source snapshot. Vendor submodule `.git` entries
were excluded; this is not a claim that the full hosted recursive-submodule
preflight ran. Lute 1.0, glslc shaderc 2026.2 and clang-format 20.1.8 were also
copied from the main PC. The documentation check's genuine historical baseline
was transferred as a Git bundle rather than synthesizing history.

The [binary identity list](AdvancedPhysics20261202/binary-identities.json) binds
the affected executables. Showcase Engine SHA-256 is
`f0a9ecf11a4bfd64b8e4b2d712b0e52e99073963c7d2df46afd65c64274e6a01`.
Each performance run records the exact benchmark executable hash and arguments.

## Correctness and lifecycle

The final CTest JUnit receipt (original private evidence retained outside this public source snapshot) has
**20 tests, zero failures and zero skips**, 12.03 seconds total. These are affected
integration suites, not every possible repository/hosted-CI target:

- Full foundation and GameSession suites.
- Rigid backend, soft body, fluid, quality and native mechanical vehicle suites.
- Exact sample control lifecycle and articulated cable suites.
- Mechanical replication and ordinary replication suites.
- Spatial domain, transfer, construction, imported collision mesh and authenticated protocol suites.
- Gameplay possession/session and physics EditorHost authoring suites.
- Existing rigid-query and soft-body benchmark smoke checks.

The full output (original private evidence retained outside this public source snapshot) retains numerical
checks and lifecycle diagnostics. Examples include real vehicle suspension,
curb/ramp/dynamic contacts, motor driving and braking; mutation rollback; retained
constraint identity; resource-denial retry; capacity-saturated no-op retirement;
breakage callback safety; actual Luau authority denial; persistence; in-flight
soft result merging; target destruction before save; fluid batch failure and
900-step equilibrium. A 14-body/13-joint cable holds maximum attachment error
0.0154839, loaded height 3.15777 and post-impulse displacement 0.723653 across its
bounded 420-step run, with teardown/rebuild checks. These are fixture measurements,
not arbitrary mass-ratio or stiffness guarantees.

The initial failed CTest receipt (original private evidence retained outside this public source snapshot) and
output remain. They include fixture mistakes (testing trusted native setters as
if they were untrusted Luau, and moving a soft target outside the DataModel) and
the real Gravity metadata defect. Corrections preserve authority enforcement and
strict pose comparisons. The [replication analysis](../CurrentArchitecture/AdvancedPhysicsReplication.md)
retains the source, wire and live-pose controls: final server angles are 0.349943
and -0.399738 for targets 0.35 and -0.4. There are 33 checks using real session,
codec, scheduler and replica code over simulated transport, two initial clients
and a late third client. This does not qualify physical GNS or multiplayer vehicle
driving, prediction, deformable vertex streaming or cross-platform lockstep.

## Editable native showcase

The reusable builder and policies are in
`samples/PhysicsMechanicalSystems`. The editable ordinary GASP project is
`E:\GargantuanPhysics\PhysicsLab`; the separately instrumented acceptance project
is `E:\GargantuanPhysics\PhysicsLab-Qualification`. Both were saved and reopened
through production EditorHost, then executed by the matching native engine.

The [final Play receipt](AdvancedPhysics20261202/showcase-terminal-qualified.json)
passed in 7.781 seconds, including confirmed session stop and a final diagnostic
drain. The vehicle moved through native motors; the flag deformed while retaining
two rigid pins; the segmented cable held its load; opted-in boxes generated 40
fluid samples without deferred bodies; and 20 temporary body/disabled-constraint
create/destroy cycles completed. There were no error diagnostics through teardown.
The earlier failed authoring receipt remains: references assigned before world
membership were corrected in the actual example sources.

The [960 by 540 native GPU Play capture](AdvancedPhysics20261202/showcase-terminal-qualified.png)
was visually inspected. The image shows the pool, flag, vehicle, mechanical and
cable stations; the marker depicts a flat test surface rather than a water
renderer. Pixel SHA-256 is
`4889dce57c8b22f78f1d7263e9a9eb57f7fc00e1620b25d9cbda4926fe19f18c`.
Interactive arrow-key policies are supplied, but automated native motion and this
capture do not establish manual multiplayer driving quality.

## Matched performance comparison

The final run manifest (original private evidence retained outside this public source snapshot)
contains 30 successful runs: three alternating baseline/candidate trials across
five existing workload families. Raw outputs and
[the aggregation](AdvancedPhysics20261202/final-performance/performance-summary.json)
are retained. No campaign compilation ran during this final measurement window.
It remains a shared Windows workstation, without pinned CPU affinity or a
dedicated idle OS. The baseline is the published source above, with matching
dependencies, compiler and build options.

The table reports medians of each independent run's reported quantiles in
milliseconds, **not pooled percentiles**. Activation contributes three repetitions
per size/mode per trial; cloth comparisons use five warmup and 30 measured frames.

| Workload | Baseline P50 / P95 / P99 | Candidate P50 / P95 / P99 |
| --- | --- | --- |
| Dense 128-body contact | 0.0132 / 0.5181 / 0.5692 | 0.0134 / 0.5373 / 0.5824 |
| 32 coincident legacy welds | 0.5031 / 0.5307 / 0.5485 | 0.4959 / 0.5438 / 0.6370 |
| Hinge/slider | 0.0010 / 0.0086 / 0.0132 | 0.0012 / 0.0092 / 0.0150 |
| Four 4K cloths, synchronous | 13.5805 / 14.4666 / 14.8655 | 13.5327 / 14.4218 / 14.6831 |
| Four 4K cloths, jobified | 3.6952 / 4.0969 / 4.1421 | 3.6825 / 3.9071 / 4.0470 |
| Four cloth plus four rubber bodies | 3.7311 / 3.9998 / 4.0665 | 3.7188 / 3.9941 / 4.1144 |
| 512 bodies / 511 legacy welds | 7.6335 / 12.6292 / 15.7796 | 8.1408 / 12.6150 / 15.5510 |
| 512 anchored disabled-touch bodies | 0.0031 / 0.0034 / 0.0037 | 0.0032 / 0.0035 / 0.0038 |

Results are mixed. In particular, 512 representative rigid bodies have baseline
P50 2.5180 versus candidate 3.3077 ms, despite P99 7.3019 versus 7.1416 ms; 256
representative bodies have P99 2.4294 versus 2.9985 ms. These differences and the
32-weld tail increase are retained. No universal speedup or statistically isolated
cause is claimed. The heavy assembly's median reported maximum is 17.9752 ms
baseline and 17.5143 ms candidate: a universal 16.7 ms budget is not qualified.

The first comparison's 512-weld P99 increase (14.9843 to 16.6084 ms) triggered
source review and a compatibility change: legacy WeldConstraint keeps its prior
normal-capacity admission history, while JointConstraint retains live tuning.
Initial adverse, repeated legacy-control, exploratory and final receipts all
remain. The exploratory phase overlapped another target's compilation; only the
separate final phase is described as having no campaign compilation.

## Existing worker scaling

Benchmark-only `--workers=1..8` selects the existing bounded XPBD JobSystem;
production default policy is unchanged. The
[worker summary](AdvancedPhysics20261202/worker-summary.json) measures the same
four independent 4K cloth jobs on the final executable:

| Maximum workers | Actual workers | Jobs per frame | Step P50 / P99 ms |
| --- | --- | --- | --- |
| 1 | 1 | 4 | 14.0923 / 15.5100 |
| 2 | 2 | 4 | 7.2661 / 7.5791 |
| 4 | 4 | 4 | 3.7680 / 4.0847 |
| 8 | 8 | 4 | 3.7843 / 4.2504 |

Four workers show useful task scaling here; eight cannot create more independent
bodies. Dispatch, wait, solver, collision, result, memory and backlog fields are
in the raw JSON. Invalid counts 0, 9 and malformed text were rejected. This does
not claim rigid-body solver parallelism or create another executor.

## Remaining operating boundaries

Documentation integrity passed with 700 documents, 85 declarations and zero
errors during packaging; the final evidence commit refreshes the inventory again
after the last receipts are included. Staged source and prose diff whitespace is
checked separately; captured output retains original trailing spacing and CRLF
bytes for its SHA-256 evidence and is excluded from that source-style check.
A whole-file clang-format 20 dry run reported formatting differences, including
inherited sections; its failed output is retained and is not recorded as a pass.
The hosted class-generator formatter is pinned to 21.1.8, so this local dry run
does not replace that CI check. Runtime sources remain frozen at the measured
implementation commit; no broad formatting rewrite is included in the candidate.
Full hosted CI, Linux/macOS, physical GNS, internet sessions and compatibility
execution on the moving external owner branches were not run.

Known limitations include native reaction thresholds omitting axial servo spring
impulses, no independent spring force cap, one-way rigid/soft pins, no tearing or
soft self-collision, a rigid-link cable approximation, bounded eight-cell Box-only
buoyancy and an unqualified arbitrary wave provider. These are documented public
boundaries rather than disabled acceptance checks. The foundation and handoff
identify Studio visualization, Groundwork source composition and future water
provider work explicitly.

## Portable retained idle-performance method

The retained `AdvancedPhysics20261202/method/MeasureIdlePerformance.py` now takes explicit existing output and baseline/candidate binary directories:

```text
python AdvancedPhysics20261202/method/MeasureIdlePerformance.py --output OUTPUT_DIRECTORY --baseline BASELINE_BUILD --candidate CANDIDATE_BUILD
```

Use the original declared benchmark binaries and immutable matched profiles in an admitted owned execution environment. The cases, trial order, iteration counts, binary hashing, raw outputs and nonzero-exit oracle are unchanged. Directory/tool placeholders are not configured here; the method does not install inputs or prove a fresh qualification. Original results below retain their original source identities.
