# Bounded central source producer

## Explicit pause revocation and terminal-report classification

The current native candidate revokes external generation claims at the effective
offline gameplay pause edge, before holding gameplay time. It advances native
generations and preserves accepted native work, collision and publication.
No deadline is extended and no historical failure counter is reset.

After resume the producer still drains every retained numerical result. A
confirmed Stale completion retains its existing stale classification. A false
FailSourceRequest boolean is recorded separately as PipelineRejectedFailures;
the bool API does not expose its rejection reason, so this is not asserted to
be confirmed Stale. Accepted producer failures and API exceptions still warn and
increment PipelineFailures. Queued job ownership remains charged until drain.

The actual-module35s control saturates16slots/8jobs, distinguishes8rejected
terminal reports from8confirmed stale completions, verifies no retained data/jobs,
and preserves accepted fault/API-denial reporting. Existing pipeline, physical
handoff and demand-priority controls pass. Composed native/address pause and
actual35-second host recovery pass in both512m/1024m profiles, with zero sampled
source/scenery failures and fresh near/far saved reopen. Prior deliveries remain
unchanged. See CampaignCompletion.md for the complete current-scope record.

## Progressive physical handoff (December5 continuation)

The selected16-slot/8-VM saturation control reproduced a priority gap: all
optional numerical slots could remain held after native physical demand revoked
their source tokens. The producer now reads lightweight physical status only
while it holds optional noncanceling work. Explicit requested/generating/loading/
admitting/job counters trigger numerical cancellation; claimed/ready buffers
retire immediately, but queued jobs and slot
reservations remain until terminal Poll. No canceled result is admitted or
reported as a source failure. Native tokens, readiness, deadlines, heap/IO quotas
and publication authority are unchanged. The actual-module test covers required
air and volume behind16optional slots/8jobs and complete cancellation drain.
Required-Ready is deliberately not used: known authoritative air may count as
Required without a corresponding Ready record. Its zero-work counterexample is
covered. Corrected Authored14 passes both512m/1024m progressive journeys and
near/far saved reopen, followed by private packaging and installed headless
smoke. These are functional outcomes, not an isolated throughput gain or smooth
performance certification. Earlier Authored13 remains separate evidence.

Exact nearby BlockGrid batches offer service after the existing6ms soft Lua
target, preserving96-command/24576-cell limits and ordered recipe output. A
single native Fill/Commit is indivisible. The150-command control checks elapsed
and command slices, exact content and retirement after yield; no hard frame
ceiling is implied.

Current logical scenery uses two native tokens/two cooperative drivers,
16shared prefixes and six shared visual reads. The two nominal remaining native
IO slots are not a protected critical reservation across all consumers. Bounded
definite-Busy retry in region/journal/lot operations handles backpressure;
uncertain writes retain reconciliation and are not retried.

Earlier timestamped calibrations below are historical, including their old
four-read/two-millisecond settings and overbroad headroom wording.

Latest scenery calibration (23:34UTC): two native source tokens now pass focused
lifetime/paging/expiry/invalidation/issuer/bounds controls. The game shares16
prefixes and6visual durable-read slots, leaving2of the native8owner operations
for its serial exact loader and guarded writer. Each recipe has a3ms cooperative
slice (two fit the existing6ms soft target). Dispatch rechecks validated copied
cache entries to avoid duplicate queued reads;4096entries/16384rows and all
durability/currentness rules remain. Main geography additionally uses the exact
lazy6422528-byte BaseValues cache. Complete ordered recipes and persistence
controls pass. Actual1024m Terrain now completes, but combinedGround remains
failed on scenery (latest150/162); Native09/Authored09 Journey217 is pending.
Earlier paragraphs retain their original calibration scope, not current defaults.

## Logical scenery request pipeline (2026-12-05 candidate)

The separate visual-only BlockGrid producer now uses two cooperative Main
request drivers. One tile's durable override read can overlap another tile's
deterministic recipe slices. This is not parallel VM/DataModel access. Both
drivers share the existing sixteen resumable-prefix bound and the persistence
module's global four-operation visual window; exact loads/edits retain their
existing native operation headroom. Each recipe retains its two-millisecond
cooperative slice (two drivers can supply two slices per scheduling opportunity).
Same-key requests serialize through a bounded live-driver key guard. LRU/revision
cleanup never discards another in-flight driver's prefix. Busy/Stale retry,
ordered recipes, complete baseline then durable overrides, native admission,
regional invalidation, pause, stop and epoch checks remain mandatory.

Actual Native08/Authored05 Journey212 reaches complete current1024m Terrain
within Ground, but combined60s fails with82/162scenery tiles. Its completed-root
diagnostics report70.975s storage elapsed (including pause),1.473s recipe active
elapsed and32.466s recipe suspension. These overlapping wall diagnostics do not
measure thread CPU. The old single driver serialized storage waits and recipe
slices. The new bounded pipeline requires controller/lifecycle/persistence
controls and unchanged actual-game acceptance before adoption.
Native08 still permits only one Generating source request: actual Journey213
therefore improves little (84/162scenery at60s, Terraincomplete) despite two
game drivers. Controller overlap mocks do not qualify that native seam. The
paired candidate must admit two distinct native tokens, preserve all original
issuer/expiry/paging/invalidation/resource controls, and pass actual gameplay.

`InfiniteRegions` owns one passive Main-only `SourceProducer` and one producer
coroutine. `SourceComputePipelineDepth` accepts 1, 2 or 4; the default is 2 with
one 64 MiB Compute VM. Explicit two/four-VM options each retain64MiB per VM;
the cooperative no-pool path always uses one producer slot.
The new module is explicitly included by `Tools/BuildProject.py`; it is outside
the isolated numerical capture graph and Bootstrap does not start it separately.

Two slots let a second numerical job progress while an earlier decoded result
waits for native completion admission. This is one VM, not two concurrent
generator VMs. Native claims remain physical-first. The central owner polls all
owned jobs and attempts Ready physical results before optional visual results.
Within each class, the oldest Ready result gets the first attempt. A still-queued
or canceling older job does not block a later Ready result. Each Step snapshots
at most the configured depth and attempts each Ready candidate once. A Busy
token retains its exact decoded buffer and original sequence for the next Step,
while other Ready candidates may attempt native admission in the current Step.
This preserves oldest-eligible fairness without allowing a permanent Busy head
to hide independent work. Native admission still decides Busy, Stale or success;
no Game readiness check grants authority or acknowledges native publication.

A consumed Compute `DeadlineExceeded` can retry its immutable numerical input at
most twice, after25ms then50ms backoff, while the original native claim deadline
still permits it. The finished job has already drained before resubmission; the
same slot and aggregate reservations remain charged. Native admission, source
commit and persistence are never retried by this policy. Retry execution/queue
time is recorded separately. Memory/module/runtime/output failures are terminal;
there is no numerical Main fallback or extended claim deadline.

An exhausted or unclassified producer failure during ordinary pumping now invokes
the existing stopped-streaming product outcome and closes the producer. Prepared
ground retains the existing frontier guards and session menu. Long-pause recovery
still drains its captured claims before the existing one-shot native retry, with
the storage/epoch guards intact. This is not a generic automatic retry policy for
all asynchronous native decoding, collision, scenery or uncertain durable failures;
those retain their explicit native failure contracts and remaining audit scope.
Focused source controls and full composed gameplay are separate qualification.
The default never claims a third slot. An explicit depth4 experiment feeds the
selected one/two/four VMs with a wider bounded frontier, requiring the native
four-token checkpoint (and four-worker checkpoint for four VMs). Depth selection
itself changes no sample, VM/executor count, heap quota or
deadline. The native token ceiling is independent of the single Active
extraction/publication owner. This option is not yet adopted or qualified.

Each slot owns only its fixed request fields and one state: an encoded input
awaiting Submit, a submitted job, or decoded data awaiting Complete. Public Poll
consumes the result; the job and temporary result are released before decoded
data is retained across Busy. A canceled job retains its slot until terminal
Poll drains it. Retirement cancels jobs, releases Game roots and closes the pool;
native Close retains cancellation and resource reservations through actual worker
drain. A retired epoch cannot claim, complete or fault old source work. Native
Complete remains the token/epoch/stale fence, and its Busy result retains the
exact data buffer. Worker faults are reported once through FailSourceRequest and
never generated through a Main fallback.

Known air uses only the unchanged shared sampler predicate and validated
GenerateRequest path. Physical/visual layout, source recipe, packing, storage,
durable overrides, collision and source authority are unchanged. Main-only air
counters remain separate from the latest successful cumulative worker snapshot;
submission order prevents reverse-ready polling from regressing that snapshot.
Per-request field, execution, queue, await and completion elapsed totals can
overlap across two slots; their sum is not wall critical-path time or frame CPU.
Numerical stage clocks stay unavailable on the isolated path.

## Owned buffer allowances

The volume-only input remains at most200 bytes. The exterior-enabled union is
at most288 bytes:156 GEH1 header bytes, a four-byte seed length and up to128 seed
bytes. Decoded data is at most `35^3*6 =
257250` bytes. With the existing 18 counter lanes the encoded result is at most
`16+257250+18*8 = 257410` bytes. Each slot reserves the conservative named-buffer
allowance `288 + 2*257410 + 257250 + 4096 = 776454` bytes; two slots plus a4096
byte coordinator allowance total1557004 bytes. Depth4 has a conservative
valid-codec allowance of3109912 bytes including
its coordinator. Four native IO leases total8404992 bytes, separately from
these Lua buffers and independent VM heaps:64MiB default,128MiB for two,256MiB
for the explicit four-VM experiment. The process cap remains4slots/256MiB. The actual
default remains one VM64MiB/depth2; no combined-process-memory claim is implied.
The exterior result is15880 bytes
and fits the same union bound. The two encoded allowances
cover native output and a Lua Poll copy; decoded input/output overlap is also
included. Metadata allowances bound the retained fixed tables/token strings;
they are not measurements or a Lua allocator ceiling. Cached sampler state,
unreachable GC allocations, native source reservations and VM memory are separate.

The public Compute result boundary is independently 1 MiB. A malformed result
can be copied by Poll before this module rejects its codec length. That fault
transient does **not** fit the smaller valid-codec allowance: the diagnostic
reports its observed encoded size separately. The native IO lease remains
`2*1MiB+4096` per submitted job, at most two by default or four in the explicit
frontier experiment, independently of the VM quota.
At most one Lua Poll result is live at a time; a conservative two-copy 2 MiB
fault allowance is reported separately. Releasing roots does not assert that GC
or native drain has completed. Busy and cancel inspection exposes only bounded
metadata, without data/job handles.

## Validation scope

The optional depth8 policy retains at most eight owned inputs/results under the
same per-slot buffer and native IO allowances. Each Fill still admits at most
four new claims; the original two-pass completion/refill limit and physical-first
oldest Ready order remain. It requires a paired native eight-claim runtime and
does not change VM, heap, transfer or retained Compute-job limits. The game default
remains depth2. New pure controls exercise eight permanent Busy results, physical
priority, complete reservations, first-pass claim bounds, ninth-slot rejection and
close. Native/gameplay acceptance remains separate.

`Tests/SourceProducerPipeline.luau` executes the actual producer against a fake
scheduler/transport with unchanged numerical kernel outputs. It controls delayed
and reverse-ready results, oldest Ready ordering, bounded all-Busy and permanent
Busy heads with eligible later results, physical priority, stale completion,
canceled drain/close, worker faults, oversized output, Submit backpressure, depth
1/2/4 and no-pool ownership. A mixed ready-buffer/pending-job close checks exact
cancel/drain ownership. These December3 controls are authored for parent-run
qualification; no new run or gameplay gain is claimed here. This verifies
ordering and Game roots, not actual
worker overlap, runtime memory peaks or throughput. `SourceKnownAirBypass.luau`
retains byte/layout and actual producer air/fault controls.
`SourceProducerAuthoring.py` statically checks normal authoring inclusion and the
volume-only isolated capture graph. The exterior implementation adds its three
pure codec/sampler modules to that same single-VM capture, retaining the old
volume input/result bytes. It is not enabled until the native public source is
configured; integration acceptance is pending. The composed native two-request, overlap,
publication and public binding checks pass. The affected sanitizer supplement
passes with its mixed-object instrumentation limits; original fixture setup
failures remain retained. Native30 managed Journey08 still fails Far coverage,
so no complete-journey improvement is claimed.

A private two-VM comparison430ad6f preserves two central slots and64MiB per VM.
Its focused native replay checks all597 requests and149030100 packed bytes,
including exact per-request lattice lengths, observed execution overlap and
actual final drain. It passes; individual VM peak is28,569,750 bytes. That is
neither an aggregate heap measurement nor a gameplay pass. Matched Native30
Journey09 remains incomplete at26/27 Far roots and18/30 collars, versus25/27
and18/33 for the one-VM arm. Effective flight21.95 versus21.43m/s does not justify
adopting two VMs as the solution. Production retains one VM; see
[acceptance and exact scope](CurrentAcceptance.md).

## Native47 scaling and Amdahl limits

The owner's parallel-generation review is retained as input, not a measured
scaling prediction. For one fixed critical-path workload, use
`T(N) = S + C/N + H(N)`: serial/dependent work, parallel computation and added
overhead. CPU density of one stage does not identify the whole-route parallel
fraction. Far's failed60s window is censored, not its complete execution time.
The review's80% scaling-efficiency illustration is distinct from an Amdahl
model with80% of end-to-end work parallelizable. Neither is fitted here.

Frozen Native47 Journey27/28 use matching authored source, seed, quality,
budgets, route commands, two producer slots and acceptance gates; only worker
selection differs. Tiny physics/route/elevation drift changes actual request
addresses and refinement work. Both fail Far60s with0/9 published roots and
never reach far edits, return or reopen. Raw Ground/Elevated acceptance also
precedes the current viewport projection; corrected test70c85de requires
current optional+verified-fine draw counts without relaxing a deadline.

| Observed scope | One VM | Two VMs |
|---|---:|---:|
| Effective outbound flight, requested32m/s |18.440m/s|18.441m/s|
| Outbound sampled horizontal streaming-barrier exposure |50.437s /45.4%|50.142s /45.1%|
| First110s outbound: any Compute active |20.021s|17.443s|
| First110s outbound: two computations overlap |0s|9.768s|
| Far first60s: Compute spans started |903|1158|
| Far first60s: any Compute active |39.563s|39.282s|
| Far first60s: two computations overlap |0s|20.547s|
| Far first60s: no Compute executing |20.437s|20.718s|
| Far first60s: EngineStep union |19.751s|27.680s|
| Far first60s: nested GetInfo sum |6.477s|9.832s|

Two VMs remove nearly all reported queue delay and advance into135 successful
interface plans (versus none reached in the one-VM Far window), but they also
perform more work and retain separate caches. This is not a fixed-work speedup.
Frame/worker scopes overlap and must not be summed as an end-to-end path. The
full report pins timing alignment, source/trace hashes, queue-proxy sample
offsets and censoring: `publication/Work/Journey27-28ComputeFindings.md`,
SHA25654c708fee796c477dbeedf56dd97a664d4a41c4e6d3799f7ebc31a0730ef8555.

The barrier row holds periodic `InfiniteTravelBlocked` samples until the next
sample within the outbound wall window. Maximum contributing sample gaps are
0.377/0.394s; longest sampled blocked intervals are2.882/4.374s. This estimates
horizontal guard exposure, not exact continuous wait time or every readiness
cause. It is derived from actual flags, not from requested/effective speed loss.
Retained analyses are `CompletionIntegratedJourney27-TravelSamples.json`
(SHA256e91b9719cfadf5f154b71431051c1755fea0fe3dcb5e505565aab98207df1469)
and `CompletionIntegratedJourney28-TravelSamples.json`
(SHA25624009b7192470b76b05fd6de2924e034e00a227b43b96cbbc73e2068a51f7f8b).

The next experiment widens only the independent frontier from two to four while
keeping two VMs. This isolates supply/admission overlap from extra CPU count,
and may instead increase Busy retention or queued-job expiry. Four executing
VMs would also require extending the current two-thread executor and pool cap;
eight exceeds the current four-slot/256MiB process reservation. No such increase
or linear scaling claim is justified by these measurements. Exact generation,
Main admission, critical collision, cancellation, durability and native closure
remain mandatory. The default remains one VM/depth2 until measured acceptance
supports adopting a different profile.

## Current supply and serial-query experiment

Native48 with two VMs and four requests reaches strict Ground34.687s/418 draws
and Elevated32.485s/446 draws in Journey29, then stops at a turn-frame freshness
check. All eight Away frames retain coherent404 Terrain draws and18/18 scenery;
the original failure and the narrowly reviewed test correction remain separate.
It never reaches the matched outbound/Far windows, so these startup/pose samples
cannot establish improved travel speed or fit an Amdahl fraction.

The retained trace still has6,843 full GetInfo calls, p99/max10.0531/14.7851ms.
Several occur within individual long Main steps. Native preparation, physics,
callbacks and publication can nest or overlap; their elapsed sums are not a
critical path. The reviewed follow-up removes repeated all-pairs height-contact
scans from exact synchronous queries, preserving contact predicates, ordered
version checks and exhaustive overflow fallback. No persistent cache or new
readiness authority is introduced. Native parity, affected sanitizer and matched
gameplay must pass before that source change is called an improvement.

The AI memo's proposed four/eight-worker study followed the measured supply and
serial-query experiments. The new optional four-VM slice uses the existing
process4slots/256MiB and8-job limits, with a reviewed four-thread native executor;
all immutable-input, cancellation and actual-drain guards remain. Eight workers
remain conditional on the four-worker results. Worker count alone has not
improved the matched route; no four-VM game result is claimed by this source slice.
None of these numerical bounds is asserted to be an immutable architectural limit.

Current measurements use the trusted worker's Ryzen5900X12core/24thread,
GTX1650SUPER and32GB RAM. They are not installed foreground measurements on the
owner's7950X3D PC. Computer Use remains off. Source identities, zero-drop trace,
failed outcomes and scoped frame/resource observations remain retained in the
[acceptance register](CurrentAcceptance.md).

## Latest Amdahl disposition

The four-request/two-VM experiment and both exact-query changes have now been
measured. Journeys31/32/33 all fail Far60. Native50 Journey33 achieves19.761m/s
outbound against32 requested. In its103.676s outbound trace window, at least one
Compute execution span is active for19.767s and neither is active for83.909s.
Full GetInfo queries occupy17.545s, including15.309s while Compute is idle.
These intervals overlap other Main/native work and waiting; they must not be
added as a waterfall or treated as entirely removable serial time.

At the stationary Far checkpoint, Compute occupies34.863s of the first60s, both
VMs overlap for25.345s, and no distant height mesh build occurs. The source has
complete-input and complete-plan barriers before those builds. That establishes
possible scheduling dependencies, not semantic redundancy or a proved global
Amdahl fraction. The visual failure is real: scenery extends over missing ground.

Engine `0ed74cfd1` passes the focused native and three-TU address checks for removing the settings-only
full query from every Draw. Explicit settings observations still pull exact
facts with Main/lifetime/world/policy guards; creator GetSourceInfo and all
collision, source and publication contracts remain unchanged. Unchanged-Game
Journey34 reduces outbound query union17.545 to4.689s and sampled whole-query
count19,394 to3,554. Effective travel remains20.076m/s with41.2% sampled guard,
and Far60 still fails. This is removed query work, not completed gameplay.

The separate exact surface-column optimization avoids unused cave noise and
passes native7exterior/597volumetric byte comparisons. It will be staged through
public authoring separately from the unchanged-Game diagnostics arm. The AI
memo's parallel burst work now proceeds beyond two VMs: reviewed Engine4e3f1474c
permits four through the existing executor, preserving process4slots/256MiB and
8retained jobs. Native lifecycle/copy/sandbox/quota/deadline/drain and affected
address checks pass. The fixed597-request corpus is byte-identical at1/2/4;
one serial comparison measures18.2399/12.9072/8.46546s with actual four-way overlap.
Those are elapsed-stage results, not CPU utilization or a whole-route speedup.
Matched Native52 two/four-VM gameplay now fails Far60 in both arms. Effective
outbound speed20.561/19.983m/s and sampled guard40.8/41.7% establish no integrated
gain. Four workers remain useful for the fixed numerical workload; hold the
count at four while correcting pipeline convergence. Default oneVM/depth2
remains unchanged; numerical limits are not immutable architecture.

The consolidated failed Far60 report37/38 (SHA256
`91ac7bbb457d2c9407df2c9e5c6f3b4186f755e24d4eff22616f93ecc0457c47` in the campaign
publication/Work directory) separates overlapping stage occupancy from waits.
Four-VM generation union32.597s overlaps planning2.854s and validation/Poll13.404s.
Intake diagnostic state spends14.777s at the height-input fence and27.668s at
volume readiness/current cuts.379 completed plans,78 fallbacks and92 top-contact
refinements produce no height-mesh builds. These facts locate convergence work;
they do not prove that every wait is unnecessary or create a summed critical path.

The composed early-plan candidate initially fails its focused native control.
After the held input releases, one tile installs618 successive plans without
reaching a build. No new plan occurs in the held interval, so the intended
early-planning acceptance is also unproved. Preserve both findings and correct
only the demonstrated source/fixture causes; no timeout inflation, contour
relaxation, readiness shortcut or further worker-count increase is justified.
The reviewed correction retains selected empty neighbors' exact signatures while
accepting their existing empty certificate instead of requiring an absent mesh.
Corrected native and scoped address early/mixed controls pass, including100
Plans during a precisely identified hold and zero early builds/fallbacks.
Native53 Journey39 now isolates that change with the same four-VM Game and
coverage criteria; its integrated result remains pending.
