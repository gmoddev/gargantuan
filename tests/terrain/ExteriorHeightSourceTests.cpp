#include "gargantuan/terrain/ExteriorHeightSource.hpp"
#include "gargantuan/terrain/RegionSource.hpp"
#include "gargantuan/terrain/Field.hpp"
#include "gargantuan/runtime/VisualTile.hpp"
#include "gargantuan/runtime/WorldVisualPolicy.hpp"
#include "terrain/SourceExteriorObserver.hpp"
#include "terrain/SourceExteriorInputs.hpp"
#include "terrain/VisualPayloadAccounting.hpp"
#include "terrain/ScenePersistence.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <iostream>
#include <limits>
#include <set>
#include <stdexcept>
#include "ExteriorHeightPlanReference.hpp"

using namespace gargantuan;using namespace gargantuan::terrain;
namespace {
    void Require(bool V,const char*M){if(!V)throw std::runtime_error(M);}
    template<class T,class E>T Take(std::expected<T,E>V){Require(V.has_value(),"expected typed exterior success");return std::move(*V);}
    AssetContentId Digest(std::uint8_t V){return AssetContentId::Hash(std::array{V});}
    ExteriorHeightDefinition Definition(){return {ExteriorHeightProvider::Procedural,"surface-v1",-8192,-8192,8192,8192,-16,64,.25,.125,0,6,{}};}
    void IdentityAndFraming(){
        auto D=Definition();auto Source=Take(RegionSource::Create({RegionSourceKind::Procedural,{},"terrain","recipe-v1","871904","{}","materials-v1"}));
        const auto Canonical=Source->GetBinding();const auto Revision=Source->GetRevision();
        const auto Bound=Take(Source->ConfigureExteriorHeight(D));
        Require(Canonical==Source->GetBinding()&&Revision==Source->GetRevision()&&Source->GetExteriorHeight()&&Bound==Source->GetExteriorHeightBinding(),"visual attachment mutated canonical authority");
        Require(Take(Source->ConfigureExteriorHeight(D))==Bound,"idempotent visual definition changed identity");
        auto Changed=D;Changed.Version="surface-v2";Require(!Source->ConfigureExteriorHeight(Changed)&&Take(BindExteriorHeight(Canonical,{},Changed))!=Bound,"derived version did not fence content");
        Changed=D;Changed.Provider=ExteriorHeightProvider::Baked;Changed.Manifest=Digest(9);
        Require(Changed.IsValid({})&&Take(BindExteriorHeight(Canonical,{},Changed))!=Bound,"baked digest/provider omitted from binding");
        Changed.Manifest={};Require(!Changed.IsValid({}),"baked definition accepted missing manifest");
        Changed=D;Changed.Manifest=Digest(8);Require(!Changed.IsValid({}),"procedural definition accepted unrelated baked namespace");
        Require(Take(BindExteriorHeight(Digest(2),{},D))!=Bound&&Take(BindExteriorHeight(Canonical,{1},D))!=Bound,"canonical source/grid binding lost");
        Changed=D;Changed.ErrorQuadratic=.01;Require(Take(BindExteriorHeight(Canonical,{},Changed))!=Bound,"error certificate omitted from binding");
        Require(GetExteriorHeightError(D,{},0)==.125&&GetExteriorHeightError(D,{},1)==.25,"world-space error model changed units");
        Changed=D;Changed.ErrorLinear=std::numeric_limits<double>::max();Require(GetExteriorHeightError(Changed,{1},6)==.25,"error bound arithmetic overflowed");
        Changed.ErrorLinear=std::numeric_limits<double>::infinity();Require(!Changed.IsValid({}),"nonfinite declared error model accepted");
        Changed=D;Changed.ClosedShellDepth=0;Require(!Changed.IsValid({}),"missing protected shell was accepted");
        ExteriorHeightRequest R{{-2,-1,1},Canonical,Bound,Digest(0),7,3};
        ExteriorHeightPayload P;P.MaximumError=.125;P.Cells.fill(1);
        for(std::size_t I=0;I<P.Nodes.size();++I)P.Nodes[I]={3.+double(I%35)/256.,MaterialId(1+I%2)};
        const auto Bytes=Take(EncodeExteriorHeight(R,P));Require(Bytes.size()==ExteriorHeightFrameBytes&&Bytes.size()<35*35*35*6,"height frame retained Y slabs");
        constexpr std::array<MaterialId,2>Materials{1,2};const auto Q=Take(DecodeExteriorHeight(Bytes,R,D,{},Materials));
        Require(Q.Nodes==P.Nodes&&Q.Cells==P.Cells&&Q.MaximumError==P.MaximumError,"height/top material frame changed values");
        auto Stale=R;++Stale.Generation;const auto Denied=DecodeExteriorHeight(Bytes,Stale,D,{},Materials);
        Require(!Denied&&Denied.error()==ExteriorHeightError::Stale,"generation fence absent");
        Stale=R;Stale.OverrideDigest=Digest(5);Require(!DecodeExteriorHeight(Bytes,Stale,D,{},Materials),"override fence absent");
        Stale=R;++Stale.Epoch;Require(!DecodeExteriorHeight(Bytes,Stale,D,{},Materials),"lifetime epoch fence absent");
        auto Short=Bytes;Short.pop_back();Require(!DecodeExteriorHeight(Short,R,D,{},Materials),"truncated frame accepted");
        Short=Bytes;Short.push_back(0);Require(!DecodeExteriorHeight(Short,R,D,{},Materials),"trailing frame accepted");
        Short=Bytes;Short[0]^=1;Require(!DecodeExteriorHeight(Short,R,D,{},Materials),"volume/foreign magic accepted");
        constexpr std::array<MaterialId,1>Missing{1};Require(!DecodeExteriorHeight(Bytes,R,D,{},Missing),"unknown top material accepted");
        auto Bad=P;Bad.Cells[0]=2;Require(!EncodeExteriorHeight(R,Bad),"unsupported certificate flag accepted");
        Bad=P;Bad.Nodes[0].Height=std::numeric_limits<double>::quiet_NaN();Require(!EncodeExteriorHeight(R,Bad),"nonfinite height accepted");
        Bad=P;Bad.Nodes[0].Height=100;Require(!DecodeExteriorHeight(Take(EncodeExteriorHeight(R,Bad)),R,D,{},Materials),"height escaped closed envelope");
        Bad=P;Bad.MaximumError=1;Require(!DecodeExteriorHeight(Take(EncodeExteriorHeight(R,Bad)),R,D,{},Materials),"height error contract exceeded");
        Bad=P;Bad.Nodes[0].Height=-15;Require(!DecodeExteriorHeight(Take(EncodeExteriorHeight(R,Bad)),R,D,{},Materials),"eligible shell escaped closed bottom");
        auto Edge=D;Edge.MinX=-128;auto EdgeR=R;EdgeR.VisualBinding=Take(BindExteriorHeight(Canonical,{},Edge));
        Require(!DecodeExteriorHeight(Take(EncodeExteriorHeight(EdgeR,P)),EdgeR,Edge,{},Materials),"finite-edge support invented");
        auto Boundary=P;Boundary.Cells.fill(0);Boundary.Cells[0]=1;
        Edge=D;Edge.MaxXExclusive=-124;EdgeR=R;EdgeR.VisualBinding=Take(BindExteriorHeight(Canonical,{},Edge));
        Require(!DecodeExteriorHeight(Take(EncodeExteriorHeight(EdgeR,Boundary)),EdgeR,Edge,{},Materials),"sample-exclusive maximum admitted a support node on the boundary");
        ++Edge.MaxXExclusive;EdgeR.VisualBinding=Take(BindExteriorHeight(Canonical,{},Edge));
        Require(DecodeExteriorHeight(Take(EncodeExteriorHeight(EdgeR,Boundary)),EdgeR,Edge,{},Materials).has_value(),"last supported node before exclusive maximum rejected");
        std::stop_source Stop;Stop.request_stop();const auto Canceled=DecodeExteriorHeight(Bytes,R,D,{},Materials,Stop.get_token());
        Require(!Canceled&&Canceled.error()==ExteriorHeightError::Canceled,"payload canceled work ran");
        Require(!ExteriorHeightKey{INT64_MAX,0,0}.IsValid()&&!ExteriorHeightKey{0,INT64_MIN,6}.IsValid(),"overflow key accepted");
        std::cout<<"[Terrain:ExteriorHeight] frame="<<Bytes.size()<<" nativePayload="<<sizeof(P)<<" topology=2D-not-volume\n";
    }
    void Observer(){
        using S=ExteriorObserverStatus;auto D=Definition();std::size_t Reads{};
        const auto Air=[&](SamplePoint)->std::optional<Sample>{++Reads;return Sample{1,0};};
        auto P=ProveExteriorObserver(D,{}, {-.25,2,-.25},Air);
        Require(P.Status==S::Exterior&&P.SamplesRead==252&&Reads==252,"walking exterior required eye above all remote heights");
        const auto Ceiling=[](SamplePoint K)->std::optional<Sample>{return K.Y==7?Sample{-1,1}:Sample{1,0};};
        Require(ProveExteriorObserver(D,{}, {0,2,0},Ceiling).Status==S::Volume,"cave ceiling granted exterior");
        const auto Unknown=[](SamplePoint K)->std::optional<Sample>{return K.Y==7?std::nullopt:std::optional(Sample{1,0});};
        Require(ProveExteriorObserver(D,{}, {0,2,0},Unknown).Status==S::Unknown,"missing fine support became air");
        Require(ProveExteriorObserver(D,{}, {0,2,0},[](auto)->std::optional<Sample>{return Sample{0,0};}).Status==S::Volume,"zero-density contact granted exterior");
        Require(ProveExteriorObserver(D,{}, {0,65,0},{}).Status==S::Exterior,"declared top exterior unnecessarily read canonical air");
        constexpr std::array Modified{ChunkKey{0,40,0}};
        Require(ProveExteriorObserver(D,{}, {0,65,0},{},Modified).Status==S::Volume,"edit above declared top bypassed eligibility");
        constexpr std::array Unrelated{ChunkKey{20,0,20}};
        Require(ProveExteriorObserver(D,{}, {0,2,0},Air,Unrelated).Status==S::Exterior,"unrelated edit invalidated local exterior");
        Require(ProveExteriorObserver(D,{}, {0,-17,0},Air).Status==S::Volume&&ProveExteriorObserver(D,{}, {-8193,2,0},Air).Status==S::Volume,"bottom/side granted top-only view");
        Require(ProveExteriorObserver(D,{}, {0,2,0},Air,{},251).Status==S::WorkLimit,"observer work bound ignored");
        std::stop_source Stop;Stop.request_stop();Require(ProveExteriorObserver(D,{}, {0,65,0},Air,{},4096,Stop.get_token()).Status==S::Canceled,"canceled proof granted exterior");
    }
    void ObserverAboveEditedSupport(){
        using S=ExteriorObserverStatus;
        const auto Air=[](SamplePoint)->std::optional<Sample>{return Sample{1,0};};
        for(const auto Shift:{-1,0,1}){
            const GridSpec Grid{std::int8_t(Shift)};const auto Spacing=Grid.GetSpacing();
            auto D=Definition();D.MinimumY*=Spacing;D.MaximumY*=Spacing;
            constexpr std::array Below{ChunkKey{0,0,0}},Overhead{ChunkKey{0,40,0}},Negative{ChunkKey{-1,-1,-1}};
            Require(ProveExteriorObserver(D,Grid,{.25*Spacing,65*Spacing,.25*Spacing},Air,Below).Status==S::Exterior,
                "bounded edit wholly below observer destroyed exterior eligibility");
            Require(ProveExteriorObserver(D,Grid,{.25*Spacing,33.9*Spacing,.25*Spacing},Air,Below).Status==S::Volume,
                "observer edit support guard was not conservative");
            Require(ProveExteriorObserver(D,Grid,{.25*Spacing,65*Spacing,.25*Spacing},Air,Overhead).Status==S::Volume,
                "edit above declared top lost volumetric eligibility fence");
            Require(ProveExteriorObserver(D,Grid,{-.25*Spacing,2*Spacing,-.25*Spacing},Air,Negative).Status==S::Exterior,
                "negative edited support used truncation instead of bounded lattice height");
            Require(ProveExteriorObserver(D,Grid,{-.25*Spacing,.9*Spacing,-.25*Spacing},Air,Negative).Status==S::Volume,
                "negative edit support guard admitted a possible ceiling");
        }
        const auto D=Definition();constexpr std::array Below{ChunkKey{0,0,0}};
        constexpr std::array AboveDeclaration{ChunkKey{0,40,0}};
        Require(ProveExteriorObserver(D,{}, {.25,2000,.25},{},AboveDeclaration).Status==S::Volume,
            "out-of-envelope edit was admitted through a new high-altitude representation policy");
        const auto Unknown=[](SamplePoint)->std::optional<Sample>{return {};};
        const auto Ceiling=[](SamplePoint P)->std::optional<Sample>{return P.Y==40?Sample{-1,1}:Sample{1,0};};
        Require(ProveExteriorObserver(D,{}, {.25,34,.25},Unknown,Below).Status==S::Unknown,
            "observer above edit support certified unavailable canonical density as air");
        Require(ProveExteriorObserver(D,{}, {.25,34,.25},Ceiling,Below).Status==S::Volume,
            "observer above edited support skipped an actual canonical cave ceiling");
        Require(ExteriorReadsOverride({0,0,0},{0,-20,0})&&ExteriorReadsOverride({0,0,0},{0,20,0}),
            "spatial observer eligibility shortened the all-Y geometry override dependency");
    }
    void DensityKnowledge(){
        Field F;constexpr ChunkKey Key{0,0,0};const auto Edit=[&](Sample Value){
            auto Captured=Take(F.Capture(std::array{Key}));const std::array W{SampleWrite{{2,2,2},Value}};
            return Take(Field::Prepare(std::move(Captured),W));};
        Take(F.Commit(Edit({-1024,1})));
        const ProjectId Project{{8,4,2,1}};const TerrainDatasetId Dataset{4,9};
        const auto Capture=Take(CaptureTerrain(F,Project,Dataset));
        auto Artifacts=std::make_shared<const std::vector<TerrainArtifact>>(Capture.Artifacts);
        const auto Reader=[Artifacts](const TerrainArtifactId&Id,std::size_t Max){return ReadCapturedTerrainArtifact(*Artifacts,Id,Max);};
        const auto*Root=FindTerrainArtifact(Capture.Artifacts,{TerrainArtifactPurpose::Manifest,Capture.ManifestDigest});
        const auto Manifest=Take(DecodeTerrainManifest(*Root->Bytes,Project,Dataset));
        auto Source=Take(RegionSource::Create({RegionSourceKind::Authored,{},"density-proof","baseline-v1","","{}","materials-v1"},Manifest,Reader));
        Take(Source->ConfigureExteriorHeight(Definition()));
        const auto Binding=Source->GetBinding();
        const auto Initial=CaptureExteriorRequest(*Source,{0,0,0},7,9);
        Require(Initial&&Initial->CanonicalBinding==Binding&&Initial->VisualBinding==Source->GetExteriorHeightBinding(),"request lost native canonical/visual identity");
        const auto Commit=[&](Sample Value){auto E=Edit(Value);auto P=Take(Source->PrepareOverrides(E.GetPreview(),E.GetChanges()));
            Require(Source->Install(std::move(P)),"density fact install stale");Take(F.Commit(std::move(E)));};
        Commit({-1024,2});Require(Source->GetDensityRelation(Key)==SourceDensityRelation::Unchanged,"first material-only edit revoked baseline density proof");
        const auto Painted=CaptureExteriorRequest(*Source,{0,0,0},7,9);
        Require(Painted&&Painted->OverrideDigest!=Initial->OverrideDigest,"paint footprint did not fence height material payload");
        Require(ExteriorReadsOverride({0,0,0},{0,100,0})&&VisualReadsOverride(ExteriorRenderKey({0,0,0},Definition(),{}),{0,100,0}),"height digest ignored a vertical override slab");
        Require(!ExteriorReadsOverride({0,0,0},{8,0,8}),"unrelated footprint invalidated regional height input");
        Require(ExteriorHasOverrides(*Source,{1,0,0})&&!ExteriorHasOverrides(*Source,{8,8,0}),"adjacent edited halo was dispatched as unchanged baseline or invalidated unrelated patch");
        Require(!CaptureExteriorRequest(*Source,{0,0,0},0,9)&&!CaptureExteriorRequest(*Source,{0,0,0},7,0),"invalid token epoch/generation captured");
        Commit({-1024,3});Require(Source->GetDensityRelation(Key)==SourceDensityRelation::Unchanged,"material-only edit failed to carry prior exact density fact");
        Require(ProveSourceExteriorObserver(*Source,{2,65,2},{}).Status==ExteriorObserverStatus::Exterior,"verified paint blocked a declared exterior observer");
        Require(ProveSourceExteriorObserver(*Source,{2,2,2},{}).Status==ExteriorObserverStatus::Unknown,"paint fact substituted for missing physical column readiness");
        const auto Saved=Take(Source->EncodeRoot());
        auto Reopened=Take(RegionSource::Create({RegionSourceKind::Authored,{},"density-proof","baseline-v1","","{}","materials-v1"},Manifest,Reader));
        Take(Reopened->ConfigureExteriorHeight(Definition()));
        auto All=std::make_shared<std::vector<TerrainArtifact>>(Capture.Artifacts);
        const auto Override=Source->ReadOverride(Key);All->push_back({{TerrainArtifactPurpose::Chunk,Override->Digest},Override->Bytes});
        std::ranges::sort(*All,{},&TerrainArtifact::Id);
        const auto RestoredReader=[All](const TerrainArtifactId&Id,std::size_t Max){return ReadCapturedTerrainArtifact(*All,Id,Max);};
        Require(Reopened->RestoreRoot(Saved,RestoredReader).has_value(),"sorted fixture artifacts failed CAS restoration");
        Require(Reopened->GetDensityRelation(Key)==SourceDensityRelation::Unknown,"CAS root falsely persisted a runtime density proof");
        Require(ProveSourceExteriorObserver(*Reopened,{2,16,2},{}).Status==ExteriorObserverStatus::Volume,"reopened unknown geometry borrowed paint eligibility inside edited support");
        Require(ProveSourceExteriorObserver(*Reopened,{2,65,2},{}).Status==ExteriorObserverStatus::Exterior,"restored bounded edit below observer destroyed spatial eligibility");
        Require(!Reopened->RememberDensityRelation(Key,Digest(99),SourceDensityRelation::Unchanged),"foreign override digest granted eligibility");
        const auto Revision=Reopened->GetRevision();
        Require(Reopened->RememberDensityRelation(Key,Override->Digest,SourceDensityRelation::Unchanged)&&Reopened->GetRevision()==Revision,"density discovery changed source contents");
        Require(ProveSourceExteriorObserver(*Reopened,{2,65,2},{}).Status==ExteriorObserverStatus::Exterior,"current baseline comparison did not restore exterior eligibility");
        Commit({-900,3});Require(Source->GetDensityRelation(Key)==SourceDensityRelation::Unknown,"geometry edit falsely certified changed-to-baseline instead of revoking");
        Require(ProveSourceExteriorObserver(*Source,{2,16,2},{}).Status==ExteriorObserverStatus::Volume,"geometry-changing override retained observer proof inside edited support");
        Require(ProveSourceExteriorObserver(*Source,{2,65,2},{}).Status==ExteriorObserverStatus::Exterior,"geometry-changing bounded edit below observer destroyed spatial eligibility");
        Commit({-1024,3});Require(Source->GetDensityRelation(Key)==SourceDensityRelation::Unknown&&Source->GetBinding()==Binding,"geometry undo guessed canonical equivalence");
    }
    void IndexedPlanningParity(){
        std::uint64_t Random=871904;const auto Next=[&]{Random=Random*6364136223846793005ULL+1442695040888963407ULL;return Random;};
        std::size_t Cases{};
        for(const auto Spacing:{.5,1.,2.})for(const auto Distance:{256.,1024.})for(unsigned Shape=0;Shape<4;++Shape){
            auto D=Definition();if(Shape&1){D.MinX=-513;D.MinZ=-385;D.MaxXExclusive=495;D.MaxZExclusive=527;}
            std::vector<ExteriorHeightKey>Required,Forced;
            for(unsigned N=0;N<24+Shape*16;++N){Required.push_back({std::int64_t(Next()%63)-31,std::int64_t(Next()%63)-31,0});
                Forced.push_back({std::int64_t(Next()%19)-9,std::int64_t(Next()%19)-9,std::uint8_t(1+Next()%6)});}
            if(Shape&2){Required.push_back(Required.front());Forced.push_back(Forced.front());std::ranges::reverse(Required);std::ranges::reverse(Forced);}
            const GridSpec Grid{std::int8_t(Spacing==.5?-1:Spacing==2?1:0)};const WorldPoint Eye{-121.25,30,77.5};
            for(const auto Leaves:{std::size_t(64),std::size_t(1024),std::size_t(2048)}){
                const auto Records=Leaves==2048?3072:1536;
                const auto Expected=test::ReferenceExteriorHeightPlan(D,Grid,Eye,Distance,Required,Forced,Leaves,Records);
                const auto Actual=Take(BuildExteriorHeightPlan(D,Grid,Eye,Distance,Required,Leaves,Records,GetExteriorHeightPlanWorkBytes(Leaves,Records),{},Forced));
                Require(Actual.Roots==Expected.Roots&&Actual.Records==Expected.Records&&Actual.RequiredComplete==Expected.RequiredComplete&&Actual.CapacityLimited==Expected.CapacityLimited&&Actual.Leaves.size()==Expected.Leaves.size(),
                    "ancestor index changed original roots/tree accounting/complete or bounded-failure result");
                for(std::size_t N=0;N<Actual.Leaves.size();++N)Require(Actual.Leaves[N].Key==Expected.Leaves[N].Key&&Actual.Leaves[N].VolumeFallback==Expected.Leaves[N].VolumeFallback,
                    "ancestor index changed ordered balanced leaves or canonical column ownership");
                ++Cases;
            }
        }
        std::cout<<"[Terrain:HeightPlanIndex] ExactOriginalAlgorithmCases="<<Cases<<" negative/domain/dyadic/forced/duplicate/order/lower-denial/high-tier PASS\n";
    }
    void Plan(){
        VisualTileKey Volume{0,0,0,0},Height=Volume;Height.Kind=VisualTileKind::ExteriorHeight;
        Require(Volume.IsValid()&&Height.IsValid()&&Volume!=Height&&!Volume.Contains(Height)&&!Volume.Touches(Height),"height render namespace aliased canonical volume");
        WorldVisualPolicy Policy;Require(Policy.IsValid()&&Policy.SurfaceView==TerrainSurfaceView::Volume,"legacy policy did not preserve volume default");
        Policy.SurfaceView=TerrainSurfaceView::HybridExterior;Require(!Policy.IsValid(),"hybrid opted into unsupported material/owner mode");
        Policy.Enabled=Policy.TerrainLod=Policy.HierarchicalTerrain=Policy.MaterialBlending=true;Require(Policy.IsValid(),"explicit hybrid policy invalid");
        Policy.TerrainSurfaceErrorPixels=0;Require(!Policy.IsValid(),"hybrid pixel error lost bounded numerical contract");
        const auto Chart=ExteriorRenderKey({0,0,0},Definition(),{});
        Require(Chart.Kind==VisualTileKind::ExteriorHeight&&Chart.Y==-1&&20>Chart.Minimum(1).y+Chart.Span(),"height chart accidentally asserted cubic vertical bounds");
        auto Shared=std::make_shared<const ExteriorHeightPayload>();VisualPayloadAccounting Accounting;
        Accounting.Retain(Shared);const auto Once=Accounting.Bytes();Accounting.Retain(Shared);
        Require(Once>=sizeof(ExteriorHeightPayload)&&Accounting.Bytes()==Once,"aliased height payload was uncharged or charged twice");
        auto D=Definition();constexpr std::array Near{ExteriorHeightKey{-1,-1,0},ExteriorHeightKey{0,0,0}};
        for(const auto Distance:{256.,512.,1024.,4096.}){
            const auto Work=GetExteriorHeightPlanWorkBytes(1024,1536);
            const auto P=Take(BuildExteriorHeightPlan(D,{}, {0,2,0},Distance,Near,1024,1536,Work));
            Require(P.RequiredComplete&&!P.CapacityLimited&&P.Leaves.size()<=1024&&P.Records<=1536,"bounded mixed quadtree incomplete");
            for(auto K:Near)Require(std::ranges::any_of(P.Leaves,[&](auto L){return L.Key==K&&L.VolumeFallback;}),"near volume island erased by height coverage");
            std::uint64_t RootArea{},LeafArea{};
            for(auto R:P.Roots)RootArea+=R.Span()*R.Span();
            for(const auto&A:P.Leaves){LeafArea+=A.Key.Span()*A.Key.Span();
                Require(std::ranges::any_of(P.Roots,[&](auto R){return R.Contains(A.Key);}),"leaf outside surface demand roots");
                for(const auto&B:P.Leaves)if(A.Key!=B.Key){Require(!A.Key.Contains(B.Key)&&!B.Key.Contains(A.Key),"overlapping surface cohorts");
                    const auto X=A.Key.Span(),Y=B.Key.Span();
                    if(A.Key.X*X<=B.Key.X*Y+Y&&B.Key.X*Y<=A.Key.X*X+X&&A.Key.Z*X<=B.Key.Z*Y+Y&&B.Key.Z*Y<=A.Key.Z*X+X)
                        Require(std::abs(int(A.Key.Level)-int(B.Key.Level))<=1,"unbalanced mixed corner/edge");
                }
            }Require(RootArea==LeafArea,"quadtree omitted surface area");
            const auto HighEye=Take(BuildExteriorHeightPlan(D,{}, {0,400,0},Distance,Near,1024,1536,Work));
            Require(HighEye.Roots==P.Roots&&HighEye.Leaves.size()==P.Leaves.size(),"height cover duplicated vertical source addresses");
        }
        const auto Work=GetExteriorHeightPlanWorkBytes(1024,1536);
        const auto Baseline=Take(BuildExteriorHeightPlan(D,{}, {0,2,0},256,{},1024,1536,Work));
        const std::array Forced{Baseline.Roots.front()};
        const auto Refined=Take(BuildExteriorHeightPlan(D,{}, {0,2,0},256,{},1024,1536,Work,{},Forced));
        Require(Refined.RequiredComplete&&std::ranges::none_of(Refined.Leaves,[&](auto L){return L.Key==Forced.front();}),"unsupported coarse height was reused instead of whole-child refinement");
        std::uint64_t Before{},After{};for(const auto&L:Baseline.Leaves)Before+=L.Key.Span()*L.Key.Span();for(const auto&L:Refined.Leaves)After+=L.Key.Span()*L.Key.Span();
        Require(Before==After&&Refined.Leaves.size()>Baseline.Leaves.size(),"height refinement erased requested surface area");
        const auto Denied=Take(BuildExteriorHeightPlan(D,{}, {0,2,0},256,{},Baseline.Leaves.size(),Baseline.Records,GetExteriorHeightPlanWorkBytes(Baseline.Leaves.size(),Baseline.Records),{},Forced));
        Require(!Denied.RequiredComplete&&Denied.CapacityLimited,"forced height refinement was silently certified under insufficient shared metadata capacity");
        const auto Small=Take(BuildExteriorHeightPlan(D,{}, {0,2,0},256,Near,9,9,GetExteriorHeightPlanWorkBytes(9,9)));
        Require(!Small.RequiredComplete&&Small.CapacityLimited&&std::ranges::any_of(Small.Leaves,[](auto L){return L.VolumeFallback;}),"denied whole split certified incompatible height");
        const auto Exact=GetExteriorHeightPlanWorkBytes(1024,1536);
        Require(!BuildExteriorHeightPlan(D,{}, {0,2,0},256,Near,1024,1536,Exact-1),"plan scratch denial ignored");
        Require(!BuildExteriorHeightPlan(D,{}, {0,2,0},256,Near,2049,3072,SIZE_MAX),"extra independent leaf quota accepted");
        std::vector<ExteriorHeightKey>Dense;
        for(int X=-16;X<16;++X)for(int Z=-16;Z<16;++Z)Dense.push_back({X,Z,0});
        const auto Old=Take(BuildExteriorHeightPlan(D,{}, {0,30,0},1024,Dense,1024,1536,GetExteriorHeightPlanWorkBytes(1024,1536)));
        const auto High=Take(BuildExteriorHeightPlan(D,{}, {0,30,0},1024,Dense,2048,3072,GetExteriorHeightPlanWorkBytes(2048,3072)));
        Require(!Old.RequiredComplete&&Old.CapacityLimited&&High.RequiredComplete&&!High.CapacityLimited&&High.Leaves.size()>1024&&High.Leaves.size()<=2048&&High.Records<=3072,
            "calibrated height tier did not preserve the old denial and finish the complete1024m refinement closure");
        for(const auto K:Dense)Require(std::ranges::any_of(High.Leaves,[&](const auto&L){return L.Key==K&&L.VolumeFallback;}),
            "larger height plan omitted a mandatory canonical column");
        std::stop_source Stop;Stop.request_stop();Require(!BuildExteriorHeightPlan(D,{}, {0,2,0},256,Near,1024,1536,Exact,Stop.get_token()),"plan canceled work committed");
        std::cout<<"[Terrain:ExteriorHeight] maximumPlanWork="<<Exact<<" observerMaxSamples=4096\n";
    }
}
int main()try{IdentityAndFraming();Observer();ObserverAboveEditedSupport();DensityKnowledge();Plan();IndexedPlanningParity();std::cout<<"[Terrain:ExteriorHeight] PASS native foundation; public enable/persistence/mesher integration pending\n";return 0;}
catch(const std::exception&E){std::cerr<<"[Terrain:ExteriorHeight] "<<E.what()<<'\n';return 1;}
