#include "PopulationEmbodimentHarness.hpp"
#include "PopulationEmbodimentDimensionTests.hpp"
#include "PopulationEmbodimentReentryTests.hpp"
#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/SimulationTimeline.hpp"

namespace {
using namespace AI2ATest;
void CheckIntegratedSettlement() {
	const auto SampleRoot = std::filesystem::path(AI2A_SOURCE_ROOT) / "samples" / "PopulationEmbodiment";
	DiskFilesystem SourceFilesystem(SampleRoot); auto SourceProject = Project::fromExisting(&SourceFilesystem);
	auto World = SourceProject.DeserializeGame(); Require(World != nullptr, "[AI:EmbodimentTest] Authored load failed");
	World->InitializeLoadedProjectRevision();
	const auto SavedRoot = std::filesystem::path(AI2A_SOURCE_ROOT) / ".validation" /
		("AI2ASavedSettlement-" + std::to_string(Clock::now().time_since_epoch().count()));
	std::filesystem::create_directories(SavedRoot); DiskFilesystem SavedFilesystem(SavedRoot);
	auto SavedProject = Project::forDestination(&SavedFilesystem, InstanceSerialization::InstanceFormat::Json);
	SavedProject.PersistGameAtomically(SavedProject.CaptureGame(World, World->GetAuthoritativeRevision()));
	World->Destroy(); auto ReopenedProject = Project::fromExisting(&SavedFilesystem); World = ReopenedProject.DeserializeGame();
	Require(World != nullptr, "[AI:EmbodimentTest] Authored disk reopen failed");
	World->InitializeLoadedProjectRevision();
	World->GetService("Workspace")->FindFirstChild("PopulationEmbodiment", false)->Destroy();
	Host Test(World); auto ScriptOwner = Test.Runtime.Script; auto &Script = *ScriptOwner;
	Execute(Script, R"(
		Bench={Handles={},Events=0,PartitionCounts={0,0,0,0}}
		local Assets=game.ReplicatedStorage.PopulationAssets
		assert(Assets.ResidentCharacter.RootPart == Assets.ResidentCharacter.ResidentBody)
		assert(Assets.ResidentCharacter.Parent == Assets and Assets.Parent == game.ReplicatedStorage)
		Bench.Template=Assets.ResidentCharacter
		Bench.P=Population.new(1000,128,4)
		local P=Bench.P
		local Revision=P:GetDiagnostics().ZoneRevision
		assert(P:PutZone('0000000000000001','Box',{X=0,Y=0,Z=0},{X=20,Y=8,Z=20},Revision)=='Ok')
		assert(P:PutZone('0000000000000002','Sphere',{X=0,Y=0,Z=0},{X=10,Y=10,Z=10},P:GetDiagnostics().ZoneRevision)=='Ok')
		for Index=1,1000 do
			local Status,Handle=P:Create('0000000000000047',string.format('%016x',Index),{
				Partition=(Index-1)%4,Position={X=((Index-1)%16)*6,Y=1.5,Z=math.floor((Index-1)/16)*6},
				Fidelity=if Index<=48 then 'Full' else 'Dormant'})
			assert(Status=='Ok')
			if Index<=48 then
				Bench.Handles[Index]=Handle
				assert(P:SetData(Handle,P:Get(Handle).Revision,'v1:person:'..Index)=='Ok')
				assert(P:Schedule(Handle,P:Get(Handle).Revision,0,.01,'0000000000000001',false,false)=='Ok')
			end
		end
		Bench.Locomotion=require('@game/ReplicatedStorage/PopulationAssets/PopulationLocomotion')(P,{Gravity=game.Workspace.Gravity})
		Bench.Policy=require('@game/ReplicatedStorage/PopulationAssets/PopulationEmbodimentPolicy')(P,function() return Bench.Template,game.Workspace end,
			{PromoteDistance=20,DemoteDistance=40,MaximumRequests=4,PageLimit=16})
		Bench.Connection=game:GetService('RunService').PreSimulation:Connect(function(Delta)
			if Delta<=0 then return end
			assert(P:Process(function(Batch)
				for _,Event in Batch do
					assert(P:Complete(Event.Token,'Complete')=='Ok')
					Bench.Events+=1;Bench.PartitionCounts[Event.Partition+1]+=1
				end
			end,128,1000000)=='Ok')
			assert(Bench.Locomotion.Step(Delta,256)=='Ok')
		end)
		local Handle=Bench.Handles[1]
		local Pending=P:RequestEmbodiment(Handle,P:Get(Handle).Revision,Bench.Template,game.Workspace)
		assert(Pending.Status=='Ok' and Pending.State=='Preparing' and Pending.Character==nil)
		assert(P:RequestEmbodiment(Handle,P:Get(Handle).Revision,Bench.Template,game.Workspace).Status=='Busy')
		assert(P:CancelEmbodiment(Handle,Pending.Epoch).Status=='Ok')
	)");
	Test.Tick(40);
	Execute(Script, R"(
		local P=Bench.P
		assert(Bench.Events==48 and P:GetDiagnostics().PendingActivities==0)
		for _,Count in Bench.PartitionCounts do assert(Count==12) end
		assert(P:InspectEmbodiment(Bench.Handles[1]).Character==nil)
		for Index=1,8 do
			local Handle=Bench.Handles[Index]
			assert(P:RequestEmbodiment(Handle,P:Get(Handle).Revision,Bench.Template,game.Workspace).Status=='Ok')
		end
	)");
	Test.Tick(60);
	Execute(Script, R"(
		local P=Bench.P
		local Seen={}
		for Index=1,8 do
			local View=P:InspectEmbodiment(Bench.Handles[Index])
			assert(View.State=='Embodied' and View.Character and not Seen[View.CharacterId]);Seen[View.CharacterId]=true
			assert(P:GetData(View.Handle)=='v1:person:'..Index)
		end
		local Handle=Bench.Handles[1];local View=P:InspectEmbodiment(Handle)
		Bench.FirstEpoch=View.Epoch;Bench.FirstId=View.CharacterId;Bench.FirstCharacter=View.Character
		View.Character:SetAttribute('ProjectedGameState',P:GetData(Handle))
		assert(P:InspectEmbodiment(Bench.Handles[2]).Character:GetAttribute('ProjectedGameState')==nil)
		assert(Bench.Template:GetAttribute('ProjectedGameState')==nil,'Shared definition acquired mutable individual state')
		assert(P:Update(Handle,P:Get(Handle).Revision,{Position={X=900,Y=10,Z=0}})=='PhysicalAuthority')
		assert(P:SetMovementIntent(Handle,View.Epoch,{Kind='Direction',Vector={X=1,Y=0,Z=0},Speed=2,ArrivalRadius=.1})=='Ok')
		assert(Bench.Locomotion.StepAbstract(Handle,.05)=='PhysicalOwner')
		local Scheduled,Activity=P:Schedule(Handle,P:Get(Handle).Revision,1,P:GetDiagnostics().SimulationTime+100,'0000000000000003',false,true)
		assert(Scheduled=='Ok');Bench.RetainedActivity=Activity
		assert(P:Transfer(Handle,P:Get(Handle).Revision,1)=='Ok')
		Bench.StartX=View.Character.Position.X
		local Blocked=P:InspectEmbodiment(Bench.Handles[3])
		local Wall=Instance.new('Part');Wall.Name='MovementWall';Wall.Anchored=true;Wall.Size=Vector3.new(1,8,5)
		Wall.CFrame=CFrame.new(Blocked.Character.Position.X+2,1.5,Blocked.Character.Position.Z);Wall.Parent=game.Workspace
		assert(P:SetMovementIntent(Blocked.Handle,Blocked.Epoch,{Kind='Destination',Vector={X=Blocked.Character.Position.X+5,Y=1.5,Z=0},Speed=4,ArrivalRadius=.1})=='Ok')
		local Arriving=P:InspectEmbodiment(Bench.Handles[4])
		assert(P:SetMovementIntent(Arriving.Handle,Arriving.Epoch,{Kind='Destination',Vector={X=Arriving.Character.Position.X+.5,Y=1.5,Z=0},Speed=2,ArrivalRadius=.1})=='Ok')
	)");
	Test.Tick(40);
	Execute(Script, R"(
		local P=Bench.P;local Handle=Bench.Handles[1];local View=P:InspectEmbodiment(Handle)
		assert(View.Character.Position.X>Bench.StartX+.1)
		local Progress=Bench.Locomotion.InspectProgress(Handle)
		assert(Progress and Progress.Accepted.Magnitude>0 and Progress.RouteProven==false)
		assert(Bench.Locomotion.InspectProgress(Bench.Handles[3]).Status=='Obstructed')
		assert(Bench.Locomotion.InspectProgress(Bench.Handles[4]).Status=='Arrived')
		Bench.PhysicalX=View.Character.Position.X
		assert(P:SetEmbodimentPinned(Handle,View.Epoch,true)=='Ok')
		assert(P:RequestAbstraction(Handle,View.Epoch).Status=='Pinned')
		assert(P:SetEmbodimentPinned(Handle,View.Epoch,false)=='Ok')
		assert(P:SetData(Handle,P:Get(Handle).Revision,View.Character:GetAttribute('ProjectedGameState'))=='Ok')
		assert(P:RequestAbstraction(Handle,View.Epoch).Status=='Ok')
	)");
	Test.Tick(40);
	Execute(Script, R"(
		local P=Bench.P;local Handle=Bench.Handles[1];local View=P:InspectEmbodiment(Handle)
		assert(View.State=='Abstract' and View.Character==nil)
		assert(math.abs(P:Get(Handle).Position.X-Bench.PhysicalX)<.2)
		assert(P:GetData(Handle)=='v1:person:1' and P:Get(Handle).Partition==1 and #P:Get(Handle).Zones==2)
		local LogicalX=P:Get(Handle).Position.X
		assert(Bench.Locomotion.StepAbstract(Handle,.05)=='Ok')
		assert(P:Get(Handle).Position.X>LogicalX)
		assert(P:RequestEmbodiment(Handle,P:Get(Handle).Revision,Bench.Template,game.Workspace).Status=='Ok')
	)");
	Test.Tick(40);
	Execute(Script, R"(
		local P=Bench.P;local Handle=Bench.Handles[1];local View=P:InspectEmbodiment(Handle)
		assert(View.State=='Embodied' and View.Epoch~=Bench.FirstEpoch and View.CharacterId~=Bench.FirstId)
		assert(P:SetMovementIntent(Handle,Bench.FirstEpoch,{Kind='Stop'})=='StaleEpoch')
		assert(P:RequestAbstraction(Handle,Bench.FirstEpoch).Status=='StaleEpoch')
		assert(P:GetData(Handle)=='v1:person:1')
		assert(View.Character:GetAttribute('ProjectedGameState')==nil)
		View.Character:SetAttribute('ProjectedGameState',P:GetData(Handle))
		assert(View.Character:GetAttribute('ProjectedGameState')=='v1:person:1')
		assert(P:Cancel(Handle,1,Bench.RetainedActivity)=='Ok','Activity identity changed across representation lifetimes')
		View.Character:Destroy()
		local Removed=Bench.Handles[2]
		assert(P:Remove(Removed,P:Get(Removed).Revision)=='Ok')
	)");
	Test.Tick(40);
	Execute(Script, R"(
		local P=Bench.P
		local Lost=P:InspectEmbodiment(Bench.Handles[1]);assert(Lost.Character==nil and Lost.State~='Embodied')
		assert(P:Get(Bench.Handles[1]) and P:GetData(Bench.Handles[1])=='v1:person:1')
		assert(P:Get(Bench.Handles[2])==nil and P:InspectEmbodiment(Bench.Handles[2]).Character==nil)
		-- Explicit missing ground and occupied placement. No unrelated-position fallback.
		local Missing=Bench.Handles[20];assert(P:Update(Missing,P:Get(Missing).Revision,{Position={X=10000,Y=1.5,Z=0}})=='Ok')
		assert(P:RequestEmbodiment(Missing,P:Get(Missing).Revision,Bench.Template,game.Workspace).Status=='Ok')
		local Occupied=Bench.Handles[21];local Existing=P:InspectEmbodiment(Bench.Handles[5]).Character.Position
		assert(P:Update(Occupied,P:Get(Occupied).Revision,{Position={X=Existing.X,Y=Existing.Y,Z=Existing.Z}})=='Ok')
		assert(P:RequestEmbodiment(Occupied,P:Get(Occupied).Revision,Bench.Template,game.Workspace).Status=='Ok')
		-- A wall overlapping a third requested capsule tests geometry admission.
		local Blocked=Bench.Handles[22];local Position=P:Get(Blocked).Position
		local Wall=Instance.new('Part');Wall.Name='BlockedPlacement';Wall.Anchored=true;Wall.Size=Vector3.new(5,8,5)
		Wall.CFrame=CFrame.new(Position.X,Position.Y,Position.Z);Wall.Parent=game.Workspace
		assert(P:RequestEmbodiment(Blocked,P:Get(Blocked).Revision,Bench.Template,game.Workspace).Status=='Ok')
	)");
	Test.Tick(60);
	Execute(Script, R"(
		local P=Bench.P
		for Index=20,22 do
			local View=P:InspectEmbodiment(Bench.Handles[Index])
			assert(View.State=='Denied' and View.Character==nil)
			assert(P:GetData(Bench.Handles[Index])=='v1:person:'..Index)
		end
		assert(P:InspectEmbodiment(Bench.Handles[20]).Status=='GroundMissing')
		assert(P:InspectEmbodiment(Bench.Handles[21]).Status=='PlacementBlocked')
		assert(P:InspectEmbodiment(Bench.Handles[22]).Status=='PlacementBlocked')
		local Stale=Bench.Handles[23]
		assert(P:RequestEmbodiment(Stale,P:Get(Stale).Revision,Bench.Template,game.Workspace).Status=='Ok')
		assert(P:SetData(Stale,P:Get(Stale).Revision,'v2:changed-while-preparing')=='Ok')
		local BadTemplate=Bench.Template:Clone();BadTemplate.Name='RejectedScriptTemplate';BadTemplate.Parent=game.ReplicatedStorage.PopulationAssets
		local Script=Instance.new('Script');Script.Archivable=true;Script.Enabled=false;Script.Parent=BadTemplate
		local Bad=Bench.Handles[24]
		assert(P:RequestEmbodiment(Bad,P:Get(Bad).Revision,BadTemplate,game.Workspace).Status=='Ok')
		local Status,Page=P:ReadEmbodiments(nil,1);assert(Status=='Ok' and Page.Cursor)
		Bench.OldCursor=Page.Cursor
		for Index=25,48 do
			local Handle=Bench.Handles[Index]
			assert(P:RequestEmbodiment(Handle,P:Get(Handle).Revision,Bench.Template,game.Workspace).Status=='Ok')
		end
		assert(P:ReadEmbodiments(Bench.OldCursor,1)=='StaleEpoch')
		local Candidate=P:Get(Bench.Handles[9])
		local Requested,Status=Bench.Policy.Step({Candidate},{X=Candidate.Position.X,Y=0,Z=Candidate.Position.Z})
		assert(Requested==1 and Status=='Ok')
	)");
	const auto BeforePause = InspectPopulationBindings(Script)[0].SimulationTime;
	SimulationTimeline Timeline; auto WallClock = Test.SimulationClock; Test.Runtime.SetDevelopmentClock([&] { return Timeline.Now(WallClock); });
	Timeline.SetHeld(SimulationTimeline::Hold::Gameplay, true, WallClock);
	for (unsigned Index = 0; Index < 10; ++Index) { WallClock += std::chrono::hours(1); Test.Runtime.Step(); }
	Require(InspectPopulationBindings(Script)[0].SimulationTime == BeforePause, "[AI:EmbodimentTest] Pause advanced population");
	Execute(Script, "for Index=25,48 do assert(Bench.P:InspectEmbodiment(Bench.Handles[Index]).State=='Preparing') end");
	Timeline.SetHeld(SimulationTimeline::Hold::Gameplay, false, WallClock);
	for (unsigned Index = 0; Index < 120; ++Index) { WallClock += std::chrono::nanoseconds(16666667); Test.Runtime.Step(); }
	Execute(Script, R"(
		for Index=25,48 do assert(Bench.P:InspectEmbodiment(Bench.Handles[Index]).State=='Embodied') end
		assert(Bench.P:InspectEmbodiment(Bench.Handles[23]).Status=='RevisionConflict')
		assert(Bench.P:GetData(Bench.Handles[23])=='v2:changed-while-preparing')
		assert(Bench.P:InspectEmbodiment(Bench.Handles[24]).Status=='UnsupportedTemplate')
		assert(Bench.P:InspectEmbodiment(Bench.Handles[9]).State=='Embodied')
		assert(Bench.P:GetDiagnostics().LiveRecords==999)
	)");
	for(unsigned Index=0;Index<80;++Index) {
		Execute(Script,"local _,Status=Bench.Policy.Step({},{X=1000,Y=0,Z=1000});assert(Status=='Ok' or Status=='StaleEpoch')");
		WallClock+=std::chrono::nanoseconds(16666667);Test.Runtime.Step();
	}
	Execute(Script,"assert(Bench.P:InspectEmbodiment(Bench.Handles[9]).Character==nil);Bench.Connection:Disconnect();Bench.P:Close()");
	for (unsigned Index = 0; Index < 100; ++Index) { WallClock += std::chrono::nanoseconds(16666667); Test.Runtime.Step(); }
	Require(InspectPopulationBindings(Script).empty(), "[AI:EmbodimentTest] Closed population did not retire");
	Require(Test.Errors == 0, "[AI:EmbodimentTest] Runtime errors");
	Test.Stop(); Require(InspectPopulationBindings(Script).empty(), "[AI:EmbodimentTest] Owner remained after shutdown");
	std::cout << "[AI:EmbodimentTest] {\"Control\":\"DiskReopenedSettlement\",\"Records\":1000,\"FinalRecords\":999,\"Passed\":true}\n";
}
void CheckAuthoredDriver() {
	DiskFilesystem Filesystem(std::filesystem::path(AI2A_SOURCE_ROOT)/"samples"/"PopulationEmbodiment");
	auto ProjectValue=Project::fromExisting(&Filesystem);auto World=ProjectValue.DeserializeGame();
	Require(World!=nullptr,"[AI:EmbodimentTest] Saved driver project did not load");
	Host Test(World);auto ScriptOwner=Test.Runtime.Script;auto &Script=*ScriptOwner;
	std::uint64_t MaximumPhysical=0;
	for(unsigned Tick=0;Tick<720;++Tick) {
		Test.Tick();const auto Bodies=InspectPopulationEmbodiments(Script);
		if(!Bodies.empty()) MaximumPhysical=std::max(MaximumPhysical,Bodies[0].Physical);
	}
	const auto People=InspectPopulationBindings(Script);const auto Bodies=InspectPopulationEmbodiments(Script);
	Require(Test.Errors==0 && People.size()==1 && Bodies.size()==1,"[AI:EmbodimentTest] Actual saved driver failed");
	Require(People[0].LiveRecords==1001 && People[0].CompletedActivities>500 && People[0].PendingActivities==100,
		"[AI:EmbodimentTest] Saved mixed scheduler did not progress");
	Require(MaximumPhysical>=20 && Bodies[0].Promotions>=48 && Bodies[0].Demotions>=48,
		"[AI:EmbodimentTest] Saved driver did not repeatedly embody and retire the same candidates");
	const Json Receipt={{"Control","ActualAuthoredServerDriver"},{"Records",People[0].LiveRecords},{"ScheduledCompletions",People[0].CompletedActivities},
		{"MaximumPhysical",MaximumPhysical},{"Promotions",Bodies[0].Promotions},{"Demotions",Bodies[0].Demotions},{"PreparationConflicts",Bodies[0].Denials},{"Passed",true}};
	Test.Stop();Require(InspectPopulationBindings(Script).empty() && InspectPopulationEmbodiments(Script).empty(),
		"[AI:EmbodimentTest] Saved driver retained native owners after shutdown");
	std::cout<<"[AI:EmbodimentTest] "<<Receipt.dump()<<'\n';
}
}
int main(int ArgumentCount,char **Arguments) {
	try { DisableErrorDialogs(); gargantuan::BootstrapNativeRuntimeSchema();
		if(ArgumentCount==2 && std::string(Arguments[1])=="--shutdown-only") {CheckProcessEmbodimentsShutdown();return 0;}
		if(ArgumentCount==1) {CheckIntegratedSettlement();CheckAuthoredDriver();CheckReentrantTransitions();CheckCollisionReadiness();CheckMixedTransitionPressure();CheckProcessEmbodimentsShutdown();}
		else Require(ArgumentCount==2 && std::string(Arguments[1])=="--dimensions-only","[AI:EmbodimentTest] Unknown control selector");
		CheckCustomDimensions();
	}
	catch (const std::exception &Error) { std::cerr << "[AI:EmbodimentTest] " << Error.what() << '\n'; return 1; }
	return 0;
}
