#include "PopulationEmbodimentHarness.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include <ctime>
#include <thread>

namespace {
using namespace AI2ATest;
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
Json Diagnostics(ScriptEngine &S) {
    Execute(S,"Bench.Diagnostics=Bench.P:GetNavigationDiagnostics()");Json D;
    lua_getglobal(S.L,"Bench");lua_getfield(S.L,-1,"Diagnostics");
    for(const auto *K:{"Requests","Pending","Running","Draining","Ready","Submitted","Dispatched","Completed","WorkerCompletions",
        "Cancelled","Stale","Expanded","CaptureNodes","GridBytes","PathBytes","ScratchBytes","WorkerJobs","MainNanoseconds",
        "WorkerNanoseconds","PreparationNanoseconds","MetadataBytes","ActorDependencies","Invalidations","InvalidationNanoseconds","MaximumInvalidationNanoseconds",
        "MaximumMainNanoseconds","OldestQueueSeconds","MaximumQueueSeconds","MaximumCompletionSeconds"}) {
        lua_getfield(S.L,-1,K);D[K]=lua_tonumber(S.L,-1);lua_pop(S.L,1);
    }
    lua_pop(S.L,2);return D;
}
void Run(unsigned Records,unsigned Activities,unsigned Bodies,unsigned Queries,unsigned Mode,unsigned Side,unsigned Trial,unsigned GeometryChurn) {
    Require(Records>=Bodies+Queries&&Records<=100000&&Activities<=100&&Bodies<=500&&Queries<=100&&Mode<=3&&
        (Side==64||Side==128)&&(Mode==0||Queries<=Bodies)&&(Mode==0||Side==128)&&GeometryChurn<=1&&(!GeometryChurn||Mode==0),"[AI:NavigationBenchmark] Invalid parameters");
    Host Test;InstallModules(Test.World);auto Owner=Test.Runtime.Script;auto &S=*Owner;
    auto M=std::make_shared<ModuleScript>();M->SetName("PopulationNavigation");
    M->SetSource(ReadFile(std::filesystem::path(AI2A_SOURCE_ROOT)/"assets/runtime/PopulationNavigation.luau"));
    M->SetParent(Test.World->GetService("ReplicatedStorage")->FindFirstChild("PopulationAssets",false));
    Execute(S,"Bench={Handles={},Users={},CallbackFailures=0,Events=0,ObservedRoutes=0,Arrivals=0,NextUser=1,Tick=0,InvalidatedRoutes=0,UnavailableRequests=0,PopTimes={},RouteTimes={},MoveTimes={},QueueTimes={},WorkerTimes={},CompletionTimes={},PhysicalSamples={}}\n"
        "Bench.Records="+std::to_string(Records)+";Bench.Activities="+std::to_string(Activities)+";Bench.Bodies="+std::to_string(Bodies)+
        ";Bench.Queries="+std::to_string(Queries)+";Bench.Mode="+std::to_string(Mode)+";Bench.Side="+std::to_string(Side)+";Bench.GeometryChurn="+std::to_string(GeometryChurn)+R"(
        local Floor=Instance.new('Part');Floor.Name='NavigationFloor';Floor.Anchored=true;Floor.Size=Vector3.new(512,1,512);Floor.CFrame=CFrame.new(0,-1,0);Floor.Parent=game.Workspace
        local Wall=Instance.new('Part');Wall.Name='NavigationWall';Wall.Anchored=true;Wall.Size=Vector3.new(2,8,16);Wall.CFrame=CFrame.new(0,3.5,0);Wall.Parent=game.Workspace;Bench.Wall=Wall
        local T=Instance.new('KinematicCharacter');T.Name='ResidentTemplate';T.Archivable=true;T.Parent=game.ReplicatedStorage.PopulationAssets
        local Root=Instance.new('Part');Root.Name='Root';Root.Archivable=true;Root.Anchored=true;Root.CanCollide=false;Root.CanTouch=false;Root.Size=Vector3.new(2,4,2);Root.Parent=T;T.RootPart=Root;Bench.Template=T
    )");
    lua_gc(S.L,LUA_GCCOLLECT,0);const auto BasePrivate=PrivateBytes();const auto BaseLua=lua_gc(S.L,LUA_GCCOUNT,0);
    const auto Created=Clock::now();
    Execute(S,R"(
        local P=Population.new(Bench.Records,math.max(64,Bench.Activities),4);Bench.P=P
        for I=1,Bench.Records do
            local X=if I<=Bench.Bodies then -4-((I-1)%25)*4 else -12
            local Z=if I<=Bench.Bodies then math.floor((I-1)/25)*4 else 0
            local Code,H=P:Create('0000000000000047',string.format('%016x',I),{Position={X=X,Y=1.5,Z=Z},Partition=(I-1)%4,
                Fidelity=if I<=math.max(Bench.Bodies,Bench.Activities) then 'Full' else 'Dormant'})
            assert(Code=='Ok');if I<=math.max(Bench.Bodies+Bench.Queries,Bench.Activities) then Bench.Handles[I]=H end
            if I<=Bench.Activities then assert(P:Schedule(H,P:Get(H).Revision,0,I*.001,'0000000000000001',false,false)=='Ok') end
        end
        for I=1,Bench.Bodies do local H=Bench.Handles[I];assert(P:RequestEmbodiment(H,P:Get(H).Revision,Bench.Template,game.Workspace).Status=='Ok') end
        Bench.Locomotion=require('@game/ReplicatedStorage/PopulationAssets/PopulationLocomotion')(P,{Gravity=game.Workspace.Gravity})
        Bench.Navigation=require('@game/ReplicatedStorage/PopulationAssets/PopulationNavigation')(P,{Speed=8,ObstructionSeconds=2})
    )");
    const auto CreationMs=std::chrono::duration<double,std::milli>(Clock::now()-Created).count();
    lua_gc(S.L,LUA_GCCOLLECT,0);const auto RecordsPrivate=PrivateBytes();const auto RecordsLua=lua_gc(S.L,LUA_GCCOUNT,0);
    unsigned Preparation=0;
    for(;Preparation<4000;++Preparation) {Test.Tick();const auto D=InspectPopulationEmbodiments(S);if(!D.empty()&&D[0].Physical==Bodies&&D[0].Preparing==0)break;}
    Require(Preparation<4000,"[AI:NavigationBenchmark] Body preparation failed");
    Execute(S,R"(
        assert(Bench.P:ConfigureNavigation(game.Workspace,{Origin={X=-112,Y=1.5,Z=-64},Width=Bench.Side,Depth=Bench.Side,CellSize=2})=='Preparing')
    )");
    for(Preparation=0;Preparation<10000;++Preparation) {
        Test.Tick();std::this_thread::yield();Execute(S,"Bench.GeometryReady=if Bench.P:GetNavigationDiagnostics().GeometryStatus=='Ready' then 1 else 0");
        if(Number(S.L,"GeometryReady"))break;
    }
    Require(Preparation<10000,"[AI:NavigationBenchmark] Geometry preparation failed");
    lua_gc(S.L,LUA_GCCOLLECT,0);const auto ReadyPrivate=PrivateBytes();const auto ReadyLua=lua_gc(S.L,LUA_GCCOUNT,0);
    Execute(S,R"(
        local P=Bench.P
        for I=1,Bench.Queries do
            local H=Bench.Handles[if Bench.Mode==0 then Bench.Bodies+I else I]
            local R=P:Get(H);local Goal={X=if Bench.Mode==0 then 12 else -R.Position.X,Y=1.5,Z=R.Position.Z}
            Bench.Users[I]={Handle=H,Goal=Goal,Start=R.Position,Due=0,Waypoint=0}
        end
        Bench.Connection=game:GetService('RunService').PreSimulation:Connect(function(Delta)
            if Delta<=0 or Bench.CallbackFailures>0 then return end
            local Ok,Error=pcall(function()
                Bench.Tick+=1
                if Bench.GeometryChurn==1 and Bench.Tick%60==0 then Bench.Wall.CFrame=CFrame.new(0,3.5,if Bench.Tick%120==0 then 0 else 4) end
                local Now=P:GetDiagnostics().SimulationTime;local Started=os.clock()
                assert(P:Process(function(Batch)
                    for _,E in Batch do assert(P:Complete(E.Token,'Complete')=='Ok');Bench.Events+=1
                        assert(P:Schedule(E.Handle,P:Get(E.Handle).Revision,0,E.ServiceTime+.1,E.Payload,false,false)=='Ok') end
                end,128,1000000)=='Ok');table.insert(Bench.PopTimes,(os.clock()-Started)*1e6)
                Started=os.clock();local Attempts=0
                for _=1,Bench.Queries do
                    local I=Bench.NextUser;Bench.NextUser=I%Bench.Queries+1
                    local U=Bench.Users[I];local H=U.Handle
                    if Bench.Mode==0 then
                        if U.Ticket then
                            local V=P:InspectNavigation(H,U.Ticket)
                            if V.Status~='Pending' and V.Status~='Running' then
                                if V.Status=='GeometryChanged' and Bench.GeometryChurn==1 then Bench.InvalidatedRoutes+=1
                                else
                                    assert(V.Status=='Ready' or V.Status=='Partial',V.Status);Bench.ObservedRoutes+=1
                                    table.insert(Bench.QueueTimes,V.QueueSeconds);table.insert(Bench.WorkerTimes,V.WorkerSeconds);table.insert(Bench.CompletionTimes,V.CompletionSeconds)
                                end
                                assert(P:ReleaseNavigation(H,U.Ticket)=='Ok');U.Ticket=nil;U.Due=Now+1
                            end
                        elseif Now>=U.Due and Attempts<8 and P:GetNavigationDiagnostics().GeometryStatus=='Ready' then
                            Attempts+=1;local V=P:RequestNavigation(H,U.Goal)
                            if V.Status=='Pending' then U.Ticket=V.Ticket else assert(V.Status=='Capacity' or V.Status=='Unavailable');Bench.UnavailableRequests+=1;U.Due=Now+.25 end
                        end
                    elseif Bench.Mode==3 then
                        if U.Ticket then
                            local V=Bench.Navigation.Inspect(H)
                            if V.Status=='Arrived' or V.Status=='PartialEnd' or V.Status=='Obstructed' then
                                if V.Status=='Arrived' then Bench.Arrivals+=1 end
                                Bench.ObservedRoutes+=1;assert(Bench.Navigation.Release(H)=='Ok');U.Ticket=nil;U.Due=Now+.25
                                U.Goal=if U.Goal.X>0 then U.Start else {X=-U.Start.X,Y=1.5,Z=U.Start.Z}
                            else assert(V.Status=='Pending' or V.Status=='Running' or V.Status=='Ready' or V.Status=='Partial' or V.Status=='Following',V.Status) end
                        elseif Now>=U.Due and Attempts<8 then
                            Attempts+=1;local V=Bench.Navigation.Request(H,U.Goal)
                            if V.Status=='Pending' then U.Ticket=V.Ticket else assert(V.Status=='Capacity');U.Due=Now+.25 end
                        end
                    else
                        local Body=P:InspectEmbodiment(H);local Pos=Body.Character.Position
                        if not U.Path then
                            U.Path=if Bench.Mode==1 or math.abs(U.Start.Z)>10 then {U.Goal} else {
                                {X=Pos.X,Y=1.5,Z=-12},{X=U.Goal.X,Y=1.5,Z=-12},U.Goal}
                            U.Waypoint=1
                            assert(P:SetMovementIntent(H,Body.Epoch,{Kind='Destination',Vector=U.Path[1],Speed=8,ArrivalRadius=.1})=='Ok')
                        end
                        local Point=U.Path[U.Waypoint]
                        local Distance=(Vector3.new(Point.X,0,Point.Z)-Vector3.new(Pos.X,0,Pos.Z)).Magnitude
                        if Distance<=.105 then
                            if U.Waypoint==#U.Path then Bench.Arrivals+=1;U.Goal=if U.Goal.X>0 then U.Start else {X=-U.Start.X,Y=1.5,Z=U.Start.Z};U.Path=nil
                            else U.Waypoint+=1;assert(P:SetMovementIntent(H,Body.Epoch,{Kind='Destination',Vector=U.Path[U.Waypoint],Speed=8,ArrivalRadius=.1})=='Ok') end
                        end
                    end
                end
                if Bench.Mode==3 then assert(Bench.Navigation.Step(Delta,128)=='Ok') end
                table.insert(Bench.RouteTimes,(os.clock()-Started)*1e6);Started=os.clock()
                assert(Bench.Locomotion.Step(Delta,256)=='Ok');assert(Bench.Locomotion.Step(Delta,256)=='Ok')
                table.insert(Bench.MoveTimes,(os.clock()-Started)*1e6)
            end)
            if not Ok then Bench.CallbackFailures+=1;Bench.LastError=string.sub(tostring(Error),1,512);print('[AI:NavigationBenchmarkFailure]',Bench.LastError) end
        end)
    )");
    Test.Tick(120);Require(Number(S.L,"CallbackFailures")==0,"[AI:NavigationBenchmark] Warmup callback failure");
    Execute(S,"Bench.Events=0;Bench.Arrivals=0;Bench.ObservedRoutes=0;Bench.PopTimes={};Bench.RouteTimes={};Bench.MoveTimes={};Bench.QueueTimes={};Bench.WorkerTimes={};Bench.CompletionTimes={};Bench.Locomotion.ResetDiagnostics()");
    lua_gc(S.L,LUA_GCCOLLECT,0);const auto Before=Diagnostics(S);const auto CPU=ProcessCPU();const auto Wall=Clock::now();
    std::vector<double> Steps,Native,Workers,Queues;auto Previous=Before;
    for(unsigned I=0;I<600;++I) {
        const auto Start=Clock::now();Test.Tick();Steps.push_back(std::chrono::duration<double,std::micro>(Clock::now()-Start).count());
        const auto D=Diagnostics(S);Native.push_back((D["MainNanoseconds"].get<double>()-Previous["MainNanoseconds"].get<double>())/1000);
        Workers.push_back((D["WorkerNanoseconds"].get<double>()-Previous["WorkerNanoseconds"].get<double>())/1000);Queues.push_back(D["OldestQueueSeconds"]);
        Previous=D;std::this_thread::yield();
    }
    const auto WallSeconds=std::chrono::duration<double>(Clock::now()-Wall).count(),CPUSeconds=ProcessCPU()-CPU;
    Require(Test.Errors==0&&Number(S.L,"CallbackFailures")==0,"[AI:NavigationBenchmark] Callback/runtime errors");
    Execute(S,"Bench.Admissions=Bench.Locomotion.GetDiagnostics().Admissions;Bench.Distance=Bench.Locomotion.GetDiagnostics().AcceptedDistance;Bench.Gap=Bench.Locomotion.GetDiagnostics().MaximumServiceGapSeconds");
    const auto Population=InspectPopulationBindings(S)[0];const auto BodiesState=InspectPopulationEmbodiments(S)[0];
    Json R={{"SchemaVersion",1},{"Records",Records},{"Activities",Activities},{"Characters",Bodies},{"Queries",Queries},{"Mode",Mode},{"GridSide",Side},{"Trial",Trial},{"GeometryChurn",GeometryChurn},
        {"WarmupTicks",120},{"SampleTicks",600},{"SimulationDeltaSeconds",.016666667},{"EngineStepMicroseconds",Distribution(Steps)},{"EngineStepSamplesMicroseconds",Steps},
        {"MainNavigationMicroseconds",Distribution(Native)},{"MainNavigationSamplesMicroseconds",Native},{"CompletedWorkerMicrosecondsPerTick",Distribution(Workers)},
        {"CompletedWorkerSamplesMicrosecondsPerTick",Workers},
        {"LuaPopulationMicroseconds",Distribution(Array(S.L,"PopTimes"))},{"LuaRoutePolicyMicroseconds",Distribution(Array(S.L,"RouteTimes"))},{"LuaMovementMicroseconds",Distribution(Array(S.L,"MoveTimes"))},
        {"LuaPopulationSamplesMicroseconds",Array(S.L,"PopTimes")},{"LuaRoutePolicySamplesMicroseconds",Array(S.L,"RouteTimes")},{"LuaMovementSamplesMicroseconds",Array(S.L,"MoveTimes")},
        {"PendingQueueAgeSeconds",Distribution(Queues)},{"DeliveredQueueSeconds",Distribution(Array(S.L,"QueueTimes"))},{"DeliveredWorkerSeconds",Distribution(Array(S.L,"WorkerTimes"))},
        {"PendingQueueAgeSamplesSeconds",Queues},{"DeliveredQueueSamplesSeconds",Array(S.L,"QueueTimes")},{"DeliveredWorkerSamplesSeconds",Array(S.L,"WorkerTimes")},
        {"DeliveredCompletionSamplesSeconds",Array(S.L,"CompletionTimes")},
        {"DeliveredCompletionSeconds",Distribution(Array(S.L,"CompletionTimes"))},{"Diagnostics",Diagnostics(S)},{"CompletedActivities",Number(S.L,"Events")},
        {"ObservedRoutes",Number(S.L,"ObservedRoutes")},{"Arrivals",Number(S.L,"Arrivals")},{"MovementAdmissions",Number(S.L,"Admissions")},{"AcceptedDistance",Number(S.L,"Distance")},
        {"InvalidatedRoutes",Number(S.L,"InvalidatedRoutes")},{"UnavailableRequests",Number(S.L,"UnavailableRequests")},
        {"MaximumMovementGapSeconds",Number(S.L,"Gap")},{"PhysicalAtEnd",BodiesState.Physical},{"NativePopulationCapacityBytes",Population.OwnedCapacityBytes},
        {"CallbackFailures",Number(S.L,"CallbackFailures")},{"ObservedWindowWallSeconds",WallSeconds},{"ProcessCPUSeconds",CPUSeconds},{"CreationMilliseconds",CreationMs},
        {"Memory",{{"BasePrivateBytes",BasePrivate},{"WithRecordsPrivateBytes",RecordsPrivate},{"WithReadyGeometryPrivateBytes",ReadyPrivate},{"AfterSamplingPrivateBytes",PrivateBytes()},
            {"BaseLuaKiB",BaseLua},{"WithRecordsLuaKiB",RecordsLua},{"WithReadyGeometryLuaKiB",ReadyLua},{"AfterSamplingLuaKiB",lua_gc(S.L,LUA_GCCOUNT,0)}}},
        {"Scope","Actual headless Engine/Server Luau, two bounded JobSystem workers, resident flat boxes; no GPU/physical transport; query Mode0 uses separate abstract individuals"},
        {"RecordStageScope","Native records plus pending promotion metadata and game driver; bodies, geometry and worker startup are in the later ready phase"},
        {"ObserverScope","Native diagnostic/Lua table observer runs after EngineStep and is included in total wall/CPU window, not Step samples; worker intervals are elapsed, process CPU includes workers"}};
    Require(Activities==0||R["CompletedActivities"]==10000,"[AI:NavigationBenchmark] Activity throughput changed");
    Require(BodiesState.Physical==Bodies&&Population.LiveRecords==Records,"[AI:NavigationBenchmark] Population/body conservation");
    Require(!Queries||Mode!=0||Number(S.L,"ObservedRoutes")>0,"[AI:NavigationBenchmark] Queries made no progress");
    const auto ShutdownStarted=Clock::now();Execute(S,"Bench.Connection:Disconnect();Bench.P:Close();assert(Bench.P:GetNavigationDiagnostics().WorkerJobs==0)");
    R["ShutdownDiagnostics"]=Diagnostics(S);Test.Stop();R["ShutdownMilliseconds"]=std::chrono::duration<double,std::milli>(Clock::now()-ShutdownStarted).count();
    lua_gc(S.L,LUA_GCCOLLECT,0);R["Memory"]["AfterShutdownPrivateBytes"]=PrivateBytes();R["Memory"]["AfterShutdownLuaKiB"]=lua_gc(S.L,LUA_GCCOUNT,0);
    R["PopulationOwnersAfterShutdown"]=InspectPopulationBindings(*Owner).size();R["EmbodimentOwnersAfterShutdown"]=InspectPopulationEmbodiments(*Owner).size();
    Require(R["PopulationOwnersAfterShutdown"]==0&&R["EmbodimentOwnersAfterShutdown"]==0,"[AI:NavigationBenchmark] Owner leak");
    std::cout<<"[AI:NavigationBenchmark] "<<R.dump()<<'\n';
}
}
int main(int Count,char **Args) {
    try {DisableErrorDialogs();Require(Count==8||Count==9,"Expected records activities bodies queries mode gridside trial [geometrychurn]");gargantuan::BootstrapNativeRuntimeSchema();
        Run(std::stoul(Args[1]),std::stoul(Args[2]),std::stoul(Args[3]),std::stoul(Args[4]),std::stoul(Args[5]),std::stoul(Args[6]),std::stoul(Args[7]),Count==9?std::stoul(Args[8]):0);}
    catch(const std::exception &Error){std::cerr<<"[AI:NavigationBenchmark] "<<Error.what()<<'\n';return 1;}return 0;
}
