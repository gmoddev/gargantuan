// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
// Isolate the cost of public projection on a real session without controllers.
// Each recipient sees the same dense edit and only its own camera marker.
void CheckProjectionWorkload(std::size_t Count) {
	using namespace blockgrid;
	const auto Sim = SimulatedNetwork::Create({.BaseLatency = 1ms});
	const TransportEndpoint Endpoint{"127.0.0.1", 36737};
	const auto Limits = GameSessionConfiguration::DefaultLimits();
	auto World = std::make_shared<DataModel>();
	auto PlayersValue = std::dynamic_pointer_cast<Players>(World->GetService("Players"));
	PlayersValue->SetDefaultControllerEnabled(false);
	PlayersValue->SetDefaultCameraEnabled(false);
	const auto Grid = Seed(World->GetService("Workspace"), "FocusGrid", Stone);
	Grid->SetCanCollide(false);
	HeadlessRenderer View(Vector2(64, 64));
	Engine Runtime(World, &View, nullptr, {.Mode = RuntimeMode::NetworkServer, .AdmitSpatialContent = true});
	Runtime.ProcessService->Alive = true;
	const auto Marker = [](std::size_t I) { return Cell{64 + static_cast<int>(I) * 32, 0, 0}; };
	auto Markers = std::make_shared<EditRequest>();
	for (std::size_t I = 0; I < Count; ++I)
		Markers->Writes.push_back({SingleCell(Marker(I)), {Brick, static_cast<std::uint8_t>(I)}});
	Require(MutationGateway{}.Apply(SubmitBlockGridEditCommand{Grid->GetObjectId(), World->GetObjectId(), Markers},
		ScriptSecurityContext::CoreTrusted()).Succeeded(), "marker admission failed");
	GameSession Server(Sim->CreateTransport(), {.Role = GameSessionRole::Server, .Endpoint = Endpoint, .Limits = Limits,
		.SpatialContent = true}, &Runtime);
	Require(Server.Start().Succeeded(), "projection server");
	struct Client {
		HeadlessRenderer View{Vector2(64, 64)};
		std::unique_ptr<Engine> Game;
		std::unique_ptr<GameSession> Session;
		ConnectionId ServerId;
	};
	std::array<Client, 4> Clients;
	std::uint64_t Tick = 0;
	auto Advance = [&] {
		Require(Sim->Advance(16ms), "projection clock");
		Sim->Pump();
		(void)Server.Poll();
		for (auto &C : Clients) if (C.Session) (void)C.Session->Poll();
		const auto Start = runtime_detail::WorkTimestamp();
		Server.Step(++Tick);
		const auto Elapsed = runtime_detail::WorkTimestamp() - Start;
		for (auto &C : Clients) {
			if (!C.Session || C.Session->GetStatus() == GameSessionStatus::Closed) continue;
			C.Session->Step(Tick);
			if (C.Game) C.Game->Step();
			Require(C.Session->GetStatus() != GameSessionStatus::Failed, "projection client failed");
		}
		Runtime.Step();
		Require(Server.GetStatus() != GameSessionStatus::Failed, "projection server failed");
		return Elapsed;
	};
	auto Wait = [&](auto Done) {
		for (int I = 0; I < 160 && !Done(); ++I) (void)Advance();
		Require(Done(), "projection handshake or teardown timed out");
	};
	auto Join = [&](std::size_t I, std::uint64_t Nonce) {
		auto &C = Clients[I];
		C.ServerId = {};
		C.Session = std::make_unique<GameSession>(Sim->CreateTransport(), GameSessionConfiguration{
			.Role = GameSessionRole::Client, .Endpoint = Endpoint, .Limits = Limits, .ClientNonce = Nonce, .SpatialContent = true});
		Require(C.Session->Start().Succeeded(), "projection client");
		Wait([&] { return C.Session->GetStatus() == GameSessionStatus::Accepted; });
		C.Game = std::make_unique<Engine>(C.Session->GetClientDataModel(), &C.View, nullptr,
			EngineProviderConfiguration{.Mode = RuntimeMode::NetworkClient, .AdmitSpatialContent = true});
		C.Game->ProcessService->Alive = true;
		Require(C.Session->AttachClientRuntime(*C.Game), "projection runtime");
		Wait([&] {
			for (const auto &Peer : Server.GetPeerIdentities())
				if (Peer.Nonce == Nonce && Peer.Ready) C.ServerId = Peer.Connection;
			return C.ServerId.IsValid();
		});
	};
	for (std::size_t I = 0; I < Count; ++I) Join(I, 100 + I);
	unsigned Revision = 0, Retired = 0;
	for (const bool Split : {false, true}) {
		if (Count == 1 && Split) break;
		if (Split) {
			// Retire a recipient after the common offer and before its first
			// fragment. The other transfers must keep their own live bytes.
			auto &C = Clients[1];
			const auto Previous = C.ServerId;
			const auto Old = Find(*C.Game->DataModel, "FocusGrid");
			EditServiceGrid(World, Grid, ++Revision);
			(void)Advance();
			C.Session->Stop();
			C.Game->Destroy();
			++Retired;
			Wait([&] { return Server.GetMetrics().PlayersRemoved == Retired; });
			Require(!Old->HasReplicaField() && !Server.GetAcceptedPlayer(Previous), "retired projection survived");
			C.Session.reset();
			C.Game.reset();
			Join(1, 301);
			Require(C.ServerId != Previous && !Old->HasReplicaField(), "replacement inherited a projection");
		}
		for (std::size_t I = 0; I < Count; ++I) {
			const auto Far = Marker(Split ? I : 0);
			const std::array Focus{glm::vec3(8.5f, 8.5f, 8.5f), glm::vec3(8.5f, 8.5f, 48.5f),
				glm::vec3(Far.X * 2.f + .5f, .5f, .5f)};
			Require(Server.SetTrustedReplicationFocus(Clients[I].ServerId, Focus), "projection camera grant");
		}
		for (int I = 0; I < 20; ++I) (void)Advance();
		if (Split) {
			for (std::size_t I = 0; I < Count; ++I) {
				auto Shell = Find(*Clients[I].Game->DataModel, "FocusGrid");
				Require(Shell && Shell->HasReplicaField() && Shell->GetField().Get({0, 0, 0}) == Grid->GetField().Get({0, 0, 0}),
					"projection lost during recipient replacement");
			}
		}
		for (int Round = 0; Round < 26; ++Round) {
			EditServiceGrid(World, Grid, ++Revision);
			for (int Phase = 0; Phase < 10; ++Phase) {
				const auto Ns = Advance();
				if (Round >= 2)
					std::cout << "[Network:Projection] peers=" << Count << " split=" << Split << " round=" << Round
						<< " phase=" << Phase << " ns=" << Ns << '\n';
			}
			for (std::size_t I = 0; I < Count; ++I) {
				auto Shell = Find(*Clients[I].Game->DataModel, "FocusGrid");
				Require(Shell && Shell->HasReplicaField(), "projection did not install");
				Shell->RequireReplicaCoverage({{0, 0, 0}, {16, 16, 32}});
				const auto &Replica = Shell->GetField();
				Require(Replica.GetChannelCount() == 1 && Replica.GetChannel(0).Spec.Name == "powered" &&
					Replica.GetOccupiedCount() == 8194, "wrong projection or private channel");
				for (const auto P : {Cell{0, 0, 0}, Cell{15, 15, 31}})
					Require(Replica.Get(P) == Grid->GetField().Get(P), "projection did not converge");
				for (std::size_t J = 0; J < Count; ++J)
					Require((Replica.Get(Marker(J)).Definition == Brick) == (J == (Split ? I : 0)),
						"a marker crossed the camera boundary");
			}
		}
	}
	Require(!Server.GetMetrics().ProtocolRejects && Server.GetPeerIdentities().size() == Count, "projection protocol");
	for (auto &C : Clients) if (C.Session) C.Session->Stop();
	Wait([&] { return Server.GetMetrics().PlayersRemoved == Count + Retired; });
	Server.Stop();
	for (auto &C : Clients) if (C.Game) C.Game->Destroy();
	Runtime.Destroy();
}
