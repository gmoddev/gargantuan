# Streaming service policy reassessment

Status: bounded A/B implementation at Engine53e0620fa and Game2b67464; native,
five-TU scoped address and seven producer controls pass. Integrated benefit and
production selection remain UNQUALIFIED. Native28/Authored22 Legacy512 journey269
and cloned saved-edit reopen pass. A separate bounded full-route support log
corrects the late detailed capture before matched Native29 comparisons. No
Progressive gameplay arm has started. TV1 remains opt-in/OFF.

The replacement design below records the original reassessment; implementation
and exact qualification supersede its earlier proposed/open statements only.
The isolated overlap sequence is stopped. Its next unbuilt ordinary-Plan exception
is preserved under `Evidence/StreamingServicePolicy/SuspendedOrdinaryPlan01` and
removed from the active Engine worktree. No new runtime, default or delivery is adopted.

Reference Engine: `5f046b10aaaa2c0bd08b24279e660ea3691f3ada`.
The recovered register indexes221 retained game journeys/reopens/partial probes,
499 native receipt directories and54 authored-stage identities. It includes
failed cases and original strict/progressive/diagnostic classifications, not
221 successful routes. Exact paths, hashes, configurations and outcomes are in
`large-world-rendering-20261130/Evidence/StreamingServicePolicy/Recovery02`.
Recovery01 remains the preliminary journey-only index. Source/trace analysis is
in `Analysis01/Evidence.json`. [Assumptions](Assumptions.md) records subsystem
boundaries and the conditions requiring revalidation.

This reuses the prior independent TerrainFoundation20261203 audit and
TerrainRegionalExecution20261203 proposal at3bd7bb7cc: explicit positive/negative
dependencies, bounded Main service and immutable CPU reuse. Those historical
designs do not qualify current source. The reassessment maps their principles
onto the current owners; it does not reopen the general terrain-engine comparison.
The221/499/54 index covers the retained Completion and ConvergenceResume campaign
trees; TV1 and the independent audits keep their separate source/evidence ledgers.

## Finding: priority is partly implemented as exclusion

`SourceResidency::HasPhysicalWork()` combines pending tickets, native source jobs
and every required nonready region. `Step()` passes that aggregate, plus legacy
visual-density preparation, into visual service. The state does not identify
which resource is occupied or whether an unrelated region could safely progress.
It remains true while jobs wait for decoding, transaction admission or receipts.

The exclusion is not entirely arbitrary. Source decoding, source/semantic edit
preparation and visual preparation all submit into the same TerrainRuntime
JobSystem. That FIFO pool has no role priority or reserved workers. The4-worker
profile and16 visual owners therefore do not establish protected physical
execution capacity. Compute VMs and storage have other owners. Simply replacing
the busy boolean with false would remove a crude protection without supplying
a sound resource policy.

Key source seams at the reference revision:

| Seam | Actual responsibility |
|---|---|
| `src/terrain/SourceResidency.cpp`: HasPhysicalWork/AllowsVisualNumericalIntake/Step | Physical pending aggregation and visual exclusion/limited exceptions |
| `src/terrain/TerrainRuntime.hpp`: QueueSourceRead; `TerrainRuntime.cpp`: constructor | Source and visual work share the JobSystem also used by EditCoordinator |
| `src/runtime/JobSystem.cpp`: Submit/worker loop | FIFO execution; generic queue can expand; Terrain admission must remain bounded independently |
| `src/terrain/EditCoordinator.cpp`: Submit/Poll/dependency checks | Actual Field write/halo/contour/resource exclusion and atomic physical publication |
| `src/terrain/SourceVisualHierarchy.cpp`: CollectExteriorTarget/ApplySourceResult/ApplyExteriorTarget | Typed CPU completion, captured-input validation, accounting and slot retention |
| Same file: frontier/root selection/QueuePublication | Compatible current-source publication cohorts, quality and physical handoff |
| `src/terrain/SourceDurability.cpp`: Step | Serial initialization/read/write state machine; uncertain outcomes and durability authority |
| Game SourceProducer/InfiniteRegions/ConstructionAim | Compute/buffer ownership, scenery lifecycle, near collision guards, editing/visibility |

These source categories must not be collapsed into one pending-work condition:

| Resource | What genuinely excludes competing work | What does not by itself require exclusion |
|---|---|---|
| Compute VM/producer slot | Actual occupied/reserved VM and retained result/input slot, including canceling work | An accepted physical packet waiting in a native transaction |
| Native worker | Actual submitted/running work and protected critical capacity | A finished result awaiting Main collection |
| CPU preparation bytes | Live captured inputs, output, scratch and complete ownership reservations | A renderer retiring a different GPU object |
| Storage | Actual provider admission/operation, durability transaction and uncertain mutation | A collision job using an already composed immutable override |
| CPU cache admission | Fresh source/policy/epoch/read closure, suitable output, Main opportunity and byte headroom | Unrelated physical pending intent |
| Field/collision | Exact write/read halo and contour targets, current snapshots, coordinator permits and resources | Disjoint immutable numerical computation |
| Draw preparation/publication | Actual render conversion capacity, current compatible cohort, selected physical-mask/collar dependencies and final source/quality witnesses | Unrelated physical preparation with no conflicting dependency |
| Main service | Actual synchronous work and its indivisible operation cost | A nominal count of spare background workers |

Source-only shared-read checks already demonstrate that disjoint writes alone
are insufficient: halo reads and contour ownership matter. Keep those exact
predicates. No proposed service grant is collision readiness or publication authority.

## What the experiments establish

The best **installed** streaming reference is Native20/Authored18,
`Hybrid-StreamingNext-20261206`. Native25/Game19 is a separate functional reference
with the justified256-region physical profile; it is not an installed replacement.
Both must remain available. Native27 improves one handoff, not overall service.

| Retained observation | Installed20,1024m248 | Native25,1024m261 | Native27,1024m266 |
|---|---:|---:|---:|
| Flight outward/return m/s, requested32 |19.40/23.46|21.13/22.97|19.62/22.12|
| Sampled guard outward/return |13.20%/10.85%|13.86%/13.61%|15.78%/15.59%|
| Late EngineStep P99/max ms |45.97/60.89|48.63/69.36|49.86/69.02|
| Process private peak MiB |2560.50|2308.57|2710.02|

Installed20's512m249 has29.38/29.55m/s, guards6.70%/5.74%, late P99/max25.86/
32.67ms and2558.07MiB private peak. Native27's separate diagnostic512m268 has
29.52/28.26m/s, guards7.46%/9.61%,27.84/45.46ms and2793.29MiB. The earlier
512m267 fails. Game19 changes producer service relative to Game18, and landing/
asynchronous histories differ; these are honest references, not matched causal A/Bs.

Native27's loss-free266 interval installs850 supplied numerical CPU results,
including611 volume packets;843 install while physical intent is busy. Median
held-volume first-refusal-to-acceptance falls from484ms in261 to84ms in266.
Far/revisit still show9/11 Terrain draws with incomplete roots. More accepted
data and faster handoffs do not imply useful visible coverage.

Nineteen terminal CPU owners encounter physical holds. Two ordinary Plans execute
roughly2.4/2.8ms numerical planning plus21.6/19.6ms CPU geometry, then wait5.153/
4.811s after completion while retaining16MiB each and the primary preparation
slot. Both later install. The19 hold intervals sum to15.17s, but intervals can
overlap; that sum is **not** an exclusive critical-path cost. Their exact read
roles were not recorded, so these durations do not prove every hold removable.

Main remains consequential:266's late demand-owner maximum36.76ms, script step
43.83ms, Terrain polling19.03ms and renderer draw26.20ms occur in overlapping
scopes. Do not add them or infer GPU utilization from them. Removing a worker
wait cannot eliminate all these synchronous costs.

## Native27 adoption blockers

**Remote Dig267:** the existing test never acknowledges the remote ordinary Dig.
It reports no source/scenery failure or script diagnostic error; the runtime exits
cleanly. Independent later visual samples report9/9 roots and941 ready tiles.
The target-selection refusal reason was not logged. The proof's no-target
continue also skips position telemetry, leaving the host with an old descent
sample while independent visual telemetry continues. This is an **unresolved
target-acquisition/remote-edit acceptance failure**, not demonstrated durable data
loss or demonstrated Native27 causality. Occlusion and query availability remain
possible causes. Stage21 diagnostic268/reopen pass unchanged production bytes and
unchanged aim/edit predicates at a different landing point; its diagnostic branch
never executes. It is not a reproduction or closure.267 also drops284352 trace
records, precluding loss-free trace performance claims for that run.

**Instrumented coverage22:** the complete causal-DAG proof passes before the
fixture's positive-exercise assertion. The enabled trace records72 Plan overlap
events and **zero observed partial-batch waits**, then fails the mandatory
overlap/partial-completion exercise. Later collection assertions are unreached.
No sanitizer error is reported. Separate same-binary disabled-mode wide coverage
passes; enabled native controls also pass. This classifies the remaining failure
as an **unexercised required instrumented schedule**, not a passed enabled address
run, a proven memory defect or a proven convergence deadlock. Adoption requires
the original positive schedule to be deterministically exercised, without
removing assertions, increasing production deadlines or relabeling the failure.

Native27 stays unselected. Preserve both failed receipts and scoped limitations.
Do not run another entire journey merely to hope for a more favorable angle.

## Disposition of accumulated paths

These are decisions for the eventual production candidate, not permission to
rewrite frozen history, silently remove evidence or change a package in place.

| Path | Disposition |
|---|---|
| Deterministic generation, exact column/coordinate reuse, bounded isolated Compute | Retain; numerical scaling is real but stage-specific |
| Numeric membership, height invalidation/leaf indices, fresh role-query reuse | Retain exact predicates and fallback; these eliminate demonstrated repeated work |
| Observer edited-support correction, unread-height currentness correction | Retain correctness boundaries and regressions |
| Ordered scenery draw runs, bounded region ownership and retirement | Retain; do not remove buildings/trees from acceptance |
| Source-only shared immutable reads | Retain exact write/halo/contour independence checks; consolidate scheduling around them |
| Idle admission/retirement role borrowing | Consolidate into explicit role reservations and bounded borrowing; current role counts alone did not fix dependency waits |
| Collection4 and original128 discovery | Retain bounded defaults from installed20 as starting points; operation count is not a millisecond guarantee |
| Native21 admission4 | Unselected; do not inherit it merely because later experiments used it |
| Native22 numerical,23 busy Plan,24 CPU metadata,26 CPU derivative,27 supplied baseline exceptions | Retain evidence and useful mechanisms; replace overlapping eligibility flags with one resource/role policy if qualified. No further exception chain |
| Terminal CPU hold | Retain ownership/freshness/deadline guarantees; replace blanket physical waiting with classified completion service |
| Native25 physical128/256 profile | Retain independently justified bounded configuration and its135-address reopen regression |
| Game20 raw-result cache64MiB | Keep default0/unselected; revisit only with measured repeated work and useful coverage/frame benefit |
| Suspended ordinary-Plan exception | Do not resume as a separate flag; unbuilt patch retained for historical reasoning only |
| TV1 | Keep opt-in/OFF; independent renderer/resource optimization, not a convergence fix |

## Proposed replacement: one resource-specific progressive service policy

Use one immutable startup policy identity, with typed profiles and a bounded
decision record. Preserve the exact Legacy profile for comparison. Do not expose
each eligibility exception as another independent switch. Reject ambiguous
mixed new-policy/legacy experimental overrides in a future candidate.

1. **Protect actual physical execution.** On the existing4-worker high profile,
   start with at most2 submitted/running optional native jobs, leaving capacity
   for required source/edit work. Route every Terrain submission through an
   explicit physical/ordinary classification; unknown/legacy physical work keeps
   the conservative role. Reuse JobSystem and existing job owners rather than
   creating another executor or unbounded queue. An execution permit releases
   when its worker actually finishes; payload reservations remain until actual
   collection/drain. Do not hold a worker permit for a terminal result. This is
   a proposed resource reservation, not a claim current FIFO scheduling guarantees it.
2. **Reserve numerical handoff capacity.** For the existing8VM/16-slot high stage,
   trial6 ordinary numerical jobs and14 ordinary producer slots, preserving2
   critical opportunities in each owner. Count running, queued, Ready-buffer and
   canceling owners correctly. The game still takes native physical requests
   first. Accepted physical decoding/admission alone does not cancel useful
   optional computation. Cancellation is justified by actual pressure, stale
   identity, withdrawn demand or explicit pause, not merely a global pending bit.
3. **Make completion service explicit.** Classify unfinished, obsolete/canceling,
   successful immutable CPU cache output, structural work and publication work.
   Fresh CPU cache admission uses its original collector and all original
   currentness/resource checks, without waiting for an unrelated physical ticket.
   Keep the complete-batch drain barrier and bounded collection service; do not
   refill siblings early or put results in a second mailbox. Canceled/stale work
   always drains. Failed/quality-ineligible outputs do not become ready geometry.
4. **Keep mutation/publication authority local.** Field and collision writes
   retain EditCoordinator's exact leases and atomic publication. Visual work
   needs its actual captured dependency closure, physical mask/collar, native
   conversion capacity and final compatible source/quality witnesses. Replace
   global waiting only where these predicates establish independence. A pending
   prefetch outside that closure is not automatically an exclusive lock. No
   visual grant authorizes movement into unavailable collision.
5. **Prefer useful missing coverage.** Reuse current regional dependencies and
   compatible frontier selection. Within feasible ordinary service, prefer nearby
   missing ground and an already legal coarse missing frontier before extra
   refinement or optional vegetation. Advance a bounded cursor/dependency cohort
   across turns; do not repeatedly restart all candidates or require unrelated
   numerical inputs. Keep exact contours and requested quality. This initial
   slice does not invent lower-quality preview witnesses or certify an incomplete root.
6. **Respond to measured pressure.** Read actual permit occupancy, reserved/retiring
   bytes, queue age, Main service cost and feasible blockers. Stop optional
   refinement/prefetch first; retain still-current compatible coarse output.
   Bound adaptation by the selected profile and hysteresis. Do not shorten
   correctness dependencies, extend deadlines or reclaim resources merely because
   cancellation/retirement was requested. Start without borrowing guaranteed
   critical execution slots. Later borrowing needs its own demonstrated bound.

The first implementation is Terrain-local plus its existing game producer.
Do not modify generic JobSystem, renderer/TV1, Studio, Node, LUI or dependencies.
Do not add new cache tiers or increase workers/aggregate budgets in this slice.
Native durability initialization is a serial root/leaf state machine and installs
the restored overlay before initialization completes; do not assume every visited
Terrain region performs another persistence read. Game construction journals
have separate regional storage. Preserve uncertain writes and actual provider
backpressure; do not claim two nominal spare IO slots are a protected reservation.

The4-worker/8VM numbers are trial profile values, not architectural invariants.
Lower hardware profiles keep their existing qualified policy until calibrated.
All queued/executing/completed/canceling/retiring memory remains charged; global
ceilings, guaranteed reserves and optional targets remain separate quantities.

Retain the earlier memory-for-computation investigation. A raw numerical result
cache's mixed outcome does not reject warm prepared CPU geometry, exact decoded
views, spatial indices or dependency certificates. GPU retirement need not discard
those resources. First measure what is reconstructed, which identities survive
return/LOD/observer changes, retained bytes and avoided CPU work. Compare the
previously authorized256/512MiB,1/2GiB aggregate CPU targets only at a stable policy
boundary, independently of GPU residency. Invalidated data cannot become a warm
hit; retaining useful immutable data until its existing deadline differs from
extending freshness. Do not expand every quota or add that cache to the first
service-policy comparison.

## Bounded implementation and qualification scope

At most three consequential implementation slices: (A) classified resource
snapshot/decision and native execution reservation; (B) producer reservation and
typed completion service; (C) legal missing-coverage ordering and pressure
handling. One policy profile, not a growing family of flags. Use the existing
public source/holder APIs and owners. Stop after **two measured policy iterations**
if useful gameplay coverage does not improve; do not start another indefinite
exception sequence.

Before any adoption:

- Reproduce267's exact target area with bounded native/read-only visibility
  diagnostics that record candidate/BlockGrid/query refusals, then use the normal
  editing authority. Keep the failed receipt. If the original cause cannot be
  established, classify that limitation and keep27 out of production.
- Exercise the required partial batch deterministically in the enabled successor
  native/address fixture. Preserve original DAG, overlap, partial completion,
  accounting, collision, paint, retirement and publication assertions. A disabled
  control cannot substitute. Instrument only affected units; no broad campaign.
- Test sustained required requests plus eligible ordinary work in the actual
  native owner: protected physical permits, bounded ordinary opportunities,
  exhausted global/local budgets, zero spare slots, cancellation/drain, late
  retirement/reversal, stale positive/negative reads and expired completions.
  Include ordinary work continuously, not only after physical demand stops.
- Distinguish protected execution permits, terminal payload slots and atomic
  publication capacity in diagnostics. Verify no double charge/release or credit
  from uncompleted retirement. Preserve low-profile denial behavior.
- Compare exact installed20 first, plus a same-source corrected physical-profile
  Legacy arm where256 is needed. Compare the proposed policy against that Legacy
  arm with matched seed, generator, extent, quality, region geometry, VM/worker
  counts, memory profile, UI/scenery and saved-edit workload. Disclose every
  unavoidable difference. Do not compare only to unselected27.
- One matched512/1024 route pair per policy iteration, with edits, return, long
  pause and fresh saved reopen; serial worker and no unrelated build/sync. Reuse
  passing unrelated evidence. A failed gate gets focused diagnosis before another
  route, not repeated full journeys after test-only edits.
- Measure missing current ground over the matched views/trajectory, time to first
  useful compatible coarse output, nearby readiness, effective movement/guards,
  Main frame distributions/maxima, queue/resource occupancy and process memory.
  Draw counts are not area. If a trustworthy spatial coverage metric is absent,
  add a bounded diagnostic from actual chosen source coverage; label unavailable
  portions rather than treating bounding boxes as filled ground.

Predeclare the coverage/latency comparison and permitted tradeoff before running
the candidate. Require a repeatable useful-coverage improvement over the reference,
with mandatory gameplay deadlines/bounds preserved and no unexplained worsening
of physical service or frame tails. Report mixed results; do not invent universal
smoothness, full-speed or unconditional60s coverage gates.

## TV1 coordination and economical transition verdict

The renderer owner confirms TV1 remains clean at286fda38; no later TV1 change is
qualified. Rendering9's ordinary MeshPart LOD is separate and supplies no Terrain
service-policy change or pairing qualification. Its1024 Terrain display ceiling
also differs from this Groundwork branch's4096; do not conflate geometry-selection
storage with Terrain coverage. No concurrent build or hardware workload was requested.

TV1 B is worthwhile for eligible conversion/upload pressure: the retained matrix
shows76.2% fewer upload bytes and75.3% less worker conversion at1024m. Its ledger
explicitly retains generation, height eligibility, original CPU height Plan/Build,
mixed-boundary proofs and atomic publication. Actual-source512m full coverage
arrives91.3211/95.9412s in its two arms; neither meets the old benchmark. That
benchmark is not restored as a product gate, but it demonstrates that TV1 does
not remove the upstream convergence chain. Its renderer saving is not evidence
of gameplay coverage benefit.

**Verdict:** current machinery has not demonstrated economical, substantially
better moving1024m coverage. More overlap exceptions or larger unmeasured budgets
are not a justified plan. A bounded resource-policy correction is justified;
it cannot be promised to solve representation cost. Keep TV1 OFF for that causal
comparison. Only add its matched opt-in arm if conversion/upload is measured to
bind the corrected pipeline.

If that bounded policy still cannot provide useful coarse coverage, stop expanding
the current preparation machinery. The appropriate separate transition is an
upstream regular-height visual contract that avoids retaining full per-region CPU
height meshes for eligible coarse presentation, with independently admissible
coarse coverage and explicit mixed-boundary/quality witnesses. Reuse TV1's proven
surface resource path, canonical volumetric reconstruction, edits and exact nearby
collision. That is a separate visual foundation with its owner and qualification,
not enabling TV1 by default, switching all Terrain to heightmaps or an unrelated
renderer rewrite. No cost/benefit or implementation qualification for that next
foundation is asserted here.
