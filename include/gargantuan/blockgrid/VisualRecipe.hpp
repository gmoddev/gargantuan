#pragma once
#include "gargantuan/blockgrid/VisualSource.hpp"
#include <expected>
#include <stop_token>

namespace gargantuan::blockgrid {
    [[nodiscard]] std::expected<std::vector<VisualFeature>,std::string> PrepareAuthoredVisual(
        const Field &Snapshot,VisualTileKey Key,std::stop_token Stop,std::size_t MaximumParts=32768);
    // Immutable metadata/input only. A worker never consults a DataModel, live
    // BlockGrid or renderer. The fixed work bound includes its spatial index.
    [[nodiscard]] std::expected<std::vector<VisualFeature>,std::string> PrepareVisualRecipe(
        const Field &Definitions,const VisualSourceTile &Tile,std::stop_token Stop,
        std::size_t WorkBudget=8*1024*1024);
}
