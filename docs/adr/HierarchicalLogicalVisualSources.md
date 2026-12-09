---
status: implemented candidate; integrated scene and performance acceptance pending
owner: large-world-rendering campaign
---

# Hierarchical logical visual sources

The supervisor's December1 directive extends the existing source visual owner
instead of raising fine-page caps or creating a second streaming service.
`VisualTileKey` is a derived level/coordinate key, separate from canonical
Terrain chunk coordinates, source identity, ObjectIds and collision readiness.
A bounded complete root plan is refined only by whole eight-child cohorts;
published parents remain until all child source/mesh results are available.
Authoritative density, geometry and durable edits retain their existing format.

The opt-in `WorldRoot:ConfigureVisuals` flag `HierarchicalTerrain` enables
level-keyed Terrain requests through the existing `TakeSourceRequest` boundary.
Requests expose `Visual`, `Level`, `Stride`, `SamplesPerAxis`. Physical/fine
requests retain32³ packed samples and unit stride. Hierarchical visual requests
carry35³ X-fast packed samples (same6byte sample) over their complete MC33 halo;
`Min` is tile minimum minus stride and `MaxExclusive` is minimum plus34strides.
Source version, seed, configuration, issuer/run, token, deadline and immutable
regional override identities continue to bind each result. A creator must implement the opt-in
coarse numerical callback; enabling it does not silently reinterpret old results.

The hierarchy stays under SourceVisualResidency/SourceResidency and shares the
Terrain worker pool. Physical demand preempts outstanding visual producer tokens.
Mode/source lifetime changes cancel old work and drain its ownership before replacement
starts. Only immutable values enter workers. Authored sources decode verified
baseline leaves outside Main with a two-leaf cache; procedural callbacks provide
the sampled halo. Both compose pinned durable overrides before extraction.
These samples never enter Field, PhysicsStage, collision queries or readiness.

Durable edits compare bounded override chunk identities (absence, explicit clear
and immutable content digest). Only intersecting tile halos, their transition
dependents and compact certificates withdraw; unrelated publications and queued
work retain their identity. Completed work validates its captured regional
closure rather than rejecting every global logical revision change. Authored
edge reconstruction and material/normal reads remain inside this halo; transition
work includes its pinned coarse-neighbor halos. Source/policy/lifetime fences
remain global. Queued extraction owns only intersecting immutable override pins,
whose descriptor allocations and unique compressed buffers remain charged until
completion/cancellation drains, including after source edits or resets. Native
regional edit and queued-stale-result acceptance is pending its recorded run.

Any nonzero-level tile whose exact halo intersects a present or explicit-clear
canonical override requires refinement through the same bounded child-cohort
planner. No coarse callback/result mixes creator-scaled density with canonical
override units. Level0 composes the unchanged canonical override bytes. Such
descriptors, including authored sparse-feature discovery, carry `MustRefine` and
cannot publish empty/complete parent coverage before their child cohort exists,
even in the frame before the planning epoch advances. This neither creates
canonical air nor materializes a physical page. Many edits can still produce an
explicit bounded capacity denial; limits and authority remain unchanged.

Planning bounds follow the selected Terrain resident reservation: below24MiB
retains192 payload leaves/256 live records/512 certificates;24–39MiB permits
256/384/768;40–79MiB permits320/512/1024;80–127MiB permits768/1024/2048;
at least128MiB permits1024/1536/2048.
The legacy16MiB share retains
its previous numerical behavior. Bounds include ancestors and old retained cover,
not just nonempty visible tiles. They do not guarantee geometry admission.
One bounded active preparation captures a4MiB work reservation by default,
or8MiB when the selected Terrain preparation partition supplies at least8MiB.
Partitions below4MiB are unsupported. A policy replacement or canceled mode
switch retains the original job allowance until the actual worker drains.
Retained source meshes and renderer resources share the configured Terrain budget. Source
metadata, face snapshots and owned work use a separate retained-payload budget:
`min(256MiB, max(64MiB, TerrainResident + TerrainPrepared))`. Defined legacy,
Compact and Balanced reservations retain64MiB; historical High80+16 selects96MiB,
while the current High160+16 calibration selects176MiB. Every
reservation subtraction is overflow-safe, and lowering policy never releases
queued/canceled ownership before actual drain. This changes no captured4/8MiB
worker allowance, geometry quota or source data. Physical and visual publication
originally shared a conservative512 retained-inventory count; the approved
verified-presentation amendment initially bounded each primary stage to512
and actual composed draws to512. The measured Journey20 calibration now keeps
physical512 and raises optional/composed display to1024 (up to1536 CURRENT
primary entries, with every byte and historical/prepared owner still charged).
Hierarchical optional reserve and commit count verified fine presentation,
while critical raw physical admission retains its previous eviction priority.
Legacy sparse maps keep512 entries with conservative joint display counting. See the current
[memory policy](../../devdocs/CurrentArchitecture/VisualMemoryPolicy.md) and
[focused controls](../../devdocs/Validation/VerifiedTerrainDrawCount.md).
Fine Terrain retains its independent32MiB
admission; explicit hierarchy profiles use the separately bounded combined
conversion ceiling described in VisualMemoryPolicy.md (maximum128MiB).
Planner rebuilds reuse only per-call immutable facts: a bounded stable-index
fine-to-coarse contact graph updates for each admitted child cohort. Mandatory
closure, eligibility, scores, key ties and capacity termination preserve the
original planner output; unchanged leaf pairs are not rescanned after every
split. Every existing source/face/physical/policy/plan epoch remains a rebuild
dependency. The explicit sub1MiB scratch envelope is admitted against the
selected retained payload allowance, including active/pending ownership; it is
released when `Build` returns. Caller predicates describe stable facts during
that call. This adds no long-lived cache, scheduler, source authority or quality
approximation. Frozen-original differential controls accompany the optimization;
matched actual Main timings remain a separate acceptance fact.
Forced-refinement requiredness now includes its necessary coarser balancing
closure, separately scored below the canonical collar. Those whole cohorts do
not consume optional refinement allowance. This corrects an algorithmic stall:
a coarser neighbor may block a fine containing tile without touching the forced
target inside it, so the previous target-only predicate could leave refinement
incomplete even below every numerical limit. Required children receive the
existing transition request tier; no capacity or geometry contract is relaxed.
One external procedural generation token may overlap that sole native worker or
publication, excluding all of its captured wanted/neighbor input keys. The token
retains the original issuer, generation and30s deadline; completion stays `Busy`
until native ownership drains. Canceled owners block new requests, and physical
preemption invalidates the speculative token. No second extraction/preparation,
larger queue, resource allowance or authority path is introduced by this overlap.
The renderer uses a separate level-keyed visual map and explicit tile origin,
without forged canonical chunk keys. Resources enter normal immutable publication,
GPU ownership and retirement paths. Failed publication retains the prior cover.

## Implemented coverage and silhouette handling

The implementation includes surface-aware balanced2:1 planning and worker-side subtraction
of certified exact fine chunk volumes from optional coarse meshes. The canonical
base mesh is retained and re-clipped when the actual fine publication inventory
changes, preserving its material-field frame and density semantics. A bounded
six-plane polygon subtraction uses the same output vertex/index ceilings;
denial preserves its output. Affected old optional draws are retired before
replacement rather than overlapping newly published exact geometry. This is
coverage exclusion; mixed-level topology stitching is performed separately by
the transition cohort path below.

Authored coarse extraction also reconstructs each retained lattice-edge crossing
from verified canonical samples using bounded integer bisection, followed by
fine central-difference normals and orientation/degeneracy validation. This
addresses saturated endpoint densities placing a long-edge crossing at its
midpoint; the regression distinguishes a5.5m plane from the incorrect8m midpoint
at stride16. The topology is not changed or invented to recover features absent
from coarse samples. Procedural generators instead return explicitly scale-aware
visual densities; canonical physical density/quantization stays unchanged.

The integrated implementation does not by itself qualify adaptive landscape
quality. Naive skirts, cave caps or unmatched raw2:1 extraction are not accepted
substitutes. Focused native checks cover bounded keys, deterministic planning,
issuer/payload denials, actual-MC33 plane/curved transitions, cave-loss refinement,
authored sparse-feature discovery, publication without Field/collision and
retirement. Their recorded identities and scope remain distinct from actual
256/512/1024m Groundwork coverage, refinement/motion/material quality and performance.

## Transition cohort implementation

The mixed-level path retains immutable face density/normal snapshots under
the source payload ceiling. It derives transition cells from the finer face,
overrides their vertices with actual fine/coarse MC33 crossings, and verifies
the patch boundary against both extracted meshes. Collinear segment subdivision
is normalized before comparison. Verification has hard edge/point/operation
ceilings and cancellation; unmatched ambiguity or a lost fine component requests
refinement rather than accepting a cap or unmatched seam.

The existing one-job owner prepares each candidate-cover tile's neighbor-bound
patches, then applies exact fine-coverage subtraction. Immutable neighbor mesh
and face identities bind a result to that cover. Parent/children replacement
waits for the complete prepared cohort. A touching level jump greater than2:1
cannot publish without the no-surface certificate described below.
Authored/procedural source, policy and lifetime changes retain
their stale-result fences. Successful empty visual results participate in cover separately
from nonempty rendered geometry.

`GetSourceInfo` now reports `VisualHierarchical`, `VisualCoveredTiles`,
`VisualCoverageRoots` and `VisualCoveredRoots`. Root coverage is an exact union
of admitted disjoint sampled tile volumes, including empty visual results; it is not a claim
that every volume contains visible geometry or that device temporal quality is
qualified. `VisualReady` remains the nonempty mesh count. The scalar effective
distance is still a demand ceiling and must be read alongside actual coverage.

An authored tile whose coarse halo is positive but intersects retained nonair
baseline/override leaves requests further detail. Empty coarse samples are not
treated as proof of canonical air between them. Refinement metadata is bounded,
revision-scoped and pruned outside the current root plan. Small procedural
features still require creator-supplied conservative source knowledge or actual
image/reference comparison; a completed sampled-volume counter is not visual
silhouette certification.

Plan construction is cached by canonical camera cell, requested distance,
refinement generation and conservative requested-volume containment. Fine
publication inventory changes update only the exact coverage mask while those
planning facts remain current. A stable published cover bypasses repeated
neighbor preparation checks. Among equally coarse outstanding requests, distance
and look direction rank work; whole root coverage retains priority over finer
detail and orientation changes do not revoke valid work. Trace scopes separate
planning, extraction, transitions, coverage subtraction and Main publication;
these instrumentation changes do not themselves establish a frame-time win.

Moving plans retain old visible cover records within the existing256record cap
until the replacement covers their intersection with the new root volume. The
publication then retires obsolete meshes and CPU records together; out-of-range
geometry may retire immediately. Replacement byte admission measures the
proposed retained object graph, including neighbor
signatures that can outlive the originating coarse tile. Zero-area
transition patches and coverage boxes that remove no triangles reuse the base
mesh/material field rather than retaining duplicate copies. These rules address
observed source-level premature retirement, false replacement-budget denial and
uncharged signature retention. Movement/reversal scene acceptance remains required.

The material follow-up compacts a derived tile's categorical halo losslessly into
an immutable shared field before edge reconstruction, transition or coverage
copies. Small palettes use byte indices; larger palettes retain full32bit IDs.
No density, material identity or topology is removed. Accounting deduplicates
shared mesh, face and material-field allocations across tile records, prepared
and rejected neighbor signatures, and queued immutable inputs. Main never reads
worker output before completion; the existing reservation covers in-progress
output. Candidate replacement is charged before committing its graph. This
accounting/material follow-up requires its own focused native verification.

Opt-in trace events distinguish worker phase/status failure, geometry/payload
admission denial and native publication denial. Counts of completed sampled roots
must be reported alongside nonempty draws, remaining failures, refinement and
actual scene evidence; a coarse complete volume does not establish usable detail.
The physical-to-visual boundary remains a separate acceptance criterion: exact
chunk-box subtraction removes overlap but cannot bridge different coarse and
physical contours. Adjacent logical-tile transition validation does not by itself
certify that boundary.

The collar correction derives mandatory canonical level0 visual neighbors from
actual exposed physical mesh contour edges and referenced surface points on
chunk edge/corner intersections. Only those actual contacts add diagonal
neighbors; interior or uniformly empty volumes do not add26-way padding.
Whole child cohorts and their
balancing blockers take priority over optional far refinement. Parent selection
cannot substitute a cut coarse mesh while its required canonical collar is
missing. `VisualCollarTargets` and `VisualCollarReady` report demanded neighbors
inside the planned root volume versus actual canonical draw coverage;
`VisualCollarUnavailable` reports a plan that currently cannot satisfy that
requirement. Pending discovery is not reported as matching coverage.

Canonical level0 tiles actually required by the physical surface collar are
requested before coarse roots and mandatory siblings, within the already bounded
planned key set. Coarse sibling discovery and distance/direction tie-breaking
remain behind that first tier. This avoids a large coarse generation queue
starving the exact collar facts needed for compatible publication. It changes
neither physical readiness nor whole-cohort/balance requirements and invents no
known-air content. Native ordering controls inspect the first visual request
after verified physical arrival; actual throughput/coverage benefit is measured
separately.

The finite profile-specific payload-leaf/live-record bounds remain enforced. To avoid spending that allowance
on irrelevant empty-volume balance edges, the existing owner retains a profile-bounded number of
revision-scoped compact face sign certificates from completed immutable MC33
inputs. A balance edge is exempt only when both touching represented face patches
have no cell contour and agree on phase. Unknown, mixed, thin-component and
disagreeing faces retain conservative balancing. The publication checks the same
condition; newly learned face facts invalidate planning. This certifies only the
represented surface contact, not canonical air, unsampled features or collision.
The same profile-bounded certificate store can retain an exact zero-triangle result
from successful extraction of the complete immutable sampled tile. This becomes
a compact proof terminal instead of a live mesh/face payload. It is never inferred
from uniform faces, an unknown request, a failed extraction, or a mesh emptied by
physical coverage subtraction. Authored sparse-feature refinement prevents such a
terminal. Whole eight-child cohorts include these terminal volumes in their
disjoint cover; none of the requested volume is omitted. `VisualProofTerminals`
and `VisualProofBytes` expose the separately bounded and charged representation.
Only these completed empty representations may use the compact store; payload
leaves and all required ancestor records retain their original limits. A new
fine contour against a coarse proof requests refinement, rather than a transition
cap. Source revision, policy or lifetime invalidation withdraws its certificates.
The native collar regression now requests256/512/1024m and compares actual
canonical boundary segments at each distance; qualification of this correction
remains pending until its recorded native and actual-game runs complete.
An incomplete mandatory collar may continue bounded source discovery but cannot
publish incompatible optional coverage.

CPU source payloads for nonselected ancestors can retire once their complete
child cohorts are available. The ordinary immutable renderer resources remain
owned and charged until replacement commits. Old visible covers no longer
required by the current logical plan also
release their source/face payload while their converted renderer resources stay
charged. Prepared/rejected transition signatures retain only face, tile key and
coarse source generation; only active work owns immutable coarse payload pins.

Canonical sampled bases and final seam/cut source meshes now have an optional
lossless cold cache under this same owner. The process-private typed codec retains
every vertex float bit, material ID, material-sample/edge metadata, index, spacing,
extent and material-halo value. A cold object owns only bounded packed bytes and
no decoded mesh/halo pointers. Stream encoding falls back to raw representations
when compression is larger; it adds no dependency, storage format or authority.
The existing worker decodes its own base and one transition neighbor at a time,
then packs final immutable outputs before resident admission. Full decoded output,
pack temporaries and live raw outputs remain within the captured4/8MiB worker
reservation; denied packing keeps the ordinary exact raw representation. Tile,
active-work and neighbor cold pins are uniquely charged by actual allocation
capacity against the selected optional Terrain geometry reservation (legacy16MiB)
and the separate profile-derived64–256MiB source payload limit.
Source key/generation and regional override identity fences are unchanged; cache
rehydration never invokes a creator callback or rewrites canonical content.

Publication accepts a cold final mesh through the existing renderer transaction,
decoding/converting candidates sequentially on the existing source worker while retaining the old immutable
draw cohort. Decoded source scratch retires after each conversion; it is not
retained as a weak renderer source wrapper. The final source-plus-converted
resident admission and global renderer budgets remain unchanged. A cohort with
cold inputs does not borrow the raw-source consumption transfer. Successfully
published derived cold meshes may retire while their packed canonical bases and
actual converted draws remain. New cuts/seams rehydrate the same exact base in
the worker; no new source token, source version or residency grant is created.
Native exact-contour, regional edit, cold lifetime and material-rich game
acceptance remain pending until the composed candidate is tested.

The source owner holds at most one asynchronous publication preparation under
the same existing Terrain JobSystem. A heap-owned immutable snapshot retains
sorted candidates, the desired whole cover, per-tile generations and final mesh
identities, prepared-neighbor and coverage signatures, exact regional override
closure, demanded roots/collar and verified physical key/render identities.
The worker only prepares immutable renderer-neutral outputs; it cannot mutate
source records, callbacks, Field, collision or publication. Main validates all
snapshot fences and the current selected cover before the existing atomic
renderer transaction admits the completed result. Unrelated source revisions
do not reject a valid captured regional closure. Rebuilt planning metadata alone
does not invalidate an identical compatible cover.

Physical work, changed input overrides, policy/lifetime changes or changed fine
presentation cancel a pending preparation. Its immutable pins and reservation
remain owned until the worker publishes completion; new source callbacks and
source preparation are blocked during this drain. Main explicitly releases all
snapshot pins/metadata after acquire-observing completion, avoiding worker-functor
tail retention. A completed still-current result can finalize after a long pause.
The hierarchy retains every input pin until finalize and uses no consumption
callback or synchronous conversion fallback on this path. The selected resident
and prepared reservations can therefore deny an otherwise valid cohort; no old
visible cover is removed by preparation failure. Certified proof-only metadata
changes omit no-op null renderer candidates and can update their volume cover
on Main without a rendering worker or resource grant.

Source payload accounting deduplicates all pending source buffers and charges
snapshot/preparation metadata. New converted outputs and retained old converted
inventory after current-state replacement remain observable; conservative
preparation reservations are a separate category. The native-only diagnostics
PublicationJobs, PublicationPreparedBytes and PublicationReservedBytes are not
new Luau/wire fields. Focused native tests hold the existing workers to verify
queued retention, source-work blocking, unaffected-edit completion, affected-edit
and policy cancellation, physical mask fences and reservation release. Actual
foreground/frame-time qualification remains separate.

Opt-in work traces record selection counts and early publication gates only when
the reason/state changes. PublishSelection records complete roots, selected tile
count, missing canonical collar, unready planned leaves and MustRefine count.
PublishGate reasons distinguish owner/work/pending/collar/physical/plan waits,
unchanged output, incomplete old-cover replacement, balance conflicts, coarse
proof refinement, rejected seams and pending cut/derived/neighbor preparation.
These diagnostic scans compile out when work tracing is disabled.
Decoded transition inputs are charged together with any already accumulated
seamed output, packed-callback bytes and face/stack allowance. Transition map,
set and atomic-segment/cut allocations use an operation-local bounded allocator
that debits actual requested bytes before allocation. Fixed output-vector and
cell scratch capacity is reserved from the same allowance; crossing maps retire
before boundary-verification maps allocate. The source worker passes only the
remaining part of its captured whole-worker reservation. Limit exhaustion returns WorkLimit
without changing prior patch/output or inventing cover. SourceHierarchyTransitionWork
records the bounded complete helper peak; accepted geometry and contour checks
remain unchanged.
Coverage subtraction uses the same operation-local scratch mechanism for its
vertex map and nested polygon pieces, outside parts and split/cut vectors,
including simultaneous old/new vector growth allocations. Fixed output capacity
and exact-copy fallback storage are reserved before allocation. The source worker
subtracts all live base/final decoded meshes and callback/face allowance before
passing the remaining whole-worker allowance. WorkLimit and allocation failure leave
the previous output/change flag intact; exact geometry and clipping rules are
unchanged. SourceHierarchyCoverageWork records the complete helper peak.
The minimum complete mandatory cover precedes optional refinement. Additional
optional child cohorts enter incrementally with measured source-plus-converted
headroom and coarsen after resource denial, preserving the compatible parent.

Publication can advance independent root cohorts while a different root waits
for an exact transition/refinement cohort. A bounded rollback closure over at
most27 roots retains whole actual old cohorts, including old tiles spanning
several new roots. Every changing boundary still checks balance and its exact
prepared neighbor signature against the resulting mixed candidate. A retained
old fine boundary cannot silently gain or lose a transition when its neighbor
changes: that changing neighbor waits too. Cached dirty derivatives never stand
in for the actual old renderer signature. Published neighbor identities,
coverage boxes and nearby verified physical mesh identities remain separate
from preparation-cache identities and are charged until retirement. Obsolete
physical/cut dependencies withdraw affected old resources and coverage facts;
they cannot count as a retained complete root. Unrelated roots can still advance.
The detached admission snapshot stores and rechecks this precise root selection.

A rejected immutable fine/coarse transition marks the coarse candidate MustRefine
and records its unchanged rejected signature. It is not retried unchanged or
selected as a new fallback while its children are pending. Canonical physical
collar requests keep first priority. All planned source keys within a root
containing that collar then precede far forced-refinement descendants, followed
by unrelated coarse roots/siblings. Ready canonical leaves cannot be presented
until their whole root cohort is complete; distant transition work must not
starve that required sibling volume. The complete child and contour criteria
remain unchanged; scheduling grants neither canonical readiness nor air.
A same-source cache reload preserves an already established MustRefine fact.
Only the existing new-source/affected-override reset can discard that fact; a
fresh decoded copy of the identical rejected coarse representation is not new
evidence of compatibility. The planner separately reports RefinementComplete:
canonical collar inclusion alone does not prove every forced child cohort fit.
An unadmitted forced split remains explicitly capacity-limited and cannot certify
its coarse fallback. SourceHierarchyForcedPlanDenied records this condition.

The High numerical calibration uses the captured28-key canonical collar from
CompletionViews256-19. Conservative unknown-face balancing requires384/510/636
logical leaves at256/512/1024m; adding the observed rejected L1 split requires
433/559/685. The768-leaf profile fits those shapes within1024 records and2048
certificates, while renderer512 and the separately bounded source-payload
reservation remain independent. This is a bounded planning calibration, not an
actual-game pass claim.

The longer CompletionConvergence256-01 run exposed63 typed payload admission
denials, not generator/worker errors: retained charge58.85–58.94MB plus the
captured8MiB job exceeded the historical64MiB bound. Full immutable face stencils
contain six33² sample and normal grids (130,680bytes each); their allocations
are uniquely charged alongside cold meshes and bounded metadata. The profiled
96MiB High allowance admits that measured envelope without dropping pins or
relaxing topology. SourceHierarchyPayloadInventory reports geometry, nongeometry
payload, exact face bytes, captured work and selected limit on any later denial.
Existing failure counters and explicit retry/epoch contracts are unchanged;
successful retry or policy replacement does not erase historical failures.
Opt-in progress diagnostics separate ready canonical payloads from selected ones
and report each required root's first incomplete descendant and its state.
They run only when selection/progress changes. Diagnostic vectors retain at
most the bounded required-key/root counts; retained capacities are charged,
and their simultaneous replacement allocation is preflighted against the same
source payload envelope. No diagnostic failure changes readiness or scheduling.

Deterministic publication capacity denial remembers one bounded metadata-only
cohort descriptor. It contains no decoded/packed source buffer pins, renderer
permit or converted output. Source key/generation and monotonic presentation
identities distinguish immutable candidates; every cache replacement or
retirement advances the presentation identity. Counter exhaustion disables this
optimization rather than reusing an ambiguous identity. Exact candidate kinds,
whole-root selection, neighbor/coverage/regional override/physical stamps,
resource envelope, total source geometry charge, visual-capacity revision and
the weak identity of the old converted snapshot all participate in matching.
The descriptor and any retained weak control storage remain charged to the
source payload bound. Repeating an unchanged denial does not reserve another
worker preparation. Relevant input or resource changes reopen admission;
unrelated source revisions do not invalidate it. No source failure or air fact
is cleared or created. Busy permits, generic allocation failure, stale inputs
and cancellation are not cached as permanent capacity denial. Shared process
preparation occupancy reports Unavailable and can recover when another owner's
permit releases without a local revision. CohortGeometryBytesExceeded denotes
only a local immutable worker envelope or an individually impossible reservation,
so that deterministic result can be suppressed too. Native-only
PublicationDenials and PublicationSuppressed counters distinguish recorded
capacity denials from avoided repeat preparations; they add no Luau/wire fields.
Derived worker outputs release vector growth slack without changing a vertex,
index, normal or material. Native three-distance and actual-game qualification
of this scheduling correction remains pending.
Canonical level0 source meshes wholly subtracted by verified fine physical
coverage can release their redundant base allocation. Their distinct
physical-covered state retains face facts, does not create an empty-source
certificate, and cannot be a coarser transition input. Coverage change immediately
withdraws that logical cover and requests fresh source data. Current coarse/fine
boundary and movement regression checks remain mandatory; actual motion continuity
is not established by a steady-state resource count. Bounded denied-publication
role traces distinguish retained bases, derived geometry and converted resources.
Successfully converted derived seam/cut meshes can release their duplicate
SurfaceMesh vectors while the canonical base/face inputs and actual converted
renderer resources remain owned and charged. A distinct derived-retired state
rebuilds from immutable base inputs after renderer eviction or changed cut/seam
requirements; it is never an empty-source certificate. Weak source wrapper
metadata remains charged. Same-key regenerated seams explicitly replace their
renderer resource transactionally. Collar acceptance compares actual converted
vertex/index boundary segments, including compact16-bit indices, so it does not
depend on retaining a redundant CPU source copy.
Before admission, the worker compacts exact duplicate vertices in final derived
seam/cut presentation meshes. Keys retain every position/normal float bit and
the complete material ID. Triangle corner order, material halo, spacing and
material discontinuities remain exact in tint, primitive PBR and blended PBR.
Canonical bases retain their distinct edge/material-sample reconstruction metadata;
they are never rewritten by this presentation-only step. The shared codec vertex
and index ceilings also bound the sorting/remap scratch within the
captured source-work reservation. Cancellation and allocation failure preserve
the input. This is lossless storage compaction, not geometric simplification or
new canonical authority. Native all-mode expanded-attribute and physical collar
acceptance are still required on the composed candidate.
Canonical visual extraction, transition/cut output and exact duplicate compaction
use the same calibrated per-mesh envelope as the cold codec. A canonical level0
corrugated heightfield is compared bit-for-bit with unrestricted reference
extraction: exceeding the historical quota does not justify coarser geometry.
All complete-worker checks use the captured4/8MiB allowance, including dense
decoded inputs and pack scratch; no per-operation capacity authorizes a larger job.
Authored read misses preflight encoded artifact, decoded writes, replacement
dense page, retained two-page cache, halo and live reconstruction geometry before
calling the reader or decoding. Reconstruction also reserves its copied output
and bounded4096-sample map before allocation. A replacement cache page is evicted
before allocation. Dense overlap can require the explicit8MiB partition; a denied
coarse tile requests exact refinement, while a canonical denial preserves old
cover and never reports air. Verification decode and caller decode are sequential.
At Level>0 only, an extraction WorkLimit requests a full finer child cohort via
MustRefine. This is not an empty-source proof and cannot be counted covered while
children are pending. Invalid input, cancellation and Level0 errors retain their
failure semantics; unknown or over-complex content never becomes air.
Fresh nonzero-level sampled visual bases may additionally reuse the accepted
material-aware exact-boundary reducer for at most four passes before instance
scaling and transition construction. Its accumulated displacement from the
original sampled surface is capped at0.25 world metres, independently of level:
the input-space cap is divided by Stride. Level0, the physical collar, Field,
canonical density/material samples and colliders are unchanged. Cumulative
provenance, material discontinuity, manifold, overlap and boundary-collar checks
remain enabled; immutable full material halos are retained. No pixel-error bound
is claimed for this hierarchy derivative. SourceReductionError records actual
post-scale cumulative displacement in micrometres and recovered geometry bytes.
The source worker first proves a conservative full-work bound within its captured
reservation and single-cell input triangles, bounding post-contraction overlap
membership. Unsupported inputs, insufficient scratch, no reduction, cancellation
or reducer rejection keep the exact mesh. Reused bases are never reduced again.
The256/512/1024 native collar and actual material-rich game gates remain required;
these implementation descriptions do not establish completed acceptance.
Unpublished nonleaf ancestors containing a mandatory canonical collar descendant
cannot serve as fallback or transition neighbors: selection already forbids that
parent until a complete compatible descendant cover exists. Their mesh payloads
therefore retire before all children complete, retaining actual immutable face
facts and the existing payload-retired state. A fresh completed parent releases
its unselectable mesh inside the worker reservation before resident admission.
This grants no empty proof or covered volume. Published old cover and planned
leaves are excluded; a later plan selecting the ancestor as a leaf requests fresh
source data through the existing generation/lifetime fences. Base-role diagnostics
distinguish planned leaves, forbidden unpublished parents, published parents and
other ancestors without changing resource limits.
The same early retirement applies to other unpublished nonleaf parents only
after proving all eight immediate child volumes are already present in the
current plan, either as source records or certified zero-surface proof terminals.
This discards an unused optional preview fallback, never an actual visible parent
cover. Selection remains fail-closed through payload-retired until a complete
compatible child cohort is ready; missing planned children forbid this policy.
Published parents, canonical tiles and planned leaves are excluded. Current
source-work and neighbor pins remain uniquely charged until their normal drain.
Base-role1 diagnostics identify this broader unpresented-parent eligibility.
For a canonical tile face directly abutting a currently verified physical fine
chunk, transition preparation joins the physical canonical contour. It does not
stitch to the uncut logical coarse base behind that physical exclusion. The
current fine-presentation identity/coverage fence guards this contact choice.
The retained synchronous low-level publication path may transfer the exact unique CPU allocations it
consumes into the existing optional preparation partition. Canonical source bases
and final converted resources still fit the selected optional Terrain resident
reservation (legacy16MiB) and combined32MiB Terrain renderer admission.
Transferred CPU pins, publication
metadata, converter scratch and all newly allocated converted buffers share at
most the selected optional Terrain preparation reservation (legacy4MiB).
Active visual work cannot borrow that transaction's reserved capacity.
Conversion releases each uniquely owned derived input after its converted buffer
exists. The exact prefix of remaining inputs, converted outputs and the current
converter's scratch stays within the same preparation half, rather than combining
mutually exclusive full-input and full-output peaks. Completed work moves its
output pins into the source owner before this transfer. Failed staging keeps the
prior converted cohort intact; consumed derived cache entries explicitly require
deterministic reconstruction from retained immutable bases/faces before another
publication, while unconsumed entries restore ownership. No missing cache entry
is treated as air or ready geometry. Commit releases remaining consumed pins
before the synchronous transfer scope ends. Draw lists reserve their complete
map count directly, avoiding uncharged growth overlap.
This permits a compatible cohort replacement without inflating resident limits
or silently dropping geometry. Native preparation/failure controls and all three
distance contour checks qualify this path separately from actual gameplay.
Coarsening requests fresh source
payloads instead of interpreting a reclaimed parent as empty; current plan leaves
control selection rather than accidentally retaining obsolete fine descendants.
Neighbor/work references that still pin a retired payload remain charged. The
focused collar regression compares actual physical and adjacent visual contour
segments before and after physical inventory movement. This correction still
requires focused native and actual Groundwork acceptance.

The shared tile planner also supports the independently implemented BlockGrid
logical visual source. Its categorical block/definition/material/face payload
and specialized aggregation remain distinct from Terrain's density extraction.
Neither representation can grant authoritative cells or gameplay collision.

## Historical failures and acceptance boundary

The retained `CompletionViews1024-03` trace demonstrates a later numerical
planning limit:273 forced-plan denials,43 distinct forced targets, and a
repeated768 nonempty leaves plus491 empty certificates. That state needs944
live records including ancestors, so this evidence identifies the leaf ceiling,
not the prior1024-record validator, as the immediate limit. No worker, payload,
geometry or converted-publication denial occurred in that trace. The additional
at-least128MiB reservation tier therefore allows1024 leaves/1536 records/2048
certificates. The lower tiers and independent renderer512, geometry, payload
and captured worker limits remain unchanged.

This is not cost-free metadata admission:256 additional retained face snapshots
alone could consume33,454,080bytes (31.9MiB), before mesh/material/other metadata.
The graph's maximum transient scratch stays below1MiB and its bounded node IDs
remain valid. Source/geometry/count guards can still deny the additional demand.
The native capacity regression replays the observed43-target union with unknown
contacts conservatively balanced against the original scan oracle, verifies
complete root volume and finite bounds, and deliberately does not infer full
live coverage from greater admission. The failed actual receipt remains retained;
corrected native and actual-game acceptance require their own recorded runs.

Earlier raw2:1 failures remain retained; lookup tables alone are not proof of
integrated compatibility. The actual Groundwork256m attempt on the pre-fix
gateway reported no root coverage because every35³ payload exceeded the gateway's
obsolete32³ transport bound. This was a product integration defect before native
extraction, despite direct source-owner tests passing. The binding and gateway
now share the largest bounded35³ transport ceiling, while each live source token
still validates its exact physical32³ or visual35³ payload. The focused public
Lua-to-gateway-to-native regression passed on its recorded corrected identity.

This document describes implementation, not completed campaign acceptance. The
corrected full-game distance/refinement workload, retained-resource behavior,
material quality, travel/reversal/edit return and frame-time comparisons remain
separate acceptance gates. Physical foreground qualification is not claimed.
