// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>

namespace gargantuan {
	// Owner-domain presentation hints. These cannot raise extractor or GPU pool limits.
	struct GridRenderBudget {
		std::uint32_t PageCells = 32;
		std::uint32_t LodPreparations = 2;
		std::uint32_t SharedUploadBytes = 32 * 1024;

		[[nodiscard]] constexpr bool Valid() const noexcept {
			return (PageCells == 16 || PageCells == 32) && LodPreparations <= 2 &&
				   (SharedUploadBytes == 8192 || SharedUploadBytes == 16384 || SharedUploadBytes == 32768);
		}
		bool operator==(const GridRenderBudget &) const = default;
	};
}
