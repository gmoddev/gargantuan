#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/render/SDLRenderer.hpp"

#include <SDL3/SDL.h>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

namespace gargantuan {
struct EditorViewportRendererTestAccess {
    static SDLRendererMetrics Metrics(const EditorViewportRenderer &View) { return View.GetMetricsForTesting(); }
};
}
using namespace gargantuan;
using Json=nlohmann::json;
namespace {
constexpr unsigned Width=192,Height=128;
constexpr ObjectId ForegroundId{101,1};
constexpr RenderMeshIdentity SourceId{201,1,RenderMeshDomain::Scene};
// Canonical material emissive factors are unit colors; HDR comes from lighting,
// not an out-of-contract material value in this representation fixture.
const glm::vec3 BackgroundColor{.025f,.065f,.2f},ForegroundColor{1.f,.025f,.015f};
void Require(bool Value,const std::string &Message) {if(!Value)throw std::runtime_error(Message);}
void Save(const std::filesystem::path &Path,const EditorViewportFrame &Image) {
    std::ofstream Out(Path,std::ios::binary);Out<<"P6\n"<<Image.Width<<' '<<Image.Height<<"\n255\n";
    Out.write(reinterpret_cast<const char*>(Image.RgbPixels.data()),Image.RgbPixels.size());
    Require(bool(Out),"native capture write failed");
}
RenderFrameState Frame(float Distance=8,bool Lod=false) {
    RenderFrameState Result{.ViewportWidth=Width,.ViewportHeight=Height};Result.MeshLodEnabled=Lod;
    auto &Camera=Result.Camera;Camera.Position={0,0,Distance};Camera.LookDirection={0,0,-1};
    Camera.RightDirection={1,0,0};Camera.UpDirection={0,1,0};Camera.VerticalFieldOfView=50;
    Camera.NearPlane=.1f;Camera.FarPlane=100;
    Camera.ViewMatrix=glm::lookAtRH(Camera.Position,glm::vec3(0),Camera.UpDirection);
    Camera.ProjectionMatrix=glm::perspectiveRH_ZO(glm::radians(50.f),float(Width)/Height,.1f,100.f);
    Camera.ViewProjectionMatrix=Camera.ProjectionMatrix*Camera.ViewMatrix;
    Result.Environment.AmbientColor={0,0,0};Result.Environment.SunIntensity=0;Result.Environment.IblIntensity=0;
    Result.Environment.EnvironmentColor={0,0,0};return Result;
}
RenderObjectCreate Object(float X=-1.4f) {
    RenderObjectCreate Result;Result.Item.Object=ForegroundId;Result.Item.CastShadow=false;
    Result.Item.ModelMatrix=glm::translate(glm::mat4(1),{X,0,0});
    Result.Item.InverseModelMatrix=glm::inverse(Result.Item.ModelMatrix);
    // Legacy shading intentionally ignores EmissiveFactor. Use the existing
    // physical material path for these unlit, constant-radiance probe surfaces.
    Result.Material.ShadingModel=RenderShadingModel::MetallicRoughness;
    Result.Material.BaseColorFactor={0,0,0,1};Result.Material.EmissiveFactor=ForegroundColor;
    Result.Material.DoubleSided=true;return Result;
}
RenderObjectCreate Background() {
    auto Result=Object(0);Result.Item.Object={100,1};
    Result.Item.ModelMatrix=glm::translate(glm::mat4(1),{0,0,-2})*glm::scale(glm::mat4(1),{40,40,.1f});
    Result.Item.InverseModelMatrix=glm::inverse(Result.Item.ModelMatrix);
    Result.Material.EmissiveFactor=BackgroundColor;return Result;
}
RenderMeshCreate Triangle(bool Skin=false,float Offset=0,RenderMeshIdentity Identity=SourceId) {
    auto Vertices=std::make_shared<std::vector<RenderVertex>>();
    for(auto P:{glm::vec3(-1,-1,0),glm::vec3(1,-1,0),glm::vec3(0,1.2f,0)})
        Vertices->push_back({.Position=P+glm::vec3(Offset,0,0),.Normal={0,0,1}});
    RenderMeshCreate Result{Identity,1,1,Vertices,
        std::make_shared<const std::vector<std::uint32_t>>(std::initializer_list<std::uint32_t>{0,1,2}),
        {{-1+Offset,-1,0},{1+Offset,1.2f,0}}};
    if(Skin){Result.Skeleton.Bytes[0]=42;Result.SkeletonJointCount=1;
        Result.SkinInfluences=std::make_shared<const std::vector<RenderSkinInfluence>>(3,RenderSkinInfluence{{0,0,0,0},{1,0,0,0}});}
    return Result;
}
RenderAnimationPoseUpdate Pose(const RenderMeshCreate &Mesh,unsigned Revision,float Offset) {
    RenderSkinPaletteEntry Entry;Entry.PositionMatrix=glm::translate(glm::mat4(1),{Offset,0,0});
    return {.Object=ForegroundId,.SourceMesh=Mesh.Mesh,.PoseRevision=Revision,
        .Palette={Mesh.Skeleton,std::make_shared<const std::vector<RenderSkinPaletteEntry>>(
            std::initializer_list<RenderSkinPaletteEntry>{Entry})}};
}
std::shared_ptr<RenderPublication> Packet(std::uint64_t Sequence,bool Full=false,RenderFrameState Value=Frame()) {
    auto Result=std::make_shared<RenderPublication>();Result->Id=Sequence;Result->BaseId=Full?0:Sequence-1;
    Result->FullResync=Full;Result->EnvironmentChanged=Full;Result->Frame=Value;return Result;
}
RenderObjectUpdate Update(const RenderObjectCreate &Value,RenderUpdateDomain Domain) {
    return {Value.Item.Object,Domain,Value.Item,Value.Mesh,Value.Material,Value.Visible,Value.Primitives,Value.GeometryVariants};
}
glm::ivec2 Center(const RenderFrameState &View,glm::vec3 World) {
    const auto Clip=View.Camera.ViewProjectionMatrix*glm::vec4(World,1);
    return {int((Clip.x/Clip.w*.5f+.5f)*Width),int((.5f-Clip.y/Clip.w*.5f)*Height)};
}
double RoiError(const EditorViewportFrame &A,const EditorViewportFrame &B,glm::ivec2 CenterValue,int Radius=3) {
    double Sum=0;unsigned Count=0;
    for(int Y=CenterValue.y-Radius;Y<=CenterValue.y+Radius;++Y)
        for(int X=CenterValue.x-Radius;X<=CenterValue.x+Radius;++X) {
            Require(X>=0&&Y>=0&&X<int(Width)&&Y<int(Height),"probe escaped native image");
            for(unsigned C=0;C<3;++C){const auto I=(std::size_t(Y)*Width+X)*3+C;
                Sum+=std::abs(int(A.RgbPixels[I])-int(B.RgbPixels[I]));++Count;}
        }
    return Sum/Count;
}
double WholeError(const EditorViewportFrame &A,const EditorViewportFrame &B) {
    Require(A.RgbPixels.size()==B.RgbPixels.size(),"reference image size mismatch");double Sum=0;
    for(std::size_t I=0;I<A.RgbPixels.size();++I)Sum+=std::abs(int(A.RgbPixels[I])-int(B.RgbPixels[I]));
    return Sum/A.RgbPixels.size();
}
struct Views {
    EditorViewportRenderer Temporal{Width,Height},Fine{Width,Height};
    Views(){PlayerGraphicsSettings Settings;Settings.RenderQuality="Custom";Settings.ShadowQuality="Off";
        Settings.Antialiasing="Off";Fine.SetGraphicsQuality(Settings);Settings.Antialiasing="TAA";Temporal.SetGraphicsQuality(Settings);}
    std::pair<EditorViewportFrame,EditorViewportFrame> Capture(std::shared_ptr<RenderPublication> Input,bool FineLod=false) {
        auto Reference=std::make_shared<RenderPublication>(*Input);
        if(FineLod){Reference->Frame.MeshLodEnabled=false;for(auto &Create:Reference->Creates)Create.GeometryVariants.reset();}
        return {Temporal.Capture(Input),Fine.Capture(Reference)};
    }
};
enum class Kind {Rigid,Skin,Vertices,Replacement,Material,Transparent,CreateRemove};
Json Representation(Kind Mode,const char *Name,const std::filesystem::path &Output) {
    std::cout<<"[Renderer:TemporalRepresentations] begin "<<Name<<std::endl;
    Views View;auto ObjectValue=Object();auto Mesh=Triangle(Mode==Kind::Skin);
    if(Mode!=Kind::Rigid)ObjectValue.Mesh=Mesh.Mesh;
    else {ObjectValue.Item.ModelMatrix*=glm::scale(glm::mat4(1),{1.6f,1.8f,.2f});ObjectValue.Item.InverseModelMatrix=glm::inverse(ObjectValue.Item.ModelMatrix);}
    if(Mode==Kind::Transparent){ObjectValue.Material.OpacityMode=RenderOpacityMode::Transparent;ObjectValue.Material.BaseColorFactor.a=.65f;}
    std::uint64_t Id=0;EditorViewportFrame WarmReference;
    for(unsigned I=0;I<12;++I){auto Input=Packet(++Id,I==0);
        if(!I){Input->Creates.push_back(Background());if(Mode!=Kind::CreateRemove)Input->Creates.push_back(ObjectValue);
            if(Mode!=Kind::Rigid)Input->MeshCreates.push_back(Mesh);
            if(Mode==Kind::Skin)Input->AnimationPoseUpdates.push_back(Pose(Mesh,1,0));}
        auto [Taa,Reference]=View.Capture(Input);WarmReference=Reference;
        if(I==11)Save(Output/(std::string(Name)+"-Warm-TAA.ppm"),Taa);
    }
    const auto Warm=EditorViewportRendererTestAccess::Metrics(View.Temporal);
    Require(Warm.TemporalPasses==12 && Warm.TemporalValidHistoryFrames>=8,std::string(Name)+": history failed to warm");
    if(Mode==Kind::Skin){
        std::cout<<"[Renderer:TemporalRepresentations] "<<Name<<" warm paletteUploads="<<Warm.PaletteUploads
            <<" skinnedSourceCreations="<<Warm.SkinnedSourceResourceCreations<<" paletteBytes="<<Warm.PaletteUploadBytes<<std::endl;
        // EditorViewport records these actual creation/upload counters. The
        // GpuSkinningRigs gauge is populated by MainRenderer only, so it cannot
        // witness this independently owned native viewport's palette use.
        Require(Warm.SkinnedSourceResourceCreations==1 && Warm.PaletteUploads==1,
            std::string(Name)+": unchanged skinned source/palette not retained; creations="+std::to_string(Warm.SkinnedSourceResourceCreations)+" uploads="+std::to_string(Warm.PaletteUploads));}
    Json Frames=Json::array();double PeakOld=0,PeakNew=0,PeakWhole=0;bool Changed=false;
    for(unsigned I=0;I<16;++I){auto Input=Packet(++Id);
        if(!I){
            switch(Mode){
                case Kind::Rigid:
                    ObjectValue.Item.ModelMatrix=glm::translate(glm::mat4(1),{1.4f,0,0})*glm::scale(glm::mat4(1),{1.6f,1.8f,.2f});
                    ObjectValue.Item.InverseModelMatrix=glm::inverse(ObjectValue.Item.ModelMatrix);
                    Input->Updates.push_back(Update(ObjectValue,RenderUpdateDomain::Transform));break;
                case Kind::Skin:Input->AnimationPoseUpdates.push_back(Pose(Mesh,2,2.8f));break;
                case Kind::Vertices:{auto Moved=Triangle(false,2.8f);Input->MeshVertexUpdates.push_back({Mesh.Mesh,2,0,Moved.Vertices,Moved.Bounds});break;}
                case Kind::Replacement:{auto Moved=Triangle(false,2.8f,{202,1,RenderMeshDomain::Scene});
                    Input->MeshCreates.push_back(Moved);ObjectValue.Mesh=Moved.Mesh;
                    Input->Updates.push_back(Update(ObjectValue,RenderUpdateDomain::Geometry));Input->MeshRemoves.push_back({Mesh.Mesh});break;}
                case Kind::Material:ObjectValue.Material.Revision=2;ObjectValue.Material.EmissiveFactor={.02f,1.f,.05f};
                    Input->Updates.push_back(Update(ObjectValue,RenderUpdateDomain::Material));break;
                case Kind::Transparent:ObjectValue.Material.Revision=2;ObjectValue.Material.BaseColorFactor.a=.15f;
                    Input->Updates.push_back(Update(ObjectValue,RenderUpdateDomain::Material));break;
                case Kind::CreateRemove:Input->Creates.push_back(ObjectValue);break;
            }
        }
        if(Mode==Kind::CreateRemove && I==8)Input->Removes.push_back({ForegroundId});
        const auto Before=EditorViewportRendererTestAccess::Metrics(View.Temporal);
        auto [Taa,Reference]=View.Capture(Input);const auto After=EditorViewportRendererTestAccess::Metrics(View.Temporal);
        Require(After.TemporalPasses==Before.TemporalPasses+1 && View.Temporal.GetEffectiveAntialiasing()=="TAA",std::string(Name)+": native temporal path unavailable");
        Require(After.TemporalValidHistoryFrames==Before.TemporalValidHistoryFrames+1,std::string(Name)+": local representation change reset unrelated history");
        const auto Old=RoiError(Taa,Reference,Center(Input->Frame,{-1.4f,0,0}));
        const auto New=RoiError(Taa,Reference,Center(Input->Frame,{1.4f,0,0}));
        const auto Whole=WholeError(Taa,Reference);PeakOld=std::max(PeakOld,Old);PeakNew=std::max(PeakNew,New);PeakWhole=std::max(PeakWhole,Whole);
        if(Old>2 || New>2 || Whole>1.5){
            Save(Output/(std::string(Name)+"-Failed"+std::to_string(I)+"-TAA.ppm"),Taa);
            Save(Output/(std::string(Name)+"-Failed"+std::to_string(I)+"-Off.ppm"),Reference);}
        // Interior constant-radiance regions are intentionally several pixels
        // away from silhouettes. They should agree with current-frame native
        // Off within two encoded levels even though edge reconstruction differs.
        Require(Old<=2.0 && New<=2.0,std::string(Name)+": stale color interior old="+std::to_string(Old)+" new="+std::to_string(New));
        Require(Whole<=1.5,std::string(Name)+": whole-image edge MAE="+std::to_string(Whole));
        if(!I){const auto NativeChange=RoiError(Reference,WarmReference,Center(Input->Frame,{-1.4f,0,0}));Changed=NativeChange>8;
            if(!Changed){Save(Output/(std::string(Name)+"-NoPositiveControl-Warm-Off.ppm"),WarmReference);
                Save(Output/(std::string(Name)+"-NoPositiveControl-Changed-Off.ppm"),Reference);
                Save(Output/(std::string(Name)+"-NoPositiveControl-Changed-TAA.ppm"),Taa);}
            Require(Changed,std::string(Name)+": mutation native reference MAE="+std::to_string(NativeChange));}
        Frames.push_back({{"Frame",I},{"OldInteriorMAE",Old},{"NewInteriorMAE",New},{"WholeMAE",Whole},
            {"NativeTemporalPasses",After.TemporalPasses},{"ValidHistoryFrames",After.TemporalValidHistoryFrames},
            {"SubmittedSequence",After.TemporalSubmittedSequence},{"PaletteUploads",After.PaletteUploads},
            {"SkinnedSourceCreations",After.SkinnedSourceResourceCreations},{"PaletteUploadBytes",After.PaletteUploadBytes},{"UploadedBytes",After.UploadedBytes}});
        const bool SequenceSample=(Mode==Kind::Skin||Mode==Kind::Vertices) && (I==1||I==3||I==7);
        if(I==0||I==15||SequenceSample||(Mode==Kind::CreateRemove&&I==8)){
            Save(Output/(std::string(Name)+"-Changed"+std::to_string(I)+"-TAA.ppm"),Taa);
            Save(Output/(std::string(Name)+"-Changed"+std::to_string(I)+"-Off.ppm"),Reference);}
    }
    const auto Final=EditorViewportRendererTestAccess::Metrics(View.Temporal);
    if(Mode==Kind::Skin)Require(Final.PaletteUploads==2 && Final.SkinnedSourceResourceCreations==1,"changed native GPU palette not executed or unchanged source recreated");
    if(Mode==Kind::Vertices)Require(Final.UploadedBytes>Warm.UploadedBytes,"changed native vertex upload not executed");
    const auto Off=EditorViewportRendererTestAccess::Metrics(View.Fine);
    Require(Off.TemporalPasses==0 && !Off.TemporalHistoryBytes,"Off reference did temporal work");
    return {{"Name",Name},{"Adapter",View.Temporal.GetGpuAdapter()},{"Backend",View.Temporal.GetGpuBackend()},
        {"WarmFrames",12},{"MutationFrames",16},{"ReferenceChanged",Changed},{"PeakOldInteriorMAE",PeakOld},
        {"PeakNewInteriorMAE",PeakNew},{"PeakWholeMAE",PeakWhole},{"Frames",Frames},
        {"Scope","Actual native TAA. Changed representations use conservative local rejection, not dynamic-object velocity accumulation. Off comparison permits reconstruction edges; uniform interior probes detect stale color over16 consecutive frames."}};
}
Json GeometryLod(const std::filesystem::path &Output) {
    std::cout<<"[Renderer:TemporalRepresentations] begin F9GeometryLod"<<std::endl;
    Views View;constexpr unsigned Grid=16;auto Vertices=std::make_shared<std::vector<RenderVertex>>();
    auto Indices=std::make_shared<std::vector<std::uint32_t>>();
    for(unsigned Y=0;Y<=Grid;++Y)for(unsigned X=0;X<=Grid;++X)
        Vertices->push_back({.Position={float(X)/Grid*2-1,float(Y)/Grid*2-1,0},.Normal={0,0,1}});
    for(unsigned Y=0;Y<Grid;++Y)for(unsigned X=0;X<Grid;++X){auto A=Y*(Grid+1)+X,B=A+Grid+1;
        for(auto I:{A,A+1,B+1,A,B+1,B})Indices->push_back(I);}
    RenderMeshCreate Fine{SourceId,1,1,Vertices,Indices,{{-1,-1,0},{1,1,0}}};
    auto Corners=std::make_shared<std::vector<RenderVertex>>();
    for(auto I:{0u,Grid,Grid*(Grid+1)+Grid,Grid*(Grid+1)})Corners->push_back(Vertices->at(I));
    RenderMeshCreate Coarse{{SourceId.Slot,1,RenderMeshDomain::PreparedMesh0},1,1,Corners,
        std::make_shared<const std::vector<std::uint32_t>>(std::initializer_list<std::uint32_t>{0,1,2,0,2,3}),Fine.Bounds};
    auto ObjectValue=Object(0);ObjectValue.Mesh=Fine.Mesh;
    ObjectValue.GeometryVariants=std::make_shared<const std::vector<RenderGeometryVariant>>(
        std::initializer_list<RenderGeometryVariant>{{Coarse.Mesh,1,1,{},10,8,1,1,.001f,true}});
    Json Rows=Json::array();std::uint64_t Id=0;
    for(unsigned I=0;I<28;++I){const bool Far=I>=12&&I<20;auto Input=Packet(++Id,I==0,Frame(Far?16.f:4.f,true));
        if(!I){Input->MeshCreates={Fine,Coarse};Input->Creates={Background(),ObjectValue};}
        const auto Before=EditorViewportRendererTestAccess::Metrics(View.Temporal);auto [Taa,Reference]=View.Capture(Input,true);
        const auto After=EditorViewportRendererTestAccess::Metrics(View.Temporal);
        const auto Selected=After.GeometryVariantIndexedTriangles-Before.GeometryVariantIndexedTriangles;
        Require(Selected==(Far?2u:0u),"actual native F9 near/far/return selection not observed");
        Require(After.TemporalPasses==Before.TemporalPasses+1,"F9 composition disabled TAA");
        if(I>=12)Require(After.TemporalValidHistoryFrames==Before.TemporalValidHistoryFrames+1,"F9 transition reset whole history");
        const auto Interior=RoiError(Taa,Reference,Center(Input->Frame,{0,0,0}));const auto Whole=WholeError(Taa,Reference);
        if(Interior>2 || Whole>1.5){Save(Output/("LOD-Failed"+std::to_string(I)+"-TAA.ppm"),Taa);Save(Output/("LOD-Failed"+std::to_string(I)+"-FineOff.ppm"),Reference);}
        Require(Interior<=2 && Whole<=1.5,"F9 transition left stale color or exceeded edge allowance");
        Rows.push_back({{"Frame",I},{"Distance",Far?16:4},{"SelectedCoarseTriangles",Selected},
            {"CameraTriangles",After.CameraIndexedTriangles-Before.CameraIndexedTriangles},{"InteriorMAE",Interior},{"WholeMAE",Whole}});
        if(I==11||I==12||I==13||I==19||I==20||I==21||I==27){
            Save(Output/("LOD-Frame"+std::to_string(I)+"-TAA.ppm"),Taa);Save(Output/("LOD-Frame"+std::to_string(I)+"-FineOff.ppm"),Reference);}
    }
    return {{"Name","F9GeometryLod"},{"Frames",Rows},{"Scope","Actual native fine512/coarse2 triangle selection with TAA, near/far/return; reference retains canonical fine and disables temporalAA. Active variants intentionally reject their region everyframe."}};
}
Json ContinuousMotion(bool Skin,const std::filesystem::path &Output) {
    const std::string Name=Skin?"ContinuousSyntheticGpuSkin":"ContinuousRigid";
    std::cout<<"[Renderer:TemporalRepresentations] begin "<<Name<<std::endl;
    Views View;auto ObjectValue=Object(-3.6f);const auto Mesh=Triangle(Skin);
    if(Skin)ObjectValue.Mesh=Mesh.Mesh;
    else {ObjectValue.Item.ModelMatrix*=glm::scale(glm::mat4(1),{1.6f,1.8f,.2f});ObjectValue.Item.InverseModelMatrix=glm::inverse(ObjectValue.Item.ModelMatrix);}
    std::uint64_t Id=0;EditorViewportFrame PreviousReference;
    for(unsigned I=0;I<12;++I){auto Input=Packet(++Id,I==0);
        if(!I){Input->Creates={Background(),ObjectValue};
            if(Skin){Input->MeshCreates={Mesh};Input->AnimationPoseUpdates.push_back(Pose(Mesh,1,0));}}
        auto [Taa,Reference]=View.Capture(Input);PreviousReference=Reference;
        if(I==11)Save(Output/(Name+"-Warm-TAA.ppm"),Taa);
    }
    const auto Warm=EditorViewportRendererTestAccess::Metrics(View.Temporal);
    Require(Warm.TemporalValidHistoryFrames>=8 && Warm.TemporalPasses==12,Name+": history failed to warm");
    Json Rows=Json::array();double PeakOld=0,PeakNew=0,PeakWhole=0;float PreviousCenter=-3.6f;
    for(unsigned I=0;I<16;++I){const float Offset=(I+1)*.45f,CurrentCenter=-3.6f+Offset;auto Input=Packet(++Id);
        if(Skin)Input->AnimationPoseUpdates.push_back(Pose(Mesh,I+2,Offset));
        else {ObjectValue.Item.ModelMatrix=glm::translate(glm::mat4(1),{CurrentCenter,0,0})*glm::scale(glm::mat4(1),{1.6f,1.8f,.2f});
            ObjectValue.Item.InverseModelMatrix=glm::inverse(ObjectValue.Item.ModelMatrix);
            Input->Updates.push_back(Update(ObjectValue,RenderUpdateDomain::Transform));}
        const auto Before=EditorViewportRendererTestAccess::Metrics(View.Temporal);auto [Taa,Reference]=View.Capture(Input);
        const auto After=EditorViewportRendererTestAccess::Metrics(View.Temporal);
        Require(After.TemporalPasses==Before.TemporalPasses+1 && After.TemporalValidHistoryFrames==Before.TemporalValidHistoryFrames+1,
            Name+": continuous motion disabled TAA or reset unrelated history");
        // Probe the trailing area that was foreground on the preceding native
        // frame and is now background, safely separated from the current edge.
        const auto Trailing=Center(Input->Frame,{PreviousCenter-(Skin?.35f:.6f),0,0});
        const auto Leading=Center(Input->Frame,{CurrentCenter,0,0});
        const auto Old=RoiError(Taa,Reference,Trailing,2),New=RoiError(Taa,Reference,Leading);
        const auto NativeChange=RoiError(Reference,PreviousReference,Trailing,2),Whole=WholeError(Taa,Reference);
        PeakOld=std::max(PeakOld,Old);PeakNew=std::max(PeakNew,New);PeakWhole=std::max(PeakWhole,Whole);
        if(Old>2 || New>2 || Whole>1.5){Save(Output/(Name+"-Failed"+std::to_string(I)+"-TAA.ppm"),Taa);Save(Output/(Name+"-Failed"+std::to_string(I)+"-Off.ppm"),Reference);}
        Require(NativeChange>8,Name+": native trailing probe did not change on consecutive frame"+std::to_string(I));
        Require(Old<=2 && New<=2,Name+": continuous stale-color MAE old="+std::to_string(Old)+" new="+std::to_string(New));
        Require(Whole<=1.5,Name+": continuous whole-image edge MAE="+std::to_string(Whole));
        if(Skin)Require(After.PaletteUploads==Warm.PaletteUploads+I+1 && After.SkinnedSourceResourceCreations==1,
            Name+": consecutive native palette update missing or unchanged source recreated; creations="+std::to_string(After.SkinnedSourceResourceCreations)+" uploads="+std::to_string(After.PaletteUploads));
        Rows.push_back({{"Frame",I},{"PoseRevision",Skin?I+2:0},{"PreviousCenter",PreviousCenter},{"CurrentCenter",CurrentCenter},
            {"NativeTrailingChangeMAE",NativeChange},{"TrailingInteriorMAE",Old},{"CurrentInteriorMAE",New},{"WholeMAE",Whole},
            {"PaletteUploads",After.PaletteUploads},{"SkinnedSourceCreations",After.SkinnedSourceResourceCreations},
            {"PaletteUploadBytes",After.PaletteUploadBytes},{"ValidHistoryFrames",After.TemporalValidHistoryFrames},{"SubmittedSequence",After.TemporalSubmittedSequence}});
        if(I==0||I==1||I==3||I==7||I==15){Save(Output/(Name+"-Frame"+std::to_string(I)+"-TAA.ppm"),Taa);Save(Output/(Name+"-Frame"+std::to_string(I)+"-Off.ppm"),Reference);}
        PreviousReference=std::move(Reference);PreviousCenter=CurrentCenter;
    }
    return {{"Name",Name},{"WarmFrames",12},{"ConsecutiveMotionFrames",16},{"PeakTrailingInteriorMAE",PeakOld},
        {"PeakCurrentInteriorMAE",PeakNew},{"PeakWholeMAE",PeakWhole},{"Frames",Rows},
        {"Scope",Skin?"Synthetic one-joint GPU-skinned triangle with a new native pose palette each of16 consecutive frames; not a full creator Character journey. Local current-frame rejection, not skinned velocity accumulation.":
            "Rigid primitive with a new model transform each of16 consecutive frames. Native current-frame reference and trailing/current interior probes; not rigid velocity accumulation."}};
}
}
int main(int Argc,char **Argv) {
    try {
        Require(Argc==2,"supply fresh evidence directory");const std::filesystem::path Output=Argv[1];
        Require(!std::filesystem::exists(Output),"fresh evidence directory required");std::filesystem::create_directories(Output);
        Require(SDL_InitSubSystem(SDL_INIT_VIDEO),"SDL video init failed");struct Guard{~Guard(){SDL_QuitSubSystem(SDL_INIT_VIDEO);}} Video;
        Json Cases=Json::array();
        for(const auto &[Mode,Name]:{std::pair{Kind::Rigid,"Rigid"},std::pair{Kind::Skin,"GpuSkin"},std::pair{Kind::Vertices,"CpuVertices"},
            std::pair{Kind::Replacement,"GeometryReplacement"},std::pair{Kind::Material,"Material"},
            std::pair{Kind::Transparent,"Transparent"},std::pair{Kind::CreateRemove,"CreateRemove"}}){
            Cases.push_back(Representation(Mode,Name,Output));std::ofstream(Output/"Representations.json")<<Json{{"Complete",false},{"Cases",Cases}}.dump(2);
            std::cout<<"[Renderer:TemporalRepresentations] "<<Name<<" native history/local-rejection probes passed\n";
        }
        Cases.push_back(GeometryLod(Output));Cases.push_back(ContinuousMotion(false,Output));Cases.push_back(ContinuousMotion(true,Output));
        std::ofstream(Output/"Representations.json")<<Json{{"Complete",true},{"Cases",Cases},
            {"ToleranceScope","Native current-frame Off encodedRGB: interior7x7 uniform probes MAE<=2/255; whole-imageMAE<=1.5/255 permits anti-aliasing edges. Not pixelidentity, broad motion quality, GPUtimestamp or FPS qualification."}}.dump(2);
        std::cout<<"[Renderer:TemporalRepresentations] all10 native representation controls passed\n";return 0;
    }catch(const std::exception &Error){std::cerr<<"[Renderer:TemporalRepresentations] "<<Error.what()<<'\n';return 1;}
}
