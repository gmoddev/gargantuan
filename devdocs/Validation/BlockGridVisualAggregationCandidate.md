# Exact resident BlockGrid visual aggregation candidate

This is source and acceptance guidance, not an executed performance or image-quality receipt. The candidate extends the accepted page-local BlockGrid publication path. Existing collision grouping, logical Field storage, saved bytes, query coverage and regional authority are unchanged.

## Representation and ownership

`BlockGridPublication.cpp` reads each grid's effective `WorldRoot::GetVisualPolicy()`. A null policy, disabled policy, or `BlockGridLod=false` creates no derived geometry. The default ordinary-grid isolated-cell patch and existing asset-grid fine geometry remain the control. This does not create another demand or residency coordinator.

An enabled asset grid can retain one exact derived mesh per existing 32³ render page. `BlockGridVisualAggregation.cpp` captures a bounded 34³ page and neighbor halo from its immutable Field snapshot, then greedily combines equal exposed cube faces into deterministic coplanar rectangles. Face keys retain the definition and all 24 orientations. A rectangle covers precisely its original unit faces; air, holes and page boundaries are never bridged. A page containing partial slabs, wedges, stairs or imported meshes keeps its entire original geometry and draw order, conservatively avoiding authored coplanar overlaps. Full-face neighbor occlusion remains the existing catalog/material rule.

Every face's resolved material, tint, normal and tangent are preserved. Ordinary cell-local UV textures qualify only when all active samplers prove repeated phase: exact integer scale for Repeat; even integer scale for MirroredRepeat; no ClampToEdge or fractional-scale aggregation. The affine mapping is extended from the original oriented anchor face; quarter turns and normal-map tangent direction remain identical. World-space projection uses the same material and positions. An entire page containing uncertain opacity, cutout or transparency retains fine geometry to avoid reordering opaque ranges around alpha ranges. This intentionally limits foliage reduction.

There are at most two page preparation attempts per publication, after required BlockGrid and Terrain publication. The derived cache has a hard 32 MiB total ceiling. Each owning world's optional visual budget is divided equally between Terrain visual and BlockGrid derived caches: this layer admits at most half of `ResidentGeometryBudget` and half of `PreparedGeometryBudget` (default 16 MiB retained and 4 MiB prepared). The Terrain layer must enforce the matching other half. No allocator or residency coordinator is added. These bounds account for derived mesh payloads, material ranges and association records; exact canonical/fine geometry, logical density/cell storage and physical collision storage are excluded. Temporary page/halo/mask/output allocations are bounded by page dimensions and the available candidate bytes; they are not retained per-cell state.

Both fine and derived resources can be retained simultaneously; selected triangle reduction alone is not a memory-saving claim. Full resync publishes required fine geometry first and drops optional derived resources if their closure cannot fit. Enable/disable does not rebuild fine meshes. Dirty leaves invalidate their own page and necessary boundary neighbors through the existing publication path; unrelated derived pages remain immutable. Changed definitions invalidate the affected grid's pages. Hide, asset-to-ordinary transition, owner removal and teardown retire both representations. Optional failed, unsupported or non-improving candidates keep fine geometry and are not retried every camera tick; source changes or re-enabling permit a fresh attempt.

`RenderGeometryVariant` is a nullable immutable publication association, bounded to two entries. It names the exact mesh domain/identity, topology and vertex revisions, material ranges and positive ordered enter/exit hysteresis distances. Projection validates the resource and texture closure, range bounds and revision identity before mutation, including retained references. Embedded GUI viewport scenes currently reject variant associations explicitly; their existing fine path remains supported. The compatibility snapshot also remains a fine-geometry control.

`RenderGeometrySelection.hpp` is a pure selector with caller-owned, bounded view state. Its key includes full object generation, fine page mesh generation, immutable variant identity and view lifetime. It returns a distant variant only if the renderer's ready predicate proves exact GPU identity and topology/vertex revisions. Missing uploads select fine geometry. The renderer must retire state with its view/page inventory and use the fine source for shadows unless a separate shadow-quality policy is explicitly provided. The selector does not access a Field, DataModel, physics or persistence.

## Expected opportunities and explicit limits

Analytically, a uniformly compatible exposed 32³ cube goes from 6,144 unit quads to six rectangles, and a 32×1×32 slab from 2,176 quads to six. These are constructed opportunities, not measured Groundwork results. Isolated cubes, varied definitions/orientations, cutout foliage, nonperiodic textures or fragmented construction can show no reduction. Page material draw counts may remain unchanged because cells were already aggregated into page meshes. CPU preparation, optional uploads and retained second meshes can outweigh selected geometry savings; actual before/after results are mandatory.

This works from currently resident logical Fields, including large premade maps. There is no source-backed nonresident BlockGrid dataset or coordinated Terrain/scenery retirement contract introduced here. Existing authenticated regional replication is not such a source. Groundwork still owns bounded scenery feature ownership and retirement.

## Focused acceptance

- `gargantuan_blockgrid_visual_aggregation`: exact unit-face set/material/orientation coverage, solid reduction, budget rejection, holes, signed boundaries and boundary edits, partial shapes across all rotations, repeat/mirror/clamp/fractional UV eligibility, alpha fallback, selection hysteresis/readiness/view reset and atomic projection validation.
- `gargantuan_blockgrid_binding`: existing private page locality/full-resync/definition/alpha tests, plus an actual pinned-material fine/derived closure, unchanged canonical Field bytes and revision, retained fine identity, full-resync closure and disabled-cache retirement.
- `gargantuan_blockgrid_render_edit`: unchanged ordinary isolated-cell patch behavior. Relevant Field, query/collision and renderer publication regressions carry forward only where production identity and scope permit.
- Composed renderer/GPU work remains required: actual exact revision-aware selection, camera near/far/reversal motion, texture rotation and scale, normal maps, partial shapes, thin features, holes, alpha adjacency, source shadows, denied optional upload and teardown. No shimmering or antialiasing benefit is claimed by this mesher.
- Measure matched real Groundwork and authored-map configurations: selected and total retained triangles/bytes, preparation CPU, upload bytes/cost, material ranges/draws, frame interruption and ordinary disabled-path overhead. Keep failed/incomplete foreground infrastructure results distinct from product failures.

The source-only lane performed no native jobs. Parent qualification subsequently
passed exact aggregation/binding/render-edit CPU tests and an offscreen Vulkan
consumer fixture. A constructed4×2 repeat-textured tiled fine mesh and its exact
merged quad produce byte-identical native images while actual variant draw counts
verify near/far/hysteresis/return-near/disabled behavior. GPU-backed revision
guards, rejected association preservation and cleanup also pass. This establishes
consumer correctness for that closure; actual imported forests, settlements,
T-junction motion quality and foreground performance remain separate gates.
