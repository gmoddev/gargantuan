# Bounded categorical material regions

Status: authored implementation and focused controls; no native/GPU result is
inferred from source. This derived display contract changes no authoritative
density, collision or GEH1 format. The86/185 sampled GWI1 mixed-soil sides still
fail the old singleton witness correctly; this separate path retains complete
neighbor fields, rather than relaxing that witness or using three vertex IDs.

## Immutable finite regions

SurfaceLayersTransitionV1 retains35×1×35 top IDs and at most eight immutable views.
Each view carries exact compact/direct IDs, VolumeV1 or SurfaceLayersV1 mode,
extent, mesh-local CORE origin and spacing. Origin is not stored halo sample0:
shader addressing adds1. Core maximum is Origin+(Extent−3)*Spacing, ignoring Y
for Height. Each region expands only0.25 master spacing. Widths are per view;
unused entries are zero. Unknown/malformed modes, shapes, references, widths,
charts, priority order and geometry are rejected before admission.

Influence is one inside the native core and a product of smooth outward falloffs
over VolumeXYZ or HeightXZ. The same WORLD region is rebased into every affected
tile, including diagonal tiles and lower-priority height masters. No whole-side
strip or unilateral corner-coherence bit remains. Actual triangles are clipped
against the expanded box with fixed12-point scratch; the complete support lies
inside the categorical halo's0.5-spacing reach.

Native owners must separately prove positive material support, current source/
override/physical/asset/normal/UV identities, complete higher-priority propagation,
and compatible overlapping fields/layouts. Canonical volumes remain unchanged,
so canonical overlap needs the full distribution/provenance proof. A pointer,
hash or metadata flag is not that proof. Unknown closure/fanout remains volume.

## Ordered cascade

Start from normalized top9. Apply height views in increasing spacing (coarsest
last), then volume views; stable ties use core X/Z and Y for Volume, then extent.
Each region linearly blends its normalized9/27-tap distribution into the current
result before the existing five PBR maps and factors. Canonical influence one
overrides conflicting height influence without a denominator or corner choice.
Finite smooth influences and supported distributions preserve continuity.

Every view preserves legacy Total<1e-8→GLOBAL palette slot0, including tiny positive
mass. That fallback is not base top color. Strict native witnesses still need a
quantitative whole-triangle mass lower bound (currently≥2e-8 after f32 padding),
or an independent exact fallback match; open support alone is insufficient.

The unpublished side/product candidate could not close a convex volume corner:
a diagonal patch needed a finite corner region, and overlapping unequal masters
made product normalization discontinuous. Its refs/evidence remain retained.
This region/cascade candidate supersedes it without claiming a native cover pass.

## Resources and lifetime

One existing categorical sampler3D holds at most35×281×35=344225 R8 texels, with
air255 padding. Eight view records are fixed-size; the fragment binding is5568
bytes (160 more than the historical four-view5408 layout). Native size/offset
assertions match the GLSL block. Existing palette/optional upload limits remain. These
per-mesh bounds are not global renderer, driver, process or GPU memory ceilings.

GetSurfaceMaterialFieldBytes includes attachment metadata/capacity and fields.
The separate source VisualPayloadAccounting walk deduplicates fields against
base/other views and conservatively charges attachment/control/graph metadata.
Converted bytes include actual atlas capacity and RenderTerrainBlend. Complete
immutable input pins remain charged through actual cancellation/stale/dead-owner
drain. Coverage/reduction preserve attachments; support is rechecked. Volumetric
paint and the old MC33 seam builder reject this mode.

GVM1 Volume and GVM2 Surface bytes/ceilings remain unchanged. Private GVM5 wraps
a bounded GVM2 base, eight width lanes, charts and exact IDs. Historical GVM4
remains readable with exactly four width lanes and at most four views; its unused
new lanes initialize to zero. GVM4 bytes are never interpreted as an eight-width
header. Unpublished GVM3 side envelopes are rejected. Integrity, shape/order, support, byte bounds, nesting,
trailing data and cancellation are checked. Decode work includes nested base and
all owned outputs. GetVisualMeshCodecPackWorkBytes(Source) selects transition-only
copy/inner/output headroom (<6MiB); the legacy constant remains<3MiB. New Mode3
height jobs must ACTUALLY use that selector and transition packed-byte limit;
current unconstrained Mode2 acquisition can keep its legacy reservation. The
source owner coordinates that activation change. No publication/readiness follows
from this renderer/data implementation alone.

## Focused owner-invoked controls

gargantuan_terrainrendertests --material-transitions checks exact mixed2/7 atlas,
malformed/order/width/count/byte denial, graph aliasing, GVM5 equality, finite A/C/
diagonalB influence, overlapping height/volume priority, tiny-mass semantics and
canceled-input/cold-prepared/stale-current/dead-owner bounds.
gargantuan_visualmeshcodectests retains GVM1/2 controls and adds GVM5 roundtrip,
historical GVM4 read plus version/width mismatch, obsolete-format/malformed/
trailing/byte/cancel cases.

--material-transition-probe <ExistingOutputDir> runs five-channel GPU controls.
Its four-tile convex region arrangement must match an equivalent merged L-shaped
height draw plus unchanged canonical volume. Both include overlapping coarse
height and higher-priority volume; removing the volume region must visibly change
pixels. Every expected typed draw must be ready. A common material chart isolates
GPU partition continuity from separate model-matrix rounding; CPU controls cover
native per-tile rebasing. This is not native cohort/geometry acceptance.

The rolling repaint updates master/slave atomically, preserving fixed legacy
vertex labels, upload bounds and stale texture-revision controls. Unchanged
--surface-layers-probe and --blend-probe remain separate.
The transition repaint leaves visible IDs2/3, so its stale revision control
updates ID2's base-color map (five maps per material, texture index5). Updating
the now-unused ID1 map cannot establish a visible replacement. The previous
failed GPU receipts remain failures; this fixture correction changes neither
the shader nor the revision timing/admission assertions.
--material-mass-probe <ExistingOutputDir> runs only the threshold GPU supplement
and CPU checks. A synthetic master plane magnifies Y[1.49965,1.5], with material2
only at sampleY0. Its mass at1.49999 is about5e-11. Independent slot0/material2
captures must show>16 actual rows in both regimes; transition RGB must exactly
match legacy Volume RGB with all five maps. Strict native witnesses reject this
synthetic eligibility case. All native/GPU execution remains owner-controlled.

## Eight-view bounded calibration

Native38 Journey14 retained exact triangle-support pruning but still recorded26
level0 plan failures at the actual four-view union limit. Ten separate boundary
capture failures remain independent. The owner authorized an eight-view bound;
this is no sampler increase or renderer rewrite. A mesh can need distinct local
regions whose union exceeds four even when each fragment samples fewer regions.
The shader retains the same ordered finite influence cascade and skips zero
influence before9/27tap reconstruction. Complete native cohort, field, stencil,
mass, corner, contour and final quality/currentness requirements are unchanged.

The worst converted atlas grows171500 bytes per mesh. Up to four additional full
u32 view fields cost686000 raw bytes before metadata and phase overlap. Source
graph traversal, render conversion, canceled input pins and actual atlas bytes
retain their existing accounting. The codec's conservative eight-view packed
limit is2471352 bytes; transition pack headroom is5906619 bytes on the pinned
x64 SurfaceVertex36 layout. Legacy pack bounds are unchanged. The default bounded
height output plus eight full fields,64KiB controls and this pack reserve fits
the existing8MiB source phase; owner helper controls check that inventory. No
source, prepared, resident, upload or process-wide quota is raised. Ninth views,
invalid upper lanes, bad atlas offsets and unfunded work still reject atomically.

CPU controls verify four-view dimensions remain unchanged, eight-view rows/IDs/
offsets and converted byte denial, cold equality and ninth-view rejection.
The existing --material-transition-probe additionally draws eight coherent
canonical Volume27 fields around a three-axis corner. All-five-PBR pixels must
exactly match the common canonical field, while removing the eighth view must
visibly change the image. It retains upload/readiness limits and records images;
synthetic renderer acceptance does not assert native source cohort qualification.
Normal graphical shader products MUST be rebuilt alongside the5568-byte C++
uniform before this gate; an executable-only test build cannot qualify the ABI.
Native/helper/codec/GPU controls, sanitizer scope and the same actual Journey
remain parent-owned pending gates. No convergence or performance pass is claimed
by this authored correction, and historical failures retain their original scope.
