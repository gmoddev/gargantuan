// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/runtime/PlayerVisualDistance.hpp"
#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/Camera.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include <iostream>
#include <array>
#include <limits>
#include <stdexcept>

using namespace gargantuan;
namespace gargantuan {
	struct WorldRootTestAccess {
		static void Visuals(WorldRoot &World,bool Enabled) {
			WorldVisualPolicy Policy; Policy.Enabled=Enabled; Policy.TerrainLod=Enabled;
			World.VisualPolicy=Enabled?std::make_unique<const WorldVisualPolicy>(Policy):nullptr;
			++World.VisualPolicyRevision;
		}
	};
}
namespace {
	void Require(bool Value,const char *Message) { if (!Value) throw std::runtime_error(Message); }
	void BudgetPartitions() {
		constexpr std::size_t MiB=1024u*1024u;
		WorldVisualPolicy Legacy;
		Require(Legacy.IsValid()&&Legacy.GetTerrainResidentGeometryBudget()==16*MiB&&Legacy.GetBlockGridResidentGeometryBudget()==16*MiB&&
			Legacy.GetTerrainPreparedGeometryBudget()==4*MiB&&Legacy.GetBlockGridPreparedGeometryBudget()==4*MiB,"default32/8MiB visual equal split changed");
		const std::array<std::array<std::size_t,4>,4> Profiles{{{{32,8,24,4}},{{64,16,40,8}},{{128,32,80,16}},{{192,32,160,16}}}};
		for(const auto&Values:Profiles){auto Policy=Legacy;Policy.ResidentGeometryBudget=Values[0]*MiB;Policy.PreparedGeometryBudget=Values[1]*MiB;
			Policy.TerrainResidentGeometryBudget=Values[2]*MiB;Policy.TerrainPreparedGeometryBudget=Values[3]*MiB;
			Require(Policy.IsValid()&&Policy!=Legacy&&Policy.GetTerrainResidentGeometryBudget()==Values[2]*MiB&&
				Policy.GetBlockGridResidentGeometryBudget()==(Values[0]-Values[2])*MiB&&Policy.GetTerrainPreparedGeometryBudget()==Values[3]*MiB&&
				Policy.GetBlockGridPreparedGeometryBudget()==(Values[1]-Values[3])*MiB,"explicit visual profile partition or immutable copy equality changed");}
		auto Small=Legacy;Small.ResidentGeometryBudget=Small.PreparedGeometryBudget=MiB;
		Require(Small.IsValid()&&Small.GetTerrainResidentGeometryBudget()==MiB/2&&Small.GetBlockGridPreparedGeometryBudget()==MiB/2,"legacy1MiB total zero partition compatibility changed");
		Small.ResidentGeometryBudget=Small.PreparedGeometryBudget=MiB+1;
		Require(Small.IsValid()&&Small.GetTerrainResidentGeometryBudget()+Small.GetBlockGridResidentGeometryBudget()==MiB+1,"odd legacy byte count lost its remainder");
		Small.ResidentGeometryBudget=Small.PreparedGeometryBudget=2*MiB;Small.TerrainResidentGeometryBudget=Small.TerrainPreparedGeometryBudget=MiB;
		Require(Small.IsValid()&&Small.GetTerrainResidentGeometryBudget()==MiB&&Small.GetBlockGridResidentGeometryBudget()==MiB&&
			Small.GetTerrainPreparedGeometryBudget()==MiB&&Small.GetBlockGridPreparedGeometryBudget()==MiB,"explicit1MiB subsystem guarantees boundary rejected");
		for(const auto Value:{std::size_t(1),MiB-1,2*MiB,std::numeric_limits<std::size_t>::max()}){auto Bad=Small;Bad.TerrainResidentGeometryBudget=Value;
			Require(!Bad.IsValid(),"invalid explicit resident share accepted");Bad=Small;Bad.TerrainPreparedGeometryBudget=Value;Require(!Bad.IsValid(),"invalid explicit prepared share accepted");}
		for(const auto Value:{128*MiB+1,256*MiB}){auto Boundary=Legacy;Boundary.ResidentGeometryBudget=Value;
			Require(Boundary.IsValid()&&Boundary.GetTerrainResidentGeometryBudget()+Boundary.GetBlockGridResidentGeometryBudget()==Value,"extended resident total boundary or exact remainder rejected");}
		auto Maximum=Legacy;Maximum.ResidentGeometryBudget=256*MiB;Maximum.TerrainResidentGeometryBudget=255*MiB;
		Require(Maximum.IsValid()&&Maximum.GetBlockGridResidentGeometryBudget()==MiB,"maximum explicit resident partition lost BlockGrid guarantee");
		for(const auto Value:{255*MiB+1,256*MiB,std::numeric_limits<std::size_t>::max()}){auto Bad=Maximum;Bad.TerrainResidentGeometryBudget=Value;
			Require(!Bad.IsValid(),"extended resident share overflow or missing BlockGrid guarantee accepted");}
		for(const auto Value:{std::size_t(0),MiB-1,256*MiB+1,std::numeric_limits<std::size_t>::max()}){auto Bad=Legacy;Bad.ResidentGeometryBudget=Value;Require(!Bad.IsValid(),"resident total overflow accepted");}
		for(const auto Value:{std::size_t(0),MiB-1,32*MiB+1,std::numeric_limits<std::size_t>::max()}){auto Bad=Legacy;Bad.PreparedGeometryBudget=Value;Require(!Bad.IsValid(),"prepared total overflow accepted");}
		auto Bad=Small;Bad.ResidentGeometryBudget=MiB;Require(!Bad.IsValid(),"explicit share silently borrowed guaranteed BlockGrid resident bytes");
		Bad=Small;Bad.PreparedGeometryBudget=MiB;Require(!Bad.IsValid(),"explicit share silently borrowed guaranteed BlockGrid prepared bytes");
	}
	void HostIntegration() {
		BootstrapNativeRuntimeSchema();
		auto Game=std::make_shared<DataModel>();
		HeadlessRenderer Surface(Vector2(64,64),HeadlessRenderer::PublicationMode::DeferredGpuPresentation);
		Engine Runtime(Game,&Surface,nullptr,EngineProviderConfiguration{.AudioEnabled=false});
		// The enclosing standalone host activates a committed gameplay session.
		// A newly constructed Engine deliberately has no live Process by default.
		Runtime.ProcessService->Alive=true;
		const auto Camera=Runtime.Workspace->GetCurrentCamera();
		const auto AuthoredFar=MakeRenderCameraInput(*Camera).FarPlane;
		const auto CheckView=[&](double Expected,const char *Message) {
			const auto Info=Runtime.GetPlayerVisualDistanceState();
			const auto After=MakeRenderCameraInput(*Camera).FarPlane;
			const bool Matches=Info.VisualDistanceAvailable && Info.EffectiveRenderDistance==Expected && After==AuthoredFar &&
				Runtime.GetSimulationTick()>0 && Surface.GetProjection().GetLastPublicationId()!=0;
			if (!Matches) std::cerr<<"[Player:VisualDistanceFixture] Available="<<Info.VisualDistanceAvailable<<" Effective="<<Info.EffectiveRenderDistance
				<<" Expected="<<Expected<<" AuthoredBefore="<<AuthoredFar<<" AuthoredAfter="<<After<<" ProcessAlive="<<Runtime.ProcessService->Alive
				<<" Tick="<<Runtime.GetSimulationTick()<<" Publication="<<Surface.GetProjection().GetLastPublicationId()<<'\n';
			Require(Matches,Message);
		};
		WorldRootTestAccess::Visuals(*Runtime.WorldRoot,true);
		Require(Runtime.SetPlayerVisualDistance(256),"trusted Main host request rejected");
		Runtime.Step();
		CheckView(256,"Engine did not copy demand ceiling or mutated authored camera");
		Require(!Runtime.SetPlayerVisualDistance(15),"invalid host request accepted");
		{
			ExecutionDomainScope Worker(ExecutionDomain::Worker);
			Require(!Runtime.SetPlayerVisualDistance(128),"worker acquired player visual mutation authority");
		}
		Runtime.Step();
		CheckView(256,"rejected request changed accepted demand");
		Require(Runtime.SetPlayerVisualDistance(0),"world default request rejected"); Runtime.Step();
		CheckView(512,"Engine ignored owning world ceiling");
		WorldRootTestAccess::Visuals(*Runtime.WorldRoot,false); Runtime.Step();
		CheckView(AuthoredFar,"policy removal retained a native distance ceiling");
		Require(Runtime.GetPlayerVisualDistanceState().VisualDistanceMode==PlayerVisualDistanceMode::CameraOnly,"policy removal retained native visual mode");
		Runtime.Destroy();
		Require(!Runtime.GetPlayerVisualDistanceState().VisualDistanceAvailable && !Runtime.SetPlayerVisualDistance(256),"destroyed view retained observations or accepted request");
	}
	void Run() {
		BudgetPartitions();
		WorldVisualPolicy Policy; Policy.Enabled=true; Policy.TerrainLod=true;
		const auto Default=ResolvePlayerVisualDistance(0,1000,nullptr);
		Require(Default.VisualDistanceAvailable && Default.EffectiveRenderDistance==1000 && Default.RenderDistanceMaximum==0 &&
			Default.VisualDistanceMode==PlayerVisualDistanceMode::CameraOnly,"default fully resident view changed");
		const auto NativeDefault=ResolvePlayerVisualDistance(0,1000,&Policy);
		Require(NativeDefault.VisualDistanceAvailable && NativeDefault.EffectiveRenderDistance==512 && NativeDefault.RenderDistanceMaximum==512 &&
			NativeDefault.VisualDistanceMode==PlayerVisualDistanceMode::NativeVisualDemand,"zero request ignored native world default");
		Require(ResolvePlayerVisualDistance(128,1000,&Policy).EffectiveRenderDistance==128,"small player request ignored");
		Require(ResolvePlayerVisualDistance(100000,1000,&Policy).EffectiveRenderDistance==512,"player request exceeded creator ceiling");
		Require(ResolvePlayerVisualDistance(512,96,&Policy).EffectiveRenderDistance==96,"demand exceeded authored camera far plane");
		Policy.Enabled=false;
		Require(ResolvePlayerVisualDistance(256,1000,&Policy).EffectiveRenderDistance==256 &&
			ResolvePlayerVisualDistance(0,1000,&Policy).RenderDistanceMaximum==0,"disabled world policy affected the view");
		Policy.Enabled=true; Policy.TerrainLod=false; Policy.BlockGridLod=true;
		Require(ResolvePlayerVisualDistance(0,1000,&Policy).VisualDistanceMode==PlayerVisualDistanceMode::CameraOnly,
			"BlockGrid-only policy pretended to grant Terrain source demand");
		for (const double Invalid:{-1.,15.,100001.,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()})
			Require(!ResolvePlayerVisualDistance(Invalid,1000,&Policy).VisualDistanceAvailable,"invalid request accepted");
		Require(!ResolvePlayerVisualDistance(0,std::numeric_limits<double>::quiet_NaN(),&Policy).VisualDistanceAvailable,"invalid view observed");
		RenderCameraInput Authored; Authored.Position={11,22,33}; Authored.LookDirection={1,0,0}; Authored.UpDirection={0,1,0};
		Authored.VerticalFieldOfView=83; Authored.NearPlane=.25f; Authored.FarPlane=1000;
		const auto Copy=MakePlayerVisualDemandCamera(Authored,NativeDefault);
		Require(Authored.FarPlane==1000 && Copy.FarPlane==512 && Copy.Position==Authored.Position && Copy.LookDirection==Authored.LookDirection &&
			Copy.UpDirection==Authored.UpDirection && Copy.VerticalFieldOfView==Authored.VerticalFieldOfView && Copy.NearPlane==Authored.NearPlane,
			"native demand camera mutated authored view or lens/pose");
		Require(!NativeDefault.VisualTerrainDiagnosticsAvailable && !NativeDefault.VisualReadyTargets && !NativeDefault.VisualTargets,
			"configured ceiling invented observed ready coverage");
		const auto Fractional=ResolvePlayerVisualDistance(16.000001,1000,nullptr);
		Require(double(MakePlayerVisualDemandCamera(Authored,Fractional).FarPlane)<=Fractional.EffectiveRenderDistance,
			"float conversion increased demand beyond the accepted ceiling");
		HostIntegration();
	}
}
int main() {
	try { Run(); return 0; }
	catch (const std::exception &Error) { std::cerr<<"[Player:VisualDistanceTest] "<<Error.what()<<'\n'; return 1; }
}
