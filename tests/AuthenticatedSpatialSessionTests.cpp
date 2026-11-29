// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/Player.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/network/GameSession.hpp"
#include "gargantuan/network/SimulatedTransport.hpp"
#include "gargantuan/network/TerrainSession.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/Renderer.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"
#include "gargantuan/services/Players.hpp"
#if defined(GARGANTUAN_WITH_GNS)
#include "gargantuan/network/GameNetworkingSocketsTransport.hpp"
#endif
#include <iostream>
#include <map>
#include <set>
#include <thread>

namespace {
	using namespace gargantuan;
	using namespace gargantuan::network;
	using namespace std::chrono_literals;
	void Require(bool Condition, const char *Detail) {
		if (!Condition) throw std::runtime_error(Detail);
	}
	class Admission final : public IGameAdmissionProvider {
	  public:
		std::vector<GameAdmissionRequest> Requests;
		std::vector<GameAdmissionCompletion> Replies;
		std::set<std::array<std::byte, GameAdmissionProofBytes>> Consumed;
		std::set<std::uint64_t> Released;
		bool Begin(GameAdmissionRequest Request, GameAdmissionCompletion Completion) override {
			Requests.push_back(Request);
			if (Request.Proof.front() == std::byte{} || !Consumed.insert(Request.Proof).second) {
				Completion(std::nullopt);
				Replies.push_back({});
			} else
				Replies.push_back(std::move(Completion));
			return true;
		}
		void Release(std::uint64_t RequestId) noexcept override {
			Released.insert(RequestId);
		}
		void Approve(std::size_t Index, std::optional<PlayerIdentity> Identity) {
			if (Replies.at(Index)) Replies.at(Index)(std::move(Identity));
		}
	};
	class ObservedTransport final : public IGameTransport {
	  public:
		explicit ObservedTransport(std::shared_ptr<IGameTransport> Inner) : Inner(std::move(Inner)) {}
		TransportOperationResult Start(const TransportStartConfiguration &Value) override {
			return Inner->Start(Value);
		}
		TransportOperationResult Stop(DisconnectInfo Value) override {
			return Inner->Stop(std::move(Value));
		}
		TransportOperationResult Disconnect(ConnectionId Id, DisconnectInfo Value) override {
			return Inner->Disconnect(Id, std::move(Value));
		}
		TransportOperationResult Send(const NetworkMessageIntent &Value) override {
			++SentMessages;
			return Inner->Send(Value);
		}
		std::size_t PollEvents(std::span<TransportEvent> Output) override {
			return Inner->PollEvents(Output);
		}
		std::optional<std::size_t> GetAvailableDatagramBytes(ConnectionId Id) const override {
			return Inner->GetAvailableDatagramBytes(Id);
		}
		std::optional<NetworkStatistics> GetStatistics(ConnectionId Id) const override {
			return Inner->GetStatistics(Id);
		}
		std::optional<TransportServerPublicKey> LocalServerPublicKey() const override {
			return Inner->LocalServerPublicKey();
		}
		std::optional<TransportServerPublicKey> AuthenticatedServerPublicKey(ConnectionId Id) const override {
			return Inner->AuthenticatedServerPublicKey(Id);
		}
		std::size_t SentMessages{};

	  private:
		std::shared_ptr<IGameTransport> Inner;
	};
	std::shared_ptr<BlockGrid> FindGrid(DataModel &World, std::string_view Name) {
		for (const auto &Item : World.GetDescendants())
			if (Item->GetName() == Name) return std::dynamic_pointer_cast<BlockGrid>(Item);
		return {};
	}
	std::shared_ptr<BlockGrid> Seed(const std::shared_ptr<Instance> &Parent, const char *Name) {
		auto Grid = std::make_shared<BlockGrid>();
		Grid->SetName(Name);
		blockgrid::Field Field;
		const std::array Writes{blockgrid::Write{blockgrid::SingleCell({0, 0, 0}), {blockgrid::Stone, 0}}};
		Require(Field.Apply(Writes), "failed to author public grid");
		Grid->RestoreField(std::move(Field));
		Grid->SetParent(Parent);
		return Grid;
	}
	struct Fixture {
		bool Socket;
		std::string Distribution;
		std::shared_ptr<SimulatedNetwork> Network = SimulatedNetwork::Create({.BaseLatency = 1ms});
		std::shared_ptr<DataModel> World = std::make_shared<DataModel>();
		std::shared_ptr<Workspace> Space = std::dynamic_pointer_cast<Workspace>(World->GetService("Workspace"));
		std::shared_ptr<BlockGrid> Grid = Seed(Space, "PublicGrid");
		std::shared_ptr<SpatialRegion> Interior = std::make_shared<SpatialRegion>();
		std::shared_ptr<BlockGrid> PrivateGrid;
		std::shared_ptr<Admission> Provider = std::make_shared<Admission>();
		std::shared_ptr<const TerrainSessionData> Source, Receiver;
		HeadlessRenderer ServerView{Vector2(64, 64)}, ClientView{Vector2(64, 64)};
		std::unique_ptr<Engine> ServerRuntime, ClientRuntime;
		std::shared_ptr<ObservedTransport> ServerTransport, ClientTransport;
		std::unique_ptr<GameSession> Server, Client;
		TransportEndpoint Endpoint{"127.0.0.1", 36740};
		std::uint64_t Tick{};
		unsigned DomainSelections{};
		Fixture(bool Socket, bool Terrain, bool Managed = false)
			: Socket(Socket), Distribution(Managed ? std::string(64, 'a') : std::string{}) {
			Interior->SetName("PrivateInterior");
			Interior->SetParent(Space);
			PrivateGrid = Seed(Interior, "PrivateGrid");
			if (Terrain) {
				auto Field = std::make_unique<terrain::Field>(terrain::GridSpec{});
				const terrain::BoxBrush Ground{{0, -5, 0}, {3, 1, 3}, terrain::BrushMode::Add, 21};
				const auto Keys =
					terrain::GetRegionChunks(terrain::GetBrushBounds(Field->GetGrid(), Ground).value()).value();
				Require(
					Field->Commit(terrain::Field::Prepare(Field->Capture(Keys).value(), Ground).value()).has_value(),
					"failed to author Terrain"
				);
				const auto Project = ProjectId::New();
				const auto Capture =
					terrain::CaptureTerrain(*Field, Project, terrain::GetTerrainDatasetId(Project)).value();
				Source = MakeTerrainSessionData(Project, 1, Capture.Artifacts, true);
				Receiver = MakeTerrainSessionData(Project, 1, std::span(Capture.Artifacts).last(1), false);
				Space->RestoreTerrainField(std::move(Field));
			}
			ServerRuntime = std::make_unique<Engine>(
				World,
				&ServerView,
				nullptr,
				EngineProviderConfiguration{
					.AudioEnabled = false,
					.Mode = RuntimeMode::NetworkServer,
					.AdmitNetworkTerrain = Terrain,
					.AdmitSpatialContent = true
				}
			);
			ServerRuntime->ProcessService->Alive = true;
			ServerTransport = Transport();
			GameSessionConfiguration Config{
				.Role = GameSessionRole::Server,
				.Endpoint = Endpoint,
				.Limits = GameSessionConfiguration::DefaultLimits(),
				.AdmissionMode = GameSessionAdmissionMode::Authenticated,
				.AdmissionProvider = Provider,
				.RequireServerIdentity = Socket,
				.TerrainBootstrap = Source,
				.RuntimeDistributionIdentity = Distribution,
				.SpatialContent = true,
				.ResolveInitialSpatialAudience = [this](const Player &Owner) {
					Require(Owner.GetAuthenticationIdentity().has_value(), "domain policy ran before verified Player identity");
					++DomainSelections;
					return ObjectId{};
				}
			};
			Server = std::make_unique<GameSession>(ServerTransport, Config, ServerRuntime.get());
			Require(Server->Start().Succeeded(), "authenticated spatial server failed to start");
		}
		~Fixture() {
			if (Client) Client->Stop();
			if (Server) Server->Stop();
			if (ClientRuntime) ClientRuntime->Destroy();
			if (ServerRuntime) ServerRuntime->Destroy();
		}
		std::shared_ptr<ObservedTransport> Transport() {
#if defined(GARGANTUAN_WITH_GNS)
			if (Socket) return std::make_shared<ObservedTransport>(std::make_shared<GameNetworkingSocketsTransport>());
#endif
			Require(!Socket, "GNS was not built");
			return std::make_shared<ObservedTransport>(Network->CreateTransport());
		}
		void Connect(unsigned ProofId, bool WrongBinding = false, bool WrongKey = false) {
			if (Client) Client->Stop();
			if (ClientRuntime) {
				ClientRuntime->Destroy();
				ClientRuntime.reset();
			}
			Client.reset();
			std::array<std::byte, GameAdmissionProofBytes> Proof{};
			Proof.front() = static_cast<std::byte>(ProofId);
			auto Binding = Receiver;
			if (WrongBinding) {
				auto Changed = std::make_shared<TerrainSessionData>(*Receiver);
				Changed->Binding.Bytes.front() ^= 1;
				Binding = std::move(Changed);
			}
			auto Key = Socket ? ServerTransport->LocalServerPublicKey() : std::optional<TransportServerPublicKey>{};
			if (WrongKey) {
				Key = TransportServerPublicKey{};
				Key->front() = std::byte{5};
			}
			ClientTransport = Transport();
			Client = std::make_unique<GameSession>(
				ClientTransport,
				GameSessionConfiguration{
					.Role = GameSessionRole::Client,
					.Endpoint = Endpoint,
					.Limits = GameSessionConfiguration::DefaultLimits(),
					.AdmissionMode = GameSessionAdmissionMode::Authenticated,
					.AdmissionProof = Proof,
					.ExpectedServerPublicKey = Key,
					.TerrainBootstrap = Binding,
					.RuntimeDistributionIdentity = Distribution,
					.SpatialContent = true
				}
			);
			Require(Client->Start().Succeeded(), "authenticated spatial client failed to start");
		}
		void Step(bool Attach = false) {
			if (!Socket) {
				(void)Network->Advance(10ms);
				Network->Pump();
			}
			(void)Server->Poll();
			if (Client) (void)Client->Poll();
			ServerRuntime->Step();
			if (ClientRuntime) ClientRuntime->Step();
			Server->Step(++Tick);
			if (Client) Client->Step(Tick);
			if (Attach && Client && !ClientRuntime && Client->GetStatus() == GameSessionStatus::Accepted) {
				ClientRuntime = std::make_unique<Engine>(
					Client->GetClientDataModel(),
					&ClientView,
					nullptr,
					EngineProviderConfiguration{
						.AudioEnabled = false,
						.Mode = RuntimeMode::NetworkClient,
						.AdmitNetworkTerrain = Receiver != nullptr,
						.AdmitSpatialContent = true
					}
				);
				ClientRuntime->ProcessService->Alive = true;
				Require(Client->AttachClientRuntime(*ClientRuntime), "authenticated spatial runtime attachment failed");
			}
			std::this_thread::sleep_for(1ms);
		}
		template <class Predicate> void Until(Predicate Done, const char *Detail, bool Attach = false) {
			for (unsigned Attempt = 0; Attempt < 5000 && !Done(); ++Attempt)
				Step(Attach);
			if (!Done()) {
				std::cerr << "[Network:AuthenticatedSpatial] " << Server->GetFailure() << " / "
						  << (Client ? Client->GetFailure() : "no client") << '\n';
				throw std::runtime_error(Detail);
			}
		}
		void NoDisclosure() {
			for (unsigned Attempt = 0; Attempt < 8; ++Attempt)
				Step();
			Require(
				ServerRuntime->Players->GetPlayers().empty() && Server->GetPeerIdentities().empty() &&
					!Client->GetClientDataModel() && Client->GetMetrics().ClientStructuralBytesReceived == 0 &&
					ServerTransport->SentMessages == 0 && DomainSelections == 0,
				"unverified proof disclosed a Player, structural/spatial bytes or accepted world"
			);
		}
	};
	void Run(bool Socket, bool Managed) {
		Fixture Test(Socket, true, Managed);
		Test.Connect(1);
		Test.Until([&] { return Test.Provider->Requests.size() == 1; }, "spatial proof never reached admission");
		Test.NoDisclosure();
		Test.Provider->Approve(0, PlayerIdentity{"fixture", "player"});
		Test.Until(
			[&] {
				if (!Test.ClientRuntime || Test.Client->GetStatus() != GameSessionStatus::Ready ||
					Test.Server->GetMetrics().ReadyPeers != 1)
					return false;
				const auto Grid = FindGrid(*Test.ClientRuntime->DataModel, "PublicGrid");
				return Grid && Grid->HasReplicaField() && Test.ClientRuntime->Workspace->IsTerrainCollisionReady();
			},
			"authenticated hybrid peer failed terrain/grid readiness",
			true
		);
		Require(
			!FindGrid(*Test.ClientRuntime->DataModel, "PrivateGrid"),
			"authenticated peer received a private-domain grid"
		);
		const auto Peer = Test.Server->GetPeerIdentities().at(0);
		const auto Player = Test.Server->GetAcceptedPlayer(Peer.Connection);
		Require(
			Player && Player->GetAuthenticationIdentity() && Player->GetAuthenticationIdentity()->Subject == "player",
			"provider identity lost during spatial admission"
		);
		auto Edit = std::make_shared<blockgrid::EditRequest>();
		Edit->Writes.push_back({blockgrid::SingleCell({0, 0, 0}), {blockgrid::Brick, 0}});
		Require(
			MutationGateway{}
				.Apply(
					SubmitBlockGridEditCommand{Test.Grid->GetObjectId(), Test.World->GetObjectId(), Edit},
					ScriptSecurityContext::CoreTrusted()
				)
				.Succeeded(),
			"authoritative hybrid edit failed"
		);
		Test.Until(
			[&] {
				const auto Grid = FindGrid(*Test.ClientRuntime->DataModel, "PublicGrid");
				return Grid && Grid->HasReplicaField() &&
					   Grid->GetField().Get({0, 0, 0}).Definition == blockgrid::Brick;
			},
			"authenticated hybrid edit failed to replicate"
		);
		Test.Client->Stop();
		Test.Until(
			[&] { return Test.ServerRuntime->Players->GetPlayers().empty(); },
			"disconnect retained authenticated Player"
		);
		Require(
			Test.Provider->Released.contains(Test.Provider->Requests[0].RequestId),
			"disconnect did not release verified grant"
		);
		Test.Connect(1);
		Test.Until(
			[&] {
				return Test.Provider->Requests.size() == 2 && Test.Client->GetStatus() == GameSessionStatus::Failed;
			},
			"replayed spatial grant was not denied"
		);
		Require(
			Test.ServerRuntime->Players->GetPlayers().empty() &&
				Test.Client->GetMetrics().ClientStructuralBytesReceived == 0,
			"replayed grant disclosed a world"
		);
		Test.Connect(2);
		Test.Until([&] { return Test.Provider->Requests.size() == 3; }, "fresh reconnect proof not requested");
		Test.Provider->Approve(2, PlayerIdentity{"fixture", "player"});
		Test.Until(
			[&] {
				if (!Test.ClientRuntime || Test.Client->GetStatus() != GameSessionStatus::Ready) return false;
				const auto Grid = FindGrid(*Test.ClientRuntime->DataModel, "PublicGrid");
				return Grid && Grid->HasReplicaField() &&
					   Grid->GetField().Get({0, 0, 0}).Definition == blockgrid::Brick;
			},
			"fresh-grant reconnect did not recover current authoritative field",
			true
		);
		Test.Client->Stop();
		Test.Until(
			[&] { return Test.ServerRuntime->Players->GetPlayers().empty(); }, "reconnect teardown retained Player"
		);
		Test.Connect(3, true);
		Test.Until(
			[&] { return Test.Client->GetStatus() == GameSessionStatus::Failed; },
			"wrong terrain binding was not rejected"
		);
		Require(
			Test.Provider->Requests.size() == 3 && Test.Client->GetMetrics().ClientStructuralBytesReceived == 0,
			"wrong binding reached identity provider or disclosure"
		);
		Test.Connect(4, false, true);
		Test.Until(
			[&] { return Test.Client->GetStatus() == GameSessionStatus::Failed; },
			"wrong native server key was not rejected"
		);
		Require(
			Test.Provider->Requests.size() == 3 && Test.ClientTransport->SentMessages == 0,
			"wrong server key disclosed a grant"
		);
		Test.Connect(5);
		Test.Until([&] { return Test.Provider->Requests.size() == 4; }, "stale-callback fixture did not request proof");
		Test.Client->Stop();
		Test.Until(
			[&] { return Test.Provider->Released.contains(Test.Provider->Requests[3].RequestId); },
			"pending grant was not released"
		);
		Test.Provider->Approve(3, PlayerIdentity{"fixture", "late"});
		for (unsigned Count = 0; Count < 8; ++Count)
			Test.Step();
		Require(Test.ServerRuntime->Players->GetPlayers().empty(), "stale spatial grant approval resurrected a Player");
		std::cout << "[Network:AuthenticatedSpatial] Hybrid readiness, authority, replay, reconnect and denial "
					 "boundaries passed\n";
	}
	void CheckPendingCapacity(bool Terrain) {
		Fixture Test(false, Terrain);
		const unsigned Capacity = Terrain ? MaximumTerrainBootstrapPeers : 8;
		std::vector<std::unique_ptr<GameSession>> Clients;
		const auto Connect = [&](unsigned ProofId) {
			std::array<std::byte, GameAdmissionProofBytes> Proof{};
			Proof.front() = static_cast<std::byte>(ProofId);
			auto Client = std::make_unique<GameSession>(
				Test.Transport(),
				GameSessionConfiguration{
					.Role = GameSessionRole::Client,
					.Endpoint = Test.Endpoint,
					.Limits = GameSessionConfiguration::DefaultLimits(),
					.AdmissionMode = GameSessionAdmissionMode::Authenticated,
					.AdmissionProof = Proof,
					.TerrainBootstrap = Test.Receiver,
					.SpatialContent = true
				}
			);
			Require(Client->Start().Succeeded(), "capacity fixture client failed to start");
			Clients.push_back(std::move(Client));
		};
		const auto Step = [&] {
			Test.Step();
			for (auto &Client : Clients) {
				(void)Client->Poll();
				Client->Step(Test.Tick);
			}
		};
		for (unsigned Index = 1; Index <= Capacity; ++Index)
			Connect(Index);
		for (unsigned Count = 0; Count < 200 && Test.Provider->Requests.size() < Capacity; ++Count)
			Step();
		Require(Test.Provider->Requests.size() == Capacity, "pending authenticated capacity was not admitted");
		Connect(Capacity + 1);
		for (unsigned Count = 0; Count < 30; ++Count)
			Step();
		Require(
			Test.Provider->Requests.size() == Capacity && Test.ServerRuntime->Players->GetPlayers().empty() &&
				Test.ServerTransport->SentMessages == 0 && Clients.back()->GetStatus() == GameSessionStatus::Failed,
			"unverified peers bypassed bounded spatial/terrain admission reservations"
		);
		Clients.front()->Stop();
		for (unsigned Count = 0; Count < 30; ++Count)
			Step();
		Connect(Capacity + 2);
		for (unsigned Count = 0; Count < 200 && Test.Provider->Requests.size() == Capacity; ++Count)
			Step();
		Require(Test.Provider->Requests.size() == Capacity + 1, "retired proof failed to release spatial capacity");
		for (auto &Client : Clients)
			Client->Stop();
	}
	void CheckConfiguration() {
		auto Provider = std::make_shared<Admission>();
		GameSessionConfiguration Server{
			.Role = GameSessionRole::Server,
			.Endpoint = {"10.0.0.2", 36740},
			.Limits = GameSessionConfiguration::DefaultLimits(),
			.AdmissionMode = GameSessionAdmissionMode::Authenticated,
			.AdmissionProvider = Provider,
			.RequireServerIdentity = true,
			.SpatialContent = true
		};
		Require(Server.IsValid(), "authenticated spatial remote configuration rejected");
		Server.RequireServerIdentity = false;
		Require(!Server.IsValid(), "remote spatial server omitted native identity");
		Server.RequireServerIdentity = true;
		Server.AllowInsecureDevelopmentNetwork = true;
		Require(!Server.IsValid(), "spatial authentication inherited development bypass");
		TransportServerPublicKey Key{};
		Key.front() = std::byte{1};
		GameSessionConfiguration Client{
			.Role = GameSessionRole::Client,
			.Endpoint = {"10.0.0.2", 36740},
			.Limits = GameSessionConfiguration::DefaultLimits(),
			.AdmissionMode = GameSessionAdmissionMode::Authenticated,
			.AdmissionProof = std::array<std::byte, GameAdmissionProofBytes>{},
			.ExpectedServerPublicKey = Key,
			.SpatialContent = true
		};
		Require(Client.IsValid(), "pinned authenticated spatial client configuration rejected");
		Client.ExpectedServerPublicKey.reset();
		Require(!Client.IsValid(), "remote spatial client omitted exact native server key");
		Client.ExpectedServerPublicKey = Key;
		Client.AdmissionProof.reset();
		Require(!Client.IsValid(), "remote spatial client omitted admission proof");
		Client.AdmissionMode = GameSessionAdmissionMode::DevelopmentLocal;
		Client.ExpectedServerPublicKey.reset();
		Client.AllowInsecureDevelopmentNetwork = true;
		Require(!Client.IsValid(), "development escape hatch enabled remote spatial disclosure");
	}
}
int main(int Count, char **Arguments) {
	try {
		gargantuan::BootstrapNativeRuntimeSchema();
		CheckConfiguration();
		CheckPendingCapacity(false);
		CheckPendingCapacity(true);
		const bool Socket = Count == 2 && std::string_view(Arguments[1]) == "--gns";
		Run(Socket, false);
		Run(Socket, true);
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Network:AuthenticatedSpatial] " << Error.what() << '\n';
		return 1;
	}
}
