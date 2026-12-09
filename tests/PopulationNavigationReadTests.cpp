#include "PopulationDemandHarness.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/SimulationTimeline.hpp"

namespace {
using namespace AI2CTest;
void RequireDenied(ScriptEngine &S,const ScriptSecurityContext &Context) {
    ScriptSecurityScope Scope(Context);const std::string Code="Bench.P:InspectNavigationState(Bench.H)";
    std::size_t Size=0;auto *Bytes=luau_compile(Code.data(),Code.size(),&S.CompileOptions,&Size);
    Require(Bytes!=nullptr,"[AI:NavigationRead] Compile allocation");
    const auto Loaded=luau_load(S.L,"AI2D-denial",Bytes,Size,0);std::free(Bytes);
    const auto Result=Loaded==LUA_OK?CallGameplay(S.L,0,0):Loaded;
    Require(Result!=LUA_OK,"[AI:NavigationRead] Unauthorized read accepted");
    const auto *Detail=lua_tostring(S.L,-1);
    Require(Detail&&std::string_view(Detail).find("[AI:Authority]")!=std::string_view::npos,"[AI:NavigationRead] Wrong denial reason");lua_pop(S.L,1);
}
void Run() {
    Host Test;InstallDemand(Test.World);auto Owner=Test.Runtime.Script;auto &S=*Owner;
    Execute(S,R"(
        Bench={}
        local P=Population.new(4,4,2);Bench.P=P
        local Code,H=P:Create('0000000000000050','0000000000000001',{Position={X=-12,Y=1.5,Z=0}})
        assert(Code=='Ok');Bench.H=H
        local V=P:InspectNavigationState(H)
        assert(V.Status=='Ok' and V.State=='Abstract' and not V.Route and not V.Character and not V.PhysicalPosition)
        assert(V.World==P:Get(H).World and V.Individual==P:Get(H).Individual and V.Position.X==-12)
        assert(P:GetNavigationDiagnostics().WorkerJobs==0 and P:GetNavigationDiagnostics().Requests==0)
        assert(P:InspectNavigationState(H,'0000000000000000').Route.Status=='StaleTicket')
        assert(not pcall(function() P:InspectNavigationState(H,'1') end))
        assert(not pcall(function() P:InspectNavigationState(H,1) end))
        local Floor=Instance.new('Part');Floor.Anchored=true;Floor.Size=Vector3.new(100,1,100);Floor.CFrame=CFrame.new(0,-1,0);Floor.Parent=game.Workspace
        local Wall=Instance.new('Part');Wall.Anchored=true;Wall.Size=Vector3.new(2,8,16);Wall.CFrame=CFrame.new(0,3.5,0);Wall.Parent=game.Workspace;Bench.Wall=Wall
        local T=Instance.new('KinematicCharacter');T.Archivable=true;T.Parent=game.ReplicatedStorage.PopulationAssets
        local Root=Instance.new('Part');Root.Archivable=true;Root.Anchored=true;Root.CanCollide=false;Root.Size=Vector3.new(2,4,2);Root.Parent=T;T.RootPart=Root;Bench.T=T
        assert(P:RequestEmbodiment(H,P:Get(H).Revision,T,game.Workspace).Status=='Ok')
        assert(P:ConfigureNavigation(game.Workspace,{Origin={X=-32,Y=1.5,Z=-32},Width=65,Depth=65})=='Preparing')
        Bench.Check=function(Ticket)
            local A=P:InspectNavigationState(H,Ticket);local B=P:InspectNavigation(H,Ticket)
            assert(A.Status=='Ok' and not A.Character and not A.Revision and not A.Data)
            local R=A.Route;assert(R and not R.Points)
            for _,K in {'Handle','Ticket','Generation','Epoch','IntentRevision','CharacterId','Status','RouteStatus','WaitReason','Waypoint','Expanded'} do
                assert(R[K]==B[K],K..' summary differs from full inspection')
            end
            assert(not R.WorkerComplete or B.WorkerComplete,'Immutable worker completion regressed')
            assert(R.PointCount==#B.Points)
            local Point=B.Points[math.max(1,B.Waypoint)]
            assert((R.WaypointPoint==nil)==(Point==nil))
            if Point then assert(R.WaypointPoint.X==Point.X and R.WaypointPoint.Y==Point.Y and R.WaypointPoint.Z==Point.Z) end
            return A
        end
    )");
    RequireDenied(S,ScriptSecurityContext::ClientRuntime());
    auto Denied=ScriptSecurityContext::ServerRuntime();Denied.Capabilities={};RequireDenied(S,Denied);
    Wait(Test,"Bench.P:GetNavigationDiagnostics().GeometryStatus=='Ready' and Bench.P:InspectEmbodiment(Bench.H).State=='Embodied'");
    Execute(S,R"(
        local P,H=Bench.P,Bench.H
        local A=P:InspectNavigationState(H);local B=P:InspectEmbodiment(H)
        assert(A.CharacterId==B.CharacterId and A.Epoch==B.Epoch and A.IntentRevision==B.IntentRevision)
        assert(A.Radius==B.Character.CapsuleRadius and A.Height==B.Character.CapsuleHeight)
        assert(A.PhysicalPosition.X==B.PhysicalPosition.X)
        Bench.R=P:RequestNavigation(H,{X=12,Y=1.5,Z=0});assert(Bench.R.Status=='Pending')
        Bench.Check(Bench.R.Ticket)
    )");
    Wait(Test,"Bench.P:InspectNavigationState(Bench.H,Bench.R.Ticket).Route.Status=='Ready'");
    Execute(S,R"(
        local P,H=Bench.P,Bench.H;local V=Bench.Check(Bench.R.Ticket);assert(V.Route.PointCount>3)
        Bench.Historical=V;V.Position.X=999;V.Route.WaypointPoint.X=999
        assert(P:Get(H).Position.X==-12 and Bench.Check(Bench.R.Ticket).Route.WaypointPoint.X~=999)
        Bench.ReadProbe=function(Summary)
            local Started=os.clock()
            for I=1,1000 do
                if Summary then local V=P:InspectNavigationState(H,Bench.R.Ticket);assert(V.Route.Status=='Ready')
                else local A=P:Get(H);local B=P:InspectEmbodiment(H);local C=P:InspectNavigation(H,Bench.R.Ticket);assert(C.Status=='Ready') end
            end
            Bench.ProbeSeconds=os.clock()-Started
        end
    )");
    Json Timings=Json::array();
    for(bool Summary:{false,true}) {
        lua_gc(S.L,LUA_GCCOLLECT,0);lua_gc(S.L,LUA_GCSTOP,0);
        const auto Before=lua_gc(S.L,LUA_GCCOUNT,0);
        try {Execute(S,Summary?"Bench.ReadProbe(true)":"Bench.ReadProbe(false)");}
        catch(...) {lua_gc(S.L,LUA_GCRESTART,0);throw;}
        const auto After=lua_gc(S.L,LUA_GCCOUNT,0);lua_gc(S.L,LUA_GCRESTART,0);
        Timings.push_back({{"Summary",Summary},{"Calls",1000},{"ElapsedSeconds",Number(S.L,"ProbeSeconds")},
            {"HeapGrowthKiBWithGCStopped",After-Before},{"Scope","Observed VM heap growth, includes projection tables and one native test chunk; not allocator-exact bytes or total EngineStep."}});
    }
    Execute(S,R"(
        local P,H=Bench.P,Bench.H
        assert(P:ApplyNavigationWaypoint(H,Bench.R.Ticket,1,8,.1)=='Ok');Bench.Check(Bench.R.Ticket)
        local B=P:InspectEmbodiment(H);assert(P:SetMovementIntent(H,B.Epoch,{Kind='Direction',Vector={X=0,Y=0,Z=1},Speed=1})=='Ok')
        assert(Bench.Check(Bench.R.Ticket).Route.Status=='StaleIntent')
        assert(P:ReleaseNavigation(H,Bench.R.Ticket)=='Ok')
        assert(Bench.Check(Bench.R.Ticket).Route.Status=='StaleTicket')
        local B=P:InspectEmbodiment(H);assert(P:SetMovementIntent(H,B.Epoch,{Kind='Stop'})=='Ok')
        Bench.R=P:RequestNavigation(H,{X=12,Y=1.5,Z=0})
    )");
    Test.Tick();
    SimulationTimeline Hold;auto Wall=Test.SimulationClock;
    Test.Runtime.SetDevelopmentClock([&]{return Hold.Now(Wall);});Hold.SetHeld(SimulationTimeline::Hold::Gameplay,true,Wall);
    for(unsigned I=0;I<3;++I) {Wall+=std::chrono::seconds(1);Test.Runtime.Step();}
    Execute(S,R"(
        local P,H=Bench.P,Bench.H;local Before=P:GetDiagnostics().SimulationTime
        local Submitted=P:GetNavigationDiagnostics().Submitted
        for I=1,100 do local V=Bench.Check(Bench.R.Ticket);assert(V.Route.Status=='Running' and V.Route.WaitReason=='Paused') end
        assert(P:GetDiagnostics().SimulationTime==Before and P:GetNavigationDiagnostics().Submitted==Submitted)
    )");
    Hold.SetHeld(SimulationTimeline::Hold::Gameplay,false,Wall);Test.SimulationClock=Hold.Now(Wall);
    Test.Runtime.SetDevelopmentClock([&Test]{return Test.SimulationClock;});
    Wait(Test,"Bench.P:InspectNavigationState(Bench.H,Bench.R.Ticket).Route.Status=='Ready'");
    Execute(S,R"(
        Bench.Wall.CFrame=CFrame.new(30,3.5,0)
        assert(Bench.Check(Bench.R.Ticket).Route.Status=='GeometryChanged')
        local P,H=Bench.P,Bench.H;local B=P:InspectEmbodiment(H)
        B.Character:Destroy()
        assert(P:InspectNavigationState(H).CharacterId==nil,'Destroyed body remained a current association')
        assert(Bench.Historical.CharacterId~=nil,'Copied historical sample was rewritten')
    )");Test.Tick(40); // Existing embodiment residence cooldown; no new admission bypass.
    Execute(S,"assert(Bench.P:RequestEmbodiment(Bench.H,Bench.P:Get(Bench.H).Revision,Bench.T,game.Workspace).Status=='Ok')");
    Wait(Test,"Bench.P:InspectNavigationState(Bench.H).State=='Embodied'");
    Execute(S,R"(
        local Current=Bench.P:InspectNavigationState(Bench.H)
        assert(Current.Epoch~=Bench.Historical.Epoch and Current.CharacterId~=Bench.Historical.CharacterId)
        local Other=Population.new(1,1,1)
        assert(Other:InspectNavigationState(Bench.H).Status=='StaleHandle','Handle crossed population scope')
        assert(Other:GetNavigationDiagnostics().WorkerJobs==0);Other:Close()
    )");
    Execute(S,R"(
        local P,H=Bench.P,Bench.H
        local Old=P:InspectNavigationState(H)
        assert(P:Transfer(H,P:Get(H).Revision,1)=='Ok')
        assert(P:InspectNavigationState(H).OwnershipEpoch~=Old.OwnershipEpoch)
        assert(P:Remove(H,P:Get(H).Revision)=='Ok')
        local Code,New=P:Create('0000000000000050','0000000000000002',{Position={X=-12,Y=1.5,Z=0}})
        assert(Code=='Ok' and string.sub(New,18,25)==string.sub(H,18,25) and New~=H,'Actual record slot reuse missing')
        assert(P:InspectNavigationState(H,Bench.R.Ticket).Status=='StaleHandle')
        assert(P:InspectNavigationState(New).Individual~=Old.Individual)
        P:Close();assert(P:InspectNavigationState(New).Status=='Stopped')
    )");
    Test.Stop();RequireDenied(S,ScriptSecurityContext::ServerRuntime());
    Require(InspectPopulationBindings(*Owner).empty(),"[AI:NavigationRead] Owner leak");
    std::cout<<"[AI:NavigationRead] "<<Json({{"Passed",true},{"Control","CurrentCopiedReadsFullParityPauseAndRetirement"},{"ProjectionTimings",Timings},{"OwnersAfterShutdown",0}}).dump()<<'\n';
}
}
int main() {
    try {DisableErrorDialogs();gargantuan::BootstrapNativeRuntimeSchema();Run();}
    catch(const std::exception &Error) {std::cerr<<"[AI:NavigationRead] "<<Error.what()<<'\n';return 1;}return 0;
}
