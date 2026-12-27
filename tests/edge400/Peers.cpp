// SPDX-License-Identifier: MPL-2.0
#include "Host.hpp"
#include "gargantuan/classes/RemoteEvent.hpp"
#include "gargantuan/classes/RemoteFunction.hpp"
#include "gargantuan/classes/UnreliableRemoteEvent.hpp"
#include "gargantuan/classes/UnreliableSequencedRemoteEvent.hpp"
#include "gargantuan/network/GameSession.hpp"
#include "gargantuan/network/SimulatedTransport.hpp"
#include <algorithm>
#include <thread>
#include <utility>

namespace Edge {
	namespace {
		using namespace network;

		template <class T> void Publish(const std::shared_ptr<Instance> &Parent, const char *Name) {
			auto Endpoint = std::make_shared<T>();
			Endpoint->SetName(Name);
			Endpoint->SetParent(Parent);
		}

		GameSessionConfiguration Config(GameSessionRole Role, std::uint64_t Nonce) {
			return {
				.Role = Role,
				.Endpoint = {"127.0.0.1", 27020},
				.Limits = GameSessionConfiguration::DefaultLimits(),
				.ClientNonce = Nonce
			};
		}

		struct Peer {
			HeadlessRenderer Renderer{Vector2(128, 128)};
			std::unique_ptr<Engine> Runtime;
			GameSession Session;
			Peer(SimulatedNetwork &Link, std::uint64_t Nonce)
				: Session(Link.CreateTransport(), Config(GameSessionRole::Client, Nonce)) {}
		};

		void Healthy(const GameSession &Session) {
			Check(Session.GetStatus() != GameSessionStatus::Failed, "session failed " + Session.GetFailure());
		}
	} // namespace

	void Peers(Probe &Case) {
		using namespace network;
		// No OS sockets, hosted services, private identities or real-time delivery
		// dependencies. Only explicit RemoteFunction deadlines use the host clock.
		auto Link = SimulatedNetwork::Create({.Seed = 516400, .BaseLatency = 1ms});
		Check(bool(Link), "transport construction");
		auto World = std::make_shared<DataModel>();
		ConfigureWorld(World);
		auto Storage = World->GetService("ReplicatedStorage");
		Publish<RemoteEvent>(Storage, "Pipe");
		Publish<RemoteFunction>(Storage, "Rpc");
		Publish<UnreliableRemoteEvent>(Storage, "Loose");
		Publish<UnreliableSequencedRemoteEvent>(Storage, "Aim");
		Publish<UnreliableSequencedRemoteEvent>(Storage, "AimB");
		HeadlessRenderer Renderer(Vector2(128, 128));
		Engine Authority(World, &Renderer, {}, {.Mode = RuntimeMode::NetworkServer});
		Case.Attach(Authority, "Server");
		GameSession Server(Link->CreateTransport(), Config(GameSessionRole::Server, 0), &Authority);
		Check(Server.Start().Succeeded(), "server startup " + Server.GetFailure());
		std::vector<std::unique_ptr<Peer>> Clients;
		auto Advance = [&] {
			Case.Tick();
			bool Hold = false;
			for (const auto &Command : std::exchange(Case.Actions, {})) {
				if (Command == "Leave")
					Clients.at(0)->Session.Stop();
				else if (Command == "Hold") {
					// The server handler already ran. Let the caller expire the
					// request before pumping the in-flight reply into its inbox.
					Hold = true;
					std::this_thread::sleep_for(120ms);
					Case.Observations.push_back("replyHoldMs=120");
				} else
					Check(false, "unexpected peer command " + Command);
			}
			Check(Link->Advance(2ms), "simulation clock");
			if (!Hold) {
				Link->Pump();
				(void)Server.Poll();
				for (auto &Client : Clients)
					if (Client->Session.GetStatus() != GameSessionStatus::Closed) (void)Client->Session.Poll();
			}
			Server.Step(Case.Steps);
			Healthy(Server);
			for (auto &Client : Clients) {
				auto &Session = Client->Session;
				if (Session.GetStatus() == GameSessionStatus::Closed) continue;
				Session.Step(Case.Steps);
				Healthy(Session);
				if (!Client->Runtime && Session.GetClientDataModel()) {
					Client->Runtime = std::make_unique<Engine>(
						Session.GetClientDataModel(),
						&Client->Renderer,
						nullptr,
						EngineProviderConfiguration{.Mode = RuntimeMode::NetworkClient}
					);
					Case.Attach(*Client->Runtime, Client == Clients.front() ? "First" : "Second");
					Check(Session.AttachClientRuntime(*Client->Runtime), "client attachment " + Session.GetFailure());
				}
				if (Client->Runtime) Client->Runtime->Step();
			}
			Authority.Step();
			Check(Link->Advance(15ms), "clock advance");
			Case.Verify();
		};
		auto Has = [&](const std::string &Label) {
			return Case.Source.find("-- :" + Label + "\n") != std::string::npos;
		};
		auto Code = [&](const std::string &Label) { return Section(Case.Source, ":" + Label); };
		Case.Support += "\n" + Read("Network.luau");
		int Goal = 0;
		if (Has("Before")) {
			Case.Start(Authority, Code("Before"));
			Case.Await(Advance, ++Goal);
		}
		const int Count = Case.Number == 69 ? 0 : Has("Second") ? 2 : 1;
		auto Join = [&](std::uint64_t Nonce) {
			const auto Expected = Clients.size() + 1;
			auto &Client = *Clients.emplace_back(std::make_unique<Peer>(*Link, Nonce));
			Check(Client.Session.Start().Succeeded(), "client startup");
			bool SawPending = false;
			for (int Turns = 0; Turns < 240; ++Turns) {
				Advance();
				const auto Identities = Server.GetPeerIdentities();
				if (Has("Pending") && !SawPending && !Identities.empty() && !Identities.front().Ready) {
					Case.Start(Authority, Code("Pending"));
					Case.Await(Advance, ++Goal);
					SawPending = true;
				}
				if (std::ranges::count_if(Identities, [](const auto &Identity) { return Identity.Ready; }) ==
						int(Expected) &&
					Client.Runtime && Client.Runtime->DataModel->FindFirstDescendant("AimB"))
					break;
			}
			Check(Client.Runtime && Client.Session.GetStatus() == GameSessionStatus::Ready, "client readiness");
			Check(!Has("Pending") || SawPending, "missing unready interval");
		};
		ConnectionId Retired{};
		if (Case.Number == 66) {
			Join(51600);
			const auto Initial = Server.GetPeerIdentities();
			Check(Initial.size() == 1 && Initial.front().Ready, "first generation");
			Retired = Initial.front().Connection;
			Clients.front()->Session.Stop();
			for (int Turn = 0; Turn < 60 && !Server.GetPeerIdentities().empty(); ++Turn)
				Advance();
			Check(Server.GetPeerIdentities().empty(), "server did not retire old connection");
			Clients.clear();
		}
		for (int Index = 0; Index < Count; ++Index)
			Join(51601 + Index);
		for (int Turn = 0; Turn < 6; ++Turn)
			Advance();
		const auto Identities = Server.GetPeerIdentities();
		Check(int(Identities.size()) == Count, "incorrect peer count");
		for (const auto &Peer : Identities) {
			Check(Peer.Ready, "peer not ready");
			if (Peer.Nonce == 51601) {
				if (Retired.IsValid()) {
					Check(
						Retired.Slot == Peer.Connection.Slot && Retired.Generation < Peer.Connection.Generation,
						"transport did not recycle the slot"
					);
					Case.Support += "\nlocal OldGeneration = " + std::to_string(Retired.Generation) + "\n";
					Case.Observations.push_back(
						"generation=" + std::to_string(Retired.Generation) + "->" +
						std::to_string(Peer.Connection.Generation)
					);
				}
				Case.Support += "\nlocal Slot, Generation, Epoch, PlayerId = " + std::to_string(Peer.Connection.Slot) +
								"," + std::to_string(Peer.Connection.Generation) + "," +
								std::to_string(Peer.SessionEpoch) + "," + std::to_string(Peer.PlayerId) + "\n";
			}
		}
		Case.Start(Authority, Code("Server"));
		++Goal;
		for (int Index = 0; Index < Count; ++Index) {
			Case.Start(*Clients[Index]->Runtime, Code(Index ? "Second" : "First"), Enums::RunContext::Client);
			++Goal;
		}
		Case.Await(Advance, Goal);
		// Flush late callbacks while session state and the error sink still exist.
		for (int Turn = 0; Turn < 8; ++Turn)
			Advance();
		Check(Case.Finishes == Goal, "late duplicate completion");
		const int Remaining = Count - int(Case.Number == 67 || Case.Number == 111);
		const auto Final = Server.GetPeerIdentities();
		Check(
			int(Final.size()) == Remaining && std::ranges::all_of(Final, [](const auto &P) { return P.Ready; }),
			"unexpected change in connection membership"
		);
		Case.Observations.push_back("peers=" + std::to_string(Count) + "->" + std::to_string(Remaining));
		for (auto &Client : Clients)
			Client->Session.Stop();
		Server.Stop();
	}
} // namespace Edge
