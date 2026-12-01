#pragma once

#include <cstddef>
#include <cmath>

namespace gargantuan {
	// Main-owned creator policy. Renderer publications receive copied values only.
	// Absence of this policy preserves the ordinary fully resident path.
	struct WorldVisualPolicy {
		bool Enabled = false;
		bool TerrainLod = false;
		bool BlockGridLod = false;
		bool MaterialBlending = false;
		bool HierarchicalTerrain = false;
		// Explicit display-only outward error allowance. Zero keeps exact boxes.
		double BlockGridLodErrorPixels = 0.0;
		double MaximumDistance = 512.0;
		// Fine-detail preference, not a minimum source-preview demand radius.
		double DetailedDistance = 96.0;
		float LodEnterDistance = 128.0f;
		float LodExitDistance = 96.0f;
		std::size_t ResidentGeometryBudget = 32u * 1024u * 1024u;
		std::size_t PreparedGeometryBudget = 8u * 1024u * 1024u;
		// Zero preserves the legacy equal split. Explicit shares leave a
		// predictable guaranteed remainder for BlockGrid, without borrowing.
		std::size_t TerrainResidentGeometryBudget = 0;
		std::size_t TerrainPreparedGeometryBudget = 0;
		[[nodiscard]] std::size_t GetTerrainResidentGeometryBudget() const noexcept {
			return TerrainResidentGeometryBudget ? TerrainResidentGeometryBudget : ResidentGeometryBudget / 2;
		}
		[[nodiscard]] std::size_t GetBlockGridResidentGeometryBudget() const noexcept {
			return ResidentGeometryBudget - GetTerrainResidentGeometryBudget();
		}
		[[nodiscard]] std::size_t GetTerrainPreparedGeometryBudget() const noexcept {
			return TerrainPreparedGeometryBudget ? TerrainPreparedGeometryBudget : PreparedGeometryBudget / 2;
		}
		[[nodiscard]] std::size_t GetBlockGridPreparedGeometryBudget() const noexcept {
			return PreparedGeometryBudget - GetTerrainPreparedGeometryBudget();
		}
		bool operator==(const WorldVisualPolicy &) const = default;
		[[nodiscard]] bool IsValid() const noexcept {
			return std::isfinite(MaximumDistance) && std::isfinite(DetailedDistance) &&
				std::isfinite(LodEnterDistance) && std::isfinite(LodExitDistance) &&
				std::isfinite(BlockGridLodErrorPixels) && BlockGridLodErrorPixels >= 0.0 && BlockGridLodErrorPixels <= 16.0 &&
				MaximumDistance >= 32.0 && MaximumDistance <= 4096.0 &&
				DetailedDistance >= 16.0 && DetailedDistance <= MaximumDistance &&
				LodExitDistance >= 16.0f && LodEnterDistance > LodExitDistance &&
				LodEnterDistance <= MaximumDistance &&
				ResidentGeometryBudget >= 1024u * 1024u && ResidentGeometryBudget <= 256u * 1024u * 1024u &&
				PreparedGeometryBudget >= 1024u * 1024u && PreparedGeometryBudget <= 32u * 1024u * 1024u &&
				(!TerrainResidentGeometryBudget || (ResidentGeometryBudget >= 2u * 1024u * 1024u &&
					TerrainResidentGeometryBudget >= 1024u * 1024u && TerrainResidentGeometryBudget <= ResidentGeometryBudget - 1024u * 1024u)) &&
				(!TerrainPreparedGeometryBudget || (PreparedGeometryBudget >= 2u * 1024u * 1024u &&
					TerrainPreparedGeometryBudget >= 1024u * 1024u && TerrainPreparedGeometryBudget <= PreparedGeometryBudget - 1024u * 1024u));
		}
	};
}
