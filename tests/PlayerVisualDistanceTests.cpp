// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/runtime/PlayerVisualDistance.hpp"
#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/Camera.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/persistence/LocalPersistenceProvider.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "../src/terrain/SourceResidency.hpp"
#include "../src/terrain/ThroughputTrace.hpp"
#include <cstring>
#include <chrono>
#include <iostream>
#include <array>
#include <limits>
#include <stdexcept>
#include <thread>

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
	struct DiagnosticSurface final : BaseRenderer {
		HeadlessRenderer Inner{Vector2(64,64),HeadlessRenderer::PublicationMode::DeferredGpuPresentation};
		bool FailNext{};
		void Draw(RenderPublicationPtr Publication) override {
			if(FailNext) { FailNext=false; throw std::runtime_error("[Player:DiagnosticsTest] injected Draw failure"); }
			Inner.Draw(std::move(Publication));
		}
		void Resize(int Width,int Height) override { Inner.Resize(Width,Height); }
		void Destroy() override { Inner.Destroy(); }
		RendererCapabilities GetCapabilities() const override { return Inner.GetCapabilities(); }
		std::pair<std::uint32_t,std::uint32_t> GetViewportSize() const override { return Inner.GetViewportSize(); }
	};
	void BudgetPartitions() {
		constexpr std::size_t MiB=1024u*1024u;
		WorldVisualPolicy Legacy;
		Require(Legacy.IsValid()&&Legacy.GetTerrainResidentGeometryBudget()==16*MiB&&Legacy.GetBlockGridResidentGeometryBudget()==16*MiB&&
			Legacy.GetTerrainPreparedGeometryBudget()==4*MiB&&Legacy.GetBlockGridPreparedGeometryBudget()==4*MiB,"default32/8MiB visual equal split changed");
		const std::array<std::array<std::size_t,4>,6> Profiles{{{{32,8,24,4}},{{64,16,40,8}},{{128,32,80,16}},{{192,32,160,16}},{{320,40,256,32}},{{320,136,256,128}}}};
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
		for(const auto Value:{128*MiB+1,256*MiB,256*MiB+1,512*MiB,512*MiB+1,1024*MiB-1,1024*MiB}){auto Boundary=Legacy;Boundary.ResidentGeometryBudget=Value;
			Require(Boundary.IsValid()&&Boundary.GetTerrainResidentGeometryBudget()+Boundary.GetBlockGridResidentGeometryBudget()==Value,"extended resident total boundary or exact remainder rejected");}
		auto Maximum=Legacy;Maximum.ResidentGeometryBudget=1024*MiB;Maximum.TerrainResidentGeometryBudget=1023*MiB;
		Require(Maximum.IsValid()&&Maximum.GetBlockGridResidentGeometryBudget()==MiB,"maximum explicit resident partition lost BlockGrid guarantee");
		for(const auto Value:{1023*MiB+1,1024*MiB,std::numeric_limits<std::size_t>::max()}){auto Bad=Maximum;Bad.TerrainResidentGeometryBudget=Value;
			Require(!Bad.IsValid(),"extended resident share overflow or missing BlockGrid guarantee accepted");}
		for(const auto Value:{std::size_t(0),MiB-1,1024*MiB+1,std::numeric_limits<std::size_t>::max()}){auto Bad=Legacy;Bad.ResidentGeometryBudget=Value;Require(!Bad.IsValid(),"resident total overflow accepted");}
		for(const auto Value:{std::size_t(0),MiB-1,192*MiB+1,std::numeric_limits<std::size_t>::max()}){auto Bad=Legacy;Bad.PreparedGeometryBudget=Value;Require(!Bad.IsValid(),"prepared total overflow accepted");}
		auto Prepared=Legacy;Prepared.PreparedGeometryBudget=64*MiB;
		Require(Prepared.IsValid()&&Prepared.GetTerrainPreparedGeometryBudget()==32*MiB&&Prepared.GetBlockGridPreparedGeometryBudget()==32*MiB,
			"historical64MiB implicit preparation no longer selects equal32MiB shares");
		Prepared.TerrainPreparedGeometryBudget=32*MiB;
		Require(Prepared.IsValid(),"explicit Terrain32MiB at new total maximum rejected");
		Prepared.PreparedGeometryBudget=192*MiB;Prepared.TerrainPreparedGeometryBudget=0;
		Require(Prepared.IsValid()&&Prepared.GetTerrainPreparedGeometryBudget()==96*MiB&&Prepared.GetBlockGridPreparedGeometryBudget()==96*MiB,
			"new implicit maximum lost the exact equal split");
		Prepared.TerrainPreparedGeometryBudget=128*MiB;
		Require(Prepared.IsValid()&&Prepared.GetBlockGridPreparedGeometryBudget()==64*MiB,"optional Terrain128MiB maximum denied");
		for(const auto Value:{128*MiB+1,191*MiB,192*MiB,std::numeric_limits<std::size_t>::max()}){auto Bad=Prepared;Bad.TerrainPreparedGeometryBudget=Value;
			Require(!Bad.IsValid(),"optional preparation share overflow accepted");}
		auto Bad=Small;Bad.ResidentGeometryBudget=MiB;Require(!Bad.IsValid(),"explicit share silently borrowed guaranteed BlockGrid resident bytes");
		Bad=Small;Bad.PreparedGeometryBudget=MiB;Require(!Bad.IsValid(),"explicit share silently borrowed guaranteed BlockGrid prepared bytes");
	}
	void HostIntegration() {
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
	void OnDemandDiagnostics(bool RequireTrace) {
		auto Game=std::make_shared<DataModel>();
		std::dynamic_pointer_cast<Players>(Game->GetService("Players"))->SetDefaultControllerEnabled(false);
		auto Driver=std::make_shared<Script>(); Driver->SetName("PlayerDiagnosticSource");
		Driver->SetRunContext(Enums::RunContext::Server);
		Driver->SetSource(R"lua(
local W=game:GetService("Workspace")
W.Terrain:ConfigureSource({Kind="Procedural",Slot="player-diagnostics",Version="v1",AutomaticDemand=false})
W:ConfigureVisuals({Enabled=true,TerrainLod=true,HierarchicalTerrain=true,MaximumDistance=128,DetailedDistance=32,LodEnterDistance=64,LodExitDistance=32})
script:SetAttribute("Configured",true)
)lua");
		Driver->SetParent(Game);
		DiagnosticSurface Surface;
		Engine Runtime(Game,&Surface,{},EngineProviderConfiguration{.AudioEnabled=false,.Persistence=MakeMemoryPersistenceProvider()});
		Runtime.ProcessService->Alive=true;
		for(unsigned I=0;I<8&&!Driver->GetAttributeValue("Configured");++I) Runtime.Step();
		Require(Driver->GetAttributeValue("Configured").has_value(),"diagnostic fixture source did not configure");
		const auto SetupDeadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);
		bool HasTargets=false;
		do {
			Runtime.Step();
			const auto Info=Runtime.WorldRoot->GetTerrainVisualInfo();
			HasTargets=Info.Configured&&Info.Hierarchical&&Info.Targets>0;
			if(!HasTargets) std::this_thread::sleep_for(std::chrono::milliseconds(1));
		} while(!HasTargets&&std::chrono::steady_clock::now()<SetupDeadline);
		Require(HasTargets,"diagnostic fixture never acquired a nonempty hierarchical demand plan");
		const auto TracePosition=[]() -> std::size_t {
#if defined(GARGANTUAN_WORK_TRACE)
			return terrain::trace::Owner().Used.load(std::memory_order_acquire);
#else
			return 0;
#endif
		};
		if(RequireTrace) Require(terrain::trace::Recording(),"--on-demand requires an active bounded Terrain trace with start0");
		PlayerSettingsRuntime Settings;
		const auto Before=TracePosition();
		for(unsigned I=0;I<3;++I) {
			Runtime.Step(); // Managed play has no settings observer.
			Settings.SetVisualDistanceObservation(Runtime.GetPlayerVisualDistanceObservation());
			for(unsigned Read=0;Read<4;++Read) {
				const auto Cheap=Settings.GetSettings(); // Standalone audio/preferences/pacing.
				Require(Cheap.VisualDistanceAvailable&&!Cheap.VisualTerrainDiagnosticsAvailable&&!Cheap.VisualTargets,
					"ordinary settings read invented or eagerly copied terrain diagnostics");
			}
		}
		const auto AfterUnobserved=TracePosition();
		const auto Expected=Runtime.WorldRoot->GetTerrainVisualInfo();
		const auto AfterExpected=TracePosition();
		const auto Observed=Settings.GetObservedSettings();
		const auto AfterObserved=TracePosition();
		Require(Observed.VisualDistanceAvailable&&Observed.EffectiveRenderDistance==128&&
			Observed.VisualTerrainDiagnosticsAvailable==Expected.Available&&Observed.VisualCapacityLimited==Expected.CapacityLimited&&
			Observed.VisualPreparationUnsupported==Expected.PreparationUnsupported&&Observed.VisualTargets==Expected.Targets&&
			Observed.VisualReadyTargets==Expected.Ready&&Observed.VisualLeaves==Expected.Leaves&&Observed.VisualJobs==Expected.Jobs&&
			Observed.VisualBytes==Expected.Bytes&&Observed.VisualFailures==Expected.Failures,"explicit settings response lost exact source facts");
		// A held session does not draw. Preference/camera edits cannot substitute
		// a new demand ceiling for the last completed view.
		Require(Runtime.SetPlayerVisualDistance(64),"paused preference setup rejected");
		const auto Paused=Settings.GetObservedSettings();
		Require(Paused.EffectiveRenderDistance==128&&Paused.VisualTargets==Expected.Targets,"paused observation discarded the completed view");
		Surface.FailNext=true; bool RejectedDraw=false;
		try { Runtime.Step(); } catch(const std::runtime_error &) { RejectedDraw=true; }
		Require(RejectedDraw&&!Surface.FailNext&&Runtime.GetPlayerVisualDistanceState().EffectiveRenderDistance==128,
			"failed Draw replaced the completed-view ceiling");
		{
			ExecutionDomainScope Worker(ExecutionDomain::Worker);
			Require(!Settings.GetObservedSettings().VisualDistanceAvailable,"worker observed mutable native diagnostics");
			Require(!Runtime.GetPlayerVisualDistanceObservation().GetDistanceState().VisualDistanceAvailable,"worker copied a live completed-view token");
		}
		Runtime.ProcessService->Alive=false;
		Require(!Settings.GetObservedSettings().VisualDistanceAvailable,"retired process retained a good diagnostic response");
		Runtime.ProcessService->Alive=true;
		auto Region=std::make_shared<SpatialRegion>(); Region->SetParent(Game);
		Runtime.Workspace->SetCurrentSpatialRegion(Region);
		Require(!Settings.GetObservedSettings().VisualDistanceAvailable,"changed view scope reused old world facts");
		Runtime.Workspace->SetCurrentSpatialRegion(std::nullopt);
		WorldRootTestAccess::Visuals(*Runtime.WorldRoot,false);
		Require(!Settings.GetObservedSettings().VisualDistanceAvailable,"changed policy reused the old ceiling with new facts");
		Runtime.Step(); Settings.SetVisualDistanceObservation(Runtime.GetPlayerVisualDistanceObservation());
		Require(Settings.GetObservedSettings().EffectiveRenderDistance==64,"new completed view did not restore observation");
		Runtime.Workspace->SetCurrentSpatialRegion(Region); Runtime.Step();
		Settings.SetVisualDistanceObservation(Runtime.GetPlayerVisualDistanceObservation());
		Require(Settings.GetObservedSettings().VisualDistanceAvailable,"completed region view did not observe its own scope");
		Region->SetParent(nullptr); Region->SetParent(Game);
		Runtime.Workspace->SetCurrentSpatialRegion(Region);
		Require(!Settings.GetObservedSettings().VisualDistanceAvailable,"retired/reentered domain reused an old activation witness");
		Runtime.Step(); Settings.SetVisualDistanceObservation(Runtime.GetPlayerVisualDistanceObservation());
		const auto Retained=Runtime.GetPlayerVisualDistanceObservation();
		const auto RetainedVM=Runtime.Script;
		Runtime.Destroy(); // Keep the graph/VM strongly alive to test stopping, not weak expiry alone.
		Require(RetainedVM->IsStopping()&&!Retained.Observe().VisualDistanceAvailable&&!Settings.GetObservedSettings().VisualDistanceAvailable,
			"copied observer retained authority after Engine retirement");
		Settings.SetVisualDistanceState({});
		Require(!Settings.GetObservedSettings().VisualDistanceAvailable,"menu clear retained the old observer");
		// Read records only after this Engine has retired and joined its source
		// work. An in-flight writer may reserve its record before filling it.
		const auto CountQueries=[](std::size_t Begin,std::size_t End) {
			std::size_t Count=0;
#if defined(GARGANTUAN_WORK_TRACE)
			const auto &Trace=terrain::trace::Owner();
			Require(End<=Trace.Records.size(),"diagnostic trace overflowed its fixed buffer");
			for(auto I=Begin;I<End;++I)
				if(Trace.Records[I].Name&&std::strcmp(Trace.Records[I].Name,"SourceHierarchyGetInfo")==0) ++Count;
#endif
			return Count;
		};
		Require(CountQueries(Before,AfterUnobserved)==0,"managed Step or ordinary standalone settings read assembled full terrain diagnostics");
		if(RequireTrace) {
			Require(CountQueries(AfterUnobserved,AfterExpected)==1,"fixture did not exercise the full hierarchical diagnostics path");
			Require(CountQueries(AfterExpected,AfterObserved)==1,"explicit response did not issue exactly one full hierarchical query");
		}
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
int main(int Argc,char **Argv) {
	try {
		BootstrapNativeRuntimeSchema();
		if(Argc==2&&std::strcmp(Argv[1],"--on-demand")==0) OnDemandDiagnostics(true);
		else { Run(); OnDemandDiagnostics(false); }
		return 0;
	}
	catch (const std::exception &Error) { std::cerr<<"[Player:VisualDistanceTest] "<<Error.what()<<'\n'; return 1; }
}
