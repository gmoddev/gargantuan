// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "../../src/network/BlockGridPeer.hpp"
#include "../../src/network/GameSessionTestAccess.hpp"
#include "gargantuan/services/Players.hpp"
#include "RegionalGridFixture.hpp"
#include "BlockGridServiceTrace.hpp"
#include "../../src/runtime/RuntimeWorkDiagnostics.hpp"
#include "gargantuan/blockgrid/Edit.hpp"
#include "gargantuan/classes/Character.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/Player.hpp"
#include "gargantuan/Engine.hpp"
#include "gargantuan/Log.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/network/BlockGridStream.hpp"
#include "gargantuan/network/GameSession.hpp"
#include "gargantuan/network/ReplicaApplier.hpp"
#include "gargantuan/network/ReplicationCoordinator.hpp"
#include "gargantuan/network/SimulatedTransport.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/Renderer.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"
#if defined(GARGANTUAN_WITH_GNS)
#include "gargantuan/network/GameNetworkingSocketsTransport.hpp"
#endif

#include <array>
#include <chrono>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <thread>
using namespace gargantuan;
using namespace gargantuan::network;
using namespace std::chrono_literals;

namespace {
	void Require(bool Value, const char *Description) {
		if (!Value) throw std::runtime_error(Description);
	}
	std::shared_ptr<BlockGrid> Find(DataModel &World, std::string_view Name) {
		for (const auto &Node : World.GetDescendants())
			if (Node->GetName() == Name) return std::dynamic_pointer_cast<BlockGrid>(Node);
		return {};
	}
	std::shared_ptr<BlockGrid> Seed(std::shared_ptr<Instance> Parent, std::string Name, std::uint16_t Material, float Unit = 2) {
		auto Grid = std::make_shared<BlockGrid>();
		Grid->SetName(Name);
		Grid->SetCellSize(Unit);
		blockgrid::Field Field;
		const std::array Writes{blockgrid::Write{blockgrid::SingleCell({-3, 0, 1}), {Material, 0}}};
		Require(Field.Apply(Writes), "authoritative placement failed");
		Require(
			Field.DefineChannel({.Name = "private_score", .Kind = blockgrid::ChannelKind::UInt8, .Persistent = true}),
			"private channel"
		);
		Require(
			Field.DefineChannel({.Name = "powered", .Kind = blockgrid::ChannelKind::Bool, .RelevantPeers = true}),
			"public channel"
		);
		Grid->RestoreField(std::move(Field));
		Grid->SetParent(Parent);
		return Grid;
	}
	void CheckInstallationRaces(float Unit = 2) {
		auto Author = std::make_shared<DataModel>();
		auto Source = Seed(Author->GetService("Workspace"), "Placed", blockgrid::Stone, Unit);
		const auto Id = Source->GetObjectId();
		ReplicationCoordinator Coordinator(Author);
		const auto Baseline = Coordinator.AddPeer({1, 1}, ReplicationEpoch(1));
		ReplicaApplier Replica;
		Require(Baseline.Succeeded() && Replica.ApplyFrame(*Baseline.Frame).Succeeded(), "structural baseline failed");
		HeadlessRenderer View(Vector2(64,64));
		Engine ReplicaRuntime(std::dynamic_pointer_cast<DataModel>(Replica.GetReplicaRoot()), &View, nullptr,
			{.Mode = RuntimeMode::Offline, .AdmitSpatialContent = true});
		auto Shell = std::dynamic_pointer_cast<BlockGrid>(Replica.Resolve(Id));
		Require(Shell && Shell->IsReplicaMaterialization(), "missing replicated shell");
		Shell->SetCellSize(1);
		BlockGridPeer Out(true, 37, {}), In(false, 37, {});
		auto ResolveSource = [&](ObjectId Object) { return Object == Id ? Source : nullptr; };
		auto ResolveShell = [&](ObjectId Object) { return Object == Id ? Shell : nullptr; };
		std::vector<std::byte> Packet;
		auto Send = [&](const GridStreamMessage &M) {
			Packet = EncodeGridStream(M);
			return true;
		};
		auto Read = [&]() {
			auto M = DecodeGridStream(Packet);
			Require(M.has_value(), "failed to decode test packet");
			return *M;
		};
		In.Track(Id);
		In.Pump(ResolveShell, Send, 1);
		Out.Receive(Read(), ResolveSource, 1);
		Out.Pump(ResolveSource, Send, 2);
		auto Offer = Read();
		Require(Offer.Kind == GridStreamKind::Offer, "expected first offer");
		In.Receive(Offer, ResolveShell, 2);
		Out.Pump(ResolveSource, Send, 3);
		In.Receive(Read(), ResolveShell, 3);
		Packet.clear();
		In.Pump(ResolveShell, Send, 4);
		Require(Packet.empty() && !Shell->HasReplicaField(), "installed field at the wrong cell size");
		Source->SetCanQuery(false);
		Out.Pump(ResolveSource, Send, 5);
		Require(Read().Kind == GridStreamKind::Forget, "stale placement did not cancel");
		In.Receive(Read(), ResolveShell, 5);
		Offer.Kind = GridStreamKind::Installed;
		Out.Receive(Offer, ResolveSource, 5);
		Require(!Out.IsInstalled(Id, *Source), "late acknowledgement admitted stale placement");
		Shell->SetCellSize(Unit);
		Shell->SetCanQuery(false);
		Out.Pump(ResolveSource, Send, 6);
		In.Receive(Read(), ResolveShell, 6);
		Out.Pump(ResolveSource, Send, 7);
		In.Receive(Read(), ResolveShell, 7);
		In.Pump(ResolveShell, Send, 8);
		auto Ack = Read();
		if (Ack.Kind != GridStreamKind::Installed || !Shell->HasReplicaField()) {
			const auto Owner = WorldRoot::GetEffectiveWorld(*Shell);
			const auto Position = Shell->GetCFrame().Position;
			const std::array Required{Shell->GetObjectId()};
			const auto Proof = Owner ? Owner->PrepareSpatialDestination({Position,Position}, Required)
				: std::expected<SpatialDestinationReceipt,PhysicsOperationStatus>(std::unexpected(PhysicsOperationStatus::InvalidId));
			std::cerr << "[BlockGrid:Installation] Field=" << Shell->HasReplicaField() << " Frame=" << int(Ack.Kind)
				<< " HasWorld=" << bool(Owner) << " HasTerrain=" << bool(Owner && Owner->GetOwnedTerrain())
				<< " NativeStatus=" << int(Proof ? PhysicsOperationStatus::Success : Proof.error()) << '\n';
		}
		Require(Ack.Kind == GridStreamKind::Installed && Shell->HasReplicaField(), "fresh field did not install");
		auto Forged = Ack;
		Forged.Placement.Bytes[0] ^= 1;
		bool Rejected = false;
		try {
			Out.Receive(Forged, ResolveSource, 8);
		} catch (const std::invalid_argument &) {
			Rejected = true;
		}
		Require(Rejected && !Out.IsInstalled(Id, *Source), "changed placement digest was accepted");
		Forged=Ack;
		++Forged.Membership;
		Rejected=false;
		try { Out.Receive(Forged,ResolveSource,8); }
		catch (const std::invalid_argument&) { Rejected=true; }
		Require(Rejected && !Out.IsInstalled(Id,*Source),"changed native membership was accepted");
		Out.Receive(Ack, ResolveSource, 8);
		Require(Out.IsInstalled(Id, *Source), "verified current placement did not open");
		Source->SetCanCollide(false);
		Require(!Out.IsInstalled(Id, *Source), "changing only collision retained an old receipt");
		Out.Pump(ResolveSource, Send, 9);
		auto Updated = Read();
		Require(Updated.Revision == Ack.Revision && Updated.Prefix == Updated.Size, "stationary field bytes resent");
		In.Receive(Updated, ResolveShell, 9);
		Shell->SetCanCollide(false);
		In.Pump(ResolveShell, Send, 10);
		Out.Receive(Read(), ResolveSource, 10);
		Require(Out.IsInstalled(Id, *Source), "collision-only update did not install");
		bool Removed{};
		const auto RemoveAtPose=Shell->GetPropertyChangedSignal("CFrame")->Once([&](auto) {
			Removed=true;
			In.Forget(Id);
		});
		Source->SetCFrame(CFrame(4,2,0));
		Out.Pump(ResolveSource,Send,11);
		In.Receive(Read(),ResolveShell,11);
		Packet.clear();
		In.Pump(ResolveShell,Send,12);
		Require(Removed && Packet.empty() && !Shell->HasReplicaField() && !Shell->GetAssemblyProjection(),
			"retiring a moving shell from its pose callback retained content or acknowledged its installation");
		RemoveAtPose->Disconnect();
		Out.Forget(Id);
		Require(!Out.IsInstalled(Id, *Source), "retirement retained the installation");
		ReplicaRuntime.Destroy();
	}
#include "PairedGridStream.inl"
#include "ControllerGridStream.inl"
	void EditServiceGrid(const std::shared_ptr<DataModel> &World, const std::shared_ptr<BlockGrid> &Grid, unsigned Revision) {
		blockgrid::PackedWrite Patch{.Destination = {{0, 0, 0}, {16, 16, 32}}};
		for (unsigned I = 0; I < 8192; ++I)
			Patch.Values.push_back({(I + Revision) % 2 ? blockgrid::Stone : blockgrid::Brick,
				static_cast<std::uint8_t>((I + Revision) % 24)});
		auto Change = std::make_shared<blockgrid::EditRequest>();
		Change->Commands.emplace_back(std::move(Patch));
		Require(MutationGateway{}.Apply(SubmitBlockGridEditCommand{Grid->GetObjectId(), World->GetObjectId(), Change},
			ScriptSecurityContext::CoreTrusted()).Succeeded(), "service patch rejected");
	}
#include "ProjectionWorkload.inl"
	// The two endpoint values distinguish every edit in this test. Check
	// them after each client step, then verify the full field at each barrier.
	struct GridDeliveryTrace {
		struct Edit {
			std::uint64_t At{}, Tick{};
			blockgrid::Block First, Last;
			std::array<std::uint64_t, 3> Delay{}, Steps{};
		};
		std::array<Edit, 16> Edits{};
		std::array<std::shared_ptr<BlockGrid>, 3> Replicas;
		void Changed(unsigned Revision, const BlockGrid &Grid, std::uint64_t Tick) {
			Edits.at(Revision) = {runtime_detail::PublicationLatencyNow(), Tick,
				Grid.GetField().Get({0, 0, 0}), Grid.GetField().Get({15, 15, 31})};
		}
		void Observe(std::uint64_t Tick) {
			for (std::size_t I = 0; I < Replicas.size(); ++I) {
				const auto &Replica = Replicas[I];
				if (!Replica || !Replica->HasReplicaField()) continue;
				const auto &Field = Replica->GetField();
				for (auto &Entry : Edits) {
					if (!Entry.At || Entry.Delay[I] || Field.Get({0, 0, 0}) != Entry.First ||
						Field.Get({15, 15, 31}) != Entry.Last) continue;
					Entry.Delay[I] = runtime_detail::PublicationLatencyNow() - Entry.At;
					Entry.Steps[I] = Tick - Entry.Tick;
				}
			}
		}
		void Report(bool NoEdits) const {
			if (NoEdits) {
				for (unsigned R = 1; R < 15; ++R)
					Require(!Edits[R].At, "unexpected edit during ordinary movement");
			} else {
				Require(Edits[3].Delay[1] && Edits[6].Delay[0] && Edits[6].Delay[1], "final edit missed its destination");
			}
			Require(Edits[15].Delay[0] && Edits[15].Delay[2], "reconnect missed its edit");
			for (std::size_t R = 1; R < Edits.size(); ++R) {
				const auto &Entry = Edits[R];
				if (!Entry.At) continue;
				std::cout << "[Network:ServiceEdit] revision=" << R << " at=" << Entry.At << " fast=" << Entry.Delay[0]
					<< " slow=" << Entry.Delay[1] << " fresh=" << Entry.Delay[2] << " fastTicks=" << Entry.Steps[0]
					<< " slowTicks=" << Entry.Steps[1] << " freshTicks=" << Entry.Steps[2] << '\n';
			}
		}
	};
	void CheckService(std::string_view Mode) {
		const bool NoEdits = Mode == "--service-ordinary-gns";
		const bool Steady = Mode == "--service-steady-gns";
		const bool Socket = Mode != "--service", Native = Steady || Mode == "--service-trace-gns";
		const bool Paced = NoEdits || Steady || Mode == "--service-paced-gns", FastRate = Mode == "--service-headroom-gns";
		const bool Drain = Steady || FastRate || Mode == "--service-drain-gns";
		BootstrapNativeRuntimeSchema();
		auto Sim = SimulatedNetwork::Create({.BaseLatency = 1ms});
		auto Transport = [&]() -> std::shared_ptr<IGameTransport> {
#if defined(GARGANTUAN_WITH_GNS)
			if (Socket) {
				GameNetworkingSocketsTransportConfiguration Config;
				if (FastRate) Config.SendRate = 16 * 1024 * 1024;
				return std::make_shared<GameNetworkingSocketsTransport>(Config);
			}
#endif
			if (Socket) throw std::runtime_error("GNS unavailable");
			return Sim->CreateTransport();
		};
		const TransportEndpoint Endpoint{"127.0.0.1", 36736};
		auto Limits = GameSessionConfiguration::DefaultLimits();
		Limits.MaximumReliableMessageBytes = Limits.MaximumSendBytesPerTick = 24 * 1024;
		Limits.MaximumMessagesPerTick = 16;
		auto World = std::make_shared<DataModel>();
		auto Space = World->GetService("Workspace");
		auto Ground = std::make_shared<Part>();
		Ground->SetAnchored(true);
		Ground->SetSize({1024, 1, 1024});
		Ground->SetParent(Space);
		auto Grid = Seed(Space, "ServiceGrid", blockgrid::Stone);
		Grid->SetCanCollide(false);
		Grid->SetCFrame(CFrame(256, 0, 0));
		HeadlessRenderer ServerView(Vector2(64, 64));
		Engine Runtime(World, &ServerView, nullptr, {.Mode = RuntimeMode::NetworkServer, .AdmitSpatialContent = true});
		Runtime.ProcessService->Alive = true;
		auto Link = std::make_shared<blockgrid::test::ServiceTransport>(Transport());
		auto &[Fast, Slow, Fresh] = Link->Peers;
		if (Native) Fast.Timing = std::make_unique<blockgrid::test::NativeTiming>();
		GameSession Server(Link, {.Role = GameSessionRole::Server, .Endpoint = Endpoint,
			.Limits = Limits, .SpatialContent = true}, &Runtime);
		struct Client {
			HeadlessRenderer View{Vector2(64, 64)};
			std::unique_ptr<Engine> Game;
			std::unique_ptr<GameSession> Session;
		};
		std::array<Client, 3> Clients;
		Require(Server.Start().Succeeded(), "start service listener");

		constexpr int Ordinary = 32, Mixed = 96;
		std::uint64_t Tick = 0;
		int Sample = -1;
		GridDeliveryTrace Delivery;
		auto Change = [&](unsigned Revision) {
			EditServiceGrid(World, Grid, Revision);
			Delivery.Changed(Revision, *Grid, Tick);
		};
		using Clock = std::chrono::steady_clock;
		constexpr auto Interval = 16'666'667ns;
		std::optional<Clock::time_point> DrainDeadline;
		auto Advance = [&] {
			if (DrainDeadline) std::this_thread::sleep_until(*DrainDeadline += Interval);
			++Tick;
			for (auto &Peer : Link->Peers) Peer.Begin(Tick, Sample);
			if (!Socket) {
				Require(Sim->Advance(16ms), "advance simulated time");
				Sim->Pump();
			}
			runtime_detail::WorkSample Work{};
			{
				runtime_detail::WorkCapture Capture(&Work);
				(void)Server.Poll();
			}
			for (std::size_t I = 0; I < Clients.size(); ++I) {
				if (I == 1 && Sample >= Ordinary && (Sample - Ordinary) % 4) continue;
				if (Clients[I].Session) Link->Peers[I].Poll(*Clients[I].Session);
			}
			{
				runtime_detail::WorkCapture Capture(&Work);
				Server.Step(Tick);
			}
			for (auto &Value : Clients) {
				if (!Value.Session || Value.Session->GetStatus() == GameSessionStatus::Closed) continue;
				Value.Session->Step(Tick);
				if (Value.Game) Value.Game->Step();
				if (Value.Session->GetStatus() == GameSessionStatus::Failed)
					throw std::runtime_error("client failure " + Value.Session->GetFailure());
			}
			Delivery.Observe(Tick);
			Runtime.Step();
			if (Server.GetStatus() == GameSessionStatus::Failed)
				throw std::runtime_error("server failure " + Server.GetFailure());
			if (Sample >= 0) {
				std::uint64_t Oldest = 0;
				for (const auto &Producer : Work.Producers) Oldest = std::max(Oldest, Producer.ServiceAgeMaximumNanoseconds);
				const auto &Step = Work[static_cast<std::size_t>(runtime_detail::WorkPhase::SessionStep)];
				std::cout << "[Network:ServiceTick] i=" << Sample << " stepNs=" << Step.Nanoseconds << " oldestNs=" << Oldest
					<< " fast=" << Fast.Bytes << " slow=" << Slow.Bytes << " fastCount=" << Fast.Messages
					<< " slowCount=" << Slow.Messages << " fastGrid=" << Fast.GridBytes << " slowGrid=" << Slow.GridBytes
					<< " blocked=" << Slow.Blocked << " queued=" << Server.GetMetrics().SchedulerQueuedReliableBytes << '\n';
			}
			if (Socket && !DrainDeadline && (!Paced || Sample < Ordinary)) std::this_thread::sleep_for(3ms);
		};
		auto Wait = [&](auto Done, const char *Reason) {
			for (int I = 0; I < 500 && !Done(); ++I) Advance();
			Require(Done(), Reason);
		};
		// A server-owned camera grant makes all edited pages relevant, independent
		// of the controller's separate motion window around the origin.
		const std::array Focus{glm::vec3(264.5f, 8.5f, 8.5f), glm::vec3(264.5f, 8.5f, 48.5f)};
		auto Join = [&](std::size_t Index) {
			auto &Value = Clients[Index];
			auto &Peer = Link->Peers[Index];
			Value.Session = std::make_unique<GameSession>(Transport(), GameSessionConfiguration{
				.Role = GameSessionRole::Client, .Endpoint = Endpoint, .Limits = Limits,
				.ClientNonce = 100 + Index, .SpatialContent = true});
			Require(Value.Session->Start().Succeeded(), "start service client");
			Wait([&] { return Value.Session->GetStatus() == GameSessionStatus::Accepted; }, "service handshake");
			Value.Game = std::make_unique<Engine>(Value.Session->GetClientDataModel(), &Value.View, nullptr,
				EngineProviderConfiguration{.Mode = RuntimeMode::NetworkClient, .AdmitSpatialContent = true});
			Value.Game->ProcessService->Alive = true;
			Require(Value.Session->AttachClientRuntime(*Value.Game), "attach service client");
			Wait([&] {
				auto Replica = Find(*Value.Game->DataModel, "ServiceGrid");
				return Replica && Replica->HasReplicaField() && std::ranges::any_of(Server.GetPeerIdentities(),
					[&](const auto &Id) { return Id.Connection == Peer.Server && Id.Ready && Id.Nonce == 100 + Index; });
			}, "missing service identity or grid");
			Require(Peer.Local == Value.Session->GetPrimaryConnection(), "client identity mismatch");
			Delivery.Replicas[Index] = Find(*Value.Game->DataModel, "ServiceGrid");
			if (Index != 0) Require(Server.SetTrustedReplicationFocus(Peer.Server, Focus), "service focus rejected");
		};
		auto Converge = [&](std::size_t Index) {
			const auto Expected = blockgrid::Encode(Grid->GetField(), blockgrid::DataProfile::RelevantPeers);
			const auto Barrier = Link->Peers[Index].Accepted;
			Wait([&] {
				auto Replica = Find(*Clients[Index].Game->DataModel, "ServiceGrid");
				return Replica && Replica->HasReplicaField() && Link->Peers[Index].Delivered >= Barrier &&
					Replica->GetField().GetOccupiedCount() == Grid->GetField().GetOccupiedCount() &&
					blockgrid::Encode(Replica->GetField(), blockgrid::DataProfile::RelevantPeers) == Expected;
			}, "ordered messages or current grid did not converge");
			Find(*Clients[Index].Game->DataModel, "ServiceGrid")->RequireReplicaCoverage({{0, 0, 0}, {16, 16, 32}});
		};

		Join(0);
		Join(1);
		for (int I = 0; I < 24; ++I) Advance();
		auto FastPlayer = Server.GetAcceptedPlayer(Fast.Server);
		Require(FastPlayer && FastPlayer->GetCharacter(), "missing authoritative Character");
		auto Owner = FastPlayer->GetCharacter().value();
		auto Move = [&](ButtonState State) {
			(void)Clients[0].Game->ProcessEvent(KeyEvent{
				.Device = {1}, .Physical = PhysicalKey::W, .Logical = LogicalKey::W, .State = State});
		};
		Move(ButtonState::Pressed);
		for (int I = 0; I < 12; ++I) Advance();
		for (Sample = 0; Sample < Ordinary; ++Sample) Advance();
		// Cumulative 60 Hz targets apply only to each mixed phase. Connection,
		// warmup and drain keep the original fixture cadence. Never skip a tick.
		auto StartTraffic = [&] {
			Fast.Traffic = Slow.Traffic = {};
			return runtime_detail::PublicationLatencyNow();
		};
		auto EndTraffic = [&](const char *Window, std::uint64_t Start) {
			const auto Duration = runtime_detail::PublicationLatencyNow() - Start;
			Fast.Traffic.Report(std::cout, Window, "fast", Duration);
			Slow.Traffic.Report(std::cout, Window, "slow", Duration);
		};
		auto Exercise = [&](int First) {
			const auto From = Owner->GetPosition();
			const auto Sent = Fast.MotionSent;
			std::size_t FastPeak = 0, SlowPeak = 0;
			using Access = network::detail::GameSessionTestAccess;
			const auto Local = Paced ? Clients[0].Game->Players->GetLocalPlayer().value()->GetCharacter().value() : nullptr;
			const auto Horizontal = [](glm::vec3 Delta) { return glm::length(glm::vec2(Delta.x, Delta.z)); };
			auto Due = Paced ? Clock::now() : Clock::time_point{};
			for (Sample = First; Sample < First + Mixed; ++Sample) {
				glm::vec3 Authority{}, Replica{}, Presentation{};
				std::uint64_t Commands = 0;
				bool Missed = false;
				Clock::time_point Begin;
				if (Paced) {
					Due += Interval;
					Missed = Clock::now() > Due;
					std::this_thread::sleep_until(Due);
					Begin = Clock::now();
					Authority = Owner->GetPosition();
					Replica = Local->GetPosition();
					Presentation = Local->GetPresentationCFrame().Position;
					Commands = Access::GetCharacterMetrics(Server).CommandsAccepted;
				}
				if (!NoEdits && Sample % 32 == 0) Change(static_cast<unsigned>(Sample) / 32);
				Advance();
				if (Paced) {
					const auto End = Clock::now();
					const auto Ns = [](auto Elapsed) { return std::chrono::duration_cast<std::chrono::nanoseconds>(Elapsed).count(); };
					std::cout << "[Network:ServicePace] i=" << Sample << " missed=" << Missed << " lateNs=" << Ns(Begin - Due)
						<< " beginNs=" << Ns(Begin.time_since_epoch()) << " endNs=" << Ns(End.time_since_epoch())
						<< " overrun=" << (End > Due + Interval)
						<< " commands=" << Access::GetCharacterMetrics(Server).CommandsAccepted - Commands
						<< " server=" << Horizontal(Owner->GetPosition() - Authority)
						<< " client=" << Horizontal(Local->GetPosition() - Replica)
						<< " presentation=" << Horizontal(Local->GetPresentationCFrame().Position - Presentation) << '\n';
				}
				FastPeak = std::max(FastPeak, Fast.GridBytes);
				SlowPeak = std::max(SlowPeak, Slow.GridBytes);
			}
			Sample = -1;
			const auto Delta = Owner->GetPosition() - From;
			const auto Distance = glm::length(glm::vec2(Delta.x, Delta.z));
			Require(Distance > .25f && Fast.MotionSent > Sent, "movement or state publication stalled");
			// Keep the same movement, focus, slow reader and clock in the no-edit control.
			if (NoEdits) {
				Require(Fast.Traffic.Literal < MaximumGridStreamFragment && Slow.Traffic.Literal < MaximumGridStreamFragment,
					"ordinary movement unexpectedly received bulk traffic");
			} else {
				// A transport may pace one large update across several fragments.
				Require(Slow.Traffic.Literal >= 3 * MaximumGridStreamFragment &&
					(First == Ordinary ? Fast.Traffic.Literal < MaximumGridStreamFragment :
						Fast.Traffic.Literal >= 3 * MaximumGridStreamFragment), "bulk audience mismatch");
			}
			if (!Socket || FastRate) Require(SlowPeak >= MaximumGridStreamFragment &&
				(FastPeak >= MaximumGridStreamFragment) == (First != Ordinary), "unpaced grid fragment was reduced");
			Wait([&] { return Fast.MotionCount == Fast.MotionSent; }, "missing unaffected state callback");
			return Distance;
		};
		Slow.BlocksLeft = Socket ? 0 : 4;
		const auto AloneStart = StartTraffic();
		const auto Independent = Exercise(Ordinary);
		Require(Slow.Blocks == (Socket ? 0u : 4u) && Slow.Recovered == (Socket ? 0u : 1u),
			"blocked grid was not retried exactly once per step and recovered");
		Converge(1);
		EndTraffic("independent", AloneStart);
		Require(Server.SetTrustedReplicationFocus(Fast.Server, Focus), "shared service focus rejected");
		Converge(0);
		const auto TogetherStart = StartTraffic();
		const auto Shared = Exercise(Ordinary + Mixed);
		Move(ButtonState::Released);
		Converge(0);
		Converge(1);
		EndTraffic("shared", TogetherStart);
		if (Drain) {
			// Admit the next edit only after both clients have verified the previous one.
			// Keep the traced steady run at 60 Hz throughout the eight barriers.
			if (Steady) DrainDeadline = Clock::now();
			const auto Start = StartTraffic();
			for (unsigned Revision = 7; Revision < 15; ++Revision) {
				Change(Revision);
				Converge(0);
				Converge(1);
				Require(Delivery.Edits[Revision].Delay[0] && Delivery.Edits[Revision].Delay[1], "grid delivery starved");
			}
			EndTraffic("drain", Start);
			DrainDeadline.reset();
		}
		const auto Prior = Find(*Clients[1].Game->DataModel, "ServiceGrid");
		Delivery.Replicas[1].reset();
		Slow.Stopping = true;
		Clients[1].Session->Stop();
		Clients[1].Game->Destroy();
		Wait([&] { return Slow.Closed && !Server.GetAcceptedPlayer(Slow.Server); }, "old peer remained live");
		Require(!Prior->HasReplicaField(), "retired client retained a replica");
		Join(2);
		Require(Fresh.Server != Slow.Server && !Server.GetAcceptedPlayer(Slow.Server), "reconnect reused a live identity");
		Change(15);
		Converge(0);
		Converge(2);
		Require(!Prior->HasReplicaField() && Clients[1].Session->GetStatus() == GameSessionStatus::Closed,
			"stale replica callback after rejoin");
		Require(Fast.MotionCount && Fast.MotionCount == Fast.MotionSent, "unaffected peer missed a measured state");
		const auto Metrics = Server.GetMetrics();
		Require(!Metrics.ProtocolRejects && !Metrics.RejectedHandshakes && Metrics.PlayersCreated == 3 &&
			Metrics.PlayersRemoved == 1 && Server.GetPeerIdentities().size() == 2, "unexpected session loss");
		Delivery.Report(NoEdits);
		for (std::size_t I = 0; I < Fast.MotionCount; ++I) {
			const auto &Motion = Fast.Motion[I];
			std::cout << "[Network:ServiceMotion] i=" << Motion.Sample << " ticks=" << Motion.Ticks << " ns=" << Motion.Ns << " callback=" << Motion.Callback << '\n';
		}
		if (Fast.Timing) Fast.Timing->Report(std::cout, Fast.Local, Fast.MotionCount);
		const auto Stale = Clients[0].Session->GetMetrics().ClientCharacterStaleStatesDropped;
		Delivery.Replicas = {};
		Fast.Stopping = Fresh.Stopping = true;
		Clients[0].Session->Stop();
		Clients[2].Session->Stop();
		Wait([&] { return Server.GetPeerIdentities().empty() && Server.GetMetrics().PlayersRemoved == 3; },
			"incomplete final peer teardown");
		std::cout << "[Network:ServiceGate] gns=" << Socket << " bytes=" << Limits.MaximumSendBytesPerTick
			<< " count=" << Limits.MaximumMessagesPerTick << " blocks=" << Slow.Blocks << " recoveryNs=" << Slow.RecoveryNs
			<< " motion=" << Fast.MotionCount << " independent=" << Independent << " shared=" << Shared
			<< " fastGrids=" << Fast.Grids
			<< " slowGrids=" << Slow.Grids << " newGrids=" << Fresh.Grids << " reliable="
			<< Fast.Delivered + Slow.Delivered + Fresh.Delivered << " stale=" << Stale
			<< " afterStops=" << Fast.RejectedAfterStop + Slow.RejectedAfterStop + Fresh.RejectedAfterStop << '\n';
		Server.Stop();
		Clients[0].Game->Destroy();
		Clients[2].Game->Destroy();
		Runtime.Destroy();
	}

	void Run(bool Socket) {
		BootstrapNativeRuntimeSchema();
	for (const float Unit : {2.f, 3.f, 4.f}) CheckInstallationRaces(Unit);
		CheckPairedInstallations();
		CheckControllerGridStream();
		auto Sim = SimulatedNetwork::Create({.BaseLatency = 1ms});
		auto Transport = [&]() -> std::shared_ptr<IGameTransport> {
#if defined(GARGANTUAN_WITH_GNS)
			if (Socket) return std::make_shared<GameNetworkingSocketsTransport>();
#endif
			if (Socket) throw std::runtime_error("GNS unavailable");
			return Sim->CreateTransport();
		};
		const TransportEndpoint Endpoint{"127.0.0.1", 36735};
		const auto Limits = GameSessionConfiguration::DefaultLimits();
		auto World = std::make_shared<DataModel>();
		auto Space = std::dynamic_pointer_cast<Workspace>(World->GetService("Workspace"));
		auto Interior = std::make_shared<SpatialRegion>();
		Interior->SetName("Interior");
		Interior->SetParent(Space);
		auto Outside = Seed(Space, "ExteriorGrid", blockgrid::Stone);
		auto Inside = Seed(Interior, "InteriorGrid", blockgrid::Brick);
		auto Large=std::make_shared<BlockGrid>();
		Large->SetName("LargeGrid"); Large->SetCanCollide(false);
		Large->RestoreField(blockgrid::test::LargePublicField());
		Large->SetParent(Space);
		HeadlessRenderer ServerView(Vector2(64, 64)), ViewA(Vector2(64, 64)), ViewB(Vector2(64, 64));
		Engine ServerRuntime(
			World, &ServerView, nullptr, {.Mode = RuntimeMode::NetworkServer, .AdmitSpatialContent = true}
		);
		ServerRuntime.ProcessService->Alive = true;
		bool GrantInterior = false;
		GameSession Server(
			Transport(),
			{.Role = GameSessionRole::Server,
			 .Endpoint = Endpoint,
			 .Limits = Limits,
			 .SpatialContent = true,
			 .ResolveInitialSpatialAudience =
				 [&](const Player &) { return GrantInterior ? Interior->GetObjectId() : ObjectId{}; }},
			&ServerRuntime
		);
		GameSessionConfiguration ClientConfig{
			.Role = GameSessionRole::Client, .Endpoint = Endpoint, .Limits = Limits, .SpatialContent = true
		};
		GameSession A(Transport(), ClientConfig), B(Transport(), ClientConfig);
		std::unique_ptr<Engine> ClientA, ClientB;
		bool StartedB = false;
		std::uint64_t Tick{};
		auto Exchange = [&] {
			if (!Socket) {
				(void)Sim->Advance(10ms);
				Sim->Pump();
			}
			(void)Server.Poll();
			(void)A.Poll();
			if (StartedB) (void)B.Poll();
			Server.Step(++Tick);
			A.Step(Tick);
			if (StartedB) B.Step(Tick);
			if (Socket) std::this_thread::sleep_for(3ms);
		};
		auto Wait = [&](auto Predicate, const char *Failure) {
			for (int I = 0; I < 500; ++I) {
				if (Predicate()) return;
				Exchange();
				if (A.GetStatus() == GameSessionStatus::Failed || B.GetStatus() == GameSessionStatus::Failed) break;
			}
			if (!Predicate()) {
				std::cerr << "[BlockGrid:Session] tick=" << Tick << " server=" << static_cast<int>(Server.GetStatus())
						  << " first=" << static_cast<int>(A.GetStatus())
						  << " second=" << static_cast<int>(B.GetStatus())
						  << " players=" << Server.GetMetrics().PlayersCreated
						  << " accepted=" << Server.GetMetrics().AcceptedPeers << " ServerError=" << Server.GetFailure()
						  << " FirstError=" << A.GetFailure() << " SecondError=" << B.GetFailure() << '\n';
				throw std::runtime_error(Failure);
			}
		};
		auto Attach = [&](GameSession &Session, HeadlessRenderer &View, std::unique_ptr<Engine> &Runtime) {
			Wait(
				[&] { return Session.GetStatus() == GameSessionStatus::Accepted; },
				"client did not complete trusted spatial bootstrap"
			);
			Runtime = std::make_unique<Engine>(
				Session.GetClientDataModel(),
				&View,
				nullptr,
				EngineProviderConfiguration{.Mode = RuntimeMode::NetworkClient, .AdmitSpatialContent = true}
			);
			Runtime->ProcessService->Alive = true;
			Require(Session.AttachClientRuntime(*Runtime), "spatial runtime attachment failed");
		};
		Require(Server.Start().Succeeded() && A.Start().Succeeded(), "start first peer");
		Attach(A, ViewA, ClientA);
		Wait([&] { auto G=Find(*ClientA->DataModel,"LargeGrid"); return G && G->HasReplicaField() &&
			G->GetField().FindDefinitionId("project:near").has_value(); },"large source failed to stream the initial window");
		auto LargeReplica=Find(*ClientA->DataModel,"LargeGrid");
		const auto LargeId=LargeReplica->GetObjectId();
		auto Covered=[&](blockgrid::Cell P) {
			try { LargeReplica->RequireReplicaCoverage(blockgrid::SingleCell(P)); return true; }
			catch (const std::runtime_error&) { return false; }
		};
		const blockgrid::Cell Near{12,12,12},Far{84,52,52};
		Require(Covered(Near) && !Covered(Far) && LargeReplica->GetField().GetValue(Near,0)==17 &&
			LargeReplica->GetField().Get(Near).Orientation==11 && LargeReplica->GetField().GetChannelCount()==1 &&
			!LargeReplica->GetField().FindDefinitionId("project:distant"),"large replica included distant or private data");
		const auto Peers=Server.GetPeerIdentities();
		Require(Peers.size()==1,"large fixture requires one subscribed exterior peer");
		const std::array FocusFar{glm::vec3(84.5f,52.5f,52.5f)};
		Require(Server.SetTrustedReplicationFocus(Peers.front().Connection,FocusFar),"server rejected trusted grid interest");
		Wait([&] { return Covered(Far) && !Covered(Near) && LargeReplica->GetField().FindDefinitionId("project:distant").has_value(); },
			"moved interest retained the old window or missed the new one");
		Require(LargeReplica->GetObjectId()==LargeId && LargeReplica->GetField().Get(Far).Orientation==9 &&
			!LargeReplica->GetField().FindDefinitionId("project:near"),"window movement replaced grid identity or retained its old schema");
		auto Clear=std::make_shared<blockgrid::EditRequest>();
		Clear->Writes.push_back({blockgrid::SingleCell(Far),{}});
		Require(MutationGateway{}.Apply(SubmitBlockGridEditCommand{Large->GetObjectId(),World->GetObjectId(),Clear},
			ScriptSecurityContext::CoreTrusted()).Succeeded(),"large far-cell deletion failed");
		Wait([&] { return Covered(Far) && !LargeReplica->GetField().Get(Far).Definition &&
			!LargeReplica->GetField().FindDefinitionId("project:distant"); },"large deletion or last-use schema retirement failed");
		const std::array MultiFocus{glm::vec3(12.5f),FocusFar.front()};
		Require(Server.SetTrustedReplicationFocus(Peers.front().Connection,MultiFocus),"server rejected independent interests");
		Wait([&] { return Covered(Far) && Covered(Near) && LargeReplica->GetField().GetValue(Near,0)==17; },
			"independent origins did not converge in one grid");
		const std::array ResetFocus{glm::vec3(0)};
		Require(Server.SetTrustedReplicationFocus(Peers.front().Connection,ResetFocus),"server rejected initial interest");
		Wait([&] { return Covered(Near) && !Covered(Far); },"retired distant coverage still admitted reads");
		GrantInterior = true;
		Require(B.Start().Succeeded(), "start second peer");
		StartedB = true;
		Attach(B, ViewB, ClientB);
		auto Received = [&](Engine &Runtime, std::string_view Name, std::uint16_t Expected) {
			auto Grid = Find(*Runtime.DataModel, Name);
			return Grid && Grid->HasReplicaField() && Grid->GetField().Get({-3, 0, 1}).Definition == Expected;
		};
		Wait(
			[&] {
				return Received(*ClientA, "ExteriorGrid", blockgrid::Stone) &&
					   Received(*ClientB, "InteriorGrid", blockgrid::Brick);
			},
			"scoped native baseline failed"
		);
		Require(
			!Find(*ClientA->DataModel, "InteriorGrid") && !Find(*ClientB->DataModel, "ExteriorGrid") &&
				!Find(*ClientB->DataModel,"LargeGrid"),
			"incorrect audience"
		);
		auto Replica = Find(*ClientA->DataModel, "ExteriorGrid");
		Require(
			Replica->GetCellSize() == 2 && Replica->GetField().GetChannelCount() == 1 &&
				Replica->GetField().GetChannel(0).Spec.Name == "powered",
			"transform sizing or public channel projection failed"
		);
		auto Request = std::make_shared<blockgrid::EditRequest>();
		Request->Writes.push_back({blockgrid::SingleCell({-3, 0, 1}), {blockgrid::Brick, 0}});
		MutationGateway Gateway;
		Require(
			Gateway
				.Apply(
					SubmitBlockGridEditCommand{Outside->GetObjectId(), World->GetObjectId(), Request},
					ScriptSecurityContext::CoreTrusted()
				)
				.Succeeded(),
			"server patch failed"
		);
		Wait([&] { return Received(*ClientA, "ExteriorGrid", blockgrid::Brick); }, "public delta failed");
		Require(Received(*ClientB, "InteriorGrid", blockgrid::Brick), "unrelated domain changed");
		auto Motion = [&](bool Dynamic) {
			auto Edit = std::make_shared<blockgrid::EditRequest>();
			Edit->ExpectedRevision = Outside->GetBlockRevision();
			Edit->Motion = blockgrid::MotionEdit{Dynamic};
			Require(
				Gateway
					.Apply(
						SubmitBlockGridEditCommand{Outside->GetObjectId(), World->GetObjectId(), Edit},
						ScriptSecurityContext::CoreTrusted()
					)
					.Succeeded(),
				"server assembly transition failed"
			);
		};
		Motion(true);
		Wait([&] { return Replica->GetMotionMode() == "Dynamic"; }, "projected body did not activate");
		const auto Initial = Replica->GetAssemblyProjection();
		Require(
			Initial && Initial->Dynamic && std::abs(Initial->Mass - 8.f) < .001f && !Replica->IsDynamicAssembly(),
			"replica mass did not match the server-owned two-stud cube"
		);
		const auto Bytes = blockgrid::Encode(Replica->GetField());
		for (unsigned I = 0; I < 20; ++I) {
			Space->StepPhysics(1. / 60, std::nullopt);
			Exchange();
		}
		const auto Last = Outside->GetAssemblyProjection();
		Require(Last && Last->Revision > Initial->Revision, "native assembly did not move");
		Wait(
			[&] {
				const auto Applied = Replica->GetAssemblyProjection();
				return Applied && Applied->Revision == Last->Revision &&
					   Applied->Pose.Position == Last->Pose.Position &&
					   Applied->LinearVelocity == Last->LinearVelocity && Applied->LocalInertia == Last->LocalInertia;
			},
			"normal GameSession lost body state or pose"
		);
		Require(
			!Replica->ApplyReplicaAssemblyProjection(*Initial) &&
				Replica->GetCFrame().Position == Last->Pose.Position && blockgrid::Encode(Replica->GetField()) == Bytes,
			"old receipt rewound the body or motion changed cell data"
		);
		Motion(false);
		Wait(
			[&] { return Replica->GetMotionMode() == "Static" && Replica->GetAssemblyProjection()->Mass == 0.f; },
			"relevant replica did not retire dynamic state"
		);
		Outside->SetSpatialRegion(Interior);
		Wait([&] { return !Find(*ClientA->DataModel,"ExteriorGrid") && Received(*ClientB,"ExteriorGrid",blockgrid::Brick); },
			"cross-chart assignment failed to retire the old audience and install the new grid");
		Require(Replica->GetDestroyed() || !Replica->HasReplicaField(),"detached grid shell retained its installed pages");
		Outside->SetSpatialRegion(std::nullopt);
		Wait([&] { return Received(*ClientA,"ExteriorGrid",blockgrid::Brick) && !Find(*ClientB->DataModel,"ExteriorGrid"); },
			"returning grid shell did not acquire a fresh subscription");
		const auto Returning=Find(*ClientA->DataModel,"ExteriorGrid");
		const auto CloseOnField=Returning->GetPropertyChangedSignal("BlockRevision")->Once([&](auto) {
			A.Stop();
		});
		Request=std::make_shared<blockgrid::EditRequest>();
		Request->Writes.push_back({blockgrid::SingleCell({-3,0,1}),{blockgrid::Stone,0}});
		Require(Gateway.Apply(SubmitBlockGridEditCommand{Outside->GetObjectId(),World->GetObjectId(),Request},
			ScriptSecurityContext::CoreTrusted()).Succeeded(),"final exterior edit failed");
		Wait([&] { return A.GetStatus()==GameSessionStatus::Closed; },"field publication did not close its session");
		Require(!Returning->HasReplicaField() && B.GetStatus()==GameSessionStatus::Ready && Received(*ClientB,"InteriorGrid",blockgrid::Brick),
			"field callback retained a retired installation or interrupted the other player");
		CloseOnField->Disconnect();
		const auto InteriorReplica=Find(*ClientB->DataModel,"InteriorGrid");
		const auto CloseOnConfiguration=InteriorReplica->GetPropertyChangedSignal("Visible")->Once([&](auto) {
			B.Stop();
		});
		Inside->SetVisible(false);
		Wait([&] { return B.GetStatus()==GameSessionStatus::Closed; },"configuration publication did not close its session");
		Require(!InteriorReplica->HasReplicaField(),"configuration callback retained a retired installation");
		CloseOnConfiguration->Disconnect();
		Server.Stop();
		ClientA->Destroy();
		ClientB->Destroy();
		ServerRuntime.Destroy();
	}
}
int main(int Count, char **Arguments) {
	SDL_SetLogOutputFunction(
		[](void *, int, SDL_LogPriority, const char *Text) { std::cerr << Text << '\n'; }, nullptr
	);
	SDL_SetLogPriority(LogCategory::App, SDL_LOG_PRIORITY_WARN);
	try {
		const auto Mode = Count == 2 ? std::string_view(Arguments[1]) : std::string_view{};
		if (Mode == "--projection") {
			BootstrapNativeRuntimeSchema();
			CheckProjectionWorkload(1);
			CheckProjectionWorkload(4);
			return 0;
		}
		if (Mode == "--service" || Mode == "--service-gns" || Mode == "--service-trace-gns" ||
			Mode == "--service-paced-gns" || Mode == "--service-steady-gns" || Mode == "--service-ordinary-gns" ||
			Mode == "--service-drain-gns" || Mode == "--service-headroom-gns") {
			CheckService(Mode);
			return 0;
		}
		Run(Count > 1 && std::string_view(Arguments[1]) == "--gns");
		std::cout << "[BlockGrid:Session] Two scoped peers installed collision, public state and live edits\n";
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[BlockGrid:Session] " << Error.what() << '\n';
		return 1;
	}
}
