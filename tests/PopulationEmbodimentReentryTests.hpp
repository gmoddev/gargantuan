#pragma once
#include "PopulationEmbodimentHarness.hpp"
#include "gargantuan/runtime/SimulationTimeline.hpp"

namespace AI2ATest {
inline void CheckProcessEmbodimentsShutdown() {
	Host Test; InstallModules(Test.World);
	// Pin the VM as Engine::Step does, without hiding a dangling BindingState.
	auto ScriptOwner=Test.Runtime.Script; auto &Script=*ScriptOwner;
	Execute(Script,R"(
		Bench={Callbacks=0,AfterDestroy=false}
		local Floor=Instance.new('Part');Floor.Anchored=true;Floor.Size=Vector3.new(128,1,128)
		Floor.CFrame=CFrame.new(0,-1,0);Floor.Parent=game.Workspace
		local Template=Instance.new('KinematicCharacter');Template.Archivable=true
		Template.Parent=game.ReplicatedStorage.PopulationAssets
		local Root=Instance.new('Part');Root.Archivable=true;Root.Anchored=true
		Root.CanCollide=false;Root.CanTouch=false;Root.Size=Vector3.new(2,4,2)
		Root.Parent=Template;Template.RootPart=Root
		Bench.P=Population.new(1,1,1)
		local Status,Handle=Bench.P:Create('0000000000000047','0000000000000001',{Position={X=0,Y=1.5,Z=0}})
		assert(Status=='Ok');Bench.Handle=Handle
		assert(Bench.P:RequestEmbodiment(Handle,Bench.P:Get(Handle).Revision,Template,game.Workspace).Status=='Ok')
	)");
	Test.Tick(40);
	const auto Bodies=InspectPopulationEmbodiments(Script);
	Require(Bodies.size()==1 && Bodies[0].Physical==1 && Bodies[0].Promotions==1,
		"[AI:EmbodimentTest] Shutdown control requires one admitted physical body");
	Execute(Script,R"(
		Bench.Result=Bench.P:ProcessEmbodiments(function(Bodies)
			assert(#Bodies==1 and Bodies[1].Handle==Bench.Handle and Bodies[1].Character~=nil)
			Bench.Callbacks+=1;game:Destroy();Bench.AfterDestroy=true
		end,1)
		assert(Bench.Result=='Stopped' and Bench.Callbacks==1 and Bench.AfterDestroy,
			'Movement callback must unwind once with explicit Stopped after game destruction')
	)");
	Require(Test.World->GetDestroyed() && Test.Runtime.Script==nullptr && ScriptOwner->IsStopping(),
		"[AI:EmbodimentTest] Game destruction did not retire Engine with its VM pinned");
	Require(InspectPopulationBindings(Script).empty() && InspectPopulationEmbodiments(Script).empty() &&
		InspectPopulationNavigation(Script).empty() && Test.Errors==0,
		"[AI:EmbodimentTest] Shutdown retained population owners or emitted unexpected diagnostics");
	Test.Runtime.Step();
	Require(Test.Runtime.Script==nullptr && InspectPopulationBindings(Script).empty() && Test.Errors==0,
		"[AI:EmbodimentTest] Later Engine step revived retired state");
	Test.Stop();
	std::cout<<"[AI:EmbodimentTest] "<<Json{{"Control","ProcessEmbodimentsGameDestroyPinnedVm"},
		{"Passed",true},{"Callbacks",1},{"Result","Stopped"},{"UnexpectedDiagnostics",Test.Errors}}.dump()<<'\n';
}
inline void CheckReentrantTransitions() {
	for(unsigned Mode=1;Mode<=6;++Mode) {
		Host Test;InstallModules(Test.World);auto ScriptOwner=Test.Runtime.Script;auto &Script=*ScriptOwner;
		Execute(Script,"Bench={Mode="+std::to_string(Mode)+R"(,Callbacks=0,CandidateDestroyed=false}
			local Floor=Instance.new('Part');Floor.Anchored=true;Floor.Size=Vector3.new(128,1,128)
			Floor.CFrame=CFrame.new(0,-1,0);Floor.Parent=game.Workspace
			local Template=Instance.new('KinematicCharacter');Template.Archivable=true;Template.Parent=game.ReplicatedStorage.PopulationAssets
			local Root=Instance.new('Part');Root.Archivable=true;Root.Anchored=true;Root.CanCollide=false;Root.CanTouch=false
			Root.Size=Vector3.new(2,4,2);Root.Parent=Template;Template.RootPart=Root;Bench.Template=Template
			Bench.P=Population.new(16,16,1)
			local Status,Handle=Bench.P:Create('0000000000000047','0000000000000001',{Position={X=0,Y=1.5,Z=0}})
			assert(Status=='Ok');Bench.Handle=Handle
			local Connection
			Connection=game.Workspace.ChildAdded:Connect(function(Character)
				if not Character:IsA('KinematicCharacter') then return end
				Connection:Disconnect();Bench.Callbacks+=1
				Character.Destroying:Connect(function() Bench.CandidateDestroyed=true end)
				local View=Bench.P:InspectEmbodiment(Bench.Handle)
				assert(View.State=='Preparing' and View.Character==nil,'Physical state was visible before admission committed')
				if Bench.Mode==1 then
					assert(Bench.P:CancelEmbodiment(Bench.Handle,View.Epoch).Status=='Ok')
				elseif Bench.Mode==2 then Character:Destroy()
				elseif Bench.Mode==3 then Character.Parent=game.ReplicatedStorage.PopulationAssets
				elseif Bench.Mode==4 then
					Bench.Other=Population.new(16,16,1)
					assert(Bench.Other:Create('0000000000000048','0000000000000001',{})=='Ok')
				elseif Bench.Mode==5 then
					assert(Bench.P:SetData(Bench.Handle,Bench.P:Get(Bench.Handle).Revision,'callback-state')=='Ok')
				elseif Bench.Mode==6 then
					local Wall=Instance.new('Part');Wall.Name='PostAttachGeometry';Wall.Anchored=true;Wall.CanCollide=true
					Wall.Size=Vector3.new(4,8,4);Wall.CFrame=Character.CFrame;Wall.Parent=game.Workspace
				end
			end)
			assert(Bench.P:RequestEmbodiment(Handle,Bench.P:Get(Handle).Revision,Template,game.Workspace).Status=='Ok')
		)");
		Test.Tick(40);
		Execute(Script,R"(
			assert(Bench.Callbacks==1,'ChildAdded callback did not execute exactly once')
			local View=Bench.P:InspectEmbodiment(Bench.Handle)
			assert(Bench.P:Get(Bench.Handle),'Reentrant transition deleted its individual')
			if Bench.Mode==4 then
				assert(View.State=='Embodied' and View.Character,'New owner invalidated safe transition iteration')
				assert(Bench.Other:GetDiagnostics().LiveRecords==1)
			else
				assert(View.Character==nil and View.State~='Embodied','Reentrant cancellation/destruction was overwritten')
				if Bench.Mode~=1 then assert(View.State=='Denied','Invalid reentrant body did not retain explicit failure') end
				assert(Bench.CandidateDestroyed,'Rejected physical candidate was not retired')
				if Bench.Mode==5 then
					assert(View.Status=='RevisionConflict' and Bench.P:GetData(Bench.Handle)=='callback-state',
						'Post-attachment record mutation was overwritten')
				elseif Bench.Mode==6 then assert(View.Status=='PlacementBlocked','Post-attachment geometry was not revalidated') end
			end
		)");
		const auto Bodies=InspectPopulationEmbodiments(Script);
		Require(!Bodies.empty() && Bodies[0].Physical==(Mode==4?1u:0u),"[AI:EmbodimentTest] Reentrant physical counter drift");
		if(Mode==4) {
			Execute(Script,R"(
				local P=Bench.P;local Status,Handle=P:Create('0000000000000047','0000000000000002',{Position={X=8,Y=1.5,Z=0}})
				assert(Status=='Ok');Bench.PendingHandle=Handle
				local Body=P:InspectEmbodiment(Bench.Handle)
				Body.Character.Destroying:Connect(function()
					Bench.Third=Population.new(8,8,1)
					assert(Bench.Third:Create('0000000000000049','0000000000000001',{})=='Ok')
					local Pending=P:RequestEmbodiment(Bench.PendingHandle,P:Get(Bench.PendingHandle).Revision,Bench.Template,game.Workspace)
					assert(Pending.Status=='Ok' and Pending.State=='Preparing');Bench.PendingEpoch=Pending.Epoch
					local Cancel=P:CancelEmbodiment(Bench.PendingHandle,Bench.PendingEpoch)
					assert(Cancel.Status=='Ok')
					assert(P:Remove(Bench.Handle,P:Get(Bench.Handle).Revision)=='Ok')
				end)
				assert(P:RequestAbstraction(Bench.Handle,Body.Epoch).Status=='Ok')
			)");
			Test.Tick(40);
			Execute(Script,R"(
				assert(Bench.P:Get(Bench.Handle)==nil)
				assert(Bench.P:Get(Bench.PendingHandle) and Bench.P:InspectEmbodiment(Bench.PendingHandle).Character==nil)
				assert(Bench.Third:GetDiagnostics().LiveRecords==1)
			)");
		}
		Execute(Script,"Bench.P:Close();if Bench.Other then Bench.Other:Close() end;if Bench.Third then Bench.Third:Close() end");
		Test.Tick(80);Require(Test.Errors==0,"[AI:EmbodimentTest] Reentrant callback script error");
		Require(InspectPopulationBindings(Script).empty() && InspectPopulationEmbodiments(Script).empty(),
			"[AI:EmbodimentTest] Reentrant owner retirement leaked");
		Test.Stop();std::cout<<"[AI:EmbodimentTest] "<<Json{{"Control","ReentrantTransition"},{"Mode",Mode},{"Passed",true}}.dump()<<'\n';
	}
}
inline void CheckCollisionReadiness() {
	Host Test;InstallModules(Test.World);auto ScriptOwner=Test.Runtime.Script;auto &Script=*ScriptOwner;
	Execute(Script,R"(
		Bench={}
		local Floor=Instance.new('Part');Floor.Anchored=true;Floor.Size=Vector3.new(128,1,128)
		Floor.CFrame=CFrame.new(0,-1,0);Floor.Parent=game.Workspace;Bench.Floor=Floor
		local Template=Instance.new('KinematicCharacter');Template.Archivable=true;Template.Parent=game.ReplicatedStorage.PopulationAssets
		local Root=Instance.new('Part');Root.Archivable=true;Root.Anchored=true;Root.CanCollide=false;Root.CanTouch=false
		Root.Size=Vector3.new(2,4,2);Root.Parent=Template;Template.RootPart=Root;Bench.Template=Template
		local Invalid=Instance.new('Part');Invalid.Name='UnreadyCollider';Invalid.Anchored=true
		Invalid.Size=Vector3.new(0,8,4);Invalid.CFrame=CFrame.new(0,1.5,0);Invalid.Parent=game.Workspace;Bench.Invalid=Invalid
		assert(Invalid.Size.X==0,'Fixture zero extent was normalized before backend admission')
		Bench.P=Population.new(8,8,1)
		local Status,Handle=Bench.P:Create('0000000000000047','0000000000000001',{Position={X=0,Y=1.5,Z=0}})
		assert(Status=='Ok');Bench.Handle=Handle
		assert(Bench.P:SetData(Handle,Bench.P:Get(Handle).Revision,'unchanged-through-admission-failures')=='Ok')
		assert(Bench.P:RequestEmbodiment(Handle,Bench.P:Get(Handle).Revision,Template,game.Workspace).Status=='Ok')
	)");
	Test.Tick(40);
	Execute(Script,R"(
		local P=Bench.P;local View=P:InspectEmbodiment(Bench.Handle)
		assert(View.State=='Denied' and View.Status=='WorldNotReady' and View.Character==nil,'Rejected collider admission: '..View.State..'/'..View.Status)
		assert(P:GetData(Bench.Handle)=='unchanged-through-admission-failures')
		Bench.Invalid.Size=Vector3.new(4,8,4)
		assert(P:RequestEmbodiment(Bench.Handle,P:Get(Bench.Handle).Revision,Bench.Template,game.Workspace).Status=='Ok')
	)");
	Test.Tick(40);
	Execute(Script,R"(
		local P=Bench.P;local View=P:InspectEmbodiment(Bench.Handle)
		assert(View.State=='Denied' and View.Status=='PlacementBlocked' and View.Character==nil,'Ready repaired collider did not block admission')
		Bench.Invalid:Destroy()
		assert(P:RequestEmbodiment(Bench.Handle,P:Get(Bench.Handle).Revision,Bench.Template,game.Workspace).Status=='Ok')
	)");
	Test.Tick(40);
	Execute(Script,R"(
		local P=Bench.P;local View=P:InspectEmbodiment(Bench.Handle)
		assert(View.State=='Embodied' and View.Character,'Removing the blocker did not recover admission')
		assert(P:GetData(Bench.Handle)=='unchanged-through-admission-failures')
		local Descendant=Instance.new('Part');Descendant.Name='SupportDescendantWall';Descendant.Anchored=true
		Descendant.Size=Vector3.new(4,8,4);Descendant.CFrame=CFrame.new(8,1.5,0);Descendant.Parent=Bench.Floor;Bench.Descendant=Descendant
		local Masked=Instance.new('Part');Masked.Name='MaskedPhysicalWall';Masked.Anchored=true
		Masked.Size=Vector3.new(4,8,4);Masked.CFrame=CFrame.new(16,1.5,0);Masked.CollisionGroup=1;Masked.CollisionMask=2
		Masked.Parent=game.Workspace;Bench.Masked=Masked
		local Probe=Instance.new('KinematicCharacter');Probe.CFrame=CFrame.new(16,1.5,8);Probe.Parent=game.Workspace
		local Motion=Probe:Move(Vector3.new(0,0,-8),Vector3.new(0,0,-8))
		assert(Motion.Collided and Probe.Position.Z>2.9,'Existing Character controller did not collide with the masked obstacle')
		Probe:Destroy()
		for Index=2,3 do
			local Status,Handle=P:Create('0000000000000047',string.format('%016x',Index),{Position={X=(Index-1)*8,Y=1.5,Z=0}})
			assert(Status=='Ok');Bench['Handle'..Index]=Handle
			assert(P:RequestEmbodiment(Handle,P:Get(Handle).Revision,Bench.Template,game.Workspace).Status=='Ok')
		end
		assert(not pcall(function() local Params=RaycastParams.new();Params.CharacterMotion=true end),'Native CharacterMotion selector leaked to Luau')
		assert(not pcall(function() local Params=RaycastParams.new();Params.ExactExcludedPart=Bench.Floor end),'Native support identity selector leaked to Luau')
		local PlainFolder=Instance.new('Folder');PlainFolder.Name='NonTemplatePolicy';PlainFolder.Parent=game
		local Plain=Bench.Template:Clone();Plain.Parent=PlainFolder
		local Status,Handle=P:Create('0000000000000047','0000000000000004',{Position={X=24,Y=1.5,Z=0}})
		assert(Status=='Ok');Bench.PlainHandle=Handle
		assert(P:RequestEmbodiment(Handle,P:Get(Handle).Revision,Plain,game.Workspace).Status=='Ok')
	)");
	Test.Tick(40);
	Execute(Script,R"(
		local P=Bench.P
		for Index=2,3 do local View=P:InspectEmbodiment(Bench['Handle'..Index])
			assert(View.State=='Denied' and View.Status=='PlacementBlocked' and View.Character==nil,
				'Physical clearance omitted a collidable support descendant or mask-filtered obstacle')
		end
		local Plain=P:InspectEmbodiment(Bench.PlainHandle)
		assert(Plain.State=='Denied' and Plain.Status=='UnsupportedTemplate' and Plain.Character==nil,
			'A plain Folder silently replaced the existing replicated-template policy')
		P:Close()
	)");
	Test.Tick(80);Require(Test.Errors==0 && InspectPopulationBindings(Script).empty(),"[AI:EmbodimentTest] Collision readiness cleanup failed");
	Test.Stop();std::cout<<"[AI:EmbodimentTest] {\"Control\":\"FailedColliderReadinessAndRecovery\",\"Passed\":true}\n";
}
inline void CheckMixedTransitionPressure() {
	Host Test;InstallModules(Test.World);auto ScriptOwner=Test.Runtime.Script;auto &Script=*ScriptOwner;
	Execute(Script,R"(
		Bench={Handles={},Completed=0,CompletedWhilePreparing=0,Ordinary=0,Urgent=0,PartitionCounts={0,0,0,0}}
		local Floor=Instance.new('Part');Floor.Anchored=true;Floor.Size=Vector3.new(512,1,512)
		Floor.CFrame=CFrame.new(0,-1,0);Floor.Parent=game.Workspace
		local Template=Instance.new('KinematicCharacter');Template.Archivable=true;Template.Parent=game.ReplicatedStorage.PopulationAssets
		local Root=Instance.new('Part');Root.Archivable=true;Root.Anchored=true;Root.CanCollide=false;Root.CanTouch=false
		Root.Size=Vector3.new(2,4,2);Root.Parent=Template;Template.RootPart=Root
		Bench.P=Population.new(1000,128,4)
		for Index=1,1000 do
			local Status,Handle=Bench.P:Create('0000000000000047',string.format('%016x',Index),{
				Position={X=((Index-1)%25)*4,Y=1.5,Z=math.floor((Index-1)/25)*4},Partition=(Index-1)%4,
				Fidelity=if Index<=448 then 'Full' else 'Dormant'})
			assert(Status=='Ok');if Index<=448 then Bench.Handles[Index]=Handle end
			if Index>=401 and Index<=448 then
				local Urgent=math.floor((Index-401)/4)%2==0
				assert(Bench.P:Schedule(Handle,Bench.P:Get(Handle).Revision,0,0,if Urgent then '0000000000000001' else '0000000000000002',false,Urgent)=='Ok')
			end
		end
		Bench.Connection=game:GetService('RunService').PreSimulation:Connect(function(Delta)
			if Delta<=0 then return end
			assert(Bench.P:Process(function(Batch)
				for _,Event in Batch do
					assert(Bench.P:Complete(Event.Token,'Complete')=='Ok')
					Bench.Completed+=1;Bench.PartitionCounts[Event.Partition+1]+=1
					if Event.Payload=='0000000000000001' then Bench.Urgent+=1 else Bench.Ordinary+=1 end
					if Bench.P:GetEmbodimentDiagnostics().Preparing>0 then Bench.CompletedWhilePreparing+=1 end
				end
			end,64,1000000)=='Ok')
		end)
		for Index=1,400 do local Handle=Bench.Handles[Index]
			assert(Bench.P:RequestEmbodiment(Handle,Bench.P:Get(Handle).Revision,Template,game.Workspace).Status=='Ok')
		end
	)");
	Test.Tick(3);const auto PeopleBefore=InspectPopulationBindings(Script)[0];const auto BodiesBefore=InspectPopulationEmbodiments(Script)[0];
	Require(BodiesBefore.Preparing>0,"[AI:EmbodimentTest] Burst drained before mixed-service control");
	SimulationTimeline Timeline;Test.Runtime.SetDevelopmentClock([&]{return Timeline.Now(Test.SimulationClock);});
	Timeline.SetHeld(SimulationTimeline::Hold::Gameplay,true,Test.SimulationClock);Test.Tick(10);
	const auto HeldPeople=InspectPopulationBindings(Script)[0];const auto HeldBodies=InspectPopulationEmbodiments(Script)[0];
	Require(HeldPeople.SimulationTime==PeopleBefore.SimulationTime && HeldPeople.CompletedActivities==PeopleBefore.CompletedActivities &&
		HeldBodies.Promotions==BodiesBefore.Promotions && HeldBodies.Preparing==BodiesBefore.Preparing,
		"[AI:EmbodimentTest] Held burst or scheduled work advanced");
	Timeline.SetHeld(SimulationTimeline::Hold::Gameplay,false,Test.SimulationClock);
	std::uint64_t Previous=BodiesBefore.Promotions,MaximumTransitions=0;unsigned Turns=0;
	for(;Turns<2000;++Turns) {
		Test.Tick();const auto Bodies=InspectPopulationEmbodiments(Script)[0];
		const auto Transitions=Bodies.Promotions-Previous;MaximumTransitions=std::max(MaximumTransitions,Transitions);Previous=Bodies.Promotions;
		Require(Transitions<=8 && Bodies.Denials==0,"[AI:EmbodimentTest] Burst admission bound or denial");
		if(Bodies.Physical==400 && Bodies.Preparing==0) break;
	}
	Require(Turns<2000 && MaximumTransitions<=8,"[AI:EmbodimentTest] Finite burst failed to drain under bounded service");
	Execute(Script,R"(
		assert(Bench.Completed==48 and Bench.CompletedWhilePreparing==48 and Bench.Urgent==24 and Bench.Ordinary==24,
			'Urgent and ordinary work did not complete while promotion pressure remained')
		for _,Count in Bench.PartitionCounts do assert(Count==12,'Partition made unequal finite progress') end
		assert(Bench.P:GetDiagnostics().LiveRecords==1000 and Bench.P:GetDiagnostics().PendingActivities==0)
		Bench.Connection:Disconnect();Bench.P:Close()
	)");
	Test.Tick(300);Require(Test.Errors==0 && InspectPopulationBindings(Script).empty() && InspectPopulationEmbodiments(Script).empty(),
		"[AI:EmbodimentTest] Burst lifecycle did not retire completely");
	Test.Stop();std::cout<<"[AI:EmbodimentTest] "<<Json{{"Control","MixedUrgentOrdinaryTransitionPressure"},{"Promotions",400},
		{"ActivitiesCompletedWhilePreparing",48},{"PartitionCompletions",{12,12,12,12}},{"MaximumPromotionsPerTick",MaximumTransitions},{"Passed",true}}.dump()<<'\n';
}
}
