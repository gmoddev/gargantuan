#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/Attachment.hpp"
#include "gargantuan/classes/Cloth.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/JointConstraint.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/SoftBodyAttachment.hpp"
#include "gargantuan/classes/SoftBodyMaterial.hpp"
#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/network/GameSession.hpp"
#include "gargantuan/network/ReplicationProtocol.hpp"
#include "gargantuan/network/SimulatedTransport.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/Snapshot.hpp"
#include "gargantuan/runtime/WireCodec.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <sstream>
#include <vector>

using namespace gargantuan;
using namespace gargantuan::network;
using namespace std::chrono_literals;

namespace {
	std::size_t Checks = 0;
	void Check(bool Condition, const char *Message) {
		if (!Condition) throw std::runtime_error(Message);
		++Checks;
	}
	bool Near(float A, float B) { return std::abs(A-B) < 0.0001f; }
	void PrintPose(const char *Label, const std::shared_ptr<Part> &Part) {
		if (!Part) return;
		const auto Pose=Part->GetCFrame();
		std::cerr << "[Physics:MechanicalPose] " << Label << " object=" << Part->GetObjectId().Slot << ':' << Part->GetObjectId().Generation
			<< " position=" << Pose.Position.x << ',' << Pose.Position.y << ',' << Pose.Position.z
			<< " angle=" << std::atan2(Pose.Rotation[0][1],Pose.Rotation[0][0]) << " matrix=";
		for (int Column=0;Column<3;++Column) for (int Row=0;Row<3;++Row) std::cerr << Pose.Rotation[Column][Row] << ',';
		const auto Snapshot=CaptureSnapshotObject(Part);
		const auto Value=Snapshot.Properties.find("CFrame");
		std::cerr << " snapshotCFrame=";
		if (Value!=Snapshot.Properties.end()) if (const auto *Wire=std::get_if<WireCFrame>(&Value->second))
			for (const auto Component:Wire->Components) std::cerr << Component << ',';
		std::cerr << '\n';
	}
	template <typename T> std::shared_ptr<T> Named(const std::shared_ptr<Instance> &Root, const char *Name) {
		return Root ? std::dynamic_pointer_cast<T>(Root->FindFirstDescendant(Name)) : nullptr;
	}

	struct Mechanism {
		std::shared_ptr<Folder> Root;
		std::shared_ptr<Part> Anchor, Arm;
		std::shared_ptr<Attachment> FrameA, FrameB;
		std::shared_ptr<JointConstraint> Joint;
		std::shared_ptr<Cloth> Sail;
		std::shared_ptr<SoftBodyAttachment> Pin;
		std::shared_ptr<SoftBodyMaterial> Material;
	};
	Mechanism AuthorMechanism(const std::shared_ptr<Workspace> &World, float Target) {
		Mechanism M;
		M.Root = std::make_shared<Folder>(); M.Root->SetName("ReplicatedMechanism"); M.Root->SetParent(World);
		M.Anchor = std::make_shared<Part>(); M.Anchor->SetName("MechanismAnchor"); M.Anchor->SetAnchored(true);
		M.Anchor->SetCFrame(CFrame(0,5,0)); M.Anchor->SetCanCollide(false); M.Anchor->SetCanTouch(false); M.Anchor->SetParent(M.Root);
		M.Arm = std::make_shared<Part>(); M.Arm->SetName("MechanismArm"); M.Arm->SetSize({4,1,1});
		M.Arm->SetCFrame(CFrame(2,5,0)); M.Arm->SetCanCollide(false); M.Arm->SetCanTouch(false);
		M.Arm->SetBuoyancyEnabled(true); M.Arm->SetFluidDrag(2.5f); M.Arm->SetParent(M.Root);
		M.FrameA = std::make_shared<Attachment>(); M.FrameA->SetName("MechanismFrameA"); M.FrameA->SetParent(M.Anchor);
		M.FrameB = std::make_shared<Attachment>(); M.FrameB->SetName("MechanismFrameB");
		M.FrameB->SetCFrame(CFrame(-2,0,0)); M.FrameB->SetParent(M.Arm);
		M.Joint = std::make_shared<JointConstraint>(); M.Joint->SetName("ReplicatedServo"); M.Joint->SetJointType("Hinge");
		M.Joint->SetParent(M.Root);
		M.Joint->SetAttachment0(M.FrameA); M.Joint->SetAttachment1(M.FrameB);
		M.Joint->SetEnableLimit(true); M.Joint->SetLowerLimit(-1); M.Joint->SetUpperLimit(1);
		M.Joint->SetSpringFrequency(3); M.Joint->SetSpringDamping(1);
		M.Joint->SetTargetPosition(Target); M.Joint->SetEnableServo(true);
		M.Joint->SetBreakForce(1'000'000); M.Joint->SetBreakTorque(2'000'000);
		M.Material = std::make_shared<SoftBodyMaterial>(); M.Material->SetName("ReplicatedSailMaterial");
		M.Material->SetAirDrag(0.02f); M.Material->SetParent(M.Root);
		M.Sail = std::make_shared<Cloth>(); M.Sail->SetName("ReplicatedSail"); M.Sail->SetResolutionX(4); M.Sail->SetResolutionY(4);
		M.Sail->SetSize({2,2,0.1f}); M.Sail->SetPosition({0,7,0}); M.Sail->SetParent(M.Root); M.Sail->SetMaterial(M.Material);
		M.Pin = std::make_shared<SoftBodyAttachment>(); M.Pin->SetName("ReplicatedSailPin"); M.Pin->SetVertexIndex(0);
		M.Pin->SetParent(M.Sail); M.Pin->SetTarget(M.FrameA);
		return M;
	}

	struct ClientState {
		struct ObservedTransport final : IGameTransport {
			std::shared_ptr<IGameTransport> Inner;
			ObjectId ObservedArm;
			std::optional<WireCFrame> LastReceivedPose;
			std::uint64_t LastReceivedSequence=0;
			explicit ObservedTransport(std::shared_ptr<IGameTransport> Inner, ObjectId Arm) : Inner(std::move(Inner)), ObservedArm(Arm) {}
			TransportOperationResult Start(const TransportStartConfiguration &C) override { return Inner->Start(C); }
			TransportOperationResult Stop(DisconnectInfo I) override { return Inner->Stop(std::move(I)); }
			TransportOperationResult Disconnect(ConnectionId C, DisconnectInfo I) override { return Inner->Disconnect(C,std::move(I)); }
			TransportOperationResult Send(const NetworkMessageIntent &I) override { return Inner->Send(I); }
			std::optional<std::size_t> GetAvailableDatagramBytes(ConnectionId C) const override { return Inner->GetAvailableDatagramBytes(C); }
			std::optional<NetworkStatistics> GetStatistics(ConnectionId C) const override { return Inner->GetStatistics(C); }
			std::size_t PollEvents(std::span<TransportEvent> Events) override {
				const auto Count=Inner->PollEvents(Events);
				for (const auto &Event:Events.first(Count)) if (const auto *Message=std::get_if<ReceivedMessageEvent>(&Event);
					Message && Message->Traffic==TrafficClass::StructuralReplication) {
					const auto Frame=DecodeReplicationFrame(Message->Payload);
					if (!Frame) continue;
					for (const auto &Operation:Frame->Operations) {
						const WireValue *Value=nullptr;
						if (const auto *Update=std::get_if<PropertyReplicationUpdate>(&Operation.Intent);
							Update && Update->Object==ObservedArm && Update->PropertyName=="CFrame") Value=&Update->Value;
						if (const auto *Publish=std::get_if<PublishReplication>(&Operation.Intent); Publish && Publish->Object==ObservedArm) {
							const auto Found=Publish->Properties.find("CFrame");
							if (Found!=Publish->Properties.end()) Value=&Found->second;
						}
						if (Value) if (const auto *Pose=std::get_if<WireCFrame>(Value)) {
							LastReceivedPose=*Pose; LastReceivedSequence=Frame->Sequence.Value();
						}
					}
				}
				return Count;
			}
		};
		std::shared_ptr<IGameTransport> Transport;
		std::shared_ptr<ObservedTransport> Observed;
		std::unique_ptr<HeadlessRenderer> Renderer;
		std::unique_ptr<Engine> Runtime;
		std::unique_ptr<GameSession> Session;
		std::uint64_t SimulationTick=0;
	};
	GameSessionConfiguration Configure(GameSessionRole Role, std::uint64_t Nonce) {
		return {.Role=Role, .Endpoint={"mechanical-configuration-simulated",27020},
			.Limits=GameSessionConfiguration::DefaultLimits(), .HandshakeTimeoutTicks=180,
			.ClientNonce=Nonce, .AllowInsecureDevelopmentNetwork=true};
	}
	bool ReceivedPoseMatches(const ClientState &Client, const CFrame &Pose) {
		const auto Expected=EncodeNativeWireValue(Pose);
		return Expected && Client.Observed->LastReceivedSequence>0 && Client.Observed->LastReceivedPose &&
			Client.Observed->LastReceivedPose->Components==std::get<WireCFrame>(*Expected).Components;
	}
	bool HasConfiguration(ClientState &Client, float Target, float AirDrag, float FluidHeight, int Substeps,
		glm::vec3 Wind, const char *PinTarget = "MechanismFrameA") {
		auto Root=Client.Session->GetClientDataModel();
		auto World=Root ? std::dynamic_pointer_cast<Workspace>(Root->GetService("Workspace")) : nullptr;
		auto Joint=Named<JointConstraint>(Root,"ReplicatedServo");
		auto Arm=Named<Part>(Root,"MechanismArm");
		auto Pin=Named<SoftBodyAttachment>(Root,"ReplicatedSailPin");
		auto Material=Named<SoftBodyMaterial>(Root,"ReplicatedSailMaterial");
		auto TargetFrame=Named<Attachment>(Root,PinTarget);
		auto Sail=Named<Cloth>(Root,"ReplicatedSail");
		return Client.Runtime && Client.Session->GetStatus()==GameSessionStatus::Ready &&
			World && Near(World->GetGravity(),0) && World->GetFluidEnabled() && Near(World->GetFluidSurfaceHeight(),FluidHeight) &&
			Near(World->GetFluidDensity(),1.1f) && World->GetFluidVelocity()==glm::vec3(0.25f,0,0) &&
			World->GetRigidSubsteps()==Substeps && World->GetWindVelocity()==Wind &&
			Joint && Joint->GetEnableServo() && !Joint->GetEnableMotor() && Near(Joint->GetTargetPosition(),Target) &&
			Near(Joint->GetSpringFrequency(),3) && Near(Joint->GetSpringDamping(),1) &&
			Joint->GetAttachment0() && *Joint->GetAttachment0()==Named<Attachment>(Root,"MechanismFrameA") &&
			Joint->GetAttachment1() && *Joint->GetAttachment1()==Named<Attachment>(Root,"MechanismFrameB") &&
			Arm && Arm->GetBuoyancyEnabled() && Near(Arm->GetFluidDrag(),2.5f) &&
			Material && Near(Material->GetAirDrag(),AirDrag) && Pin && Pin->GetTarget() &&
			*Pin->GetTarget()==TargetFrame && Sail && Sail->GetMaterial() && *Sail->GetMaterial()==Material;
	}
	bool HasBreakConfiguration(ClientState &Client, float Force, float Torque, bool Enabled) {
		const auto Joint=Named<JointConstraint>(Client.Session->GetClientDataModel(),"ReplicatedServo");
		return Joint && Near(Joint->GetBreakForce(),Force) && Near(Joint->GetBreakTorque(),Torque) && Joint->GetEnabled()==Enabled;
	}
}

int main() {
	struct SDLGuard { ~SDLGuard() { SDL_Quit(); } } Guard;
	try {
		Check(SDL_Init(0),"SDL headless runtime initializes");
		BootstrapNativeRuntimeSchema();
		auto Source=std::make_shared<DataModel>();
		HeadlessRenderer ServerRenderer(Vector2(32,32));
		Engine ServerRuntime(Source,&ServerRenderer,nullptr,{.AudioEnabled=false,.Mode=RuntimeMode::NetworkServer});
		ServerRuntime.ProcessService->Alive=true;
		ServerRuntime.Players->SetCharacterAutoLoads(false);
		auto World=ServerRuntime.Workspace;
		World->SetGravity(0); World->SetRigidSubsteps(2); World->SetWindVelocity({0,0,2});
		World->SetFluidEnabled(true); World->SetFluidSurfaceHeight(-5); World->SetFluidDensity(1.1f); World->SetFluidVelocity({0.25f,0,0});
		auto MechanismValue=AuthorMechanism(World,0.35f);
		std::shared_ptr<Instance> SavedWorld=World;
		const auto SavedBytes=InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json,SavedWorld);
		std::istringstream SavedInput(SavedBytes);
		const auto Restored=InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json,SavedInput);
		const auto RestoredWorld=std::dynamic_pointer_cast<Workspace>(Restored.Instance);
		Check(Restored.Ok && RestoredWorld && Near(RestoredWorld->GetGravity(),0),
			"authored nondefault world gravity survives ordinary project persistence");
		auto Network=SimulatedNetwork::Create({.Seed=0x1325,.BaseLatency=2ms,.MaximumJitter=1ms});
		GameSession Server(Network->CreateTransport(),Configure(GameSessionRole::Server,0),&ServerRuntime);
		Check(Server.Start().Succeeded(),"production server session starts on deterministic simulated transport");
		std::vector<ClientState> Clients;
		auto Now=std::chrono::steady_clock::now();
		ServerRuntime.SetDevelopmentClock([&] { return Now; });
		auto AddClient=[&](std::uint64_t Nonce) {
			ClientState Client; Client.Observed=std::make_shared<ClientState::ObservedTransport>(Network->CreateTransport(),MechanismValue.Arm->GetObjectId());
			Client.Transport=Client.Observed;
			Client.Session=std::make_unique<GameSession>(Client.Transport,Configure(GameSessionRole::Client,Nonce));
			Check(Client.Session->Start().Succeeded(),"production client session starts");
			Clients.push_back(std::move(Client));
		};
		std::uint64_t Tick=0;
		bool RunSimulation=true;
		auto ReadyCount=[&] {
			return std::ranges::count_if(Server.GetPeerIdentities(),[](const auto &Peer) { return Peer.Ready; });
		};
		auto Step=[&] {
			Now+=17ms; (void)Network->Advance(17ms); Network->Pump(); (void)Server.Poll();
			for (auto &Client:Clients) {
				if (Client.Session->GetStatus()==GameSessionStatus::Closed || Client.Session->GetStatus()==GameSessionStatus::Failed) continue;
				(void)Client.Session->Poll();
				if (!Client.Runtime && Client.Session->GetClientDataModel()) {
					Client.Renderer=std::make_unique<HeadlessRenderer>(Vector2(32,32));
					Client.Runtime=std::make_unique<Engine>(Client.Session->GetClientDataModel(),Client.Renderer.get(),nullptr,
						EngineProviderConfiguration{.AudioEnabled=false,.Mode=RuntimeMode::NetworkClient});
					Client.Runtime->ProcessService->Alive=true; Client.Runtime->SetDevelopmentClock([&] { return Now; });
					Check(Client.Session->AttachClientRuntime(*Client.Runtime),"client attaches through canonical replica/Player Ready lifecycle");
				}
			}
			const std::array<glm::vec3,1> Focus{{{0,5,0}}};
			for (const auto &Peer:Server.GetPeerIdentities()) (void)Server.SetTrustedReplicationFocus(Peer.Connection,Focus);
			if (RunSimulation) {
				ServerRuntime.Step();
				for (auto &Client:Clients) if (Client.Runtime && Client.Session->GetStatus()!=GameSessionStatus::Failed && Client.Session->GetStatus()!=GameSessionStatus::Closed) Client.Runtime->Step();
			}
			Server.Step(++Tick);
			for (auto &Client:Clients) if (Client.Session->GetStatus()!=GameSessionStatus::Closed && Client.Session->GetStatus()!=GameSessionStatus::Failed)
				Client.Session->Step(++Client.SimulationTick);
		};
		auto Until=[&](auto Predicate) {
			for (int Attempt=0;Attempt<300 && !Predicate();++Attempt) Step();
			if (Predicate()) return true;
			std::cerr << "[Physics:MechanicalReplication] convergence tick=" << Tick << " ready=" << ReadyCount()
				<< " server=" << static_cast<int>(Server.GetStatus()) << " failure=" << Server.GetFailure() << '\n';
			PrintPose("server",MechanismValue.Arm);
			std::cerr << " serverGravity=" << World->GetGravity() << '\n';
			for (std::size_t Index=0;Index<Clients.size();++Index) {
				const auto Root=Clients[Index].Session->GetClientDataModel();
				const auto Joint=Named<JointConstraint>(Root,"ReplicatedServo");
				std::cerr << " client=" << Index << " status=" << static_cast<int>(Clients[Index].Session->GetStatus())
					<< " graph=" << bool(Root) << " joint=" << bool(Joint)
					<< " target=" << (Joint?Joint->GetTargetPosition():0) << " failure=" << Clients[Index].Session->GetFailure() << '\n';
				PrintPose("client",Named<Part>(Root,"MechanismArm"));
				if (Clients[Index].Runtime) std::cerr << " clientGravity=" << Clients[Index].Runtime->Workspace->GetGravity() << '\n';
				std::cerr << " receivedSequence=" << Clients[Index].Observed->LastReceivedSequence << " lastWirePose=";
				if (Clients[Index].Observed->LastReceivedPose) for (const auto Component:Clients[Index].Observed->LastReceivedPose->Components) std::cerr << Component << ',';
				std::cerr << '\n';
			}
			return false;
		};
		AddClient(501); AddClient(502);
		Check(Until([&] { return ReadyCount()==2 && HasConfiguration(Clients[0],0.35f,0.02f,-5,2,{0,0,2}) &&
			HasConfiguration(Clients[1],0.35f,0.02f,-5,2,{0,0,2}) &&
			HasBreakConfiguration(Clients[0],1'000'000,2'000'000,true) && HasBreakConfiguration(Clients[1],1'000'000,2'000'000,true); }),
			"two actual GameSession clients receive servo, fluid, wind, substep, buoyancy and soft attachment/material configuration");
		for (int FixedFrame=0;FixedFrame<120;++FixedFrame) Step();
		const auto AcceptedInitialPose=MechanismValue.Arm->GetCFrame();
		const float InitialAngle=std::atan2(AcceptedInitialPose.Rotation[0][1],AcceptedInitialPose.Rotation[0][0]);
		Check(std::abs(InitialAngle-0.35f)<0.04f && InitialAngle>0.2f,
			"authoritative native servo physically moves the arm to its target during a fixed 120-frame multiplayer workload");
		RunSimulation=false;
		Check(Until([&] { return std::ranges::all_of(Clients,[&](auto &Client) {
			const auto Arm=Named<Part>(Client.Session->GetClientDataModel(),"MechanismArm");
			return Arm && ReceivedPoseMatches(Client,AcceptedInitialPose) && Arm->GetCFrame().FuzzyEq(AcceptedInitialPose,0.0001);
		}); }), "both clients converge to the accepted authoritative physical pose after fixture simulation pauses");
		RunSimulation=true;
		std::cout << "[Physics:MechanicalReplication] initialTarget=0.35 serverAngle=" << InitialAngle << " poseConvergedClients=2\n";
		auto FirstReplica=Clients[0].Session->GetClientDataModel();
		auto SecondReplica=Clients[1].Session->GetClientDataModel();
		auto HeldJoint=Named<JointConstraint>(FirstReplica,"ReplicatedServo");
		Check(FirstReplica!=SecondReplica && FirstReplica!=Source && HeldJoint!=MechanismValue.Joint,
			"client graphs and physical configuration objects have independent scope and native lifetime");
		// ClientRuntime permits local Workspace edits. They are not an upstream
		// authority path and must not mutate server or another client's graph.
		{
			ScriptSecurityScope LocalClient(ScriptSecurityContext::ClientRuntime());
			HeldJoint->SetTargetPosition(0.9f);
		}
		for (int StepIndex=0;StepIndex<12;++StepIndex) Step();
		Check(Near(MechanismValue.Joint->GetTargetPosition(),0.35f) &&
			Near(Named<JointConstraint>(SecondReplica,"ReplicatedServo")->GetTargetPosition(),0.35f),
			"local client servo edit has no upstream replication or cross-client authority");
		MechanismValue.Joint->SetTargetPosition(-0.4f); MechanismValue.Material->SetAirDrag(0.08f);
		World->SetRigidSubsteps(6); World->SetWindVelocity({1,0,3}); World->SetFluidSurfaceHeight(-4);
		Check(Until([&] { return HasConfiguration(Clients[0],-0.4f,0.08f,-4,6,{1,0,3}) &&
			HasConfiguration(Clients[1],-0.4f,0.08f,-4,6,{1,0,3}); }),
			"server incremental updates replace local servo edits and reach both ready clients");
		for (int FixedFrame=0;FixedFrame<120;++FixedFrame) Step();
		const auto AcceptedRetargetPose=MechanismValue.Arm->GetCFrame();
		const float RetargetAngle=std::atan2(AcceptedRetargetPose.Rotation[0][1],AcceptedRetargetPose.Rotation[0][0]);
		Check(std::abs(RetargetAngle+0.4f)<0.04f && RetargetAngle< -0.2f,
			"runtime servo retargeting physically reverses the authoritative mechanism during 120 fixed frames");
		RunSimulation=false;
		Check(Until([&] { return std::ranges::all_of(Clients,[&](auto &Client) {
			const auto Arm=Named<Part>(Client.Session->GetClientDataModel(),"MechanismArm");
			return Arm && ReceivedPoseMatches(Client,AcceptedRetargetPose) && Arm->GetCFrame().FuzzyEq(AcceptedRetargetPose,0.0001);
		}); }), "both clients receive the accepted retargeted physical pose through ordinary structural publication");
		RunSimulation=true;
		std::cout << "[Physics:MechanicalReplication] retarget=-0.4 serverAngle=" << RetargetAngle << " poseConvergedClients=2\n";
		World->SetGravity(7.25f);
		Check(Until([&] { return std::ranges::all_of(Clients,[](auto &Client) {
			return Client.Runtime && Near(Client.Runtime->Workspace->GetGravity(),7.25f); }); }),
			"runtime gravity changes reach both clients through authoritative configuration replication");
		World->SetGravity(0);
		Check(Until([&] { return std::ranges::all_of(Clients,[](auto &Client) {
			return Client.Runtime && Near(Client.Runtime->Workspace->GetGravity(),0); }); }),
			"restoring authored gravity reaches both clients before the late baseline");
		Check(Named<JointConstraint>(FirstReplica,"ReplicatedServo")==HeldJoint,
			"ordinary replicated servo tuning preserves live client Instance identity");
		MechanismValue.Joint->SetBreakForce(2'000'000); MechanismValue.Joint->SetBreakTorque(3'000'000);
		Check(Until([&] { return HasBreakConfiguration(Clients[0],2'000'000,3'000'000,true) &&
			HasBreakConfiguration(Clients[1],2'000'000,3'000'000,true); }),
			"runtime break-force and break-torque thresholds replicate through ordinary incremental properties");
		// Physical threshold triggering is covered in PhysicsBackendTests. Here a
		// server-authored disable exercises the same committed property outcome.
		MechanismValue.Joint->SetEnabled(false);
		Check(Until([&] { return HasBreakConfiguration(Clients[0],2'000'000,3'000'000,false) &&
			HasBreakConfiguration(Clients[1],2'000'000,3'000'000,false); }),
			"authoritative joint disable publishes the break-result configuration to both clients");
		AddClient(503);
		Check(Until([&] { return ReadyCount()==3 && HasConfiguration(Clients[2],-0.4f,0.08f,-4,6,{1,0,3}) &&
			HasBreakConfiguration(Clients[2],2'000'000,3'000'000,false); }),
			"late third client receives current physics configuration and resolved optional references in its baseline");
		MechanismValue.Joint->SetEnabled(true);
		Check(Until([&] { return std::ranges::all_of(Clients,[](auto &Client) {
			return HasBreakConfiguration(Client,2'000'000,3'000'000,true); }); }),
			"server re-enable restores one current enabled configuration after the late baseline");
		auto NewTarget=std::make_shared<Attachment>(); NewTarget->SetName("ReplacementPinTarget");
		NewTarget->SetCFrame(CFrame(0,1,0)); NewTarget->SetParent(MechanismValue.Anchor);
		MechanismValue.Pin->SetTarget(NewTarget);
		Check(Until([&] { return std::ranges::all_of(Clients,[&](auto &Client) {
			return HasConfiguration(Client,-0.4f,0.08f,-4,6,{1,0,3},"ReplacementPinTarget"); }); }),
			"runtime soft attachment retargeting publishes target materialization and reference fixups to all clients");
		auto OldSourceId=MechanismValue.Joint->GetObjectId();
		MechanismValue.Root->Destroy();
		Check(Until([&] { return std::ranges::all_of(Clients,[](auto &Client) {
			return !Named<Folder>(Client.Session->GetClientDataModel(),"ReplicatedMechanism"); }); }) && HeldJoint->GetDestroyed(),
			"mechanism destruction retires each client's live object and attachment subtree");
		MechanismValue=AuthorMechanism(World,0.2f);
		for (auto &Client:Clients) {
			Client.Observed->ObservedArm=MechanismValue.Arm->GetObjectId();
			Client.Observed->LastReceivedPose.reset(); Client.Observed->LastReceivedSequence=0;
		}
		Check(MechanismValue.Joint->GetObjectId()!=OldSourceId && Until([&] { return std::ranges::all_of(Clients,[&](auto &Client) {
			return HasConfiguration(Client,0.2f,0.02f,-4,6,{1,0,3}); }); }),
			"reconstruction republishes fresh source identity with current valid configuration after teardown");
		Check(Named<JointConstraint>(FirstReplica,"ReplicatedServo")!=HeldJoint,
			"reconstruction cannot resurrect a previously destroyed client Instance");
		// Send a real encoded structural property update in the forbidden direction.
		// The ordinary server GameSession must reject it, never invoke ReplicaApplier.
		ReplicationFrame Forged{.Kind=ReplicationMessageKind::Incremental,.Epoch=ReplicationEpoch(1),
			.Sequence=ReliableReplicationSequence(1)};
		Forged.Operations.push_back({Forged.Epoch, PropertyReplicationUpdate{
			.Object=MechanismValue.Joint->GetObjectId(),.PropertyName="TargetPosition",.Value=WireFloat{0.75f}}});
		auto Bytes=EncodeReplicationFrame(Forged);
		Check(Bytes.has_value(),"forged direction test uses a valid bounded GRPL property update frame");
		auto Intent=MakeNetworkMessageIntent(*Clients[0].Session->GetPrimaryConnection(),DeliveryMode::ReliableOrdered,
			TrafficClass::StructuralReplication,ReliableReplicationOrder{ReliableReplicationSequence(1)},
			std::move(*Bytes),GameSessionConfiguration::DefaultLimits());
		Check(Intent && Clients[0].Transport->Send(*Intent).Succeeded(),"client-originated unauthorized structural update reaches transport");
		const auto RejectionsBefore=Server.GetMetrics().ProtocolRejects;
		Check(Until([&] { return ReadyCount()==2 && Server.GetMetrics().ProtocolRejects>RejectionsBefore; }) &&
			Near(MechanismValue.Joint->GetTargetPosition(),0.2f),
			"server rejects client-originated servo authority frame and terminates only its sending peer");
		MechanismValue.Joint->SetTargetPosition(-0.2f);
		Check(Until([&] { return HasConfiguration(Clients[1],-0.2f,0.02f,-4,6,{1,0,3}) &&
			HasConfiguration(Clients[2],-0.2f,0.02f,-4,6,{1,0,3}); }),
			"remaining peers continue authoritative physics configuration after one protocol offender disconnects");
		for (auto &Client:Clients) { Client.Session->Stop(); if (Client.Runtime) Client.Runtime->Destroy(); }
		Server.Stop(); ServerRuntime.Destroy();
		Check(Server.GetPeerIdentities().empty(),"terminal session teardown releases every physics peer");
		std::cout << "[Physics:MechanicalReplication] PASS checks=" << Checks << " transport=SimulatedNetwork peers=2+late1\n";
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Physics:MechanicalReplication] FAIL " << Error.what() << '\n'; return 1;
	}
}
