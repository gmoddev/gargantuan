// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "Materials.hpp"
#include "gargantuan/classes/Camera.hpp"
#include "gargantuan/classes/RemoteEvent.hpp"
#include "gargantuan/datatypes/RaycastParams.hpp"
#include "gargantuan/network/GameSession.hpp"
#include "gargantuan/network/SimulatedTransport.hpp"
#include "gargantuan/network/TerrainSession.hpp"
#include "terrain/ScenePersistence.hpp"

#include "PeerView.hpp"
#include <fstream>
#include <iostream>
#include <thread>

namespace basin {
	namespace {
		using namespace network;
		using namespace std::chrono_literals;
		constexpr int PartySize = 4, Rounds = 16;
		constexpr auto Interval = 16667us;

		struct Client {
			HeadlessRenderer View;
			Client(PeerView *Observer = nullptr)
				: View(
					  Observer ? Vector2(float(Observer->Width), float(Observer->Width * 9 / 16)) : Vector2(640, 360),
					  Observer ? HeadlessRenderer::PublicationMode::DeferredGpuPresentation
							   : HeadlessRenderer::PublicationMode::SemanticOnly
				  ) {}
			std::unique_ptr<Engine> Game;
			std::unique_ptr<GameSession> Session;
			std::shared_ptr<RemoteEvent> Action;
			ConnectionId Id{};
			std::uint64_t Nonce{}, Gaps{}, Shown{};
			void Close() {
				if (Session) Session->Stop();
				Action.reset();
				Session.reset();
				if (Game) Game->Destroy();
				Game.reset();
			}
			Grid Replica(int Key) const {
				return std::dynamic_pointer_cast<BlockGrid>(
					Game->Workspace->FindFirstChild("Basin" + std::to_string(Key), false)
				);
			}
			void Send(int Round) {
				Require(
					Action && Action->GetRemoteManager() &&
						Action->GetRemoteManager()
							->SendEvent(Session->GetPrimaryConnection().value(), Action->GetNetworkObjectId(), {Round})
							.Accepted(),
					"tool input rejected"
				);
			}
		};
		struct ActionTime {
			Clock::time_point Input, Start, Done;
			std::uint64_t Sent{}, Applied{};
			std::array<bool, PartySize> Observed{};
		};

		void Healthy(GameSession &Session) {
			if (Session.GetStatus() == GameSessionStatus::Failed)
				throw std::runtime_error("session " + Session.GetFailure());
			Require(Session.GetStatus() != GameSessionStatus::Closed, "session closed");
		}

		void PointCamera(Engine &Runtime, int I) {
			auto Lens = Runtime.Workspace->GetCurrentCamera();
			Lens->SetCameraType(Enums::CameraType::Scriptable);
			Lens->SetCFrame(CFrame::lookAt({.25f + .5f * I, 1.68f, 9.5f}, {1, 1.65f, 5}, {0, 1, 0}));
		}

		// Replica pages compact the palette to definitions used in the interest
		// window. An unused material is omitted and numeric IDs can differ.
		bool SameCell(const blockgrid::Field &Actual, const blockgrid::Field &Expected, Cell P) {
			const auto A = Actual.Get(P), B = Expected.Get(P);
			if (A.Orientation != B.Orientation) return false;
			if (A.Definition <= blockgrid::Brick || B.Definition <= blockgrid::Brick)
				return A.Definition == B.Definition;
			return Actual.GetDefinition(A.Definition) == Expected.GetDefinition(B.Definition);
		}
		bool SameLayer(const Grid &Replica, const Grid &Source, int Id) {
			if (!Replica || !Replica->HasReplicaField()) return false;
			const auto &Actual = Replica->GetField();
			const auto &Expected = Source->GetField();
			if (Actual.GetOccupiedCount() != Expected.GetOccupiedCount()) return false;
			const Cell Size = Id == Signal ? Cell{12, 8, 1} : Id == Grove ? Cell{12, 18, 12} : Cell{8, 8, 4};
			for (int Z = 0; Z < Size.Z; ++Z)
				for (int Y = 0; Y < Size.Y; ++Y)
					for (int X = 0; X < Size.X; ++X)
						if (!SameCell(Actual, Expected, {X, Y, Z})) return false;
			Replica->RequireReplicaCoverage({{}, Size});
			return true;
		}

		bool SameGround(const Client &C, const World &W) {
			const auto &Local = C.Game->Workspace->GetOwnedTerrain()->GetField();
			for (const auto &[At, Sample] : W.State.Density)
				if (Local.Read(At) != Sample) return false;
			return true;
		}

		bool SameDistrict(Client &C, World &W) {
			for (int Id : {Forge, Grove, Signal}) {
				if (!SameLayer(C.Replica(Id), W.Owners.at(Id), Id)) return false;
			}
			const auto &Local = C.Game->Workspace->GetOwnedTerrain()->GetField();
			const auto &Server = W.Space->GetOwnedTerrain()->GetField();
			for (const auto &At : {terrain::SamplePoint{6, -1, -4}, {-1, -1, 0}, {5, -2, 5}})
				if (Local.Read(At) != Server.Read(At)) return false;
			return SameGround(C, W);
		}
	}

	void FourPlayers(PeerView *Observer) {
		using namespace network;
		World W;
		W.CheckScene();
		W.OpenDistrict();
		auto Action = std::make_shared<RemoteEvent>();
		Action->SetName("KilnInput");
		Action->SetParent(W.Game);
		const auto Project = ProjectId::New();
		const auto Content = terrain::CaptureSceneTerrain(*W.Game, Project).value();
		const auto Source = MakeWorkspaceTerrainSender(Project, 1, Content.Artifacts, Content.ManifestDigest);
		const auto Sink = MakeTerrainReceiver(Project, 1, Content.ManifestDigest, Content.Index.Grid);
		const auto Initial = SelectTerrainSessionWindow(*Source, {0, 0, 0});
		std::cout << "[Basin:District] initialTerrainBytes=" << Initial.Size
				  << " artifacts=" << Initial.Artifacts.size() << " grids=" << W.Owners.size()
				  << " forestTrees=" << W.Work.Trees << " seed=" << Seed << " simulatedStepUs=" << Interval.count()
				  << std::endl;
		auto Sim = SimulatedNetwork::Create({.Seed = Seed, .BaseLatency = 4ms});
		auto Link = Sim->CreateTransport();
		const TransportEndpoint Endpoint{"127.0.0.1", 36739};
		const auto Limits = GameSessionConfiguration::DefaultLimits();
		HeadlessRenderer View({640, 360});
		Engine Host(
			W.Game,
			&View,
			nullptr,
			{.Mode = RuntimeMode::NetworkServer,
			 .AdmitNetworkTerrain = true,
			 .AdmitSpatialContent = true,
			 .DeferStartup = true}
		);
		Host.ProcessService->Alive = true;
		Host.Players->SetCharacterAutoLoads(false);
		GameSession Server(
			Link,
			{.Role = GameSessionRole::Server,
			 .Endpoint = Endpoint,
			 .Limits = Limits,
			 .TerrainBootstrap = Source,
			 .SpatialContent = true},
			&Host
		);
		std::array<Client, PartySize> Team{Client(Observer), Client(), Client(), Client()};
		std::array<ActionTime, PartySize> Commands{};
		std::uint64_t Tick{}, RetiredSent{}, RetiredReceived{};
		int Round = 0, Received = 0;
		bool Rejected = false;
		struct Cleanup {
			GameSession &Server;
			Engine &Host;
			std::array<Client, PartySize> &Team;
			~Cleanup() {
				for (auto &C : Team)
					C.Close();
				Server.Stop();
				Host.Destroy();
			}
		} End{Server, Host, Team};
		Require(Server.Start().Succeeded(), "session start");
		std::ofstream Frames("Session.csv"), Receipts("Receipts.csv"), Rejoin("Rejoin.csv");
		Frames << "Tick,Round,Ready,ServerMs,ClientsMs,HostMs,QueueBytes\n";
		for (auto *Stream : {&Receipts, &Rejoin})
			*Stream << "Round,From,To,Sent,Applied,Seen,InputMs,EditMs,ReplicaMs,TotalMs,Kind\n";
		auto Record = [&](std::ostream &Out, int I, int J, const char *Kind) {
			auto &T = Commands[I];
			Require(!T.Observed[J] && T.Sent && T.Applied >= T.Sent, "duplicate or unordered receipt");
			T.Observed[J] = true;
			const auto Now = Clock::now();
			Out << Round << ',' << I << ',' << J << ',' << T.Sent << ',' << T.Applied << ',' << Tick << ','
				<< Ms(T.Start - T.Input) << ',' << Ms(T.Done - T.Start) << ',' << Ms(Now - T.Done) << ','
				<< Ms(Now - T.Input) << ',' << Kind << '\n';
		};
		// Metrics.ReadyPeers counts admissions cumulatively. Count active
		// identities for retirement, convergence and the per-tick trace.
		auto Ready = [&] {
			return std::ranges::count_if(Server.GetPeerIdentities(), [](const auto &Id) { return Id.Ready; });
		};
		const Pacer FrameClock;
		auto Next = Clock::now();
		auto Exchange = [&] {
			if (Observer) Observer->Safety.Poll();
			FrameClock.Wait(Next + Interval);
			Next = Clock::now();
			Require(Sim->Advance(Interval), "simulation step");
			Sim->Pump();
			(void)Server.Poll();
			for (auto &C : Team)
				if (C.Session) (void)C.Session->Poll();
			const auto Begin = Clock::now();
			Server.Step(++Tick);
			Healthy(Server);
			Require(!Rejected, "bad input, duplicate or refused action");
			const auto Split = Clock::now();
			RenderPublicationPtr First;
			for (auto &C : Team)
				if (C.Session) {
					C.Session->Step(Tick);
					Healthy(*C.Session);
					if (!C.Game) continue;
					if (&C == &Team.front()) {
						// Keep the first client's viewpoint on the pending interaction.
						if (Round == Rounds + 1)
							C.Game->Workspace->GetCurrentCamera()->SetCFrame(
								CFrame::lookAt({-5, 2, 11}, {-5, 3, 4}, {0, 1, 0})
							);
						else if (Round == Rounds + 2)
							C.Game->Workspace->GetCurrentCamera()->SetCFrame(
								CFrame::lookAt({8, 6, 0}, {6, 0, -4}, {0, 1, 0})
							);
						else
							PointCamera(*C.Game, 0);
					}
					C.Game->Step();
					auto Packet = C.View.TakeLastPublication();
					Require(
						Packet && Packet->VisualAttachmentsComplete && Packet->Diagnostics.empty(), "peer publication"
					);
					if (Observer && &C == &Team.front()) First = std::move(Packet);
					if (Round > 0 && Round <= Rounds) {
						auto Grid = C.Replica(Forge);
						if (!Grid || !Grid->HasReplicaField())
							++C.Gaps;
						else {
							const auto &Visible = C.View.GetProjection().GetObjects();
							const auto It = Visible.find(Grid->GetObjectId());
							if (It != Visible.end() && It->second.Visible) ++C.Shown;
						}
					}
				}
			const auto StepAt = Clock::now();
			Host.Step();
			W.FinishCarve();
			const auto Finish = Clock::now();
			if (Observer) Observer->Draw(std::move(First), Tick, Round, Next);
			if (Round == Rounds + 3 && Commands[0].Applied) {
				// Time the interleaved mine for originals and replacement separately.
				// The replacement has to receive the edited field, even when the
				// changed cell is now air in a previously unavailable page.
				for (int J = 0; J < PartySize; ++J) {
					const auto &C = Team[J];
					if (!C.Game || Commands[0].Observed[J]) continue;
					if (SameLayer(C.Replica(Forge), W.Owners.at(Forge), Forge)) Record(Rejoin, 0, J, "Rejoin");
				}
			}
			const auto Metrics = Server.GetMetrics();
			Frames << Tick << ',' << Round << ',' << Ready() << ',' << Ms(Split - Begin) << ',' << Ms(StepAt - Split)
				   << ',' << Ms(Finish - StepAt) << ',' << Metrics.SchedulerQueuedReliableBytes << '\n';
			Require(Tick < 2100, "session time budget");
		};
		auto Wait = [&](auto Done, const char *Text) {
			for (int J = 0; J < 360; ++J) {
				if (Done()) return;
				Exchange();
			}
			std::cerr << "[Basin:Wait] tick=" << Tick << " round=" << Round << " ready=" << Ready()
					  << " events=" << Received << std::endl;
			for (auto &C : Team)
				if (C.Game) {
					std::cerr << "[Basin:Replica] nonce=" << C.Nonce << " action=" << bool(C.Action)
							  << " bound=" << bool(C.Action && C.Action->GetRemoteManager())
							  << " same=" << SameDistrict(C, W) << " gaps=" << C.Gaps << '\n';
					for (int Key : {Forge, Grove, Signal, Village, Construction, DistrictWood}) {
						const auto Grid = C.Replica(Key);
						std::cerr << "[Basin:Layer] key=" << Key << " present=" << bool(Grid)
								  << " content=" << (Grid && Grid->HasReplicaField());
						if (Grid && Grid->HasReplicaField()) {
							const auto &Target = W.Owners.at(Key)->GetField();
							const auto &Actual = Grid->GetField();
							std::cerr << " cells=" << Actual.GetOccupiedCount() << "/" << Target.GetOccupiedCount();
						}
						std::cerr << '\n';
					}
				}
			throw std::runtime_error(Text);
		};

		auto Begin = [&](Client &C, std::uint64_t Nonce) {
			C.Nonce = Nonce;
			C.Session = std::make_unique<GameSession>(
				Sim->CreateTransport(),
				GameSessionConfiguration{
					.Role = GameSessionRole::Client,
					.Endpoint = Endpoint,
					.Limits = Limits,
					.ClientNonce = Nonce,
					.TerrainBootstrap = Sink,
					.SpatialContent = true
				}
			);
			Require(C.Session->Start().Succeeded(), "client start");
		};
		auto Attach = [&](int Index) {
			auto &C = Team[Index];
			Wait([&] { return C.Session->GetStatus() == GameSessionStatus::Accepted; }, "admission");
			C.Game = std::make_unique<Engine>(
				C.Session->GetClientDataModel(),
				&C.View,
				nullptr,
				EngineProviderConfiguration{
					.Mode = RuntimeMode::NetworkClient,
					.AdmitNetworkTerrain = true,
					.AdmitSpatialContent = true,
					.DeferStartup = true
				}
			);
			C.Game->ProcessService->Alive = true;
			if (!C.Session->AttachClientRuntime(*C.Game))
				throw std::runtime_error(
					"client " + std::to_string(Index) + " attachment tick=" + std::to_string(Tick) + " collision=" +
					std::to_string(C.Game->Workspace->IsTerrainCollisionReady()) + " reason=" + C.Session->GetFailure()
				);
			Wait(
				[&] {
					for (auto &Id : Server.GetPeerIdentities())
						if (Id.Nonce == C.Nonce && Id.Ready) {
							C.Id = Id.Connection;
							return true;
						}
					return false;
				},
				"session readiness"
			);
			PointCamera(*C.Game, Index);
			// Keep the actor first for Terrain and cover both interactive props
			// explicitly. Grid interest is in 8-cell leaves per owner's local space.
			const std::array Focus{Vec(.25f + .5f * Index, 1.68f, 9.5f), Vec(-5.5f, 5, 4.5f), Vec(6, 3, 3.25f)};
			Require(Server.SetTrustedReplicationFocus(C.Id, Focus), "district focus");
			Wait(
				[&] {
					C.Action = std::dynamic_pointer_cast<RemoteEvent>(
						C.Game->DataModel->FindFirstChild("KilnInput", true)
					);
					return C.Action && C.Action->GetRemoteManager() && SameDistrict(C, W);
				},
				"initial district"
			);
			std::cout << "[Basin:Connected] peer=" << Index << " nonce=" << C.Nonce << " tick=" << Tick << std::endl;
		};
		for (int I = 0; I < PartySize; ++I) {
			Begin(Team[I], 120 + I);
			Attach(I);
		}
		auto Converged = [&] {
			if (W.Carving || Ready() != PartySize) return false;
			for (auto &C : Team)
				if (!SameDistrict(C, W)) return false;
			return true;
		};
		auto Bytes = [&](std::string_view Stage) {
			std::uint64_t Sent = RetiredSent, Received = RetiredReceived;
			for (auto &C : Team) {
				const auto Counts = Link->GetStatistics(C.Id).value();
				Sent += Counts.BytesSent.value();
				Received += Counts.BytesReceived.value();
			}
			std::cout << "[Basin:Payload] stage=" << Stage << " tick=" << Tick << " sent=" << Sent
					  << " received=" << Received << std::endl;
		};
		Wait(Converged, "district convergence");
		for (int I = 0; I < 36; ++I)
			Exchange();
		if (Observer) Observer->Warm = true;
		Bytes("initial");

		// The client supplies the input serial. The server owns the scripted poses,
		// shared stock, tool sequence, line of sight and mutation revision.
		Require(
			Action->GetRemoteManager() &&
				Action->GetRemoteManager()->SetEventHandler(
					Action->GetNetworkObjectId(),
					[&](const RemoteInvocation &V) {
						int I = 0;
						while (I < PartySize && Team[I].Id != V.Peer.Connection)
							++I;
						if (I == PartySize || !Server.ResolveRemotePlayer(V.Peer) || V.Arguments.size() != 1 ||
							!std::holds_alternative<int>(V.Arguments[0]) || std::get<int>(V.Arguments[0]) != Round ||
							Commands[I].Applied || !Commands[I].Sent) {
							Rejected = true;
							return;
						}
						auto &T = Commands[I];
						T.Applied = Tick;
						T.Start = Clock::now();
						if (Round == Rounds + 1)
							Rejected |= !W.Replay(1224);
						else if (Round == Rounds + 2)
							Rejected |= !W.Replay(1416);
						else
							Rejected |= !W.Use(
								Round % 2 ? Tool::Mine : Tool::Place, {.25f + .5f * I, 1.68f, 9.5f}, {0, 0, -1}
							);
						T.Done = Clock::now();
						++Received;
					}
				),
			"bind server input"
		);

		for (Round = 1; Round <= Rounds + 2; ++Round) {
			const int Inputs = Round <= Rounds ? PartySize : 1;
			const bool Tree = Round == Rounds + 1, Ground = Round == Rounds + 2;
			Commands = {};
			Received = 0;
			for (int I = 0; I < Inputs; ++I) {
				Commands[I].Input = Clock::now();
				Commands[I].Sent = Tick;
				Team[I].Send(Round);
			}
			const char *Kind = Tree ? "Tree" : Ground ? "Terrain" : Round % 2 ? "Mine" : "Place";
			int Remaining = Inputs * PartySize;
			Wait(
				[&] {
					if (Received != Inputs || W.Carving) return false;
					for (int J = 0; J < PartySize; ++J) {
						const auto &C = Team[J];
						const auto Replica = C.Replica(Tree ? Grove : Forge);
						for (int I = 0; I < Inputs; ++I) {
							auto &T = Commands[I];
							if (T.Observed[J]) continue;
							if (Ground) {
								if (W.State.Density.empty() || !SameGround(C, W)) continue;
							} else {
								if (!Replica || !Replica->HasReplicaField()) continue;
								if (Tree) {
									if (Replica->GetField().GetOccupiedCount()) continue;
								} else {
									const Cell CellAt{2 + I, 3, 3};
									const auto Value = W.Owners.at(Forge)->GetField().Get(CellAt);
									Require(Value.Definition == (Round % 2 ? Air : Cedar), "unexpected edited cell");
									if (!SameCell(Replica->GetField(), W.Owners.at(Forge)->GetField(), CellAt))
										continue;
									Replica->RequireReplicaCoverage({CellAt, {3 + I, 4, 4}});
								}
							}
							Record(Receipts, I, J, Kind);
							--Remaining;
						}
					}
					return !Remaining && Converged();
				},
				"incomplete edit"
			);
			Receipts.flush();
			if (Round >= Rounds) Bytes(Kind);
		}
		auto &Joining = Team.back();
		const auto Retired = Link->GetStatistics(Joining.Id).value();
		RetiredSent = Retired.BytesSent.value();
		RetiredReceived = Retired.BytesReceived.value();
		Commands = {};
		Joining.Close();
		Wait(
			[&] {
				return Ready() == 3 && std::ranges::none_of(Server.GetPeerIdentities(), [&](const auto &Id) {
						   return Id.Connection == Joining.Id || Id.Nonce == Joining.Nonce;
					   });
			},
			"retire peer"
		);
		Begin(Joining, 208);
		// Issue a new mine while the replacement is bootstrapping.
		Received = 0;
		Commands[0].Input = Clock::now();
		Commands[0].Sent = Tick;
		Team[0].Send(Round);
		Attach(3);
		Wait([&] { return Received == 1 && Converged(); }, "reconnect did not converge");
		Require(!W.Owners.at(Forge)->GetField().Get({2, 3, 3}).Definition, "interleaved edit");
		Require(
			std::ranges::all_of(Commands[0].Observed, [](bool Seen) { return Seen; }), "incomplete reconnect receipt"
		);
		// Data convergence by itself does not prove a collision rebuild.
		for (auto &C : Team) {
			RaycastParams TerrainOnly;
			TerrainOnly.IncludeTerrain = true;
			const auto Hole = C.Game->Workspace->ResolveRaycast({6, 4, -4}, {0, -13, 0}, TerrainOnly);
			Require(
				Hole.Succeeded() && Hole.TerrainInstance && Hole.Position.y < -1, "missing replica crater collider"
			);
		}
		Bytes("rejoin");
		if (Observer) Observer->Finish();
		for (int I = 0; I < PartySize; ++I) {
			auto &C = Team[I];
			const auto Counts = Link->GetStatistics(C.Id).value();
			Require(C.Shown > 0, "no peer visibility");
			std::cout << "[Basin:Peer] id=" << I << " shown=" << C.Shown << " gaps=" << C.Gaps
					  << " sent=" << (I == 3 ? RetiredSent : 0) + Counts.BytesSent.value()
					  << " received=" << (I == 3 ? RetiredReceived : 0) + Counts.BytesReceived.value() << '\n';
		}
		Frames.close();
		Receipts.close();
		Rejoin.close();
		Require(
			Frames.good() && Receipts.good() && Rejoin.good() && !Rejected && Ready() == PartySize &&
				Server.GetMetrics().ReadyPeers == PartySize + 1,
			"session evidence incomplete"
		);
		std::cout << "[Basin:Peers] ready=4 reconnect=1 simulated=1 terrainSamples=" << W.State.Density.size()
				  << " commands=" << Rounds * PartySize + 3 << " tick=" << Tick << std::endl;
	}
}
