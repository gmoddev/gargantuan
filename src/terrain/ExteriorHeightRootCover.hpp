#pragma once
#include "gargantuan/terrain/ExteriorHeightSource.hpp"
#include "gargantuan/runtime/VisualTile.hpp"
#include <array>
#include <cstdint>
#include <span>

namespace gargantuan::terrain {
    // Structural 2D coverage only. No source, quality, readiness or authority
    // follows from this result. The owner separately proves every selected leaf.
    inline bool HasExteriorHeightRootCover(ExteriorHeightKey Root,std::span<const ExteriorHeightLeaf>Leaves)noexcept{
        if(!Root.IsValid())return false;
        constexpr unsigned MaximumCells=1u<<VisualTileKey::MaximumLevel;
        static_assert(MaximumCells==64);
        std::array<std::uint64_t,MaximumCells>Rows{};
        const auto Cells=1u<<Root.Level;
        for(const auto&L:Leaves){
            if(!L.Key.IsValid())return false;
            if(!Root.Contains(L.Key)){if(L.Key.Contains(Root))return false;continue;}
            if(L.VolumeFallback)return false;
            const auto Width=1u<<L.Key.Level;
            const auto X=unsigned((L.Key.X*L.Key.Span()-Root.X*Root.Span())/32);
            const auto Z=unsigned((L.Key.Z*L.Key.Span()-Root.Z*Root.Span())/32);
            if(X+Width>Cells||Z+Width>Cells)return false;
            const auto Bits=Width==64?UINT64_MAX:((std::uint64_t{1}<<Width)-1)<<X;
            for(auto Y=Z;Y<Z+Width;++Y){if(Rows[Y]&Bits)return false;Rows[Y]|=Bits;}
        }
        const auto Full=Cells==64?UINT64_MAX:(std::uint64_t{1}<<Cells)-1;
        for(unsigned Z=0;Z<Cells;++Z)if(Rows[Z]!=Full)return false;
        return true;
    }
}
