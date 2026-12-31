// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "host/calibration/GridCalibration.hpp"

#include <filesystem>
#include <string_view>

namespace gargantuan::calibration {
	// Host cache only. No calibration input can select a directory or supply a file name.
	struct LocalGridProfile {
		std::filesystem::path Folder;
		std::uint32_t Compatibility{};
		std::uint32_t TargetHz{};

		[[nodiscard]] static std::filesystem::path DefaultFolder() noexcept;
		[[nodiscard]] static std::uint32_t
		DeviceKey(std::string_view Adapter, std::string_view Backend, std::string_view Version) noexcept;
		[[nodiscard]] std::optional<GridRenderBudget> Read(Surface View) const noexcept;
		[[nodiscard]] bool Save(Surface View, GridRenderBudget Budget) const noexcept;
		[[nodiscard]] bool Clear() const noexcept;
	};
}
