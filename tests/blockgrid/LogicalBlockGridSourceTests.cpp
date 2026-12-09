#include "gargantuan/blockgrid/VisualSource.hpp"
#include "gargantuan/blockgrid/VisualRecipe.hpp"
#include "render/BlockGridVisualClipping.hpp"
#include <iostream>
#include <stdexcept>
#include <cmath>
#include <glm/geometric.hpp>
using namespace gargantuan;
namespace {
    void Require(bool V,const char *M){if(!V)throw std::runtime_error(M);}
    void ConcurrentRequests(){
        blockgrid::VisualSource Source({"Procedural","bounded-two","seed",""});blockgrid::Field Definitions;
        VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,0},{2,0,0,0},{4,0,0,0},{6,0,0,0}};
        const auto Now=blockgrid::VisualSource::Clock::now();const SpatialResidencyAudience A{{11,1},1},B{{12,1},1};
        bool CurrentA=true;Source.SetIssuerCheck([&](auto Issuer){return Issuer==B||(Issuer==A&&CurrentA);});
        Source.SetDemand(&Plan,1,Now);
        const auto First=Source.Take(A,Now),Second=Source.Take(B,Now+std::chrono::seconds(5));
        Require(First&&Second&&First->Key!=Second->Key&&First->Token!=Second->Token&&Source.GetInfo().Generating==2,
            "independent logical requests did not overlap under distinct tokens");
        Require(!Source.Take(A,Now+std::chrono::seconds(5)),"third logical request exceeded bounded admission");
        auto Value=std::make_shared<blockgrid::VisualSourceResult>();Value->Token=Second->Token;
        Require(Source.Complete(Value,A,Definitions,Now+std::chrono::seconds(6))=="Stale"&&Source.GetInfo().Generating==2,
            "wrong issuer consumed another live request");
        const auto Retry=Source.Take(A,Now+std::chrono::seconds(11));
        Require(Retry&&Retry->Key==First->Key&&Retry->Token!=First->Token&&Source.GetInfo().Generating==2,
            "expiry did not independently refill the bounded request slot");
        Require(Source.Complete(Value,B,Definitions,Now+std::chrono::seconds(11)).empty()&&Source.GetInfo().Ready==1,
            "ready unrelated request was blocked by the older retry");
        auto Prefix=std::make_shared<blockgrid::VisualSourceResult>();Prefix->Token=Retry->Token;Prefix->More=true;
        Prefix->Features.push_back({{1,1,1},{2,2,2},{blockgrid::Stone,0}});
        Require(Source.Complete(Prefix,A,Definitions,Now+std::chrono::seconds(11)).empty(),"concurrent prefix rejected");
        const auto Continuation=Source.Take(A,Now+std::chrono::seconds(11));
        const auto Other=Source.Take(B,Now+std::chrono::seconds(11));
        Require(Continuation&&Continuation->Batch==1&&Other&&Other->Key!=Continuation->Key,
            "paged continuation blocked unrelated admission");
        Source.InvalidateRegion({{0,0,0},{32,32,32}});
        auto Old=std::make_shared<blockgrid::VisualSourceResult>();Old->Token=Continuation->Token;
        Require(Source.Complete(Old,A,Definitions,Now+std::chrono::seconds(11))=="Stale"&&Source.GetInfo().Generating==1,
            "regional invalidation consumed the unrelated live token");
        const auto Retiring=Source.Take(A,Now+std::chrono::seconds(11));Require(bool(Retiring),"retired region could not retry");
        CurrentA=false;Value=std::make_shared<blockgrid::VisualSourceResult>();Value->Token=Other->Token;
        Require(Source.Complete(Value,B,Definitions,Now+std::chrono::seconds(11)).empty()&&Source.GetInfo().Generating==0,
            "issuer retirement blocked or consumed the other issuer's result");
        Old->Token=Retiring->Token;Require(Source.Complete(Old,A,Definitions,Now+std::chrono::seconds(11))=="Stale",
            "retired issuer admitted an outstanding result");
        Source.SetDemand(nullptr,2,Now+std::chrono::seconds(11));
        Require(Source.GetInfo().Bytes==0&&Source.GetInfo().GlobalPreparationBytes==0&&Source.GetInfo().GlobalPreparationJobs==0,
            "concurrent source retirement retained resources");
    }
    void Run(std::string Kind){
        ConcurrentRequests();
        blockgrid::VisualSource Source({Kind,"source-v1","seed","fixture"});blockgrid::Field Definitions;
        const auto Now=blockgrid::VisualSource::Clock::now();const SpatialResidencyAudience Issuer{{12,1},3},Other{{12,1},4};
        VisualTilePlan Plan;const VisualTileKey Parent{0,0,0,1};Plan.Roots={Parent};const auto Children=Parent.Children();Plan.Leaves.assign(Children.begin(),Children.end());
        Source.SetDemand(&Plan,1,Now);auto Request=Source.Take(Issuer,Now);Require(Request&&Request->Key==Parent,"coarse parent must prepare before children");
        auto Part=std::make_shared<blockgrid::VisualSourceResult>();Part->Token=Request->Token;Part->More=true;Part->Features.push_back({{1,1,1},{3,3,3},{blockgrid::Stone,0}});
        Require(Source.Complete(Part,Other,Definitions,Now)=="Stale","issuer generation was not enforced");
        Require(Source.Complete(Part,Issuer,Definitions,Now).empty()&&Source.Capture().empty(),"partial recipe was published");
        Request=Source.Take(Issuer,Now);Require(Request&&Request->Batch==1,"recipe continuation did not advance batch");
        auto Last=std::make_shared<blockgrid::VisualSourceResult>();Last->Token=Request->Token;Last->Features.push_back({{1,1,1},{2,2,2},{}});
        Require(Source.Complete(Last,Issuer,Definitions,Now).empty(),"ordered clear recipe rejected");
        Require(Source.Capture().size()==1&&Source.Capture()[0]->Key==Parent,"ready parent not held");
        double Volume=0;for(const auto &P:*Source.Capture()[0]->Recipe){const auto S=P.Maximum-P.Minimum;Volume+=S.x*S.y*S.z;}
        Require(Volume==7,"ordered clear did not create exact volume/jamb pieces");
        for(unsigned I=0;I<8;++I){
            Request=Source.Take(Issuer,Now);Require(Request&&Request->Key.Level==0,"child source request unavailable");
            auto Child=std::make_shared<blockgrid::VisualSourceResult>();Child->Token=Request->Token;
            Require(Source.Complete(Child,Issuer,Definitions,Now).empty(),"certified empty child result rejected");
            if(I<7)Require(Source.Capture().size()==1&&Source.Capture()[0]->Key==Parent,"partial child cohort removed parent");
        }
        Require(Source.Capture().size()==8&&Source.GetInfo().Generating==0,"complete refinement cohort did not replace parent");
        Require(Definitions.GetOccupiedCount()==0&&Definitions.GetLeafCount()==0,"logical generation materialized authoritative cells");
        const auto Before=Source.GetInfo().Revision;Source.Invalidate();Require(Source.GetInfo().Revision>Before&&Source.Capture().empty()&&Source.GetInfo().Bytes==0,"source invalidation leaked old data");
        Require(Source.Complete(Last,Issuer,Definitions,Now)=="Stale","old edited-region result returned after invalidation");
        Source.SetDemand(&Plan,2,Now);Request=Source.Take(Issuer,Now);Require(bool(Request),"revisit source request missing");
        auto Stale=std::make_shared<blockgrid::VisualSourceResult>();Stale->Token=Request->Token;
        Require(Source.Complete(Stale,Issuer,Definitions,Now+std::chrono::seconds(11))=="Stale","expired work was admitted");
        Request=Source.Take(Issuer,Now+std::chrono::seconds(11));Require(bool(Request),"expired request cannot retry");
        auto Invalid=std::make_shared<blockgrid::VisualSourceResult>();Invalid->Token=Request->Token;Invalid->Features.push_back({{1,1,1},{2,2,2},{999,0}});
        Require(Source.Complete(Invalid,Issuer,Definitions,Now+std::chrono::seconds(11))=="DefinitionUnavailable","unbound definition accepted");
        Source.SetDemand(nullptr,2,Now);Require(Source.GetInfo().Bytes==0&&Source.Capture().empty(),"retirement retained logical source content");
    }
    void PagedTokenExpiry(){
        blockgrid::VisualSource Source({"Procedural","paged-pause","seed",""});blockgrid::Field Definitions;
        VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,0}};const auto Now=blockgrid::VisualSource::Clock::now();const SpatialResidencyAudience Issuer{{11,1},1};
        Source.SetDemand(&Plan,1,Now);auto Request=Source.Take(Issuer,Now);Require(Request&&Request->Batch==0,"paged pause initial request missing");
        auto Prefix=std::make_shared<blockgrid::VisualSourceResult>();Prefix->Token=Request->Token;Prefix->More=true;Prefix->Features.push_back({{1,1,1},{2,2,2},{blockgrid::Stone,0}});
        Require(Source.Complete(Prefix,Issuer,Definitions,Now).empty(),"paged pause prefix rejected");const auto PrefixBytes=Source.GetInfo().Bytes;
        Request=Source.Take(Issuer,Now+std::chrono::seconds(1));Require(Request&&Request->Batch==1,"paged pause continuation missing");
        auto Final=std::make_shared<blockgrid::VisualSourceResult>();Final->Token=Request->Token;Final->Features.push_back({{4,1,1},{5,2,2},{blockgrid::Brick,0}});
        const auto Resumed=Now+std::chrono::seconds(35);
        Require(Source.Complete(Final,Issuer,Definitions,Resumed)=="Stale"&&Source.Capture().empty()&&Source.GetInfo().Bytes==PrefixBytes,"expiry lost accepted prefix or published rejected final payload");
        const auto Retry=Source.Take(Issuer,Resumed);Require(Retry&&Retry->Batch==1&&Retry->Token!=Request->Token,"expired continuation did not resume same batch under a fresh token");
        Final->Token=Retry->Token;Require(Source.Complete(Final,Issuer,Definitions,Resumed).empty(),"fresh continuation could not acknowledge retained final payload");
        const auto Tiles=Source.Capture();Require(Tiles.size()==1&&Tiles.front()->Recipe->size()==2,"resumed final did not compose accepted prefix exactly once");
        Require(Tiles.front()->Recipe->at(0).Value==blockgrid::Block{blockgrid::Stone,0}&&Tiles.front()->Recipe->at(1).Value==blockgrid::Block{blockgrid::Brick,0},"resumed recipe changed ordered prefix/final content");
    }
    void Clipping(){
        blockgrid_visual::Polygon P(3);P[0].Position={0,0,0};P[1].Position={2,0,0};P[2].Position={0,2,0};
        const auto Removed=blockgrid_visual::Subtract(P,{{-1,-1,-1},{3,3,1}});Require(Removed.empty(),"certified resident did not remove contained triangle");
        const auto Half=blockgrid_visual::Subtract(P,{{1,-1,-1},{3,3,1}});Require(!Half.empty(),"resident boundary discarded outside geometry");
        for(const auto &Part:Half)for(const auto &V:Part)Require(V.Position.x<=1,"resident clipping retained overlapping triangle area");
        for(auto &V:P)V.Position.x=1;Require(blockgrid_visual::Subtract(P,{{1,-1,-1},{3,3,1}}).empty(),"coplanar near boundary retained duplicate surface");
        std::vector<blockgrid_visual::Polygon> Faces;
        for(const auto &F:blockgrid::GetGeometry(blockgrid::Shape::Cube,0).Faces){blockgrid_visual::Polygon Poly;for(unsigned I=0;I<F.Count;++I){RenderVertex V;V.Position={F.Corners[I][0],F.Corners[I][1],F.Corners[I][2]};Poly.push_back(V);}Faces.push_back(std::move(Poly));}
        const auto Section=blockgrid_visual::ConvexSection(Faces,0,.5f,true);Require(Section.size()==4,"native cut cap did not close convex section");
        for(const auto &V:Section)Require(V.Position.x==.5f&&V.Normal.x==-1,"native cut cap lost its plane or outward normal");
        Require(blockgrid_visual::ConvexSection(Faces,0,2,true).empty(),"empty native shape section produced cap geometry");
    }
    void QueuedPreparation(){
        blockgrid::VisualSource Source({"Procedural","queued","seed",""});blockgrid::Field Definitions;
        std::vector<std::function<void()>> Jobs;Source.SetQueue([&](std::function<void()> Work){Jobs.push_back(std::move(Work));return true;});
        VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,0}};const auto Now=blockgrid::VisualSource::Clock::now();Source.SetDemand(&Plan,1,Now);
        const SpatialResidencyAudience Issuer{{11,1},1};const auto Request=Source.Take(Issuer,Now);Require(bool(Request),"queued source missing");
        auto Result=std::make_shared<blockgrid::VisualSourceResult>();Result->Token=Request->Token;Result->Features.push_back({{1,1,1},{3,3,3},{blockgrid::Stone,0}});
        Require(Source.Complete(Result,Issuer,Definitions,Now).empty()&&Source.GetInfo().Preparing==1&&Source.Capture().empty(),"queued recipe became ready before worker completion");
        Jobs.front()();Jobs.clear();Source.SetDemand(&Plan,1,Now);Require(Source.Capture().size()==1,"completed immutable worker recipe did not admit");
        const auto Retained=Source.Capture().front();Require(Source.Owns(Retained->Key,Retained->Identity),"ready source tile ownership was not retained");
        Source.Invalidate();Source.SetDemand(&Plan,2,Now);const auto Again=Source.Take(Issuer,Now);Result=std::make_shared<blockgrid::VisualSourceResult>();Result->Token=Again->Token;Result->Features.push_back({{1,1,1},{3,3,3},{blockgrid::Stone,0}});
        Require(Source.Complete(Result,Issuer,Definitions,Now).empty(),"second worker job refused");Source.Invalidate();Jobs.front()();Jobs.clear();
        Require(Source.Capture().empty()&&Source.GetInfo().GlobalPreparationJobs==0,"canceled worker returned geometry or retained worker slot");
        Require(!Source.Owns(Retained->Key,Retained->Identity),"retired source tile remained renderer-retainable");
    }
    void PausedPreparation(){
        blockgrid::VisualSource Source({"Procedural","pause","seed",""});blockgrid::Field Definitions;
        std::vector<std::function<void()>> Jobs;Source.SetQueue([&](std::function<void()> Work){Jobs.push_back(std::move(Work));return true;});
        VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,0}};const auto Now=blockgrid::VisualSource::Clock::now();Source.SetDemand(&Plan,1,Now);
        const SpatialResidencyAudience Issuer{{11,1},1};const auto Request=Source.Take(Issuer,Now);auto Result=std::make_shared<blockgrid::VisualSourceResult>();Result->Token=Request->Token;
        Result->Features.push_back({{1,1,1},{2,2,2},{blockgrid::Stone,0}});Require(Source.Complete(Result,Issuer,Definitions,Now).empty(),"pause fixture did not queue");
        Source.SetPaused(true);Jobs.front()();Jobs.clear();Source.SetDemand(&Plan,1,Now);
        Require(Source.GetInfo().Preparing==1&&Jobs.empty(),"paused native work incorrectly reentered source generation");
        Source.SetPaused(false);Source.SetDemand(&Plan,1,Now);Require(Jobs.size()==1&&!Source.Take(Issuer,Now),"canceled complete recipe issued a fictitious callback batch");
        Jobs.front()();Jobs.clear();Source.SetDemand(&Plan,1,Now);Require(Source.Capture().size()==1,"resumed native recipe failed to publish");
    }
    void IndexedRecipe(){
        blockgrid::Field Definitions;auto Input=std::make_shared<blockgrid::VisualSourceResult>();
        for(int Z=0;Z<16;++Z)for(int Y=0;Y<16;++Y)for(int X=0;X<16;++X){const glm::vec3 P{X*4.f,Y*4.f,Z*4.f};Input->Features.push_back({P,P+glm::vec3(1),{blockgrid::Stone,0}});}
        blockgrid::VisualSourceTile Tile;Tile.Key={0,0,0,2};Tile.Batches={Input};
        const auto Prepared=blockgrid::PrepareVisualRecipe(Definitions,Tile,{});Require(Prepared&&Prepared->size()==4096,"bounded spatial recipe index lost disjoint authored boxes");
    }
    void AuthoredSnapshot(){
        blockgrid::Field Map;const blockgrid::Write Fill{{{0,0,0},{8,8,8}},{blockgrid::Stone,0}};
        Require(Map.Apply(std::span(&Fill,1)),"authored map fixture failed");
        const auto Snapshot=std::make_shared<const blockgrid::Field>(Map);
        blockgrid::VisualSource Source({"Authored","map-v1","",""});Source.SetAuthored(Snapshot);
        VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,0}};const auto Now=blockgrid::VisualSource::Clock::now();
        Source.SetDemand(&Plan,1,Now);Require(!Source.Take({{12,1},1},Now),"authored source exposed callback work");
        auto Tiles=Source.Capture();Require(Tiles.size()==1&&Tiles[0]->Recipe&&Tiles[0]->Recipe->size()==1,"native authored leaf did not merge uniformly");
        const auto &Box=Tiles[0]->Recipe->front();Require(Box.Minimum==glm::vec3(0)&&Box.Maximum==glm::vec3(8),"authored capture changed its chart");
        Require(Source.GetAuthored()&&Source.GetAuthored()->GetOccupiedCount()==0,"authored rendering consulted baseline occupancy instead of metadata only");
        const blockgrid::Write Clear{{{0,0,0},{8,8,8}},{}};Require(Map.Apply(std::span(&Clear,1)),"authored edit fixture failed");
        Require(Snapshot->GetOccupiedCount()==512,"live authoring mutated the captured baseline");
        const auto Prior=Source.GetInfo().Revision;Source.SetAuthored(std::make_shared<const blockgrid::Field>(Map));Source.SetDemand(&Plan,1,Now);
        Require(Source.GetInfo().Revision>Prior&&Source.Capture().size()==1&&Source.Capture()[0]->Recipe->empty(),"edited authored air returned stale scenery");
        Source.SetDemand(nullptr,1,Now);Require(Source.GetInfo().Bytes==Map.GetSnapshotBytes(),"retired authored tiles leaked beyond retained baseline");
        std::stop_source Stop;Stop.request_stop();Require(!blockgrid::PrepareAuthoredVisual(*Snapshot,{0,0,0,0},Stop.get_token()),"canceled authored snapshot work ran");
    }
    void PartialRecipe(){
        blockgrid::Field Definitions;blockgrid::Definition Stair;Stair.Key="project:stairs";Stair.Geometry=blockgrid::Shape::Stairs;Require(Definitions.Define(Stair),"stairs fixture failed");
        const auto Id=Definitions.GetDefinitionId("project:stairs");auto Input=std::make_shared<blockgrid::VisualSourceResult>();
        Input->Features={{{1,1,1},{2,2,2},{Id,0}},{{1,1,1},{1.5f,2,2},{}}};
        blockgrid::VisualSourceTile Tile;Tile.Key={0,0,0,0};Tile.Batches={Input};
        const auto Prepared=blockgrid::PrepareVisualRecipe(Definitions,Tile,{});
        Require(Prepared&&Prepared->size()==1&&Prepared->front().Clipped,"partial shape clear was rejected instead of preserving its native chart");
        const auto &P=Prepared->front();Require(P.Minimum.x==1.5f&&P.GeometryMinimum==glm::vec3(1)&&P.GeometryMaximum==glm::vec3(2),"partial shape was stretched into a Boolean box");
    }
    void SceneryDemand(){
        const std::optional<std::array<std::int32_t,2>> Bounds{{-8,49}};
        const auto Plan=blockgrid::BuildVisualSourcePlan({0,20,0},512,Bounds);
        Require(Plan&&Plan->Roots.size()==242&&Plan->Roots==Plan->Leaves,"1024m scenery demand lost bounded complete tile coverage");
        Require(Plan->RequiredLeaves.size()==162,"requested source volume incorrectly included optional prefetch ring");
        for(const auto K:Plan->Roots)Require(K.Level==2&&K.Y>=-1&&K.Y<=0,"scenery request included undeclared vertical megatiles");
        const auto Again=blockgrid::BuildVisualSourcePlan({1,20,1},512,Bounds);Require(Again&&Again->Roots.size()==Plan->Roots.size(),"small motion churned the bounded scenery extent");
        const auto Large=blockgrid::BuildVisualSourcePlan({0,20,0},2048,Bounds);Require(Large&&Large->CapacityLimited&&Large->Roots.size()<=256,"large scenery demand silently truncated its coverage");
        Require(!blockgrid::BuildVisualSourcePlan({0,20,0},512,std::array<std::int32_t,2>{49,-8}),"invalid scenery vertical contract accepted");
    }
    void DistanceVariants(){
        const blockgrid::VisualVariantView View{{16,16,128}};
        const auto Error=blockgrid::VisualVariantAllowance({0,0,0,0},View,8);
        Require(Error>0&&Error<2,"visible-tile projection allowance was not conservative");
        const auto Focal=1080./(2*std::tan(70.*3.14159265358979323846/360));
        for(int Z=0;Z<=32;Z+=4)for(int Y=0;Y<=32;Y+=4)for(int X=0;X<=32;X+=4){
            const glm::dvec3 P{X,Y,Z};for(unsigned Axis=0;Axis<3;++Axis)for(double Sign:{-1.,1.}){
                auto Q=P;Q[Axis]=std::clamp(Q[Axis]+Error*Sign,0.,32.);
                const glm::dvec2 A{Focal*(P.x-16)/(128-P.z),Focal*(P.y-16)/(128-P.z)};
                const glm::dvec2 B{Focal*(Q.x-16)/(128-Q.z),Focal*(Q.y-16)/(128-Q.z)};
                Require(glm::length(A-B)<=8,"projected source-reference displacement exceeded explicit pixel error");
            }
        }
        Require(blockgrid::VisualVariantAllowance({0,0,0,0},blockgrid::VisualVariantView{{16,16,16}},8)==0,"camera-crossing tile received approximate projection allowance");
        for(const auto Direction:{glm::dvec3(1,0,0),glm::dvec3(-1,0,0),glm::dvec3(0,0,1),glm::dvec3(1,.5,-1)}){
            auto Rotated=View;Rotated.Forward=Direction;
            Require(blockgrid::VisualVariantAllowance({0,0,0,0},Rotated,8)==Error,"camera rotation changed a certified distance tier");
        }
        blockgrid::VisualSource Source({"Procedural","variants","seed",""});blockgrid::Field Definitions;
        std::vector<std::function<void()>> Jobs;Source.SetQueue([&](std::function<void()> Work){Jobs.push_back(std::move(Work));return true;});
        VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,0}};const auto Now=blockgrid::VisualSource::Clock::now();Source.SetDemand(&Plan,1,Now);
        const SpatialResidencyAudience Issuer{{11,1},1};const auto Request=Source.Take(Issuer,Now);
        auto Input=std::make_shared<blockgrid::VisualSourceResult>();Input->Token=Request->Token;
        Input->Features={{{1,1,1},{2,2,2},{blockgrid::Stone,0}},{{2.25f,1,1},{3.25f,2,2},{blockgrid::Stone,0}}};
        Require(Source.Complete(Input,Issuer,Definitions,Now).empty()&&Jobs.size()==1,"variant baseline did not use existing worker queue");
        Jobs.front()();Jobs.clear();Source.SetDemand(&Plan,1,Now);const auto Exact=Source.Capture().front();const auto ExactBytes=Source.GetInfo().Bytes;
        Source.UpdateVariants(Definitions,blockgrid::VisualVariantView{{10000,0,0}},0,{});Require(Jobs.empty()&&Source.Capture().front()==Exact,"exact default started approximate work");
        Source.UpdateVariants(Definitions,blockgrid::VisualVariantView{{10000,0,0}},1,{});
        Require(Jobs.size()==1&&Source.Capture().front()==Exact,"variant replaced exact display before immutable preparation");
        Jobs.front()();Jobs.clear();Source.UpdateVariants(Definitions,blockgrid::VisualVariantView{{10000,0,0}},1,{});
        const auto Coarse=Source.Capture().front();Require(Coarse->Recipe->size()==1&&Coarse->Identity!=Exact->Identity,"distance policy did not simplify actual recipe boxes");
        Require(Source.Owns(Coarse->Key,Coarse->Identity)&&Source.Owns(Exact->Key,Exact->Identity)&&Source.GetInfo().Bytes>ExactBytes,"certifiable exact fallback/variant accounting was lost");
        for(unsigned I=0;I<100;++I)Source.UpdateVariants(Definitions,blockgrid::VisualVariantView{{10001,0,0}},1,{});
        Require(Jobs.empty()&&Source.Capture().front()==Coarse,"stable distance tier repeatedly scheduled work");
        auto Rotated=blockgrid::VisualVariantView{{10000,0,0}};Rotated.Forward={-1,0,0};
        Source.UpdateVariants(Definitions,Rotated,1,{});
        Require(Jobs.empty()&&Source.Capture().front()==Coarse&&Source.Owns(Coarse->Key,Coarse->Identity),"turn retracted owned distant scenery before replacement");
        Source.UpdateVariants(Definitions,blockgrid::VisualVariantView{{16,16,16}},1,{});
        Require(Source.Capture().front()==Exact&&Source.GetInfo().Bytes==ExactBytes,"approach failed to restore exact source or release variant bytes");
        const blockgrid::Region Resident{{2,0,0},{3,3,3}};
        Source.UpdateVariants(Definitions,blockgrid::VisualVariantView{{10000,0,0}},1,std::span(&Resident,1));Require(Jobs.size()==1,"resident-protected variant was not queued");
        Jobs.front()();Jobs.clear();Source.UpdateVariants(Definitions,blockgrid::VisualVariantView{{10000,0,0}},1,std::span(&Resident,1));
        Require(Source.Capture().front()==Exact,"coarse proxy crossed certified exact-resident air");
        Source.UpdateVariants(Definitions,blockgrid::VisualVariantView{{10000,0,0}},1,{});Require(Jobs.size()==1,"resident retirement failed to invalidate variant protection");
        Source.Invalidate();Jobs.front()();Jobs.clear();Require(Source.Capture().empty()&&Source.GetInfo().Bytes==0&&Source.GetInfo().GlobalPreparationJobs==0,"retired variant work retained geometry/resources");

        Source.SetDemand(&Plan,2,Now);const auto Edit=Source.Take(Issuer,Now);Input=std::make_shared<blockgrid::VisualSourceResult>();Input->Token=Edit->Token;
        Input->Features={{{1,1,1},{4,2,2},{blockgrid::Stone,0}},{{2,1,1},{3,2,2},{}}};
        Require(Source.Complete(Input,Issuer,Definitions,Now).empty(),"protected clear fixture rejected");Jobs.front()();Jobs.clear();Source.SetDemand(&Plan,2,Now);
        const auto Edited=Source.Capture().front();Require(Edited->Protected&&Edited->Protected->size()==1&&Edited->Recipe->size()==2,"ordered clear provenance was discarded");
        Source.UpdateVariants(Definitions,blockgrid::VisualVariantView{{10000,0,0}},1,{});Jobs.front()();Jobs.clear();Source.UpdateVariants(Definitions,blockgrid::VisualVariantView{{10000,0,0}},1,{});
        Require(Source.Capture().front()==Edited,"approximation filled an acknowledged clear opening");
        Require(Definitions.GetOccupiedCount()==0,"variant preparation materialized authoritative cells");
    }
    void IssuerRetirement(){
        blockgrid::VisualSource Source({"Procedural","issuer","seed",""});blockgrid::Field Definitions;bool Current=true;
        Source.SetIssuerCheck([&](SpatialResidencyAudience){return Current;});
        std::vector<std::function<void()>> Jobs;Source.SetQueue([&](std::function<void()> Work){Jobs.push_back(std::move(Work));return true;});
        VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,0}};const auto Now=blockgrid::VisualSource::Clock::now();const SpatialResidencyAudience Issuer{{11,1},1};
        Source.SetDemand(&Plan,1,Now);auto Request=Source.Take(Issuer,Now);auto Result=std::make_shared<blockgrid::VisualSourceResult>();Result->Token=Request->Token;
        Result->Features.push_back({{1,1,1},{2,2,2},{blockgrid::Stone,0}});Require(Source.Complete(Result,Issuer,Definitions,Now).empty(),"issuer preparation did not queue");
        Jobs.front()();Jobs.clear();Current=false;Source.SetDemand(&Plan,1,Now);
        Require(Source.Capture().empty()&&Source.GetInfo().Ready==0&&Source.GetInfo().Bytes==0&&Source.GetInfo().LastFailure=="IssuerRetired","revoked issuer's completed worker result was admitted");
        Require(!Source.Take(Issuer,Now),"retired Script received new source callback work");
        Current=true;Request=Source.Take(Issuer,Now);Require(bool(Request),"replacement current issuer could not retry");Result=std::make_shared<blockgrid::VisualSourceResult>();Result->Token=Request->Token;
        Result->Features.push_back({{1,1,1},{2,2,2},{blockgrid::Stone,0}});Require(Source.Complete(Result,Issuer,Definitions,Now).empty(),"replacement preparation did not queue");
        Current=false;Source.SetDemand(&Plan,1,Now);Jobs.front()();Jobs.clear();
        Require(Source.Capture().empty()&&Source.GetInfo().GlobalPreparationJobs==0,"revocation before worker completion retained a job or newly published source");
        Current=true;Request=Source.Take(Issuer,Now);Result=std::make_shared<blockgrid::VisualSourceResult>();Result->Token=Request->Token;Require(Source.Complete(Result,Issuer,Definitions,Now).empty(),"positive issuer control did not queue");
        Jobs.front()();Jobs.clear();Source.SetDemand(&Plan,1,Now);Require(Source.Capture().size()==1,"positive issuer result denied");
        Current=false;Source.SetDemand(&Plan,1,Now);Require(Source.Capture().size()==1,"Script retirement incorrectly withdrew already admitted native-owned baseline");
    }
    void OptionalPrefetch(){
        blockgrid::VisualSource Source({"Procedural","prefetch","seed",""});blockgrid::Field Definitions;
        VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{1,0,0,0},{0,0,0,0}};
        std::vector<VisualTileKey> Required{{0,0,0,0}};const auto Now=blockgrid::VisualSource::Clock::now();const SpatialResidencyAudience Issuer{{11,1},1};
        Source.SetDemand(&Plan,1,Now,std::span<const VisualTileKey>(Required));
        auto Request=Source.Take(Issuer,Now);Require(Request&&Request->Key==Required.front(),"optional ring was scheduled before requested volume");
        auto Value=std::make_shared<blockgrid::VisualSourceResult>();Value->Token=Request->Token;Require(Source.Complete(Value,Issuer,Definitions,Now).empty(),"required empty certificate failed");
        auto Info=Source.GetInfo();Require(Info.RequiredTiles==1&&Info.RequiredReady==1&&Info.RequiredPending==0&&Info.OptionalTiles==1&&Info.Requested==1,"required coverage incorrectly waited for optional source work");
        Request=Source.Take(Issuer,Now);Require(Request&&Request->Key==Plan.Roots.front(),"bounded optional source work disappeared");Value=std::make_shared<blockgrid::VisualSourceResult>();Value->Token=Request->Token;
        Value->Features.push_back({{33,1,1},{34,2,2},{blockgrid::Stone,0}});Require(Source.Complete(Value,Issuer,Definitions,Now).empty(),"optional source recipe failed");
        Require(Source.GetInfo().Ready==2&&Source.Capture().size()==1&&Source.Capture().front()->Recipe->empty()&&Source.CaptureDemand()==Required,"optional source recipe consumed required render closure");
        const auto Before=Source.GetInfo().Bytes;Required={{1,0,0,0}};Source.SetDemand(&Plan,1,Now,std::span<const VisualTileKey>(Required));
        Require(Source.Capture().size()==1&&Source.Capture().front()->Recipe->size()==1&&Source.GetInfo().RequiredPending==0&&Source.GetInfo().Bytes==Before,"entering prefetched tile regenerated content or lost exact requested volume");
    }
    void RetainedWorkBudget(){
        blockgrid::VisualSource Source({"Procedural","pins","seed",""});blockgrid::Field Definitions;
        VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,0}};const auto Now=blockgrid::VisualSource::Clock::now();const SpatialResidencyAudience Issuer{{11,1},1};
        std::vector<std::function<void()>> Jobs;
        Source.SetQueue([&](std::function<void()> Work){Jobs.push_back(std::move(Work));return true;});Source.SetDemand(&Plan,1,Now);
        auto Request=Source.Take(Issuer,Now);auto Value=std::make_shared<blockgrid::VisualSourceResult>();Value->Token=Request->Token;
        Value->Features.push_back({{1,1,1},{2,2,2},{blockgrid::Stone,0}});
        Require(Source.Complete(Value,Issuer,Definitions,Now).empty(),"retained input fixture did not queue");
        auto Info=Source.GetInfo();const auto Charge=Info.GlobalPreparationBytes;
        Require(Charge>8*1024*1024&&Charge<=16*1024*1024&&Info.PreparationBytes==Charge,"actual input/metadata pins were omitted from preparation reservation");
        Source.Invalidate();Require(Source.GetInfo().Bytes==0&&Source.GetInfo().GlobalPreparationBytes==Charge,"cancel released still-pinned queued input charge");
        Jobs.front()();Require(Source.GetInfo().GlobalPreparationBytes==Charge,"completed but retained worker closure released its input charge");
        Jobs.clear();Require(Source.GetInfo().GlobalPreparationBytes==0&&Source.GetInfo().GlobalPreparationJobs==0,"drained canceled worker leaked reservation");
        // A rejected queue may retain a copied callable until its own unwind.
        // The shared Work charge must survive either ownership outcome.
        Source.SetQueue([&](std::function<void()> Work){Jobs.push_back(std::move(Work));return false;});Source.SetDemand(&Plan,2,Now);
        Request=Source.Take(Issuer,Now);Value=std::make_shared<blockgrid::VisualSourceResult>();Value->Token=Request->Token;
        Require(Source.Complete(Value,Issuer,Definitions,Now)=="Busy"&&Source.GetInfo().GlobalPreparationBytes>0,"queue rejection lost retained closure charge");
        Source.Invalidate();Jobs.front()();Jobs.clear();Require(Source.GetInfo().GlobalPreparationBytes==0,"rejected queue drain leaked reservation");
        Source.SetQueue({});Source.SetDemand(&Plan,3,Now);Request=Source.Take(Issuer,Now);Value=std::make_shared<blockgrid::VisualSourceResult>();Value->Token=Request->Token;
        Value->Features.reserve(200000);Value->Features.push_back({{1,1,1},{2,2,2},{blockgrid::Stone,0}});
        Require(Source.Complete(Value,Issuer,Definitions,Now)=="PreparationInputExceeded"&&Source.GetInfo().GlobalPreparationBytes==0,"impossible work footprint became permanent Busy or uncharged admission");
    }
    void QueueOwnerRebind(){
        blockgrid::VisualSource Source({"Procedural","rebind","seed",""});blockgrid::Field Definitions;
        VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,0}};const auto Now=blockgrid::VisualSource::Clock::now();const SpatialResidencyAudience Issuer{{11,1},1};
        std::vector<std::function<void()>> OldJobs,NewJobs;auto OldWorld=std::make_shared<int>(1),NewWorld=std::make_shared<int>(2);
        std::weak_ptr<int> OldOwner=OldWorld,NewOwner=NewWorld;
        Source.SetQueue([OldOwner,&OldJobs](std::function<void()> Work){if(!OldOwner.lock())return false;OldJobs.push_back(std::move(Work));return true;});Source.SetDemand(&Plan,1,Now);
        auto Request=Source.Take(Issuer,Now);auto Value=std::make_shared<blockgrid::VisualSourceResult>();Value->Token=Request->Token;
        Require(Source.Complete(Value,Issuer,Definitions,Now).empty()&&OldJobs.size()==1,"old owner fixture did not enqueue");
        const auto OldCharge=Source.GetInfo().GlobalPreparationBytes;
        Source.SetQueue([NewOwner,&NewJobs](std::function<void()> Work){if(!NewOwner.lock())return false;NewJobs.push_back(std::move(Work));return true;});Source.SetDemand(&Plan,2,Now);OldWorld.reset();
        Require(OldOwner.expired()&&Source.Capture().empty()&&Source.GetInfo().GlobalPreparationBytes==OldCharge,"owner rebind retained old authority or prematurely released old input");
        OldJobs.front()();OldJobs.clear();Require(Source.GetInfo().GlobalPreparationBytes==0,"old-world cancellation failed to drain");
        Request=Source.Take(Issuer,Now);Value=std::make_shared<blockgrid::VisualSourceResult>();Value->Token=Request->Token;
        Require(Source.Complete(Value,Issuer,Definitions,Now).empty()&&NewJobs.size()==1&&OldJobs.empty(),"new context reused retired world's queue");
        NewJobs.front()();NewJobs.clear();Source.SetDemand(&Plan,2,Now);Require(Source.Capture().size()==1&&Source.GetInfo().GlobalPreparationBytes==0,"rebound owner could not admit a new native baseline");
    }
    void RegionalInvalidation(){
        blockgrid::VisualSource Source({"Procedural","regional-edits","seed",""});blockgrid::Field Definitions;
        VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,0},{1,0,0,0}};const auto Now=blockgrid::VisualSource::Clock::now();const SpatialResidencyAudience Issuer{{11,1},1};
        const auto Fill=[&](){const auto R=Source.Take(Issuer,Now);Require(bool(R),"regional fixture request missing");auto V=std::make_shared<blockgrid::VisualSourceResult>();V->Token=R->Token;
            const auto P=glm::vec3(R->Key.Minimum(1))+glm::vec3(1);V->Features.push_back({P,P+glm::vec3(1),{blockgrid::Stone,0}});Require(Source.Complete(V,Issuer,Definitions,Now).empty(),"regional fixture failed");};
        Source.SetDemand(&Plan,1,Now);Fill();Fill();const auto Revision=Source.GetInfo().Revision;const auto Unrelated=Source.Capture().back();
        Plan.Roots.push_back({2,0,0,0});Plan.Leaves=Plan.Roots;Source.SetDemand(&Plan,1,Now);
        std::vector<std::function<void()>> Jobs;Source.SetQueue([&](std::function<void()> Work){Jobs.push_back(std::move(Work));return true;});Fill();
        const auto Charge=Source.GetInfo().GlobalPreparationBytes;Require(Jobs.size()==1&&Charge>0,"unrelated native preparation did not queue");
        Source.InvalidateRegion({{1,1,1},{2,2,2}});
        Require(Source.GetInfo().Revision==Revision&&Source.Capture().size()==1&&Source.Capture().front()==Unrelated&&Source.Owns(Unrelated->Key,Unrelated->Identity),"one-cell regional edit discarded unrelated source epoch/identity");
        Require(Source.GetInfo().Preparing==1&&Source.GetInfo().GlobalPreparationBytes==Charge,"regional edit canceled unrelated native preparation");
        Jobs.front()();Jobs.clear();Source.SetDemand(&Plan,1,Now);Require(Source.Capture().size()==2&&Source.GetInfo().RequiredPending==1,"unrelated worker result did not admit across regional edit");
        auto R=Source.Take(Issuer,Now);Require(R&&R->Key==Plan.Roots.front()&&R->Batch==0,"edited tile did not restart at a fresh batch");auto Old=std::make_shared<blockgrid::VisualSourceResult>();Old->Token=R->Token;
        Source.InvalidateRegion({{1,1,1},{2,2,2}});Require(Source.Complete(Old,Issuer,Definitions,Now)=="Stale","pre-edit callback result returned through regional invalidation");
        Fill();Require(Jobs.size()==1,"edited tile did not queue");Source.InvalidateRegion({{1,1,1},{2,2,2}});Require(Source.GetInfo().GlobalPreparationBytes>0,"regional cancellation released still-pinned worker input");
        Jobs.front()();Jobs.clear();Source.SetDemand(&Plan,1,Now);Require(Source.Capture().size()==2&&Source.Owns(Unrelated->Key,Unrelated->Identity),"canceled edited result admitted or unrelated baseline changed");
        Source.SetQueue({});Fill();Require(Source.Capture().size()==3,"edited root could not recover");
        const auto Before=Source.Capture();Source.InvalidateRegion({{-1,0,0},{0,1,1}});Require(Source.Capture()==Before,"half-open negative edit invalidated touching positive tile");
        bool Invalid=false;try{Source.InvalidateRegion({{0,0,0},{0,1,1}});}catch(const std::invalid_argument&){Invalid=true;}Require(Invalid&&Source.Capture()==Before,"invalid region mutated source state");
        Source.Invalidate();Require(Source.Capture().empty()&&Source.GetInfo().Revision>Revision,"global invalidation no longer withdrew every unrelated tile");
    }
    void RefinedRegionalInvalidation(){
        blockgrid::VisualSource Source({"Procedural","refined-edits","seed",""});blockgrid::Field Definitions;
        VisualTilePlan Plan;const VisualTileKey Parent{0,0,0,1};Plan.Roots={Parent};const auto Children=Parent.Children();Plan.Leaves.assign(Children.begin(),Children.end());
        const auto Now=blockgrid::VisualSource::Clock::now();const SpatialResidencyAudience Issuer{{11,1},1};Source.SetDemand(&Plan,1,Now);
        const auto Fill=[&](){const auto R=Source.Take(Issuer,Now);Require(bool(R),"refined edit fixture request missing");auto V=std::make_shared<blockgrid::VisualSourceResult>();V->Token=R->Token;Require(Source.Complete(V,Issuer,Definitions,Now).empty(),"refined edit fixture failed");return R->Key;};
        Require(Fill()==Parent,"initial coarse parent was not requested first");const auto Coarse=Source.Capture().front();
        for(unsigned I=0;I<8;++I){Fill();if(I<7)Require(Source.Capture().size()==1&&Source.Capture().front()==Coarse,"regional support weakened ordinary all-eight initial refinement");}
        const auto Before=Source.Capture();Require(Before.size()==8,"complete fine cohort missing");
        Source.InvalidateRegion({{1,1,1},{2,2,2}});const auto Held=Source.Capture();
        Require(Held.size()==7&&Source.GetInfo().RequiredPending==1&&!Source.Owns(Coarse->Key,Coarse->Identity),"regional fine edit discarded siblings or retained stale coarse fallback");
        for(const auto &Tile:Held)Require(std::ranges::find(Before,Tile)!=Before.end()&&Source.Owns(Tile->Key,Tile->Identity),"unchanged fine sibling acquired a new identity");
        Require(Fill()==VisualTileKey{0,0,0,0}&&Source.Capture().size()==8&&Source.GetInfo().RequiredPending==0,"edited leaf was blocked behind unnecessary coarse regeneration");
        Require(!Source.Take(Issuer,Now),"unused invalidated coarse fallback was eagerly regenerated");
        Plan.Leaves={Parent};Source.SetDemand(&Plan,1,Now);Require(Source.Capture().empty()&&Fill()==Parent&&Source.Capture().size()==1&&Source.Capture().front()->Identity!=Coarse->Identity,"coarsening after edit reused stale parent or failed fresh demand");
    }
    void PredictiveRefinement(){
        blockgrid::VisualSource Source({"Procedural","predictive","seed",""});blockgrid::Field Definitions;VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,0}};
        const auto Now=blockgrid::VisualSource::Clock::now();const SpatialResidencyAudience Issuer{{11,1},1};Source.SetDemand(&Plan,1,Now);
        const auto R=Source.Take(Issuer,Now);auto V=std::make_shared<blockgrid::VisualSourceResult>();V->Token=R->Token;float X=1;
        for(unsigned I=0;I<70;++I){const float Width=.1f+.001f*(I+1);V->Features.push_back({{X,1,1},{X+Width,2,2},{blockgrid::Stone,0}});X+=Width+.01f;}
        Require(Source.Complete(V,Issuer,Definitions,Now).empty(),"predictive source fixture rejected");const auto Exact=Source.Capture().front();
        const auto ViewAt=[&](double Allowance){blockgrid::VisualVariantView View{{16,16,33}};const auto Unit=blockgrid::VisualVariantAllowance(Plan.Roots.front(),View,4);View.Position.z=32+Allowance/Unit;return View;};
        Source.UpdateVariants(Definitions,ViewAt(.3),4,{});Source.UpdateVariants(Definitions,ViewAt(.3),4,{});const auto Coarse=Source.Capture().front();
        Require(Coarse->Recipe->size()==1&&Source.Owns(Coarse->Key,Coarse->Identity)&&Source.Owns(Exact->Key,Exact->Identity),"predictive fixture lacked a certifiable cheaper and exact representation");
        Source.UpdateVariants(Definitions,ViewAt(.16),4,{});
        Require(Source.Capture().front()==Exact&&Source.Owns(Coarse->Key,Coarse->Identity),"approach failed to prepare exact GPU content while prior tier remained valid");
        Source.UpdateVariants(Definitions,ViewAt(.1),4,{});
        Require(!Source.Owns(Coarse->Key,Coarse->Identity)&&Source.Owns(Exact->Key,Exact->Identity),"expired over-bound proxy remained certifiable");
        Source.UpdateVariants(Definitions,ViewAt(.3),4,{});Source.UpdateVariants(Definitions,ViewAt(.3),4,{});
        Require(Source.Capture().front()->Identity==Coarse->Identity,"deterministic tier acquired unbounded identity history across a reversal");
        const blockgrid::Region Near{{2,0,0},{3,3,3}};Source.UpdateVariants(Definitions,ViewAt(.3),4,std::span(&Near,1));
        Require(!Source.Owns(Coarse->Key,Coarse->Identity),"resident fence left a previous derivation family valid");
        Source.InvalidateRegion({{1,1,1},{2,2,2}});Require(!Source.Owns(Exact->Key,Exact->Identity)&&!Source.Owns(Coarse->Key,Coarse->Identity),"regional edit resurrected an exact or derived fallback");
    }
    void AuthoredExactCoalescing(){
        blockgrid::Field Map;const blockgrid::Write Fill{{{0,0,0},{32,16,16}},{blockgrid::Stone,0}};Require(Map.Apply(std::span(&Fill,1)),"authored union fixture failed");
        auto Snapshot=std::make_shared<const blockgrid::Field>(Map);const auto Raw=blockgrid::PrepareAuthoredVisual(*Snapshot,{0,0,0,0},{});
        Require(Raw&&Raw->size()==16,"authored source fixture did not span sixteen leaves");
        blockgrid::VisualSource Source({"Authored","exact-map","",""});Source.SetAuthored(Snapshot);VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,0}};const auto Now=blockgrid::VisualSource::Clock::now();Source.SetDemand(&Plan,1,Now);
        Require(Source.Capture().size()==1&&Source.Capture().front()->Recipe->size()==1&&Source.GetInfo().AuthoredRawFeatures==16&&Source.GetInfo().AuthoredExactFeatures==1,"native authored source failed exact cross-leaf16-to1 coalescing");
        const std::array<blockgrid::Write,2> Edits{blockgrid::Write{{{8,0,4},{9,8,5}},{}},blockgrid::Write{{{2,2,2},{4,4,4}},{blockgrid::Brick,7}}};
        Require(Map.Apply(Edits),"authored door/material fixture failed");Source.SetAuthored(std::make_shared<const blockgrid::Field>(Map));Source.SetDemand(&Plan,1,Now);
        const auto Features=Source.Capture().front()->Recipe;
        for(int Z=0;Z<16;++Z)for(int Y=0;Y<16;++Y)for(int X=0;X<32;++X){const glm::vec3 P{X+.5f,Y+.5f,Z+.5f};blockgrid::Block Value{};unsigned Hits=0;
            for(const auto &F:*Features)if(glm::all(glm::greaterThanEqual(P,F.Minimum))&&glm::all(glm::lessThan(P,F.Maximum))){Value=F.Value;++Hits;}
            Require(Hits<=1&&Value==Map.Get({X,Y,Z}),"authored exact union changed clear/material/orientation at a cell");
        }
        Require(Source.GetAuthored()->GetOccupiedCount()==0,"authored visual aggregation materialized far authority");
    }
    void AuthoredRawPressureFallback(){
        blockgrid::Field Map;Require(Map.DefineChannel({"pressure",blockgrid::ChannelKind::UInt8,0,true,false,false,false}),"authored pressure channel failed");
        blockgrid::PackedStateWrite Packed;Packed.Destination={{0,0,0},{32,32,32}};Packed.Values.resize(32768);
        for(auto &Cell:Packed.Values){Cell.Value={blockgrid::Stone,0};Cell.Values[0]=1;}
        const blockgrid::Operation Fill=std::move(Packed);Require(Map.ApplyOperations(std::span(&Fill,1)),"authored pressure map failed");
        const auto Snapshot=std::make_shared<const blockgrid::Field>(Map);const auto Pins=Snapshot->GetSnapshotBytes();Require(Pins>4*1024*1024&&Pins<8*1024*1024,"authored pressure fixture pin size changed");
        blockgrid::VisualSource Blocker({"Procedural","blocker","seed",""}),Source({"Authored","pressure-map","",""});blockgrid::Field Definitions;
        std::vector<std::function<void()>> Jobs;const auto Queue=[&](std::function<void()> Work){Jobs.push_back(std::move(Work));return true;};Blocker.SetQueue(Queue);Source.SetQueue(Queue);
        VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,0}};const auto Now=blockgrid::VisualSource::Clock::now();Blocker.SetDemand(&Plan,1,Now);const auto R=Blocker.Take({{11,1},1},Now);auto Empty=std::make_shared<blockgrid::VisualSourceResult>();Empty->Token=R->Token;
        Require(Blocker.Complete(Empty,{{11,1},1},Definitions,Now).empty(),"authored pressure blocker failed");Source.SetAuthored(Snapshot);Source.SetDemand(&Plan,1,Now);
        Require(Jobs.size()==2&&Source.GetInfo().Preparing==1&&Source.GetInfo().PreparationBytes<Pins+2*1024*1024+65536&&Source.GetInfo().GlobalPreparationBytes<=16*1024*1024,"optional authored optimization rejected raw admission or exceeded original budget");
        for(auto &Job:Jobs)Job();Jobs.clear();Blocker.SetDemand(&Plan,1,Now);Source.SetDemand(&Plan,1,Now);
        Require(Source.Capture().size()==1&&Source.GetInfo().AuthoredRawFeatures==64&&Source.GetInfo().AuthoredExactFeatures==64&&Source.GetInfo().GlobalPreparationBytes==0,"raw exact snapshot lost features under coalescing backpressure");
    }
}
int main()try{Run("Procedural");PagedTokenExpiry();AuthoredSnapshot();PartialRecipe();SceneryDemand();Clipping();QueuedPreparation();PausedPreparation();IndexedRecipe();DistanceVariants();IssuerRetirement();OptionalPrefetch();RetainedWorkBudget();QueueOwnerRebind();RegionalInvalidation();RefinedRegionalInvalidation();PredictiveRefinement();AuthoredExactCoalescing();AuthoredRawPressureFallback();std::cout<<"[BlockGrid:LogicalSource] lifetime, paging, cohorts, bounded scenery demand, authored snapshots, worker cancellation, recipes, variants and clipping passed\n";return 0;}
catch(const std::exception &E){std::cerr<<"[BlockGrid:LogicalSource] "<<E.what()<<'\n';return 1;}
