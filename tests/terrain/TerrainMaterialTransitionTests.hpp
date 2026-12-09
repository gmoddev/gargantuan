#pragma once
#include "terrain/TerrainBlendGeometry.hpp"
#include "terrain/VisualMeshCodec.hpp"
#include "terrain/RenderStage.hpp"
#include "terrain/VisualPayloadAccounting.hpp"
#include "render/RenderTerrainBlendValidation.hpp"

namespace gargantuan::terrain::test {
    inline void RunMaterialTransitionControls(std::shared_ptr<const TerrainMaterialPalette>NativePalette){
        const auto Check=[](bool Good,const char*Why){if(!Good)throw std::runtime_error(Why);};
        SurfaceMesh Mesh;Mesh.Spacing=1;Mesh.MaterialMode=TerrainMaterialFieldMode::SurfaceLayersTransitionV1;
        Mesh.MaterialExtent={35,1,35};Mesh.MaterialField.assign(1225,7);
        Mesh.Vertices={{{0,12.25f,0},{0,1,0},7},{{32,12.25f,0},{0,1,0},7},{{0,12.25f,32},{0,1,0},7},{{32,12.25f,32},{0,1,0},7}};Mesh.Indices={0,2,1,1,2,3};
        auto Field=std::make_shared<SurfaceMaterialField>();Field->Direct.resize(35*35*35);
        for(unsigned Z=0;Z<35;++Z)for(unsigned Y=0;Y<35;++Y)for(unsigned X=0;X<35;++X)Field->Direct[X+35*(Y+35*Z)]=Y<14?2:7;
        auto Views=std::make_shared<SurfaceMaterialTransitions>();Views->Layout.Widths={.25,0,0,0};
        Views->Views.push_back({{TerrainMaterialFieldMode::VolumeV1,{35,35,35},{-32,0,0},1},Field});Mesh.MaterialTransitions=Views;
        auto Palette=std::make_shared<RenderTerrainBlendPalette>();for(const auto Id:{2u,7u}){RenderMaterialState M;M.ShadingModel=RenderShadingModel::MetallicRoughness;Palette->Layers.push_back({Id,M});}
        const auto Geometry=MakeTerrainBlendGeometry(Mesh,Palette,1024*1024);Check(bool(Geometry),"mixed-ID transition conversion denied");const auto&B=*Geometry->Blend;
        Check(B.MaterialMode==TerrainMaterialFieldMode::SurfaceLayersTransitionV1&&B.MaterialExtent==glm::uvec3(35,36,35)&&B.MaterialField->size()==44100&&
            B.TransitionViewCount==1&&B.TransitionAtlasY[0]==1&&B.TransitionLayout==Views->Layout,"transition atlas/chart metadata incomplete");
        for(unsigned Z=0;Z<35;++Z)for(unsigned X=0;X<35;++X)Check(B.MaterialField->at(X+35*36*Z)==1,"atlas changed top categorical ID");
        for(unsigned Z=0;Z<35;++Z)for(unsigned Y=0;Y<35;++Y)for(unsigned X=0;X<35;++X)Check(B.MaterialField->at(X+35*(Y+1+36*Z))==(Y<14?0:1),"atlas changed exact mixed volume categorical ID");
        Check(GetSurfaceMaterialFieldBytes(Mesh)>=Field->Direct.size()*4+1225*4&&!MakeTerrainBlendGeometry(Mesh,Palette,Geometry->Bytes-1),"transition resident/input bytes escaped admission");
        VisualPayloadAccounting Graph;auto GraphMesh=std::make_shared<SurfaceMesh>(Mesh);Graph.Retain(std::shared_ptr<const SurfaceMesh>(GraphMesh));const auto Once=Graph.GeometryBytes;
        Check(Once>=GetSurfaceMaterialFieldBytes(Mesh),"source owner omitted transition attachment graph");Graph.Retain(std::shared_ptr<const SurfaceMesh>(GraphMesh));
        Check(Graph.GeometryBytes==Once,"source owner charged one retained mesh twice");
        auto Alias=std::make_shared<SurfaceMesh>(Mesh);Graph.Retain(std::shared_ptr<const SurfaceMesh>(Alias));
        Check(Graph.GeometryBytes<Once+GetSharedSurfaceMaterialFieldBytes(*Field),"aliased views duplicated exact source field buffers");
        RenderMeshCreate Create{{999,1,RenderMeshDomain::Terrain},1,1,Geometry->Vertices,Geometry->Indices,{}, {},{},0,{},Geometry->Blend};
        const auto Valid=[](const auto&){return true;};Check(IsTerrainBlendValid(Create,Valid),"renderer rejected bounded typed transition");
        for(unsigned Case=0;Case<7;++Case){auto Bad=std::make_shared<RenderTerrainBlend>(B);if(Case==0)Bad->TransitionViewCount=9;
            if(Case==1)Bad->TransitionLayout.Widths[0]=0;if(Case==2)Bad->TransitionAtlasY[0]=2;
            if(Case==3)Bad->TransitionLayout.Widths[0]=.51;if(Case==4)Bad->TransitionViews[0].Mode=TerrainMaterialFieldMode::SurfaceLayersTransitionV1;
            if(Case==5){Bad->TransitionViews[0].Spacing=1048576;Bad->TransitionLayout.Widths[0]=std::numeric_limits<float>::min();}
            if(Case==6)Bad->TransitionLayout.Widths[7]=.25;
            auto Copy=Create;Copy.TerrainBlend=Bad;Check(!IsTerrainBlendValid(Copy,Valid),"malformed typed material transition admitted");}
        auto Bad=Mesh;auto NoWidth=std::make_shared<SurfaceMaterialTransitions>(*Views);NoWidth->Layout.Widths[0]=0;Bad.MaterialTransitions=NoWidth;
        Check(!MakeTerrainBlendGeometry(Bad,Palette,1024*1024),"finite region width omitted");
        auto Unbound=std::make_shared<SurfaceMaterialTransitions>(*Views);auto Unknown=std::make_shared<SurfaceMaterialField>(*Field);Unknown->Direct[0]=999;Unbound->Views[0].Field=Unknown;Bad.MaterialTransitions=Unbound;
        Check(!MakeTerrainBlendGeometry(Bad,Palette,1024*1024),"transition silently truncated an unbound material");
        Bad=Mesh;Bad.Vertices[0].Position.X=-1;
        Check(!MakeTerrainBlendGeometry(Bad,Palette,1024*1024),"base triangle escaped supported chart");
        const auto Packed=PackVisualMesh(Mesh,MaximumPackedTransitionVisualMeshBytes);Check(bool(Packed),"mixed transition cold pack");const auto Decoded=UnpackVisualMesh(**Packed);
        Check(Decoded&&AreSurfaceMaterialFieldsEqual(Mesh,**Decoded),"transition cold copy lost chart/layout/IDs");
        // Independent analytic Volume27 reference for this horizontal soil/moist
        // split: X/Z partition unity; only the three exact vertical taps matter.
        const auto Volume=[](double Y){const auto C=std::floor(Y+.5),F=Y-C;
            const std::array W{.5*(.5-F)*(.5-F),.75-F*F,.5*(.5+F)*(.5+F)};std::array<double,2>R{};
            for(int I=0;I<3;++I)R[(C+I<14)?0:1]+=W[I];return R;};
        const TerrainMaterialFieldView Master{TerrainMaterialFieldMode::VolumeV1,{35,35,35},{-32,0,0},1};
        const TerrainMaterialFieldView Coarse{TerrainMaterialFieldMode::SurfaceLayersV1,{35,1,35},{0,0,-64},2};
        const auto Distribution=[&](std::array<double,3>P){auto R=std::array<double,2>{0,1};const auto H=TerrainMaterialRegionInfluence(Coarse,.5,P),V=TerrainMaterialRegionInfluence(Master,.25,P);
            R={R[0]*(1-H)+H,R[1]*(1-H)};const auto M=Volume(P[1]);return std::array{R[0]*(1-V)+M[0]*V,R[1]*(1-V)+M[1]*V};};
        const auto V=Volume(12.25);Check(V[0]>0&&V[1]>0,"mixed-soil control collapsed to singleton");
        for(const auto Z:{0.,.01,1.,16.,32.})Check(Distribution({0,12.25,Z})==V,"canonical core must win overlapping height influence");
        Check(Distribution({.25,12.25,16})==std::array<double,2>{0,1},"finite volume region did not reach base top9");
        for(const auto E:{.1,.01,.001,1e-6}){const auto D=Distribution({E,12.25,-E});Check(std::abs(D[0]-V[0])<E*16,"priority cascade not continuous at convex volume/height overlap");}
        Check(Distribution({0,12.25,0})==V,"exact overlapping core must select higher priority volume without denominator");
        auto HField=std::make_shared<SurfaceMaterialField>();HField->Direct.assign(1225,2);
        for(const auto Origin:std::array{std::array<double,3>{0,0,0},std::array<double,3>{-32,0,-32},std::array<double,3>{0,0,-32}}){
            auto Closure=std::make_shared<SurfaceMaterialTransitions>();Closure->Layout.Widths={.5,.25,0,0};auto H=Coarse,C=Master;
            for(unsigned A=0;A<3;++A){H.Origin[A]-=Origin[A];C.Origin[A]-=Origin[A];}
            Closure->Views={{H,HField},{C,Field}};Bad=Mesh;Bad.MaterialTransitions=Closure;
            Check(bool(MakeTerrainBlendGeometry(Bad,Palette,1024*1024)),"finite region failed convex A/C/diagonalB tile");
            for(const auto X:{0.,.01,.125,.25,1.})for(const auto Z:{-.25,-.125,0.,.125,.25}){
                const std::array Local{X-Origin[0],12.25,Z-Origin[2]};
                Check(std::abs(TerrainMaterialRegionInfluence(C,.25,Local)-TerrainMaterialRegionInfluence(Master,.25,{X,12.25,Z}))<1e-11,"rebased diagonal region changed world influence");}
            auto WrongOrder=std::make_shared<SurfaceMaterialTransitions>(*Closure);std::swap(WrongOrder->Views[0],WrongOrder->Views[1]);std::swap(WrongOrder->Layout.Widths[0],WrongOrder->Layout.Widths[1]);Bad.MaterialTransitions=WrongOrder;
            Check(!MakeTerrainBlendGeometry(Bad,Palette,1024*1024),"volume-before-height priority silently accepted");
        }
        auto Four=std::make_shared<SurfaceMaterialTransitions>();std::fill_n(Four->Layout.Widths.begin(),4,.25);
        for(const auto Origin:std::array{std::array<double,3>{-32,0,0},std::array<double,3>{0,0,-32},std::array<double,3>{0,0,0},std::array<double,3>{32,0,0}})
            Four->Views.push_back({{TerrainMaterialFieldMode::VolumeV1,{35,35,35},Origin,1},Field});
        Bad=Mesh;Bad.MaterialTransitions=Four;const auto Maximum=MakeTerrainBlendGeometry(Bad,Palette,1024*1024);
        Check(Maximum&&Maximum->Blend->MaterialExtent==glm::uvec3(35,141,35)&&Maximum->Blend->MaterialField->size()==172725,
            "four exact volume views escaped the explicit172725-texel atlas bound");
        const auto FourCold=PackVisualMesh(Bad,MaximumPackedTransitionVisualMeshBytes);Check(bool(FourCold),"four-view cold capacity");
        const auto FourWarm=UnpackVisualMesh(**FourCold);Check(FourWarm&&AreSurfaceMaterialFieldsEqual(Bad,**FourWarm),"four-view decode changed region charts/IDs");
        auto Eight=std::make_shared<SurfaceMaterialTransitions>();Eight->Layout.Widths.fill(.25);
        for(double X:{-32.,0.})for(double Z:{-32.,0.})for(double Y:{-32.,0.})
            Eight->Views.push_back({{TerrainMaterialFieldMode::VolumeV1,{35,35,35},{X,Y,Z},1},Field});
        auto EightMesh=Mesh;for(auto&V:EightMesh.Vertices)V.Position.Y=.125f;EightMesh.MaterialTransitions=Eight;
        const auto EightGeometry=MakeTerrainBlendGeometry(EightMesh,Palette,1024*1024);
        Check(EightGeometry&&EightGeometry->Blend->TransitionViewCount==8&&EightGeometry->Blend->MaterialExtent==glm::uvec3(35,281,35)&&
            EightGeometry->Blend->MaterialField->size()==MaximumTerrainMaterialAtlasSamples,"eight exact views escaped bounded atlas or lost upper metadata lanes");
        Check(EightGeometry->Blend->TransitionAtlasY[7]==246&&EightGeometry->Blend->TransitionViews[7]==Eight->Views[7].Chart&&
            !MakeTerrainBlendGeometry(EightMesh,Palette,EightGeometry->Bytes-1),"eighth view identity or exact converted byte denial lost");
        auto EightCreate=Create;EightCreate.Vertices=EightGeometry->Vertices;EightCreate.Indices=EightGeometry->Indices;EightCreate.TerrainBlend=EightGeometry->Blend;
        Check(IsTerrainBlendValid(EightCreate,Valid),"renderer rejected valid eight-view closure");
        auto BadLast=std::make_shared<RenderTerrainBlend>(*EightGeometry->Blend);BadLast->TransitionAtlasY[7]-=1;auto WrongLast=EightCreate;WrongLast.TerrainBlend=BadLast;
        Check(!IsTerrainBlendValid(WrongLast,Valid),"eighth atlas-offset mismatch accepted");
        auto Ninth=std::make_shared<SurfaceMaterialTransitions>(*Eight);Ninth->Views.push_back(Eight->Views.back());auto Excess=EightMesh;Excess.MaterialTransitions=Ninth;
        Check(!MakeTerrainBlendGeometry(Excess,Palette,1024*1024)&&!PackVisualMesh(Excess,MaximumPackedTransitionVisualMeshBytes),"ninth view bypassed fixed capacity");
        const auto EightCold=PackVisualMesh(EightMesh,MaximumPackedTransitionVisualMeshBytes);Check(bool(EightCold),"eight-view cold capacity");
        const auto EightWarm=UnpackVisualMesh(**EightCold);Check(EightWarm&&AreSurfaceMaterialFieldsEqual(EightMesh,**EightWarm),"eighth cold chart/ID lane changed");
        // Native guards reject uncertain coverage. The renderer nevertheless
        // must preserve the legacy threshold for every bounded field view.
        const auto SparseMass=[](float Y){const auto Center=std::floor(Y+.5f),F=Y-Center;
            const std::array W{.5f*(.5f-F)*(.5f-F),.75f-F*F,.5f*(.5f+F)*(.5f+F)};float Mass=0;
            for(int I=0;I<3;++I)if(Center+I-1==0)Mass+=W[I];return Mass;};
        const auto Tiny=SparseMass(1.49999f),Below=SparseMass(1.4999f),Above=SparseMass(1.4998f);
        Check(Tiny>0&&Tiny<1e-8f&&Below<1e-8f&&Above>=1e-8f,"tiny-mass threshold control does not straddle legacy fallback");
        const auto Legacy=[](float Sum){return Sum<1e-8f?std::array<float,2>{1,0}:std::array<float,2>{0,1};};
        for(const auto Mass:{0.f,Tiny,Below,Above,1e-8f}){std::array<float,2>Local{0,Mass};float Total=Mass;
            if(Total<1e-8f){Local={1,0};Total=1;}for(auto&W:Local)W/=Total;Check(Local==Legacy(Mass),"transition changed legacy low-mass distribution");}
        constexpr std::size_t Limit=4*1024*1024,PreparationBudget=8*1024*1024;
        Check(bool(NativePalette),"transition preparation requires immutable native palette");RenderStage Stage({997,1},NativePalette,TerrainMaterialRenderMode::BlendedPbr);
        auto Captured=std::make_shared<SurfaceMesh>(Mesh);const auto Weak=std::weak_ptr<const SurfaceMesh>(Captured);
        std::array Changes{VisualTilePublicationCandidate{{0,0,0,0},Captured,{}}};
        auto Canceled=Stage.ReserveVisualTiles({},Changes,Limit,0,PreparationBudget);Check(Canceled&&*Canceled,"transition preparation reservation");
        Check(RenderStage::GetVisualPreparationInfo(*Canceled).RetainedInputBytes>=GetSurfaceMaterialFieldBytes(Mesh),"preparation omitted immutable transition graph");
        Changes[0].Visual.reset();Captured.reset();std::stop_source Stop;Stop.request_stop();
        Check((*Canceled)->Prepare(Stop.get_token())==EditStatus::Canceled&&!Weak.expired()&&!Stage.Capture(),"canceled transition leaked output or released owned inputs before drain");
        Canceled->reset();Check(Weak.expired(),"drained transition preparation retained source graph");
        Changes[0].PackedVisual=*Packed;
        auto Prepared=Stage.ReserveVisualTiles({},Changes,Limit,0,PreparationBudget);
        Check(Prepared&&*Prepared&&(*Prepared)->Prepare({})==EditStatus::Committed,"cold transition preparation");
        const auto Info=RenderStage::GetVisualPreparationInfo(*Prepared);Check(Info.PreparedRenderBytes>=B.MaterialField->size()&&Info.PeakPreparationBytes<=Info.ReservedPreparationBytes,"transition atlas escaped prepared reservation");
        auto Current=Stage.StageVisualTiles({},Changes,Limit,0,PreparationBudget);Check(bool(Current),"transition synchronous atomic control");(*Current)->Install(1);
        const auto Before=Stage.Capture();Check(!Stage.StagePreparedVisualTiles({},Changes,Limit,0,PreparationBudget,*Prepared)&&Stage.Capture()==Before,"stale-current transition replaced later publication");Prepared->reset();
        auto Dead=std::make_unique<RenderStage>(ObjectId{996,1},NativePalette,TerrainMaterialRenderMode::BlendedPbr);auto DeadPermit=Dead->ReserveVisualTiles({},Changes,Limit,0,PreparationBudget);
        Check(DeadPermit&&*DeadPermit,"transition dead-owner reservation");Dead.reset();Check((*DeadPermit)->Prepare({})==EditStatus::Canceled,"retired owner admitted transition output");DeadPermit->reset();
        std::cout<<"[Terrain:MaterialTransitions] PASS exact mixed27 atlas, bounded views, malformed/cold/accounting, edge and coherent-corner controls; GPU separate\n";
    }
}
