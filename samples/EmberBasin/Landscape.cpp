// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "Materials.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <cmath>
#include <limits>

namespace basin {
	namespace {
		unsigned Noise(unsigned X) {
			X ^= X >> 16;
			X *= 0x7feb352dU;
			X ^= X >> 15;
			X *= 0x846ca68bU;
			return X ^ (X >> 16);
		}

		// A continuous ridge system quantized into stepped two-metre terraces.
		int Terrace(int X, int Z, unsigned SeedValue) {
			const int Range = std::max(std::abs(X), std::abs(Z));
			const float Border = std::clamp((Range - 72) / 65.f, 0.f, 1.f);
			const float Phase = float(SeedValue % 313) * .02f;
			const float Ridge = 4 + 2.8f * std::sin(X * .035f + Z * .013f + Phase) +
								2.1f * std::cos(Z * .049f - X * .018f) + std::sin(X * .09f + Z * .07f);
			return int(std::round(Border * std::max(0.f, Ridge)));
		}

		double Cave(double X, double Y, double Z) {
			// Ramp down to a fork. The west tube opens into a tall crystal vault.
			const auto Tube = [&](double A, double B, double C, double D, double H, double K, double R) {
				const auto U = std::clamp(
					((X - A) * (C - A) + (Z - B) * (D - B)) / ((C - A) * (C - A) + (D - B) * (D - B)), 0., 1.
				);
				const double DX = X - (A + U * (C - A)), DZ = Z - (B + U * (D - B)), DY = Y - (H + U * (K - H));
				return R - std::sqrt(DX * DX + DY * DY + DZ * DZ);
			};
			return std::max(
				{Tube(-34, 8, -34, -17, 2.5, -7, 3.7),
				 Tube(-34, -17, -47, -34, -7, -7, 3.5),
				 Tube(-34, -17, -22, -43, -7, -5, 3.25),
				 Tube(-47, -34, -46, -37, -5.8, -5.8, 5.6)}
			);
		}

		terrain::Sample Valley(int X, int Y, int Z) {
			const double DX = (X + 35.) / 23., DZ = (Z + 27.) / 25.;
			const double Outer = std::clamp((59. - std::max(std::abs(X), std::abs(Z))) / 10., 0., 1.);
			const double Height = 12.6 * std::pow(std::max(0., 1. - DX * DX - DZ * DZ), 2.) * Outer;
			const double RockDistance = std::max({Y - Height + .03, -15.55 - Y, Cave(X, Y, Z)});
			const int Q = int(std::round(2000. * RockDistance));
			const auto Density = static_cast<std::int16_t>(
				std::clamp(Q ? Q : (RockDistance < 0 ? -1 : 1), -32767, 32767)
			);
			if (Density >= 0) return {Density, 0};
			const bool Road = std::abs(X) < 4 || std::abs(Z - 8) < 3 || (std::abs(Z + 8) < 3 && X > -19 && X < 31);
			const unsigned Material = Y < -2 || Height > 5 ? 2 : Road && Height < .5 ? 4 : 1;
			return {Density, Material};
		}

		int Bottom(int X) {
			return std::max(-Edge, X * Tile);
		}
		int Top(int X) {
			return std::min(Edge, (X + 1) * Tile);
		}

		void PineTree(Builder &B, int X, int Y, int Z, Tree T) {
			const int Top = Y + T.Height;
			B.Box(X, Y - 1, Z, 1, T.Height + 1, 1, Bark);
			if (T.Type == 0) {
				B.Box(X - 2, Top - 3, Z - 2, 5, 2, 5, Plum);
				B.Box(X - 2, Top - 1, Z - 1, 5, 1, 3, Copper);
				B.Box(X - 1, Top - 1, Z - 2, 3, 1, 5, Copper);
				B.Box(X - 1, Top, Z - 1, 3, 1, 3, Gold);
			} else {
				for (int I = 0; I < 3; ++I) {
					const int R = 3 - I;
					const Ink Color = I == 0 ? Pine : I == 1 ? Fern : Tip;
					B.Box(X - R, Top - 5 + 2 * I, Z - R + 1, 2 * R + 1, 2, 2 * R - 1, Color);
					B.Box(X - R + 1, Top - 5 + 2 * I, Z - R, 2 * R - 1, 2, 2 * R + 1, Color);
				}
				B.Box(X, Top + 1, Z, 1, 2, 1, Tip);
			}
		}
	}

	void World::RestoreDensity() {
		auto Field = std::make_unique<terrain::Field>();
		constexpr int D = Tile + 1;
		for (int Z = int(terrain::FloorChunk(-D)); Z <= int(terrain::FloorChunk(D)); ++Z)
			for (int X = int(terrain::FloorChunk(-D)); X <= int(terrain::FloorChunk(D)); ++X)
				for (int Y = -1; Y <= 0; ++Y) {
					const std::array<terrain::ChunkKey, 1> Keys{{{X, Y, Z}}};
					std::vector<terrain::SampleWrite> Writes;
					for (int K = std::max(-D, Z * 32); K <= std::min(D, Z * 32 + 31); ++K)
						for (int J = std::max(-15, Y * 32); J <= std::min(15, Y * 32 + 31); ++J)
							for (int I = std::max(-D, X * 32); I <= std::min(D, X * 32 + 31); ++I) {
								const terrain::SamplePoint At{I, J, K};
								const auto Saved = State.Density.find(At);
								auto V = Saved == State.Density.end() ? Valley(I, J, K) : Saved->second;
								if (V != terrain::AirSample) Writes.push_back({At, V});
							}
					if (Writes.empty()) continue;
					auto Prepared = terrain::Field::Prepare(Field->Capture(Keys).value(), Writes);
					Require(Prepared && Field->Commit(std::move(*Prepared)), "valley density seed");
				}
		Space->RestoreTerrainField(std::move(Field));
	}

	World::World(Save Initial, std::optional<WorldOrigin> Origin)
		: State(std::move(Initial)), Game(std::make_shared<DataModel>()) {
		if (Origin) Game->InitializeWorldOrigin(*Origin);
		Space = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		// Native tool, camera and motion code supply all input. We defer the default
		// Luau startup and never install player or interaction scripts in this host.
		auto People = std::dynamic_pointer_cast<gargantuan::Players>(Game->GetService("Players"));
		People->SetCharacterAutoLoads(false);
		People->SetDefaultCameraEnabled(false);
		People->SetDefaultControllerEnabled(false);
		RestoreDensity();
		{
			WorldVisualPolicy Policy;
			Policy.Enabled = Policy.BlockGridLod = true;
			Policy.MaximumDistance = 192;
			Policy.DetailedDistance = 48;
			Policy.LodExitDistance = 57;
			Policy.LodEnterDistance = 75;
			Policy.ResidentGeometryBudget = 256u << 20;
			Policy.PreparedGeometryBudget = 32u << 20;
			const auto Result = MutationGateway{}.Apply(
				ConfigureWorldVisualsCommand{Space->GetObjectId(), Game->GetObjectId(), Policy},
				ScriptSecurityContext::ServerRuntime()
			);
			Require(Result.Succeeded(), Result.Message);
		}
		Decorate();
		Populate();
	}

	void World::Mount(int Id, blockgrid::Field Value, Vec Origin, float Unit) {
		// The field is private until adoption. Replaying this layer cannot edit a live owner.
		std::vector<blockgrid::Write> Writes;
		for (auto I = State.Blocks.lower_bound({Id, -2048, -128, -2048});
			 I != State.Blocks.end() && I->first.Layer == Id;
			 ++I) {
			auto C = I->first.Local();
			Writes.push_back({{C, {C.X + 1, C.Y + 1, C.Z + 1}}, {I->second, 0}});
			if (Writes.size() == blockgrid::MaximumCommands) {
				(void)Value.Apply(Writes);
				Writes.clear();
			}
		}
		if (!Writes.empty()) (void)Value.Apply(Writes);
		auto Owner = std::make_shared<BlockGrid>();
		Owner->SetName("Basin" + std::to_string(Id));
		Owner->SetCellSize(Unit);
		Owner->SetCFrame(CFrame(Origin.x, Origin.y, Origin.z));
		if (Id >= Ground) Work.Bytes += blockgrid::Encode(Value).size();
		Owner->RestoreField(std::move(Value));
		Owner->SetParent(Space);
		Require(Owners.emplace(Id, Owner).second, "duplicate layer");
	}

	void World::Populate() {
		for (int Z = -16; Z < 16; ++Z)
			for (int X = -16; X < 16; ++X) {
				auto &Group = Trees[District(X, Z)];
				// One tree in each quadrant. Margins keep crowns inside their own sector.
				if (!Center(X, Z))
					for (int K = 0; K < 4; ++K) {
						const auto H = Noise(State.WorldSeed ^ (District(X, Z) * 4u + K));
						const int SX = (Top(X) - Bottom(X)) / 2, SZ = (Top(Z) - Bottom(Z)) / 2;
						const int A = Bottom(X) + (K % 2) * SX + 5 + int(H % unsigned(SX - 10));
						const int B = Bottom(Z) + (K / 2) * SZ + 5 + int((H >> 12) % unsigned(SZ - 10));
						Group.push_back({A, B, 8 + int((H >> 18) % 6), H % 5});
					}
				TreeCount += int(Group.size());
			}
		// Open clearings by the doors and the two cave mouths.
		for (int K = 0; K < 40; ++K) {
			const int X = K < 20 ? -57 + (K % 10) * 12 : (K < 30 ? 53 : -55);
			const int Z = K < 20 ? (K < 10 ? -56 : 54) : -45 + (K % 10) * 10;
			Trees[District(X < 0 ? -1 : 0, Z < 0 ? -1 : 0)].push_back({X, Z, 8 + K % 5, unsigned(K % 4)});
			++TreeCount;
		}
		++TreeCount; // The dedicated harvest tree beside the relay.
	}

	// The scripted network session stays in the four central sectors. One
	// metre per cell and the same world-space positions as Enter, but one
	// shell for all 40 pines leaves room under the eight-shell peer budget.
	// This fresh shared district does not stream or save single-player sectors.
	void World::OpenDistrict() {
		Require(Active.empty() && State.Blocks.empty(), "expected a fresh network district");
		Builder Wood;
		for (int X : {-1, 0})
			for (int Z : {-1, 0}) {
				Active.insert({X, Z});
				for (auto P : Trees.at(District(X, Z))) {
					PineTree(Wood, P.X, 0, P.Z, P);
					++Work.Trees;
				}
			}
		Mount(DistrictWood, Wood.Finish(), {0, 0, 0}, 1);
		Require(Owners.size() == 6 && Work.Trees == 40, "unexpected network district");
	}

	void World::Enter(Site S) {
		const int Key = District(S.X, S.Z);
		Require(Active.insert(S).second, "duplicate district");
		const int A = Bottom(S.X), B = Bottom(S.Z);
		if (!Center(S.X, S.Z)) {
			Builder Hills;
			for (int Z = B; Z < Top(S.Z); Z += 4)
				for (int X = A; X < Top(S.X); X += 4) {
					const int H = Terrace(X, Z, State.WorldSeed);
					const int I = (X - A) / 2, J = (Z - B) / 2;
					Hills.Box(I, -8, J, 2, H + 7, 2, H >= 7 ? Rock : Clay);
					Hills.Box(
						I, H - 1, J, 2, 1, 2, H >= 8 ? Iron : (Noise(unsigned(X + Z * 2000)) % 7 == 0 ? Heather : Moss)
					);
				}
			Mount(Ground + Key, Hills.Finish(), {float(A), 0, float(B)}, 2);
		}
		Builder Wood;
		for (auto P : Trees.at(Key)) {
			const int Level = Center(S.X, S.Z)
								  ? 0
								  : 2 * Terrace(A + ((P.X - A) / 4) * 4, B + ((P.Z - B) / 4) * 4, State.WorldSeed);
			PineTree(Wood, P.X - A, Level, P.Z - B, P);
		}
		Mount(Forest + Key, Wood.Finish(), {float(A), 0, float(B)}, 1);
		Work.Trees += int(Trees.at(Key).size());
		++Work.Installed;
	}

	static Site Here(Vec Eye) {
		return {int(std::floor(Eye.x / Tile)), int(std::floor(Eye.z / Tile))};
	}
	bool World::Ready(Vec Eye) const {
		const auto S = Here(Eye);
		return std::abs(Eye.x) < Edge && std::abs(Eye.z) < Edge && Active.contains(S);
	}

	bool World::Stream(Vec Eye, unsigned MaxLoads) {
		const Site Current = Here(Eye);
		if (!Anchor) Anchor = Current;
		// Retain the outer ring across small reversals. The exact current
		// sector and all interactions still use the actual coordinate.
		auto Follow = [](float Position, int Previous, int Next) {
			constexpr int Margin = 4;
			return Position < Previous * Tile - Margin || Position >= (Previous + 1) * Tile + Margin ? Next : Previous;
		};
		const Site C{Follow(Eye.x, Anchor->X, Current.X), Follow(Eye.z, Anchor->Z, Current.Z)};
		Anchor = C;
		auto Retire = [&] {
			auto Candidate = Active.end();
			float Far = -1;
			for (auto It = Active.begin(); It != Active.end(); ++It) {
				if (std::abs(It->X - C.X) <= Radius && std::abs(It->Z - C.Z) <= Radius) continue;
				const float X = (It->X + .5f) * Tile - Eye.x, Z = (It->Z + .5f) * Tile - Eye.z;
				if (float D = X * X + Z * Z; D > Far) {
					Far = D;
					Candidate = It;
				}
			}
			if (Candidate == Active.end()) return false;
			if (!MaxLoads) return true;
			for (int Base : {Ground, Forest}) {
				auto Node = Owners.extract(Base + District(Candidate->X, Candidate->Z));
				if (Node) Node.mapped()->Destroy();
			}
			Active.erase(Candidate);
			++Work.Retired;
			return true;
		};
		auto Admit = [&](Site S) {
			if (Active.contains(S)) return true;
			if (!MaxLoads) return false;
			(void)Retire();
			Enter(S);
			--MaxLoads;
			return true;
		};
		if (!Admit(Current)) return false;
		for (int R = 0; R <= Radius; ++R)
			for (int Z = std::max(-16, C.Z - R); Z <= std::min(15, C.Z + R); ++Z)
				for (int X = std::max(-16, C.X - R); X <= std::min(15, C.X + R); ++X)
					if (!Admit({X, Z})) return false;
		// The clipped world boundary needs fewer than 25 sectors.
		while (Retire()) {
			if (!MaxLoads) return false;
			--MaxLoads;
		}
		return true;
	}
}
