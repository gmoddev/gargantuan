---
status: implemented bounded candidate; focused native checks passed; visual qualification incomplete
owner: large-world-rendering campaign
---

# Creator-configurable visual residency for authored and procedural worlds

## Requirement

The November 30 campaign explicitly includes large premade maps. A creator must
be able to opt into native near/far visual representations and configure supported
distance, quality and resource limits. Procedural generation must not be a
prerequisite for seeing distant authored geography, towns or forests.

The policy boundary below is implemented. Representation producers and measured
coverage remain separate qualification gates; configured ceilings are not promises
that every point within the radius is currently visible.

## Runtime policy boundary

`WorldRoot:ConfigureVisuals(Options)` is Main-only, scoped to a live world in the
current offline ScriptEngine, and requires a current authoritative server Script.
It passes a closed bounded value through `ConfigureWorldVisualsCommand` and the
MutationGateway; queued admission is rejected. Clients, Studio commands and peer
commands cannot allocate source work through this boundary. Native consumers read
the owning world's immutable `WorldVisualPolicy` and monotonic revision on Main.
Renderer publications receive copied values, never a WorldRoot pointer.

Defaults are disabled and allocate no optional policy/cache. Enabled worlds can
select TerrainLod, BlockGridLod and MaterialBlending. MaximumDistance is bounded
32–4096 m, DetailedDistance 16–MaximumDistance, with ordered enter/exit distances
for hysteresis. ResidentGeometryBudget is 1–32 MiB, PreparedGeometryBudget 1–8 MiB.
These original numerical ceilings are superseded by the December1 explicit
partition amendment below. They are per-world optional derived resource ceilings; publisher/global admission
must also account for combined Terrain and BlockGrid candidates. They do not
increase authoritative resident data or collision budgets. Unsupported or resource
denied representations retain the prior complete visual state or fine fallback.

`BlockGridLodErrorPixels` is an explicit finite0–16pixel allowance for derived
logical BlockGrid aggregation; zero is the default exact representation. It
does not change authoritative cells, queries, collision, saved edits, geometry
budgets or source authority. The representation producer must certify its
outward error against original exact boxes and protect openings, foreign
materials, partial shapes and exact nearby residency. A configured allowance
does not establish that a derived variant or complete visual coverage exists.
Runtime integration and actual error/quality comparisons remain separate gates.

### Explicit memory partitions — December1,2026

The owner authorized configurable numerical resource profiles after measured
source-plus-converted Terrain coverage exhausted the original equal half. Total
resident and prepared ceilings now accept1–128MiB and1–32MiB respectively.
`TerrainResidentGeometryBudget` and `TerrainPreparedGeometryBudget` are explicit
byte shares; zero retains the original equal split, including defaults32/8MiB.
Nonzero shares require at least1MiB each for Terrain and the remaining BlockGrid
partition. Native consumers use the four typed partition getters; allocation
does not dynamically borrow across them. This changes numerical policy admission,
not authority, source token/page/record bounds or the existing physical Terrain
render cap. The active source worker remains4MiB. Candidate Compact/Balanced/High
settings are measurement configurations, with no qualification claim from their
type/range validation. See [the current memory policy](../../devdocs/CurrentArchitecture/VisualMemoryPolicy.md)
for exact defaults, bounds and outstanding matched hardware/resource acceptance.

The later December1 resident calibration supersedes only the128MiB total
resident maximum above: `ResidentGeometryBudget` now accepts1–256MiB. Explicit
Terrain shares still leave at least1MiB for BlockGrid; prepared totals remain
1–32MiB and default32/8MiB equal partitions are unchanged. Long actual convergence
with104MiB Terrain retention stopped at26/27 roots on a deterministic resident
denial, despite a complete canonical collar. Supported High calibration is now
192MiB resident split160/32MiB Terrain/BlockGrid, with unchanged32MiB preparation
split16/16. The independent converted Terrain ceiling128MiB, fine renderer32MiB
and chunk count512 do not increase. The subsequent retained-payload calibration
uses `min(256MiB,max(64MiB,TerrainResident+TerrainPrepared))`, selecting176MiB for
High after four late optional-refinement payload failures under the prior128MiB
clamp. Captured worker reservations and every ownership charge remain unchanged. This is
numerical policy calibration, not a claim of complete coverage or performance.

This is a runtime startup policy, deliberately separate from canonical density,
saved world slots and host-local player preferences. Reapply it from the normal
server bootstrap on reopen. No new world persistence encoding is introduced.

`Lighting.FogSkyEnabled` defaults false. When enabled with FogEnabled, the existing
sky pass blends FogColor over the lower hemisphere and smoothly fades it above
the horizon across FogHorizonAngle (1–45 degrees, default12). It uses the same
pre-tone-map scene color as geometry fog on the HDR path. This addresses sky/fog
color discontinuity, not missing terrain, invalid seams or simulation readiness.
No new render target/history or automatic per-LOD fog jump is introduced.

## Recovered constraints

The base is throughput Engine `3f45478c28bba79fdc38f7f1073fc0ae3b1f6c13`.
`RegionSource` already separates verified authored artifacts, procedural identity
and durable overrides from resident Field pages. Main owns its mutable overlay;
workers consume immutable bounded snapshots. The shared native spatial-demand
boundary currently exposes collision leases and authoritative movement receipts.
Visual residency cannot reuse a collision receipt as proof of coarse geometry,
or make coarse geometry sufficient for movement.

Existing `VisualDensityView` reduces a committed fine surface with an exact face
collar and a bounded immutable variant cache. It needs the fine source and does
not implement distant source acquisition. Earlier raw 2:1 MC33 pairing had
unmatched seams and lost a thin cave component. That rejected pairing is not a
production fallback. Read `devdocs/Validation/TerrainLodQualification.md` before
choosing a transition representation.

At that recovered baseline, general BlockGrid logical source storage was absent.
The current candidate implements procedural and captured authored logical sources;
see [their current ownership and bounds](../../devdocs/CurrentArchitecture/BlockGridStorage.md).
Actual distance, simplification and complete landscape acceptance remain distinct
from the existence of that source boundary.

## Proposed common ownership

Extend the existing native world spatial-demand owner with explicit visual
reasons and representation tiers. Keep representation-specific resource owners:
Terrain source/derived meshes, BlockGrid exact cells/derived regional meshes,
renderer device resources, and physics providers. Do not introduce an unrelated
game streaming service or a parallel persistence authority.

Use one native creator policy per applicable world/domain, with an opt-in mode,
maximum visual distance, near-detail guarantee, LOD/error limits and hard
preparation/resident budgets. Reuse the existing player settings runtime for
requested distance and quality. Effective values must respect creator limits,
capabilities and current admission; settings cannot request arbitrary server keys
or grant source/network authority. Preserve ordinary fully resident behavior and
avoid optional hierarchy/cache costs for worlds that do not opt in.

Logical content availability, simulation, collision, fine visuals, reduced
visuals and pending retirement remain independent states. Looking away changes
priority with hysteresis; it must not revoke another owner's required collision
or authoritative state. Keep all-direction near coverage. Visual interest needs
bounded queues, cancellation, source lifetime and revision identity, publication
dependencies and resource accounting. A view change alone never edits content.

## Authored map path to evaluate

Compare native build-time derived representations with bounded runtime derivation
from the verified authored directory. A premade source already contains geography;
it should not invoke a procedural generator to rediscover it. A creator-selected
setup/export path can prepare distant representations and their dependency
identity without overwriting the original authored map or existing saves.

Any derived cache binds source/material revision, region, representation kind,
detail tier and boundary dependencies. Cache data is presentation-only, can be
invalidated/rebuilt and must not become a second density/cell persistence format.
Persistent edits override the logical source first; distant representations must
then invalidate regionally, including their bounded neighbor dependencies.

Compare a source-backed authored map, an ordinary resident authored map, and the
actual procedural Hybrid. Show distant landmarks while the near authoritative
resident set remains bounded. For authored BlockGrid, explicitly establish whether
logical cells remain resident or a general source foundation is still required;
do not imply aggregation alone solves acquisition/retirement of exact cells.

## Representation and presentation gates

Terrain alternatives must preserve near density/collision and account for caves,
arches, overhangs and negative coordinates. A cheap height-only distant shape is
not universally valid. Transitions need actual geometric seam/coverage evidence,
not fog concealment. BlockGrid should use its own material-aware exterior and
silhouette aggregation, preserving exact cells, orientation and queries nearby.

Fog/horizon and antialiasing compose with the existing immutable render pipeline
and player settings. They are not independent residency coordinators. Match sky
and geometry treatment, avoid abrupt fog changes at tier boundaries, and keep UI
outside any world-only antialiasing filter where applicable.

## Admission and qualification questions before implementation

1. Which accepted native demand record can carry visual reasons without altering
   collision leases or resetting producer claims?
2. How can procedural distant requests and authored immutable retrieval share
   identity, budgets and cancellation while avoiding full Field/collision cost?
3. Which initial Terrain representation has supported seams and useful measured
   savings, rather than repeating the rejected raw 2:1 construction?
4. Which BlockGrid aggregation operates on immutable page snapshots and can
   invalidate only affected regions, with no per-cell GPU allocation?
5. Can costly collision mesh cooking be detached from Main without exposing
   backend objects or allowing staged bodies into live queries before install?
6. Which creator configuration belongs to schema-authored world state, and which
   requested/effective values remain host-local preferences?

Evidence must include actual authored-map and procedural foreground images,
motion, frame-time tails, edits/reopen, approach/departure, reversals, resource
accounting and original visibility reproductions. Source inspection and mesh
counts alone cannot close visual acceptance. Preserve failed or manual gates.
