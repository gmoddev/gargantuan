# Genuine2D exterior height mesh helper

Status: isolated implementation, not enabled or natively qualified by its author.
`HeightSurface.hpp/.cpp` is a pure worker helper under the existing source owner.
It consumes `ExteriorHeightPayload`35²f64world heights/u32topIDs plus1024eligible
cell flags. It generates no density halo and calls no MC, reference extractor,
source reader, callback, queue, renderer or collision operation. The old35³
DirectTop prototype stays an independent VolumeV1 control.

The caller supplies GridSpec/ExteriorHeightKey, a finite f32-exactYOrigin and
four optional native boundary polylines. Mesh coordinates are local world units:
XZorigin is Key minimum; Yworld is YOrigin+localY. The30×30 interior cells use
fixed0-2 diagonals. Four monotone zipper strips join the entire actual outer
polyline to the inner grid row(parameters1..31), without splitting outer segments.
Incident strips share one outer-corner/inner-corner diagonal, partitioning each
corner cell into two triangles rather than overlapping or adding a rounded cut.
All output EdgeAxis values are3; a real near-volume crossing position does not
authorize reinterpretation of its old grid metadata in this2D chart.
MaterialMode is explicitly SurfaceLayersV1, extent35×1×35 and spacing is the
horizontal world step. It is not the27tap VolumeV1 material contract.

## Exact constraints and fallback

Sides0−X/1+X run increasingZ;2−Z/3+Z run increasingX. A constrained side covers
both corners, has strictly increasing parameter, finite upward normals and lies
on its actual shared plane. Every supplied point and normal is preserved.
No additional outer grid anchors are generated. Incident corner
position/normal must agree exactly; no average, skirt or cap repairs a mismatch.
Multi-sheet/vertical/disconnected/unknown boundaries and any Cells0 return typed
fallback. An omitted buried contour requires a separate native owner occlusion
proof; this helper cannot classify it from one top polyline or creator flags.

Boundary snapshots are native-only data, not creator source payload. The owner
must capture every actual resource/field and fence source/descriptor/override,
neighbor generation, physical mesh, chart and binding identities before admission.
It retains all pins through worker drain. None-side base preparation has no
interface proof. ConstrainedMask/MaterialCompatibleMask are geometry/material
facts only; no mask is source/collision/cover readiness or a public bypass.

## Whole-support material witness

Every material source names an actual immutable SurfaceMesh mode/extent/spacing
and translated field origin in this chart. Native BindingsCompatible is set only
after comparing the complete five-channel resolved asset/revision/parameter/UV
tuple; it is never decoded from creator data. Axis rotation is unsupported here.
Same-level SurfaceLayers interfaces require identical overlapping halo IDs on
the same global lattice. Dyadic height and Volume interfaces use a conservative
uniform nonairM witness. Actual air0 is ignored as the volume shader ignores it.

For every constrained-strip triangle, the helper enumerates all lattice centers
whose closed1.5cell B-spline support boxes intersect that whole triangle. A
triangle-box separating-axis test excludes irrelevant deep/remote voxels;
equivalence is not inferred from a few points or a whole deep35³ ID set. All
potential nonair contributors in both models must be the sameM. Positive coverage
also needs a cover by knownM OPEN support boxes. A long zipper triangle may use
bounded longest-edge bisection(maximum depth10); every resulting triangle still
needs one open support box covering its WHOLE area. Positive vertices alone are
not a proof about its interior. This is sufficient but conservative; exact1.5cell contact contributes zero and
cannot satisfy it. Unsupported cases fall back instead of pretending9tap and
27tap fields are equivalent. Materials at grid breakpoints and triangle interiors
are included. Full material-field inputs remain separately pinned/accounted.

Each leaf also requires a quantitative known-voxel weight lower bound at least
2e−8. The quadratic basis decreases with absolute distance; the maximum vertex
distance plus a conservative f32 coordinate margin bounds each axis over the
whole convex triangle. Their product bounds one known nonair contributor.
Merely positive support can still trigger the unchanged Volume shader's
Total<1e−8 fallback to palette slot0: the preserved counterexample has only
Y0 materialM and surfaceY=float(1.49999), with total around5e−11. The helper
rejects it rather than assuming the fallback binding equalsM. This numerical
guard also applies to union-cover subdivisions; it does not claim arbitrary
GPU world-transform precision or replace owner chart/currentness validation.

## Reconstruction certificate

Payload.MaximumError declares fixed-diagonalPLheight graph versus the canonical
continuous exterior model. This is a versioned source contract, not a theorem
about arbitrary creator code. The helper independently bounds its reconstruction
against that PLgraph: each strip triangle is virtually clipped against every
crossed source cell and its0-2 diagonal. Evaluate every clipped polygon vertex
and all polygon-edge/diagonal crossings. Clipping creates no mesh vertices.
The difference is linear on each overlay polygon, so its extrema occur there.
Actual f32 output positions are used. A conservative512epsilon magnitude allowance
covers the bounded stable double evaluations and rounds the total outward.
TotalError=Payload.MaximumError+ReconstructionError+RoundoffAllowance must fit the
captured native MaximumVisualError. Source/refinement quality is never silently
increased. This is a mesh-chart geometry certificate, not GPU matrix/raster error,
normal/material appearance, an arbitrary finer-density proof or physical readiness.

## Bounds and controls

The caller's existing worker allowance preflights fixed output capacities,
1225material IDs, up to4096boundary points plus132unconstrained edge nodes, node indices and64KiB
control/stack allowance. Output remains8192V/24576I. Up to16actual material fields
are borrowed, not copied; owner payload/pin bytes are additional and must be
charged through actual release. Material support work has a separate bounded
check count (default262144, maximum1048576) and stop checks. Strip-cell overlay
work has its own same-bounded check count; polygon clipping uses fixed12point
arrays. Failure returns no
partial mesh; cancellation does not retire caller-owned resources early.

Explicit target `gargantuan_height_surface_tests` is excluded from the default
suite. Authored controls cover all three spacings, negative keys, exact segmented
perimeters/corners/internal edges, coherent mixed-ID height halos, finite/frame/
cell/work/output/cancel denials, PLerror/source allowance accumulation and an
independent analytic/dense graph control. Material cases include irrelevant deep
rock, contributing noncentral voxels, all-air, zero-weight contact, dyadic support,
binding mismatch and check limits. These are pure native component controls;
no public Terrain owner lifecycle, baked/procedural game acceptance, native timing,
surface coverage, pause/edit/reopen or production adoption is inferred.

## Explicit finite native material regions

`HeightSurfaceInput.Transition` is an optional native captured-cohort witness:
a strictly ordered span of at most four actual immutable masters and the private
`CohortCompatible` assertion. It is absent by default; the original strict
singleton path is retained. The assertion is never creator payload, a hash/ticket
substitute, or a readiness grant. The owner must validate the actual adjacent
AND diagonal propagated layouts, matching geometry/normals and asset/UV/source/
override/physical identities and fence the entire immutable cohort at publication.

Every master names an actual field and its CORE geometric origin in this mesh's
chart (sample index1, not stored halo sample0), canonical source binding and
complete resolved binding compatibility. The helper derives width .25 times
master spacing. Height fields use finite XZ cores; Volume fields use XYZ cores.
Priority is deterministic: height fields by increasing spacing/coarsest last,
then Volume, with stable origin/extent ties. Unsorted/duplicate masters, unknown
cohort, foreign canonical binding, invalid charts and fanout above four use typed
fallback. The owner must propagate every region whose influence can be positive,
including conservative float-coordinate uncertainty, not merely nearby side IDs.

Same-priority overlapping height fields and all overlapping canonical Volume
fields additionally require common canonical provenance, same spacing,
lattice-aligned origins and exact complete overlapping halo ID values. Different
height spacings use the explicit priority cascade; their cross-layout agreement
is the caller's cohort proof. A metadata comparison cannot create that proof.

EVERY actual output triangle is clipped against EVERY finite expanded region,
including incident strips, diagonal corners and interior triangles. Fixed12point
arrays clip at most six box planes; no actual mesh vertex is created. The clip
is expanded for conservative f32 world/local/chart uncertainty, and all extrema
must fit the full27/9stencil domain with that margin. Each clipped piece also
needs a quantitative nonair weight-cover lower bound at least2e-8. Multiple IDs
are allowed in this explicit distribution transition; no tiny-mass fallback is
silently reinterpreted. Every attempted region clip and support check consumes
the bounded material-work allowance. Unknown precision/support uses volume.

Successful output is the normal immutable `SurfaceLayersTransitionV1` attachment,
using the final finite-region renderer and GVM4 codec. Shared immutable fields
are retained; legacy vectors are copied to separately owned immutable fields.
The work preflight reserves all four possible full field copies, view metadata
and control, in addition to geometry. Borrowed input and retained output pins
remain caller charges through drain. The owner must use the conditional codec
pack/decode work selectors. `TransitionRegionMask` reports validated input regions;
`MaterialCompatibleMask` remains limited to supplied constrained boundaries.
Neither means actual published cover, observer eligibility or physical readiness.

Original0e114 side-view code is retained only as history. Independent review found
that its side0 witness missed side2 corner fragments even though the side0 band
had positive influence there;3d66 checked every band against every triangle.
Another finding showed that a whole-side field cannot propagate from an adjacent
canonical tile into a diagonal height tile without escaping its halo. The final
finite-region contract supersedes those obsolete side/corner-bit layouts rather
than accepting that closure failure or expanding volume fallback indefinitely.

Component controls exercise helper-to-converter-to-GVM4, mixed soil/top/air IDs,
copy lifetime, missing cohort/binding/count/support denials, canonical overlapping
regions and data conflicts, strict order and height/Volume priority. A diagonal
control has one finite corner influence, zero influence elsewhere on the side,
and equal rebased weights along the common edge. The incident-strip all-air
excursion remains a negative control. An unconstrained diagonal base retains
zero boundary masks even when its region data are validated.

The optional recorded corpus reports strict and finite-region outcomes separately
using an explicitly test-only cohort assertion, origin-zero replay chart and a
diagnostic geometry allowance. Its recorded Volume master covers that replay
patch's core; it does not claim live neighboring-layout negotiation, actual world
transform precision, production material cost or general mixed source coverage.

The initial3c28 source allowed GridSpacing×1e−5 anchor rounding. Independent
review found that an unshared inserted anchor could bend the actual neighbor
segment: heights .25f and .3333333432674408f at parameters0,2 do not have an
exactly representable midpoint. The first correction(abac505) rejected that case.
The subsequent zipper correction preserves the original segment without needing
any midpoint; the same example now succeeds while its drawn outer edges contain
no parameter1 anchor. All original breakpoints remain exact. The sparse-strip
error control has a2/3m extremum at a virtual cell intersection, proving the
certificate cannot inspect only source/output vertex sets. The production error
allowance is still enforced; this analytic case explicitly supplies .8m and
rejects .7m after adding source error .05m. The initiala80 fixture expected only
the smaller .5m witness, so its .7m positive allowance correctly failed in native
Build142. The test correction includes the missed point(2/3,2) on the zero-height
outer(0,0)→inner(1,3) edge, where the declared source height is2/3. Production
error policy/algorithm are unchanged. No owner has authority here to subdivide
the actual near mesh.

## Actual GWI1 material limitation

The retained Replay05 corpus (597 requests,149030100 exact numerical bytes,
Requests SHA256 f05b125afc3e410a6b93225cac2adf1f8a60723fcdfcff34cbec322eff3ebb48,
Baseline SHA256 9de6e6de35704093313457c7fa633207c85cf1c64c990f18c96b53a42f7d45da)
contains134 Level0 visual halos. Read-only analysis of actual vertical lattice
surface crossings found350/4768 sampled points with multiple positive nonair
Volume27tap IDs, on86/185 sides containing sampled top crossings. These are
definite singleton-witness rejection lower bounds, not whole-interface acceptance.
For example record383, seed871904, core origin(-224,0,-192), side-X local
(0,23.4921875,0), density endpoints-126/+130 gives top7 unnormalized weight
0.5077815055847168 and soil2 weight0.000000476837158203125. Flat top separation
alone does not imply universal rejection; horizontal/sloped support matters.

The optional `gargantuan_height_surface_tests --material-corpus <Corpus>` control
uses the external MC extractor solely as an oracle. It derives ordered boundary
segments from actual triangles (not a point-set test), requires sampled monotone
complete-top columns, and feeds their exact positions/normals plus the actual
immutable material halo to this helper. It writes HeightSurfaceMaterial.csv and
reports accepted/material/other typed fallback counts. Its explicitly large
diagnostic geometry allowance isolates material behavior and does not qualify
the production .25m error, general exterior eligibility or source-owned closure.
The helper still rejects mixed material support. The finite-region material contract now provides a bounded candidate; actual
source-owner cohort closure and mixed world acceptance remain required before
broad height/volume closure is claimed. Refining/falling back indefinitely is
not an accepted solution.
