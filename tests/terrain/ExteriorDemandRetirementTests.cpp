#include "terrain/ExteriorDemandRetirement.hpp"
#include "terrain/SourceVisualQuery.hpp"
#include "terrain/SourceVisualFrontier.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>
using namespace gargantuan;using namespace gargantuan::terrain;
namespace{
    void Require(bool V,const char*M){if(!V)throw std::runtime_error(M);}
    RenderChunk Draw(VisualTileKey K,GridSpec Grid={}){
        RenderChunk C;C.Resource.Mesh={1,1,RenderMeshDomain::Terrain};C.Draw.Mesh=C.Resource.Mesh;
        C.Resource.Vertices=std::make_shared<const std::vector<RenderVertex>>(3);
        C.Resource.Indices=std::make_shared<const std::vector<std::uint32_t>>(std::initializer_list<std::uint32_t>{0,1,2});
        C.Resource.Bounds={{0,-16,0},{float(K.Span()*Grid.GetSpacing()),16,float(K.Span()*Grid.GetSpacing())}};
        C.Draw.Item.ModelMatrix=glm::translate(glm::mat4(1),glm::vec3(K.Minimum(Grid.GetSpacing())));return C;
    }
}
int main()try{
    const ExteriorDrawFootprint OldHeight{{-672,-352},{-640,-320}};
    ExteriorDrawEnvelope EmptySupport;
    Require(EmptySupport.Known&&EmptySupport.Empty&&!EmptySupport.Touches(OldHeight),"known-empty current volume forest became unknown/contact");
    ExteriorDrawEnvelope CoarseSupport;CoarseSupport.Include(ExteriorVolumeHaloFootprint({-5,0,-3,2},{}));
    Require(CoarseSupport.Touches(OldHeight),"coarse volume/halo outside clipped domain lost height support");
    auto ShiftedVolume=Draw({10,0,10,2});
    ShiftedVolume.Draw.Item.ModelMatrix=glm::translate(glm::mat4(1),glm::vec3(-660,0,-340));
    ExteriorDrawEnvelope ActualSupport;ActualSupport.Include(ExteriorVolumeHaloFootprint({10,0,10,2},{}));
    ActualSupport.Include(ExteriorPublishedFootprint({10,0,10,2},{},ShiftedVolume));
    Require(ActualSupport.Touches(OldHeight),"translated actual current volume bounds omitted from height retirement proof");
    ExteriorDrawEnvelope UnknownSupport;UnknownSupport.Include(ExteriorVolumeHaloFootprint({0,0,0,0,VisualTileKind::ExteriorHeight},{}));
    UnknownSupport.Include(ExteriorVolumeHaloFootprint({10,0,10,0},{}));
    Require(!UnknownSupport.Known&&UnknownSupport.Touches(OldHeight),"invalid support became known after a valid union member");
    auto BadVolume=ShiftedVolume;BadVolume.Draw.Mesh=RenderMeshIdentity{2,1,RenderMeshDomain::Terrain};
    ExteriorDrawEnvelope ReplacedSupport;ReplacedSupport.Include(ExteriorPublishedFootprint({10,0,10,2},{},BadVolume));
    Require(ReplacedSupport.Touches(OldHeight),"missing/replaced actual volume identity granted height retirement");
    const VisualTileKey Seed{0,0,-22,2,VisualTileKind::ExteriorHeight},OldHeightKey{-21,0,-11,0,VisualTileKind::ExteriorHeight},OldVolume{-20,0,-10,0};
    const std::array DesiredHeights{Seed},DesiredVolumes{VisualTileKey{0,0,-66,0}};
    std::array PublishedRows{OldHeightKey,OldVolume};std::ranges::sort(PublishedRows);
    const std::array Domains{SampleBox{{0,0,-2112},{32,32,-2080}}};
    const std::array Users{std::pair{OldVolume,OldHeightKey}};
    ExteriorDrawEnvelope FarSupport;FarSupport.Include(ExteriorVolumeHaloFootprint(DesiredVolumes.front(),{}));
    const auto Cohort=[&](const ExteriorDrawEnvelope&Support){VisualPublicationCover Cover;
        Require(BuildSourceVisualFrontierSupport(SourceVisualFrontierInput{DesiredHeights,DesiredVolumes,PublishedRows,Domains,Users},Seed,Cover,nullptr,
            SourceVisualFrontierFacts{[&](auto K){return K==OldHeightKey&&Support.Touches(OldHeight);},
                [](auto){return false;},[](auto){return true;},[](auto,const auto&){return true;},[](auto,auto){return false;}}),
            "bounded old-height consumer support fixture failed");return Cover;};
    const auto Withdraw=Cohort(FarSupport);
    Require(Withdraw.Wanted.contains(Seed)&&!Withdraw.Wanted.contains(OldHeightKey)&&!Withdraw.Wanted.contains(OldVolume),
        "proved off-demand height retained its obsolete volume dependency");
    Require(Cohort(UnknownSupport).Retained.contains(OldHeightKey)&&Cohort(CoarseSupport).Retained.contains(OldHeightKey),
        "unknown/current coarse support silently discarded retained height");
    const ExteriorHeightDefinition Definition{ExteriorHeightProvider::Procedural,"surface-v1",-8192,-8192,8192,8192,-16,128,.25,.125,0,6,{}};
    const std::array OldRequired{ExteriorHeightKey{-5,-4,0}};
    const auto Work=GetExteriorHeightPlanWorkBytes(1024,1536);
    const auto Far=BuildExteriorHeightPlan(Definition,{}, {38,87,-2140},512,{},1024,1536,Work);
    const auto FarWithOld=BuildExteriorHeightPlan(Definition,{}, {38,87,-2140},512,OldRequired,1024,1536,Work);
    Require(Far&&FarWithOld&&Far->RequiredComplete&&FarWithOld->RequiredComplete,"actual92 far planning fixture incomplete");
    Require(Far->Roots==FarWithOld->Roots&&Far->Records==FarWithOld->Records&&
        std::ranges::equal(Far->Leaves,FarWithOld->Leaves,[](auto A,auto B){return A.Key==B.Key&&A.VolumeFallback==B.VolumeFallback;}),
        "off-view required edit unexpectedly changes current height geometry");
    Require(!ExteriorHeightRequirementInRoots(OldRequired.front(),FarWithOld->Roots),"global old-origin planning input became current height demand");
    const auto Returned=BuildExteriorHeightPlan(Definition,{}, {-144,87,-112},512,OldRequired,1024,1536,Work);
    Require(Returned&&Returned->RequiredComplete&&ExteriorHeightRequirementInRoots(OldRequired.front(),Returned->Roots)&&
        std::ranges::any_of(Returned->Leaves,[&](auto L){return L.Key==OldRequired.front()&&L.VolumeFallback;}),
        "returning to a durable edit lost required volumetric refinement");
    const auto OldFootprint=ExteriorLogicalFootprint({-5,-2,-4,0},{});
    const auto RequiredFootprint=ExteriorLogicalFootprint({-5,0,-4,0,VisualTileKind::ExteriorHeight},{});
    Require(OldFootprint&&RequiredFootprint&&ExteriorFootprintsTouch(*OldFootprint,*RequiredFootprint),"actual92 old requirement contact fixture did not touch");
    for(auto Root:FarWithOld->Roots){const auto Bounds=ExteriorLogicalFootprint({Root.X,0,Root.Z,Root.Level,VisualTileKind::ExteriorHeight},{});
        Require(Bounds&&!ExteriorFootprintsTouch(*OldFootprint,*Bounds),"actual92 old requirement unexpectedly contacts current root");}
    const std::array BoundaryRoots{ExteriorHeightKey{-1,-1,1}};
    Require(ExteriorHeightRequirementInRoots({-2,-2,0},BoundaryRoots)&&ExteriorHeightRequirementInRoots({-1,-1,0},BoundaryRoots)&&
        !ExteriorHeightRequirementInRoots({0,-1,0},BoundaryRoots),"negative-coordinate root membership changed exclusive maximum");
    Require(ExteriorFootprintsTouch({{-64,-64},{0,0}},{{0,0},{32,32}}),"root scoping discarded closed physical/read boundary contact");
    const ExteriorCommittedNoDrawState Empty{.Published={3,8,12},.EmptyCertificate=true};
    Require(ExteriorCommittedNoDrawRetirement(Empty),"explicit current committed no-draw intent rejected");
    for(auto Member:{&ExteriorCommittedNoDrawState::HasDraw,&ExteriorCommittedNoDrawState::HasPayload,
        &ExteriorCommittedNoDrawState::PublishedMesh,&ExteriorCommittedNoDrawState::RenderRow,&ExteriorCommittedNoDrawState::DrawIdentity}){
        auto Bad=Empty;Bad.*Member=true;Require(!ExteriorCommittedNoDrawRetirement(Bad),"nonempty/replaced state invented no-draw intent");}
    auto MissingCertificate=Empty;MissingCertificate.EmptyCertificate=false;
    Require(!ExteriorCommittedNoDrawRetirement(MissingCertificate),"missing certificate invented no-draw history");
    for(auto Member:{&VisualPublishedContent::Epoch,&VisualPublishedContent::Generation,&VisualPublishedContent::SourceRevision}){
        auto Current=Empty.Published;++(Current.*Member);
        Require(!Empty.Published.Current(Current,true)&&ExteriorCommittedNoDrawRetirement(Empty),
            "withdrawing obsolete history incorrectly required a current coverage certificate");}
    Require(!Empty.Published.Current(Empty.Published,false)&&ExteriorCommittedNoDrawRetirement(Empty),
        "retired physical history incorrectly prevented metadata withdrawal");
    for(auto Member:{&VisualPublishedContent::Epoch,&VisualPublishedContent::Generation}){
        auto Bad=Empty;Bad.Published.*Member=0;Require(!ExteriorCommittedNoDrawRetirement(Bad),"uncommitted history became a withdrawal certificate");}
    auto Uncommitted=Empty;Uncommitted.Published={};
    Require(!ExteriorCommittedNoDrawRetirement(Uncommitted),"zero/default metadata became a committed no-draw witness");
    auto Retired=Empty;Retired.EmptyCertificate=false;
    Require(!ExteriorCommittedNoDrawRetirement(Retired),"missing render/derived reset without canonical certificate became proof");
    const VisualTileKey EmptyKey{-20,1,-10,0};const auto EmptyFootprint=ExteriorLogicalFootprint(EmptyKey,{});
    Require(EmptyFootprint&&!ExteriorFootprintsTouch(*EmptyFootprint,{{-512,-3072},{1024,-1536}}),"logical no-draw footprint incorrectly reaches distant current root");
    Require(ExteriorPhysicalDemandTouches(*EmptyFootprint,EmptyKey,{},[](auto H){return H.X==-21&&H.Z==-11;}),"no-draw logical minimum physical corner omitted");
    Require(ExteriorPhysicalDemandTouches(*EmptyFootprint,EmptyKey,{},[](auto H){return H.X==-19&&H.Z==-9;}),"no-draw logical maximum physical corner omitted");
    const VisualTileKey K{-20,0,-10,0};const GridSpec Grid{};auto C=Draw(K);
    const auto F=ExteriorPublishedFootprint(K,Grid,C);Require(bool(F),"valid captured translated draw rejected");
    Require(F->Minimum[0]<-640&&F->Maximum[0]>-608&&F->Minimum[1]<-320&&F->Maximum[1]>-288,"logical/rounded/outward union was truncated");
    Require(!ExteriorFootprintsTouch(*F,{{-512,-3072},{1024,-1536}}),"actual88 obsolete-volume witness intersects current roots");
    Require(ExteriorFootprintsTouch({{-64,-64},{-32,-32}},{{-32,-32},{0,0}}),"closed corner was discarded");
    Require(ExteriorFootprintsTouch({{-64,-64},{-32,-32}},{{-32,-64},{0,-32}}),"closed edge was discarded");
    auto M=C;M.Draw.Item.ModelMatrix=glm::translate(glm::mat4(1),glm::vec3(0,0,0));
    const auto Moved=ExteriorPublishedFootprint(K,Grid,M);Require(Moved&&ExteriorFootprintsTouch(*Moved,{{0,0},{32,32}})&&Moved->Minimum[0]<-640,"actual matrix or logical footprint ignored");
    for(int Shift=-1;Shift<=1;++Shift){const GridSpec G{std::int8_t(Shift)};Require(bool(ExteriorPublishedFootprint(K,G,Draw(K,G))),"supported spacing footprint rejected");}
    auto Bad=C;Bad.Draw.Item.ModelMatrix[0][0]=2;Require(!ExteriorPublishedFootprint(K,Grid,Bad),"nontranslation admitted");
    Bad=C;Bad.Resource.Bounds.Minimum.y=32;Require(!ExteriorPublishedFootprint(K,Grid,Bad),"inverted Y bounds admitted");
    Bad=C;Bad.Resource.Bounds.Maximum.x=std::numeric_limits<float>::quiet_NaN();Require(!ExteriorPublishedFootprint(K,Grid,Bad),"nonfinite bounds admitted");
    Bad=C;Bad.Draw.Item.ModelMatrix[3][2]=std::numeric_limits<float>::infinity();Require(!ExteriorPublishedFootprint(K,Grid,Bad),"nonfinite translation admitted");
    Bad=C;Bad.Draw.Item.ModelMatrix[3][0]=std::numeric_limits<float>::max();Bad.Resource.Bounds.Maximum.x=std::numeric_limits<float>::max();Require(!ExteriorPublishedFootprint(K,Grid,Bad),"float world overflow admitted");
    Bad=C;Bad.Resource.Vertices.reset();Require(!ExteriorPublishedFootprint(K,Grid,Bad),"missing geometry admitted");
    Bad=C;Bad.Draw.Mesh=RenderMeshIdentity{2,1,RenderMeshDomain::Terrain};Require(!ExteriorPublishedFootprint(K,Grid,Bad),"replaced draw identity admitted");
    const ExteriorDrawFootprint Exact{{0,0},{32,32}};
    Require(ExteriorPhysicalDemandTouches(Exact,{0,0,0,0},Grid,[](auto H){return H.X==-1&&H.Z==-1;}),"physical-only minimum corner omitted");
    Require(ExteriorPhysicalDemandTouches(Exact,{0,0,0,0},Grid,[](auto H){return H.X==1&&H.Z==1;}),"physical-only maximum corner omitted");
    Require(!ExteriorPhysicalDemandTouches(Exact,{0,0,0,0},Grid,[](auto){return false;}),"known disjoint physical cover rejected");
    Require(ExteriorPhysicalDemandTouches({{-1e30,-1e30},{1e30,1e30}},K,Grid,[](auto){return false;}),"unbounded physical-cover proof truncated");
    SourceVisualQuery Q;std::map<VisualTileKey,int>Rows{{K,0}};Q.Capture(Rows);unsigned Calls{};
    Q.VolumeSupport={true,true,false,{-672,-352},{-640,-320}};Q.Capture(Rows);
    Require(!Q.VolumeSupport.Captured&&Q.VolumeSupport.Known&&Q.VolumeSupport.Empty,"query recapture retained old volume support envelope");
    Require(Q.OutsideDemand(K,[&]{++Calls;return true;})&&Q.OutsideDemand(K,[&]{++Calls;return false;})&&Calls==1,"query-local proof not memoized");
    Q.Capture(Rows);Require(!Q.OutsideDemand(K,[&]{++Calls;return false;})&&Calls==2,"query recapture retained old permit");
    const VisualTileKey Uncached{-19,0,-10,0};
    Require(Q.OutsideDemand(Uncached,[&]{++Calls;return true;})&&Q.OutsideDemand(Uncached,[&]{++Calls;return true;})&&Calls==4,
        "uncached entry replaced exact classification with permanent retention or stale memo");
    for(std::size_t N=0;N<SourceVisualQuery::MaximumRecords;++N)Rows.emplace(VisualTileKey{std::int64_t(N),0,0,0},0);
    Q.Capture(Rows);Require(!Q.Count&&Q.OutsideDemand(K,[&]{++Calls;return true;})&&Calls==5,"overflowed query lost its exact fallback");
    Require(SourceVisualQuery::MaximumRecords==4096&&sizeof(Q)<=256*1024&&2*sizeof(Q)<=512*1024&&
        SourceVisualQuery::MaximumVolumeIndexBytes==512*1024,"off-demand query exceeded accepted record/stack/heap bounds");
    std::cout<<"[Terrain:ExteriorDemandRetirement] QueryBytes="<<sizeof(Q)<<" PairedQueryBytes="<<2*sizeof(Q)
        <<" MaximumVolumeIndexBytes="<<SourceVisualQuery::MaximumVolumeIndexBytes<<'\n';
    std::cout<<"[Terrain:ExteriorDemandRetirement] Explicit committed no-draw state, actual/logical translated bounds, closed contact, malformed/overflow and query lifetime controls PASS\n";return 0;
}catch(const std::exception&E){std::cerr<<"[Terrain:ExteriorDemandRetirement] "<<E.what()<<'\n';return 1;}
