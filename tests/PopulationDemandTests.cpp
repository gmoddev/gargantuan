#include "PopulationDemandHarness.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/SimulationTimeline.hpp"

namespace {
using namespace AI2CTest;
void Run() {
    Host Test;InstallDemand(Test.World);auto Owner=Test.Runtime.Script;auto &S=*Owner;
    Execute(S,R"(
        Bench={H={},Completed=0,Failures=0,Partitions={0,0,0,0}}
        local Floor=Instance.new('Part');Floor.Anchored=true;Floor.Size=Vector3.new(128,1,128);Floor.CFrame=CFrame.new(0,-1,0);Floor.Parent=game.Workspace
        local Wall=Instance.new('Part');Wall.Anchored=true;Wall.Size=Vector3.new(2,8,16);Wall.CFrame=CFrame.new(0,3.5,0);Wall.Parent=game.Workspace;Bench.Wall=Wall
        local P=Population.new(1001,64,4);Bench.P=P
        for I=1,1001 do
            local Code,H=P:Create('0000000000000048',string.format('%016x',I),{Position={X=-12,Y=1.5,Z=0},Partition=(I-1)%4})
            assert(Code=='Ok');if I<=128 then Bench.H[I]=H end
            if I<=48 then assert(P:Schedule(H,P:Get(H).Revision,0,.01,'0000000000000001',false,false)=='Ok') end
        end
        assert(P:ConfigureNavigation(game.Workspace,{Origin={X=-32,Y=1.5,Z=-32},Width=65,Depth=65})=='Preparing')
        Bench.Factory=require('@game/ReplicatedStorage/PopulationAssets/PopulationNavigationDemand')
        Bench.D=Bench.Factory(P,{PlanningOnly=true,MaximumPlanning=1,MaximumSubmissions=1})
        Bench.New=function() Bench.D.Close();Bench.D=Bench.Factory(P,{PlanningOnly=true,MaximumPlanning=1,MaximumSubmissions=1}) end
        Bench.Goal={X=12,Y=1.5,Z=0}
        Bench.Connection=game:GetService('RunService').PreSimulation:Connect(function(Delta)
            local Ok,Detail=pcall(function()
                if Delta>0 then
                    assert(P:Process(function(Batch)
                        for _,E in Batch do assert(P:Complete(E.Token,'Complete')=='Ok');Bench.Completed+=1;Bench.Partitions[E.Partition+1]+=1 end
                    end,64,1000000)=='Ok')
                end
                local Status=Bench.D.Step(Delta,128);assert(Status=='Ok' or Status=='Paused')
            end)
            if not Ok then Bench.Failures+=1;print('[AI:DemandFailure]',string.sub(tostring(Detail),1,512)) end
        end)
    )");
    Wait(Test,"Bench.P:GetNavigationDiagnostics().GeometryStatus=='Ready'");
    Execute(S,R"(
        local D=Bench.D
        assert(D.Set(Bench.H[2],Bench.Goal,{Priority=0}).Phase=='Queued')
        D.Set(Bench.H[3],Bench.Goal,{Priority=3,MaximumWaitSeconds=2})
        D.Set(Bench.H[4],Bench.Goal,{Priority=3,MaximumWaitSeconds=1})
    )");
    Test.Tick();
    Execute(S,"assert(Bench.D.Inspect(Bench.H[4]).Ticket and not Bench.D.Inspect(Bench.H[3]).Ticket and not Bench.D.Inspect(Bench.H[2]).Ticket,'Priority/deadline admission order')");
    Wait(Test,"Bench.D.Inspect(Bench.H[2]).Phase=='Ready'");
    Execute(S,R"(
        local Before=Bench.P:GetNavigationDiagnostics().Submitted
        for I=1,1000 do Bench.D.Set(Bench.H[5],{X=if I%2==0 then 14 else 12,Y=1.5,Z=0}) end
        assert(Bench.P:GetNavigationDiagnostics().Submitted==Before,'Set dispatched work before bounded Step')
        assert(Bench.D.GetDiagnostics().Entries==4 and Bench.D.GetDiagnostics().Coalesced==999)
        local V=Bench.D.Inspect(Bench.H[5]);assert(V.Goal.X==14)
        assert(Bench.D.Cancel(Bench.H[5],'0000000000000001')=='StaleDemand')
        assert(not pcall(function() Bench.D.Set(Bench.H[5],{X=0/0,Y=1.5,Z=0}) end))
        assert(Bench.D.Inspect(Bench.H[5]).Revision==V.Revision,'Rejected input changed demand')
    )");
    Wait(Test,"Bench.D.Inspect(Bench.H[5]).Phase=='Ready'");
    Execute(S,R"(
        Bench.BeforeFair=Bench.D.GetDiagnostics().Submitted
        Bench.D.Set(Bench.H[6],Bench.Goal,{Priority=0})
        for I=7,15 do Bench.D.Set(Bench.H[I],Bench.Goal,{Priority=3}) end
    )");
    Wait(Test,"Bench.D.Inspect(Bench.H[6]).Ticket~=nil");
    Execute(S,"assert(Bench.D.GetDiagnostics().Submitted-Bench.BeforeFair<=4,'Oldest demand starved behind priority');Bench.New()");
    Test.Tick(8);
    Execute(S,"Bench.D.Set(Bench.H[20],Bench.Goal,{MaximumWaitSeconds=.001})");Test.Tick();
    Execute(S,"assert(Bench.D.Inspect(Bench.H[20]).Phase=='DeadlineExceeded' and not Bench.D.Inspect(Bench.H[20]).Ticket);Bench.D.Set(Bench.H[21],Bench.Goal,{MaximumWaitSeconds=.03})");
    Test.Tick();
    Execute(S,"assert(Bench.D.Inspect(Bench.H[21]).Phase=='Planning');Bench.BeforePaused=Bench.D.GetDiagnostics().NativeAttempts;Bench.Deadline=Bench.D.Inspect(Bench.H[21]).Deadline");
    SimulationTimeline Hold;auto Wall=Test.SimulationClock;Test.Runtime.SetDevelopmentClock([&]{return Hold.Now(Wall);});
    Hold.SetHeld(SimulationTimeline::Hold::Gameplay,true,Wall);
    for(unsigned I=0;I<8;++I) {Wall+=std::chrono::seconds(1);Test.Runtime.Step();}
    Execute(S,"assert(Bench.D.GetDiagnostics().NativeAttempts==Bench.BeforePaused);assert(Bench.D.Inspect(Bench.H[21]).WaitReason=='Paused');assert(Bench.D.Inspect(Bench.H[21]).Deadline==Bench.Deadline)");
    Hold.SetHeld(SimulationTimeline::Hold::Gameplay,false,Wall);Test.SimulationClock=Hold.Now(Wall);
    Test.Runtime.SetDevelopmentClock([&Test]{return Test.SimulationClock;});
    Test.Tick(4);
    Execute(S,R"(
        assert(Bench.D.Inspect(Bench.H[21]).Phase=='Ready' or Bench.D.Inspect(Bench.H[21]).Phase=='DeadlineExceeded')
        local H=Bench.H[22];local B=Bench.P:InspectEmbodiment(H)
        assert(Bench.P:SetMovementIntent(H,B.Epoch,{Kind='Stop'})=='Ok')
        Bench.D.Set(H,Bench.Goal)
    )");
    Test.Tick();
    Execute(S,R"(
        local H=Bench.H[22];local B=Bench.P:InspectEmbodiment(H)
        assert(Bench.P:SetMovementIntent(H,B.Epoch,{Kind='Direction',Vector={X=0,Y=0,Z=1},Speed=1})=='Ok')
    )");
    Test.Tick(8);
    Execute(S,"assert(Bench.D.Inspect(Bench.H[22]).Phase=='Superseded');assert(Bench.P:InspectEmbodiment(Bench.H[22]).Intent.Kind=='Direction');Bench.D.Set(Bench.H[23],{X=0,Y=1.5,Z=0})");
    Wait(Test,"Bench.D.Inspect(Bench.H[23]).WaitReason=='DependencyChange'");
    Execute(S,"Bench.BeforeRetry=Bench.D.GetDiagnostics().NativeAttempts;assert(Bench.P:SetData(Bench.H[23],Bench.P:Get(Bench.H[23]).Revision,'benign-revision')=='Ok')");
    Test.Tick(60);
    Execute(S,"assert(Bench.D.GetDiagnostics().NativeAttempts==Bench.BeforeRetry,'Unchanged dependency retried');Bench.Wall.CFrame=CFrame.new(30,3.5,0)");
    Wait(Test,"Bench.D.Inspect(Bench.H[23]).Phase=='Ready'");
    Execute(S,"assert(Bench.D.GetDiagnostics().NativeAttempts==Bench.BeforeRetry+1);assert(Bench.D.GetDiagnostics().DependencyRetries==1);Bench.New()");
    Test.Tick(8);
    Execute(S,R"(
        assert(Bench.P:GetNavigationDiagnostics().Requests==0)
        Bench.Raw={}
        for I=1,128 do local V=Bench.P:RequestNavigation(Bench.H[I],Bench.Goal);assert(V.Status=='Pending');Bench.Raw[I]=V.Ticket end
        Bench.D.Set(Bench.H[1],Bench.Goal)
    )");
    Test.Tick(10);
    Execute(S,R"(
        assert(Bench.D.Inspect(Bench.H[1]).WaitReason=='NativeCapacity' and Bench.D.GetDiagnostics().NativeAttempts==0)
        for I=1,128 do assert(Bench.P:ReleaseNavigation(Bench.H[I],Bench.Raw[I])=='Ok') end
    )");
    Wait(Test,"Bench.D.Inspect(Bench.H[1]).Phase=='Ready'");
    Execute(S,R"(
        assert(Bench.D.GetDiagnostics().NativeAttempts==1)
        local H=Bench.H[30];Bench.D.Set(H,Bench.Goal)
        assert(Bench.P:Remove(H,Bench.P:Get(H).Revision)=='Ok')
        local Code,Replacement=Bench.P:Create('0000000000000048','0000000000009999',{Position={X=-12,Y=1.5,Z=0}})
        assert(Code=='Ok' and Replacement~=H and string.sub(Replacement,18,25)==string.sub(H,18,25))
        Bench.D.Set(Bench.H[31],Bench.Goal);assert(Bench.P:Transfer(Bench.H[31],Bench.P:Get(Bench.H[31]).Revision,1)=='Ok')
    )");
    Test.Tick(4);
    Execute(S,R"(
        assert(Bench.D.Inspect(Bench.H[30]).Phase=='StaleHandle')
        assert(Bench.D.Inspect(Bench.H[31]).Phase=='OwnershipChanged')
        local H=Bench.H[32];local B=Bench.P:InspectEmbodiment(H)
        assert(Bench.P:SetMovementIntent(H,B.Epoch,{Kind='Stop'})=='Ok')
        Bench.D.Set(H,Bench.Goal)
        B=Bench.P:InspectEmbodiment(H)
        assert(Bench.P:SetMovementIntent(H,B.Epoch,{Kind='Direction',Vector={X=0,Y=0,Z=1},Speed=2})=='Ok')
        -- No native ticket exists yet: the policy queue must not reclaim this intent.
        assert(not Bench.D.Inspect(H).Ticket)
        local Masked=Bench.H[33];B=Bench.P:InspectEmbodiment(Masked)
        assert(Bench.P:SetMovementIntent(Masked,B.Epoch,{Kind='Stop'})=='Ok')
        Bench.D.Set(Masked,Bench.Goal)
    )");
    Test.Tick();
    Execute(S,R"(
        assert(Bench.D.Inspect(Bench.H[32]).Phase=='Superseded')
        assert(Bench.P:InspectEmbodiment(Bench.H[32]).Intent.Kind=='Direction')
        local H=Bench.H[33];local B=Bench.P:InspectEmbodiment(H)
        assert(Bench.P:SetMovementIntent(H,B.Epoch,{Kind='Direction',Vector={X=0,Y=0,Z=1},Speed=2})=='Ok')
        Bench.Wall.CFrame=CFrame.new(32,3.5,0)
    )");
    Test.Tick(8);
    Execute(S,R"(
        assert(Bench.D.Inspect(Bench.H[33]).Phase=='Superseded','Geometry error masked a newer intent')
        assert(Bench.P:InspectEmbodiment(Bench.H[33]).Intent.Kind=='Direction')
        Bench.D.Set(Bench.H[34],Bench.Goal)
    )");
    // The previous wall edit can still be rebuilding geometry or requeuing H[1].
    // Observe admission before invalidating this request, regardless of worker timing.
    Wait(Test,"Bench.D.Inspect(Bench.H[34]).Ticket~=nil");
    Execute(S,"Bench.Wall.CFrame=CFrame.new(34,3.5,0)");
    Wait(Test,"Bench.D.Inspect(Bench.H[34]).Phase=='Ready'");
    Execute(S,"Bench.New()");Test.Tick(8);
    Execute(S,R"(
        assert(Bench.P:GetNavigationDiagnostics().Requests==0)
        Bench.Wrap={}
        for I=40,41 do local R=Bench.P:RequestNavigation(Bench.H[I],Bench.Goal);assert(R.Status=='Pending');Bench.Wrap[I]=R.Ticket end
    )");
    Test.Tick();
    bool Published=false;
    for(unsigned I=0;I<10000&&!Published;++I) {
        Published=Evaluate(Test,"Bench.P:InspectNavigation(Bench.H[40],Bench.Wrap[40]).WorkerComplete and Bench.P:InspectNavigation(Bench.H[41],Bench.Wrap[41]).WorkerComplete");
        std::this_thread::yield();
    }
    Require(Published,"[AI:DemandTest] Completion sweep worker publication");
    Execute(S,"local R=Bench.P:RequestNavigation(Bench.H[42],Bench.Goal);assert(R.Status=='Pending');Bench.Wrap[42]=R.Ticket;Bench.BeforeSweep=Bench.P:GetNavigationDiagnostics().Dispatched");
    Test.Tick();
    Execute(S,R"(
        for I=40,41 do assert(Bench.P:InspectNavigation(Bench.H[I],Bench.Wrap[I]).Status=='Ready','Appended request deferred older completed work') end
        assert(Bench.P:GetNavigationDiagnostics().Dispatched-Bench.BeforeSweep<=2)
        for I=40,42 do assert(Bench.P:ReleaseNavigation(Bench.H[I],Bench.Wrap[I])=='Ok') end
    )");
    Test.Tick(4);
    Execute(S,R"(
        assert(Bench.Completed==48);for _,N in Bench.Partitions do assert(N==12) end
        assert(Bench.Failures==0 and Bench.D.GetDiagnostics().MaximumPlanning<=1)
        Bench.Connection:Disconnect();Bench.D.Close();assert(Bench.D.GetDiagnostics().Entries==0)
        Bench.P:Close();assert(Bench.P:GetNavigationDiagnostics().WorkerJobs==0)
    )");
    Require(Test.Errors==0&&Number(S.L,"Failures")==0,"[AI:DemandTest] Callback errors");
    auto RetainedExecutor=InspectPopulationNavigationExecutor(*Owner).lock();
    Require(RetainedExecutor&&RetainedExecutor->GetWorkerCount()==2,"[AI:DemandTest] Actual lazy worker pool did not start");
    Test.Stop();
    Require(RetainedExecutor->GetWorkerCount()==0,"[AI:DemandTest] Worker threads survived binding teardown with retained VM/owner");
    Require(InspectPopulationBindings(*Owner).empty()&&InspectPopulationNavigation(*Owner).empty(),"[AI:DemandTest] Owner leak");
    std::cout<<"[AI:DemandTest] "<<Json({{"Passed",true},{"Control","PriorityDeadlineCoalescingDependencyCapacityPauseAndRetirement"},
        {"Records",1001},{"TargetChangesWithoutStep",1000},{"AppendedRequestCompletionSweep",Published},{"WorkerThreadsBeforeTeardown",2},{"WorkerThreadsWithRetainedOwnerAfterTeardown",RetainedExecutor->GetWorkerCount()},{"OwnersAfterShutdown",0},{"Activities",48},{"PartitionCompletions",{12,12,12,12}}}).dump()<<'\n';
}
}
int main() {
    try {DisableErrorDialogs();gargantuan::BootstrapNativeRuntimeSchema();Run();}
    catch(const std::exception &Error) {std::cerr<<"[AI:DemandTest] "<<Error.what()<<'\n';return 1;}return 0;
}
