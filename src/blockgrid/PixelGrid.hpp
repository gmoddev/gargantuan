// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/blockgrid/Field.hpp"

namespace gargantuan::blockgrid {
	struct Pixel {
		int X{}, Y{};
		bool operator==(const Pixel &) const = default;
	};

	enum class PixelPlane { XY, XZ, YZ };

	// A bounded, zero-based view. The fixed axis always has thickness one.
	// All planes keep the first varying axis fastest in BlockGrid's packed format.
	class PixelGrid {
	  public:
		PixelGrid(Cell Origin, Pixel Size, PixelPlane Plane);
		[[nodiscard]] Pixel GetSize() const { return Size; }
		[[nodiscard]] int NormalAxis() const { return Plane == PixelPlane::XY ? 2 : Plane == PixelPlane::XZ ? 1 : 0; }
		[[nodiscard]] Cell ToCell(Pixel Point) const;
		[[nodiscard]] std::optional<Pixel> FromCell(Cell Point) const;
		[[nodiscard]] Region Bounds(Pixel Min, Pixel MaxExclusive) const;
		[[nodiscard]] Region Bounds() const { return Bounds({}, Size); }
		[[nodiscard]] Transfer TransferRegion(Pixel Min, Pixel MaxExclusive, Pixel Destination, bool Move) const;

		[[nodiscard]] std::vector<Write> Line(Pixel A, Pixel B, Block Ink) const;
		[[nodiscard]] std::vector<Write> Outline(Pixel Min, Pixel MaxExclusive, Block Ink) const;
		[[nodiscard]] std::vector<Write> Circle(Pixel Center, int Radius, Block Ink, bool Filled) const;
		[[nodiscard]] PackedWrite Flood(const Field &Source, Pixel Seed, Block Ink, bool Diagonal) const;

	  private:
		Cell Origin;
		Pixel Size;
		PixelPlane Plane;
		[[nodiscard]] bool Contains(Pixel Point) const;
		[[nodiscard]] Cell Map(Pixel Point) const;
	};
}
