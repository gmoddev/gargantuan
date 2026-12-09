#include "gargantuan/Engine.hpp"
#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/population/PopulationBindings.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/runtime/SimulationTimeline.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/classes/Script.hpp"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <set>
#include <stdexcept>
#include <string>

namespace {
	using namespace gargantuan;
	void Require(bool Value, const char *Detail) { if (!Value) throw std::runtime_error(Detail); }
	bool Execute(ScriptEngine &Runtime, std::string_view Source,
		ScriptSecurityContext Context=ScriptSecurityContext::ServerRuntime()) {
		ScriptSecurityScope Security(Context);
		std::size_t Size=0;
		auto *Bytes=luau_compile(Source.data(),Source.size(),&Runtime.CompileOptions,&Size);
		Require(Bytes!=nullptr,"[AI:EngineTest] Compile allocation failed");
		const auto Loaded=luau_load(Runtime.L,"AI1-qualification",Bytes,Size,0); std::free(Bytes);
		const auto Result=Loaded==LUA_OK?CallGameplay(Runtime.L,0,0):Loaded;
		if (Result!=LUA_OK) {
			std::cerr << "[AI:EngineTest] " << lua_tostring(Runtime.L,-1) << '\n'; lua_pop(Runtime.L,1);
		}
		return Result==LUA_OK;
	}
	void CheckBindings() {
		auto World=std::make_shared<DataModel>();
		ScriptEngine Runtime(World);
		Require(Execute(Runtime,R"(
			P = Population.new(1000, 1000, 4)
			Handles = {}
			for Index = 1, 1000 do
				local Status, Handle = P:Create('0000000000000047', string.format('%016x',Index), {Partition=(Index-1)%4})
				assert(Status == 'Ok'); Handles[Index] = Handle
				if Index <= 50 then assert(P:Schedule(Handle,P:Get(Handle).Revision,0,0,'0000000000000001',false,false) == 'Ok') end
			end
			assert(P:GetDiagnostics().LiveRecords == 1000 and P:GetDiagnostics().PendingActivities == 50)
			local Other=Population.new(10,10,1)
			assert(Other:Create('0000000000000047','0000000000000001',{})=='DuplicateIdentity')
			assert(Other:Create('0000000000000048','0000000000000001',{})=='Ok')
			assert(Other:Create('0000000000000049','0000000000000001',{})=='InvalidArgument')
			Other:Close()
			assert(P:Get(Handles[1]).Character == nil)
			assert(P:PutZone('0000000000000001','Box',{X=0,Y=0,Z=0},{X=10,Y=10,Z=10},P:GetDiagnostics().ZoneRevision)=='Ok')
			assert(P:PutZone('0000000000000002','Sphere',{X=0,Y=0,Z=0},{X=5,Y=5,Z=5},P:GetDiagnostics().ZoneRevision)=='Ok')
			assert(#P:Get(Handles[1]).Zones == 2)
			local Status, Page = P:Query({Partition=0},nil,1,100)
			assert(Status == 'Ok' and #Page.Records == 1 and not Page.Complete)
			assert(P:Query({Partition=1},Page.Cursor,1,100) == 'CursorStale')
			assert(P:Query({Partition=0, Zone='0000000000000001'},Page.Cursor,1,100) == 'CursorStale')
			assert(not pcall(function() P:Get('000000000000000A:00000001:00000001') end))
		)"),"[AI:EngineTest] Basic bindings");
		Require(Execute(Runtime,R"(
			Completed = {}; CompletedCount = 0
			BatchPolicy = function(Batch)
				for _, Event in Batch do
					assert(not Completed[Event.ActivityId]); Completed[Event.ActivityId]=true
					local Record = P:Get(Event.Handle)
					assert(P:Update(Event.Handle,Record.Revision,{Fidelity='Reduced', Position={X=20,Y=0,Z=0}})=='Ok')
					assert(P:Transfer(Event.Handle,P:Get(Event.Handle).Revision,Record.Partition)=='Ok')
					assert(P:Complete(Event.Token,'Complete')=='Ok')
					assert(P:Complete(Event.Token,'Complete')=='StaleDelivery')
					CompletedCount += 1
				end
			end
		)"),"[AI:EngineTest] Batched policy setup");
		for (int Turn=0;Turn<100;++Turn) {
			StepPopulationBindings(Runtime,0.01);
			Require(Execute(Runtime,"assert(P:Process(BatchPolicy,50,2000000)=='Ok')"),"[AI:EngineTest] Batched policy and noop transfer");
			if (InspectPopulationBindings(Runtime)[0].PendingActivities==0) break;
		}
		Require(Execute(Runtime,"assert(CompletedCount==50 and P:GetDiagnostics().PendingActivities==0)"),"[AI:EngineTest] Finite causal batch convergence");
		const auto BeforePause=InspectPopulationBindings(Runtime)[0].SimulationTime;
		StepPopulationBindings(Runtime,0);
		Require(Execute(Runtime,R"(
			assert(P:GetDiagnostics().Paused)
			assert(P:Acquire(10,1000000)=='Paused')
		)"),"[AI:EngineTest] Pause");
		Require(InspectPopulationBindings(Runtime)[0].SimulationTime==BeforePause,"[AI:EngineTest] Paused time unchanged");
		StepPopulationBindings(Runtime,1);
		Require(Execute(Runtime,R"(
			assert(P:Schedule(Handles[1],P:Get(Handles[1]).Revision,0,0,'0000000000000001',false,false)=='Ok')
		)"),"[AI:EngineTest] Error policy admission");
		StepPopulationBindings(Runtime,0.01);
		Require(Execute(Runtime,R"(
			assert(P:Process(function() error('controlled policy failure') end,1,1000000)=='PolicyError')
			local Outstanding=P:GetOutstanding(); assert(#Outstanding==1)
			assert(P:Complete(Outstanding[1],'Cancel')=='Ok')
			assert(P:Schedule(Handles[1],P:Get(Handles[1]).Revision,0,0,'0000000000000001',false,false)=='Ok')
		)"),"[AI:EngineTest] Controlled policy error retains claims");
		StepPopulationBindings(Runtime,0.01);
		Require(Execute(Runtime,R"(
			assert(P:Process(function() task.wait() end,1,1000000)=='PolicyError')
			for _,Token in P:GetOutstanding() do assert(P:Complete(Token,'Cancel')=='Ok') end
			P:Close()
			assert(not pcall(function() P:PutZone('0000000000000003','Box',{X=0,Y=0,Z=0},{X=1,Y=1,Z=1},'0000000000000001') end))
		)"),"[AI:EngineTest] Error/yield dispositions and closed-zone denial");
		for (int Index=0;Index<5;++Index) StepPopulationBindings(Runtime,0.1);
		for (int Index=0;Index<8;++Index) {
			Require(Execute(Runtime,"local Small=Population.new(10,10,1); Small:Close()"),"[AI:EngineTest] Small population/recycled admission");
			StepPopulationBindings(Runtime,0.1);
		}
		Require(!Execute(Runtime,"Population.new(10,10,1)",ScriptSecurityContext::ClientRuntime()),"[AI:EngineTest] Client denied");
		Require(!Execute(Runtime,"Population.new(10,10,1)",
			{ScriptExecutionDomain::Server,{ScriptCapability::MutateDataModel}}),"[AI:EngineTest] Missing read denied");
		Require(!Execute(Runtime,"Population.new(10,10,1)",
			{ScriptExecutionDomain::Server,{ScriptCapability::ReadDataModel}}),"[AI:EngineTest] Missing mutation denied");
		Runtime.ShutdownRuntime(); World->Destroy();
	}

	void CheckServiceControls() {
		auto World=std::make_shared<DataModel>(); ScriptEngine Runtime(World);
		Require(Execute(Runtime,R"(
			Owners={}; Counts={0,0,0,0}
			for Owner=1,4 do
				local P=Population.new(16,16,64); Owners[Owner]=P
				for Index=1,16 do
					local Status,Handle=P:Create(string.format('%016x',Owner),string.format('%016x',Index),{Fidelity='Full'})
					assert(Status=='Ok');assert(P:Schedule(Handle,P:Get(Handle).Revision,0,0,'0000000000000001',false,false)=='Ok')
				end
			end
		)"),"[AI:EngineTest] Multiple owner admission");
		for(int Turn=0;Turn<12;++Turn) {
			StepPopulationBindings(Runtime,0.016);
			Require(Execute(Runtime,R"(
				local Before=Counts[1]+Counts[2]+Counts[3]+Counts[4]
				for Round=1,80 do for Owner,P in Owners do
					assert(P:Process(function(Batch)
						assert(not pcall(function() P:Acquire(1,1000) end))
						for _,Event in Batch do
							assert(P:Complete(Event.Token,'Complete')=='Ok'); Counts[Owner]+=1
							assert(P:Schedule(Event.Handle,P:Get(Event.Handle).Revision,0,Event.ServiceTime,'0000000000000001',false,false)=='Ok')
						end
					end,1,1000000)=='Ok')
				end end
				assert(Counts[1]+Counts[2]+Counts[3]+Counts[4]-Before<=256)
			)"),"[AI:EngineTest] Aggregate cap and reentry exclusion");
		}
		Require(Execute(Runtime,"Recovered=0;RecoveredIds={};RecoveredHandles={};for Owner in Owners do assert(Counts[Owner]>0) end"),
			"[AI:EngineTest] Sparse partition fairness across owners");
		for(int Turn=0;Turn<100;++Turn) {
			StepPopulationBindings(Runtime,0.016);
			Require(Execute(Runtime,R"(
				for Owner,P in Owners do assert(P:Process(function(Batch)
					for _,Event in Batch do
						local Key=tostring(Owner)..':'..Event.ActivityId
						assert(not RecoveredIds[Key] and not RecoveredHandles[Event.Handle])
						RecoveredIds[Key]=true;RecoveredHandles[Event.Handle]=true;Recovered+=1
						assert(P:Complete(Event.Token,'Complete')=='Ok')
					end
				end,16,2000000)=='Ok') end
			)"),"[AI:EngineTest] Finite overload recovery service");
			std::uint64_t Pending=0;for(const auto &State:InspectPopulationBindings(Runtime)) Pending+=State.PendingActivities;
			if(!Pending) break;
		}
		Require(Execute(Runtime,R"(
			assert(Recovered==64)
			for _,P in Owners do local D=P:GetDiagnostics();assert(D.PendingActivities==0 and D.ClaimedActivities==0);P:Close() end
		)"),"[AI:EngineTest] Finite pressure recovers to exact unique completion");
		StepPopulationBindings(Runtime,0.016);
		Require(InspectPopulationBindings(Runtime).empty(),"[AI:EngineTest] Closed owner retirement");
		Require(Execute(Runtime,R"(
			Deadline=Population.new(1,1,1)
			local Status,Handle=Deadline:Create('0000000000000010','0000000000000001',{})
			assert(Status=='Ok');assert(Deadline:Schedule(Handle,Deadline:Get(Handle).Revision,0,0,'0000000000000001',false,false)=='Ok')
		)"),"[AI:EngineTest] Deadline admission");
		StepPopulationBindings(Runtime,0.016);Runtime.GameplayExecutionBudget=std::chrono::milliseconds(5);
		Require(!Execute(Runtime,"Deadline:Process(function() while true do end end,1,2000000)"),"[AI:EngineTest] Existing VM deadline interrupts policy");
		Runtime.GameplayExecutionBudget=std::chrono::milliseconds(250);
		Require(Execute(Runtime,R"(
			assert(#Deadline:GetOutstanding()==1)
			for _,Token in Deadline:GetOutstanding() do assert(Deadline:Complete(Token,'Cancel')=='Ok') end
			Deadline:Close()
		)"),"[AI:EngineTest] Deadline leaves explicit recoverable claims");
		StepPopulationBindings(Runtime,0.016);
		auto ScriptValue=std::make_shared<Script>(); ScriptValue->SetName("PopulationOwner");
		ScriptValue->SetSource("local P=Population.new(1,1,1);assert(P:Create('0000000000000020','0000000000000001',{})=='Ok')");
		ScriptValue->SetParent(World->GetService("Workspace")); Runtime.RunBootstrapScript(ScriptValue);
		Require(InspectPopulationBindings(Runtime).size()==1,"[AI:EngineTest] Managed owner population exists");
		ScriptValue->SetEnabled(false);StepPopulationBindings(Runtime,0.016);
		Require(InspectPopulationBindings(Runtime).empty(),"[AI:EngineTest] Retired Script run cannot retain population");
		Runtime.ShutdownRuntime();World->Destroy();
	}

	void CheckAuthoredAndEngineFixture() {
		std::ifstream Input(std::string(AI1_SOURCE_ROOT)+"/samples/PopulationSimulation/.gargantuan/project.instance.json");
		Require(Input.good(),"[AI:EngineTest] Authored fixture file");
		auto Loaded=InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json,Input);
		Require(Loaded.Ok,"[AI:EngineTest] Authored fixture deserialize");
		Loaded.Instance->Destroy();
		DiskFilesystem AuthoredFilesystem(std::filesystem::path(AI1_SOURCE_ROOT)/"samples"/"PopulationSimulation");
		auto AuthoredProject=Project::fromExisting(&AuthoredFilesystem);
		auto World=AuthoredProject.DeserializeGame(); Require(World!=nullptr,"[AI:EngineTest] Authored Project load");
		World->InitializeLoadedProjectRevision();
		std::shared_ptr<Instance> Root=World;
		const auto Saved=InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json,Root);
		Require(Saved.find("0000000000000047")!=std::string::npos,"[AI:EngineTest] Authored stable keys persist");
		std::istringstream Reopen(Saved);
		auto Reloaded=InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json,Reopen);
		Require(Reloaded.Ok,"[AI:EngineTest] Authored serialized reopen"); Reloaded.Instance->Destroy();
		const auto SaveRoot=std::filesystem::path(AI1_SOURCE_ROOT)/".validation"/
			("AI1SavedSettlement-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
		std::filesystem::create_directories(SaveRoot);
		DiskFilesystem SavedFilesystem(SaveRoot);
		auto SavedProject=Project::forDestination(&SavedFilesystem,InstanceSerialization::InstanceFormat::Json);
		SavedProject.PersistGameAtomically(SavedProject.CaptureGame(World,World->GetAuthoritativeRevision()));
		auto ReopenedProject=Project::fromExisting(&SavedFilesystem);
		World->Destroy(); Root.reset(); Loaded.Instance.reset();
		World=ReopenedProject.DeserializeGame();
		Require(World!=nullptr,"[AI:EngineTest] Disk project reopen");
		World->InitializeLoadedProjectRevision();
		HeadlessRenderer Renderer(Vector2(32,32));
		std::size_t Errors=0;
		Engine Runtime(World,&Renderer,[&](std::string Code,std::string Message){
			if(Code=="Error") {++Errors;std::cerr<<Message<<'\n';}
		},{.AudioEnabled=false,.Mode=RuntimeMode::NetworkServer});
		Runtime.ProcessService->Alive=true;
		auto Clock=std::chrono::steady_clock::now();
		SimulationTimeline Timeline;
		Runtime.SetDevelopmentClock([&]{return Timeline.Now(Clock);});
		for (int Tick=0;Tick<600;++Tick) {Clock+=std::chrono::milliseconds(16);Runtime.Step();}
		const auto BeforePause=InspectPopulationBindings(*Runtime.Script);
		Require(BeforePause.size()==1,"[AI:EngineTest] Fixture actually bootstrapped");
		Timeline.SetHeld(SimulationTimeline::Hold::Gameplay,true,Clock);
		for (int Tick=0;Tick<10;++Tick) {Clock+=std::chrono::hours(1);Runtime.Step();}
		const auto DuringPause=InspectPopulationBindings(*Runtime.Script);
		Require(DuringPause[0].SimulationTime==BeforePause[0].SimulationTime &&
			DuringPause[0].CompletedActivities==BeforePause[0].CompletedActivities,
			"[AI:EngineTest] Held timeline cannot advance population work");
		Timeline.SetHeld(SimulationTimeline::Hold::Gameplay,false,Clock);
		for (int Tick=0;Tick<600;++Tick) {Clock+=std::chrono::milliseconds(16);Runtime.Step();}
		Require(Errors==0,"[AI:EngineTest] Actual fixture EngineStep produced no script failures");
		const auto PopulationState=InspectPopulationBindings(*Runtime.Script);
		Require(PopulationState.size()==1 && PopulationState[0].LiveRecords==1001 &&
			PopulationState[0].CompletedActivities>300 && PopulationState[0].PendingActivities==100,
			"[AI:EngineTest] Actual fixture converges with one population and retained dormant identities");
		population::QueryCursor Cursor;
		std::set<std::pair<std::uint64_t,std::uint64_t>> Identities;
		std::size_t Seen=0, Dormant=0, Moved=0, Explicit=0;
		for (unsigned PageIndex=0;PageIndex<10;++PageIndex) {
			const auto Page=InspectPopulationRecords(*Runtime.Script,0,Cursor);
			Require(Page.Code==population::Status::Ok,"[AI:EngineTest] Bounded native inspection");
			for (const auto &Record:Page.Records) {
				++Seen;
				Require(Identities.emplace(Record.Individual.World,Record.Individual.Value).second,
					"[AI:EngineTest] Every inspected durable identity occurs once");
				Require(Record.Individual.World==71 && Record.Value.Template==1 && Record.Value.Group==1 &&
					Record.Value.Character.Slot==0,"[AI:EngineTest] Identity, template and abstract representation");
				Require(Record.Value.Position.X==Record.Value.Partition*20,"[AI:EngineTest] Location agrees with exclusive partition");
				if (Record.Individual.Value>100 && Record.Individual.Value<=1000) {
					Require(Record.Value.SimulationFidelity==population::Fidelity::Dormant && Record.Revision==1,
						"[AI:EngineTest] Untouched dormant person has no periodic work");++Dormant;
				}
				if (Record.Individual.Value<=100 && Record.Value.Partition!=(Record.Individual.Value-1)%4) ++Moved;
				if (Record.Individual.Value==1'000'000) ++Explicit;
			}
			if(Page.Complete) break; Cursor=Page.Next;
		}
		Require(Seen==1001 && Dormant==900 && Moved==100 && Explicit==1,"[AI:EngineTest] Exact authored/generated identity and travel outcomes");
		Require(Execute(*Runtime.Script,R"(
			assert(game.Workspace.SettlementPopulation:GetAttribute('PopulationKey') == '0000000000000047')
		)"),"[AI:EngineTest] Saved authored definition remains separate");
		Runtime.Destroy(); World->Destroy(); Renderer.Destroy();
	}
}

int main() {
	try { gargantuan::BootstrapNativeRuntimeSchema(); CheckBindings(); CheckServiceControls(); CheckAuthoredAndEngineFixture(); }
	catch(const std::exception &Error) {std::cerr<<"[AI:EngineTest] "<<Error.what()<<'\n';return 1;}
	std::cout<<"[AI:EngineTest] Binding and actual Engine fixture controls passed\n";return 0;
}
