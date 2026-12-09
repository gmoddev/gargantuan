#pragma once
#include "terrain/ExteriorVolumePlan.hpp"
#include "terrain/VisualCoverage.hpp"

namespace gargantuan::terrain {
    enum class ExteriorVolumeClipFailure:std::uint8_t{InvalidInput,WorkLimit,Canceled,AllocationFailure,NeedsVolume};
    [[nodiscard]]std::size_t GetExteriorVolumeClipWorkBytes(std::size_t MaximumBoxes=512)noexcept;
    // Pure exact-domain complement, consumed by the EXISTING bounded volume
    // cutter before actual contour capture. Removed geometry is outside demand,
    // never certified canonical air. Domains are whole level0 XZ columns with a
    // common requested Y interval; bounds are in logical samples.
    [[nodiscard]]std::expected<std::vector<VisualCoverageBox>,ExteriorVolumeClipFailure>BuildExteriorVolumeClips(
        VisualTileKey Key,GridSpec Grid,std::span<const SampleBox>Domains,std::size_t MaximumWorkBytes,
        std::size_t MaximumBoxes=512,std::stop_token Stop={});
    // Mixed-domain ownership cannot use the legacy cutter's closed-face
    // subtraction to erase a positive-area surface on a retained cut boundary.
    // Reject that ambiguity before clipping; failure preserves Output. Success
    // returns Changed. Clips/source/output storage remain caller-owned/charged.
    [[nodiscard]]std::expected<bool,ExteriorVolumeClipFailure>SubtractExteriorVolumeCoverage(
        const SurfaceMesh&Source,std::span<const VisualCoverageBox>Coverage,const SurfaceLimits&Limits,
        SurfaceMesh&Output,std::stop_token Stop={},std::size_t MaximumWorkBytes=SIZE_MAX);
}
