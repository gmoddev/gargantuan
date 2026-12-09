# Actual height interface contour capture

`CaptureHeightBoundary` is a pure bounded worker helper for the existing Terrain
source owner. It consumes actual selected immutable renderer geometry, including
its16/32-bit indices, and native translation charts. It does not substitute an
uncut canonical Base for an actual clipped/transitioned draw. The caller retains
and charges every input resource and fences its source/override/physical/neighbor
identity before publication; the helper creates no pool, demand owner or authority.

The output is exactly one full-width increasing native boundary chain. It retains
all original breakpoints and normals without epsilon snapping, invented cuts or
rounded intermediate anchors. A lossy f32 chart translation requires volume.
Missing intervals, coplanar sheets, branching/disconnected/open components,
incompatible shared normals and ambiguous highest curves cannot grant a contour.
Render-key Y is only a translation chart; no cubic height AABB is assumed.

The default omits no additional component. With a captured valid
ClosedOuterEnvelopeV1 declaration, the owner may additionally request closed-loop
classification only while its current exterior-observer and unchanged-geometry
eligibility holds. Each remaining component must be either a closed degree2 cycle
or a complete open face intersection with both degree1 endpoints on the face's
parameter boundary. Interior dangling endpoints/open portals remain unknown.
This permits GWI1's globally hidden Y=-16 bottom intersection, which is open in
one face, without silently deleting it before classification or calling it air.
Every segment must lie strictly below the actual selected top polyline, checked
at both endpoints and every crossed top breakpoint with outward arithmetic and
f32 world-addition margins. A second comparison uses the f32-rounded world XZ/Y
polylines, requiring strictly increasing rounded top parameters; an exposed or
collapsed rounded contour requires volume. Horizontal rounding is not estimated
using a Y-only epsilon or an assumed slope bound. This compares actual contours; it does not subtract
an ideal-height Lipschitz estimate to invent canonical shell thickness. The
selected increasing full-width top is the highest candidate at the first
endpoint and is accepted only after every other complete component proves below
it in both charts; touching, crossing and highest-curve ambiguity fail closed.
A creator
declaration is not a theorem about arbitrary Lua code, and an omitted closed
component is never certified air or removed from collision/canonical storage.

At most16 input resources,4096 points,1048576 scanned triangles and1048576 optional
occlusion checks are supported, with lower caller limits. PMR allocations charge
actual map/set allocation requests including growth overlap; the output and its
compaction overlap are reserved separately within the caller's remaining worker
allowance. Inputs remain additional pinned bytes. Cancellation, byte/count denial
or unresolved geometry returns a typed result without partial contour output.

`gargantuan_height_boundary_tests` covers original points/normals, both index
widths, negative and nonrepresentable charts, multi-resource completeness, closed
components default-rejected/conditionally proven, complete basal/U intersections,
unknown open portals, touching and crossed-breakpoint
negative cases, malformed indices and work/cancellation bounds. Source-author
execution is not performed. This component is not yet an actual mixed-cover
publication or gameplay acceptance claim.
