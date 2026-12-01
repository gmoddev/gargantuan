#pragma once
#include "terrain/RenderStage.hpp"
#include "gargantuan/runtime/WorldVisualPolicy.hpp"
#include <algorithm>

namespace gargantuan::terrain {
    // Explicit optional profiles can use their selected Terrain reservation
    // alongside the unchanged fine guarantee. Legacy policies keep32MiB.
    // This is a converted CPU publication ceiling, not GPU/process memory.
    inline std::size_t GetCombinedTerrainRenderLimit(const WorldVisualPolicy*Policy) noexcept {
        if(!Policy||!Policy->Enabled||!Policy->TerrainLod||!Policy->HierarchicalTerrain||
            !Policy->TerrainResidentGeometryBudget||!Policy->IsValid())return RenderStage::MaximumBytes;
        return RenderStage::MaximumBytes+std::min(Policy->GetTerrainResidentGeometryBudget(),
            RenderStage::MaximumVisualTileBytes-RenderStage::MaximumBytes);
    }
}
