#include "PopulationDemandHarness.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include <ctime>

namespace {
using namespace AI2CTest;
double ProcessCPU() {
#if defined(_WIN32)
    FILETIME Created,Exited,Kernel,User;
    if(GetProcessTimes(GetCurrentProcess(),&Created,&Exited,&Kernel,&User)) {
        ULARGE_INTEGER K{},U{};K.LowPart=Kernel.dwLowDateTime;K.HighPart=Kernel.dwHighDateTime;
        U.LowPart=User.dwLowDateTime;U.HighPart=User.dwHighDateTime;return (K.QuadPart+U.QuadPart)*1e-7;
    }
#endif
    return static_cast<double>(std::clock())/CLOCKS_PER_SEC;
}
Json Table(ScriptEngine &S,const char *Name,std::initializer_list<const char *> Fields) {
    Json R;lua_getglobal(S.L,"Bench");lua_getfield(S.L,-1,Name);
    for(const auto *F:Fields) {lua_getfield(S.L,-1,F);R[F]=lua_tonumber(S.L,-1);lua_pop(S.L,1);}lua_pop(S.L,2);return R;
}
Json Navigation(ScriptEngine &S) {
    Execute(S,"Bench.Native=Bench.P:GetNavigationDiagnostics()");
    return Table(S,"Native",{"Requests","Submitted","Dispatched","Completed","WorkerCompletions","WorkerJobs","Draining","MainNanoseconds",
        "WorkerNanoseconds","PreparationNanoseconds","Invalidations","InvalidationNanoseconds","MaximumInvalidationNanoseconds",
        "MaximumMainNanoseconds","MaximumQueueSeconds","MaximumCompletionSeconds","OldestQueueSeconds","GridBytes","MetadataBytes","PathBytes","ScratchBytes","ActorDependencies"});
}
void Run(unsigned Records,unsigned Activities,unsigned Bodies,unsigned Queries,unsigned Mode,unsigned Writes,unsigned Planning,double Deadline,unsigned Trial,bool SummaryReads) {
    Require(Records>=Bodies+Queries&&Records<=100000&&Activities<=Records&&Bodies<=500&&Queries<=128&&Mode<=3&&
        Writes>=1&&Writes<=1000&&Planning>=1&&Planning<=16&&Deadline>=0&&Deadline<=300,"[AI:DemandBenchmark] Invalid arguments");
    Require(Mode!=0||Writes==1,"[AI:DemandBenchmark] Raw finite cohort admits one target per individual");
    Require(Mode!=2||Queries<=Bodies,"[AI:DemandBenchmark] Following needs actual bodies");
    Host Test;InstallDemand(Test.World);auto Owner=Test.Runtime.Script;auto &S=*Owner;
    Execute(S,"Bench={Handles={},Users={},Events=0,Failures=0,Ready=0,Expired=0,Arrivals=0,Issued=0,Tick=0,Active=false,PopTimes={},PolicyTimes={},MoveTimes={},WallAges={},SimAges={},NativeQueue={},NativeWorker={},NativeCompletion={},FirstReadyByPriority={0,0,0,0},LastReadyByPriority={0,0,0,0},CompletedByPriority={0,0,0,0},PendingSamples={},Partitions={0,0,0,0}}\n"
        "Bench.Records="+std::to_string(Records)+";Bench.Activities="+std::to_string(Activities)+";Bench.Bodies="+std::to_string(Bodies)+
        ";Bench.Queries="+std::to_string(Queries)+";Bench.Mode="+std::to_string(Mode)+";Bench.Writes="+std::to_string(Writes)+
        ";Bench.Planning="+std::to_string(Planning)+";Bench.Deadline="+std::to_string(Deadline)+";Bench.SummaryReads="+(SummaryReads?"true":"false")+R"(
        local Floor=Instance.new('Part');Floor.Anchored=true;Floor.Size=Vector3.new(512,1,512);Floor.CFrame=CFrame.new(0,-1,0);Floor.Parent=game.Workspace
        local Wall=Instance.new('Part');Wall.Anchored=true;Wall.Size=Vector3.new(2,8,16);Wall.CFrame=CFrame.new(0,3.5,0);Wall.Parent=game.Workspace
        local T=Instance.new('KinematicCharacter');T.Name='ResidentTemplate';T.Archivable=true;T.Parent=game.ReplicatedStorage.PopulationAssets
        local Root=Instance.new('Part');Root.Archivable=true;Root.Anchored=true;Root.CanCollide=false;Root.CanTouch=false;Root.Size=Vector3.new(2,4,2);Root.Parent=T;T.RootPart=Root
        Bench.Template=T
    )");
    lua_gc(S.L,LUA_GCCOLLECT,0);const auto BasePrivate=PrivateBytes();const auto BaseLua=lua_gc(S.L,LUA_GCCOUNT,0);
    Execute(S,R"(
        local P=Population.new(Bench.Records,math.max(64,Bench.Activities),4);Bench.P=P
        for I=1,Bench.Records do
            local X=if I<=Bench.Bodies then -4-((I-1)%25)*4 else -12
            local Z=if I<=Bench.Bodies then math.floor((I-1)/25)*4 else 0
            local Code,H=P:Create('0000000000000049',string.format('%016x',I),{Position={X=X,Y=1.5,Z=Z},Partition=(I-1)%4})
            assert(Code=='Ok');if I<=math.max(Bench.Bodies+Bench.Queries,Bench.Activities) then Bench.Handles[I]=H end
        end
        for I=1,Bench.Bodies do local H=Bench.Handles[I];assert(P:RequestEmbodiment(H,P:Get(H).Revision,Bench.Template,game.Workspace).Status=='Ok') end
        Bench.Move=require('@game/ReplicatedStorage/PopulationAssets/PopulationLocomotion')(P,{Gravity=game.Workspace.Gravity})
        Bench.D=require('@game/ReplicatedStorage/PopulationAssets/PopulationNavigationDemand')(P,{PlanningOnly=Bench.Mode~=2,MaximumPlanning=Bench.Planning,MaximumSubmissions=2,Speed=8,ObstructionSeconds=2,UseSummaryReads=Bench.SummaryReads})
    )");
    lua_gc(S.L,LUA_GCCOLLECT,0);const auto RecordsPrivate=PrivateBytes();const auto RecordsLua=lua_gc(S.L,LUA_GCCOUNT,0);
    Wait(Test,"Bench.P:GetEmbodimentDiagnostics().Physical==Bench.Bodies",4000);
    Execute(S,"assert(Bench.P:ConfigureNavigation(game.Workspace,{Origin={X=-112,Y=1.5,Z=-64},Width=128,Depth=128,CellSize=2})=='Preparing')");
    Wait(Test,"Bench.P:GetNavigationDiagnostics().GeometryStatus=='Ready'",10000);
    Execute(S,R"(
        local P=Bench.P
        Bench.Connection=game:GetService('RunService').PreSimulation:Connect(function(Delta)
            if Delta<=0 or Bench.Failures>0 then return end
            local Ok,Detail=pcall(function()
                local Now=P:GetDiagnostics().SimulationTime;local Started=os.clock()
                if Bench.Active then
                    Bench.Tick+=1
                    assert(P:Process(function(Batch)
                        for _,E in Batch do
                            assert(P:Complete(E.Token,'Complete')=='Ok');Bench.Events+=1;Bench.Partitions[E.Partition+1]+=1
                            assert(P:Schedule(E.Handle,P:Get(E.Handle).Revision,0,E.ServiceTime+.1,E.Payload,false,false)=='Ok')
                        end
                    end,128,1000000)=='Ok')
                    table.insert(Bench.PopTimes,(os.clock()-Started)*1e6);Started=os.clock()
                    local Pending=0
                    for _,U in Bench.Users do
                        if U.Done and Bench.Mode==3 then
                            U.Done=false;U.Wall=os.clock();U.Simulation=Now
                            local V=Bench.D.Set(U.Handle,U.Goal,{Priority=U.Priority,MaximumWaitSeconds=Bench.Deadline})
                            assert(V.Phase=='Queued');U.Revision=V.Revision;Bench.Issued+=1
                        end
                        if U.Done then continue end
                        local V=if Bench.Mode==0 then (if Bench.SummaryReads then P:InspectNavigationState(U.Handle,U.Ticket).Route else P:InspectNavigation(U.Handle,U.Ticket))
                            else (if Bench.SummaryReads then Bench.D.InspectSummary(U.Handle) else Bench.D.Inspect(U.Handle))
                        local State=if Bench.Mode==0 then V.Status else V.Phase
                        local Native=if Bench.Mode==0 then V else (V.Native or V.ReadyNative)
                        if (State=='Ready' and Bench.Mode~=2) or State=='Arrived' then
                            assert(Native and Native.RouteStatus=='Ready','Finite cohort route was not complete')
                            Bench.Ready+=1;if State=='Arrived' then Bench.Arrivals+=1 end
                            local Age=(if Bench.Mode==0 then os.clock() else V.ReadyAtWallSeconds)-U.Wall
                            table.insert(Bench.WallAges,Age);table.insert(Bench.SimAges,(if Bench.Mode==0 then Now else V.ReadyAtSimulationTime)-U.Simulation)
                            table.insert(Bench.NativeQueue,Native.QueueSeconds);table.insert(Bench.NativeWorker,Native.WorkerSeconds);table.insert(Bench.NativeCompletion,Native.CompletionSeconds)
                            local Key=U.Priority+1
                            Bench.FirstReadyByPriority[Key]=if Bench.FirstReadyByPriority[Key]==0 then Age else math.min(Bench.FirstReadyByPriority[Key],Age)
                            Bench.LastReadyByPriority[Key]=math.max(Bench.LastReadyByPriority[Key],Age);Bench.CompletedByPriority[Key]+=1
                            if Bench.Mode==0 then assert(P:ReleaseNavigation(U.Handle,U.Ticket)=='Ok') else assert(Bench.D.Release(U.Handle,U.Revision)=='Ok') end
                            U.Done=true
                        elseif State=='DeadlineExceeded' then
                            Bench.Expired+=1;U.Done=true;assert(Bench.D.Release(U.Handle,U.Revision)=='Ok')
                        else
                            assert(State=='Pending' or State=='Running' or State=='Queued' or State=='Planning' or State=='Waiting' or State=='Following',State)
                            Pending+=1
                        end
                    end
                    if Bench.Mode~=0 then assert(Bench.D.Step(Delta,128)=='Ok') end
                    table.insert(Bench.PendingSamples,Pending);table.insert(Bench.PolicyTimes,(os.clock()-Started)*1e6);Started=os.clock()
                end
                local Code=Bench.Move.Step(Delta,256);assert(Code=='Ok' or Code=='Deferred')
                Code=Bench.Move.Step(Delta,256);assert(Code=='Ok' or Code=='Deferred')
                if Bench.Active then table.insert(Bench.MoveTimes,(os.clock()-Started)*1e6) end
            end)
            if not Ok then Bench.Failures+=1;print('[AI:DemandBenchmarkFailure]',string.sub(tostring(Detail),1,512)) end
        end)
    )");
    Test.Tick(120);Require(Test.Errors==0&&Number(S.L,"Failures")==0,"[AI:DemandBenchmark] Warmup failure");
    lua_gc(S.L,LUA_GCCOLLECT,0);const auto ReadyPrivate=PrivateBytes();const auto ReadyLua=lua_gc(S.L,LUA_GCCOUNT,0);
    const auto ProduceStarted=Clock::now();
    Execute(S,R"(
        local P=Bench.P;local Now=P:GetDiagnostics().SimulationTime
        for I=1,Bench.Activities do local H=Bench.Handles[I];assert(P:Schedule(H,P:Get(H).Revision,0,Now+.1,'0000000000000001',false,false)=='Ok') end
        for I=1,Bench.Queries do
            local H=Bench.Handles[if Bench.Mode==2 then I else Bench.Bodies+I]
            local Record=P:Get(H);local Goal={X=if Bench.Mode==2 then Record.Position.X-2 else 12,Y=1.5,Z=Record.Position.Z}
            local U={Handle=H,Priority=(I-1)%4,Wall=os.clock(),Simulation=Now,Goal=Goal};Bench.Users[I]=U;Bench.Issued+=1
            if Bench.Mode==0 then
                local V=P:RequestNavigation(H,Goal);assert(V.Status=='Pending');U.Ticket=V.Ticket
            else
                for Change=1,Bench.Writes do
                    local V=Bench.D.Set(H,{X=Goal.X+(if Change==Bench.Writes then 0 else Change%2),Y=Goal.Y,Z=Goal.Z},
                        {Priority=U.Priority,MaximumWaitSeconds=Bench.Deadline})
                    assert(V.Phase=='Queued');U.Revision=V.Revision
                end
            end
        end
        Bench.Active=true;Bench.Move.ResetDiagnostics()
    )");
    const auto ProducerMilliseconds=std::chrono::duration<double,std::milli>(Clock::now()-ProduceStarted).count();
    lua_gc(S.L,LUA_GCCOLLECT,0);const auto DemandPrivate=PrivateBytes();const auto DemandLua=lua_gc(S.L,LUA_GCCOUNT,0);
    const auto Initial=Navigation(S);auto Previous=Initial;std::vector<double> Steps,Main,Worker,Queue,LuaHeap,ProcessPrivate;
    double MaximumMetadata=Initial["MetadataBytes"],MaximumPath=Initial["PathBytes"],MaximumRequests=Initial["Requests"];
    const auto CPU=ProcessCPU();const auto Wall=Clock::now();
    for(unsigned I=0;I<600;++I) {
        const auto Begin=Clock::now();Test.Tick();Steps.push_back(std::chrono::duration<double,std::micro>(Clock::now()-Begin).count());
        const auto N=Navigation(S);Main.push_back((N["MainNanoseconds"].get<double>()-Previous["MainNanoseconds"].get<double>())/1000);
        Worker.push_back((N["WorkerNanoseconds"].get<double>()-Previous["WorkerNanoseconds"].get<double>())/1000);Queue.push_back(N["OldestQueueSeconds"]);Previous=N;
        MaximumMetadata=std::max(MaximumMetadata,N["MetadataBytes"].get<double>());MaximumPath=std::max(MaximumPath,N["PathBytes"].get<double>());MaximumRequests=std::max(MaximumRequests,N["Requests"].get<double>());
        LuaHeap.push_back(lua_gc(S.L,LUA_GCCOUNT,0));ProcessPrivate.push_back(static_cast<double>(PrivateBytes()));
        std::this_thread::yield();
    }
    const auto WallSeconds=std::chrono::duration<double>(Clock::now()-Wall).count(),CPUSeconds=ProcessCPU()-CPU;
    Require(Test.Errors==0&&Number(S.L,"Failures")==0,"[AI:DemandBenchmark] Actual runtime callback failure");
    Execute(S,"Bench.Demand=Bench.D.GetDiagnostics();Bench.Movement=Bench.Move.GetDiagnostics();Bench.Outstanding=0;for _,U in Bench.Users do if not U.Done then Bench.Outstanding+=1 end end");
    const auto Pop=InspectPopulationBindings(S)[0];const auto Body=InspectPopulationEmbodiments(S)[0];
    Require(Pop.LiveRecords==Records&&Body.Physical==Bodies,"[AI:DemandBenchmark] Record/body conservation");
    Require(Number(S.L,"Ready")+Number(S.L,"Expired")+Number(S.L,"Outstanding")==Number(S.L,"Issued"),"[AI:DemandBenchmark] Demand conservation");
    Require(Mode==3||Number(S.L,"Outstanding")==0,"[AI:DemandBenchmark] Finite cohort retained uncompleted demand");
    Require(Deadline>0||Mode==3||Number(S.L,"Ready")==Queries,"[AI:DemandBenchmark] Finite route demand not delivered");
    Require(Mode!=3||Queries==0||Number(S.L,"Ready")>Queries,"[AI:DemandBenchmark] Continuous demand did not recur");
    Require(Number(S.L,"Events")==Activities*100,"[AI:DemandBenchmark] Activity throughput changed");
    Json Result={{"SchemaVersion",2},{"SummaryReads",SummaryReads},{"Records",Records},{"Activities",Activities},{"Characters",Bodies},{"Queries",Queries},{"Mode",Mode},{"Writes",Writes},{"MaximumPlanning",Planning},{"DeadlineSeconds",Deadline},{"Trial",Trial},
        {"WarmupTicks",120},{"SampleTicks",600},{"SimulationDeltaSeconds",.016666667},{"CompletedRoutes",Number(S.L,"Ready")},{"ExpiredRoutes",Number(S.L,"Expired")},{"Arrivals",Number(S.L,"Arrivals")},
        {"IssuedRoutes",Number(S.L,"Issued")},{"OutstandingRoutes",Number(S.L,"Outstanding")},{"CompletedByPriority",Array(S.L,"CompletedByPriority")},
        {"CompletedActivities",Number(S.L,"Events")},{"PartitionCompletions",Array(S.L,"Partitions")},{"PhysicalAtEnd",Body.Physical},{"CallbackFailures",Number(S.L,"Failures")},
        {"ProducerMilliseconds",ProducerMilliseconds},{"EngineStepMicroseconds",Distribution(Steps)},{"EngineStepSamplesMicroseconds",Steps},{"MainNavigationMicroseconds",Distribution(Main)},{"MainNavigationSamplesMicroseconds",Main},
        {"CompletedWorkerMicrosecondsPerTick",Distribution(Worker)},{"CompletedWorkerSamplesMicrosecondsPerTick",Worker},{"OldestNativePendingSeconds",Distribution(Queue)},{"OldestNativePendingSamplesSeconds",Queue},
        {"LuaPopulationMicroseconds",Distribution(Array(S.L,"PopTimes"))},{"LuaPopulationSamplesMicroseconds",Array(S.L,"PopTimes")},
        {"LuaPolicyMicroseconds",Distribution(Array(S.L,"PolicyTimes"))},{"LuaPolicySamplesMicroseconds",Array(S.L,"PolicyTimes")},{"LuaMovementMicroseconds",Distribution(Array(S.L,"MoveTimes"))},{"LuaMovementSamplesMicroseconds",Array(S.L,"MoveTimes")},
        {"DemandToReadyWallSeconds",Distribution(Array(S.L,"WallAges"))},{"DemandToReadyWallSamplesSeconds",Array(S.L,"WallAges")},{"DemandToReadySimulationSeconds",Distribution(Array(S.L,"SimAges"))},{"DemandToReadySimulationSamplesSeconds",Array(S.L,"SimAges")},
        {"NativeQueueSeconds",Distribution(Array(S.L,"NativeQueue"))},{"NativeQueueSamplesSeconds",Array(S.L,"NativeQueue")},{"NativeWorkerSeconds",Distribution(Array(S.L,"NativeWorker"))},{"NativeWorkerSamplesSeconds",Array(S.L,"NativeWorker")},
        {"NativeCompletionSeconds",Distribution(Array(S.L,"NativeCompletion"))},{"NativeCompletionSamplesSeconds",Array(S.L,"NativeCompletion")},
        {"FirstReadyByPriorityWallSeconds",Array(S.L,"FirstReadyByPriority")},{"LastReadyByPriorityWallSeconds",Array(S.L,"LastReadyByPriority")},{"UncompletedDemandPerTick",Array(S.L,"PendingSamples")},
        {"Demand",Table(S,"Demand",{"Entries","Planning","Sets","Coalesced","Unchanged","NativeAttempts","Submitted","DependencyRetries","Expired","FairAdmissions","MaximumPlanning","MaximumWaitSimulationSeconds","MaximumWaitWallSeconds","MaximumStepMicroseconds","Priority0","Priority1","Priority2","Priority3"})},
        {"Movement",Table(S,"Movement",{"Admissions","AcceptedDistance","MaximumServiceGapSeconds"})},{"Native",Navigation(S)},{"NativePopulationCapacityBytes",Pop.OwnedCapacityBytes},
        {"NativePopulationService",{{"MaximumLatenessSeconds",Pop.MaximumLateness},{"PendingActivitiesAtEnd",Pop.PendingActivities},{"ClaimedActivitiesAtEnd",Pop.ClaimedActivities},{"CompletedActivities",Pop.CompletedActivities}}},
        {"MaximumNativeMetadataBytes",MaximumMetadata},{"MaximumNativePathBytes",MaximumPath},{"MaximumNativeRequests",MaximumRequests},
        {"SampledLuaHeapKiB",Distribution(LuaHeap)},{"SampledLuaHeapSamplesKiB",LuaHeap},{"SampledProcessPrivateBytes",Distribution(ProcessPrivate)},{"SampledProcessPrivateSamplesBytes",ProcessPrivate},
        {"ObservedWindowWallSeconds",WallSeconds},{"ProcessCPUSeconds",CPUSeconds},{"Memory",{{"BasePrivateBytes",BasePrivate},{"RecordsPrivateBytes",RecordsPrivate},{"ReadyPrivateBytes",ReadyPrivate},{"DemandPrivateBytes",DemandPrivate},{"AfterSamplingPrivateBytes",PrivateBytes()},
            {"BaseLuaKiB",BaseLua},{"RecordsLuaKiB",RecordsLua},{"ReadyLuaKiB",ReadyLua},{"DemandLuaKiB",DemandLua},{"AfterSamplingLuaKiB",lua_gc(S.L,LUA_GCCOUNT,0)}}},
        {"Scope","Actual headless Engine/Server Luau;600 measured steps. Mode0 finite raw queries; Mode1 finite planning-only policy; Mode2 finite short physical following; Mode3 continuous planning-only policy. Ready latency includes upstream policy and producer time for earlier cohort members; it excludes physical travel. Producer work is separately timed outside Step. Native/memory observers are outside Step but inside total CPU/wall. Sampled memory peaks are observations, not allocator census."}};
    const auto Stop=Clock::now();Execute(S,"Bench.Connection:Disconnect();Bench.D.Close();Bench.P:Close();assert(Bench.P:GetNavigationDiagnostics().WorkerJobs==0)");
    Result["ShutdownNative"]=Navigation(S);Test.Stop();Result["ShutdownMilliseconds"]=std::chrono::duration<double,std::milli>(Clock::now()-Stop).count();
    lua_gc(S.L,LUA_GCCOLLECT,0);Result["Memory"]["AfterShutdownPrivateBytes"]=PrivateBytes();Result["Memory"]["AfterShutdownLuaKiB"]=lua_gc(S.L,LUA_GCCOUNT,0);
    Result["OwnersAfterShutdown"]=InspectPopulationBindings(*Owner).size();Require(InspectPopulationBindings(*Owner).empty()&&InspectPopulationNavigation(*Owner).empty(),"[AI:DemandBenchmark] Shutdown owner leak");
    std::cout<<"[AI:DemandBenchmark] "<<Result.dump()<<'\n';
}
}
int main(int Count,char **Args) {
    try {DisableErrorDialogs();Require(Count==10||Count==11,"Expected records activities bodies queries mode writes maximumplanning deadlineseconds trial [summaryreads 0|1]");gargantuan::BootstrapNativeRuntimeSchema();
        const auto Reads=Count==11?std::stoul(Args[10]):1;Require(Reads<=1,"Summary reads must be 0 or 1");
        Run(std::stoul(Args[1]),std::stoul(Args[2]),std::stoul(Args[3]),std::stoul(Args[4]),std::stoul(Args[5]),std::stoul(Args[6]),std::stoul(Args[7]),std::stod(Args[8]),std::stoul(Args[9]),Reads!=0);}
    catch(const std::exception &Error) {std::cerr<<"[AI:DemandBenchmark] "<<Error.what()<<'\n';return 1;}return 0;
}
