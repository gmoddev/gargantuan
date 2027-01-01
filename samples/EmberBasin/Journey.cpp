// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "Materials.hpp"
#include "gargantuan/classes/Camera.hpp"
#include "gargantuan/datatypes/RaycastParams.hpp"

#include <cmath>
#include <fstream>
#include <iostream>
#include <thread>

namespace basin {
	Keyframe Route(int Tick) {
		const auto Phase = [&](int Start, int End) {
			return std::clamp(float(Tick - Start) / float(End - Start), 0.f, 1.f);
		};
		const auto Line = [&](Vec From, Vec To, int Start, int End) { return glm::mix(From, To, Phase(Start, End)); };
		if (Tick < 420) {
			const float T = Phase(0, 420), A = 2.1f * T - .9f;
			const float Range = 101 - 69 * T;
			return {{Range * std::sin(A), 46 - 26 * T, Range * std::cos(A)}, {0, 5, -5}, 7.4f + T * 3, "Overlook"};
		}
		if (Tick < 720) {
			auto Eye = Line({10.5f, 1.85f, 7}, {9.75f, 2.4f, 16.65f}, 420, 678);
			return {Eye, Line({10.5f, 2, 22}, {11.9f, 1.8f, 20.9f}, 580, 720), 10.4f, "Interior"};
		}
		if (Tick < 1200) {
			const float U = float((Tick - 720) % 64) / 64;
			return {
				{.5f + .65f * std::sin(U * 6.2831853f), 1.68f, 9.5f},
				{.68f, 1.7f, 4.7f},
				10.4f + Phase(720, 1200) * 5,
				"Salvage"
			};
		}
		if (Tick < 1270) return {{-5.15f, 1.7f, 10}, {-5.15f, 2.4f, 4.5f}, 15.5f, "Demolition"};
		if (Tick < 1390) {
			const auto V = std::sin(3.14159265f * Phase(1280, 1376));
			return {{-10.5f + 3 * V, 4.7f + V, -1.85f}, {-11, 3.65f, -11}, 16.5f, "Demolition"};
		}
		if (Tick < 1480) return {{8, 5, 1}, {6, 0, -4}, 17.25f, "Demolition"};
		if (Tick < 1840) {
			const Vec Mouth{-34, 2.35f, 9}, Fork{-34, -7, -17}, Hall{-43, -6.6f, -30};
			auto Eye = Tick < 1680 ? Line(Mouth, Fork, 1480, 1680) : Line(Fork, Hall, 1680, 1840);
			return {
				Eye,
				Eye + Line({0, -1.4f, -4}, {-2.35f, -.35f, -3.3f}, 1640, 1690),
				17.3f + Phase(1480, 1840) * .43f,
				"Cave"
			};
		}
		if (Tick < 2120) {
			const auto Eye = Line({23, 13, 35}, {220, 32, 85}, 1840, 2120);
			return {Eye, Eye + Vec(23, -12, -11), 17.73f + Phase(1840, 2120) * .85f, "Frontier"};
		}
		const auto Eye = Line({220, 32, 85}, {7, 12, 23}, 2120, Duration);
		return {Eye, {-3, 4, -9}, 18.58f + Phase(2120, Duration) * 2.5f, "Return"};
	}

	bool World::Replay(int Tick) {
		// Scripted server poses are independent of the spectator path.
		// All tool operations go through the same range and hit checks as Play.
		const auto Perform = [&](Tool Action, Vec Local, Vec Direction) {
			if (!Game->GetWorldOrigin()) return Use(Action, Local, Direction);
			const auto Frame = Space->GetWorldFrame();
			const auto Eye = Game->GetWorldOrigin()->ToWorld(glm::dvec3(Local));
			return Frame && Eye && UseWorld(Action, *Frame, *Eye, Direction);
		};
		bool Applied = true;
		if (Tick >= 720 && Tick < 1200 && Tick % 4 == 0) {
			const int I = (Tick - 720) / 8;
			Applied = Perform(Tick % 8 == 0 ? Tool::Mine : Tool::Place, {.25f + .5f * (I % 4), 1.68f, 9.5f}, {0, 0, -1});
			if (Tick % 16 == 0) UpdateSign(1 + (I / 2) % 10);
		} else if (Tick == 1200) {
			Applied = Perform(Tool::Ignite, {.5f, 1.7f, 9.5f}, {0, 0, -1});
		} else if (Tick == 1224) {
			Applied = Perform(Tool::Mine, {-5.25f, 1.7f, 9.5f}, {0, 0, -1});
		} else if (Tick == 1296 || Tick == 1328 || Tick == 1360) {
			const float X = Tick == 1296 ? -11.5f : Tick == 1328 ? -14.5f : -7.5f;
			Applied = Perform(Tool::Blast, {X, 4.4f, -5.5f}, {0, 0, -1});
		} else if (Tick == 1416) {
			Applied = Perform(Tool::Blast, {6.35f, 4.5f, -4.15f}, {0, -1, 0});
		}
		return Applied;
	}

	void World::CheckScene() const {
		Require(Trees.size() == Count * Count && TreeCount == 4121, "tree inventory");
		long long Area = 0;
		int Actual = 1;
		std::set<Site> Locations;
		for (int X = -16; X < 16; ++X)
			for (int Z = -16; Z < 16; ++Z) {
				const auto &Group = Trees.at(District(X, Z));
				const int MinX = std::max(-Edge, X * Tile), MaxX = std::min(Edge, (X + 1) * Tile);
				const int MinZ = std::max(-Edge, Z * Tile), MaxZ = std::min(Edge, (Z + 1) * Tile);
				Area += (MaxX - MinX) * (MaxZ - MinZ);
				for (const auto &Tree : Group) {
					Require(Tree.X >= MinX && Tree.X < MaxX && Tree.Z >= MinZ && Tree.Z < MaxZ, "misplaced tree");
					Require(Locations.insert({Tree.X, Tree.Z}).second, "duplicate tree");
					++Actual;
				}
			}
		Require(Actual == TreeCount && Area == 4'000'000, "world span");
		const auto &Buildings = Owners.at(Village)->GetField();
		for (auto Lot : Lots) {
			const int Inside = Lot.Z + (Lot.Z > 0 ? 3 : -3);
			Require(
				!Buildings.Get({Lot.X, 1, Lot.Z}).Definition && !Buildings.Get({Lot.X, 1, Inside}).Definition &&
					Buildings.Get({Lot.X, -1, Inside}).Definition == Cedar &&
					Buildings.Get({Lot.X, 5, Inside}).Definition == Bark &&
					Buildings.Get({Lot.X, 11, Inside}).Definition,
				"cottage entrance or roof"
			);
		}
		const auto &Valley = Space->GetOwnedTerrain()->GetField();
		for (terrain::SamplePoint AirCell : {terrain::SamplePoint{-34, -7, -17}, {-47, -6, -34}, {-22, -5, -43}})
			Require(Valley.Read(AirCell).value().Density > 0, "cave blocked");
		Require(
			Valley.Read({-34, -13, -17})->Density < 0 && Valley.Read({-34, 1, -17})->Density < 0, "cave floor or roof"
		);
		Require(Owners.at(Signal)->GetField().GetOccupiedCount() == 96, "relay surface");
		std::cout << "[Basin:Map] seed=" << State.WorldSeed << " width=2000 depth=2000 sectors=" << Trees.size()
				  << " trees=" << TreeCount << " houses=" << Houses
				  << " terrainPages=" << Valley.GetStats().MaterializedPages
				  << " terrainBytes=" << Valley.GetStats().OwnedBytes << '\n';
	}

	void Verify(const fs::path &File) {
		Require(!fs::exists(File), "choose an unused verification directory");
		std::map<int, std::vector<std::uint8_t>> Expected;
		std::vector<std::uint8_t> FarCorner;
		{
			World W;
			W.CheckScene();
			HeadlessRenderer Display({960, 540});
			Engine Host(W.Game, &Display, nullptr, {.AudioEnabled = false, .DeferStartup = true});
			Host.ProcessService->Alive = true;
			const auto Camera = W.Space->GetCurrentCamera();
			Camera->SetCameraType(Enums::CameraType::Scriptable);
			auto Step = [&] {
				Host.Step();
				auto Packet = Display.TakeLastPublication();
				Require(Packet && Packet->VisualAttachmentsComplete && Packet->Diagnostics.empty(), "publication gap");
				W.FinishCarve();
			};
			const auto WalkTo = [&](Vec Eye) {
				Camera->SetCFrame(CFrame(Eye.x, Eye.y, Eye.z));
				for (int N = 0; N < 40; ++N) {
					W.Work = {};
					bool Full = W.Stream(Eye, 1);
					Require(
						W.Work.Installed <= 1 && W.Work.Retired <= 1 && W.Active.size() <= 25 && W.Ready(Eye),
						"stream budget or immediate center"
					);
					Step();
					if (Full) {
						Require(W.Ready(Eye), "center missing");
						return;
					}
				}
				throw std::runtime_error("stream did not settle");
			};
			WalkTo(W.State.Actor.Eye);
			const auto Stable = W.Active;
			for (int J = 0; J < 12; ++J) {
				W.Work = {};
				Require(
					W.Stream({J % 2 ? -.15f : 1.15f, 1.68f, 9.5f}, 1) && W.Active == Stable && !W.Work.Installed &&
						!W.Work.Retired && !W.Work.Bytes,
					"sub-metre boundary churn"
				);
			}
			Require(!W.Use(Tool::Mine, {.5f, 18, 5}, {0, -1, 0}), "out of reach accepted");
			auto &Traveler = W.State.Actor;
			const auto Spawn = Traveler;
			Require(!W.Use(Tool::Ignite, Traveler.Eye, Traveler.Aim()), "free ignition");
			Traveler.Eye = {10.5f, 1.68f, 10};
			for (int K = 0; K < 108; ++K)
				W.Walk({.Forward = -1}, 1.f / 60);
			Require(Traveler.Eye.z > 17.9f && std::abs(Traveler.Eye.y - 1.68f) < .05f, "cottage traversal");
			std::cout << "[Basin:Walk] inside z=" << Traveler.Eye.z << " y=" << Traveler.Eye.y << '\n';
			Traveler = Spawn;
			Traveler.Eye = {-34, 1.65f, 10};
			for (int K = 0; K < 356; ++K) {
				W.Walk({.Forward = 1}, 1.f / 60);
				if (K % 8 == 0) Step();
			}
			std::cout << "[Basin:Walk] west y=" << Traveler.Eye.y << " z=" << Traveler.Eye.z
					  << " heat=" << Traveler.Warmth << '\n';
			Require(Traveler.Eye.y < -6 && Traveler.Eye.z < -14 && Traveler.Warmth < 99, "cave traversal");
			Traveler.Warmth = .001f;
			W.Walk({}, 1.f / 60);
			Require(Traveler.Warmth == 100 && Traveler.Eye.z == Spawn.Eye.z && Traveler.Stock == 3, "cold respawn");
			Traveler = Spawn;
			const auto Prior = W.Owners.at(Village)->GetField().GetOccupiedCount();
			const auto TreeSize = W.Owners.at(Grove)->GetField().GetOccupiedCount();
			Require(TreeSize > 100, "empty tree");
			for (int Tick = 720; Tick <= 1416; ++Tick) {
				if (Tick % 4 != 0) continue;
				if (!W.Replay(Tick)) throw std::runtime_error("tool at " + std::to_string(Tick) + " " + W.Message);
				Step();
			}
			Require(W.Carving || !W.State.Density.empty(), "no blast receipt");
			if (W.Carving) Require(!W.Carve({7, -1, -2}, 1), "pending request superseded");
			for (int I = 0; W.Carving && I < 1000; ++I) {
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
				Step();
			}
			const auto Now = W.Owners.at(Village)->GetField().GetOccupiedCount();
			Require(!W.Carving && !W.State.Density.empty() && Now < Prior && Now > Prior / 2, "partial demolition");
			Require(
				W.State.Actor.Fires == 1 && !W.Owners.at(Grove)->GetField().GetOccupiedCount(),
				"harvest or survival loop"
			);
			const auto Hole = W.Hit({6, 4, -4}, {0, -13, 0});
			Require(Hole.Succeeded() && Hole.TerrainInstance && Hole.Position.y < -1, "carved collider not live");
			// The haul rail crosses the original cave-floor witness. Check the
			// same Terrain ray under it as well as the upper walkable surface.
			RaycastParams Floor;
			Floor.IncludeTerrain = true;
			const auto Tunnel = W.Space->ResolveRaycast({-34, -7, -17}, {0, -7, 0}, Floor);
			Require(Tunnel.Succeeded() && Tunnel.TerrainInstance && Tunnel.Position.y < -9, "cave collision");
			const auto Rail = W.Hit({-33.5f, -7, -16.5f}, {0, -7, 0});
			std::cout << "[Basin:Fork] rail=" << Rail.Position.y << " floor=" << Tunnel.Position.y << '\n';
			Require(
				Rail.Succeeded() && Rail.GridInstance == W.Owners.at(Village) &&
					std::abs(Rail.Position.y + 10) < .01f && Rail.Position.y > Tunnel.Position.y,
				"haul rail collision"
			);
			Require(W.Use(Tool::Place, {7.2f, 3.8f, 9.35f}, {0, -1, 0}), "place on Terrain");
			Step();
			auto &Actor = W.State.Actor;
			const auto Home = Actor.Eye;
			for (int I = 0; I < 12; ++I) {
				W.Walk({.Right = 1}, 1.f / 60);
				Step();
			}
			Require(Actor.Eye.x > Home.x + .5f, "walking failed");
			std::cout << "[Basin:Damage] removed=" << Prior - Now << " tree=" << TreeSize
					  << " density=" << W.State.Density.size() << " receiptMs=" << W.CommitMs.back()
					  << " bottom=" << Hole.Position.y << '\n';
			WalkTo({-997, 40, -997});
			Require(
				W.Use(
					Tool::Mine,
					{-998.5f, float(W.Hit({-998.5f, 36, -998.5f}, {0, -50, 0}).Position.y + 4), -998.5f},
					{0, -1, 0}
				),
				"mine southwest"
			);
			FarCorner = blockgrid::Encode(W.Owners.at(Ground)->GetField());
			WalkTo({998, 40, 998});
			Require(!W.Ready({-997, 1, -997}) && !W.Owners.contains(Ground), "stale sector retained");
			WalkTo({-997, 40, -997});
			Require(FarCorner == blockgrid::Encode(W.Owners.at(Ground)->GetField()), "streamed edit lost");
			WalkTo(Home);
			for (int Key : {Village, Forge, Signal, Grove, Construction})
				Expected.emplace(Key, blockgrid::Encode(W.Owners.at(Key)->GetField()));
			W.State.Write(File);
			W.State.Write(File);
			Host.Destroy();
		}
		{
			World W(Save::Read(File));
			HeadlessRenderer View({640, 360});
			Engine Host(W.Game, &View, nullptr, {.AudioEnabled = false, .DeferStartup = true});
			Host.ProcessService->Alive = true;
			Host.Step();
			for (const auto &[Id, Bytes] : Expected)
				Require(Bytes == blockgrid::Encode(W.Owners.at(Id)->GetField()), "changed on reload");
			for (const auto &[At, S] : W.State.Density)
				Require(W.Space->GetOwnedTerrain()->GetField().Read(At).value() == S, "density lost");
			Require(W.State.Actor.Fires == 1 && W.State.Actor.Eye.x > 1, "player not restored");
			const auto Crater = W.Hit({6, 4, -4}, {0, -13, 0});
			Require(Crater.Succeeded() && Crater.TerrainInstance && Crater.Position.y < -1, "reloaded collider");
			(void)W.Stream({-997, 40, -997}, 1);
			Require(FarCorner == blockgrid::Encode(W.Owners.at(Ground)->GetField()), "far edit lost across reload");
			std::cout << "[Basin:Persistence] farCorner=1 records=" << W.State.Blocks.size()
					  << " bytes=" << fs::file_size(File) << " density=" << W.State.Density.size()
					  << " layers=" << Expected.size() << " ok\n";
			Host.Destroy();
		}
	}
}
