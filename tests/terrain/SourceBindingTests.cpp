// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/persistence/LocalPersistenceProvider.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "terrain/ScenePersistence.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <string_view>

namespace gargantuan {
    struct WorldRootTestAccess {
        static void Demand(WorldRoot &World,const RenderCameraInput &Camera) {
            World.UpdateTerrainVisualDensity(Camera,640,360);
        }
    };
}
using namespace gargantuan;
namespace {
    void TestHierarchicalVisualBinding() {
        auto World = std::make_shared<DataModel>();
        auto Space = std::dynamic_pointer_cast<Workspace>(World->GetService("Workspace"));
        std::dynamic_pointer_cast<Players>(World->GetService("Players"))->SetDefaultControllerEnabled(false);
        const auto Driver = std::make_shared<Script>(); Driver->SetName("HierarchicalSourceBindingAcceptance");
        Driver->SetRunContext(Enums::RunContext::Server);
        Driver->SetSource(R"lua(
local W=game:GetService("Workspace") local T=W.Terrain
T:ConfigureSource({Kind="Procedural",Slot="visual-halo",Version="halo-v1",Seed="871904",AutomaticDemand=false})
W:ConfigureVisuals({Enabled=true,TerrainLod=true,HierarchicalTerrain=true,MaximumDistance=256,DetailedDistance=32,LodEnterDistance=64,LodExitDistance=32})
local Requests=0 local Deadline=os.clock()+20
while T:GetSourceInfo().VisualReady==0 do
 assert(os.clock()<Deadline,"public hierarchical source did not publish")
 local R=T:TakeSourceRequest()
 if not R then task.wait() continue end
 assert(R.Visual and R.SamplesPerAxis==35 and R.Stride==2^R.Level,"hierarchical metadata lost at public boundary")
 assert(R.MaxExclusive.X-R.Min.X==35*R.Stride,"hierarchical halo bounds changed")
 local Bad,Why=T:CompleteSourceRequest(R.Token,buffer.create(32*32*32*6))
 assert(not Bad and Why=="Invalid","physical-sized payload bypassed visual token dimensions")
 assert(not pcall(function() T:CompleteSourceRequest(R.Token,buffer.create(35*35*35*6+1)) end),"oversized public result admitted")
 local Data=buffer.create(35*35*35*6)
 -- Representative Groundwork packing: global coordinates, scaled/clamped
 -- distance, layered materials and a subterranean tunnel; X varies fastest.
 for ZIndex=0,34 do
  local Z=R.Min.Z+ZIndex*R.Stride
  for YIndex=0,34 do for XIndex=0,34 do
   local X=R.Min.X+XIndex*R.Stride local Y=R.Min.Y+YIndex*R.Stride
   local Height=25+math.sin(X*.012)*7+math.cos(Z*.017)*5
   local Density=Y-Height
   if Y>-10 and Height-Y>6 then Density=math.max(Density,1.6-math.abs(math.sin(X*.053)*5+math.sin(Z*.061-Y*.13)*4)) end
   local D=math.clamp(math.floor(Density*256/R.Stride),-1024,1024)
   local M=if D>=0 then 0 elseif Height-Y>5 then 3 elseif Height-Y>1.6 then 2 else 1
   local At=((ZIndex*35+YIndex)*35+XIndex)*6
   buffer.writei16(Data,At,D) buffer.writeu32(Data,At+2,M)
  end end
  if ZIndex%4==0 then task.wait() end
 end
 local Good,Reason=T:CompleteSourceRequest(R.Token,Data)
 assert(Good,Reason) Requests+=1
 local Replay,ReplayWhy=T:CompleteSourceRequest(R.Token,Data)
 assert(not Replay and ReplayWhy=="Stale","visual payload replay admitted")
 task.wait()
end
local S=T:GetSourceInfo()
assert(Requests>0 and S.VisualCoveredTiles>0 and S.VisualFailures==0,"public visual payload failed native preparation")
assert(T:GetResourceInfo().FieldPages==0 and T:GetGridInfo().Revision=="1","visual source granted authoritative residency or revision")
script:SetAttribute("VisualSourceVerified",true)
)lua");
        Driver->SetParent(World);
        HeadlessRenderer Renderer(Vector2(64.f, 64.f));
        Engine Runtime(World, &Renderer, {}, EngineProviderConfiguration{.AudioEnabled = false, .Persistence = MakeMemoryPersistenceProvider()});
        Runtime.ProcessService->Alive = true;
        RenderCameraInput Camera; Camera.Position={0,64,0}; Camera.FarPlane=256;
        const auto Deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while(std::chrono::steady_clock::now()<Deadline && !Driver->GetAttributeValue("VisualSourceVerified") && Driver->Status!=ScriptStatus::Error) {
            Runtime.Step(); Runtime.PollSourcePreparation(); WorldRootTestAccess::Demand(*Space,Camera);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        const auto Verified=Driver->GetAttributeValue("VisualSourceVerified");
        const auto Failure=Driver->ErrorMessage;
        Runtime.Destroy();
        if(!Verified) throw std::runtime_error("[Terrain:VisualSourceBinding] "+Failure);
    }
    void TestHalfMetreAutomaticWalking() {
        auto World = std::make_shared<DataModel>();
        auto Space = std::dynamic_pointer_cast<Workspace>(World->GetService("Workspace"));
        Space->RestoreTerrainField(std::make_unique<terrain::Field>(terrain::GridSpec{-1}));
        const auto Driver = std::make_shared<Script>(); Driver->SetName("SourceWalkingAcceptance");
        Driver->SetRunContext(Enums::RunContext::Server);
        Driver->SetSource(R"lua(
local W=game:GetService("Workspace") local T=W.Terrain local V=Vector3.new
local P=game:GetService("Players").LocalPlayer
local Deadline=os.clock()+5 while not P.Character do assert(os.clock()<Deadline,"stock character initialization") task.wait() end
local C=P.Character C.Position=V(0,100,0) C.Velocity=V(0,0,0)
T:ConfigureSource({Kind="Procedural",Slot="half",Version="air-v1",AutomaticDemand=true})
task.spawn(function()
 while script.Parent do
  local R=T:TakeSourceRequest()
  if R then
   local B=buffer.create(32*32*32*6)
   for I=0,32*32*32-1 do buffer.writei16(B,I*6,32767) end
   local Good,Why=T:CompleteSourceRequest(R.Token,B)
   while not Good and Why=="Busy" do task.wait() Good,Why=T:CompleteSourceRequest(R.Token,B) end
   assert(Good or Why=="Stale",Why)
  end
  task.wait()
 end
end)
Deadline=os.clock()+20
while not T:IsAreaReady(C.Position-V(1,3.5,1),C.Position+V(1,3.5,1)) do
 assert(os.clock()<Deadline,"half-metre stationary automatic demand remained unavailable")
 assert(not T:GetSourceInfo().DemandBudgetExceeded,"half-metre actor exceeded regional budget") task.wait()
end
Deadline=os.clock()+20
while true do
 local Position=C.Position local Extents=V(C.CapsuleRadius,C.CapsuleHeight*.5+1.25,C.CapsuleRadius)
 local Ready=true
 for _,Offset in {V(1,0,0),V(-1,0,0),V(0,1,0),V(0,-1,0),V(0,0,1),V(0,0,-1)} do
  local End=Position+Offset
  Ready=Ready and T:IsAreaReady(Position:Min(End)-Extents,Position:Max(End)+Extents)
 end
 if Ready then break end
 assert(os.clock()<Deadline,"bounded input reversal or jump demand never became ready")
 assert(not T:GetSourceInfo().DemandBudgetExceeded,"bounded reversal exceeded source budget")
 C.Velocity=V(0,0,0) task.wait()
end
local Before=C.Position.Y C.Velocity=V(0,-10000,0) Deadline=os.clock()+20
while C.Position.Y>Before-40 do
 assert(os.clock()<Deadline,"fast falling stalled beyond automatic source demand") task.wait()
end
script:SetAttribute("SourceWalkingVerified",true)
)lua");
        Driver->SetParent(World);
        HeadlessRenderer Renderer(Vector2(64.f, 64.f));
        Engine Runtime(World, &Renderer, {}, EngineProviderConfiguration{.AudioEnabled = false, .Persistence = MakeMemoryPersistenceProvider()});
        Runtime.ProcessService->Alive = true;
        bool Denied{};
        {
            ExecutionDomainScope Worker(ExecutionDomain::Worker);
            try { Runtime.PollSourcePreparation(); } catch (const std::logic_error &) { Denied = true; }
        }
        if (!Denied) throw std::runtime_error("source publication escaped Main ownership");
        const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(45);
        while (std::chrono::steady_clock::now() < Deadline && !Driver->GetAttributeValue("SourceWalkingVerified") && Driver->Status != ScriptStatus::Error) {
            Runtime.Step(); Runtime.PollSourcePreparation(); std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        const auto Verified = Driver->GetAttributeValue("SourceWalkingVerified");
        Runtime.Destroy();
        if (!Verified) throw std::runtime_error("[Terrain:SourceWalking] " + Driver->ErrorMessage);
    }
}
int main(int Argc,char **Argv) try {
    BootstrapNativeRuntimeSchema();
    TestHierarchicalVisualBinding();
    if(Argc==2 && std::string_view(Argv[1])=="--visual-hierarchy") {
        std::cout<<"[Terrain:VisualSourceBindingTests] Passed\n";return 0;
    }
    TestHalfMetreAutomaticWalking();
    auto World = std::make_shared<DataModel>();
    auto PlayersValue = std::dynamic_pointer_cast<Players>(World->GetService("Players"));
    PlayersValue->SetDefaultControllerEnabled(false);
    const auto Driver = std::make_shared<Script>(); Driver->SetName("SourceBindingAcceptance");
    Driver->SetRunContext(Enums::RunContext::Server);
    Driver->SetSource(R"lua(

local VisualWorld=game:GetService("Workspace")
assert(not pcall(function() VisualWorld:ConfigureVisuals({Unknown=true}) end))
assert(not pcall(function() VisualWorld:ConfigureVisuals({MaximumDistance=0/0}) end))
assert(not pcall(function() VisualWorld:ConfigureVisuals({MaximumDistance=8192}) end))
assert(not pcall(function() VisualWorld:ConfigureVisuals({LodEnterDistance=64,LodExitDistance=96}) end))
assert(not pcall(function() VisualWorld:ConfigureVisuals({ResidentGeometryBudget=268435457}) end))
assert(not pcall(function() VisualWorld:ConfigureVisuals({TerrainResidentGeometryBudget=268435457}) end))
assert(not pcall(function() VisualWorld:ConfigureVisuals({PreparedGeometryBudget=33554433}) end))
for _,Field in {"ResidentGeometryBudget","PreparedGeometryBudget","TerrainResidentGeometryBudget","TerrainPreparedGeometryBudget"} do
 for _,Invalid in {-1,.5,0/0,math.huge,9007199254740992,"1048576",true} do
  assert(not pcall(function() VisualWorld:ConfigureVisuals({[Field]=Invalid}) end))
 end
end
for _,Invalid in {1,1048575,33554432,33554433} do
 assert(not pcall(function() VisualWorld:ConfigureVisuals({TerrainResidentGeometryBudget=Invalid}) end))
end
for _,Invalid in {1,1048575,8388608,8388609} do
 assert(not pcall(function() VisualWorld:ConfigureVisuals({TerrainPreparedGeometryBudget=Invalid}) end))
end
for _,Invalid in {-1,17,0/0,math.huge,"4"} do
 assert(not pcall(function() VisualWorld:ConfigureVisuals({BlockGridLodErrorPixels=Invalid}) end))
end
-- All14 public fields pass the same authoritative gateway; explicit quality
-- is independent of simulation/collision capacity and remains exact at zero.
VisualWorld:ConfigureVisuals({Enabled=true,TerrainLod=true,BlockGridLod=true,MaterialBlending=true,HierarchicalTerrain=true,
 BlockGridLodErrorPixels=4,MaximumDistance=256,DetailedDistance=96,LodEnterDistance=128,LodExitDistance=96,
 ResidentGeometryBudget=33554432,PreparedGeometryBudget=8388608,TerrainResidentGeometryBudget=25165824,TerrainPreparedGeometryBudget=4194304})
-- These validate numerical policy profiles only, not sustainable coverage or
-- hardware qualification. Omitted/zero partitions retain the old equal split.
VisualWorld:ConfigureVisuals({ResidentGeometryBudget=67108864,PreparedGeometryBudget=16777216,TerrainResidentGeometryBudget=41943040,TerrainPreparedGeometryBudget=8388608})
VisualWorld:ConfigureVisuals({ResidentGeometryBudget=134217728,PreparedGeometryBudget=33554432,TerrainResidentGeometryBudget=83886080,TerrainPreparedGeometryBudget=16777216})
VisualWorld:ConfigureVisuals({ResidentGeometryBudget=201326592,PreparedGeometryBudget=33554432,TerrainResidentGeometryBudget=167772160,TerrainPreparedGeometryBudget=16777216})
-- The old ceiling plus one byte and the new exact maximum remain integral.
VisualWorld:ConfigureVisuals({ResidentGeometryBudget=134217729})
VisualWorld:ConfigureVisuals({ResidentGeometryBudget=268435456,TerrainResidentGeometryBudget=267386880})
for _,Invalid in {267386881,268435456,268435457,9007199254740992} do
 assert(not pcall(function() VisualWorld:ConfigureVisuals({ResidentGeometryBudget=268435456,TerrainResidentGeometryBudget=Invalid}) end))
end
VisualWorld:ConfigureVisuals({ResidentGeometryBudget=2097152,PreparedGeometryBudget=2097152,TerrainResidentGeometryBudget=1048576,TerrainPreparedGeometryBudget=1048576})
assert(not pcall(function() VisualWorld:ConfigureVisuals({ResidentGeometryBudget=2097152,TerrainResidentGeometryBudget=1048577}) end))
assert(not pcall(function() VisualWorld:ConfigureVisuals({PreparedGeometryBudget=2097152,TerrainPreparedGeometryBudget=1048577}) end))
VisualWorld:ConfigureVisuals({Enabled=true,BlockGridLod=true,BlockGridLodErrorPixels=0})
VisualWorld:ConfigureVisuals({Enabled=false})
local W=game:GetService("Workspace") local T=W.Terrain local V=Vector3.new
local Character=Instance.new("KinematicCharacter") Character.Parent=W Character.Position=V(8,11,8)
local Root=Instance.new("Part") Root.Anchored=true Root.CanCollide=false Root.Size=V(2,4,2) Root.Parent=Character
Character.RootPart=Root game:GetService("Players").LocalPlayer.Character=Character
assert(not T:GetSourceInfo().SourceAvailable)
assert(not pcall(function() T:ConfigureSource({Kind="Procedural",Slot="main",Version="test-v1",Unknown=true}) end))
T:ConfigureSource({Kind="Procedural",Slot="main",Version="test-v1",Seed="271828",Configuration="sphere",AutomaticDemand=true})
assert(not pcall(function() T:ConfigureSource({Kind="Procedural",Slot="main",Version="test-v2"}) end))
local Initial=T:GetSourceInfo()
assert(Initial.SourceAvailable and Initial.Kind=="Procedural" and Initial.Seed=="271828" and Initial.Configuration=="sphere")
assert(not pcall(function() Initial.Revision="99" end))
assert(not pcall(function() T:ReadRegion(V(8,4,8),V(9,5,9)) end),"unresolved source read became air")
assert(not T:IsAreaReady(V(7,3,7),V(9,6,9)))
local Params=RaycastParams.new() Params.IncludeTerrain=true
assert(not pcall(function() W:Raycast(V(8,12,8),V(0,-12,0),Params) end),"unresolved query became empty success")
local A=assert(W:RequestCollisionArea(V(7,3,7),V(9,6,9),30,"Interactive"))
local B=assert(W:RequestCollisionArea(V(7,3,7),V(9,6,9),30))
local Generated=0
local function Pump()
    local Request=T:TakeSourceRequest()
    if not Request then task.wait() return end
    assert(Request.Seed=="271828" and Request.Version=="test-v1" and Request.Configuration=="sphere")
    local Min,Max=Request.Min,Request.MaxExclusive
    local Data=buffer.create((Max.X-Min.X)*(Max.Y-Min.Y)*(Max.Z-Min.Z)*6) local At=0
    for Z=Min.Z,Max.Z-1 do
        for Y=Min.Y,Max.Y-1 do for X=Min.X,Max.X-1 do
            local Distance=(V(X,Y,Z)-V(8,4,8)).Magnitude-4
            local D=if Distance>3 then 32767 else math.clamp(math.floor(Distance*256),-32767,32767)
            buffer.writei16(Data,At,D) buffer.writeu32(Data,At+2,if D<0 then 1 else 0) At+=6
        end end
        if Z%4==0 then task.wait() end
    end
    local Accepted,Why=T:CompleteSourceRequest(Request.Token,Data)
    assert(Accepted,Why) Generated+=1
    assert(not T:CompleteSourceRequest(Request.Token,Data),"completed generation token replayed")
end
local function Until(Condition)
    for _=1,10000 do if Condition() then return end Pump() end
    error("public source acceptance deadline")
end
Until(function() return A:GetStatus().Collision=="Ready" and B:GetStatus().Collision=="Ready" end)
assert(Generated>=27 and T:GetGridInfo().Revision=="1","residency fabricated a logical revision")
local Data,Revision=T:ReadRegion(V(8,4,8),V(9,5,9)) assert(Revision=="1" and buffer.readi16(Data,0)<0)
local Hit=W:Raycast(V(8,12,8),V(0,-12,0),Params) assert(Hit and Hit.Instance==T)
Character.Position=V(8,11,8) Character.Velocity=V(0,0,0)
local Moved=Character:Move(V(1,0,0)) assert(Moved.Position.X>8.9)
Character.Position=V(30,11,8) local Before=Character.Position
assert(not pcall(function() Character:Move(V(8,0,0)) end),"motion crossed unresolved intermediate source coverage")
assert(Character.Position==Before)
Character.Position=V(9,11,8)
local function Commit(Ticket)
    Until(function()
        local Receipt=T:GetEditStatus(Ticket)
        assert(Receipt and (Receipt.Status=="Pending" or Receipt.Status=="Committed"),Receipt and Receipt.Status)
        return Receipt.Status=="Committed" and Receipt.CollisionReady
    end)
    return T:GetEditStatus(Ticket).Revision
end
local Edited=Commit(T:PaintBall(V(8,4,8),2,3)) assert(Edited=="2" and T:GetGridInfo().Revision==Edited)
assert(not pcall(function() T:WriteRegion(V(8,4,8),V(9,5,9),Data,"1") end))
local Cleared=Commit(T:ClearRegion(V(8,4,8),V(9,5,9))) assert(Cleared=="3")
Until(function() local S=T:GetSourceInfo() return S.DurableReady and not S.Dirty end)
A:Release() for _=1,5 do task.wait() end
assert(B:GetStatus().Collision=="Ready","releasing one demand destroyed overlapping readiness")
Character.Position=V(136,11,8) assert(B:SetArea(V(135,3,7),V(137,6,9)))
Until(function() return B:GetStatus().Collision=="Ready" and T:GetResourceInfo().FieldPages==0 end)
assert(T:GetGridInfo().Revision==Cleared and T:GetSourceInfo().OverrideRegions==1,"retirement destroyed edits or fabricated a revision")
assert(not pcall(function() T:ReadRegion(V(8,4,8),V(9,5,9)) end),"nonresident content silently read as air")
Character.Position=V(8,11,8) assert(B:SetArea(V(7,3,7),V(9,6,9)))
Until(function() return B:GetStatus().Collision=="Ready" end)
local Returned,R=T:ReadRegion(V(8,4,8),V(9,5,9))
assert(R==Cleared and buffer.readi16(Returned,0)==32767 and buffer.readu32(Returned,2)==0,"semantic clear did not survive nondestructive re-admission")
Character.Position=V(8,80,8) Character.Velocity=V(0,0,0)
local Min,Max=V(0,64,0),V(31.99,95.99,31.99)
assert(B:SetArea(Min,Max))
Until(function() return B:GetStatus().Collision=="Ready" and T:GetResourceInfo().FieldPages==0 end)
assert(T:IsAreaReady(Min,Max),"exact area bounds gained a phantom lower lattice leaf")
assert(not T:IsAreaReady(V(8,4,8),V(9,5,9)),"unloaded lower content became successful air")
script:SetAttribute("SourceVerified",true)
)lua");
    Driver->SetParent(World);
    HeadlessRenderer Renderer(Vector2(64.f, 64.f));
    Engine Runtime(World, &Renderer, {}, EngineProviderConfiguration{.AudioEnabled = false, .Persistence = MakeMemoryPersistenceProvider()});
    Runtime.ProcessService->Alive = true;
    const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (std::chrono::steady_clock::now() < Deadline && Driver->Status != ScriptStatus::Finished && Driver->Status != ScriptStatus::Error) {
        Runtime.Step(); std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const auto Verified = Driver->GetAttributeValue("SourceVerified");
    if (!Verified) throw std::runtime_error("[Terrain:SourceBinding] " + Driver->ErrorMessage);
    const auto Capture = terrain::CaptureSceneTerrain(*World, ProjectId{{2, 7, 1, 8}});
    if (!Capture || Capture->Artifacts.size() < 2) throw std::runtime_error("[Terrain:SourceBinding] Source snapshot omitted nonresident content");
    Runtime.Destroy();
    std::cout << "[Terrain:SourceBindingTests] Passed\n"; return 0;
} catch (const std::exception &Error) { std::cerr << Error.what() << '\n'; return 1; }
