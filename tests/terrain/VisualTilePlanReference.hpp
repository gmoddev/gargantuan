#pragma once
#include "gargantuan/runtime/VisualTile.hpp"

namespace gargantuan::terrain::testing {
    // Frozen pre-optimization planner: exact differential oracle, not used by runtime.
    struct ReferenceVisualTilePlan {
        std::vector<VisualTileKey> Roots;
        std::vector<VisualTileKey> Leaves;
        // Zero-triangle derived representations, certified by completed native
        // extraction. These are compact coverage facts, never canonical air.
        std::vector<VisualTileKey> EmptyLeaves;
        std::vector<VisualTileKey> RequiredParents;
        bool CapacityLimited{};
        bool RequiredComplete{true};
        bool RefinementComplete{true};
        // Complete root coverage is established first. Refinement replaces one
        // parent with all eight children, never a sparse selection of patches.
        // A runtime keeps its ready parent until its complete child cohort is
        // admitted; plan construction itself grants no readiness.
        [[nodiscard]] static std::optional<ReferenceVisualTilePlan> Build(glm::dvec3 Position,
            double Distance,double Spacing,std::size_t MaximumLeaves=192,
            std::span<const VisualTileKey> Refine={},std::span<const VisualTileKey> RequiredFine={},
            const std::function<bool(VisualTileKey,VisualTileKey)>&NeedsBalance={},
            const std::function<bool(VisualTileKey)>&CertifiedEmpty={},
            std::size_t MaximumOptionalSplits=std::numeric_limits<std::size_t>::max(),
            std::size_t MaximumRecords=256,std::size_t MaximumCertificates=512,bool CompleteForced=false) {
            if(!std::isfinite(Position.x)||!std::isfinite(Position.y)||!std::isfinite(Position.z)||
                !std::isfinite(Distance)||Distance<32||Distance>4096||!std::isfinite(Spacing)||
                Spacing<.5||Spacing>2||MaximumLeaves<8||MaximumLeaves>1024||
                MaximumRecords<8||MaximumRecords>1536||MaximumCertificates<8||MaximumCertificates>2048)return {};
            if(RequiredFine.size()>3072||std::ranges::any_of(RequiredFine,[](const auto&K){return !K.IsValid()||K.Level!=0;}))return {};
            std::uint8_t RootLevel=0;
            // A mandatory canonical collar should not spend its bounded leaf
            // budget refining large root volumes outside the requested view.
            // The tighter roots still cover the complete requested cube, with
            // at most27 roots, and retain whole child cohorts at every split.
            const auto RootDistance=RequiredFine.empty()?Distance*2:Distance;
            while(RootLevel<VisualTileKey::MaximumLevel&&32.0*(1LL<<RootLevel)*Spacing<RootDistance)++RootLevel;
            const auto Span=32.0*(1LL<<RootLevel)*Spacing;
            // At most27 root tiles cover the requested axis-aligned volume.
            const auto Low=glm::floor((Position-glm::dvec3(Distance))/Span);
            const auto High=glm::floor((Position+glm::dvec3(Distance))/Span);
            if(glm::any(glm::greaterThan(High-Low,glm::dvec3(2))))return {};
            ReferenceVisualTilePlan Result;
            for(auto Z=Low.z;Z<=High.z;++Z)for(auto Y=Low.y;Y<=High.y;++Y)for(auto X=Low.x;X<=High.x;++X){
                if(std::abs(X)>VisualTileKey::CoordinateLimit||std::abs(Y)>VisualTileKey::CoordinateLimit||std::abs(Z)>VisualTileKey::CoordinateLimit)return {};
                VisualTileKey Key{std::int64_t(X),std::int64_t(Y),std::int64_t(Z),RootLevel};
                if(!Key.IsValid())return {};
                Result.Roots.push_back(Key);
            }
            if(Result.Roots.size()>MaximumLeaves)return {};
            Result.Leaves=Result.Roots;
            const auto Empty=[&](VisualTileKey K){return CertifiedEmpty&&CertifiedEmpty(K);};
            const auto Counts=[&]{std::array<std::size_t,2>C{};for(const auto&K:Result.Leaves)++C[Empty(K)];return C;};
            auto Records=Counts()[0];
            std::size_t OptionalSplits{};
            for(;;){
                std::vector<bool> Mandatory(Result.Leaves.size());
                const auto Mark=[&](auto&&Self,std::size_t I)->void{
                    if(Mandatory[I])return;Mandatory[I]=true;
                    for(std::size_t J=0;J<Result.Leaves.size();++J)
                        if(Result.Leaves[J].Level>Result.Leaves[I].Level&&Result.Leaves[I].Touches(Result.Leaves[J])&&(!NeedsBalance||NeedsBalance(Result.Leaves[I],Result.Leaves[J])))Self(Self,J);
                };
                for(std::size_t I=0;I<Result.Leaves.size();++I)if(Result.Leaves[I].Level&&
                    std::ranges::any_of(RequiredFine,[&](const auto&F){return Result.Leaves[I].Contains(F);}))Mark(Mark,I);
                // Intentional product correction is independently expressed
                // using the original all-leaf scans; false retains the oracle.
                std::vector<bool> ForcedMandatory(Result.Leaves.size());
                const auto MarkForced=[&](auto&&Self,std::size_t I)->void{
                    if(ForcedMandatory[I])return;ForcedMandatory[I]=true;
                    for(std::size_t J=0;J<Result.Leaves.size();++J)
                        if(Result.Leaves[J].Level>Result.Leaves[I].Level&&Result.Leaves[I].Touches(Result.Leaves[J])&&(!NeedsBalance||NeedsBalance(Result.Leaves[I],Result.Leaves[J])))Self(Self,J);
                };
                if(CompleteForced)for(std::size_t I=0;I<Result.Leaves.size();++I)if(Result.Leaves[I].Level&&
                    std::ranges::any_of(Refine,[&](const auto&F){return Result.Leaves[I].Contains(F)||(Result.Leaves[I].Level>F.Level&&Result.Leaves[I].Touches(F));}))MarkForced(MarkForced,I);
                std::optional<std::size_t> Selected;double Best=std::numeric_limits<double>::infinity();
                for(std::size_t I=0;I<Result.Leaves.size();++I){
                    const auto &Key=Result.Leaves[I];if(!Key.Level)continue;
                    if(std::ranges::any_of(Result.Leaves,[&](const auto&Other){return Other.Level>Key.Level&&Key.Touches(Other)&&(!NeedsBalance||NeedsBalance(Key,Other));}))continue;
                    const auto TileSpan=Key.Span()*Spacing;
                    const auto Delta=glm::max(glm::abs(Position-(Key.Minimum(Spacing)+glm::dvec3(TileSpan*.5)))-glm::dvec3(TileSpan*.5),glm::dvec3(0));
                    const bool Required=ForcedMandatory[I]||std::ranges::any_of(Refine,[&](const auto&F){return Key.Contains(F)||(Key.Level>F.Level&&Key.Touches(F));});
                    if(!Mandatory[I]&&!Required&&OptionalSplits==MaximumOptionalSplits)continue;
                    if(Empty(Key)&&!Mandatory[I]&&!Required)continue;
                    const auto Score=Mandatory[I]?-2000.0-Key.Level:Required?-1000.0-Key.Level:glm::length(Delta)/TileSpan;
                    if(Score<1.5&&(Score<Best||(Score==Best&&(!Selected||Key<Result.Leaves[*Selected])))){Selected=I;Best=Score;}
                }
                if(!Selected)break;
                const auto Children=Result.Leaves[*Selected].Children();
                auto Cost=Counts();--Cost[Empty(Result.Leaves[*Selected])];for(const auto&K:Children)++Cost[Empty(K)];
                auto NextRecords=Records+Empty(Result.Leaves[*Selected]);for(const auto&K:Children)NextRecords+=!Empty(K);
                if(Cost[0]>MaximumLeaves||Cost[1]>MaximumCertificates||(CertifiedEmpty&&(NextRecords>MaximumRecords||NextRecords+Cost[1]>MaximumCertificates))){Result.CapacityLimited=true;break;}
                Records=NextRecords;
                const bool Required=ForcedMandatory[*Selected]||std::ranges::any_of(Refine,[&](const auto&F){return Result.Leaves[*Selected].Contains(F)||(Result.Leaves[*Selected].Level>F.Level&&Result.Leaves[*Selected].Touches(F));});
                if(!Mandatory[*Selected]&&!Required)++OptionalSplits;
                if(Mandatory[*Selected]||ForcedMandatory[*Selected])Result.RequiredParents.push_back(Result.Leaves[*Selected]);
                Result.Leaves.erase(Result.Leaves.begin()+*Selected);
                Result.Leaves.insert(Result.Leaves.end(),Children.begin(),Children.end());
            }
            for(const auto&F:RequiredFine)if(std::ranges::any_of(Result.Roots,[&](const auto&R){return R.Contains(F);})&&
                std::ranges::none_of(Result.Leaves,[&](const auto&K){return K==F;}))Result.RequiredComplete=false;
            for(const auto&F:Refine)if(F.Level&&std::ranges::any_of(Result.Roots,[&](const auto&R){return R.Contains(F);})&&
                std::ranges::any_of(Result.Leaves,[&](const auto&K){return K.Contains(F);}))Result.RefinementComplete=false;
            for(const auto&K:Result.Leaves)if(Empty(K))Result.EmptyLeaves.push_back(K);
            std::erase_if(Result.Leaves,Empty);
            std::ranges::sort(Result.EmptyLeaves);
            std::ranges::sort(Result.Roots);std::ranges::sort(Result.Leaves);
            return Result;
        }
    };
}

