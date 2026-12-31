// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "BlockGridServiceTrace.hpp"
#include "PixelGridFixture.hpp"
#include "../../src/runtime/RuntimeWorkDiagnostics.hpp"
#include "gargantuan/Engine.hpp"
#include "gargantuan/Log.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/Camera.hpp"
#include "gargantuan/classes/Character.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/Player.hpp"
#if defined(GARGANTUAN_WITH_GNS)
#include "gargantuan/network/GameNetworkingSocketsTransport.hpp"
#endif
#include "gargantuan/network/SimulatedTransport.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/Renderer.hpp"

#include <SDL3/SDL.h>
#include <array>
#include <chrono>
#include <cmath>
#include <thread>

namespace {
	using namespace gargantuan;
	using namespace gargantuan::network;
	using namespace gargantuan::gridtest;
	using namespace std::chrono_literals;
	using Clock = std::chrono::steady_clock;
	constexpr auto Interval = 16'666'667ns;
	constexpr int Samples = 120;
	constexpr std::array Names{"LoadVolume", "LoadBoard"};
	using Grids = std::array<std::shared_ptr<BlockGrid>, 2>;

	std::uint64_t Elapsed(Clock::time_point Start) {
		return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - Start).count();
	}

	void Call(lua_State *L, int Arguments, int Results) {
		if (CallGameplay(L, Arguments, Results) != LUA_OK)
			throw std::runtime_error(lua_tostring(L, -1));
	}

	int Seed(ScriptEngine &Vm, bool Volume, bool Board, bool Heavy) {
		auto *L = Vm.L;
		ScriptSecurityScope Scope(ScriptSecurityContext::ServerRuntime());
		const auto Source = ReadFixture(GARGANTUAN_MIXED_FIXTURES "MixedGridLoad.luau");
		std::size_t Size{};
		auto *Code = luau_compile(Source.data(), Source.size(), &Vm.CompileOptions, &Size);
		Check(Code, "cannot compile load fixture");
		const auto Status = luau_load(L, "=MixedGridLoad", Code, Size, 0);
		std::free(Code);
		if (Status != LUA_OK) throw std::runtime_error(lua_tostring(L, -1));
		lua_pushboolean(L, Volume);
		lua_pushboolean(L, Board);
		lua_pushboolean(L, Heavy);
		Call(L, 3, 1);
		const int Ref = lua_ref(L, -1);
		lua_pop(L, 1);
		return Ref;
	}

	Grids Find(Workspace &Space) {
		Grids Found;
		for (std::size_t I = 0; I < Names.size(); ++I)
			Found[I] = std::dynamic_pointer_cast<BlockGrid>(Space.FindFirstChild(Names[I], false));
		return Found;
	}

	// Before granting focus pages the server may install only the character
	// clearance rectangle, which is far from both fully occupied test volumes.
	bool Resident(const BlockGrid &Grid) {
		return Grid.HasReplicaField() && Grid.GetField().GetOccupiedCount() > 0;
	}

	struct Client {
		HeadlessRenderer View{Vector2(960, 600)};
		std::unique_ptr<Engine> Game;
		std::unique_ptr<GameSession> Session;
		Grids Replicas;
		std::array<unsigned, 2> Seen{};
	};

	struct TickRow {
		std::uint64_t Edit{}, Server{}, Extract{}, Client{}, Active{}, Mesh{}, Bytes{}, Grid{}, Queue{}, Unavailable{};
	};

	struct EditTime { std::uint64_t Tick; Clock::time_point At; };
	struct Receipt { std::size_t Peer, Grid; unsigned Serial; std::uint64_t Ticks, Ns; };

	struct Trace {
		std::array<TickRow, Samples> Rows{};
		std::vector<EditTime> Edits;
		std::vector<Receipt> Receipts;
		Trace() {
			Edits.reserve(Samples);
			Receipts.reserve(6 * Samples);
		}

		void Observe(Client &Value, std::size_t Peer, std::uint64_t Tick) {
			for (std::size_t G = 0; G < Names.size(); ++G) {
				const auto &Replica = Value.Replicas[G];
				if (!Replica || !Resident(*Replica)) continue;
				unsigned Serial = 0;
				Replica->RequireReplicaCoverage({{0, 0, 0}, {24, 24, G == 0 ? 8 : 1}});
				const auto &Field = Replica->GetField();
				for (int I = 0; I < 6; ++I) {
					const auto Key = Field.Get({I, 0, 0}).Definition;
					Check(Key == blockgrid::Brick || Key == blockgrid::Stone, "missing marker");
					if (Key == blockgrid::Brick) Serial |= 1u << I;
				}
				auto &Last = Value.Seen[G];
				if (Serial == Last) continue;
				Check(Serial > Last && Serial <= Edits.size(), "stale or torn edit marker");
				const auto &Edit = Edits[Serial - 1];
				Receipts.push_back({Peer, G, Serial, Tick - Edit.Tick, Elapsed(Edit.At)});
				Last = Serial;
			}
		}

		void Report(const blockgrid::test::ServiceTransport &Link) const {
			for (int I = 0; I < Samples; ++I) {
				const auto &R = Rows[I];
				std::cout << "[Grid:Frame] i=" << I << " edit=" << R.Edit << " server=" << R.Server
					<< " extract=" << R.Extract << " client=" << R.Client << " active=" << R.Active
					<< " mesh=" << R.Mesh << " bytes=" << R.Bytes << " grid=" << R.Grid << " queue=" << R.Queue << " unavailable=" << R.Unavailable << '\n';
			}
			for (const auto &R : Receipts)
				std::cout << "[Grid:Receipt] peer=" << R.Peer << " owner=" << R.Grid << " serial=" << R.Serial
					<< " ticks=" << R.Ticks << " ns=" << R.Ns << '\n';
			for (std::size_t I = 0; I < Link.Peers.size(); ++I) {
				const auto &Peer = Link.Peers[I];
				const auto &T = Peer.Traffic;
				std::cout << "[Grid:Peer] peer=" << I << " offers=" << T.Offers << " retain=" << T.Retaining
					<< " cancels=" << T.Cancellations << " grid=" << T.Bytes << " fragments=" << T.Fragments << '\n';
				for (std::size_t M = 0; M < Peer.MotionCount; ++M) {
					const auto &Flight = Peer.Motion[M];
					std::cout << "[Grid:Motion] peer=" << I << " i=" << Flight.Sample << " ticks=" << Flight.Ticks
						<< " ns=" << Flight.Ns << " at=" << Flight.Callback << '\n';
				}
			}
		}
	};

	void RunSession(std::string_view Kind, bool Heavy, bool Profile, int Burst, bool Walk, bool Socket, bool Fast) {
		BootstrapNativeRuntimeSchema();
		auto Sim = SimulatedNetwork::Create({.BaseLatency = 1ms});
		const auto Transport = [&]() -> std::shared_ptr<IGameTransport> {
			if (!Socket) return Sim->CreateTransport();
#if defined(GARGANTUAN_WITH_GNS)
			GameNetworkingSocketsTransportConfiguration Config;
			if (Fast) Config.SendRate = 16 * 1024 * 1024;
			return std::make_shared<GameNetworkingSocketsTransport>(Config);
#else
			throw std::runtime_error("loopback profile requires GARGANTUAN_WITH_GNS");
#endif
		};
		auto Link = std::make_shared<blockgrid::test::ServiceTransport>(Transport());
		const TransportEndpoint Endpoint{"127.0.0.1", 36739};
		auto Limits = GameSessionConfiguration::DefaultLimits();
		Limits.MaximumReliableMessageBytes = Limits.MaximumSendBytesPerTick = 24 * 1024;
		Limits.MaximumMessagesPerTick = 16;
		auto World = std::make_shared<DataModel>();
		auto Ground = std::make_shared<Part>();
		Ground->SetAnchored(true);
		Ground->SetSize({1024, 1, 1024});
		Ground->SetParent(World->GetService("Workspace"));
		HeadlessRenderer ServerView(Vector2(64, 64));
		Engine Runtime(World, &ServerView, nullptr, {.Mode = RuntimeMode::NetworkServer, .AdmitSpatialContent = true});
		Runtime.ProcessService->Alive = true;
		const int Brush = Seed(*Runtime.Script, Kind != "pixel", Kind != "block", Heavy);
		const auto Sources = Find(*Runtime.Workspace);
		Check(bool(Sources[0]) == (Kind != "pixel") && bool(Sources[1]) == (Kind != "block"), "wrong workload");
		GameSession Server(Link, {.Role = GameSessionRole::Server, .Endpoint = Endpoint,
			.Limits = Limits, .SpatialContent = true}, &Runtime);
		std::array<Client, 3> Clients;
		Check(Server.Start().Succeeded(), "start session");
		Trace Data;
		glm::vec3 Eye{};
		std::uint64_t Tick = 0;
		int Sample = -1;
		const auto Step = [&] {
			const auto Start = Clock::now();
			TickRow Row;
			++Tick;
			for (auto &Peer : Link->Peers) Peer.Begin(Tick, Sample);
			if (Sample >= 0 && Sample % 12 < Burst) {
				auto *L = Runtime.Script->L;
				ScriptSecurityScope Scope(ScriptSecurityContext::ServerRuntime());
				const auto Before = Clock::now();
				lua_getref(L, Brush);
				lua_pushinteger(L, static_cast<int>(Data.Edits.size() + 1));
				Call(L, 1, 0);
				Row.Edit = Elapsed(Before);
				Data.Edits.push_back({Tick, Clock::now()});
			}
			if (!Socket) {
				Check(Sim->Advance(16ms), "advance transport");
				Sim->Pump();
			}
			(void)Server.Poll();
			for (std::size_t I = 0; I < Clients.size(); ++I) {
				if (I == 2 && Sample >= 0 && Sample % 4) continue;
				if (Clients[I].Session) Link->Peers[I].Poll(*Clients[I].Session);
			}
			const auto Before = Clock::now();
			Server.Step(Tick);
			Row.Server = Elapsed(Before);
			if (Server.GetStatus() == GameSessionStatus::Failed) throw std::runtime_error(Server.GetFailure());
			for (std::size_t I = 0; I < Clients.size(); ++I) {
				auto &Value = Clients[I];
				if (!Value.Session || Value.Session->GetStatus() == GameSessionStatus::Closed) continue;
				const auto Started = Clock::now();
				Value.Session->Step(Tick);
				if (Value.Session->GetStatus() == GameSessionStatus::Failed)
					throw std::runtime_error(Value.Session->GetFailure());
				if (!Value.Game) continue;
				if (Sample >= 0 && I == 0) {
					const float T = (Sample % 60) * .104719755f;
					Eye = {136.f + 8.f * std::sin(T), 16.f, 103.f - 48.f * std::cos(T)};
					runtime_detail::WorkSample Work{};
					{
						runtime_detail::WorkCapture Capture(&Work);
						Value.Game->Step();
					}
					Row.Client = Elapsed(Started);
					Row.Extract = Work[static_cast<std::size_t>(runtime_detail::WorkPhase::RenderPublication)].Nanoseconds;
					auto Packet = Value.View.TakeLastPublication();
					Check(Packet != nullptr, "missing render packet");
					const auto Actual = Packet->Frame.Camera.Position;
					if (glm::length(Actual - Eye) >= .001f)
						throw std::runtime_error("unexpected published camera " + std::to_string(Actual.x) +
							" " + std::to_string(Actual.y) + " " + std::to_string(Actual.z));
					for (const auto &Mesh : Packet->MeshCreates)
						Row.Mesh += Mesh.Vertices->size() * sizeof(RenderVertex) + Mesh.Indices->size() * sizeof(std::uint32_t);
					for (const auto &Patch : Packet->MeshVertexUpdates)
						Row.Mesh += Patch.Vertices->size() * sizeof(RenderVertex);
					const auto &Objects = Value.View.GetProjection().GetObjects();
					for (const auto &Grid : Value.Replicas) if (Grid) {
						const auto It = Objects.find(Grid->GetObjectId());
						// A superseded in-flight offer sends Forget, which withdraws
						// the old replica. Unavailable cells must not remain visible.
						if (Resident(*Grid))
							Check(It != Objects.end() && It->second.Visible, "resident grid disappeared");
						else
							Check(It == Objects.end(), "retired grid still visible");
					}
				} else {
					Value.Game->Step();
				}
				for (std::size_t G = 0; G < Names.size(); ++G) {
					const auto &Grid = Value.Replicas[G];
					if (Grid && !Resident(*Grid)) Row.Unavailable |= 1u << (2 * I + G);
				}
				if (!Data.Edits.empty()) Data.Observe(Value, I, Tick);
			}
			Runtime.Step();
			if (Sample >= 0) {
				Row.Queue = Server.GetMetrics().SchedulerQueuedReliableBytes;
				for (const auto &Peer : Link->Peers) {
					Row.Bytes += Peer.Bytes;
					Row.Grid += Peer.GridBytes;
				}
				Row.Active = Elapsed(Start);
				Data.Rows[Sample] = Row;
			} else if (Socket) {
				// Real loopback workers run on wall time during bootstrap and drain.
				std::this_thread::sleep_for(3ms);
			}
		};
		const auto Wait = [&](auto Done, const char *Label) {
			for (int I = 0; I < 500 && !Done(); ++I) Step();
			Check(Done(), Label);
		};
		const std::array Focus{glm::vec3(124.5f, 16.5f, .5f), glm::vec3(149.5f, 16.5f, -3.5f)};
		for (std::size_t I = 0; I < Clients.size(); ++I) {
			auto &Value = Clients[I];
			auto &Peer = Link->Peers[I];
			Value.Session = std::make_unique<GameSession>(Transport(), GameSessionConfiguration{
				.Role = GameSessionRole::Client, .Endpoint = Endpoint, .Limits = Limits,
				.ClientNonce = 100 + I, .SpatialContent = true});
			Check(Value.Session->Start().Succeeded(), "client start");
			Wait([&] { return Value.Session->GetStatus() == GameSessionStatus::Accepted; }, "client accepted");
			Value.Game = std::make_unique<Engine>(Value.Session->GetClientDataModel(), &Value.View, nullptr,
				EngineProviderConfiguration{.Mode = RuntimeMode::NetworkClient, .AdmitSpatialContent = true});
			Value.Game->ProcessService->Alive = true;
			Check(Value.Session->AttachClientRuntime(*Value.Game), "client runtime");
			Wait([&] {
				return std::ranges::any_of(Server.GetPeerIdentities(), [&](const auto &Id) {
					return Id.Connection == Peer.Server && Id.Nonce == 100 + I && Id.Ready;
				});
			}, "client ready");
			Check(Peer.Local == Value.Session->GetPrimaryConnection(), "wrong peer");
			Check(Server.SetTrustedReplicationFocus(Peer.Server, Focus), "trusted camera focus");
			Wait([&] {
				Value.Replicas = Find(*Value.Game->Workspace);
				for (std::size_t G = 0; G < Sources.size(); ++G)
					if (Sources[G] && (!Value.Replicas[G] || !Value.Replicas[G]->HasReplicaField())) return false;
				return true;
			}, "missing owner");
		}

		const auto Converge = [&] {
			std::array<std::vector<std::uint8_t>, 2> Expected;
			for (std::size_t G = 0; G < Sources.size(); ++G) if (Sources[G])
				Expected[G] = blockgrid::Encode(Sources[G]->GetField(), blockgrid::DataProfile::RelevantPeers);
			for (auto &Value : Clients) {
				for (std::size_t G = 0; G < Sources.size(); ++G) if (Sources[G]) {
					const auto &Copy = Value.Replicas[G];
					Wait([&] {
						return Copy->HasReplicaField() && Value.Seen[G] == Data.Edits.size() &&
							blockgrid::Encode(Copy->GetField(), blockgrid::DataProfile::RelevantPeers) == Expected[G];
					}, "public state did not converge");
					Copy->RequireReplicaCoverage({{0, 0, 0}, {24, 24, G == 0 ? 8 : 1}});
				}
			}
		};
		Converge();
		Clients[0].Game->Workspace->GetCurrentCamera()->SetCameraType(Enums::CameraType::Scriptable);
		if (Walk) (void)Clients[0].Game->ProcessEvent(KeyEvent{
			.Device = {1}, .Physical = PhysicalKey::W, .Logical = LogicalKey::W, .State = ButtonState::Pressed});
		for (int I = 0; I < 24; ++I) Step();
		Converge();
		const auto Actor = [&]() -> std::shared_ptr<Character> {
			const auto Local = Clients[0].Game->Players->GetLocalPlayer().value();
			for (const auto &Player : Runtime.Players->GetPlayers())
				if (Player->GetPlayerId() == Local->GetPlayerId()) return Player->GetCharacter().value();
			throw std::runtime_error("moving peer has no server character");
		}();
		const auto StartPosition = Actor->GetPosition();
		// The network character's default camera runs on PreRender. Supply the
		// controlled path after its own update and verify the actual published eye.
		const auto Pan = Clients[0].Game->RunService->PreRender->Connect([&](float) {
			if (Sample >= 0) Clients[0].Game->Workspace->GetCurrentCamera()->SetCFrame(CFrame(Eye.x, Eye.y, Eye.z));
		});
		for (auto &Peer : Link->Peers) Peer.Traffic = {};
		// Only the deterministic regression introduces backpressure. The timed
		// profiles use the same slow polling cadence without an artificial refusal.
		if (!Profile) Link->Peers[2].BlocksLeft = 2;
		auto Due = Clock::now();
		for (Sample = 0; Sample < Samples; ++Sample) {
			if (Profile) std::this_thread::sleep_until(Due);
			Step();
			Due += Interval;
		}
		Sample = -1;
		Pan->Disconnect();
		const auto Travel = glm::distance(Actor->GetPosition(), StartPosition);
		if (Walk) Check(Travel > 1.f, "no authoritative movement during camera profile");
		const auto Last = Tick;
		for (int I = 0; I < 5; ++I) {
			if (Profile) std::this_thread::sleep_until(Due);
			Step();
			Due += Interval;
		}
		Converge();
		if (Socket) Wait([&] {
			return std::ranges::all_of(Link->Peers, [](const auto &Peer) { return Peer.MotionCount == Peer.MotionSent; });
		}, "native callbacks did not drain");
		for (const auto &Peer : Link->Peers) {
			Check(!Peer.Invalid && Peer.MotionCount && Peer.MotionCount == Peer.MotionSent, "lost callback");
			Check(!Peer.Stopping && !Peer.Closed && !Peer.RejectedAfterStop, "transport closed before teardown");
			if (Burst) Check(Peer.Traffic.Fragments, "no streamed cells");
		}
		if (!Profile) {
			const auto &Slow = Link->Peers[2];
			Check(Slow.Blocks == 2 && Slow.Recovered == 1 && Slow.Held.empty(), "lost a blocked reliable head");
		}
		const auto Stats = Server.GetMetrics();
		Check(!Stats.ProtocolRejects && !Stats.RejectedHandshakes && Stats.PlayersCreated == 3 &&
			!Stats.PlayersRemoved && Server.GetPeerIdentities().size() == 3, "unexpected peer loss");
		if (Profile) Data.Report(*Link);
		std::cout << "[Grid:Travel] socket=" << Socket << " fast=" << Fast << " distance=" << Travel << '\n';
		std::cout << "[Grid:Mixed] kind=" << Kind << " heavy=" << Heavy << " edits=" << Data.Edits.size()
			<< " observations=" << Data.Receipts.size() << " drain=" << (Tick - Last) << '\n' << std::flush;
		lua_unref(Runtime.Script->L, Brush);
		for (std::size_t I = 0; I < Clients.size(); ++I) {
			Clients[I].Replicas = {};
			Link->Peers[I].Stopping = true;
			Clients[I].Session->Stop();
		}
		Wait([&] { return Server.GetPeerIdentities().empty() && Server.GetMetrics().PlayersRemoved == 3; },
			"incomplete teardown");
		Server.Stop();
		if (Profile) {
			for (std::size_t I = 0; I < Link->Peers.size(); ++I)
				std::cout << "[Grid:Teardown] peer=" << I << " rejectedAfterStop=" << Link->Peers[I].RejectedAfterStop << '\n';
		}
		for (auto &Value : Clients) Value.Game->Destroy();
		Runtime.Destroy();
	}
}

int main(int Count, char **Arguments) {
	SDL_SetLogPriority(gargantuan::LogCategory::App, SDL_LOG_PRIORITY_WARN);
	try {
		const std::string_view Option = Count > 1 ? Arguments[1] : "";
		const bool Fast = Option == "--profile-gns-fast";
		const bool Socket = Option == "--profile-gns" || Fast;
		const bool Profile = (Count == 4 || Count == 6) && (Socket || Option == "--profile");
		const std::string_view Kind = Profile ? Arguments[2] : "mixed", Mode = Profile ? Arguments[3] : "heavy";
		const std::string_view Pattern = Count == 6 ? Arguments[4] : "burst", Motion = Count == 6 ? Arguments[5] : "walk";
		if ((Count != 1 && !Profile) || (Motion != "walk" && Motion != "still") ||
			(Pattern != "idle" && Pattern != "single" && Pattern != "burst") || (Kind != "block" && Kind != "pixel" && Kind != "mixed") ||
			(Mode != "plain" && Mode != "heavy"))
			throw std::runtime_error("usage [--profile|--profile-gns|--profile-gns-fast block|pixel|mixed plain|heavy [idle|single|burst still|walk]]");
		RunSession(Kind, Mode == "heavy", Profile, Pattern == "idle" ? 0 : Pattern == "single" ? 1 : 2,
			Motion == "walk", Socket, Fast);
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Grid:Mixed] " << Error.what() << '\n';
		return 1;
	}
}
