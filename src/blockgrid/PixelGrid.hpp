// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/blockgrid/Field.hpp"

#include <bitset>

namespace gargantuan::blockgrid {
	struct Pixel {
		int X{}, Y{};
		bool operator==(const Pixel &) const = default;
	};

	enum class PixelPlane { XY, XZ, YZ };

	// A bounded, zero-based view. The fixed axis always has thickness one.
	// All planes keep the first varying axis fastest in BlockGrid's packed format.
	class PixelLayout {
	  public:
		[[nodiscard]] Pixel GetSize() const { return Size; }
		[[nodiscard]] int NormalAxis() const { return Plane == PixelPlane::XY ? 2 : Plane == PixelPlane::XZ ? 1 : 0; }
		[[nodiscard]] Cell ToCell(Pixel Point) const;
		[[nodiscard]] std::optional<Pixel> FromCell(Cell Point) const;

	  protected:
		PixelLayout(Cell Origin, Pixel Size, PixelPlane Plane);
		Cell Origin;
		Pixel Size;
		PixelPlane Plane;
		[[nodiscard]] bool Contains(Pixel Point) const;
		[[nodiscard]] Cell Map(Pixel Point) const;
	};

	class PixelGrid final : public PixelLayout {
	  public:
		PixelGrid(Cell Origin, Pixel Size, PixelPlane Plane);
		[[nodiscard]] Region Bounds(Pixel Min, Pixel MaxExclusive) const;
		[[nodiscard]] Region Bounds() const { return Bounds({}, Size); }
		[[nodiscard]] Transfer TransferRegion(Pixel Min, Pixel MaxExclusive, Pixel Destination, bool Move) const;

		[[nodiscard]] std::vector<Write> Line(Pixel A, Pixel B, Block Ink) const;
		[[nodiscard]] std::vector<Write> Outline(Pixel Min, Pixel MaxExclusive, Block Ink) const;
		[[nodiscard]] std::vector<Write> Circle(Pixel Center, int Radius, Block Ink, bool Filled) const;
		[[nodiscard]] PackedWrite Flood(const Field &Source, Pixel Seed, Block Ink, bool Diagonal) const;
	};

	// The edit handle validates owner and revision before each slice. One
	// unit inspects a queued pixel or prepares one destination value. Each
	// pixel enters the queue at most once, including the unpainted boundary.
	class PixelFlood {
	  public:
		PixelFlood(PixelGrid Layer, Pixel Seed, Block Ink, bool Diagonal);
		[[nodiscard]] std::size_t Step(const Field &Source, std::size_t Budget);
		[[nodiscard]] bool Ready() const { return State == Phase::Ready; }
		[[nodiscard]] std::size_t Changed() const { return Count; }
		[[nodiscard]] std::size_t Visits() const { return Area; }
		[[nodiscard]] std::vector<Operation> Finish() &&;

	  private:
		PixelGrid Layer;
		Pixel First, Last;
		Block Ink, Target{};
		enum class Phase { Search, Sparse, Pack, Ready };
		Phase State = Phase::Search;
		bool Diagonal{};
		std::size_t Area{}, Head{}, Count{}, PatchSize{};
		std::bitset<MaximumEditVisits> Seen, Matched;
		std::vector<std::uint16_t> Queue;
		std::optional<PackedWrite> Patch;
		std::vector<Operation> Commands;
		void Enqueue(int Index);
	};

	// Addressing only. No allocation, traversal or operation spans the logical
	// extent. Every returned tile is an ordinary bounded PixelGrid.
	class PixelTiles final : public PixelLayout {
	  public:
		PixelTiles(Cell Origin, Pixel Size, Pixel TileSize, PixelPlane Plane);
		[[nodiscard]] Pixel GetTileSize() const { return TileSize; }
		[[nodiscard]] Pixel GetTileCount() const;
		[[nodiscard]] PixelGrid GetTile(Pixel Index) const;
		[[nodiscard]] PixelGrid GetWindow(Pixel Min, Pixel MaxExclusive) const;
		[[nodiscard]] Pixel TileIndex(Pixel Point) const;
		[[nodiscard]] Pixel WithinTile(Pixel Point) const;

	  private:
		Pixel TileSize;
	};
}
