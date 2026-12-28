---
status: planned
authority: non-normative
---

# Engine performance roadmap

Use this list when choosing work after a refactor or reviewing a new feature.
It ranks **potential recoverable cost** across the Engine. The first question
for each item is whether the cost still occurs on the integrated revision.

## Independent functional guard on merged main

The [frozen 400-case suite](../../tests/edge400/README.md) and its
[original findings](../../tests/edge400/Findings.md) now run on merged main
`b36abd32dbd9eb2240a9ddba0cb128855307d7a0`. The original `516bcad13`
baseline had 395 pass, 5 fail; integrated `2adc8b5af` had 396 pass, 4 fail.
Case 076 was resolved before the four fixes for 034, 127, 152, and 153;
049, 199, and 254 required documented fixture corrections without changing
the frozen plan. On merged main, the corrected suite passed **400/400**, and
three runs of the eight focused numbered cases passed **24/24**, with no blocked
cases. The plan SHA-256 remains
`DC3E3E13680904F5F46B0C64D724DA314CEDBB417C2720DB1B5BE6C302DC8727`.
The complete result table SHA-256 is
`F4521A05CFD6DA05E96A0C65F1AB49C6EB5D98B6514E237777D0AFAD13C2005E`;
the focused table SHA-256 is
`61DEB368F61A0C7D48DA1CFDEAEA2B589A76BF3BB0601ECDB3DCA7E68E44CEEF`.
Raw logs and manifests are under
`C:\Sandbox\Codex\Artifacts\EdgeSuiteMain\{Full400,Focused24}` on the
remote worker. The runner uses headless local fixtures and simulated transport.
These functional results guard future changes to mutation, session lifetime,
physics queries and motion, Terrain edits, and GUI scheduling. They measure no
per-frame cost, hardware latency, throughput or memory pressure, so they do not
change the cost-based ranking below. The four production corrections and limits
are in [stabilization evidence](../Validation/EngineEdgeCaseStabilization.md).

**Next measurements after local integration**

The [main-based GameSession Step attribution](../Validation/GameSessionStepAttribution.md)
measured a one-peer 128-RemoteEvent rename burst: catalog refresh used
47.2–50.3% of exclusive Step time and incremental preparation 30.3–33.0%
across five runs; graph synchronization and scheduler flush each used under
0.5%. A separate 32-peer local content load converged every peer within
nine ticks and observed a 12-tick worst Character callback gap. Its later
root-motion gate failed, so the four-phase benchmark remains unqualified.
Investigate avoidable template reconstruction before changing Step order;
these simulated workloads do not replace N3's physical worst-peer gate.

The [four-build comparison](../Validation/RuntimeNetworkIntegration.md)
includes #42 throughout. The results apply to these local builds.

1. Investigate [full-world preflight](Performance/Network.md#n1-localize-incremental-replica-validation)
   on real changes. One Name update still validated 8,193 objects after
   copying a single property map. Use the complete validator as the
   reference and retain the separate repeat and removal controls.
2. Follow [ordinary writes](Performance/Runtime.md#r1-reduce-ordinary-mutation-and-publication-cost)
   through physics, publication and physical draw. Faster recursive
   queries and Luau writes did not deliver a uniform frame improvement.
3. Extend the [mixed multiplayer replay](Performance/Network.md#n2-bound-activation-and-structural-publication-bursts).
   Follow one peer from input to authoritative movement to visible response
   during reload. If local work fell but player stalls remain, follow N3
   and N5. For streaming hitches, start at W1 with the selected Legacy policy.

## Ranked work

This order favors a large avoidable cost on a frequent or widely shared path.
A rarer stall moves up when it blocks entry or play. Within a group, prefer
stronger evidence, then broader exposure. Effort and implementation order
are separate. For example, a small import improvement may be the best next
task for an editor owner while runtime work is underway.

Each link gives the original source, a comparison to run and the behavior
to preserve. **Timed** means the workload has a recorded cost. **Mixed**
means the case varies by workload, an intervention traded costs or later work
changed the path. **Inspect** means current attribution is missing.
All numbers are historical observations on the linked fixtures. None is a
forecast of milliseconds saved. Do not sum overlapping phases, workloads
or percentiles. The stable IDs stay with their subject when reordering.

### Largest recurring costs and stalls

| Rank | Workload and investigation | Evidence | Reason to investigate |
| ---: | --- | --- | --- |
| 1 | [N1 · One property changes in a large replica](Performance/Network.md#n1-localize-incremental-replica-validation) | Timed | After the local refactors, one change at 8,193 identities still spent 20.27 ms in preflight at the median. |
| 2 | [R1 · Dense ordinary Instance writes](Performance/Runtime.md#r1-reduce-ordinary-mutation-and-publication-cost) | Timed | 50K dense setters averaged 103 ms. Follow writes through signals, journal, physics and draw. |
| 3 | [W1 · Moving through a large edited world](Performance/World.md#w1-localize-terrain-demand-and-publication) | Timed | 46 ms late CPU step p99 in the 1,024 m Legacy route. Localize repeated demand and cover checks. |
| 4 | [N2 · Join, reload and activation bursts](Performance/Network.md#n2-bound-activation-and-structural-publication-bursts) | Timed | Five of eight runs per arm missed a 250 ms ACK gap goal. Reduce consecutive expensive service turns. |
| 5 | [S1 · Animation with gameplay anchors](Performance/Simulation.md#s1-reduce-the-cost-of-gameplay-anchors-in-crowds) | Timed | 500 rigs with 64 anchors each took 35.3 ms. Split anchor resolution from pose work. |

### High impact in common stress cases

| Rank | Workload and investigation | Evidence | Reason to investigate |
| ---: | --- | --- | --- |
| 6 | [N3 · Movement and Remote stalls under load](Performance/Network.md#n3-protect-gameplay-service-under-mixed-traffic) | Mixed | Separate backend, poll, queue and recipient delay. Protect the worst peer under bulk traffic. |
| 7 | [G2 · Moving Parts and shadow submission](Performance/Rendering.md#g2-cut-dynamic-submission-and-shadow-work) | Mixed | 50K individual casters remained after opaque batching. Reduce dynamic rebuilds and complete-frame tails. |
| 8 | [S2 · Repeated AI route demand](Performance/Simulation.md#s2-avoid-repeated-route-intent-and-measure-time-to-readiness) | Timed | A 100K-call stress burst cost 558 ms outside Step. Eliminate redundant producer calls where intent is stable. |
| 9 | [G1 · Visibility and spatial index selection](Performance/Rendering.md#g1-choose-visibility-work-by-scene-and-motion) | Mixed | Sparse scenes win, moving or all-visible scenes can lose. Avoid paying for the wrong traversal. |
| 10 | [R2 · Construction, adoption, lookup and teardown](Performance/Runtime.md#r2-cut-construction-and-hierarchy-costs) | Mixed | 50K bulk adoption still took 1.33 s after major gains. Isolate lifecycle costs from loading. |
| 11 | [W2 · Terrain edits, collision and mesh publication](Performance/World.md#w2-shorten-edit-to-usable-collision-and-display) | Mixed | Main publication still reached 13.5 ms p95 in a short cook trial. Track both playability and display. |
| 12 | [D1 · Project load, Snapshot and journal codecs](Performance/Delivery.md#d1-speed-up-project-hydration-and-high-volume-codecs) | Timed | 10K JSON Snapshot round trip measured 249 versus 111 ms in a prototype. Verify production callers. |
| 13 | [G3 · Editor camera and resize](Performance/Rendering.md#g3-recover-camera-and-resize-latency) | Timed | Later comparisons retained adverse camera tails and a roughly 12 ms resize difference. Trace image age. |
| 14 | [N4 · Per-peer relevance and graph maintenance](Performance/Network.md#n4-reduce-repeated-interest-and-membership-work) | Mixed | Millions of candidate visits during load. Target average server CPU after the sorted join. |
| 15 | [R3 · Sparse layout and large scroll views](Performance/Runtime.md#r3-make-sparse-gui-changes-cheaper) | Timed | 10K-child scroll p99 reached 15.31 ms. Reuse unchanged snapshots and geometry. |
| 16 | [S3 · Rigid bodies, joints and readback](Performance/Simulation.md#s3-reduce-rigid-body-and-constraint-tails) | Timed | 512-body welded assembly p99 reached 15.55 ms. Find the active islands and control costs. |

### Workload and memory pressure

| Rank | Workload and investigation | Evidence | Reason to investigate |
| ---: | --- | --- | --- |
| 17 | [N5 · Grid projection and movement proofs](Performance/Network.md#n5-reuse-equivalent-grid-and-collision-preparation) | Mixed | Identical views now share projection work. Test partial overlap and changed grants under loss after #42. |
| 18 | [W3 · Changed BlockGrid scenery](Performance/World.md#w3-rebuild-only-changed-scenery) | Mixed | Immutable tiles address an older hitch. Isolate rebuilds after real selection changes. |
| 19 | [G4 · GPU resources and uploads](Performance/Rendering.md#g4-attribute-device-memory-and-texture-traffic) | Mixed | 4K TAA history alone costs about 190 MiB. Measure staging, coexistence and retirement under pressure. |
| 20 | [G5 · Lighting and full-screen passes](Performance/Rendering.md#g5-reduce-pass-cost-at-equivalent-quality) | Mixed | Woodland recipes differed by almost 6 ms with visible tradeoffs. Isolate pass work at equal quality. |
| 21 | [R5 · Dense prompt selection](Performance/Runtime.md#r5-prune-dense-interaction-candidates) | Timed | 10K dense prompts with line of sight reached 13.25 ms p99 across 16 origins. Confirm actual density. |
| 22 | [S4 · Single large deformables](Performance/Simulation.md#s4-scale-single-deformables) | Mixed | Existing four-body jobs scale to four workers. Measure a single cloth before partitioning it. |
| 23 | [D2 · Bulk asset refresh and import](Performance/Delivery.md#d2-avoid-repeated-import-work-and-blocking-waits) | Mixed | Workers can leave the caller waiting. Check unchanged input frequency and dependency closure. |
| 24 | [D3 · Save, packaging and startup](Performance/Delivery.md#d3-reduce-save-package-and-startup-stalls) | Inspect | Separate snapshot, disk, verification and first-use stalls. Avoid repeated work across unchanged assets. |
| 25 | [R4 · Reactive graphs and keyed UI](Performance/Runtime.md#r4-reduce-reactive-creation-and-retirement-overhead) | Timed | 100K-value memory and lifecycle costs persist after faster updates. Prefer cheaper retained state. |
| 26 | [W4 · Procedural producer work](Performance/World.md#w4-skip-provably-uniform-generation) | Inspect | Test exact constant regions before extending the native transfer format. |
| 27 | [D4 · Editor document updates](Performance/Delivery.md#d4-limit-editor-document-copying) | Mixed | An old Debug run exposed whole-cache copying. Confirm it in the current consumer before redesign. |
| 28 | [W5 · Resident fields and world saves](Performance/World.md#w5-control-resident-and-saved-world-size) | Mixed | Columns halved field bytes on a ridge but barely changed admission time. Test retained snapshots. |

### Narrower gains or weaker attribution

| Rank | Workload and investigation | Evidence | Reason to investigate |
| ---: | --- | --- | --- |
| 29 | [R6 · Script queues, GC and Compute](Performance/Runtime.md#r6-control-script-and-worker-bursts) | Inspect | Check callback bursts, worker copies and aggregate memory after existing scheduling and pacing changes. |
| 30 | [S5 · Casts, compounds and locomotion](Performance/Simulation.md#s5-reduce-spatial-query-and-compound-amplification) | Mixed | Separated cells kept their query costs after merging helped solids. Measure dense candidate work. |
| 31 | [G6 · Mesh detail, lights and probes](Performance/Rendering.md#g6-pay-for-useful-geometry-and-lighting-only) | Mixed | Fewer Gallery triangles left draw count unchanged. Require geometry or lighting pressure. |
| 32 | [D5 · Solid editing and cancellation](Performance/Delivery.md#d5-reuse-unchanged-solid-geometry) | Timed | Dense intersection p99 reached 7.09 ms. Check repeated operands and near-limit edits. |
| 33 | [D6 · DataStore reads and recovery](Performance/Delivery.md#d6-reduce-persistence-query-amplification) | Timed | A selective query fetched 1,024 candidates for 64 matches. Measure amplification in Node. |
| 34 | [D7 · Audio startup and mixer load](Performance/Delivery.md#d7-bound-audio-preparation-and-mixing) | Timed | Maximum-size WAV decode took 46 ms. Separate clip preparation from active voice cost. |
| 35 | [S6 · Water, depth refresh and buoyancy](Performance/Simulation.md#s6-avoid-unnecessary-fluid-work-and-depth-refresh) | Mixed | Cold depth capture can spike. Warm hits are cheap. Test partial refresh and correct wake-up. |
| 36 | [N6 · Discarded structural preparation](Performance/Network.md#n6-avoid-wasted-structural-encoding-on-retries) | Inspect | Current session submission already accepts encoded bytes. Count rejected or retried work. |
| 37 | [W6 · Distant detail and terrain delivery](Performance/World.md#w6-qualify-cheaper-distant-detail-and-terrain-delivery) | Mixed | Prior triangle savings were modest. Test simultaneous views and dispersed edits. |
| 38 | [N7 · Residency demand, Character updates and Remote fanout](Performance/Network.md#n7-keep-demand-motion-and-remote-work-proportional) | Mixed | Bounded demand ticks were sub-ms in one sweep. Watch completion age and overload. |
| 39 | [R7 · Input binding edits](Performance/Runtime.md#r7-avoid-unnecessary-input-recompilation) | Timed | A dense 512-binding edit reached 529 µs p99. Protect the common event path. |
| 40 | [G7 · Parallel render preparation](Performance/Rendering.md#g7-overlap-only-measured-independent-work) | Inspect | Only revisit after measuring independent serial work, merge cost and added input age. |

## How to close an item

The [3L client investigation](../CurrentArchitecture/ContentAvailabilityFoundation3L_3.md#client-stop-gate-preserve-validation-define-the-required-seam)
explicitly stopped at a transaction safety question. Its
[scaling fixture](../../tests/ReplicationBenchmark.cpp) requires
`--incremental-scaling`. A passing functional suite alone will not tell a
reviewer how much work a one-property change performed. Apply the same
discipline to every row.

1. **Pin the baseline.** Record source, fixture, content hashes, build,
   machine, device, worker count, configuration, instrumentation and
   cold/warm state. Use a representative game or editor flow plus an
   isolating control. Vary total scale at fixed useful work, then vary churn
   at fixed scale. Include small, sparse, dense, burst and recovery cases.
2. **Prove the cost.** Use existing [runtime work traces](../../tests/RuntimeWorkTraceTests.cpp)
   and subsystem counters first. Record visits, allocations, copies, queue
   age, accepted work, memory high-water and wall time at the user-visible
   boundary. Compare trace-off runs. For shared resources, replay simultaneous
   Terrain, Compute, animation, physics, networking and render demand.
   [Local ceilings](../../docs/architecture/ResourceLimits.md) do not establish
   combined capacity.
3. **Compare one change at a time.** Alternate matched Release runs on the
   same quiet worker. Keep raw samples, counts, per-run p50/p95/p99/max
   where supported, misses, censored work and adverse arms. Report noise
   and repeat uncertain tails. Match delivered work and image or simulation
   quality. Separate logical bytes, CPU, GPU, process memory and displayed
   frames. Include cleanup, resync and fallback.
4. **Make regressions visible.** For a demonstrated scaling bug, add a
   deterministic work-count check to the relevant existing test when
   possible. For N1, record copied, indexed and preflight objects with one
   edit at each size. Once an affected-set contract is proved, guard it
   against an accidental full walk. Keep timing comparisons in a repeatable
   workload report. Preserve [existing acceptance rules](../../docs/invariants/Core.md#qualification-and-evidence).
5. **Update this list in the same review.** Record ID, owner, tested
   revision, workload, before/after result, tradeoff and evidence link.
   Move a closed item to the relevant qualification record. For an adverse
   or inconclusive result, retain the failure and specify a concrete trigger
   for another attempt. If a refactor changes the cost owner, rerank the
   residual instead of repeating the original assignment.

## Review scope

The 2026-12-26 review starts from Engine [`d402e06b0`](https://github.com/gmoddev/Gargantuan/tree/d402e06b034a817c7d552829cb9b68a4f16eb565).
It covers the previous audits, architecture and decision records, research
handoffs, validation reports, known issues and associated tests. The review
also checked earlier revisions for deferred work. Historical results keep
their original scope. In-flight branch experiments need fresh evidence
on the integrated source. This list proposes future work and changes no
runtime defaults, validation gates or deployment claims.

| When reviewing | Start with |
| --- | --- |
| Replication and service | [Network experiments](Performance/Network.md) · [capacity review](Foundation3LNetworkingCapacityReview.md) · [current transport decision](../CurrentArchitecture/RealGameTransport.md) |
| Runtime and UI | [Runtime experiments](Performance/Runtime.md) · [subsystem audit](../CurrentArchitecture/SubsystemAudit.md) · [runtime qualification](../Validation/RuntimeFoundation6Qualification.md) · [reactive decisions](../../docs/architecture/reactive/Assumptions.md) |
| World streaming | [World experiments](Performance/World.md) · [campaign register](../Validation/EngineIntegration1/Groundwork/CurrentAcceptance.md) · [integration decision](../../docs/adr/EngineIntegration1LegacySelection.md) |
| Rendering | [Rendering experiments](Performance/Rendering.md) · [architecture audit](../Validation/RendererArchitectureAudit20261203.md) · [later decisions](../../docs/architecture/rendering/Assumptions.md) |
| Simulation | [Simulation experiments](Performance/Simulation.md) · [physics review](../Validation/AdvancedPhysicsReview20261202.md) · [navigation review](../Validation/AI2DImplementationReview.md) |
| Authoring and services | [Delivery experiments](Performance/Delivery.md) · [geometry campaign](../Validation/AssetGeometryCampaignValidation.md) · [persistence review](../Validation/Foundation11Persistence.md) |
| Integration | [Delivery roadmap](Roadmap.md) · [known issues](../../KNOWN_ISSUES.md) · [architecture authority](../../docs/architecture/README.md) · [CI audit](../CurrentArchitecture/CISimplificationAudit20261019.md) |
