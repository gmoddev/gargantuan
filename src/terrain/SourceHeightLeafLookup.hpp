#pragma once
#include "gargantuan/terrain/ExteriorHeightSource.hpp"
#include <algorithm>
#include <span>

namespace gargantuan::terrain {
    // Borrowed operation-local structural lookup only. It certifies neither
    // source readiness nor geometry. Invalid/unordered/duplicate charts retain
    // the original complete predicate; no persistent index or allocation.
    class SourceHeightLeafLookup {
        std::span<const ExteriorHeightLeaf> Leaves;
        unsigned Levels{};
        bool Indexed{};
    public:
        explicit SourceHeightLeafLookup(std::span<const ExteriorHeightLeaf> Values):Leaves(Values),Indexed(true){
            for(std::size_t N=0;N<Leaves.size();++N){const auto&L=Leaves[N];
                if(!L.Key.IsValid()||(N&&!(Leaves[N-1].Key<L.Key))){Indexed=false;break;}
                if(!L.VolumeFallback&&L.Key.Level)Levels|=1u<<L.Key.Level;
            }
        }
        bool CoarseContains(ExteriorHeightKey Key)const noexcept{
            if(!Indexed||!Key.IsValid()||Key.Level)
                return std::ranges::any_of(Leaves,[&](const auto&L){return !L.VolumeFallback&&L.Key.Level&&L.Key.Contains(Key);});
            const auto Floor=[](std::int64_t V,std::int64_t D){return V/D-(V%D<0);};
            for(unsigned Level=1;Level<=6;++Level)if(Levels&(1u<<Level)){
                const auto Scale=std::int64_t{1}<<Level;
                const ExteriorHeightKey Parent{Floor(Key.X,Scale),Floor(Key.Z,Scale),std::uint8_t(Level)};
                const auto At=std::ranges::lower_bound(Leaves,Parent,{},&ExteriorHeightLeaf::Key);
                if(At!=Leaves.end()&&At->Key==Parent&&!At->VolumeFallback&&At->Key.Contains(Key))return true;
            }
            return false;
        }
    };
    static_assert(sizeof(SourceHeightLeafLookup)<=32);
}
