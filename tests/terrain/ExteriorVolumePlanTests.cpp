#include "terrain/ExteriorVolumePlan.hpp"
#include "terrain/ExteriorVolumeClips.hpp"
#include "ExteriorVolumePlanReference.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace gargantuan;using namespace gargantuan::terrain;
namespace {
    void Require(bool V,const char*M){if(!V)throw std::runtime_error(M);}
    template<class T,class E>T Take(std::expected<T,E>V){Require(V.has_value(),"mixed domain planning rejected");return std::move(*V);}
    void Domains(){
        ExteriorHeightDefinition D{ExteriorHeightProvider::Procedural,"domain-test",-8192,-8192,8192,8192,0,48,44,1.04,0,1,{}};
        std::vector<ExteriorHeightKey>Near;std::vector<VisualTileKey>Fine;
        for(std::int64_t X=-1;X<=1;++X)for(std::int64_t Z=-1;Z<=1;++Z){Near.push_back({X,Z,0});Fine.push_back({X,0,Z,0});}
        for(const auto Distance:{256.,512.,1024.}){
            const auto H=Take(BuildExteriorHeightPlan(D,{}, {0,32,0},Distance,Near,1024,1536,GetExteriorHeightPlanWorkBytes(1024,1536)));
            const auto Work=GetExteriorVolumePlanWorkBytes(1024,1536);
            const auto P=Take(BuildExteriorVolumePlan(H,{}, {0,32,0},Distance,Fine,{},1024,1536,Work));
            Require(P.RequiredComplete&&!P.CapacityLimited&&P.Domains.size()==9&&P.Leaves.size()<=1024&&P.Records<=1536&&P.ExcludedChildren,
                "restricted dyadic volume cover incomplete or silently retained full volume horizon");
            Require(IsExteriorVolumePartition(P),"outside-domain children were counted as missing volume or overlap");
            for(const auto&K:Fine)Require(std::ranges::find(P.Leaves,K)!=P.Leaves.end(),"canonical near interface lost exact level0 demand");
            for(const auto&A:P.Leaves){Require(A.Kind==VisualTileKind::Volume,"volume domain emitted height namespace");
                Require(std::ranges::any_of(P.Domains,[&](const auto&B){return GetExteriorVolumeIntersection(A,B)>0;}),"excluded child became a source/empty request");
                for(const auto&B:P.Leaves)if(A.Touches(B))Require(std::abs(int(A.Level)-int(B.Level))<=1,"restricted volume forest lost2:1 adjacency");}
            for(const auto&B:P.Domains){
                Require(B.Min.Y==32-std::int64_t(Distance)&&B.MaxExclusive.Y==64+std::int64_t(Distance),"height graph Y bounds erased requested whole-observer-cell cave/edited volume");
                std::uint64_t Sum{};
                for(const auto&K:P.Leaves){const auto N=K.Span();
                    const auto X=std::max<std::int64_t>(0,std::min((K.X+1)*N,B.MaxExclusive.X)-std::max(K.X*N,B.Min.X));
                    const auto Y=std::max<std::int64_t>(0,std::min((K.Y+1)*N,B.MaxExclusive.Y)-std::max(K.Y*N,B.Min.Y));
                    const auto Z=std::max<std::int64_t>(0,std::min((K.Z+1)*N,B.MaxExclusive.Z)-std::max(K.Z*N,B.Min.Z));Sum+=std::uint64_t(X)*Y*Z;}
                Require(Sum==32u*32u*std::uint64_t(2*Distance+32),"independent whole-observer-cell volume measure lost unknown vertical cells");
            }
            Require(P.Leaves.size()<Near.size()*std::size_t(2*Distance/32),"planner unnecessarily demanded canonical tiles through whole vertical columns");
            const auto Subcell=Take(BuildExteriorVolumePlan(H,{}, {0,33,0},Distance,Fine,{},1024,1536,Work));
            Require(IsExteriorVolumePartition(Subcell)&&Subcell.Domains.front().Min.Y<=33-Distance&&Subcell.Domains.front().MaxExclusive.Y>=33+Distance&&
                Subcell.Domains.front().Min.Y%32==0&&Subcell.Domains.front().MaxExclusive.Y%32==0,
                "fallback Y enclosure lost requested unknown volume or canonical-cell stability");
            const auto Boundary=Take(BuildExteriorVolumePlan(H,{}, {0,64,0},Distance,Fine,{},1024,1536,Work));
            const auto AfterBoundary=Take(BuildExteriorVolumePlan(H,{}, {0,64.1,0},Distance,Fine,{},1024,1536,Work));
            Require(Boundary.Domains.front().Min==AfterBoundary.Domains.front().Min&&Boundary.Domains.front().MaxExclusive==AfterBoundary.Domains.front().MaxExclusive&&
                Boundary.Domains.front().Min.Y<=64.1-Distance&&Boundary.Domains.front().MaxExclusive.Y>=64.1+Distance,
                "observer-cell cache lost requested Y fringe after exact-boundary motion");
            auto Broken=P;Broken.Leaves.pop_back();Require(!IsExteriorVolumePartition(Broken),"missing selected source volume passed partition proof");
            Broken=P;Broken.Leaves.push_back(Broken.Leaves.front());Require(!IsExteriorVolumePartition(Broken),"duplicate clipped volume overlap passed proof");
            const auto Low=Take(BuildExteriorVolumePlan(H,{}, {0,32,0},Distance,Fine,{},P.Roots.size(),P.Roots.size(),GetExteriorVolumePlanWorkBytes(P.Roots.size(),P.Roots.size())));
            Require(!Low.RequiredComplete&&Low.CapacityLimited&&IsExteriorVolumePartition(Low),"denied refinement lost old domain cover or certified canonical readiness");
            Require(!BuildExteriorVolumePlan(H,{}, {0,32,0},Distance,Fine,{},1024,1536,Work-1),"domain plan scratch guard ignored");
            std::stop_source Stop;Stop.request_stop();Require(!BuildExteriorVolumePlan(H,{}, {0,32,0},Distance,Fine,{},1024,1536,Work,{},Stop.get_token()),"canceled domain plan committed");
            std::cout<<"[Terrain:ExteriorVolumePlan] Distance="<<Distance<<" Domains="<<P.Domains.size()<<" Roots="<<P.Roots.size()<<" Leaves="<<P.Leaves.size()<<" Records="<<P.Records<<" Excluded="<<P.ExcludedChildren<<" Work="<<Work<<'\n';
        }
    }
    void HighDomainTier(){
        ExteriorHeightDefinition D{ExteriorHeightProvider::Procedural,"high-domain-test",-8192,-8192,8192,8192,0,48,44,1.04,0,1,{}};
        std::vector<ExteriorHeightKey>Near;std::vector<VisualTileKey>Fine;
        for(std::int64_t X=-11;X<11;++X)for(std::int64_t Z=-11;Z<11;++Z){Near.push_back({X,Z,0});Fine.push_back({X,0,Z,0});}
        const auto H=Take(BuildExteriorHeightPlan(D,{}, {0,0,0},1024,Near,2048,3072,GetExteriorHeightPlanWorkBytes(2048,3072)));
        Require(H.RequiredComplete&&!H.CapacityLimited,"high-domain control did not establish the complete exact height partition");
        const auto Low=Take(BuildExteriorVolumePlan(H,{}, {0,0,0},1024,Fine,{},1024,1536,GetExteriorVolumePlanWorkBytes(1024,1536)));
        Require(!Low.RequiredComplete&&Low.CapacityLimited&&IsExteriorVolumePartition(Low),"lower profile unexpectedly certified the dense full-Y closure");
        const auto Work=GetExteriorVolumePlanWorkBytes(2048,3072);
        const auto P=Take(BuildExteriorVolumePlan(H,{}, {0,0,0},1024,Fine,{},2048,3072,Work));
        Require(P.RequiredComplete&&!P.CapacityLimited&&P.Leaves.size()>1024&&P.Leaves.size()<=2048&&P.Records<=3072,
            "selected high profile did not complete the dense full-Y closure within its explicit limits");
        Require(IsExteriorVolumePartition(P)&&P.Domains.size()==Near.size(),"high tier omitted or overlapped canonical volume domains");
        for(const auto&K:Fine)Require(std::ranges::find(P.Leaves,K)!=P.Leaves.end(),"high tier omitted an exact canonical required tile");
        for(const auto&B:P.Domains){
            Require(B.Min.Y==-1024&&B.MaxExclusive.Y==1056,"high tier truncated unknown vertical support");
            std::uint64_t Sum{};for(const auto&K:P.Leaves)Sum+=GetExteriorVolumeIntersection(K,B);
            Require(Sum==32u*32u*2080u,"independent high-tier volume measure lost whole-observer-cell coverage");
        }
        Require(GetExteriorVolumePlanWorkBytes(2049,3072)==SIZE_MAX&&GetExteriorVolumePlanWorkBytes(2048,3073)==SIZE_MAX,"high planner absolute bounds were not enforced");
        Require(!BuildExteriorVolumePlan(H,{}, {0,0,0},1024,Fine,{},2048,3072,Work-1),"high planner admitted unreserved scratch");
        std::cout<<"[Terrain:ExteriorVolumePlan] High Domains="<<P.Domains.size()<<" Leaves="<<P.Leaves.size()<<" Records="<<P.Records<<" Work="<<Work<<'\n';
    }
    void IndexedPlannerParity(){
        ExteriorHeightDefinition D{ExteriorHeightProvider::Procedural,"volume-index-parity",-8192,-8192,8192,8192,0,48,44,1.04,0,1,{}};
        std::size_t Cases{};
        for(const auto Spacing:{.5,1.,2.})for(const auto Offset:{-7,0,5})for(const auto Distance:{256.,512.,1024.}){
            const GridSpec Grid{std::int8_t(Spacing==.5?-1:Spacing==2?1:0)};
            std::vector<ExteriorHeightKey>Near;std::vector<VisualTileKey>Fine,Forced;
            for(int X=-2;X<=2;++X)for(int Z=-2;Z<=2;++Z){Near.push_back({X+Offset,Z-Offset,0});Fine.push_back({X+Offset,-1,Z-Offset,0});}
            const WorldPoint Eye{Offset*32*Spacing,-11*Spacing,-Offset*32*Spacing};
            const auto H=Take(BuildExteriorHeightPlan(D,Grid,Eye,Distance,Near,2048,3072,GetExteriorHeightPlanWorkBytes(2048,3072)));
            Forced={{-3,-2,2,1},{2,0,-2,2},{0,0,0,6}};
            for(unsigned Mode=0;Mode<3;++Mode){
                const auto Balance=[&](auto A,auto B){return Mode!=1||((A.X+B.X+A.Y+B.Y)&1)==0;};
                const auto Leaves=Mode==2?64u:2048u,Records=Mode==2?80u:3072u;
                const auto Work=GetExteriorVolumePlanWorkBytes(Leaves,Records);
                const auto Actual=Take(BuildExteriorVolumePlan(H,Grid,Eye,Distance,Fine,Forced,Leaves,Records,Work,Balance));
                const auto Reference=Take(test::ReferenceExteriorVolumePlan(H,Grid,Eye,Distance,Fine,Forced,Leaves,Records,Work,Balance,{}));
                Require(Actual.Roots==Reference.Roots&&Actual.Leaves==Reference.Leaves&&Actual.Records==Reference.Records&&
                    Actual.ExcludedChildren==Reference.ExcludedChildren&&Actual.RequiredComplete==Reference.RequiredComplete&&
                    Actual.CapacityLimited==Reference.CapacityLimited&&Actual.Domains.size()==Reference.Domains.size(),"indexed volume planner changed ordered selection/partial failure");
                const auto Check=[&](const ExteriorVolumePlan&P){Require(IsExteriorVolumePartition(P)==test::ReferenceExteriorVolumePartition(P),"indexed structural partition differs from exhaustive oracle");};
                Check(Actual);auto Broken=Actual;
                if(!Broken.Leaves.empty()){
                    std::ranges::reverse(Broken.Leaves);Check(Broken);
                    const auto K=Broken.Leaves.front();Broken.Leaves.push_back(K);Check(Broken);
                    Broken=Actual;Broken.Leaves.front().Kind=VisualTileKind::ExteriorHeight;Check(Broken);
                    Broken=Actual;Broken.Leaves.pop_back();Check(Broken);
                    Broken=Actual;const auto Child=Broken.Leaves.front();
                    if(Child.Level<6){const auto Half=[](auto V){return V/2-(V%2<0);};
                        Broken.Leaves.push_back({Half(Child.X),Half(Child.Y),Half(Child.Z),std::uint8_t(Child.Level+1)});Check(Broken);}
                }
                if(Broken.Domains.size()>1){Broken=Actual;Broken.Domains.back()=Broken.Domains.front();Check(Broken);
                    Broken=Actual;++Broken.Domains.back().Min.Y;Check(Broken);}
                ++Cases;
            }
        }
        std::cout<<"[Terrain:ExteriorVolumePlan] Indexed exact planner/partition parity Cases="<<Cases<<'\n';
    }
    void ClipActualGeometry(){
        const VisualTileKey K{0,0,0,1};const std::array Domains{SampleBox{{0,-64,0},{32,64,32}}};
        const auto Work=GetExteriorVolumeClipWorkBytes();const auto Clips=Take(BuildExteriorVolumeClips(K,{},Domains,Work));
        Require(Clips.size()==2,"exact disjoint domain complement unexpectedly changed");
        SurfaceMesh Source;Source.Spacing=2;
        for(const auto P:std::array<SurfacePoint,6>{{{1,10,1},{1,10,20},{20,10,1},{40,10,40},{40,10,60},{60,10,40}}})
            Source.Vertices.push_back({P,{0,1,0},1});
        Source.Indices={0,1,2,3,4,5};SurfaceMesh Actual;
        Require(Take(SubtractExteriorVolumeCoverage(Source,Clips,{1024,64,256},Actual,{},1024*1024))&&Actual.Indices.size()==3&&Actual.Vertices.size()==3,
            "actual volume geometry was not clipped before mixed boundary capture");
        for(const auto&V:Actual.Vertices)Require(std::ranges::find(Source.Vertices,V)!=Source.Vertices.end()&&V.Position.X<32&&V.Position.Z<32,
            "domain cutter invented a cap/skirt or changed retained attributes");
        const auto Low=BuildExteriorVolumeClips(K,{},Domains,GetExteriorVolumeClipWorkBytes(1),1);
        Require(!Low&&Low.error()==ExteriorVolumeClipFailure::WorkLimit,"fragmented domain cut bypassed existing512box envelope");
        const auto Scratch=BuildExteriorVolumeClips(K,{},Domains,Work-1);
        Require(!Scratch&&Scratch.error()==ExteriorVolumeClipFailure::WorkLimit,"domain cut scratch ignored");
        auto Height=K;Height.Kind=VisualTileKind::ExteriorHeight;Require(!BuildExteriorVolumeClips(Height,{},Domains,Work),"height chart was treated as a cubic volume");
        std::stop_source Stop;Stop.request_stop();Require(!BuildExteriorVolumeClips(K,{},Domains,Work,512,Stop.get_token()),"canceled domain cut committed");
    }
    void CoplanarOwnership(){
        const VisualTileKey K{0,0,0,1};const std::array Domains{SampleBox{{32,0,0},{64,64,32}}};
        const auto Clips=Take(BuildExteriorVolumeClips(K,{},Domains,GetExteriorVolumeClipWorkBytes()));
        constexpr SurfaceLimits Limits{1024,64,256};
        const auto Triangle=[](std::array<SurfacePoint,3>Points){SurfaceMesh M;
            for(const auto P:Points)M.Vertices.push_back({P,{1,0,0},1});M.Indices={0,1,2};return M;};
        // A true positive-area wall on retained MinX was silently removed by
        // the closed-box cutter, before boundary capture could see it.
        const auto Wall=Triangle({{{32,10,1},{32,20,1},{32,10,20}}});
        SurfaceMesh Legacy;Require(SubtractVisualCoverage(Wall,Clips,Limits,Legacy,{},nullptr,1024*1024)==SurfaceStatus::Success&&Legacy.Indices.empty(),
            "coplanar control no longer exercises the legacy closed-face loss");
        auto Output=Wall;
        const auto Denied=SubtractExteriorVolumeCoverage(Wall,Clips,Limits,Output,{},1024*1024);
        Require(!Denied&&Denied.error()==ExteriorVolumeClipFailure::NeedsVolume&&Output.Vertices==Wall.Vertices&&Output.Indices==Wall.Indices,
            "retained cut-face wall was erased or failure partially mutated output");
        // A triangle crosses the cut, rather than lying on it: retain the
        // actual clipped polygon and newly created boundary coordinates.
        const auto Crossing=Triangle({{{20,10,2},{60,10,2},{60,10,20}}});
        Require(Take(SubtractExteriorVolumeCoverage(Crossing,Clips,Limits,Output,{},1024*1024))&&!Output.Indices.empty(),
            "ordinary crossing triangle was rejected instead of actually clipped");
        bool Boundary{};for(const auto&V:Output.Vertices){Require(V.Position.X>=32&&V.Position.Z<=32,"crossing output escaped retained domain");Boundary|=V.Position.X==32;}
        Require(Boundary,"crossing control did not acquire the actual cut boundary");
        // Merely sharing the infinite cut plane is insufficient for denial.
        const std::array OneBox{VisualCoverageBox{{0,0,0},{32,32,32}}};
        const auto Disjoint=Triangle({{{32,40,40},{32,50,40},{32,40,50}}});
        Require(!Take(SubtractExteriorVolumeCoverage(Disjoint,OneBox,Limits,Output,{},1024*1024))&&Output.Vertices==Disjoint.Vertices,
            "disjoint coplanar triangle was mistaken for positive-area cut-face overlap");
        const auto Touch=Triangle({{{32,32,1},{32,40,1},{32,32,20}}});
        Require(!Take(SubtractExteriorVolumeCoverage(Touch,OneBox,Limits,Output,{},1024*1024)),"zero-area edge touch required volume fallback");
        for(unsigned A=0;A<3;++A)for(const float Face:{0.f,32.f}){
            auto M=Wall;for(auto&V:M.Vertices){const auto P=V.Position;const auto U=P.Y,Vv=P.Z;
                V.Position=A==0?SurfacePoint{Face,U,Vv}:A==1?SurfacePoint{U,Face,Vv}:SurfacePoint{U,Vv,Face};}
            const auto R=SubtractExteriorVolumeCoverage(M,OneBox,Limits,Output,{},1024*1024);
            Require(!R&&R.error()==ExteriorVolumeClipFailure::NeedsVolume,"one axis or min/max cut face bypassed coplanar guard");
        }
        const auto Low=SubtractExteriorVolumeCoverage(Crossing,Clips,Limits,Output,{},1023);
        Require(!Low&&Low.error()==ExteriorVolumeClipFailure::WorkLimit,"fixed pre-cut scratch was not bounded");
        std::stop_source Stop;Stop.request_stop();const auto Canceled=SubtractExteriorVolumeCoverage(Crossing,Clips,Limits,Output,Stop.get_token(),1024*1024);
        Require(!Canceled&&Canceled.error()==ExteriorVolumeClipFailure::Canceled,"canceled pre-cut gate reached the cutter");
        auto Invalid=Crossing;Invalid.Indices[2]=99;const auto Bad=SubtractExteriorVolumeCoverage(Invalid,Clips,Limits,Output,{},1024*1024);
        Require(!Bad&&Bad.error()==ExteriorVolumeClipFailure::InvalidInput,"pre-cut gate dereferenced an invalid index");
    }
}
int main()try{Domains();HighDomainTier();IndexedPlannerParity();ClipActualGeometry();CoplanarOwnership();std::cout<<"[Terrain:ExteriorVolumePlan] structural domain controls PASS; owner publication pending\n";return 0;}
catch(const std::exception&E){std::cerr<<"[Terrain:ExteriorVolumePlan] "<<E.what()<<'\n';return 1;}
