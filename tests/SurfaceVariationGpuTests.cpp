// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include <SDL3/SDL.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/ext/matrix_clip_space.hpp>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace gargantuan {
    struct EditorViewportRendererTestAccess {
        static SDLRendererMetrics Metrics(const EditorViewportRenderer &Value) { return Value.GetMetricsForTesting(); }
    };
}
namespace {
    using namespace gargantuan;
    constexpr unsigned Width = 256, Height = 192, ImageSize = 32;
    void Require(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); }
    void WriteSurfaceFrame(const std::filesystem::path &Path, const EditorViewportFrame &Frame) {
        std::ofstream Stream(Path,std::ios::binary);
        Stream << "P6\n" << Frame.Width << ' ' << Frame.Height << "\n255\n";
        Stream.write(reinterpret_cast<const char *>(Frame.RgbPixels.data()),Frame.RgbPixels.size());
        Require(bool(Stream), "Could not write surface variation evidence");
    }
    struct PixelDifference {
        std::size_t Changed=0;
        unsigned MinX=Width,MinY=Height,MaxX=0,MaxY=0;
        double MeanAbsolute=0;
    };
    PixelDifference ComparePixels(const EditorViewportFrame &Reference,const EditorViewportFrame &Current) {
        Require(Reference.Width==Current.Width && Reference.Height==Current.Height &&
            Reference.RgbPixels.size()==Current.RgbPixels.size(),"Held Terrain frame dimensions changed");
        PixelDifference Result;
        std::uint64_t Sum=0;
        for(unsigned Y=0;Y<Current.Height;++Y)for(unsigned X=0;X<Current.Width;++X) {
            const auto At=(std::size_t(Y)*Current.Width+X)*3;
            bool Changed=false;
            for(unsigned Channel=0;Channel<3;++Channel) {
                const auto Difference=std::abs(int(Current.RgbPixels[At+Channel])-int(Reference.RgbPixels[At+Channel]));
                Sum+=Difference; Changed|=Difference!=0;
            }
            if(Changed) {
                ++Result.Changed; Result.MinX=std::min(Result.MinX,X);Result.MinY=std::min(Result.MinY,Y);
                Result.MaxX=std::max(Result.MaxX,X+1);Result.MaxY=std::max(Result.MaxY,Y+1);
            }
        }
        if(!Result.Changed) Result.MinX=Result.MinY=0;
        Result.MeanAbsolute=double(Sum)/Current.RgbPixels.size();
        return Result;
    }
    void CheckRotationBasis() {
        for(unsigned Index=0;Index<8;++Index) {
            const double Angle=Index*3.14159265358979323846/4;
            const auto Rotate=[&](glm::dvec2 Value,bool Inverse=false) {
                const double C=std::cos(Angle),S=std::sin(Angle)*(Inverse?-1:1);
                return glm::dvec2(C*Value.x-S*Value.y,S*Value.x+C*Value.y);
            };
            const glm::dvec2 Ramp{.3,-.4},Dx{.031,-.012},Point{.28,.61};
            const auto Expected=Rotate(Ramp,true);
            const auto Height=[&](glm::dvec2 At){return glm::dot(Ramp,Rotate(At));};
            constexpr double Epsilon=1e-5;
            const glm::dvec2 Measured{
                (Height(Point+glm::dvec2(Epsilon,0))-Height(Point-glm::dvec2(Epsilon,0)))/(2*Epsilon),
                (Height(Point+glm::dvec2(0,Epsilon))-Height(Point-glm::dvec2(0,Epsilon)))/(2*Epsilon)};
            Require(glm::length(Expected-Measured)<1e-9,"Rotated normal tangent basis disagrees with a finite-difference height ramp");
            Require(glm::length(Rotate(Expected)-Ramp)<1e-12,"Source tangent vector does not invert its proper UV rotation");
            Require(std::abs(glm::dot(Rotate(Dx),Rotate(Dx))-glm::dot(Dx,Dx))<1e-12,
                "Proper UV rotation changed the texture footprint magnitude");
            Require(Rotate(glm::dvec2(0),true)==glm::dvec2(0),"Flat normal acquired a tangent component under UV rotation");
        }
    }
    bool ObserveHeld(EditorViewportRenderer &Renderer,const std::shared_ptr<RenderPublication> &Packet,
        const EditorViewportFrame &Reference,const std::filesystem::path &Output,const std::string &Arm) {
        std::ofstream Csv;
        if(!Output.empty()) {
            WriteSurfaceFrame(Output/(Arm+"-reference.ppm"),Reference);
            Csv.open(Output/(Arm+"-held.csv"));
            Csv<<"Frame,ReferenceChangedPixels,PriorChangedPixels,MinX,MinY,MaxXExclusive,MaxYExclusive,MeanAbsoluteRgb,TextureCreations,TextureReleases,UploadedBytes,PipelineCreations,TerrainReady,TerrainBytes,PreparationBytes,TerrainDrawCalls\n";
        }
        const auto Row=[&](int Frame,const PixelDifference &Difference,const PixelDifference &Prior) {
            const auto Metrics=EditorViewportRendererTestAccess::Metrics(Renderer);
            const auto State=Renderer.GetVisualDiagnostics();
            if(Csv.is_open()) Csv<<Frame<<','<<Difference.Changed<<','<<Prior.Changed<<','<<Difference.MinX<<','<<Difference.MinY<<','
                <<Difference.MaxX<<','<<Difference.MaxY<<','<<Difference.MeanAbsolute<<','<<Metrics.TextureCreations<<','
                <<Metrics.TextureReleases<<','<<Metrics.UploadedBytes<<','<<Metrics.PipelineCreations<<','
                <<State.TerrainBlendPalettesReady<<','<<State.TerrainBlendPaletteBytes<<','<<State.MaterialPreparationBytes<<','<<State.TerrainBlendDrawCalls<<'\n';
            if(Difference.Changed) std::cout<<"[Renderer:SurfaceHeld] Arm="<<Arm<<" Frame="<<Frame<<" ChangedPixels="<<Difference.Changed
                <<" PriorChangedPixels="<<Prior.Changed<<" Bounds="<<Difference.MinX<<','<<Difference.MinY<<','<<Difference.MaxX<<','<<Difference.MaxY
                <<" MeanAbsoluteRgb="<<Difference.MeanAbsolute<<" TextureCreations="<<Metrics.TextureCreations<<" UploadedBytes="<<Metrics.UploadedBytes
                <<" Ready="<<State.TerrainBlendPalettesReady<<" PreparationBytes="<<State.MaterialPreparationBytes<<'\n';
        };
        const auto NoDifference=ComparePixels(Reference,Reference);
        Row(-1,NoDifference,NoDifference);
        bool Stable=true,RetainedDifference=false;
        auto Prior=Reference;
        for(unsigned Frame=0;Frame<16;++Frame) {
            const auto Current=Renderer.Capture(Packet);
            const auto Difference=ComparePixels(Reference,Current),PriorDifference=ComparePixels(Prior,Current);
            Row(static_cast<int>(Frame),Difference,PriorDifference);
            if(Difference.Changed) {
                Stable=false;
                if(!RetainedDifference && !Output.empty()) {
                    WriteSurfaceFrame(Output/(Arm+"-first-diff.ppm"),Current);
                    WriteSurfaceFrame(Output/(Arm+"-prior-to-first-diff.ppm"),Prior);
                    RetainedDifference=true;
                }
            }
            Prior=Current;
        }
        if(Csv.is_open()) {Csv.flush();Require(bool(Csv),"Could not retain held Terrain metric evidence");}
        return Stable;
    }
    std::shared_ptr<RenderPublication> Scene(bool Constant, bool Projected = true, bool Repeat = true, unsigned Role = 0) {
        auto Result = std::make_shared<RenderPublication>();
        Result->Id=1; Result->FullResync=true;
        Result->Frame.ViewportWidth=Width; Result->Frame.ViewportHeight=Height;
        const auto Input=MakeLookAtRenderCameraInput({6,5,8},{0,0,0},{0,1,0},55);
        auto &Camera=Result->Frame.Camera;
        Camera.Position=Input.Position; Camera.LookDirection=glm::normalize(Input.LookDirection);
        Camera.RightDirection=glm::normalize(glm::cross(Camera.LookDirection,Input.UpDirection));
        Camera.UpDirection=glm::cross(Camera.RightDirection,Camera.LookDirection); Camera.VerticalFieldOfView=55;
        Camera.ViewMatrix=glm::lookAt(Camera.Position,Camera.Position+Camera.LookDirection,Camera.UpDirection);
        Camera.ProjectionMatrix=glm::perspectiveRH_ZO(glm::radians(55.f),float(Width)/Height,Camera.NearPlane,Camera.FarPlane);
        Camera.ViewProjectionMatrix=Camera.ProjectionMatrix*Camera.ViewMatrix;
        auto &Environment=Result->Frame.Environment;
        Environment.SunDirection=glm::normalize(glm::vec3(.5f,1,.3f)); Environment.SunIntensity=1;
        Environment.AmbientColor={.15f,.15f,.15f};
        auto Pixels=std::make_shared<std::vector<std::uint8_t>>(ImageSize*ImageSize*4);
        for(unsigned Y=0;Y<ImageSize;++Y)for(unsigned X=0;X<ImageSize;++X) {
            const auto At=(Y*ImageSize+X)*4;
            const auto Value=Constant ? 128u : ((X/4+Y/8)%2 ? 210u : 45u);
            (*Pixels)[At]=static_cast<std::uint8_t>(Value);
            (*Pixels)[At+1]=static_cast<std::uint8_t>(Value);
            (*Pixels)[At+2]=static_cast<std::uint8_t>(Value); (*Pixels)[At+3]=255;
            if(Role==1) {
                (*Pixels)[At]=Constant ? 128 : static_cast<std::uint8_t>(X<16 ? 80 : 176);
                (*Pixels)[At+1]=128; (*Pixels)[At+2]=240;
            }
        }
        const RenderTextureIdentity Texture{781,1};
        Result->TextureCreates.push_back({Texture,1,ImageSize,ImageSize,RenderTextureFormat::Rgba8Unorm,Pixels});
        RenderObjectCreate Object;
        Object.Item.Object={751,1}; Object.Item.Geometry=RenderGeometry::Block;
        Object.Item.ModelMatrix=glm::scale(glm::mat4(1),{12,.3f,12});
        Object.Item.InverseModelMatrix=glm::inverse(Object.Item.ModelMatrix);
        Object.Material.ShadingModel=RenderShadingModel::MetallicRoughness;
        Object.Material.Roughness=.7f; Object.Material.WorldTextureScale=Projected ? .65f : 0;
        if(Role==0) Object.Material.BaseColorTexture=Texture;
        else if(Role==1) Object.Material.NormalTexture=Texture;
        else if(Role==2) Object.Material.MetallicRoughnessTexture=Texture;
        else if(Role==3) Object.Material.OcclusionTexture=Texture;
        else { Object.Material.EmissiveTexture=Texture; Object.Material.EmissiveFactor={1,1,1}; }
        const auto Slot=Role==3 ? RenderMaterialTextureSlot::Occlusion : Role==4 ? RenderMaterialTextureSlot::Emissive : static_cast<RenderMaterialTextureSlot>(Role);
        if(!Repeat) Object.Material.TextureSamplers[static_cast<std::size_t>(Slot)].WrapU=RenderTextureWrap::ClampToEdge;
        Result->Creates.push_back(Object);
        return Result;
    }
    std::shared_ptr<RenderPublication> TerrainScene(unsigned Role=0) {
        auto Result=Scene(false,true,true,Role);
        Result->Frame.BoundedVisualPreparation=true;
        auto Draw=Result->Creates.front();
        Result->Creates.clear();
        const RenderMeshIdentity Identity{991,1,RenderMeshDomain::Terrain};
        Draw.Mesh=Identity;
        Draw.Item.ModelMatrix=glm::translate(glm::mat4(1),{-6,0,-6})*glm::scale(glm::mat4(1),{.375f,1,.375f});
        Draw.Item.InverseModelMatrix=glm::inverse(Draw.Item.ModelMatrix);
        auto Vertices=std::make_shared<std::vector<RenderVertex>>(4);
        (*Vertices)[0].Position={0,0,0}; (*Vertices)[1].Position={32,0,0};
        (*Vertices)[2].Position={0,0,32}; (*Vertices)[3].Position={32,0,32};
        for(auto &Vertex:*Vertices) Vertex.TextureCoordinate={.5f,.5f};
        auto Palette=std::make_shared<RenderTerrainBlendPalette>();
        Palette->Layers.push_back({1,Draw.Material});
        auto Second=Draw.Material;
        Second.WorldTextureScale=1.1f; Second.BaseColorFactor={.3f,.65f,1,1};
        Palette->Layers.push_back({2,Second});
        auto Field=std::make_shared<std::vector<std::uint8_t>>(35*35);
        for(unsigned Z=0;Z<35;++Z)for(unsigned X=0;X<35;++X)
            (*Field)[Z*35+X]=static_cast<std::uint8_t>((X/5+Z/7)%2);
        auto Blend=std::make_shared<RenderTerrainBlend>();
        Blend->Palette=Palette; Blend->MaterialField=Field; Blend->MaterialExtent={35,1,35};
        Blend->MaterialMode=TerrainMaterialFieldMode::SurfaceLayersV1;
        Blend->Ranges.push_back({0,6,{0,1,0},2});
        RenderMeshCreate Mesh;
        Mesh.Mesh=Identity; Mesh.TopologyRevision=1; Mesh.VertexRevision=1;
        Mesh.Vertices=Vertices; Mesh.Indices=std::make_shared<const std::vector<std::uint32_t>>(std::initializer_list<std::uint32_t>{0,2,1,1,2,3});
        Mesh.Bounds={{0,0,0},{32,0,32}}; Mesh.TerrainBlend=Blend;
        Result->MeshCreates.push_back(Mesh);
        Result->TerrainDraws=std::make_shared<const RenderTerrainDraws>(RenderTerrainDraws{Draw});
        return Result;
    }
    std::shared_ptr<RenderPublication> ConstantNormalScene(bool Tilted,bool Terrain=false) {
        auto Result=Terrain?TerrainScene(1):Scene(true,true,true,1);
        auto Pixels=std::make_shared<std::vector<std::uint8_t>>(ImageSize*ImageSize*4);
        for(std::size_t At=0;At<Pixels->size();At+=4) {
            // UNORM cannot represent .5 exactly: the near-flat control permits
            // only its sub-degree quantization difference, not a visible tilt.
            (*Pixels)[At]=Tilted?218:128;(*Pixels)[At+1]=128;
            (*Pixels)[At+2]=Tilted?218:255;(*Pixels)[At+3]=255;
        }
        Result->TextureCreates.front().Pixels=Pixels;
        if(!Terrain) Result->Creates.front().Material.Roughness=1;
        Result->Frame.Environment.SunDirection=glm::normalize(glm::vec3(.2f,1,.8f));
        Result->Frame.Environment.AmbientColor={0,0,0};
        return Result;
    }
}
int main(int Argc,char **Argv) {
#ifdef _WIN32
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
#endif
    try {
        using namespace gargantuan;
        std::filesystem::path Output;
        if(Argc==2){Output=Argv[1];std::filesystem::create_directories(Output);}
        CheckRotationBasis();
        if(!SDL_InitSubSystem(SDL_INIT_VIDEO))throw std::runtime_error(SDL_GetError());
        struct Guard {~Guard(){SDL_QuitSubSystem(SDL_INIT_VIDEO);}} GuardValue;
        EditorViewportRenderer Renderer(Width,Height);
        RenderEffectsQuality Quality;
        const auto Packet=Scene(false);
        const auto Original=Renderer.Capture(Packet);
        const auto Before=EditorViewportRendererTestAccess::Metrics(Renderer);
        Quality.SurfaceVariation=true; Renderer.SetEffectsQuality(Quality);
        const auto Varied=Renderer.Capture(Packet);
        const auto After=EditorViewportRendererTestAccess::Metrics(Renderer);
        Require(Original.RgbPixels!=Varied.RgbPixels,"Opted world projection did not vary a repeated texture");
        Require(After.TextureCreations==Before.TextureCreations && After.TextureReleases==Before.TextureReleases,
            "Surface sampling variation allocated or retired texture resources");
        Require(Renderer.Capture(Packet).RgbPixels==Varied.RgbPixels,"Held surface sampling changed with time/history");
        Quality.SurfaceVariation=false; Renderer.SetEffectsQuality(Quality);
        Require(Renderer.Capture(Packet).RgbPixels==Original.RgbPixels,"Surface opt-out did not restore exact original mapping");
        for(const auto &Control : {Scene(true),Scene(false,false),Scene(false,true,false)}) {
            EditorViewportRenderer Check(Width,Height);
            const auto Off=Check.Capture(Control);
            const auto BeforeControl=EditorViewportRendererTestAccess::Metrics(Check);
            Quality.SurfaceVariation=true; Check.SetEffectsQuality(Quality);
            const auto On=Check.Capture(Control);
            Require(Off.RgbPixels==On.RgbPixels,"Constant, UV-only or incompatible-wrap control changed under surface variation");
            if(Control->Creates.front().Material.WorldTextureScale==0 ||
                Control->Creates.front().Material.TextureSamplers[0].WrapU!=RenderTextureWrap::Repeat) {
                const auto AfterControl=EditorViewportRendererTestAccess::Metrics(Check);
                Require(AfterControl.PipelineCreations==BeforeControl.PipelineCreations &&
                    AfterControl.ShaderCreations==BeforeControl.ShaderCreations,
                    "UV-only or incompatible surface created an unused optional pipeline");
            }
        }
        for(unsigned Role=1;Role<5;++Role) {
            EditorViewportRenderer Check(Width,Height);
            const auto Control=Scene(false,true,true,Role);
            const auto Off=Check.Capture(Control);
            Quality.SurfaceVariation=true; Check.SetEffectsQuality(Quality);
            const auto On=Check.Capture(Control);
            Require(Off.RgbPixels!=On.RgbPixels,"A non-color PBR role did not follow the varied mapping");
            Require(Check.Capture(Control).RgbPixels==On.RgbPixels,"A PBR role varied without a camera or scene change");
        }
        for(bool Terrain:{false,true})for(bool Tilted:{false,true}) {
            EditorViewportRenderer Check(Width,Height);
            auto Control=ConstantNormalScene(Tilted,Terrain);
            if(Terrain) {
                const auto Initial=Control;
                (void)Check.Capture(Initial);
                bool Ready=false;
                for(unsigned Attempt=0;Attempt<64;++Attempt) {
                    Control=std::make_shared<RenderPublication>();Control->Id=Attempt+2;Control->BaseId=Attempt+1;
                    Control->Frame=Initial->Frame;(void)Check.Capture(Control);
                    const auto State=Check.GetVisualDiagnostics();
                    if(State.TerrainBlendPalettesReady && State.TerrainBlendDrawCalls && !State.MaterialPreparationBytes) {Ready=true;break;}
                }
                Require(Ready,"Normal-map Terrain fixture failed bounded readiness");
            }
            const auto Off=Check.Capture(Control);
            const auto BeforeNormal=EditorViewportRendererTestAccess::Metrics(Check);
            Quality.SurfaceVariation=true;Check.SetEffectsQuality(Quality);
            const auto On=Check.Capture(Control);
            const auto Difference=ComparePixels(Off,On);
            if(Tilted) {
                // Translation of a constant texture cannot produce a broad
                // lighting change. Properly reoriented tangent normals can.
                Require(Difference.Changed>Width*Height/20 && Difference.MeanAbsolute>2,
                    "Constant tilted normal did not rotate with the sampled source basis");
            }else {
                Require(Difference.MeanAbsolute<.5,"Near-flat UNORM normal gained visible orientation under rotated mapping");
            }
            Require(Check.Capture(Control).RgbPixels==On.RgbPixels,"Rotated normal changed at a held camera");
            const auto AfterNormal=EditorViewportRendererTestAccess::Metrics(Check);
            Require(BeforeNormal.TextureCreations==AfterNormal.TextureCreations && BeforeNormal.TextureReleases==AfterNormal.TextureReleases,
                "Rotated normal mapping created or retired textures");
            Quality.SurfaceVariation=false;Check.SetEffectsQuality(Quality);
            Require(Check.Capture(Control).RgbPixels==Off.RgbPixels,"Rotated-normal opt-out failed exact original restoration");
            if(!Output.empty()) {
                const std::string Prefix=Terrain?"terrain-normal-":"normal-";
                WriteSurfaceFrame(Output/(Prefix+(Tilted?"tilted-off.ppm":"flat-off.ppm")),Off);
                WriteSurfaceFrame(Output/(Prefix+(Tilted?"tilted-on.ppm":"flat-on.ppm")),On);
            }
        }
        {
            EditorViewportRenderer Check(Width,Height);
            const auto Initial=TerrainScene();
            (void)Check.Capture(Initial);
            std::shared_ptr<RenderPublication> Held;
            bool Ready=false;
            for(unsigned Attempt=0;Attempt<64;++Attempt) {
                Held=std::make_shared<RenderPublication>(); Held->Id=Attempt+2; Held->BaseId=Attempt+1;
                Held->Frame=Initial->Frame;
                (void)Check.Capture(Held);
                const auto State=Check.GetVisualDiagnostics();
                if(State.TerrainBlendPalettesReady && State.TerrainBlendDrawCalls && !State.MaterialPreparationBytes) {Ready=true;break;}
            }
            Require(Ready,"Mixed Terrain palette did not become ready within the bounded fixture warmup");
            const auto Off=Check.Capture(Held);
            const bool OffStable=ObserveHeld(Check,Held,Off,Output,"terrain-off");
            const auto BeforeTerrain=EditorViewportRendererTestAccess::Metrics(Check);
            Quality.SurfaceVariation=true; Check.SetEffectsQuality(Quality);
            const auto On=Check.Capture(Held);
            Require(On.RgbPixels!=Off.RgbPixels,"Ready mixed Terrain did not use optional varied sampling");
            const bool OnStable=ObserveHeld(Check,Held,On,Output,"terrain-on");
            const auto AfterTerrain=EditorViewportRendererTestAccess::Metrics(Check);
            Require(BeforeTerrain.TextureCreations==AfterTerrain.TextureCreations &&
                BeforeTerrain.TextureReleases==AfterTerrain.TextureReleases,"Terrain variation allocated or retired textures");
            Quality.SurfaceVariation=false; Check.SetEffectsQuality(Quality);
            Require(OffStable,"Held nonuniform Terrain changed with surface variation disabled");
            Require(OnStable,"Held nonuniform Terrain changed with optional explicit-gradient sampling");
            Require(Check.Capture(Held).RgbPixels==Off.RgbPixels,"Terrain opt-out did not restore the original specialized pipeline");
            if(!Output.empty()){WriteSurfaceFrame(Output/"terrain-off.ppm",Off);WriteSurfaceFrame(Output/"terrain-on.ppm",On);}
        }
        if(!Output.empty()){WriteSurfaceFrame(Output/"surface-off.ppm",Original);WriteSurfaceFrame(Output/"surface-on.ppm",Varied);}
        std::cout<<"[Renderer:SurfaceVariation] constant=true optOut=true uvFallback=true wrapFallback=true noTextureAllocation=true allRoles=true held=true mixedTerrainHeld=true lazyPipelines=true rotationBasis=true constantNormalRotation=true flatNormal=true\n";
        return 0;
    }catch(const std::exception &Error){std::cerr<<"[Renderer:SurfaceVariation] "<<Error.what()<<'\n';return 1;}
}
