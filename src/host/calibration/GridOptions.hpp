// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "host/calibration/GridCalibration.hpp"

#include <string_view>

namespace gargantuan::calibration {
	struct Controls {
		Settings Limits;
		bool LocalProfile = false;
		bool Share = false;
		bool Reset = false;

		[[nodiscard]] bool Requested() const noexcept {
			return Limits.Automatic || Limits.PageCells || Limits.LodPreparations || Limits.SharedUploadBytes;
		}
	};

	struct Arguments {
		std::string_view Mode = "off", Target, Page, Lod, Upload;
		bool Cache{}, Share{};
	};

	[[nodiscard]] std::optional<Controls> Parse(const Arguments &Input) noexcept;
}
