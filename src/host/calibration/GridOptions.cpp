// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "host/calibration/GridOptions.hpp"

#include <charconv>

namespace gargantuan::calibration {
	std::optional<Controls> Parse(const Arguments &Input) noexcept {
		Controls Result;
		if (Input.Mode == "auto")
			Result.Limits.Automatic = true;
		else if (Input.Mode == "reset")
			Result.Reset = true;
		else if (Input.Mode != "off")
			return {};
		if (!Result.Limits.Automatic && (Input.Share || Input.Cache || !Input.Target.empty())) return {};
		if (Result.Reset && (!Input.Page.empty() || !Input.Lod.empty() || !Input.Upload.empty())) return {};
		Result.LocalProfile = Input.Cache;
		Result.Share = Input.Share;
		const auto Read = [](std::string_view Value) {
			if (Value.empty() || Value.size() > 3) return 999u;
			std::uint32_t Number = 0;
			const auto *End = Value.data() + Value.size();
			const auto [After, Error] = std::from_chars(Value.data(), End, Number);
			return Error == std::errc{} && After == End ? Number : 999u;
		};
		if (!Input.Target.empty()) Result.Limits.TargetHz = Read(Input.Target);
		if (!Input.Page.empty()) Result.Limits.PageCells = Read(Input.Page);
		if (!Input.Lod.empty()) Result.Limits.LodPreparations = Read(Input.Lod);
		if (!Input.Upload.empty()) Result.Limits.SharedUploadBytes = Read(Input.Upload) * 1024;
		if (!Result.Limits.Valid()) return {};
		return Result;
	}
}
