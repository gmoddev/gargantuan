---
status: implemented candidate; focused native CPU and GPU qualification passed
owner: large-world-rendering campaign
---

# Derived Terrain material blending

## Explicit far-surface layers — implementation candidate

The owner-authorized ExteriorHeightSurface foundation uses a separately declared
SurfaceLayersV1 material model. A closed derived-field discriminator now keeps
the default VolumeV1 27-tap field separate from an explicit35×1×35 XZ top-ID halo.
The latter reconstructs nine horizontal B-spline taps, ignores local height for
ID addressing and retains the same five PBR channels/palette. It does not claim
equivalence to arbitrary volumetric strata or allow a vertex-color substitute.
See the [layout, ownership fences and authored focused controls](../../devdocs/Validation/SurfaceLayersMaterialField.md).
This candidate enables no height source or native mixed-boundary seam by itself.

## Lossless shared derived material halos — implementation candidate

Hierarchy extraction previously retained35³uint32material IDs (171,500payload
bytes) per nonempty mesh. Clipping, seam and reconstructed mesh copies duplicated
that vector. This is real retained allocation, not merely diagnostic overcount.
The measured capacity failure also includes geometry and source/coverage owners;
the field is a demonstrated contributor, not proof of the sole bottleneck.

Derived hierarchy meshes may now replace that vector with a shared immutable
material field. At most256distinct exact IDs, including canonical air0, use an
exact ID palette and byte indices. Larger identity sets retain and share the
original32bit allocation without truncation. Default35³payload falls to42,875
index bytes plus bounded palette/wrapper overhead. Canonical mutable extraction
remains unchanged. Mesh copies share this owner; repaint prepares a replacement
field before mutating the new snapshot, preserving prior publications.

Blend conversion resolves original IDs through either representation into the
same mesh-owned GPU byte field and existing64-layer PBR palette. GPU identity,
field texture ownership, painting/density/persistence semantics and admission
ceilings do not change. Field bytes remain charged; hierarchy accounting must
deduplicate shared storage independently from distinct mesh owners. No claim
that CPU sharing also shares per-mesh GPU textures or proves a capacity pass.

Focused controls compare exact decoded IDs, converted GPU bytes/indices and byte
denial, immutable repaint, copy ownership, invalid-input preservation, actual
35³footprint reduction and exact greater-than256-ID fallback. Native hierarchy
replay remains necessary to establish its practical refinement benefit.

## Exact field shader cost reduction — scoped native result

The first continuous field shader executes64zero writes,27quadratic kernel
evaluations and palette metadata access even for materials absent from a pixel.
The optimized candidate first verifies the complete27tap neighborhood before
using the exact homogeneous result (one layer, weight one). Mixed neighborhoods
retain every valid tap and all64possible IDs: three weights per axis are computed
once using the equivalent separable quadratic basis. A two-word active mask
initializes histogram entries on first use, avoiding64dynamic zero writes.
Inactive entries are rejected before loading material metadata or histogram data.

Layer iteration remains draw-uniform and ascending, preserving texture projection
scale coherence for implicit derivatives and the previous PBR accumulation order.
There is no top-three approximation, field/painting/halo format change, channel
removal or density change. Legacy tuple reconstruction retains its original
three weights and layer selection. CPU reference controls compare normalized
old/new kernel algebra over mixed/air/homogeneous patterns and all64IDs.

`QueuedBlendAfter05` passes the native rolling/cave five-channel PBR array,
negative-boundary, halo repaint and superseded texture-revision assertions.
The full-game96m near-only `FrameProbe04`→`FrameProbe05` pair preserves the
continuous material workload. CPU-observed submission p95 is11.395→10.166ms;
fence/readback elapsed p95 is39.653→11.682ms; extraction p95 is1.618→1.354ms;
EngineStep p95 is10.560→10.041ms. The first field shader's regression remains
retained. Fence/readback includes completion/transfer and observer overhead;
neither it nor CPU submission is GPU execution timestamp data, and overlapping
phases must not be summed as an exclusive critical path. This single matched
pair does not establish universal device performance or smooth foreground play.
Earlier tuple/fallback workloads do not provide equivalent continuous quality.

All64IDs have CPU reconstruction controls; the focused GPU probe uses three
materials and actual Groundwork uses eight. Do not label those captures a full
64-layer GPU/art matrix. Mixed coarse/fine LOD material appearance, temporal
transition quality and installed physical input/motion remain outside these
focused results. No broad rerun is implied by those explicit scope limits.

## Detached renderer-neutral preparation — December 1, 2026

The measured source-backed Main conversion is now eligible for the existing
`PublicationPreparation` worker phase, alongside detached collision preparation.
Main reserves a token with pinned immutable SurfaceMesh, grid and palette owners.
The worker derives blend vertices, tuples and categorical byte volumes; it does
not access the DataModel, providers, live render projection or GPU. Main validates
completed owner/grid/palette/source identity, assigns generational mesh identity,
checks current aggregate admission, and performs the existing atomic install.
An immutable result is shared into the publication rather than copied again.

This path uses only the existing16MiB per-cohort geometry slack after canonical
surface/halo/collision vectors, known copied physics inputs and a conservative
conversion scratch allowance. No source snapshot is copied or separately owned;
the ordinary pending edit already pins those dependencies. At most the existing
four outstanding edit owners may retain conversion tokens. Physics backend
opaque allocation remains charged by its existing provider permit. Source paint
uses the same preparation phase even when no new collision cook is needed.

If a historically renderable cohort has insufficient slack, the worker releases
any converted outputs and explicitly retains the synchronous conversion path.
This preserves prior admission behavior without increasing a ceiling or holding
unaccounted worker results. Cancellation/failed/stale work cannot install and
retains ownership until the last worker reference retires. The trace distinguishes
`DetachedRenderPreparation` and `DetachedRenderBudgetFallback`; a fallback is not
a claimed performance improvement. Default non-source/ordinary paths retain their
existing behavior. Optional source visual-tile conversion is separately owned.

Focused worker equivalence, unfinished/stale source/grid/provider, cancellation,
permit retirement and bounded fallback fixtures are authored for the root native
matrix. Performance improvement is unqualified until a matched textured-runtime
trace shows the Main cost actually moved and overall tails remain acceptable.

## Continuous categorical reconstruction — December 1, 2026

The supervisor authorizes implementing the remaining material-boundary defect.
Merely changing one-hot **vertex** weights cannot reconstruct a useful smooth
boundary when MC33 vertices lie on integer X/Z lattice edges. The candidate now
captures an optional immutable material halo at extraction, only for opted-in
blended Terrain. Sample IDs, density, geometry, persistent formats, queries and
collision remain canonical and unchanged. Paint refresh replaces this derived
halo even when none of the contour vertices changed their selected material.

`RenderTerrainBlend` may carry an X-fast byte field of exact palette slots, with
255 reserved for air, explicit extent and spacing. All non-air IDs must resolve;
no nearest-ID substitution, dominant-three truncation or sampled-material loss
is allowed. The existing 64-layer palette remains the bound. Captured CPU fields
are charged to existing edit/resident geometry ceilings; converted byte fields
are charged to mesh and publication admission. No ceiling is raised.

The SDL mesh owns one R8_UNORM 3D texture and nearest sampler, submits it with the
ordinary immutable mesh upload, and retires both with the mesh on removal/full
resync/teardown. It is not another cache or DataModel resource owner. Default
32-cell meshes have35³ bytes of GPU material data; CPU captured IDs use uint32.
Legacy blend payloads use a one-texel air binding and their existing tuple weights.
The shader layout uses14 samplers, retaining the existing five PBR array channels
and moving Terrain-only storage-buffer binding indices consistently. The field
draw uses one range and a bounded64-layer uniform table; ordinary opaque paths
are unchanged.

At each Terrain fragment, quadratic cardinal B-spline weights reconstruct the
27 nearest lattice labels over a1.5-spacing support radius. Air contributes no
material, and non-air contributions normalize before existing five-channel PBR
evaluation. The inverse copied object transform maps the fragment into the exact
field lattice, including rotated spatial domains. Reconstruction depends on
source samples and fragment position, not triangle winding, tessellation or
the third material in a neighboring tuple. Painting remains an exact categorical
operation; its derived appearance has this explicitly bounded transition width.
This visual footprint is not an alteration of brush authority or durable samples.

The actual owner-seed comparison is retained in the campaign's
`Evidence/Completion/Remote/VisualFollowup/CompletionOwner871904-Before01` and
`CompletionOwner871904-Blended01`: identical LOD-off geometry and poses at
(-137.24507,29.744005,-96.67523), with distant logical scenery disabled for the
comparison. The new top/oblique/low captures correct the reproduced jagged
categorical path boundary. Before uses frozen `ContinuationNative05`; after
uses `CompletionNative01`, Editor SHA256
`1d841f18ffb8a8855697c73c9c7eaa4220cb56548a5e9df756eab5b3d5a796b9`,
source archive SHA256
`f1f671786492cc9d6c5cf48427ae5358f49b0bb867a57878438de30f1a6222d3`.
Later shader optimization evidence has its own runtime/receipt identity; these
screenshots must not be silently relabelled as the later executable.

This establishes the reproduced material mechanism, not universal correction
of historical geometric protrusions, every building foundation or mixed coarse/
fine material appearance. The rolling/cave and repaint probes cover their exact
fixtures. Wider reconstruction remains a quality/performance tradeoff; no kernel
or residency budget increase is implicit authority. Computer Use remains off,
so installed foreground motion/art acceptance remains pending.

## Queued-publication demand correction — November 30, 2026

Actual managed Hybrid produced typed eight-layer CPU meshes while completing
zero palettes and issuing zero typed GPU draws. The queued-publication regression
reproduces this with three ApplyPublication calls before every Capture: the old
cache remains at zero typed draws for all96opportunities. Existing one-publication
fixtures did not exercise that cadence.

Material epochs advance on publication application. Draw-only demand renewal
therefore allowed still-owned palette work to age out between draws. SDL's normal
renderer and EditorViewport now renew Terrain palette demand from visible held
meshes in their existing immutable projection before texture preparation. Hidden
or removed draws stop renewing demand, even if a mesh resource remains cached.
No second owner table,
new cache budget, synchronous wait or weakened stale-result rule is introduced.
Mesh removal/full resync naturally withdraw that ownership. The same bounded
publication/mip/upload ceilings remain active. The queued rolling/cave GPU probe
now reaches complete arrays and typed draws at opportunity4, including repaint
and superseded texture revisions. Final full-game walking/flight/edited-return
and fresh-host reopen also complete one or two eight-layer palettes, with typed
draw counts greater than zero and zero unsupported palettes. See the
[continuation evidence](../../devdocs/Validation/GroundworkRenderingContinuation.md).
Earlier managed captures labelled blended used the configured policy while GPU
arrays remained unready; they are fallback images, not blended-quality proof.

## Dense lookup follow-up — November 30, 2026

The follow-up replaces per-tuple hash nodes with two dense source-index tables
and bounded tuple tags. Sorted tuple iteration and source-corner emission are
unchanged. No density, material classification, weight, topology or saved format
changes. Focused Terrain render/surface checks pass. A matched current-controller
Hybrid96m pair measures mesh/material p957.405→3.449ms and publication
7.715→4.047ms; hosted callback p9949.672→44.630ms. Peak private bytes rise
581,312,512→714,285,056; travel speed does not improve. One CPU/hosted pair is not
GPU timing, a causal memory attribution or a hitch-free gameplay claim.

Seed string871904 reproduces the owner's path wedges with LOD disabled. They
remain without material blending and disappear under a single material. The
generator stores categorical IDs on its1m lattice; each contour vertex selects
an ID, and derived blending interpolates those one-hot values over triangles.
This implementation cannot recover the original analytic road distance from
those IDs. The shader's linear weights are not a topology correction. The
observed jagged material boundary remained open at that historical checkpoint.
The continuous categorical reconstruction above now corrects that exact case
without a speculative extractor change or incompatible generator update;
broader surface-artifact claims remain separate.

## Conversion bookkeeping follow-up — November 30, 2026

Per-group unique counting and source-index lookup use reserved hash containers
instead of ordered maps. Source-corner order still determines emitted vertices
and indices; tuple groups retain ordered iteration. Hash iteration never selects
geometry or material order. Exact weights, source samples, topology, output byte
admission and bad-allocation failure handling remain unchanged. This reduces
Main conversion CPU, without moving publication authority or dropping blending.
Focused Terrain render regressions pass. A single matched full-Hybrid 96m walking
pair measured mesh/material p95 13.45→7.67ms and publication13.36→7.92ms, but peak
process memory589→652MB. CPU/hosted callback observations do not establish GPU
duration or hitch-free foreground play; retained allocation and scene timing may
contribute to the process-memory difference and are not independently attributed.

## Scoped execution result

Focused Windows CPU derivation, payload, repaint, initial empty-stage palette and
shared-budget tests pass. Vulkan readbacks on the worker GTX1650SUPER exercise
rolling Terrain and a cave across a negative/zero region boundary with all five
PBR maps, complete fallback-to-array activation, repaint and superseded texture
revision handling. The strict fixture reaches typed draws by preparation
opportunity14, with1,310,700 derived palette bytes for three128px materials.
Budgets and unsupported/fallback diagnostics remain enforced.

The first GPU attempt failed because fallback draws did not renew palette demand,
so preparation canceled before readiness. Its failed receipt is retained; the
corrected focused retry passes the unchanged typed-path assertion. Separate
small-budget GPU pressure tests prove stale palette reclamation while protecting
current/previous demand. These are constructed native fixtures, not foreground
motion/temporal-quality acceptance or a general visual-art approval.

The initial blend representation retains32-bit derived indices, unlike eligible
ordinary PrimitivePbr chunks that compact to16-bit. Derived conversion increases
Main preparation cost and memory in the actual Hybrid comparison. Detached
collision cooking lowers publication tails overall, but does not eliminate this
remaining material/mesh preparation cost. No hitch-free claim is made.

## Scope and evidence

The current RenderStage uses texture mapping only when a triangle's three
surface vertices select one palette ID; mixed triangles use tint fallback. Four
textured bins per chunk impose a separate fallback. Triplanar axis projection
does not blend different materials. This explains a capability gap, not every
reported band/protrusion or missing neighboring block face.

The campaign owner authorizes native blending and retains the existing logical
source and single-ID density encoding. The root visual policy proposes
`WorldRoot:ConfigureVisuals({MaterialBlending=true,...})`; it is opt-in and false
by default. This ADR does not independently introduce another public settings
service, source provider or magic Workspace attribute.

## Candidate contract

Canonical density samples, persistent manifests, source revisions and SurfaceMesh
material IDs remain unchanged. Blending is a derived visual representation.
Group each triangle by its sorted tuple of at most three corner material IDs.
Within a tuple, each original corner receives the matching one-hot material
weight. Adjacent triangles share the same endpoint weights on a common edge,
even when their third material differs. World-space triplanar coordinates remain
stable. The representation groups compatible tuples and shares vertices within
each tuple; it duplicates vertices across incompatible tuples only.

Use a typed optional Terrain-blend mesh payload, not unmarked color reinterpretation.
The specifically selected Terrain-blend shader reads TextureCoordinate.xy as two
barycentric material weights, reconstructing the third. Terrain uses world-space
texture coordinates, so its unused authored UV channel can carry these weights.
RenderVertex stride and ordinary Tint semantics remain unchanged. Ordinary meshes
do not allocate a blend payload or initialize optional shader/array resources.
The canonical LOD producer retains material IDs and regenerates blend payloads;
it must not simplify post-encoding weights as authored texture UVs.

The immutable mesh sidecar binds sorted validated palette entries and draw ranges
with three palette indices. A range has a complete ordered index interval; indices
cannot address beyond the palette or geometry. Unused tuple slots have zero
weight and a defined valid index. Palette entries carry exact resolved material
factors, scales, map identities and revisions, with no Instance/AssetService/GPU
pointer. The existing renderer projection validates this optional payload before
admission. Shadows continue to consume opaque Terrain geometry independently.

## Renderer resources and quality boundaries

The SDL backend derives up to five 2D-array textures (base color, normal,
metallic-roughness, emissive and occlusion) from the immutable resolved palette.
This retains the current material sampler count instead of multiplying five
samplers by three materials in addition to IBL/probe/shadow resources. Color maps
use native sRGB array views and correctly generated mip chains; normal/data maps
use linear views. The shader samples each participating material's world-space
scale, combines base color/metallic/roughness/occlusion/emissive by normalized
weights, and normalizes the weighted world-space material normal before lighting.
The original material factors and normal scales remain active.

Initial support requires same dimensions, pixel format and compatible sampler
state for all nonconstant images within a map channel. Different channels may
have different extents. Absent maps use mathematically constant defaults and
per-layer presence flags. No arbitrary nonconstant image is resized or filtered
into a different authored profile. Unsupported arrays/sRGB, incompatible material
configurations and capacity denials produce explicit diagnostics and retain the
previous supported representation; they do not claim successful texture blending.
Source inspection of the actual Hybrid-Throughput TerrainSurfaces.gltf found nine
materials and 63 embedded PNG images, all 128 by 128, with one repeat sampler
(nearest magnification and nearest-mipmap-nearest minification). This establishes
source compatibility; device support and visual quality still require the GPU gate.

Limits must be validated before allocation: at most the existing 64 palette
bindings, three materials per tuple, admitted vertex/index/range bytes under the
existing per-mesh/render budgets, and bounded palette cache count/queued work.
All derived array bytes, mip chains and upload staging must be charged to the
existing material residency budgets, not a new unbounded cache. Array preparation
must preserve immutable texture owners and revision identities. In-flight stale
or canceled work cannot bind to replacement source/texture lifetimes. The complete
five-channel set becomes drawable together; partial resource preparation is not
a ready representation. Initial constants are 256 tuple ranges per mesh, four
cached palettes, 32 MiB per palette, and the existing 128 MiB aggregate derived
texture and 128 MiB retained-source budgets. Immutable in-flight source owners are
charged conservatively to the source ledger. Candidate CPU mip chains share a
16 MiB aggregate ceiling with ordinary optional material views.

The opt-in RenderFrameState.BoundedVisualPreparation marker selects one shared
budget per renderer opportunity: 2 MiB of optional uploads, two resource
preparations and 32,768 output mip texels. Material arrays and ordinary derived
views consume the same budget; the private SDLFrameContext exposes it to future
optional visual mesh consumers. Large mip chains advance in ordered ranges and
rectangular GPU tiles, so work exceeding one opportunity progresses without
starvation or a single full-chain build. This is an operation ceiling, not a
measured millisecond bound. Mandatory base/UI textures and authoritative near
mesh publications keep their existing complete-publication semantics. The
default-false compatibility path retains its existing 32 MiB/32-view limits.

The previous complete palette stays active through texture revision preparation;
stale work is discarded and no new channel set binds before successful command
submission. First admission or unsupported configurations retain the existing
factor/tint representation with explicit diagnostics. This fallback does not
satisfy the textured-blending gate. World policy selects the mode when Terrain
Runtime is constructed; effective policy changes after materialization require
the supervisor's coordinated policy boundary, not an in-place mixed snapshot.

## Source, edits and seams

Blending never updates Field values, logical source contracts, durable overrides,
physics or queries. Existing immutable halo dependencies determine source geometry
and vertex IDs. Material repaint invalidates the necessary derived visual pages,
including neighboring halo consumers, without changing collision solely because
visual weights change. Source replacement/lifetime teardown cancels preparation.
Palette/texture revisions invalidate only corresponding derived resources.

The initial scheme interpolates existing vertex classifications; it does not add
authored multi-ID density weights, a broad biome convolution or independent
surface smoothing. Distant LOD must preserve its own canonical boundary/material
contract and regenerate these weights. Fog is not a seam correction.

## Alternatives

- Keep tint fallback: inexpensive and compatible, but does not satisfy textured
  material transitions; preserve it as an explicit bounded fallback only.
- Add authored density blend weights now: requires storage, replication, source
  compatibility and creator semantics beyond the demonstrated derived need.
- Multiply ordinary material sampler bindings: conflicts with the existing
  combined material/IBL/probe/shadow binding footprint and portable limits.
- Expand every ordinary RenderVertex: imposes cost on unrelated fully resident
  games. The optional typed sidecar plus Terrain-specific UV interpretation avoids it.
- Resample every creator texture into one fixed array: silently changes quality
  and sampling semantics. Not accepted without a separate explicit authoring policy.

## Qualification required

CPU tests must cover tuple/range validation, byte denial, deterministic ordering,
negative coordinates, matching adjacent chunk edges, palette replacement, repaint
and stale/canceled work. GPU images and motion must show actual textured grass,
soil and stone blends on slopes, cliffs/caves, edited pages and boundaries; normals,
roughness and material factors must remain meaningful. Record array/mip/staging
bytes, extra geometry, draw counts, shader cost and frame tails. Geometry counts
alone do not establish visual quality or temporal stability.

Candidate focused checks are RendererMaterialMipTests (whole-chain versus
incremental filtering), TerrainRenderTests (canonical negative-edge weights,
repaint and projection validation), and TerrainRenderTests --blend-probe <dir>
(actual native MC33 slope/cave images, all five PBR maps, complete array readiness,
repaint and superseded texture revisions). These checks are authored and unrun
in this lane; the root campaign owns exact native source and executable receipts.

Primary API references checked November 30, 2026:

- [SDL texture types](https://wiki.libsdl.org/SDL3/SDL_GPUTextureType) and
  [texture creation](https://wiki.libsdl.org/SDL3/SDL_GPUTextureCreateInfo) expose
  array layers; they do not qualify Gargantuan's integration or device budgets.
- [SDL shader creation](https://wiki.libsdl.org/SDL3/SDL_CreateGPUShader) defines
  sampler binding order and resource counts, which the specialized shader must obey.
- [GLSL 4.60 specification](https://registry.khronos.org/OpenGL/specs/gl/GLSLangSpec.4.60.pdf)
  distinguishes interpolated weights from flat per-primitive values. IDs remain
  constant per draw range, never numerically interpolated as material identities.

## Bounded exterior material-region extension (2026-12-02)

The explicit `SurfaceLayersTransitionV1` derived mode retains up to four exact
neighbor material-field views in one bounded categorical atlas. Finite native
core regions propagate to every affected height tile, including diagonals.
An ordered continuous cascade blends normalized Surface9 fields (coarsest last)
then Volume27 before the existing five-channel PBR evaluation. Default VolumeV1
and private GVM1 remain unchanged. Full positive support, source/material/override
revisions, propagated higher-priority layouts and coherent canonical overlaps
remain native cohort witnesses; unknown closure retains volume fallback. There
is no product-normalization zero denominator. Private GVM4 explicitly supersedes
the unpublished side-layout GVM3 candidate, whose failed scope remains retained.
See [the implementation and qualification boundary](../../devdocs/Validation/SurfaceMaterialTransitions.md).
