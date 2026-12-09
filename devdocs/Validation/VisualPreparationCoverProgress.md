# Stable future cover preparation

This correction follows a demonstrated native full-game product livelock in
`CompletionIntegratedJourney02` on Engine`d64c9ce78`. Its trace contained87,338
records with zero drops. It passed the pause/input controls and acknowledged
construction/Terrain edits, then failed the60second ground coverage phase at
10/27roots with the full19/19canonical collar. No renderer byte, source payload,
worker failure or other admission denial event explained that stalled phase.
The failed aggregate result remains retained. The trace SHA256 is
`1033e7bec6b3645d4bd5269d4e166d94b3adfa1cdac0ef2e81804062c98df825`.

Of1,581`SourceHierarchyPrepare` spans, generation1177 at visual key
`(-1,0,-6,Level0)` repeated1,013times from51.157 to111.973seconds, consuming
12.826seconds of worker elapsed time. Exact transition-work sequences alternated
506times between faces`{2,4}` and505times between`{1,2,4}`. The additional face1
neighbor was`(0,0,-3,Level1)`. These were successful preparations, not repeated
rejections. Only five publication commits occurred; the last was at62.816seconds.

The old closure selected its first preparation from an intermediate cover, then
rolled whole roots back for other missing/rejected dependencies. A single tile's
prepared signature was overwritten for the old retained neighbor configuration,
then the next optimistic cover requested the new configuration again. This both
wasted native work and could prevent an overlapping procedural result from
finding an idle completion window before its unchanged30second request deadline.

## Correction and bounds

Publication first closes a stable **future target** using hard conditions:
source/root availability, coverage, balance, proof/refinement, rejected transition
signatures and compatibility with genuinely retained old roots. Preparation
candidates reset whenever that hard target changes. Missing preparation does not
itself roll this target back. One immutable neighbor snapshot is selected only
after that closure reaches its fixed point.

The actual publication cover then temporarily holds whole roots with unprepared
target members. It independently retains the original coverage/balance/neighbor,
cut/derived and exact signature checks before publishing any ready subset. These
temporary holds never retarget the selected preparation and never become source
or planning facts. Two adjacent changing roots can prepare both new signatures
and install together; preparing only against the final old retained cover would
instead suppress work without establishing forward progress.

No multi-variant mesh cache, new worker, queue expansion or larger byte allowance
is introduced. Main's candidate key vector is bounded by the existing tile-record
count. Its payload headroom preflight includes that vector and concurrent neighbor
vector metadata; referenced immutable source allocations are already accounted by
the existing retained graph. The key allocation is released before either work
or pending-publication admission. A selected neighbor allocation moves into the
work owner before its Charge preflight, or is discarded before an unrelated
publication admits. Scratch headroom is never reused as simultaneous owner
capacity. An insufficient allowance fails closed with an
explicit capacity diagnostic. Existing source/override/issuer/cancellation,
publication stale checks and atomic renderer/collision ownership remain unchanged.

`gargantuan_sourceresidencytests --visual-preparation-cover` exercises the shared
whole-root hold component with two adjacent changing cohorts, distinct old/new
neighbor sets, an already-prepared new signature, and both roots eventually
publishing after exactly one preparation per remaining signature. It also checks
that genuinely unavailable source roots remain hard constraints and that a new
source-ready target drops old temporary holds. This component control is not a
substitute for the affected actual gameplay replay. The implementation lane ran
source/diff checks only; focused native controls and the failed journey's affected
phase must be rerun by the owner before claiming native resolution.

### Rejected worker admission

An independent final source review also found a preexisting lifetime defect in
`Prepare`: after publishing Active/Loading, copying the definition, constructing
the queued function or native JobSystem submission could throw. No worker would
then set Done, so even timeout cancellation could not collect that owner. A
private submission fence now covers all those operations. Rejection requests
stop, marks failure stage14 and publishes Done with release ordering. Active and
its immutable pins remain until the ordinary Main collection path; no failure
counter is incremented in the catch. Existing generation/issuer/source checks
decide whether that current Loading record becomes Failed exactly once, while
superseded owners retain their existing stale treatment.

The Work owner holds an alias of raw input data until Main collection. It creates
no duplicate buffer; the existing captured4/8MiB work reservation covers that
input, and normal Main cleanup explicitly releases the alias. Successful worker
completion still publishes Done only after its local input reference is reset.

`gargantuan_sourceresidencytests --visual-submit-rejection` exercises the private
fence with an actual stopped JobSystem and a throwing capture-allocation control,
plus success and retained-input/release controls. It does not add a public fault
injection API or establish full native gameplay recovery from a failed scheduler.
Native execution remains owner-controlled; source/diff checks alone do not close
that qualification.

## Separate expiry and large-distance dispositions

Journey02's cumulative visual failure count first changed0→1 immediately after
the35second pause. It changed1→2 approximately45.4seconds after resume, while the
preparation oscillation continued. The trace has no explicit expiry event, so
the second failure cannot be labeled a pause expiry as a measured fact. Source
code retains the30second native token deadline; `Complete` is Busy while a native
preparation/publication owns the slot. The existing game retries failures once
after a>20second suspension gap. Native retry changes state/generation but does
not erase the cumulative failure counter. Neither counter is cleared here.

The separate`CompletionViews1024-03` failure had1,202unique extraction generation
keys and1,696preparations, with at most13repeats per key. It emitted273forced-plan
denials near the then768payload-leaf capacity, while canonical collar completion
and ongoing extraction continued. This is distinct planner/refinement capacity
and unfinished-work evidence. It does not establish a converted-renderer byte
cap failure or justify an arbitrary numerical increase. Its failure, actual seed
and short-pose scope remain separate from the Journey02 livelock correction.

## Journey04: stationary coverage remains open

The owner reports Native24 Journey04 traversed 2,048.64 m in 91.5 seconds without
a Compute error, then failed the 60 second Far stationary coverage requirement:
12/27 roots, 33/33 collar, 18/18 scenery, zero visual failures and no capacity
flag. This is a failed overall journey with useful successful subchecks.

The retained trace has 262,144 records and 197,073 dropped records. It ends at
159.3187095 seconds, before the Far stage around 203 seconds. It cannot establish
the cause of the final failure. During the last 1.5 seconds of receipt samples,
fixed position, collar and physical resources coexist with targets changing
518→512→517→513 and leaves 398→392→396→392. Source-generation counters continue
advancing while physical cache misses/hits stay fixed. This supports investigating
visual replanning/regeneration; it does not prove the previous preparation
oscillation recurred. No algorithm or limit change follows from this evidence.
The retained trace SHA256 is
`af39a238529c6d5da62f91e44096d038b5ac6b1d88e359a1083b8a245d19db69`;
the receipt SHA256 is
`17c1064c4da7886fb3efacb81ac47295b9e694474f7d474f0c195111f22804dd`.

### Bounded diagnostic supplement

`GARGANTUAN_WORK_TRACE` builds add fixed storage for three arrays of at most 27
root records and two small summaries. These retained diagnostic bytes are charged
by the existing source payload accounting. There are no mesh/neighbor pins or
new queues. Non-tracing builds omit the supplement. Events keep the existing
fixed-field schema and process trace capacity. Summary events emit only when
their values change; each root emits only when its first blocker, reason,
generation or diagnostic neighbor fingerprint changes. The fingerprint hashes
ordered face/key/generation identities and is never an authority/cache/admission
key or a cryptographic equality proof. Churn counters advance only during the
recording window; they
never drive selection, timing, readiness or admission.

The supplement requires the bounded delayed-window trace checkpoint
`34bbd20e5becf9117c0c12eca68e842379030ca8`. `trace::Recording()` checks the enabled
record buffer, inclusive monotonic capture start and available record capacity.
Additional inventory/root scans, neighbor fingerprint construction and dedup
state updates are skipped when tracing is disabled, before the window opens,
and after the buffer fills. Disabled tracing also skips the extra clock read.
The first in-window observation therefore emits the current state rather than
inheriting unexported pre-window summaries. Existing Append overflow accounting
is unchanged; the helper only suppresses optional diagnostic producer work.
Focused trace tests cover disabled, pre-window, inclusive-start and saturated
producer gates without sleeps. These controls are authored, not executed by
the implementation lane.

The event fields below use existing `id`, `related`, `x/y/z`, `units` columns:

| Event | id | related | x/y/z | units |
| --- | --- | --- | --- | --- |
| SourceHierarchyPlanEpochs | face epoch | forced epoch | optional epoch / optional splits / forced keys | certificate count |
| SourceHierarchyPlanInventory | Ready | Requested | Generating / Loading / Failed | record count |
| SourceHierarchyPlanTargets | payload leaves | proof leaves | payload-retired / derived-retired / published | active bit 1, pending bit 2 |
| SourceHierarchyPlanChurn | recording-window records added | recording-window records pruned | pruned-Ready / root count / 0 | 0 |
| SourceHierarchyCoverageRoot | blocker generation | root level | root coordinate | source reason |
| SourceHierarchyCoverageBlocker | blocker generation | source reason | blocker coordinate | blocker level |
| SourceHierarchyFutureRoot / ActualRoot | neighbor fingerprint | root level | root coordinate | cover reason |
| SourceHierarchyFutureBlocker / ActualBlocker | blocker generation | blocker level | blocker coordinate | neighbor fingerprint |
| SourceHierarchyFutureCover | 0 | missing preparation count | wanted / retained / blocked | 0 |
| SourceHierarchyActualCover | 0 | 0 | wanted / retained / blocked | 0 |

Source reasons retain the existing mapping: 0 selectable, 1 missing record,
2 Requested, 3 Generating, 4 Loading, 5 Failed, 6 retired fallback awaiting
children. Cover reasons are 0 no recorded mismatch, 10 proof refinement,
12 stale physical cut, 13 retired derived geometry, 14 neighbor/preparation
mismatch, 16 retained geometry incompatible with the proposed neighbors,
17 missing immutable preparation input, 19 whole root held by closure. A held
root can have reason 19 without a final per-tile mismatch: the earlier hard
closure iteration already rolled it back. Existing gate/neighbor events retain
the hard incompatibility evidence. All-root source blockers supplement the
existing required-collar-root diagnostics; they do not grant readiness.

The next owner-controlled observation should start near the stationary stage
using the separately implemented bounded trace start delay, preserving the
original failed receipt/trace. Native execution and actual gameplay remain
owner-controlled. This supplement is observation only and claims no fix.

## Journey05: exact tail observations and current-resource reuse

The delayed Native25 trace contains 124,911 records, zero drops, and spans
180.0005141–258.593219 seconds. SHA256:
`114a66d84f57e4bafd748121691ed144b9a3937d2860fc2956cb277384699831`.
The receipt SHA256 is
`ff1faa2d245a81efaf9ded35f35f917b22e3bffeaa03cdf14415536d98a52219`.
The journey again fails Far coverage after 60 seconds (16/27 roots, 33/33 collar,
18/18 scenery, one cumulative visual failure and no capacity flag). No native
worker failure or admission-denial event occurs in the recorded window. The
single failure cannot be attributed to a native worker from these events;
generating-token expiry remains a separate possible cause, not a proven fact.

After 200 seconds there are 964 extractions at 964 unique level/coordinate
addresses, 1,437 preparations, and 52 publication commits. Thus this window does
not demonstrate repeated source extraction at the same address. Proof leaves
increase to 480; many pruned Ready records have become proof-only terminals.
Certificate count ends at 1,741, below its 2,048 limit. Forty-seven actual
transition-refinement events request 35 level-1 and 12 level-2 coarse refinements.
These are genuine additional cohorts and cannot be hidden by declaring all
record churn a livelock. Measured elapsed sums after 200 seconds are 20.581 seconds
Compute, 4.567 seconds preparation, 2.517 seconds Main Publish and 2.430 seconds
planning. The stages overlap; their sum is not the critical path.

There is also repeated presentation preparation. For generation 4562 at
level-0 `(1,-1,-72)`, the same neighbor fingerprint `7225346894217959216`
alternates with the empty-goal fingerprint `14695981039346656037` seven times
between 232.1 and 246.1 seconds. The record prepares 16 times in the full window.
The trace does not record exact per-tile publication membership. Its final
derived-payload retirement does not exclude an earlier base-only publication,
so these events alone do not establish how many repetitions can reuse an actual
current renderer resource. No dominant-cause or complete recovery claim follows.

Source review identifies one avoidable case: a tile has an actual published
geometry/signature and one dirty prepared variant for a different neighborhood.
When the target returns to the exact already-published neighborhood, the previous
code compares only the dirty cache signature and overwrites that useful future
variant by preparing the old goal again. The correction can instead classify
that exact selected current resource as retained. It does not retain an
unselected volume, add another mesh variant, or relax contour compatibility.

Reuse requires all of the following: current source/runtime epoch, exact tile
generation and source revision recorded at actual publication; Ready and not
MustRefine; the same live renderer mesh identity; unchanged published clipping,
fine-render dependency identities and physical coverage; no proof
refinement; and exact ordered published neighbor identities for the proposed
cover. Source-revision equality is conservative even for unrelated edits. An
edit/invalidation, physical replacement, new source lifetime, changed generation,
withdrawn resource or mismatched neighborhood denies reuse. There is no assumption
that PublicationDirty means only a neighborhood change.

Actual commit records immutable provenance and renderer identity. Existing
retained publication stamps pin and revalidate those facts; CollectPublication
rebuilds the cover using the same reuse predicate before atomic admission. The
one prepared future variant stays dirty and intact until its intended cohort
can publish. Existing source/override closures, physical dependencies, renderer
identity, cancellation, budget accounting and whole-cohort rollback still apply.
The extra scalar provenance is included in existing Tile/stamp size accounting.

`gargantuan_sourceresidencytests --visual-preparation-cover` adds a bounded
component regression: an adjacent root alternates source availability and
preparation holds 32 times, then completes. The compatible current tile remains
while its future variant survives; no reverse preparation is needed and the
16-child final cohort advances. Negative controls reject empty/stale lifetime,
generation, revision, physical provenance and unpublished-resource reuse, and
pending-cover reconstruction uses the same predicate. These component controls
are not actual game qualification; focused native execution and the affected
stationary journey remain owner-controlled and required.

## Journey06: completed-source admission

Native27/production `21dd6be1d0258be743b0b7f3f218baf637fa3746` traversed
2,049.13 m in 92.953 seconds, then still failed the 60 second Far requirement
at 23/27 roots. The endpoints differ slightly; this is not an identical scheduling
or camera capture isolating a numerical speedup. After 200 seconds, extra future
preparations fall 473→379 and maximum preparations per generation 16→5, consistent
with the intended published-resource reuse. Genuine generation continues: 987
unique extractions, 51 transition refinements and 21 publication commits. End
inventory has 21 Requested, one Generating and one Loading record. Three roots
have fresh Requested level-0 descendants; compatible whole-cohort closure holds
neighboring coverage. There are no worker-failure/admission-denial events. The
final receipt sample reports zero visual failures; that value does not rewrite
other runs' cumulative failures.

The complete delayed trace has 121,862 records, zero drops, range
180.0155866–257.0128747 seconds, SHA256
`01534685db351c083a3b21b3486cbd16ae1d86ca32bf2f15fe47fbe73d294558`.
Receipt SHA256:
`99c791466ef967e0d8ec1b76b8f105520bd95b366f7444e20557bdd0f2f4ff6b`.
After 200 seconds Compute execution totals 20.0166 seconds, but gaps between
successive one-VM jobs total 36.9159 seconds (median 17.0465 ms, p95 101.5746 ms).
These are observed idle gaps, not all attributable to one cause.

One specific completed-result obstruction is demonstrated. Compute finishes at
248.7766216 seconds; the next job begins at 249.4032526, a 626.631 ms gap. That gap
contains 17 future-preparation dispatches and one publication. Inventory retains
one Generating token while Loading alternates as native jobs complete. The
outstanding extraction starts at approximately 249.403757 seconds alongside the
next Compute job. A second 546 ms gap has 12 preparations and one publication.
At that recorded revision the game had one Compute pool/producer coroutine: it polls its finished result,
then repeatedly calls Complete while Busy before taking another token. Source
code previously collected finished native work and immediately scheduled another
presentation owner before that retry opportunity, repeatedly stealing the slot.

The correction remembers only the validated Busy completion's bounded identity.
It retains no data and launches no work. Once native work has actually drained
and the plan/collar are current, it preserves a strict 8 ms grace anchored to the
FIRST actual free/eligible native slot, followed by at most one due Main opportunity before
another optional owner is queued. Same-identity retries cannot extend that clock
or rearm a consumed offer. If its provider never retries, the source step after
the grace's due opportunity resumes native scheduling. The existing producer's
5 ms task wait therefore remains eligible even with sub-5-ms hosted ticks.
This is a scheduling bound, not a hard real-time native-call guarantee. Expired or
retired identities cannot hold the slot. Physical preemption/reset, accepted
completion and explicit failure clear the metadata. Original admission, source/
override, issuer, payload-size and resource guards remain. The payload ledger
charges the fixed metadata. `SourceHierarchyCompletionHandoff` records the due
opportunity's generation/level/key, not completion/readiness; a successful retry
during the earlier grace can consume the token before that due event.

The verified native call graph matters: Engine.Step runs WorldRoot.StepPhysics
and PollTerrainWork(true), whose UpdateTerrainSourceDemand calls SourceResidency.
Step and Visual.Step, before Engine's final ScriptEngine.Step. That pumps Compute
then ThreadEngine.Step and its due task.wait continuations. Hosted post-draw
Engine.PollSourcePreparation instead calls PollTerrainWork(false), Runtime.Poll
and SourceResidency.Consume; those update verified support/physical packets but
do not call Visual.Step, so cannot spend a visual handoff opportunity. Standalone
uses a 60 Hz simulation cadence independently of presentation. The Editor can
tick faster; the fixed grace addresses its shorter timing. Arbitrary trusted
manual repeated StepPhysics calls are not promised to run a Lua scheduler.

`gargantuan_sourceresidencytests --visual-completion-handoff` adds deterministic
lifetime/deadline/one-offer controls plus actual FIFO-worker barriers, queued
native plane geometry, a Busy result, issuer denial and an assertion that another
publication cannot steal the offered slot. A no-retry case requires publication
to resume after the bounded grace and due opportunity. Synthetic clocks prove
the exact counterexample Busy t0/t5, native drain t6, retry due t10: fast steps
at t8/t9 must retain the slot, and the unchanged grace ends inclusively at t14.
Repeated Busy cannot extend that boundary. The initial `9048e7dab` first-Busy
policy failed this independent source review; it was not composed or executed.
The correction preserves that reviewed failure separately from native evidence. Repeated
actual Runtime.Poll/Consume calls model the hosted post-draw path before a
scheduled 5 ms retry; they cannot spend its handoff. Unknown/wrong-size/foreign
completions must create no hold. Existing overlap controls exercise policy/physical/issuer/
destruction cancellation. A queued, owned FIFO sentinel proves actual worker
completion rather than guessing its duration; markers retain safe lifetimes
through failed-test cleanup. These are authored controls, not execution claims.
Focused native checks and an affected journey remain required. Preserved proof
metadata is also in `Work/Journey06CompletionHandoffEvidence.json` in the isolated
implementation worktree. No complete Far recovery is claimed.

The subsequent [two-request candidate](VisualTwoRequestPipeline.md) extends this
metadata to two identity-scoped FIFO entries. It preserves the first-free grace
and sticky one-offer rule per identity; new claims and a peer's termination no
longer clear the remaining entry. The single-producer description above records
the workload that justified this follow-up, rather than a permanent game
architecture requirement. Native29/Journey07 still failed Far coverage; no
throughput or complete coverage recovery follows from this source change alone.

## Separate legacy surface-frontier fixture

`CompletionPublishedReuse01` accidentally used an unrecognized flag and entered
the default suite. Its surface-frontier failure remains retained, together with
the same isolated failure under the correct `--visual-frontier-repro` flag. The
earlier fixture submitted one raw native voxel without a source demand. Since
`e6cf731f53`, source-backed presentation intentionally hides raw fine chunks until
all source support is verified; the test's claimed visible seed was therefore
absent. This legacy sparse-source path is independent of hierarchical reuse.

The test-only correction establishes constant demand through the actual source
owner, responds with the same flat-plane recipe for physical and visual requests,
and requires a nonempty verified physical render snapshot before starting its
unchanged elevated camera/FOV and six-second frontier check. Pages and revision
are captured after that setup, so additional physical admission/source edits
remain prohibited during discovery. No visibility bypass, raw-render seed or
production discovery change is introduced. The affected native rerun is still
required; a consistent flat physical halo can expose a separate one-ring frontier
gap, which must remain a product failure if reproduced rather than weakening the
same discovery assertion.

The first corrected-fixture rerun stopped at an added request-kind assertion:
legacy sparse visual callbacks retain the original two-field request shape and
leave the later hierarchical `Visual` hint false. That hint cannot distinguish
these legacy visual tokens from physical requests. The test now waits for actual
physical setup drain and checks stable Required/Ready/Admissions plus zero
Requested/Generating/Loading/Admitting/Retiring/Failed/Jobs after each token claim.
It retains the page/revision checks and unchanged discovery assertion. This is a
test expectation correction, not a production request expansion or a passing
frontier result; the failed receipt remains retained.
