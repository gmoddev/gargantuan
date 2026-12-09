#pragma once
#include "terrain/SourceVisualFrontier.hpp"

namespace gargantuan::terrain::test {
    inline bool ReferenceFrontierOverlap(VisualTileKey A,VisualTileKey B){
        const auto S=A.Span(),T=B.Span();
        return A.X*S<(B.X+1)*T&&B.X*T<(A.X+1)*S&&A.Z*S<(B.Z+1)*T&&B.Z*T<(A.Z+1)*S;
    }
    // Frozen 132ed2e6 ExteriorFrontierSupport algorithm, with ONLY immutable
    // owner predicates supplied as callbacks. Keep this scan independent of
    // the production index/worklist and preserve the original phase/order.
    template<class Facts>
    bool ReferenceFrontierSupport(const SourceVisualFrontierInput&I,VisualTileKey Seed,
        VisualPublicationCover&Cover,std::vector<ExteriorHeightKey>*SelectedDomains,Facts&&State,
        SourceVisualFrontierWork*Observed=nullptr){
        SourceVisualFrontierWork Work;
        std::set<VisualTileKey>New;
        std::set<ExteriorHeightKey>Domains;
        const auto AddDomain=[&](const SampleBox&D){
            Domains.insert({D.Min.X/32,D.Min.Z/32,0});
            for(const auto&K:I.Volumes){++Work.VolumeCandidates;if(GetExteriorVolumeIntersection(K,D))New.insert(K);}
        };
        const auto Overlaps=[&](VisualTileKey Old){
            for(const auto&K:New)if(K.Kind==VisualTileKind::ExteriorHeight&&K!=Old&&ReferenceFrontierOverlap(K,Old))return true;
            for(const auto&D:I.Domains){++Work.DomainCandidates;if(Domains.contains({D.Min.X/32,D.Min.Z/32,0})){
                const VisualTileKey K{D.Min.X/32,0,D.Min.Z/32,0};
                if(Old.Kind==VisualTileKind::ExteriorHeight?ReferenceFrontierOverlap(K,Old):bool(GetExteriorVolumeIntersection(Old,D)))return true;
            }}
            return false;
        };
        if(Seed.Kind==VisualTileKind::ExteriorHeight){
            if(!std::ranges::binary_search(I.Heights,Seed))return false;New.insert(Seed);
        }else{
            const auto At=std::ranges::find_if(I.Domains,[&](const auto&D){return D.Min.X==Seed.X*32&&D.Min.Z==Seed.Z*32;});
            if(At==I.Domains.end())return false;AddDomain(*At);
        }
        for(std::size_t Round=0;;++Round){
            if(Round>I.Heights.size()+I.Volumes.size()+I.Domains.size()+I.Published.size())return false;
            const auto Size=New.size()+Domains.size();
            for(auto At=New.begin();At!=New.end();++At){const auto K=*At;++Work.NewVisits;
                if(K.Kind==VisualTileKind::Volume){
                    if(!State.NoDraw(K))for(const auto&D:I.Domains){++Work.DomainCandidates;if(GetExteriorVolumeIntersection(K,D))AddDomain(D);}
                }else if(!State.Require(K,[&](auto V){New.insert(V);}))return false;
            }
            for(const auto&Old:I.Published){++Work.OldVisits;
                const bool Keep=State.Keep(Old),Unchanged=New.contains(Old)&&State.Same(Old);
                bool Replace=!Keep||(!Unchanged&&Overlaps(Old));
                if(Old.Kind==VisualTileKind::ExteriorHeight)
                    for(const auto&V:I.PublishedVolumeUsers)if(V.second==Old&&New.contains(V.first)&&!State.Keep(V.first))Replace=true;
                for(const auto&K:New){if(K==Old){Replace|=!Keep;continue;}
                    if(Old.Kind==VisualTileKind::ExteriorHeight&&K.Kind==VisualTileKind::ExteriorHeight&&
                        SourceVisualHeightTouches(K,Old)&&State.Reject(K,Old))Replace=true;
                }
                if(!Replace)continue;
                for(const auto&K:I.Heights){++Work.HeightCandidates;if(ReferenceFrontierOverlap(K,Old))New.insert(K);}
                for(const auto&D:I.Domains){++Work.DomainCandidates;const VisualTileKey K{D.Min.X/32,0,D.Min.Z/32,0};
                    if(Old.Kind==VisualTileKind::ExteriorHeight?ReferenceFrontierOverlap(K,Old):bool(GetExteriorVolumeIntersection(Old,D)))AddDomain(D);
                }
            }
            if(New.size()+Domains.size()==Size)break;
        }
        for(const auto&K:I.Published)if(State.Keep(K)&&!New.contains(K)&&!Overlaps(K)){Cover.Wanted.insert(K);Cover.Retained.insert(K);}
        for(const auto&K:New){Cover.Wanted.insert(K);if(State.Same(K))Cover.Retained.insert(K);}
        if(SelectedDomains)SelectedDomains->assign(Domains.begin(),Domains.end());
        if(Observed)*Observed=Work;
        return !Cover.Wanted.empty();
    }
}
