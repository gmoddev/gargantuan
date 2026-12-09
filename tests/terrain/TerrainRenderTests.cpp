// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/render/RenderProjection.hpp"
#include "gargantuan/render/Mesh.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/Engine.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/AttributeValidation.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/services/AssetService.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "assets/AssetImporter.hpp"
#include "terrain/RenderStage.hpp"
#include "terrain/TerrainMaterialPalette.hpp"
#include "terrain/TerrainBlendGeometry.hpp"
#include "terrain/VisualMeshStorage.hpp"
#include "terrain/VisualMeshCodec.hpp"
#include "terrain/VisualCoverage.hpp"
#include "terrain/VisualMemoryPolicy.hpp"
#include "terrain/VisualPayloadAccounting.hpp"
#include "terrain/transitions/VisualTileFaces.hpp"
#include "TerrainMaterialProbe.hpp"
#include "TerrainBlendProbe.hpp"
#include "TerrainMaterialTransitionTests.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace gargantuan {
    struct WorldRootTestAccess {
        static void Restore(WorldRoot &Owner, std::unique_ptr<terrain::Field> Storage) {
            Owner.RestoreTerrainField(std::move(Storage));
        }
        static void Initialize(WorldRoot &Owner, std::shared_ptr<const terrain::TerrainMaterialPalette> Palette) {
            Owner.InitializeTerrainRuntime(RuntimeMode::Offline, false, false, std::move(Palette));
        }
        static std::string Policy(WorldRoot &Owner, const WorldVisualPolicy &Value) {
            return Owner.ApplyVisualPolicy(Value);
        }
    };
}

using namespace gargantuan;
using namespace gargantuan::terrain;

namespace {
    constexpr AssetId SlateAsset{22, 1};
    constexpr AssetId CopperAsset{22, 2};
    constexpr AssetId TranslucentAsset{22, 3};
    constexpr MaterialId Slate = 0xffff'fffe;
    constexpr MaterialId Copper = 32;

    void Require(bool Condition, const char *Message) {
        if (!Condition) throw std::runtime_error(Message);
    }

    RenderPublication NewPublication(RenderPublicationId Id, RenderPublicationId Base);

    void TestSeparableMaterialFieldWeights() {
        // CPU semantic control for shader algebra. The native GPU field probe
        // remains responsible for shader compilation, PBR and actual pixels.
        std::array<bool,64> Covered{};
        for(unsigned Pattern=0;Pattern<96;++Pattern) for(unsigned Point=0;Point<17;++Point) {
            const glm::vec3 F(-.5f+Point/16.f,-.5f+((Point*7)%17)/16.f,-.5f+((Point*13)%17)/16.f);
            std::array<float,64> Reference{},Candidate{};std::array<std::uint32_t,2> Active{};
            float RefTotal{},NewTotal{};unsigned Tap{};
            const auto Left=glm::vec3(.5f)-F,Right=glm::vec3(.5f)+F;
            const auto Low=.5f*Left*Left,Mid=glm::vec3(.75f)-F*F,High=.5f*Right*Right;
            const std::array<glm::vec3,3> Axis{glm::vec3(Low.x,Mid.x,High.x),glm::vec3(Low.y,Mid.y,High.y),glm::vec3(Low.z,Mid.z,High.z)};
            for(int Z=0;Z<3;++Z)for(int Y=0;Y<3;++Y)for(int X=0;X<3;++X,++Tap) {
                const auto Slot=Pattern==0?63u:Pattern==1?255u:(Pattern*13+Tap*7)%65;
                if(Slot>=64)continue;Covered[Slot]=true;
                const auto Delta=glm::abs(F-glm::vec3(X-1,Y-1,Z-1));glm::vec3 K;
                for(unsigned A=0;A<3;++A)K[A]=Delta[A]<=.5f?.75f-Delta[A]*Delta[A]:.5f*std::pow(std::max(1.5f-Delta[A],0.f),2.f);
                const auto R=K.x*K.y*K.z,W=Axis[0][X]*Axis[1][Y]*Axis[2][Z];
                Reference[Slot]+=R;RefTotal+=R;
                const auto Word=Slot>>5,Bit=1u<<(Slot&31);
                if(!(Active[Word]&Bit)){Candidate[Slot]=W;Active[Word]|=Bit;}else Candidate[Slot]+=W;
                NewTotal+=W;
            }
            if(RefTotal<1e-8f){Reference[0]=1;RefTotal=1;}
            if(NewTotal<1e-8f){Candidate[0]=1;NewTotal=1;Active={1,0};}
            for(unsigned I=0;I<64;++I){
                const auto Value=(Active[I>>5]&(1u<<(I&31)))?Candidate[I]/NewTotal:0.f;
                Require(std::abs(Reference[I]/RefTotal-Value)<2e-6f,"separable full64-ID reconstruction changed normalized quadratic weights");
            }
            if(Pattern==0)Require(Candidate[63]/NewTotal==1.f,"verified homogeneous neighborhood must reconstruct exactly one full-weight layer");
        }
        Require(std::ranges::all_of(Covered,[](bool V){return V;}),"quadratic reconstruction control failed to exercise all64 palette slots");
    }

    void TestContinuousTerrainMaterialField() {
        std::vector<Sample> Samples;
        for(int Z=-1;Z<=3;++Z) for(int Y=-1;Y<=3;++Y) for(int X=-1;X<=3;++X)
            Samples.push_back(Y<=0 ? Sample{-128,X<1?1u:2u}:Sample{128,0});
        SurfaceMesh Plain,Continuous;
        Require(ExtractSurface({Samples,2,2,2,1.0},{},Plain)==SurfaceStatus::Success &&
            ExtractSurface({Samples,2,2,2,1.0,true},{},Continuous)==SurfaceStatus::Success,
            "continuous materials use the existing extractor and opt-in halo capture");
        Require(Plain.MaterialField.empty() && Continuous.MaterialField.size()==125 &&
            Plain.Vertices==Continuous.Vertices && Plain.Indices==Continuous.Indices,
            "material field does not alter canonical geometry or allocate for ordinary Terrain");
        auto Palette=std::make_shared<RenderTerrainBlendPalette>();
        for(auto Id:{1u,2u}) {RenderMaterialState M;M.ShadingModel=RenderShadingModel::MetallicRoughness;Palette->Layers.push_back({Id,M});}
        const auto Derived=MakeTerrainBlendGeometry(Continuous,Palette,65536);
        Require(Derived && Derived->Blend->MaterialField && Derived->Blend->Ranges.size()==1 &&
            Derived->Blend->MaterialExtent==glm::uvec3(5),"complete field avoids triangle tuple classification and retains exact extent");
        for(std::size_t I=0;I<Samples.size();++I)
            Require(Derived->Blend->MaterialField->at(I)==(Samples[I].Material?Samples[I].Material-1:255),
                "categorical identity maps exactly to palette slot, with air separate");
        Require(!MakeTerrainBlendGeometry(Continuous,Palette,Derived->Bytes-1),
            "material field bytes participate in existing geometry admission");
        auto Compact=Continuous;
        Require(CompactSurfaceMaterialField(Compact)==SurfaceStatus::Success && Compact.MaterialField.empty() &&
            Compact.SharedMaterialField && AreSurfaceMaterialFieldsEqual(Compact,Continuous),"derived compact halo must preserve every exact ID including air");
        const auto Shared=Compact.SharedMaterialField;
        auto Copy=Compact;
        Require(Copy.SharedMaterialField==Shared && GetSurfaceMaterialFieldSize(Copy)==Samples.size(),"derived mesh copies must share immutable material storage");
        auto CompactDerived=MakeTerrainBlendGeometry(Compact,Palette,Derived->Bytes);
        Require(CompactDerived && *CompactDerived->Blend->MaterialField==*Derived->Blend->MaterialField &&
            *CompactDerived->Indices==*Derived->Indices && CompactDerived->Bytes==Derived->Bytes,
            "compact source must produce identical admitted GPU field bytes and geometry indices");
        Require(!MakeTerrainBlendGeometry(Compact,Palette,Derived->Bytes-1),"compact sharing must not weaken GPU/publication byte denial");
        auto BadShared=std::make_shared<SurfaceMaterialField>();BadShared->Palette={1};BadShared->Indices.assign(Samples.size(),2);
        auto InvalidShared=Compact;InvalidShared.SharedMaterialField=BadShared;
        Require(!MakeTerrainBlendGeometry(InvalidShared,Palette,Derived->Bytes),"malformed shared palette indices must reject before lookup");
        auto PaintedSamples=Samples;PaintedSamples.front().Material=2;
        Require(RefreshSurfaceMaterials(PaintedSamples,Copy)==SurfaceStatus::Success && Copy.SharedMaterialField!=Shared &&
            GetSurfaceMaterial(Copy,0)==2 && GetSurfaceMaterial(Compact,0)==Samples.front().Material &&
            !AreSurfaceMaterialFieldsEqual(Copy,Compact) && Copy.Vertices==Compact.Vertices,
            "shared halo repaint must replace immutable ownership without altering prior snapshots or geometry");
        SurfaceMesh LargeHalo;LargeHalo.MaterialExtent={35,35,35};LargeHalo.MaterialField.resize(35*35*35);
        for(std::size_t I=0;I<LargeHalo.MaterialField.size();++I)LargeHalo.MaterialField[I]=I%65?MaterialId(1000+I%65):0;
        const auto BeforeBytes=GetSurfaceMaterialFieldBytes(LargeHalo);
        Require(CompactSurfaceMaterialField(LargeHalo)==SurfaceStatus::Success && GetSurfaceMaterialFieldBytes(LargeHalo)<BeforeBytes/3,
            "default35cubed derived halo must actually shrink rather than only changing its counter");
        SurfaceMesh Many;Many.MaterialExtent={7,7,7};Many.MaterialField.resize(343);
        for(std::size_t I=0;I<Many.MaterialField.size();++I)Many.MaterialField[I]=1000+static_cast<MaterialId>(I);
        const auto Direct=Many.MaterialField.data();
        Require(CompactSurfaceMaterialField(Many)==SurfaceStatus::Success && Many.SharedMaterialField &&
            Many.SharedMaterialField->Direct.data()==Direct && GetSurfaceMaterial(Many,342)==1342,
            "morethan256 exact IDs must share the existing32bit allocation without truncation");
        auto InvalidCompact=Continuous;InvalidCompact.MaterialExtent={35,35,35};
        Require(CompactSurfaceMaterialField(InvalidCompact)==SurfaceStatus::InvalidInput &&
            InvalidCompact.MaterialField==Continuous.MaterialField && !InvalidCompact.SharedMaterialField,
            "invalid compact input must leave source ownership and contents intact");
        auto Publication=NewPublication(1,0);
        Publication.MeshCreates.push_back({{49,1,RenderMeshDomain::Terrain},1,1,Derived->Vertices,Derived->Indices,
            {{0,0,0},{2,2,2}},{},{},0,{},Derived->Blend});
        RenderProjection Projection;(void)Projection.Apply(Publication);
        auto Invalid=Publication;Invalid.Id=2;Invalid.FullResync=true;
        auto Bad=std::make_shared<RenderTerrainBlend>(*Derived->Blend);
        auto BadField=std::make_shared<std::vector<std::uint8_t>>(*Bad->MaterialField);BadField->front()=254;
        Bad->MaterialField=BadField;Invalid.MeshCreates.front().TerrainBlend=Bad;
        bool Denied=false;
        try{(void)Projection.Apply(Invalid);}catch(const std::invalid_argument &){Denied=true;}
        Require(Denied && Projection.GetLastPublicationId()==1,
            "untrusted field palette slots reject atomically at renderer projection");
        const auto Original=Continuous.Vertices;
        Samples.front().Material=2;
        Require(RefreshSurfaceMaterials(Samples,Continuous)==SurfaceStatus::Success &&
            Continuous.MaterialField.front()==2 && Continuous.Vertices==Original &&
            Derived->Blend->MaterialField->front()==0,
            "paint refresh updates even non-vertex halo influences without changing the prior immutable field");
        Continuous.MaterialField.front()=77;
        Require(!MakeTerrainBlendGeometry(Continuous,Palette,65536),"unbound halo material identities are never silently truncated");
        Continuous.MaterialField.front()=1;
        Continuous.MaterialExtent[0]=67;
        Require(!MakeTerrainBlendGeometry(Continuous,Palette,65536),"malformed field extent rejects before allocation");
    }

    void TestSurfaceLayersMaterialField(){
        SurfaceMesh Surface;Surface.Spacing=2;Surface.MaterialMode=TerrainMaterialFieldMode::SurfaceLayersV1;Surface.MaterialExtent={35,1,35};
        Surface.Vertices={{{0,4096,0},{0,1,0},1},{{64,4096,0},{0,1,0},1},{{0,4096,64},{0,1,0},1},{{64,4096,64},{0,1,0},1}};
        Surface.Indices={0,2,1,1,2,3};Surface.MaterialField.resize(1225);
        for(unsigned Z=0;Z<35;++Z)for(unsigned X=0;X<35;++X)Surface.MaterialField[X+35*Z]=1+(X/11+Z/11)%3;
        auto Palette=std::make_shared<RenderTerrainBlendPalette>();
        for(unsigned Id=1;Id<=3;++Id){RenderMaterialState M;M.ShadingModel=RenderShadingModel::MetallicRoughness;Palette->Layers.push_back({Id,M});}
        const auto Derived=MakeTerrainBlendGeometry(Surface,Palette,65536);
        Require(Derived&&Derived->Blend->MaterialMode==TerrainMaterialFieldMode::SurfaceLayersV1&&Derived->Blend->MaterialExtent==glm::uvec3(35,1,35)&&
            Derived->Blend->MaterialField->size()==1225&&Derived->Blend->Ranges.size()==1,"explicit surface layers must retain one typed1225-ID field");
        for(unsigned I=0;I<1225;++I)Require(Derived->Blend->MaterialField->at(I)==Surface.MaterialField[I]-1,"2D palette remapping changed exact top IDs");
        Require(!MakeTerrainBlendGeometry(Surface,Palette,Derived->Bytes-1),"2D field escaped converted geometry accounting");
        auto Volume=Surface;Volume.MaterialMode=TerrainMaterialFieldMode::VolumeV1;
        Require(!MakeTerrainBlendGeometry(Volume,Palette,65536)&&!AreSurfaceMaterialFieldsEqual(Volume,Surface),"dimension-one field must never implicitly acquire2Dsemantics");
        auto Bad=Surface;Bad.MaterialMode=static_cast<TerrainMaterialFieldMode>(255);Require(!MakeTerrainBlendGeometry(Bad,Palette,65536),"unknown field mode converted");
        Bad=Surface;Bad.MaterialExtent={35,35,1};Require(!MakeTerrainBlendGeometry(Bad,Palette,65536),"transposed surface extent converted");
        Bad=Surface;Bad.MaterialField.pop_back();Require(!MakeTerrainBlendGeometry(Bad,Palette,65536),"incomplete surface halo converted");
        Bad=Surface;Bad.MaterialField.clear();Require(!MakeTerrainBlendGeometry(Bad,Palette,65536),"surface mode fell back to vertex colors without its field");
        auto Compact=Surface;Require(CompactSurfaceMaterialField(Compact)==SurfaceStatus::Success&&AreSurfaceMaterialFieldsEqual(Compact,Surface),"2D compaction changed contract or exact IDs");
        const auto Cold=PackVisualMesh(Compact,MaximumPackedVisualMeshBytes);Require(bool(Cold),"2D field cold pack denied");
        const auto Warm=UnpackVisualMesh(**Cold);Require(Warm&&AreSurfaceMaterialFieldsEqual(Compact,**Warm),"cold preparation lost explicit2Dmode");
        std::vector<Sample>VolumePaint(1225,Sample{-128,2});const auto Previous=Compact;
        Require(RefreshSurfaceMaterials(VolumePaint,Compact)==SurfaceStatus::InvalidInput&&AreSurfaceMaterialFieldsEqual(Previous,Compact),"volumetric paint silently reinterpreted top-layer semantics");
        SurfaceMesh Cut;const VisualCoverageBox Box{{16,4095,16},{48,4097,48}};
        Require(SubtractVisualCoverage(Compact,std::span(&Box,1),{32768,256,768},Cut)==SurfaceStatus::Success&&
            AreSurfaceMaterialFieldsEqual(Cut,Compact),"coverage rebuild lost2Dmode or exact immutable top IDs");
        const auto Faces=std::make_shared<VisualTileFaces>();SurfaceMesh Unsupported;
        Require(BuildVisualTransitionFace({{1,0,0,0},std::make_shared<SurfaceMesh>(Compact),Faces},1,
            {{1,0,0,1},std::make_shared<SurfaceMesh>(Compact),Faces},{},Unsupported)==SurfaceStatus::InvalidInput,
            "2D field silently entered the legacy MC33 seam contract");
        RenderStage Tint({42,1});const std::array Candidates{ChunkPublicationCandidate{{0,0,0},std::make_shared<SurfaceMesh>(Surface),{},true}};
        Require(!Tint.Stage({},Candidates),"2D field silently entered a non-blended vertex-color render path");
        auto Publication=NewPublication(1,0);Publication.MeshCreates.push_back({{49,1,RenderMeshDomain::Terrain},1,1,Derived->Vertices,Derived->Indices,
            {{0,4096,0},{64,4096,64}},{},{},0,{},Derived->Blend});
        RenderProjection Projection;(void)Projection.Apply(Publication);
        for(unsigned Failure=0;Failure<3;++Failure){auto Invalid=Publication;Invalid.Id=2;Invalid.FullResync=true;
            auto Changed=std::make_shared<RenderTerrainBlend>(*Derived->Blend);
            if(Failure==0)Changed->MaterialMode=static_cast<TerrainMaterialFieldMode>(255);
            if(Failure==1)Changed->MaterialMode=TerrainMaterialFieldMode::VolumeV1;
            if(Failure==2)Changed->MaterialExtent={35,35,1};
            Invalid.MeshCreates.front().TerrainBlend=Changed;bool Denied=false;try{(void)Projection.Apply(Invalid);}catch(const std::invalid_argument&){Denied=true;}
            Require(Denied&&Projection.GetLastPublicationId()==1,"invalid field mode/shape partially replaced renderer identity");
        }
        // CPU contract control for9horizontal taps and local-Y independence.
        // The separate high-Y GPU probe must establish actual shader behavior.
        const auto Weights=[&](glm::vec3 P){std::array<float,3>Result{};P.y=0;
            const glm::ivec3 Center(glm::floor(P+glm::vec3(.5f)));const auto F=P-glm::vec3(Center);
            const auto L=glm::vec3(.5f)-F,R=glm::vec3(.5f)+F,Low=.5f*L*L,Mid=glm::vec3(.75f)-F*F,High=.5f*R*R;
            const glm::vec3 WX(Low.x,Mid.x,High.x),WZ(Low.z,Mid.z,High.z);float Total=0;
            for(int Z=0;Z<3;++Z)for(int X=0;X<3;++X){const auto TX=Center.x+X,TZ=Center.z+Z;
                if(TX<0||TX>=35||TZ<0||TZ>=35)continue;const auto Slot=Surface.MaterialField[TX+35*TZ]-1;const auto W=WX[X]*WZ[Z];Result[Slot]+=W;Total+=W;}
            for(auto&V:Result)V/=Total;return Result;};
        for(const auto X:{-.49f,0.f,10.3f,21.5f,31.8f})for(const auto Z:{0.f,10.25f,22.1f,32.f}){
            const auto Expected=Weights({X,0,Z});for(const auto Y:{-1e25f,-4096.f,.1f,4096.f,1e25f})
                Require(Weights({X,Y,Z})==Expected,"surface top-layer weights depend on vertical height");
            Require(std::abs(Expected[0]+Expected[1]+Expected[2]-1.f)<1e-6f,"horizontal B-spline weights lost normalization");
        }
    }

    void TestDerivedTerrainBlend() {
        auto Palette = std::make_shared<RenderTerrainBlendPalette>();
        for (const auto Id : {1u, 2u, 0xffff'fffeu}) {
            RenderMaterialState Material;
            Material.ShadingModel = RenderShadingModel::MetallicRoughness;
            Material.WorldTextureScale = .5f;
            Palette->Layers.push_back({Id, Material});
        }
        SurfaceMesh Left, Right;
        Left.Vertices = {{{-32, 0, -16}, {0, 1, 0}, 1}, {{-32, 0, 0}, {0, 1, 0}, 2},
            {{-48, 0, -16}, {0, 1, 0}, 0xffff'fffeu}};
        Right.Vertices = {Left.Vertices[1], Left.Vertices[0], {{-16, 0, 0}, {0, 1, 0}, 1}};
        Left.Indices = Right.Indices = {0, 1, 2};
        const auto Original = Left.Vertices;
        const auto A = MakeTerrainBlendGeometry(Left, Palette, 4096);
        const auto B = MakeTerrainBlendGeometry(Right, Palette, 4096);
        Require(A && B && A->Blend->Ranges.size() == 1 && B->Blend->Ranges.size() == 1,
            "neighboring mixed-material triangles derive bounded tuple ranges");
        const auto Decode = [&](const TerrainBlendGeometry &Geometry, std::size_t Corner) {
            std::array<float, 3> Values{};
            const auto &Range = Geometry.Blend->Ranges.front();
            const auto Weight = Geometry.Vertices->at(Geometry.Indices->at(Corner)).TextureCoordinate;
            const std::array Components{Weight.x, Weight.y, 1.f - Weight.x - Weight.y};
            for (unsigned Index = 0; Index < Range.LayerCount; ++Index) Values[Range.Layers[Index]] += Components[Index];
            return Values;
        };
        Require(Decode(*A, 0) == Decode(*B, 1) && Decode(*A, 1) == Decode(*B, 0),
            "shared negative-coordinate edge weights agree despite different triangle tuples and winding");
        Require(Left.Vertices == Original && Left.Indices == std::vector<std::uint32_t>({0, 1, 2}),
            "derived blending preserves original semantic surface materials, halo references and topology");
        const auto Repeat = MakeTerrainBlendGeometry(Left, Palette, 4096);
        Require(Repeat && *A->Indices == *Repeat->Indices && A->Bytes == Repeat->Bytes,
            "tuple derivation is deterministic");
        Left.Vertices[2].Material = 2;
        const auto Repaint = MakeTerrainBlendGeometry(Left, Palette, 4096);
        Require(Repaint && Repaint->Blend->Ranges.front().LayerCount == 2 && A->Blend->Ranges.front().LayerCount == 3,
            "repaint regenerates derived tuples while the previous immutable view stays unchanged");
        Require(!MakeTerrainBlendGeometry(Left, Palette, 32), "derived duplicate geometry obeys byte denial");
        Left.Vertices[2].Material = 17;
        Require(!MakeTerrainBlendGeometry(Left, Palette, 4096), "unbound source IDs cannot silently acquire another material");

        auto Publication = NewPublication(1, 0);
        Publication.Frame.BoundedVisualPreparation = true;
        Publication.MeshCreates.push_back({{19, 1, RenderMeshDomain::Terrain}, 1, 1, A->Vertices, A->Indices,
            {{-48, 0, -16}, {-32, 0, 0}}, {}, {}, 0, {}, A->Blend});
        RenderProjection Projection;
        (void)Projection.Apply(Publication);
        Require(Projection.GetFrame().BoundedVisualPreparation && Projection.BuildCompatibilitySnapshot()->BoundedVisualPreparation,
            "opt-in upload policy survives native projection and compatibility snapshot capture");
        auto Invalid = Publication;
        Invalid.Id = 2; Invalid.FullResync = true;
        auto Bad = std::make_shared<RenderTerrainBlend>(*A->Blend);
        Bad->Ranges.front().LayerCount = 0;
        Invalid.MeshCreates.front().TerrainBlend = Bad;
        bool Denied = false;
        try { (void)Projection.Apply(Invalid); } catch (const std::invalid_argument &) { Denied = true; }
        Require(Denied && Projection.GetLastPublicationId() == 1, "malformed typed blend payload rejects atomically");
    }

    std::vector<std::uint32_t> ExpandedIndices(const RenderMeshCreate &Mesh) {
        std::vector<std::uint32_t> Result;
        for (std::size_t Index = 0; Index < Mesh.GetIndexCount(); ++Index) Result.push_back(Mesh.GetIndex(Index));
        return Result;
    }

    RenderPublication NewPublication(RenderPublicationId Id, RenderPublicationId Base) {
        RenderPublication Result{};
        Result.Id = Id;
        Result.BaseId = Base;
        Result.FullResync = Base == 0;
        Result.Frame.ViewportWidth = 640;
        Result.Frame.ViewportHeight = 480;
        return Result;
    }

    std::shared_ptr<const SurfaceMesh> MakeTriangle(std::array<MaterialId, 3> Materials) {
        auto Value = std::make_shared<SurfaceMesh>();
        Value->Vertices = {
            {{0.f, 1.f, 0.f}, {0.f, 1.f, 0.f}, Materials[0]},
            {{0.f, 1.f, 1.f}, {0.f, 1.f, 0.f}, Materials[1]},
            {{1.f, 1.f, 0.f}, {0.f, 1.f, 0.f}, Materials[2]},
        };
        Value->Indices = {0, 1, 2};
        return Value;
    }

    void TestTerrainDisplayCount() {
        static_assert(MaximumRenderTerrainChunks==4096&&RenderStage::MaximumPhysicalChunks==512&&EditCoordinator::MaximumActiveChunks==512);
        constexpr std::size_t MiB=1024u*1024u;
        const auto Triangle=MakeTriangle({1,1,1});
        const auto Tiles=[&](std::size_t Count){std::vector<VisualTilePublicationCandidate>Result;Result.reserve(Count);
            for(std::size_t N=0;N<Count;++N)Result.push_back({{std::int64_t(N),0,0,0},Triangle});return Result;};
        for(const auto Count:{std::size_t(547),std::size_t(1024),MaximumRenderTerrainChunks}){
            const ObjectId Owner{407,1};RenderStage Stage(Owner);const auto Input=Tiles(Count);
            auto Permit=Stage.ReserveVisualTiles({},Input,8*MiB,0,8*MiB);
            Require(Permit&&*Permit&&(*Permit)->Prepare({})==EditStatus::Committed,"calibrated detached Terrain display cohort denied");
            const auto Inventory=RenderStage::GetVisualPreparationInfo(*Permit);
            Require(Inventory.MetadataBytes>=Count*sizeof(VisualTilePublicationCandidate)&&Inventory.PreparedRenderBytes>0&&
                Inventory.PeakPreparationBytes<=Inventory.ReservedPreparationBytes,"calibrated display metadata/output escaped its charged permit");
            auto Token=Stage.StagePreparedVisualTiles({},Input,8*MiB,0,8*MiB,*Permit);
            Require(bool(Token),"calibrated detached display result failed admission");(*Token)->Install(1);
            const auto State=Stage.Capture();Require(State&&State->VisualTiles.size()==Count&&State->Draws->size()==Count,
                "calibrated Terrain cohort lost actual display records");
            auto Full=NewPublication(1,0);AppendTerrainRenderState(Full,{},State);RenderProjection Projection;
            Require(Projection.Apply(Full).MeshesCreated==Count&&Projection.GetTerrainDraws().size()==Count,
                "actual projection rejected calibrated greater-than512 Terrain display");
            std::cout<<"[Terrain:DisplayInventory] Count="<<Count<<" Metadata="<<Inventory.MetadataBytes
                <<" Prepared="<<Inventory.PreparedRenderBytes<<" Peak="<<Inventory.PeakPreparationBytes
                <<" Reserved="<<Inventory.ReservedPreparationBytes<<'\n';
            if(Count==MaximumRenderTerrainChunks){
                RenderStage Extra(Owner);const std::array ExtraInput{ChunkPublicationCandidate{{2000,0,0},Triangle}};
                auto Added=Extra.Stage({},ExtraInput);Require(bool(Added),"one extra valid Terrain record denied");(*Added)->Install(1);
                auto ValidExtra=NewPublication(1,0);AppendTerrainRenderState(ValidExtra,{},Extra.Capture());RenderProjection CheckExtra;
                Require(CheckExtra.Apply(ValidExtra).MeshesCreated==1,"extra record is not independently valid");
                auto Overflow=NewPublication(2,1);Overflow.MeshCreates=ValidExtra.MeshCreates;
                auto Draws=std::make_shared<RenderTerrainDraws>(*State->Draws);Draws->push_back(Extra.Capture()->Chunks.begin()->second.Draw);
                std::ranges::sort(*Draws,{},&RenderObjectCreate::Mesh);Overflow.TerrainDraws=std::move(Draws);
                bool Denied{};try{static_cast<void>(Projection.Apply(Overflow));}catch(const std::invalid_argument&){Denied=true;}
                Require(Denied&&Projection.GetLastPublicationId()==1&&Projection.GetTerrainDraws().size()==MaximumRenderTerrainChunks&&
                    !Projection.GetMeshBounds(ValidExtra.MeshCreates.front().Mesh),"maximum plus one Terrain draws did not reject atomically");
            }
        }
        const auto Full=Tiles(MaximumRenderTerrainChunks);RenderStage Limited({408,1});
        {
            auto Permit=Limited.ReserveVisualTiles({},Full,8*MiB,1,8*MiB);
            Require(Permit&&*Permit&&(*Permit)->Prepare({})==EditStatus::RenderChunksExceeded&&!Limited.Capture(),
                "maximum optional plus one other draw escaped detached count denial");
        }
        const auto Over=Tiles(MaximumRenderTerrainChunks+1);
        Require(!Limited.ReserveVisualTiles({},Over,8*MiB,0,8*MiB)&&!Limited.StageVisualTiles({},Over,8*MiB),
            "oversized maximum plus one optional candidate list escaped bounded validation");
        const auto Synchronous=Limited.StageVisualTiles({},Full,8*MiB,1);
        Require(!Synchronous&&Synchronous.error()==EditStatus::RenderChunksExceeded,
            "synchronous maximum plus one count escaped denial");
        RenderStage Physical({409,1});std::vector<ChunkPublicationCandidate>Chunks;
        for(std::size_t N=0;N<RenderStage::MaximumPhysicalChunks;++N)Chunks.push_back({{std::int64_t(N),0,0},Triangle});
        auto Initial=Physical.Stage({},Chunks);Require(bool(Initial),"physical512 control denied");(*Initial)->Install(1);
        const auto Before=Physical.Capture();const std::array Extra{ChunkPublicationCandidate{{512,0,0},Triangle}};
        const auto Added=Physical.Stage({},Extra);
        Require(!Added&&Added.error()==EditStatus::RenderChunksExceeded&&Physical.Capture()==Before&&Before->Chunks.size()==512,
            "display calibration enlarged cumulative physical render admission");
        Chunks.push_back(Extra.front());
        Require(!Physical.ReservePreparation({},Chunks)&&!Physical.Stage({},Chunks),"display calibration enlarged physical input admission");
        std::cout<<"[Terrain:DisplayCount] actual547/1024/4096 projection/native admission,4097 atomic denial,physical512 PASS\n";
    }

    void AddAsset(AssetRuntimeSnapshot &Snapshot, std::ostream &Records, AssetId Id, AssetKind Kind,
        const ImportedAsset &Asset, std::initializer_list<AssetId> Dependencies = {}) {
        auto Bytes = EncodeAssetArtifact(Asset, Kind).value();
        const auto Content = AssetContentId::Hash(*Bytes).ToString();
        if (!Snapshot.Artifacts.empty()) Records << ',';
        Records << R"({"AssetId":")" << Id.ToString() << R"(","Reference":")" << AssetReference::FromAssetId(Id).Value
            << R"(","Kind":")" << GetAssetKindName(Kind) << R"(","Name":"Terrain Probe","ContentId":")" << Content
            << R"(","ContentRevision":9,"State":"Ready","Dependencies":[)";
        const char *Separator = "";
        for (const auto Dependency : Dependencies) {
            Records << Separator << '"' << Dependency.ToString() << '"';
            Separator = ",";
        }
        Records << "]}";
        Snapshot.Artifacts.push_back({"assets/artifacts/" + Content + ".gasset", std::move(Bytes)});
    }

    std::shared_ptr<const std::vector<std::uint8_t>> ProbePixels() {
        auto Pixels = std::make_shared<std::vector<std::uint8_t>>();
        for (int Y = 0; Y < 8; ++Y) for (int X = 0; X < 8; ++X) {
            const auto Bright = ((X / 2 + Y / 2) & 1) == 0;
            for (const auto Byte : {std::uint8_t(Bright ? 240 : 35), std::uint8_t(Bright ? 180 : 65),
                std::uint8_t(Bright ? 80 : 120), std::uint8_t(255)}) Pixels->push_back(Byte);
        }
        return Pixels;
    }

    void LoadProbeAssets(AssetService &Assets) {
        constexpr AssetId ImageAsset{23, 1};
        AssetRuntimeSnapshot Snapshot;
        std::ostringstream Records;
        Records << R"({"Format":"GargantuanRuntimeAssets","Version":1,"Assets":[)";
        AddAsset(Snapshot, Records, ImageAsset, AssetKind::Image, ImportedImage{8, 8, ProbePixels()});
        ImportedMaterial Rock;
        Rock.BaseColorFactor = {.10f, .21f, .36f, 1.f};
        Rock.RoughnessFactor = .83f;
        Rock.MetallicFactor = .06f;
        Rock.BaseColorTexture = ImageAsset;
        AddAsset(Snapshot, Records, SlateAsset, AssetKind::Material, Rock, {ImageAsset});
        ImportedMaterial Metal;
        Metal.BaseColorFactor = {.75f, .25f, .07f, 1.f};
        Metal.RoughnessFactor = .38f;
        Metal.MetallicFactor = .65f;
        Metal.EmissiveFactor = {.015f, .004f, .002f};
        AddAsset(Snapshot, Records, CopperAsset, AssetKind::Material, Metal);
        Metal.AlphaMode = AssetMaterialAlphaMode::Blend;
        AddAsset(Snapshot, Records, TranslucentAsset, AssetKind::Material, Metal);
        Records << "]}";
        Snapshot.CatalogJson = std::move(Records).str();
        Assets.LoadRuntimeAssetSnapshot(Snapshot);
    }

    void TestAggregateVisualAdmission() {
        RenderStage First({31,1}), Second({31,1});
        const std::array A{ChunkPublicationCandidate{{0,0,0},MakeTriangle({1,1,1}),{},false}};
        auto Initial=First.Stage({},A); Require(bool(Initial),"aggregate budget fixture"); (*Initial)->Install(1);
        const auto Charge=First.Capture()->AdmissionBytes;
        const auto Before=First.Capture();
        const auto Denied=First.StageVisualDensity({},A,{},Charge-1);
        Require(!Denied && Denied.error()==EditStatus::RenderBytesExceeded && First.Capture()==Before,
            "aggregate byte denial preserves prior publication before install");
        const auto CountDenied=Second.StageVisualDensity({},A,{},RenderStage::MaximumBytes,MaximumRenderTerrainChunks);
        Require(!CountDenied && CountDenied.error()==EditStatus::RenderChunksExceeded && !Second.Capture(),
            "shared chunk count denied before optional stage install");
        Require(!First.SetModeIfEmpty(TerrainMaterialRenderMode::PrimitivePbr),"material mode cannot mutate a populated stage");
        Require(Second.SetModeIfEmpty(TerrainMaterialRenderMode::PrimitivePbr),"empty initialized stage can select initial mode");
    }
    void TestVisualPublicationPreparation() {
        RenderStage Stage({34,1});
        const auto Mesh=MakeTriangle({1,1,1});
        const std::array One{VisualTilePublicationCandidate{{0,0,0,0},Mesh}};
        const std::array Two{One[0],VisualTilePublicationCandidate{{1,0,0,0},Mesh}};
        const auto Tiny=Stage.StageVisualTiles({},One,RenderStage::MaximumBytes,0,1);
        Require(!Tiny&&Tiny.error()==EditStatus::CohortGeometryBytesExceeded&&!Stage.Capture(),"bounded visual preparation denies before replacing current publication");
        std::size_t Low=1,High=4*1024*1024;
        while(Low<High){const auto Middle=Low+(High-Low)/2;auto Prepared=Stage.StageVisualTiles({},One,RenderStage::MaximumBytes,0,Middle);if(Prepared)High=Middle;else Low=Middle+1;}
        auto Single=Stage.StageVisualTiles({},One,RenderStage::MaximumBytes,0,High);
        Require(bool(Single),"bounded single visual conversion admitted");Single->reset();
        const auto Aggregate=Stage.StageVisualTiles({},Two,RenderStage::MaximumBytes,0,High);
        Require(!Aggregate&&Aggregate.error()==EditStatus::CohortGeometryBytesExceeded&&!Stage.Capture(),"new converted buffers and shadow metadata share one aggregate preparation reservation");
        auto Complete=Stage.StageVisualTiles({},Two,RenderStage::MaximumBytes,0,4*1024*1024);
        Require(bool(Complete),"bounded complete visual cohort admitted");(*Complete)->Install(1);
        const auto Before=Stage.Capture();Require(Before&&Before->VisualTiles.size()==2,"bounded visual cohort installed atomically");
        const auto Denied=Stage.StageVisualTiles({},One,Before->AdmissionBytes-1,0,4*1024*1024);
        Require(!Denied&&Denied.error()==EditStatus::RenderBytesExceeded&&Stage.Capture()==Before,"resident final byte denial preserves previous compatible visual cohort");
        SurfaceMesh Pattern;
        Pattern.Vertices.reserve(4095);Pattern.Indices.reserve(4095);
        for(unsigned I=0;I<1365;++I){const auto First=std::uint32_t(Pattern.Vertices.size());
            Pattern.Vertices.insert(Pattern.Vertices.end(),Mesh->Vertices.begin(),Mesh->Vertices.end());Pattern.Indices.insert(Pattern.Indices.end(),{First,First+1,First+2});}
        const auto Fits=[&](std::size_t Budget,bool Incremental){
            RenderStage Probe({35,1});std::array Inputs{VisualTilePublicationCandidate{{0,0,0,0},std::make_shared<SurfaceMesh>(Pattern)},VisualTilePublicationCandidate{{1,0,0,0},std::make_shared<SurfaceMesh>(Pattern)}};
            const auto Bytes=Inputs[0].Visual->Vertices.capacity()*sizeof(SurfaceVertex)+Inputs[0].Visual->Indices.capacity()*sizeof(std::uint32_t);
            VisualPublicationTransfer Transfer{Bytes*2};
            if(Incremental)Transfer.Consume=[&](std::size_t I){Inputs[I].Visual.reset();return Bytes;};
            return bool(Probe.StageVisualTiles({},Inputs,RenderStage::MaximumBytes,0,Budget,&Transfer));
        };
        const auto Minimum=[&](bool Incremental){std::size_t A=1,B=4*1024*1024;Require(Fits(B,Incremental),"large converted fixture fits original preparation partition");
            while(A<B){const auto M=A+(B-A)/2;if(Fits(M,Incremental))B=M;else A=M+1;}return A;};
        const auto Held=Minimum(false),Incremental=Minimum(true);
        Require(Incremental<Held&&Fits(Incremental,true)&&!Fits(Incremental,false),"actual prefix conversion releases source buffers without requiring their mutually exclusive full sum");
        std::array Broken{VisualTilePublicationCandidate{{2,0,0,0},std::make_shared<SurfaceMesh>(Pattern)},VisualTilePublicationCandidate{{3,0,0,0},std::make_shared<SurfaceMesh>(Pattern)}};
        auto Invalid=std::make_shared<SurfaceMesh>(Pattern);Invalid->Spacing=2;Broken[1].Visual=Invalid;
        const auto InputBytes=Broken[0].Visual->Vertices.capacity()*sizeof(SurfaceVertex)+Broken[0].Visual->Indices.capacity()*sizeof(std::uint32_t);
        std::size_t Consumed{};VisualPublicationTransfer Transfer{InputBytes*2};Transfer.Consume=[&](std::size_t I){Broken[I].Visual.reset();++Consumed;return InputBytes;};
        const auto Failed=Stage.StageVisualTiles({},Broken,RenderStage::MaximumBytes,0,4*1024*1024,&Transfer);
        Require(!Failed&&Failed.error()==EditStatus::InvalidInput&&Consumed==1&&!Broken[0].Visual&&Broken[1].Visual&&Stage.Capture()==Before,"failed incremental conversion preserves exact prior draw cohort while consumed cache explicitly requires regeneration");
        RenderStage SmallMaps({36,1});std::vector<VisualTilePublicationCandidate> Many;
        for(int I=0;I<100;++I)Many.push_back({{I,0,0,0},Mesh});
        auto ManyPrepared=SmallMaps.StageVisualTiles({},Many,RenderStage::MaximumBytes,0,4*1024*1024);
        Require(bool(ManyPrepared),"many-small visual map preparation admitted");(*ManyPrepared)->Install(1);
        Require(SmallMaps.Capture()->Draws->size()==100&&SmallMaps.Capture()->Draws->capacity()==100,"visual draw list reserves complete exact map count without growth overlap");
    }
    std::shared_ptr<const TerrainMaterialPalette> MakeProbePalette(AssetService &Assets) {
        const std::array Bindings{TerrainMaterialBinding{Slate, SlateAsset}, TerrainMaterialBinding{Copper, CopperAsset}};
        return TerrainMaterialPalette::Resolve(Assets, Bindings).value();
    }

    void TestExactVisualPresentationCompaction(AssetService &Assets){
        const auto Seed=MakeTriangle({Copper,Slate,Copper});
        const auto VertexKey=[](const RenderVertex&V){return std::array<std::uint32_t,13>{
            std::bit_cast<std::uint32_t>(V.Position.x),std::bit_cast<std::uint32_t>(V.Position.y),std::bit_cast<std::uint32_t>(V.Position.z),
            std::bit_cast<std::uint32_t>(V.Normal.x),std::bit_cast<std::uint32_t>(V.Normal.y),std::bit_cast<std::uint32_t>(V.Normal.z),
            std::bit_cast<std::uint32_t>(V.Tangent.x),std::bit_cast<std::uint32_t>(V.Tangent.y),std::bit_cast<std::uint32_t>(V.Tangent.z),std::bit_cast<std::uint32_t>(V.Tangent.w),
            std::bit_cast<std::uint32_t>(V.TextureCoordinate.x),std::bit_cast<std::uint32_t>(V.TextureCoordinate.y),std::bit_cast<std::uint32_t>(V.Tint)};};
        for(const bool Field:{false,true}){
            auto Original=std::make_shared<SurfaceMesh>();
            for(unsigned Copy=0;Copy<32;++Copy){const auto First=static_cast<std::uint32_t>(Original->Vertices.size());
                for(auto V:Seed->Vertices){V.MaterialSample=Copy;V.EdgeAxis=static_cast<std::uint8_t>(Copy%4);V.EdgeStart=static_cast<std::uint8_t>(Copy);Original->Vertices.push_back(V);}
                if(Copy==30)Original->Vertices[First].Material=Slate;
                if(Copy==31)Original->Vertices[First+1].Normal.X=-0.0f;
                for(const auto I:Seed->Indices)Original->Indices.push_back(First+I);
            }
            if(Field){Original->MaterialField.assign(125,Slate);Original->MaterialExtent={5,5,5};Require(CompactSurfaceMaterialField(*Original)==SurfaceStatus::Success,"compact immutable material fixture");}
            auto Compact=std::make_shared<SurfaceMesh>(*Original);const auto Saved=*Original;
            Require(CompactVisualPresentationVertices(*Compact)==SurfaceStatus::Success&&Compact->Vertices.size()==5,"exact derived duplicate compaction preserves distinct material IDs and signed-zero normal bits");
            Require(Original->Vertices==Saved.Vertices&&Original->Indices==Saved.Indices&&AreSurfaceMaterialFieldsEqual(*Original,*Compact)&&Original->Spacing==Compact->Spacing&&
                Original->SharedMaterialField==Compact->SharedMaterialField,"compaction preserves immutable canonical metadata and exact material halo pins");
            for(const auto Mode:{TerrainMaterialRenderMode::Tint,TerrainMaterialRenderMode::PrimitivePbr,TerrainMaterialRenderMode::BlendedPbr}){
                RenderStage A({80,1},MakeProbePalette(Assets),Mode),B({81,1},MakeProbePalette(Assets),Mode);
                const std::array Left{VisualTilePublicationCandidate{{0,0,0,0},Original}},Right{VisualTilePublicationCandidate{{0,0,0,0},Compact}};
                auto PA=A.StageVisualTiles({},Left,RenderStage::MaximumBytes,0,4*1024*1024),PB=B.StageVisualTiles({},Right,RenderStage::MaximumBytes,0,4*1024*1024);
                Require(PA&&PB,"all material modes accept exact presentation compaction");(*PA)->Install(1);(*PB)->Install(1);
                const auto&X=A.Capture()->VisualTiles.begin()->second;const auto&Y=B.Capture()->VisualTiles.begin()->second;
                Require(X.Resource.GetIndexCount()==Y.Resource.GetIndexCount()&&Y.Bytes<X.Bytes,"compaction retains every triangle and reduces actual converted admission");
                for(std::size_t I=0;I<X.Resource.GetIndexCount();++I)Require(VertexKey(X.Resource.Vertices->at(X.Resource.GetIndex(I)))==VertexKey(Y.Resource.Vertices->at(Y.Resource.GetIndex(I))),
                    "exact expanded converted position normal tangent UV tint and winding differ after compaction");
                Require(bool(X.Draw.Primitives)==bool(Y.Draw.Primitives)&&bool(X.Resource.TerrainBlend)==bool(Y.Resource.TerrainBlend),"compaction changes no material selection path");
                if(X.Draw.Primitives){Require(X.Draw.Primitives->size()==Y.Draw.Primitives->size(),"primitive range count preserved");for(std::size_t I=0;I<X.Draw.Primitives->size();++I){const auto&P=X.Draw.Primitives->at(I);const auto&Q=Y.Draw.Primitives->at(I);Require(P.FirstIndex==Q.FirstIndex&&P.IndexCount==Q.IndexCount&&P.Material==Q.Material,"exact primitive material ranges preserved");}}
                if(X.Resource.TerrainBlend){const auto&P=*X.Resource.TerrainBlend;const auto&Q=*Y.Resource.TerrainBlend;
                    Require(P.Ranges.size()==Q.Ranges.size()&&std::equal(P.Ranges.begin(),P.Ranges.end(),Q.Ranges.begin(),[](const auto&U,const auto&V){return U.FirstIndex==V.FirstIndex&&U.IndexCount==V.IndexCount&&U.Layers==V.Layers&&U.LayerCount==V.LayerCount;})&&
                        P.MaterialMode==Q.MaterialMode&&P.MaterialExtent==Q.MaterialExtent&&P.MaterialSpacing==Q.MaterialSpacing&&bool(P.MaterialField)==bool(Q.MaterialField),"exact blended ranges and field transforms preserved");
                    if(P.MaterialField)Require(*P.MaterialField==*Q.MaterialField,"exact reconstructed blended material field preserved");}
            }
            auto Broken=Saved;Broken.Indices.front()=static_cast<std::uint32_t>(Broken.Vertices.size());const auto BrokenCopy=Broken;
            Require(CompactVisualPresentationVertices(Broken)==SurfaceStatus::InvalidInput&&Broken.Vertices==BrokenCopy.Vertices&&Broken.Indices==BrokenCopy.Indices,"malformed compaction preserves input");
            auto Limited=Saved;
            Require(CompactVisualPresentationVertices(Limited,{},0)==SurfaceStatus::WorkLimit&&Limited.Vertices==Saved.Vertices&&Limited.Indices==Saved.Indices,"compaction scratch denial preserves all input before allocating");
            auto Canceled=Saved;std::stop_source Stop;Stop.request_stop();
            Require(CompactVisualPresentationVertices(Canceled,Stop.get_token())==SurfaceStatus::Canceled&&Canceled.Vertices==Saved.Vertices&&Canceled.Indices==Saved.Indices,"canceled compaction preserves input");
        }
    }

    void TestPackedVisualPublication(AssetService &Assets) {
        auto Raw=std::make_shared<SurfaceMesh>(*MakeTriangle({Copper,Slate,Copper}));
        Raw->MaterialField.assign(125,Slate);Raw->MaterialExtent={5,5,5};
        Require(CompactSurfaceMaterialField(*Raw)==SurfaceStatus::Success,"packed publication material fixture");
        auto Packed=PackVisualMesh(*Raw,MaximumPackedVisualMeshBytes);
        Require(bool(Packed),"pack visual publication fixture");
        for(const auto Mode:{TerrainMaterialRenderMode::Tint,TerrainMaterialRenderMode::PrimitivePbr,TerrainMaterialRenderMode::BlendedPbr}){
            RenderStage Plain({91,1},MakeProbePalette(Assets),Mode),Cold({92,1},MakeProbePalette(Assets),Mode);
            const std::array Left{VisualTilePublicationCandidate{{0,0,0,0},Raw}},Right{VisualTilePublicationCandidate{{0,0,0,0},{},*Packed}};
            auto A=Plain.StageVisualTiles({},Left,RenderStage::MaximumBytes);
            auto B=Cold.StageVisualTiles({},Right,RenderStage::MaximumBytes,0,4*1024*1024);
            Require(A&&B,"cold publication accepts all unchanged material paths");(*A)->Install(1);(*B)->Install(1);
            const auto&X=Plain.Capture()->VisualTiles.begin()->second;const auto&Y=Cold.Capture()->VisualTiles.begin()->second;
            Require(X.Resource.GetIndexCount()==Y.Resource.GetIndexCount()&&X.AdmissionBytes==Y.AdmissionBytes&&Y.Source.expired(),"cold decode does not retain weak source wrapper or alter converted admission");
            for(std::size_t I=0;I<X.Resource.GetIndexCount();++I){
                const auto&P=X.Resource.Vertices->at(X.Resource.GetIndex(I));const auto&Q=Y.Resource.Vertices->at(Y.Resource.GetIndex(I));
                Require(P.Position==Q.Position&&P.Normal==Q.Normal&&P.Tangent==Q.Tangent&&P.TextureCoordinate==Q.TextureCoordinate&&P.Tint==Q.Tint,"packed conversion changes expanded rendered attributes");
            }
            Require(bool(X.Resource.TerrainBlend)==bool(Y.Resource.TerrainBlend)&&bool(X.Draw.Primitives)==bool(Y.Draw.Primitives),"packed conversion changes material selection");
            if(X.Resource.TerrainBlend)Require(*X.Resource.TerrainBlend->MaterialField==*Y.Resource.TerrainBlend->MaterialField,"packed conversion changes material halo values");
            const auto Before=Cold.Capture();
            auto Broken=std::make_shared<PackedVisualMesh>(**Packed);Broken->Bytes.clear();
            const std::array Bad{VisualTilePublicationCandidate{{1,0,0,0},{},Broken}};
            Require(!Cold.StageVisualTiles({},Bad,RenderStage::MaximumBytes,0,4*1024*1024)&&Cold.Capture()==Before,"bad packed input preserves complete old publication");
            const std::array Ambiguous{VisualTilePublicationCandidate{{1,0,0,0},Raw,*Packed}};
            Require(!Cold.StageVisualTiles({},Ambiguous,RenderStage::MaximumBytes,0,4*1024*1024)&&Cold.Capture()==Before,"ambiguous packed/raw input rejected before mutation");
            Require(!Cold.StageVisualTiles({},Right,X.AdmissionBytes,0,1)&&Cold.Capture()==Before,"decoded scratch cannot borrow unavailable resident headroom");
        }
        auto Large=std::make_shared<SurfaceMesh>();
        for(unsigned I=0;I<1024;++I){const auto First=std::uint32_t(Large->Vertices.size());for(const auto&V:Raw->Vertices)Large->Vertices.push_back(V);for(const auto Index:Raw->Indices)Large->Indices.push_back(First+Index);}
        auto ColdMesh=PackVisualMesh(*Large,MaximumPackedVisualMeshBytes);Require(bool(ColdMesh),"large repeated packed fixture");
        RenderStage Many({93,1});std::vector<VisualTilePublicationCandidate> Tiles;
        for(int I=0;I<32;++I)Tiles.push_back({{I,0,0,0},{},*ColdMesh});
        auto All=Many.StageVisualTiles({},Tiles,16*1024*1024,0,4*1024*1024);
        Require(bool(All),"sequential cold conversion uses genuinely free resident space rather than retaining all decoded meshes");(*All)->Install(1);
        Require(Many.Capture()->AdmissionBytes>4*1024*1024&&Many.Capture()->VisualTiles.size()==32,"cold whole cohort exceeds preparation alone while fitting unchanged resident bound");
        const auto Before=Many.Capture();
        VisualPublicationTransfer Transfer;std::size_t Consumed{};
        for(auto&T:Tiles){T.PackedVisual=std::make_shared<PackedVisualMesh>(**ColdMesh);Transfer.SourceBytes+=GetPackedVisualMeshBytes(*T.PackedVisual);}
        Transfer.Consume=[&](std::size_t I){const auto Bytes=GetPackedVisualMeshBytes(*Tiles[I].PackedVisual);Tiles[I].PackedVisual.reset();++Consumed;return Bytes;};
        auto Partial=Many.StageVisualTiles({},Tiles,Before->AdmissionBytes,0,4*1024*1024,&Transfer);
        Require(!Partial&&Consumed>0&&Consumed<Tiles.size()&&Many.Capture()==Before,"partially consumed cold replacement keeps old whole cohort and cannot credit its resident resources before install");
    }

    void TestExplicitVisualTileCapacity() {
        constexpr std::size_t MiB=1024*1024,Limit=64*MiB,PreparationBudget=32*MiB;
        static_assert(RenderStage::MaximumBytes==32*MiB);
        static_assert(RenderStage::MaximumVisualTileBytes==512*MiB);
        const auto Triangle=MakeTriangle({Copper,Slate,Copper});
        auto Large=std::make_shared<SurfaceMesh>();
        Large->Vertices.reserve(6144);Large->Indices.reserve(6144);
        for(unsigned I=0;I<2048;++I){
            const auto First=static_cast<std::uint32_t>(Large->Vertices.size());
            Large->Vertices.insert(Large->Vertices.end(),Triangle->Vertices.begin(),Triangle->Vertices.end());
            Large->Indices.insert(Large->Indices.end(),{First,First+1,First+2});
        }
        auto Packed=PackVisualMesh(*Large,MaximumPackedVisualMeshBytes);
        Require(bool(Packed),"wide optional capacity fixture packs within unchanged per-tile geometry bounds");
        std::vector<VisualTilePublicationCandidate> Tiles;
        for(std::int64_t X=0;X<128;++X)Tiles.push_back({{X,0,0,0},{},*Packed});
        RenderStage Wide({170,1});
        auto Seed=Wide.StageVisualTiles({},Tiles,Limit,0,PreparationBudget);
        Require(bool(Seed),"explicit 64MiB synchronous optional cohort admitted");(*Seed)->Install(1);
        const auto Before=Wide.Capture();const auto Bytes=Before->AdmissionBytes;
        Require(Bytes>RenderStage::MaximumBytes&&Bytes<Limit&&Before->VisualTiles.size()==Tiles.size()&&Before->Draws->size()==Tiles.size(),
            "actual converted optional bytes exceed32MiB with complete bounded tile/draw inventory");
        {
            RenderStage Exact({171,1});
            const auto Below=Exact.StageVisualTiles({},Tiles,Bytes-1,0,PreparationBudget);
            Require(!Below&&Below.error()==EditStatus::RenderBytesExceeded&&!Exact.Capture(),
                "one-byte-short optional resident limit denies whole candidate without publication");
            auto At=Exact.StageVisualTiles({},Tiles,Bytes,0,PreparationBudget);
            Require(bool(At),"exact optional converted resident boundary accepted");
        }
        {
            RenderStage Detached({172,1});
            auto Permit=Detached.ReserveVisualTiles({},Tiles,Limit,0,PreparationBudget);
            Require(Permit&&*Permit&&(*Permit)->Prepare({})==EditStatus::Committed,
                "detached conversion prepares greater-than32MiB optional output under explicit64MiB selection");
            const auto Info=RenderStage::GetVisualPreparationInfo(*Permit);
            Require(Info.PreparedRenderBytes==Bytes&&Info.PeakPreparationBytes<=Info.ReservedPreparationBytes,
                "wide detached output retains complete old/input/new-prefix reservation accounting");
            const auto Lowered=Detached.StagePreparedVisualTiles({},Tiles,32*MiB,0,PreparationBudget,*Permit);
            Require(!Lowered&&Lowered.error()==EditStatus::Stale&&!Detached.Capture(),
                "64-to32MiB changed admission invalidates prepared output before any install");
            auto Ready=Detached.StagePreparedVisualTiles({},Tiles,Limit,0,PreparationBudget,*Permit);
            Require(bool(Ready),"unchanged explicit limit admits same detached output");(*Ready)->Install(1);
            Require(Detached.Capture()->AdmissionBytes==Bytes&&Detached.Capture()->VisualTiles.size()==Tiles.size(),
                "wide detached and synchronous conversion retain identical bytes and complete tile count");
        }
        {
            const std::array Sparse{Tiles.front()};
            auto Permit=Wide.ReserveVisualTiles({},Sparse,Limit,0,PreparationBudget);
            Require(Permit&&*Permit&&RenderStage::GetVisualPreparationInfo(*Permit).RetainedOldRenderBytes==Bytes&&
                (*Permit)->Prepare({})==EditStatus::Committed,
                "greater-than32MiB old snapshot remains explicitly charged during sparse replacement");
            const auto Changed=Wide.StagePreparedVisualTiles({},Sparse,32*MiB,0,PreparationBudget,*Permit);
            Require(!Changed&&Changed.error()==EditStatus::Stale&&Wide.Capture()==Before,
                "lowered selected limit cannot reuse an old wide-snapshot permit");
        }
        const std::array FineInput{ChunkPublicationCandidate{{0,0,0},Triangle,{},false}};
        const auto Mixed=Wide.Stage({},FineInput);
        Require(!Mixed&&Mixed.error()==EditStatus::RenderBytesExceeded&&Wide.Capture()==Before,
            "legacy fine stage rejects a wide optional snapshot before subtracting its32MiB budget");
        Require(!Wide.StageVisualDensity({}, {}, {},Limit)&&Wide.Capture()==Before,
            "explicit legacy aggregate override cannot widen fine admission");
        RenderStage Fine({173,1});
        auto Reserved=FineInput;Reserved[0].RenderBytesFloor=RenderStage::MaximumBytes;
        auto FineReady=Fine.Stage({},Reserved);Require(bool(FineReady),"unchanged fine32MiB exact admission boundary");(*FineReady)->Install(1);
        auto Extra=FineInput;Extra[0].Key={1,0,0};
        const auto FineDenied=Fine.Stage({},Extra);
        Require(!FineDenied&&FineDenied.error()==EditStatus::RenderBytesExceeded&&Fine.Capture()->AdmissionBytes==RenderStage::MaximumBytes,
            "optional ceiling does not increase critical fine capacity");
        {
            RenderStage Check({174,1});const std::array One{Tiles.front()};
            Require(!Check.StageVisualTiles({},One,RenderStage::MaximumVisualTileBytes+1)&&
                !Check.ReserveVisualTiles({},One,RenderStage::MaximumVisualTileBytes+1,0,PreparationBudget)&&
                !Check.ReserveVisualTiles({},One,Limit,0,RenderStage::MaximumVisualPreparationBytes+1)&&
                !Check.StageVisualTiles({},One,Limit,0,RenderStage::MaximumVisualPreparationBytes+1),
                "optional512MiB resident and dedicated128MiB preparation ceilings remain closed");
            const auto Count=Check.StageVisualTiles({},One,Limit,MaximumRenderTerrainChunks,PreparationBudget);
            Require(!Count&&Count.error()==EditStatus::RenderChunksExceeded&&!Check.Capture(),
                "wider optional bytes retain aggregate tile/object count denial");
        }
        {
            RenderStage A({175,1}),B({176,1}),C({177,1});const std::array One{Tiles.front()};
            auto First=A.ReserveVisualTiles({},One,512*MiB,0,PreparationBudget);
            auto Second=B.ReserveVisualTiles({},One,192*MiB,0,PreparationBudget);
            Require(First&&*First&&Second&&*Second&&
                RenderStage::GetVisualPreparationInfo(*First).ReservedPreparationBytes+
                RenderStage::GetVisualPreparationInfo(*Second).ReservedPreparationBytes==768*MiB,
                "wide reservations fit the calibrated process-local768MiB transient ceiling exactly");
            const auto Third=C.ReserveVisualTiles({},One,32*MiB,0,PreparationBudget);
            Require(!Third&&Third.error()==EditStatus::Unavailable,
                "aggregate transient byte occupancy is temporary unavailability before four-permit count exhaustion");
            First->reset();
            auto Recovered=C.ReserveVisualTiles({},One,32*MiB,0,PreparationBudget);
            Require(Recovered&&*Recovered&&!C.Capture(),
                "other-owner byte retirement restores availability without local content or configuration changes");
        }
        {
            RenderStage Local({178,1});const std::array One{Tiles.front()};
            const auto TooSmall=Local.ReserveVisualTiles({},One,0,0,1);
            Require(!TooSmall&&TooSmall.error()==EditStatus::CohortGeometryBytesExceeded,
                "local immutable-input reservation insufficiency remains deterministic cohort denial");
            auto Worker=Local.ReserveVisualTiles({},One,MiB,0,0);
            Require(Worker&&*Worker&&(*Worker)->Prepare({})==EditStatus::CohortGeometryBytesExceeded&&!Local.Capture(),
                "local decoder/prefix working allowance remains deterministic cohort denial without partial publication");
        }
    }

    void TestConvertedVisualBorrowing(){
        constexpr std::size_t MiB=1024u*1024u;
        auto Surface=std::make_shared<SurfaceMesh>();const auto Triangle=MakeTriangle({Copper,Slate,Copper});
        Surface->Vertices.reserve(6144);Surface->Indices.reserve(6144);
        for(unsigned N=0;N<2048;++N){const auto First=static_cast<std::uint32_t>(Surface->Vertices.size());
            Surface->Vertices.insert(Surface->Vertices.end(),Triangle->Vertices.begin(),Triangle->Vertices.end());
            Surface->Indices.insert(Surface->Indices.end(),{First,First+1,First+2});}
        const auto Packed=PackVisualMesh(*Surface,MaximumPackedVisualMeshBytes);Require(bool(Packed),"wide converted fixture pack failed");
        std::vector<VisualTilePublicationCandidate>Tiles;
        for(std::int64_t X=0;X<1024;++X)Tiles.push_back({{X,0,0,0},{},*Packed});
        RenderStage Stage({182,1});
        const auto OldPartition=Stage.StageVisualTiles({},Tiles,256*MiB,0,128*MiB);
        Require(!OldPartition&&OldPartition.error()==EditStatus::RenderBytesExceeded&&!Stage.Capture(),
            "historical256MiB selected partition no longer rejects the actual wide converted cohort atomically");
        auto Permit=Stage.ReserveVisualTiles({},Tiles,512*MiB,0,128*MiB);
        Require(Permit&&*Permit&&(*Permit)->Prepare({})==EditStatus::Committed&&!Stage.Capture(),
            "explicit512MiB converted selection failed detached preparation or published before admission");
        const auto Info=RenderStage::GetVisualPreparationInfo(*Permit);
        Require(Info.PreparedRenderBytes>256*MiB&&Info.PreparedRenderBytes<=512*MiB&&
            Info.PeakPreparationBytes<=Info.ReservedPreparationBytes&&Info.ReservedPreparationBytes<=768*MiB,
            "wide converted payload is not real, bounded or completely charged through preparation");
        const auto Lowered=Stage.StagePreparedVisualTiles({},Tiles,256*MiB,0,128*MiB,*Permit);
        Require(!Lowered&&Lowered.error()==EditStatus::Stale&&!Stage.Capture(),"changed lower profile reused a wide preparation permit");
        auto Ready=Stage.StagePreparedVisualTiles({},Tiles,512*MiB,0,128*MiB,*Permit);
        Require(bool(Ready),"unchanged explicit wide converted profile denied exact prepared output");(*Ready)->Install(1);
        Require(Stage.Capture()->VisualTiles.size()==Tiles.size()&&Stage.Capture()->AdmissionBytes==Info.PreparedRenderBytes,
            "wide converted cohort lost exact output/counts during atomic publication");
        std::cout<<"[Terrain:ConvertedBorrowing] Tiles="<<Tiles.size()<<" Bytes="<<Info.PreparedRenderBytes
            <<" Reserved="<<Info.ReservedPreparationBytes<<" Peak="<<Info.PeakPreparationBytes
            <<" original256MiB-denial/512MiB-success/lowered-stale/atomic PASS\n";
    }
    void TestDetachedRetainedInputCalibration() {
        constexpr std::size_t MiB=1024*1024;
        // The real J40 source/fine charges select different local envelopes,
        // without changing the converted ceiling or the global transient cap.
        WorldVisualPolicy Previous;
        Previous.Enabled=Previous.TerrainLod=Previous.HierarchicalTerrain=true;
        Previous.ResidentGeometryBudget=256*MiB;Previous.TerrainResidentGeometryBudget=192*MiB;
        Previous.PreparedGeometryBudget=32*MiB;Previous.TerrainPreparedGeometryBudget=24*MiB;
        auto Calibrated=Previous;
        Calibrated.ResidentGeometryBudget=320*MiB;Calibrated.TerrainResidentGeometryBudget=256*MiB;
        Calibrated.PreparedGeometryBudget=40*MiB;Calibrated.TerrainPreparedGeometryBudget=32*MiB;
        auto Maximum=Calibrated;Maximum.ResidentGeometryBudget=WorldVisualPolicy::MaximumResidentGeometryBudget;
        Maximum.TerrainResidentGeometryBudget=Maximum.ResidentGeometryBudget-MiB;
        constexpr std::size_t Source=117649466,Fine=16059928;
        const auto Selected=[&](const WorldVisualPolicy&Policy){return std::min(
            GetCombinedTerrainRenderLimit(&Policy)-Fine,Policy.GetTerrainResidentGeometryBudget()-Source);};
        Require(Previous.IsValid()&&Calibrated.IsValid()&&Selected(Previous)==83677126&&Selected(Calibrated)==150785990&&
            Calibrated.GetBlockGridResidentGeometryBudget()==64*MiB&&Calibrated.GetBlockGridPreparedGeometryBudget()==8*MiB&&
            Maximum.IsValid()&&GetCombinedTerrainRenderLimit(&Maximum)==RenderStage::MaximumVisualTileBytes&&
            GetCombinedTerrainRenderLimit(&Previous)==224*MiB&&GetCombinedTerrainRenderLimit(&Calibrated)==288*MiB,
            "captured J40 calibrated allowance must preserve scenery/fine guarantees and selected source-resident remainder");

        auto Surface=std::make_shared<SurfaceMesh>();const auto Triangle=MakeTriangle({Copper,Slate,Copper});
        Surface->Vertices.reserve(6144);Surface->Indices.reserve(6144);
        for(unsigned I=0;I<2048;++I){const auto First=static_cast<std::uint32_t>(Surface->Vertices.size());
            Surface->Vertices.insert(Surface->Vertices.end(),Triangle->Vertices.begin(),Triangle->Vertices.end());
            Surface->Indices.insert(Surface->Indices.end(),{First,First+1,First+2});}
        const auto Packed=PackVisualMesh(*Surface,MaximumPackedVisualMeshBytes);
        Require(bool(Packed),"retained-input seed packs under the unchanged per-tile bound");
        std::vector<VisualTilePublicationCandidate> Tiles;
        for(std::int64_t X=0;X<128;++X)Tiles.push_back({{X,0,0,0},{},*Packed});
        RenderStage Stage({179,1});
        auto Seed=Stage.StageVisualTiles({},Tiles,RenderStage::MaximumVisualTileBytes,0,32*MiB);
        Require(bool(Seed),"retained-input fixture seeds actual immutable converted inventory");(*Seed)->Install(1);
        const auto Before=Stage.Capture();const auto OldBytes=Before->AdmissionBytes;
        VisualPayloadAccounting Input;
        for(auto&Tile:Tiles){Tile.PackedVisual.reset();Tile.Visual=std::make_shared<SurfaceMesh>(*Surface);Input.Retain(Tile.Visual);}
        Require(Input.Bytes()>24*MiB&&OldBytes+64*MiB<=RenderStage::MaximumVisualTileBytes,
            "fixture must exceed local retained-input slack while remaining within the unchanged converted bound");
        const auto Denied=Stage.ReserveVisualTiles({},Tiles,OldBytes,0,24*MiB);
        Require(!Denied&&Denied.error()==EditStatus::CohortGeometryBytesExceeded&&Stage.Capture()==Before,
            "retained inputs alone deny before dispatch even when old converted inventory itself fits");
        {
            // Reserving only inputs is insufficient: every replaced output is
            // retained with those same inputs until atomic Main finalization.
            const auto PrefixLimit=OldBytes+Input.Bytes()+MiB-24*MiB;
            auto Prefix=Stage.ReserveVisualTiles({},Tiles,PrefixLimit,0,24*MiB);
            Require(Prefix&&*Prefix&&(*Prefix)->Prepare({})==EditStatus::CohortGeometryBytesExceeded&&Stage.Capture()==Before,
                "admitted inputs do not bypass the complete changed-output prefix charge");
        }
        const auto Limit=OldBytes+64*MiB;
        auto Permit=Stage.ReserveVisualTiles({},Tiles,Limit,0,32*MiB);
        Require(Permit&&*Permit&&(*Permit)->Prepare({})==EditStatus::Committed,
            "bounded additional headroom and Terrain32MiB slack admit the entire scaled replacement");
        const auto Info=RenderStage::GetVisualPreparationInfo(*Permit);
        Require(Info.RetainedInputBytes==Input.Bytes()&&Info.RetainedOldRenderBytes==OldBytes&&Info.PreparedRenderBytes==OldBytes&&
            Info.PeakPreparationBytes<=Info.ReservedPreparationBytes&&Info.ReservedPreparationBytes<=256*MiB&&Stage.Capture()==Before,
            "old snapshot, unique inputs, metadata and full prepared prefix remain charged before install");
        const auto Changed=Stage.StagePreparedVisualTiles({},Tiles,Limit,0,24*MiB,*Permit);
        Require(!Changed&&Changed.error()==EditStatus::Stale&&Stage.Capture()==Before,
            "changed selected preparation allowance cannot reuse a captured permit");
        auto Ready=Stage.StagePreparedVisualTiles({},Tiles,Limit,0,32*MiB,*Permit);
        Require(bool(Ready),"unchanged captured allowances admit complete prepared replacement");(*Ready)->Install(2);
        Require(Stage.Capture()!=Before&&Stage.Capture()->Draws->size()==Tiles.size()&&Stage.Capture()->AdmissionBytes==OldBytes,
            "full replacement publishes atomically without changing exact output bytes/counts");
    }

    void TestElasticVisualPreparation(){
        constexpr std::size_t MiB=1024u*1024u;
        struct Environment{
            const char*Name="GARGANTUAN_TERRAIN_ELASTIC_PREPARATION";std::string Prior;bool Had{};
            Environment(){if(const auto*Value=std::getenv(Name)){Prior=Value;Had=true;}Set(false);}
            void Set(bool Enabled){
#if defined(_WIN32)
                _putenv_s(Name,Enabled?"Enabled":"");
#else
                if(Enabled)setenv(Name,"Enabled",1);else unsetenv(Name);
#endif
            }
            ~Environment(){
#if defined(_WIN32)
                _putenv_s(Name,Had?Prior.c_str():"");
#else
                if(Had)setenv(Name,Prior.c_str(),1);else unsetenv(Name);
#endif
            }
        }Mode;
        auto Surface=std::make_shared<SurfaceMesh>();const auto Triangle=MakeTriangle({Copper,Slate,Copper});
        Surface->Vertices.reserve(6144);Surface->Indices.reserve(6144);
        for(unsigned N=0;N<2048;++N){const auto First=std::uint32_t(Surface->Vertices.size());
            Surface->Vertices.insert(Surface->Vertices.end(),Triangle->Vertices.begin(),Triangle->Vertices.end());Surface->Indices.insert(Surface->Indices.end(),{First,First+1,First+2});}
        const auto Packed=PackVisualMesh(*Surface,MaximumPackedVisualMeshBytes);Require(bool(Packed),"elastic fixture pack failed");
        std::vector<VisualTilePublicationCandidate>Tiles;
        for(std::int64_t X=0;X<384;++X)Tiles.push_back({{X,0,0,0},{},*Packed});
        RenderStage Stage({188,1});auto Seed=Stage.StageVisualTiles({},Tiles,RenderStage::MaximumVisualTileBytes,0,128*MiB);
        Require(bool(Seed),"elastic fixture could not seed converted output");(*Seed)->Install(1);Seed->reset();
        const auto Before=Stage.Capture();const auto Limit=Before->AdmissionBytes;
        RenderStage Concurrent({190,1});auto ConcurrentSeed=Concurrent.StageVisualTiles({},Tiles,RenderStage::MaximumVisualTileBytes,0,128*MiB);
        Require(bool(ConcurrentSeed),"concurrent borrower seed failed");(*ConcurrentSeed)->Install(1);ConcurrentSeed->reset();
        VisualPayloadAccounting Inputs;
        for(auto&Tile:Tiles){Tile.PackedVisual.reset();Tile.Visual=std::make_shared<SurfaceMesh>(*Surface);Inputs.Retain(Tile.Visual);}
        Require(Inputs.Bytes()>=64*MiB&&Inputs.Bytes()<128*MiB,"elastic fixture did not isolate a large retained-input cohort");
        {
            auto Denied=Stage.ReserveVisualTiles({},Tiles,Limit,0,128*MiB);
            Require(Denied&&(*Denied)->Prepare({})==EditStatus::CohortGeometryBytesExceeded&&Stage.Capture()==Before,
                "historical local envelope did not reject the full retained input/output prefix atomically");
        }
        Mode.Set(true);
        {
            // Actual large replacement inputs can be below half an envelope
            // enlarged by resident headroom and still need conversion slack.
            Require(Limit<=RenderStage::MaximumVisualTileBytes-128*MiB,"headroom fixture exceeds bounded converted capacity");
            Mode.Set(false);auto Plain=Stage.ReserveVisualTiles({},Tiles,Limit+128*MiB,0,128*MiB);
            Require(bool(Plain),"headroom control failed ordinary reservation");
            const auto PlainBytes=RenderStage::GetVisualPreparationInfo(*Plain).ReservedPreparationBytes;Plain->reset();
            Mode.Set(true);auto Slack=Stage.ReserveVisualTiles({},Tiles,Limit+128*MiB,0,128*MiB);
            Require(bool(Slack),"large headroom cohort failed bounded borrowed reservation");
            const auto SlackInfo=RenderStage::GetVisualPreparationInfo(*Slack);
            Require(Inputs.Bytes()<128*MiB&&SlackInfo.ReservedPreparationBytes>PlainBytes&&
                SlackInfo.ReservedPreparationBytes<=768*MiB,
                "large cohort below half the local envelope did not request atomically bounded slack");
            Require((*Slack)->Prepare({})==EditStatus::Committed&&Stage.Capture()==Before,
                "headroom borrowing changed atomic publication or exact conversion");
        }
        const auto Low=Stage.ReserveVisualTiles({},Tiles,Limit,0,32*MiB);
        Require(!Low&&Low.error()==EditStatus::CohortGeometryBytesExceeded&&Stage.Capture()==Before,"elastic mode changed a lower selected preparation profile");
        auto Permit=Stage.ReserveVisualTiles({},Tiles,Limit,0,128*MiB);
        Require(Permit&&(*Permit)->Prepare({})==EditStatus::Committed&&Stage.Capture()==Before,"bounded borrowed permit failed full exact conversion");
        const auto Info=RenderStage::GetVisualPreparationInfo(*Permit);
        Require(Info.Complete&&Info.CapturedCurrent&&Info.RetainedInputBytes==Inputs.Bytes()&&Info.PreparedRenderBytes==Limit&&
            Info.PeakPreparationBytes<=Info.ReservedPreparationBytes&&Info.ReservedPreparationBytes<=768*MiB&&
            Info.ReservedPreparationBytes>=Limit+256*MiB,"elastic permit omitted old/input/output/borrow charges or exceeded aggregate ceiling");
        auto Other=Concurrent.ReserveVisualTiles({},Tiles,Concurrent.Capture()->AdmissionBytes,0,128*MiB);
        Require(bool(Other),"two bounded borrowers could not reserve available aggregate capacity");
        const auto OtherInfo=RenderStage::GetVisualPreparationInfo(*Other);
        Require(Info.ReservedPreparationBytes+OtherInfo.ReservedPreparationBytes<=768*MiB,"two borrowers exceeded aggregate accounting");
        std::stop_source Stop;Stop.request_stop();Require((*Other)->Prepare(Stop.get_token())==EditStatus::Canceled,"borrowed cancellation did not drain through the existing owner");
        RenderStage Peer({189,1});
        auto Occupied=Peer.ReserveVisualTiles({},Tiles,RenderStage::MaximumVisualTileBytes,0,128*MiB);
        Require(!Occupied&&Occupied.error()==EditStatus::Unavailable&&!Peer.Capture(),"elastic permit overcommitted shared occupied capacity");
        Other->reset();
        {
            auto Changed=Stage.StagePreparedVisualTiles({},Tiles,Limit,0,32*MiB,*Permit);
            Require(!Changed&&Changed.error()==EditStatus::Stale&&Stage.Capture()==Before,"borrowed permit bypassed selected-profile currentness");
            auto Ready=Stage.StagePreparedVisualTiles({},Tiles,Limit,0,128*MiB,*Permit);Require(bool(Ready),"borrowed permit lost final current admission");(*Ready)->Install(2);
        }
        Permit->reset();
        Require(Stage.Capture()!=Before&&Stage.Capture()->AdmissionBytes==Limit&&Stage.Capture()->Draws->size()==Tiles.size(),"borrowed conversion changed exact geometry/count or failed atomic publication");
        {
            auto Invalid=Tiles;auto Wrong=std::make_shared<SurfaceMesh>(*Surface);Wrong->Spacing=2;Invalid.front().Visual=std::move(Wrong);
            auto Failed=Stage.ReserveVisualTiles({},Invalid,Limit,0,128*MiB);
            Require(Failed&&(*Failed)->Prepare({})==EditStatus::InvalidInput,"borrowed worker failure bypassed exact geometry validation");
            const auto Held=Peer.ReserveVisualTiles({},Tiles,RenderStage::MaximumVisualTileBytes,0,128*MiB);
            Require(!Held&&Held.error()==EditStatus::Unavailable,"failed preparation released its permit before owner drain");
        }
        auto Recovered=Peer.ReserveVisualTiles({},Tiles,RenderStage::MaximumVisualTileBytes,0,128*MiB);
        Require(bool(Recovered),"shared reservation did not recover after borrowed owner/token drain");
        std::cout<<"[Terrain:ElasticPreparation] Input="<<Inputs.Bytes()<<" Converted="<<Limit<<" Reserved="<<Info.ReservedPreparationBytes<<" Peak="<<Info.PeakPreparationBytes
            <<" default-denial/two-borrowers/cancel/failure/lower-denial/stale/occupied/release/atomic PASS\n";
    }
    void TestOptionalPreparationSlack() {
        constexpr std::size_t MiB=1024u*1024u;
        static_assert(RenderStage::MaximumBytes==32*MiB&&RenderStage::MaximumVisualTileBytes==512*MiB&&
            RenderStage::MaximumVisualPreparationBytes==128*MiB&&
            WorldVisualPolicy::MaximumTerrainPreparedGeometryBudget==RenderStage::MaximumVisualPreparationBytes);
        // Exact retained J44 charges describe the reservation, not the full
        // unobserved final converted prefix/remaining child scratch.
        constexpr std::size_t InputBytes=78730015,Old=36100243,OldMetadata=117904,Metadata=1305568,Limit=118157800;
        constexpr auto Headroom=Limit-Old,PriorIncremental=32*MiB+Headroom,Incremental=128*MiB+Headroom;
        constexpr auto Lease=Old+OldMetadata+Incremental;
        Require(PriorIncremental==115611989&&Incremental==216275285&&Lease==252493432&&Lease<256*MiB&&
            Incremental-PriorIncremental==96*MiB&&Metadata+InputBytes<Incremental,
            "recorded J44 calibration arithmetic changed or borrowed global reservation bytes");

        auto Surface=std::make_shared<SurfaceMesh>();const auto Triangle=MakeTriangle({Copper,Slate,Copper});
        Surface->Vertices.reserve(6144);Surface->Indices.reserve(6144);
        for(unsigned I=0;I<2048;++I){const auto First=static_cast<std::uint32_t>(Surface->Vertices.size());
            Surface->Vertices.insert(Surface->Vertices.end(),Triangle->Vertices.begin(),Triangle->Vertices.end());
            Surface->Indices.insert(Surface->Indices.end(),{First,First+1,First+2});}
        const auto Packed=PackVisualMesh(*Surface,MaximumPackedVisualMeshBytes);Require(bool(Packed),"optional slack seed packing failed");
        std::vector<VisualTilePublicationCandidate>Tiles;
        for(std::int64_t X=0;X<128;++X)Tiles.push_back({{X,0,0,0},{},*Packed});
        RenderStage Stage({180,1});auto Seed=Stage.StageVisualTiles({},Tiles,RenderStage::MaximumVisualTileBytes,0,32*MiB);
        Require(bool(Seed),"optional slack fixture cannot seed immutable converted inventory");(*Seed)->Install(1);
        const auto Before=Stage.Capture();const auto OldBytes=Before->AdmissionBytes;
        VisualPayloadAccounting Inputs;
        for(auto&Tile:Tiles){Tile.PackedVisual.reset();Tile.Visual=std::make_shared<SurfaceMesh>(*Surface);Inputs.Retain(Tile.Visual);}
        Require(Inputs.Bytes()>24*MiB&&Inputs.Bytes()<32*MiB&&OldBytes>32*MiB&&OldBytes<RenderStage::MaximumVisualTileBytes,
            "scaled optional slack fixture must admit inputs but exceed the historical prepared-prefix room");
        {
            auto Prefix=Stage.ReserveVisualTiles({},Tiles,OldBytes,0,32*MiB);
            Require(Prefix&&*Prefix&&(*Prefix)->Prepare({})==EditStatus::CohortGeometryBytesExceeded&&Stage.Capture()==Before,
                "historical slack did not retain its actual changed-prefix denial atomically");
        }
        {
            auto Permit=Stage.ReserveVisualTiles({},Tiles,OldBytes,0,128*MiB);
            Require(Permit&&*Permit&&(*Permit)->Prepare({})==EditStatus::Committed&&Stage.Capture()==Before,
                "calibrated optional slack failed the complete scaled retained-input/output preparation");
            const auto Info=RenderStage::GetVisualPreparationInfo(*Permit);
            Require(Info.Complete&&Info.CapturedCurrent&&Info.RetainedInputBytes==Inputs.Bytes()&&Info.RetainedOldRenderBytes==OldBytes&&
                Info.PreparedRenderBytes==OldBytes&&Info.PeakPreparationBytes<=Info.ReservedPreparationBytes&&Info.ReservedPreparationBytes<256*MiB,
                "complete optional preparation omitted input/old/prefix charge or exceeded its captured global lease");
            const auto Changed=Stage.StagePreparedVisualTiles({},Tiles,OldBytes,0,32*MiB,*Permit);
            Require(!Changed&&Changed.error()==EditStatus::Stale&&Stage.Capture()==Before,"changed128MiB captured allowance reused a stale publication permit");
            auto Ready=Stage.StagePreparedVisualTiles({},Tiles,OldBytes,0,128*MiB,*Permit);
            Require(bool(Ready),"unchanged128MiB captured allowance failed final admission");(*Ready)->Install(2);
        }
        const auto After=Stage.Capture();Require(After!=Before&&After->AdmissionBytes==OldBytes&&After->Draws->size()==Tiles.size(),
            "numeric preparation calibration changed exact converted bytes/counts or failed atomic install");
        const auto Over=Stage.ReserveVisualTiles({},Tiles,OldBytes,0,128*MiB+1);
        const auto SyncOver=Stage.StageVisualTiles({},Tiles,OldBytes,0,128*MiB+1);
        Require(!Over&&Over.error()==EditStatus::InvalidInput&&!SyncOver&&SyncOver.error()==EditStatus::InvalidInput&&Stage.Capture()==After,
            "optional preparation maximum+1 bypassed detached or synchronous validation");
        // Converted512 + selected preparation128 + exact old metadata fit
        // one bounded768MiB process lease. Another
        // equally valid owner must be denied by actual occupied capacity.
        {
            auto Expanded=Stage.ReserveVisualTiles({},Tiles,RenderStage::MaximumVisualTileBytes,0,128*MiB);
            Require(Expanded&&*Expanded&&Stage.Capture()==After,"calibrated converted/prepared envelope cannot reserve its actual old metadata");
            const auto Envelope=RenderStage::GetVisualPreparationInfo(*Expanded);
            Require(Envelope.ReservedPreparationBytes>640*MiB&&Envelope.ReservedPreparationBytes<=768*MiB,
                "expanded optional permit omits old metadata or exceeds bounded process reservation");
            RenderStage Peer({181,1});
            const auto Occupied=Peer.ReserveVisualTiles({},Tiles,RenderStage::MaximumVisualTileBytes,0,128*MiB);
            Require(!Occupied&&Occupied.error()==EditStatus::Unavailable&&!Peer.Capture()&&Stage.Capture()==After,
                "two valid optional owners overcommitted process reservation or changed current snapshots");
            Expanded->reset();
            auto Recovered=Peer.ReserveVisualTiles({},Tiles,RenderStage::MaximumVisualTileBytes,0,128*MiB);
            Require(Recovered&&*Recovered&&!Peer.Capture(),"optional process reservation did not recover after actual owner release");
        }
        auto Synchronous=Stage.StageVisualTiles({},Tiles,OldBytes,0,128*MiB);
        Require(bool(Synchronous),"bounded synchronous optional path rejected the dedicated128MiB slack maximum");(*Synchronous)->Install(3);
        Require(Stage.Capture()->AdmissionBytes==OldBytes&&Stage.Capture()->Draws->size()==Tiles.size(),
            "synchronous optional slack calibration changed exact converted bytes/counts");
        std::cout<<"[Terrain:OptionalPreparation] J44Lease="<<Lease<<" J44IncrementalIncrease="<<Incremental-PriorIncremental
            <<" ScaledInputs="<<Inputs.Bytes()<<" ScaledOutput="<<OldBytes<<" prefix-denial/full-success/stale/maximum/global PASS\n";
    }

    void TestInitialBlendSelection(AssetService &Assets) {
        const auto Palette = MakeProbePalette(Assets);
        RenderStage Stage({32, 1}, Palette, TerrainMaterialRenderMode::PrimitivePbr);
        Require(Stage.SetModeIfEmpty(TerrainMaterialRenderMode::BlendedPbr), "empty initialized runtime can select blending");
        const std::array Chunks{ChunkPublicationCandidate{{0, 0, 0}, MakeTriangle({Copper, Slate, Copper}), {}, false}};
        auto Prepared = Stage.Stage({}, Chunks);
        Require(bool(Prepared), "initial blend selection prepares a normal Terrain cohort");
        (*Prepared)->Install(1);
        const auto State = Stage.Capture();
        const auto &Mesh = State->Chunks.begin()->second.Resource;
        Require(Mesh.TerrainBlend && Mesh.TerrainBlend->Palette && Mesh.TerrainBlend->Palette->Layers.size() == 2 &&
            Mesh.TerrainBlend->Ranges.front().LayerCount == 2,
            "initial policy selection must capture typed palette and mixed tuples instead of silently falling back to tint");
        Require(!Stage.SetModeIfEmpty(TerrainMaterialRenderMode::PrimitivePbr) && Stage.Capture() == State,
            "materialized policy changes preserve the accepted immutable blend publication");
    }

    void TestDetachedRenderPreparation(AssetService &Assets) {
        const auto Palette=MakeProbePalette(Assets);
        RenderStage Detached({71,1},Palette,TerrainMaterialRenderMode::BlendedPbr);
        RenderStage Synchronous({72,1},Palette,TerrainMaterialRenderMode::BlendedPbr);
        const std::array Chunks{ChunkPublicationCandidate{{0,0,0},MakeTriangle({Copper,Slate,Copper}),{},false}};
        auto Reserved=Detached.ReservePreparation({},Chunks);
        Require(Reserved && *Reserved,"blended source conversion reserves a bounded immutable preparation");
        Require(!Detached.StagePrepared({},Chunks,*Reserved),"incomplete worker results never stage a publication");
        EditStatus Status=EditStatus::PreparationFailed;
        std::jthread Worker([&]{Status=(*Reserved)->Prepare({});});Worker.join();
        Require(Status==EditStatus::Committed && (*Reserved)->GetPreparedRenderBytes()>0,
            "detached conversion completes and accounts actual renderer-neutral bytes");
        auto Changed=Chunks;Changed[0].Visual=std::make_shared<SurfaceMesh>(*Chunks[0].Visual);
        Require(!Detached.StagePrepared({},Changed,*Reserved) && !Synchronous.StagePrepared({},Chunks,*Reserved) &&
            !Detached.StagePrepared({1},Chunks,*Reserved),"source ownership, provider namespace and grid changes reject stale prepared geometry");
        auto A=Detached.StagePrepared({},Chunks,*Reserved);auto B=Synchronous.Stage({},Chunks);
        Require(A && B,"prepared and synchronous paths accept the same semantic render cohort");
        (*A)->Install(1);(*B)->Install(1);
        const auto &Left=Detached.Capture()->Chunks.begin()->second.Resource;
        const auto &Right=Synchronous.Capture()->Chunks.begin()->second.Resource;
        Require(*Left.Indices==*Right.Indices && std::ranges::equal(*Left.Vertices,*Right.Vertices,[](const auto &X,const auto &Y){
            return X.Position==Y.Position && X.Normal==Y.Normal && X.TextureCoordinate==Y.TextureCoordinate && X.Tint==Y.Tint;
        }) && Detached.Capture()->AdmissionBytes==Synchronous.Capture()->AdmissionBytes,
            "worker conversion preserves exact geometry, weights, tint and Main admission charges");
        RenderStage Budget({73,1},Palette,TerrainMaterialRenderMode::BlendedPbr);
        std::vector<std::shared_ptr<PublicationPreparation>> Held;
        for(std::size_t I=0;I<EditCoordinator::MaximumOutstanding;++I) {
            auto P=Budget.ReservePreparation({},Chunks);Require(P && *P,"existing outstanding edit count admits worker permit");Held.push_back(*P);
        }
        Require(!Budget.ReservePreparation({},Chunks),"retained preparation owners cannot exceed existing outstanding edit count");
        Held.pop_back();auto Again=Budget.ReservePreparation({},Chunks);Require(Again && *Again,"retirement restores the exact preparation permit");
        std::stop_source Stop;Stop.request_stop();
        Require((*Again)->Prepare(Stop.get_token())==EditStatus::Canceled && !Budget.StagePrepared({},Chunks,*Again),
            "canceled preparation cannot become installed geometry");
        Held.clear();Again->reset();
        auto Large=std::make_shared<SurfaceMesh>(*Chunks[0].Visual);
        Large->Indices.reserve(EditCoordinator::MaximumCohortGeometryBytes/sizeof(std::uint32_t));
        const std::array Overreserved{ChunkPublicationCandidate{{0,0,0},Large,{},false}};
        auto Fallback=Budget.ReservePreparation({},Overreserved);Require(Fallback && *Fallback,"existing renderable input keeps its reservation behavior");
        Require((*Fallback)->Prepare({})==EditStatus::Committed && (*Fallback)->GetPreparedRenderBytes()==0,
            "no geometry slack drops detached output and explicitly retains synchronous conversion");
        auto Accepted=Budget.StagePrepared({},Overreserved,*Fallback);Require(bool(Accepted),"bounded fallback does not introduce a new render admission failure");
    }

    void TestDetachedVisualTileConversion(AssetService &Assets) {
        constexpr auto Limit = RenderStage::MaximumBytes;
        constexpr std::size_t PreparationBudget = 4 * 1024 * 1024;
        auto Raw = std::make_shared<SurfaceMesh>(*MakeTriangle({Copper, Slate, Copper}));
        Raw->MaterialField.assign(125, Slate); Raw->MaterialExtent = {5,5,5};
        Require(CompactSurfaceMaterialField(*Raw) == SurfaceStatus::Success, "detached hierarchy material fixture");
        const auto Cold = PackVisualMesh(*Raw, MaximumPackedVisualMeshBytes).value();
        const std::array Changes{VisualTilePublicationCandidate{{0,0,0,0}, {}, Cold},
            VisualTilePublicationCandidate{{1,0,0,0}, {}, Cold}};
        for (const auto Mode : {TerrainMaterialRenderMode::Tint, TerrainMaterialRenderMode::PrimitivePbr, TerrainMaterialRenderMode::BlendedPbr}) {
            const auto Palette = MakeProbePalette(Assets);
            RenderStage Detached({101,1}, Palette, Mode), Control({102,1}, Palette, Mode);
            auto Permit = Detached.ReserveVisualTiles({}, Changes, Limit, 0, PreparationBudget);
            Require(Permit && *Permit, "hierarchy conversion reserves immutable candidates and output headroom");
            const auto Reserved = RenderStage::GetVisualPreparationInfo(*Permit);
            Require(Reserved.RetainedInputBytes == GetPackedVisualMeshBytes(*Cold) &&
                Reserved.ReservedPreparationBytes >= Reserved.RetainedInputBytes && !Reserved.Complete &&
                Reserved.MetadataBytes > 0 && Reserved.CapturedCurrent,
                "aliased immutable inputs are counted once separately from reserved transient envelope");
            Require(!Detached.ReserveVisualTiles({}, Changes, Limit, 0, PreparationBudget) &&
                !Detached.StagePreparedVisualTiles({}, Changes, Limit, 0, PreparationBudget, *Permit) && !Detached.Capture(),
                "one active preparation and no incomplete publication");
            EditStatus Status = EditStatus::PreparationFailed;
            std::jthread Worker([&] { ExecutionDomainScope Domain(ExecutionDomain::Worker); Status = (*Permit)->Prepare({}); });
            Worker.join();
            const auto Prepared = RenderStage::GetVisualPreparationInfo(*Permit);
            Require(Status == EditStatus::Committed && Prepared.Complete && Prepared.PreparedRenderBytes > 0 &&
                Prepared.PreparedRenderBytes == (*Permit)->GetPreparedRenderBytes() &&
                Prepared.PeakPreparationBytes <= Prepared.ReservedPreparationBytes && !Detached.Capture(),
                "worker completion reports bounded actual converted bytes without replacing visible state");
            auto Changed = Changes; Changed[0].PackedVisual = std::make_shared<PackedVisualMesh>(*Cold);
            Require(!Detached.StagePreparedVisualTiles({}, Changed, Limit, 0, PreparationBudget, *Permit) &&
                !Control.StagePreparedVisualTiles({}, Changes, Limit, 0, PreparationBudget, *Permit) &&
                !Detached.StagePreparedVisualTiles({1}, Changes, Limit, 0, PreparationBudget, *Permit) &&
                !Detached.StagePreparedVisualTiles({}, Changes, Limit - 1, 0, PreparationBudget, *Permit) &&
                !Detached.StagePreparedVisualTiles({}, Changes, Limit, 1, PreparationBudget, *Permit),
                "owner, exact immutable input, lattice and admission changes reject detached hierarchy candidates");
            auto Installed = Detached.StagePreparedVisualTiles({}, Changes, Limit, 0, PreparationBudget, *Permit);
            auto Plain = Control.StageVisualTiles({}, Changes, Limit, 0, PreparationBudget);
            Require(Installed && Plain, "detached and existing synchronous paths accept matched hierarchy");
            (*Installed)->Install(1); (*Plain)->Install(1);
            const auto A = Detached.Capture(), B = Control.Capture();
            Require(A->AdmissionBytes == B->AdmissionBytes && A->VisualTiles.size() == B->VisualTiles.size(),
                "detached conversion preserves complete aggregate admission");
            for (const auto &[Key, Left] : A->VisualTiles) {
                const auto &Right = B->VisualTiles.at(Key);
                Require(Left.Source.expired() && Right.Source.expired() &&
                    Left.Resource.GetIndexCount() == Right.Resource.GetIndexCount() && Left.Draw.Item.ModelMatrix == Right.Draw.Item.ModelMatrix,
                    "detached packed output retains no decoded source and preserves spatial placement");
                for (std::size_t I = 0; I < Left.Resource.GetIndexCount(); ++I) {
                    const auto &X = Left.Resource.Vertices->at(Left.Resource.GetIndex(I));
                    const auto &Y = Right.Resource.Vertices->at(Right.Resource.GetIndex(I));
                    Require(X.Position == Y.Position && X.Normal == Y.Normal && X.Tangent == Y.Tangent &&
                        X.TextureCoordinate == Y.TextureCoordinate && X.Tint == Y.Tint,
                        "detached conversion preserves exact expanded contours, normals, material weights and tint");
                }
                Require(bool(Left.Resource.TerrainBlend) == bool(Right.Resource.TerrainBlend) &&
                    bool(Left.Draw.Primitives) == bool(Right.Draw.Primitives), "detached conversion preserves material path");
                if (Left.Resource.TerrainBlend) Require(*Left.Resource.TerrainBlend->MaterialField == *Right.Resource.TerrainBlend->MaterialField,
                    "detached conversion preserves exact discrete material field");
            }
            Require(!Detached.StagePreparedVisualTiles({}, Changes, Limit, 0, PreparationBudget, *Permit),
                "detached hierarchy result is admitted once");
            Permit->reset();
            const auto Before = Detached.Capture();
            auto Rollback = Detached.ReserveVisualTiles({}, Changes, Limit, 0, PreparationBudget);
            Require(Rollback && *Rollback && (*Rollback)->Prepare({}) == EditStatus::Committed, "detached rollback fixture");
            { auto Token = Detached.StagePreparedVisualTiles({}, Changes, Limit, 0, PreparationBudget, *Rollback); Require(bool(Token), "prepared rollback staged"); }
            Require(Detached.Capture() == Before, "discarded detached candidate preserves exact prior atomic cohort");
        }
        RenderStage Stage({103,1});
        Require(!Stage.ReserveVisualTiles({}, Changes, 0, 0, 1), "tiny transient reservation denies before dispatch");
        auto Canceled = Stage.ReserveVisualTiles({}, Changes, Limit, 0, PreparationBudget);
        Require(Canceled && *Canceled, "queued cancel fixture");
        std::stop_source Stop; Stop.request_stop();
        Require((*Canceled)->Prepare(Stop.get_token()) == EditStatus::Canceled && !Stage.Capture() &&
            !Stage.StagePreparedVisualTiles({}, Changes, Limit, 0, PreparationBudget, *Canceled),
            "canceled detached hierarchy cannot publish partial output");
        Require(!Stage.ReserveVisualTiles({}, Changes, Limit, 0, PreparationBudget), "canceled permit remains owned until actual drain");
        Canceled->reset();
        auto Stale = Stage.ReserveVisualTiles({}, Changes, Limit, 0, PreparationBudget);
        Require(Stale && *Stale && (*Stale)->Prepare({}) == EditStatus::Committed, "stale current fixture");
        Stage.StageVisualTiles({}, Changes, Limit, 0, PreparationBudget).value()->Install(1);
        const auto Current = Stage.Capture();
        Require(!Stage.StagePreparedVisualTiles({}, Changes, Limit, 0, PreparationBudget, *Stale) && Stage.Capture() == Current,
            "changed old publication denies completed hierarchy result without replacing newer coverage");
        Require(!RenderStage::GetVisualPreparationInfo(*Stale).CapturedCurrent, "old snapshot retention is distinct from current stage ownership");
        Stale->reset();
        auto Dead = std::make_unique<RenderStage>(ObjectId{104,1});
        auto Orphan = Dead->ReserveVisualTiles({}, Changes, Limit, 0, PreparationBudget); Require(Orphan && *Orphan, "dead owner fixture");
        Dead.reset(); Require((*Orphan)->Prepare({}) == EditStatus::Canceled, "retired owner cancels work without dereferencing live state");
        Orphan->reset();
        RenderStage Mode({105,1});
        auto ModeChanged = Mode.ReserveVisualTiles({}, Changes, Limit, 0, PreparationBudget);
        Require(ModeChanged && *ModeChanged && Mode.SetModeIfEmpty(TerrainMaterialRenderMode::PrimitivePbr) &&
            (*ModeChanged)->Prepare({}) == EditStatus::Committed &&
            !Mode.StagePreparedVisualTiles({}, Changes, Limit, 0, PreparationBudget, *ModeChanged),
            "mode generation change rejects stale immutable conversion even on empty owner");
        ModeChanged->reset();
        auto Invalid = std::make_shared<PackedVisualMesh>(*Cold); Invalid->Bytes.clear();
        const std::array Bad{Changes[0], VisualTilePublicationCandidate{{2,0,0,0}, {}, Invalid}};
        auto Failed = Stage.ReserveVisualTiles({}, Bad, Limit, 0, PreparationBudget);
        Require(Failed && *Failed && (*Failed)->Prepare({}) != EditStatus::Committed &&
            !Stage.StagePreparedVisualTiles({}, Bad, Limit, 0, PreparationBudget, *Failed) && Stage.Capture() == Current,
            "late decode failure discards entire private converted prefix with no visible partial install");
        Failed->reset();
        std::vector<std::unique_ptr<RenderStage>> Owners;
        std::vector<std::shared_ptr<PublicationPreparation>> Held;
        for (unsigned I = 0; I < 4; ++I) {
            Owners.push_back(std::make_unique<RenderStage>(ObjectId{110+I,1}));
            auto P = Owners.back()->ReserveVisualTiles({}, Changes, Limit, 0, PreparationBudget);
            Require(P && *P, "bounded global visual conversion permit"); Held.push_back(*P);
        }
        RenderStage Fifth({120,1});
        const auto CountBusy=Fifth.ReserveVisualTiles({}, Changes, Limit, 0, PreparationBudget);
        Require(!CountBusy&&CountBusy.error()==EditStatus::Unavailable, "global detached conversion count is temporary unavailability before worker dispatch");
        std::atomic<bool> Release{};
        std::jthread PendingWorker([Keep = Held.front(), &Release] {
            ExecutionDomainScope Domain(ExecutionDomain::Worker);
            const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (!Release.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < Deadline) std::this_thread::yield();
            std::stop_source Stop; Stop.request_stop(); static_cast<void>(Keep->Prepare(Stop.get_token()));
        });
        Held.front().reset();
        const auto BeforeDrain = Fifth.ReserveVisualTiles({}, Changes, Limit, 0, PreparationBudget);
        Release.store(true, std::memory_order_release); PendingWorker.join();
        Require(!BeforeDrain&&BeforeDrain.error()==EditStatus::Unavailable&&bool(Fifth.ReserveVisualTiles({}, Changes, Limit, 0, PreparationBudget)),
            "Main abandonment keeps reservation until final queued worker ownership actually drains");
        Held.clear();
        Require(bool(Fifth.ReserveVisualTiles({}, Changes, Limit, 0, PreparationBudget)), "abandoned permits return process-local count and byte reservations");
    }

    void TestDetachedSnapshotRetention() {
        constexpr auto Limit=RenderStage::MaximumBytes;
        constexpr std::size_t PreparationBudget=4*1024*1024;
        const auto Cold=PackVisualMesh(*MakeTriangle({Copper,Slate,Copper}),MaximumPackedVisualMeshBytes).value();
        std::vector<VisualTilePublicationCandidate> Many;
        for(std::int64_t X=0;X<384;++X)Many.push_back({{X,0,0,0},{},Cold});
        const std::array Sparse{Many.front()};
        RenderStage Stage({140,1});
        auto Seed=Stage.StageVisualTiles({},Many,Limit,0,PreparationBudget);
        Require(bool(Seed),"large old snapshot fixture stages");(*Seed)->Install(1);
        auto Before=Stage.Capture();const auto OldPayload=Before->AdmissionBytes+Before->VisualVariantBytes;
        const auto DrawBytes=Before->Draws->capacity()*sizeof(RenderObjectCreate);
        auto Permit=Stage.ReserveVisualTiles({},Sparse,Limit,0,PreparationBudget);
        Require(Permit&&*Permit,"sparse replacement reserves large old snapshot");
        const auto Info=RenderStage::GetVisualPreparationInfo(*Permit);
        const auto MinimumOldMetadata=sizeof(RenderState)+sizeof(RenderTerrainDraws)+DrawBytes+
            Before->VisualTiles.size()*(sizeof(VisualTileKey)+3*sizeof(void*));
        Require(Info.RetainedOldRenderBytes==OldPayload&&Info.OldSnapshotMetadataBytes>=MinimumOldMetadata&&
            Info.OldSnapshotMetadataBytes>64*Info.RetainedInputBytes&&
            Info.ReservedPreparationBytes==OldPayload+Info.OldSnapshotMetadataBytes+PreparationBudget+(Limit-OldPayload),
            "captured large old map/draw metadata has its own reservation without changing payload headroom");
        Require((*Permit)->Prepare({})==EditStatus::Committed&&RenderStage::GetVisualPreparationInfo(*Permit).PeakPreparationBytes<=Info.ReservedPreparationBytes,
            "sparse conversion peak includes captured old metadata within reserved envelope");
        const auto Old=std::weak_ptr<const RenderState>(Before);Before.reset();
        auto Newer=Stage.StageVisualTiles({},Sparse,Limit,0,PreparationBudget);Require(bool(Newer),"newer current snapshot fixture");(*Newer)->Install(2);
        const auto Retired=RenderStage::GetVisualPreparationInfo(*Permit);
        Require(!Old.expired()&&!Retired.CapturedCurrent&&Retired.OldSnapshotMetadataBytes==Info.OldSnapshotMetadataBytes&&
            !Stage.StagePreparedVisualTiles({},Sparse,Limit,0,PreparationBudget,*Permit),"retired old snapshot retains its explicit metadata charge and rejects stale install");
        Permit->reset();Require(Old.expired(),"old snapshot and metadata release when preparation ownership drains");

        std::vector<std::unique_ptr<RenderStage>> Owners;
        std::vector<std::unique_ptr<StagedPublication>> Tokens;
        for(unsigned I=0;I<4;++I){
            Owners.push_back(std::make_unique<RenderStage>(ObjectId{150+I,1}));
            auto P=Owners.back()->ReserveVisualTiles({},Sparse,Limit,0,PreparationBudget);
            Require(P&&*P&&(*P)->Prepare({})==EditStatus::Committed,"uninstalled token lease fixture prepares");
            auto Token=Owners.back()->StagePreparedVisualTiles({},Sparse,Limit,0,PreparationBudget,*P);
            Require(bool(Token),"uninstalled detached token stages");Tokens.push_back(std::move(*Token));P->reset();
        }
        RenderStage Fifth({160,1});
        Require(!Fifth.ReserveVisualTiles({},Sparse,Limit,0,PreparationBudget),"dropping preparations cannot release permits still owned by uninstalled output tokens");
        Tokens[0]->Install(1);
        Require(Owners[0]->Capture()&&bool(Fifth.ReserveVisualTiles({},Sparse,Limit,0,PreparationBudget)),"successful install transfers output to resident ownership and releases token permit");
        Tokens[1].reset();
        Require(!Owners[1]->Capture()&&bool(Fifth.ReserveVisualTiles({},Sparse,Limit,0,PreparationBudget)),"discard frees uninstalled output before its permit becomes reusable");
        Tokens.clear();
    }

    void TestTerrainMaterialBindings(AssetService &Assets) {
        auto World = std::make_shared<DataModel>();
        const auto Space = std::dynamic_pointer_cast<Workspace>(World->GetService("Workspace"));
        Require(static_cast<bool>(Space), "workspace material fixture");
        const auto Set = [&](WireValue Value) {
            Require(Space->ApplyAttributeMutation(TerrainMaterialBindingsAttribute, std::move(Value)) ==
                MutationStatus::Success, "terrain binding attribute mutation");
            return ResolveTerrainMaterialBindings(*Space, Assets);
        };
        Require(!ResolveTerrainMaterialBindings(*Space, Assets).value() && !Set(std::string{}).value() &&
            !Set(std::string(" [] \n")).value(), "absent or empty terrain bindings select built-in tint");

        const auto Record = [](MaterialId Id, AssetId Asset) {
            return R"({"Id":)" + std::to_string(Id) + R"(,"Asset":")" + Asset.ToString() + R"("})";
        };
        constexpr auto MaximumId = std::numeric_limits<MaterialId>::max();
        const auto Valid = Set("[" + Record(MaximumId, SlateAsset) + "," + Record(1, CopperAsset) + "]");
        Require(Valid && *Valid && (*Valid)->Find(MaximumId) && (*Valid)->Find(1), "parse full-range stable field ID");
        Require(!(*Valid)->HasTexturedBindings(), "legacy binding remains tint-only");
        const auto Textured = Set("[{\"Id\":1,\"Asset\":\"" + SlateAsset.ToString() + "\",\"TextureScale\":0.5}]");
        Require(Textured && *Textured && (*Textured)->HasTexturedBindings(), "explicit world-space texture opt-in");
        const auto &Mapped = (*Textured)->GetMaterial((*Textured)->Find(1));
        Require(Mapped.WorldTextureScale == 0.5f && Mapped.BaseColorTexture &&
            Mapped.ShadingModel == RenderShadingModel::MetallicRoughness, "texture identity, scale and PBR snapshot retained");
        for (const auto Scale : {"-1", "16.01", "\"small\""})
            Require(Set("[{\"Id\":1,\"Asset\":\"" + SlateAsset.ToString() + "\",\"TextureScale\":" + Scale + "}]").error() ==
                EditStatus::InvalidInput, "texture scale is bounded and typed");
        const auto SlateTint = (*Valid)->GetTint((*Valid)->Find(MaximumId));
        Require(!Set(std::string("[]")).value() && (*Valid)->GetTint((*Valid)->Find(MaximumId)) == SlateTint,
            "resolved startup palette is immutable after attribute mutation");

        const auto WithAsset = [&](std::string_view Prefix, std::string_view Suffix = "\"}]") {
            return std::string(Prefix) + SlateAsset.ToString() + std::string(Suffix);
        };
        const std::array Malformed{
            std::string("null"), std::string("{}"), std::string("["),
            std::string(R"([{"Id":1,"Asset":null}])"),
            WithAsset(R"([{"Id":0,"Asset":")"), WithAsset(R"([{"Id":-1,"Asset":")"),
            WithAsset(R"([{"Id":4294967296,"Asset":")"), WithAsset(R"([{"Id":1.0,"Asset":")"),
            WithAsset(R"([{"Id":1,"Asset":"asset://)"),
            WithAsset(R"([{"Id":1,"Asset":")", R"(","Color":"red"}])"),
            "[" + Record(1, SlateAsset) + "," + Record(1, CopperAsset) + "]",
        };
        Require(Set(false).error() == EditStatus::InvalidInput, "non-string terrain attribute is rejected");
        for (const auto &Value : Malformed)
            Require(Set(Value).error() == EditStatus::InvalidInput, "malformed or duplicate binding is rejected");
        Require(Set("[" + Record(1, AssetId{999, 1}) + "]").error() == EditStatus::Unavailable &&
            Set("[" + Record(1, AssetId{23, 1}) + "]").error() == EditStatus::InvalidInput &&
            Set("[" + Record(1, TranslucentAsset) + "]").error() == EditStatus::InvalidInput,
            "unavailable asset, wrong kind, and translucent project material are rejected");

        std::string ShortIds = "[";
        for (MaterialId Id = 1; Id <= TerrainMaterialPalette::MaximumBindings; ++Id) {
            if (Id != 1) ShortIds += ',';
            ShortIds += Record(Id, SlateAsset);
        }
        Require(Set(ShortIds + "]").value()->Find(64) &&
            Set(ShortIds + "," + Record(65, SlateAsset) + "]").error() == EditStatus::LimitExceeded,
            "64 compact small IDs fit the attribute and a 65th exceeds the palette count");

        std::string LongIds = "[";
        for (MaterialId Offset = 0; Offset < 60; ++Offset) {
            if (Offset != 0) LongIds += ',';
            LongIds += Record(MaximumId - Offset, SlateAsset);
        }
        Require(ValidateAttributeValue(WireValue{LongIds + "]"}) == 4049 && Set(LongIds + "]").value()->Find(MaximumId),
            "60 full-width IDs fit the encoded 4096 byte attribute");
        bool WireRejected = false;
        try {
            static_cast<void>(ValidateAttributeValue(WireValue{LongIds + "," + Record(MaximumId - 60, SlateAsset) + "]"}));
        } catch (const std::invalid_argument &) {
            WireRejected = true;
        }
        Require(WireRejected, "61 full-width IDs exceed the attribute wire limit");
    }

    void TestOwnedProjection() {
        ObjectId Owner{29, 4};
        RenderStage Stage(Owner);
        constexpr std::array<std::uint8_t, 4> White{255, 255, 255, 255};
        Require(RenderVertex{}.Tint == White && Vertex{}.Tint == White, "ordinary mesh vertices default to neutral tint");
        const std::array Initial{
            ChunkPublicationCandidate{{-1, 0, 0}, MakeTriangle({1, 2, 900}), {}, true},
            ChunkPublicationCandidate{{0, 0, 0}, MakeTriangle({2, 2, 2}), {}, true},
        };
        auto Prepared = Stage.Stage({}, Initial).value();
        Require(!Stage.Capture(), "staging does not publish draws");
        Require(Stage.Stage({}, Initial).error() == EditStatus::Unavailable, "only one render stage can be outstanding");
        Prepared->Install(1);
        const auto First = Stage.Capture();
        Prepared->Install(1);
        Require(Stage.Capture() == First, "install is idempotent");
        Require(First && First->Draws->size() == 2, "materialized chunk draw list");
        const auto &Mixed = First->Chunks.at({-1, 0, 0});
        const auto &Vertices = *Mixed.Resource.Vertices;
        Require(!Mixed.Draw.Primitives && Mixed.Draw.Material.BaseColorFactor == glm::vec4(1.f) &&
            ExpandedIndices(Mixed.Resource) == Initial.front().Visual->Indices &&
            Vertices[0].Tint == std::array<std::uint8_t, 4>{61, 94, 41, 255} &&
            Vertices[1].Tint == std::array<std::uint8_t, 4>{97, 94, 84, 255} &&
            Vertices[2].Tint == std::array<std::uint8_t, 4>{107, 99, 82, 255},
            "one opaque draw interpolates three vertex swatches including unmapped material fallback");

        auto Full = NewPublication(1, 0);
        AppendTerrainRenderState(Full, {}, First);
        auto Scene = Full.MeshCreates.front();
        Scene.Mesh.Domain = RenderMeshDomain::Scene;
        Full.MeshCreates.push_back(Scene);
        RenderProjection Projection;
        Require(Projection.Apply(Full).MeshesCreated == 3 && Projection.GetObjects().empty() &&
            Projection.GetTerrainDraws().size() == 2, "terrain meshes are domain-separated and share one semantic owner");
        Require(Projection.GetTerrainDraws().front().Item.Object == Owner &&
            Projection.GetTerrainDraws().front().Item.ModelMatrix[3].x == -32.0f, "negative chunk transform");

        auto Invalid = NewPublication(2, 1);
        Invalid.MeshRemoves.push_back({Full.MeshCreates.front().Mesh});
        try {
            static_cast<void>(Projection.Apply(Invalid));
            throw std::logic_error("bound terrain removal unexpectedly accepted");
        } catch (const std::invalid_argument &) {
            Require(Projection.GetLastPublicationId() == 1 && Projection.GetTerrainDraws().size() == 2,
                "bad terrain list preserves projection");
        }

        const std::array Replacements{
            ChunkPublicationCandidate{{-1, 0, 0}, MakeTriangle({5, 5, 5}), {}, false},
            ChunkPublicationCandidate{{0, 0, 0}, nullptr, {}, true},
        };
        Stage.Stage({}, Replacements).value()->Install(2);
        auto Incremental = NewPublication(2, 1);
        AppendTerrainRenderState(Incremental, First, Stage.Capture());
        const auto Changes = Projection.Apply(Incremental);
        Require(Changes.MeshesCreated == 1 && Changes.MeshesRemoved == 2 && Projection.GetTerrainDraws().size() == 1,
            "incremental terrain replace and remove");
        Require(Projection.GetMeshBounds(Scene.Mesh) && First->Draws->size() == 2, "scene identities and prior state survive");
        auto NoChange = NewPublication(3, 2);
        AppendTerrainRenderState(NoChange, Stage.Capture(), Stage.Capture());
        Require(!NoChange.TerrainDraws && NoChange.MeshCreates.empty(), "unchanged cursor emits no terrain work");

        std::unique_ptr<StagedPublication> Late;
        {
            RenderStage Closing(Owner);
            Late = Closing.Stage({}, Initial).value();
        }
        Late->Install(3);
        Require(!Late->IsInstalled(), "late token cannot publish after its render owner closes");
    }

    void TestTerrainMaterials(AssetService &Assets, const std::shared_ptr<const TerrainMaterialPalette> &Palette) {
        const auto SlateSlot = Palette->Find(Slate);
        Require(SlateSlot && Palette->Find(Copper) && !Palette->Find(7), "palette maps sparse stable IDs");
        const auto Existing = Assets.ResolveMaterial(AssetReference::FromAssetId(SlateAsset).Value);
        Require(Existing && Existing->RenderState.BaseColorTexture &&
            Palette->GetMaterial(SlateSlot).Revision == Existing->RenderState.Revision &&
            Palette->GetMaterial(SlateSlot).BaseColorFactor == Existing->RenderState.BaseColorFactor &&
            Palette->GetMaterial(SlateSlot).Metallic == Existing->RenderState.Metallic &&
            Palette->GetMaterial(SlateSlot).Roughness == Existing->RenderState.Roughness &&
            !Palette->GetMaterial(SlateSlot).BaseColorTexture, "opaque project factors are bound independently of texture residency");

        const std::array Invalid{TerrainMaterialBinding{0, SlateAsset}};
        const std::array Missing{TerrainMaterialBinding{Slate, AssetId{999, 1}}};
        const std::array Duplicate{TerrainMaterialBinding{Slate, SlateAsset}, TerrainMaterialBinding{Slate, CopperAsset}};
        const std::array Translucent{TerrainMaterialBinding{Slate, TranslucentAsset}};
        const std::array<TerrainMaterialBinding, TerrainMaterialPalette::MaximumBindings + 1> Overflow{};
        Require(!TerrainMaterialPalette::Resolve(Assets, {}).value() &&
            TerrainMaterialPalette::Resolve(Assets, Invalid).error() == EditStatus::InvalidInput &&
            TerrainMaterialPalette::Resolve(Assets, Missing).error() == EditStatus::Unavailable &&
            TerrainMaterialPalette::Resolve(Assets, Duplicate).error() == EditStatus::InvalidInput &&
            TerrainMaterialPalette::Resolve(Assets, Translucent).error() == EditStatus::InvalidInput &&
            TerrainMaterialPalette::Resolve(Assets, Overflow).error() == EditStatus::LimitExceeded,
            "bounded palette admission rejects unsupported and unresolved factors");

        auto Mixed = std::make_shared<SurfaceMesh>(*MakeTriangle({Slate, Slate, Slate}));
        auto Other = Mixed->Vertices[1];
        Other.Material = Copper;
        Other.Position.X += 1.f;
        Mixed->Vertices.push_back(Other);
        Mixed->Indices.insert(Mixed->Indices.end(), {2, 1, 3});
        const std::array Candidates{
            ChunkPublicationCandidate{{-1, 0, 0}, Mixed, {}, true},
            ChunkPublicationCandidate{{0, 0, 0}, MakeTriangle({Copper, Copper, Copper}), {}, true},
        };
        RenderStage TintStage({29, 4}, Palette);
        TintStage.Stage({}, Candidates).value()->Install(1);
        const auto &Tint = TintStage.Capture()->Chunks.at({-1, 0, 0});
        Require(!Tint.Draw.Primitives && ExpandedIndices(Tint.Resource) == Mixed->Indices &&
            Tint.Resource.Vertices->size() == Mixed->Vertices.size() &&
            Tint.Resource.Vertices->at(1).Tint == Palette->GetTint(SlateSlot) &&
            Tint.Resource.Vertices->at(3).Tint == Palette->GetTint(Palette->Find(Copper)),
            "project tint mode blends original vertices with the default draw shape");

        RenderStage Stage({29, 4}, Palette, TerrainMaterialRenderMode::PrimitivePbr);
        Stage.Stage({}, Candidates).value()->Install(1);
        const auto Ready = Stage.Capture();
        const auto &First = Ready->Chunks.at({-1, 0, 0});
        const auto Indices = ExpandedIndices(First.Resource);
        const auto &Vertices = *First.Resource.Vertices;
        const auto &Materials = *First.Draw.Primitives;
        const auto &Second = Ready->Chunks.at({0, 0, 0});
        constexpr std::array<std::uint8_t, 4> White{255, 255, 255, 255};
        Require(Indices == std::vector<std::uint32_t>{2, 1, 3, 0, 4, 5} && Vertices.size() == 6 &&
            Vertices[4].Position == Vertices[1].Position && Vertices[4].Normal == Vertices[1].Normal &&
            Vertices[5].Position == Vertices[2].Position && Vertices[5].Normal == Vertices[2].Normal &&
            Vertices[1].Tint == Palette->GetTint(SlateSlot) && Vertices[4].Tint == White &&
            Materials.size() == 2 && Materials[0].FirstIndex == 0 && Materials[0].IndexCount == 3 &&
            Materials[1].FirstIndex == 3 && Materials[1].IndexCount == 3 &&
            Materials[1].Material == Palette->GetMaterial(SlateSlot) &&
            !Second.Draw.Primitives && Second.Draw.Material == Palette->GetMaterial(Palette->Find(Copper)) &&
            Second.Resource.Vertices->front().Tint == White,
            "material ranges preserve exact geometry and single-range mapped chunks");
        auto Publication = NewPublication(1, 0);
        AppendTerrainRenderState(Publication, {}, Ready);
        RenderProjection Projection;
        Require(First.Resource.Indices16 && !First.Resource.Indices && First.Resource.GetIndexCount() == 6 &&
            First.Resource.GetIndexBytes() == 6 * sizeof(std::uint16_t) &&
            Second.Resource.Indices16 && !Second.Resource.Indices && Second.Resource.GetIndexCount() == 3 &&
            Second.Resource.GetIndexBytes() == 3 * sizeof(std::uint16_t),
            "PBR range rebasing preserves compact index payloads and exact byte counts");
        Require(Projection.Apply(Publication).VertexUploadBytes == 9 * sizeof(RenderVertex) + 9 * sizeof(std::uint16_t) &&
            Projection.GetTerrainDraws().size() == 2 &&
            Projection.GetTerrainDraws().front().Primitives->size() == 2 && Ready->AdmissionBytes == Ready->Bytes,
            "public projection receives bounded geometry and PBR ranges");

        constexpr std::size_t Floor = 31u * 1024 * 1024;
        auto Reserve = Candidates;
        Reserve[0].RenderBytesFloor = Floor;
        Reserve[1].RenderBytesFloor = Floor;
        Require(Stage.Stage({}, Reserve).error() == EditStatus::RenderBytesExceeded && Stage.Capture() == Ready,
            "admission floor failure preserves the installed state");
        Reserve[1].RenderBytesFloor = 0;
        Stage.Stage({}, Reserve).value()->Install(2);
        Require(Stage.Capture()->Bytes == Ready->Bytes &&
            Stage.Capture()->AdmissionBytes == Floor + Second.Bytes, "reserved bytes are separate from actual bytes");
        Stage.Stage({}, Candidates).value()->Install(3);
        Require(Stage.Capture()->AdmissionBytes == Ready->Bytes, "replacement retires the reserved budget");

        const auto BeforePaint = Stage.Capture();
        auto PaintBase = NewPublication(2, 0);
        AppendTerrainRenderState(PaintBase, {}, BeforePaint);
        static_cast<void>(Projection.Apply(PaintBase));
        const std::array Paint{ChunkPublicationCandidate{{0, 0, 0}, MakeTriangle({Slate, Slate, Slate}), {}, false}};
        Stage.Stage({}, Paint).value()->Install(4);
        auto PaintPublication = NewPublication(3, 2);
        AppendTerrainRenderState(PaintPublication, BeforePaint, Stage.Capture());
        const auto PaintChanges = Projection.Apply(PaintPublication);
        Require(PaintChanges.MeshesCreated == 1 && PaintChanges.MeshesRemoved == 1 &&
            Stage.Capture()->Chunks.at({-1, 0, 0}).Resource.Mesh == BeforePaint->Chunks.at({-1, 0, 0}).Resource.Mesh &&
            Stage.Capture()->Chunks.at({0, 0, 0}).Draw.Material == Palette->GetMaterial(SlateSlot),
            "paint publishes one chunk with its current factor assignment");
    }

    void TestMixedTerrainTextureBindings(AssetService &Assets) {
        const std::array Bindings{TerrainMaterialBinding{Slate, SlateAsset, 0.5f},
            TerrainMaterialBinding{Copper, CopperAsset}};
        const auto Palette = TerrainMaterialPalette::Resolve(Assets, Bindings).value();
        auto Mixed = std::make_shared<SurfaceMesh>(*MakeTriangle({Copper, Copper, Copper}));
        const auto Textured = MakeTriangle({Slate, Slate, Slate});
        Mixed->Vertices.insert(Mixed->Vertices.end(), Textured->Vertices.begin(), Textured->Vertices.end());
        for (const auto Index : Textured->Indices) Mixed->Indices.push_back(Index + 3);
        const std::array Candidates{
            ChunkPublicationCandidate{{0, 0, 0}, MakeTriangle({Copper, Copper, Copper}), {}, true},
            ChunkPublicationCandidate{{1, 0, 0}, Mixed, {}, true}};
        RenderStage TintStage({29, 4}, Palette);
        TintStage.Stage({}, Candidates).value()->Install(1);
        RenderStage Stage({29, 4}, Palette, TerrainMaterialRenderMode::PrimitivePbr);
        Stage.Stage({}, Candidates).value()->Install(1);
        const auto &Tint = TintStage.Capture()->Chunks.at({0, 0, 0});
        const auto &Plain = Stage.Capture()->Chunks.at({0, 0, 0});
        const auto &Ranges = Stage.Capture()->Chunks.at({1, 0, 0});
        Require(!Plain.Draw.Primitives && Plain.Draw.Material.Roughness == 0.92f &&
            Plain.Draw.Material.Metallic == 0.f && Plain.Draw.Material.EmissiveFactor == glm::vec3(0.f) &&
            Plain.Resource.Vertices->front().Tint == Tint.Resource.Vertices->front().Tint &&
            Ranges.Draw.Primitives && Ranges.Draw.Primitives->size() == 2 &&
            Ranges.Draw.Primitives->at(0).Material == Ranges.Draw.Material &&
            Ranges.Draw.Primitives->at(1).Material.WorldTextureScale == 0.5f &&
            Ranges.Resource.Vertices->at(0).Tint == Palette->GetTint(Palette->Find(Copper)) &&
            Ranges.Resource.Vertices->at(3).Tint == std::array<std::uint8_t, 4>{255, 255, 255, 255},
            "mixed texture palettes preserve omitted-scale tint in pure and shared chunks");
    }

    void TestDetachedPreviewMaterials(AssetService &Assets) {
        Field Storage;
        const SphereBrush Fill{{8.13, 7.21, 9.37}, 3.21, BrushMode::Add, Slate};
        const auto Bounds = GetBrushBounds(Storage.GetGrid(), Fill).value();
        const auto Keys = GetRegionChunks(Bounds, 1).value();
        auto Edit = Field::Prepare(Storage.Capture(Keys).value(), Fill).value();
        Require(bool(Storage.Commit(std::move(Edit))), "seed detached material preview field");
        const auto Revision = Storage.GetRevision();
        const auto SampleBefore = Storage.Read({8, 7, 9}).value();
        constexpr ObjectId Owner{73, 1};
        auto DefaultPreview = TerrainRenderPreview::Prepare(Storage).value();
        const auto Default = std::move(DefaultPreview).Bind(Owner);
        auto ExplicitPreview = TerrainRenderPreview::Prepare(Storage, {}).value();
        const auto ExplicitDefault = std::move(ExplicitPreview).Bind(Owner);
        Require(Default && !Default->Chunks.empty() && Default->Chunks.size() == ExplicitDefault->Chunks.size() &&
            Default->Bytes == ExplicitDefault->Bytes && Default->AdmissionBytes == ExplicitDefault->AdmissionBytes,
            "omitted and null preview palettes preserve exact default tint payload and admission bytes");
        for (const auto &[Key, Chunk] : Default->Chunks) {
            const auto &Other = ExplicitDefault->Chunks.at(Key);
            Require(Chunk.Draw.Material == Other.Draw.Material && !Chunk.Draw.Primitives && !Other.Draw.Primitives &&
                Chunk.Resource.Vertices->size() == Other.Resource.Vertices->size() &&
                std::equal(Chunk.Resource.Vertices->begin(), Chunk.Resource.Vertices->end(), Other.Resource.Vertices->begin(),
                    [](const RenderVertex &A, const RenderVertex &B) {
                        return A.Position == B.Position && A.Normal == B.Normal && A.Tangent == B.Tangent &&
                            A.TextureCoordinate == B.TextureCoordinate && A.Tint == B.Tint;
                    }) && Chunk.Resource.GetIndexCount() == Other.Resource.GetIndexCount(),
                "default detached preview retains every tint vertex and index count");
            for (std::size_t Index = 0; Index < Chunk.Resource.GetIndexCount(); ++Index)
                Require(Chunk.Resource.GetIndex(Index) == Other.Resource.GetIndex(Index),
                    "default detached preview retains exact triangle order");
        }

        const std::array TintBindings{TerrainMaterialBinding{Slate, SlateAsset}};
        const auto TintPalette = TerrainMaterialPalette::Resolve(Assets, TintBindings).value();
        auto TintPreview = TerrainRenderPreview::Prepare(Storage, TintPalette).value();
        const auto Tint = std::move(TintPreview).Bind(Owner);
        for (const auto &[Key, Chunk] : Tint->Chunks) {
            static_cast<void>(Key);
            Require(!Chunk.Draw.Primitives && Chunk.Draw.Material.WorldTextureScale == 0.f &&
                !Chunk.Draw.Material.BaseColorTexture &&
                std::ranges::all_of(*Chunk.Resource.Vertices, [&](const auto &Vertex) {
                    return Vertex.Tint == TintPalette->GetTint(TintPalette->Find(Slate));
                }), "zero-scale preview bindings remain project tint without texture dependencies");
        }

        const std::array Bindings{TerrainMaterialBinding{Slate, SlateAsset, 0.5f}};
        auto Palette = TerrainMaterialPalette::Resolve(Assets, Bindings).value();
        auto Preview = TerrainRenderPreview::Prepare(Storage, Palette).value();
        const auto Textured = std::move(Preview).Bind(Owner);
        Palette.reset();
        const auto Image = Assets.ResolveImage(AssetReference::FromAssetId(AssetId{23, 1}).Value).value();
        Require(Textured && Textured->Bytes <= RenderStage::MaximumBytes &&
            Textured->AdmissionBytes <= RenderStage::MaximumBytes && Textured->Chunks.size() == Default->Chunks.size(),
            "textured detached preview retains the existing render budget and complete cohort");
        for (const auto &[Key, Chunk] : Textured->Chunks) {
            Require(Chunk.Draw.Item.Object == Owner && !Chunk.Resource.TerrainBlend &&
                Chunk.Draw.Material.WorldTextureScale == 0.5f && Chunk.Draw.Material.BaseColorTexture == Image.Texture &&
                Chunk.Resource.GetIndexCount() == Default->Chunks.at(Key).Resource.GetIndexCount(),
                "bound detached scalar preview retains opaque PBR texture identity and exact surface triangles");
        }
        auto Publication = NewPublication(1, 0);
        AppendTerrainRenderState(Publication, {}, Textured);
        RenderProjection Projection;
        bool Denied = false;
        try { static_cast<void>(Projection.Apply(Publication)); } catch (const std::invalid_argument &) { Denied = true; }
        Require(Denied && Projection.GetLastPublicationId() == 0,
            "textured detached preview cannot publish before its texture resource");
        Publication.TextureCreates.push_back({Image.Texture, Image.ContentRevision, Image.Width, Image.Height,
            RenderTextureFormat::Rgba8Unorm, ProbePixels()});
        static_cast<void>(Projection.Apply(Publication));
        Require(Projection.GetTerrainDraws().size() == Textured->Draws->size(),
            "detached textured preview projects the complete bound draw cohort");
        auto Removal = NewPublication(2, 1);
        Removal.TextureRemoves.push_back({Image.Texture});
        Denied = false;
        try { static_cast<void>(Projection.Apply(Removal)); } catch (const std::invalid_argument &) { Denied = true; }
        Require(Denied && Projection.GetLastPublicationId() == 1,
            "preview texture resource remains retained while its terrain draws are live");
        auto Clear = NewPublication(2, 1);
        AppendTerrainRenderState(Clear, Textured, {});
        Clear.TextureRemoves.push_back({Image.Texture});
        static_cast<void>(Projection.Apply(Clear));
        Require(Projection.GetTerrainDraws().empty() && Projection.GetMeshCount() == 0 &&
            Storage.GetRevision() == Revision && Storage.Read({8, 7, 9}).value() == SampleBefore,
            "retiring detached preview releases its resources without changing authored terrain");
        Field Empty;
        auto EmptyPreview = TerrainRenderPreview::Prepare(Empty, TintPalette).value();
        Require(!std::move(EmptyPreview).Bind(Owner), "empty palette preview allocates no terrain draw resources");
    }

    std::unique_ptr<Field> MakeMixedPreviewField() {
        auto Storage = std::make_unique<Field>();
        const SampleBox Bounds{{2, 2, 2}, {15, 15, 15}};
        std::vector<SampleWrite> Writes;
        for (std::int64_t Z = 2; Z < 15; ++Z) for (std::int64_t Y = 2; Y < 15; ++Y)
            for (std::int64_t X = 2; X < 15; ++X) {
                const auto Distance = std::sqrt(std::pow(X - 8.13, 2) + std::pow(Y - 7.21, 2) + std::pow(Z - 9.37, 2)) - 3.21;
                auto Density = static_cast<std::int16_t>(std::clamp(std::llround(Distance * 1500), -32767LL, 32767LL));
                if (!Density) Density = Distance < 0 ? -1 : 1;
                Writes.push_back({{X, Y, Z}, {Density, Density < 0 ? (X < 8 ? Slate : Copper) : 0}});
            }
        auto Edit = Field::Prepare(Storage->Capture(GetRegionChunks(Bounds, 1).value()).value(), Writes).value();
        Require(bool(Storage->Commit(std::move(Edit))), "seed mixed-ID preview field");
        return Storage;
    }

    void TestBlendedDetachedPreview(AssetService &Assets) {
        const std::array Bindings{TerrainMaterialBinding{Slate, SlateAsset, 0.5f}, TerrainMaterialBinding{Copper, CopperAsset, 0.25f}};
        const auto Palette = TerrainMaterialPalette::Resolve(Assets, Bindings).value();
        const auto Storage = MakeMixedPreviewField();
        const auto Revision = Storage->GetRevision();
        constexpr ObjectId Owner{74, 1};
        auto OrdinaryPreview = TerrainRenderPreview::Prepare(*Storage, Palette).value();
        const auto Ordinary = std::move(OrdinaryPreview).Bind(Owner);
        auto ExplicitPreview = TerrainRenderPreview::Prepare(*Storage, Palette, false).value();
        const auto Explicit = std::move(ExplicitPreview).Bind(Owner);
        Require(Ordinary->Bytes == Explicit->Bytes && Ordinary->AdmissionBytes == Explicit->AdmissionBytes &&
            Ordinary->Chunks.size() == Explicit->Chunks.size(), "omitted material capture retains exact primitive-PBR admission");
        for (const auto &[Key, Chunk] : Ordinary->Chunks) {
            const auto &Other = Explicit->Chunks.at(Key);
            Require(!Chunk.Resource.TerrainBlend && !Other.Resource.TerrainBlend &&
                Chunk.Draw.Material == Other.Draw.Material && Chunk.Resource.Vertices->size() == Other.Resource.Vertices->size() &&
                Chunk.Resource.GetIndexCount() == Other.Resource.GetIndexCount(), "false blending retains scalar primitive-PBR defaults");
            for (std::size_t I = 0; I < Chunk.Resource.GetIndexCount(); ++I)
                Require(Chunk.Resource.GetIndex(I) == Other.Resource.GetIndex(I), "default mixed-ID triangle order is unchanged");
        }
        auto Preview = TerrainRenderPreview::Prepare(*Storage, Palette, true).value();
        const auto Blended = std::move(Preview).Bind(Owner);
        Require(Blended && Blended->Chunks.size() == Ordinary->Chunks.size() &&
            Blended->Bytes <= RenderStage::MaximumBytes && Blended->AdmissionBytes <= RenderStage::MaximumBytes,
            "explicit blended preview admits the complete cohort under the existing render budget");
        for (const auto &[Key, Chunk] : Blended->Chunks) {
            const auto &Blend = Chunk.Resource.TerrainBlend;
            Require(Blend && Blend->Palette && Blend->Palette->Layers.size() == 2 && Blend->MaterialField &&
                Blend->MaterialMode == TerrainMaterialFieldMode::VolumeV1 && Blend->MaterialExtent == glm::uvec3(35) &&
                Blend->MaterialField->size() == 35u * 35u * 35u && Blend->Ranges.size() == 1 &&
                Chunk.Resource.GetIndexCount() == Ordinary->Chunks.at(Key).Resource.GetIndexCount(),
                "explicit preview captures the full halo and existing continuous material-field range");
            for (unsigned Z = 0; Z < 35; ++Z) for (unsigned Y = 0; Y < 35; ++Y) for (unsigned X = 0; X < 35; ++X) {
                const auto Id = Storage->Read({Key.X * ChunkSide + X - 1, Key.Y * ChunkSide + Y - 1,
                    Key.Z * ChunkSide + Z - 1}).value().Material;
                const auto Slot = Blend->MaterialField->at(X + 35 * (Y + 35 * Z));
                Require((!Id && Slot == 255) || (Id && Slot < 2 && Blend->Palette->Layers[Slot].MaterialId == Id),
                    "captured halo preserves every exact source material and air sample");
            }
        }
        const auto &Blend = Blended->Chunks.at({0, 0, 0}).Resource.TerrainBlend;
        std::array<double, 2> Weights{};
        const auto Kernel = [](double Distance) {
            Distance = std::abs(Distance);
            return Distance <= 0.5 ? 0.75 - Distance * Distance : 0.5 * std::pow(std::max(1.5 - Distance, 0.0), 2);
        };
        for (int Z = 8; Z <= 10; ++Z) for (int Y = 6; Y <= 8; ++Y) for (int X = 7; X <= 9; ++X) {
            const auto Slot = Blend->MaterialField->at((X + 1) + 35 * ((Y + 1) + 35 * (Z + 1)));
            if (Slot < 2) Weights[Slot] += Kernel(X - 7.5) * Kernel(Y - 7.0) * Kernel(Z - 9.0);
        }
        Require(std::abs(Weights[0] - 0.5) < 1e-6 && std::abs(Weights[1] - 0.5) < 1e-6 &&
            std::ranges::any_of(Blend->Palette->Layers, [](const auto &Layer) {
                return Layer.Material.BaseColorTexture && Layer.Material.WorldTextureScale > 0;
            }) && Storage->GetRevision() == Revision,
            "mixed-ID seam reconstructs both opaque material contributions instead of white primitive fallback");
    }

    void TestInitialMaterialBlendingPolicy() {
        for (unsigned Case = 0; Case < 8; ++Case) {
            auto World = std::make_shared<DataModel>();
            auto Space = std::dynamic_pointer_cast<Workspace>(World->GetService("Workspace"));
            auto Assets = std::dynamic_pointer_cast<AssetService>(World->GetService("AssetService"));
            LoadProbeAssets(*Assets);
            const std::array Bindings{TerrainMaterialBinding{Slate, SlateAsset, 0.5f}, TerrainMaterialBinding{Copper, CopperAsset, 0.25f}};
            const auto Palette = TerrainMaterialPalette::Resolve(*Assets, Bindings).value();
            if (Case) {
                WireValue Value = Case == 2 ? WireValue{std::string("true")} : WireValue{Case != 1 && Case != 5};
                Require(Space->ApplyAttributeMutation("TerrainMaterialBlending", std::move(Value)) == MutationStatus::Success,
                    "ordinary saved blending attribute is authored through normal mutation");
            }
            if (Case == 4 || Case == 5 || Case == 7) {
                WorldVisualPolicy Policy;
                Policy.Enabled = Case != 7;
                Policy.MaterialBlending = Case == 5 || Case == 7;
                Require(WorldRootTestAccess::Policy(*Space, Policy).empty(), "configure explicit policy before admission");
            }
            const auto BeforePolicyRevision = Space->GetVisualPolicyRevision();
            WorldRootTestAccess::Restore(*Space, MakeMixedPreviewField());
            if (Case == 6) {
                const std::array Incomplete{TerrainMaterialBinding{Slate, SlateAsset, 0.5f}};
                bool Denied = false;
                try { WorldRootTestAccess::Initialize(*Space, TerrainMaterialPalette::Resolve(*Assets, Incomplete).value()); }
                catch (const std::runtime_error &) { Denied = true; }
                Require(Denied && !Space->IsTerrainCollisionReady() && !Space->GetVisualPolicy() &&
                    Space->GetVisualPolicyRevision() == BeforePolicyRevision,
                    "failed initial blended admission does not install a partial runtime policy");
                World->Destroy();
                continue;
            }
            WorldRootTestAccess::Initialize(*Space, Palette);
            const bool ExpectedBlend = Case == 3 || Case == 5;
            const auto State = Space->GetTerrainRenderState();
            Require(Space->IsTerrainCollisionReady() && State && !State->Chunks.empty() &&
                std::ranges::all_of(State->Chunks, [&](const auto &Entry) {
                    return bool(Entry.second.Resource.TerrainBlend) == ExpectedBlend;
                }), "attribute intent is selected before initial native terrain geometry admission");
            if (Case == 3) {
                Require(Space->GetVisualPolicy() && Space->GetVisualPolicy()->Enabled && Space->GetVisualPolicy()->MaterialBlending &&
                    !Space->GetVisualPolicy()->TerrainLod && Space->GetVisualPolicyRevision() == BeforePolicyRevision + 1,
                    "bool opt-in seeds one normal policy without enabling geometry LOD");
                const auto Policy = *Space->GetVisualPolicy();
                // Request the ordinary graphical resource stream, consumed by
                // the CPU projection only; this creates no GPU device.
                HeadlessRenderer Renderer(Vector2(64.f, 64.f), HeadlessRenderer::PublicationMode::DeferredGpuPresentation);
                {
                    Engine Runtime(World, &Renderer, {}, EngineProviderConfiguration{.AudioEnabled = false});
                    Runtime.ProcessService->Alive = true;
                    Require(Runtime.SetPlayerVisualDistance(128), "local visual distance update accepted");
                    Runtime.Step();
                    Require(Space->GetVisualPolicy() && *Space->GetVisualPolicy() == Policy &&
                        Runtime.GetPlayerVisualDistanceState().EffectiveRenderDistance == 128 &&
                        Space->GetTerrainRenderState()->Chunks.begin()->second.Resource.TerrainBlend,
                        "local distance update preserves initialized blending policy and admitted material field");
                    Require(Runtime.SetPlayerVisualDistance(0), "authored visual distance restore accepted");
                    Runtime.Step();
                    Require(Space->GetVisualPolicy() && *Space->GetVisualPolicy() == Policy,
                        "returning to authored distance does not clear material blending");
                }
            } else {
                Require((Case == 4 || Case == 5 || Case == 7) ? Space->GetVisualPolicyRevision() == BeforePolicyRevision :
                    !Space->GetVisualPolicy() && Space->GetVisualPolicyRevision() == BeforePolicyRevision,
                    "absent false or mistyped attributes preserve defaults and explicit policies override attributes");
            }
            World->Destroy();
        }
    }

    void TestTerrainTextureResidency(AssetService &Assets) {
        const std::array Bindings{TerrainMaterialBinding{Slate, SlateAsset, 0.5f}};
        const auto Palette = TerrainMaterialPalette::Resolve(Assets, Bindings).value();
        const std::array Candidates{ChunkPublicationCandidate{{0,0,0},MakeTriangle({Slate,Slate,Slate}),{},true}};
        RenderStage Stage({29,4},Palette,TerrainMaterialRenderMode::PrimitivePbr);
        Stage.Stage({},Candidates).value()->Install(1);
        auto Publication=NewPublication(1,0);
        AppendTerrainRenderState(Publication,{},Stage.Capture());
        RenderProjection Projection;
        bool Denied=false;
        try { static_cast<void>(Projection.Apply(Publication)); } catch (const std::invalid_argument &) { Denied=true; }
        Require(Denied && Projection.GetLastPublicationId()==0,"unresident Terrain texture fails atomically");
        const auto Image=Assets.ResolveImage(AssetReference::FromAssetId(AssetId{23,1}).Value).value();
        Publication.TextureCreates.push_back({Image.Texture,Image.ContentRevision,Image.Width,Image.Height,
            RenderTextureFormat::Rgba8Unorm,ProbePixels()});
        static_cast<void>(Projection.Apply(Publication));
        auto Removal=NewPublication(2,1); Removal.TextureRemoves.push_back({Image.Texture});
        Denied=false;
        try { static_cast<void>(Projection.Apply(Removal)); } catch (const std::invalid_argument &) { Denied=true; }
        Require(Denied && Projection.GetLastPublicationId()==1,"retained Terrain texture cannot be retired");
    }

    void TestIndexWidths() {
        for (const auto Maximum : {65535u,65536u}) {
            const auto Triangle=MakeTriangle({1,1,1});
            auto Source=std::make_shared<SurfaceMesh>();
            Source->Vertices.resize(Maximum+1,Triangle->Vertices.front());
            Source->Vertices[1]=Triangle->Vertices[1]; Source->Vertices[Maximum]=Triangle->Vertices[2];
            Source->Indices={0,1,Maximum};
            const std::array Candidates{ChunkPublicationCandidate{{0,0,0},Source,{},true}};
            RenderStage Stage({29,4}); Stage.Stage({},Candidates).value()->Install(1);
            const auto &Mesh=Stage.Capture()->Chunks.begin()->second.Resource;
            Require(Mesh.HasIndexData() && bool(Mesh.Indices16)==(Maximum==65535) &&
                bool(Mesh.Indices)==(Maximum==65536) && ExpandedIndices(Mesh)==Source->Indices &&
                Mesh.GetIndexBytes()==(Maximum==65535?6:12),"lossless compact boundary and larger-index 32-bit fallback");
            auto Publication=NewPublication(1,0); AppendTerrainRenderState(Publication,{},Stage.Capture());
            RenderProjection Projection; (void)Projection.Apply(Publication);
        }
    }

    void TestCompactAdmission() {
        constexpr std::size_t Limit=32*1024*1024;
        auto Surface=std::make_shared<SurfaceMesh>(*MakeTriangle({1,1,1}));
        Surface->Indices.resize(98304);
        for (std::size_t Index=0;Index<Surface->Indices.size();++Index) Surface->Indices[Index]=Index%3;
        std::vector<ChunkPublicationCandidate> Chunks;
        for (int X=0;X<100;++X) Chunks.push_back({{X,0,0},Surface,{},true});
        RenderStage Stage({29,4});
        auto Prepared=Stage.Stage({},Chunks);
        Require(Prepared.has_value(),"compact immutable meshes admit a larger exact topology within the same render budget");
        (*Prepared)->Install(1);
        const auto Ready=Stage.Capture();
        const auto LegacyBytes=Chunks.size()*(sizeof(RenderChunk)+Surface->Vertices.size()*sizeof(RenderVertex)+
            Surface->Indices.size()*sizeof(std::uint32_t));
        Require(LegacyBytes>Limit && Ready->AdmissionBytes<Limit && Ready->AdmissionBytes==Ready->Bytes,
            "capacity comes from actual two-byte index storage, not a raised limit or omitted fine reservation");
        for (const auto &[Key,Chunk]:Ready->Chunks)
            Require(Chunk.Resource.Indices16 && !Chunk.Resource.Indices && Chunk.Resource.GetIndexCount()==Surface->Indices.size(),
                "every admitted compact triangle remains resident");
        const std::array Excess{ChunkPublicationCandidate{{100,0,0},MakeTriangle({1,1,1}),{},true,
            Limit-Ready->AdmissionBytes+1}};
        const auto Denied=Stage.Stage({},Excess);
        Require(!Denied && Denied.error()==EditStatus::RenderBytesExceeded && Stage.Capture()==Ready,
            "fine byte floor still denies atomically at the original 32MiB ceiling");
    }

    void TestChunkMaterialLimit(AssetService &Assets) {
        const std::array Bindings{
            TerrainMaterialBinding{5, SlateAsset}, TerrainMaterialBinding{1, SlateAsset},
            TerrainMaterialBinding{4, SlateAsset}, TerrainMaterialBinding{2, SlateAsset},
            TerrainMaterialBinding{3, SlateAsset}};
        const auto Palette = TerrainMaterialPalette::Resolve(Assets, Bindings).value();
        auto Surface = std::make_shared<SurfaceMesh>();
        for (MaterialId Id = 5; Id > 0; --Id) {
            const auto Triangle = MakeTriangle({Id, Id, Id});
            const auto Base = static_cast<std::uint32_t>(Surface->Vertices.size());
            Surface->Vertices.insert(Surface->Vertices.end(), Triangle->Vertices.begin(), Triangle->Vertices.end());
            for (const auto Index : Triangle->Indices) Surface->Indices.push_back(Base + Index);
        }
        const std::array Candidates{ChunkPublicationCandidate{{0, 0, 0}, Surface, {}, true}};
        RenderStage Stage({29, 4}, Palette, TerrainMaterialRenderMode::PrimitivePbr);
        Stage.Stage({}, Candidates).value()->Install(1);
        const auto &Chunk = Stage.Capture()->Chunks.begin()->second;
        Require(Chunk.Draw.Primitives->size() == TerrainMaterialPalette::MaximumChunkMaterials + 1 &&
            Chunk.Draw.Primitives->front().IndexCount == 3 &&
            Chunk.Resource.Vertices->at(Chunk.Resource.GetIndex(0)).Tint == Palette->GetTint(Palette->Find(5)) &&
            Chunk.Resource.GetIndex(3) == 12 && Chunk.Resource.GetIndex(12) == 3 &&
            Chunk.Resource.Vertices->size() == Surface->Vertices.size(), "higher stable IDs fall back deterministically");
    }
}

int main(int Argc, char **Argv) try {
    if(Argc==2&&std::string_view(Argv[1])=="--visual-elastic-preparation"){TestElasticVisualPreparation();return 0;}
    if(Argc==2&&std::string_view(Argv[1])=="--visual-converted-capacity"){
        TestConvertedVisualBorrowing();TestOptionalPreparationSlack();TestDetachedRetainedInputCalibration();TestExplicitVisualTileCapacity();
        BootstrapNativeRuntimeSchema();AssetService Assets;LoadProbeAssets(Assets);
        TestDetachedVisualTileConversion(Assets);TestDetachedSnapshotRetention();return 0;
    }
    if(Argc==2&&std::string_view(Argv[1])=="--visual-reservation-envelope"){TestDetachedRetainedInputCalibration();TestExplicitVisualTileCapacity();return 0;}
    if(Argc==2&&std::string_view(Argv[1])=="--visual-preparation-slack"){TestOptionalPreparationSlack();TestDetachedRetainedInputCalibration();return 0;}
    if(Argc==2&&std::string_view(Argv[1])=="--terrain-display-count"){TestTerrainDisplayCount();return 0;}
    if((Argc==2&&std::string_view(Argv[1])=="--material-transitions")||(Argc==3&&(std::string_view(Argv[1])=="--material-transition-probe"||std::string_view(Argv[1])=="--material-mass-probe"))){
        BootstrapNativeRuntimeSchema();AssetService Assets;LoadProbeAssets(Assets);
        const std::array Bindings{TerrainMaterialBinding{2,SlateAsset},TerrainMaterialBinding{7,CopperAsset}};
        gargantuan::terrain::test::RunMaterialTransitionControls(TerrainMaterialPalette::Resolve(Assets,Bindings).value());
        if(Argc==3)gargantuan::terrain::test::RunTerrainBlendProbe(Argv[2],false,true,std::string_view(Argv[1])=="--material-mass-probe");
        return 0;
    }
    if((Argc==2&&std::string_view(Argv[1])=="--surface-layers")||(Argc==3&&std::string_view(Argv[1])=="--surface-layers-probe")){
        TestSurfaceLayersMaterialField();TestContinuousTerrainMaterialField();TestSeparableMaterialFieldWeights();
        if(Argc==3)gargantuan::terrain::test::RunTerrainBlendProbe(Argv[2],true);
        std::cout<<"[Terrain:SurfaceLayers] focused mode/shape/material/weights controls passed\n";return 0;
    }
    if (Argc == 2 && std::string_view(Argv[1]) == "--preview-materials") {
        BootstrapNativeRuntimeSchema();
        AssetService Assets;
        LoadProbeAssets(Assets);
        TestDetachedPreviewMaterials(Assets);
        TestBlendedDetachedPreview(Assets);
        TestInitialMaterialBlendingPolicy();
        std::cout << "[Terrain:Preview] detached palette, tint and resource controls passed\n";
        return 0;
    }
    TestOwnedProjection();
    TestTerrainDisplayCount();
    TestDerivedTerrainBlend();
    TestContinuousTerrainMaterialField();
    TestSurfaceLayersMaterialField();
    TestSeparableMaterialFieldWeights();
    BootstrapNativeRuntimeSchema();
    AssetService Assets;
    LoadProbeAssets(Assets);
    TestTerrainMaterialBindings(Assets);
    TestTerrainMaterials(Assets, MakeProbePalette(Assets));
    TestChunkMaterialLimit(Assets);
    TestMixedTerrainTextureBindings(Assets);
    TestDetachedPreviewMaterials(Assets);
    TestBlendedDetachedPreview(Assets);
    TestInitialMaterialBlendingPolicy();
    TestTerrainTextureResidency(Assets);
    TestIndexWidths();
    TestAggregateVisualAdmission();
    TestVisualPublicationPreparation();
    TestExactVisualPresentationCompaction(Assets);
    TestPackedVisualPublication(Assets);
    TestExplicitVisualTileCapacity();
    TestConvertedVisualBorrowing();
    TestDetachedRetainedInputCalibration();
    TestOptionalPreparationSlack();
    TestInitialBlendSelection(Assets);
    TestDetachedRenderPreparation(Assets);
    TestDetachedVisualTileConversion(Assets);
    TestDetachedSnapshotRetention();
    TestCompactAdmission();
    if (Argc == 3 && std::string_view(Argv[1]) == "--blend-probe") gargantuan::terrain::test::RunTerrainBlendProbe(Argv[2]);
    if (Argc == 3 && std::string_view(Argv[1]) == "--material-probe") {
        const std::array Bindings{TerrainMaterialBinding{1, CopperAsset}, TerrainMaterialBinding{2, SlateAsset}};
        gargantuan::terrain::test::RunTerrainMaterialProbe(Argv[2], TerrainMaterialPalette::Resolve(Assets, Bindings).value());
    }
    if (Argc == 3 && std::string_view(Argv[1]) == "--texture-probe") {
        const std::array Bindings{TerrainMaterialBinding{1, CopperAsset, 0.5f}, TerrainMaterialBinding{2, SlateAsset, 0.5f}};
        const auto Image = Assets.ResolveImage(AssetReference::FromAssetId(AssetId{23, 1}).Value).value();
        const std::array Textures{RenderTextureCreate{Image.Texture, Image.ContentRevision, Image.Width, Image.Height,
            RenderTextureFormat::Rgba8Unorm, ProbePixels()}};
        gargantuan::terrain::test::RunTerrainMaterialProbe(Argv[2], TerrainMaterialPalette::Resolve(Assets, Bindings).value(), Textures);
    }
    std::cout << "[Terrain:RenderTests] Passed\n";
    return 0;
} catch (const std::exception &Error) {
    std::cerr << "[Terrain:RenderTests] " << Error.what() << '\n';
    return 1;
}
