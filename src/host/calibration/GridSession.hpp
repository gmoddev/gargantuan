// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/render/SDLRenderer.hpp"
#include "host/calibration/GridOptions.hpp"
#include "host/calibration/LocalGridProfile.hpp"
#include "host/calibration/PressureMonitor.hpp"
#include "telemetry/OptionalTelemetry.hpp"

#include <chrono>

namespace gargantuan {
	class RenderPublisher;
}

namespace gargantuan::calibration {
	enum class Decision { Suspended, Waiting, Sampled, Stable, Offered, Dropped };

	// Standalone graphical host only. Call after construction and before the first frame.
	// The renderer does not own the monitor, profile, consent, or ABI lifetime.
	class GridSession final {
	  public:
		GridSession(const Controls &Input, SDLRenderer &Renderer, RenderPublisher &Publisher) noexcept;
		using Clock = std::chrono::steady_clock;
		Decision Advance(
			SDLRenderer &Renderer,
			RenderPublisher &Publisher,
			Clock::time_point Now,
			Clock::duration Interval,
			bool ExtraPressure = false
		) noexcept;
		void RevokeSharing() noexcept;
		void Finish() noexcept;

		[[nodiscard]] GridRenderBudget Budget() const noexcept {
			return Controller.Budget();
		}
		[[nodiscard]] const auto &Profile() const noexcept {
			return Controller.Profile();
		}
		[[nodiscard]] PressureState Status() const noexcept {
			return Monitor.Status();
		}
		[[nodiscard]] bool Active() const noexcept {
			return Running;
		}

	  private:
		GridCalibration Controller;
		PressureMonitor Monitor;
		std::optional<telemetry::CalibrationSharing> Sharing;
		std::optional<LocalGridProfile> Cache;
		SDLFrameCapacity Previous;
		const bool AutomaticPages;
		bool Running{}, Tracking{}, SaveAllowed{};
	};
}
