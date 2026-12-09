#include "gargantuan/Engine.hpp"
#include "gargantuan/population/PopulationBindings.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#if defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#endif

namespace {
	using namespace gargantuan;
	using Clock=std::chrono::steady_clock;
	using Json=nlohmann::json;
	constexpr unsigned Warmup=120, Samples=600;
	void Require(bool Condition,const char *Message) {if(!Condition) throw std::runtime_error(Message);}
	void Execute(ScriptEngine &Runtime,std::string_view Source) {
		ScriptSecurityScope Scope(ScriptSecurityContext::ServerRuntime());
		std::size_t Size=0; auto *Bytes=luau_compile(Source.data(),Source.size(),&Runtime.CompileOptions,&Size);
		Require(Bytes!=nullptr,"[AI:RuntimeBenchmark] Bytecode allocation failed");
		const auto Loaded=luau_load(Runtime.L,"AI1-matched-benchmark",Bytes,Size,0);std::free(Bytes);
		const auto Result=Loaded==LUA_OK?CallGameplay(Runtime.L,0,0):Loaded;
		if(Result!=LUA_OK) {const auto *Error=lua_tostring(Runtime.L,-1);throw std::runtime_error(Error?Error:"[AI:RuntimeBenchmark] Lua failed");}
	}
	std::uint64_t PrivateBytes() {
#if defined(_WIN32)
		PROCESS_MEMORY_COUNTERS_EX Info{};Info.cb=sizeof(Info);
		if(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&Info),sizeof(Info))) return Info.PrivateUsage;
#endif
		return 0;
	}
	double LuaNumber(lua_State *L,const char *Field) {
		lua_getglobal(L,"Bench");lua_getfield(L,-1,Field);const auto Value=lua_tonumber(L,-1);lua_pop(L,2);return Value;
	}
	std::vector<double> LuaArray(lua_State *L,const char *Field) {
		lua_getglobal(L,"Bench");lua_getfield(L,-1,Field);std::vector<double> Result;
		const auto Count=lua_objlen(L,-1);Result.reserve(Count);
		for(int Index=1;Index<=Count;++Index) {lua_rawgeti(L,-1,Index);Result.push_back(lua_tonumber(L,-1));lua_pop(L,1);}
		lua_pop(L,2);return Result;
	}
	void SampleQueue(ScriptEngine &Runtime) {
		ScriptSecurityScope Scope(ScriptSecurityContext::ServerRuntime());
		lua_getglobal(Runtime.L,"Bench");lua_getfield(Runtime.L,-1,"SampleQueue");lua_remove(Runtime.L,-2);
		Require(CallGameplay(Runtime.L,0,0)==LUA_OK,"[AI:RuntimeBenchmark] Queue instrumentation failed");
	}
	Json Distribution(std::vector<double> Values) {
		if(Values.empty()) return { {"Count",0} };
		std::sort(Values.begin(),Values.end());const auto At=[&](double Fraction){return Values[static_cast<std::size_t>(Fraction*(Values.size()-1))];};
		return {{"Count",Values.size()},{"P50",At(.5)},{"P95",At(.95)},{"P99",At(.99)},{"Max",Values.back()},
			{"Mean",std::accumulate(Values.begin(),Values.end(),0.0)/Values.size()}};
	}
	void Run(unsigned Records,unsigned Active,unsigned Characters,unsigned Trial) {
		Require(Records<=100000 && Active<=Records && Characters<=500,"[AI:RuntimeBenchmark] Invalid counts");
		const auto ProcessStart=PrivateBytes();
		auto World=std::make_shared<DataModel>();HeadlessRenderer Renderer(Vector2(32,32));unsigned Errors=0;
		Engine Runtime(World,&Renderer,[&](std::string Code,std::string Message){if(Code=="Error"){++Errors;std::cerr<<"[AI:RuntimeBenchmark] "<<Message<<'\n';}},
			{.AudioEnabled=false,.Mode=RuntimeMode::NetworkServer});
		Runtime.ProcessService->Alive=true;
		auto SimClock=Clock::now();Runtime.SetDevelopmentClock([&]{return SimClock;});
		auto ScriptOwner=Runtime.Script;
		auto &Script=*ScriptOwner;
		Script.GameplayExecutionBudget=std::chrono::seconds(10); // bounded bootstrap only, not timed service
		Execute(Script,R"(
			Bench={ProcessSeconds={},Lateness={},PartitionCounts={0,0,0,0},PartitionAge={0,0,0,0},Due={},PartitionByHandle={},
				ServiceCalls=0,Completed=0,Now=0,MaximumAge=0,LastQueueAge=0,Moves=0,FloorMoves=0,AppliedHorizontalDistance=0}
			Bench.SampleQueue=function()
				Bench.LastQueueAge=0
				for Handle,Due in Bench.Due do
					local Age=math.max(0,Bench.Now-Due)
					local Partition=Bench.PartitionByHandle[Handle]
					Bench.PartitionAge[Partition]=math.max(Bench.PartitionAge[Partition],Age)
					Bench.LastQueueAge=math.max(Bench.LastQueueAge,Age)
				end
				Bench.MaximumAge=math.max(Bench.MaximumAge,Bench.LastQueueAge)
			end
			local Floor=Instance.new('Part');Floor.Name='BenchmarkFloor';Floor.Anchored=true;Floor.Size=Vector3.new(4096,1,4096)
			Floor.CFrame=CFrame.new(0,-1,0);Floor.Parent=game.Workspace
		)");
		lua_gc(Script.L,LUA_GCCOLLECT,0);const auto EnginePrivate=PrivateBytes();const auto EngineLuaKiB=lua_gc(Script.L,LUA_GCCOUNT,0);
		const auto EngineInstances=World->GetOwnedInstanceCount();
		const auto Created=Clock::now();
		Execute(Script,"local Records="+std::to_string(Records)+"; local Active="+std::to_string(Active)+R"(
			if Records>0 then
				Bench.Population=Population.new(Records,math.max(64,Active),4)
				for Index=1,Records do
					local Status,Handle=Bench.Population:Create('0000000000000047',string.format('%016x',Index),
						{Partition=(Index-1)%4,Fidelity=if Index<=Active then 'Abstract' else 'Dormant'})
					assert(Status=='Ok')
					if Index<=Active then
						local Due=Index*.001;Bench.Due[Handle]=Due;Bench.PartitionByHandle[Handle]=(Index-1)%4+1
						assert(Bench.Population:Schedule(Handle,Bench.Population:Get(Handle).Revision,0,Due,'0000000000000001',false,false)=='Ok')
					end
				end
			end
		)");
		const auto CreationMilliseconds=std::chrono::duration<double,std::milli>(Clock::now()-Created).count();
		lua_gc(Script.L,LUA_GCCOLLECT,0);const auto RecordsPrivate=PrivateBytes();const auto RecordsLuaKiB=lua_gc(Script.L,LUA_GCCOUNT,0);
		const auto RecordsInstances=World->GetOwnedInstanceCount();
		Require(RecordsInstances==EngineInstances,"[AI:RuntimeBenchmark] Records unexpectedly created runtime Instances");
		Execute(Script,"local Count="+std::to_string(Characters)+R"(
			Bench.Characters={}
			for Index=1,Count do
				local Character=Instance.new('KinematicCharacter');Character.Name='BaselineCharacter'
				Character.CFrame=CFrame.new((Index%25)*8,1.5,math.floor(Index/25)*8);Character.Parent=game.Workspace
				local Root=Instance.new('Part');Root.Name='Root';Root.Anchored=true;Root.CanCollide=false;Root.CanTouch=false
				Root.Size=Vector3.new(2,4,2);Root.CFrame=Character.CFrame;Root.Parent=Character;Character.RootPart=Root
				Bench.Characters[Index]=Character
			end
			local function Policy(Batch)
				for _,Event in Batch do
					local Record=Bench.Population:Get(Event.Handle)
					assert(Bench.Population:Update(Event.Handle,Record.Revision,{Fidelity='Abstract'})=='Ok')
					assert(Bench.Population:Complete(Event.Token,'Complete')=='Ok')
					local Due=Event.ServiceTime+.1;Bench.Due[Event.Handle]=Due
					assert(Bench.Population:Schedule(Event.Handle,Bench.Population:Get(Event.Handle).Revision,0,Due,Event.Payload,false,false)=='Ok')
					Bench.Completed+=1;Bench.PartitionCounts[Event.Partition+1]+=1
					if #Bench.Lateness<20000 then table.insert(Bench.Lateness,Event.ServiceTime-Event.DueTime) end
				end
			end
			Bench.Connection=game:GetService('RunService').PreSimulation:Connect(function(Delta)
				local Started=os.clock()
				if Bench.Population then
					local Status=Bench.Population:Process(Policy,128,1000000)
					assert(Status=='Ok' or Status=='Paused');Bench.Now=Bench.Population:GetDiagnostics().SimulationTime
				end
				table.insert(Bench.ProcessSeconds,os.clock()-Started);Bench.ServiceCalls+=1
				for _,Character in Bench.Characters do
					local Motion=Character:Move(Vector3.new(math.min(Delta,.1),-.02,0),Vector3.new(1,-2,0))
					Bench.Moves+=1
					if Motion.HasFloor then Bench.FloorMoves+=1 end
					Bench.AppliedHorizontalDistance+=math.abs(Motion.AppliedTranslation.X)
				end
			end)
		)");
		Script.GameplayExecutionBudget=std::chrono::milliseconds(250);
		lua_gc(Script.L,LUA_GCCOLLECT,0);const auto CharactersPrivate=PrivateBytes();const auto CharactersLuaKiB=lua_gc(Script.L,LUA_GCCOUNT,0);
		const auto CharacterInstances=World->GetOwnedInstanceCount();
		for(unsigned Tick=0;Tick<Warmup;++Tick) {SimClock+=std::chrono::nanoseconds(16666667);Runtime.Step();}
		Execute(Script,"Bench.ProcessSeconds={};Bench.Lateness={};Bench.Completed=0;Bench.PartitionCounts={0,0,0,0};Bench.PartitionAge={0,0,0,0};Bench.MaximumAge=0;Bench.ServiceCalls=0;Bench.Moves=0;Bench.FloorMoves=0;Bench.AppliedHorizontalDistance=0");
		std::vector<double> Steps,QueueSampling,QueueAges;Steps.reserve(Samples);QueueSampling.reserve(Samples);QueueAges.reserve(Samples);
		const auto WindowStarted=Clock::now();
		for(unsigned Tick=0;Tick<Samples;++Tick) {
			SimClock+=std::chrono::nanoseconds(16666667);const auto Started=Clock::now();Runtime.Step();
			Steps.push_back(std::chrono::duration<double,std::micro>(Clock::now()-Started).count());
			const auto QueueStarted=Clock::now();SampleQueue(Script);
			QueueSampling.push_back(std::chrono::duration<double,std::micro>(Clock::now()-QueueStarted).count());
			QueueAges.push_back(LuaNumber(Script.L,"LastQueueAge"));
		}
		const auto WindowWallSeconds=std::chrono::duration<double>(Clock::now()-WindowStarted).count();
		Require(Errors==0,"[AI:RuntimeBenchmark] Runtime script errors");
		auto ProcessTimes=LuaArray(Script.L,"ProcessSeconds");for(auto &Value:ProcessTimes) Value*=1e6;
		Require(ProcessTimes.size()==Samples && LuaNumber(Script.L,"ServiceCalls")==Samples,
			"[AI:RuntimeBenchmark] Expected population driver was not serviced every measured tick");
		const auto Native=InspectPopulationBindings(Script);
		Require(Records==0 || (Native.size()==1 && Native[0].LiveRecords==Records &&
			Native[0].PendingActivities==Active && Native[0].ClaimedActivities==0),
			"[AI:RuntimeBenchmark] Population or activity conservation failed");
		const auto CompletionCount=LuaNumber(Script.L,"Completed");
		const auto EngineWallSeconds=std::accumulate(Steps.begin(),Steps.end(),0.0)/1e6;
		Require(Active==0 || CompletionCount>0,"[AI:RuntimeBenchmark] Admitted active work made no progress");
		Require(LuaNumber(Script.L,"Moves")==Characters*Samples,"[AI:RuntimeBenchmark] Physical movement admission count mismatch");
		Require(Characters==0 || LuaNumber(Script.L,"FloorMoves")>0,"[AI:RuntimeBenchmark] Physical floor workload had no floor contacts");
		Require(Characters==0 || LuaNumber(Script.L,"AppliedHorizontalDistance")>0,
			"[AI:RuntimeBenchmark] Physical movement workload had no accepted horizontal displacement");
		Json Result={{"SchemaVersion",1},{"Records",Records},{"Active",Active},{"PhysicalCharacters",Characters},{"Trial",Trial},
			{"WarmupTicks",Warmup},{"SampleTicks",Samples},{"SimulationDeltaSeconds",.016666667},
			{"Scope","Actual headless Engine, embedded Server Luau; static floor, capsule movement; no animation, navigation or networking"},
			{"EngineStepMicroseconds",Distribution(Steps)},{"EngineStepSamplesMicroseconds",Steps},
			{"LuaPopulationServiceMicroseconds",Distribution(ProcessTimes)},{"LuaPopulationServiceSamplesMicroseconds",ProcessTimes},
			{"DeliveredLatenessSeconds",Distribution(LuaArray(Script.L,"Lateness"))},
			{"PartitionCompletions",LuaArray(Script.L,"PartitionCounts")},{"CompletedDuringWindow",CompletionCount},
			{"ScheduledCompletionsPerSimulationSecond",CompletionCount/(Samples*.016666667)},
			{"MeasuredEngineWallSeconds",EngineWallSeconds},{"ObservedWindowWallSeconds",WindowWallSeconds},
			{"CompletedPerMeasuredEngineWallSecond",EngineWallSeconds>0?CompletionCount/EngineWallSeconds:0},
			{"CompletedPerObservedWindowWallSecond",WindowWallSeconds>0?CompletionCount/WindowWallSeconds:0},
			{"LuaPopulationServiceCalls",LuaNumber(Script.L,"ServiceCalls")},{"OldestPendingOverdueAgeSeconds",LuaNumber(Script.L,"MaximumAge")},
			{"CharacterMovementAdmissions",LuaNumber(Script.L,"Moves")},{"CharacterFloorAdmissions",LuaNumber(Script.L,"FloorMoves")},
			{"CharacterAppliedHorizontalDistance",LuaNumber(Script.L,"AppliedHorizontalDistance")},
			{"PendingQueueAgeSeconds",Distribution(QueueAges)},{"PendingQueueAgeSamplesSeconds",QueueAges},
			{"PartitionMaximumPendingOverdueAgeSeconds",LuaArray(Script.L,"PartitionAge")},
			{"QueueInstrumentationMicroseconds",Distribution(QueueSampling)},
			{"QueueInstrumentationScope","O(active) Lua due-state scan after each measured EngineStep; excluded from EngineStep duration"},
			{"Instances",{{"EngineBaseline",EngineInstances},{"WithRecords",RecordsInstances},{"WithCharacters",CharacterInstances}}},
			{"CreationMilliseconds",CreationMilliseconds},{"Memory",{{"ProcessStartPrivateBytes",ProcessStart},{"EnginePrivateBytes",EnginePrivate},
				{"WithRecordsPrivateBytes",RecordsPrivate},{"WithCharactersPrivateBytes",CharactersPrivate},{"AfterSamplingPrivateBytes",PrivateBytes()},
				{"EngineLuaHeapKiB",EngineLuaKiB},{"WithRecordsLuaHeapKiB",RecordsLuaKiB},{"WithCharactersLuaHeapKiB",CharactersLuaKiB},
				{"AfterSamplingLuaHeapKiB",lua_gc(Script.L,LUA_GCCOUNT,0)}}}};
		if(!Native.empty()) Result["NativePopulation"]={{"LiveRecords",Native[0].LiveRecords},{"PendingActivities",Native[0].PendingActivities},
			{"ClaimedActivities",Native[0].ClaimedActivities},{"CompletedActivities",Native[0].CompletedActivities},
			{"CancelledActivities",Native[0].CancelledActivities},{"RejectedOperations",Native[0].RejectedOperations},
			{"SelectionVisits",Native[0].SelectionVisits},
			{"OwnedCapacityBytes",Native[0].OwnedCapacityBytes},{"GameDataBytes",Native[0].GameDataBytes},{"MaximumLateness",Native[0].MaximumLateness}};
		Execute(Script,"Bench.Connection:Disconnect();if Bench.Population then Bench.Population:Close() end");
		const auto ShutdownStarted=Clock::now();Runtime.Destroy();World->Destroy();Renderer.Destroy();
		Result["ShutdownMilliseconds"]=std::chrono::duration<double,std::milli>(Clock::now()-ShutdownStarted).count();
		Result["PopulationOwnersAfterShutdown"]=InspectPopulationBindings(Script).size();
		ScriptOwner.reset();Result["ProcessPrivateAfterShutdownBytes"]=PrivateBytes();
		Require(Result["PopulationOwnersAfterShutdown"]==0,"[AI:RuntimeBenchmark] Population retained after shutdown");
		std::cout<<"[AI:RuntimeBenchmark] "<<Result.dump()<<'\n';
	}
}
int main(int ArgumentCount,char **Arguments) {
	try {
		Require(ArgumentCount==5,"Usage: population-runtime-benchmark Records Active Characters Trial");
		BootstrapNativeRuntimeSchema();Run(std::stoul(Arguments[1]),std::stoul(Arguments[2]),std::stoul(Arguments[3]),std::stoul(Arguments[4]));
	}catch(const std::exception &Error) {std::cerr<<"[AI:RuntimeBenchmark] "<<Error.what()<<'\n';return 1;}
	return 0;
}
