// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/runtime/RuntimeMode.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace gargantuan {
	inline constexpr std::size_t MaximumQueuedScriptTasks = 65'536;
	inline constexpr std::size_t MaximumScriptTasksPerTurn = 65'536;
	inline constexpr std::chrono::milliseconds MaximumGameplayDeadline = std::chrono::hours(24);

	enum class RuntimeLimitAction { Reject, Advise, Interrupt, Defer };

	struct RuntimeLimitInfo {
		std::string_view Key;
		std::string_view Owner;
		std::string_view Unit;
		std::string_view Scope;
		RuntimeLimitAction Action;
		std::uint64_t Default;
		std::uint64_t Minimum;
		std::uint64_t Maximum;
		std::uint64_t Effective;
	};

	struct TaskQueueLimits {
		std::size_t Capacity = MaximumQueuedScriptTasks;
		std::size_t WarningAt = 0; // Zero disables the advisory observation.
		std::size_t PerTurn = 4'096; // Counts examined entries, including stale threads.

		void Validate() const;
	};

	// Trusted host input. Validate the whole profile before opening the VM.
	struct RuntimeLimits {
		TaskQueueLimits Tasks;
		std::chrono::milliseconds GameplayDeadline{250};

		void Validate(RuntimeMode Mode) const;
		[[nodiscard]] std::array<RuntimeLimitInfo, 4> Describe(RuntimeMode Mode) const;
	};

	// Existing native hosts may adjust this field between outer gameplay entries.
	[[nodiscard]] constexpr std::chrono::milliseconds EffectiveGameplayDeadline(
		std::chrono::milliseconds Requested, RuntimeMode Mode
	) {
		if (Requested.count() <= 0)
			return Mode == RuntimeMode::Offline ? std::chrono::milliseconds::zero() : RuntimeLimits{}.GameplayDeadline;
		return Requested > MaximumGameplayDeadline ? MaximumGameplayDeadline : Requested;
	}
} // namespace gargantuan
