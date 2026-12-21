// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

// Frozen pre-index selection algorithm for valid-input parity controls. This
// intentionally retains the original repeated required/forced scans. It is a
// test oracle, never a second production planner or a source of readiness.
namespace gargantuan::terrain::test {
    inline ExteriorHeightPlan ReferenceExteriorHeightPlan(const ExteriorHeightDefinition&D,GridSpec Grid,WorldPoint Eye,double Distance,
        std::span<const ExteriorHeightKey>Required,std::span<const ExteriorHeightKey>Forced,std::size_t MaximumLeaves,std::size_t MaximumRecords){
        const auto Floor=[](std::int64_t A,std::int64_t B){return A/B-(A%B<0);};
        const auto Intersects=[&](ExteriorHeightKey K){const auto S=K.Span();return K.X*S<D.MaxXExclusive&&(K.X+1)*S>D.MinX&&K.Z*S<D.MaxZExclusive&&(K.Z+1)*S>D.MinZ;};
        const auto Spacing=Grid.GetSpacing();const auto MinX=std::max(double(D.MinX),(Eye.X-Distance)/Spacing),MinZ=std::max(double(D.MinZ),(Eye.Z-Distance)/Spacing);
        const auto MaxX=std::min(double(D.MaxXExclusive),(Eye.X+Distance)/Spacing),MaxZ=std::min(double(D.MaxZExclusive),(Eye.Z+Distance)/Spacing);
        ExteriorHeightPlan P;if(MinX>=MaxX||MinZ>=MaxZ)return P;
        std::uint8_t Level{};while(Level<6&&32*(1LL<<Level)*Spacing<Distance)++Level;const auto Span=32*(1LL<<Level);
        std::set<ExteriorHeightKey>Leaves;
        const auto LoX=std::int64_t(std::floor(MinX/Span)),LoZ=std::int64_t(std::floor(MinZ/Span));
        const auto HiX=std::int64_t(std::ceil(MaxX/Span))-1,HiZ=std::int64_t(std::ceil(MaxZ/Span))-1;
        for(auto X=LoX;X<=HiX;++X)for(auto Z=LoZ;Z<=HiZ;++Z){const ExteriorHeightKey K{X,Z,Level};Leaves.insert(K);P.Roots.push_back(K);}
        P.Records=Leaves.size();
        for(;;){
            const auto At=std::ranges::find_if(Leaves,[&](auto K){return K.Level&&
                (std::ranges::any_of(Required,[&](auto R){return K.Contains(R)&&Intersects(R);})||
                 std::ranges::any_of(Forced,[&](auto R){return K.Contains(R)&&Intersects(R);}));});
            if(At==Leaves.end())break;
            std::set<ExteriorHeightKey>Split{*At};std::vector<ExteriorHeightKey>Queue{*At};
            for(std::size_t I=0;I<Queue.size();++I)for(auto C:Queue[I].Children())for(unsigned L=C.Level+2;L<=6;++L){
                const std::int64_t F=1LL<<(L-C.Level),BX=Floor(C.X,F),BZ=Floor(C.Z,F);
                for(auto X:{BX-1,BX,BX+1})for(auto Z:{BZ-1,BZ,BZ+1}){const ExteriorHeightKey K{X,Z,std::uint8_t(L)};
                    if(!Leaves.contains(K)||Split.contains(K))continue;const auto A=C.Span(),B=K.Span();
                    if(C.X*A>K.X*B+B||K.X*B>C.X*A+A||C.Z*A>K.Z*B+B||K.Z*B>C.Z*A+A)continue;
                    Split.insert(K);Queue.push_back(K);
                }
            }
            if(Split.size()>(MaximumLeaves-Leaves.size())/3||Split.size()>(MaximumRecords-P.Records)/4){P.RequiredComplete=false;P.CapacityLimited=true;break;}
            for(auto K:Split){Leaves.erase(K);for(auto C:K.Children())Leaves.insert(C);}P.Records+=4*Split.size();
        }
        for(auto K:Leaves)P.Leaves.push_back({K,std::ranges::any_of(Required,[&](auto R){return K.Contains(R)&&Intersects(R);})});
        return P;
    }
}
