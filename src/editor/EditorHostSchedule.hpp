// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include <algorithm>
#include <chrono>
#include <optional>
#include <string_view>

namespace gargantuan::editor_detail {
	// Pure owner-thread policy. The caller supplies a monotonic time at each
	// decision, including after a potentially expensive command or completion.
	class EditorHostSchedule final {
	  public:
		using Clock = std::chrono::steady_clock;
		using Time = Clock::time_point;
		using Interval = std::chrono::microseconds;

		struct Work {
			bool ViewportReady = false;
			bool ReadbackPending = false;
			bool PlayRunning = false;
			bool TerrainPending = false;
		};

		static constexpr auto ObserverInterval = std::chrono::milliseconds(100);

		[[nodiscard]] static constexpr std::optional<Interval> FrameInterval(std::string_view Mode) {
			// These are the v2 request intervals, independent of display refresh.
			if (Mode == "Adaptive" || Mode == "144") return Interval(6944);
			if (Mode == "120") return Interval(8333);
			if (Mode == "60") return Interval(16667);
			if (Mode == "30") return Interval(33333);
			if (Mode == "Uncapped") return Interval(1000);
			return std::nullopt;
		}

		// Failed negotiation must leave a running schedule unchanged.
		[[nodiscard]] std::optional<Interval> StartViewport(std::string_view Mode, Time Now) {
			const auto Requested = FrameInterval(Mode);
			if (Requested) {
				Period = *Requested;
				Viewport = Now;
			}
			return Requested;
		}

		void StopViewport() { Viewport.reset(); }
		[[nodiscard]] bool Presenting() const { return Viewport.has_value(); }

		void RequestViewport(Time Now) {
			if (Viewport) Viewport = Now;
		}

		[[nodiscard]] bool BeginViewport(Time Now) {
			if (!Viewport || Now < *Viewport) return false;
			// Keep the original phase. Missed optional frames never form a backlog.
			*Viewport = Now + (Period - (Now - *Viewport) % Period);
			return true;
		}

		void RetryEdit(Time Now) {
			if (Viewport) Viewport = Now + PollInterval;
		}

		void RequestPlay(Time Now) { Play = Now; }

		// The simulation owns elapsed-time accounting. A delayed turn admits
		// one step and schedules the next relative to the actual admission.
		[[nodiscard]] bool BeginPlay(Time Now) {
			if (Now < Play) return false;
			Play = Now + Interval(8333);
			return true;
		}

		[[nodiscard]] Time NextWake(Time Now, Work Pending) const {
			auto Wake = Now + ObserverInterval;
			if (Viewport && Pending.ViewportReady) Wake = std::min(Wake, *Viewport);
			// Cancelled downloads still own their fences after Stop.
			if (Pending.ReadbackPending) Wake = std::min(Wake, Now + PollInterval);
			// A failed or self-stopped session may be retained for explicit cleanup.
			if (Pending.PlayRunning) Wake = std::min(Wake, Play);
			if (Pending.TerrainPending) Wake = std::min(Wake, Now + std::chrono::milliseconds(16));
			return std::max(Now, Wake);
		}

	  private:
		static constexpr auto PollInterval = std::chrono::milliseconds(1);
		std::optional<Time> Viewport;
		Interval Period{};
		Time Play{};
	};
}
