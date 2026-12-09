#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "TemporalReference.hpp"
#include <SDL3/SDL.h>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace gargantuan {
struct EditorViewportRendererTestAccess {
    static SDLRendererMetrics Metrics(const EditorViewportRenderer &View) { return View.GetMetricsForTesting(); }
};
}
using namespace gargantuan;
using Json=nlohmann::json;
namespace {
void Require(bool Value,const char *Text) { if(!Value) throw std::runtime_error(Text); }
void Save(const std::filesystem::path &Path,const EditorViewportFrame &Image) {
    std::ofstream Out(Path,std::ios::binary);Out<<"P6\n"<<Image.Width<<' '<<Image.Height<<"\n255\n";
    Out.write(reinterpret_cast<const char*>(Image.RgbPixels.data()),Image.RgbPixels.size());Require(bool(Out),"capture write failed");
}
RenderFrameState Frame(unsigned Size,float X=0) {
    RenderFrameState Result{.ViewportWidth=Size,.ViewportHeight=Size};
    auto &Camera=Result.Camera;Camera.Position={X,0,8};Camera.LookDirection={0,0,-1};Camera.RightDirection={1,0,0};Camera.UpDirection={0,1,0};
    Camera.VerticalFieldOfView=50;Camera.NearPlane=.1f;Camera.FarPlane=100;
    Camera.ViewMatrix=glm::lookAtRH(Camera.Position,Camera.Position+Camera.LookDirection,Camera.UpDirection);
    Camera.ProjectionMatrix=glm::perspectiveRH_ZO(glm::radians(50.f),1.f,.1f,100.f);
    Camera.ViewProjectionMatrix=Camera.ProjectionMatrix*Camera.ViewMatrix;
    Result.Environment.AmbientColor={0,0,0};Result.Environment.SunIntensity=0;Result.Environment.IblIntensity=0;
    Result.Environment.EnvironmentColor={0,0,0};return Result;
}
struct Scene {
    RenderMeshCreate Mesh;
    RenderObjectCreate Object;
    Scene() {
        auto Vertices=std::make_shared<std::vector<RenderVertex>>();auto Indices=std::make_shared<std::vector<std::uint32_t>>();
        const auto Quad=[&](glm::vec2 Center,glm::vec2 Along,float HalfWidth) {
            const auto Cross=glm::normalize(glm::vec2(-Along.y,Along.x))*HalfWidth;
            const auto Start=std::uint32_t(Vertices->size());
            for(const auto P:{Center-Along-Cross,Center+Along-Cross,Center+Along+Cross,Center-Along+Cross})
                Vertices->push_back({.Position={P.x,P.y,0},.Normal={0,0,1}});
            for(auto I:{0u,1u,2u,0u,2u,3u})Indices->push_back(Start+I);
        };
        for(int I=0;I<23;++I)Quad({-2.6f+I*.23f,0},{.39f,2.5f},.007f+(I%4)*.006f);
        Quad({0,-1.7f},{2.6f,.24f},.045f);
        Mesh={{700,1},1,1,Vertices,Indices,{{-3.2f,-2.7f,-.01f},{3.2f,2.7f,.01f}}};
        Object.Item.Object={701,1};Object.Item.CastShadow=false;Object.Mesh=Mesh.Mesh;
        Object.Material.ShadingModel=RenderShadingModel::MetallicRoughness;
        Object.Material.BaseColorFactor={0,0,0,1};Object.Material.EmissiveFactor={1,1,1};Object.Material.DoubleSided=true;
    }
    std::shared_ptr<RenderPublication> Packet(unsigned Size,unsigned Id,float X=0,bool Full=false,float Move=0) const {
        auto P=std::make_shared<RenderPublication>();P->Id=Id;P->BaseId=Full?0:Id-1;P->FullResync=Full;P->Frame=Frame(Size,X);
        if(Full){P->EnvironmentChanged=true;P->MeshCreates={Mesh};P->Creates={Object};}
        if(Move!=0) {
            auto Item=Object.Item;Item.ModelMatrix=glm::translate(glm::mat4(1),{Move,0,0});Item.InverseModelMatrix=glm::inverse(Item.ModelMatrix);
            P->Updates.push_back({Item.Object,RenderUpdateDomain::Transform,Item,Object.Mesh,Object.Material,true});
        }
        return P;
    }
};
double Error(const EditorViewportFrame &Image,const EditorViewportFrame &Reference,unsigned Scale=1) {
    Require(Reference.Width==Image.Width*Scale && Reference.Height==Image.Height*Scale,"reference extent mismatch");
    double Sum=0;
    for(unsigned Y=0;Y<Image.Height;++Y)for(unsigned X=0;X<Image.Width;++X)for(unsigned C=0;C<3;++C) {
        double Value=0;
        for(unsigned DY=0;DY<Scale;++DY)for(unsigned DX=0;DX<Scale;++DX)
            Value+=Reference.RgbPixels[((Y*Scale+DY)*Reference.Width+X*Scale+DX)*3+C];
        Sum+=std::abs(Image.RgbPixels[(Y*Image.Width+X)*3+C]-Value/(Scale*Scale));
    }
    return Sum/Image.RgbPixels.size();
}
EditorViewportFrame LinearReference(const EditorViewportRadianceFrame &High,unsigned Scale) {
    EditorViewportFrame Result;Result.Width=High.Width/Scale;Result.Height=High.Height/Scale;
    Result.RgbPixels.resize(std::size_t(Result.Width)*Result.Height*3);
    for(unsigned Y=0;Y<Result.Height;++Y)for(unsigned X=0;X<Result.Width;++X)for(unsigned C=0;C<3;++C) {
        double Sum=0;
        for(unsigned DY=0;DY<Scale;++DY)for(unsigned DX=0;DX<Scale;++DX)
            Sum+=High.RgbaPixels[((Y*Scale+DY)*High.Width+X*Scale+DX)*4+C];
        const double Linear=std::clamp(Sum/(Scale*Scale),0.,65504.);
        const double Display=std::clamp((Linear*(2.51*Linear+.03))/(Linear*(2.43*Linear+.59)+.14),0.,1.);
        const double Encoded=Display<=.0031308?Display*12.92:1.055*std::pow(Display,1./2.4)-.055;
        Result.RgbPixels[(Y*Result.Width+X)*3+C]=std::uint8_t(std::lround(std::clamp(Encoded,0.,1.)*255));
    }
    return Result;
}
double ResidualChange(const EditorViewportFrame &Image,const EditorViewportFrame &Reference,
                      const EditorViewportFrame &Previous,const EditorViewportFrame &PreviousReference) {
    if(Previous.RgbPixels.empty())return 0;
    double Sum=0;
    for(std::size_t I=0;I<Image.RgbPixels.size();++I)
        Sum+=std::abs((int(Image.RgbPixels[I])-Reference.RgbPixels[I])-(int(Previous.RgbPixels[I])-PreviousReference.RgbPixels[I]));
    return Sum/Image.RgbPixels.size();
}
EditorViewportFrame EncodedReference(const EditorViewportFrame &High,unsigned Scale) {
    EditorViewportFrame Low;Low.Width=High.Width/Scale;Low.Height=High.Height/Scale;
    Low.RgbPixels.resize(std::size_t(Low.Width)*Low.Height*3);
    for(unsigned Y=0;Y<Low.Height;++Y)for(unsigned X=0;X<Low.Width;++X)for(unsigned C=0;C<3;++C) {
        unsigned Sum=0;for(unsigned DY=0;DY<Scale;++DY)for(unsigned DX=0;DX<Scale;++DX)
            Sum+=High.RgbPixels[((Y*Scale+DY)*High.Width+X*Scale+DX)*3+C];
        Low.RgbPixels[(Y*Low.Width+X)*3+C]=std::uint8_t(std::lround(double(Sum)/(Scale*Scale)));
    }
    return Low;
}
void Quality(const std::filesystem::path &Output,unsigned Size,bool LinearHDR) {
    EditorViewportRenderer Off(Size,Size),Fxaa(Size,Size),Taa(Size,Size),Reference(Size*4,Size*4);
    std::unique_ptr<EditorViewportRenderer> TiledReference;
    std::uint64_t TileSequence=0;
    if(LinearHDR)TiledReference=std::make_unique<EditorViewportRenderer>(Size,Size);
    PlayerGraphicsSettings Settings;Settings.Antialiasing="Off";Off.SetGraphicsQuality(Settings);Reference.SetGraphicsQuality(Settings);
    Settings.Antialiasing="FXAA";Fxaa.SetGraphicsQuality(Settings);Settings.Antialiasing="TAA";Taa.SetGraphicsQuality(Settings);
    if(TiledReference){auto RawSettings=Settings;RawSettings.Antialiasing="Off";TiledReference->SetGraphicsQuality(RawSettings);}
    Scene Data;Json Rows=Json::array();unsigned Id=0;
    double StaticOff=0,StaticFxaa=0,StaticTaa=0;unsigned StaticCount=0;
    double LinearOff=0,LinearFxaa=0,LinearTaa=0;
    EditorViewportFrame PreviousOff,PreviousFxaa,PreviousTaa,PreviousReference;
    for(unsigned I=0;I<48;++I) {
        const bool Moving=I>=24;const float CameraX=Moving?float(I-24)*.013f:0;
        auto Packet=Data.Packet(Size,++Id,CameraX,I==0);
        auto High=Data.Packet(Size*4,Id,CameraX,I==0);
        const auto A=Off.Capture(Packet),B=Fxaa.Capture(Packet),C=Taa.Capture(Packet),R=Reference.Capture(High);
        auto Linear=EncodedReference(R,4);
        if(LinearHDR) {
            const auto Canonical=Data.Packet(Size,1,CameraX,true);
            const auto Raw=CaptureTemporalReference(*TiledReference,*Canonical,Size,4,TileSequence);
            Linear=LinearReference(Raw,4);const auto EncodedCheck=LinearReference(Raw,1);
            Require(Error(EncodedCheck,R)<=1.,"CPU reference tone-map/encoding differs from native reference");
        }
        Require(*std::max_element(A.RgbPixels.begin(),A.RgbPixels.end())>80,"quality fixture is empty/black");
        const auto M=EditorViewportRendererTestAccess::Metrics(Taa);
        const auto EA=Error(A,R,4),EB=Error(B,R,4),EC=Error(C,R,4);
        Rows.push_back({{"Frame",I},{"CameraX",CameraX},{"OffReferenceMAE",EA},{"FXAAReferenceMAE",EB},{"TAAReferenceMAE",EC},
            {"SelectedReferenceMAE",{{"Off",Error(A,Linear)},{"FXAA",Error(B,Linear)},{"TAA",Error(C,Linear)}}},
            {"ResidualChangeAfterReferenceMotion",{{"Off",ResidualChange(A,Linear,PreviousOff,PreviousReference)},
                {"FXAA",ResidualChange(B,Linear,PreviousFxaa,PreviousReference)},{"TAA",ResidualChange(C,Linear,PreviousTaa,PreviousReference)}}},
            {"TemporalPasses",M.TemporalPasses},{"HistoryValidFrames",M.TemporalValidHistoryFrames},{"HistoryBytes",M.TemporalHistoryBytes},
            {"MaskUploadBytes",M.TemporalMaskUploadBytes},{"CpuCapacityBytes",M.TemporalCpuCapacityBytes},{"SubmittedSequence",M.TemporalSubmittedSequence}});
        if(I>=16 && I<24){StaticOff+=EA;StaticFxaa+=EB;StaticTaa+=EC;LinearOff+=Error(A,Linear);LinearFxaa+=Error(B,Linear);LinearTaa+=Error(C,Linear);++StaticCount;}
        if(I==0||I==1||I==7||I==23||I==24||I==25||I==35||I==47) {
            const auto Prefix=std::to_string(I);Save(Output/(Prefix+"-Off.ppm"),A);Save(Output/(Prefix+"-FXAA.ppm"),B);Save(Output/(Prefix+"-TAA.ppm"),C);Save(Output/(Prefix+"-Reference4x.ppm"),R);
            Save(Output/(Prefix+(LinearHDR?"-ReferenceLinearHDR4x.ppm":"-ReferenceEncodedDown4x.ppm")),Linear);
        }
        PreviousOff=A;PreviousFxaa=B;PreviousTaa=C;PreviousReference=Linear;
    }
    const auto Metrics=EditorViewportRendererTestAccess::Metrics(Taa);
    Require(Metrics.TemporalPasses==48 && Metrics.TemporalValidHistoryFrames>=40,"TAA was unavailable or history never converged");
    Require(Metrics.TemporalHistoryBytes>0 && Metrics.TemporalHistoryBytes<=256ull*1024*1024,"temporal images outside bound");
    const auto OffMetrics=EditorViewportRendererTestAccess::Metrics(Off);
    Require(OffMetrics.TemporalPasses==0 && OffMetrics.TemporalMaskUploadBytes==0 && OffMetrics.TemporalHistoryBytes==0,"Off performs temporal work");
    Json Result={{"Adapter",Taa.GetGpuAdapter()},{"Backend",Taa.GetGpuBackend()},{"Frames",Rows},
        {"StaticReferenceMAE",{{"Off",StaticOff/StaticCount},{"FXAA",StaticFxaa/StaticCount},{"TAA",StaticTaa/StaticCount}}},
        {"NativeSize",Size},{"SelectedReferenceMode",LinearHDR?"LinearHDRBeforeToneMapping":"EncodedAfterToneMapping"},
        {"StaticSelectedReferenceMAE",{{"Off",LinearOff/StaticCount},{"FXAA",LinearFxaa/StaticCount},{"TAA",LinearTaa/StaticCount}}},
        {"SelectedReferenceScope",LinearHDR?"256native/1024linearHDR geometry-only cohort, stitchedfrom16off-axis256rawcaptures without changing productionCaptureRadiancecap. ActualHDR averaged BEFORE existingfilmic+sRGB; encodedwhole1024nativeRGBcrosscheck<=1 catches tile orientation/spacing. Sky/screen-spaceeffects excluded. ResidualChange subtractsreferencechange; zeroheldOffvariationdoesnotproveantialiasing.":"Original256native/1024encoded reference cohort retained. Encodedaveraging iscoverage diagnostic, notradiometric groundtruth; distinctaveragingstagecohorts remain separate."},
        {"ReferenceScope","Independently rendered4x linear-resolution unjittered emissive coverage reference, box-averaged encodedRGB; quality diagnostic, not radiance/GPU-time groundtruth."}};
    std::ofstream(Output/"Quality.json")<<Result.dump(2);
    std::cout<<"[Renderer:Temporal] static MAE Off="<<StaticOff/StaticCount<<" FXAA="<<StaticFxaa/StaticCount<<" TAA="<<StaticTaa/StaticCount<<'\n';
}
void MovingShadow(const std::filesystem::path &Output) {
    constexpr unsigned Size=256;EditorViewportRenderer Temporal(Size,Size),Off(Size,Size);
    PlayerGraphicsSettings Settings;Settings.Antialiasing="TAA";Temporal.SetGraphicsQuality(Settings);
    Settings.Antialiasing="Off";Off.SetGraphicsQuality(Settings);
    auto Base=Frame(Size);auto &Camera=Base.Camera;Camera.Position={3,3,7};Camera.LookDirection=glm::normalize(-Camera.Position);
    Camera.RightDirection=glm::normalize(glm::cross(Camera.LookDirection,glm::vec3(0,1,0)));
    Camera.UpDirection=glm::normalize(glm::cross(Camera.RightDirection,Camera.LookDirection));
    Camera.ViewMatrix=glm::lookAtRH(Camera.Position,glm::vec3(0),Camera.UpDirection);Camera.ViewProjectionMatrix=Camera.ProjectionMatrix*Camera.ViewMatrix;
    Base.Environment.AmbientColor=glm::vec3(.08f);Base.Environment.SunIntensity=3;
    Base.Environment.SunDirection=glm::normalize(glm::vec3(-.7f,1,.25f));
    Base.Environment.DirectionalShadows.CascadeCount=1;Base.Environment.DirectionalShadows.Resolution=512;
    Base.Environment.DirectionalShadows.Distance=30;
    RenderObjectCreate Floor;Floor.Item.Object={800,1};Floor.Item.CastShadow=false;
    Floor.Item.ModelMatrix=glm::translate(glm::mat4(1),{0,-1.1f,0})*glm::scale(glm::mat4(1),{8,.2f,8});
    Floor.Item.InverseModelMatrix=glm::inverse(Floor.Item.ModelMatrix);
    Floor.Material.ShadingModel=RenderShadingModel::MetallicRoughness;Floor.Material.BaseColorFactor={.5f,.5f,.5f,1};
    Floor.Material.Roughness=.18f;Floor.Material.Metallic=.25f;
    RenderObjectCreate Caster;Caster.Item.Object={801,1};Caster.Item.CastShadow=true;
    Caster.Material.ShadingModel=RenderShadingModel::MetallicRoughness;Caster.Material.BaseColorFactor={.2f,.55f,.1f,1};
    Caster.Material.OpacityMode=RenderOpacityMode::Masked;Caster.Material.BaseColorTexture=RenderTextureIdentity{802,1};
    Caster.Material.Roughness=.12f;Caster.Material.DoubleSided=true;
    auto Pixels=std::make_shared<std::vector<std::uint8_t>>(8*8*4,255);
    for(unsigned Y=0;Y<8;++Y)for(unsigned X=0;X<8;++X)(*Pixels)[(Y*8+X)*4+3]=((X+Y)%3)?255:0;
    Json Rows=Json::array();
    for(unsigned I=0;I<44;++I) {
        auto P=std::make_shared<RenderPublication>();P->Id=I+1;P->BaseId=I;P->FullResync=!I;P->Frame=Base;
        const float X=-1.2f+std::max(0,int(I)-11)*.1f;
        Caster.Item.ModelMatrix=glm::translate(glm::mat4(1),{X,0,0})*glm::scale(glm::mat4(1),{.6f,1.8f,.4f});
        Caster.Item.InverseModelMatrix=glm::inverse(Caster.Item.ModelMatrix);
        if(!I){P->BaseId=0;P->EnvironmentChanged=true;P->Creates={Floor,Caster};P->TextureCreates.push_back({{802,1},1,8,8,RenderTextureFormat::Rgba8Unorm,Pixels});}
        else if(I<35)P->Updates.push_back({Caster.Item.Object,RenderUpdateDomain::Transform,Caster.Item,{},Caster.Material,true});
        else if(I==35)P->Removes.push_back({Caster.Item.Object});
        const auto A=Temporal.Capture(P),B=Off.Capture(P);const auto M=EditorViewportRendererTestAccess::Metrics(Temporal);
        const auto Mean=Error(A,B);Rows.push_back({{"Frame",I},{"CasterX",X},{"Removed",I>=35},{"CurrentOffMAE",Mean},
            {"ShadowPasses",M.ShadowMapPasses},{"TemporalPasses",M.TemporalPasses}});
        if(I==11||I==12||I==18||I==34||I==35||I==36||I==43){Save(Output/("Shadow-"+std::to_string(I)+"-TAA.ppm"),A);Save(Output/("Shadow-"+std::to_string(I)+"-Off.ppm"),B);}
        Require(M.TemporalPasses==I+1,"moving-shadow TAA unavailable");
        if(I>=35)Require(Mean<2.5,"removed shadow retained consequential whole-image stale color");
    }
    const auto M=EditorViewportRendererTestAccess::Metrics(Temporal);Require(M.ShadowMapPasses>12,"moving caster did not rebuild native shadows");
    std::ofstream(Output/"MovingShadow.json")<<Json({{"Frames",Rows},{"Scope","Actual moving alpha-masked caster, receiver with specular material, fixed light/camera and caster removal. Compare current-frameOff with AA edge differences allowed; inspect localized shadow trails, not only whole-image error."}}).dump(2);
}
}
int main(int Argc,char **Argv) {
    try {
        Require(Argc==2,"supply fresh output directory");const std::filesystem::path Output=Argv[1];
        Require(!std::filesystem::exists(Output),"fresh output required");std::filesystem::create_directories(Output);
        Require(SDL_InitSubSystem(SDL_INIT_VIDEO),"SDL video init failed");struct Guard{~Guard(){SDL_QuitSubSystem(SDL_INIT_VIDEO);}} Video;
        std::filesystem::create_directories(Output/"Encoded256");std::filesystem::create_directories(Output/"LinearHDR256");
        Quality(Output/"Encoded256",256,false);Quality(Output/"LinearHDR256",256,true);MovingShadow(Output);return 0;
    }catch(const std::exception &Error){std::cerr<<"[Renderer:Temporal] "<<Error.what()<<'\n';return 1;}
}
