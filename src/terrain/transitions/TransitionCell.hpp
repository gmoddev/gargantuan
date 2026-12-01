#pragma once
#include "gargantuan/terrain/Surface.hpp"
#include <array>
#include <optional>
namespace gargantuan::terrain {
    struct TransitionCellInput {
        // Row-major3x3 face samples. Position U cross V points out of the
        // fine tile; normals/material IDs are from its immutable surface frame.
        std::array<Sample,9> Samples;
        std::array<SurfacePoint,9> Positions;
        std::array<SurfacePoint,9> Normals;
        // Actual coarse mesh edge crossings override density interpolation,
        // preserving authored edge reconstruction and differently scaled SDFs.
        // Edges:0->2,0->6,2->8,6->8. Absence uses the shared corner samples.
        std::array<std::optional<SurfaceVertex>,4> CoarseCrossings;
        // Horizontal edges row-major (3rows x2), then vertical edges column-major
        // (3columns x2), matching actual fine MC33/reconstructed crossings.
        std::array<std::optional<SurfaceVertex>,12> FineCrossings;
        bool ReverseWinding{};
    };
    [[nodiscard]] SurfaceStatus BuildTransitionCell(const TransitionCellInput&Input,
        const SurfaceLimits&Limits,SurfaceMesh&Output,std::stop_token Stop={});
}
