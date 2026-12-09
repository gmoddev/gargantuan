#include "PopulationEmbodimentHarness.hpp"
#include "gargantuan/population/NavigationGrid.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/SimulationTimeline.hpp"
#include <thread>

namespace {
using namespace AI2ATest;
using namespace gargantuan::population;
void InstallNavigation(const std::shared_ptr<DataModel> &World) {
    InstallModules(World);auto M=std::make_shared<ModuleScript>();M->SetName("PopulationNavigation");
    M->SetSource(ReadFile(std::filesystem::path(AI2A_SOURCE_ROOT)/"assets/runtime/PopulationNavigation.luau"));
    M->SetParent(World->GetService("ReplicatedStorage")->FindFirstChild("PopulationAssets",false));
}
bool Evaluate(Host &Test,const std::string &Expression) {
    Execute(*Test.Runtime.Script,"Bench.Condition=("+Expression+")");
    lua_getglobal(Test.Runtime.Script->L,"Bench");lua_getfield(Test.Runtime.Script->L,-1,"Condition");
    const auto Result=lua_toboolean(Test.Runtime.Script->L,-1)!=0;lua_pop(Test.Runtime.Script->L,2);return Result;
}
void Wait(Host &Test,const std::string &Expression,unsigned Maximum=10000) {
    for(unsigned I=0;I<Maximum;++I) {if(Evaluate(Test,Expression)) return;Test.Tick();std::this_thread::yield();}
    throw std::runtime_error("[AI:NavigationTest] Timed out: "+Expression);
}
void GridControls() {
    NavigationConfiguration C;C.Origin={-16,1.5,-16};C.Width=C.Depth=33;
    std::atomic_bool Cancelled{false};
    std::vector<NavigationBox> Boxes={{{-50,-1.5,-50},{50,-.5,50}},{{-1,-.5,-8},{1,7.5,8}}};
    const auto Built=BuildNavigationGrid(C,1,Boxes,Cancelled);Require(Built.Status==NavigationStatus::Ready,"[AI:NavigationTest] Grid build");
    const auto Path=FindNavigationPath(*Built.Grid,{-12,1.5,0},{12,1.5,0},4096,Cancelled);
    Require(Path.Status==NavigationStatus::Ready&&Path.Points.size()>3,"[AI:NavigationTest] Obstacle route missing");
    bool Detour=false;for(auto P:Path.Points) Detour|=std::abs(P.z)>=10;
    Require(Detour,"[AI:NavigationTest] Route crossed wall");
    Require(FindNavigationPath(*Built.Grid,{-12,1.5,0},{0,1.5,0},4096,Cancelled).Status==NavigationStatus::GoalBlocked,"[AI:NavigationTest] Blocked goal");
    Require(FindNavigationPath(*Built.Grid,{-12,1.5,0},{200,1.5,0},4096,Cancelled).Status==NavigationStatus::OutOfBounds,"[AI:NavigationTest] Endpoint projected");
    Require(FindNavigationPath(*Built.Grid,{-12,1.5,0},{12,1.5,0},1,Cancelled).Status==NavigationStatus::Partial,"[AI:NavigationTest] Budget partial");
    Boxes[1]={{-1,-.5,-50},{1,7.5,50}};const auto Split=BuildNavigationGrid(C,2,Boxes,Cancelled);
    Require(FindNavigationPath(*Split.Grid,{-12,1.5,0},{12,1.5,0},4096,Cancelled).Status==NavigationStatus::Unreachable,"[AI:NavigationTest] Unreachable");
    Cancelled=true;Require(FindNavigationPath(*Built.Grid,{-12,1.5,0},{12,1.5,0},4096,Cancelled).Status==NavigationStatus::Cancelled,"[AI:NavigationTest] Cancelled worker");
    std::cout<<"[AI:NavigationTest] "<<Json({{"Control","ImmutableGridBoundsAndOutcomes"},{"Passed",true},{"Expanded",Path.Expanded},{"Waypoints",Path.Points.size()}}).dump()<<'\n';
}
void RuntimeControls() {
    Host Test;InstallNavigation(Test.World);auto Owner=Test.Runtime.Script;auto &Script=*Owner;
    Execute(Script,R"(
        Bench={Handles={},Callbacks=0,Completed=0,ActivitiesWhilePending=0,Counts={0,0,0,0}}
        local Floor=Instance.new('Part');Floor.Name='NavigationFloor';Floor.Anchored=true;Floor.Size=Vector3.new(100,1,100);Floor.CFrame=CFrame.new(0,-1,0);Floor.Parent=game.Workspace
        local Wall=Instance.new('Part');Wall.Name='NavigationWall';Wall.Anchored=true;Wall.Size=Vector3.new(2,8,16);Wall.CFrame=CFrame.new(0,3.5,0);Wall.Parent=game.Workspace;Bench.Wall=Wall
        local T=Instance.new('KinematicCharacter');T.Name='ResidentCharacter';T.Archivable=true;T.Parent=game.ReplicatedStorage.PopulationAssets
        local Root=Instance.new('Part');Root.Name='Root';Root.Archivable=true;Root.Anchored=true;Root.CanCollide=false;Root.Size=Vector3.new(2,4,2);Root.Parent=T;T.RootPart=Root;Bench.Template=T
        local P=Population.new(1001,64,4);Bench.P=P
        for I=1,1001 do
            local S,H=P:Create('0000000000000047',string.format('%016x',I),{Position={X=-12,Y=1.5,Z=0},Partition=(I-1)%4,Fidelity=if I<=48 then 'Full' else 'Dormant'})
            assert(S=='Ok');if I<=128 then Bench.Handles[I]=H end
            if I<=48 then assert(P:Schedule(H,P:Get(H).Revision,0,.01,'0000000000000001',I%2==0,false)=='Ok') end
        end
        local H=Bench.Handles[1];assert(P:SetData(H,P:Get(H).Revision,'route-owner-1')=='Ok')
        assert(P:RequestEmbodiment(H,P:Get(H).Revision,T,game.Workspace).Status=='Ok')
        assert(P:ConfigureNavigation(game.Workspace,{Origin={X=-16,Y=1.5,Z=-16},Width=33,Depth=33})=='Preparing')
        Bench.Locomotion=require('@game/ReplicatedStorage/PopulationAssets/PopulationLocomotion')(P,{Gravity=game.Workspace.Gravity})
        Bench.Navigation=require('@game/ReplicatedStorage/PopulationAssets/PopulationNavigation')(P,{Speed=8})
    )");
    Wait(Test,"Bench.P:GetNavigationDiagnostics().GeometryStatus=='Ready' and Bench.P:InspectEmbodiment(Bench.Handles[1]).State=='Embodied'");
    Execute(Script,R"(
        local P=Bench.P;Bench.Epoch=P:InspectEmbodiment(Bench.Handles[1]).Epoch
        Bench.Generation=P:GetNavigationDiagnostics().Generation
        Bench.Route=Bench.Navigation.Request(Bench.Handles[1],{X=12,Y=1.5,Z=0});assert(Bench.Route.Status=='Pending')
        Bench.Connection=game:GetService('RunService').PreSimulation:Connect(function(Delta)
            if Delta<=0 or Bench.Callbacks>0 then return end
            local Ok,Detail=pcall(function()
                assert(P:Process(function(Batch)
                    for _,E in Batch do
                        if P:GetNavigationDiagnostics().Pending+P:GetNavigationDiagnostics().Running>0 then Bench.ActivitiesWhilePending+=1 end
                        assert(P:Complete(E.Token,'Complete')=='Ok');Bench.Completed+=1;Bench.Counts[E.Partition+1]+=1
                    end
                end,64,1000000)=='Ok')
                assert(Bench.Navigation.Step(Delta,32)=='Ok')
                local S=Bench.Locomotion.Step(Delta,256);assert(S=='Ok' or S=='Deferred')
            end)
            if not Ok then Bench.Callbacks+=1;print('[AI:NavigationFailure]',Detail) end
        end)
    )");
    Wait(Test,"Bench.Navigation.Inspect(Bench.Handles[1]).Status=='Arrived'",2500);
    Execute(Script,R"(
        local P=Bench.P;local H=Bench.Handles[1];local V=P:InspectEmbodiment(H)
        assert(V.Character.Position.X>11.8 and math.abs(V.Character.Position.Z)<.2)
        assert(P:GetData(H)=='route-owner-1' and P:Get(H).Individual=='0000000000000001')
        assert(P:GetNavigationDiagnostics().Generation==Bench.Generation,'Character motion invalidated static geometry')
        assert(Bench.Completed==48 and Bench.ActivitiesWhilePending>0 and Bench.Callbacks==0)
        for _,N in Bench.Counts do assert(N==12) end
        Bench.Connection:Disconnect()
        -- Same body, newer intent: stale completion cannot retarget it.
        Bench.Old=P:RequestNavigation(H,{X=-12,Y=1.5,Z=0})
        assert(Bench.Old.Status=='Pending')
    )");
    Test.Tick();
    // Let immutable work publish without another Engine turn/Main adoption.
    bool Published=false;
    for(unsigned I=0;I<10000&&!Published;++I) {
        Published=Evaluate(Test,"Bench.P:InspectNavigation(Bench.Handles[1],Bench.Old.Ticket).WorkerComplete");
        std::this_thread::yield();
    }
    Require(Published,"[AI:NavigationTest] Worker did not publish before delayed-adoption control");
    {
        SimulationTimeline Hold;auto Wall=Test.SimulationClock;
        Test.Runtime.SetDevelopmentClock([&]{return Hold.Now(Wall);});
        Hold.SetHeld(SimulationTimeline::Hold::Gameplay,true,Wall);
        for(unsigned I=0;I<4;++I) {Wall+=std::chrono::seconds(1);Test.Runtime.Step();}
        Execute(Script,"local V=Bench.P:InspectNavigation(Bench.Handles[1],Bench.Old.Ticket);assert(V.Status=='Running' and V.WorkerComplete,'Paused Main adopted a completed route')");
        Hold.SetHeld(SimulationTimeline::Hold::Gameplay,false,Wall);
        Test.SimulationClock=Hold.Now(Wall);
        Test.Runtime.SetDevelopmentClock([&Test]{return Test.SimulationClock;});
    }
    Execute(Script,R"(
        local P=Bench.P;local H=Bench.Handles[1];local V=P:InspectEmbodiment(H)
        assert(P:SetMovementIntent(H,V.Epoch,{Kind='Direction',Vector={X=0,Y=0,Z=1},Speed=1})=='Ok')
        assert(P:InspectNavigation(H,Bench.Old.Ticket).Status=='StaleIntent')
    )");
    Test.Tick(20);
    Execute(Script,R"(
        local P=Bench.P;local H=Bench.Handles[1]
        assert(P:ApplyNavigationWaypoint(H,Bench.Old.Ticket,1,8,.1)=='StaleIntent')
        assert(P:InspectEmbodiment(H).Intent.Kind=='Direction')
        Bench.New=P:RequestNavigation(H,{X=-12,Y=1.5,Z=0});assert(Bench.New.Status=='Pending')
        assert(P:InspectNavigation(H,Bench.Old.Ticket).Status=='StaleTicket')
        Bench.Wall.CFrame=CFrame.new(0,3.5,4)
        assert(P:InspectNavigation(H,Bench.New.Ticket).Status=='GeometryChanged')
    )");
    Wait(Test,"Bench.P:GetNavigationDiagnostics().GeometryStatus=='Ready'");
    Execute(Script,R"(
        local P=Bench.P;local H=Bench.Handles[3]
        Bench.Benign=P:RequestNavigation(H,{X=12,Y=1.5,Z=0});assert(Bench.Benign.Status=='Pending')
        assert(P:SetData(H,P:Get(H).Revision,'updated-during-query')=='Ok')
    )");
    Wait(Test,"Bench.P:InspectNavigation(Bench.Handles[3],Bench.Benign.Ticket).Status=='Ready'");
    Execute(Script,R"(
        local P=Bench.P;local H=Bench.Handles[3]
        Bench.Moved=P:RequestNavigation(H,{X=12,Y=1.5,Z=0});assert(Bench.Moved.Status=='Pending')
        assert(P:Update(H,P:Get(H).Revision,{Position={X=-10,Y=1.5,Z=0}})=='Ok')
    )");
    Wait(Test,"Bench.P:InspectNavigation(Bench.Handles[3],Bench.Moved.Ticket).Status=='StartChanged'");
    Execute(Script,R"(
        local P=Bench.P;local H=Bench.Handles[3];assert(P:Update(H,P:Get(H).Revision,{Position={X=-12,Y=1.5,Z=0}})=='Ok')
        local Box=Instance.new('Part');Box.Name='UnavailableCollider';Box.Anchored=true;Box.Size=Vector3.new(0,8,4);Box.CFrame=CFrame.new(12,3.5,0);Box.Parent=game.Workspace;Bench.Bad=Box
    )");
    Wait(Test,"Bench.P:GetNavigationDiagnostics().GeometryStatus=='UnsupportedGeometry'");
    Execute(Script,"Bench.BeforeCapture=Bench.P:GetNavigationDiagnostics().CaptureNodes");Test.Tick(30);
    Execute(Script,"assert(Bench.P:GetNavigationDiagnostics().CaptureNodes==Bench.BeforeCapture);Bench.Bad.Size=Vector3.new(4,8,4)");
    Wait(Test,"Bench.P:GetNavigationDiagnostics().GeometryStatus=='Ready'");
    Execute(Script,"Bench.Blocked=Bench.P:RequestNavigation(Bench.Handles[3],{X=12,Y=1.5,Z=0});assert(Bench.Blocked.Status=='Pending')");
    Wait(Test,"Bench.P:InspectNavigation(Bench.Handles[3],Bench.Blocked.Ticket).Status=='GoalBlocked'");
    Execute(Script,"Bench.Bad:Destroy()");
    Wait(Test,"Bench.P:GetNavigationDiagnostics().GeometryStatus=='Ready'");
    Execute(Script,R"(
        local P=Bench.P;local H=Bench.Handles[3]
        local R=P:RequestNavigation(H,{X=12,Y=1.5,Z=0});assert(R.Status=='Pending')
        assert(P:Transfer(H,P:Get(H).Revision,1)=='Ok')
        assert(P:InspectNavigation(H,R.Ticket).Status=='OwnershipChanged')
        local Body=P:InspectEmbodiment(Bench.Handles[1]);Body.Character.CapsuleRadius=.75
        assert(P:RequestNavigation(Bench.Handles[1],{X=-12,Y=1.5,Z=0}).Status=='ProfileMismatch')
        Body.Character.CapsuleRadius=1
        local Box=Instance.new('Part');Box.Name='StaticToActor';Box.Anchored=true;Box.Size=Vector3.new(2,2,2);Box.CFrame=CFrame.new(30,2,30);Box.Parent=game.Workspace;Bench.ReparentBox=Box
    )");
    Wait(Test,"Bench.P:GetNavigationDiagnostics().GeometryStatus=='Ready'");
    Execute(Script,R"(
        local P=Bench.P;local Before=P:GetNavigationDiagnostics().Generation
        Bench.ReparentBox.Parent=P:InspectEmbodiment(Bench.Handles[1]).Character
        assert(P:GetNavigationDiagnostics().Generation~=Before,'Static collider removal was ignored after actor reparent')
    )");
    Wait(Test,"Bench.P:GetNavigationDiagnostics().GeometryStatus=='Ready'");
    Execute(Script,"Bench.ReparentBox.Parent=game.Workspace;Bench.ReparentBox:Destroy()");
    Wait(Test,"Bench.P:GetNavigationDiagnostics().GeometryStatus=='Ready'");
    Execute(Script,R"(
        local P=Bench.P;local H=Bench.Handles[1]
        local R=P:RequestNavigation(H,{X=-12,Y=1.5,Z=0});assert(R.Status=='Pending');Bench.Paused=R
        Bench.BeforeDemotionGeneration=P:GetNavigationDiagnostics().Generation
        local V=P:InspectEmbodiment(H);assert(P:RequestAbstraction(H,V.Epoch).Status=='Ok')
        assert(P:InspectNavigation(H,R.Ticket).Status=='StaleEmbodiment')
    )");
    Test.Tick(30);
    Execute(Script,"assert(Bench.P:GetNavigationDiagnostics().Generation==Bench.BeforeDemotionGeneration);assert(Bench.P:GetNavigationDiagnostics().ActorDependencies==0)");
    Execute(Script,R"(
        local P=Bench.P;local H=Bench.Handles[2]
        Bench.Paused=P:RequestNavigation(H,{X=12,Y=1.5,Z=0});assert(Bench.Paused.Status=='Pending')
        Bench.Before=P:GetNavigationDiagnostics().Dispatched
    )");
    SimulationTimeline Timeline;auto Wall=Test.SimulationClock;Test.Runtime.SetDevelopmentClock([&]{return Timeline.Now(Wall);});
    Timeline.SetHeld(SimulationTimeline::Hold::Gameplay,true,Wall);
    for(unsigned I=0;I<12;++I) {Wall+=std::chrono::seconds(1);Test.Runtime.Step();}
    Execute(Script,"assert(Bench.P:GetNavigationDiagnostics().Dispatched==Bench.Before);assert(Bench.P:InspectNavigation(Bench.Handles[2],Bench.Paused.Ticket).Status=='Pending')");
    Timeline.SetHeld(SimulationTimeline::Hold::Gameplay,false,Wall);
    for(unsigned I=0;I<100;++I) {Wall+=std::chrono::nanoseconds(16666667);Test.Runtime.Step();std::this_thread::yield();}
    Execute(Script,R"(
        local P=Bench.P;assert(P:InspectNavigation(Bench.Handles[2],Bench.Paused.Ticket).Status=='Ready')
        local Old=Bench.Handles[2];assert(P:Remove(Old,P:Get(Old).Revision)=='Ok')
        assert(P:InspectNavigation(Old,Bench.Paused.Ticket).Status=='StaleTicket')
        local Code,Replacement=P:Create('0000000000000047','0000000000009999',{Position={X=-12,Y=1.5,Z=0}})
        assert(Code=='Ok' and Replacement~=Old and string.sub(Replacement,18,25)==string.sub(Old,18,25))
        assert(P:RequestNavigation(Old,{X=12,Y=1.5,Z=0}).Status=='StaleHandle')
        -- A finite128-slot burst has explicit backpressure; cancel/release drains.
        Bench.Accepted=0
        for I=3,128 do local R=P:RequestNavigation(Bench.Handles[I],{X=12,Y=1.5,Z=0})
            if R.Status=='Pending' then Bench.Accepted+=1;P:CancelNavigation(Bench.Handles[I],R.Ticket);P:ReleaseNavigation(Bench.Handles[I],R.Ticket)
            else assert(R.Status=='Capacity') end
        end
        assert(Bench.Accepted>100);assert(P:GetNavigationDiagnostics().Requests<=128)
        assert(P:RequestNavigation(Bench.Handles[128],{X=12,Y=1.5,Z=0}).Status=='Capacity')
    )");
    for(unsigned I=0;I<100;++I) {Wall+=std::chrono::nanoseconds(16666667);Test.Runtime.Step();std::this_thread::yield();}
    Require(Test.Errors==0&&Number(Script.L,"Callbacks")==0,"[AI:NavigationTest] Runtime callback errors");
    Execute(Script,"assert(Bench.P:GetNavigationDiagnostics().Draining==0);Bench.P:Close();assert(Bench.P:GetNavigationDiagnostics().WorkerJobs==0)");
    Test.Stop();Require(InspectPopulationBindings(*Owner).empty()&&InspectPopulationEmbodiments(*Owner).empty(),"[AI:NavigationTest] Owner survived shutdown");
    std::cout<<"[AI:NavigationTest] "<<Json({{"Control","ActualEngineRoutingLifecycleAndPressure"},{"Passed",true},{"Records",1001},{"Activities",48},{"DelayedWorkerPublicationBeforeIntentReplacement",Published},{"PausedCompletedResultNotAdopted",true},{"OwnerCountAfterShutdown",0}}).dump()<<'\n';
}
void FourOwnerControls() {
    Host Test;InstallNavigation(Test.World);auto Owner=Test.Runtime.Script;auto &S=*Owner;
    Execute(S,R"(
        Bench={Owners={},Handles={},Tickets={},Callbacks=0}
        local Floor=Instance.new('Part');Floor.Anchored=true;Floor.Size=Vector3.new(100,1,100);Floor.CFrame=CFrame.new(0,-1,0);Floor.Parent=game.Workspace
        local Wall=Instance.new('Part');Wall.Anchored=true;Wall.Size=Vector3.new(2,8,512);Wall.CFrame=CFrame.new(0,3.5,0);Wall.Parent=game.Workspace
        for I=1,4 do
            local P=Population.new(1,4,1);Bench.Owners[I]=P
            local Code,H=P:Create(string.format('%016x',0x47+I),string.format('%016x',I),{Position={X=-12,Y=1.5,Z=0}})
            assert(Code=='Ok');Bench.Handles[I]=H
            assert(P:ConfigureNavigation(game.Workspace,{Origin={X=-64,Y=1.5,Z=-64},Width=128,Depth=128})=='Preparing')
        end
    )");
    Wait(Test,"(function() for _,P in Bench.Owners do if P:GetNavigationDiagnostics().GeometryStatus~='Ready' then return false end end return true end)()");
    Execute(S,R"(
        for I,P in Bench.Owners do local R=P:RequestNavigation(Bench.Handles[I],{X=12,Y=1.5,Z=0},16384)
            assert(R.Status=='Pending');Bench.Tickets[I]=R.Ticket end
        assert(Bench.Owners[2]:InspectNavigation(Bench.Handles[1],Bench.Tickets[1]).Status=='StaleTicket')
    )");
    Test.Tick(2);
    Execute(S,"Bench.JobsAtClose=Bench.Owners[1]:GetNavigationDiagnostics().WorkerJobs;assert(Bench.JobsAtClose<=4);Bench.Owners[1]:Close()");
    Wait(Test,"(function() for I=2,4 do if Bench.Owners[I]:InspectNavigation(Bench.Handles[I],Bench.Tickets[I]).Status~='Unreachable' then return false end end return true end)()");
    Execute(S,"for I=2,4 do assert(Bench.Owners[I]:RequestNavigation(Bench.Handles[1],{X=12,Y=1.5,Z=0}).Status=='StaleHandle');Bench.Owners[I]:Close() end");
    const auto Jobs=Number(S.L,"JobsAtClose");Test.Stop();Require(InspectPopulationBindings(*Owner).empty(),"[AI:NavigationTest] Shared executor owner leak");
    std::cout<<"[AI:NavigationTest] "<<Json({{"Control","FourOwnerFairnessScopeAndDrain"},{"Passed",true},{"SharedJobCap",4},{"ObservedJobsAtClose",Jobs},{"OwnersAfterShutdown",0}}).dump()<<'\n';
}
}
int main() {
    try {DisableErrorDialogs();gargantuan::BootstrapNativeRuntimeSchema();GridControls();RuntimeControls();FourOwnerControls();}
    catch(const std::exception &Error) {std::cerr<<"[AI:NavigationTest] "<<Error.what()<<'\n';return 1;}return 0;
}
