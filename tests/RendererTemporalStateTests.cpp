#include "render/sdl/SDLTemporalState.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>

using namespace gargantuan;
namespace {
void Require(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); }
RenderFrameState Frame(unsigned Size = 128, glm::vec3 Position = {0, 0, 8}) {
    RenderFrameState Result{.ViewportWidth=Size,.ViewportHeight=Size};
    auto &Camera = Result.Camera;
    Camera.Position = Position;
    Camera.LookDirection = {0,0,-1};
    Camera.NearPlane = .1f;
    Camera.FarPlane = 256.f;
    Camera.VerticalFieldOfView = 60;
    Camera.ViewMatrix = glm::lookAtRH(Position, Position+Camera.LookDirection, glm::vec3(0,1,0));
    Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(60.f),1.f,.1f,256.f);
    Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
    return Result;
}
RenderObjectCreate Object(unsigned Slot, float X = 0) {
    RenderObjectCreate Result;
    Result.Item.Object = {Slot,1};
    Result.Item.ModelMatrix = glm::translate(glm::mat4(1),glm::vec3(X,0,0));
    Result.Item.InverseModelMatrix = glm::inverse(Result.Item.ModelMatrix);
    return Result;
}
RenderPublication Publication(std::uint64_t Id, RenderFrameState Value = Frame()) {
    RenderPublication Result;
    Result.Id = Id;
    Result.BaseId = Id-1;
    Result.FullResync = Id == 1;
    Result.Frame = Value;
    return Result;
}
glm::vec2 Pixel(const glm::mat4 &Matrix, glm::vec3 Point, unsigned Size=128) {
    const auto Clip = Matrix * glm::vec4(Point,1);
    return {(Clip.x/Clip.w*.5f+.5f)*Size,(.5f-Clip.y/Clip.w*.5f)*Size};
}
bool Rejected(const SDLTemporalState &State, glm::vec2 Point) {
    const auto X=std::clamp(int(Point.x)/16,0,int(State.MaskWidth)-1);
    const auto Y=std::clamp(int(Point.y)/16,0,int(State.MaskHeight)-1);
    return State.RejectionMask[std::size_t(Y)*State.MaskWidth+X]!=0;
}
RenderMeshCreate Mesh(RenderMeshIdentity Identity) {
    RenderMeshCreate Result;
    Result.Mesh = Identity;
    Result.TopologyRevision = Result.VertexRevision = 1;
    auto Vertices=std::make_shared<std::vector<RenderVertex>>(3);
    (*Vertices)[0].Position={-.5f,-.5f,0};
    (*Vertices)[1].Position={.5f,-.5f,0};
    (*Vertices)[2].Position={0,.5f,0};
    Result.Vertices=Vertices;
    Result.Indices=std::make_shared<const std::vector<std::uint32_t>>(std::initializer_list<std::uint32_t>{0,1,2});
    Result.Bounds={{-.5f,-.5f,0},{.5f,.5f,0}};
    return Result;
}
void FrameControls() {
    RenderProjection Projection;
    auto Full=Publication(1);Full.Creates={Object(1)};Projection.Apply(Full);
    SDLTemporalState State;
    State.Begin(Projection,128,128);
    Require(!State.HistoryValid && State.Sequence==1,"first frame reused history");
    Require(State.MaskWidth==8 && State.MaskHeight==8 && State.GetRejectedTileCount()==64,"first mask not full");
    const auto Base=Pixel(Full.Frame.Camera.ViewProjectionMatrix,{0,0,0});
    const auto Raster=Pixel(State.CurrentViewProjection,{0,0,0});
    Require(glm::length((Raster-Base)-State.JitterPixels)<1e-4f,"jitter direction or pixel scale wrong");
    const auto Point=State.InverseCurrentViewProjection*State.CurrentViewProjection*glm::vec4(1,2,-2,1);
    Require(glm::length(Point-glm::vec4(1,2,-2,1))<1e-3f,"jitter inverse incorrect");
    const auto FirstJitter=State.JitterPixels;const auto FirstMatrix=State.CurrentViewProjection;
    State.Commit();State.Begin(Projection,128,128);
    Require(State.HistoryValid && State.Sequence==2 && State.GetRejectedTileCount()==0,"unchanged frame rejected");
    Require(State.PreviousViewProjection==FirstMatrix && State.PreviousJitterPixels==FirstJitter,"previous rendered frame wrong");
    Require(State.PreviousUnjitteredViewProjection==Full.Frame.Camera.ViewProjectionMatrix,"canonical previous grid wrong");
    const auto PendingJitter=State.JitterPixels;State.Abort();
    Require(State.Sequence==1,"abort advanced submission sequence");
    State.Begin(Projection,128,128);
    Require(!State.HistoryValid && State.JitterPixels==PendingJitter,"abort consumed jitter or retained uncertain history");
    State.Commit();
    State.Begin(Projection,256,256);Require(!State.HistoryValid,"resize reused history");State.Commit();
    State.Begin(Projection,256,256);Require(State.HistoryValid,"resize did not recover");State.Commit();
    SDLTemporalState Other;Other.Begin(Projection,128,128);
    Require(!Other.HistoryValid && Other.Sequence==1,"view histories alias");
    State.Reset();State.Begin(Projection,128,128);
    Require(!State.HistoryValid && State.Sequence==1 && State.JitterPixels==FirstJitter,"reset did not restart view epoch");
    State.Commit();State.Begin(Projection,4097,32);
    Require(!State.HistoryValid && !State.MaskWidth && State.RejectionMask.empty(),"oversized history mask allocated");State.Abort();
    auto Camera=Publication(2,Frame(128,{.2f,0,8}));Projection.Apply(Camera);
    State.Begin(Projection,128,128);State.Commit();State.Begin(Projection,128,128);State.Commit();
    Camera=Publication(3,Frame(128,{.4f,0,8}));Projection.Apply(Camera);
    State.Begin(Projection,128,128);Require(State.HistoryValid && !State.GetRejectedTileCount(),"ordinary camera motion reset static history");State.Commit();
    Camera=Publication(4,Frame(128,{30,0,8}));Projection.Apply(Camera);
    State.Begin(Projection,128,128);Require(!State.HistoryValid,"camera teleport reused history");State.Commit();
    Camera=Publication(5,Camera.Frame);Camera.Frame.Environment.ExposureMultiplier=2;Projection.Apply(Camera);
    State.Begin(Projection,128,128);Require(!State.HistoryValid,"exposure discontinuity reused history");
}
void LocalControls() {
    RenderProjection Projection;auto Full=Publication(1);Full.Creates={Object(1,-2),Object(2,2)};Projection.Apply(Full);
    SDLTemporalState State;State.Begin(Projection,128,128);State.Commit();
    auto Update=Publication(2);auto Changed=Object(1,-1);
    Update.Updates.push_back({Changed.Item.Object,RenderUpdateDomain::Transform,Changed.Item,{},Changed.Material,true});Projection.Apply(Update);
    State.Begin(Projection,128,128);
    Require(State.HistoryValid && State.GetRejectedTileCount()>0 && State.GetRejectedTileCount()<64,"rigid change globally reset");
    Require(Rejected(State,Pixel(Full.Frame.Camera.ViewProjectionMatrix,{-2,0,0})) && Rejected(State,Pixel(Full.Frame.Camera.ViewProjectionMatrix,{-1,0,0})),"old/new rigid footprint escaped rejection");
    Require(!Rejected(State,Pixel(Full.Frame.Camera.ViewProjectionMatrix,{2,0,0})),"unrelated object rejected");State.Commit();
    auto Removal=Publication(3);Removal.Removes.push_back({Changed.Item.Object});Projection.Apply(Removal);
    State.Begin(Projection,128,128);Require(State.HistoryValid && Rejected(State,Pixel(Full.Frame.Camera.ViewProjectionMatrix,{-1,0,0})),"removed footprint not rejected");State.Commit();
    State.Begin(Projection,128,128);Require(!State.GetRejectedTileCount(),"removed object rejection persisted");State.Commit();
    auto New=Publication(4);auto Transparent=Object(3,-2);Transparent.Material.OpacityMode=RenderOpacityMode::Transparent;Transparent.Material.BaseColorFactor.a=.5f;New.Creates.push_back(Transparent);Projection.Apply(New);
    State.Begin(Projection,128,128);State.Commit();State.Begin(Projection,128,128);
    Require(State.HistoryValid && Rejected(State,Pixel(Full.Frame.Camera.ViewProjectionMatrix,{-2,0,0})) && State.GetRejectedTileCount()<64,"transparent layer reused opaque motion or reset all");
}
void WaterControls() {
    RenderProjection Projection;
    SDLTemporalState Temporal;
    auto Packet = Publication(1);
    water::Description Body{.Id = 1, .Center = {-2, 0, 0}, .Size = {1, 1}};
    Body.Waves[0] = {0.2f, 12, 0, 0};
    Packet.Frame.Water = std::make_shared<water::Frame>(water::Prepare(std::array{Body}, 10, 0, 0, 1));
    (void)Projection.Apply(Packet);
    Temporal.Begin(Projection, 128, 128);
    Temporal.Commit();
    const auto Covered = Pixel(Packet.Frame.Camera.ViewProjectionMatrix, {-2, 0, 0});
    const auto Outside = Pixel(Packet.Frame.Camera.ViewProjectionMatrix, {2, 0, 0});
    for (unsigned FrameId : {2u, 3u, 4u}) {
        Packet = Publication(FrameId);
        if (FrameId == 2)
            Packet.Frame.Water = std::make_shared<water::Frame>(water::Prepare(std::array{Body}, 10, 1, 60, 1));
        (void)Projection.Apply(Packet);
        Temporal.Begin(Projection, 128, 128);
        Require(Temporal.HistoryValid && !Rejected(Temporal, Outside) && Rejected(Temporal, Covered) == (FrameId != 4),
            "moving and removed water reject only affected temporal footprints");
        Temporal.Commit();
    }
}

void ResourceControls() {
    RenderProjection Projection;auto Full=Publication(1);auto Left=Object(1,-2);auto Right=Object(2,2);
    const RenderTextureIdentity Texture{10,1};Left.Material.BaseColorTexture=Texture;
    Full.TextureCreates.push_back({Texture,1,1,1,RenderTextureFormat::Rgba8Unorm,std::make_shared<const std::vector<std::uint8_t>>(4,255)});
    Full.Creates={Left,Right};Projection.Apply(Full);
    SDLTemporalState State;State.Begin(Projection,128,128);State.Commit();State.Begin(Projection,128,128);Require(!State.GetRejectedTileCount(),"stable texture rejected");State.Commit();
    auto TextureChange=Publication(2);TextureChange.TextureUpdates.push_back({Texture,2,0,0,1,1,std::make_shared<const std::vector<std::uint8_t>>(4,128)});Projection.Apply(TextureChange);
    State.Begin(Projection,128,128);Require(State.HistoryValid && Rejected(State,Pixel(Full.Frame.Camera.ViewProjectionMatrix,{-2,0,0})) && !Rejected(State,Pixel(Full.Frame.Camera.ViewProjectionMatrix,{2,0,0})),"same-identity texture update not local");State.Commit();

    RenderProjection Terrain;auto TerrainFull=Publication(1);const RenderMeshIdentity A{50,1,RenderMeshDomain::Terrain},B{51,1,RenderMeshDomain::Terrain};
    auto MeshA=Mesh(A),MeshB=Mesh(B);TerrainFull.MeshCreates={MeshA,MeshB};
    auto RegionA=Object(9,-2),RegionB=Object(9,2);RegionA.Mesh=A;RegionB.Mesh=B;
    TerrainFull.TerrainDraws=std::make_shared<const RenderTerrainDraws>(std::initializer_list<RenderObjectCreate>{RegionA,RegionB});Terrain.Apply(TerrainFull);
    SDLTemporalState TerrainState;TerrainState.Begin(Terrain,128,128);TerrainState.Commit();TerrainState.Begin(Terrain,128,128);
    Require(TerrainState.HistoryValid && !TerrainState.GetRejectedTileCount() && TerrainState.GetRecordCount()==2,"Terrain owner aliased regional keys");TerrainState.Commit();
    auto Edit=Publication(2);Edit.MeshVertexUpdates.push_back({A,2,0,MeshA.Vertices,MeshA.Bounds});Terrain.Apply(Edit);
    TerrainState.Begin(Terrain,128,128);
    Require(TerrainState.HistoryValid && Rejected(TerrainState,Pixel(TerrainFull.Frame.Camera.ViewProjectionMatrix,{-2,0,0})) && !Rejected(TerrainState,Pixel(TerrainFull.Frame.Camera.ViewProjectionMatrix,{2,0,0})),"regional vertex edit invalidated wrong region");
}
}
int main() {
    try { FrameControls();LocalControls();ResourceControls();WaterControls();
        std::cout<<"[Render:Temporal] jitter/submission/abort/view/resize/cut/local-motion/texture/Terrain controls passed\n";
        return 0;
    } catch(const std::exception &Error) { std::cerr<<"[Render:Temporal] "<<Error.what()<<'\n';return 1; }
}
