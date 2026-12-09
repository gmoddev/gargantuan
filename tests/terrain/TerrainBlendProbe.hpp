// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "TerrainMaterialProbe.hpp"
#include "terrain/TerrainBlendGeometry.hpp"
#include "render/sdl/SDLVisualUploadBudget.hpp"

namespace gargantuan {
    struct EditorViewportRendererTestAccess {
        static SDLRendererMetrics Metrics(const EditorViewportRenderer &View) { return View.GetMetricsForTesting(); }
    };
}

namespace gargantuan::terrain::test {
    inline void RunMaterialRegionProbe(const std::filesystem::path&Output,std::shared_ptr<const RenderTerrainBlendPalette>Palette,
        const std::vector<RenderTextureCreate>&Textures){
        using namespace materialprobe;
        auto Configuration=Frame(false);Configuration.BoundedVisualPreparation=true;
        auto&Camera=Configuration.Camera;Camera.Position={3,17,7};const glm::vec3 Target{0,12.25f,0};Camera.LookDirection=glm::normalize(Target-Camera.Position);
        Camera.RightDirection=glm::normalize(glm::cross(Camera.LookDirection,glm::vec3(0,1,0)));Camera.UpDirection=glm::cross(Camera.RightDirection,Camera.LookDirection);
        Camera.ViewMatrix=glm::lookAtRH(Camera.Position,Target,Camera.UpDirection);Camera.ViewProjectionMatrix=Camera.ProjectionMatrix*Camera.ViewMatrix;
        auto VolumeField=std::make_shared<SurfaceMaterialField>();VolumeField->Direct.resize(35*35*35);
        for(unsigned Z=0;Z<35;++Z)for(unsigned Y=0;Y<35;++Y)for(unsigned X=0;X<35;++X)VolumeField->Direct[X+35*(Y+35*Z)]=Y<14?1:2;
        auto HeightField=std::make_shared<SurfaceMaterialField>();HeightField->Direct.assign(1225,2);
        auto Layers=std::make_shared<SurfaceMaterialTransitions>();Layers->Layout.Widths={.5,.25,0,0};
        Layers->Views={{{TerrainMaterialFieldMode::SurfaceLayersV1,{35,1,35},{32,0,-32},2},HeightField},
            {{TerrainMaterialFieldMode::VolumeV1,{35,35,35},{0,0,32},1},VolumeField}};
        const auto Quad=[](SurfaceMesh&M,float X,float Z){const auto At=std::uint32_t(M.Vertices.size());
            M.Vertices.insert(M.Vertices.end(),{{{X,12.25f,Z},{0,1,0},1},{{X+32,12.25f,Z},{0,1,0},1},{{X,12.25f,Z+32},{0,1,0},1},{{X+32,12.25f,Z+32},{0,1,0},1}});
            for(const auto I:{0u,2u,1u,1u,2u,3u})M.Indices.push_back(At+I);};
        SurfaceMesh Master;Master.MaterialExtent={35,35,35};Master.SharedMaterialField=VolumeField;Quad(Master,0,0);
        EditorViewportRenderer View(Width,Height);RenderPublicationId Id=1;std::uint32_t Generation=0;unsigned Previous=0;
        const auto Capture=[&](bool Split,bool Canonical){auto P=Publish(Configuration,Id++);if(!Generation)P->TextureCreates=Textures;
            else for(unsigned I=0;I<Previous;++I)P->MeshRemoves.push_back({{980u+I,Generation,RenderMeshDomain::Terrain}});
            ++Generation;auto Draws=std::make_shared<RenderTerrainDraws>();
            const auto Add=[&](const SurfaceMesh&M,glm::vec3 Origin){const auto G=MakeTerrainBlendGeometry(M,Palette,1024*1024).value();const auto Index=Draws->size();const RenderMeshIdentity Mesh{980u+Index,Generation,RenderMeshDomain::Terrain};
                P->MeshCreates.push_back({Mesh,Generation,Generation,G.Vertices,G.Indices,{{0,0,0},{64,32,64}},{},{},0,{},G.Blend});
                RenderItem Item{.Object={979,1},.ModelMatrix=glm::translate(glm::mat4(1),Origin),.InverseModelMatrix=glm::translate(glm::mat4(1),-Origin),.CastShadow=false};
                RenderMaterialState State;State.ShadingModel=RenderShadingModel::MetallicRoughness;Draws->push_back({Item,Mesh,State,true});};
            Add(Master,{-32,0,0});SurfaceMesh Combined;Combined.Spacing=2;Combined.MaterialMode=TerrainMaterialFieldMode::SurfaceLayersTransitionV1;Combined.MaterialExtent={35,1,35};Combined.MaterialField.assign(1225,3);
            auto Attachment=std::make_shared<SurfaceMaterialTransitions>(*Layers);if(!Canonical){Attachment->Views.pop_back();Attachment->Layout.Widths[1]=0;}Combined.MaterialTransitions=Attachment;
            // One common material chart isolates partition continuity from
            // independent model-matrix rounding. CPU controls separately prove
            // native per-tile chart rebasing for A/C/diagonalB.
            for(const auto XZ:std::array{glm::vec2(32,32),glm::vec2(0,0),glm::vec2(32,0)}){
                if(Split){auto Tile=Combined;Quad(Tile,XZ.x,XZ.y);Add(Tile,{-32,0,-32});}
                else Quad(Combined,XZ.x,XZ.y);
            }
            if(!Split)Add(Combined,{-32,0,-32});Previous=Draws->size();P->TerrainDraws=Draws;auto Image=View.Capture(P);
            for(unsigned Attempt=0;Attempt<96;++Attempt){const auto M=EditorViewportRendererTestAccess::Metrics(View);
                Require(M.LastOptionalVisualUploadBytes<=SDLVisualUploadBudget::MaximumBytes&&M.LastOptionalVisualResources<=SDLVisualUploadBudget::MaximumResources&&M.LastOptionalVisualMipPixels<=SDLVisualUploadBudget::MaximumMipPixels,"region probe exceeded shared upload bounds");
                if(M.TerrainBlendDrawCalls>=Previous&&M.TerrainBlendPalettesReady==1&&!M.TerrainBlendUnsupportedPalettes)return Image;
                Image=View.Capture(Publish(Configuration,Id++));}
            throw std::runtime_error("[Render:MaterialRegion] complete typed draw deadline");
        };
        const auto Reference=Capture(false,true),FourTiles=Capture(true,true),HeightOnly=Capture(false,false);
        Require(Reference.RgbPixels==FourTiles.RgbPixels,"finite region changed at A/C/diagonalB mesh partition");
        Require(Reference.RgbPixels!=HeightOnly.RgbPixels,"canonical-over-height priority produced no actual GPU material effect");
        for(const auto&Entry:std::array{std::pair{"MaterialRegion-Reference.ppm",&Reference},std::pair{"MaterialRegion-FourTiles.ppm",&FourTiles},std::pair{"MaterialRegion-HeightOnly.ppm",&HeightOnly}}){
            std::ofstream Out(Output/Entry.first,std::ios::binary);Out<<"P6\n"<<Entry.second->Width<<' '<<Entry.second->Height<<"\n255\n";
            Out.write(reinterpret_cast<const char*>(Entry.second->RgbPixels.data()),Entry.second->RgbPixels.size());Require(bool(Out),"region probe output write failed");}
        std::cout<<"[Render:MaterialRegion] PASS exact four-tile/common-chart GPU partition and visible volume+height priority overlap; allfivePBR, native cohort proof separate\n";
    }
    inline void RunEightMaterialViewProbe(const std::filesystem::path&Output,std::shared_ptr<const RenderTerrainBlendPalette>Palette,
        const std::vector<RenderTextureCreate>&Textures){
        using namespace materialprobe;
        auto Configuration=Frame(false);Configuration.BoundedVisualPreparation=true;
        auto&Camera=Configuration.Camera;Camera.Position={16,32,48};const glm::vec3 Target{16,.125f,16};
        Camera.LookDirection=glm::normalize(Target-Camera.Position);Camera.RightDirection=glm::normalize(glm::cross(Camera.LookDirection,glm::vec3(0,1,0)));
        Camera.UpDirection=glm::cross(Camera.RightDirection,Camera.LookDirection);Camera.ViewMatrix=glm::lookAtRH(Camera.Position,Target,Camera.UpDirection);
        Camera.ViewProjectionMatrix=Camera.ProjectionMatrix*Camera.ViewMatrix;
        const auto Field=[](double OriginX){auto F=std::make_shared<SurfaceMaterialField>();F->Direct.resize(35*35*35);
            for(int Z=0;Z<35;++Z)for(int Y=0;Y<35;++Y)for(int X=0;X<35;++X)F->Direct[std::size_t(X+35*(Y+35*Z))]=OriginX+X-1<16?1:2;return F;};
        SurfaceMesh Reference;Reference.Spacing=1;Reference.MaterialExtent={35,35,35};Reference.SharedMaterialField=Field(0);
        Reference.Vertices={{{0,.125f,0},{0,1,0},1},{{32,.125f,0},{0,1,0},1},{{0,.125f,32},{0,1,0},1},{{32,.125f,32},{0,1,0},1}};
        Reference.Indices={0,2,1,1,2,3};
        auto Eight=Reference;Eight.MaterialMode=TerrainMaterialFieldMode::SurfaceLayersTransitionV1;Eight.MaterialExtent={35,1,35};Eight.SharedMaterialField.reset();Eight.MaterialField.assign(1225,3);
        auto T=std::make_shared<SurfaceMaterialTransitions>();T->Layout.Widths.fill(.25);
        for(double X:{-32.,0.})for(double Z:{-32.,0.})for(double Y:{-32.,0.})T->Views.push_back({{TerrainMaterialFieldMode::VolumeV1,{35,35,35},{X,Y,Z},1},Field(X)});
        Eight.MaterialTransitions=T;auto Seven=Eight;auto Missing=std::make_shared<SurfaceMaterialTransitions>(*T);Missing->Views.pop_back();Missing->Layout.Widths[7]=0;Seven.MaterialTransitions=Missing;
        EditorViewportRenderer View(Width,Height);RenderPublicationId Id=1;std::uint32_t Generation=0;
        const auto Capture=[&](const SurfaceMesh&Surface){const auto G=MakeTerrainBlendGeometry(Surface,Palette,1024*1024).value();auto P=Publish(Configuration,Id++);
            if(!Generation)P->TextureCreates=Textures;else P->MeshRemoves.push_back({{965,Generation,RenderMeshDomain::Terrain}});++Generation;
            const RenderMeshIdentity Identity{965,Generation,RenderMeshDomain::Terrain};P->MeshCreates.push_back({Identity,Generation,Generation,G.Vertices,G.Indices,{{0,.125f,0},{32,.125f,32}},{},{},0,{},G.Blend});
            RenderItem Item{.Object={966,1},.ModelMatrix=glm::mat4(1),.InverseModelMatrix=glm::mat4(1),.CastShadow=false};RenderMaterialState Material;Material.ShadingModel=RenderShadingModel::MetallicRoughness;
            P->TerrainDraws=std::make_shared<RenderTerrainDraws>(RenderTerrainDraws{{Item,Identity,Material,true}});auto Image=View.Capture(P);
            for(unsigned Attempt=0;Attempt<96;++Attempt){const auto M=EditorViewportRendererTestAccess::Metrics(View);
                Require(M.LastOptionalVisualUploadBytes<=SDLVisualUploadBudget::MaximumBytes&&M.LastOptionalVisualResources<=SDLVisualUploadBudget::MaximumResources&&M.LastOptionalVisualMipPixels<=SDLVisualUploadBudget::MaximumMipPixels,"eight-view probe exceeded shared upload bounds");
                if(M.TerrainBlendDrawCalls&&M.TerrainBlendPalettesReady==1&&!M.TerrainBlendUnsupportedPalettes)return Image;
                Image=View.Capture(Publish(Configuration,Id++));}throw std::runtime_error("[Render:MaterialEight] typed draw deadline");};
        const auto Actual=Capture(Eight),Expected=Capture(Reference),WithoutEighth=Capture(Seven);
        Require(Actual.RgbPixels==Expected.RgbPixels,"eight-view categorical cascade differs from exact common Volume27 field");
        Require(Actual.RgbPixels!=WithoutEighth.RgbPixels,"eighth uniform/atlas view had no visible effect");
        for(const auto&Entry:std::array{std::pair{"MaterialEight-Actual.ppm",&Actual},std::pair{"MaterialEight-Reference.ppm",&Expected},std::pair{"MaterialEight-Seven.ppm",&WithoutEighth}}){std::ofstream Out(Output/Entry.first,std::ios::binary);
            Out<<"P6\n"<<Entry.second->Width<<' '<<Entry.second->Height<<"\n255\n";Out.write(reinterpret_cast<const char*>(Entry.second->RgbPixels.data()),Entry.second->RgbPixels.size());Require(bool(Out),"eight-view probe write failed");}
        std::cout<<"[Render:MaterialEight] PASS eight coherent Volume27 regions/all-five-PBR exact reference and visible eighth-lane effect; native cohort proof separate\n";
    }
    inline void RunMaterialMassProbe(const std::filesystem::path&Output,std::shared_ptr<const RenderTerrainBlendPalette>Palette,
        const std::vector<RenderTextureCreate>&Textures){
        using namespace materialprobe;
        // A deliberately magnified shader plane, not a source/geometry witness.
        // At X=0 the slave is exactly on its master boundary for every fragment.
        constexpr float Low=1.49965f,High=1.5f,Mid=(Low+High)*.5f;
        auto Configuration=Frame(false);Configuration.BoundedVisualPreparation=true;
        auto&Camera=Configuration.Camera;Camera.Position={10,Mid,16};Camera.LookDirection={-1,0,0};Camera.RightDirection={0,0,-1};Camera.UpDirection={0,1,0};Camera.NearPlane=.1f;Camera.FarPlane=20;
        Camera.ViewMatrix=glm::lookAtRH(Camera.Position,glm::vec3(0,Mid,16),Camera.UpDirection);
        Camera.ProjectionMatrix=glm::orthoRH_ZO(-16.f,16.f,-(High-Low)*.5f,(High-Low)*.5f,Camera.NearPlane,Camera.FarPlane);
        Camera.ViewProjectionMatrix=Camera.ProjectionMatrix*Camera.ViewMatrix;
        SurfaceMesh Raw;Raw.MaterialExtent={35,35,35};Raw.MaterialField.resize(35*35*35);
        Raw.Vertices={{{0,Low,0},{1,0,0},1},{{0,High,0},{1,0,0},1},{{0,Low,32},{1,0,0},1},{{0,High,32},{1,0,0},1}};Raw.Indices={0,1,2,1,3,2};
        for(unsigned Z=0;Z<35;++Z)for(unsigned X=0;X<35;++X)Raw.MaterialField[X+35*(1+35*Z)]=2;
        auto Slave=Raw;Slave.MaterialMode=TerrainMaterialFieldMode::SurfaceLayersTransitionV1;Slave.MaterialExtent={35,1,35};Slave.MaterialField.assign(1225,3);
        auto T=std::make_shared<SurfaceMaterialTransitions>();T->Layout.Widths={.25,0,0,0};
        auto F=std::make_shared<SurfaceMaterialField>();F->Direct=Raw.MaterialField;T->Views.push_back({{TerrainMaterialFieldMode::VolumeV1,{35,35,35},{0,0,0},1},F});Slave.MaterialTransitions=T;
        auto Fallback=Raw,Material=Raw;Fallback.MaterialField.assign(35*35*35,1);Material.MaterialField.assign(35*35*35,2);
        EditorViewportRenderer View(Width,Height);RenderPublicationId Id=1;std::uint32_t Generation=0;
        const auto Capture=[&](const SurfaceMesh&Surface){const auto G=MakeTerrainBlendGeometry(Surface,Palette,1024*1024).value();
            auto P=Publish(Configuration,Id++);if(!Generation)P->TextureCreates=Textures;else P->MeshRemoves.push_back({{975,Generation,RenderMeshDomain::Terrain}});
            ++Generation;const RenderMeshIdentity Mesh{975,Generation,RenderMeshDomain::Terrain};
            P->MeshCreates.push_back({Mesh,Generation,Generation,G.Vertices,G.Indices,{{0,Low,0},{0,High,32}},{},{},0,{},G.Blend});
            RenderItem Item{.Object={976,1},.ModelMatrix=glm::mat4(1),.InverseModelMatrix=glm::mat4(1),.CastShadow=false};
            RenderMaterialState State;State.ShadingModel=RenderShadingModel::MetallicRoughness;
            P->TerrainDraws=std::make_shared<RenderTerrainDraws>(RenderTerrainDraws{{Item,Mesh,State,true}});
            auto Image=View.Capture(P);
            for(unsigned Attempt=0;Attempt<96;++Attempt){const auto Metrics=EditorViewportRendererTestAccess::Metrics(View);
                Require(Metrics.LastOptionalVisualUploadBytes<=SDLVisualUploadBudget::MaximumBytes&&Metrics.LastOptionalVisualResources<=SDLVisualUploadBudget::MaximumResources&&Metrics.LastOptionalVisualMipPixels<=SDLVisualUploadBudget::MaximumMipPixels,"mass probe exceeded shared upload bound");
                if(Metrics.TerrainBlendDrawCalls&&Metrics.TerrainBlendPalettesReady==1&&Metrics.TerrainBlendUnsupportedPalettes==0)return Image;
                Image=View.Capture(Publish(Configuration,Id++));}
            throw std::runtime_error("[Render:MaterialMass] typed field preparation deadline");
        };
        const auto Reference=Capture(Raw),FallbackImage=Capture(Fallback),MaterialImage=Capture(Material),Transition=Capture(Slave);
        const auto Pixel=[](const auto&Image,unsigned Y){const auto At=(Y*Width+Width/2)*3;return std::array{Image.RgbPixels.at(At),Image.RgbPixels.at(At+1),Image.RgbPixels.at(At+2)};};
        unsigned FallbackRows=0,MaterialRows=0;
        for(unsigned Y=32;Y<Height-32;++Y){const auto A=Pixel(Reference,Y),B=Pixel(FallbackImage,Y),C=Pixel(MaterialImage,Y);
            if(B!=C){FallbackRows+=A==B;MaterialRows+=A==C;}}
        Require(FallbackRows>16&&MaterialRows>16,"mass probe did not observe both sides of legacy threshold in actual GPU pixels");
        Require(Transition.RgbPixels==Reference.RgbPixels,"transition changed exact legacy low-mass/near-threshold GPU output");
        for(const auto&Entry:std::array{std::pair{"MaterialMass-Volume.ppm",&Reference},std::pair{"MaterialMass-Transition.ppm",&Transition}}){
            std::ofstream Out(Output/Entry.first,std::ios::binary);Out<<"P6\n"<<Entry.second->Width<<' '<<Entry.second->Height<<"\n255\n";
            Out.write(reinterpret_cast<const char*>(Entry.second->RgbPixels.data()),Entry.second->RgbPixels.size());Require(bool(Out),"mass probe output write failed");}
        std::cout<<"[Render:MaterialMass] PASS exact legacy/transition pixels, fallbackRows="<<FallbackRows<<" positiveRows="<<MaterialRows<<" allfivePBR; shader plane only\n";
    }
    inline void RunTerrainBlendProbe(const std::filesystem::path &Output,bool SurfaceLayers=false,bool Transitions=false,bool OnlyMass=false) {
        using namespace materialprobe;
        Require(std::filesystem::is_directory(Output), "blend probe requires an existing output directory");
        Video Context;
        auto Palette = std::make_shared<RenderTerrainBlendPalette>();
        std::vector<RenderTextureCreate> Textures;
        const std::array Colors{std::array<std::uint8_t, 3>{83, 130, 49}, std::array<std::uint8_t, 3>{135, 83, 47},
            std::array<std::uint8_t, 3>{145, 149, 154}};
        for (unsigned Layer = 0; Layer < 3; ++Layer) {
            RenderMaterialState Material;
            Material.ShadingModel = RenderShadingModel::MetallicRoughness;
            Material.WorldTextureScale = .125f;
            Material.Metallic = Layer * .1f;
            Material.Roughness = .92f - Layer * .18f;
            Material.NormalScale = .6f + Layer * .3f;
            Material.EmissiveFactor = {.002f, .001f, .0005f};
            Material.OcclusionStrength = .6f;
            std::array<RenderTextureIdentity, 5> References;
            for (unsigned Channel = 0; Channel < 5; ++Channel) {
                auto Pixels = std::make_shared<std::vector<std::uint8_t>>(128 * 128 * 4);
                for (unsigned Y = 0; Y < 128; ++Y) for (unsigned X = 0; X < 128; ++X) {
                    const auto Index = (Y * 128 + X) * 4;
                    const bool Check = ((X / 8 + Y / 8) & 1) != 0;
                    auto Color = Channel == 0 ? Colors[Layer] :
                        Channel == 1 ? std::array<std::uint8_t, 3>{static_cast<std::uint8_t>(Check ? 140 : 116), 128, 254} :
                        Channel == 2 ? std::array<std::uint8_t, 3>{255, static_cast<std::uint8_t>(Check ? 210 : 160), 100} :
                        std::array<std::uint8_t, 3>{static_cast<std::uint8_t>(Check ? 255 : 200), 255, 255};
                    if (Channel == 0 && Check) for (auto &Value : Color) Value = static_cast<std::uint8_t>(Value * .78f);
                    for (unsigned Component = 0; Component < 3; ++Component) (*Pixels)[Index + Component] = Color[Component];
                    (*Pixels)[Index + 3] = 255;
                }
                References[Channel] = {700u + Layer * 5 + Channel, 1};
                Textures.push_back({References[Channel], 1, 128, 128, RenderTextureFormat::Rgba8Unorm, Pixels});
                Material.TextureSamplers[Channel].MinFilter = RenderTextureMinFilter::NearestMipmapNearest;
                Material.TextureSamplers[Channel].MagFilter = RenderTextureMagFilter::Nearest;
            }
            Material.BaseColorTexture = References[0]; Material.NormalTexture = References[1];
            Material.MetallicRoughnessTexture = References[2]; Material.EmissiveTexture = References[3];
            Material.OcclusionTexture = References[4];
            Palette->Layers.push_back({Layer + 1, Material});
        }
        if(OnlyMass){RunMaterialMassProbe(Output,Palette,Textures);return;}
        if(Transitions){RunMaterialRegionProbe(Output,Palette,Textures);RunEightMaterialViewProbe(Output,Palette,Textures);}
        const auto Write = [&](const std::string &Name, const EditorViewportFrame &Image) {
            std::ofstream File(Output / Name, std::ios::binary);
            File << "P6\n" << Image.Width << ' ' << Image.Height << "\n255\n";
            File.write(reinterpret_cast<const char *>(Image.RgbPixels.data()), Image.RgbPixels.size());
            Require(File.good(), "blend probe readback write");
        };
        for (const bool Cave : {false, true}) {
            if((SurfaceLayers||Transitions)&&Cave)continue; // exterior-only contracts, never cave substitutes
            EditorViewportRenderer View(Width, Height);
            auto Configuration = Frame(Cave);
            constexpr float HighY=4096.f;
            if(SurfaceLayers){Configuration.Camera.Position.y+=HighY;
                Configuration.Camera.ViewMatrix*=glm::translate(glm::mat4(1),glm::vec3(0,-HighY,0));
                Configuration.Camera.ViewProjectionMatrix=Configuration.Camera.ProjectionMatrix*Configuration.Camera.ViewMatrix;}
            Configuration.BoundedVisualPreparation = true;
            auto First = Publish(Configuration, 1);
            First->TextureCreates = Textures;
            std::array<std::shared_ptr<const SurfaceMesh>, 2> Sources;
            const auto Make = [&](unsigned Index, std::uint32_t Generation, const SurfaceMesh &Surface) {
                const auto Geometry = MakeTerrainBlendGeometry(Surface, Palette, 8u * 1024 * 1024).value();
                const RenderMeshIdentity Mesh{500u + Index, Generation, RenderMeshDomain::Terrain};
                const glm::vec3 Origin(Index ? 0.f : -32.f, 0, 0);
                RenderItem Item{.Object = {900, 1}, .ModelMatrix = glm::translate(glm::mat4(1), Origin),
                    .InverseModelMatrix = glm::translate(glm::mat4(1), -Origin), .CastShadow = true};
                RenderBounds Bounds{glm::vec3(0,SurfaceLayers?HighY:0,0),glm::vec3(32,SurfaceLayers?HighY+32:32,32)};
                RenderMaterialState Material; Material.ShadingModel = RenderShadingModel::MetallicRoughness;
                return std::pair{RenderMeshCreate{Mesh, Generation, Generation, Geometry.Vertices, Geometry.Indices,
                    Bounds, {}, {}, 0, {}, Geometry.Blend}, RenderObjectCreate{Item, Mesh, Material, true}};
            };
            auto Draws = std::make_shared<RenderTerrainDraws>();
            for (unsigned Index = 0; Index < 2; ++Index) {
                Sources[Index] = MakeTerrain({Index ? 0 : -1, 0, 0}, Cave, true);
                if(Transitions&&Index==1){auto Surface=std::make_shared<SurfaceMesh>(*Sources[Index]);
                    Surface->MaterialMode=TerrainMaterialFieldMode::SurfaceLayersTransitionV1;Surface->MaterialExtent={35,1,35};Surface->MaterialField.assign(1225,3);Surface->SharedMaterialField.reset();
                    auto T=std::make_shared<SurfaceMaterialTransitions>();T->Layout.Widths={.25,0,0,0};
                    auto Master=std::make_shared<SurfaceMaterialField>();Master->Direct.reserve(GetSurfaceMaterialFieldSize(*Sources[0]));
                    for(std::size_t I=0;I<GetSurfaceMaterialFieldSize(*Sources[0]);++I)Master->Direct.push_back(GetSurfaceMaterial(*Sources[0],I));
                    T->Views.push_back({{TerrainMaterialFieldMode::VolumeV1,{35,35,35},{-32,0,0},1},Master});Surface->MaterialTransitions=std::move(T);
                    for(auto&V:Surface->Vertices)V.Material=1; // deliberately hold legacy labels fixed
                    Sources[Index]=std::move(Surface);
                }
                if(SurfaceLayers){auto Surface=std::make_shared<SurfaceMesh>(*Sources[Index]);
                    Surface->MaterialMode=TerrainMaterialFieldMode::SurfaceLayersV1;Surface->MaterialExtent={35,1,35};Surface->MaterialField.clear();Surface->SharedMaterialField.reset();
                    for(int Z=-1;Z<=33;++Z)for(int X=-1;X<=33;++X){const auto WX=(Index?0:-32)+X;
                        Surface->MaterialField.push_back(std::sin(WX*.18+Z*.22)>.14?1u:std::cos(WX*.11-Z*.17)>.1?2u:3u);}
                    for(auto&V:Surface->Vertices){V.Position.Y+=HighY;V.Material=1;} // hold vertex classification fixed
                    Sources[Index]=std::move(Surface);
                }
                auto [Mesh, Draw] = Make(Index, 1, *Sources[Index]);
                First->MeshCreates.push_back(std::move(Mesh)); Draws->push_back(std::move(Draw));
            }
            First->TerrainDraws = Draws;
            const auto Fallback = View.Capture(First);
            RenderPublicationId Id = 2;
            EditorViewportFrame Complete;
            const auto Name = Transitions?std::string("SurfaceTransitionMixed27"):SurfaceLayers?std::string("SurfaceLayersHighY"):Cave ? std::string("Cave") : std::string("Rolling");
            const auto Report = [&](unsigned Attempt, const SDLRendererMetrics &Metrics) {
                std::cout << "[Render:TerrainBlend] " << Name << " opportunity=" << Attempt
                    << " ready=" << Metrics.TerrainBlendPalettesReady << " typedDraws=" << Metrics.TerrainBlendDrawCalls
                    << " unsupported=" << Metrics.TerrainBlendUnsupportedPalettes << " fallbacks=" << Metrics.MaterialViewFallbacks
                    << " deferred=" << Metrics.DeferredMaterialViewUploads << " evictions=" << Metrics.MaterialViewEvictions
                    << " paletteBytes=" << Metrics.TerrainBlendPaletteBytes << " derivedBytes=" << Metrics.MaterialViewBytes
                    << " sourceBytes=" << Metrics.MaterialSourceBytes << " preparingBytes=" << Metrics.MaterialPreparationBytes
                    << " uploadBytes=" << Metrics.LastOptionalVisualUploadBytes << " resources=" << Metrics.LastOptionalVisualResources
                    << " mipPixels=" << Metrics.LastOptionalVisualMipPixels << '\n';
            };
            for (unsigned Attempt = 0; Attempt < 96; ++Attempt) {
                // Hosted Play can apply several queued immutable publications
                // before presenting once. Live palette demand must survive that
                // cadence; publication count is not a draw/lifetime boundary.
                for (unsigned Queued=0;Queued<3;++Queued) View.ApplyPublication(Publish(Configuration,Id++));
                Complete = View.Capture(Publish(Configuration, Id++));
                const auto Metrics = EditorViewportRendererTestAccess::Metrics(View);
                if (!Attempt || Attempt == 7 || Attempt == 15 || Attempt == 31 || Attempt == 63 || Attempt == 95 || Metrics.TerrainBlendDrawCalls)
                    Report(Attempt + 1, Metrics);
                Require(Metrics.LastOptionalVisualUploadBytes <= SDLVisualUploadBudget::MaximumBytes &&
                    Metrics.LastOptionalVisualResources <= SDLVisualUploadBudget::MaximumResources &&
                    Metrics.LastOptionalVisualMipPixels <= SDLVisualUploadBudget::MaximumMipPixels,
                    "all optional texture consumers share the same per-opportunity byte/resource/CPU ceilings");
                Require(Metrics.MaterialViewBytes <= 128ull * 1024 * 1024 && Metrics.MaterialSourceBytes <= 128ull * 1024 * 1024 &&
                    Metrics.MaterialPreparationBytes <= 16ull * 1024 * 1024, "blend preparation respects existing residency and candidate bounds");
                if (Metrics.TerrainBlendDrawCalls) break;
            }
            const auto Ready = EditorViewportRendererTestAccess::Metrics(View);
            Write(Name + "-Blend-Fallback.ppm", Fallback);
            Write(Name + "-Blend-Last.ppm", Complete);
            Require(Ready.TerrainBlendPalettesReady == 1 && Ready.TerrainBlendDrawCalls > 0 &&
                Ready.TerrainBlendUnsupportedPalettes == 0, "fixture must exercise completed GPU arrays and the typed shader, never count fallback as success");
            const auto Visible=View.GetVisualDiagnostics();
            Require(Visible.BoundedPreparation && Visible.TerrainBlendPalettesReady==1 &&
                Visible.TerrainBlendDrawCalls==Ready.TerrainBlendDrawCalls &&
                Visible.TerrainBlendPaletteBytes==Ready.TerrainBlendPaletteBytes && Visible.TerrainBlendUnsupportedPalettes==0,
                "public viewport diagnostics describe actual palette readiness and typed draws");
            Require(Complete.RgbPixels != Fallback.RgbPixels, "completed textured material blending visibly differs from supported tint fallback");
            Write(Name + "-Blend-Complete.ppm", Complete);

            auto Painted = *Sources[0];
            // Keep contour-vertex classifications and geometry fixed: the GPU
            // must respond to the immutable influence field, not legacy tuples.
            for(auto &Id:Painted.MaterialField) if(Id) Id=Id==3?1:Id+1;
            auto [Mesh, Draw] = Make(0, 2, Painted);
            auto Update = Publish(Configuration, Id++);
            Update->MeshRemoves.push_back({{500, 1, RenderMeshDomain::Terrain}});
            Update->MeshCreates.push_back(std::move(Mesh));
            auto PaintedDraws = std::make_shared<RenderTerrainDraws>(*Draws); PaintedDraws->front() = std::move(Draw);
            if(Transitions){auto Slave=*Sources[1];auto Attachment=std::make_shared<SurfaceMaterialTransitions>(*Slave.MaterialTransitions);
                auto Master=std::make_shared<SurfaceMaterialField>();Master->Direct.reserve(GetSurfaceMaterialFieldSize(Painted));
                for(std::size_t I=0;I<GetSurfaceMaterialFieldSize(Painted);++I)Master->Direct.push_back(GetSurfaceMaterial(Painted,I));Attachment->Views[0].Field=std::move(Master);Slave.MaterialTransitions=std::move(Attachment);
                auto [NextMesh,NextDraw]=Make(1,2,Slave);Update->MeshRemoves.push_back({{501,1,RenderMeshDomain::Terrain}});Update->MeshCreates.push_back(std::move(NextMesh));PaintedDraws->at(1)=std::move(NextDraw);
            }
            Update->TerrainDraws = PaintedDraws;
            const auto Repaint = View.Capture(Update);
            Require(Repaint.RgbPixels != Complete.RgbPixels, "native halo repaint must visibly change fields with fixed vertex labels and geometry");
            Write(Name + "-Blend-Repaint.ppm", Repaint);

            // A texture revision cancels stale candidate work. The previous complete
            // immutable palette remains visible until all replacement channels submit.
            // Repaint rotates the visible west surface from IDs1/2 to2/3.
            // The transition east base is also3, so revising ID1 would test
            // an unused texture and correctly leave the image unchanged.
            const auto &RevisedTexture = Textures[Transitions ? 5u : 0u];
            auto Changed = std::make_shared<std::vector<std::uint8_t>>(*RevisedTexture.Pixels);
            for (std::size_t Pixel = 0; Pixel < Changed->size(); Pixel += 4) { (*Changed)[Pixel] = 220; (*Changed)[Pixel + 1] = 40; }
            auto Revision = Publish(Configuration, Id++);
            Revision->TextureUpdates.push_back({RevisedTexture.Texture, 2, 0, 0, 128, 128, Changed});
            const auto Pending = View.Capture(Revision);
            Require(Pending.RgbPixels == Repaint.RgbPixels, "incomplete replacement must not expose mixed texture revisions");
            auto Newest = std::make_shared<std::vector<std::uint8_t>>(*Changed);
            for (std::size_t Pixel = 0; Pixel < Newest->size(); Pixel += 4) { (*Newest)[Pixel] = 40; (*Newest)[Pixel + 2] = 230; }
            auto Supersede = Publish(Configuration, Id++);
            Supersede->TextureUpdates.push_back({RevisedTexture.Texture, 3, 0, 0, 128, 128, Newest});
            auto Revised = View.Capture(Supersede);
            for (unsigned Attempt = 0; Attempt < 96 && Revised.RgbPixels == Repaint.RgbPixels; ++Attempt)
                Revised = View.Capture(Publish(Configuration, Id++));
            Require(Revised.RgbPixels != Repaint.RgbPixels, "latest texture revision must replace the old complete palette after bounded work");
            Write(Name + "-Blend-Revision.ppm", Revised);
            std::cout << "[Render:TerrainBlend] " << Name << " native arrays, PBR maps, negative boundary, repaint and stale revision passed; bytes="
                << EditorViewportRendererTestAccess::Metrics(View).TerrainBlendPaletteBytes << '\n';
        }
        if(Transitions)RunMaterialMassProbe(Output,Palette,Textures);
    }
}
