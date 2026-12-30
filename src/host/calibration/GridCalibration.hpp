// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/render/GridRenderBudget.hpp"

#include <cstdint>
#include <optional>

namespace gargantuan::calibration {
	using Nanos = std::uint64_t;

	struct Settings {
		bool Automatic = false;
		std::uint32_t TargetHz = 60;
		std::optional<std::uint32_t> PageCells;
		std::optional<std::uint32_t> LodPreparations;
		std::optional<std::uint32_t> SharedUploadBytes;

		[[nodiscard]] GridRenderBudget ApplyOverrides(GridRenderBudget Learned = {}) const noexcept;
		[[nodiscard]] bool Valid() const noexcept;
	};

	// Owner-scoped. A device replacement starts a new session. No device identity is shared.
	struct Surface {
		std::uint32_t Width{}, Height{};
		bool operator==(const Surface &) const = default;
	};

	// Only values already produced for the previous submission belong on this path.
	struct Frame {
		Nanos Now{}, Interval{}, Submit{}, CompletionWait{}, PresentWait{};
		Surface Size;
		bool QueueClear{};
	};

	struct Work {
		Nanos MeshTime{};
		std::uint64_t MeshBytes{}, Triangles{};
		std::int32_t NarrowBatchSaving{};
	};

	struct Pressure {
		// Zero means unavailable or unsafe. No distinction is necessary for admission.
		Nanos HealthyAt{};
		static constexpr Nanos Lifetime = 1'500'000'000;
		[[nodiscard]] bool Fresh(Nanos Now) const noexcept {
			return HealthyAt && HealthyAt <= Now && Now - HealthyAt <= Lifetime;
		}
	};

	struct CostBands {
		std::uint32_t Upload{}, Submit{}, Sync{};
		bool operator==(const CostBands &) const = default;
	};

	// This type never owns a renderer, platform sampler, clock, heap buffer or telemetry channel.
	// The host first checks frame capacity, then pressure. Work is read only when Due returns true.
	class GridCalibration final {
	  public:
		explicit GridCalibration(Settings Options = {}) noexcept;
		[[nodiscard]] bool HasMargin(const Frame &Last) const noexcept;
		[[nodiscard]] bool Due(const Frame &Last, Pressure Host) noexcept;
		[[nodiscard]] bool Observe(const Frame &Last, Work Sample) noexcept;
		[[nodiscard]] bool NeedsNextFrame() const noexcept;
		void Suspend() noexcept;
		void Reset() noexcept;
		[[nodiscard]] GridRenderBudget Budget() const noexcept {
			return Current;
		}
		[[nodiscard]] const std::optional<GridRenderBudget> &Profile() const noexcept {
			return Learned;
		}
		[[nodiscard]] const CostBands &Bands() const noexcept {
			return LastBands;
		}
		[[nodiscard]] Surface View() const noexcept {
			return Size;
		}
		[[nodiscard]] bool Enabled() const noexcept {
			return Options.Automatic;
		}
		[[nodiscard]] bool Restore(Surface Viewport, GridRenderBudget Saved) noexcept;

	  private:
		struct Window {
			std::uint32_t Frames{}, Uploads{}, LargeUploads{}, BetterPackets{};
			std::int32_t SavedTransfers{};
			Nanos Submit{}, Sync{}, Mesh{}, LargeMesh{};
			std::uint64_t Bytes{}, Triangles{};
		};

		Settings Options;
		Surface Size;
		Nanos Deadline{}, Since{}, LastSample{}, LastFrame{}, ChangedAt{}, Pending{};
		std::uint64_t HealthyFrames{};
		Window Totals;
		std::optional<GridRenderBudget> Candidate, Learned;
		GridRenderBudget Current;
		CostBands LastBands;
		[[nodiscard]] GridRenderBudget Choose() const noexcept;
	};
}
