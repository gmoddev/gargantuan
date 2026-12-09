#pragma once
#include "PopulationEmbodimentHarness.hpp"
#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/classes/BasePart.hpp"
#include "gargantuan/classes/KinematicCharacter.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"

namespace AI2ATest {
inline void CheckCustomDimensions() {
	DiskFilesystem SourceFilesystem(std::filesystem::path(AI2A_SOURCE_ROOT)/"samples"/"PopulationEmbodiment");
	auto SourceProject=Project::fromExisting(&SourceFilesystem);auto Authored=SourceProject.DeserializeGame();
	Require(Authored!=nullptr,"[AI:Dimensions] Authored definition load failed");
	Authored->InitializeLoadedProjectRevision();
	Authored->GetService("Workspace")->FindFirstChild("PopulationEmbodiment",false)->Destroy();
	const auto Assets=Authored->GetService("ReplicatedStorage")->FindFirstChild("PopulationAssets",false);
	const auto Template=std::dynamic_pointer_cast<KinematicCharacter>(Assets->FindFirstChild("ResidentCharacter",false));
	Require(Template && Template->GetRootPart().value_or(nullptr),"[AI:Dimensions] Missing authored Character definition");
	Require(Template->ApplyAttributeMutation("PopulationCapsuleRadius",WireValue(.75),ScriptSecurityContext::CoreTrusted())==MutationStatus::Success &&
		Template->ApplyAttributeMutation("PopulationCapsuleHeight",WireValue(6.0),ScriptSecurityContext::CoreTrusted())==MutationStatus::Success,
		"[AI:Dimensions] Authored capsule configuration mutation failed");
	Template->SetCapsuleRadius(.75f);Template->SetCapsuleHeight(6.0f);
	Template->GetRootPart().value()->SetSize({1.5f,6.0f,1.5f});
	const auto SavedRoot=std::filesystem::path(AI2A_SOURCE_ROOT)/".validation"/
		("AI2ACustomDimensions-"+std::to_string(Clock::now().time_since_epoch().count()));
	std::filesystem::create_directories(SavedRoot);DiskFilesystem SavedFilesystem(SavedRoot);
	auto SavedProject=Project::forDestination(&SavedFilesystem,InstanceSerialization::InstanceFormat::Json);
	SavedProject.PersistGameAtomically(SavedProject.CaptureGame(Authored,Authored->GetAuthoritativeRevision()));
	Authored->Destroy();auto ReopenedProject=Project::fromExisting(&SavedFilesystem);auto World=ReopenedProject.DeserializeGame();
	Require(World!=nullptr,"[AI:Dimensions] Authored configuration reopen failed");
	Host Test(World);auto ScriptOwner=Test.Runtime.Script;auto &Script=*ScriptOwner;
	Execute(Script,R"(
		Bench={}
		local Template=game.ReplicatedStorage.PopulationAssets.ResidentCharacter;Bench.Template=Template
		assert(Template.CapsuleRadius==1 and Template.CapsuleHeight==4,
			'Runtime-only capsule fields unexpectedly acquired a native persistence contract')
		assert(Template:GetAttribute('PopulationCapsuleRadius')==.75 and Template:GetAttribute('PopulationCapsuleHeight')==6,
			'Ordinary authored dimension configuration did not survive disk reopen')
		-- The game explicitly reapplies its saved convention. This is not a new
		-- native schema default, serializer field, or Character replication field.
		Template.CapsuleRadius=Template:GetAttribute('PopulationCapsuleRadius')
		Template.CapsuleHeight=Template:GetAttribute('PopulationCapsuleHeight')
		local P=Population.new(32,32,4);Bench.P=P
		assert(P:PutZone('0000000000000001','Box',{X=0,Y=0,Z=0},{X=8,Y=8,Z=8},P:GetDiagnostics().ZoneRevision)=='Ok')
		local Status,Handle=P:Create('0000000000000047','0000000000000001',{
			Template='0000000000000001',Group='0000000000000001',Partition=2,Fidelity='Reduced',Position={X=0,Y=2.5,Z=0}})
		assert(Status=='Ok');Bench.Handle=Handle
		assert(P:SetData(Handle,P:Get(Handle).Revision,'dimensions-v1')=='Ok')
		local Scheduled,Activity=P:Schedule(Handle,P:Get(Handle).Revision,3,100,'0000000000000003',false,true)
		assert(Scheduled=='Ok');Bench.Activity=Activity
		assert(P:RequestEmbodiment(Handle,P:Get(Handle).Revision,Template,game.Workspace).Status=='Ok')
	)");
	Test.Tick(60);
	Execute(Script,R"(
		local P=Bench.P;local View=P:InspectEmbodiment(Bench.Handle)
		assert(P:Get(Bench.Handle).Individual=='0000000000000001' and P:GetData(Bench.Handle)=='dimensions-v1' and P:GetDiagnostics().PendingActivities==1)
		print('[AI:Dimensions] Custom admission state',View.State,View.Status,'identity/data/activity retained')
		assert(View.State=='Embodied' and View.Character,'Custom capsule admission failed: '..View.State..'/'..View.Status)
		assert(View.Character.CapsuleRadius==.75 and View.Character.CapsuleHeight==6,
			'Detached clone did not retain the validated template dimensions')
		assert(math.abs(View.Character.Position.Y-2.5)<.05,'Custom-height capsule did not use the supported physical pose')
		Bench.FirstEpoch=View.Epoch;Bench.FirstId=View.CharacterId
		local Other=Instance.new('KinematicCharacter');Other.Name='DifferentDimensionOccupant'
		Other.CapsuleRadius=1.25;Other.CapsuleHeight=3;Other.CFrame=CFrame.new(10,1,0);Other.Parent=game.Workspace
		Bench.Other=Other
		local Ceiling=Instance.new('Part');Ceiling.Name='CustomHeightClearance';Ceiling.Anchored=true
		Ceiling.Size=Vector3.new(8,1,8);Ceiling.CFrame=CFrame.new(20,5,0);Ceiling.Parent=game.Workspace
		for Index=2,3 do
			local X=if Index==2 then 11.8 else 20
			local Status,Handle=P:Create('0000000000000047',string.format('%016x',Index),{Position={X=X,Y=2.5,Z=0}})
			assert(Status=='Ok');Bench['Handle'..Index]=Handle
			assert(P:SetData(Handle,P:Get(Handle).Revision,'dimensions-v1:'..Index)=='Ok')
			assert(P:RequestEmbodiment(Handle,P:Get(Handle).Revision,Bench.Template,game.Workspace).Status=='Ok')
		end
	)");
	Test.Tick(60);
	Execute(Script,R"(
		local P=Bench.P
		for Index=2,3 do local View=P:InspectEmbodiment(Bench['Handle'..Index])
			assert(View.State=='Denied' and View.Status=='PlacementBlocked' and View.Character==nil,
				'Custom capsule occupancy/height clearance did not reject unsafe placement: '..View.Status)
			assert(P:GetData(Bench['Handle'..Index])=='dimensions-v1:'..Index)
		end
		local View=P:InspectEmbodiment(Bench.Handle)
		local Motion=View.Character:Move(Vector3.new(1,0,0),Vector3.new(1,0,0))
		assert(Motion.AppliedTranslation.X>.9)
		Bench.PhysicalX=View.Character.Position.X
		assert(P:SetMovementIntent(Bench.Handle,View.Epoch,{Kind='Direction',Vector={X=1,Y=0,Z=0},Speed=2})=='Ok')
		assert(P:RequestAbstraction(Bench.Handle,View.Epoch).Status=='Ok')
		Bench.Other:Destroy()
	)");
	Test.Tick(40);
	Execute(Script,R"(
		local P=Bench.P;local Record=P:Get(Bench.Handle);local View=P:InspectEmbodiment(Bench.Handle)
		assert(View.State=='Abstract' and View.Character==nil and math.abs(Record.Position.X-Bench.PhysicalX)<.01)
		assert(Record.World=='0000000000000047' and Record.Individual=='0000000000000001' and Record.Partition==2 and Record.Fidelity=='Reduced')
		assert(P:GetData(Bench.Handle)=='dimensions-v1' and #Record.Zones==1 and P:GetDiagnostics().PendingActivities==1)
		assert(View.Intent.Kind=='Direction','Generic intent continuity changed across custom-dimension retirement')
		assert(P:RequestEmbodiment(Bench.Handle,Record.Revision,Bench.Template,game.Workspace).Status=='Ok')
		local Freed=Bench.Handle2
		assert(P:RequestEmbodiment(Freed,P:Get(Freed).Revision,Bench.Template,game.Workspace).Status=='Ok')
	)");
	Test.Tick(40);
	Execute(Script,R"(
		local P=Bench.P;local View=P:InspectEmbodiment(Bench.Handle)
		assert(View.State=='Embodied' and View.Epoch~=Bench.FirstEpoch and View.CharacterId~=Bench.FirstId)
		assert(View.Character.CapsuleRadius==.75 and View.Character.CapsuleHeight==6)
		assert(math.abs(View.Character.Position.X-Bench.PhysicalX)<.01 and P:GetData(Bench.Handle)=='dimensions-v1')
		assert(P:Cancel(Bench.Handle,3,Bench.Activity)=='Ok','Scheduled activity identity changed during custom-dimension embodiment')
		assert(P:SetMovementIntent(Bench.Handle,Bench.FirstEpoch,{Kind='Stop'})=='StaleEpoch')
		local Freed=P:InspectEmbodiment(Bench.Handle2)
		assert(Freed.State=='Embodied' and Freed.Character.CapsuleRadius==.75 and Freed.Character.CapsuleHeight==6,
			'Retiring the unmanaged different-dimension occupant did not recover admission')
		assert(P:GetDiagnostics().LiveRecords==3);P:Close()
	)");
	Test.Tick(80);Require(Test.Errors==0 && InspectPopulationBindings(Script).empty() && InspectPopulationEmbodiments(Script).empty(),
		"[AI:Dimensions] Runtime retirement failed");
	Test.Stop();std::cout<<"[AI:EmbodimentTest] "<<Json{{"Control","CustomCapsuleDimensions"},{"Radius",.75},{"Height",6},
		{"SavedAttributeConfiguration",true},{"NativeDimensionPersistence",false},{"OccupancyAndHeightClearance",true},
		{"RepeatedIdentityDataActivityContinuity",true},{"Passed",true}}.dump()<<'\n';
}
}
