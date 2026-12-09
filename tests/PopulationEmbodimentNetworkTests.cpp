#include "PopulationEmbodimentHarness.hpp"
#include "../src/network/GameSessionTestAccess.hpp"
#include "gargantuan/classes/KinematicCharacter.hpp"
#include "gargantuan/network/GameSession.hpp"
#include "gargantuan/network/SimulatedTransport.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/services/Players.hpp"

namespace {
using namespace AI2ATest;
using namespace gargantuan::network;
using namespace std::chrono_literals;
GameSessionConfiguration Settings(GameSessionRole Role) {
	return {.Role=Role,.Endpoint={"127.0.0.1",27020},.Limits=GameSessionConfiguration::DefaultLimits(),
		.HandshakeTimeoutTicks=600,.ClientNonce=Role==GameSessionRole::Client?47u:0u};
}
std::shared_ptr<KinematicCharacter> Replica(GameSession &Client, ObjectId Source) {
	const auto World=Client.GetClientDataModel(); if (!World) return {};
	std::vector<std::shared_ptr<Instance>> Candidates;
	for (const auto &Node:World->GetDescendants())
		if (std::dynamic_pointer_cast<KinematicCharacter>(Node)) Candidates.push_back(Node);
	const auto Identities=detail::GameSessionTestAccess::ReadClientReplicaIdentities(Client,Candidates);
	Require(Identities.has_value(),"[AI:Network] Replica identity observation failed");
	for (std::size_t Index=0;Index<Identities->size();++Index)
		if ((*Identities)[Index].Source==Source) return std::dynamic_pointer_cast<KinematicCharacter>(Candidates[Index]);
	return {};
}
void Run() {
	auto World=std::make_shared<DataModel>();
	auto PlayersValue=std::dynamic_pointer_cast<Players>(World->GetService("Players"));
	PlayersValue->SetDefaultControllerEnabled(false); PlayersValue->SetDefaultCameraEnabled(false);
	PlayersValue->SetCharacterAutoLoads(false);
	Host Test(World); InstallModules(World); auto ScriptOwner=Test.Runtime.Script; auto &Script=*ScriptOwner;
	Execute(Script,R"(
		Bench={}
		local Floor=Instance.new('Part');Floor.Anchored=true;Floor.Size=Vector3.new(256,1,256)
		Floor.CFrame=CFrame.new(0,-1,0);Floor.Parent=game.Workspace
		local Template=Instance.new('KinematicCharacter');Template.Archivable=true;Template.Parent=game.ReplicatedStorage.PopulationAssets
		local Root=Instance.new('Part');Root.Anchored=true;Root.CanCollide=false;Root.CanTouch=false
		Root.Archivable=true;Root.Size=Vector3.new(2,4,2);Root.Parent=Template;Template.RootPart=Root;Bench.Template=Template
		Bench.P=Population.new(1000,64,4)
		for Index=1,1000 do
			local Status,Handle=Bench.P:Create('0000000000000047',string.format('%016x',Index),
				{Partition=(Index-1)%4,Position={X=8,Y=1.5,Z=0}})
			assert(Status=='Ok');if Index==1 then Bench.Handle=Handle end
		end
		assert(Bench.P:SetData(Bench.Handle,Bench.P:Get(Bench.Handle).Revision,'private-individual-state')=='Ok')
	)");
	auto Network=SimulatedNetwork::Create({.BaseLatency=1ms});
	GameSession Server(Network->CreateTransport(),Settings(GameSessionRole::Server),&Test.Runtime);
	GameSession Client(Network->CreateTransport(),Settings(GameSessionRole::Client));
	Require(Server.Start().Succeeded() && Client.Start().Succeeded(),"[AI:Network] Session start failed");
	std::unique_ptr<HeadlessRenderer> ClientRenderer; std::unique_ptr<Engine> ClientRuntime;
	std::uint64_t Tick=0;
	auto Step=[&](unsigned Count=1) {
		for (unsigned Index=0;Index<Count;++Index) {
			(void)Network->Advance(2ms); Network->Pump(); (void)Server.Poll(); (void)Client.Poll();
			if (!ClientRuntime && Client.GetClientDataModel()) {
				ClientRenderer=std::make_unique<HeadlessRenderer>(Vector2(32,32));
				ClientRuntime=std::make_unique<Engine>(Client.GetClientDataModel(),ClientRenderer.get(),nullptr,
					EngineProviderConfiguration{.AudioEnabled=false,.Mode=RuntimeMode::NetworkClient});
				ClientRuntime->ProcessService->Alive=true;
				Require(Client.AttachClientRuntime(*ClientRuntime),"[AI:Network] Client attachment failed");
			}
			Test.Tick(); if (ClientRuntime) ClientRuntime->Step();
			Server.Step(++Tick); Client.Step(Tick); (void)Network->Advance(20ms);
		}
	};
	Step(200);
	Require(ClientRuntime && Server.GetMetrics().ReadyPeers==1,"[AI:Network] Gameplay handshake failed");
	const auto Peers=Server.GetPeerIdentities(); const std::array Focus{glm::vec3(8,1.5f,0)};
	Require(Peers.size()==1 && Server.SetTrustedReplicationFocus(Peers[0].Connection,Focus),"[AI:Network] Focus admission failed");
	const auto Record=InspectPopulationRecords(Script,0).Records.front();
	ObjectId PreviousId; std::uint64_t PreviousEpoch=0; Json Cycles=Json::array();
	{
		PhysicsQueryShape Shape; Shape.Kind=PhysicsQueryShapeKind::Capsule;
		Shape.Radius=1; Shape.Height=4; Shape.Transform=CFrame(8,1.75f,0);
		const auto Ground=Test.Runtime.Workspace->ResolveShapeCast(Shape,{0,-.5f,0});
		Shape.Transform=CFrame(8,1.75f-Ground.Distance+.002f,0); Shape.Radius=.999f; Shape.Height=3.998f;
		const auto Contacts=Test.Runtime.Workspace->ResolveOverlap(Shape);
		std::cout << "[AI:NetworkPlacement] ground=" << (Ground.Instance?Ground.Instance->GetName():"none")
			<< " distance=" << Ground.Distance << " poseY=" << Shape.Transform.Position.y << " contacts=" << Contacts.Parts.size() << '\n';
	}
	for (unsigned Cycle=0;Cycle<3;++Cycle) {
		Execute(Script,R"(
			local P=Bench.P
			assert(P:RequestEmbodiment(Bench.Handle,P:Get(Bench.Handle).Revision,Bench.Template,game.Workspace).Status=='Ok')
		)");
		Step(120);
		const auto View=InspectPopulationEmbodiment(Script,0,Record.Handle);
		std::cout << "[AI:Network] cycle=" << Cycle << " state=" << population::EmbodimentStateName(View.State)
			<< " status=" << population::EmbodimentStatusName(View.Code) << " epoch=" << View.Epoch
			<< " character=" << View.CharacterId.Slot << ':' << View.CharacterId.Generation << '\n';
		Require(View.State==population::EmbodimentState::Embodied && View.Character && View.CharacterId!=PreviousId &&
			View.Epoch!=PreviousEpoch,"[AI:Network] Fresh representation identity failed");
		const auto ClientBody=Replica(Client,View.CharacterId);
		std::cout << "[AI:NetworkMaterialization] body=" << static_cast<bool>(ClientBody)
			<< " materialized=" << Server.GetMetrics().MaterializedCharacters
			<< " backlog=" << Server.GetMetrics().MaterializationBacklog
			<< " server=" << Server.GetFailure() << " client=" << Client.GetFailure() << '\n';
		Require(ClientBody!=nullptr && Server.GetMetrics().MaterializedCharacters==1,"[AI:Network] Body did not materialize");
		Require(InspectPopulationBindings(*ClientRuntime->Script).empty(),"[AI:Network] Population state published to client");
		const auto Before=View.Character->GetPosition();
		Execute(Script,R"(
			local P=Bench.P;local View=P:InspectEmbodiment(Bench.Handle)
			Bench.Epoch=View.Epoch
			assert(P:SetMovementIntent(Bench.Handle,View.Epoch,{Kind='Direction',Vector={X=1,Y=0,Z=0},Speed=2})=='Ok')
			Bench.Locomotion=require('@game/ReplicatedStorage/PopulationAssets/PopulationLocomotion')(P,{Gravity=game.Workspace.Gravity})
			Bench.MoveConnection=game:GetService('RunService').PreSimulation:Connect(function(Delta)
				if Delta>0 then assert(Bench.Locomotion.Step(Delta,256)=='Ok') end
			end)
		)");
		Step(120); Execute(Script,"Bench.MoveConnection:Disconnect()"); Step(20);
		const auto Accepted=View.Character->GetPosition(); const auto Presented=ClientBody->GetPosition();
		Require(Accepted.x>Before.x+2 && glm::distance(Accepted,Presented)<0.1f,
			"[AI:Network] Accepted Character motion did not converge on client");
		Require(Server.GetMetrics().CharacterPublicationStatesAccepted>0 && Client.GetMetrics().ClientCharacterMessagesHandled>0,
			"[AI:Network] Existing Character publication path was not exercised");
		Execute(Script,R"(
			local P=Bench.P
			assert(P:RequestAbstraction(Bench.Handle,Bench.Epoch).Status=='Ok')
		)"); Step(120);
		Require(View.Character->GetDestroyed() && Replica(Client,View.CharacterId)==nullptr &&
			Server.GetMetrics().MaterializedCharacters==0,"[AI:Network] Body retirement did not converge");
		Execute(Script,R"(
			assert(Bench.P:GetData(Bench.Handle)=='private-individual-state')
			assert(Bench.P:Get(Bench.Handle).Individual=='0000000000000001')
			assert(Bench.P:SetMovementIntent(Bench.Handle,Bench.Epoch,{Kind='Stop'})=='Ok' or
				Bench.P:InspectEmbodiment(Bench.Handle).Epoch=='0000000000000000')
		)");
		Cycles.push_back({{"Cycle",Cycle},{"Epoch",View.Epoch},{"CharacterSlot",View.CharacterId.Slot},
			{"CharacterGeneration",View.CharacterId.Generation},{"AcceptedX",Accepted.x},{"ClientX",Presented.x},
			{"Retired",true}});
		PreviousId=View.CharacterId; PreviousEpoch=View.Epoch;
	}
	const auto Metrics=Server.GetMetrics();
	Client.Stop(); Server.Stop(); if (ClientRuntime) ClientRuntime->Destroy();
	Execute(Script,"Bench.P:Close()"); StepPopulationBindings(Script,.016666667);
	Test.Stop();
	Require(InspectPopulationBindings(Script).empty(),"[AI:Network] Population owner survived shutdown");
	std::cout << "[AI:EmbodimentNetwork] " << Json({{"Passed",true},{"Transport","SimulatedNetwork, one actual GameSession client"},
		{"PersistentRecords",1000},{"PopulationRecordsOnClient",0},{"Cycles",Cycles},
		{"CharacterPublicationStatesAccepted",Metrics.CharacterPublicationStatesAccepted},
		{"Scope","Headless structural materialization + existing GCHR motion/retirement; no physical transport or pixels"}}).dump() << '\n';
}
}
int main() {
	try { DisableErrorDialogs(); gargantuan::BootstrapNativeRuntimeSchema(); Run(); }
	catch (const std::exception &Error) { std::cerr << "[AI:EmbodimentNetwork] " << Error.what() << '\n'; return 1; }
	return 0;
}
