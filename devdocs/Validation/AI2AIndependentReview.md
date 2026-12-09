---
status: qualified-with-explicit-scope
owner: independent-population-review
reviewed_on: 2026-12-04
baseline_revision: bb2e2564d
---

# AI Foundation 2A independent review

## Scope and evidence boundary

This review starts from the actual final qualified AI1 checkpoint `bb2e2564d`.
The [AI1 resumed independent review](AI1ResumeIndependentReview.md), original
qualification history and frozen 75-case corpus retain their own source and
execution scope. They are not rerun merely to repeat completed evidence.

The reviewer did not author production implementation, lifecycle policy, fixture
or benchmark code, and does not own the worker. This lane reads implementation,
current Character/physics/population authority, fixture logic and retained raw
qualification evidence. It edits this report only. Successful compilation, source
inspection and actual executed acceptance facts are separate evidence classes.

**Independent verdict: QUALIFIED WITH EXPLICIT SCOPE.** The reviewed native
resident-Part embodiment lifecycle/API, authored and compiled-package execution,
bounded service and narrow headless networking gates have actual passing evidence.
R1–R9 have the scoped closure recorded below; no native blocking finding remains.
Dormant-count tail-latency independence remains conditional because adverse
original comparisons were not reproduced in bounded repeats and remain unattributed.
This is not a universal latency, graphical presentation or production-NPC capacity
qualification. An authored regression or an older binary alone does not close a gate.

## Architecture assessment

The selected boundary is appropriate for this foundation: persistent AI1 records
remain the individual owner; sparse native embodiment entries own temporary body
association and transition generations; actual Instances, canonical assets,
physics and Character admission keep their existing authority. No fake Player,
per-person Folder, second population store, native NPC behavior aggregate,
replication replacement or navigation implementation was introduced.

Main-only Server capability checks remain at the public binding. Conditional
record revisions, population scope/slot/generation, monotonic embodiment epochs
and actual Character ObjectIds have distinct roles. Logical position writes are
rejected while Preparing/Embodied/Retiring owns physical placement or accepted
pose synchronization. Game bytes and scheduled activities remain in the existing
record. Normal demotion preserves intent and captures accepted pose; cancellation,
removal and shutdown clear intent. Optional game state projection is explicit game
composition, not an implicit Engine health/property codec.

Native service visits sparse demand, not all persistent records. Separate activity,
transition and movement quotas preserve the existing due-work category. Count and
visit caps are hard admission bounds; elapsed budgets are cooperative. Clone,
serialization, physics, resource resolution, destruction and a Lua callback can
overrun an elapsed target. The template byte ceiling is checked after serialization
and therefore does not bound transient serializer allocation.

Placement deliberately supports a finite fully resident ordinary-world tier. The
world/template/asset traversal caps fail closed. This is not a general streamed
collision-readiness or navigation system. Capsule occupancy includes noncolliding
Character RootParts at admission; existing Character movement semantics still own
motion afterward. Crowd avoidance and general Character-to-Character motion
collision are not inferred from that placement check.

Initial controller facts are zero-velocity/up-normal/grounded defaults, rather
than a complete sampled slope classification. The first ordinary movement refreshes
actual contact facts. Current flat-ground evidence must not be promoted into a
slope/controller qualification. Same-body asynchronous intent staleness is also
not automatically rejected by embodiment epoch: game-owned versioned tickets must
be checked on Main without yielding before assigning intent. SetIntent itself
does not advance RecordRevision.

Authored save/reopen uses the separate authoring graph. Existing serialization
still includes a non-Archivable node itself while omitting its descendants, so
marking a runtime Character non-Archivable does not guarantee its complete absence
from an arbitrary explicit runtime-graph capture. Runtime checkpoints remain
unsupported; the authored persistence proof does not imply checkpoint support.

## Findings and required closure

| Finding | Demonstrated source path and consequence | Required closure |
| --- | --- | --- |
| R1: reentrant hierarchy callbacks could supersede promotion | `EmbodimentManager::Implementation::Promote` attached a provisional body through `SetParent` and then committed association without rechecking the accepted transition. Existing ChildAdded/DescendantAdded callbacks can cancel the Preparing epoch, destroy/reparent the candidate, alter record state or change geometry synchronously. The earlier code could overwrite accepted cancellation with Embodied or associate an unavailable candidate. | Revalidate current transition/epoch, stopped state, latest record, candidate liveness/identity/model/parent and placement after attachment. Retire a rejected provisional graph through bounded owned cleanup. Execute callback regressions for cancellation, destruction, reparenting, record mutation and changed geometry. |
| R2: owner-vector invalidation during service | `StepPopulationBindings` iterated `Binding.Populations` by iterator/reference while the new native service could fire graph callbacks. A callback calling `Population.new` could reallocate the same vector, invalidating both iterator and current owner reference. | Pin BindingState and a snapshot of shared owners before service. Recheck current owner membership and runtime state, and remove retired owners by a fresh lookup after callbacks. New owners receive their first allowance next turn. Execute a callback that creates another population and verify both owners retire. |
| R3: ordinary graph presence did not prove collision availability | The old `CheckWorld` admitted Part by class alone. Query preflight flushes pending physics, but failed ordinary body creation/update is retained for retry rather than making every query fail. The initial Anchored+Kinematic counterexample was disproved: `WorldRoot::DescribePart` normalizes Kinematic off when anchored. A zero Size extent is the narrower candidate because the public Size property has no positive-range constraint while backend body validation rejects nonpositive extents. | Use a narrow owning-WorldRoot proof of current generation-safe Part admission after the existing safe point, without exporting backend IDs or duplicating physics validation. Require actual zero-extent failure, repair and removal execution before marking this lead closed; do not label the disproved flag combination a runtime defect. |
| R4: initial burst service evidence was incomplete | The benchmark intentionally holds its scheduled-work callback until all initial bodies finish. Its startup phase cannot prove activity/interaction service during the large pending burst. Churn later mixes work, but is a different condition. | Add a narrow actual Engine workload with pending promotions and independently scheduled urgent/ordinary work. Require causal completions and finite transition recovery while preserving revision-conflict rejection. Describe startup benchmark phase honestly. |
| R5: reopened authored driver was removed before execution | The first integrated test reopened the authored project and then destroyed its saved Server Script before exercising a native-supplied Lua driver. It proved template/reference usability and that driver, rather than the actual saved sample initialization and convention. | Execute the saved sample Script in a separately reopened actual Engine through repeated embodiment periods, and assert meaningful activity/body progression. Retain the targeted test driver separately for precise negative controls. |
| R6: support exclusion could hide child obstacles | A pilot correction excluded the downcast support through `RaycastParams.FilterDescendantsInstances`; that API excludes its entire subtree. A wall Part parented under a Floor support could disappear from clearance. Ordinary queryability/group filtering also differs from the existing Character controller's collidable geometry filter. | Use existing native controller-query filter semantics and an exact support-body exclusion inside WorldRoot, not hierarchy exclusion. Execute a child-of-support obstacle and a nondefault-group collider; preserve the existing Character movement owner. |
| R7: a plain DataModel Folder was not a nonruntime template role | The first convention put PopulationAssets directly under DataModel. Existing replication relevance and client Character materialization exclude inherited `SchemaServicePolicy::Replicated` templates, not arbitrary non-WorldRoot folders. A plain Folder has no such policy, so its authored KinematicCharacter can become an unintended runtime Character candidate. | Use the existing ReplicatedStorage owner/convention, require that inherited supported template role at native admission, preserve ordinary structural template publication, and qualify exactly one actual runtime body through materialization/retirement/replacement. Do not change network ownership or fake a Player. |
| R8: clone lost supported runtime capsule dimensions | Existing CapsuleRadius/CapsuleHeight are runtime fields, while SerializeClone visits saved properties. Promotion used the template's nondefault dimensions for placement but deserialized native defaults into the candidate, then rejected the mismatch. Valid nondefault templates could therefore never complete admission. | Capture validated dimensions and restore them onto the detached candidate before parenting; retain final dimensions/placement revalidation. Qualify custom dimensions through actual promotion, clearance/occupancy and repeated embodiment. Do not silently change existing schema persistence: saved definitions need game-owned authored tuning if custom runtime dimensions are reconstructed after reopen. |
| R9: dense churn callback failures escaped benchmark success checks | The C1 and C2 S3/C500 moving-churn case each prints 127 `Signal error: ... Churn admission denied: PlacementBlocked` lines while exiting zero. Its callback throws on a supported density denial, and generic Signal errors bypass the Host Error callback; `Test.Errors == 0` therefore does not prove clean execution. | Preserve these diagnostic cases. Handle expected placement refusal as explicit bounded game-policy retry/denial telemetry; fail qualification on unexpected callback exceptions or stderr. Rerun the corrected dense case and any benchmark comparison whose fixture changes; do not relabel exit-zero as error-free qualification. |

## Measurement review requirements

The new corpus independently varies record count, scheduled work, embodied count,
movement, ordinary Part complexity, rig/animation activity, churn, density,
partition count and initial burst size. Matched dormant comparisons require the
same executable, fixed simulation interval, warmup, sample count, active demand,
physical tier and movement policy. The retained AI1 benchmark is a separate
regression corpus; do not mix its minimal movement driver with new embodiment
results in a single matched comparison.

Equal requested counts are not automatically equal delivered work under a
cooperative movement allowance. The matched review must compare actual movement
admissions, maximum service gap and scheduled completions as well as EngineStep
p95. If a larger-record case performs fewer physical admissions, a similar p95
alone cannot establish independence for equal executed work. The frozen AI1
exact-movement corpus remains a distinct useful control.

The native sparse metadata byte total is a conservative container/node estimate,
not an allocator census. Process-private and Lua-heap stage deltas are actual
observations but include policy bookkeeping and allocator/cache effects at that
stage. They are not pure Character object bytes. Lua Process/movement timings
include native boundary and physics work; they are not isolated VM instruction CPU.
Queue observers execute after measured EngineStep and have separate timing.

The fixture uses completion-driven rescheduling. Its delivered throughput and
lateness do not establish an external fixed-arrival-rate capacity guarantee.
Window completions and per-partition counts must be distinguished from lifetime
native counters and warmup. Transition queue age and service gaps use accepted
simulation time; native stage timings and EngineStep distributions use wall time.

The optional imported rig has two joints and three vertices. Its semantic Prompt
keeps pose evaluation meaningful under a headless renderer. It is a separate
bounded CPU tier, not a representative production humanoid/rigged NPC cost and
not proof of GPU upload, pixels, animation presentation or Rendering8 compatibility.

## Studio and rendering handoff

The existing Studio owner confirmed no negotiated population/embodiment consumer,
no runtime individual selection/locate bridge and no generic authored Attributes
editing seam in its frozen candidate. AI1's native UIA authored Folder proof
cannot become an AI2A runtime UI claim. The proposed stable individual ticket and
separate generation-safe real-body target belong to the existing owners; this
campaign must not fabricate ObjectIds or implement competing Explorer/Properties.

Rendering8 supplied no qualified compatible pairing for this baseline. Its moving
prepared-resource candidate is not imported. Existing canonical CPU asset checks,
Animator execution and any later graphical proof must retain distinct scopes.

## Actual execution reviewed

The C1 native receipts under
`remote/Runtime/native-qualification-20261205024401` were inspected directly.
All three executables exited zero, with no timeout and process-local ErrorMode 3.
The integrated executable SHA-256 was
`0cbda3c63e03940efc00baecf7266119d1d6bc685e626cfc8137650f78c59c40`;
the network executable was
`c6a6329861e79a995eb0fbeab8863f84ae28e8dccabe79a4ea9d438a32248371`.
The native output seal reports unchanged inputs and zero failures. The independent
code-equivalence receipt binds 896 normalized source inputs to implementation
commit `a00f8c1b332355250dce5bb84f0ccd727371ff4c`; its recorded input manifest
SHA-256 is `6c73a7be1ea804db609494d2941e33809098d3d922dad59e17876d5a11937ba4`.

That exact C1 integrated run executed the disk-reopened targeted settlement,
actual saved Server driver, six reentrant callback modes, failed ordinary collider
readiness/repair/removal, support-descendant/controller-filter controls, unsupported
plain-Folder definition role refusal, and mixed urgent/ordinary work while a
400-body promotion burst remained pending. The saved driver produced 1,001 people,
5,790 completed activities, 72 promotions, 72 demotions and maximum 24 physical
bodies. The pressure control completed all 48 activities while preparation remained
pending, with 24 urgent/24 ordinary, exactly 12 per partition and no more than eight
promotions per Engine turn. Pause, finite drain and complete owner retirement were
asserted in that run. Stderr contains the expected zero-extent collider creation
failure; it is not an unhandled test failure or evidence for the disproved
Anchored+Kinematic hypothesis.

The C1 network run exercised three representations of one unchanged individual
through actual GameSession structural materialization, existing Character state
publication, motion and retirement using one SimulatedNetwork client. Exact source
ObjectId/epoch observations changed across representations; accepted and client
positions converged in each cycle. It reports 126 accepted Character publications
and zero native population owners/records on the client. This is headless existing
protocol execution, not physical transport, pixels or custom-dimension prediction.

The C1 default-capsule matrix contains 69 successful fresh-process cases and one
unchanged benchmark binary. Initial raw review confirms all stable cases had one
progress entry per physical body. Across the three matched trials, each 1,000- and
100,000-record condition delivered exactly the same work: 6,000 moves at C10,
60,000 at C100, 150,000 at C500, and 10,000 scheduled completions. C500 service was
budget limited to approximately 30 Hz per body (maximum 33.333 ms service gap),
rather than the 300,000 moves a 60 Hz-per-body workload would execute. That cadence
must accompany its cost. C10/C100 maximum gaps were 16.667 ms.

C1 remains preserved historical evidence for the default-capsule implementation.
R8 was discovered after that corpus; the consequential correction is separately
committed as `21176b0f9f4c090674c49adc6d2b011c7825f840` and measured as C2.

## Final C2 correction verification

The reviewer independently rehashed all 897 committed input blobs against
`qualification-code-equivalence-C2.json` and `source-local.json`. The only allowed
normalization is CRLF to LF for non-NUL source. There were zero mismatches. The
input manifest SHA-256 is
`aabe5f9c14150fdce737581833d88e8a05ecc2be4ceecbd5ac8fb71c8b4cf461`.
The remote final input/output seal binds that manifest and the exact C2 code
commit to the actual build outputs.

All six receipts in `remote/Runtime/C2-native-qualification-20261205030013`
exit zero without timeout, use process ErrorMode 3 and match the unchanged output
seal. The integrated/dimension executable SHA-256 is
`39ada3a11c4847368b2cd3303294754c238d14c4ca47ed49dfd8b7d29aad0869`;
the network executable is
`f2e9d79b39f90f0df3432d47b56646e3c72ee9023ce03634d61fd96403ee17d5`.
The full Engine binary is
`3d8f6c5aec80e6ead5fbd55ba2da11dedc4184b6f7172834f1293a0bbda7cc10`.

The C2 integrated run repeats the actual saved driver counts, all six reentrant
modes, zero-extent collider repair/removal and 400-promotion/48-activity pressure
control described above. It also executes the custom radius 0.75/height 6 control
through saved ordinary attribute reconstruction, admission, clearance against a
ceiling and a differently sized unmanaged occupant, actual Character movement,
demotion and fresh-generation reembodiment. Identity, data, partition, fidelity,
zone, pending activity and intent continuity are asserted by the fixture. The
dedicated dimensions-only run has empty stderr; both it and the full suite pass.
The prior old-core reproduction reports Denied/PlacementBlocked, but also contains
a separate authored runtime-module bootstrap error. That mixed receipt is retained
as diagnostic history, not used as a clean standalone negative qualification.

R1 through R8 are closed for this source and supported resident-world tier by
the reviewed corrections and actual C2 controls. R4 and R5 were qualification
gaps, not asserted production defects. R3's withdrawn flag-combination hypothesis
remains distinguished from the executed zero-extent case. C2's actual network
test again completes three separate Character associations, 126 accepted Character
state publications and zero client population records.

## Final C2 scalability evidence

All 69 cases in `remote/Runtime/matched-embodiment-C2-20261205030112` have
exit-zero receipts, an unchanged executable and zero output-seal failures. This
does not mean all 69 ran without callback failures: the independent stderr audit
found R9 in the S3/C500 moving-churn case. The other 68 cases have empty stderr.
The affected case has 202 native denial counts, mean physical count 480.847
(minimum 450), 368 completed churn promotions and 422 demotion requests. Its
distributions remain useful diagnostic observations, not a clean full-workload
qualification. C1's corresponding stderr has the same 127 exception lines.
The
benchmark SHA-256 is
`6863f3a4fe4c9a5e0391bb59f02917dca01525d50991699076ccf242796c52ea`.
The reviewer checked every per-case plan argument against its process receipt and
all twelve ordered result dimensions, then compared the complete per-case stdout
JSON object with exactly one aggregate JSONL object. All 69 C1, 69 C2 and 18 C2
frozen-regression objects agree with their respective receipts and aggregates.
The reviewer also independently recomputed Count/Min/p50/p95/p99/Max/Mean from seven retained
sample arrays per case, with zero distribution discrepancies. Every case retires
native population/embodiment owners and animation registrations to zero. Actual
stage memory observations remain attributed as described above; post-GC residual
process-private bytes are explicitly not a full physical-heap leak test.

All three matched 1,000/100,000-record pairs at each body tier deliver exactly
the same work: 6,000 moves at C10, 60,000 at C100 and 150,000 at C500; every case
completes 10,000 activities. Physical counts remain exact. Maximum service gaps
are 16.667/16.667/33.333 ms respectively. Median paired EngineStep p95 deltas are
-0.3, +26.2 and +146.7 microseconds, with median ratios 0.9993, 1.0159 and 1.0364.
None crosses both the predefined +50 microsecond and +10% descriptive threshold.
Individual trials do vary substantially, so this is a bounded experiment rather
than statistical proof of equal CPU cost.

Across all 69 cases the maximum movement gap is 33.333 ms, maximum observed pending
transition age is 116.667 ms, post-service queue age is zero and maximum delivered
activity lateness is approximately 5.2 ns of simulation-time rounding. Churn's
complete round-trip latency also includes the explicit minimum residence/cooldown
and serialized destruction/preparation; for C500 with eight extra Part descendants
its p95 is 3.10 seconds. A small instantaneous pending age does not imply a short
whole churn cycle. Native and movement elapsed limits remain cooperative, with
atomic batch work able to exceed a wall-time target.

The 18 C2 frozen-AI1 regression receipts all exit zero without timeout using the
single runtime-benchmark SHA-256
`00c198a26672ddf9833cf3c88a3ad812f5f8499b9eff2a598b07a299ce641c5b`.
Its A100/C0 dormant-count comparison does cross the descriptive threshold:
paired p95 deltas +73.6, +94.0 and -21.4 microseconds. The median is +73.6 us,
ratio 1.4543. This result must not be suppressed by the other flat comparisons.
The six cases deliver the same 10,000 window completions, exactly 2,500 per
partition, 14,859 lifetime selection visits, 100 pending activities and zero
post-service queue age. Median step time is similar, while the elevated tail
largely appears within the Lua population Process/callback wall interval. There
is no observed backlog or fairness loss, but those facts alone do not disprove
a tail-cost effect.

The bounded unchanged-binary confirmation is retained separately under
`remote/Runtime/dormant-confirmation-C2-20261205032046`. Its six actual receipts
use that same runtime-benchmark SHA, 120 warmup/600 sampled ticks, matching plan,
receipt, per-case stdout and aggregate dimensions, and empty stderr. Recomputed
paired p95 observations are 144.5 to 153.1, 150.0 to 151.5 and 152.9 to 150.8 us:
deltas +8.6, +1.5 and -2.1 us, median +1.5 us/1%. Work, selection visits and
partition completions remain identical. The adverse original tail effect was
not reproduced in this bounded repeat, and its cause remains unattributed.
A later conflicting worker build began after the original corpus; it cannot
explain that earlier result. There is no proven host-noise or source-defect cause.

## Guarded benchmark and package follow-up

The test-only R9 correction guards all three fixture callbacks with bounded
exception capture and explicit native failure. It admits only typed known refusal
outcomes into a game-owned retry state machine, with at most eight transition
attempts per tick, at least 0.25 simulation seconds between attempts and dependency
advancement before another blocked/conflicted request. Retry counts, reasons,
actual physical counts and unfinished cycles remain explicit. A requested body
pool is not a guarantee that every requested body is simultaneously physical.
The original C1/C2 erroneous dense cases remain rejected diagnostic history.

Under `remote/Runtime/R9-probes-and-package-20261205032752`, all three actual
negative guard probes exit one with their respective Population, Churn and
Animation category and bounded diagnostic; no uncaught Signal error escapes.
The positive dense pilot has empty stderr, zero callback failures, 600 consistent
attempt samples and a maximum eight attempts per tick. It completes 432 cycles,
with mean 481.667/minimum 450 physical bodies and 47 cycles unfinished at the
window boundary. Its 196 native denials are all attributed to RevisionConflict;
PlacementBlocked is zero, so this pilot does not execute the new blocked-retry
branch.

The complete final Schema 2 corpus is
`remote/Runtime/matched-embodiment-C3-final-20261205032942`, using unchanged
benchmark SHA-256
`027baab46c40e391af6915d3b2dbc147cbc761c8507ad7c7c4b508217d0eeca3`.
All 69 receipts pass the new uncaught-error gate, exit zero without timeout and
have empty stderr. Independent checks again reconcile every plan, receipt,
twelve result dimensions, complete per-case stdout object and aggregate JSONL
object, plus seven distributions per case from their raw arrays. Callback failures
are zero. Every churn case has 600 consistent attempt samples, at most eight
attempts per tick, and native denial counts fully attributed to typed outcomes.
All native owners and animation registrations retire to zero. R9's callback
failure accounting is closed by those actual controls and negative probes.
No PlacementBlocked outcome occurs anywhere in these final 69 cases. Consequently
the retry branch for that reason remains source-reviewed only; actual native
placement refusal/recovery is covered by the separate native controls. Neither
the final dense case nor its pilot proves blocked-policy retry recovery.

The reviewer also compared 900 local inputs with the R9 recorded source manifest,
including all 897 previous native inputs, the new package fixture, staging CMake
script and analyzer. Zero normalized-byte mismatches were found. That manifest's
SHA-256 is `8392e1f4bf8710cc0fe360be504aadb7ee5482e300b22e85fedc3fa5f2f47b06`.
Native production source remains `21176b0f9`; final commit mapping includes the
follow-up fixture, staging and report changes separately.

C3's matched dormant comparisons deliver exactly the same work in each pair:
6,000/60,000/150,000 movement admissions for C10/C100/C500, 10,000 activity
completions, exact physical counts and maximum gaps 16.667/16.667/33.333 ms.
Median paired p95 deltas are -5.1 us (ratio 0.9878), +27.2 us (1.0172) and
+386.2 us (1.1078). The C500 condition therefore crosses the predefined materiality
threshold: individual paired deltas are +653.9, +386.2 and -274.0 us. This adverse
observation is retained even though C1/C2 embodied comparisons did not reproduce
it. It cannot be dismissed as fewer delivered movements or a changed physical
count. The maximum observed pending transition age across final cases is
166.667 ms.

The bounded C500 confirmation is separately retained as
`remote/Runtime/dormant-physical500-confirmation-C3-20261205034217`. All six
receipts use the same final benchmark SHA, match their planned/per-case/aggregate
dimensions and objects, have empty stderr and zero callback failures, and retire
owners/animation registrations to zero. Each delivers exactly 150,000 movements,
10,000 activities, 500 physical bodies and a maximum 33.333 ms movement gap.
Recomputed paired p95 observations are 3496.8 to 3402.6, 3328.3 to 3404.1 and
3370.8 to 3343.7 us: deltas -94.2, +75.8 and -27.1 us, median -27.1 us,
ratio 0.9920. The original adverse C500 tail effect was not reproduced in this
bounded repeat. Both original adverse comparisons and both unchanged-binary
confirmation slices remain separate evidence. No universal dormant-cost or tail
independence claim, and no causal host-noise explanation, is justified by these
mixed observations. Source inspection establishes bounded sparse service rather
than a dormant-record execution scan; it cannot eliminate cache/allocator/OS
effects on the observed wall distributions.

The new staging correction adds the two optional population modules to the
existing runtime distribution module list, preserving that owner's hashing and
admission. The actual package control builds a trusted compiled package using
the real staged distribution, relocates it and makes its captured disposable
authoring path unavailable. It validates/loads the sealed package, asserts a
package-rooted world with no authoring Filesystem and a preserved RootPart
reference, then runs 720 actual headless Server-domain Engine steps. The receipt
reports 1,001 people, 5,790 activity completions, 72 promotions, 72 demotions,
maximum 24 physical bodies and zero surviving population/embodiment owners.
Its executable SHA-256 is
`906cefb6f1392728dd223115c2941fa2290375ea738eb69449d1c77ea8cff67b`;
stderr is empty. This proves relocated compiled runtime execution through
PackageBuilder in the native harness. It does not launch the graphical Player
executable or make every repository source asset globally inaccessible.

## Qualification limits and next foundation

The accepted native tier is bounded, fully resident ordinary Part collision with
supported KinematicCharacter definitions under ReplicatedStorage. Initial contact
facts are provisional, elapsed budgets cooperative and custom capsule dimensions
runtime-only/server-qualified. The rig is a tiny semantic CPU fixture. Dense
churn can retain logical individuals while bodies await admission; neither a
requested pool nor observed headless timings guarantees production crowd capacity.
The new PlacementBlocked retry-policy branch has no executed final-corpus outcome.

Authored persistence and relocated compiled runtime execution pass. Arbitrary
runtime checkpoints, GPU presentation, physical networking and the absent Studio
population/embodiment consumer remain outside this verdict. Preserve the existing
Studio ownership handoff and generation-safe individual/body ticket contract.
AI2B should add bounded versioned navigation requests and game-owned intent tickets
on these existing owners, with cancellation/retirement and measured route-following
cost. It should not treat this milestone as proof of streamed collision readiness,
general physical promotion or a full agent behavior/navigation framework.
