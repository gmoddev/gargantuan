// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/persistence/LocalPersistenceProvider.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "terrain/ScenePersistence.hpp"
#include "terrain/ThroughputTrace.hpp"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <string>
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
    void TestSourceStatus() {
#if defined(GARGANTUAN_WORK_TRACE)
        namespace Trace = terrain::trace;
        if (!Trace::Recording()) throw std::runtime_error("source-status control requires immediate bounded work tracing");
        {
            auto World = std::make_shared<DataModel>();
            auto Space = std::dynamic_pointer_cast<Workspace>(World->GetService("Workspace"));
            std::dynamic_pointer_cast<Players>(World->GetService("Players"))->SetDefaultControllerEnabled(false);
            auto Driver = std::make_shared<Script>(); Driver->SetName("SourceStatusAcceptance");
            Driver->SetRunContext(Enums::RunContext::Server);
            Driver->SetSource(R"lua(
local W=game:GetService("Workspace") local T=W.Terrain local V=Vector3.new
local Empty=T:GetSourceStatus()
assert(not Empty.SourceAvailable and next(Empty)=="SourceAvailable" and next(Empty,"SourceAvailable")==nil)
assert(not pcall(function() Empty.SourceAvailable=true end),"unconfigured status is mutable")
T:ConfigureSource({Kind="Procedural",Slot="physical-status",Version="status-v1",Seed="871904",Configuration="air",AutomaticDemand=false})
W:ConfigureVisuals({Enabled=true,TerrainLod=true,HierarchicalTerrain=true,MaximumDistance=256,DetailedDistance=32,LodEnterDistance=64,LodExitDistance=32})
local function Visual(K)
 if K=="VisualNumericalIntakeAllowed" or string.sub(K,1,14)=="VisualDispatch" then return false end -- constant service status, not optional coverage
 return string.sub(K,1,6)=="Visual" or string.sub(K,1,8)=="Exterior" or K=="AggregateSourcePreparationBytes"
end
local function Check()
 local S=T:GetSourceStatus() local Full=T:GetSourceInfo() -- no yield: exact same Main facts
 assert(S.ProgressiveServiceEnabled==false and S.VisualNumericalIntakeAllowed==false,"rejected service mode became active")
 assert(S.VisualDispatchWaiting==0 and S.VisualDispatchSubmitted==0 and S.VisualDispatchMetadataBytes==0,"removed dispatcher retained ownership")
 assert(Full.VisualHierarchical and Full.VisualTargets>0,"control did not activate optional visual diagnostics")
 for K,Value in S do assert(not Visual(K) and Full[K]==Value,"physical status parity: "..K) end
 for K,Value in Full do if not Visual(K) then assert(S[K]==Value,"missing physical status field: "..K) end end
 assert(not pcall(function() S.Required=999 end),"physical status is mutable")
 assert(S.SourceAvailable and S.Kind=="Procedural" and S.Version=="status-v1" and S.Configuration=="air")
 return S
end
local A=assert(W:RequestCollisionArea(V(7,3,7),V(9,6,9),30,"Interactive"))
local Deadline=os.clock()+20
-- Physical demand may become Required inside this initial Script turn. The
-- fixture submits actual visual demand only after Runtime.Step returns.
while true do
 local Full=T:GetSourceInfo()
 if Full.VisualConfigured and Full.VisualHierarchical and Full.VisualTargets>0 then break end
 assert(os.clock()<Deadline,"source status visual demand bootstrap deadline") task.wait()
end
while T:GetSourceStatus().Required==0 do assert(os.clock()<Deadline) task.wait() end
local Before=Check() assert(Before.Requested>0 and Before.Failed==0)
assert(not pcall(function()T:TakeSourceRequest("bad")end),"invalid physical-only selector accepted")
assert(not pcall(function()T:TakeSourceRequest(false,true)end),"extra selector argument accepted")
local R=assert(T:TakeSourceRequest(false)) assert(not R.Visual)
assert(T:FailSourceRequest(R.Token))
local Failed=Check() assert(Failed.Failed==Before.Failed+1 and Failed.Failures==Before.Failures+1 and Before.Failed==0)
assert(T:RetrySourceFailures()>0) assert(Check().Failed==0)
while A:GetStatus().Collision~="Ready" do
 assert(os.clock()<Deadline,"physical status admission deadline")
 local Request=T:TakeSourceRequest()
 if Request and Request.Visual then
  local S=T:GetSourceStatus()
  assert(S.Ready==S.Required or S.VisualNumericalIntakeAllowed,"optional request bypassed pending physical priority")
  if S.Ready~=S.Required then assert(A:GetStatus().Collision~="Ready","numerical intent certified pending collision") end
 elseif Request then
  local Data=buffer.create(32*32*32*6)
  for I=0,32*32*32-1 do buffer.writei16(Data,I*6,32767) end
  local Good,Why=T:CompleteSourceRequest(Request.Token,Data)
  while not Good and Why=="Busy" do task.wait() Good,Why=T:CompleteSourceRequest(Request.Token,Data) end
  assert(Good or Why=="Stale",Why)
 end
 task.wait()
end
local Ready=Check() assert(Ready.Ready==Ready.Required and Ready.Ready>0 and Ready.Revision=="1")
for _=1,12 do assert(T:GetSourceStatus().Ready==Ready.Ready) end
A:Release()
while T:GetSourceStatus().Required>0 or T:GetSourceStatus().Retiring>0 do assert(os.clock()<Deadline) task.wait() end
local Retired=Check() assert(Retired.Retirements>Ready.Retirements and Ready.Required>0 and Retired.Revision=="1")
script:SetAttribute("SourceStatusVerified",true)
)lua");
            Driver->SetParent(World);
            HeadlessRenderer Renderer(Vector2(64.f,64.f));
            Engine Runtime(World,&Renderer,{},EngineProviderConfiguration{.AudioEnabled=false,.Persistence=MakeMemoryPersistenceProvider()});
            struct Cleanup{Engine&Value;~Cleanup(){Value.Destroy();}}Cleanup{Runtime};
            Runtime.ProcessService->Alive=true;
            RenderCameraInput Camera;Camera.Position={0,64,0};Camera.FarPlane=256;
            const auto Deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
            while(std::chrono::steady_clock::now()<Deadline&&!Driver->GetAttributeValue("SourceStatusVerified")&&Driver->Status!=ScriptStatus::Error){
                Runtime.Step();Runtime.PollSourcePreparation();WorldRootTestAccess::Demand(*Space,Camera);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            const auto Verified=Driver->GetAttributeValue("SourceStatusVerified");const auto Failure=Driver->ErrorMessage;
            if(!Verified)throw std::runtime_error("[Terrain:SourceStatus] "+Failure);
            // Public dispatch under alternate read contexts; no mutation, callback or test hook.
            const auto Read=[&](RuntimeMode Mode,ScriptSecurityContext Context,std::string_view Text,bool Worker=false){
                ScriptEngine VM(World,{},Mode);
                // Capture the exact Terrain before restricting access; a denial
                // must come from the status call, not the service lookup.
                const auto CodeText=std::string("local StatusTerrain=game:GetService('Workspace').Terrain\nreturn function()\n")+
                    std::string(Text)+"\nend";
                std::size_t Size{};auto*Code=luau_compile(CodeText.data(),CodeText.size(),&VM.CompileOptions,&Size);
                if(!Code)throw std::runtime_error("source status read-context compile failed");
                auto Status=luau_load(VM.L,"=SourceStatusRead",Code,Size,0);std::free(Code);
                {
                    ScriptSecurityScope Setup(ScriptSecurityContext::CoreTrusted());
                    if(!Status)Status=lua_pcall(VM.L,0,1,0);
                }
                if(Status)throw std::runtime_error(lua_tostring(VM.L,-1));
                ScriptSecurityScope Security(std::move(Context));
                if(Worker){ExecutionDomainScope WorkerDomain(ExecutionDomain::Worker);Status=lua_pcall(VM.L,0,0,0);}
                else Status=lua_pcall(VM.L,0,0,0);
                if(Status)throw std::runtime_error(lua_tostring(VM.L,-1));
            };
            Read(RuntimeMode::NetworkClient,ScriptSecurityContext::ClientRuntime(),R"lua(
local S=StatusTerrain:GetSourceStatus()
assert(not S.SourceAvailable and next(S)=="SourceAvailable" and next(S,"SourceAvailable")==nil)
assert(not pcall(function()S.SourceAvailable=true end))
)lua");
            Read(RuntimeMode::Offline,{ScriptExecutionDomain::Server,ScriptCapabilitySet{}},R"lua(
assert(not pcall(function()return StatusTerrain:GetSourceStatus()end))
)lua");
            Read(RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),R"lua(
assert(not pcall(function()return StatusTerrain:GetSourceStatus()end))
)lua",true);
        }
        // All Engine/VM owners and their workers have drained before reading records.
        auto&Store=Trace::Owner();const auto Count=Store.Used.load(std::memory_order_acquire);
        if(Count>Store.Records.size())throw std::runtime_error("source status trace dropped records");
        std::size_t StatusQueries{},FullQueries{};
        for(std::size_t I=0;I<Count;++I){const auto&E=Store.Records[I];
            FullQueries+=std::string_view(E.Name)=="SourceHierarchyGetInfo";
            if(std::string_view(E.Name)!="TerrainSourceStatus")continue;
            ++StatusQueries;
            for(std::size_t J=0;J<Count;++J){const auto&Q=Store.Records[J];
                if(Q.Thread==E.Thread&&Q.Start>=E.Start&&Q.Start<E.Start+E.Elapsed&&std::string_view(Q.Name)=="SourceHierarchyGetInfo")
                    throw std::runtime_error("physical status evaluated the optional visual hierarchy");
            }
        }
        if(StatusQueries<12||FullQueries<4)throw std::runtime_error("source status control lacks actual status/full hierarchy observations");
        std::cout<<"[Terrain:SourceStatus] Queries="<<StatusQueries<<" FullQueries="<<FullQueries<<" NestedVisualQueries=0\n";
#else
        throw std::runtime_error("source-status control requires GARGANTUAN_WORK_TRACE");
#endif
    }
    void TestHierarchicalVisualBinding() {
        auto World = std::make_shared<DataModel>();
        auto Space = std::dynamic_pointer_cast<Workspace>(World->GetService("Workspace"));
        std::dynamic_pointer_cast<Players>(World->GetService("Players"))->SetDefaultControllerEnabled(false);
        const auto Driver = std::make_shared<Script>(); Driver->SetName("HierarchicalSourceBindingAcceptance");
        Driver->SetRunContext(Enums::RunContext::Server);
        Driver->SetSource(R"lua(
local W=game:GetService("Workspace") local T=W.Terrain
T:ConfigureSource({Kind="Procedural",Slot="visual-halo",Version="halo-v1",Seed="871904",AutomaticDemand=false})
local Exterior={Representation="ExteriorHeightfieldV1",Provider="Procedural",Version="height-v1",MaterialModel="SurfaceLayersV1",ExteriorContract="ClosedOuterEnvelopeV1",
 Domain={MinX=-8192,MinZ=-8192,MaxXExclusive=8192,MaxZExclusive=8192},MinimumY=0,MaximumY=48,MaximumError=44,ErrorLinear=1.04,ErrorQuadratic=0,ClosedShellDepth=1}
T:ConfigureVisualSource(Exterior)
local Configured=T:GetSourceInfo()assert(Configured.ExteriorConfigured and #Configured.ExteriorBinding==64 and Configured.Revision=="1","visual facade changed canonical content")
T:ConfigureVisualSource(Exterior)
assert(T:GetSourceInfo().ExteriorBinding==Configured.ExteriorBinding and T:GetSourceInfo().Revision=="1","exact reopened descriptor was not idempotent")
local Bad=table.clone(Exterior)Bad.Unknown=true assert(not pcall(function()T:ConfigureVisualSource(Bad)end),"unknown exterior field accepted")
Bad=table.clone(Exterior)Bad.Version="changed"assert(not pcall(function()T:ConfigureVisualSource(Bad)end),"live visual binding changed")
Bad=table.clone(Exterior)Bad.MaximumError=.25 assert(not pcall(function()T:ConfigureVisualSource(Bad)end),"same-version incompatible error descriptor accepted")
Bad=table.clone(Exterior)Bad.Domain={MinX=0,MinZ=0,MaxXExclusive=0,MaxZExclusive=1}assert(not pcall(function()T:ConfigureVisualSource(Bad)end),"empty exterior domain accepted")
assert(T:GetSourceInfo().ExteriorBinding==Configured.ExteriorBinding,"rejected descriptor partially installed")
W:ConfigureVisuals({Enabled=true,TerrainLod=true,HierarchicalTerrain=true,MaximumDistance=256,DetailedDistance=32,LodEnterDistance=64,LodExitDistance=32})
local Requests=0 local Deadline=os.clock()+20
while T:GetSourceInfo().VisualReady==0 do
 assert(os.clock()<Deadline,"public hierarchical source did not publish")
 local R=T:TakeSourceRequest()
 if not R then task.wait() continue end
 assert(R.Visual and R.SamplesPerAxis==35 and R.Stride==2^R.Level,"hierarchical metadata lost at public boundary")
 assert(R.Representation=="VolumeV1"and R.SampleSpacing==1,"legacy volume transport changed representation")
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
  while not Good and Reason=="Busy" do
   assert(os.clock()<Deadline,"public visual completion remained Busy")
   task.wait()
   Good,Reason=T:CompleteSourceRequest(R.Token,Data)
  end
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
    if(Argc==2&&std::string_view(Argv[1])=="--source-status"){
        TestSourceStatus();std::cout<<"[Terrain:SourceStatusTests] Passed\n";return 0;
    }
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
assert(not pcall(function() VisualWorld:ConfigureVisuals({Unknown=true}) end),"[Terrain:SourceBinding:Policy] Expected rejection: UnknownOption")
assert(not pcall(function() VisualWorld:ConfigureVisuals({MaximumDistance=0/0}) end),"[Terrain:SourceBinding:Policy] Expected rejection: NonfiniteDistance")
assert(not pcall(function() VisualWorld:ConfigureVisuals({MaximumDistance=8192}) end),"[Terrain:SourceBinding:Policy] Expected rejection: DistanceCeiling")
assert(not pcall(function() VisualWorld:ConfigureVisuals({LodEnterDistance=64,LodExitDistance=96}) end),"[Terrain:SourceBinding:Policy] Expected rejection: InvalidLodHysteresis")
assert(not pcall(function() VisualWorld:ConfigureVisuals({ResidentGeometryBudget=1073741825}) end),"[Terrain:SourceBinding:Policy] Expected rejection: ResidentGeometryCeiling")
assert(not pcall(function() VisualWorld:ConfigureVisuals({TerrainResidentGeometryBudget=536870913}) end),"[Terrain:SourceBinding:Policy] Expected rejection: DefaultTerrainResidentShare")
assert(not pcall(function() VisualWorld:ConfigureVisuals({PreparedGeometryBudget=201326593}) end),"[Terrain:SourceBinding:Policy] Expected rejection: PreparedGeometryCeiling")
assert(not pcall(function() VisualWorld:ConfigureVisuals({TerrainPreparedGeometryBudget=134217729}) end),"[Terrain:SourceBinding:Policy] Expected rejection: TerrainPreparedGeometryCeiling")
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
VisualWorld:ConfigureVisuals({PreparedGeometryBudget=67108865})
VisualWorld:ConfigureVisuals({ResidentGeometryBudget=335544320,PreparedGeometryBudget=41943040,TerrainResidentGeometryBudget=268435456,TerrainPreparedGeometryBudget=33554432})
VisualWorld:ConfigureVisuals({ResidentGeometryBudget=536870912,TerrainResidentGeometryBudget=535822336,PreparedGeometryBudget=67108864})
-- Exact accepted1GiB ceiling and required1MiB remaining share; configuration only, not allocated-resource qualification.
VisualWorld:ConfigureVisuals({ResidentGeometryBudget=1073741824,TerrainResidentGeometryBudget=1072693248,PreparedGeometryBudget=201326592,TerrainPreparedGeometryBudget=134217728})
for _,Invalid in {535822337,536870912,536870913,9007199254740992} do
 assert(not pcall(function() VisualWorld:ConfigureVisuals({ResidentGeometryBudget=536870912,TerrainResidentGeometryBudget=Invalid}) end))
end
VisualWorld:ConfigureVisuals({PreparedGeometryBudget=142606336,TerrainPreparedGeometryBudget=134217728})
VisualWorld:ConfigureVisuals({PreparedGeometryBudget=201326592,TerrainPreparedGeometryBudget=134217728})
assert(not pcall(function() VisualWorld:ConfigureVisuals({PreparedGeometryBudget=201326593}) end))
assert(not pcall(function() VisualWorld:ConfigureVisuals({PreparedGeometryBudget=201326592,TerrainPreparedGeometryBudget=134217729}) end))
-- Zero shares at the historical total still select Terrain32/BlockGrid32.
VisualWorld:ConfigureVisuals({PreparedGeometryBudget=67108864,TerrainPreparedGeometryBudget=0})
-- The new public maximum retains equal halves when no share is requested.
VisualWorld:ConfigureVisuals({PreparedGeometryBudget=201326592,TerrainPreparedGeometryBudget=0})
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
local Lake=Instance.new("WaterBody")
Lake.Center=V(8,9,8) Lake.Width=8 Lake.Length=8 Lake.TerrainDepthLimit=5
Lake.DepthMode=Enum.WaterDepthMode.Terrain Lake.Parent=W
local Probe=V(8,8.5,8)
local function WaterGap(Reason)
    local S=W:SampleWater(Probe)
    assert(S.Status=="Unavailable" and S.Reason==Reason and S.SurfaceHeight==nil,"bed availability: "..tostring(S.Reason))
end
WaterGap("TerrainCoverage")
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
local Water=W:SampleWater(Probe)
assert(Water.Status=="Ready" and Water.BedHeight==8 and Water.ColumnDepth==1 and Water.IsSubmerged,"source-backed water column")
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
assert(W:SampleWater(Probe).WaterRevision==Water.WaterRevision,"painting rebuilt water geometry")
assert(not pcall(function() T:WriteRegion(V(8,4,8),V(9,5,9),Data,"1") end))
local Cleared=Commit(T:ClearRegion(V(8,4,8),V(9,5,9))) assert(Cleared=="3")
WaterGap("UnsupportedColumn")
Until(function() local S=T:GetSourceInfo() return S.DurableReady and not S.Dirty end)
A:Release() for _=1,5 do task.wait() end
assert(B:GetStatus().Collision=="Ready","releasing one demand destroyed overlapping readiness")
Character.Position=V(136,11,8) assert(B:SetArea(V(135,3,7),V(137,6,9)))
Until(function() return B:GetStatus().Collision=="Ready" and T:GetResourceInfo().FieldPages==0 end)
assert(T:GetGridInfo().Revision==Cleared and T:GetSourceInfo().OverrideRegions==1,"retirement destroyed edits or fabricated a revision")
assert(not pcall(function() T:ReadRegion(V(8,4,8),V(9,5,9)) end),"nonresident content silently read as air")
WaterGap("TerrainCoverage")
Character.Position=V(8,11,8) assert(B:SetArea(V(7,3,7),V(9,6,9)))
Until(function() return B:GetStatus().Collision=="Ready" end)
local Returned,R=T:ReadRegion(V(8,4,8),V(9,5,9))
assert(R==Cleared and buffer.readi16(Returned,0)==32767 and buffer.readu32(Returned,2)==0,"semantic clear did not survive nondestructive re-admission")
WaterGap("UnsupportedColumn")
assert(W:SampleWater(V(9,8,8)).Status=="Ready","neighboring support was lost on readmission")
Character.Position=V(8,80,8) Character.Velocity=V(0,0,0)
local Min,Max=V(0,64,0),V(31.99,95.99,31.99)
assert(B:SetArea(Min,Max))
Until(function() return B:GetStatus().Collision=="Ready" and T:GetResourceInfo().FieldPages==0 end)
assert(T:IsAreaReady(Min,Max),"exact area bounds gained a phantom lower lattice leaf")
assert(not T:IsAreaReady(V(8,4,8),V(9,5,9)),"unloaded lower content became successful air")
WaterGap("TerrainCoverage")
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
