# Groundwork subsystem assumptions

Status: current campaign register, checked against Engine `53e0620faec51b4e95243edf9c12710dad1aa25a` plus bounded C service lifecycle/diagnostics,
Game `2b674640bf17083e3faf9002d4c113fb54096b80` plus common proof capture, frozen Native20/25/27/28/29/30 evidence,
and TV1 `286fda38f3ee641f39fe051537c7a6a6763aebf8`.

This records boundaries and evidence, not new Engine authority. Repository
invariants, versioned protocols and mechanically checked contracts remain
authoritative. Subsystems are alphabetically sorted. **Invariant** means a
required property; **Observed** is limited to the identified workload;
**Proposed** is unimplemented; **Open** must not be assumed true.

When changing a subsystem, review its rows before editing. Update the affected
row, evidence identity and regression controls with the change. Preserve a
falsified observation as historical; do not turn it into an unstated new default.
Resource numbers are calibrated profiles unless explicitly identified as an
input/security ceiling. An incomplete or failed check is never inherited as a pass.

## Acceptance and evidence

| ID | Status | Assumption, evidence and revalidation trigger |
|---|---|---|
| AC01 | Invariant | ProgressiveAvailabilityV1 requires safe arrival, collision-admitted traversal, responsive input/tools and bounded service, durable edits and reopen, valid publication, bounds and correct lifetime. Full-radius/scenery60s remains a benchmark. See [ProgressiveAcceptance](ProgressiveAcceptance.md). Changes to scope must name the owner direction. |
| AC02 | Observed | Best installed streaming reference is Native20/Authored18, `Hybrid-StreamingNext-20261206`. Native25/Game19 is a separately retained functional/profile reference. Compare proposed service changes with both where applicable, not only the last experiment. |
| AC03 | Invariant | Exact source/runtime/game/profile identities and original verdicts travel with evidence. Different asynchronous trajectories are not causal speedup experiments. Route completion is not complete coverage or smoothness. |
| AC04 | Observed | Native27 remains unselected. FarAimReplay01 reproduces BlockGrid occlusion of all25 Terrain targets at267's retained pose; comparison pose has23 valid targets. This explains that target refusal, not travel/edit/durability acceptance or Native27 causality. Address22's required partial-batch failure remains; successor address23 positively exercises the original assertion (25partial waits), without retagging22. Different-pose268 and disabled-mode controls cannot substitute. |
| AC05 | Invariant | Trace-derived timing/join claims require complete retained records and zero drops. Journey267 drops284352 records; its independent state samples remain observations, but its trace cannot supply a loss-free performance verdict. Managed CPU steps and host callbacks are not foreground/GPU frame times. |
| AC06 | Invariant | Capture windows must cover the claimed phase. Successful Legacy269/Native28 has late detailed180s capture and cannot establish outbound support. Native29/30 add an independent4096-record384KiB Main-only log; loss, missing/stale inputs or exhausted point budget mean insufficient/Unknown, not coverage. Sparse current committed upward triangles are not GPU visibility, rendered-area percentage or collision. Compare both policies on the same corrected capture; preserve269 and Seal01. |

## BlockGrid and scenery

| ID | Status | Assumption, evidence and revalidation trigger |
|---|---|---|
| BG01 | Invariant | Terrain retirement does not automatically retire generated trees/buildings. Groundwork owns bounded exact-region scenery activation, collision readiness, construction replay and retirement. Keep region ownership and cross-region feature rules. |
| BG02 | Observed | Latest successful full routes sample at most10 exact resident regions, against12 acceptance bound; this is not the same as native Terrain leaf count or distant logical scenery count. Revalidate direction reversal, edits, return and reopen after residency changes. |
| BG03 | Open | Distant trees can precede ground. Scenery draw/feature counts do not prove Terrain coverage. Missing coarse ground should outrank optional distant vegetation; gameplay-relevant nearby collision remains mandatory. |

## Canonical generation and geography

| ID | Status | Assumption, evidence and revalidation trigger |
|---|---|---|
| GE01 | Invariant | Finite, creator-managed and native source-backed worlds retain their versions, packages and saves. Global coordinates/source identities determine geography across regions. A semantic generator change needs explicit versioning and cross-region/edit/reopen evidence. |
| GE02 | Observed | The597-request numerical replay is identical across measured worker counts. Four workers improve that numerical workload2.14x; this is not an integrated game speedup or evidence that more workers solve availability. |
| GE03 | Invariant | Physical32-cubed six-byte sample packets are196608 bytes; visual35-cubed hierarchical packets are257250 bytes; GEH1 is15880 bytes. Do not classify one owner using another packet size. V2 completion analysis supersedes the retained incomplete V1 volume-zero classification. |
| GE04 | Observed | Eligible distant regions already use direct height-derived geometry, with selective volumetric fallback and exact interfaces. Current sampler includes certified curvature/ridge/clamp bounds. Do not repeat a heightfield conversion or assume all distant terrain uses MC33. |

## Compute and numerical service

| ID | Status | Assumption, evidence and revalidation trigger |
|---|---|---|
| CO01 | Invariant | Isolated Compute VMs consume immutable modules/inputs and return buffers; the authoritative runtime admits results. Workers do not gain DataModel mutation authority. Cancellation retains slots/heap until actual terminal drain. |
| CO02 | Observed | Frozen Game18/19 qualification uses8VMs,16 producer slots and64MiB/VM,512MiB aggregate quota. The editable Config defaults are1VM/depth2 and are NOT that staged configuration. Verify serialized authoring and all62 production modules, not just a Config text edit. |
| CO03 | Open | Spare CPU utilization or a pending physical job does not establish resource independence. Numerical and native execution use different owners; native source/visual/transaction jobs share TerrainRuntime's JobSystem. No protected Compute or native execution reservation is currently implemented by the overlap flags. |
| CO04 | Observed | The64MiB raw-result cache avoids roughly26–30% eligible submissions in two routes but does not demonstrate a coverage/frame gain. Default remains0. Cache hits, retained bytes and measured CPU saved are different quantities. |

## Construction, aim and terrain editing

| ID | Status | Assumption, evidence and revalidation trigger |
|---|---|---|
| ED01 | Invariant | ConstructionAim resolves BlockGrid cells and the shorter Terrain segment, preserving occlusion and unavailable collision as an error, never air. The normal editing authority, reach, material and durability checks still apply. |
| ED02 | Open | Native27 Journey267 never acknowledges a remote Dig. No-target/query/occlusion reason was not recorded; no data-loss or Engine-causality conclusion follows. Diagnostic268 lands elsewhere and never exercises its added no-target diagnostic. Keep267 failed before adopting27. |
| ED03 | Observed | The original proof's no-target continue skips position telemetry, allowing stale host descent samples. Separate Stage21 adds reason/fresh-position diagnostics only; all production and serialized authoring bytes match Game19. It is not a product fix or proof of267's cause. |

## Movement and collision

| ID | Status | Assumption, evidence and revalidation trigger |
|---|---|---|
| MV01 | Invariant | Flight/walking use the shipped collision/authority path and streaming frontier guards. Visual preparation never grants physical air or safe traversal. Keep slope, capsule/leaf interior, menu capture and ascent/descent regressions when these paths change. |
| MV02 | Observed | Requested fast flight is32m/s; successful journeys achieve less. Source-ready counters, incoming busy intent, sampled guard duration and actual speed are separate measurements. No universal full-speed or smoothness guarantee is established. |

## Persistence and storage

| ID | Status | Assumption, evidence and revalidation trigger |
|---|---|---|
| PE01 | Invariant | Acknowledged edits, uncertain-write handling, replay and source override freshness survive unloading/reopen. Failed reads do not become baseline authority. Do not retry uncertain writes as if they definitely failed. |
| PE02 | Observed | Reopen uses a path-bound project namespace. Preserve the original Project root and clone PlayData only. Successful263/266/268 verify all433 original project/save inputs unchanged. A copied Project path can accidentally test a fresh world. |
| PE03 | Observed | Native24's135-address spawn+remote union exceeded128; Native25's opt-in256 profile recovers that saved edit. Decoder/prepared/collision limits did not change. Tracking includes retiring records and edit-created canonical-air addresses. Numerical limits are not permanent architectural invariants. |
| PE04 | Open | Nominal spare storage slots are not a protected physical reservation. Storage admission, definite Busy and uncertain outcome must be distinguished before borrowing or cancellation policy changes. |
| PE05 | Observed | Native SourceDurability restores its root/leaf overlay through one pending-operation state machine before Initialized; ordinary revisits reuse restored source overrides. Game construction journals have separate regional reads. Do not optimize imagined per-region native reads or weaken initialization to improve startup. |

## Publication and geometry

| ID | Status | Assumption, evidence and revalidation trigger |
|---|---|---|
| PU01 | Invariant | Source/epoch/issuer/deadline, overrides, positive AND negative membership, material, current camera quality, exact contour/collar and atomic cohort requirements remain intact. A CPU cache install or worker Success is not publication. |
| PU02 | Invariant | Complete requested/chosen immutable draw witnesses and physical fallback/retirement remain consumer-current. Holding valid old output cannot justify stale or incompatible current-source geometry. |
| PU03 | Observed | The current mixed/frontier path already supports bounded compatible partial cohorts. Whole-root quality may still require many dependencies. Draw counts and bounding boxes are not covered ground area. Preserve exact selectors while assessing coarse-first service. |
| PU04 | Open | Observer Volume/Unknown can require withdrawing exterior output and clearing CPU height state. In266 one such clear removes1311 height records. Record does not say how many were ready or reusable; do not assume either a leak or a useful warm-cache benefit. |

## Renderer and TV1

| ID | Status | Assumption, evidence and revalidation trigger |
|---|---|---|
| RE01 | Invariant | TV1 stays separately owned, opt-in/OFF. Frozen286fda38 is not an integrated gameplay qualification. No rendering/physics/Node/Studio dependency adoption is implied by coordination. |
| RE02 | Observed | TV1 B reduces eligible-control1024 upload76.2% and conversion75.3%, while retaining generation, eligibility, original height Plan/Build, mixed proofs and publication. Original actual-source512 arms reach full91.3211/95.9412s and both fail60s. It is a conversion/resource optimization, not a coverage remedy. |
| RE03 | Invariant | This Groundwork branch's4096 Terrain display ceiling differs from Rendering9's1024 ceiling; Rendering9's4096 geometry selections are another resource. Never carry source equality or capacity qualification across those branches. |
| RE04 | Invariant | Public VisualCoverageKind is derived from PublishedExterior, not a complete classification of current generation work. A VolumeV1 label with nonzero ExteriorTargets does not prove the whole distant workload uses volumetric extraction. Use exact source/request/work events. Observer Volume during remote edited descent is not evidence of false interior detection during flight. |

## Resource accounting and profiles

| ID | Status | Assumption, evidence and revalidation trigger |
|---|---|---|
| RA01 | Invariant | Bound and charge retained, queued, decoded, converted, canceled, retiring and detached resources until actual ownership release. Intent to retire does not create credit. Atomic global admission must preserve critical guarantees. |
| RA02 | Observed | Current high stages select768MiB Terrain/64MiB scenery,128MiB Terrain preparation under136MiB world preparation and1GiB source CPU envelope. Physical source preparation has independent16MiB/two-decoder/two-ticket bounds. These are different owners, not additive measurements of physical VRAM. |
| RA03 | Invariant | Security/input ceilings, global ceilings, guaranteed subsystem reservations, optional targets, transient allowances and warm CPU caches must be named separately. CPU cache retention need not equal GPU residency; byte increases require reuse/coverage/frame evidence and denial/drain controls. |
| RA04 | Open | More jobs, memory, accepted buffers or cache hits do not establish useful progress. Preserve prior deduplication, regional invalidation, exact query reuse and compression; do not conceal missing dependencies or recurring work with higher limits. |
| RA05 | Observed | Final30/22 Progressive1024 has2746.63MiB private peak versus2334.26MiB Legacy (+412.37MiB), while sampled logical source visual peak is lower. Residual process growth is not fully attributed and blocks adoption; it is not by itself a proven leak. No quota is increased to conceal it. Logical owner envelopes are not complete process-heap or physical-VRAM measurements. |

## Service scheduling

| ID | Status | Assumption, evidence and revalidation trigger |
|---|---|---|
| SE01 | Observed | HasPhysicalWork combines pending tickets, native jobs and nonready required records. Legacy uses it to exclude visual stages with different resource needs. Progressive53e separates intent from service admission under explicit native/numerical reservations; actual PendingEdits frontier and original physical-mask/publication dependencies still fence conflicting work. Intent alone does not measure resource contention. |
| SE02 | Invariant | The common FIFO JobSystem supplies no priority or reservation by itself. Optional preparation can compete with source decoding and edit preparation. Any replacement must establish actual protected physical capacity before opening independent visual service. |
| SE03 | Observed | Complete-batch/typed collection intentionally retains original owners and forbids refill until drain. Collection4 reduces a burst but does not provide a hard millisecond bound or an all-stage fairness guarantee. Do not remove the barrier to free slots without qualifying cohort ownership. |
| SE04 | Observed | Native27 caches850 supplied results in266's late interval, yet movement/coverage is not consistently better than Native20. Two ordinary CPU Plan/build results take about20–24ms then hold their16MiB owners for5.153/4.811s. Those waits are not CPU execution time or proof that all are safely removable. |
| SE05 | Open | Engine53e0620fa implements one startup Progressive policy:2optional native executions in4workers,6optional Compute handles/14optional producer owners in8VM/16slots, physical-only unclaimed offers and original exact CPU/publication predicates. Native saturated service/intake/denial and original connected/mixed controls pass; fresh five-TU address23 b9797ba2 passes the original wide positive schedule (5Plan owners/25partial waits/7atomic replacements). Seven pure producer controls pass. Gameplay benefit remains unqualified. No family of overlap flags or default TV1 adoption. |
| SE06 | Invariant | Dispatch execution credit releases after actual callback/capture cleanup; original payload/owner charge remains through typed collection. Metadata includes a conservative fixed wrapper allowance. Legacy direct submissions are not counted by the Progressive dispatch counters; zero there does not establish an idle Legacy pool. Source status remains constant service observation, not collision/publication readiness. |
| SE07 | Observed | Native29 Progressive271 completes route/reopen but records1visual failure; partial diagnostic275 reproduces5failures/eight Work expirations after35s gameplay hold. Main-pumped waiting work cannot advance while paused. Final C/Native30 cancels unfinished optional owners, retracts matching Loading generations, terminalizes queued callbacks once and drains original charges; completed useful results retain original FinishedAt/currentness. Native d63f27d1 and fresh five-TU address25 c53e1861 pass exact queued-owner/resume/drain controls; actual512 route278/reopen passes35s pause with zero visual/scenery failures. No deadline extension or immediate slot release. Revalidate actual pause/resume after dispatch ownership changes. |
| SE08 | Invariant | Terrain-local reservations do not establish aggregate fairness or hardware capacity across other Engine subsystems or multiple Terrain runtimes. Recheck shared Compute/native/Main/resource ownership when integrating another subsystem; preserve each mutation/publication authority. Native connected convergence and one game's service observations are not a general scheduler qualification. |

## Validation and worker operations

| ID | Status | Assumption, evidence and revalidation trigger |
|---|---|---|
| VA01 | Invariant | Use the verified fiber route and bounded serial native qualification. Keep Computer Use/foreground launches off. No build/sync/archive during measured gameplay; preserve foreign jobs, existing caches, saves and sealed runtimes. |
| VA02 | Observed | Scoped address22 instruments only SourceVisualHierarchy/SourceResidencyTests; other Engine/vendor code is native and STL annotations are off. It is not whole-core/race/UBSan/GPU qualification. |
| VA03 | Observed | Enabled Address22 reaches the complete DAG proof, records72 Plan overlaps but zero observed partial-batch waits, then fails the mandatory positive exercise. Later collection assertions are unreached. Disabled same-binary wide control passes; it does not qualify enabled mode. A deterministic exercised successor gate is required before adoption. |
| VA04 | Invariant | Verified ZIP offload may remove only redundant task-owned remote bytes after local hash verification. Keep original receipts, failed traces, source/runtime identities and active build caches. Do not repeatedly lose work to avoidable disk preflight failures. |
