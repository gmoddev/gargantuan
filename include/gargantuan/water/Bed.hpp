// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#pragma once

#include "gargantuan/water/Surface.hpp"

#include <array>
#include <functional>
#include <vector>

namespace gargantuan::terrain { class Field; }

namespace gargantuan::water {
	inline constexpr int TileSide = 32;
	inline constexpr std::size_t MaximumBedTiles = 1024;
	inline constexpr std::size_t MaximumBedSamples = 32 * 1024 * 1024;
	// Exact R32F sentinels outside the permitted world range. No interpolation
	// with a sentinel is allowed, including across a residency boundary.
	inline constexpr float NoFloor = -100000.0f;
	inline constexpr float Ambiguous = -100001.0f;
	inline constexpr float NotResident = -100002.0f;

	struct BedTile {
		std::array<float, TileSide * TileSide> Heights;
	};

	struct Bed {
		glm::ivec2 First{0}, TileCount{0};
		float Spacing = 1;
		std::uint64_t Revision = 0;
		// Null entries have no coverage. No terrain owner or snapshot lease
		// survives the bounded capture. Edits share all unaffected tiles.
		std::vector<std::shared_ptr<const BedTile>> Tiles;
		[[nodiscard]] bool Valid() const noexcept;
		[[nodiscard]] Issue Read(glm::vec2 Position, float &Height, glm::vec3 &Normal) const;
	};

	struct BedBudget {
		std::size_t Tiles = 0, Samples = 0, Rebuilt = 0;
	};

	// Optional coverage predicate is Main-only, synchronous and never retained.
	using Coverage = std::function<bool(glm::vec3 Center, glm::vec3 HalfSize)>;
	void CaptureBed(Description &Body, const terrain::Field &Field, const Coverage &Covered,
		std::shared_ptr<BedCache> &Cache, BedBudget &Budget);
}
