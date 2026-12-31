// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/blockgrid/Field.hpp"

namespace gargantuan {
	inline constexpr unsigned BlockGridVisualPageSize = 32;
	struct BlockGridFaceRectangle {
		blockgrid::Cell Anchor;
		blockgrid::Block Value;
		unsigned Face{}, Width{}, Height{};
	};

	[[nodiscard]] bool BlockGridFaceCovered(const blockgrid::Field &Field, blockgrid::Cell Position, unsigned Face);
	// Eligibility proves that extending the original face's affine UV/tangent across
	// identical adjacent blocks preserves every active material texture's phase.
	[[nodiscard]] bool BlockGridFaceAggregatable(const blockgrid::Field &Field, blockgrid::Block Value, unsigned Face);
	// Source-only derived geometry. No Field, collision, query or revision mutation.
	// A page is aligned to 32 cells. The publisher can pass the tight occupied
	// box of its pinned page to bound both the one-cell halo and face sweeps.
	[[nodiscard]] bool BuildBlockGridFaceRectangles(const blockgrid::Field &Field, blockgrid::Cell Page,
		std::size_t MaximumRectangles, std::vector<BlockGridFaceRectangle> &Rectangles,
		std::optional<blockgrid::Region> Occupied = {});
	// Logical visual input is an exact immutable 34^3 halo in X-major order.
	// Definitions supplies only pinned definition/material metadata; resident cells
	// are never consulted. Missing input is rejected, never interpreted as air.
	[[nodiscard]] bool BuildLogicalBlockGridFaceRectangles(const blockgrid::Field &Definitions,
		blockgrid::Cell Page, std::span<const blockgrid::Block> Halo,
		std::size_t MaximumRectangles, std::vector<BlockGridFaceRectangle> &Rectangles);
}
