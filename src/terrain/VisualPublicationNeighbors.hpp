#pragma once
#include "gargantuan/runtime/VisualTile.hpp"

namespace gargantuan::terrain {
    // A dyadic tile face can be covered by at most one tile at the next
    // coarser level. This computes its identity only; membership, source
    // certificates and transition compatibility remain publication checks.
    inline std::optional<VisualTileKey> GetVisualCoveringCoarseNeighbor(VisualTileKey Key,unsigned Face) noexcept {
        if(!Key.IsValid()||Key.Kind!=VisualTileKind::Volume||Face>=6||Key.Level==VisualTileKey::MaximumLevel)return {};
        auto Adjacent=std::array{Key.X,Key.Y,Key.Z};
        Adjacent[Face/2]+=(Face&1)?1:-1;
        const auto Half=[](std::int64_t Value){return Value/2-(Value%2<0);};
        const VisualTileKey Other{Half(Adjacent[0]),Half(Adjacent[1]),Half(Adjacent[2]),std::uint8_t(Key.Level+1)};
        if(!Other.IsValid())return {};
        const std::array Low{Key.X*Key.Span(),Key.Y*Key.Span(),Key.Z*Key.Span()};
        const std::array Next{Other.X*Other.Span(),Other.Y*Other.Span(),Other.Z*Other.Span()};
        const auto Axis=Face/2;
        if(Face&1?Low[Axis]+Key.Span()!=Next[Axis]:Low[Axis]!=Next[Axis]+Other.Span())return {};
        return Other;
    }
}
