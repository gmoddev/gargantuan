#pragma once
#include "gargantuan/runtime/VisualTile.hpp"
#include "gargantuan/terrain/Surface.hpp"
#include <functional>
#include <optional>
namespace gargantuan::terrain {
    using VisualSampleReader=std::function<std::optional<Sample>(SamplePoint)>;
    // Recover exact canonical crossings along coarse edges instead of treating
    // saturated SDF endpoints as long-edge midpoints. Topology stays unchanged;
    // orientation/degeneracy rejection preserves Output transactionally.
    [[nodiscard]] SurfaceStatus ReconstructVisualEdges(const SurfaceMesh&Source,
        VisualTileKey Key,GridSpec Grid,const VisualSampleReader&Read,
        SurfaceMesh&Output,std::stop_token Stop={});
}
