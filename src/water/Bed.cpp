// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#include "gargantuan/water/Bed.hpp"
#include "gargantuan/terrain/Field.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <glm/geometric.hpp>

namespace gargantuan::water {
	namespace {
		constexpr int Brick = terrain::BrickSide;
		constexpr int Blocks = TileSide / Brick;
		static_assert(TileSide == terrain::ChunkSide && Blocks * Brick == TileSide);
		// 128 below datum, 20 above, spacing >= 0.5, plus endpoint rounding.
		constexpr std::size_t MaximumLayers = 11;
		using Keys = std::array<terrain::ChunkKey, MaximumLayers>;
		using Versions = std::array<terrain::Revision, MaximumLayers>;
		struct Dependency {
			Versions Geometry{};
			std::uint64_t Stamp = 0;
		};

		void Mix(std::uint64_t &Hash, std::uint64_t Value) {
			Hash = (Hash ^ Value) * 1099511628211ULL;
		}

		// Only density sign changes matter. Each row keeps the last
		// signed sample for interpolation across a brick or chunk seam.
		// A second change (solid to air) rejects even a thin cavity.
		struct Columns {
			using Row = std::array<std::int16_t, Brick>;
			using Words = std::array<std::uint64_t, 2>;
			static_assert(sizeof(Row) == sizeof(Words));
			Row Above{};
			std::array<float, Brick> Heights;
			Columns() { Heights.fill(NoFloor); }

			void Visit(int Y, const std::int16_t *First, const std::int16_t *Next, float Spacing) {
				// Compare eight sign bits at once without any platform SIMD
				// requirement, alignment assumptions or type punning.
				constexpr std::uint64_t Signs = 0x8000800080008000ULL;
				Words A, B;
				std::memcpy(A.data(), First, sizeof(A));
				std::memcpy(B.data(), Next, sizeof(B));
				if (((A[0] ^ B[0]) | (A[1] ^ B[1])) & Signs) {
					for (int X = 0; X < Brick; ++X) {
						const int Here = Next[X], Last = First[X];
						if (Here >= 0 && Last < 0) Heights[X] = Ambiguous;
						else if (Here < 0 && Last >= 0 && Heights[X] == NoFloor)
							Heights[X] = (static_cast<float>(Y) + static_cast<float>(-Here) / (Last - Here)) * Spacing;
					}
				}
			}
		};

		std::shared_ptr<const BedTile> Bake(const terrain::Snapshot &Snapshot,
			std::span<const terrain::ChunkKey> Stack, int Bottom, int Top, float Spacing, std::uint64_t &Stamp) {
			auto Tile = std::make_shared_for_overwrite<BedTile>();
			std::array<std::int16_t, Brick * Brick * Brick> Mixed;
			Stamp = 14695981039346656037ULL;
			for (int Z = 0; Z < Blocks; ++Z) for (int X = 0; X < Blocks; ++X) {
				std::array<Columns, Brick> Rows;
				int LastUniform = 32768;
				for (auto It = Stack.rbegin(); It != Stack.rend(); ++It) {
					const int BaseY = static_cast<int>(It->Y) * TileSide;
					for (int B = Blocks - 1; B >= 0; --B) {
						const int Start = BaseY + B * Brick;
						const int High = std::min(Top, Start + Brick - 1);
						const int Low = std::max(Bottom, Start);
						if (Low > High) continue;
						const auto Data = Snapshot.ReadDensityBrick(*It, (Z * Blocks + B) * Blocks + X, Mixed);
						if (!Data) return {};
						if (*Data) {
							// A uniform run can only change classification on entry.
							if (LastUniform != **Data) {
								Columns::Row Constant;
								Constant.fill(**Data);
								for (auto &Row : Rows) {
									Row.Visit(High, Row.Above.data(), Constant.data(), Spacing);
									Row.Above = Constant;
								}
								LastUniform = **Data;
							}
							continue;
						}
						LastUniform = 32768;
						for (int K = 0; K < Brick; ++K) {
							auto &Row = Rows[K];
							const auto *First = Mixed.data() + (K * Brick + High - Start) * Brick;
							Row.Visit(High, Row.Above.data(), First, Spacing);
							for (int Y = High - 1; Y >= Low; --Y) {
								Row.Visit(Y, First, First - Brick, Spacing);
								First -= Brick;
							}
							std::memcpy(Row.Above.data(), First, sizeof(Row.Above));
						}
					}
				}
				for (int K = 0; K < Brick; ++K) for (int I = 0; I < Brick; ++I) {
					const float Height = Rows[K].Heights[I];
					Tile->Heights[(Z * Brick + K) * TileSide + X * Brick + I] = Height;
					Mix(Stamp, std::bit_cast<std::uint32_t>(Height));
				}
			}
			return Tile;
		}

		float At(const Bed &Data, int X, int Z) {
			const auto Index = (Z / TileSide) * Data.TileCount.x + X / TileSide;
			const auto &Tile = Data.Tiles[Index];
			return Tile ? Tile->Heights[(Z % TileSide) * TileSide + X % TileSide] : NotResident;
		}
	}

	struct BedCache {
		std::uint64_t Lifetime = 0, Revision = 0;
		int Bottom = 0, Top = 0;
		bool Complete = false;
		std::shared_ptr<const Bed> Published;
		std::vector<Dependency> Dependencies;
	};

	bool Bed::Valid() const noexcept {
		return (Spacing == 1 || Spacing == 0.5f || Spacing == 2) &&
			TileCount.x > 0 && TileCount.y > 0 && Tiles.size() <= MaximumBedTiles &&
			TileCount.x <= static_cast<int>(MaximumBedTiles) && TileCount.y <= static_cast<int>(MaximumBedTiles) &&
			static_cast<std::size_t>(TileCount.x * TileCount.y) == Tiles.size();
	}

	Issue Bed::Read(glm::vec2 Position, float &Height, glm::vec3 &Normal) const {
		if (!Valid()) return Issue::TerrainCoverage;
		const auto P = Position / Spacing - glm::vec2(First);
		const auto End = TileCount * TileSide - 1;
		if (!(P.x >= 0 && P.y >= 0 && P.x < End.x && P.y < End.y)) return Issue::TerrainCoverage;
		const int X = static_cast<int>(P.x), Z = static_cast<int>(P.y);
		const float U = P.x - X, V = P.y - Z;
		const auto A = At(*this, X, Z), B = At(*this, X + 1, Z);
		const auto C = At(*this, X, Z + 1), D = At(*this, X + 1, Z + 1);
		const float Low = std::min({A, B, C, D});
		if (Low <= NotResident) return Issue::TerrainCoverage;
		if (Low <= Ambiguous) return Issue::UnsupportedColumn;
		if (Low <= NoFloor) return Issue::MissingBed;
		Height = std::lerp(std::lerp(A, B, U), std::lerp(C, D, U), V);
		Normal = glm::normalize(glm::vec3(std::lerp(A - B, C - D, V), Spacing, std::lerp(A - C, B - D, U)));
		return Issue::None;
	}

	void CaptureBed(Description &Body, const terrain::Field &Field, const Coverage &Covered,
		std::shared_ptr<BedCache> &Cache, BedBudget &Budget) {
		auto &Depth = Body.Depth;
		Depth.TerrainBed.reset();
		Depth.Failure = Issue::BedLimit;
		// Validate before converting even trusted native descriptions to indices.
		const auto Crest = Body.Waves[0].Amplitude + Body.Waves[1].Amplitude;
		if (!(Depth.Mode == DepthMode::Terrain && Depth.TerrainDepthLimit >= 1 && Depth.TerrainDepthLimit <= 128 &&
			Crest >= 0 && Crest <= 20 && std::abs(Body.Center.x) <= 30000 && std::abs(Body.Center.y) <= 30000 &&
			std::abs(Body.Center.z) <= 30000 && Body.Size.x >= 1 && Body.Size.x <= 4096 &&
			Body.Size.y >= 1 && Body.Size.y <= 4096)) { Cache.reset(); return; }
		const float Spacing = static_cast<float>(Field.GetGrid().GetSpacing());
		const glm::vec2 Center(Body.Center.x, Body.Center.z);
		const auto First = glm::ivec2(glm::floor((Center - Body.Size * 0.5f) / (Spacing * TileSide)));
		const auto Last = glm::ivec2(glm::floor(((Center + Body.Size * 0.5f) / Spacing + 1.0f) / float(TileSide)));
		const auto Extent = Last - First + 1;
		const int Bottom = static_cast<int>(std::floor((Body.Center.y - Depth.TerrainDepthLimit) / Spacing));
		const int Top = static_cast<int>(std::ceil((Body.Center.y + Crest) / Spacing)) + 1;
		const auto Count = static_cast<std::size_t>(Extent.x) * Extent.y;
		const auto Work = Count * TileSide * TileSide * (Top - Bottom + 1);
		const int StartY = static_cast<int>(terrain::FloorChunk(Bottom));
		const auto Layers = static_cast<std::size_t>(terrain::FloorChunk(Top) - StartY + 1);
		if (Budget.Tiles > MaximumBedTiles || Budget.Samples > MaximumBedSamples ||
			Count > MaximumBedTiles - Budget.Tiles || Work > MaximumBedSamples - Budget.Samples ||
			Layers > MaximumLayers) { Cache.reset(); return; }
		Budget.Tiles += Count;
		Budget.Samples += Work;
		Depth.Failure = Issue::None;
		if (!Cache || !Cache->Published || Cache->Lifetime != Field.GetLifetime() ||
			Cache->Bottom != Bottom || Cache->Top != Top ||
			Cache->Published->First != First * TileSide || Cache->Published->TileCount != Extent) {
			Cache = std::make_shared<BedCache>();
			Cache->Lifetime = Field.GetLifetime();
			Cache->Bottom = Bottom;
			Cache->Top = Top;
		} else if (!Covered && Cache->Complete && Cache->Revision == Field.GetRevision()) {
			Depth.TerrainBed = Cache->Published;
			return;
		}

		// Source/replica coverage can change without a new content revision.
		// Compare current readiness on every such capture. Resident worlds have
		// the constant-time hit above. Only changed geometry incurs density work.
		auto Previous = Cache->Published;
		std::shared_ptr<Bed> Next;
		// Publish version dependencies together with their matching tiles.
		// A failed capture must leave the last publication safe to retry.
		std::vector<Dependency> Pending;
		bool Complete = true;
		if (!Previous) {
			Pending.resize(Count);
			Next = std::make_shared<Bed>();
			Next->First = First * TileSide;
			Next->TileCount = Extent;
			Next->Spacing = Spacing;
			Next->Tiles.resize(Count);
		}
		std::uint64_t Stamp = 14695981039346656037ULL;
		Mix(Stamp, Field.GetLifetime());
		for (int Z = 0; Z < Extent.y; ++Z) for (int X = 0; X < Extent.x; ++X) {
			const auto Index = static_cast<std::size_t>(Z * Extent.x + X);
			const int CX = First.x + X, CZ = First.y + Z;
			bool Ready = true;
			if (Covered) {
				const glm::vec3 Low(CX * TileSide, Bottom, CZ * TileSide);
				const glm::vec3 High(CX * TileSide + TileSide - 1, Top, CZ * TileSide + TileSide - 1);
				Ready = Covered((Low + High) * (0.5f * Spacing), (High - Low) * (0.5f * Spacing));
			}
			Keys KeysHere;
			Versions Geometry{};
			for (std::size_t I = 0; I < Layers && Ready; ++I) {
				KeysHere[I] = {CX, StartY + static_cast<int>(I), CZ};
				const auto Version = Field.GetVersion(KeysHere[I]);
				if (!Version) { Ready = false; break; }
				Geometry[I] = Version->Geometry;
			}
			const bool WasReady = Previous && Previous->Tiles[Index];
			if (Ready != WasReady || (Ready && Geometry != Cache->Dependencies[Index].Geometry)) {
				if (!Next) {
					Next = std::make_shared<Bed>(*Previous);
					Pending = Cache->Dependencies;
				}
				auto &Dependency = Pending[Index];
				auto &Value = Next->Tiles[Index];
				Value.reset();
				Dependency = {};
				if (Ready) {
					const auto Stack = std::span(KeysHere).first(Layers);
					if (auto Snapshot = Field.Capture(Stack)) {
						Value = Bake(*Snapshot, Stack, Bottom, Top, Spacing, Dependency.Stamp);
						Dependency.Geometry = Geometry;
						++Budget.Rebuilt;
					}
				}
			}
			Complete &= static_cast<bool>((Next ? Next->Tiles : Previous->Tiles)[Index]);
			Mix(Stamp, (Next ? Pending : Cache->Dependencies)[Index].Stamp);
		}
		if (Next) {
			Next->Revision = Stamp;
			Cache->Dependencies = std::move(Pending);
			Cache->Published = std::move(Next);
		}
		Cache->Complete = Complete;
		Cache->Revision = Field.GetRevision();
		Depth.TerrainBed = Cache->Published;
	}
}
