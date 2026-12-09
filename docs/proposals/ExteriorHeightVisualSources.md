---
status: native acquisition and restricted actual publication; mixed-cover integration pending
owner: large-world-rendering campaign
base: 7264b7206e2b0886de3513889a8a83523b6b30d6
---

# Typed exterior-height visual sources

Add an explicitly selected derived exterior-surface representation to the
existing Terrain source owner. A distant eligible XZ patch requires one height
request, independent of how many vertical volume tiles intersect its heights.
Canonical source storage, physical demand, collision, edits and the existing
complete 3D visual-volume contract remain separate. The requested outcome is
less source generation and refinement; a faster mesher alone does not achieve it.

## Public descriptor and requests

Proposed public additions, requiring ordinary source authority/capability and
MutationGateway validation:

```lua
Terrain:ConfigureVisualSource({
    Representation = "ExteriorHeightfieldV1",
    Version = "outer-envelope-v1", -- separate from canonical source Version
    Provider = "Procedural", -- or "Baked", confined typed Manifest content ID
    MaterialModel = "SurfaceLayersV1", -- explicitly different display contract
    Domain = {MinX=..., MinZ=..., MaxXExclusive=..., MaxZExclusive=...},
    MinimumY = ..., MaximumY = ...,
    MaximumError = ..., ErrorLinear = ..., ErrorQuadratic = ...,
    ClosedShellDepth = ..., -- protected unmodified exterior shell, world metres
    ExteriorContract = "ClosedOuterEnvelopeV1",
    -- Baked provider additionally supplies Manifest; no creator filesystem path.
})
World:SetVisualPolicy({ ..., TerrainSurfaceView="HybridExterior" })
```

Default/absent policy remains `Volume`. The descriptor attaches to an existing
`RegionSource`; it creates no second canonical source or demand service. Its
binding includes canonical source binding/slot/version, grid/material contract,
derived version, representation/material model and baked manifest digest when
present. Derived configuration changes invalidate derived work only. Source
capture/package metadata must carry this optional sidecar through a versioned
envelope extension, without rewriting GTCH/GTMF or changing durable edits.

Use the existing `TakeSourceRequest`/`CompleteSourceRequest`/failure methods and
two total creator-generation claims, with a token-bound discriminated request:

| Field | Exterior-height meaning |
| --- | --- |
| `Representation` | `ExteriorHeightfieldV1`; existing requests explicitly `VolumeV1` |
| `Visual` | `true`; never a physical source result |
| `Patch` | `{Level,X,Z}`; no synthetic Y coordinate |
| `Stride`, `SamplesPerAxis` | `2^Level`, 35; a 32-cell core plus derivative/boundary halo |
| `MinX`, `MinZ` | global integer sample coordinates; X-fast over XZ |
| `Version`, `Seed`, `Configuration` | immutable source/derived recipe identity |
| `MaterialModel` | exact selected result decoder/material contract |

The native token also binds issuer/run, source lifetime, generation, regional
override closure and descriptor binding. Main cannot change a token's result
type. Existing volume buffers stay unchanged. A height frame has a version/type,
exact fixed dimensions, finite world-metre f64 heights, resolved u32 material IDs,
bounded cell eligibility/error data and declared material-layer payload. Native
validates framing, IDs, finite/range bounds and adjacent common sample identity.
The first transport must fit the existing 35³*6-byte result maximum; unsupported
material/eligibility data returns a typed denial, never truncation or success.
For a compact control, 35²*(f64 height+u32 top material)=14,700 bytes, plus at most
1,024 cell flags and a bounded header. This control is not a promise that one
material ID can express the accepted blended scene.

An authored baker produces the same typed immutable height records and proves
eligible regions against the complete authored source. A map with overhangs,
multiple exposed sheets or unproven topology retains volume there. Procedural
creators explicitly register and implement the visual envelope contract; native
checks structure/identities/interfaces, not a theorem about arbitrary generator
code. A coarse monotone sample array is not a proof of absent fine features.
This is a declared visual model, not a canonical-air or collision certificate.

## Exterior applicability and volume fallback

`ClosedOuterEnvelopeV1` promises a continuous outer top surface over each eligible
cell, with no opening to the interior through its bounded protected shell. It
can enclose buried caves. Eligibility must cover the cell/interpolation footprint,
not merely 35² node tests; error bounds and required feature constraints accompany
that source contract. No global `NoCaves` requirement is imposed.

`HybridExterior` is an explicit visual choice, not a readiness or authority grant.
Native enables it only for a supported exterior observer: current verified near
volume must establish an upward free-space path to the declared/baked exterior
envelope boundary, or equivalently prove the eye above the local canonical outer
surface with its conservative bound. Unknown support, an intervening ceiling,
observer inside/below the closed envelope, or unsupported source proof selects
volume. The test is local to the observer's XZ support; it does not require the
eye above all remote mountains and allows ordinary walking outdoors. Procedural
declarations remain creator contracts; an unchecked boolean cannot manufacture
verified canonical free-space or allow physical motion.

The XZ domain is supported column/sample addresses `[Min,MaxExclusive)`, including
the halo. A support node equal to MaxExclusive is outside, even when it is a
geometric endpoint. Such cells require volume fallback.
MinimumY/MaximumY and XZ-domain edges are part of applicability. Groundwork's
canonical bottom at Y=-16 cannot be called empty because a top graph is elsewhere.
An observer below the closed bottom or outside a finite map's closed side support
uses volume. Open caves, exposed lower sheets/overhangs, edited cells, unsupported
material cases and source-declared complex cells use volume. The default volume
path remains available throughout; no failed height request substitutes air.

## Planning and exact interfaces

Add a distinct `ExteriorHeightCover` to the existing SourceVisualHierarchy owner:
a bounded quadtree of `{Level,X,Z}` with complete four-child replacement.
Coverage means every requested exterior XZ cell has an eligible height surface
or a ready compatible volume fallback. It makes no claim about omitted Y space.
Do not insert missing underground addresses into `EmptyLeaves`, or report 27/27
volume roots from a 2D surface plan. Diagnostics expose coverage kind and separate
surface-patch/fallback/interface completeness; legacy volume counters retain
their original meaning.

Physical support and the exact canonical near/collar remain volume. Complex or
edited regions add volume islands with their necessary source halo. The surface
planner cuts its eligible domain around those islands; it does not draw a second
top across them. Replace a height patch/volume island and its interface as one
compatible cohort, retaining the old supported cover while work is incomplete.
Observer eligibility loss withdraws incompatible height cover and requests volume;
it never continues claiming that a stale exterior representation covers an
interior view. Collision-area demand remains independently ready/blocked.

Mixed interfaces consume actual canonical surface intersections on the shared
plane, including every collinear breakpoint and corner. Interior height vertices
have their own 2D identity; no MC33 edge metadata is invented for them. The worker
stitches the direct interior to that exact constrained polyline using a bounded
strip, or falls back to volume if multiple sheets, disconnected contours or
unsupported junctions cannot be represented. A source f64 height is not an exact
substitute for the quantized MC33 crossing (which can differ by Stride/256).
The direct-top prototype evaluates this boundary obligation separately; the
rejected slower MC33 ribbon is not the production implementation by default.

## Materials, edits and reservations

`SurfaceLayersV1` must represent the intended top grass/path/settlement material
features and bounds on their reconstruction; it is explicitly not the existing
27-tap volumetric-field shader contract. Native can use ordinary SurfaceMesh/
palette publication, but image/feature acceptance is required before adoption.
A compatibility material-field mode may retain exact full-Y stencils and charge
their actual acquisition/retention; it cannot claim fully 2D material cost.
Raster helper invocations prevent claiming the prior visible-only sparse Y-band
experiment is universally shader-equivalent.

Any committed density/material/clear override intersecting a patch, its material
support or mixed-boundary closure invalidates that region and interface. V1 uses
volume there; it does not automatically convert an edited height guess into a
new certificate. Compare regional immutable chunk digests, retaining unrelated
patches on unrelated edits. Source replacement, policy/observer class, physical
mesh identities and neighboring representations fence queued admission and
published signatures. Cancel retains pins and original allowances through drain.

Use the same bounded records/payload/geometry policy, two generation tokens, one
active native mesh job and one detached publication. Height and volume records
share those limits; a quadtree is not permission to allocate a second full quota.
Charge immutable arrays, material data, descriptors, old compatible cover, mixed
boundary snapshots and worker/conversion scratch uniquely. No renderer rewrite,
new pool, borrowed collision budget or larger cap is presumed.

## Small implementation/acceptance slice

Implementation stages: typed descriptor/framing/identity tests; bounded 2D planner
with honest mixed fallback coverage; direct mesh plus exact near/interface tests;
then one procedural producer and one baked fixture through the same public API.
Negative controls include interior/ceiling/unknown observer, bottom/finite edges,
thin features/overhangs, edits/clear/reopen, source replacement, stale results,
capacity denial and cancellation. Preserve canonical source reconstruction and
all near/collision controls.

Matched current-volume versus hybrid receipts must pin source/program identities
and measure unique requests, source samples/bytes/CPU/queue/await, fallbacks,
material work, interface prep, retained/peak resources, actual covered surface,
images and frame/travel/pause/edited-return behavior. The earlier direct-height
strict7/conditional64-patch experiment and rejected ribbon do not establish these
end-to-end benefits. The owner authorized this implementation direction on
December2; native qualification and public integration remain staged below.

## Native foundation checkpoint

`ExteriorHeightSource.hpp/.cpp` implements the immutable descriptor, GEH1 frame,
source/derived/override/epoch/generation matching, positive-four-corner observer
test and balanced 2D quadtree. `RegionSource::ConfigureExteriorHeight` attaches
the render-only descriptor once without changing canonical binding/revision or
creating a coordinator. The staged owner integration adds the authoritative
`ConfigureVisualSource` facade/gateway and tagged request metadata, explicit
HybridExterior policy, separate actual coverage-kind counters, and a render key
kind distinguishing height resources from volume resources at the same XYZ/level.
Until the height owner can prove and publish a compatible cover it reports
VolumeV1, not a successful 2D cover. Native owner queue wiring,
baked artifact retrieval/package closure, interface meshing and visual admission
are subsequent integration stages. The native source-envelope schema2 sidecar
persists this descriptor and its confined baked closure. Token-free baked leaves
are reframed for each current native request; they never save a live epoch or a
self-referential visual binding. End-to-end owner publication/reopen remains
pending even though the source archive format now carries the descriptor.

The acquisition checkpoint stages 2D acquisition and unconstrained base preparation
inside the existing hierarchy's `Tiles`, two external generating tokens, one
`Active` native job and existing publication owner. It does not yet publish height
resources. The complete legacy volume cover remains selected until actual shared
contours, projected error and propagated material-attachment/corner closure are
verified. `ExteriorPrepared` is native-only cached-base state, distinct from the
public actual `ExteriorReady` count and coverage-kind grant.

GEH1 completion is issuer/epoch/generation checked and decoded on that existing
worker using a captured native palette-ID snapshot. Regional height input hashes
include every intersecting canonical override in XZ plus its interpolation halo,
across all Y slabs; paint therefore fences the material payload even when density
equivalence permits the observer. Height work rechecks the exact request and
regional override closure before admission. Other XZ inputs remain reusable.
Current baseline producers do not compose native edits. Therefore any full35²
height support footprint intersecting an override is withheld from dispatch and
base preparation, refined as a complete cohort, and replaced by a level0 volume
island when still intersecting. This includes edits outside a coarse core but
inside its halo; a matching opaque override digest alone cannot claim current
paint/material values. Unaffected cached patches are retained.
Missing optional baked records and unsupported coarse cells request complete
balanced four-child refinement; an unsupported level0 patch becomes a volume
island. Corrupt/hash-invalid data remains a failure. None of these paths marks an
omitted vertical region empty.

The 2D plan receives only remaining shared leaf/record capacity. Planner scratch,
candidate Tile/set metadata, fixed regional-hash staging, decoded height payloads,
packed meshes and the immutable baked index are charged to the existing payload
and work envelopes. Active canceled work keeps its captured reservation through
drain. This base-only slice uses the unchanged SurfaceLayersV1 codec bound; future
material attachments require the separate conditional transition pack/decode
bounds. Height render-key Y is a translation chart: it is never a cube containing
the surface. Canonical AABB subtraction is explicitly bypassed for height keys;
actual render bounds continue to come from converted vertices.

Focused source controls are `gargantuan_exteriorheightsourcetests` and
`gargantuan_sourceresidencytests --exterior-height-owner`. The latter exercises
the actual token/worker path, Busy retention, issuer/frame/epoch rejection,
unsupported coarse refinement, no authority/physical-page grants and retirement.
No native execution or mixed-cover qualification is claimed by this checkpoint.

## Restricted first actual publication

The owner can now prepare an atomic exterior-only cohort when the whole desired
XZ rectangle is within the source domain, the observer is proved exterior, all
desired leaves have the same level, and there are no physical resources,
canonical collars, edited support footprints or volume-fallback leaves. This is
a deliberately restricted supported subset, not the actual Groundwork mixed
workload. Default Volume selection is unchanged. A pending mixed workload cannot
be qualified by this subset.

Before renderer reservation, native compares every overlapping height/material
halo node across face and diagonal neighbors. This fixes the same-level common
geometry, central-difference normals and SurfaceLayersV1 nine-tap inputs. The
mesher's declared source error, measured reconstruction error and chart
roundoff are tested against the current viewport/projection policy. Incompatible
or excessive-error patches request refinement or a level0 volume island; they
are not published as empty. Unequal-level or volume interfaces remain gated
until the mixed-cohort implementation supplies their actual common polylines
and complete finite material-region propagation.

The existing one pending publication owner retains all source inputs and runs
conversion on the existing worker queue. Main rechecks the exact desired roots,
policy, source/override identities, observer, physical inventory, generation,
presentation and immutable buffers before atomic install. Valid old draws remain
while an in-cell movement expands the desired rectangle. Physical arrival,
observer/policy retirement and edited regions withdraw affected height draws;
the height key's Y chart never supplies a cubic exclusion or coverage proof.

`VisualCoverageKind` changes only after actual renderer admission.
`ExteriorReady` counts current admitted desired height resources;
`ExteriorAvailable` additionally requires the complete current desired cohort.
`VisualCoverageRoots`/`VisualCoveredRoots` then describe actual 2D root area,
separately from VolumeV1's 3D volume. `ExteriorInterfaces` is desired face
adjacency; `ExteriorInterfacesReady` requires actual compatible admission.
`ExteriorFallbackDomains` counts desired explicit fallback islands and
`ExteriorFallbackDomainsReady` stays zero until actual clipped mixed partitions
are admitted. `ExteriorPrepared` remains native-only cached-base state. These
fields never grant canonical readiness, collision, air or durable authority.

The added native control is
`gargantuan_sourceresidencytests --exterior-height-publication`. It exercises the
real producer/worker/renderer path, nonempty actual resources, in-cell extent
growth with old-cover retention, current diagnostic equalities, policy retirement
and absence of canonical pages/bodies/revision changes. It uses an explicitly
synchronous test producer adapter. Source-agent execution was not performed;
parent-native execution and full mixed Groundwork acceptance remain pending.

## Mixed domain acquisition stage

The same owner now replaces unrelated volumetric request addresses with the
explicit fallback forest once an eligible 2D plan exists. Fallback islands retain
the entire requested Y interval, enclosed in canonical32-sample cells for stable
subcell movement. Extra enclosure is additional volume demand, not an air claim.
Required canonical collars stay level0. At a height interface, nonempty actual
clipped volume geometry which can reach or exceed the declared minimum top
height requests canonical refinement. Independently lower siblings remain coarse
in the complete requested-Y forest. This is discovery, not permission to omit
them: a later mixed boundary decision still requires the complete current
canonical top contour and an independent below proof for each actual lower
resource, including GPU world rounding. Unknown bounds refine. The intermediate
115b9acbb all-contact-column policy is historical and was replaced before native
qualification; it was predictably excessive at1024m. This stage may deny a large workload under
the unchanged leaf/record limits; it is not evidence that all requested distances
fit. No geometric/work/payload/renderer cap is raised by this stage.

Retained domain/cut vectors are charged. Queued volume work captures the exact
domain identity, subtracts that metadata from its existing work allowance, and
rechecks current domains at admission. Its final geometry is clipped by the
coplanar-aware exterior wrapper before any future boundary capture. An ambiguous
positive-area coplanar cut requests refinement or bounded neighboring volume
island expansion. It is never an empty result or a fabricated cap. Policy or
observer withdrawal restores complete legacy planning; domain movement reuses
unaffected cached input and cannot silently restore the old cubic cover.

`gargantuan_sourceresidencytests --exterior-height-domains` drives real shared
source/worker acquisition for one unsupported height patch, checks restricted XZ
addresses, canonical top requests plus coarse lower siblings (fewer dispatches
than the17-cell all-canonical enclosure), verifies subcell reuse and Y-enclosure
movement, and asserts unchanged canonical
revision/pages/collision. It explicitly requires zero admitted mixed fallback
domains: common height geometry, complete finite material-region propagation
and atomic mixed admission are the following stage. These are source controls
awaiting parent-native execution, not full mixed readiness evidence.

Domain cache identity is invalidated by every replacement of the 2D plan, in
addition to Y-cell/collar/forced inputs. New unsupported islands cannot borrow an
old domain list. Ready cached volume whose desired cuts or transition neighbors
change is re-prepared from immutable Base on the same single native slot;
missing nonempty input is requested again, not treated as air. The source-only
`ExteriorVolumeCutTargets`/`ExteriorVolumeCutsCurrent` counters describe prepared
cut inputs, never admitted partition readiness, and are not Luau/wire fields.
The focused control also changes Y through a nonempty lower-surface resource
and discovers a second unsupported XZ island without moving Y. Leaving exterior
mode explicitly stops/revokes the active domain-owned generation and retains its
captured work/input pins through drain; complete legacy planning can retry it.

Material-only semantic edits carry runtime verified density equivalence across
override digests. Geometry edits revoke to Unknown, since an edit can undo old
geometry. Restored overrides start Unknown and the ordinary physical generator
claim can regenerate baseline density for exact native comparison/composition.
Verified sample reads require current Ready source records or authored known air;
an absent sparse Field page does not provide this proof. These facts do not alter
canonical binding/revision or persist in GTCH/CAS. The existing physical two-job
owner reserves the second encoded leaf and bitset/control within its same16MiB
preparation cap, retaining canceled pins through ordinary drain.

The hierarchy's Main-only observer gate now receives `ReadVerifiedSample` from
that physical owner through the existing visual wrapper. Its bounded upward
test never substitutes `Field::Read`. Override filtering uses the density fact
for the exact current digest: verified paint remains eligible, while restored,
unknown and geometry-changing chunks block the affected observer column even
above the declared maximum. The current gate is recomputed, rather than caching
an unknown result across later physical admission. This is an eligibility input;
it does not yet select a height cover or grant missing-volume coverage.

`MaximumError` bounds the represented fixed-diagonal PL graph against the declared
outer envelope over eligible cells. It is not serialization error. The bound at
a level is `min(MaximumError, ErrorLinear*WorldStep + ErrorQuadratic*WorldStep²)`;
both coefficients are nonnegative finite creator declarations included in the
derived binding. The implementation caps arithmetic before overflow. The source
must mark clamped/graded/complex cells as fallback unless its declared model
holds there. Native validates the bound/identity, not arbitrary producer code.
`ClosedShellDepth` is also bound into the descriptor. Eligible cells must retain
that protected depth above the declared bottom throughout their sampled halo.
This numeric check does not prove an arbitrary source's shell: its declared or
baked contract remains responsible for the continuous region. A future interface
classifier can omit a buried contour only with a current closed-shell occlusion
proof; this foundation does not omit any near-volume component.
This value is positive baseline solid-sample separation, not metric distance
between canonical MC surfaces. Groundwork's continuous6m carving threshold does
not establish a canonical6m shell. Its separate Grid1 normal-sample inequality is
documented in `devdocs/Validation/GroundworkClosedEnvelopeDeclaration.md`; lower
component omission still requires the actual canonical top-contour proof and
complete mixed cohort. Coarse sampled Volume resources cannot borrow a Grid1
topology declaration merely because the source grid itself has spacing1.

GEH1 is little endian, exactly15,880 bytes:

| Offset | Value |
| --- | --- |
| 0/4/8 | u32 magic0x31484547/version1/level |
| 12/20 | i64 patchX/patchZ |
| 28/36 | u64 native epoch/generation |
| 44/76/108 | 32-byte canonical/visual/override binding |
| 140/148/152 | f64 maximumError/u32 nodeCount1225/u32 cellCount1024 |
| 156 | 1225*(f64 worldHeight,u32 topMaterial), X+35*Z halo[-1,33] |
| 14856 | 1024 eligibility bytes, X+32*Z core[0,31],0fallback/1eligible |

The creator facade exposes epoch/generation as low/high u32 pairs to avoid
Luau u64 precision loss. Native tokens remain opaque outside completion; no
authority passes into a Compute VM. Existing volume framing remains unchanged.

`ExteriorHeightSourceTests` covers native identity/invalid frames/material/domain
edges, observer air/ceiling/unknown/edits/cancellation, and complete nonoverlapping
balanced four-child cover with denied-budget controls through4096m. No tests were
executed by the source agent; owner-native execution is pending. These tests do
not establish whole-game coverage or a performance advantage.
