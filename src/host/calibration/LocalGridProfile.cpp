// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "host/calibration/LocalGridProfile.hpp"

#include <array>
#include <cstdlib>
#include <fstream>
#include <span>

namespace gargantuan::calibration {
	namespace {
		constexpr auto FileName = "grid-budget.local";
		constexpr std::uint32_t Magic = 0x44495247, Version = 1;
		using Record = std::array<std::uint32_t, 10>;
		static_assert(sizeof(Record) == 40);

		// Local cache invalidation only. Never log, serialize to a report or use as an ID.
		constexpr auto Seed = 2166136261u;
		std::uint32_t Fold(std::uint32_t Value, std::uint32_t Next) noexcept {
			return (Value ^ Next) * 16777619u;
		}
		std::uint32_t Checksum(const Record &Words) noexcept {
			auto Result = Seed;
			for (const auto Word : std::span(Words).first<9>())
				Result = Fold(Result, Word);
			return Result;
		}
		bool Usable(const LocalGridProfile &Profile, Surface View) noexcept {
			return Profile.Folder.is_absolute() && Profile.Compatibility && Profile.TargetHz >= 30 &&
				   Profile.TargetHz <= 240 && View.Width && View.Height && View.Width <= 32768 && View.Height <= 32768;
		}
	}

	std::filesystem::path LocalGridProfile::DefaultFolder() noexcept {
#if defined(_WIN32)
		try {
			if (const auto *Root = _wgetenv(L"LOCALAPPDATA")) {
				const std::filesystem::path Base(Root);
				if (Base.is_absolute()) return Base / "Gargantuan" / "Renderer";
			}
		} catch (...) {}
#endif
		return {};
	}

	std::uint32_t
	LocalGridProfile::DeviceKey(std::string_view Adapter, std::string_view Backend, std::string_view Driver) noexcept {
		auto Result = Seed;
		for (const auto Text : {Adapter, Backend, Driver}) {
			if (Text.empty() || Text == "unknown" || Text == "destroyed" || Text.size() > 512) return 0;
			for (unsigned char Byte : Text)
				Result = Fold(Result, Byte);
			Result = Fold(Result, 0);
		}
		return Result;
	}

	std::optional<GridRenderBudget> LocalGridProfile::Read(Surface View) const noexcept {
		if (!Usable(*this, View)) return {};
		try {
			const auto File = Folder / FileName;
			if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(File)) ||
				std::filesystem::file_size(File) != sizeof(Record))
				return {};
			Record Words{};
			std::ifstream Input(File, std::ios::binary);
			if (!Input.read(reinterpret_cast<char *>(Words.data()), sizeof(Words)) || Words[0] != Magic ||
				Words[1] != Version || Words[2] != Compatibility || Words[3] != TargetHz || Words[4] != View.Width ||
				Words[5] != View.Height || Words[9] != Checksum(Words))
				return {};
			const GridRenderBudget Budget{Words[6], Words[7], Words[8]};
			if (Budget.Valid()) return Budget;
		} catch (...) {}
		return {};
	}

	bool LocalGridProfile::Save(Surface View, GridRenderBudget Budget) const noexcept {
		if (!Usable(*this, View) || !Budget.Valid()) return false;
		try {
			Record Words{
				Magic,
				Version,
				Compatibility,
				TargetHz,
				View.Width,
				View.Height,
				Budget.PageCells,
				Budget.LodPreparations,
				Budget.SharedUploadBytes
			};
			Words[9] = Checksum(Words);
			std::filesystem::create_directories(Folder);
			const auto File = Folder / FileName;
			const auto Status = std::filesystem::symlink_status(File);
			if (std::filesystem::exists(Status) && !std::filesystem::is_regular_file(Status)) return false;
			// Best effort at orderly host teardown. A torn record is rejected on the next load.
			std::ofstream Output(File, std::ios::binary | std::ios::trunc);
			Output.write(reinterpret_cast<const char *>(Words.data()), sizeof(Words));
			Output.close();
			return Output.good();
		} catch (...) {
			return false;
		}
	}

	bool LocalGridProfile::Clear() const noexcept {
		if (!Folder.is_absolute()) return false;
		try {
			const auto File = Folder / FileName;
			const auto Status = std::filesystem::symlink_status(File);
			if (!std::filesystem::exists(Status)) return true;
			return std::filesystem::is_regular_file(Status) && std::filesystem::remove(File);
		} catch (...) {
			return false;
		}
	}
}
