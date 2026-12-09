#pragma once
#include "terrain/HeightSurface.hpp"
#include "gargantuan/render/RenderPublication.hpp"

namespace gargantuan::terrain {
    struct HeightBoundaryResource {
        // Actual selected immutable draw geometry, not a canonical Base which
        // may differ from the published cut/transition output. Owner pins it.
        const RenderMeshCreate*Mesh{};
        WorldPoint Origin; // native Terrain translation; no rotation/scale
        // Alternatively, the exact immutable proposed final cut geometry,
        // never its uncut Base. Atomic admission must publish the same
        // positions/normals/indices or invalidate dependent interfaces.
        // Exactly one view is supplied; no fake renderer ID is needed.
        const SurfaceMesh*Surface{};
    };
    struct HeightBoundaryCaptureDiagnostic {
        // Optional worker-owned observation, never an acceptance certificate.
        bool RejectedGraphCaptured{};
        bool SuppressRejectSite{}; // nested diagnostic replay has its own result event
        std::size_t TrianglesRead{},OcclusionChecks{}; // all attempts, including failures
    };
    struct HeightBoundaryCaptureOptions {
        std::size_t MaximumPoints{MaximumHeightBoundaryPoints};
        std::size_t MaximumTriangles{262144};
        std::size_t MaximumOcclusionChecks{262144};
        std::size_t MaximumWorkBytes{2*1024*1024};
        HeightBoundaryCaptureDiagnostic*Diagnostic{};
        // Optional worker-owned discovery hint for a rejected LOWER component.
        // Never relaxes the rejection or certifies the missing continuation.
        std::optional<SurfacePoint>*IncompleteLowerEndpoint{};
    };
    enum class HeightBoundaryCaptureFailure:std::uint8_t {InvalidInput,NeedsVolume,WorkLimit,Canceled,AllocationFailure};
    struct CapturedHeightBoundary {
        std::vector<HeightBoundaryPoint>Points;
        std::size_t TrianglesRead{},WorkBytes{},OccludedComponents{},OccludedOpenComponents{},OccludedEdges{},OcclusionChecks{};
    };
    // Pure bounded worker operation. Captures exactly ONE complete increasing
    // actual boundary chain. Optional closed-component omission additionally
    // needs the captured source declaration AND the owner's current exterior
    // observer/unchanged-geometry eligibility. The owner fences those identities
    // before publication; passing a pointer/hash is not that proof. Every omitted
    // component is independently checked below the actual current top contour.
    // A creator Grid1 declaration cannot classify coarse MC topology. Before
    // supplying DeclaredEnvelope the owner must additionally verify canonical
    // level0 provenance of EVERY participating volume resource. A distinct
    // nonempty CanonicalTopWitness instead requires owner-proved current,
    // unmodified canonical Base provenance for the entire side. The selected
    // actual top must match that captured Base contour bit-for-bit in position
    // AND normal before any original lower-component proof can omit geometry.
    // The witness does not make a transformed Final canonical or grant source,
    // physical, material, ownership or publication authority.
    // An open lower face intersection is complete only when BOTH endpoints
    // meet the face parameter boundary; an interior dangling portal is unknown.
    // Local open intersections do not imply a globally open source cavity. It is
    // never canonical air and ClosedShellDepth is not used as a metric shortcut.
    // Patch origin and YOrigin describe the output chart, never a volume AABB.
    // Missing/disconnected/multiple/vertical selected TOP contours, unshared endpoint cuts,
    // incompatible normals and lossy chart translations require volume.
    // Nonzero vertical edges in other components remain graph edges; omission
    // still needs the declared envelope and exact native/GPU proof below top.
    [[nodiscard]] std::expected<CapturedHeightBoundary,HeightBoundaryCaptureFailure>
    CaptureHeightBoundary(std::span<const HeightBoundaryResource>Resources,GridSpec Grid,ExteriorHeightKey Key,
        double YOrigin,unsigned Side,const HeightBoundaryCaptureOptions&Options={},std::stop_token Stop={},
        const ExteriorHeightDefinition*DeclaredEnvelope=nullptr,
        std::span<const HeightBoundaryPoint>CanonicalTopWitness={});
}
