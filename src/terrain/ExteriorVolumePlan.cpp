#include "terrain/ExteriorVolumePlan.hpp"
#include "terrain/ThroughputTrace.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <set>

namespace gargantuan::terrain {
    namespace {
        using Failure=ExteriorVolumePlanFailure;
        std::int64_t Floor(std::int64_t A,std::int64_t B){return A/B-(A%B<0);}
        bool ValidVolume(VisualTileKey K){return K.IsValid()&&K.Kind==VisualTileKind::Volume;}
        std::uint64_t DomainVolume(const SampleBox&D){return std::uint64_t(D.MaxExclusive.X-D.Min.X)*
            std::uint64_t(D.MaxExclusive.Y-D.Min.Y)*std::uint64_t(D.MaxExclusive.Z-D.Min.Z);}
    }
    std::uint64_t GetExteriorVolumeIntersection(VisualTileKey K,const SampleBox&D)noexcept{
        if(!ValidVolume(K))return 0;
        const auto N=K.Span();const std::array A{K.X*N,K.Y*N,K.Z*N},Low{D.Min.X,D.Min.Y,D.Min.Z},High{D.MaxExclusive.X,D.MaxExclusive.Y,D.MaxExclusive.Z};
        std::uint64_t V=1;for(unsigned I=0;I<3;++I){const auto L=std::max(A[I],Low[I]),H=std::min(A[I]+N,High[I]);if(L>=H)return 0;V*=std::uint64_t(H-L);}return V;
    }
    std::size_t GetExteriorVolumePlanWorkBytes(std::size_t Leaves,std::size_t Records)noexcept{
        if(!Leaves||Leaves>2048||!Records||Records>3072)return std::numeric_limits<std::size_t>::max();
        // Old owner graph is additional. Bounds live nodes/split transaction,
        // output vectors and input-island staging including growth overlap.
        return Records*4*(sizeof(VisualTileKey)+8*sizeof(void*))+Leaves*2*sizeof(VisualTileKey)+
            1024*sizeof(SampleBox)+65536+
            (3072+2048)*VisualTileKey::MaximumLevel*sizeof(VisualTileKey);
    }
    std::expected<ExteriorVolumePlan,Failure>BuildExteriorVolumePlan(const ExteriorHeightPlan&Height,GridSpec Grid,WorldPoint Eye,double Distance,
        std::span<const VisualTileKey>Required,std::span<const VisualTileKey>Forced,std::size_t MaximumLeaves,std::size_t MaximumRecords,
        std::size_t Work,const std::function<bool(VisualTileKey,VisualTileKey)>&NeedsBalance,std::stop_token Stop)try{
        trace::Scope PlanTrace("ExteriorVolumeDemandPlan",MaximumLeaves,MaximumRecords,Required.size(),Forced.size(),0,Work);
        const auto Needed=GetExteriorVolumePlanWorkBytes(MaximumLeaves,MaximumRecords);
        if(Needed==SIZE_MAX||!Grid.IsValid()||!Height.RequiredComplete||Height.Leaves.size()>2048||Required.size()>3072||Forced.size()>2048||
            !std::isfinite(Eye.X)||!std::isfinite(Eye.Y)||!std::isfinite(Eye.Z)||!std::isfinite(Distance)||Distance<32||Distance>4096||
            std::ranges::any_of(Required,[](auto K){return !ValidVolume(K)||K.Level;})||
            std::ranges::any_of(Forced,[](auto K){return !ValidVolume(K)||!K.Level;}))return std::unexpected(Failure::InvalidInput);
        if(Work<Needed)return std::unexpected(Failure::WorkLimit);
        if(Stop.stop_requested())return std::unexpected(Failure::Canceled);
        // Enclose the requested interval for the ENTIRE current observer cell,
        // including its upper endpoint. Caching by that cell is then sound even
        // when motion starts exactly on its lower boundary. Additional fringe
        // remains retained volume demand, never inferred air.
        const auto Spacing=Grid.GetSpacing(),Cell=32*std::floor(Eye.Y/(32*Spacing));
        const auto LowY=32*std::floor((Cell*Spacing-Distance)/(32*Spacing)),HighY=32*std::ceil(((Cell+32)*Spacing+Distance)/(32*Spacing));
        const auto Limit=MaximumSampleCoordinate*Spacing;
        if(std::abs(Eye.X)>Limit||std::abs(Eye.Y)>Limit||std::abs(Eye.Z)>Limit||LowY<-MaximumSampleCoordinate||HighY>MaximumSampleCoordinate+1||LowY>=HighY)return std::unexpected(Failure::InvalidInput);
        ExteriorVolumePlan P;P.Domains.reserve(Height.Leaves.size());std::set<ExteriorHeightKey>Islands;
        for(const auto&L:Height.Leaves){if(!L.Key.IsValid())return std::unexpected(Failure::InvalidInput);if(!L.VolumeFallback)continue;
            if(L.Key.Level||!Islands.insert(L.Key).second)return std::unexpected(Failure::InvalidInput);
            if(P.Domains.size()==1024)return std::unexpected(Failure::WorkLimit);
            P.Domains.push_back({{L.Key.X*32,std::int64_t(LowY),L.Key.Z*32},{(L.Key.X+1)*32,std::int64_t(HighY),(L.Key.Z+1)*32}});}
        if(P.Domains.empty())return P;
        const auto Intersects=[&](VisualTileKey K){return std::ranges::any_of(P.Domains,[&](const auto&D){return GetExteriorVolumeIntersection(K,D)>0;});};
        std::uint8_t Level{};while(Level<6&&32*(1LL<<Level)*Spacing<Distance)++Level;const auto Span=32*(1LL<<Level);
        std::set<VisualTileKey>Leaves;
        for(const auto&D:P.Domains)for(auto Z=Floor(D.Min.Z,Span);Z<=Floor(D.MaxExclusive.Z-1,Span);++Z)
            for(auto Y=Floor(D.Min.Y,Span);Y<=Floor(D.MaxExclusive.Y-1,Span);++Y)
                for(auto X=Floor(D.Min.X,Span);X<=Floor(D.MaxExclusive.X-1,Span);++X){
                    const VisualTileKey K{X,Y,Z,Level};if(!ValidVolume(K))return std::unexpected(Failure::InvalidInput);
                    if(!Leaves.contains(K)){if(Leaves.size()==MaximumLeaves||Leaves.size()==MaximumRecords)return std::unexpected(Failure::WorkLimit);Leaves.insert(K);}}
        P.Roots.assign(Leaves.begin(),Leaves.end());P.Records=Leaves.size();
        // Exact dyadic ancestor membership replaces repeated full required /
        // forced scans. Intersects is evaluated against the same full-Y
        // domains before indexing. Ordered leaf choice and balancing remain
        // unchanged; no dependency or readiness fact survives this call.
        const auto Ancestors=[&](std::span<const VisualTileKey>Keys,bool Canonical){
            std::vector<VisualTileKey>Out;Out.reserve(Keys.size()*VisualTileKey::MaximumLevel);
            for(auto K:Keys)if(Intersects(K)){
                if(!Canonical)Out.push_back(K);
                while(K.Level<VisualTileKey::MaximumLevel){
                    K={Floor(K.X,2),Floor(K.Y,2),Floor(K.Z,2),std::uint8_t(K.Level+1)};
                    Out.push_back(K);
                }
            }
            std::ranges::sort(Out);Out.erase(std::unique(Out.begin(),Out.end()),Out.end());return Out;
        };
        const auto RequiredAncestors=Ancestors(Required,true),ForcedAncestors=Ancestors(Forced,false);
        const auto Mandatory=[&](VisualTileKey K,bool Canonical){return K.Level&&std::ranges::binary_search(Canonical?RequiredAncestors:ForcedAncestors,K);};
        for(;;){
            if(Stop.stop_requested())return std::unexpected(Failure::Canceled);
            auto At=std::ranges::find_if(Leaves,[&](auto K){return Mandatory(K,true);});
            if(At==Leaves.end())At=std::ranges::find_if(Leaves,[&](auto K){return Mandatory(K,false);});
            if(At==Leaves.end())break;
            std::set<VisualTileKey>Split{*At};std::vector<VisualTileKey>Queue{*At};
            for(std::size_t I=0;I<Queue.size();++I)for(auto C:Queue[I].Children())if(Intersects(C))
                for(unsigned L=C.Level+2;L<=6;++L){const auto F=1LL<<(L-C.Level);const auto X=Floor(C.X,F),Y=Floor(C.Y,F),Z=Floor(C.Z,F);
                    for(auto A:{X-1,X,X+1})for(auto B:{Y-1,Y,Y+1})for(auto E:{Z-1,Z,Z+1}){
                        const VisualTileKey K{A,B,E,std::uint8_t(L)};
                        if(!Leaves.contains(K)||Split.contains(K)||!C.Touches(K)||(NeedsBalance&&!NeedsBalance(C,K)))continue;
                        Split.insert(K);Queue.push_back(K);
                    }}
            std::size_t Added{},Excluded{};
            for(auto K:Split)for(auto C:K.Children()){if(Intersects(C))++Added;else ++Excluded;}
            if(Added>MaximumRecords-P.Records||Added-Split.size()>MaximumLeaves-Leaves.size()){
                P.RequiredComplete=false;P.CapacityLimited=true;break;}
            for(auto K:Split){Leaves.erase(K);for(auto C:K.Children())if(Intersects(C))Leaves.insert(C);}
            P.Records+=Added;P.ExcludedChildren+=Excluded;
        }
        P.Leaves.assign(Leaves.begin(),Leaves.end());return P;
    }catch(const std::bad_alloc&){return std::unexpected(Failure::AllocationFailure);}
    bool IsExteriorVolumePartition(const ExteriorVolumePlan&P)noexcept{
        if(P.Domains.empty())return P.Roots.empty()&&P.Leaves.empty()&&P.Records==0;
        if(P.Domains.size()>1024||P.Leaves.size()>2048||P.Roots.size()>2048||P.Records>3072||P.Records<P.Leaves.size()||
            (!P.Domains.empty()&&(P.Roots.empty()||P.Leaves.empty())))return false;
        for(const auto&D:P.Domains){
            if(!IsValid(D.Min)||D.Min.X%32||D.Min.Z%32||D.MaxExclusive.X!=D.Min.X+32||D.MaxExclusive.Z!=D.Min.Z+32||
                D.MaxExclusive.X<=D.Min.X||D.MaxExclusive.Y<=D.Min.Y||D.MaxExclusive.Z<=D.Min.Z||
                D.MaxExclusive.X>MaximumSampleCoordinate+1||D.MaxExclusive.Y>MaximumSampleCoordinate+1||D.MaxExclusive.Z>MaximumSampleCoordinate+1)return false;
            std::uint64_t V{};for(const auto&K:P.Leaves){if(!ValidVolume(K))return false;V+=GetExteriorVolumeIntersection(K,D);}
            if(V!=DomainVolume(D))return false;
        }
        // Equal-sized, aligned XZ domains overlap iff their origins coincide;
        // their complete Y interval must be common. Preserve the original
        // proof with bounded stack scratch, independent of input order.
        std::array<std::pair<std::int64_t,std::int64_t>,1024>DomainOrigins;
        for(std::size_t N=0;N<P.Domains.size();++N){const auto&D=P.Domains[N];
            if(D.Min.Y!=P.Domains.front().Min.Y||D.MaxExclusive.Y!=P.Domains.front().MaxExclusive.Y)return false;
            DomainOrigins[N]={D.Min.X,D.Min.Z};
        }
        auto Origins=std::span(DomainOrigins).first(P.Domains.size());std::ranges::sort(Origins);
        if(std::adjacent_find(Origins.begin(),Origins.end())!=Origins.end())return false;
        for(const auto&K:P.Leaves)if(std::ranges::count_if(P.Roots,[&](auto R){return ValidVolume(R)&&R.Contains(K);})!=1)return false;
        // Distinct aligned dyadic cubes intersect in positive volume only by
        // containment. Find duplicates and every strict ancestor rather than
        // testing all pairs. This proves structure only, never native currentness.
        std::array<VisualTileKey,2048>LeafKeys;
        std::ranges::copy(P.Leaves,LeafKeys.begin());auto Keys=std::span(LeafKeys).first(P.Leaves.size());std::ranges::sort(Keys);
        if(std::adjacent_find(Keys.begin(),Keys.end())!=Keys.end())return false;
        for(auto K:Keys)while(K.Level<VisualTileKey::MaximumLevel){
            K={Floor(K.X,2),Floor(K.Y,2),Floor(K.Z,2),std::uint8_t(K.Level+1)};
            if(std::ranges::binary_search(Keys,K))return false;
        }
        return true;
    }
}
