---
status: review
authority: non-normative
---

# Source visual hierarchy review

Independent static review of
[SourceVisualHierarchy.cpp](../../../src/terrain/SourceVisualHierarchy.cpp) and its direct
collaborators at `516bcad13c34a3f14db32d4efd5ac5b5423325fc` on `review/source-visual-hierarchy`. All
source line ranges refer to that tree. See the
[consolidation roadmap](SourceVisualHierarchyRoadmap.md) for experiments and stopping rules and
[World W1–W6](World.md) for the wider program. No code, test, policy or qualification changes. No
build, execution, remote timing or new performance claims.

## Decision in brief

**Start by measuring where a current, useful cover stalls on Legacy.** The strongest structural
candidate for large edited Hybrid views is repeated proof and reconstruction of almost the same
neighborhoods on Main. The strongest small control is a fully covered Volume plan with no possible
split that can still invalidate itself. Both are static findings. Neither establishes the cause of the
historical 46.09 ms Legacy p99. The much cited 112 ms demand interval was in the rejected Progressive
arm.

The expensive unit can be a decision that **does not** publish. A draw updates one selected camera.
Simulation services source worlds against earlier plans. Producers, receipt refills, observations and
extra views add work on different clocks. Count these separately. Start a comparison at equal physical
progress, edits, view and budgets. End at useful current draws and usable collision. Saving a scan
while hiding terrain or deferring the same work is a loss.

[Live gates](#which-path-is-live) · [Call order and views](#one-step-one-draw-other-readers) · [Physical, collision and sparse](#physical-service-and-the-cost-before-selection) · [State and sizes](#what-the-hierarchy-owns) · [Demand](#draw-demand-and-invalidation) · [Generation and cancellation](#step-producer-and-worker-lifetimes) · [Selection and eviction](#selection-and-eviction) · [Publication and observation](#publication-has-three-distinct-boundaries) · [Evidence](#evidence-and-decisions)

### Ranked opportunities

Rank is an estimate of **recoverable** cost for W1 and nearby regressions, based on reach, repeated
input size, how much could be skipped safely and corroborating history. High means repeated whole sets
or payload production could plausibly affect a tail. Medium means narrower phases or profiles. Low
means a smaller multiplier or weak exposure. Confidence concerns the redundant mechanism and its
reach, never milliseconds. Risk concerns incorrect output, ownership or behavior. The
[delivery order](SourceVisualHierarchyRoadmap.md#stages-and-stop-conditions) starts with smaller,
safer changes. Every speed or memory claim needs fresh remote measurements.

| Rank | Likely return and confidence | What to try and what would demote it | Risk and scope |
| --- | --- | --- | --- |
| 1 | High · medium | [Mixed selection](#exterior-cover). Share ordered inputs, reverse users and exact read results inside one immutable decision. Separate repeated rejections from legitimate new peers. Demote if most visits see different dependencies or the physical gate skips the work. | High · hierarchy, query, frontier |
| 2 | High · medium | [Demand and forest replacement](#hybrid-exterior). Count plan misses by reason, same products, canceled still-useful jobs and repeated coverage after small changes. Keep exact local diffs only if unrelated churn dominates. | High · planners, membership, read and retirement fences |
| 3 | Medium–high · high | [Physical support](#physical-service-and-the-cost-before-selection) and [cut checks](#common-and-generic-volume). Reuse unchanged support and ordered touching facts. Broad applicability even without LOD. Demote for tiny fine sets or frequent true transitions. | Medium–high · residency, runtime, cuts, collision observers |
| 4 | Medium–high · medium | [Accounting](#eviction-and-accounting), [pending and frame assembly](#publication-has-three-distinct-boundaries). Remove overwritten work and duplicate estimates, defer unused captures. Share charge inputs only if identical contexts repeat. Demote if admissions are rare and renderer or process waits dominate. | Low for local removals, high for lasting totals · hierarchy through publisher |
| 5 | High on eligible terrain · low | [Height baseline, Plan and Build](#producer-boundary). Quantify duplicate build/pack, rejection, canceled and never-used outputs before any new representation. Demote if most CPU surfaces support exact interfaces or are immediately reused. | Very high · source, geometry and renderer contract |
| 6 | Medium overall, high on large Volume changes · high | [Optional waves](#common-and-generic-volume) and [generic cover](#generic-cover). Prove a terminal plan, skip redundant exterior cleanup, reuse root results, then consider ordered balance candidates. Demote if almost all playback uses a stable restricted forest. | Low to high by step · generic planner and rollback |
| 7 | Medium for W2 or authored travel · medium | [Physical preparation](#edits-collision-and-persistence) and [decode](#detached-work-and-cancellation). Count discarded conditioning, duplicate validated decodes and empty directory scans. Demote for procedural-only or genuinely changed geometry. | Medium–high · canonical source, edit coordinator, provider |
| 8 | Low–medium · high | [Claims and Busy retries](#producer-boundary), [observation](#observation-can-be-part-of-the-workload). Return the matched key, avoid status-only full reports, count copies and repeated preemption. Demote if script turns and explicit reads are rare. | Low for private predicates, higher across Luau ownership |
| 9 | Profile dependent · low | [Other domains and sampled views](#multiple-views). Quantify service since last selection, repeated publication and pinned snapshots. Demote for single-world play. A service expiry or multi-camera union needs explicit product semantics. | High for policy change · simulation, GUI, editor and rendering |

No new correctness failure or measured speedup is asserted. For a compact Volume game, move 6 above
1–2. For a physical-only world start with 3 and 7. Do not add these estimates together.

## Which path is live

Read **default** at three different levels. A service policy, the presence of a logical source and the
creator's visual policy are independent gates.

| Gate at this revision | Consequence |
| --- | --- |
| `TerrainRuntime::Start` → [LegacyStartupControls and PreparationWorkers](../../../src/terrain/TerrainRuntime.cpp#L27-L42), [constructor and Start](../../../src/terrain/TerrainRuntime.cpp#L185-L218) | `GARGANTUAN_TERRAIN_SERVICE_POLICY` absent or `Legacy`. `GARGANTUAN_TERRAIN_{NUMERICAL_OVERLAP,PHYSICAL_PLAN_OVERLAP,PHYSICAL_PLAN_ADMISSION,PHYSICAL_PLAN_BUILD,PHYSICAL_BASELINE_INTAKE}` must each be absent or `Disabled`. Explicit Progressive or a rejected setting fails startup with `Unavailable` before initial residency. World initialization can throw. Two lazy preparation workers **per runtime**, four by explicit override. |
| Ordinary Field or [source binding](../../../src/classes/WorldRootSource.cpp#L32-L108) | No bound logical Terrain source means no `SourceResidency` and no call to the hierarchy. Binding requires authoritative offline ownership, compatible lattice, material and storage lifetimes. Authored capture and procedural empty initial Field have different startup costs. Physical residency, edits and simulation checks can run with zero distant demand. |
| [WorldVisualPolicy](../../../include/gargantuan/runtime/WorldVisualPolicy.hpp#L7-L66) and [WorldRoot initialization](../../../src/classes/WorldRoot.cpp#L1407-L1477) | Policy absent or default constructed leaves hierarchy off. `TerrainMaterialBlending` alone does not opt into terrain LOD. `Enabled && TerrainLod` on a valid source policy creates the optional owner on first demand. Sparse previews unless `HierarchicalTerrain` is also set. Hierarchical defaults to `Volume`. `HybridExterior` requires blending as well as hierarchy and has an additional source eligibility check. |
| [SourceVisualResidency::Update, Step and GetInfo](../../../src/terrain/SourceVisualResidency.cpp#L367-L509) | The optional facade constructs **both** implementations. Sparse passes null policy to hierarchy Update, calls hierarchy Step for drain and checks `Hierarchy->GetInfo().Jobs` in Step and TakeRequest. Hierarchical first collects sparse work and treats a still-active sparse job as busy. Mode change resets/cancels, counts old pins and jobs until drain, reports targets for the selected mode only. Even sparse or subsequently disabled calls in a profile need interpretation. |
| [ConfigureVisuals](../../../src/terrain/TerrainRuntime.cpp#L343-L377) and [UpdateVisualDensity](../../../src/terrain/TerrainRuntime.cpp#L497-L519) | Equal policy revision fast return. A change can restore fine, clear distant, invalidate or allocate `VisualDensityView`. For a logical source with a nonzero policy revision, the detail call advances empty interest to drain. The separately enabled resident-density experiment at revision zero deserves its own control. No second hierarchy here. |

**Ownership.** The Terrain shell holds Field, source and source persistence. Each attached WorldRoot
owns its own runtime and source residency. The latter shares `RegionSource` and `SourceDurability`,
borrows Field and runtime, and owns the optional facade.
[SourceResidency construction and teardown](../../../src/terrain/SourceResidency.cpp#L108-L151) inject
Main-side reads of verified and committed samples and physical contact. The issuer check resolves
object identity and current script execution against a weak realm. A worker must operate on captured
data, never retain a callback into that owner.
[World teardown](../../../src/classes/WorldRoot.cpp#L1518-L1531) releases source service before
runtime. Service destruction requests job stop, cancels outstanding tickets and clears coverage and
distant state. Runtime drops detail and coordinator, then shuts down jobs. Detached work, immutable
snapshots still held by publishers and persistent source overrides have distinct lifetimes. An erased
tile is no proof of memory release.

[QueueSourceRead and QueueSourceVisualRead](../../../src/terrain/TerrainRuntime.hpp#L43-L47) submit
directly into that runtime's [JobSystem](../../../src/runtime/JobSystem.cpp#L53-L155). The rejection
callback is supplied for the contract, with submission exceptions caught by the visual wrapper.
Workers pop FIFO. A 64-entry initial array can double on submission. There is no queue-level hard cap
or reserved physical lane here. Producer bounds, including edit and grid callers, determine reachable
occupancy. This does not establish unbounded submissions from a hierarchy. Stop alone does not remove
the queued closure. `Shutdown(true)` drains and joins, so queue age, the slowest old job and
destructor stalls belong in the model. Script Compute, persistence and GPU execution have separate
owners.

## One step, one draw, other readers

1. [Engine::Step](../../../src/Engine.cpp#L371-L420) drains mutations and content, then
   [StepSimulation](../../../src/runtime/EngineSimulation.cpp#L17-L46) advances the default world and
   each attached region before camera update.
   [StepPhysics](../../../src/classes/WorldRoot.cpp#L1997-L2032) calls
   [PollTerrainWork](../../../src/classes/WorldRoot.cpp#L1586-L1609) once **before** fixed substeps.
   Availability, runtime, edit-ticket and transfer-reservation gates matter. With discovery,
   [UpdateTerrainSourceDemand](../../../src/classes/WorldRootSource.cpp#L110-L125) calls `SetDemand`
   then `SourceResidency::Step` including visual Step. This precedes the `NeedsPoll` early exit, edit
   receipts and current camera demand. Even a blocked simulation can service source work. The visual
   plan here usually belongs to an **earlier draw**.
2. `TerrainRuntime::Poll` can install edits and return multiple receipts. `SourceResidency::Consume`
   runs before ordinary ticket delivery. Spatial collision pumping and physics health, staging and
   actual coverage checks follow. The state seen by a later draw can differ from that seen by
   hierarchy Step.
3. [PreparePresentation and DrawFrame](../../../src/runtime/EnginePresentation.cpp#L56-L116) run
   PreRender and GUI reconciliation, then select CurrentSpatialRegion or Workspace. A
   [clamped copy](../../../include/gargantuan/runtime/PlayerVisualDistance.hpp#L9-L31) of the camera
   drives demand. The publisher uses the authored camera.
   [UpdateTerrainVisualDensity](../../../src/classes/WorldRoot.cpp#L1472-L1487) first walks logical
   BlockGrid participants, then configures terrain, forwards source visual Update, then advances
   resident detail. Grid work can use the same source-read queue. Combined and physical snapshots go
   to Publish, then Draw. `WorkPhase::RenderPublication` starts **after** visual demand and these
   snapshot captures. Script turn dispatch follows draw. A synchronous demand span, a simulation poll
   and a frame publication span measure different intervals.
4. [Engine::PollSourcePreparation](../../../src/runtime/EngineContent.cpp#L102-L121) is another
   opportunity in hosted paths such as
   [Player](../../../src/host/player/StandalonePlayer.cpp#L660-L674) and
   [Play](../../../src/editor/PlaySession.cpp#L454-L464). It calls `PollTerrainWork(false)` for source
   worlds. [NeedsPoll](../../../src/terrain/TerrainRuntime.hpp#L43-L55) includes pending edits and
   [deferred storage reclamation](../../../src/terrain/EditCoordinator.cpp#L840-L848). Receipts can
   refresh masks and refill physical preparation. There is **no** new discovery, visual Step, claim
   reset or hierarchy publication collection in that call.
   [Play has polling opportunities after viewport submission](../../../src/editor/EditorViewportPresentation.cpp#L112-L125)
   and [after capture](../../../src/editor/EditorViewportCommands.cpp#L373-L380).
   [Player pause](../../../src/host/player/StandalonePlayer.cpp#L574-L580) can explicitly suspend
   source generation. Changing hold, paused and leaving states skip the shown Player poll.
5. [EditorHost::PumpTerrainAuthoring](../../../src/editor/EditorTerrainAuthoring.cpp#L65-L82) checks a
   pending edit's live world, calls `PollTerrainWork()` with
   [default discovery](../../../include/gargantuan/classes/WorldRoot.hpp#L357), then reads the ticket.
   This is a separate entry. A source Step here still requires an actual bound source, which the mere
   presence of an editor viewport cannot establish.

**Host multiplication.** [StandalonePlayer](../../../src/host/player/StandalonePlayer.cpp#L606-L621)
applies the setting and can consume zero to four simulation Steps in that loop. It
[composes every gameplay delta](../../../src/host/player/StandalonePlayer.cpp#L648-L674), substituting
a null gameplay input if none arrived. Only the last may request presentation on the graphics path.
This can multiply discovery, selection, demand and immutable frames per displayed image.
[Play's queue](../../../src/editor/PlaySession.cpp#L466-L474) instead can request full resync on
overflow. One host poll, one Engine Step, one submitted frame and one display refresh are different
denominators.

[MakeRenderCameraInput](../../../src/render/RenderExtractor.cpp#L143-L151) leaves the
[100,000 far default](../../../include/gargantuan/render/RenderExtractor.hpp#L43-L50).
[Publication](../../../src/render/RenderPublisher.cpp#L54-L64) records a policy distance.
[ApplicationDisplay](../../../include/gargantuan/render/ApplicationDisplay.hpp#L19-L32) and
[EditorViewport with graphics settings](../../../src/editor/EditorViewport.cpp#L498-L510) can apply a
[later overlay](../../../include/gargantuan/render/PlayerGraphicsOverlay.hpp#L12-L39) including
projection and fog. Compare actual presentation and effective demand at the same pose, including the
separate ViewportFrame limit.

### Multiple views

[GuiRuntime sampling](../../../src/gui/GuiRuntime.cpp#L1434-L1495) rate-limits per ViewportFrame,
retains a sample and shares `DomainCaptures` by region ID. It drops unused domains. A viewport without
a domain follows `ExtractViewportScene`.
[SpatialViewportCapture::Capture](../../../src/render/SpatialViewportCapture.cpp#L23-L116) sets far to
1,000, publishes existing world snapshots, updates delta maps and can reuse geometry. Each sampled
camera still runs publication, mesh/index/byte checks and object/pose assembly. Samples can pin older
geometry. [Edit preview](../../../src/editor/EditorEditViewport.cpp#L150-L159) and
[Play resync](../../../src/editor/PlaySession.cpp#L633-L650) also warrant separate capture rows.

A source search for `UpdateTerrainVisualDensity(` under `src` finds one production caller,
`DrawFrame`. There is no union of these cameras in Terrain demand. GUI can read before the selected
camera's Update. A never-selected domain can have physical service without a distant plan. Changing
the selected domain supplies no outgoing camera withdrawal in that call. Attached domains can still
Step their last plan. Measure retention, freshness after receipt or policy changes, and wasted service
before assigning an expiry rule. The potential gap is specific. A Poll can change fine state after
hierarchy Step. A sampled domain can then publish the combined snapshot before its next visual Update.
Test whether the necessary old optional draw survives and whether that creates a visible mismatch. No
stale draw is established here. Separate world count, sampled cameras, domain captures, primary draws,
shadows and actual GPU passes. Multiplying hierarchy Updates by viewport count would overstate the
current work.

## Physical service and the cost before selection

**Demand.**
[CollectSpatialCollisionDemand and PumpSpatialCollision](../../../src/runtime/SpatialResidency.cpp#L251-L304)
sweep twice. Discovery appends each live holder, including shared requests. Pump coalesces by request
with a linear search, sorts by age and priority, then caps captures.
[Limits](../../../src/runtime/SpatialResidency.cpp#L14-L16) include 64 holders and four captures per
pump. Duplicate boxes can repeat lattice expansion before map coalescing. Preserve holder expiry,
priority, required owners and transfer rights.
[WorldRootSource](../../../src/classes/WorldRootSource.cpp#L110-L172) also copies pending edit boxes
and optionally traverses Players to resolve routed kinematic characters with spacing-dependent margins
and bounded lookahead. Simulation computes character demand again even without automatic demand and
checks tracked parts, assemblies and soft bodies. Unsupported dynamics fail closed, including the
accepted backend check after applying changes.
[Kinematic sweeps, solver positions](../../../src/classes/WorldRoot.cpp#L1627-L1648) and
[ray coverage](../../../src/classes/WorldRoot.cpp#L1750-L1768) can independently revisit coverage.
Per-world player, part and query traffic has no hierarchy tile budget.

[RequiredKeys](../../../src/terrain/SourceResidency.cpp#L56-L68) rounds to whole 32³ leaves, expands
two **samples** each way and clamps the lattice.
[SetDemand](../../../src/terrain/SourceResidency.cpp#L216-L298) rebuilds an ordered map with minimum
squared scores, adding ready dirty override halos at score zero. Limits are
[128 regions, explicitly 256](../../../src/terrain/SourceResidency.hpp#L66-L71). Invalid or excessive
input resets the physical demand proof to unknown and returns false before replacing records.
WorldRoot discards the boolean and still Steps. No new coverage is certified by the failed demand.
Valid demand records the envelope **before** known-air filtering or capacity deferral. Retiring
records occupy capacity. Withdrawal cancels work and requests a clear, reentry needs a fresh
generation and must honor pending clears.
[Covers and TrackEdit](../../../src/terrain/SourceResidency.cpp#L166-L214) distinguish absent authored
data and explicit-air overrides from unknown procedural leaves and live transitions.
[HasPhysicalHeightContact](../../../src/terrain/SourceResidency.cpp#L639-L644) includes the envelope
and records without draws.

**Two different limits.** Before the
[union check](../../../src/terrain/SourceResidency.cpp#L226-L246),
[GetRegionChunks](../../../src/terrain/Field.cpp#L365-L380) applies
[128 captured chunks](../../../include/gargantuan/terrain/Field.hpp#L36-L38) to **each** expanded box
even on the 256 profile. This also applies to `Covers`.
[SourcePhysicalRegionProfiles](../../../tests/terrain/SourceResidencyTests.cpp#L289-L314) uses the
[default grid](../../../tests/terrain/SourceResidencyTests.cpp#L156-L158),
[spacing 1](../../../include/gargantuan/terrain/Types.hpp#L36-L46). The spawn boxes contribute 75 and
36 with 24 in common. Remote adds 48 to reach 135. The final oversized box spans 7 × 1 × 7 leaves,
hence 9 × 3 × 9 = 243 after expansion. It fails **before** the 256 union limit. The fixture usefully
checks preservation at 135 and
[separate edit tracking capacity](../../../tests/terrain/SourceResidencyTests.cpp#L332-L342). Use
individually legal boxes for the
[exact 256/257 demand test](SourceVisualHierarchyRoadmap.md#characterization-to-add). Merging
overlapping boxes into a bounding box can change both admission and required addresses.

**Proof repeated.** [UpdateFineVisualCoverage](../../../src/terrain/SourceResidency.cpp#L132-L143)
allocates a verified list, expands support for every raw chunk, then checks up to 27 region or
known-air lookups each.
[SetSourceVisualCoverage and CapturePhysicalRender](../../../src/terrain/TerrainRuntime.cpp#L269-L291)
validate order, uniqueness and key validity before equality. Pointer caching only saves downstream
copying/filtering/sorting. Count **two passes plus one per delivered receipt** for a successful
discovery and healthy initialized Step, including ordinary edit receipts and any host poll. See
[SetDemand](../../../src/terrain/SourceResidency.cpp#L226-L293),
[Step](../../../src/terrain/SourceResidency.cpp#L541-L564) and
[Consume](../../../src/terrain/SourceResidency.cpp#L482-L529). This cost exists with hierarchy
disabled. An unchanged held step with 100 fully supported raw chunks permits 5,400 support checks
before receipts. This is a loop bound only.

Do not simply drop a pass. Durable restore, decode collection, an exact no-op packet finishing a
record or a clear can change support between them. A receipt refresh precedes its refill, and
`Runtime::Poll` can have committed multiple changes before individual receipts are consumed.
Characterize a refill ending in a no-op before a snapshot reader. Reuse requires raw input identity,
support state transitions including disappearance, durable initialization, override and absent-air
validity, and explicit reset. Same-key mesh replacement still changes later visual dependencies. No
proof may grant movement from visual geometry.

**Generation and backpressure.**
[TakeRequest and Complete](../../../src/terrain/SourceResidency.cpp#L565-L624) offer physical
procedural work first. Two physical claims per Step and two native decode jobs are separate bounds.
Hitting the early physical gate can also prevent reaching the optional request path.
[StartJob, NativeRead and Collect](../../../src/terrain/SourceResidency.cpp#L315-L386) capture
immutable payloads, decode authored data or overrides, and may compare to the baseline to determine
density relation. A procedural override of unknown density with an exterior can require producer
input. Collection checks key, generation, requirement, stop, state, current override digest/presence
and issuer. Budget is 16 MiB including
[worker reservations](../../../src/terrain/SourceResidency.cpp#L19-L26). An air result over old
materialized data must be cleared. Collection precedes physical request expiry in Step. `Collect`
totals held dense bytes over all regions even with an empty job list. `Ordered()` is evaluated before
the job-limit break. Measure those no-work cases separately.

`Ordered` allocates and sorts by score and generation in Step, again inside an eligible
[AdvancePacket](../../../src/terrain/SourceResidency.cpp#L388-L480) which stable-sorts by serial and
retirement role, and at eligible producer polls. Even no eligible packet can incur both sorts. Eight
packet equivalents **per AdvancePacket call**, up to 32,768 exact Field comparisons, one submitted
ticket, whole leaf first with limit fallback to 16³ packets. Receipt refills multiply this work per
tick. Default two slots allow disjoint admission and retirement. Borrowed admission and shared read
relaxation are explicit controls. Exact no-ops can progress synchronously. Even a no-op can
[reserve a full write vector](../../../src/terrain/SourceResidency.cpp#L426-L450) before the first
comparison. Measure allocation churn separately from the Field reads. Peer capacity failure without
commit waits for that peer and retries serially. Credit arrives on drain. A clear racing renewed
demand restarts, a committed admission racing withdrawal must clear from packet zero.

`HasPhysicalWork` includes any pending packet, decode jobs or required non-Ready record, even a
failure. [GetPhysicalInfo](../../../src/terrain/SourceResidency.cpp#L650-L674) includes retiring and
failed as separate fields.
[WorldRoot::HasPendingPhysicalSourceWork](../../../src/classes/WorldRoot.cpp#L1479-L1487) uses edit
poll need and selected counts including retiring, excluding failed. The facade also receives
resident-detail busy in Step and on producer fallback. Do not merge these predicates by name. Failed
required work can hold optional service until retry or withdrawal.
[SuspendSourceGeneration](../../../src/terrain/SourceResidency.cpp#L530-L540) revokes generating
tokens separately from
[explicit retry of failed work](../../../src/terrain/SourceResidency.cpp#L629-L637).

**Other callers pay here.**
[BlockGrid::UpdateVisualSourceDemand](../../../src/classes/BlockGridVisualSource.cpp#L209-L245) sets
pause before the policy and visibility exit, refreshes weak queue and issuer closures on context
change, builds its own plan and updates variants. With no edit poll due, its pause check and each
applicable queue attempt can request the full physical report, which captures raw and verified render
state and walks every region. A private predicate matching exactly the selected states could avoid
that work. Keep the queue-time recheck.
[Configuration](../../../src/classes/BlockGridVisualSource.cpp#L151-L175) limits logical sources to
four per world, but the outer `ForEachBlockGrid` includes nonparticipants.

### Count per update

For one source world, count D successful demand replacements, S healthy initialized source Steps, U
early uninitialized Steps, C delivered receipts, Q of those matching source tickets, and A producer
polls passing the initial physical guard. Exclude exceptions and teardown. The counting window can
span multiple frames.

| Operation | Calls in that window | Why the distinction matters |
| --- | --- | --- |
| Verify fine support | D + S + U + C | A bad discovery still reaches Step. An unhealthy initialized Step can exit before its pass. A host-only poll adds only receipts. |
| Enter packet scheduling | S + Q | A full queue or peer barrier can return before sorting. At most one new ticket per entry. |
| Build score order | S + A + the above scheduling entries that reach `Ordered` | The packet path then stable-sorts again. No ready work is required for these traversals. |
| Hierarchy Step | One per S with a live facade, even in sparse drain | Holds, pending conversion, typed completion and busy gates determine depth. |
| Visual Update | One per selected DrawFrame reaching the facade | World count multiplies simulation opportunities. Sampling other cameras adds separate publishers and retained snapshots. |
| Read observations, complete tokens, poll retries | Caller dependent | No one-to-one mapping to new generation, edit, frame or claim. |

For example, one healthy successful discovery with one ordinary receipt and one source receipt gives
four support passes and two packet scheduling entries. With five eligible Take calls and both
schedulers reaching the sort, that is eight score orders plus two stable sorts, even if no new work
was claimed. Use actual raw support size and early exits on each visit. `Required` includes known air
and deferred addresses. `Ready` counts records. Subtracting those values cannot establish outstanding
numerical demand.

### Edits, collision and persistence

- [SubmitTerrainEdit](../../../src/classes/WorldRoot.cpp#L1538-L1566) gates revision, authority
  context, query coverage and tracking.
  [TerrainRuntime submission](../../../src/terrain/TerrainRuntime.cpp#L227-L261) distinguishes logical
  edits from source materialization.
  [Coordinator admission](../../../src/terrain/EditCoordinator.cpp#L692-L752) derives actual affected
  contour owners, dependency closure, immutable snapshot and active targets.
  [Poll](../../../src/terrain/EditCoordinator.cpp#L781-L837) checks earlier intersections, readiness
  and currency before a possible second worker phase.
  [Coordinator limits](../../../src/terrain/EditCoordinator.hpp#L126-L134) include four outstanding
  edits, 512 active chunks, up to 27 contour owners for a whole source leaf versus eight ordinary, 16
  MiB cohort and 64 MiB resident visual geometry. Do not infer overlap safety from spatial distance.
- [PrepareChunk and Prepare](../../../src/terrain/EditCoordinator.cpp#L256-L362) traverse 35³ halo
  samples per visited target, reject uniform input, extract or refresh materials, compare exact
  spacing, indices, edge and positions, and can suppress unchanged surfaces.
  **Collision conditioning still runs for nonempty surfaces when requested even after exact geometry reuse, before the unchanged-output filter.**
  [PhysicsStage::ReservePreparation and StageImpl](../../../src/terrain/PhysicsStage.cpp#L235-L359)
  can then skip new bodies for existing unchanged geometry. Count discarded work on seam paint and
  interior changes. Require an exact body/material/geometry proof, preserve the missing-body path,
  validation and capacity outcomes. Sign bits cannot establish identical MC33 connectivity.
- [RuntimePublisher and CombinedInstall](../../../src/terrain/TerrainRuntime.cpp#L54-L172) reserve
  detached fine render and provider preparation for source cohorts when available. Worker preparation
  runs visual then physical within one job. Main still validates, converts descriptions, adopts and
  stages bodies. Fine byte or count pressure can synchronously clear the **entire** optional stage and
  retry, even if a later stage fails. [Publish](../../../src/terrain/EditCoordinator.cpp#L444-L524)
  rechecks revision, preview, active leases and content, budgets footprint and resident maps, stages
  before Field commit, installs logical changes then providers, physics first. Failed retirement can
  leave committed Field with unavailable receipt and unhealthy physics. Preserve
  [quarantine and teardown](../../../src/terrain/PhysicsStage.cpp#L150-L227). A distant tile creates
  no collision.
- Semantic changes
  [copy the override map, encode changed chunks and check the full root](../../../src/terrain/RegionSource.cpp#L178-L220).
  [SourceDurability::BeginWrite and Step](../../../src/terrain/SourceDurability.cpp#L73-L207) encode
  again for the write revision, enumerate retained digests, poll persistence, verify or write parts,
  exchange the root and collect garbage. Reopen restores overrides. Materialization and retirement
  alone do not advance logical content.
  [Density knowledge](../../../src/terrain/RegionSource.cpp#L119-L125) can change independently. Split
  root cost, dirty halo retention, collision readiness, durable acknowledgement and visual reproof on
  the edit timeline.

### Sparse control

[Discover](../../../src/terrain/SourceVisualResidency.cpp#L137-L263) rescores candidates, samples up
to 512 published chunks for 16 seeds and neighbors including beyond support, walks up to 512 authored
directory entries plus overrides or 8 × 9 procedural probes. It sorts before trimming to 64
candidates, copies prospective halo sets, retains
[16 targets and 128 leaves](../../../src/terrain/SourceVisualResidency.hpp#L21-L23), removes old
targets and stops obsolete work.
[Collect and PrepareMesh](../../../src/terrain/SourceVisualResidency.cpp#L265-L328) use a single
active slot, a bounded empty-target cache and distinct source and geometry charges.
[Sparse Step](../../../src/terrain/SourceVisualResidency.cpp#L413-L456) checks capacity revision,
actual mesh ownership, deadlines and physical priority. This is a useful comparison for the common
source costs. It does not exercise hierarchical cuts, root rollback or mixed selection.

## What the hierarchy owns

[The public surface](../../../src/terrain/SourceVisualHierarchy.hpp#L4-L22) is small. Internally
[Impl, Tile, Work and PendingPublication](../../../src/terrain/SourceVisualHierarchy.cpp#L87-L264)
join several independent clocks. These names matter more than the translation unit's size.

| Identity or state | What it permits | What can still invalidate it |
| --- | --- | --- |
| Owner epoch, policy and source bindings, key including kind and level, monotonic generation, token and issuer execution | A specific authorized request or result | Reset, detachment, replacement, deadline, withdrawal, affected override or physical preemption |
| Desired plans, forced/optional/face epochs, `PlannedKeys`, `PlannedLeaves`, `ProofKeys` and face certificates | Membership, balance and exact empty terminals for selection | Changed contact, newly present or absent input, capacity, camera, collar, forced refinement |
| Baseline, faces, raw or packed mesh, cut, prepared and rejected neighbor signatures, height payload, local Plan, built version | A prospective variant or a reason to wait or refine | Different physical mesh, source read, domain, neighbor generation, actual peer plan, quality or retirement |
| `Published`, published content, coverage, physical dependencies, neighbors, exterior plan/version, error, bounds and renderer identity | The actual retained cover, including empty or physical roles with no optional draw | Eviction, render replacement, changed coverage, observer or quality, publication admission and downstream fallback |
| Work stop source and completion, retry metadata, presentation sequence, pending stamps, denial envelope and capacity revision | Which result may be inspected, retried, suppressed or installed | Requesting stop does not release reservations. A matching key alone cannot authorize reuse. |

[Startup switches](../../../src/terrain/SourceVisualHierarchy.cpp#L279-L411) leave regional execution
off. `Shadow` can compare a second selection structure. `Enabled` can import contact metadata
**after** parity and unlock specific scheduling paths.
[AdvanceRegionalSelection](../../../src/terrain/SourceVisualHierarchy.cpp#L531-L560) budgets 512
units, keyed by epoch, policy, membership, spacing and height.
[CaptureExteriorQuery](../../../src/terrain/SourceVisualHierarchy.cpp#L168-L184) still starts from
current tiles and domains. Plan and cut batches, independent intake, mixed preparation, shared height
metadata, broad discovery, height invalidation index, required-volume-first, retained-proof query and
publication coalescing have separate switches.
[Regional read shadow](../../../src/terrain/SourceVisualHierarchy.cpp#L57-L63),
[height lookup, top-band hints and numerical membership](../../../src/terrain/SourceVisualHierarchy.cpp#L3367-L3424)
also have gates. A positive test using these controls does not establish default use.
**Frontier selection, root addition, localized input checks, ordinary query scratch, preparation and retained proofs can run in Legacy without regional execution.**
Progressive is a different, removed service.

[CanOverlapSourcePreparation and CanOverlapExteriorPlan](../../../src/terrain/SourceVisualHierarchy.cpp#L343-L389)
require regional Enabled. With the switches unset, multiple externally generating tokens can overlap
native work, but a second supplied baseline cannot just fill the nominal width while the first is
active. Additional immutable volume work needs the compatible first job or draining batch state.
Mixing with suitable independent Plan inputs adds the mixed switch and positive and absent-read
exclusions. Independent Plan expansion adds the batch switch. Count an owner with several built meshes
separately from several owners. [Step](../../../src/terrain/SourceVisualHierarchy.cpp#L5735-L5755) can
wait on the slowest sibling. An old four-job comment cannot establish the active limit.

### Size and time bounds

Use `T` for live tile records, `H` desired heights, `V` restricted volume leaves, `D` fallback
domains, `F` verified fine chunks, `P` actual published roles, `W` wanted roles, `R` generic roots and
`O` overrides. Terms below count candidates before early exits, sometimes with additional tree lookups
or nested exact predicates. Measure these separately. Their maxima may be mutually exclusive.

- Default world resident/prepared budgets are 32/8 MiB, implicitly 16/4 MiB for terrain if enabled.
  [Generic and combined capacities](../../../src/terrain/SourceVisualCapacity.hpp#L7-L35) start at 192
  leaves, 256 records, 512 certificates. Generic reaches 1,024/1,536/2,048 at a 128 MiB terrain
  resident share. At 384 MiB, each
  [pure exterior planner](../../../src/terrain/SourceExteriorPlanning.hpp#L34-L44) can use 2,048
  leaves and 3,072 cumulative tree records. Shared live height plus volume admission has 4,096 leaves
  and 4,096 records. Distinguish live rows from cumulative splits, old published survivors,
  certificates and renderer draws.
- [Source budgets](../../../src/terrain/SourceVisualWork.hpp#L148-L184) require at least 4 MiB work
  space, normally 4 or 8 MiB and up to 16 MiB per selected work budget. CPU payload is resident plus
  prepared clamped to 64–512 MiB below the 384 MiB tier, 1 GiB at or above it. A policy can be valid
  but preparation unsupported. [Widths](../../../src/terrain/SourceVisualWork.hpp#L42-L82) of 4/8/16
  are ceilings under separate gates. They count neither workers nor universally active jobs.
- Finite storage and bounded seed windows do **not** give a Main time slice. A full capture, proof,
  replan, exact compare, synchronous removal or fallback can run to completion per attempt. Producer
  calls and observer queries can repeat within a script turn. Missing input, persistent pressure,
  repeated changes or a stopped but undrained owner have no constant bound in steps to useful cover.
  Aggregate domain, caller and retained-view costs require separate budgets. No inference of an
  unlimited tile container follows.

## Draw demand and invalidation

### Common and generic volume

[Update entry](../../../src/terrain/SourceVisualHierarchy.cpp#L5557-L5605) resets on policy revision,
refreshes source even before the policy exit, checks durability/work budget, prepares accounting
scratch and camera basis, refreshes observer and captures fine. It rebuilds and compares a key vector
on every eligible draw. A symmetric difference maps changed fine keys to sample boxes for exterior
invalidation. [CaptureVisualPhysicalCollar](../../../src/terrain/VisualPhysicalCollar.hpp#L21-L64) is
already guarded by keys **or** snapshot identity. It scans referenced vertices for diagonal and corner
contacts and triangle edges on exposed faces. Reusing the vector for an identical immutable capture is
plausible. Replacing a mesh under the same key must still refresh the collar and draw fences.

[Generic reuse and Build](../../../src/terrain/SourceVisualHierarchy.cpp#L5606-L5655) check a
32-sample cell, distance, collar, forced/face/optional epochs and cube containment or unavailable
collar. Even a hit calls `UpdateExterior`. A miss charges retained memory and scratch before
[VisualTilePlan::Build](../../../include/gargantuan/runtime/VisualTile.hpp#L81-L190). It covers a cube
with at most 27 roots, replaces a parent with all eight children, propagates mandatory/forced balance
on known coarser contacts and uses deterministic scoring. It already records contacts incrementally.
Each split still rescans nodes to mark and choose, and checks new children against prior live nodes.
Node creation scans required and forced sets. Look direction affects request ordering. A frustum-only
traversal would change the cover.

**Admission edges.**
[Player accepts 16 m](../../../include/gargantuan/runtime/PlayerSettings.hpp#L130-L132), and the
[distance resolver](../../../include/gargantuan/runtime/PlayerVisualDistance.hpp#L9-L31) can pass it
through. Generic Build requires at least 32 m. At the other end, a valid policy can request 2,048 m
with spacing 0.5. At origin the
[level-six maximum](../../../include/gargantuan/runtime/VisualTile.hpp#L25-L35) gives span 1,024.
[The root check](../../../include/gargantuan/runtime/VisualTile.hpp#L101-L125) gets high − low = 2 −
(−2) = 4 on each axis and allows only 2. On this generic path with scratch available,
[Update](../../../src/terrain/SourceVisualHierarchy.cpp#L5613-L5632) sets `PreparationUnsupported` and
returns without installing a new plan. Its
[next entry](../../../src/terrain/SourceVisualHierarchy.cpp#L5564-L5572) recomputes that flag from
preparation budget. Identical held draws can repeat preflight and refusal. The null-Build branch
leaves any previously installed plan in place. Trace old work and actual capture after a distance
change. These are controls for unsupported demand and recovery, outside the W1 timing inference.

[Membership replacement](../../../src/terrain/SourceVisualHierarchy.cpp#L5630-L5694) reconstructs
ancestor paths, ranks old overlapping draws to retain within capacity, withdraws obsolete publications
**before** CPU erasure, initializes coverage for new rows, reopens retired leaves, reclaims ancestors,
updates all coverage, stops obsolete work and records plan bounds. Scratch denial after a fine change
cancels pending and synchronizes cuts. An incomplete collar can clear published draws while allowing
discovery for better balance facts.

[CoverageFor and UpdateCoverage](../../../src/terrain/SourceVisualHierarchy.cpp#L956-L984) skip
charts, otherwise scan `F` fine boxes per volume record and append domain cuts. New generic rows just
computed the same coverage. A successful mixed volume update can do its own pass at
[line 3483](../../../src/terrain/SourceVisualHierarchy.cpp#L3479-L3484) and the caller can do another
on a key change at [line 5604](../../../src/terrain/SourceVisualHierarchy.cpp#L5602-L5605). Cut
changes invalidate physical substitutions and withdraw published keys.
[Physical validation](../../../src/terrain/SourceVisualHierarchy.cpp#L781-L851) also visits all tiles,
checks actual mesh IDs and compares an **ordered** containing-or-touching fine list per relevant
publication, potentially `P × F`. Intersecting boxes, touching resources, physical readiness and
no-draw proof are four different predicates.

**Concrete no-progress candidate.**
[RefineOptional](../../../src/terrain/SourceVisualHierarchy.cpp#L874-L888) checks full old-root
coverage, leaves, collar and headroom, then increments the optional allowance and epoch up to the
*leaf* limit. It does not ask whether the previous Build consumed that allowance or could split again.
This invalidates the next generic plan hit. With spacing 2, distance 32 and no collar the root span is
already 64 and level zero. No optional children exist. Once fully published with headroom, repeated
unchanged Step/Update pairs can keep rebuilding the same tree. More generally each accepted split adds
seven live leaves. Even using the loose combined leaf plus empty-certificate limit gives far fewer
useful splits than the allowance at high tiers. The allowance cap bounds the sequence. Confirm actual
epochs and first unchanged result. Account for `CoarsenOptional`, denial flags and within-cell score
changes before suppressing any wave.

### Hybrid exterior

1. [RefreshExteriorObserver](../../../src/terrain/SourceVisualHierarchy.cpp#L1077-L1116) can run on
   Update, Step, Take and Complete.
   [Source observer](../../../src/terrain/SourceExteriorObserver.hpp#L7-L22) enumerates overrides for
   changed or unknown density.
   [ProveExteriorObserver](../../../src/terrain/ExteriorHeightSource.cpp#L103-L132) checks support,
   can prove above the declaration or read four samples per Y level under a work limit. Verified reads
   test [pending dependencies](../../../src/terrain/EditCoordinator.cpp#L848-L853), even for a stopped
   or finished edit until Poll retires it. If unknown during pending edits, committed reads can
   establish hold intent only.
   [MaintainExteriorHold](../../../src/terrain/SourceVisualHierarchy.cpp#L3617-L3630) validates actual
   draws and can withdraw them while preserving CPU state. New selection and preparation pause.
   Neither an observer proof nor an empty display tile authorizes canonical air.
2. [UpdateExterior](../../../src/terrain/SourceVisualHierarchy.cpp#L3631-L3674) requires
   HybridExterior, blending, descriptor, exterior observer, complete XZ demand inside declared domain
   and material support. Otherwise
   [ClearExterior](../../../src/terrain/SourceVisualHierarchy.cpp#L1138-L1157) can run even on an
   unchanged **Volume** hit. It resets cursors, examines work, iterates tiles to reset waits/service
   and remove chart membership, runs `erase_if` over tiles, invalidates regional membership and drops
   cuts. This is repeated teardown traversal even when no charts exist. A guard must account for
   outstanding work, waits, previous publication, restricted forest, holds and service flags. An empty
   key set alone is insufficient.
3. An established mixed plan can bypass generic rebuilding.
   [ValidateExteriorPresentation](../../../src/terrain/SourceVisualHierarchy.cpp#L3584-L3615) still
   rechecks each published height's admitted error, inputs and visible fine overlap, potentially
   heights × `F`. Before deciding reuse, the owner walks payload accounting and forms a sorted unique
   vector of up to 1,024 required XZ cells from forced fallback, fine, collar and **all** overrides.
   Lower bound plus insertion can shift a quadratic number of elements. Reuse also needs eye cell,
   distance, containment, logical revision, required list and forced count. An unrelated revision can
   miss this gate despite local source invalidation. Even a distant
   [explicit clear](../../../src/terrain/RegionSource.cpp#L184-L205) can participate.
   [Overrides alone](../../../include/gargantuan/terrain/RegionSource.hpp#L13-L15) are capped at 512
   entries. The [combined column check](../../../src/terrain/SourceVisualHierarchy.cpp#L3647-L3656)
   happens before the
   [planner's domain filter](../../../src/terrain/ExteriorHeightSource.cpp#L155-L166). Compare the
   same columns across many Y levels with equally many distinct XZ addresses. Do not infer that
   overrides alone overflow this list.
4. On a miss, a second accounting preflight includes structural scratch.
   [BuildExteriorHeightPlan](../../../src/terrain/ExteriorHeightSource.cpp#L144-L198) already indexes
   mandatory ancestors and balances whole quadrants, but re-searches leaves per wave and classifies
   output against required cells.
   [Height reconciliation](../../../src/terrain/SourceVisualHierarchy.cpp#L3675-L3736) checks override
   halos across all Y, stages forced or volume fallback for later waves, copies planned sets and
   preallocates added rows, diffs height membership, invalidates affected reads and preserves
   published rows. Reentry needs a new generation.
   [InvalidateExteriorPlans](../../../src/terrain/SourceVisualHierarchy.cpp#L2780-L2815) can test
   changed heights and boxes per chart and release prepared plans without granting an old draw a new
   proof.
5. [UpdateExteriorVolumes](../../../src/terrain/SourceVisualHierarchy.cpp#L3355-L3484) validates even
   a hit by counting all planned volume leaves and testing membership. On a miss the eight-neighbor
   island ring can scan height leaves for each neighbor by default. A new coarse contact resets the
   cell and returns for another wave.
   [BuildExteriorVolumePlan and IsExteriorVolumePartition](../../../src/terrain/ExteriorVolumePlan.cpp#L30-L135)
   cover the entire eye Y cell interval, already index required/forced ancestors, repeatedly intersect
   children with up to 1,024 domains and independently prove domain volume totals and root ownership.
   Partition validation is a separate caller check. Changed domains **or leaves** rebuild
   [clips](../../../src/terrain/ExteriorVolumeClips.cpp#L50-L97) for every new leaf and compare
   old/new domains both ways, up to `D²`. Same output still stages sets on this slow path. A changed
   leaf list alone can cancel all pending publication and volume work, reset regional waits and
   regenerate loading rows even with an empty domain difference. Count discarded useful work before
   narrowing that fence.
6. [RefineExteriorTopContacts](../../../src/terrain/SourceVisualHierarchy.cpp#L3485-L3512)
   reconstructs islands and can test `V × D` even before the final busy gate.
   [SimpleExteriorShape](../../../src/terrain/SourceVisualHierarchy.cpp#L3524-L3531) requires equal
   levels, current view and material support. Any volume fallback, physical keys, required collar, raw
   fine chunks or pending edits disqualify it. Unequal, edited or physically anchored views exercise
   much more than the simple case.
   [Quality preflight and simple selection](../../../src/terrain/SourceVisualHierarchy.cpp#L3532-L3583)
   can trigger another wave. A camera turn, FOV or viewport change within a cell still changes error
   eligibility.

[RefreshSource](../../../src/terrain/SourceVisualHierarchy.cpp#L985-L1045) short-circuits an equal
logical revision. On change it diffs
[override identities](../../../src/terrain/VisualOverrideFence.hpp#L14-L44), visits tiles,
prepared/rejected/admitted neighbor lists, workers, proofs, certificates and forced sets, withdraws
affected presentations, and resets more general scheduling state. Preserve the distinction between
absent, explicit clear and replaced bytes, the strided halo and the all-Y height footprint.
[RefineCanonicalOverride](../../../src/terrain/SourceVisualHierarchy.cpp#L4328-L4341) can withdraw and
split a coarse volume before dispatch.
[Local height eligibility](../../../src/terrain/SourceVisualHierarchy.cpp#L1179-L1199) independently
excludes physical demand and records, desired level-zero anchors, raw and visible fine. Positive read
lists alone miss new neighbors in previously empty space.

## Step, producer and worker lifetimes

[Step](../../../src/terrain/SourceVisualHierarchy.cpp#L5711-L5802) resets immediate-height allowance
and recovery pressure, applies physical exclusion, refreshes source, validates physical substitutions,
refreshes observer and hold, and collects pending publication. A still-owned publication returns
early. Otherwise it expires work, collects typed exterior outcomes, expires generating tokens, prunes
handoffs, waits for batch completion and collects only baseline-tagged results. A hold exits after
drain work. Regional selection, reclaim and top contact refinement precede the frontier/addition
alternatives. If neither handles the opportunity, cuts and interface preparation follow. Batch
extensions have their own gates. Only then does the final guard exclude absent policy, active or
pending work, physical exclusion, uninitialized storage and handoff before pruning lost draws, trying
exterior or generic publication, optional refinement and native requests.
`SourceHierarchyPollPreparation` encloses the later publication scope. A busy or idle count alone
cannot identify the work performed.

### Producer boundary

[Terrain::TakeSourceRequest](../../../src/classes/TerrainSource.cpp#L96-L127) returns read-only
metadata, including generation, bindings and footprint for heights. `AllowVisual=false` skips optional
claims. A
[physical-only Take that reaches the fallback](../../../src/terrain/SourceResidency.cpp#L574-L588)
still updates visual busy state before that check, so it can preempt outstanding visual claims. After
[SourceAccess](../../../src/classes/TerrainSource.cpp#L22-L41) checks the offline authoritative
script, [CompleteSourceRequest](../../../src/classes/TerrainSource.cpp#L160-L178) copies the bounded
Luau buffer **before** [MutationGateway](../../../src/runtime/MutationGateway.cpp#L467-L500) checks
gameplay origin, live object/scope, token and size and derives the issuer. Physical ownership is
attempted first, then the selected visual mode.

**Physical lookup cost.** [SourceResidency::Owned](../../../src/terrain/SourceResidency.cpp#L565-L572)
checks issuer equality and **forms the physical token string before testing Generating**.
[Air admission](../../../src/terrain/SourceResidency.cpp#L373-L385) and
[FinishPacket](../../../src/terrain/SourceResidency.cpp#L473-L480) can leave the same issuer on Ready
rows. Thus a visual completion or failure from the same script can pay string construction across many
ineligible physical records before the hierarchy lookup even starts. Check state first and count
actual formats and allocations. Accepted data is copied again into immutable preparation storage. Busy
retries can redo the first copy. Keep script-thread production, numerical work, transfer and native
preparation as separate clocks.

- [TakeRequest](../../../src/terrain/SourceVisualHierarchy.cpp#L5803-L5845) checks current source,
  stop/expiry, physical priority, pending cancellation, issuer, observer and outstanding generations.
  Four simultaneous visual claims by default, independently of preparation slots. It counts generating
  rows, then [Requested](../../../src/terrain/SourceVisualHierarchy.cpp#L4251-L4311) scans `T`, checks
  held work, pending wanted and input lists, overrides, required roots, collar membership and
  ancestors. Shape classification is inside the volume candidate loop.
  [Ordering and debt](../../../src/terrain/SourceVisualGenerationFairness.hpp#L12-L56) retain
  canonical and required work, level, score and key ordering. Procedural hybrid debt can serve
  noncritical volume after three competing height claims. Root-generation hints/alternation require
  regional Enabled. Debt advances on successful issue. Coarse override refinement must wait for
  compatible ownership.
- [Owned](../../../src/terrain/SourceVisualHierarchy.cpp#L3920-L3924) scans for exact live issuer,
  deadline and token, returns a tile pointer.
  [Complete and FailRequest](../../../src/terrain/SourceVisualHierarchy.cpp#L5846-L5883) rediscover
  its key by scanning the map, then Complete can scan it **again** for Busy handoff or admission.
  Return a decision-local key/row pair. Revalidate after anything able to mutate membership. No
  persistent pointer or second token registry is necessary. Volume is 35³ × 6 = 257,250 bytes. Height
  requires the exact framed size. Invalid, Stale, Busy, accepted and failed have distinct retry
  consequences.
- [Handoff](../../../src/terrain/SourceVisualWork.hpp#L82-L127) retains bounded identity metadata, no
  provider data. FIFO first-observation order, 8 ms grace beginning at the first eligible free
  opportunity, one due offer, no retry rearming.
  [SetPhysicalBusy(true)](../../../src/terrain/SourceVisualHierarchy.cpp#L5696-L5710) requests pending
  conversion stop and calls `SuspendSourceGeneration`. Suspension itself clears handoff and revokes
  generating tokens with fresh generations. Explicit pause
  [also reaches physical and sparse claims](../../../src/terrain/SourceResidency.cpp#L530-L540),
  without that pending stop in the suspension call. Repeated true calls from discovery, Step and
  producer fallback can rescan all tiles after the first revocation. This does **not**
  indiscriminately abandon native preparation. A simple previous-busy bit is unsafe across newly
  accepted claims, policy changes or pending ownership.
- Supplied heights alone can take
  [immediate Main preparation](../../../src/terrain/SourceVisualHierarchy.cpp#L5855-L5868) when idle.
  Two attempts per hierarchy Step and less than 2 ms **already spent** on entry. One attempt may
  exceed 2 ms. Failed attempts count.
  [PrepareExterior](../../../src/terrain/SourceVisualHierarchy.cpp#L3737-L3810) decodes, checks cells
  and interior, builds a baseline surface, bounds, compacts, packs and can apply the result inline.
  Baked archive reads remain asynchronous.
  [ReadExteriorHeight](../../../src/terrain/RegionSource.cpp#L161-L176) verifies and decodes the
  patch, frames it, then the common path decodes the frame. Missing patches can trigger refinement. A
  mixed target may later incur another full interface-aware build and pack. Measure the fraction of
  baseline outputs actually used before proposing a shortcut.

### Detached work and cancellation

[Prepare](../../../src/terrain/SourceVisualHierarchy.cpp#L3925-L3985) captures coverage, restricted
domains, physical mesh, neighbor and face pins, base, override closure, input data and immutable
source definition. It funds the owner before queueing.
[Volume preparation](../../../src/terrain/SourceVisualHierarchy.cpp#L3986-L4133) can decode a packed
base or gather a new 35³ halo. Authored input already uses ordered gathering, a two-leaf cache and
bounded edge reconstruction. [ReadAuthored](../../../src/terrain/RegionSource.cpp#L102-L113) verifies
and decodes a present canonical artifact, then the caller decodes again to materialize samples. The
same pattern occurs in physical and sparse reads. A coarse empty-looking authored result can scan the
entire baseline directory and override subset before accepting or refining. Verify actual decode
counts, directory cardinality and cancellation delay. Retain corruption and all-air artifact
rejection, exact override precedence, halo layout and memory accounting.

Capture of faces, extraction, material compaction, optional reduction, stride correction,
[seam construction, clipping and packing](../../../src/terrain/SourceVisualHierarchy.cpp#L4134-L4249)
have independent failure and stop checks. Coarse neighbors may be unpacked repeatedly. A degenerate
seam can demand finer neighbors. A coplanar ambiguity can expand the volume region. A verified
physical substitution may release its duplicate CPU base.
[ApplySourceResult](../../../src/terrain/SourceVisualHierarchy.cpp#L3811-L3918) revalidates
completion, epoch, closure, generation, issuer, physical identity and replacement budgets,
differentiates failed or stale work, rejected signatures, held derived work and accepted baseline.
Only accepted current cache data should wake dependents. Ready alone says nothing about a compatible
seam or a displayed draw.

[SourceVisualWorkCompletion and typed baseline collection](../../../src/terrain/SourceVisualWork.hpp#L14-L41)
publish `FinishedAt` with release/acquire. A late Main poll can accept on-time work.
[Submission guards](../../../src/terrain/SourceVisualWork.hpp#L129-L143) terminalize exceptions. A
Plan, Build or RetainedProof finishing between collectors stays with its typed collector.
[CollectExteriorTarget](../../../src/terrain/SourceVisualHierarchy.cpp#L2000-L2110) waits for terminal
siblings, can hold a current funded completion during physical exclusion before deadline, then
rechecks exact inputs, role, state and observer. The remaining busy case can reject a result.
[Recovery and waits](../../../src/terrain/SourceVisualHierarchy.cpp#L1883-L1999) distinguish missing
numerical input, regional read wait and resource pressure. Even waking a changed input can visit every
height row. Numeric waits require regional Enabled. A target with `RegionalHeightReads` can occur by
default.

### Which clock decides

The [30 s lifetime](../../../src/terrain/SourceVisualHierarchy.cpp#L54-L56) is per stage. A produced
token, the [loading job](../../../src/terrain/SourceVisualHierarchy.cpp#L3938-L3971) it starts and a
[later publication](../../../src/terrain/SourceVisualHierarchy.cpp#L4716-L4722) get distinct
deadlines. There is no 30 s end-to-end guarantee. Apply the original inequality at the boundary.

| Owner | Late poll and release behavior |
| --- | --- |
| [Physical claim and decode](../../../src/terrain/SourceResidency.cpp#L542-L603) | Token must still be generating and before deadline. [StartJob](../../../src/terrain/SourceResidency.cpp#L309-L326) gives Loading a new deadline. [Collect](../../../src/terrain/SourceResidency.cpp#L353-L386) uses Finished with no finish timestamp, before the healthy Step's timeout sweep. A valid completed job can enter admission even at a late poll. A finished job left Loading by byte pressure can still time out. Cancel requests stop and ticket cancellation. Keep counting jobs and packets through drain. |
| [Sparse](../../../src/terrain/SourceVisualResidency.cpp#L265-L314) | Check the job completion clock, plus a [separate leaf deadline](../../../src/terrain/SourceVisualResidency.cpp#L419-L428) after collection. A supplied decode starts a new work timer but [retains its leaf deadline](../../../src/terrain/SourceVisualResidency.cpp#L463-L479). Compare a late poll while unfinished with one after completion. |
| Hierarchy baseline, cut and typed jobs | [ExpireWork](../../../src/terrain/SourceVisualHierarchy.cpp#L223-L227) uses `Now` before completion, `FinishedAt` after acquire, expiring at or beyond deadline. [Physical wait](../../../src/terrain/SourceVisualWork.hpp#L24-L40) additionally needs **now** before deadline. [Still excluded on release](../../../src/terrain/SourceVisualHierarchy.cpp#L2015-L2068) rejects typed admission. A successful derived baseline during [observer hold](../../../src/terrain/SourceVisualHierarchy.cpp#L3817-L3846) can instead be discarded for retry with a retained base. An on-time result alone grants no publication. |
| [Pending renderer conversion](../../../src/terrain/SourceVisualHierarchy.cpp#L4593-L4621) | At a poll, only an unfinished owner is timed out by the clock. Done bypasses that comparison but still needs exact currentness. A previous stop remains disqualifying. Compare a poll just before completion to a single poll after it. |

Stop is cooperative. A removed record may still be pinned by Work or Pending.
[Reset](../../../src/terrain/SourceVisualHierarchy.cpp#L1045-L1052) requests stop, clears plans and
renderer state and advances epoch.
[Destruction](../../../src/terrain/SourceVisualHierarchy.cpp#L5552-L5556) also requests stop. Track
bytes until the last real owner releases them. Test pause with held tokens separately from a long gap
after worker completion, canceled pending conversion and issuer destruction. `RetryFailures` does not
resurrect a stale identity.

## Selection and eviction

### Generic cover

[Select](../../../src/terrain/SourceVisualHierarchy.cpp#L4343-L4352) accepts certified empty terminals
and otherwise requires ready parents. All eight children must resolve before replacing a parent, with
no fallback through forced refinement, a required collar or retired payload.
[Publish](../../../src/terrain/SourceVisualHierarchy.cpp#L5348-L5409) validates physical and published
coverage, checks epochs and recursively builds an ordered wanted set **before** the unchanged exit.
That exit avoids the heavy rollback loops on a stable clean cover. A changed decision can enter both
of the following closure loops.

1. [VisualPublicationCover::Build](../../../src/terrain/VisualPublicationCover.hpp#L13-L51) selects
   per root again, closes blocked roots through overlapping old tiles until stable and rebuilds wanted
   and retained sets.
   [RetainCurrentPublications](../../../src/terrain/SourceVisualHierarchy.cpp#L4849-L4861) uses actual
   renderer identity, the dirty candidate's published generation, global source revision, physical
   dependencies and ordered neighbors. An unrelated revision can therefore affect this particular
   reuse even when targeted invalidation kept the tile.
2. [Future closure](../../../src/terrain/SourceVisualHierarchy.cpp#L5386-L5473) rejects hard
   incompatibilities. [CoversOld](../../../src/terrain/SourceVisualHierarchy.cpp#L4495-L4505)
   reconstructs root bounds and sums clipped volumes across `W` for each missing old key. The balance
   loop considers `W²` ordered pairs, rejecting most by level gap.
   [VisitPublicationNeighbors](../../../src/terrain/SourceVisualHierarchy.cpp#L4776-L4848) already
   uses a direct dyadic covering neighbor per face. Remaining level-zero physical and domain searches
   are linear. Empty-neighbor evidence, face transitions, rejected signatures and retained old sides
   can trigger refinement or block a changing root. Eight transition preflights bound one specific
   operation.
3. [Actual closure](../../../src/terrain/SourceVisualHierarchy.cpp#L5474-L5549) holds missing
   preparation against the old cover, rebuilding even when the missing list is empty. It repeats
   old-volume, pair and neighbor tests. Both retry loops allow `R + 1` attempts, with possible early
   exits or set changes. For illustration, 700 wanted roles imply 490,000 ordered level comparisons
   for one uninterrupted pair pass. This does not imply 490,000 exact contacts. If no publication
   advances, one preparation may use the stable **future** signature. Rolling back its inputs to
   today's actual neighbors can recreate oscillation.

Keep separate decisions for future and actual. Reuse unchanged root selections, bounds and
deterministic candidate order within one unmodified decision. Discard them if forced refinement,
blocked cohort or membership changes. The existing dyadic face optimization cannot answer edge/corner
balance across arbitrary levels.

### Exterior cover

- [PublishExteriorFrontier](../../../src/terrain/SourceVisualHierarchy.cpp#L5100-L5204) requires
  current restricted volumes, nonsimple shape, idle ownership, no physical exclusion and initialized
  durability. It validates quality, charges scratch, materializes and sorts `H + D` seeds, rotates
  through at most four in the main loop and can try more through root service.
  [ExteriorFrontierSupport](../../../src/terrain/SourceVisualHierarchy.cpp#L1727-L1780) traverses old
  chart volume edges for a count, copies desired heights and published keys, traverses again for
  reverse users, sorts them and calls the
  [indexed closure worklist](../../../src/terrain/SourceVisualFrontier.hpp#L132-L228)
  **per support evaluation**.
  [SelectExteriorFrontier](../../../src/terrain/SourceVisualHierarchy.cpp#L1790-L1872) still verifies
  actual retained roles, versioned pairs, cuts, support and balance. Four probes do not cap work at
  four tiles. The immutable inputs to the worklist are better sharing candidates than its
  seed-dependent result.
- [PrepareExteriorRootPlan](../../../src/terrain/SourceVisualHierarchy.cpp#L5022-L5099) alternates
  opportunities, including unsuccessful ones, scans eligible roots and can call addition and frontier
  again for a blocker.
  [PublishExteriorHeightAddition](../../../src/terrain/SourceVisualHierarchy.cpp#L5205-L5298) tries up
  to nine roots in distance order, with
  [whole-root, peer and retained-output checks](../../../src/terrain/SourceVisualHierarchy.cpp#L1578-L1655).
  These paths can produce a Plan, Build, volume cut or retained proof as well as a publication.
  [Demand retirement](../../../src/terrain/SourceVisualHierarchy.cpp#L1441-L1547) checks actual draw
  or strict committed no-draw identity, root/required contact, physical demand, raw and visible
  geometry, support and potential reads. A given old row can cost scans over leaves, roots, required
  keys, fine and height peers. Out of desired membership does not by itself permit retirement.
- [PrepareExteriorVolumeCuts](../../../src/terrain/SourceVisualHierarchy.cpp#L4862-L4920) may test all
  readiness, construct a wanted set and examine leaves again.
  [PrepareExteriorInterfaces](../../../src/terrain/SourceVisualHierarchy.cpp#L2264-L2419) can try
  complete input capture first, then root and local build candidates, then a rotating early Plan
  window (normally four exact attempts, 16 early build candidates) or full-horizon Build, Plan and
  compatibility passes. Even with batching disabled, after a handled frontier
  [Step's argument gate](../../../src/terrain/SourceVisualHierarchy.cpp#L5762-L5773) can call
  [ExteriorNumericIntakeIdle](../../../src/terrain/SourceVisualHierarchy.cpp#L385-L398) over `H + V`
  before [ExtendExteriorPlanBatch](../../../src/terrain/SourceVisualHierarchy.cpp#L2741-L2745) returns
  at the disabled gate. Preserve enabled behavior and any required trace evidence when moving that
  check.
- [CaptureExteriorInputs](../../../src/terrain/SourceVisualHierarchy.cpp#L3255-L3354) can reuse a
  fully current capture. A target may use a no-anchor envelope or regional numerical reads. It still
  counts leaves, budgets metadata against full cardinalities, visits heights, restricted volumes and
  visible fine, and captures relevant override identities.
  [PrepareExteriorTarget](../../../src/terrain/SourceVisualHierarchy.cpp#L2560-L2694) checks density
  relation, walks tiles for peer captures, validates prepared peers, then workers
  [warm up to 16 geometric volumes](../../../src/terrain/SourceVisualHierarchy.cpp#L1214-L1255), plan
  exact interfaces, localize pins and prove common layouts.
  [BuildExteriorMesh and BuildExteriorPlanned](../../../src/terrain/SourceVisualHierarchy.cpp#L2420-L2481)
  can build and pack within the Plan reservation.
  [Later build options](../../../src/terrain/SourceVisualHierarchy.cpp#L2482-L2559) include a local or
  provisional build and up to four outputs sharing one Work budget, independently of multi-job
  batching.
- [EvaluateExteriorInputsCurrent](../../../src/terrain/SourceVisualHierarchy.cpp#L2933-L3040) checks
  both **absence** of newly relevant height, volume and physical dependencies and **presence** of
  exact captured numerical, cut, topology, generation, mesh and override facts. It can fall back to
  full scans and nested pin searches.
  [PublishedExteriorInputsCurrent](../../../src/terrain/SourceVisualHierarchy.cpp#L3041-L3059) checks
  admitted roles against actual resource identities.
- [SourceVisualQuery](../../../src/terrain/SourceVisualQuery.hpp#L140-L215) already provides
  decision-local role memoization, domain/anchor acceleration and bounded scratch.
  [Contact and candidate helpers](../../../src/terrain/SourceVisualQuery.hpp#L270-L394) have exact
  fallbacks. Multiple captures can rebuild keys and domain order in one Step. Never carry raw tile
  pointers, spans or positive results across a mutating call, queue, poll or callback. The
  [fresh selector wrappers](../../../src/terrain/SourceVisualHierarchy.cpp#L1402-L1427) intentionally
  limit simultaneous stack frames. The
  [query layout](../../../src/terrain/SourceVisualQuery.hpp#L145-L205) has 4,096 fact slots, a 12-peer
  fast row and eight cached membership identities.
  [Domain masks](../../../src/terrain/SourceVisualQuery.hpp#L215-L250) cost up to 8 × domain count ×
  ⌈key count / 64⌉ bytes for that construction, with capacity reusable within the query. They already
  choose the narrower sorted axis before exact 3D tests.
  [Size guards](../../../src/terrain/SourceVisualQuery.hpp#L389-L399) allow 256 KiB inline per query,
  512 KiB for two, plus up to 512 KiB heap per mask index. These are ceilings. Count construction,
  resets, rows with missing fast paths and peak nested frames before adding any more metadata.
- [PublishSimpleExterior and PublishMixedExterior](../../../src/terrain/SourceVisualHierarchy.cpp#L5299-L5347)
  revalidate quality and distinguish the equal-level family from
  [mixed selection](../../../src/terrain/SourceVisualHierarchy.cpp#L1656-L1689). Mixed checks all
  desired heights, up to four side/domain searches each at level zero, and cuts and actual or
  available volume outputs. It can borrow a completed, no-mutation interface decision. Height charts
  never go into cubic selection. Several stages can validate quality again on a single unsuccessful
  pass. Transient admission, saved capacity denial and unproved replacement must remain
  distinguishable.

**A failed search has measurable structure.**
[One main scan](../../../src/terrain/SourceVisualHierarchy.cpp#L5104-L5132) already shares a charge
snapshot and query. Let `k` be the number of seeds reaching support and passing its scratch gate. With
`E` drawn-volume references in the retained chart inputs, this pays `2k` traversals of old volume
lists (including undrawn entries), `k` copies each of the height and published ranges and `k` sorts of
`E` reverse edges. Four such trials give a potential saving of six traversals, three pairs of copies
and three sorts. This excludes each distinct worklist and any final revalidation. It is a structural
ceiling for these four trials. The
[coalescing path](../../../src/terrain/SourceVisualHierarchy.cpp#L5170-L5194) can even reselect a
ready seed, but requires that switch and an existing exterior publication.

Conversely `k` can be **zero** while the seed list and query are still rebuilt. Each
[frontier gate](../../../src/terrain/SourceVisualHierarchy.cpp#L1801-L1806) can reach
[physical cover](../../../src/terrain/SourceVisualHierarchy.cpp#L831-L835) (fine order plus a tile
scan) and the [edit resource report](../../../src/terrain/TerrainRuntime.hpp#L58-L60) before returning
reason 1. If no frontier or other action consumed the opportunity,
[addition](../../../src/terrain/SourceVisualHierarchy.cpp#L5205-L5230) recaptures the query and
[its gate](../../../src/terrain/SourceVisualHierarchy.cpp#L1578-L1590) can pay those checks again per
root. Distinguish a pending ordinary edit with no physical exclusion from source admission that closes
the outer gate. Even an unsuccessful selection can leave an
[own-input Build candidate](../../../src/terrain/SourceVisualHierarchy.cpp#L5150-L5166). Preserve
cursor movement, root alternation and those opportunities when factoring. Count gate hits and exact
blocker before timing the support worklist.

### Eviction and accounting

[ReclaimAncestors and ReclaimPublishedDerivatives](../../../src/terrain/SourceVisualHierarchy.cpp#L906-L955)
walk the tile map in several passes. Unpublished complete child paths, retained old render cover,
child readiness and certificates allow different payload releases. Published raw or packed derivatives
can be dropped while exact renderer identities, faces or bases survive. Count actual releases versus
rows examined, unpack/rebuild on reversal, and deferred old ownership. A cache of all old derivatives
would exchange CPU for unbudgeted overlap.

[ChargeGraph and Charge](../../../src/terrain/SourceVisualHierarchy.cpp#L578-L780) traverse plan
structures, tile metadata and vector capacities, captures, peer plans, faces, mesh and packed aliases,
detached draw buffers, worker inputs, pending and denied descriptors. They distinguish prospective
replacement, rejection and reclaim, deduplicate shared storage and avoid reading unfinished worker
output. Additional preparations include their budgets in the graph. The active budget and certain
renderer charges are added by callers.
[Accounting scratch](../../../src/terrain/VisualAccountingIdentity.hpp#L19-L91) accelerates identity
tests at higher tiers with an ordered fallback. It does not eliminate traversal. `GeometryBytes()`
calls the full calculation, which can itself call `CaptureRender`. A fast geometry subtotal must
reproduce aliasing and detached-vs-current ownership at the exact decision boundary.

[TraceDeniedInventory](../../../src/terrain/SourceVisualHierarchy.cpp#L856-L873) computes totals
before its unchanged exit, then can walk all tiles per level and by role.
[Denial and queued event arguments](../../../src/terrain/SourceVisualHierarchy.cpp#L4755-L4774)
include full `GeometryBytes()` calls.
[Trace stubs](../../../src/terrain/ThroughputTrace.hpp#L154-L166) are functions. C++ evaluates
arguments even for an empty sink subject to compiler optimization. Measure actual optimized behavior
and allocation before claiming savings. Other work, including
[selection diagnostics](../../../src/terrain/SourceVisualHierarchy.cpp#L5355-L5363), is conditional on
the build.

## Publication has three distinct boundaries

**1. Main decides what to request.**
[QueuePublication](../../../src/terrain/SourceVisualHierarchy.cpp#L4689-L4775) installs nonmixed
proof-only changes without a renderer job. Mixed empty changes still pass through a completed pending
owner. Otherwise it can suppress a
[matching denial](../../../src/terrain/SourceVisualHierarchy.cpp#L4557-L4591) only for
[specific local limits](../../../src/terrain/VisualPublicationBackpressure.hpp#L5-L13), including
candidate, policy, capacity revision, baseline identity and currentness. Stale, canceled, allocation
failure and occupied process permits must recover. Suppression itself can walk accounting, reselect
and check stamps.

For an admitted attempt, it captures **all wanted** stamps, ordered neighbors, prepared or retained
plan references, domain and fine identities and the sorted unique read union, then checks overrides
against that union. A small change can have a large descriptor.
[Lines 4725–4739](../../../src/terrain/SourceVisualHierarchy.cpp#L4725-L4739) call
`CapturePhysicalDependencies` for each nonempty stamp, then overwrite the result for retained rows
with the actual published list. This is a direct removal candidate, subject to allocation/capacity
accounting. Input reserve at seven per role is a hint. Mixed peer lists may grow it. Several vectors
and sets are built **before** the final graph-fit check. Measure simultaneous scratch and capacity
under pressure. A post-allocation check alone does not bound transient peak to the advertised retained
payload.

**2. Detached conversion and Main admission.**
[ReserveVisualTilePreparation and PublishPreparedVisualTiles](../../../src/terrain/TerrainRuntime.cpp#L449-L485)
each charge raw fine bytes, verified fine count, source geometry and the converted budget.
[Render limits](../../../src/terrain/RenderStage.hpp#L71-L80),
[explicit terrain extension](../../../src/terrain/VisualMemoryPolicy.hpp#L7-L15) and
[draw cap](../../../include/gargantuan/render/RenderPublication.hpp#L422) are independent. Combined
ceiling defaults to 32 MiB, rising by at most 480 MiB with a valid explicit hierarchical terrain
share. The draw ceiling is 4,096. No extra fine, source or GPU entitlement follows.

[RenderStage::ReserveVisualTiles](../../../src/terrain/RenderStage.cpp#L561-L640) charges captured
inputs, old state and metadata, incremental preparation allowance and available headroom. Explicit
elastic preparation has additional gates. The
[process ledger](../../../src/terrain/RenderStage.cpp#L29-L48) permits four concurrent conversions
totaling at most 768 MiB. [VisualPreparation::Prepare](../../../src/terrain/RenderStage.cpp#L399-L505)
constructs the next snapshot, decodes changed packed inputs, converts, checks bytes and count and
builds draws. [StagePreparedVisualTiles](../../../src/terrain/RenderStage.cpp#L643-L666) verifies the
exact live owner, lifetime, before pointer, policy-sensitive mode, palette, grid, limits, order and
input ownership before install.

[CollectPublication](../../../src/terrain/SourceVisualHierarchy.cpp#L4593-L4666) constructs and
captures an exterior query **before** loading Done, including on generic and already canceled polls.
[PendingCurrent](../../../src/terrain/SourceVisualHierarchy.cpp#L4516-L4556) can reselect the
exterior, check plans, stamps, fine identities and the full override closure on each poll. Invalidity
requests stop immediately. Drain waits for completion. This path checks the deadline while unfinished,
unlike worker `FinishedAt`. A completed exterior decision is already reused for commit. Generic
completion reconstructs the blocked cover. Main updates published roles, exact output identities,
counters and reclaim only after successful admission. `Publications` adds the wanted count, including
retained and empty roles. It is neither a conversion count nor the number of newly visible tiles.

**3. World capture, bounded frame and display.**
[CaptureRender](../../../src/terrain/TerrainRuntime.cpp#L309-L332) caches the pointer pair. On change
it copies maps, merges sparse or hierarchy output, sorts all draws and can fall back to fine on limits
or allocation failure. `reserve` covers chunks but omits appended visual tiles.
[Physical capture](../../../src/classes/WorldRoot.cpp#L1611-L1625) distinguishes unknown from known
empty. [AppendTerrainRenderState](../../../src/terrain/RenderStage.cpp#L1048-L1095) skips identical
pointers outside resync, otherwise diffs resources in both directions and may replace the full draw
vector.

[PrepareTerrain](../../../src/render/RenderPublisher.cpp#L1670-L1703) and
[AppendBoundedTerrain](../../../src/render/RenderPublisher.cpp#L749-L822) compute the same
[base estimate](../../../src/render/RenderPublisher.cpp#L611-L746) without intervening publication
mutation. That walk includes unrelated meshes, variants, textures, UI and viewports. There can be a
requested append, rollback, explicit physical retry or suppression, and a failure requesting resync.
The [ordinary 64 MiB default](../../../include/gargantuan/render/RenderDirtyAccumulator.hpp#L31)
differs from both the extended effective ceiling and converted residency. Preserve later limits after
grid, logical and other contributions on
[full resync](../../../src/render/RenderPublisher.cpp#L1887-L1944) and
[incremental](../../../src/render/RenderPublisher.cpp#L2331-L2414) paths. Requested/chosen draw
equality compares ordered contents, yet can be true if upstream already returned fine alone.
[Projection](../../../src/render/RenderProjection.cpp#L698-L728) checks bindings and revisions
independently. Upload, selection, submission, occlusion, shadow work and first displayed pixels need
their own measurements.

### Observation can be part of the workload

[GetSourceStatus and GetSourceInfo](../../../src/classes/TerrainSource.cpp#L191-L260) share physical
diagnostics. Status stops before full visual observation. Compatibility fields for Progressive and
numerical dispatch are false/zero.
[Player settings](../../../include/gargantuan/runtime/PlayerSettings.hpp#L156-L173) distinguish cheap
stored values from [explicit observed reads](../../../src/services/ApplicationService.cpp#L66-L169).
[Observe](../../../src/runtime/EnginePresentation.cpp#L12-L42) validates the current weak runtime,
world, activation, selection and policy before requesting visual diagnostics. Saving that observation
after draw does not itself perform this walk.

[GetInfo](../../../src/terrain/SourceVisualHierarchy.cpp#L5884-L6019) captures a query, inspects tiles
and actual draws, tests domains against volume leaves (`D × V`), evaluates interfaces and collar,
verifies currentness and charges the graph. It memoizes roles and avoids full mixed selection when
counts already disprove readiness. Generic root × published volume counting can be overwritten by
exterior area counting. A final observer check can revoke readiness. `Ready` is captured visual draw
count, `CoveredTiles` can include no-draw roles, and generic `Available` alone does not certify every
root. Measure sampling frequency and use lighter private predicates where only jobs or pending status
are needed. In particular
[EditCoordinator::GetPendingCount](../../../src/terrain/EditCoordinator.cpp#L848-L884) is constant
time, while five hierarchy gates including
[frontier](../../../src/terrain/SourceVisualHierarchy.cpp#L1801-L1806) and
[simple shape](../../../src/terrain/SourceVisualHierarchy.cpp#L3524-L3531) obtain `PendingEdits` via a
resource report walking active chunks and completed results.

## Evidence and decisions

### What carries forward

Use [Core](../../../docs/invariants/Core.md#terrain-ownership-and-publication),
[world ownership](../../../docs/adr/TerrainFoundation1.md),
[contents versus residency](../../../docs/adr/TerrainResidencySeparation.md#decision),
[source identity and durability](../../../docs/adr/SourceBackedSpatialResidency.md),
[visual policy](../../../docs/adr/LargeWorldVisualResidency.md#runtime-policy-boundary) and the
[hierarchy contract](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/docs/adr/HierarchicalLogicalVisualSources.md#L8-L40) together. The
[integration selection](../../../docs/adr/EngineIntegration1LegacySelection.md) keeps a single Legacy
service, typed collection, shared reads, ordinary overlap, batching capability and idle immediate
admission. It excludes the Progressive dispatcher, its pump and credits, and the five physical-busy
exceptions. The
[older progressive availability decision](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/EngineIntegration1/Groundwork/ProgressiveAcceptance.md#L1-L19)
concerns what coverage qualifies. Its
[earlier route notes](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/EngineIntegration1/Groundwork/ProgressiveAcceptance.md#L61-L76)
still preserve the strict elevated miss. Seeing partial commits does not identify a scheduler.

Three differences affect how to read earlier records.

- [Selected functionality](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/CurrentArchitecture/EngineIntegration1.md#L71-L95) spans several
  **profiles**. It does not turn on every preserved branch. Read actual environment and game policy.
  The two-millisecond statement describes an entry gate.
  [SourceBackedTerrain's two handoffs](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/CurrentArchitecture/SourceBackedTerrain.md#L230-L244)
  describe an earlier width. [SourceVisualWork](../../../src/terrain/SourceVisualWork.hpp#L42-L81)
  allows 4/8/16 claims, independently sized preparation batches and, only at the top qualifying width,
  128 MiB extra source preparation under the same payload ceiling.
- [Older 512/1,024 descriptions](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/CurrentArchitecture/SourceVisualResidency.md#L46-L56),
  [joint stage prose](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/CurrentArchitecture/SourceVisualResidency.md#L384-L392),
  [VisualMemoryPolicy](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/CurrentArchitecture/VisualMemoryPolicy.md#L49-L73) and
  [Journey20's 547-draw need](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/TerrainDisplayCountCalibration.md#L1-L23) are unsafe as
  present combined limits. Use
  [current resource distinctions](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/docs/architecture/ResourceLimits.md#L16-L20) and the
  reserve, install and frame paths above. [Journey25](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/KNOWN_ISSUES.md#L449-L464) exceeded 64
  MiB at 71,106,340 bytes.
  [The fallback record](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/TerrainPublicationBudgetRecovery.md#L80-L126) explains why
  requested, chosen and current draws must all be measured. Its extension ceiling belongs to that
  checkpoint.
- [Groundwork assumptions](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/docs/architecture/groundwork/Assumptions.md#L15-L28) distinguish
  Native30 built from `53e0620fa` plus captured inputs, later reconciliation and the consumed
  Authored22 archive. [Composed05](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/CurrentArchitecture/EngineIntegration1.md#L139-L178) at
  `84fce4fa6` adds actual narrower evidence, including a traced Linux source rerun with 861,806
  records and zero drops, a Windows test-stack correction at `ab3581114` and Legacy 512 m horizon /
  2,048 m Flight functional traversal. The same-path saved reopen and relocated fresh-profile Player
  are distinct. Original failures stand. This establishes neither strict convergence nor performance
  on `516bcad13`. [Integration 2](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/CurrentArchitecture/EngineIntegration2.md#L49-L79) also
  distinguishes pacing during a pending hold and renewed binary qualification.

### The matched W1 result

[World W1](World.md#w1-localize-terrain-demand-and-publication) is
[program rank 3](../PerformanceRoadmap.md#ranked-work). Its
[review baseline](../PerformanceRoadmap.md#review-scope) was `d402e06b0`. A path-limited
`git diff d402e06b0 516bcad13 -- src/terrain tests/terrain src/runtime/JobSystem.cpp src/classes/WorldRoot.cpp src/render/RenderPublisher.cpp`
is empty. This says nothing about equality to the game campaign. W1 points to the visual facade.
Attribute work on both sides of it.

[Final reassessment, journeys 277–280](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/EngineIntegration1/Groundwork/StreamingServiceResults.md#L12-L55)
used full Hybrid, seed 871904, 8 Compute VMs / 16 slots, 4 native workers, physical 256, admission 16
/ collection 4, Terrain/scenery resident 768/64 MiB, prepared Terrain/world 128/136 MiB, 1 GiB source
CPU envelope, result cache 0, TV1 off. Requested 32 m/s. Paired entries below are outward / return
except the CPU percentiles.

| m and service | m/s | Guard % | Late CPU Step p99 / max ms | Peak private MiB | Positive / valid by leg |
| --- | --- | --- | --- | --- | --- |
| 512 Legacy 277 | 29.41 / 29.54 | 8.53 / 5.55 | 28.57 / 59.06 | 2,623.87 | 9/64 · 0/65 |
| 512 Progressive 278 | 28.70 / 28.80 | 8.88 / 7.09 | 38.44 / 50.00 | 2,481.57 | 7/67 · 0/66 |
| 1,024 Legacy 279 | 21.23 / 24.32 | 15.50 / 13.63 | 46.09 / 63.07 | 2,334.26 | 0/87 · 0/76 |
| 1,024 Progressive 280 | 18.89 / 19.67 | 17.06 / 14.32 | 80.68 / 136.99 | 2,746.63 | 0/96 · 0/93 |

All four journeys and edited reopens passed the functional checks. Zero positives at 1,024 m concern
sparse **current committed upward triangles** at yaws −30°, 0°, +30° and one quarter, one half and
three quarters of view distance. Unknown samples are separate. The probe cannot measure screen
coverage, occlusion or collision. Detailed traces cover only a late interval, zero drops, same 176 MiB
ring and 384 KiB support log. One serial pair per distance. The 412.37 MiB excess is unattributed
process memory, insufficient evidence of a leak.

**The 112 ms synchronous demand inside a 137 ms step is Progressive.**
[W1 identifies the arm](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/FutureArchitecture/Performance/World.md#L17-L25) and only its maximum matches
[the overlapping spans](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/EngineIntegration1/Groundwork/StreamingServiceResults.md#L83-L90).
No Legacy file-level cost follows. Roughly 98% pending-edit incidence and combined root-wait reason 1
warrant finer breakdowns. Neither identifies the blocker.
[Failures, suspension and disposition](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/EngineIntegration1/Groundwork/StreamingServiceResults.md#L65-L112)
and the
[campaign register](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/EngineIntegration1/Groundwork/CurrentAcceptance.md#L5-L28) close
that policy series. Preserve the failed strict benchmarks and original pause failure. Do not
synthesize a new baseline by combining binaries, different landings or trace sizes.

### Earlier audits as controls

The checked-in summaries below provide leads and negative controls. Private audit packets, traces and
game inputs referenced by those summaries have not been independently replayed. Several series reuse
Native numbers. Identify evidence by document, journey and source.

| Evidence at its recorded revision | Consequence for this review |
| --- | --- |
| [Lifecycle review](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/KNOWN_ISSUES.md#L526-L531), [TerrainFoundation / RegionalExecution at 3bd7bb7cc](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/EngineIntegration1/Groundwork/StreamingServicePolicy.md#L26-L48) and [renderer handoff](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/RendererArchitectureAudit20261203.md#L82-L86) | The combined Tile hotspot, missing matched representation comparison, positive **and negative** dependencies and conditional coarse support still matter. No new false-ready finding follows from those reviews. Retain actual requested/chosen witnesses. |
| [Journey02, d64c9ce78](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/VisualPreparationCoverProgress.md#L1-L31) repeated one generation 1,013 times with alternating faces. [Journey05](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/VisualPreparationCoverProgress.md#L187-L209) instead had 964 unique addresses in 964 late extractions. | Keep future and actual covers distinct. Count repeats by generation **and signature**. Many legitimate refinements and distinct extractions can coexist with little published progress. |
| [Native12, 256-11](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/CurrentArchitecture/DetachedVisualTileConversion.md#L9-L29) saw 53.8504 ms including synchronous decode/conversion for 64 tiles. [Native21 High192](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/CurrentArchitecture/SourceBackedTerrain.md#L260-L280) saw 3,502 Publish spans, 4.663 s cumulative, 34.523 ms worst with rollback. | Detached conversion and direct coarse-face lookup already address those specific paths. Investigate current capture, balance, retirement and commit costs separately. |
| [Native32 Hybrid256](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/KNOWN_ISSUES.md#L579-L596) included 100.362 ms Terrain polling in 107.409 ms step. A separate 1,024 m scenery spike took 37 ms. [Native43](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/KNOWN_ISSUES.md#L489-L500) records a typed collection correction. | Repeated proofs have precedent. Current query memoization, typed owners and other changes require new baselines. Keep scenery separate. |
| [Native71/73 reviews](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/EngineIntegration1/Groundwork/CurrentAcceptance.md#L1109-L1175) isolated old-resource coupling. Selection reached 143.689 ms in a failed short run. [Native76](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/EngineIntegration1/Groundwork/CurrentAcceptance.md#L1018-L1045) had 415 accepted outputs, zero complete roots, idle Main maximum 2.5119 ms and four explained two-level mismatches. | Trace missing live seed and blocking cohort, admitted versus CPU-only work and unexplained rejections. A fallback `WorkLimit` label alone cannot establish scratch exhaustion. The frontier, local reads and support worklist already exist. |
| [Observer withdrawal, journey 266](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/EngineIntegration1/Groundwork/Assumptions.md#L81-L88) removed 1,311 height records in a clear. | Count wait-only, numerical, usable published and obsolete records separately and measure actual reuse after reentry. The observation provides no ready count or evidence that keeping everything would help. |
| [Earlier overlap](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/EngineIntegration1/Groundwork/PerformanceComparisons.md#L22-L39) cut deferrals 1,338 → 192 with essentially unchanged speed and adverse tails. [Native27](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/EngineIntegration1/Groundwork/StreamingServicePolicy.md#L100-L116) shortened median held-volume refusal → acceptance 484 → 84 ms, yet far/revisit had 9/11 draws. Two completed Plans held 16 MiB each for about five seconds. | Preserve queue, terminal hold, first eligible retry, actual installation and first useful cover clocks. Faster intake, larger quotas or extra workers alone have weak support. |
| [TV1 review](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/EngineIntegration1/Groundwork/StreamingServicePolicy.md#L296-L329) reports 76.2% lower upload bytes and 75.3% less conversion at 1,024 m. Separate actual-source 512 m full coverage took 91.3211 / 95.9412 s. | Upstream Plan, Build and legal mixed publication remained. Keep TV1 off for causal work. No TV2 adoption. |
| [W2](World.md#w2-shorten-edit-to-usable-collision-and-display), [procedural route](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/ProceduralThroughput.md#L26-L47) and [separate cook pair](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/FutureArchitecture/DetachedCollisionPreparation.md#L136-L148) | Short-route admission-to-ready median fell 5.55 s → 55.5 ms across multiple changes. In the second comparison Main collision p95 fell 25.21 → 0.68 ms. Worker cook 25.96, Main publication 13.50 and grouped mesh/material 13.26 ms p95 can overlap. Blending and optional visuals also changed. Neither experiment measures hierarchy savings. |
| [W3–W6](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/FutureArchitecture/Performance/World.md#L73-L134), [terrain views](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/TerrainCampaign.md#L20-L27) and [thin tunnel](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/TerrainLodQualification.md#L19-L26) | Scenery's 57.723 ms maximum predates immutable retention. Known air and storage indexing already exist. Defer transfer and codec changes until measured separately. Earlier 6.3% plateau and 3.5–7.1% cave triangle savings came with higher cold upload. Raw 2:1 missed a tunnel. Preserve silhouettes, shadows, seams and near recovery. |

See the [roadmap](SourceVisualHierarchyRoadmap.md) for the tests and measurements that could change
this ranking.
