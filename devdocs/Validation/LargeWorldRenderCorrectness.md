# Large-world rendering correctness candidate

Source base: Engine `3f45478c28bba79fdc38f7f1073fc0ae3b1f6c13`.
This record distinguishes source-supported defects from owner observations.
The root reported the first composed CPU publication checks passed. Its first
GPU alpha attempt failed the unchanged intermediate-blending assertion, with
executable SHA256 `6ad3ce5c41a02c26f1085d33b959dcad69aea1857d7df6cc7492eb8b4edaa821`.
The failed receipt remains under the root's `GpuFocused01` artifacts. It does not
yet distinguish product failure from fixture behavior. A diagnostic-only change
now prints instancing mode, image differences and center pixels before that same
assertion. No native execution was performed by this implementation lane.
Root qualification must retain the failure and append exact retry identities.

The second alpha diagnostic attempt also failed: instancing disabled, 432 image
bytes differed from the empty scene for both opaque and partial cases, while
opaque versus partial differed by zero bytes. Center RGB was 85/112/149 for
empty and 149/0/0 for both object cases. A focused source correction marks
FragmentMaterialValues flat across both vertex paths and the fragment input:
it carries a discrete opacity enum that is compared exactly against 1 and 2.
Interpolating that enum is invalid as a rendering contract; the unchanged GPU
test must establish whether this correction resolves the observed failure.
Neither failed attempt is retrospectively a pass.

The root's GpuFocused03 subsequently passed the unchanged alpha check in both
instancing modes (partial center RGB 123/69/99 versus opaque 149/0/0), and the
shared-cache pressure fixture passed. Its blending fixture failed readiness.
Source review found a demand cycle: fallback draws refreshed the palette only
after the typed pipeline existed, while that pipeline required a ready palette.
Five-channel preparation therefore aged out before completion. Visible fallback
draws now refresh demand before either readiness gate; hidden and retired demand
still use the existing cancellation/eviction guards. The same bounded GPU fixture
logs readiness/resource progress and retains fallback/last images on failure.
GpuFocused03's failed blend result remains open until the focused retry passes.

The root subsequently reported the focused blend retry passed rolling terrain
and cave images, each reaching typed drawing in 14 opportunities. The remaining
BlockGrid consumer gate is authored as `gargantuan_renderer_depth_tests
--blockgrid-lod --output=<dir>`. It constructs an immutable repeat-textured 4 by 2
fine tile mesh and equivalent merged quad, then checks exact native image parity
at near/far/hysteresis/disabled distances while requiring real variant draw counts
only in the selected cases. It separately uploads actual GPU mesh resources and
checks exact topology/vertex readiness fallback. Incoherent associations are
rejected by ordinary neutral validation; the test preserves that boundary rather
than adding a production fault-injection path. Resource removal must yield an
empty image, zero charged grid material resources and absent GPU cache entries.
This constructed-closure gate does not claim imported-asset or foreground-game
qualification. It remains unrun in this implementation lane.

## Fully transparent camera contribution

`RenderPublisher` multiplies a MeshPart's or Visual's parent color/alpha into
resolved primitive materials. It promotes Opaque to Transparent when the resulting
alpha is below one, but retains Masked semantics. In `opaque-material.glsl`, a
Masked primitive discards only when alpha is strictly less than AlphaCutoff;
otherwise every non-Transparent primitive's alpha becomes one. AlphaCutoff zero
is valid. Therefore parent Transparency one combined with a masked cutoff-zero
material can submit ordinary fully visible fragments. This is a concrete semantic
edge, not proof of the photographed proxy or neighboring-block root cause.

The candidate camera pass excludes objects whose extracted `Item.Color.a` is zero
before camera mesh lookup/batching, and skips Transparent primitives whose factor
alpha is zero. The shared predicate is private renderer implementation code.
The immutable projection retains the object and authored shadow flag. ShadowPass
is untouched: a transparent object can independently cast an explicitly requested
shadow under existing semantics. Collision, query flags, DataModel ownership and
source geometry are unchanged. Intermediate alpha keeps the existing blended
pipeline and disabled depth writes. Opaque/masked material alpha semantics remain
independent when the parent itself is visible.

Focused checks authored:

- RendererPublicationTests: current Part transparency transitions through opaque,
  fully transparent, intermediate, opaque and transparent; projection identity,
  authored visibility/shadows, hierarchy and collision participation remain.
- RendererDepthTests `--transparent-contribution`: actual viewport pixels compare
  an empty scene with parent-alpha-zero Opaque/Masked/Transparent states, including
  masked cutoff zero; intermediate blending differs from empty/opaque and opaque
  restoration is pixel-identical. Both ordinary and instancing-enabled paths run.

The GPU check is a focused alpha fixture, not a complete transparency quality gate.
Texture-only cutouts, character root proxies, preview edges, material replacement,
Terrain intersections and intermediate transparent sorting still require composed
visual evidence. Existing fully transparent primitive rendering already used
blending with depth writes disabled; do not retrospectively label every reported
artifact as a missing blend/depth flag.

## Missing wood face / foliage adjacency

`BlockGridPublication.cpp::Covered` reads only the same immutable BlockGrid Field's
adjacent occupancy, resolved asset opacity and shape FullFaces. It never queries
Terrain. A Terrain surface cannot directly become a covered neighboring grid cell
through this function. Terrain overlap, actual generated occupancy, wrong material,
depth or stale page publication still need an actual capture/dump. The new wood-top
report remains distinct from GW-CREATOR-017's earlier foliage scene and is unresolved.

## Material transitions and bands

`terrain/RenderStage.cpp::MakeMaterialRanges` assigns a textured bin only when all
three surface vertices have the same material slot. Mixed triangles become tint
fallback, as do bins beyond MaximumChunkMaterials (four). This establishes the
GW-CREATOR-034 capability gap. It does not establish GW-CREATOR-035's photographed
thin protrusions as material-only rather than density/topology. No persistent
density encoding or material texture payload is changed by this narrow correction.

The second source checkpoint implements an opt-in derived material path described
in [the blending ADR](../../docs/adr/TerrainMaterialBlending.md). It retains
canonical uint32 material IDs and density contents, derives stable <=3-layer
tuple weights from the extractor's vertex classifications, and uses bounded
immutable five-channel arrays. Existing material factors, normal scale, source
texture identities and triplanar projection remain meaningful. Default games
retain their current Tint/PrimitivePbr behavior. Initial palette preparation can
display the supported tint representation; that is explicitly not visual success.

Authored CPU checks cover cross-tuple shared edges at negative coordinates,
deterministic ordering, source preservation, repaint, malformed-payload atomic
denial and incremental mip equivalence. The `--blend-probe` native fixture uses
rolling/cave MC33 content, grass/soil/stone layers with all PBR maps, boundary
readbacks, repaint and superseded texture revisions. It asserts actual typed
shader draw and complete palette readiness as well as all operation/resource
ceilings. Root's final Windows build, CPU tests and Vulkan offscreen rolling/cave
readbacks passed, including actual shader use, complete arrays and resource
ceilings. Images were inspected in their constructed-fixture scope. Actual
Groundwork foreground/motion evidence remains pending. This does not establish a
fix for density/topology protrusions, wood overlap, or the photographed proxy.

Independent composition review found and corrected two candidate defects:
initial blending selection on an already-created empty RenderStage needed to
capture its palette before changing mode; and an unused ready palette could
starve later ordinary mip views in the shared cache. Stale palette reclamation
now participates in resource admission with the same current/previous-demand
protection. The focused `gargantuan_ibl_gpu_tests --palette-pressure-only` fixture
uses a valid 84-byte shared budget: it protects the recently used 20-byte palette,
then requires that stale palette to yield to an 84-byte ordinary mip chain without
another palette request. Root's native palette-pressure run passed. Root also
reproduced and fixed fallback-demand liveness before the final blend rerun.
Initial alpha/blend failures remain retained alongside the affected passing runs.
