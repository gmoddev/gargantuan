// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/blockgrid/Field.hpp"
#include <array>

namespace gargantuan::blockgrid {
	struct CellHit { Cell Position; double Fraction; std::array<double,3> Normal; };
	inline constexpr unsigned MaximumRayVisits = 4096;
	inline constexpr unsigned MaximumRayTriangles = 32'768;
	// Local coordinates in cell units. Direction is the entire bounded segment.
	[[nodiscard]] std::optional<CellHit> Cast(const Field& Grid, std::array<double,3> Origin,
		std::array<double,3> Direction, unsigned Budget = MaximumRayVisits,const ReplicaCoverage* Coverage=nullptr);
	// World queries share a fixed budget across all eligible providers. Cube
	// seams use [min, max) on stationary axes to give each edit a single owner.
	struct WorldRayBudget {
		unsigned Visits{16 * MaximumRayVisits};
		unsigned Triangles{MaximumRayTriangles};
	};
	[[nodiscard]] std::optional<CellHit> CastWorldSegment(const Field& Grid, std::array<double,3> Origin,
		std::array<double,3> Direction, WorldRayBudget& Budget, const ReplicaCoverage* Coverage);
	// A front-facing triangle on either camera clip plane belongs to the visible segment.
	[[nodiscard]] std::optional<CellHit> CastVisibleSegment(const Field& Grid, std::array<double,3> Origin,
		std::array<double,3> Direction);
}
