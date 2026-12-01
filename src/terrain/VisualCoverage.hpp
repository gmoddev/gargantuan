#pragma once
#include "gargantuan/terrain/Surface.hpp"
#include <array>
#include <memory>
#include <span>
#include <limits>
namespace gargantuan::terrain {
    struct VisualCoverageBox { SurfacePoint Minimum,Maximum;bool operator==(const VisualCoverageBox&)const=default; };
    // Subtract only certified published physical chunk volumes from an optional
    // coarse visual. Positions stay in the original local material frame.
    // Failure preserves Output; canonical SurfaceMesh and physics are untouched.
    [[nodiscard]] SurfaceStatus SubtractVisualCoverage(const SurfaceMesh &Source,
        std::span<const VisualCoverageBox> Coverage,const SurfaceLimits &Limits,
        SurfaceMesh &Output,std::stop_token Stop={},bool *Changed=nullptr,
        std::size_t MaximumWorkBytes=std::numeric_limits<std::size_t>::max());
}
