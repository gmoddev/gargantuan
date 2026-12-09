---
status: current-qualified-scope
owner: rendering
last_verified: 2026-12-04
related_code:
  - include/gargantuan/render/RenderVisibility.hpp
  - include/gargantuan/render/RenderProjection.hpp
  - src/render/RenderProjection.cpp
  - src/render/passes/OpaquePass.cpp
related_adrs: []
---

# Foundation 7 ordinary visibility

The [Foundation 7B continuation](RenderingFoundation7B.md) adds a conservative
fixed-anchor translation witness to the existing fat bounds. It avoids eligible
full bounds calculations while preserving this oracle, ordering and fallback
contract. Original Foundation 7 measurements below retain their original scope.

This implementation starts at `fed23190a6adb4eb03aade5429d6597ea68c7de6`.
CPU oracle/lifecycle controls, native exact-pixel controls, sanitizer checks,
composed authored stills and actual Engine measurements passed within the
[recorded Foundation 7 scope](../Validation/RenderingFoundation7Qualification.md).
Sparse static workloads benefit, while fully dynamic and all-visible workloads
can regress. No universal crossover is established. The default remains **Linear**.

## Choice and ownership

The candidate is a renderer-owned dynamic AABB tree over ordinary projected
objects. It retains the existing float local-box frustum test as the final
camera oracle. The index stores full ObjectId generations, conservative world
bounds, mesh identity and a legacy traversal ordinal. It never reads Instances,
canonical SpatialDomain state, Terrain providers, file paths or GPU permits.

The existing runtime SpatialRegionIndex was evaluated: its bounded region/
sphere query surface is useful for semantic interest, but converting a long
frustum to a huge region volume, membership duplication and large-object limits
are undesirable for this particular broad phase. It is not borrowed across an
authority boundary. A uniform/loose grid is inexpensive for regular populations
but requires a scale policy and large-object/empty-region handling. A static
BVH/four-way hierarchy has cheap reads but rebuild/refit and ordered-output
costs; the retained Foundation 5 experiment already rejected its mixed/dynamic
result. This tree instead supports insertion/removal and local rotations/refit,
without a new worker runtime or a full reconstruction on each transform delta.

Nodes use double world bounds and integer links in a reusable vector; leaf and
parent slots are reused. Modest fat bounds avoid reinsertion for sufficiently
small moves. This trades additional candidates and memory for less maintenance.
The final camera oracle still rejects those extra candidates, so fatness is not
a visual distance/LOD policy. Fully visible, dense-overlap, highly dynamic and
unknown-bound workloads can lose; Linear remains a same-binary control.

## Query contract and ordering

`RenderProjection::QueryVisibility(Planes, Query, Mode)` returns **true** only
when Query.Candidates is a conservative indexed inventory. **False requires the
old linear path; it never means that nothing is visible.** Modes are Linear,
Automatic and Indexed. Automatic currently has a provisional 1,024-object lazy
threshold; this is an implementation control, not a measured universal
crossover. Indexed forces small-scene qualification. More than 262,144 ordinary
objects falls back linearly instead of partially indexing a publication.

Each candidate copies a RenderProjectedTraversal plus its original ordinal.
Tree order never becomes draw order: surviving candidates are sorted by the
actual legacy unordered_map enumeration ordinal. Consumers use that ordinal
for InstanceActions, not the position in the reduced candidate vector. The
opaque pass prepares one inventory per view draw and reuses it for optional
depth and main recording. Instance admission consumes the same ordinals.

Creations/removals preserve the Foundation 6 reserve policy. Because a reserve
can reorder an unordered_map, structural publications refresh the ordinal
inventory in O(N). The spatial tree itself is incrementally inserted/removed;
this O(N) ordering requirement is an explicit remaining structural-churn cost.
Transform/value-only updates do not rescan the inventory. Mesh-bound changes
visit only a retained reverse map of the ordinary users of that mesh; skin pose
changes update only their object. Full resync, Clear and snapshot replacement
retire old index identity. Copy/move operations copy or move only owned neutral
values and immutable payloads; compact pointer records, spatial preparation and
validation scratch rebuild against the destination owner. Moved-from owners
are cleared. Displayed-frame/picking witnesses do not borrow the source map.

Queries have their own result vectors. Their copied pointer records are valid
until the projection is mutated; they are not asynchronous command ownership.
Queries remain serial on the current owner: lazy preparation and reusable tree
scratch are not a parallel read API. Independent worker preparation would need
an explicit frozen-index/per-query-scratch contract before sharing this object.
No publication, wire protocol, display/picking fence or device retirement
contract changes. Allocation/capacity/index consistency failure clears derived
preparation and selects linear discovery. A failed projection mutation also
invalidates derived visibility before a subsequent query can use stale leaves.

## Conservative numerical scope

GetRenderClipPlanes and OutsideRenderView preserve the previous camera kernel's
float expression order, RH_ZO near plane, finite fallthrough and 1e-5 margin.
Only the broad phase uses double bounds/planes. Known metadata requires finite
affine transforms and finite ordered local bounds, each component within 1e6.
Unsupported/nonaffine/extreme/unavailable bounds are always candidates. GPU
palette rigs are always candidates because the static bind box is not a valid
deformed bound. CPU fallback poses follow their current posed mesh as before.

World boxes pad absolute transform/local-coordinate products by 1e-4, retaining
the error allowance even when large products cancel near zero. A broad support
test adds 1e-4 times plane/support magnitude. Nonfinite planes and coefficient
magnitudes above 1e20 are not allowed to reject: otherwise double broad math
could reject an object for which the existing float oracle overflows and falls
through conservatively. These intentionally loose guards can reduce benefit at
large coordinates; they cannot justify shrinking the actual local oracle.

An additional RenderBroadClipPlanes overload accepts six double planes so a
future independently constructed light frustum does not round a large world
offset back through float. Camera visibility is never shadow visibility.
Shadow consumers must retain their exact MayAffect oracle, relative-origin
roundoff and 4/resolution guard. They are not enabled by this camera candidate.
Terrain and BlockGrid remain separate publication/selection loops and are not
registered in this ordinary index. Their generation/residency work is untouched.

All ordinary entries are spatially retained, including invisible and
camera-alpha-zero entries. Camera-active flags only reconcile counters; they
never remove a possible independent shadow caster from the generic inventory.

## Instrumentation and interpretation

SDLRendererMetrics.Visibility records used mode, indexed/active objects,
known/unknown bounds, nodes visited, broad plane tests, conservative candidates,
main ordinary selected objects, actual local oracle tests, and broad rejects.
CameraCulledObjects adds only active broad rejects; hidden records do not become
camera-cull credit. Local tests include ordinary instance preparation and
optional depth/main tests actually executed. Cached instance classifications
can therefore reduce local tests without changing selection.

Insertions/removals/updates/reinsertions/retained-fat-bounds are cumulative
per-owner counts. LastMaintenanceNanoseconds is the preceding publication's
incremental work, QueryNanoseconds covers discovery/sort/result materialization,
and BuildNanoseconds is initial index construction or structural ordinal refresh
during that query. These are host clocks, not GPU timing, and nested phases must
not be summed twice. Cold compact-mirror construction is also part of the
existing projection path and must be included in end-to-end preparation.

VectorCapacityBytes reports actual retained vector payload capacities, including
node storage, reverse query IDs and query result capacity. HashPayloadEstimateBytes
is a logical map/set value-plus-bucket estimate; embedded/shared buckets, node
links, allocator layout/padding and implementation-specific bucket storage are
not actual allocation measurements. CapacityBytes is their combined estimate,
not process memory, peak allocation or driver VRAM. Switching to Linear does not
report retained index/query storage as released.
Reverse-map accounting is cached and refreshed only when membership changes;
resource reporting does not add an O(N) scan to each sparse query.

## Qualification controls

- `gargantuan_renderer_visibility_index_tests`: bounded CPU lifecycle, rotations,
  negative/nonuniform scales, unknown/nonaffine/large-coordinate/overflow bounds,
  insertion/removal/generation replacement and multiple-view exact oracle-order
  controls. `--scaling` emits construction/update/query/oracle host times and
  operation/capacity counts for 100/1K/10K/50K/100K, visible fractions
  100/50/10/1/0%, fixed100 visible work, sparse/dense/clustered/overlap layouts and
  zero/1%/100% small versus reinserting motion. Oracle time includes constructing
  its selected-ID output, not just raw plane arithmetic. Verification is outside
  measured construction and query scopes.
- `gargantuan_renderer_visibility_index_tests --crossover --count=10000
  --layout=sparse --visible=fixed100`: same-candidate full transformed bounds
  versus anchored translation at 0/1/5/10/25/50/100% changed and 0.01/1-unit
  steps. Counts 1K/10K/50K/100K, four layouts and visible controls
  0/1/10/50/100% or fixed100 are selectable. Each population mutates sequentially
  across rates/motion; internal policy order is fixed. The full-helper policy
  includes the new storage and is neither original F7 nor actual Engine Linear.
  Build/update/query/oracle clocks, operation deltas, capacity and order hashes
  are separate component evidence. ASan runs are memory-safety controls, not
  optimized timing or leak qualification.
- `gargantuan_renderer_publication_tests`: exact selected legacy-order parity
  after ordinary updates, shared mesh-bound fanout, removal/replacement/resync,
  cold value-copy/move ownership, raw hidden/alpha-zero retention, GPU-palette
  unknown-bound/pose-removal transitions, and small Automatic fallback.
- `gargantuan_editor_viewport_smoke --indexed-visibility`: forced indexed versus
  ordinary native exact pixels, with index-use and rebuild assertions across
  coplanar/BLEND, empty/value/motion/create/remove/generation/resync phases.
- `gargantuan_renderer_benchmark --incremental --backend=sdl
  --scenario=culled --count=50000 --culled-percent=99 --changed-percent=1
  --sdl-visibility=indexed --sdl-profile=on --samples=<fresh.csv>`:
  same-binary Linear/Automatic/Indexed controls. Culled fractions 0/50/90/99/100
  preserve the old 50% alternating arrangement; changed fractions 0/1/100 retain
  each object's initial front/behind position. Per-frame CSV includes discovery,
  maintenance, candidate/selected, local tests, failures and capacity. Summary
  visibility fields explicitly report the last sample, not a GPU-time mean.

The retained evidence distinguishes component/oracle tests from actual Engine
fixtures and five authored GASP projects. Actual 100K fixture creation was
cleanly rejected by the existing DataModel cap; it supplies no renderer timing.
Meaningful benefit includes index construction amortization, maintenance, legacy
order refresh, preparation and actual submission. Fully changing 50K objects
regressed despite zero tree reinsertion in that bounded-motion fixture; updating
retained fat bounds still costs CPU time. Structural refresh remains O(N).
Default promotion requires measured crossover evidence beyond node-visit savings.
