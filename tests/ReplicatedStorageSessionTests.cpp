#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/ModuleScript.hpp"
#include "gargantuan/classes/RemoteEvent.hpp"
#include "gargantuan/network/RemoteManager.hpp"
#include "gargantuan/network/GameSession.hpp"
#include "gargantuan/network/SimulatedTransport.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/Renderer.hpp"
#include "gargantuan/services/ProcessService.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

int main() {
	using namespace gargantuan;
	using namespace gargantuan::network;
	using namespace std::chrono_literals;
	const auto Root = std::filesystem::temp_directory_path() /
					  ("gargantuan-storage-session-" +
					   std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	struct Cleanup {
		std::filesystem::path Root;
		~Cleanup() {
			std::error_code Ignored;
			std::filesystem::remove_all(Root, Ignored);
			SDL_Quit();
		}
	} CleanupValue{Root};
	try {
		if (!SDL_Init(0)) throw std::runtime_error("SDL initialization failed");
		std::filesystem::create_directories(Root / ".gargantuan");
		std::ofstream Source(Root / ".gargantuan" / "prerun.luau");
		Source << R"(Schema:RegisterClass({Namespace="Game",Name="SharedRules",Version=1,Base="Engine.Folder",
Service=true,Replicated=true,Properties={}})
Schema:RegisterClass({Namespace="Game",Name="PrivateRules",Version=1,Base="Engine.Folder",Service=true,Properties={}}))";
		Source.close();
		BootstrapProjectRuntimeSchema(Root);
		std::size_t Checks = 0;
		auto Check = [&](bool Condition, const char *Message) {
			if (!Condition) throw std::runtime_error(Message);
			++Checks;
		};
		auto World = std::make_shared<DataModel>();
		World->MarkPersistenceSubtreeArchivable();
		World->InitializeLoadedProjectRevision();
		auto Shared = std::make_shared<ModuleScript>();
		Shared->SetName("SessionRules");
		Shared->SetSource("return { Revision = 1 }");
		Shared->SetParent(World->GetService("Game.SharedRules"));
		auto Secret = std::make_shared<ModuleScript>();
		Secret->SetName("PrivateSessionRules");
		Secret->SetSource("return 'private'");
		Secret->SetParent(World->GetService("Game.PrivateRules"));
		auto Network = SimulatedNetwork::Create({.BaseLatency = 1ms});
		HeadlessRenderer ServerRenderer(Vector2(64, 64));
		Engine ServerRuntime(
			World, &ServerRenderer, nullptr, {.AudioEnabled = false, .Mode = RuntimeMode::NetworkServer}
		);
		ServerRuntime.ProcessService->Alive = true;
		auto Configuration = [](GameSessionRole Role, std::uint64_t Nonce) {
			return GameSessionConfiguration{
				.Role = Role,
				.Endpoint = {"storage-session", 27020},
				.Limits = GameSessionConfiguration::DefaultLimits(),
				.HandshakeTimeoutTicks = 120,
				.ClientNonce = Nonce,
				.AllowInsecureDevelopmentNetwork = true
			};
		};
		GameSession Server(Network->CreateTransport(), Configuration(GameSessionRole::Server, 0), &ServerRuntime);
		Check(Server.Start().Succeeded(), "Production server session starts");
		auto ReadyCount = [&] {
			return std::ranges::count_if(Server.GetPeerIdentities(), [](const auto &Peer) { return Peer.Ready; });
		};
		struct ClientState {
			std::unique_ptr<HeadlessRenderer> Renderer;
			std::unique_ptr<Engine> Runtime;
			std::unique_ptr<GameSession> Session;
			bool DelayAttachment = false;
		};
		std::vector<ClientState> Clients;
		auto AddClient = [&](std::uint64_t Nonce) {
			ClientState State;
			State.Session = std::make_unique<GameSession>(
				Network->CreateTransport(), Configuration(GameSessionRole::Client, Nonce)
			);
			Check(State.Session->Start().Succeeded(), "Production client session starts");
			Clients.push_back(std::move(State));
		};
		std::uint64_t Tick = 0;
		auto Step = [&] {
			(void)Network->Advance(2ms);
			Network->Pump();
			(void)Server.Poll();
			for (auto &Client : Clients)
				if (Client.Session->GetStatus() != GameSessionStatus::Closed) (void)Client.Session->Poll();
			Server.Step(++Tick);
			for (auto &Client : Clients) {
				if (Client.Session->GetStatus() == GameSessionStatus::Closed) continue;
				Client.Session->Step(Tick);
				if (!Client.DelayAttachment && !Client.Runtime && Client.Session->GetClientDataModel()) {
					Client.Renderer = std::make_unique<HeadlessRenderer>(Vector2(64, 64));
					Client.Runtime = std::make_unique<Engine>(
						Client.Session->GetClientDataModel(),
						Client.Renderer.get(),
						nullptr,
						EngineProviderConfiguration{.AudioEnabled = false, .Mode = RuntimeMode::NetworkClient}
					);
					Client.Runtime->ProcessService->Alive = true;
					Check(
						Client.Session->AttachClientRuntime(*Client.Runtime),
						"Client attaches through canonical Ready lifecycle"
					);
				}
				if (Client.Runtime) Client.Runtime->Step();
			}
			ServerRuntime.Step();
			(void)Network->Advance(20ms);
		};
		auto HasSource = [&](std::size_t Index) {
			auto ClientWorld = Clients[Index].Session->GetClientDataModel();
			auto Module = ClientWorld ? std::dynamic_pointer_cast<ModuleScript>(
											ClientWorld->FindFirstDescendant("SessionRules")
										)
									  : nullptr;
			return Module && Module->GetSource() == Shared->GetSource() &&
				   Module->GetSourceVersion() == Shared->GetSourceVersion() &&
				   !ClientWorld->FindFirstDescendant("PrivateSessionRules");
		};
		auto Until = [&](auto Predicate) {
			for (int Attempt = 0; Attempt < 240 && !Predicate(); ++Attempt)
				Step();
			return Predicate();
		};
		AddClient(11);
		Check(
			Until([&] { return ReadyCount() == 1 && HasSource(0); }),
			"First actual client receives shared module and excludes private contents"
		);
		// A peer losing access must retire its binding even when the server
		// keeps the same live Remote. Re-entry requires a fresh publication.
		auto Event = std::make_shared<RemoteEvent>();
		Event->SetName("ServiceEvent");
		const auto Id = Event->GetObjectId();
		const auto Connection = Server.GetPeerIdentities().front().Connection;
		const auto Lookup = [&] {
			const auto ClientWorld = Clients[0].Session->GetClientDataModel();
			return ClientWorld ? std::dynamic_pointer_cast<RemoteEvent>(ClientWorld->FindFirstDescendant("ServiceEvent")) : nullptr;
		};
		auto Deliveries = std::make_shared<std::vector<RemotePublicationId>>();
		for (int Cycle = 0; Cycle < 3; ++Cycle) {
			Event->SetParent(World->GetService("Game.SharedRules"));
			Check(Until([&] { return Lookup() && Lookup()->GetRemoteManager(); }),
				"visible Remote binds after acceptance");
			const auto Received = Lookup();
			Check(Received->GetRemoteManager()->SetEventHandler(Id, [Deliveries](const RemoteInvocation &Invocation) {
				Deliveries->push_back(Invocation.Publication);
			}), "visible Remote installs a handler");
			Check(Event->GetRemoteManager() && Event->GetRemoteManager()->SendEvent(Connection, Id, {}).Accepted(),
				"server admits event after publication");
			Check(Until([&] { return Deliveries->size() == static_cast<std::size_t>(Cycle + 1); }),
				Cycle == 2 ? "event reaches the reattached Remote" :
				Cycle == 1 ? "event reaches the returning client publication" : "event reaches the initial publication");
			if (Cycle == 1) Event->SetParent(std::nullopt);
			else Event->SetParent(World->GetService("Game.PrivateRules"));
			const auto Denied = [&] {
				return !Event->GetRemoteManager() || !Event->GetRemoteManager()->SendEvent(Connection, Id, {}).Accepted();
			};
			Check(Denied(), "hidden ancestry denies delivery before the next accepted Leave");
			Check(Until([&] { return Received->GetDestroyed(); }) && !Lookup() && !Received->GetRemoteManager(),
				"the client binding retires after visibility loss");
			Check(ReadyCount() == 1 && Clients[0].Session->GetStatus() == GameSessionStatus::Ready,
				"visibility loss keeps the session connected");
			Check(Denied(), "hidden ancestry denies delivery after an accepted Leave");
		}
		Check((*Deliveries)[0].TryNext() == (*Deliveries)[1] && (*Deliveries)[1].TryNext() == (*Deliveries)[2],
			"private-service re-entry and detached reattachment each advance the publication once");
		// A receiver can install a baseline before its Ready packet arrives.
		// Hide the containing folder during that interval.
		auto Relay = std::make_shared<RemoteEvent>();
		Relay->SetName("RelayEvent");
		Relay->SetParent(World->GetService("Game.SharedRules"));
		auto Group = std::make_shared<Folder>();
		Group->SetParent(World->GetService("Game.SharedRules"));
		Event->SetParent(Group);
		Check(Until([&] { return Lookup() && Lookup()->GetRemoteManager(); }), "subtree Remote is initially known");
		const auto Reference = WireObjectReference{WireObjectId::FromObjectId(Group->GetObjectId())};
		Check(Relay->GetRemoteManager() && Relay->GetRemoteManager()->SendEvent(
			Connection, Relay->GetObjectId(), {Reference}).Accepted(), "visible subtree can be sent as an argument");
		AddClient(12);
		const auto LateEvent = [&] {
			const auto Late = Clients[1].Session->GetClientDataModel();
			return Late ? std::dynamic_pointer_cast<RemoteEvent>(Late->FindFirstDescendant("ServiceEvent")) : nullptr;
		};
		Check(Until([&] { return Clients[1].Runtime && LateEvent() && LateEvent()->GetRemoteManager(); }) &&
			ReadyCount() == 1, "late client receives the visible subtree before server readiness");
		const auto InitialLateEvent = LateEvent();
		Group->SetParent(World->GetService("Game.PrivateRules"));
		Check(!Event->GetRemoteManager()->SendEvent(Connection, Id, {}).Accepted(),
			"changing ancestor scope revokes delivery immediately");
		Check(Relay->GetRemoteManager()->SendEvent(Connection, Relay->GetObjectId(), {Reference}).Status ==
			RemoteSendStatus::InvisibleReference, "stale accepted membership cannot expose a hidden argument");
		const auto OldBinding = Lookup();
		auto Calls = std::make_shared<unsigned>(0);
		Check(Event->GetRemoteManager()->SetEventHandler(Id, [Calls](const RemoteInvocation &) { ++*Calls; }) &&
			OldBinding && OldBinding->GetDefaultServerConnection() && OldBinding->GetRemoteManager()->SendEvent(
				*OldBinding->GetDefaultServerConnection(), Id, {}).Accepted(), "a stale client can submit before seeing Leave");
		Check(
			Until([&] { return ReadyCount() == 2 && HasSource(0) && HasSource(1); }),
			"Late actual client receives a consistent production baseline"
		);
		Check(Until([&] { return !Lookup() && !LateEvent(); }) && InitialLateEvent->GetDestroyed() &&
			!InitialLateEvent->GetRemoteManager() && !*Calls, "retiring both peers rejects delivery from the stale client");
		Group->SetParent(World->GetService("Game.SharedRules"));
		Check(Until([&] { return Lookup() && LateEvent() && LateEvent()->GetRemoteManager(); }),
			"both clients rebind the reintroduced subtree");
		auto LateDeliveries = std::make_shared<std::vector<RemotePublicationId>>();
		Check(LateEvent()->GetRemoteManager()->SetEventHandler(Id, [LateDeliveries](const RemoteInvocation &Invocation) {
			LateDeliveries->push_back(Invocation.Publication);
		}), "late client installs a fresh handler");
		for (const auto &Peer : Server.GetPeerIdentities())
			if (Peer.Connection != Connection)
				Check(Event->GetRemoteManager()->SendEvent(Peer.Connection, Id, {}).Accepted(),
					"returning subtree admits delivery to late peer");
		Check(Until([&] { return LateDeliveries->size() == 1; }) && LateDeliveries->front() == RemotePublicationId(2),
			"late peer and source agree on the second publication");
		Shared->SetSource("return { Revision = 2 }");
		Check(
			Until([&] { return HasSource(0) && HasSource(1); }),
			"Server-authored module source updates reach both clients through production planning"
		);
		auto OldRoot = Clients[0].Session->GetClientDataModel();
		Clients[0].Session->Stop();
		if (Clients[0].Runtime) Clients[0].Runtime->Destroy();
		Check(
			Until([&] { return ReadyCount() == 1; }) && !Clients[0].Session->GetClientDataModel(),
			"Disconnect releases the exposed replica and peer lifecycle"
		);
		AddClient(13);
		Clients[2].DelayAttachment = true;
		const auto Returning = [&] {
			const auto Model = Clients[2].Session->GetClientDataModel();
			return Model ? std::dynamic_pointer_cast<RemoteEvent>(Model->FindFirstDescendant("ServiceEvent")) : nullptr;
		};
		Check(Until([&] { return Returning() != nullptr; }) && !Returning()->GetRemoteManager(),
			"reconnect bootstrap can receive a visible Remote before runtime attachment");
		Group->SetParent(World->GetService("Game.PrivateRules"));
		Check(Until([&] { return Clients[2].Session->GetClientDataModel() && !Returning(); }),
			"reconnecting client commits a Leave before registering its gameplay manager");
		Group->SetParent(World->GetService("Game.SharedRules"));
		Check(Until([&] { return Returning() != nullptr; }), "reconnect accepts re-entry during bootstrap");
		Clients[2].DelayAttachment = false;
		Check(
			Until([&] { return ReadyCount() == 2 && HasSource(2); }) &&
				Clients[2].Session->GetClientDataModel() != OldRoot,
			"Reconnect establishes a fresh world and current source"
		);
		auto Reconnected = std::make_shared<std::vector<RemotePublicationId>>();
		Check(Returning() && Returning()->GetRemoteManager() &&
			Returning()->GetRemoteManager()->SetEventHandler(Id, [Reconnected](const RemoteInvocation &Invocation) {
				Reconnected->push_back(Invocation.Publication);
			}), "reconnected client installs its own handler");
		for (const auto &Peer : Server.GetPeerIdentities())
			if (Peer.Nonce == 13)
				Check(Event->GetRemoteManager()->SendEvent(Peer.Connection, Id, {}).Accepted(),
					"server sends to the reconnected generation");
		Check(Until([&] { return Reconnected->size() == 1; }) && Reconnected->front() == RemotePublicationId(2),
			"reconnect counts exactly the two publications delivered to this generation");
		for (auto &Client : Clients) {
			Client.Session->Stop();
			if (Client.Runtime) Client.Runtime->Destroy();
		}
		Server.Stop();
		ServerRuntime.Destroy();
		Check(Server.GetPeerIdentities().empty(), "Terminal production session releases all ready peers");
		std::cout << "[Storage:Session] PASS checks=" << Checks << '\n';
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Storage:Session] FAIL " << Error.what() << '\n';
		return 1;
	}
}
