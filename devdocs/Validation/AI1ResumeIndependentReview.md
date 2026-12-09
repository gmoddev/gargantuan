---
status: scoped-runtime-qualification-reviewed
owner: independent-population-review
reviewed_on: 2026-12-04
resume_revision: 3cccb2d34
---

# AI Foundation 1 resumed qualification: independent review

## Scope and prior evidence

This review resumes the isolated AI1 candidate at `3cccb2d34`. The earlier
[independent review](AI1IndependentReview.md) and
[qualification ledger](AI1PopulationQualification.md) retain their original
source and execution scope. Their 35,242-check Release and MSVC ASan controls
are not rerun merely to repeat an established result. The new acceptance work
concerns actual Engine/Server-Luau execution, authored configuration restoration,
runtime lifecycle and matched population/Character measurements.

Review is independent of implementation. The reviewer does not own the build
worker or modify production code, Engine tests, benchmark code, Studio Explorer
or Properties infrastructure. Source inspection, syntax checking and executed
measurements remain separate evidence classes. No complete qualification verdict
can be inferred from a newly prepared test or benchmark.

## Required acceptance facts

| Area | Required evidence |
| --- | --- |
| Exact build | Source/input identity, compiler/configuration, dependency/cache compatibility, successful full Engine link and actual test exit. |
| Server policies | Native population API invoked from embedded Server Luau; meaningful activity completion, errors/yields, exact claim dispositions and bounded turn admission. |
| Settlement | Executed saved-and-reopened authored world, resolved templates/groups/explicit person, generated identities, logical movement, zones, fidelity and partition ownership. |
| Pause | No population time or work advances through the held runtime clock; resume does not accumulate wall-time debt. This is separate from installed Studio pause UI. |
| Overload/recovery | Finite accepted demand makes causal progress after pressure subsides; ordinary/partition work is not starved by urgent work, cancellation or immediate rescheduling. |
| Retirement | Owner-run changes and runtime shutdown reject stale work and retire actual owned resources; a zero retired-count slice is not proof of empty storage. |
| Scalability | Fresh-process matched trials with independent persistent-record, active-work and physical-Character counts; same policy, simulation delta, warmup and sample interval within each comparison. |
| Creator projection | Bounded native/Engine inspection, coherent identity and revision behavior, explicit stale-cursor behavior, and the existing Studio owner's compatible proof or handoff. |

## Review findings during resumption

| Finding | Acceptance implication | Disposition |
| --- | --- | --- |
| Q01: Reopened world was not executed | The original Engine test serialized/deserialized successfully, destroyed the reopened graph, and ran the original graph. That establishes parser round trip but not execution of restored configuration. | Corrected in source: CaptureGame/PersistGameAtomically saves a task-owned disk project, Project::fromExisting/DeserializeGame reopens it, the original world is destroyed, and Engine runs the reopened DataModel with the existing exact identity/template/group/location assertions. Execution result pending. |
| Q02: Prior native controls do not close runtime lifecycle gates | Existing Engine-test source did not establish embedded VM deadline, owner-run retirement, multi-owner sparse-partition fairness, immediate-reschedule turn limits or actual runtime overload recovery. | Narrow source controls now exercise four 64-partition owners, nested-acquisition denial, repeated same-turn immediate work, managed Script disable/retirement and a 5 ms VM deadline with retained claims. A finite 64-activity drain after pressure stops is added by the execution owner. Actual runtime result remains pending. |
| Q03: Timed empty batches are legal | A cooperative Acquire can return a partial or empty batch, so callback entry and completion cannot be inferred solely from an Ok return. | Preserve finite recurring-service loops and causal event/count assertions; review new controls for explicit callback entry. |
| Q04: Physical floor scope | The initial benchmark placed capsules at Y4 and submitted horizontal motion only, while the floor top was Y-0.5. That performed native capsule movement but never exercised floor contact. | Corrected in source: Y1.5, small downward intent, exact movement-admission count, positive floor-contact count and positive horizontal distance are asserted. Actual counters still require execution. |
| Q05: Raw deserialization is not authoring load | The first actual fixture attempt reported a 361-byte serialization with no children because raw deserialization had not applied the normal Project authoring/Archivable load policy. | Runtime owner retained the failure and corrected the harness to use Project::fromExisting/DeserializeGame before capture. This does not change production serialization or override Archivable behavior. Final execution result pending. |
| Q06: Inactive Engine fixture | ProcessService::Alive defaults false and Engine::Step returns immediately when false; direct native fixtures must follow official host startup by setting Alive=true. | Engine-test source now sets the flag. Benchmark owner notified; its 600-service-call assertion prevents an inactive Engine from being mistaken for a successful performance result. |
| Q07: Reusing another test project identity | A saved task directory from an earlier attempt belonged to another generated project identity and correctly rejected a later PersistGameAtomically request. | Retained retry failure; test uses a fresh unique task-owned save root. The production identity guard is not weakened. |

The first benchmark source reads records through the real Server API, retains
Lua handles only for active work, asserts that creating records did not increase
the DataModel Instance census, and samples process-private/Lua/native memory at
separate stages. It measures population Process work separately from physical
movement. Its O(active) queue-observation scan runs after the measured EngineStep
and has its own timing. These are appropriate source-level controls; executed
results and exact inputs still determine their acceptance scope.

The reviewed benchmark source snapshot is
`57b00042f1e7f3b2066c7c657cfb374f7e2f4a15267112028ef6add5afc1c40e`.
Its outer `LuaPopulationServiceCalls` metric counts Process opportunities, not
every Lua/native call in the policy. Process duration includes native API work,
Lua policy and diagnostic reads; it is not isolated VM CPU time. Physical
movement runs in the same PreSimulation listener after that measurement, so
whole EngineStep includes it while Process-specific duration does not.
The subsequent source snapshot
`996deabd397dcd773a940c101dfbacec377605a9d37cb6a77c54bfdac3638c0d`
retains those boundaries and adds explicit policy-batch/physical controls. The
actual build input manifest, rather than either review snapshot, identifies the
bytes measured by each executed result.

## Actual execution evidence inspected

The reviewer read `population-runtime/reports/engine-tests.result.json`, stdout
and stderr, the final incremental build log, and the first pilot result. These
are retained reports under the task's `.validation` directory and in the reports
archive. The Engine-test result records exit 0 and executable SHA-256
`f273ef3a6892e9022b8979cc2003b13971b2905ce5961baec0e23d69b503949f`.
Stdout ends with the actual binding/Engine fixture pass. Stderr contains only
the expected authority-negative controls and interrupted gameplay-deadline
control, not an unhandled test failure.

Combined with the executed test source, that result establishes the embedded
Server-Luau record/policy surface; exact 50-event completion; cancellation and
claim disposition; four-owner service/reentry limits; positive ordinary owner
progress under immediate pressure; finite recovery of 64 unique activities and
handles; VM deadline interruption with explicit claim cleanup; managed Script
retirement; native owner retirement; Project atomic disk save/reopen; and
reopened settlement progression through held/resumed gameplay time. The reopened
settlement checks 1,001 unique individuals, the authored person/template/group,
900 untouched dormant records, 100 logically moved individuals, and matching
logical locations/exclusive partitions. It does not qualify Studio editing or
durable runtime population checkpoints.

The initial save/identity failure logs remain useful harness evidence. They do
not retroactively qualify a failed attempt or imply a production serialization
defect. The final source/input and toolchain receipts must accompany the pass;
an executable hash alone is not a complete source provenance record.

The first pilot reports exit 0 for binary
`4333ac6b1b794654c807fe65e28ef69a867d97d7197963659370565ce6a4ac8c`.
It contains 1,000 records, 100 active scheduled individuals and 10 physical
Characters; 600 measured EngineSteps; 10,000 measured completions split exactly
2,500 per partition; 6,000 admitted movements and 6,000 floor observations;
positive horizontal displacement; and zero population owners after shutdown.
This establishes a meaningful physical/behavior pilot. The completed matrix is
assessed separately below.

Event due/service/queue ages use controlled simulation seconds. EngineStep and
Process durations use measured wall time. Native lifetime completed/lateness
counters include warmup, whereas CompletedDuringWindow and sampled served-event
lateness describe the measurement interval. Do not interchange those meanings
or infer production response latency from an unpaced controlled-clock benchmark.

## Matched measurement interpretation

The dormant-population question must compare increasing record counts while
holding active scheduled demand and physical Character count fixed. Compare
whole EngineStep and population/VM work separately. A large native record set
alone does not establish a complete AI population capacity.

Matched cases must state exact counts, trials, process identities, policy cost,
step delta, warmup and retained samples. Throughput excludes warmup completions;
service lateness uses actual service time minus due time. Queue age, pending and
claimed work, per-partition completions and service-age bounds identify whether
the measured workload remained feasible. A CPU timing improvement caused by
less completed work is not a scalability improvement.

Process-private memory includes allocator/VM/Engine state; native owned-capacity
bytes and GC-accounted Lua heap have narrower meanings. Memory attribution must
preserve those distinctions and state when baselines are sampled. Shutdown
evidence concerns actual owner retirement, not an expectation that the OS returns
all allocator pages immediately.

The staged Engine/records/Characters readings precede the first EngineStep.
Lazy physics/projection/work-buffer admission can therefore appear only after
warmup or sampling. A pre-step Character delta is not a complete measurement of
steady physics memory. Sampling arrays and observation data also contribute to
later private/VM memory, so those readings need their timing labels preserved.

Physical Character controls must perform actual ordinary movement admission
against resident collision geometry, rather than merely count actor Instances.
Their rig/animation/material/networking scope must be named. A headless capsule
and simple root Part baseline without animation cannot qualify animated crowds,
navigation, perception, production networking or arbitrary gameplay behavior.

At least three matched fresh-process trials are requested for the dormant
counterfactual. Report effect size and run variation; no material-effect verdict
is justified from one median or coarse sub-microsecond timings. Preserve raw
samples or sufficient per-trial distributions and completed-work counters.
The campaign's preset descriptive rule (median p95 increase greater than both
50 microseconds and 10%, with at least three matched trials) is not a statistical
significance test. Fewer trials require an insufficient-evidence result, and the
actual per-trial deltas remain relevant even when below either threshold.

## Completed matrix assessment

The reviewer inspected `runtime-input-seal.json`, `runtime-output-seal.json`,
the build qualification receipt, the output rows and every per-process result.
All 75 result receipts have exit 0 and the same sealed benchmark executable
SHA-256 before and after measurement. Each aggregate row was compared with its
individual stdout JSON and matched exactly. There are 72 primary rows in 24
groups with three distinct trials each, plus three separately retained demand
rows. All share 120 warmup ticks, 600 measured ticks and the same controlled
0.016666667-second step and workload scope.

The matrix includes physical-only controls at 0/10/50/100/250/500 Characters;
record counts 1,000/10,000/100,000 crossed with active counts 0/100 and physical
counts 0/100/500. The three demand controls use 10,000 records, 1,000 active
individuals and no physical Characters. No complete production capacity or
untested Cartesian combination is inferred.

The following row-level facts were independently checked: 600 actual Engine and
service samples; no Instance increase from record creation; exact movement count
Characters times 600; positive floor observations and horizontal movement for
nonzero Character cases; exact native live-record/pending counts; zero claimed
activities/rejected operations; positive service to every active partition;
partition totals equal measured completions; and zero population owners after
shutdown. Compilation did not overlap the matched measurements according to the
build/execution record.

The source seal matches the local overlay bytes directly for Engine/test/benchmark
and CMake. The three original population implementation files match after an
explicit LF-to-CRLF conversion, independently recomputed by the reviewer. Their
different byte hashes are newline representation, not hidden production-code
changes. The build report records the exact base archive and pinned Gitlink
dependency archives, successful production-core/normal executable/qualification
links, worker toolchain and configuration. The lease release receipt reports
Free only after the owned process check; no sustained local build was substituted.

### Dormant-record conclusion

No tested dormant-count comparison meets both preset descriptive materiality
thresholds. For 100 active individuals and zero Characters, increasing records
from 1,000 to 100,000 gives a paired median p95 EngineStep delta of +1.6
microseconds and median ratio 1.0106. The three paired deltas are +1.6, -1.5 and
+24.9 microseconds. Thus this experiment supports no material steady-state
execution increase from the dormant records in that profile, rather than an
assertion of mathematically identical cost.

Small positive effects exist in some profiles: with no active activities and
100 Characters, the 1,000-to-100,000-record paired median is +29.1 microseconds,
ratio 1.0589, with all three deltas positive. With 100 active/500 Characters,
the corresponding paired median is +29.9 microseconds, ratio 1.0112, and one
trial is negative. Preserve these observations and run variation instead of
describing every difference as zero or statistical insignificance.

Memory grows with record count. At fixed 100 active and zero Characters,
median native owned capacity increases from 214,288 to 21,900,592 bytes; the
staged process-private record delta increases from 274,432 to 22,216,704 bytes.
The staged Lua record-heap delta remains 18 KiB in those comparisons, consistent
with retaining active handles while dormant people remain native records.
These measures have distinct accounting scopes and do not promise any fixed
total bytes for arbitrary game data, relationships or future physics/animation.

### Service and demand interpretation

The three larger-demand runs each complete 76,800 measured activities, exactly
19,200 per partition, with 1,000 pending activities, zero claimed work and no
rejected operations. The logical rate is about 7,680 completions per simulation
second under the 128-event Process opportunity. Rescheduling is from actual
service plus 0.1 seconds, so the workload self-throttles; it is not a fixed
external arrival stream or a universal overload service floor.

The maximum observed pending overdue age is about 16.67 simulation milliseconds.
Served-event p95 lateness is about 33.33 simulation milliseconds, but its retained
distribution is capped at the first 20,000 events in each run, not all 76,800.
The native lifetime maximum covers the whole run including warmup. Finite
post-pressure recovery is established by the separate 64-activity Engine control.
No wall-time response guarantee is inferred from these simulation-time ages.

EngineStep includes physical movement, physics and headless publication; the
Process-specific wall interval is inclusive Lua/native population service, not
isolated VM CPU time. The separately timed O(active) observation scan and wall
throughput denominators remain explicit. Physical controls have simple RootParts,
capsule movement and a floor, without animation, steering, dense actor collision,
client replication or production AI. Their measured scaling cannot qualify those
excluded costs.

## Studio boundary

The existing Studio supervisor supplied a bounded read-only proof through the
frozen installed pairing. The reviewer inspected its Qualification, Inputs,
NativeTall receipt and launcher exit, and independently verified the byte lengths
and SHA-256 of all seven transferred report files against TransferManifest.json.
The source pairing is Studio `694ccfb150126f64c3ab6d8d89652ce3af53f3f7`,
Engine `b054ecfbf377796e03556078b82a2aadab9717ee` and native LUI
`d02c32984cea56a59111863cfacca48e0bc405da`.

Native accessibility exposed eight real authored Folder rows with nonempty
bounds and Offscreen=false: SettlementPopulation, ResidentTemplate, Residents,
AuthoredResident and District1 through District4. The supervisor records 18
Engine objects, zero input samples, no Play or population execution and no traced
mutations. Observer/Host exits are zero and owned final resources are reported
zero. A black PrintWindow capture was explicitly rejected, so no visual
presentation assertion is inferred from it. The existing runner's Mode=Workflow
label does not expand the supplied passive observer into an interactive workflow.

This is useful authored-hierarchy compatibility evidence through the existing
Explorer. It does not execute this AI1 Engine candidate, author the Attributes
convention, select a virtual population entry, test Properties interaction, or
save/reopen through Studio. The frozen selection/Explorer and Properties owners
do not yet have the required discriminated record selection/query adapter.
Those are explicit successor handoffs to the existing owners, not permission
to create a replacement Explorer, Properties system or fabricated ObjectIds.

Native page/identity controls do not prove an installed virtualized UI. Complete
virtual population browsing and editing remain unqualified at that product
boundary even if the compatible authored-hierarchy proof passes.

## Recommended AI Foundation 2 scope

After the remaining Foundation 1 runtime facts are established, AI2 should begin
with bounded physical Character association and representation transitions,
shared locomotion intent, collision-readiness validation and stale-result
rejection. Keep durable individual identity independent of embodiment.
Navigation, crowd avoidance, general promotion/demotion, full checkpoints and
production population streaming must not be imported into this qualification
campaign. They require their own ownership, budget and acceptance contracts.

## Current verdict

**Pass for the recorded headless Engine/embedded Server-Luau Foundation 1 runtime
scope and matched workload.** Actual disk-restored settlement, logical fidelity,
zones, partition lifecycle, pause, bounded pressure/recovery, claims, authority,
owner retirement and the independently varied record/activity/Character controls
have execution evidence. The experiment supports no material dormant-count
steady-state execution increase under its stated matched conditions; memory
cost still grows and broader capacity is not established.

The compatible Studio authored-hierarchy proof passes. Virtual population
selection/Properties, generic authored attribute editing and Studio save/edit
workflows remain explicit successor handoffs owned by the existing supervisor.
The resume is not a new full-Engine sanitizer, graphical/production networking,
animated-crowd, durable runtime-checkpoint, or AI2 qualification. Those boundaries
must remain visible in the final verdict and reports-only archive.
