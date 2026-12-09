#pragma once
#include "gargantuan/terrain/Surface.hpp"
#include <array>
#include <memory>
#include <span>
#include <limits>
namespace gargantuan::terrain {
    struct VisualCoverageBox { SurfacePoint Minimum,Maximum;bool operator==(const VisualCoverageBox&)const=default; };
    // Subtract native certified published physical coverage, or explicit native
    // derived-demand exclusions, from an optional visual. The caller validates
    // and fences that meaning; creator boxes are not a readiness/air grant.
    // Positions stay in the original local material frame.
    // Failure preserves Output; canonical SurfaceMesh and physics are untouched.
    [[nodiscard]] SurfaceStatus SubtractVisualCoverage(const SurfaceMesh &Source,
        std::span<const VisualCoverageBox> Coverage,const SurfaceLimits &Limits,
        SurfaceMesh &Output,std::stop_token Stop={},bool *Changed=nullptr,
        std::size_t MaximumWorkBytes=std::numeric_limits<std::size_t>::max());
}
