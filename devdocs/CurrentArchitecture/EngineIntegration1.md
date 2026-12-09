---
status: integration-candidate-unqualified
owner: engine-integration
date: 2026-12-08
---

# Engine Integration 1 ownership reconciliation

The single isolated candidate starts from qualified Renderer12 `ddb68a650`,
already a descendant of actual main `81fca069` and accepted physics merge
`5b6782e`. It conditionally composes the twelve AI-authored commits from
`6aa752a14..c191a76d8`, preserving each historical origin. Selected native
and sanitizer controls passed as described below; this document does not grant
general gameplay or product-pairing qualification.
The December physics-authored delta `b7313088c` and evidence `6cc58ecc4` are
subsequent inputs; their older combined Groundwork branch is not imported.
The selected Terrain delta is recovered from `9139dec798..06d5376d85`, then
pruned to Legacy as described below. Each source epoch retains separate native
and runtime evidence. Product pairing and broader sanitizer coverage remain gates.

## AI and Compute lifecycle

ScriptEngine remains the VM owner. Existing ComputePool/ComputeJob userdata tags
retain their ordinals; Population is appended. Both libraries remain registered,
with their independent capability checks. Neither owns the other subsystem.

Main calls StepPopulationBindings once after StepTweens and before ordinary
PreSimulation. Shutdown first closes population admission and cancels/joins its
owned navigation work while the pinned VM and existing services are alive;
then existing Compute shutdown/reset proceeds, followed by BlockGrid handles,
persistence, tweens, threads, remotes, signals and the VM's existing teardown.
No callback may outlive its owner. Selected composed native and actual
instrumented cancellation/reentry/shutdown controls passed at runtime source
`84fce4fa6`; further ownership changes require revalidation.

`ProcessEmbodiments` pins the exact binding owner across its synchronous game
callback. After unwinding it clears the processing guard and returns `Stopped`
if the VM, binding or population retired, before charging elapsed work or emitting
policy diagnostics. A replacement binding never receives the retired callback's
quota debit. The live `game:Destroy()` control pins only the VM and checks one
actual admitted body, callback completion, empty inventories and a harmless
subsequent Engine step. Its live native regression and composed sanitizer
successors passed; source correction alone was not treated as qualification.

Population logical records, temporary Character bodies, simulation partitions,
gameplay zones, navigation grids, Terrain regions and renderer residency retain
different identities and owners. Native CharacterMotion and ExactExcludedPart
query filtering is not a new public raycast/schema capability. Admission requires
the existing current accepted resident Part collision proof. Renderer readiness
does not grant physical, navigation, canonical or durable readiness.

The resident flat-navigation capture rejects unsupported geometry across its
bounded Workspace inspection, including dynamic/rotated/non-Box colliders;
embodiment also rejects source/nonempty Terrain, BlockGrid and colliding meshes.
Use focused supported fixtures rather than relaxing these restrictions to make
one demonstration contain every subsystem.

## Current authored module evidence

Historical AI2D's saved PopulationDemand fixture contains older AI2C policy
modules. Its old authored/package evidence is preserved with that scope. The
integration copy is refreshed with the existing RefreshScene.py from the current
four runtime modules. Exact embedded source equality is sealed before new
save/reopen and compiled relocation controls. Refreshing a fixture alone does
not pass those runtime gates.

Renderer defaults, FXAA quality recipes, optional TAA/LOD, canonical collision,
31-shader closure and F11 exclusion remain inherited. No research scheduler,
quality controller, physics backend or new navigation tier is introduced.

## Selected Terrain source and removed modes

SourceResidency, SourceVisualResidency and their existing Terrain JobSystem remain
the owners. The Progressive dispatcher, waiting queue, execution credit and pump
are absent. Visual immutable work submits directly to that existing JobSystem;
SourceVisualWork retains its once-only rejection and typed collection contract.
Numerical intake and Plan/Build/baseline exceptions during physical busy state
are absent. Ordinary regional overlap, shared immutable reads, indices, batching,
mixed/elastic preparation, terminal holds and idle immediate height admission
(at most two attempts/two milliseconds per Step) remain selected Legacy behavior.

Unset or `Legacy` service policy and unset or `Disabled` removed flags are
accepted. An explicitly different policy, or enabled/unknown removed flag, returns
`EditStatus::Unavailable` before runtime allocation; it does not throw, silently
select another mode or create workers/collision demand. Compatibility DTO fields
`ProgressiveServiceEnabled` and `VisualNumericalIntakeAllowed` are false, and
`VisualDispatchWaiting`, `VisualDispatchSubmitted`, `VisualDispatchMetadataBytes`
are zero. `TakeSourceRequest(nil/true/false)` retains its existing selector
validation and `GetSourceStatus` remains a bounded physical observation.

Player visual-distance observation is a weak scoped demand observation. Explicit
`GetObservedSettings` refreshes that observation; ordinary pacing/audio/preferences
retain cheap `GetSettings`. It does not own saved settings, mutation or renderer
resources. Source pause revokes unfinished generation claims while preserving
completed useful results and their original timestamps/currentness.

RenderProjection records operation indices in the existing bounded transient
operation table, with the same nodes and alignment and at most one size_t extra
per value. Lookups require the exact Create/Update kind. F9 fine/variant bounds,
topology/vertex revisions, skin restrictions, prepared domains and primitive
validation remain authoritative. RenderPublisher keeps F12 prepared-resource
ownership; Terrain only adds its existing publication-estimate trace scope.

## Physics and authority order

WorldRoot remains the rigid/soft coordinator. Source-world simulation coverage
and unsupported dynamic-role checks precede impulses, fluid forces, rigid Step
and deformable forces. Fluid configuration is separate from visual policy;
renderer readiness grants neither collision, movement, navigation nor durability.
Rigid attachment targets are sampled after rigid publication for copied XPBD
inputs. One-way coupling, servo reaction omissions and bounded Box-fluid
approximation retain their existing documented limitations.

## Resources and qualification

See the [resource register](../../docs/architecture/ResourceLimits.md). Subsystem
allowances are not reservations against one aggregate Engine budget. Physical,
display, converted, prepared, logical and device byte counts have distinct owners.
Canceled/draining work remains charged until release. No aggregate worker fairness
or frame deadline follows from independently passing subsystem tests.

AI02 (`063cacc23`) passes nine selected Windows CTest entries and three actual
authored/reopen/relocated compiled-package controls. Its live movement callback
destroys the game, returns Stopped, empties inventories and permits a harmless
later step. These first-composition receipts did not by themselves qualify
Terrain/physics, sanitizer, graphical, physical-network or Studio-product
acceptance. Historical foundation runs retain their original source/runtime
identities.

Package job/progress/cancellation capabilities remain mandatory. Distributed
Player and dedicated Server package capabilities are independently advertised
from their actual staged capability files. GNS-off qualification must positively
verify absence and refused/no-output distributed publication; it cannot treat
that optional capability as mandatory or fabricate a marker. Server restoration,
audience isolation, private Terrain rejection and corruption controls remain
unconditional. Short isolated temporary roots avoid the existing Windows output
path ceiling without changing its validation or the package format.

Composed05 at production runtime source `84fce4fa6` passed the full Windows
build, 244 of 248 selected headless registered tests and the unchanged strict
Windows package/privacy assertions. Four GPU registrations require a separate
offscreen profile. The other four failed headless cases received named trace,
fixture or tool-profile successor controls that passed. The original failed
test verdicts are retained. On Linux, the actual instrumented core and affected
bindings passed 25 of 27 selected
controls; the two original failures were a trace configuration omission and a
240-second package CTest timeout. A full source-residency rerun with an active
trace passed with 861806 records and zero drops. The unchanged strict Linux
package/privacy assertions passed in a separate 347.80-second diagnostic run.
The sanitizer-only CMake deadline successor registered 480 seconds and passed
the actual strict CTest in 342.73 seconds against the unchanged instrumented
package binary. Ordinary configurations retain 240 seconds. The original
timeout remains a failed historical result; exact production CI/toolchain
coverage remains a separate gate.

On Windows the original full traced source-residency run overflowed the 1 MiB
test stack. A selected CDB reproduction localized the fault to the compact
collar fixture's large local face buffers. The fixture-only successor
`ab3581114` moved those buffers to heap ownership; only its test target was
rebuilt and the full traced registered test passed in 55.68 seconds. No
production runtime source or sealed binary was changed by that successor.

The exact sealed `84fce4fa6` development kit passed five named offscreen
Windows/Vulkan GPU fixtures, including the packaged two-Character resident
FirstCompleteGame with its explicit High/TAA request. A matched 1000/100000
logical-record demand pair passed with 100 active records/bodies/queries and
identical completed/outstanding work in its stationary planning-only mode.
Its Step timings do not measure a simultaneous Terrain/render/AI aggregate.
The supported Groundwork Legacy profile passed fresh public EditorHost authoring,
the 512 m visual-horizon / 2048 m Flight functional journey, path-preserving
saved reopen, private package Build/Validate/Inspect and a relocated fresh-profile
headless Player. Its functional contract requires coherent publication and
physical traversal controls; optional distant quality is not under a strict
convergence deadline. The saved reopen and relocated Player use distinct data
owners, so this is not a migration or arbitrary old-save compatibility claim.
The first wrapper attempts that rejected unlisted bytecode and ordinary Win32
long-path access remain retained failed evidence; corrected fresh attempts
passed without changing the successful project's original bytes or runtime.
