---
status: planned
authority: non-normative
---

# Source visual hierarchy consolidation roadmap

Companion to the [independent review](SourceVisualHierarchyReview.md) of
`516bcad13c34a3f14db32d4efd5ac5b5423325fc`. This is a proposal for later work. No implementation,
tests, builds or measurements are part of this change. The
[Legacy decision](../../../docs/adr/EngineIntegration1LegacySelection.md),
[World priorities](World.md),
[invariants](../../../docs/invariants/Core.md#terrain-ownership-and-publication) and
[qualification discipline](../../../docs/invariants/Core.md#qualification-and-evidence) remain in
force.

**First experiment.** In one fresh Legacy run, separate draw-side planning, earlier simulation
service, producer calls and final publication. At fixed delivered work, compare visits with distinct
inputs and count how often an unchanged decision is repeated. Start with a held Volume control, a
mixed localized change and a physical-only control. Reproduce moving Hybrid before committing to a
large restructuring. A new cache or scheduler is premature.

[Boundaries](#proposed-boundaries) · [Stages](#stages-and-stop-conditions) · [Existing tests](#test-map-at-this-revision) · [New cases](#characterization-to-add) · [Workloads](#representative-runs) · [Profiling](#profiling-controls) · [Scorecard](#before-and-after) · [Integration](#integration-and-exit)

## Proposed boundaries

Keep one Main owner for the lifetime of the
[facade](../../../src/terrain/SourceVisualResidency.cpp#L367-L419) and one state machine for its
hierarchical branch. Prefer private functions over new owners. Move a calculation only with an
independent input, result and oracle. Do not start by splitting 6,019 lines by length.

| Candidate seam | Input → output | Keep together |
| --- | --- | --- |
| Demand calculation beside [VisualTilePlan](../../../include/gargantuan/runtime/VisualTile.hpp#L94-L191), [height](../../../src/terrain/ExteriorHeightSource.cpp#L144-L198) and [volume planning](../../../src/terrain/ExteriorVolumePlan.cpp) | Verified eye/policy, physical and override facts, previous valid inputs, forced/face state and capacities → ordered desired roles, support, proof terminals, diff and reason for another wave | Main resolves the observer, preflights old plus scratch, validates actual renderer state, withdraws, assigns generations and applies the diff. Preserve different cube, XZ and restricted-volume containment rules. |
| Short-lived decision inputs beside [SourceVisualQuery](../../../src/terrain/SourceVisualQuery.hpp), [frontier](../../../src/terrain/SourceVisualFrontier.hpp) and [publication cover](../../../src/terrain/VisualPublicationCover.hpp) | Stable membership, typed roles, ordered contacts, bounds and reverse readers → deterministic candidates, exact predicate answers and first blocking reason | Keep old-versus-new roles, future versus actual closure, full fallback, negative membership and final revalidation visible. A verified role in one decision cannot transfer across an install, refinement, erase, wait or callback. |
| Preparation kernels beside [exterior cover](../../../src/terrain/ExteriorHeightCover.cpp) and [authored gathering](../../../src/terrain/VisualAuthoredHalo.hpp) | Funded immutable captures and stop token → typed numerical, geometry, refinement, failure or retained-proof result | Keep dispatch and collection in the owner. No worker callbacks into Field, live Tile, Instance, Lua, publisher or physics. Keep the optimized idle supplied-height call on the same bounded kernel. |
| Publication descriptor and accounting beside [VisualPayloadAccounting](../../../src/terrain/VisualPayloadAccounting.hpp) and [backpressure](../../../src/terrain/VisualPublicationBackpressure.hpp) | Ordered wanted, retained, physical and dependency identities → proposed changes, pins, stamps, exact byte graph and denial evidence | One transaction owns captured identities, capacity, reservation, rejection, cancellation, collection and release. Renderer owns conversion and device lifetimes. Backpressure still distinguishes steady denial from transient occupancy. |
| Observation beside [GetInfo](../../../src/terrain/SourceVisualHierarchy.cpp#L5884-L6019) | Private booleans and counts for service gates, full snapshot for explicit diagnostics, optional counters for investigation | Preserve observable fields and weak view ownership. No live mutable container escapes. Do not compute diagnostics to drive scheduling if an existing predicate has identical semantics. |

Keep generation, issuer, deadline, cancellation, state, epoch and ownership of submitted work
together. Keep physical demand, verified mask and collision on the canonical side. Keep density
relation separate from source revision and presentation. A future internal cleanup can group `Tile`
fields by **live request**, **prepared candidate** and **actual published witness** in the
[existing row](../../../src/terrain/SourceVisualHierarchy.cpp#L108-L167). A record can hold all three
at once. Preserve key order, address stability for the decision, memory charges including padding and
old published resources, and exact release order. Separate maps or polymorphic per-tile objects need
independent evidence.

For any reuse beyond one immutable call, write down a complete key and invalidation test first.
Missing peers, a same-key new mesh, a formerly absent override, a still-pending edit, a different
visual generation or a different captured renderer pointer can invalidate an apparently equal set. Use
an exact walk on any uncertainty, capacity exhaustion or unsupported geometry. Keep scratch bounded,
included before allocation and released before transferring to the next owner. A hash, age, positive
dependency list or global logical revision alone is insufficient.

## Stages and stop conditions

Each row is a separate decision. Land independent changes one at a time with a removable fallback to
the previous exact calculation. Further implementation requires separate authorization. Numbers in
parentheses refer to the [review ranking](SourceVisualHierarchyReview.md#ranked-opportunities).

### 0. Capture behavior before factoring

Freeze source, game, route, resource partitions, renderer, settings and trace mode. Reproduce the
affected test paths and collect the [scorecard](#before-and-after) with existing spans first.
Establish where unchanged requests still incur work. Record the first failing gate per owner and how
long it remains the blocker. A generic “busy” or “wait 1” result needs a breakdown by exact failed
predicate. Preserve evaluation order and early exits. Add a temporary bounded counter only for a
specific gap.

**Stop** if the target path did not run, instrumentation masks the symptom, inputs cannot be matched,
or the time is really in another owner. Keep a labeled synthetic control and investigate that owner
instead. Never infer a default hotspot from a forced fixture.

### 1. Remove provable repeat work in one call (4, 6, 8)

1. Route [pending-only requests](../../../src/terrain/SourceVisualHierarchy.cpp#L1097-L1106) through a
   private nullable runtime predicate matching
   [Pending.size](../../../src/terrain/EditCoordinator.cpp#L840-L866). Preserve all five sites'
   ordering. Replace sparse `GetInfo().Jobs` checks with an exact jobs test counting active, extra and
   pending owners until drained. For
   [HasPendingPhysicalSourceWork](../../../src/classes/WorldRoot.cpp#L1484-L1487), retain the
   `NeedsPoll` test then short-circuit on exactly the five
   [physical record states](../../../src/terrain/SourceResidency.cpp#L650-L674) currently counted
   there. Include retiring and exclude failed. Avoid only the generic root tally overwritten by the
   exterior branch. Compare every public field.
2. Test physical record state before
   [token formatting](../../../src/terrain/SourceResidency.cpp#L565-L572). Return key and tile from
   [hierarchy Owned](../../../src/terrain/SourceVisualHierarchy.cpp#L3920-L3924) to
   [its callers](../../../src/terrain/SourceVisualHierarchy.cpp#L5846-L5882) for the duration of that
   decision. Prove that observer refresh can only latch a hold there. Test deadline and
   wrong-generation exits. Defer cross-Lua copy changes.
3. Move the [intake scan](../../../src/terrain/SourceVisualHierarchy.cpp#L5772-L5773) under the
   [applicable batch predicate](../../../src/terrain/SourceVisualHierarchy.cpp#L2741-L2746), retaining
   required blocked diagnostics. Skip
   [pending query capture](../../../src/terrain/SourceVisualHierarchy.cpp#L4593-L4612) only where
   provably unused, including terminal cancellation. Preserve early stop checks and any regional
   parity/import side effects. For retained stamps branch before
   [building physical dependencies](../../../src/terrain/SourceVisualHierarchy.cpp#L4724-L4744).
   Compare vector capacity and graph admission near limits.
4. Pass the unchanged [base byte estimate](../../../src/render/RenderPublisher.cpp#L1676-L1690) to
   [the bounded append](../../../src/render/RenderPublisher.cpp#L773-L815). Retain checks after each
   mutation, early suppression, hard failure and resync. Reserve the actual composed draw count only
   after comparing allocation and pin peaks. This is a separate renderer change.

**Stop** individual experiments unless counters show the redundant call disappears on a positively
exercised case with unchanged decisions. If only diagnostic profiles benefit, scope any change to
diagnostics. Do not introduce persistent indexes here.

### 2. Skip planning when no split is possible and reuse physical proofs (3, 6)

- Have the [generic builder](../../../include/gargantuan/runtime/VisualTile.hpp#L133-L190) explain its
  terminal condition and optional splits used. First skip allowance advancement only when all possible
  roots are already level zero. For wider cases prove that a larger allowance cannot change any result
  or admission flag at the relevant pose. A single identical output, cap, score cutoff, exhausted
  scratch or temporary busy condition is insufficient. Preserve deterministic retries, within-cell
  movement and coarsening behavior. Test
  [RefineOptional](../../../src/terrain/SourceVisualHierarchy.cpp#L874-L887) and
  [the next Update](../../../src/terrain/SourceVisualHierarchy.cpp#L5606-L5634) as a pair.
- Measure ordinary Volume [ClearExterior](../../../src/terrain/SourceVisualHierarchy.cpp#L1138-L1156).
  Try a clean-state guard only after proving all reset effects redundant, including regional
  membership generation, service markers, pending conversion, held work and old cuts. Start with
  worlds that never entered Hybrid. A current empty plan alone proves little.
- Give [verified support](../../../src/terrain/SourceResidency.cpp#L132-L151) one exact input version
  or a bounded dirty set. Shadow every original refresh first. Include all
  materialization/empty/withdrawal/override transitions, including inside synchronous packet progress.
  Check at every original read barrier before coalescing. Reuse
  [verified snapshot keys](../../../src/terrain/SourceVisualHierarchy.cpp#L5581-L5595) only under
  complete identity. Keep mesh-specific, contact and collar invalidation separate.
- Compare newly computed and existing
  [coverage](../../../src/terrain/SourceVisualHierarchy.cpp#L5678-L5687) once per final role and
  domain version, after any cut changes. Address double visits at
  [mixed update](../../../src/terrain/SourceVisualHierarchy.cpp#L3478-L3484) and
  [return](../../../src/terrain/SourceVisualHierarchy.cpp#L5602-L5605) only where no intervening
  mutation matters. Never replace physical readiness with this result.

**Stop** on a changed negative proof, a skipped recovery, a shifted denial, stale cut, missing
physical draw or a new retry loop. Promote a dirty index only when unchanged work is large and
continuing to maintain it costs less than rescanning across churn and reversal.

### 3. Share stable decision inputs, keep exact choices (1, 2, 4, 6)

Begin with [frontier support](../../../src/terrain/SourceVisualHierarchy.cpp#L1727-L1778). Build one
charged immutable set of desired keys, published roles, domains and sorted reverse users for a
**single** unchanged seed search. Keep scratch for each changing closure separate. Never share a
seed's answer with another seed. Extend existing query memoization to measured repeated roles. Compare
fresh and reused results including first rejected pair, peer ordering, old footprint and first
requested job. Discard the context on any action. Respect the fresh-call stack boundaries.

For Volume, precompute root bounds and reusable initial root selections once. If ordered pair tests
actually dominate, generate only possible level-gap candidates, preserving face, edge, corner,
negative and retained-parent contacts and exact key order. Continue to close future and actual covers
independently. For accounting, profile identical graph inputs versus prospective replacements first.
Share a subtotal only inside an immutable decision with identical alias, scratch and renderer state.
Prefer simpler local removal over incremental lifetime totals.

**Stop** on any divergent first action, invalidation during reuse, excessive scratch or stack growth,
or if most expensive calls see distinct facts. Do not charge a large index to tiny tiers without
evidence.

### 4. Localize changes across decisions only where justified (1, 2)

Measure how often [height reconciliation](../../../src/terrain/SourceVisualHierarchy.cpp#L3631-L3738)
and [restricted planning](../../../src/terrain/SourceVisualHierarchy.cpp#L3355-L3484) produce
identical leaves, cuts and dependencies after a camera step, unrelated override, fine change or force
wave. First compare products while retaining full recomputation. Then evaluate bounded reverse
dependencies including **absence** and a full exact fallback. Compare old→new and new→old coverage,
ordered clip equality, peer generations, all-Y override columns, effect of any physical envelope or
anchor, visible/raw fine and pending edit fences. Separate geometry reuse from eligibility at the new
pose. Keep admission and collection validation independent.

Treat local avoidance of a global cancellation as a different, higher-risk change. Demonstrate actual
still-useful discarded work and an exact positive and negative closure before narrowing cancellation.
Keep old draw/plan pins and the existing deadline until final release. If a demand pass still exceeds
the measured Main budget, consider interruptible *planning* only with bounded scratch, restart on
identity change, fair progress and atomic adoption. Never expose a partially certified mask or
partition.

**Stop** if proof storage or bookkeeping cancels the gain, recovery lags, or motion repeatedly
restarts a sliced plan. A new persistent authority, scheduling contract or memory envelope needs its
own design decision.

### 5. Branch by the residual cost (5, 7, 8, 9)

- **Preparation bound.** First eliminate verified double decode without extending artifact lifetimes.
  Count fixed-height baseline outputs used directly, as numerical or peer support, as a source for
  later mixed work, or discarded. If full mesh/pack still dominates, propose a separate bounded
  regular-height experiment. Keep exact binding, error, material, topology, local physical mask,
  boundary, transition and old-footprint witnesses. Unsupported, edited, ambiguous, thin, cave,
  overhang or unproved cases take the established full path. Compare retirement, fallback and final
  GPU output. A different representation needs renderer and terrain agreement before implementation.
- **Physical or producer bound.** Split
  [conditioning](../../../src/terrain/EditCoordinator.cpp#L260-L325) from actual provider cook,
  adoption and swap. Study exact unchanged-body cases under W2. Under W4 try byte-exact uniform
  producer work only after measuring known air, Busy retries, packing, copy and decode. Require
  original issuer, validation, cancellation and override semantics. Defer any format change.
- **View or frame bound.** Measure domain service without a selected camera and sample retention. Test
  reuse of identical immutable capture inputs separately from camera-specific filtering. Decide
  multi-camera demand, withdrawal, quality and fairness semantics explicitly before altering them.
  Coordinate with W3, W6 and renderer owners.

**Stop** at the first unexplained hole, lost seam, altered protected feature, stale output, changed
collision or durability, increased unaccounted memory, persistently worse tails or lower useful
service. Do not revive Progressive, physical-busy exceptions, TV2, or quota and worker increases to
make an arm pass.

## Test map at this revision

These are inspected source controls and future verification targets. No test was run.
[Terrain registration](../../../tests/cmake/registration/Terrain.cmake#L1-L59) creates
`gargantuan_sourceresidencytests` and its
[no-argument suite](../../../tests/terrain/SourceResidencyTests.cpp#L5554-L5583). It includes neighbor
parity, publication and Compact collar controls, sparse/hierarchical lifecycles, packet, durable and
reversal cases. It does **not** select every helper in that file. The startup matrix has its own
registration. [Focused executables](../../../tests/cmake/registration/Terrain.cmake#L65-L108)
including frontier, volume, height cover, payload and regional helpers are marked `EXCLUDE_FROM_ALL`.
Check actual availability and invocation in the remote profile.

Use the [selector dispatch](../../../tests/terrain/SourceResidencyTests.cpp#L5461-L5554) with one
selector per process. Keep the default two-worker environment for fixtures that block exactly two
workers. Do not leak the four-worker game profile into those controls. “Trace” below means an
immediate active Terrain trace in the instrumented build. “Regional” means explicit
`GARGANTUAN_TERRAIN_REGIONAL_EXECUTION=Enabled` on Legacy. Validate all actual assertion preconditions
and require positive counts.

| Scope | Existing checks and applicability |
| --- | --- |
| Startup, status and consumer | [LegacyStartupValidation](../../../tests/terrain/SourceResidencyTests.cpp#L81-L138) exercises 4 accepted / 12 denied including unknown values with fresh Field. [Source binding](../../../tests/terrain/SourceBindingTests.cpp#L28-L164) and [trace wrapper](../../../tests/cmake/TerrainSourceStatusTests.cmake#L29-L75) enforce status/full parity, authority, physical-only selector and no optional walk inside status. [OnDemandDiagnostics](../../../tests/PlayerVisualDistanceTests.cpp#L126-L230) separates stored and observed views, rejected draw, activation and retirement. `--on-demand` on that binary requires Trace. |
| Planning and rollback | Run `gargantuan_sourceresidencytests --visual-neighbors` before timing, per W1. [The brute oracle](../../../tests/terrain/SourceResidencyTests.cpp#L2458-L2502) concerns covering faces. It does not compare complete rollback or the moving route. Add `--visual-plan-reuse` for [frozen planner differential and intentional forced-balance correction](../../../tests/terrain/SourceResidencyTests.cpp#L4544-L4601), `--visual-preparation-cover` for [oscillation and retained signatures](../../../tests/terrain/SourceResidencyTests.cpp#L2562-L2664), `--visual-transition-preflight`, `--visual-canonical-overrides` and `--visual-collar-compact`. Preserve the [profile-specific collar distinction](../../../tests/terrain/SourceResidencyTests.cpp#L5576-L5579). |
| Mixed proof | [ExteriorHeightSourceTests](../../../tests/terrain/ExteriorHeightSourceTests.cpp#L169-L192), [ExteriorVolumePlanTests](../../../tests/terrain/ExteriorVolumePlanTests.cpp#L80-L132), [SourceExteriorPlanningTests](../../../tests/terrain/SourceExteriorPlanningTests.cpp) and [ExteriorHeightCoverTests](../../../tests/terrain/surface/ExteriorHeightCoverTests.cpp#L63-L91) exercise planner parity, partition, clips and local packed output. [SourceVisualFrontierTests](../../../tests/terrain/SourceVisualFrontierTests.cpp#L32-L182) compares the reference worklist, ordered pairs, first rejection, retained roles, missing peers and changed plan identities. [Retirement](../../../tests/terrain/ExteriorDemandRetirementTests.cpp) includes missing or replaced actual support. Use `--exterior-height-mixed-all` for actual procedural and baked lifecycles. |
| Currentness and service | Use `--visual-query` for candidate boundaries. With Trace use `--exterior-same-step-query`, `--exterior-availability-query`, `--exterior-coherent-frontier`, `--exterior-plan-build-cancel`, `--source-observer-edit-fence`, `--exterior-demand-retirement`, `--exterior-height-reentry` and `--exterior-generation-fairness`. Check [actual acquisition](../../../tests/terrain/SourceResidencyTests.cpp#L476-L543) with `--exterior-immediate-height`. The separate height batch has extra gates. Inspect [coherent frontier assertions](../../../tests/terrain/SourceResidencyTests.cpp#L2185-L2289). `--exterior-pair-decision-reuse` and `--exterior-coherent-plan-build` dispatch to the same function and argument. |
| Extra regional controls | With Regional and Trace use `--exterior-regional-selection`, `--exterior-regional-numeric-wait`, `--exterior-current-peer-certificates`, `--exterior-boundary-support` and `--exterior-boundary-support-unrelated`. Check [actual import and wake](../../../tests/terrain/SourceResidencyTests.cpp#L1366-L1478) plus [selection](../../../tests/terrain/RegionalVisualSelectionTests.cpp), [reads](../../../tests/terrain/RegionalVisualReadsTests.cpp) and [wait](../../../tests/terrain/RegionalNumericReadWaitTests.cpp) helpers. For `--exterior-regional-read-shadow` use [Shadow or Enabled plus explicit shadow](../../../tests/terrain/SourceResidencyTests.cpp#L1688-L1708). No timing comparison between shadow and production. |
| Cancellation and concurrency | `--source-pause-claims` uses [sparse virtual time plus live physical/hierarchy claims](../../../tests/terrain/SourcePauseFixture.hpp). `--legacy-visual-completion` includes a [sparse owner clock](../../../tests/terrain/LegacyVisualCompletionTests.hpp). `--visual-typed-collection` is a [deterministic helper race](../../../tests/terrain/SourceResidencyTests.cpp#L3528-L3555). Include `--visual-completion-handoff`, `--visual-submit-rejection`, `--visual-publication` for [queued lifetime](../../../tests/terrain/SourceResidencyTests.cpp#L4422-L4543) and `--source-workers`. Use Regional for [batch gates](../../../tests/terrain/SourcePreparationBatchFixture.hpp#L59-L113) and `--source-preparation-batch`. Wide/sixteen variants require corresponding preparation width and claim count. |
| Bytes and display | `--visual-presented-count` uses the [actual display constant](../../../tests/terrain/SourceResidencyTests.cpp#L2822-L2868), hidden raw support, one-over, stale and priority. `--visual-backpressure` distinguishes [occupied permits and steady denial](../../../tests/terrain/SourceResidencyTests.cpp#L3302-L3400). Add [alias and scratch generation](../../../tests/terrain/VisualPayloadAccountingTests.cpp), [detached conversion and snapshot retention](../../../tests/terrain/TerrainRenderTests.cpp#L1030-L1209) and [publisher fallback, changed binding and recovery](../../../tests/RendererPublicationTests.cpp#L1144-L1246). |
| Canonical chain | `--source-physical-regions`, `--source-disjoint-packets`, `--visual-read-budget`, [packet refill](../../../tests/terrain/SourceResidencyTests.cpp#L5144-L5183), [spatial holders](../../../tests/SpatialResidencyTests.cpp#L127-L216), [artifacts](../../../tests/terrain/codec/RegionSourceTests.cpp), [corrupt nonresident height](../../../tests/terrain/ExteriorHeightArchiveTests.cpp#L31-L69), [coordinator](../../../tests/terrain/TerrainCoordinatorTests.cpp#L67-L291), [body reuse](../../../tests/terrain/physics/TerrainPhysicsStageTests.cpp#L109-L125) and [detached swap](../../../tests/terrain/physics/TerrainPhysicsStageTests.cpp#L277-L389). Preserve [magnitude-sensitive connectivity](../../../tests/terrain/surface/TerrainSurfaceTests.cpp#L227-L266). |
| Consumers | [EngineFrameTests](../../../tests/EngineFrameTests.cpp#L103-L159), [ViewportFrameTests](../../../tests/ViewportFrameTests.cpp#L92-L117) and [shared-domain GPU checks](../../../tests/ViewportFrameTests.cpp#L211-L272) cover frame order, isolation, sharing and retirement. The GPU fixture uses grid/scene content. [Source renderer economics](../../../tests/terrain/RendererSourceTerrainEconomics.hpp#L4-L90) uses three authored leaves, direct append, retained replay and paired idle waits. Neither establishes mixed-source performance across cameras. |

## Characterization to add

Proposed tests for later changes. Extend existing fixtures where possible. Establish the old result
first, including failure, stop and capacity outcomes. Compare identical event scripts with
deterministic release barriers and the existing independent oracles. Compare sets **and order**,
identity preservation or replacement relationships within each run, and final retirement. Do not
demand identical allocator addresses or wall-clock scheduling between processes.

| Test | Stimulus | Assertions and deterministic work check |
| --- | --- | --- |
| A · Calls per opportunity | Instrument the [ordered frame](../../../tests/EngineFrameTests.cpp#L103-L136). Vary zero/many substeps, fixed-camera draws, blocked physics, zero to four Steps per Player loop, host poll, physical-only Take falling through while busy, pause, missing source, bare source, sparse, Volume, Hybrid and policy off while jobs drain. | Record discover, Step, receipt, draw Update, producer and diagnostic sequence per world. Assert no host-only claim reset or visual service. Test inactive facade costs and first policy change. Check failure paths separately from normal frames. |
| B · Terminal refinement | Grid spacing 2, valid Volume policy with maximum 32, detail and exit 16, enter 24, far ≥32, no collar or overrides, stationary eye at origin. Use empty authored support and a cheap nonempty variant with resident margin. Drain and hold for leaf cap + 2 opportunities. Repeat at larger distance with a real optional split, within-cell score movement, crossing zero, changed face, forced neighbor, collar and denial/recovery. | [Root rule](../../../include/gargantuan/runtime/VisualTile.hpp#L106-L125) gives eight level-zero roots at origin. Confirm actual complete roots and headroom before counting. Capture allowance, used splits, epoch, Build count and ordered plan. The proposed guard should stop unchanged Builds after settling and preserve every eligible split. |
| C · Support transitions | Two identical holders plus a bordering one, with negative keys. Vary known missing authored leaf, explicit clear, unknown procedural, uninitialized → restored, same raw pointer with a support state change, new mesh with same keys, invalid bounds, cap+1, interrupted withdrawal/reentry. Deliver ordinary edit and multiple source receipts from one Poll, including an exact no-op refill. | At every original mask barrier compare ordered raw, verified, published and touching sets with the full oracle. Check before the next Step too. Distinguish null capture and verified empty. Assert collision grants, failures, earliest ready opportunity, clear order and generation parity. Count exact support probes for changed versus fixed inputs. |
| D · Partial demand replacement | Inject a failed synchronous removal after [planned sets are assigned](../../../src/terrain/SourceVisualHierarchy.cpp#L5635-L5678) but before the final Plan swap, including a changed fine mask. Retry at the same pose and then return to the previous cell. Also deny scratch and test incomplete collar. | Record which desired sets, old Plan, generations, cuts and actual resources survive each early return. Require safe withdrawal or compatible old cover, no false readiness, no freed pins and eventual recovery. Treat this as an ordering question until reproduced. A demonstrated contract violation needs its own correction. |
| E · Local proof parity | Unrelated versus intersecting override, explicit clear, same XZ at many Y versus distinct distant columns, new touching corner with no prior read, stale or equal-valued new peer Plan, covered parent and shared cut, anchor added then removed, narrow all-Y edit, unknown observer, FOV/viewport flip. Perturb one dependence at a time. | Compare fresh and reused roles at dispatch, pending poll and final commit. Check exact negative membership, first blocker, chosen action, rejected signature, retained identities, root area/volume, cut geometry, current error, denied inputs and old draw withdrawals. Count reverse list builds per stable decision and fallback frequency. |
| F · Cancellation and holds | Gate workers before pop, mid-prepare, between typed and generic collection, at done-before-poll and during detached conversion. Pause for 35 s with 30 s claims, expire at the boundary, race issuer destruction, busy preemption, explicit failure, denied submission, policy change and detach. Hold one slow sibling and one completed result. Try physical and visual Complete and Fail behind same-script Ready rows, with matching, wrong-issuer, expired and unknown tokens. | Verify no stale commit, no second terminalization, no baseline stealing a typed result, no claim revival or premature credit. Exercise [each clock](SourceVisualHierarchyReview.md#which-clock-decides), including an old sparse leaf deadline, physical bytes held full and a terminal publication first polled late. Compare completion timestamp versus poll-time rules, current terminal hold versus stale drop, reissue, aliases and bytes through final release. Repeat in sparse and hierarchy. Confirm no life extension by repeated Busy. Compare rejection order and results. Require zero physical token formats on non-generating records after the local change. |
| G · Pressure and presentation | Same candidate under steady local denial versus other worlds occupying four permits or the global byte limit, one slot freed, same keys with a changed binding, raw-only support, fine eviction, no-draw change, full resync, later grid and texture pressure. Hold previous snapshots. | Check suppressed attempts versus retries, capacity revision, exact ordered requested/chosen/projection draws, old immutable handles, count and byte boundaries, no partial adoption, quiet recovery, pending descriptor capacities and actual release. Count base estimates only for byte-identical intermediate publications. |
| H · Edit and archive | Dig, fill and paint through a seam, same-sign saddle with changed magnitude, exact-equivalent mesh with present and missing body, second-phase rejection, postcommit provider fault, corrupt/oversized artifact, missing height patch, changed digest, save, reopen and garbage collection. | Distinguish conditioned, staged, adopted, authoritative, durable and displayed. Compare samples, topology, material, body IDs, contacts before/after, ticket outcome, quarantine, recovery, logical revision and root closure. Verify decode count, repeated allocation and cancellation checkpoints per artifact. |
| I · Cross-view lifetime | Start with A selected, B only sampled, two ViewportFrames sharing B and one local subtree. Switch A → B → A while a receipt changes A and a conversion finishes. Resize, lower the selected distance, throttle, pause, retire/reenter a domain, resync Play and hold old frames through teardown. | Count Step, demand and capture by region and activation. Assert no secondary demand injection, proper scope isolation, stable old frames, no stale binding or collision promotion and released pins. Record quality and work while unselected. Explicitly review expected freshness before defining an expiry policy. |
| J · Unsupported distance and recovery | With scratch and budget available, hold a new generic Volume view at 16, just below 32 and 32 m. Then shrink a covered 128 m plan to 16 and restore it, including in-flight work. At spacing 0.5 and origin compare 1,024 versus 2,048 m with an appropriate fixed policy. | Check [Player rounding](../../../tests/PlayerVisualDistanceTests.cpp#L258-L269), demand camera, [root bounds](../../../include/gargantuan/runtime/VisualTile.hpp#L101-L125), attempted Builds, unsupported state, old plan continuity, requests, jobs, retained draws, observed distance, actual projection and first recovery. The [frozen differential sweep](../../../tests/terrain/SourceResidencyTests.cpp#L4544-L4566) starts at 64 and ends at 1,024. Keep unsupported arms out of performance comparisons. |
| K · Repeated frontier trials | On one stable mixed cover with old drawn volume users, construct four rotating seeds that all reach [support](../../../src/terrain/SourceVisualHierarchy.cpp#L1727-L1779) and fail later on different missing peers. Separately make all fail before support with an ordinary held edit, activate physical exclusion, then enable coalescing for its own ready case. | Require the intended gate path and unchanged seed, cursor, root alternation, first failure, own-input Build choice and old cover. Count support calls, reverse edges visited, sorts and resource reports. Aim for at most one reverse list per unchanged decision, zero on the blocked arm and fresh evaluation after any cut change. Check scratch refusal before and after. |
| L · Physical demand limits | In a clean initialized spacing-1 fixture use inclusive world bounds. A spans (1,1,1) to (34,34,162). B spans (513,1,1) to (546,34,162). C spans (513,1,1) to (514,2,194). D spans (1025,1,1) to (1026,34,34). Submit A, then A+B, then A+C+D. Compare the [existing oversized input](../../../tests/terrain/SourceResidencyTests.cpp#L291-L313). | [Expansion](../../../src/terrain/SourceResidency.cpp#L56-L68) yields 128, 128, 81 and 48 respectively. A+B reaches 256 and A+C+D reaches 257 with disjoint sets in each request. Check exact union acceptance at the selected 128/256 limit, denial on the next new key, old records and Required preserved, demand proof reset and no fabricated coverage. Check the distinct earlier single-box rejection. |

## Representative runs

Use separate evidence classes. No run, worker booking or attempt to reconstruct missing private
artifacts is implied here. Future compiling and timing belong on an authorized separate worker after
integration releases it.

1. **Isolate cost.** Use an isolated fixture on that worker. Sweep bare Field, logical physical only,
   sparse, Volume, flat simple exterior, anchored mixed procedural and mixed baked. Fix total size and
   vary changes (0, one key, one neighborhood, all). Then hold one useful change fixed while raising
   actual records, fine support, override count, held snapshots and views. Include both signs of
   coordinates, spacing 0.5/1/2, thresholds just below/at working and denied budgets, wide and narrow
   FOV and a turn with no cell change. Separate cold discovery, static incomplete, static settled,
   boundary oscillation, rapid flight, teleport, reversal, fine restoration and release. Report
   realized counts, including jobs and probes. A nominal radius is insufficient.
2. **Controlled chain.**
   [RegionalConvergenceFixture](../../../tests/terrain/RegionalConvergenceFixture.hpp#L128-L185) is a
   synthetic connected chain. `--regional-convergence` requires Regional, immediate Trace and
   `GARGANTUAN_TERRAIN_CONVERGENCE_TRACE=1`. It tests actual
   [bridge geometry](../../../tests/terrain/RegionalConvergenceFixture.hpp#L80-L125), held work and
   ordered release. Use [wide cases](../../../tests/terrain/RegionalConvergenceFixture.hpp#L599-L651)
   for explicit batch/collection changes only. A missing positive overlap or deferred-wave observation
   cannot establish that path.
3. **Pinned-source subset, if available.** `--regional-groundwork` plus a snapshot root verifies ten
   [specific source modules](../../../tests/terrain/GroundworkConvergenceProgram.hpp#L16-L87) and
   compiles them in the fixture.
   [Its configuration](../../../tests/terrain/GroundworkConvergenceFixture.hpp#L5-L98) requires
   Regional, immediate Trace and full transaction dumps **off**, unlike the synthetic chain. Defaults
   are Frozen, 512 m, Terrain 256 MiB and
   [four Compute workers](../../../tests/terrain/GroundworkConvergenceProducer.hpp#L137-L143). The
   test uses neutral material bindings, two script windows, 960×640 and a particular pose. Warm prefix
   and later settling have separate selectors. Keep the
   [original 60 s criterion and drain](../../../tests/terrain/GroundworkConvergenceFixture.hpp#L183-L245).
   It excludes automatic controller traffic. Report this separately from managed gameplay.
4. **W1 outcome.** Reproduce
   [the actual edited journey](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/EngineIntegration1/Groundwork/StreamingServiceResults.md#L12-L40)
   at 512 and 1,024 m. Use the
   [recorded profile](SourceVisualHierarchyReview.md#the-matched-w1-result), identical initial saves,
   full tools, UI, trees, grid and buildings, and the same sequence of cold hold, walk/sprint, build,
   paint, outward flight at requested 32 m/s, reversal, remote dig, 35 s pause/resume, edited return
   and fresh-process saved reopen. Preserve original ordering, positions and durations from the actual
   script. Separate a scripted identical-camera replay for cost from free guard-limited travel for
   outcomes. Include stationary recovery at both ends. Report missed phases and censor times. Do not
   backfill a failed leg with another run.
5. **Composition.** Add one, two and four sampled cameras sharing a domain, then distinct attached
   domains and an inactive domain. Include a busy GUI, logical scenery churn, live terrain edits,
   Compute and normal other engine work. Check full resync and incremental frames under pressure.
   Measure EditorHost edit preview and Play captures separately from gameplay. Use a suitable separate
   GPU profile for image, upload, draw and frame age, with shadows, cuts and occlusion held constant.
   Include shutdown, saved reopen and held old frames.

The tracked tree has fixture code and the
[recovered evidence index](../../Validation/EngineIntegration1/Groundwork/RecoveredEvidence.json). The
private campaign snapshots, exact launch environment, per-frame receipts and authored modules have not
been established as available inputs here. Use a labeled synthetic or new-content comparison if
necessary. Claim exact replay only with the original
[identity evidence](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/EngineIntegration1/Groundwork/StreamingServiceResults.md#L124-L141).
A new engine binary requires its own baseline even with identical game inputs.

## Profiling controls

### Freeze what ran

Use identical optimized Release configurations, OS, compiler, symbols, adapter/driver, worker affinity
and competing load for each pair. Record source, binary, content, game profile, commands, environment,
machine, thermal/power state, storage/cache treatment, host pacing, script/controller rate, input
stream, positions and actual far, FOV, viewport and samples. Use independent clones for edits. Run a
clean uninstrumented control first. Avoid GUI launches on the development desktop.

- For defaults, start a fresh process with terrain overrides absent. Capture the actual policy
  revision, source kind, exterior descriptor, blending, verified support, jobs and service. Explicitly
  test Legacy/Disabled equivalence and startup refusal in the startup test. Never use Progressive as a
  current timing arm.
- For the campaign profile verify every environment input with its receipt.
  [Physical regions](../../../src/terrain/SourceResidency.cpp#L108-L117),
  [native workers](../../../src/terrain/TerrainRuntime.cpp#L31-L42),
  [source claims, preparation width and budgets](../../../src/terrain/SourceVisualWork.hpp#L42-L81),
  [regional, batch, indexing, admission and coalescing switches](../../../src/terrain/SourceVisualHierarchy.cpp#L281-L340)
  and game Compute settings are distinct. Width 16 requires ≥768 MiB Terrain resident and exactly 128
  MiB Terrain prepared. The unset Plan probe limit is 128, collection and admission defaults are 16,
  all subject to eligibility, owner count and other windows. Record the actual selected branches. Do
  not infer flags from tier labels or set every switch to Enabled.
- Freeze script scheduling and observation. Compare no full diagnostic reads, status only, fixed-rate
  full info and explicit observed settings as separate controls. Keep probe cadence identical across
  support arms. Record `TakeSourceRequest` attempts, physical-only polls, nil/Busy/Stale/failure,
  old-generation drops, retries, VM handles and retained bytes. The
  [retained producer notes](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/devdocs/Validation/EngineIntegration1/Groundwork/SourceProducerPipeline.md#L95-L158)
  explain why these can differ from native worker counts. Verify the actual script.

### Separate timing and diagnostic arms

| Arm | Controls and limits |
| --- | --- |
| End to end | [GARGANTUAN_WORK_TRACE](../../../CMakeLists.txt#L280) off. Use independent outcome clocks, sampling profiler with matching symbols where warranted, process memory and device telemetry. Also compare a trace-capable binary with sinks unset to quantify compile-time instrumentation and layout effects. |
| Terrain attribution | [Instrumented core](../../../CMakeLists.txt#L499-L501) with [ThroughputTrace](../../../src/terrain/ThroughputTrace.hpp#L62-L158). Set `GARGANTUAN_TERRAIN_TRACE_FILE` to a unique absent file in an existing directory. `GARGANTUAN_TERRAIN_TRACE_START_SECONDS` is 0–3600 from store initialization. `GARGANTUAN_TERRAIN_TRACE_CAPACITY` defaults to 131,072 entries, maximum 2,097,152 (176 MiB for 88-byte entries). Size both arms equally. Use separate short start-zero and targeted delayed windows if needed. Earlier-started spans are omitted in full. Require clean exit, a readable `TerrainThroughput1` header, correct bytes, phase coverage, positive paths, complete rows and zero drops. The buffer fills, never wraps. |
| Ground support | In the trace build with a valid Terrain file and `GARGANTUAN_TERRAIN_GROUND_PROBES=Enabled`, [GetInfo](../../../src/terrain/SourceVisualHierarchy.cpp#L5884-L6016) drives [one rotating stratum at most once per second per hierarchy](../../../src/terrain/SourceVisualHierarchy.cpp#L4425-L4475). Limit 32,768 triangles and 4,096 visited records before fallback to unknown. Validate [the separate .Ground.jsonl](../../../src/terrain/GroundProbeLog.hpp#L9-L43) with 4,096 entries shared by owners (three rows per sample), zero drops, owner mapping and timestamps. It can cover time before the detailed window. Record unknowns and gaps. No calls means no samples. Recheck the [probe helper](../../../tests/terrain/VisualGroundProbeFixture.hpp) with `--visual-ground-probe`. |
| Focused diagnosis | Compare default and [optional peer capture](../../../src/terrain/SourceVisualHierarchy.cpp#L2595-L2614) separately. `GARGANTUAN_TERRAIN_PEER_CAPTURE_PROFILE=Enabled` requires active tracing, a version at or above the selected begin and fewer than 64 counted captures with candidates. Shadow reads, transaction dumps and stack sampling also change work. [Progress tracing](../../../src/terrain/SourceVisualHierarchy.cpp#L4401-L4424) walks state and some events emit only on change. Event count alone cannot count attempts. |
| Engine context | [RuntimeWorkTrace](../../../src/runtime/RuntimeWorkTrace.cpp#L46-L77) has a separate `GARGANTUAN_WORK_TRACE_FILE`, phase filter, tick range, mode and stride. [Defaults](../../../src/runtime/RuntimeWorkTrace.hpp#L20-L30) include stride 8 and 65,536 records. Use detailed stride 1 for a short matched window if needed. Check [trace registrations](../../../tests/cmake/registration/RuntimeDistribution.cmake#L1-L8) and [delay controls](../../../tests/terrain/TerrainThroughputTraceTests.cpp#L23-L86). Verify clock alignment before joining. |

Reconstruct intervals by thread and start/finish. Export order can differ.
[Scope IDs](../../../src/terrain/ThroughputTrace.hpp#L132-L158) can be inherited or carry counts.
Expect reuse across jobs. Join by world/activation, service epoch, kind, level, coordinates,
generation, plan version, ticket, snapshot and tick where available. Add a bounded sequence at an
unresolved handoff only when necessary. Use the union of nested child intervals on the **same thread**
for exclusive elapsed costs. Keep thread CPU, wait, descheduling, concurrent jobs and device clocks
separate. Reject precision beyond clock resolution. Do not sum percentiles, nested elapsed spans or
concurrent holds.

## Before and after

Collect the same fields for A (pinned baseline) and B (one change) per phase and per run. Reuse
existing spans where they answer the question. Some of the proposed counters need new instrumentation.

| Boundary and current anchors | Paired measures and interpretation |
| --- | --- |
| [EngineStep](../../../src/Engine.cpp#L371-L420), [TerrainPollOpportunity](../../../src/classes/WorldRoot.cpp#L1586-L1610), [DemandDiscovery](../../../src/terrain/SourceResidency.cpp#L226-L292), [SourceFineVisualCoverage](../../../src/terrain/SourceResidency.cpp#L132-L143) | Elapsed and thread CPU by discovery versus host refill. Count holders, boxes, requested keys before/after union, sorts, full mask passes, raw and verified counts, exact lookups, same result, receipt count, no-op packets, write-vector reservations and actual writes, clears, retirement, guard duration and first valid collision. Normalize by Step, poll and changed key. |
| [SourceHierarchyDemandOwner and Plan](../../../src/terrain/SourceVisualHierarchy.cpp#L5557-L5634), [SourceExteriorDemandUpdate](../../../src/terrain/SourceVisualHierarchy.cpp#L3631-L3676), [SourceExteriorVolumeDemandUpdate](../../../src/terrain/SourceVisualHierarchy.cpp#L3355-L3425) | Draws, cache hits and misses by predicate, planner waves, requested/consumed splits, identical plans, touched keys, cell crossings, forced changes, domain intersections, clip regeneration, repeated coverage, old withdrawals, cancellation fan-out, stops that actually saved work, changed versus unchanged outputs. Report held work even with zero changes. |
| [SourceHierarchyPollPreparation](../../../src/terrain/SourceVisualHierarchy.cpp#L5711-L5781), [frontier selection](../../../src/terrain/SourceVisualHierarchy.cpp#L5101-L5161), [input proof](../../../src/terrain/SourceVisualHierarchy.cpp#L2933-L3040), [generic Publish](../../../src/terrain/SourceVisualHierarchy.cpp#L5348-L5410) | Time under physical exclusion, hold, progress and no action. Count eligibility and early exits by reason, seed attempts, failed gates, support calls, reverse edges visited, sorts, distinct support closures, query captures, visited versus distinct predicate inputs by role, negative checks, memos, peer and domain candidates, pairs before/after gap test, retries per root, first blocker residence and delay to compatible replacement. |
| [Generation](../../../src/terrain/SourceVisualHierarchy.cpp#L5803-L5874), [volume preparation](../../../src/terrain/SourceVisualHierarchy.cpp#L3981-L4075), [height Plan](../../../src/terrain/SourceVisualHierarchy.cpp#L2595-L2693), [typed collection](../../../src/terrain/SourceVisualHierarchy.cpp#L2001-L2086) | Claim → producer queue → execution → copy → native queue → start → finish → collect → admission → first use. Split height, volume, immediate, archive, cuts, pack, peer work, proof-only, inline overshoot, handoff and canceled jobs. Count physical rows visited and token formats per Complete or Fail, decode operations per unique artifact, body and header bytes, directories visited, output reuse, generation/signature repeats, terminal holds, expired or discarded CPU, pin duration and oldest eligible wait. |
| [Payload charge](../../../src/terrain/SourceVisualHierarchy.cpp#L749-L780), [reclaim](../../../src/terrain/SourceVisualHierarchy.cpp#L925-L985), [pending](../../../src/terrain/SourceVisualHierarchy.cpp#L4593-L4666), [detached conversion](../../../src/terrain/SourceVisualHierarchy.cpp#L4689-L4780) | Count graph passes, replacement modes, alias hits, unique retained bytes and reserved budgets, scratch/descriptor capacities before final admission, allocation count and copied bytes. Record old/new overlap, process permits, actual reclaimed bytes, reload on reversal, conversions versus stamped roles, suppressed, denied, stale and installed cohorts, and stop → drain. |
| [Edit worker and conditioning](../../../src/terrain/EditCoordinator.cpp#L265-L325), [commit](../../../src/terrain/EditCoordinator.cpp#L446-L503), [provider](../../../src/terrain/TerrainRuntime.cpp#L143-L183) | Time edit submission, Field, logical, render and collision revisions, valid query, first displayed change, durable acknowledgement and reopened equality independently in observed order. Count halo, material-only and topology paths, discarded conditioning, cook, install and denial, root bytes rewritten, retained readers and postcommit failure health. |
| [Frame append](../../../src/render/RenderPublisher.cpp#L773-L815), [capture](../../../src/render/SpatialViewportCapture.cpp#L23-L116), [explicit diagnostics](../../../src/terrain/SourceVisualHierarchy.cpp#L5884-L6017) | Count full, incremental, reused and resync publications, map walks and base estimates, requested/chosen ordered draw identities, fallback, actual projection, uploads, selected/submitted/drawn geometry, pass/device time, frame age, held snapshots, samples per camera and observations. Distinguish process private/working set, logical owner totals, committed heap, staging, device residency and peak overlap. Never add shared aliases or equate them with quotas. |

### Verdict per change

- **Paired costs.** Start with A/A to estimate run noise, then alternate AB and BA in fresh processes
  on the same quiet machine. As a proposed starting point use three matched pairs per key profile and
  repeat when tails, ordering or exposure differ. Retain each run, all failed arms, count,
  distribution, p50/p95/p99/max where supported, per-pair absolute and relative deltas and range.
  Report extreme events with the affected phase and blockers. No pooled frames as independent trials.
  Report sparse counts and maxima if too few samples support a percentile.
- **Work and quality.** Report per opportunity and per useful output. Define repeated visits as total
  visits minus distinct exact input/role identities within an unchanged decision. Show zero-change
  passes separately. For motion report requested and effective m/s, guarded fraction with original
  denominator, distance, positive/valid/unknown by leg and stratum, holes and duration, time from new
  demand to first current compatible cohort and to complete roots/interfaces/collar, actual draws and
  first display. Track timeouts as censored, never zero. Check reference captures at identical poses.
- **Accept or stop.** Require unchanged semantic assertions, bounded ownership through drain, no
  unexplained memory, no loss in movement, quality or recovery and a repeatable targeted reduction
  outside the A/A spread. A cost-only cleanup can be justified by a deterministic eliminated walk with
  simpler ownership and no material regression. Claim W1 progress only with improved movement **and**
  useful coverage without worse tails or unaccounted memory. A diagnostic-only gain, missing positive
  path, faster refusal, fewer delivered edits, trace loss or result within noise is inconclusive.
  Preserve adverse outcomes. Investigate a regression or revert the isolated candidate. Do not
  escalate scope on inconclusive timing.
- **Record.** For each candidate retain source pair, fixture and policy hashes, machine and
  instrumentation, phase, delivered work, metric/unit, A, B, paired delta, uncertainty, gate outcome,
  adverse cases and evidence locator. Separate synthetic, managed game and device verdicts. Leave
  timing fields unfilled until authorized remote evidence exists.

## Integration and exit

1. Coordinate with the active integration owner before reserving any future worker. Rebase the
   analysis against the then-current integration tree and repeat affected controls on its composed
   binary. Preserve test-stack headroom, ordinary versus sanitizer profiles, startup refusals,
   transfer reservations, pause acknowledgement and runtime shutdown. Keep old failed cases attached
   to their original builds.
2. Terrain residency owns authority, source, policy, accounting and collection. Edit and physics
   owners must agree on coverage, dependency and provider changes. Rendering owns conversion leases,
   immutable publication, projection and GPU retirement. Host, GUI and editor owners must agree on
   view activation, diagnostics and old-frame lifetimes. Creator code owns numerical inputs and
   pacing. Use the
   [maintained revalidation triggers](../../../docs/architecture/groundwork/Assumptions.md) and
   [known integration gaps](https://github.com/gmoddev/gargantuan/blob/516bcad13c34a3f14db32d4efd5ac5b5423325fc/KNOWN_ISSUES.md#L867-L874).
3. Check the W2 edit path, W3 grid, W4 numerical transfer, W5 memory/save and W6 detail boundaries
   separately. Include [logical source](../../../tests/blockgrid/LogicalBlockGridSourceTests.cpp) and
   [aggregation](../../../tests/blockgrid/LogicalVisualAggregationTests.cpp) controls when sharing
   publication capacity. Keep
   [unsupported axes](../../../docs/adr/SourceBackedSpatialResidency.md#ownership-and-supported-axes)
   closed. No authority, resource, protocol, package or network expansion follows from a local
   performance result.
4. A later implementation should update affected current docs, tests and evidence with the same
   change. Changes to identity, lifetime, scheduling, persistent ownership, resource policy or
   interfaces require explicit design review and the corresponding decision record. Update the
   [program entry](../PerformanceRoadmap.md#how-to-close-an-item) when real results justify a change
   in status. This review closes no performance or qualification item.
