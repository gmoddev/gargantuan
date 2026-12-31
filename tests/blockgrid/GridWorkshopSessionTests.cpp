// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "PixelGridFixture.hpp"
#include "gargantuan/Engine.hpp"
#include "gargantuan/Log.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/Player.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/network/GameSession.hpp"
#include "gargantuan/network/SimulatedTransport.hpp"
#include "gargantuan/packaging/PackageBuilder.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/Renderer.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <thread>

namespace {
	using namespace gargantuan;
	using namespace gargantuan::network;
	using namespace gargantuan::gridtest;
	using namespace std::chrono_literals;
	using Clock = std::chrono::steady_clock;
	constexpr std::array Names{"Quarry", "WorkMeter"};

	auto Find(Engine &Host, const char *Name) {
		return std::dynamic_pointer_cast<BlockGrid>(Host.Workspace->FindFirstChild(Name, false));
	}

	struct Peer {
		HeadlessRenderer View{Vector2(320, 200)};
		std::vector<std::string> Replies;
		std::unique_ptr<Engine> Host;
		std::unique_ptr<GameSession> Session;
		std::uint64_t Nonce{};
		bool PauseIncoming{};
		bool Active() const { return Session && Session->GetStatus() != GameSessionStatus::Closed; }

		void Key(PhysicalKey Physical, LogicalKey Logical, ButtonState State) {
			(void)Host->ProcessEvent(KeyEvent{.Device = {1}, .Physical = Physical, .Logical = Logical, .State = State});
		}
	};

	void RunWorkshop(const char *Directory) {
		BootstrapNativeRuntimeSchema();
		DiskFilesystem Files(Directory);
		const auto World = Project::fromExisting(&Files).DeserializeGame();
		World->InitializeLoadedProjectRevision();
		const auto Network = SimulatedNetwork::Create({.BaseLatency = 1ms});
		const TransportEndpoint Address{"127.0.0.1", 36578};
		std::string Error;
		auto Now = Clock::now();
		const auto Log = [&](std::string Level, std::string Text) {
			if (Level == "Error" && Error.empty()) Error = Text;
			if (Level == "Error" || Text.find("[GridWorkshop:") != std::string::npos)
				std::cout << "[Grid:Session] " << Text << '\n';
		};
		HeadlessRenderer ServerView(Vector2(320, 200));
		Engine Host(World, &ServerView, Log, {.AudioEnabled = false, .Mode = RuntimeMode::NetworkServer, .AdmitSpatialContent = true});
		Host.ProcessService->Alive = true;
		Host.SetDevelopmentClock([&] { return Now; });
		const auto Limits = GameSessionConfiguration::DefaultLimits();
		GameSession Server(Network->CreateTransport(), {.Role = GameSessionRole::Server, .Endpoint = Address,
			.Limits = Limits, .SpatialContent = true}, &Host);
		Check(Server.Start().Succeeded(), "server start");
		Host.Script->RunBootstrapScript(std::dynamic_pointer_cast<Script>(World->FindFirstChild("Workshop", false)));
		std::array<Peer, 3> Peers;
		std::uint64_t Tick = 0;
		const auto Step = [&] {
			Now += 16'666'667ns;
			Check(Network->Advance(17ms), "advance");
			Network->Pump();
			(void)Server.Poll();
			for (auto &P : Peers) if (P.Active() && !P.PauseIncoming) (void)P.Session->Poll();
			Host.Step();
			for (auto &P : Peers) if (P.Active() && P.Host) P.Host->Step();
			Server.Step(++Tick);
			if (Server.GetStatus() == GameSessionStatus::Failed) throw std::runtime_error(Server.GetFailure());
			for (auto &P : Peers) if (P.Active()) {
				P.Session->Step(P.Host ? P.Host->GetSimulationTick() : Tick);
				if (P.Session->GetStatus() == GameSessionStatus::Failed) throw std::runtime_error(P.Session->GetFailure());
			}
			if (!Error.empty()) throw std::runtime_error(Error);
		};
		const auto Wait = [&](auto Done, const char *Label) {
			for (int I = 0; I < 360 && !Done(); ++I) Step();
			if (!Done()) throw std::runtime_error(std::string(Label) + " at tick " + std::to_string(Tick));
		};
		Wait([&] { return Find(Host, "WorkMeter") != nullptr; }, "server sample startup");
		const auto Quarry = Find(Host, "Quarry");
		Check(Quarry && Quarry->GetField().GetOccupiedCount() == 264, "unexpected authored cells");
		const auto Join = [&](Peer &P, std::uint64_t Nonce) {
			P.Nonce = Nonce;
			P.Session = std::make_unique<GameSession>(Network->CreateTransport(), GameSessionConfiguration{
				.Role = GameSessionRole::Client, .Endpoint = Address, .Limits = Limits, .ClientNonce = Nonce, .SpatialContent = true});
			Check(P.Session->Start().Succeeded(), "client start");
			Wait([&] { return P.Session->GetStatus() == GameSessionStatus::Accepted; }, "client acceptance");
			auto Replica = P.Session->GetClientDataModel();
			const auto Count = PackageBuilder::HydrateClientCode(World, Replica);
			const auto Controls = std::dynamic_pointer_cast<Script>(Replica->FindFirstChild("Controls", false));
			Check(Count && Controls && !Controls->GetSource().empty(), "missing packaged controls");
			P.Host = std::make_unique<Engine>(Replica, &P.View, [&, Target = &P](std::string Level, std::string Text) {
				Log(Level, Text);
				constexpr std::string_view Prefix = "[GridWorkshop:Result] ";
				if (Text.starts_with(Prefix)) Target->Replies.push_back(Text.substr(Prefix.size()));
			}, EngineProviderConfiguration{.AudioEnabled = false, .Mode = RuntimeMode::NetworkClient, .AdmitSpatialContent = true});
			P.Host->SetDevelopmentClock([&] { return Now; });
			P.Host->ProcessService->Alive = true;
			Check(P.Session->AttachClientRuntime(*P.Host), "attach");
			Wait([&] {
				return std::ranges::any_of(Server.GetPeerIdentities(), [&](const auto &Id) { return Id.Nonce == Nonce && Id.Ready; });
			}, "peer readiness");
			const std::array Focus{glm::vec3(0, 3, -5), glm::vec3(6.5f, 3, -3)};
			for (const auto &Id : Server.GetPeerIdentities()) if (Id.Nonce == Nonce)
				Check(Server.SetTrustedReplicationFocus(Id.Connection, Focus), "trusted focus");
		};
		const auto Converge = [&] {
			for (const char *Name : Names) {
				const auto Source = Find(Host, Name);
				// The public page stream omits unused definitions (jade on the idle meter).
				const auto Public = Source->GetField().CapturePages({.Whole = true});
				Check(Public.has_value(), "workshop exceeded the whole-stream limit");
				blockgrid::ReplicaCoverage Coverage;
				const auto Expected = blockgrid::Encode(blockgrid::Field::DecodePages(Public->Bytes, Coverage),
					blockgrid::DataProfile::RelevantPeers);
				for (auto &P : Peers) if (P.Active()) {
					Wait([&] {
						const auto Grid = Find(*P.Host, Name);
						return Grid && Grid->HasReplicaField() &&
							blockgrid::Encode(Grid->GetField(), blockgrid::DataProfile::RelevantPeers) == Expected;
					}, Name);
					Find(*P.Host, Name)->RequireReplicaCoverage(Source == Quarry ?
						blockgrid::Region{{-5, 0, -7}, {6, 8, -2}} : blockgrid::Region{{-23, -4, 0}, {10, 14, 1}});
				}
			}
		};
		const auto ReadyTool = [&] {
			// Mining.luau uses real os.clock for cooldown and expiry.
			std::this_thread::sleep_for(140ms);
		};
		const auto Use = [&](Peer &P, PhysicalKey Key, LogicalKey Logical, std::string_view Result) {
			ReadyTool();
			const auto Before = P.Replies.size();
			P.Key(Key, Logical, ButtonState::Pressed);
			Step();
			P.Key(Key, Logical, ButtonState::Released);
			Wait([&] { return P.Replies.size() > Before; }, "missing tool reply");
			if (P.Replies.size() != Before + 1 || P.Replies.back() != Result)
				throw std::runtime_error("expected one " + std::string(Result) + ", received " + P.Replies.back());
		};
		constexpr blockgrid::Cell Front{0, 2, -5};
		const auto Inspect = [&](unsigned Material, unsigned Wear, int Width) {
			const auto &Rock = Quarry->GetField();
			Check(Rock.Get(Front).Definition == Material, "wrong front material");
			Check(Rock.GetOccupiedCount() == (Material ? 264 : 263), "unexpected quarry occupancy");
			Check(Rock.GetOverrideCount() == Wear, "unexpected override count");
			if (Material) Check(Rock.GetValue(Front, Rock.GetChannelId("wear")) == Wear, "wrong wear");
			const auto &Meter = Find(Host, "WorkMeter")->GetField();
			Check(Meter.Get({-23, -4, 0}).Definition == Meter.GetDefinitionId("project:slate") &&
				Meter.Get({2, 11, 0}).Definition == Meter.GetDefinitionId("project:steel"),
				"meter edit overwrote the surrounding frame or pickaxe");
			for (int Y = 0; Y < 4; ++Y) for (int X = 0; X < 10; ++X) {
				const auto Key = (Y == 0 || Y == 3 || X == 0 || X == 9) ? "project:brass" :
					X <= Width ? "project:jade" : "project:slate";
				Check(Meter.Get({X, Y, 0}).Definition == Meter.GetDefinitionId(Key), "wrong meter reading");
			}
			Converge();
		};
		const auto Leave = [&](Peer &P) {
			P.Session->Stop();
			Wait([&] {
				return std::ranges::none_of(Server.GetPeerIdentities(), [&](const auto &Id) { return Id.Nonce == P.Nonce; });
			}, "peer cleanup");
			P.Host->Destroy();
			P.Session.reset();
			P.Host.reset();
		};
		auto &[A, B, C] = Peers;
		Join(A, 101);
		Inspect(blockgrid::Stone, 0, 0);
		for (int I = 0; I < 90; ++I) Step();
		Join(B, 102);
		// Hold only B's poll until A's first chip. B must install the new wear and meter,
		// even though its bootstrap described the undamaged wall.
		B.PauseIncoming = true;
		Use(A, PhysicalKey::E, LogicalKey::E, "Damaged");
		const auto Pending = Find(*B.Host, "Quarry");
		Check(!Pending || !Pending->HasReplicaField() || Pending->GetField().GetOccupiedCount() < 264, "expected in-flight baseline");
		B.PauseIncoming = false;
		Inspect(blockgrid::Stone, 1, 4);
		for (int I = 0; I < 90; ++I) Step();

		// The two default spawns face the same cell. Give both players one input frame.
		ReadyTool();
		const auto Revision = Quarry->GetField().GetRevision();
		for (auto *P : {&A, &B}) P->Key(PhysicalKey::E, LogicalKey::E, ButtonState::Pressed);
		Step();
		for (auto *P : {&A, &B}) P->Key(PhysicalKey::E, LogicalKey::E, ButtonState::Released);
		Wait([&] { return A.Replies.size() >= 2 && !B.Replies.empty(); }, "competing swings");
		Check(A.Replies.size() == 2 && B.Replies.size() == 1 &&
			((A.Replies.back() == "Broken" && B.Replies.back() == "Stale") ||
			 (B.Replies.back() == "Broken" && A.Replies.back() == "Stale")), "expected one winner");
		Check(Quarry->GetField().GetRevision() == Revision + 1, "duplicate break");
		Inspect(0, 0, 8);
		Leave(A);
		const auto Remaining = Host.Players->GetPlayers();
		Check(Remaining.size() == 1, "departed player survived");
		const auto PreviousId = Remaining.front()->GetPlayerId();
		const auto Permit = [&](bool Allowed) {
			Check(Remaining.front()->ApplyAttributeMutation("CanUsePickaxe", WireValue(Allowed),
				ScriptSecurityContext::ServerRuntime()) == MutationStatus::Success, "server permission update");
		};
		Permit(false);
		const auto AfterBreak = Quarry->GetField().GetRevision();
		Use(B, PhysicalKey::B, LogicalKey::B, "Denied");
		Check(Quarry->GetField().GetRevision() == AfterBreak, "denied placement changed the quarry");
		Inspect(0, 0, 8);
		Permit(true);
		Use(B, PhysicalKey::B, LogicalKey::B, "Placed");
		Inspect(blockgrid::Brick, 0, 0);
		Use(B, PhysicalKey::E, LogicalKey::E, "Broken");
		Inspect(0, 0, 8);
		Use(B, PhysicalKey::R, LogicalKey::R, "Replaced");
		Check(Quarry->GetField().Get({0, 2, -6}).Definition == blockgrid::Brick, "replacement missed back layer");
		Inspect(0, 0, 0);
		Leave(B);
		Check(Server.GetPeerIdentities().empty(), "old connection survived reconnect boundary");
		Join(C, 103);
		Check(C.Host->Players->GetLocalPlayer().value()->GetPlayerId() != PreviousId,
			"fresh connection reused the previous identity");
		Check(Quarry->GetField().Get({0, 2, -6}).Definition == blockgrid::Brick, "lost replacement on rejoin");
		Inspect(0, 0, 0);
		for (int I = 0; I < 90; ++I) Step();
		Use(C, PhysicalKey::B, LogicalKey::B, "Placed");
		Inspect(blockgrid::Brick, 0, 0);
		Leave(C);
		Check(Host.Players->GetPlayers().empty(), "orphaned players");
		Server.Stop();
		Host.Destroy();
		std::cout << "[Grid:Session] workshop complete at tick " << Tick << '\n';
	}
}

int main(int Count, char **Arguments) try {
	SDL_SetLogPriority(gargantuan::LogCategory::App, SDL_LOG_PRIORITY_WARN);
	Check(Count == 2, "expected temporary sample project");
	RunWorkshop(Arguments[1]);
	return 0;
} catch (const std::exception &Error) {
	std::cerr << "[Grid:Session] " << Error.what() << '\n';
	return 1;
}
