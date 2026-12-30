// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/KinematicCharacter.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/network/SpatialTransferProtection.hpp"
#include "gargantuan/blockgrid/Edit.hpp"
#include "gargantuan/blockgrid/Assets.hpp"
#include "gargantuan/blockgrid/VisualSource.hpp"
#include "../../src/network/BlockGridPeer.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/SourceMount.hpp"
#include "gargantuan/services/AssetService.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/render/RenderProjection.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include <luacode.h>
#include <fstream>
#include <format>
#include <iostream>
#include <set>
#include <stdexcept>
#include <thread>
#include <chrono>

namespace gargantuan {
	struct WorldRootTestAccess {
		static void Backend(WorldRoot &World, std::unique_ptr<IPhysicsBackend> Value) { World.Physics = PhysicsWorld(std::move(Value)); }
		static bool Sync(WorldRoot &World) { return World.SyncBlockGridCollision(); }
		static auto Info(const WorldRoot &World, const BlockGrid &Grid) { return World.GetGridCollisionInfo(Grid); }
		static bool StartVisualQueue(WorldRoot &World) { World.InitializeTerrain(); World.InitializeTerrainRuntime(RuntimeMode::Offline); return World.HasTerrainRuntime(); }
		static void Visuals(WorldRoot &World,bool Enabled) {
			WorldVisualPolicy Policy; Policy.Enabled=Enabled; Policy.BlockGridLod=Enabled;
			World.VisualPolicy=std::make_unique<const WorldVisualPolicy>(Policy); ++World.VisualPolicyRevision;
		}
	};
}

namespace {
	using namespace gargantuan;
	void Check(bool Value,const char* Message) { if (!Value) throw std::runtime_error(Message); }
	void Run(const std::shared_ptr<DataModel>& World, RuntimeMode Mode, ScriptSecurityContext Context, std::string_view Text) {
		ScriptEngine Engine(World,{},Mode);
		ScriptSecurityScope Security(std::move(Context));
		std::size_t Size=0;
		auto* Code=luau_compile(Text.data(),Text.size(),&Engine.CompileOptions,&Size);
		Check(Code!=nullptr,"compile failed");
		auto Status=luau_load(Engine.L,"=BlockGridNative",Code,Size,0);
		std::free(Code);
		if (!Status) {
			lua_pushcfunction(Engine.L,[](lua_State *L) {
				const char *Message=lua_tostring(L,1);
				const char *Trace=lua_debugtrace(L);
				lua_pushfstring(L,"%s\n%s",Message?Message:"VM error",Trace?Trace:"");
				return 1;
			},"BlockGridTestTrace");
			lua_insert(Engine.L,-2);
			Status=lua_pcall(Engine.L,0,0,lua_gettop(Engine.L)-1);
		}
		if (Status) throw std::runtime_error(lua_tostring(Engine.L,-1));
	}
	void TestLogicalVisualSourceBindings() {
		auto Game=std::make_shared<DataModel>();
		auto Space=std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		const auto Managed=[&](RuntimeMode Mode,Enums::RunContext Context,std::string Text){
			auto Engine=std::make_shared<ScriptEngine>(Game,std::function<void(std::string,std::string)>{},Mode);
			auto Driver=std::make_shared<Script>();Driver->SetName("LogicalVisualBoundary");Driver->SetRunContext(Context);Driver->SetSource(std::move(Text));Driver->SetParent(Game);
			if(Driver->Step(Engine->L)!=ScriptStatus::Finished)throw std::runtime_error("[BlockGrid:VisualBoundary] "+Driver->ErrorMessage);
			Driver->SetEnabled(false);Engine->ShutdownRuntime();return Driver;
		};
		const auto Creator=Managed(RuntimeMode::Offline,Enums::RunContext::Server,R"lua(
local W=game:GetService("Workspace") local V=Vector3.new
local function Template(Name)
 local G=Instance.new("BlockGrid") G.Name=Name G.CanCollide=false G.CanQuery=false G.Parent=W return G
end
local G=Template("VisualBoundaryProcedural")
local function Deny(C) assert(not pcall(function() G:ConfigureVisualSource(C) end),"malformed visual configuration was admitted") end
for _,C in {
 {Kind="Other",Version="v1"}, {Kind=3,Version="v1"}, {Kind="Procedural",Version=""},
 {Kind="Procedural",Version="v1",Unknown=true}, {Kind="Procedural",Version="v1",MinY=-8},
 {Kind="Procedural",Version="v1",MaxExclusiveY=49}, {Kind="Procedural",Version="v1",MinY="-8",MaxExclusiveY=49},
 {Kind="Procedural",Version="v1",MinY=false,MaxExclusiveY=49}, {Kind="Procedural",Version="v1",MinY=0/0,MaxExclusiveY=49},
 {Kind="Procedural",Version="v1",MinY=-8.5,MaxExclusiveY=49}, {Kind="Procedural",Version="v1",MinY=49,MaxExclusiveY=-8},
 {Kind="Procedural",Version="v1",MinY=-1048577,MaxExclusiveY=49}, {Kind="Authored",Version="map-v1"},
} do Deny(C) end
G:ConfigureVisualSource({Kind="Procedural",Version="v1",Seed="seed",Configuration="fixture",MinY=-8,MaxExclusiveY=49})
assert(G:GetVisualSourceInfo().Configured and G:GetBlock(V(0,0,0))==nil)
local Info=G:GetVisualSourceInfo() assert(not pcall(function() Info.Ready=100 end))
local Revision=Info.Revision
for _,Bounds in {{V(0,0,0)},{"bad",V(1,1,1)},{V(0,0,0),"bad"},{V(.5,0,0),V(1,1,1)},
 {V(0,0,0),V(0,1,1)},{V(2,0,0),V(1,1,1)},{V(-1048577,0,0),V(1,1,1)}} do
 assert(not pcall(function() G:InvalidateVisualRegion(Bounds[1],Bounds[2]) end),"invalid regional source bounds admitted")
end
G:InvalidateVisualRegion(V(-1,-1,-1),V(0,0,0)) assert(G:GetVisualSourceInfo().Revision==Revision,"regional invalidation advanced unrelated source epoch")
local Physical=Instance.new("BlockGrid") Physical.Parent=W
assert(not pcall(function() Physical:ConfigureVisualSource({Kind="Procedural",Version="v1"}) end))
Physical:Destroy()
local Occupied=Template("Occupied") Occupied:SetBlock(V(0,0,0),"Stone")
assert(not pcall(function() Occupied:ConfigureVisualSource({Kind="Procedural",Version="v1"}) end)) Occupied:Destroy()
local Map=Instance.new("BlockGrid") Map.Name="VisualBoundaryMap" Map.Parent=game
Map:Fill(V(0,0,0),V(8,8,8),"Stone")
local A=Template("VisualBoundaryAuthored")
Map.CFrame=CFrame.new(1,0,0)
assert(not pcall(function() A:ConfigureVisualSource({Kind="Authored",Version="map-v1",SourceGrid=Map}) end),"foreign authored cell chart admitted")
Map.CFrame=CFrame.new() A.CellSize=2
assert(not pcall(function() A:ConfigureVisualSource({Kind="Authored",Version="map-v1",SourceGrid=Map}) end),"foreign authored cell size admitted")
A.CellSize=1
local Wrong=Instance.new("Part") Wrong.Parent=W
assert(not pcall(function() A:ConfigureVisualSource({Kind="Authored",Version="map-v1",SourceGrid=Wrong}) end)) Wrong:Destroy()
A:ConfigureVisualSource({Kind="Authored",Version="map-v1",SourceGrid=Map,MinY=0,MaxExclusiveY=8})
assert(A:GetVisualSourceInfo().Configured and A:TakeVisualRequest()==nil and A:GetBlock(V(0,0,0))==nil)
Deny({Kind="Procedural",Version="v1",SourceGrid=Map})
local Resident=Template("VisualBoundaryResident") Resident.CFrame=CFrame.new(1,0,0)
assert(not pcall(function() G:RegisterVisualResident(Resident,V(0,0,0),V(16,16,16)) end),"foreign resident chart suppressed visual content")
Resident.CFrame=CFrame.new()
G:RegisterVisualResident(Resident,V(0,0,0),V(16,16,16))
G:RegisterVisualResident(Resident,V(16,0,0),V(32,16,16))
G:UnregisterVisualResident(Resident,V(0,0,0),V(16,16,16))
G:UnregisterVisualResident(Resident,V(16,0,0),V(32,16,16)) Resident:Destroy()
Map:Destroy() assert(A:GetVisualSourceInfo().Configured,"authored map retirement destroyed the captured baseline")
)lua");
		const auto Grid=std::dynamic_pointer_cast<BlockGrid>(Space->FindFirstChild("VisualBoundaryProcedural",false));
		Check(Grid&&Grid->GetField().GetOccupiedCount()==0,"logical template materialized authoritative cells");
		WorldRootTestAccess::Visuals(*Space,true);
		Grid->UpdateVisualSourceDemand(MakeLookAtRenderCameraInput({0,20,0},{0,0,0},{0,0,1},75));
		Managed(RuntimeMode::Offline,Enums::RunContext::Server,R"lua(
local G=game:GetService("Workspace").VisualBoundaryProcedural local V=Vector3.new
local R=assert(G:TakeVisualRequest(),"native visual demand did not issue a request")
assert(R.Version=="v1" and R.Seed=="seed" and R.Configuration=="fixture" and R.Batch==0)
assert(not pcall(function() R.Token="forged" end),"request was mutable")
local Good,Why=G:CompleteVisualRequest("bad-token",{Features={},Bindings={}}) assert(not Good and Why=="Stale")
local P=R.Min+V(1,1,1)
local F={Min=P,MaxExclusive=P+V(1,1,1),Definition="Stone"}
local function Deny(Payload) assert(not pcall(function() G:CompleteVisualRequest(R.Token,Payload) end),"malformed source result was admitted") end
Deny({Features={},Bindings={},Unknown=true})
Deny({Features={},Bindings=false}) Deny({Features={F}})
Deny({Features={F},Bindings={Stone="bad-digest"}})
Deny({Features={F},Bindings={}})
Deny({Features={F},Bindings={Stone=G:GetDefinitionDigest("Stone"),Brick=G:GetDefinitionDigest("Brick")}})
Deny({Features={Named=F},Bindings={}})
Deny({Features={[2]=F},Bindings={Stone=G:GetDefinitionDigest("Stone")}})
Deny({Features={{Min="not a vector",MaxExclusive=P+V(1,1,1),Definition="Stone"}},Bindings={Stone=G:GetDefinitionDigest("Stone")}})
Deny({Features={{Min=P,MaxExclusive=P+V(1,1,1),Definition="Stone",Clear=true}},Bindings={}})
Deny({Features={{Min=P,MaxExclusive=P+V(1,1,1),Definition="missing-definition"}},Bindings={}})
Good,Why=G:CompleteVisualRequest(R.Token,{Features={{Min=P,MaxExclusive=P,Definition="Stone"}},Bindings={Stone=G:GetDefinitionDigest("Stone")}})
assert(not Good and Why=="InvalidFeatureBounds","invalid native feature bounds were accepted")
Good,Why=G:CompleteVisualRequest(R.Token,{Features={F},Bindings={Stone=G:GetDefinitionDigest("Stone")},More=true})
assert(Good,Why)
assert(not G:CompleteVisualRequest(R.Token,{Features={},Bindings={}}),"completed token replayed")
local Next=assert(G:TakeVisualRequest()) assert(Next.Batch==1 and Next.Min==R.Min and Next.Level==R.Level)
assert(G:FailVisualRequest(Next.Token) and not G:FailVisualRequest(Next.Token),"failure token replayed")
assert(G:GetVisualSourceInfo().Failed==1 and G:GetBlock(P)==nil)
)lua");
		// The public boundary requires a current same-world server Script, not
		// merely a capability-bearing anonymous or retired security context.
		Run(Game,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),R"lua(
assert(not pcall(function() game.Workspace.VisualBoundaryProcedural:InvalidateVisualSource() end))
assert(not pcall(function() game.Workspace.VisualBoundaryProcedural:InvalidateVisualRegion(Vector3.zero,Vector3.new(1,1,1)) end))
)lua");
		auto Retired=ScriptSecurityContext::ServerRuntime();Retired.IssuingScript=Creator->GetObjectId();Retired.ExecutionGeneration=Creator->GetExecutionGeneration();
		Run(Game,RuntimeMode::Offline,Retired,R"lua(
assert(not pcall(function() game.Workspace.VisualBoundaryProcedural:InvalidateVisualSource() end),"retired script retained source authority")
assert(not pcall(function() game.Workspace.VisualBoundaryProcedural:InvalidateVisualRegion(Vector3.zero,Vector3.new(1,1,1)) end),"retired script invalidated regional source")
)lua");
		Managed(RuntimeMode::NetworkServer,Enums::RunContext::Server,R"lua(
assert(not pcall(function() game.Workspace.VisualBoundaryProcedural:InvalidateVisualSource() end),"network runtime bypassed offline source boundary")
)lua");
		Managed(RuntimeMode::Offline,Enums::RunContext::Client,R"lua(
assert(not pcall(function() game.Workspace.VisualBoundaryProcedural:InvalidateVisualSource() end),"client mutated authoritative visual source")
)lua");
		auto Other=std::make_shared<DataModel>();
		Run(Other,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),R"lua(
local G=Instance.new("BlockGrid") G.Name="ForeignVisualBoundary" G.CanCollide=false G.CanQuery=false G.Parent=game.Workspace
)lua");
		{
			auto Engine=std::make_shared<ScriptEngine>(Other,std::function<void(std::string,std::string)>{},RuntimeMode::Offline);
			auto Driver=std::make_shared<Script>();Driver->SetRunContext(Enums::RunContext::Server);Driver->SetParent(Game);
			Driver->SetSource(R"lua(
assert(not pcall(function() game.Workspace.ForeignVisualBoundary:ConfigureVisualSource({Kind="Procedural",Version="v1"}) end),"foreign DataModel script acquired source authority")
)lua");
			if(Driver->Step(Engine->L)!=ScriptStatus::Finished)throw std::runtime_error("[BlockGrid:VisualBoundary] "+Driver->ErrorMessage);
			Driver->SetEnabled(false);Engine->ShutdownRuntime();
		}
		Other->Destroy();
		// Exercise actual native WorldRoot queue rebinding, not just two fake
		// dispatch callbacks. Destroying the former region drains its worker pool.
		auto Before=std::make_shared<SpatialRegion>();Before->SetName("VisualQueueBefore");Before->SetParent(Space);
		auto After=std::make_shared<SpatialRegion>();After->SetName("VisualQueueAfter");After->SetParent(Space);
		Check(WorldRootTestAccess::StartVisualQueue(*Before)&&WorldRootTestAccess::StartVisualQueue(*After),"native owner-rebind fixture requires both existing Terrain queues");
		WorldRootTestAccess::Visuals(*Before,true);WorldRootTestAccess::Visuals(*After,true);
		Managed(RuntimeMode::Offline,Enums::RunContext::Server,R"lua(
local W=game:GetService("Workspace") local Map=Instance.new("BlockGrid") Map.Parent=game
Map:Fill(Vector3.new(0,0,0),Vector3.new(8,8,8),"Stone")
local G=Instance.new("BlockGrid") G.Name="ReboundVisualSource" G.CanCollide=false G.CanQuery=false G.Parent=W.VisualQueueBefore
G:ConfigureVisualSource({Kind="Authored",Version="rebound-map",SourceGrid=Map,MinY=0,MaxExclusiveY=8}) Map:Destroy()
)lua");
		const auto Rebound=std::dynamic_pointer_cast<BlockGrid>(Before->FindFirstChild("ReboundVisualSource",false));
		const auto View=MakeLookAtRenderCameraInput({4,20,4},{4,0,4},{0,0,1},75);
		Check(Rebound!=nullptr,"native owner-rebind source was not created");Rebound->UpdateVisualSourceDemand(View);
		Rebound->SetParent(After);Rebound->UpdateVisualSourceDemand(View);Before->Destroy();
		const auto Deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);bool Ready=false;
		do{
			Rebound->UpdateVisualSourceDemand(View);
			for(const auto &Tile:Rebound->CaptureVisualSource())if(Tile->Recipe&&!Tile->Recipe->empty())Ready=true;
			if(!Ready)std::this_thread::yield();
		}while(!Ready&&std::chrono::steady_clock::now()<Deadline);
		Check(Ready&&Rebound->GetField().GetOccupiedCount()==0,"source moved to a live WorldRoot remained bound to retired owner's worker queue");
		After->Destroy();
		Game->Destroy();
	}
	class RetirementBackend final : public IPhysicsBackend {
		std::unique_ptr<IPhysicsBackend> Native;
	public:
		bool FailDestroy{};
		std::size_t Creates{};
		std::set<PhysicsBodyId> Live;
		explicit RetirementBackend(PhysicsWorldConfig Config = {}) : Native(CreatePhysicsBackend(Config)) {}
		bool IsValid() const override { return Native->IsValid(); }
		bool IsBodyValid(PhysicsBodyId Id) const override { return Native->IsBodyValid(Id); }
		bool IsConstraintValid(PhysicsConstraintId Id) const override { return Native->IsConstraintValid(Id); }
		PhysicsBodyId CreateBody(const PhysicsBodyDesc &Desc) override {
			++Creates;
			const auto Id = Native->CreateBody(Desc);
			if (Id.IsValid()) Live.insert(Id);
			return Id;
		}
		PhysicsOperationResult UpdateBody(PhysicsBodyId Id, const PhysicsBodyDesc &Desc) override { return Native->UpdateBody(Id, Desc); }
		PhysicsOperationResult DestroyBody(PhysicsBodyId Id) override {
			if (FailDestroy) return {PhysicsOperationStatus::BackendFailure, "[BlockGrid:Test] injected retirement failure"};
			const auto Result = Native->DestroyBody(Id);
			if (Result.Succeeded()) Live.erase(Id);
			return Result;
		}
		PhysicsConstraintId CreateConstraint(const PhysicsConstraintDesc &Desc) override { return Native->CreateConstraint(Desc); }
		PhysicsOperationResult DestroyConstraint(PhysicsConstraintId Id) override { return Native->DestroyConstraint(Id); }
		PhysicsOperationResult ApplyLinearImpulse(PhysicsBodyId Id, glm::vec3 Value) override { return Native->ApplyLinearImpulse(Id, Value); }
		PhysicsOperationResult SetGravity(glm::vec3 Value) override { return Native->SetGravity(Value); }
		std::optional<PhysicsBodyState> GetBodyState(PhysicsBodyId Id) const override { return Native->GetBodyState(Id); }
		PhysicsCollisionResidency GetCollisionResidency() const override { return Native->GetCollisionResidency(); }
		PhysicsKinematicMotionResult MoveKinematicCapsule(const PhysicsKinematicMotionRequest &Request) const override { return Native->MoveKinematicCapsule(Request); }
		PhysicsRaycastResult Raycast(const PhysicsRaycastRequest &Request) const override { return Native->Raycast(Request); }
		PhysicsRaycastResult ShapeCast(const PhysicsShapeCastRequest &Request) const override { return Native->ShapeCast(Request); }
		PhysicsOverlapResult Overlap(const PhysicsOverlapRequest &Request) const override { return Native->Overlap(Request); }
		PhysicsStepResult Step(const PhysicsStepConfig &Config) override { return Native->Step(Config); }
	};

	void TestProviderRetirementFailure() {
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto Backend = std::make_unique<RetirementBackend>();
		auto *Fault = Backend.get();
		WorldRootTestAccess::Backend(*World, std::move(Backend));
		auto Grid = std::make_shared<BlockGrid>();
		Grid->SetParent(World);
		MutationGateway Gateway;
		const auto Write = [&](int X) {
			auto Edit = std::make_shared<blockgrid::EditRequest>();
			Edit->Writes.push_back({blockgrid::SingleCell({X, 0, 0}), {blockgrid::Stone, 0}});
			Check(Gateway.Apply(SubmitBlockGridEditCommand{Grid->GetObjectId(), Game->GetObjectId(), Edit},
				ScriptSecurityContext::CoreTrusted()).Succeeded(), "retirement fixture accepts bounded cell edit");
		};
		Write(0); Write(2);
		Check(WorldRootTestAccess::Sync(*World) && Fault->Creates == 1 && Fault->Live.size() == 1,
			"actual native backend installs one packed leaf generation");
		Fault->FailDestroy = true;
		for (int X : {4, 6}) {
			Write(X);
			Check(!WorldRootTestAccess::Sync(*World) && Fault->Creates == 1 && Fault->Live.size() == 1 &&
				!WorldRootTestAccess::Info(*World, *Grid).Ready,
				"failed live-member retirement creates no replacement or accumulated generation");
		}
		RaycastParams Params; Params.IncludeBlockGrids = true;
		PhysicsQueryShape Shape; Shape.Transform = CFrame(.5f, .5f, .5f); Shape.Radius = .1f;
		auto Actor = std::make_shared<KinematicCharacter>();
		Actor->SetPosition({.5f, 4, .5f}); Actor->SetParent(World);
		const auto Before = Actor->GetPosition();
		const auto Denied = [&] {
			Check(!World->ResolveRaycast({.5f, 4, .5f}, {0, -8, 0}, Params).Succeeded() &&
				!World->ResolveOverlap(Shape, Params).Succeeded() &&
				!Actor->AdmitMotion(*World, {.Translation = {0, -1, 0}}).Succeeded() && Actor->GetPosition() == Before,
				"retirement failure closes ray, exact overlap and actual Character motion without moving the actor");
		};
		Denied();
		Check(Fault->Creates == 1 && Fault->Live.size() == 1, "failed query retries do not allocate collider generations");
		Fault->FailDestroy = false;
		Check(WorldRootTestAccess::Sync(*World) && Fault->Creates == 2 && Fault->Live.size() == 1 &&
			WorldRootTestAccess::Info(*World, *Grid).Ready, "retirement recovery replaces exactly once");
		const auto OldOwner = Grid->GetObjectId();
		Fault->FailDestroy = true;
		Grid->Destroy();
		Grid = std::make_shared<BlockGrid>(); Grid->SetParent(World); Write(0);
		Check(Grid->GetObjectId() != OldOwner && !WorldRootTestAccess::Sync(*World) &&
			Fault->Creates == 2 && Fault->Live.size() == 1 && !WorldRootTestAccess::Info(*World, *Grid).Ready,
			"removed-owner retirement blocks new-owner allocation under persistent failure");
		Denied();
		Fault->FailDestroy = false;
		Check(WorldRootTestAccess::Sync(*World) && Fault->Creates == 3 && Fault->Live.size() == 1,
			"removed-owner recovery retires before creating its successor");
		const auto Hit = World->ResolveRaycast({.5f, 4, .5f}, {0, -8, 0}, Params);
		Check(Hit.Succeeded() && Hit.GridInstance == Grid && Hit.Cell == glm::ivec3(0),
			"recovered native provider reports only the new generation-bearing semantic owner");
		Grid->Destroy();
		Check(Fault->Live.empty(), "normal teardown retires recovered native resources");
		Game->Destroy();
	}

	void TestLargeImportedProviders() {
		const auto Root = std::filesystem::path(GARGANTUAN_BLOCKGRID_EXAMPLE).parent_path().parent_path() / "fixtures";
		DiskFilesystem Files(Root); SourceMount Mount(Files);
		auto Game = std::make_shared<DataModel>();
		const auto Assets = std::dynamic_pointer_cast<AssetService>(Game->GetService("AssetService"));
		const auto Tile = Assets->ImportProjectAsset(Mount, "SlopedTile.gltf", AssetKind::Mesh);
		Check(Tile.Ok && Tile.Record, "large provider fixture imports the real authored sloped tile");
		const auto Mesh = Assets->ResolveMesh(Tile.Record->Reference.Value);
		Check(Mesh && Mesh->CollisionAsset, "large provider fixture has its actual collision companion");
		Run(Game, RuntimeMode::Offline, ScriptSecurityContext::ServerRuntime(), std::format(
			"local Mesh='{}'\nlocal Collision='{}'\n", Tile.Record->Id.ToString(), Mesh->CollisionAsset->ToString()) + R"(
			local Room=Instance.new("SpatialRegion") Room.Parent=game.Workspace
			local Folder=Instance.new("Folder") Folder.Parent=Room
			local G=Instance.new("BlockGrid") G.Parent=Folder
			G:DefineBlock("project:many_imported",{Shape="Mesh",Mesh=Mesh,Collision="Asset",CollisionAsset=Collision})
			local Edit=G:BeginEdit() local Count=0
			for Z=0,63 do for X=0,79 do
				Edit:SetBlock(Vector3.new(X*2,0,Z*2),"project:many_imported") Count+=1
				if Count%512==0 then Edit:Commit() Edit=G:BeginEdit() end
			end end
			Edit:SetBlock(Vector3.new(1,0,1),"Stone") Edit:Commit()
			local Info=G:GetCollisionInfo()
			assert(Info.ReservedPieces==5121 and Info.PreparedProviders==5121)
			assert(Info.PreparedProviders>4096 and Info.PreparedProviders<=Info.ReservedPieces)
			assert(Info.MaximumProviders==Info.MaximumWorldPieces and Info.WorldReservedPieces==5121)
			local P=G:CellToWorld(Vector3.zero)+Vector3.new(-.25,-.125,-.25)
			local Params=RaycastParams.new() Params.IncludeBlockGrids=true
			Params.FilterType=Enum.RaycastFilterType.Include Params.FilterDescendantsInstances={Folder,G,Folder}
			local Hit=Room:Raycast(P+Vector3.new(0,2,0),Vector3.new(0,-4,0),Params)
			assert(Hit and Hit.Instance==G and Hit.GridHit.Cell==Vector3.zero and (Hit.Position-P).Magnitude<.001)
			Info=G:GetCollisionInfo() assert(Info.Ready and Info.InstalledProviders==5121)
			local Overlap=Room:GetPartsInSphere(P,.05,Params)
			assert(not Overlap.Truncated and #Overlap.GridCells==1 and Overlap.GridCells[1].Cell==Vector3.zero)
			local Gap=G:CellToWorld(Vector3.new(1,0,3))
			assert(Room:Raycast(Gap+Vector3.new(0,2,0),Vector3.new(0,-4,0),Params)==nil)
			Params.FilterType=Enum.RaycastFilterType.Exclude
			assert(Room:Raycast(P+Vector3.new(0,2,0),Vector3.new(0,-4,0),Params)==nil)
			Params.FilterType=Enum.RaycastFilterType.Include
			G:RemoveBlock(Vector3.zero)
			assert(Room:Raycast(P+Vector3.new(0,2,0),Vector3.new(0,-4,0),Params)==nil)
			Info=G:GetCollisionInfo() assert(Info.Ready and Info.ReservedPieces==5120 and Info.InstalledProviders==5120)
			Room:Destroy()
		)");
		auto Limited = std::make_shared<DataModel>();
		auto LimitedWorld = std::dynamic_pointer_cast<Workspace>(Limited->GetService("Workspace"));
		auto LimitedAssets = std::dynamic_pointer_cast<AssetService>(Limited->GetService("AssetService"));
		LimitedAssets->LoadProjectAssetSnapshot(Assets->CaptureProjectAssets());
		auto Backend = std::make_unique<RetirementBackend>(PhysicsWorldConfig{.CollisionConsumerLimit = 4});
		auto *Native = Backend.get();
		WorldRootTestAccess::Backend(*LimitedWorld, std::move(Backend));
		auto Grid = std::make_shared<BlockGrid>(); Grid->SetParent(LimitedWorld);
		auto Binding = std::make_shared<blockgrid::AssetBinding>();
		Binding->Mesh = Tile.Record->Id.ToString(); Binding->Collision = Mesh->CollisionAsset->ToString();
		blockgrid::Definition Spec; Spec.Key = "project:native_consumer_limit";
		Spec.Geometry = blockgrid::Shape::Mesh; Spec.Assets = Binding;
		MutationGateway Gateway;
		auto Definition = std::make_shared<blockgrid::EditRequest>(); Definition->Binding = blockgrid::BindingEdit{Spec};
		Check(Gateway.Apply(SubmitBlockGridEditCommand{Grid->GetObjectId(), Limited->GetObjectId(), Definition},
			ScriptSecurityContext::CoreTrusted()).Succeeded(), "native consumer fixture binds the actual imported geometry");
		auto Edit = std::make_shared<blockgrid::EditRequest>();
		for (int X = 0; X < 5; ++X)
			Edit->Writes.push_back({blockgrid::SingleCell({X * 2, 0, 0}), {Grid->GetField().GetDefinitionId(Spec.Key), 0}});
		Check(Gateway.Apply(SubmitBlockGridEditCommand{Grid->GetObjectId(), Limited->GetObjectId(), Edit},
			ScriptSecurityContext::CoreTrusted()).Succeeded() && !WorldRootTestAccess::Sync(*LimitedWorld),
			"semantic admission does not bypass the backend's actual native consumer capacity");
		const auto Stats = Native->GetCollisionResidency();
		Check(Stats.ActiveConsumers == 4 && Stats.FailedAdmissions > 0 && Native->Live.size() == 4 &&
			Stats.LastAdmissionFailure == "Mesh collision consumer limit reached" &&
			!WorldRootTestAccess::Info(*LimitedWorld, *Grid).Ready,
			"actual consumer failure remains bounded and the partially installed grid is unavailable");
		RaycastParams Params; Params.IncludeBlockGrids = true;
		Check(!LimitedWorld->ResolveRaycast({.25f, 2, .25f}, {0, -4, 0}, Params).Succeeded() && Native->Live.size() == 4,
			"native budget failure never exposes a successful partial query or grows residency on retry");
		Grid->Destroy();
		Check(Native->Live.empty() && Native->GetCollisionResidency().ActiveConsumers == 0,
			"partial native consumer installation retires cleanly");
		Limited->Destroy();
		Game->Destroy();
	}
	void TestAssetDefinitions() {
		const auto Root=std::filesystem::path(GARGANTUAN_BLOCKGRID_EXAMPLE).parent_path().parent_path()/"fixtures";
		DiskFilesystem Files(Root);
		SourceMount Mount(Files);
		auto World=std::make_shared<DataModel>();
		const auto Service=std::dynamic_pointer_cast<AssetService>(World->GetService("AssetService"));
		const auto Tile=Service->ImportProjectAsset(Mount,"SlopedTile.gltf",AssetKind::Mesh);
		if (!Tile.Ok || !Tile.Record) throw std::runtime_error("Sloped tile import: "+Tile.Diagnostic.Message);
		const auto Oversized=Service->ImportProjectAsset(Mount,"OversizedTile.obj",AssetKind::Mesh);
		Check(Oversized.Ok && Oversized.Record,"oversized fixture still must import as an ordinary Mesh");
		const auto Visual=Service->ResolveMesh(Tile.Record->Reference.Value);
		Check(Visual && Visual->CollisionAsset && Visual->Primitives && Visual->Primitives->size()==2 &&
			Visual->Primitives->front().Material.has_value(),"fixture companion and two material slots");
		const auto Material=*Visual->Primitives->front().Material;
		const auto Script=std::format("local Mesh='{}'\nlocal Collider='{}'\nlocal Mat='{}'\nlocal Accent='{}'\nlocal Large='{}'\n",
			Tile.Record->Id.ToString(),Visual->CollisionAsset->ToString(),Material.ToString(),Visual->Primitives->back().Material->ToString(),
			Oversized.Record->Id.ToString())+R"(
			local G=Instance.new("BlockGrid")
			G.Name="AssetTiles"
			G.Parent=game.Workspace
			G:DefineBlock("project:tile",{Shape="Mesh",Mesh=Mesh,Collision="Asset",CollisionAsset=Collider})
			G:DefineBlock("project:ghost",{Shape="Mesh",Mesh=Mesh,Collision="None"})
			G:DefineBlock("project:tinted",{Shape="Slab",Material="asset://"..Mat})
			local A=Vector3.new(6,0,0)
			local Alias,Other="material:"..Mat,"material:"..Accent
			local Original=G:GetRevision()
			assert(not pcall(function() G:Fill(A,A,Alias) end))
			assert(G:GetRevision()==Original and not pcall(function() G:GetDefinitionDigest(Alias) end))
			local None=G:BeginEdit()
			None:SetBlock(A,Other)
			None:RemoveBlock(A)
			assert(None:Commit()==Original and not pcall(function() G:GetDefinitionDigest(Other) end))
			local First=G:SetBlock(A,Alias)
			assert(First~=Original and G:GetBlock(A).Definition==Alias and G:SetBlock(A,Alias)==First)
			local Destination=Instance.new("BlockGrid")
			Destination.Parent=game.Workspace
			local Max=A+Vector3.new(1,1,1)
			local Buffer=G:ReadPacked(A,Max)
			local Bulk=Destination:BeginEdit()
			Bulk:SetBlock(A,Other)
			Bulk:WritePacked(A,Max,Buffer)
			Bulk:Commit()
			assert(Destination:GetBlock(A).Definition==Alias and not pcall(function() Destination:GetDefinitionDigest(Other) end))
			local Paint=Instance.new("BlockGrid")
			Paint.Parent=game.Workspace
			local Start,End=Vector2.new(0,0),Vector2.new(1,1)
			local View=PixelGrid.new(Paint,A,Vector2.new(3,1))
			local Before=View:GetRevision()
			local Digest=Buffer.Bindings[Alias]
			Buffer.Bindings[Alias]="stale"
			assert(not pcall(function() View:WritePacked(Start,End,Buffer) end))
			assert(View:GetRevision()==Before and not pcall(function() Paint:GetDefinitionDigest(Alias) end))
			Buffer.Bindings[Alias]=Digest
			View:WritePacked(Start,End,Buffer)
			assert(View:GetPixel(Start).Definition==Alias and Paint:GetDefinitionDigest(Alias)==Digest)
			View:FloodFill(Vector2.new(1,0),Other)
			assert(View:GetPixel(Start).Definition==Alias and View:GetPixel(Vector2.new(2,0)).Definition==Other)
			local Empty=Instance.new("BlockGrid")
			Empty.Parent=game.Workspace
			local Tiny=PixelGrid.new(Empty,A,End)
			local Cancelled=Tiny:BeginFloodFill(Start,Other)
			assert(Cancelled:Step(1).Status=="Ready")
			Cancelled:Cancel()
			assert(not pcall(function() Empty:GetDefinitionDigest(Other) end))
			local Fill=Tiny:BeginFloodFill(Start,Alias)
			assert(Fill:Step(1).Status=="Ready" and not pcall(function() Empty:GetDefinitionDigest(Alias) end))
			Fill:Commit()
			assert(Tiny:GetPixel(Start).Definition==Alias and Empty:GetDefinitionDigest(Alias)==Digest)
			Empty:Destroy()
			Paint:Destroy()
			G:RemoveBlock(A)
			local Rev=G:GetRevision()
			for _, Bad in {{Shape="Mesh",Mesh=Mesh},{Shape="Mesh",Mesh=Large,Collision="None"},
				{Shape="Mesh",Mesh=Mat,Collision="None"},{Shape="Mesh",Mesh=Mesh,Collision="Asset",CollisionAsset=Mat},
				{Shape="Cube",Material=Collider}} do
				assert(not pcall(function() G:DefineBlock("project:invalid",Bad) end) and G:GetRevision()==Rev)
			end
			G:SetBlock(Vector3.zero,"project:tile")
			G:SetBlock(Vector3.new(2,0,0),"project:ghost")
			local Params=RaycastParams.new()
			Params.IncludeBlockGrids=true
			local D=Vector3.new(0,-3,0)
			for _,X in {0,2} do
				local O=Vector3.new(X+.25,2,.5)
				local H=G:Raycast(O,D)
				local W=game.Workspace:Raycast(O,D,Params)
				assert(H and W and W.GridHit and math.abs(H.Position.Y-.375)<.001)
				assert(W.GridHit.Cell==H.Cell and math.abs(H.Position.Y-W.Position.Y)<.02)
				local Gap=Vector3.new(X+.65,2,.2)
				assert(G:Raycast(Gap,D)==nil and game.Workspace:Raycast(Gap,D,Params)==nil)
			end
		)";
		Run(World,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),Script);
		const auto Grid=std::dynamic_pointer_cast<BlockGrid>(World->GetService("Workspace")->FindFirstChild("AssetTiles",false));
		Check(Grid && Grid->EnsureAssetBindings(),"asset grid bound to trusted catalog");
		const auto& F=Grid->GetField();
		const auto& Binding=*F.GetDefinition(F.GetDefinitionId("project:tile")).Assets;
		const auto& D=*Binding.Resolved;
		auto Shared=std::make_shared<blockgrid::SharedAssetPins>();
		for (std::size_t I=0; I<F.GetDefinitionCount(); ++I) {
			const auto &Assets=F.GetDefinition(static_cast<std::uint16_t>(blockgrid::Brick+1+I)).Assets;
			if (Assets) for (const auto &Pin:Assets->Pins) Shared->emplace(Pin.Id,Pin.Digest);
		}
		auto FirstFrame=[&](std::shared_ptr<const blockgrid::SharedAssetPins> Pins) {
			using namespace network;
			BlockGridPeer Peer(true,31,{},std::move(Pins));
			const auto Id=Grid->GetObjectId();
			auto Find=[&](ObjectId Source) { return Source==Id?Grid:nullptr; };
			Peer.Receive({.Kind=GridStreamKind::Request,.Scope={31,Id,{}},.Subscription=1,.Serial=1},Find,1);
			std::vector<std::byte> Packet;
			Peer.Pump(Find,[&](const GridStreamMessage &M){ Packet=EncodeGridStream(M); return true; },2);
			return Packet;
		};
		auto Admit=network::DecodeGridStream(FirstFrame(Shared));
		Check(Admit && Admit->Kind==network::GridStreamKind::Offer,"explicit transitive pins did not authorize the native source");
		const auto Unshared=FirstFrame({});
		Shared->erase(Binding.Pins.back().Id);
		Check(FirstFrame(Shared)==Unshared,"partial allowlist disclosed an asset dependency");
		(*Shared)[Binding.Pins.back().Id]=std::string(64,'a');
		Check(FirstFrame(Shared)==Unshared,"stale allowed dependency digest authorized content");
		const auto Closed=network::DecodeGridStream(Unshared);
		Check(Closed && Closed->Kind==network::GridStreamKind::Unavailable && Unshared.size()<64,
			"unavailable shell leaked catalog metadata");
		auto Space=std::dynamic_pointer_cast<Workspace>(World->GetService("Workspace"));
		RenderPublisher Publisher;
		auto Textures=Service->DrainTextureChanges();
		Publisher.SetUiTextureChanges(std::move(Textures.Creates),std::move(Textures.Updates),std::move(Textures.Removes));
		const auto Camera=MakeLookAtRenderCameraInput({4,3,6},{1,0,0},{0,1,0},65);
		const auto Packet=Publisher.Publish(*Space,Camera,256,144);
		Check(Packet->BlockGridDraws!=nullptr,"asset grid page draw bindings missing");
		const auto Object=std::ranges::find_if(*Packet->BlockGridDraws,[&](const auto &Created){return Created.Item.Object==Grid->GetObjectId();});
		Check(Object!=Packet->BlockGridDraws->end() && Object->Mesh && Object->Primitives && Object->Primitives->size()==4,
			"both placed tiles publish two contiguous material slots each");
		const auto Surface=std::ranges::find_if(Packet->MeshCreates,[&](const auto &Mesh){return Mesh.Mesh==*Object->Mesh;});
		Check(Surface!=Packet->MeshCreates.end() && D.VisualMesh && Surface->Vertices->size()==2*D.VisualMesh->Vertices->size() &&
			Surface->Indices->size()==2*D.VisualMesh->Indices->size(),"published triangles preserve imported mesh topology");
		for (std::size_t I=0; I<Object->Primitives->size(); ++I) {
			const auto &Source=(*D.Primitives)[I%2];
			const auto &Range=(*Object->Primitives)[I];
			Check(Range.FirstIndex==(I/2)*D.VisualMesh->Indices->size()+Source.FirstIndex &&
				Range.IndexCount==Source.IndexCount && Range.Material==Source.Material,"texture, opacity and emission survive range rebasing");
		}
		for (std::size_t I=0; I<D.VisualMesh->Vertices->size(); ++I) {
			const auto &Source=(*D.VisualMesh->Vertices)[I];
			const auto &Vertex=(*Surface->Vertices)[I];
			Check(glm::length(Vertex.Position-(glm::vec3(.5f)+Source.Position))<1e-5f &&
				Vertex.TextureCoordinate==Source.TextureCoordinate && Vertex.Normal==Source.Normal &&
				Vertex.Tangent==Source.Tangent,"mesh center, UV, normal and tangent survive grid publication");
		}
		Check(Binding.Pins.size()>=5 && D.VisualMesh && D.QueryMesh && !D.FullyOpaque && D.Primitives && D.Primitives->size()==2,
			"whole dependency closure and immutable material slots");
		Check(D.Primitives->front().Material.BaseColorTexture.has_value() && D.Primitives->back().Material.OpacityMode==RenderOpacityMode::Transparent &&
			D.Primitives->back().Material.EmissiveFactor.x>.7f,"material textures, transparency and emissive inputs");
		// One logical textured construction spans native leaves and private render pages.
		RenderProjection Projection;
		(void)Projection.Apply(*Packet);
		Run(World,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),std::format(R"(
			local G=Instance.new("BlockGrid") G.Name="PagedTiles" G.CanCollide=false G.Parent=game.Workspace
			G:DefineBlock("project:cube",{{Shape="Cube",Material="{}"}})
			for X=0,32,32 do for Y=0,32,32 do for Z=0,32,32 do
				G:SetBlock(Vector3.new(X+4,Y+4,Z+4),"project:cube")
			end end end
			G:SetBlock(Vector3.new(31,4,4),"project:cube") G:SetBlock(Vector3.new(32,4,4),"project:cube")
		)",Material.ToString()));
		const auto Paged=std::dynamic_pointer_cast<BlockGrid>(Space->FindFirstChild("PagedTiles",false));
		const auto Pages=Publisher.Publish(*Space,Camera,256,144);
		(void)Projection.Apply(*Pages);
		Check(Pages->BlockGridDraws && Pages->MeshCreates.size()==8,"textured grid did not aggregate into eight private pages");
		for (const auto &Mesh : Pages->MeshCreates) for (const auto &Vertex : *Mesh.Vertices)
			Check(!(Vertex.Position.x==32 && std::abs(Vertex.Normal.x)==1 &&
				Vertex.Position.y>=4 && Vertex.Position.y<=5 && Vertex.Position.z>=4 && Vertex.Position.z<=5),
				"internal page boundary emitted an occluded face");
		const auto Change=[&](std::string_view Script,std::size_t Expected) {
			Run(World,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),Script);
			const auto Delta=Publisher.Publish(*Space,Camera,256,144);
			(void)Projection.Apply(*Delta);
			Check(Delta->MeshCreates.size()==Expected && Delta->MeshRemoves.size()==Expected,
				"local textured edit rebuilt unrelated page geometry");
			return Delta;
		};
		(void)Change("game.Workspace.PagedTiles:SetBlock(Vector3.new(5,4,4),'project:cube')",1);
		(void)Change("game.Workspace.PagedTiles:RemoveBlock(Vector3.new(31,4,4))",2);
		(void)Change("game.Workspace.PagedTiles:SetBlock(Vector3.new(31,31,31),'project:cube')",4);
		const auto Quiet=Publisher.Publish(*Space,Camera,256,144);
		Check(!Quiet->BlockGridDraws && Quiet->MeshCreates.empty(),"unchanged pages generated publication work");
		(void)Projection.Apply(*Quiet);
		Publisher.RequestFullResync();
		const auto Resync=Publisher.Publish(*Space,Camera,256,144);
		(void)Projection.Apply(*Resync);
		Check(Resync->BlockGridDraws && Projection.GetBlockGridDraws().size()==Resync->BlockGridDraws->size(),
			"full resync lost retained page resources");
		Run(World,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),R"(
			local G=game.Workspace.PagedTiles
			G:ReplaceDefinition("project:cube",{Shape="Cube"},G:GetRevision())
		)");
		const auto Ordinary=Publisher.Publish(*Space,Camera,256,144);
		(void)Projection.Apply(*Ordinary);
		Check(Ordinary->MeshRemoves.size()==8 && Ordinary->MeshCreates.size()==1 &&
			std::ranges::none_of(Projection.GetBlockGridDraws(),[&](const auto &Draw) { return Draw.Item.Object==Paged->GetObjectId(); }),
			"asset-to-ordinary transition retained duplicate page draws");
		Run(World,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),std::format(R"(
			local G=game.Workspace.PagedTiles
			G:ReplaceDefinition("project:cube",{{Shape="Cube",Material="{}"}},G:GetRevision())
		)",Material.ToString()));
		const auto Textured=Publisher.Publish(*Space,Camera,256,144);
		(void)Projection.Apply(*Textured);
		Check(Textured->MeshRemoves.size()==1 && Textured->MeshCreates.size()==8,
			"ordinary-to-asset transition retained the obsolete whole-grid mesh");
		Run(World,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),"game.Workspace.PagedTiles.Visible=false");
		const auto Hidden=Publisher.Publish(*Space,Camera,256,144);
		(void)Projection.Apply(*Hidden);
		Check(Hidden->MeshRemoves.size()==8 && std::ranges::none_of(Projection.GetBlockGridDraws(),[&](const auto &Draw) {
			return Draw.Item.Object==Paged->GetObjectId(); }),"hidden grid retained private mesh resources");
		// A real pinned material and immutable Field travel through the full page
		// publisher/projection path; this is separate from pure rectangle coverage.
		Run(World,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),std::format(R"(
			local G=Instance.new("BlockGrid") G.Name="LodTiles" G.CanCollide=false G.Parent=game.Workspace
			G:DefineBlock("project:dense",{{Shape="Cube",Material="{}"}})
			G:Fill(Vector3.zero,Vector3.new(4,1,4),"project:dense")
		)",Material.ToString()));
		const auto LodGrid=std::dynamic_pointer_cast<BlockGrid>(Space->FindFirstChild("LodTiles",false));
		const auto LodSource=blockgrid::Encode(LodGrid->GetField());
		const auto LodRevision=LodGrid->GetField().GetGeometryRevision();
		const auto Fine=Publisher.Publish(*Space,Camera,256,144); (void)Projection.Apply(*Fine);
		const auto FindLodDraw=[&]() -> const RenderProjectedObject & {
			const auto Found=std::ranges::find_if(Projection.GetBlockGridDraws(),[&](const auto &Draw){return Draw.Item.Object==LodGrid->GetObjectId();});
			Check(Found!=Projection.GetBlockGridDraws().end(),"LOD fixture page missing"); return *Found;
		};
		const auto FineIdentity=FindLodDraw().Mesh;
		Check(!FindLodDraw().GeometryVariants,"null creator policy generated optional geometry");
		WorldRootTestAccess::Visuals(*Space,true);
		RenderPublicationPtr LodPacket;
		for (unsigned I=0;I<12 && !FindLodDraw().GeometryVariants;++I) {
			LodPacket=Publisher.Publish(*Space,Camera,256,144); (void)Projection.Apply(*LodPacket);
		}
		Check(FindLodDraw().GeometryVariants && FindLodDraw().GeometryVariants->size()==1 && FindLodDraw().Mesh==FineIdentity,
			"optional exact variant did not retain fine identity");
		const auto DerivedIdentity=FindLodDraw().GeometryVariants->front().Mesh;
		Check(blockgrid::Encode(LodGrid->GetField())==LodSource && LodGrid->GetField().GetGeometryRevision()==LodRevision,
			"visual derivation changed exact source or revision");
		Publisher.RequestFullResync();
		const auto LodResync=Publisher.Publish(*Space,Camera,256,144); (void)Projection.Apply(*LodResync);
		Check(std::ranges::any_of(LodResync->MeshCreates,[&](const auto &Mesh){return Mesh.Mesh==DerivedIdentity;}) &&
			FindLodDraw().GeometryVariants,"full resync lost derived closure");
		WorldRootTestAccess::Visuals(*Space,false);
		const auto LodOff=Publisher.Publish(*Space,Camera,256,144); (void)Projection.Apply(*LodOff);
		Check(!FindLodDraw().GeometryVariants && FindLodDraw().Mesh==FineIdentity &&
			std::ranges::any_of(LodOff->MeshRemoves,[&](const auto &Remove){return Remove.Mesh==DerivedIdentity;}),
			"disabled policy retained a derived mesh or rebuilt fine geometry");
		Run(World,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),"game.Workspace.LodTiles:Destroy()");
		(void)Projection.Apply(*Publisher.Publish(*Space,Camera,256,144));
		Run(World,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),
			std::format("local Mat='{}'\nlocal Accent='{}'\nlocal NativeMesh='{}'\n",Material.ToString(),Visual->Primitives->back().Material->ToString(),Tile.Record->Id.ToString())+R"(
			local G=Instance.new("BlockGrid") G.Name="FaceTiles" G.CanCollide=false G.Parent=game.Workspace
			G:DefineBlock("project:faces",{Shape="Cube",Material=Mat,TopMaterial=Accent,SideMaterial=Mat,
				FaceMaterials={Front=Accent},FaceUV={Right={QuarterTurns=1,Scale=2}}})
			G:SetBlock(Vector3.zero,"project:faces")
			local Revision=G:GetRevision()
			for _,Bad in {{Material=Mat,FaceUV={Top={QuarterTurns=4}}},
				{Material=Mat,FaceUV={Top={Scale=0}}},{Material=Mat,FaceMaterials={Unknown=Mat}},
				{Shape="Mesh",Mesh=NativeMesh,Collision="None",Material=Mat,FaceMaterials={Top=Accent}},
				{Shape="Mesh",Mesh=NativeMesh,Collision="None",Material=Mat,FaceUV={Top={QuarterTurns=1}}}} do
				assert(not pcall(function() G:DefineBlock("project:bad",Bad) end) and G:GetRevision()==Revision)
			end
		)");
		const auto FaceGrid=std::dynamic_pointer_cast<BlockGrid>(Space->FindFirstChild("FaceTiles",false));
		const auto &FaceField=FaceGrid->GetField();
		const auto FaceBytes=blockgrid::Encode(FaceField);
		Check(FaceBytes[4]==5,"per-face descriptors require canonical version five");
		const auto FaceRestored=blockgrid::Decode(FaceBytes);
		const auto &FaceDefinition=FaceField.GetDefinition(3);
		Check(FaceRestored.GetDefinition(3)==FaceDefinition && blockgrid::Encode(FaceRestored)==FaceBytes &&
			blockgrid::DefinitionDigest(FaceRestored.GetDefinition(3))==blockgrid::DefinitionDigest(FaceDefinition),
			"per-face descriptor round trip or digest changed");
		Check(FaceDefinition.Assets->FaceUV[0].QuarterTurns==1 && FaceDefinition.Assets->FaceUV[0].Scale==2 &&
			FaceDefinition.Assets->FaceMaterials[2]==Visual->Primitives->back().Material->ToString(),"face overrides or UV settings lost");
		const auto FacePacket=Publisher.Publish(*Space,Camera,256,144);
		(void)Projection.Apply(*FacePacket);
		Check(FacePacket->BlockGridDraws!=nullptr,"native face materials have no page draw");
		const auto FaceDraw=std::ranges::find_if(*FacePacket->BlockGridDraws,[&](const auto &Draw) { return Draw.Item.Object==FaceGrid->GetObjectId(); });
		Check(FaceDraw!=FacePacket->BlockGridDraws->end() && FaceDraw->Primitives,"native face material ranges missing");
		const auto FaceMesh=std::ranges::find_if(FacePacket->MeshCreates,[&](const auto &Mesh) { return Mesh.Mesh==*FaceDraw->Mesh; });
		Check(FaceMesh!=FacePacket->MeshCreates.end() && FaceMesh->Vertices->size()==24,"native face cube topology changed");
		for (const auto &Range : *FaceDraw->Primitives) {
			const auto &Vertex=FaceMesh->Vertices->at(FaceMesh->Indices->at(Range.FirstIndex));
			const bool Accent=Vertex.Normal.y>0 || Vertex.Normal.z<0;
			const auto &View=*FaceDefinition.Assets->Resolved;
			Check(Range.Material==(Accent?*View.FaceMaterials[2]:*View.Material),"native face material selected the wrong plane");
		}
		for (const auto &Vertex : *FaceMesh->Vertices) if (Vertex.Normal.x>0) {
			Check(Vertex.TextureCoordinate.x>=0 && Vertex.TextureCoordinate.x<=2 && Vertex.TextureCoordinate.y>=0 && Vertex.TextureCoordinate.y<=2,
				"bounded UV repeat scale was not preserved");
		}
		for (std::uint8_t Orientation=1;Orientation<24;++Orientation) {
			auto Edit=std::make_shared<blockgrid::EditRequest>();
			Edit->Writes.push_back({blockgrid::SingleCell({0,0,0}),{3,Orientation}});
			MutationGateway Gateway;
			Check(Gateway.Apply(SubmitBlockGridEditCommand{FaceGrid->GetObjectId(),World->GetObjectId(),Edit},
				ScriptSecurityContext::ServerRuntime()).Succeeded(),"rotated face edit failed");
			const auto Rotated=Publisher.Publish(*Space,Camera,256,144);
			(void)Projection.Apply(*Rotated);
			Check(Rotated->MeshCreates.size()==1 && Rotated->BlockGridDraws,"rotated primitive did not retain page locality");
			const auto &Mesh=Rotated->MeshCreates.front();
			const auto Draw=std::ranges::find_if(*Rotated->BlockGridDraws,[&](const auto &Value) { return Value.Item.Object==FaceGrid->GetObjectId(); });
			Check(Draw!=Rotated->BlockGridDraws->end() && Draw->Primitives,"rotated face draw missing");
			const auto &Basis=blockgrid::Basis(Orientation);
			const glm::mat3 Rotation(glm::vec3(Basis[0][0],Basis[0][1],Basis[0][2]),
				glm::vec3(Basis[1][0],Basis[1][1],Basis[1][2]),glm::vec3(Basis[2][0],Basis[2][1],Basis[2][2]));
			for (const auto &Range : *Draw->Primitives) {
				const auto &Vertex=Mesh.Vertices->at(Mesh.Indices->at(Range.FirstIndex));
				const auto Local=glm::transpose(Rotation)*Vertex.Normal;
				const bool Accent=Local.y>.5f || Local.z<-.5f;
				const auto &View=*FaceGrid->GetField().GetDefinition(3).Assets->Resolved;
				Check(Range.Material==(Accent?*View.FaceMaterials[2]:*View.Material),"rotated face material lost local orientation");
			}
		}
		// GW017: rendering coverage follows the visual material, independently of collision.
		// Keep this phase separate from the page aggregation counts above.
		const auto Cutout=Service->ImportProjectAsset(Mount,"CutoutTile.gltf",AssetKind::Mesh);
		Check(Cutout.Ok && Cutout.Record,"cutout visibility fixture did not import");
		const auto CutoutMesh=Service->ResolveMesh(Cutout.Record->Reference.Value);
		Check(CutoutMesh && CutoutMesh->Primitives && CutoutMesh->Primitives->front().Material,
			"cutout fixture has no material");
		const auto CutoutMaterial=*CutoutMesh->Primitives->front().Material;
		Run(World,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),std::format(R"(
			local G=Instance.new("BlockGrid") G.Name="FoliageVisibility" G.Parent=game.Workspace
			G:DefineBlock("project:opaque",{{Material="{}",Collision="None"}})
			G:DefineBlock("project:cutout",{{Material="{}",Collision="None"}})
			G:DefineBlock("project:transparent",{{Material="{}",Collision="None"}})
			G:SetBlock(Vector3.new(31,0,0),"Stone")
		)",Material.ToString(),CutoutMaterial.ToString(),Visual->Primitives->back().Material->ToString()));
		const auto FoliageGrid=std::dynamic_pointer_cast<BlockGrid>(Space->FindFirstChild("FoliageVisibility",false));
		Check(FoliageGrid && FoliageGrid->EnsureAssetBindings(),"foliage visibility bindings unavailable");
		Check(FoliageGrid->GetField().GetDefinition(4).Assets->Resolved->Material->OpacityMode==RenderOpacityMode::Masked,
			"cutout fixture lost its alpha policy");
		auto FoliageTextures=Service->DrainTextureChanges();
		Publisher.SetUiTextureChanges(std::move(FoliageTextures.Creates),std::move(FoliageTextures.Updates),std::move(FoliageTextures.Removes));
		(void)Projection.Apply(*Publisher.Publish(*Space,Camera,256,144));
		const auto CheckFoliageFace=[&](const RenderPublication &Delta,bool Retained,std::size_t ExpectedIndices) {
			std::size_t FaceVertices=0,IndexCount=0;
			Check(Delta.BlockGridDraws!=nullptr,"foliage edit did not publish page bindings");
			for (const auto &Draw : *Delta.BlockGridDraws) if (Draw.Item.Object==FoliageGrid->GetObjectId()) {
				const auto Mesh=std::ranges::find_if(Delta.MeshCreates,[&](const auto &Value) { return Value.Mesh==*Draw.Mesh; });
				Check(Mesh!=Delta.MeshCreates.end(),"foliage add/remove retained stale neighboring page geometry");
				IndexCount+=Mesh->Indices->size();
				for (const auto &Vertex : *Mesh->Vertices)
					if (Vertex.Position.x==32 && Vertex.Normal.x==1) ++FaceVertices;
			}
			Check(FaceVertices==(Retained?4u:0u) && IndexCount==ExpectedIndices,
				"foliage material or collision policy incorrectly culled an exposed solid face");
		};
		for (const auto Key : {"project:opaque","project:cutout","project:transparent"}) {
			Run(World,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),std::format(
				"game.Workspace.FoliageVisibility:SetBlock(Vector3.new(32,0,0),'{}')",Key));
			const auto Added=Publisher.Publish(*Space,Camera,256,144);
			(void)Projection.Apply(*Added);
			const bool Alpha=std::string_view(Key)!="project:opaque";
			CheckFoliageFace(*Added,Alpha,Alpha?66:60);
			Run(World,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),
				"game.Workspace.FoliageVisibility:RemoveBlock(Vector3.new(32,0,0))");
			const auto Removed=Publisher.Publish(*Space,Camera,256,144);
			(void)Projection.Apply(*Removed);
			CheckFoliageFace(*Removed,true,36);
		}
		Run(World,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),"game.Workspace.FoliageVisibility.Visible=false");
		(void)Projection.Apply(*Publisher.Publish(*Space,Camera,256,144));
		// A denied full snapshot must not silently drop a previously published grid.
		{
			auto BudgetWorld=std::make_shared<DataModel>();
			const auto BudgetService=std::dynamic_pointer_cast<AssetService>(BudgetWorld->GetService("AssetService"));
			BudgetService->LoadProjectAssetSnapshot(Service->CaptureProjectAssets());
			Run(BudgetWorld,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),std::format(R"(
				local G=Instance.new("BlockGrid") G.Name="BudgetGrid" G.CanCollide=false G.Parent=game.Workspace
				G:DefineBlock("project:cube",{{Material="{}"}}) G:SetBlock(Vector3.zero,"project:cube")
			)",Material.ToString()));
			RenderDirtyLimits Limits;
			Limits.MaximumPublicationBytes=32*1024;
			RenderDirtyAccumulator Accumulator(Limits);
			RenderPublisher BudgetPublisher(&Accumulator);
			auto BudgetTextures=BudgetService->DrainTextureChanges();
			BudgetPublisher.SetUiTextureChanges(std::move(BudgetTextures.Creates),std::move(BudgetTextures.Updates),std::move(BudgetTextures.Removes));
			RenderProjection BudgetProjection;
			const auto BudgetSpace=std::dynamic_pointer_cast<Workspace>(BudgetWorld->GetService("Workspace"));
			const auto Initial=BudgetPublisher.Publish(*BudgetSpace,Camera,256,144);
			(void)BudgetProjection.Apply(*Initial);
			Check(Initial->BlockGridDraws && Initial->BlockGridDraws->size()==1,"small page failed initial admission");
			const auto RetainedMesh=Initial->BlockGridDraws->front().Mesh;
			Run(BudgetWorld,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),
				"game.Workspace.BudgetGrid:Fill(Vector3.zero,Vector3.new(8,8,8),'project:cube')");
			const auto Denied=BudgetPublisher.Publish(*BudgetSpace,Camera,256,144);
			(void)BudgetProjection.Apply(*Denied);
			Check(!Denied->FullResync && Denied->MeshCreates.empty() && Denied->MeshRemoves.empty() &&
				Denied->BlockGridDraws && Denied->BlockGridDraws->size()==1 &&
				Denied->BlockGridDraws->front().Mesh==RetainedMesh && !Denied->Diagnostics.empty(),
				"incremental page denial did not retain the complete prior grid revision");
			BudgetPublisher.RequestFullResync();
			bool Rejected=false;
			try { (void)BudgetPublisher.Publish(*BudgetSpace,Camera,256,144); }
			catch (const std::length_error &) { Rejected=true; }
			Check(Rejected,"oversized full resync silently omitted the grid");
			Run(BudgetWorld,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),
				"local G=game.Workspace.BudgetGrid G:Clear(Vector3.zero,Vector3.new(8,8,8)) G:SetBlock(Vector3.zero,'project:cube')");
			const auto Recovered=BudgetPublisher.Publish(*BudgetSpace,Camera,256,144);
			(void)BudgetProjection.Apply(*Recovered);
			Check(Recovered->FullResync && Recovered->Id==Denied->Id+1 && Recovered->BlockGridDraws &&
				Recovered->BlockGridDraws->size()==1 && Recovered->MeshCreates.size()==1,
				"failed full resync committed publication state or prevented bounded recovery");
		}
		auto Authored=std::make_shared<BlockGrid>();
		Authored->SetParent(World->GetService("Workspace"));
		const auto Key="material:"+Material.ToString();
		auto Input=std::make_shared<blockgrid::EditRequest>();
		Input->ExpectedRevision=Authored->GetBlockRevision();
		Input->Materials.push_back(Authored->ResolveMaterialAlias(Key));
		Input->Writes.push_back({blockgrid::SingleCell({0,0,0}),{3,0}});
		const SubmitBlockGridEditCommand Cmd{Authored->GetObjectId(),World->GetObjectId(),Input};
		const auto Security=ScriptSecurityContext::StudioCoreUi();
		MutationGateway Gateway;
		Authored->SetAdmission([](const auto&,auto){return false;});
		Check(!Gateway.Apply(Cmd,MutationAuthorityContext::Studio(Security,World->GetObjectId(),{},7)).Succeeded() &&
			!Authored->GetField().FindDefinitionId(Key),"failed admission leaked a material alias");
		Authored->SetAdmission({});
		const auto Rev=Authored->GetField().GetRevision();
		Check(Gateway.Apply(Cmd,MutationAuthorityContext::Studio(Security,World->GetObjectId(),{},7)).Succeeded() &&
			Authored->GetField().GetRevision()==Rev+1,"first-use material must be a single authoring edit");
		Check(Gateway.Undo(*World,Security).Succeeded() && !Authored->GetField().FindDefinitionId(Key) &&
			!Authored->GetField().GetOccupiedCount(),"undo must remove the placement and its implicit binding");
		Check(Gateway.Redo(*World,Security).Succeeded() && Authored->GetField().Get({0,0,0}).Definition==3,
			"redo must restore the same material placement");
		const auto Bytes=blockgrid::Encode(F);
		const auto SavedAssets=Service->CaptureProjectAssets();
		auto Reload=std::make_shared<DataModel>();
		const auto NewService=std::dynamic_pointer_cast<AssetService>(Reload->GetService("AssetService"));
		auto Copy=std::make_shared<BlockGrid>();
		Copy->RestoreField(blockgrid::Decode(Bytes));
		Copy->SetParent(Reload->GetService("Workspace"));
		Check(!Copy->EnsureAssetBindings(),"missing project assets block publication");
		NewService->LoadProjectAssetSnapshot(SavedAssets);
		Check(Copy->EnsureAssetBindings() && blockgrid::Encode(Copy->GetField())==Bytes,"project reload must verify every content pin");
		const auto Before=Grid->GetBlockRevision();
		Check(Service->DeleteProjectAsset(Tile.Record->Reference.Value).Ok && !Grid->EnsureAssetBindings() && Grid->GetBlockRevision()==Before,
			"retired project resources invalidate publication without changing authored data");
		const auto Retired=Publisher.Publish(*Space,Camera,256,144);
		Check(std::ranges::any_of(Retired->Removes,[&](const auto &Removal){return Removal.Object==Grid->GetObjectId();}),
			"deleting a required asset retires the published grid resource");
	}
	void TestGridTransfers() {
		auto World=std::make_shared<DataModel>();
		const auto Server=ScriptSecurityContext::ServerRuntime();
		Run(World,RuntimeMode::Offline,Server,R"(
			local Room=Instance.new("SpatialRegion")
			Room.Parent=game.Workspace
			local S=Instance.new("BlockGrid")
			S.Parent=game.Workspace
			S.SpatialRegion=Room
			S.CellSize=.5
			S.CFrame=CFrame.new(8,2,-3)*CFrame.Angles(0,math.pi/2,0)
			S:DefineBlock("project:transfer",{Shape="Stairs"})
			S:DefineChannel("private",{Kind="UInt8",Default=3,Indexed=true,OnCopy="Default"})
			local P=Vector3.new(-3,2,1)
			S:SetBlock(P,"project:transfer",{Up="+Y",Front="+X"})
			S:SetBlock(Vector3.zero,"Stone")
			local Set=S:BeginEdit()
			Set:SetValue(P,"private",118)
			Set:Commit()
			local WorldPoint=S:CellToWorld(P)
			local Before=S:GetRevision()
			local D=S:ExtractRegion(P,P+Vector3.one,Before)
			assert(D~=S and D.Parent==S.Parent and D.SpatialRegion==Room and D.MotionMode=="Static" and D.CellSize==.5)
			assert(S:GetRevision()~=Before and S:GetBlock(P)==nil and S:GetBlock(Vector3.zero).Definition=="Stone")
			assert(D:GetBlock(Vector3.zero).Orientation.Front=="+X" and D:GetValue(Vector3.zero,"private")==118)
			assert((D:CellToWorld(Vector3.zero)-WorldPoint).Magnitude<.0001)
			local F=D:FindActive("private",{Min=Vector3.zero,MaxExclusive=Vector3.one}):Step(8)
			assert(#F.Cells==1 and F.Cells[1]==Vector3.zero)
			local A,B=S:GetRevision(),D:GetRevision()
			assert(not pcall(function() S:MergeFrom(D,A,A) end) and S:GetRevision()==A and D:GetRevision()==B)
			S:SetBlock(P,"Brick")
			A=S:GetRevision()
			assert(not pcall(function() S:MergeFrom(D,A,B) end) and S:GetRevision()==A and D:GetRevision()==B)
			S:RemoveBlock(P)
			D.CFrame=D.CFrame*CFrame.new(.125,0,0)
			assert(not pcall(function() S:MergeFrom(D,S:GetRevision(),D:GetRevision()) end))
			D.CFrame=D.CFrame*CFrame.new(-.125,0,0)*CFrame.Angles(0,math.pi/2,0)
			local Q=S:WorldToCell(D:CellToWorld(Vector3.zero))
			local M=S:MergeFrom(D,S:GetRevision(),D:GetRevision())
			assert(M==S:GetRevision() and S:GetBlock(Q).Definition=="project:transfer" and S:GetValue(Q,"private")==118)
			assert(D.Parent==S.Parent and D:GetBlock(Vector3.zero)==nil)
			S:SetMotionMode("Dynamic",S:GetRevision())
			local Token=S:GetRevision()
			assert(not pcall(function() S:ExtractRegion(Q,Q+Vector3.one,Token) end) and Token==S:GetRevision())
			S:SetMotionMode("Static",Token)
			local G=Instance.new("BlockGrid")
			G.Parent=Room
			G.CFrame=CFrame.new(5,8,2)
			local X=Vector3.new(2,0,0)
			G:SetBlock(Vector3.zero,"Stone")
			G:SetBlock(X,"Brick")
			G:SetMotionMode("Dynamic",G:GetRevision())
			local Start=G:SetAssemblyVelocity(Vector3.new(3,-2,.5),Vector3.new(0,2,0),G:GetRevision())
			assert(not pcall(function() G:SplitRegion(Vector3.zero,Vector3.new(3,1,1),Start) end))
			assert(G:GetRevision()==Start and G:GetAssemblyState().Mass==2)
			local Piece=G:SplitRegion(X,X+Vector3.one,Start)
			local A,B=G:GetAssemblyState(),Piece:GetAssemblyState()
			assert(Piece.Parent==G.Parent and Piece.MotionMode=="Dynamic" and G.MotionMode=="Dynamic")
			assert(A.Mass==1 and B.Mass==1 and A.AngularVelocity==Vector3.new(0,2,0) and B.AngularVelocity==A.AngularVelocity)
			assert((A.LinearVelocity-Vector3.new(3,-2,2.5)).Magnitude<.001 and (B.LinearVelocity-Vector3.new(3,-2,-1.5)).Magnitude<.001)
			assert(G:GetBlock(X)==nil and Piece:GetBlock(Vector3.zero).Definition=="Brick")
			G:SetAssemblyVelocity(Vector3.new(1,0,0),Vector3.zero,G:GetRevision())
			Piece:SetAssemblyVelocity(Vector3.new(-1,0,0),Vector3.new(0,0,2),Piece:GetRevision())
			assert(G:MergeFrom(Piece,G:GetRevision(),Piece:GetRevision())==G:GetRevision())
			local Joined=G:GetAssemblyState()
			assert(G.MotionMode=="Dynamic" and Piece.MotionMode=="Static" and Piece:GetBlock(Vector3.zero)==nil)
			assert(Joined.Mass==2 and Joined.LinearVelocity.Magnitude<.001 and math.abs(Joined.AngularVelocity.Z-1/7)<.001)
			assert(G:GetBlock(X).Definition=="Brick" and (Joined.LocalCenterOfMass-Vector3.new(1.5,.5,.5)).Magnitude<.001)
			G:SetMotionMode("Static",G:GetRevision())
		)");

		const auto Parent=std::make_shared<SpatialRegion>(); Parent->SetParent(World->GetService("Workspace"));
		auto Source=std::make_shared<BlockGrid>(); Source->SetParent(Parent);
		MutationGateway Gateway;
		const auto Studio=ScriptSecurityContext::StudioCoreUi();
		const auto Auth=MutationAuthorityContext::Studio(Studio,World->GetObjectId(),{},41);
		auto Fill=std::make_shared<blockgrid::EditRequest>();
		Fill->Writes={{{{0,0,0},{2,1,1}},{blockgrid::Stone,0}}};
		auto Command=[&](auto E){return SubmitBlockGridEditCommand{Source->GetObjectId(),World->GetObjectId(),std::move(E)};};
		Check(Gateway.Apply(Command(Fill),Server).Succeeded(),"prepare extraction source");
		auto Extract=std::make_shared<blockgrid::EditRequest>();
		Extract->Bilateral=blockgrid::GridTransferEdit{blockgrid::SingleCell({1,0,0})}; Extract->ExpectedRevision=Source->GetBlockRevision();
		auto Actor=std::make_shared<Part>(); Actor->SetAnchored(true); Actor->SetParent(World->GetService("Workspace"));
		auto Protection=World->AcquireSpatialTransferProtection([Actor](ObjectId Id){return Actor->GetObjectId()==Id;});
		const auto Reserve=[&] {
			const SpatialDestinationBounds Bounds{{0,0,0},{2,1,1}};
			const std::array Required{Source->GetObjectId()};
			const auto Receipt=Parent->PrepareSpatialDestination(Bounds,Required);
			Check(Receipt.has_value(),"reserve the native landing grid coverage");
			network::SpatialTransferFrame Frame;
			Frame.Phase=network::SpatialTransferPhase::Reserve; Frame.Serial=1; Frame.Bounds=Bounds;
			Frame.SourcePose=Frame.DestinationPose=WireCFrame{{0,0,0,1,0,0,0,1,0,0,0,1}};
			Frame.Scope={1,1,1,1,{11,1},{12,1},{13,1},{}};
			Frame.Collision=Frame.SubjectGeometry=AssetContentId::Hash(std::array<std::uint8_t,1>{3});
			for (const auto& P:Receipt->Providers) Frame.Owners.push_back({{P.Owner.Slot,P.Owner.Generation},P.Provider});
			std::ranges::sort(Frame.Owners);
			auto Lease=Protection->Reservations.Reserve(Actor->GetObjectId(),Frame,*Receipt,[]{return true;});
			Check(Lease && (*Lease)(),"landing lease must exist before bilateral checks");
			return Lease;
		};
		{
			auto Lease=Reserve();
			Check(!Gateway.Apply(Command(Extract),Auth).Succeeded() && Source->GetField().GetOccupiedCount()==2 &&
				Source->GetBlockRevision()==*Extract->ExpectedRevision && !World->Transactions.GetStatus().CanUndo,
				"held landing provider changed during extraction");
		}
		const auto Children=Parent->Children.size(),Owned=World->GetOwnedInstanceCount(),Start=World->GetAuthoritativeRevision();
		unsigned Added=0;
		auto Watch=Parent->ChildAdded->Connect([&](const auto& Child) {
			const auto G=std::dynamic_pointer_cast<BlockGrid>(Child);
			if (G && G!=Source && Source->GetField().GetOccupiedCount()==1 && G->GetField().GetOccupiedCount()==1) ++Added;
		});
		const auto Capacity=ChangeJournal::Get().GetCapacity();
		ChangeJournal::Get().SetCapacity(1);
		const auto Denied=Gateway.Apply(Command(Extract),Auth);
		ChangeJournal::Get().SetCapacity(Capacity);
		Check(!Denied.Succeeded() && World->GetOwnedInstanceCount()==Owned && Parent->Children.size()==Children && !Added &&
			World->GetAuthoritativeRevision()==Start && Source->GetBlockRevision()==*Extract->ExpectedRevision &&
			!World->Transactions.GetStatus().CanUndo,"journal rejection leaked hierarchy, history, revisions, notification or coverage");
		const auto Applied=Gateway.Apply(Command(Extract),Auth);
		Check(Applied.Succeeded() && Applied.Object && Added==1 && World->GetAuthoritativeRevision()==Start+1,"prepared Studio extraction");
		auto D=std::dynamic_pointer_cast<BlockGrid>(ObjectRegistry::Get().Lookup(*Applied.Object));
		const auto Stamp=Source->GetLastTransfer();
		Check(Stamp && D->GetLastTransfer()==Stamp && Stamp->Grids[0]==Source->GetObjectId() && Stamp->Grids[1]==D->GetObjectId() &&
			Stamp->PublicRevisions[0]==Source->GetPublicBlockRevision() && Stamp->PublicRevisions[1]==D->GetPublicBlockRevision(),
			"both public views must identify their shared committed transfer");
		const auto After=Source->GetBlockRevision(),Other=D->GetBlockRevision();
		auto Dependent=std::make_shared<BlockGrid>(); Dependent->SetParent(D);
		Check(!Gateway.Undo(*World,Studio).Succeeded() && Source->GetBlockRevision()==After && D->GetBlockRevision()==Other,
			"dependent extraction inverse published a partial edit");
		Dependent->Destroy();
		Check(Gateway.Undo(*World,Studio).Succeeded() && Source->GetField().GetOccupiedCount()==2 && !D->GetParent() &&
			D->IsTransferParked() && !D->GetField().GetOccupiedCount(),"Undo extraction must return both cells and park its empty shell");
		Check(!Gateway.Apply(SubmitBlockGridEditCommand{D->GetObjectId(),World->GetObjectId(),Fill},Server).Succeeded(),
			"parked shell received gameplay writes");
		Check(Gateway.Redo(*World,Studio).Succeeded() && D->GetParent().value_or(nullptr)==Parent && !D->IsTransferParked() &&
			Added==2 && Source->GetBlockRevision()!=After && D->GetBlockRevision()!=Other,"Redo preserves identity and advances both revisions");
		auto Merge=std::make_shared<blockgrid::EditRequest>();
		Merge->ExpectedRevision=Source->GetBlockRevision(); Merge->Bilateral=blockgrid::GridTransferEdit{{},D->GetObjectId(),D->GetBlockRevision()};
		{
			auto Lease=Reserve();
			Check(!Gateway.Apply(Command(Merge),Auth).Succeeded() && !Gateway.Undo(*World,Studio).Succeeded() &&
				D->GetField().GetOccupiedCount()==1 && Source->GetField().GetOccupiedCount()==1,
				"held landing provider changed through merge or history replay");
		}
		Check(Gateway.Apply(Command(Merge),Auth).Succeeded() && !D->GetField().GetOccupiedCount(),"Studio merge");
		Check(Gateway.Undo(*World,Studio).Succeeded() && D->GetField().GetOccupiedCount()==1 && Source->GetField().GetOccupiedCount()==1,"undo merge");
		Check(Gateway.Redo(*World,Studio).Succeeded() && D->GetField().GetOccupiedCount()==0 && Source->GetField().GetOccupiedCount()==2,"redo merge");
		auto Move=std::make_shared<blockgrid::EditRequest>(); Move->ExpectedRevision=Source->GetBlockRevision();
		Move->Motion=blockgrid::MotionEdit{true};
		Check(Gateway.Apply(Command(Move),Server).Succeeded(),"admit dynamic before journal rollback");
		const auto Native=Source->GetAssemblyProjection();
		auto Split=std::make_shared<blockgrid::EditRequest>(); Split->ExpectedRevision=Source->GetBlockRevision();
		Split->Bilateral=blockgrid::GridTransferEdit{blockgrid::SingleCell({1,0,0}),{}, {},true};
		const auto Count=World->GetOwnedInstanceCount(),Clock=World->GetAuthoritativeRevision();
		ChangeJournal::Get().SetCapacity(1);
		const auto Failed=Gateway.Apply(Command(Split),Server);
		ChangeJournal::Get().SetCapacity(Capacity);
		const auto Remaining=Source->GetAssemblyProjection();
		Check(!Failed.Succeeded() && Native && Remaining && Native->Revision==Remaining->Revision && Remaining->Mass==2 &&
			World->GetOwnedInstanceCount()==Count && World->GetAuthoritativeRevision()==Clock && Source->GetBlockRevision()==*Split->ExpectedRevision,
			"failed moving split must retire staged bodies and keep the original body, identity, fields and revision");
		Check(Gateway.Apply(Command(Split),Server).Succeeded(),"moving split must recover after journal capacity is restored");
		PhysicsWorld Physics(PhysicsWorldConfig{});
		auto Hulls=std::make_shared<std::vector<PhysicsConvexChild>>(); Hulls->push_back({PhysicsShapeKind::Box,CFrame(),glm::vec3(1)});
		PhysicsBodyDesc Body; Body.Shape={PhysicsShapeKind::ConvexAssembly,glm::vec3(1),{},Hulls};
		const auto Left=Physics.CreateBody(Body); Body.Transform=CFrame(1,0,0); const auto Right=Physics.CreateBody(Body);
		const auto Joint=Physics.CreateConstraint({.BodyA=Left,.BodyB=Right});
		const std::array Joined{Left,Right};
		Check(Joint.IsValid() && !Physics.PrepareAssemblyReplacement(Joined,1).Succeeded() && Physics.IsConstraintValid(Joint),
			"moving replacement cannot implicitly destroy an existing native constraint");
		Check(Physics.DestroyConstraint(Joint).Succeeded() && Physics.PrepareAssemblyReplacement(Joined,1).Succeeded(),
			"unconstrained native retirement should recover");
	}
	void TestMovingGrid() {
		auto World=std::make_shared<DataModel>();
		const auto Server=ScriptSecurityContext::ServerRuntime();
		Run(World,RuntimeMode::Offline,Server,R"(
			local Room=Instance.new("SpatialRegion")
			Room.Name="Hangar"
			Room.Parent=game.Workspace
			local Floor=Instance.new("Part")
			Floor.Anchored=true
			Floor.Size=Vector3.new(64,1,64)
			Floor.CFrame=CFrame.new(0,-.5,0)
			Floor.Parent=Room
			local G=Instance.new("BlockGrid")
			G.Name="Carriage"
			G.Parent=Room
			G.CFrame=CFrame.new(0,4,0)
			local First=G:GetRevision()
			assert(not pcall(function() G:SetMotionMode("Dynamic",First) end) and G:GetRevision()==First)
			G:SetBlock(Vector3.zero,"Stone")
			G:SetBlock(Vector3.new(2,0,0),"Brick")
			local Revision=G:GetRevision()
			assert(not pcall(function() G:SetMotionMode("Dynamic",First) end))
			local Moving=G:SetMotionMode("Dynamic",Revision)
			local S=G:GetAssemblyState()
			assert(Moving~=Revision and G.MotionMode=="Dynamic" and math.abs(S.Mass-2)<.001)
			assert((S.LocalCenterOfMass-Vector3.new(1.5,.5,.5)).Magnitude<.001)
			assert(S.LocalInertia[1].X>0 and S.LocalInertia[2].Y>S.LocalInertia[1].X)
			local Declined=G:GetRevision()
			assert(not pcall(function() G:Fill(Vector3.zero,Vector3.new(129,1,1),"Stone") end))
			assert(not pcall(function() G.CanCollide=false end))
			assert(not pcall(function() G.Parent=game.Workspace end))
			assert(not pcall(function() G:SetAssemblyVelocity(Vector3.new(1000,0,0),Vector3.zero,Declined) end))
			assert(G:GetRevision()==Declined and G.Parent==Room and G:GetAssemblyState().Mass==2)
			G:SetAssemblyVelocity(Vector3.new(1,0,0),Vector3.zero,Declined)
			assert(G:GetAssemblyState().LinearVelocity.X>.99)
		)");
		auto Room=std::dynamic_pointer_cast<WorldRoot>(World->GetService("Workspace")->FindFirstChild("Hangar",false));
		auto Grid=std::dynamic_pointer_cast<BlockGrid>(Room->FindFirstChild("Carriage",false));
		auto Prior=Grid->GetAssemblyProjection();
		Check(Prior && blockgrid::ValidAssemblyProjection(*Prior),"invalid initial motion receipt");
		const std::array Required{Grid->GetObjectId()};
		const auto Receipt=Room->PrepareSpatialDestination({{-1,3,-1},{4,6,2}},Required);
		Check(Receipt.has_value() && !Room->CanHoldSpatialCollision({}),"dynamic collision provided a static reservation");
		const auto Body=std::ranges::find(Receipt->Providers,Grid->GetObjectId(),&SpatialProviderReceipt::Owner);
		Check(Body!=Receipt->Providers.end() && !Body->AuthoritativeEmpty && Body->Shape==PhysicsShapeKind::ConvexAssembly &&
			Body->Installed.size()==2 && Body->Installed[0].Body==Body->Installed[1].Body &&
			Body->Installed[0].Piece!=Body->Installed[1].Piece,"native two-hull receipt lost a child or its owning body");
		const auto Data=blockgrid::Encode(Grid->GetField());
		const auto Cells=Grid->GetField().GetRevision(),Geometry=Grid->GetField().GetGeometryRevision();
		const auto Token=Grid->GetBlockRevision();
		for (int I=0;I<180;++I) Room->StepPhysics(1./60,std::nullopt);
		const auto Rest=Grid->GetAssemblyProjection();
		Check(Rest && Rest->Revision>Prior->Revision && Rest->Pose.Position.x>.03f && std::abs(Rest->Pose.Position.y)<.08f &&
			blockgrid::ValidAssemblyProjection(*Rest),"native motion or floor contact did not reach the model");
		Check(Grid->GetField().GetRevision()==Cells && Grid->GetField().GetGeometryRevision()==Geometry && Grid->GetBlockRevision()==Token &&
			blockgrid::Encode(Grid->GetField())==Data,"movement changed immutable local cells");
		auto Invalid=*Rest; Invalid.Mass=-1; Check(!blockgrid::ValidAssemblyProjection(Invalid),"invalid finite mass accepted");
		bool Denied=false;
		try { (void)Grid->ApplyReplicaAssemblyProjection(*Rest); } catch (const std::exception&) { Denied=true; }
		Check(Denied,"replica motion reached an authoritative grid");
		Run(World,RuntimeMode::Offline,Server,R"(
			local Room=game.Workspace:FindFirstChild("Hangar")
			local G=Room:FindFirstChild("Carriage")
			local Params=RaycastParams.new()
			Params.IncludeBlockGrids=true
			local Center=G:CellToWorld(Vector3.zero)
			local W=Room:Raycast(Center+Vector3.new(0,2,0),Vector3.new(0,-4,0),Params)
			assert(W and W.Instance==G and W.GridHit.Cell==Vector3.zero)
			local Overlap=Room:GetPartsInSphere(Center,.15,Params)
			assert(#Overlap.GridCells==1 and Overlap.GridCells[1].Cell==Vector3.zero)
			G:RemoveBlock(Vector3.new(2,0,0))
			assert(math.abs(G:GetAssemblyState().Mass-1)<.001)
			local Last=G:GetRevision()
			assert(not pcall(function() G:RemoveBlock(Vector3.zero) end) and G:GetRevision()==Last)
			G.CFrame=CFrame.new(1,6,3)
			assert((G:GetAssemblyState().CFrame.Position-G.CFrame.Position).Magnitude<.001)
			G:SetMotionMode("Static",G:GetRevision())
			assert(G.MotionMode=="Static" and G:GetAssemblyState().Mass==0)
			G.Parent=game.Workspace
			G:SetMotionMode("Dynamic",G:GetRevision())
			G.Parent=nil
			assert(G.MotionMode=="Static")
			G:Destroy()
		)");
	}
	void TestRetirementObservers() {
		auto Realm=std::make_shared<DataModel>();
		auto Space=std::dynamic_pointer_cast<Workspace>(Realm->GetService("Workspace"));
		const auto Server=ScriptSecurityContext::ServerRuntime();
		Run(Realm,RuntimeMode::Offline,Server,R"(
			local Room=Instance.new("SpatialRegion")
			Room.Name="Dock"
			Room.Parent=workspace
			local G=Instance.new("BlockGrid")
			G.Name="Lift"
			G.Parent=workspace
			G.SpatialRegion=Room
			G:SetBlock(Vector3.zero,"Stone")
			G:SetMotionMode("Dynamic",G:GetRevision())
		)");
		auto Room=std::dynamic_pointer_cast<SpatialRegion>(Space->FindFirstChild("Dock",false));
		auto Grid=std::dynamic_pointer_cast<BlockGrid>(Space->FindFirstChild("Lift",false));
		Check(Room && Grid && Room->GetRegisteredBlockGridCount()==1,"assigned lift was not in its chart");
		bool Released=false;
		const auto OnRelease=Grid->GetPropertyChangedSignal("MotionMode")->Once([&](auto) {
			Released=true;
			Grid->SetSpatialRegion(std::nullopt);
		});
		Grid->SetParent(nullptr);
		Check(Released && !Grid->GetSpatialRegion() && Grid->GetMotionMode()=="Static" &&
			Room->GetRegisteredBlockGridCount()==0,"detached lift retained an assignment or a body");
		Grid->SetParent(Room);
		Run(Realm,RuntimeMode::Offline,Server,R"(
			local G=workspace:FindFirstChild("Dock"):FindFirstChild("Lift")
			G:SetMotionMode("Dynamic",G:GetRevision())
		)");
		bool Rejoined=false;
		const auto OnRejoin=Grid->GetPropertyChangedSignal("MotionMode")->Once([&](auto) {
			Rejoined=true;
			Room->SetParent(Space);
		});
		Room->SetParent(nullptr);
		const auto Domains=Realm->GetSpatialRegions();
		Check(Rejoined && Domains.size()==1 && Domains.front()==Room && Room->GetRegisteredBlockGridCount()==1 &&
			Grid->GetMotionMode()=="Static","reattached chart lost its engine registration or restored retired motion");
		Realm->Destroy();
	}
	void TestMovingGridBudgets() {
		auto World = std::make_shared<DataModel>();
		Run(World, RuntimeMode::Offline, ScriptSecurityContext::ServerRuntime(), R"(
			local V = Vector3.new
			local function Grid(Unit)
				local G = Instance.new("BlockGrid")
				G.CellSize = Unit
				G.Parent = game.Workspace
				return G
			end
			local G = Grid(1)
			G:Fill(V(0,0,0), V(16,8,16), "Stone")
			G:SetMotionMode("Dynamic", G:GetRevision())
			local State = G:GetAssemblyState()
			assert(math.abs(State.Mass - 2048) < .01 and (State.LocalCenterOfMass-V(8,4,8)).Magnitude < .001)
			local Before = G:GetRevision()
			assert(not pcall(function() G:SetBlock(V(16,0,0), "Brick") end))
			assert(G:GetRevision() == Before and G:GetBlock(V(16,0,0)) == nil)
			G:RemoveBlock(V(0,0,0))
			assert(math.abs(G:GetAssemblyState().Mass - 2047) < .01)
			G:SetBlock(V(16,0,0), "Brick")
			assert(math.abs(G:GetAssemblyState().Mass - 2048) < .01)
			G:Destroy()

			local H = Grid(.5)
			H:Fill(V(0,0,0),V(16,16,16),"Brick")
			H:SetMotionMode("Dynamic",H:GetRevision())
			Before = H:GetRevision()
			assert(math.abs(H:GetAssemblyState().Mass-512)<.01 and not pcall(function() H:SetBlock(V(16,0,0),"Stone") end))
			assert(H:GetRevision()==Before and H:GetBlock(V(16,0,0))==nil)
			H:Destroy()

			local F = Grid(1)
			local E = F:BeginEdit()
			for I = 0,127 do E:SetBlock(V(2*(I%16),0,2*math.floor(I/16)), "Stone") end
			E:Commit()
			F:SetMotionMode("Dynamic",F:GetRevision())
			Before = F:GetRevision()
			assert(math.abs(F:GetAssemblyState().Mass-128)<.01)
			assert(not pcall(function() F:SetBlock(V(0,0,16), "Stone") end))
			assert(F:GetRevision()==Before and F:GetBlock(V(0,0,16))==nil and F.MotionMode=="Dynamic")
			F:Destroy()
		)");
	}
}
int main() try {
	using namespace gargantuan;
	BootstrapNativeRuntimeSchema();
	TestLogicalVisualSourceBindings();
	TestAssetDefinitions();
	TestLargeImportedProviders();
	TestProviderRetirementFailure();
	TestMovingGrid();
	TestMovingGridBudgets();
	TestRetirementObservers();
	TestGridTransfers();
	auto World=std::make_shared<DataModel>();
	std::ifstream Example(GARGANTUAN_BLOCKGRID_EXAMPLE,std::ios::binary);
	Check(Example.good(),"could not load PoweredGate creator example");
	const std::string Source{std::istreambuf_iterator<char>(Example),std::istreambuf_iterator<char>()};
	Run(World,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),Source);
	Run(World,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),R"(
		local G=Instance.new("BlockGrid")
		assert(G.CellSize==1 and G.Visible and G.CanQuery and G.CanCollide)
		do
			local Room=Instance.new("SpatialRegion") Room.Parent=game.Workspace
			local F=Instance.new("BlockGrid") F.CFrame=CFrame.new(500,0,500)*CFrame.Angles(0,.6,0)
			F.Parent=game.Workspace F.SpatialRegion=Room
			local Edit=F:BeginEdit()
			local Count=0
			for X=0,79 do for Z=0,63 do
				Edit:SetBlock(Vector3.new(X*2,0,Z*2),"Stone") Count+=1
				if Count%512==0 then Edit:Commit() Edit=F:BeginEdit() end
			end end
			Edit:Commit()
			local Info=F:GetCollisionInfo()
			assert(Info.Available and Info.ReservedPieces==5120 and Info.PreparedProviders<Info.ReservedPieces)
			assert(Info.PreparedProviders<=Info.MaximumProviders and Info.WorldReservedPieces<=Info.MaximumWorldPieces)
			assert(not pcall(function() Info.ReservedPieces=0 end))
			local Params=RaycastParams.new() Params.IncludeBlockGrids=true
			local Center=F:CellToWorld(Vector3.zero)
			local Hit=Room:Raycast(Center+Vector3.new(0,8,0),Vector3.new(0,-12,0),Params)
			assert(Hit and Hit.Instance==F and Hit.GridHit.Cell==Vector3.zero)
			Params.FilterType=Enum.RaycastFilterType.Include Params.FilterDescendantsInstances={Room,F,Room,F}
			local Included=Room:Raycast(Center+Vector3.new(0,8,0),Vector3.new(0,-12,0),Params)
			assert(Included and Included.Instance==F and Included.GridHit.Cell==Vector3.zero)
			local Foreign=RaycastParams.new() Foreign.IncludeBlockGrids=true Foreign.FilterDescendantsInstances={game.Workspace,F}
			assert(not pcall(function() Room:Raycast(Center+Vector3.new(0,8,0),Vector3.new(0,-12,0),Foreign) end))
			Params.FilterType=Enum.RaycastFilterType.Exclude Params.FilterDescendantsInstances={}
			local Gap=F:CellToWorld(Vector3.new(1,0,0))
			assert(Room:Raycast(Gap+Vector3.new(0,8,0),Vector3.new(0,-12,0),Params)==nil)
			assert(#Room:GetPartsInSphere(Gap,.1,Params).GridCells==0)
			local Cells=Room:GetPartsInSphere(Center,.1,Params).GridCells
			assert(#Cells==1 and Cells[1].Cell==Vector3.zero)
			local Complete=Room:GetPartsInSphere(Center,3,Params)
			assert(not Complete.Truncated and #Complete.GridCells==4)
			for Index,Expected in {Vector3.new(0,0,0),Vector3.new(2,0,0),Vector3.new(0,0,2),Vector3.new(2,0,2)} do
				assert(Complete.GridCells[Index].Cell==Expected)
			end
			local First=Room:GetPartsInSphere(Center,10,Params,8)
			local Again=Room:GetPartsInSphere(Center,10,Params,8)
			assert(First.Truncated and Again.Truncated and #First.GridCells==8 and #Again.GridCells==8)
			for Index,Entry in First.GridCells do
				assert(Entry.Cell==Again.GridCells[Index].Cell and F:GetBlock(Entry.Cell)~=nil)
				assert(Entry.Grid==F and Entry.Revision==F:GetRevision())
			end
			Info=F:GetCollisionInfo() assert(Info.Ready and Info.InstalledProviders==Info.PreparedProviders)
			F:RemoveBlock(Vector3.zero)
			assert(Room:Raycast(Center+Vector3.new(0,8,0),Vector3.new(0,-12,0),Params)==nil)
			assert(F:GetCollisionInfo().ReservedPieces==5119)
			F:Destroy() Room:Destroy()
		end
		for _,Unit in {3,4} do
			local Room=Instance.new("SpatialRegion") Room.Parent=game.Workspace
			local S=Instance.new("BlockGrid") S.CellSize=Unit S.CFrame=CFrame.new(700,200,0)*CFrame.Angles(0,.7,0)
			S.Parent=game.Workspace S.SpatialRegion=Room
			local Cell=Vector3.new(-2,0,-3)
			S:SetBlock(Cell,"Stone")
			local Center=S:CellToWorld(Cell)
			assert(S:WorldToCell(Center)==Cell and S:WorldToCell(Center-Vector3.new(0,Unit*.51,0)).Y==-1)
			local Params=RaycastParams.new() Params.IncludeBlockGrids=true
			local Hit=Room:Raycast(Center+Vector3.new(0,Unit,0),Vector3.new(0,-Unit*2,0),Params)
			assert(Hit and Hit.Instance==S and Hit.GridHit.Cell==Cell and math.abs(Hit.Distance-Unit*.5)<.001)
			assert(not S.Archivable and not pcall(function() S:Clone() end))
			S.Archivable=true
			local Copy=S:Clone() Copy.Parent=game.Workspace
			assert(Copy.CellSize==Unit and Copy:GetBlock(Cell).Definition=="Stone") Copy:Destroy()
			S:SetMotionMode("Dynamic",S:GetRevision())
			assert(math.abs(S:GetAssemblyState().Mass-Unit^3)<.01)
			S:SetMotionMode("Static",S:GetRevision())
			assert(not pcall(function() S.CellSize=1 end))
			S:Destroy() Room:Destroy()
		end
		for _,Bad in {0,2.5,3.5,5,math.huge,0/0} do
			assert(not pcall(function() G.CellSize=Bad end) and G.CellSize==1)
		end
		G.Name="Construction"
		G.Parent=game.Workspace
		local P=Vector3.new(-1,0,-1)
		local Rev=G:GetRevision()
		assert(G:IsRegionAvailable(P,Vector3.new(0,1,0)) and not pcall(function() G:IsRegionAvailable(P,P) end))
		local Next=G:Fill(Vector3.new(-3,0,-3),Vector3.new(2,1,2),"Stone")
		assert(Rev~=Next and G.BlockRevision==Next and G:GetBlock(P).Definition=="Stone")
		assert(G:SetBlock(P,"Stone")==Next)
		local Rot={Up="+Z",Front="+Y"}
		local R=G:SetBlock(P,"Brick",Rot)
		assert(R~=Next and G:GetBlock(P).Orientation.Up=="+Z")
		local Read=G:ReadRegion(Vector3.new(-3,0,-3),Vector3.new(2,1,2))
		assert(Read.Revision==R and #Read.Cells==25 and Read.Cells[1].Position==Vector3.new(-3,0,-3))
		assert(not pcall(function() G.CellSize=2 end))
		assert(not pcall(function() G:SetBlock(P,"Missing") end) and G:GetRevision()==R)
		assert(not pcall(function() G:SetBlock(P,"Stone",{Up="+Y",Front="-Y"}) end))
		assert(not pcall(function() G:Fill(Vector3.zero,Vector3.new(40,40,40),"Stone") end))
		assert(G:GetRevision()==R and G:WorldToCell(G:CellToWorld(P))==P)
		local H=G:Raycast(Vector3.new(-0.5,2,-0.5),Vector3.new(0,-3,0))
		assert(H.Cell==P and H.Block.Definition=="Brick" and H.Normal==Vector3.new(0,1,0) and H.Revision==R)
		assert(not pcall(function() H.Revision="" end))
		G:RemoveBlock(P)
		assert(G:GetBlock(P)==nil and G:Raycast(Vector3.new(-0.5,2,-0.5),Vector3.new(0,-3,0))==nil)
		G:Clear(Vector3.new(-3,0,-3),Vector3.new(2,1,2))
		G.CellSize=2
		G.CFrame=CFrame.new(8,2,-4)*CFrame.Angles(0,math.pi*0.5,0)
		assert(G:WorldToCell(G:CellToWorld(P))==P and G:WorldToCell(G:CellToWorld(Vector3.zero))==Vector3.zero)
		local Other=Instance.new("BlockGrid")
		Other.Parent=game.Workspace
		assert(Other:GetRevision()~=G:GetRevision())
		local Spec={Shape="Wedge",Color=Color3.new(0.25,0.5,1),Ports={"+X","-X"}}
		local Registered=Other:DefineBlock("project:ramp",Spec)
		assert(Other:DefineBlock("project:ramp",Spec)==Registered)
		assert(not pcall(function() Other:DefineBlock("project:ramp",{Shape="Slab"}) end))
		assert(not pcall(function() Other:DefineBlock("project:bad",{Ports={"+Z","+Z"}}) end))
		assert(not pcall(function() Other:DefineBlock("project:bad",{Shape="Unresolved"}) end))
		local Digest=Other:GetDefinitionDigest("project:ramp")
		assert(#Digest==64 and Other:GetRevision()==Registered)
		local Placed=Other:SetBlock(Vector3.zero,"project:ramp")
		local Hit=Other:Raycast(Vector3.new(0.5,2,0.25),Vector3.new(0,-2,0))
		assert(Hit.Block.Definition=="project:ramp" and math.abs(Hit.Position.Y-0.25)<0.001)
		assert(not pcall(function() Other:ReplaceDefinition("project:ramp",{Shape="Slab"},Registered) end))
		assert(Other:ReplaceDefinition("project:ramp",{Shape="Slab",Collision="None",Queryable=false},Placed)~=Placed)
		assert(Other:GetDefinitionDigest("project:ramp")~=Digest and Other:GetBlock(Vector3.zero).Definition=="project:ramp")
		assert(Other:Raycast(Vector3.new(0.5,2,0.25),Vector3.new(0,-2,0))==nil)
		local Room=Instance.new("SpatialRegion")
		Room.Parent=game.Workspace
		local BeforeDomain=G:GetRevision()
		G.SpatialRegion=Room
		assert(G.SpatialRegion==Room and G.Parent==game.Workspace and G:GetRevision()~=BeforeDomain)
		G.SpatialRegion=nil
		assert(G.SpatialRegion==nil and G:GetRevision()~=BeforeDomain)
		local Shapes=Instance.new("BlockGrid")
		Shapes.Parent=Room
		Shapes:DefineBlock("project:ramp",{Shape="Wedge"})
		Shapes:DefineBlock("project:stair",{Shape="Stairs"})
		Shapes:DefineBlock("project:ghost",{Shape="Slab",Collision="None",Queryable=true})
		Shapes:DefineBlock("project:solid",{Shape="Slab",Queryable=false})
		Shapes:SetBlock(Vector3.zero,"project:ramp")
		local Token = Shapes:GetRevision()
		local Pending = Shapes:BeginEdit(Token)
		Pending:SetBlock(Vector3.new(15,0,0),"Stone")
		local Search = Shapes:FindConnected({Vector3.zero},{Bounds={Min=Vector3.zero,MaxExclusive=Vector3.one}})
		local Moving = Instance.new("BlockGrid")
		Moving.Parent=Room
		Moving:SetBlock(Vector3.zero,"Stone")
		Moving:SetMotionMode("Dynamic",Moving:GetRevision())
		Moving:SetAssemblyVelocity(Vector3.new(4,0,0),Vector3.zero,Moving:GetRevision())
		local LocalParent=Instance.new("Folder")
		LocalParent.Parent=Room
		local SameChart=Moving:GetRevision()
		Moving.Parent=LocalParent
		assert(Moving:GetRevision()==SameChart and Moving.MotionMode=="Dynamic" and Moving:GetAssemblyState().LinearVelocity==Vector3.new(4,0,0))
		Room.Parent=nil
		local Inactive=Shapes:GetRevision()
		local OfflineEdit=Shapes:BeginEdit(Inactive)
		OfflineEdit:SetBlock(Vector3.new(12,0,0),"Stone")
		local OfflineScan=Shapes:FindConnected({Vector3.zero},{Bounds={Min=Vector3.zero,MaxExclusive=Vector3.one}})
		Room.Parent=workspace
		assert(Shapes:GetRevision()~=Token and not pcall(function() Pending:Commit() end))
		assert(Search:Step(1).Status=="Expired" and Shapes:GetBlock(Vector3.new(15,0,0))==nil)
		assert(Shapes:GetRevision()~=Inactive and not pcall(function() OfflineEdit:Commit() end))
		assert(OfflineScan:Step(1).Status=="Expired" and Shapes:GetBlock(Vector3.new(12,0,0))==nil)
		assert(Moving.MotionMode=="Static" and Moving:GetAssemblyState().LinearVelocity==Vector3.zero)
		Moving:Destroy()
		local OtherChart=Instance.new("SpatialRegion")
		OtherChart.Parent=workspace
		Shapes.Parent=LocalParent
		local AncestorToken=Shapes:GetRevision()
		local AncestorEdit=Shapes:BeginEdit(AncestorToken)
		AncestorEdit:SetBlock(Vector3.new(13,0,0),"Stone")
		local AncestorScan=Shapes:FindConnected({Vector3.zero},{Bounds={Min=Vector3.zero,MaxExclusive=Vector3.one}})
		LocalParent.Parent=OtherChart
		LocalParent.Parent=Room
		assert(Shapes:GetRevision()~=AncestorToken and not pcall(function() AncestorEdit:Commit() end))
		assert(AncestorScan:Step(1).Status=="Expired" and Shapes:GetBlock(Vector3.new(13,0,0))==nil)
		local DirectToken=Shapes:GetRevision()
		Shapes.Parent=OtherChart
		Shapes.Parent=Room
		assert(Shapes:GetRevision()~=DirectToken and not pcall(function() Shapes:BeginEdit(DirectToken) end))
		OtherChart:Destroy()
		LocalParent:Destroy()
		Shapes:SetBlock(Vector3.new(2,0,0),"project:stair")
		Shapes:SetBlock(Vector3.new(3,0,0),"project:ghost")
		Shapes:SetBlock(Vector3.new(4,0,0),"project:solid")
		local Params=RaycastParams.new()
		Params.IncludeBlockGrids=true
		local function Ray(X,Z) return Room:Raycast(Vector3.new(X,2,Z),Vector3.new(0,-3,0),Params) end
		for _, Z in {0.25,0.75} do
			local H=Ray(0.5,Z)
			assert(H and H.GridHit.Cell==Vector3.zero and math.abs(H.Position.Y-Z)<0.03)
			assert(H.Normal.Y>0.65 and H.Normal.Z < -0.65)
		end
		assert(math.abs(Ray(2.5,0.25).Position.Y-0.5)<0.03 and math.abs(Ray(2.5,0.75).Position.Y-1)<0.03)
		assert(Ray(3.5,0.5).GridHit.Block.Definition=="project:ghost" and Ray(4.5,0.5)==nil)
		Shapes:SetBlock(Vector3.zero,"project:ramp",{Up="+Y",Front="+X"})
		local Rotated=Ray(0.25,0.5)
		assert(Rotated and math.abs(Rotated.Position.Y-0.75)<0.03)
		local Stair=Room:GetPartsInSphere(Vector3.new(2.5,0.5,0.75),0.2,Params,1)
		assert(#Stair.GridCells==1 and not Stair.Truncated and Stair.GridCells[1].Cell==Vector3.new(2,0,0))
		local Air=Room:GetPartsInSphere(Vector3.new(2.5,0.8,0.15),0.05,Params)
		assert(Air.GridCells and #Air.GridCells==0)
		Shapes:Fill(Vector3.new(8,0,0),Vector3.new(16,8,8),"Stone")
		local Center=Vector3.new(10,2.5,2.5)
		for _, R in {Room:GetPartsInSphere(Center,0.25,Params,2),
			Room:GetPartsInBox(CFrame.new(Center),Vector3.new(0.5,0.25,0.25),Params,2),
			Room:GetPartsInCapsule(CFrame.new(Center),0.125,0.5,Params,2)} do
			assert(#R.GridCells==2 and not R.Truncated and R.GridCells[1].Cell==Vector3.new(9,2,2))
			assert(R.GridCells[2].Cell==Vector3.new(10,2,2) and R.GridCells[2].Revision==Shapes:GetRevision())
		end
		assert(Room:GetPartsInSphere(Center,0.25,Params,1).Truncated)
		assert(Room:GetPartsInSphere(Center,0.25).GridCells==nil)
		local Legacy=Instance.new("Part")
		Legacy.Size=Vector3.new(1,1,1)
		Legacy.CFrame=CFrame.new(20.5,0.5,0.5)
		Legacy.Anchored=true
		Shapes:SetBlock(Vector3.new(20,0,0),"Stone")
		Legacy.Parent=Room
		assert(Ray(20.5,0.5).Instance==Legacy)
		local Mixed=Room:GetPartsInSphere(Vector3.new(20.5,0.5,0.5),0.2,Params,1)
		assert(Mixed.Parts[1]==Legacy and #Mixed.GridCells==0 and Mixed.Truncated)
	)");
	Run(World,RuntimeMode::Offline,ScriptSecurityContext::ServerRuntime(),R"(
		local Grid=Instance.new("BlockGrid")
		Grid.Parent=game.Workspace
		Grid:DefineChannel("damage",{Kind="UInt8",Default=0,Persistent=true})
		Grid:DefineChannel("active",{Kind="Bool",Default=false,Indexed=true,OnCopy="Value"})
		local A,B,C=Vector3.zero,Vector3.new(1,0,0),Vector3.new(2,0,0)
		local Site={Min=A,MaxExclusive=Vector3.new(6,1,1)}
		local Prior=Grid:GetRevision()
		local Edit=Grid:BeginEdit(Prior)
		Edit:Fill(A,Vector3.new(3,1,1),"Stone")
		Edit:SetValue(A,"active",true)
		Edit:SetValue(A,"damage",42)
		assert(Grid:GetBlock(A)==nil and Edit:Commit()~=Prior)
		assert(not pcall(function() Edit:Commit() end))
		local Read=Grid:ReadRegion(Site.Min,Site.MaxExclusive,{Where={Channel="active",Equals=true}})
		assert(#Read.Cells==1 and Read.Cells[1].Position==A)
		assert(#Grid:ReadRegion(Site.Min,Site.MaxExclusive,{Definitions={}}).Cells==0)
		local Copy=Grid:BeginEdit(Read.Revision)
		Copy:CopyRegion(A,Vector3.new(1,1,1),B)
		Copy:MoveRegion(B,Vector3.new(2,1,1),C)
		Copy:Commit()
		assert(not Grid:GetBlock(B) and Grid:GetValue(C,"damage")==0 and Grid:GetValue(C,"active"))
		local Active=Grid:FindActive("active",Site)
		local Search=Grid:FindConnected({A},{Bounds=Site,MaxVisited=1})
		local Seen=Grid:GetRevision()
		Grid:SetBlock(B,"Brick")
		local function Drain(Cursor)
			local Cells={}
			while true do
				local Page=Cursor:Step(1)
				assert(Page.Revision==Seen and #Page.Cells<=1)
				for _,P in Page.Cells do assert(not Cells[P]);Cells[P]=true end
				if Page.Status~="More" then return Page.Status,Cells end
			end
		end
		local Status,Members=Drain(Active)
		assert(Status=="Complete" and Members[A] and Members[C] and not Members[B])
		assert(Drain(Search)=="Complete" and Search:Step(1).Status=="Complete")
		local Limited=Grid:FindConnected({A},{Bounds=Site,MaxVisited=1})
		local Page=Limited:Step(32)
		assert(Page.Status=="Limit")
		local Image=Grid:ReadPacked(A,Vector3.new(3,1,1))
		assert(buffer.len(Image.Cells)==6 and #Image.Palette==2 and Image.Bindings.Stone==Grid:GetDefinitionDigest("Stone"))
		local Paste=Grid:BeginEdit()
		Paste:WritePacked(Vector3.new(3,0,0),Site.MaxExclusive,Image)
		buffer.writeu16(Image.Cells,0,0)
		Paste:Commit()
		assert(Grid:GetBlock(Vector3.new(3,0,0)).Definition=="Stone")
		local Bad=Grid:BeginEdit()
		Bad:SetBlock(B,"Brick")
		assert(not pcall(function() Bad:SetValue(B,"damage",256) end))
		assert(not pcall(function() Bad:Commit() end))
		local Stale=Grid:BeginEdit()
		Grid:RemoveBlock(B)
		assert(not pcall(function() Stale:Commit() end))
		local Pool={}
		for I=1,4 do Pool[I]=Grid:BeginEdit() end
		assert(not pcall(function() Grid:BeginEdit() end))
		for _,T in Pool do T:Cancel();T:Cancel() end
		Grid:BeginEdit():Cancel()
	)");
	Run(World,RuntimeMode::NetworkClient,ScriptSecurityContext::ClientRuntime(),R"(
		local G=game.Workspace:FindFirstChild("Construction")
		assert(not G:IsRegionAvailable(Vector3.zero,Vector3.new(1,1,1)))
		assert(not pcall(function() G:SetBlock(Vector3.zero,"Stone") end))
		assert(not pcall(function() G:GetBlock(Vector3.zero) end))
		assert(not pcall(function() G.CellSize=1 end))
	)");
	auto Grid=std::dynamic_pointer_cast<BlockGrid>(World->GetService("Workspace")->FindFirstChild("Construction",false));
	Check(Grid!=nullptr,"script-created grid unavailable");
	MutationGateway Gateway;
	auto Edit=std::make_shared<blockgrid::EditRequest>();
	Edit->Writes={{{{0,0,0},{1,1,1}},{blockgrid::Stone,0}}};
	Edit->ExpectedRevision=Grid->GetBlockRevision();
	const SubmitBlockGridEditCommand Command{Grid->GetObjectId(),World->GetObjectId(),Edit};
	Grid->SetAdmission([](const blockgrid::Field::Candidate&,std::span<const blockgrid::Write>){return false;});
	Check(Gateway.Apply(Command,ScriptSecurityContext::ServerRuntime()).Status==MutationStatus::ResourceLimit,"provider denial");
	Check(Grid->GetField().GetOccupiedCount()==0 && Grid->GetBlockRevision()==*Edit->ExpectedRevision,"prior state");
	Grid->SetAdmission({});
	Check(Gateway.Apply(Command,ScriptSecurityContext::ServerRuntime()).Succeeded(),"admit edited source");
	Check(Gateway.Apply(Command,ScriptSecurityContext::ServerRuntime()).Status==MutationStatus::Conflict,"stale token");
	Check(!Gateway.Apply(Command,MutationAuthorityContext::AuthenticatedPeer(ScriptSecurityContext::ClientRuntime(),
		World->GetObjectId())).Succeeded(),"peer cannot inject");
	const auto Studio=ScriptSecurityContext::StudioCoreUi();
	constexpr std::uint64_t Owner=7;
	const auto SubmitStudio=[&](blockgrid::Write W,std::optional<TransactionId> Tx={}) {
		auto Q=std::make_shared<blockgrid::EditRequest>();
		Q->Writes={W}; Q->ExpectedRevision=Grid->GetBlockRevision();
		return Gateway.Apply(SubmitBlockGridEditCommand{Grid->GetObjectId(),World->GetObjectId(),Q},
			MutationAuthorityContext::Studio(Studio,World->GetObjectId(),Tx,Owner));
	};
	const blockgrid::Region Large{{-16,0,-16},{16,2,16}};
	const auto Pre=World->GetAuthoritativeRevision();
	const auto Initial=blockgrid::Encode(Grid->GetField());
	Check(SubmitStudio({Large,{blockgrid::Brick,2}}).Succeeded(),"authoring fill");
	Check(World->GetAuthoritativeRevision()==Pre+1 && World->Transactions.GetStatus().RetainedCount==1,"one history item");
	const auto Filled=blockgrid::Encode(Grid->GetField());
	Check(SubmitStudio({Large,{blockgrid::Brick,2}}).Succeeded() &&
		World->Transactions.GetStatus().RetainedCount==1 && World->GetAuthoritativeRevision()==Pre+1,"no-op history");
	Check(Gateway.Undo(*World,Studio).Succeeded() && blockgrid::Encode(Grid->GetField())==Initial,"undo 2048 individual cells");
	Check(Gateway.Redo(*World,Studio).Succeeded() && blockgrid::Encode(Grid->GetField())==Filled,"redo fill");
	auto Tx=World->Transactions.Begin(*World,Owner,"Two edits",TransactionOrigin::Studio);
	Check(Tx.Succeeded(),"begin");
	Check(SubmitStudio({blockgrid::SingleCell({1,0,1}),{}},Tx.Id).Succeeded(),"first grouped edit");
	Check(SubmitStudio({blockgrid::SingleCell({2,0,2}),{}},Tx.Id).Succeeded(),"second grouped edit");
	Check(World->Transactions.Commit(*World,Tx.Id,Owner).Succeeded() && World->Transactions.GetStatus().RetainedCount==2,
		"one grouped undo");
	Check(Gateway.Undo(*World,Studio).Succeeded() && blockgrid::Encode(Grid->GetField())==Filled,"group undo");
	Grid->SetAdmission([](const blockgrid::Field::Candidate&,std::span<const blockgrid::Write>){return false;});
	const auto Prior=World->GetAuthoritativeRevision();
	Check(!SubmitStudio({blockgrid::SingleCell({3,0,3}),{}}).Succeeded() &&
		World->GetAuthoritativeRevision()==Prior && World->Transactions.GetStatus().RetainedCount==2,"rejected authoring admission");
	Grid->SetAdmission({});
	auto Diverge=std::make_shared<blockgrid::EditRequest>(); Diverge->Writes={{{{3,0,3},{4,1,4}},{blockgrid::Stone,0}}};
	Check(Gateway.Apply(SubmitBlockGridEditCommand{Grid->GetObjectId(),World->GetObjectId(),Diverge},
		ScriptSecurityContext::ServerRuntime()).Succeeded(),"independent runtime mutation");
	const auto Diverged=blockgrid::Encode(Grid->GetField());
	Check(!Gateway.Undo(*World,Studio).Succeeded() && blockgrid::Encode(Grid->GetField())==Diverged,"divergence holds current state");
	auto Def=std::make_shared<blockgrid::EditRequest>();
	Def->Binding=blockgrid::BindingEdit{{"project:authored",blockgrid::Shape::Slab}};
	Check(Gateway.Apply(SubmitBlockGridEditCommand{Grid->GetObjectId(),World->GetObjectId(),Def},
		MutationAuthorityContext::Studio(Studio,World->GetObjectId(),{},Owner)).Succeeded(),"author definition");
	Check(Gateway.Undo(*World,Studio).Succeeded() && !Grid->GetField().FindDefinitionId("project:authored"),"undo definition");
	Check(Gateway.Redo(*World,Studio).Succeeded() && Grid->GetField().FindDefinitionId("project:authored"),"redo definition");
	std::cout<<"[BlockGrid:BindingTest] Class, actual VM edits, authority, grid picking and conflict checks passed\n";
} catch (const std::exception& Error) { std::cerr<<"[BlockGrid:BindingTest] "<<Error.what()<<'\n'; return 1; }
