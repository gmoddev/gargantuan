// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/runtime/Limits.hpp"

#include <stdexcept>

namespace gargantuan {
	void TaskQueueLimits::Validate() const {
		if (Capacity == 0 || Capacity > MaximumQueuedScriptTasks)
			throw std::invalid_argument("[Runtime:Limits] Tasks.Capacity is outside the native range");
		if (PerTurn == 0 || PerTurn > MaximumScriptTasksPerTurn)
			throw std::invalid_argument("[Runtime:Limits] Tasks.PerTurn is outside the native range");
		if (WarningAt > Capacity)
			throw std::invalid_argument("[Runtime:Limits] Tasks.WarningAt exceeds Tasks.Capacity");
	}

	void RuntimeLimits::Validate(RuntimeMode Mode) const {
		Tasks.Validate();
		if (GameplayDeadline.count() < 0 || GameplayDeadline > MaximumGameplayDeadline ||
			(GameplayDeadline.count() == 0 && Mode != RuntimeMode::Offline))
			throw std::invalid_argument("[Runtime:Limits] Invalid GameplayDeadline for this runtime mode");
	}

	std::array<RuntimeLimitInfo, 4> RuntimeLimits::Describe(RuntimeMode Mode) const {
		Validate(Mode);
		constexpr RuntimeLimits Defaults{};
		return {{
			{"Tasks.Capacity", "ThreadEngine", "entries", "VM", RuntimeLimitAction::Reject,
				Defaults.Tasks.Capacity, 1, MaximumQueuedScriptTasks, Tasks.Capacity},
			{"Tasks.WarningAt", "ThreadEngine", "entries", "VM", RuntimeLimitAction::Advise,
				Defaults.Tasks.WarningAt, 0, Tasks.Capacity, Tasks.WarningAt},
			{"GameplayDeadline", "ScriptEngine", "ms", "outer entry", RuntimeLimitAction::Interrupt,
				Defaults.GameplayDeadline.count(), Mode == RuntimeMode::Offline ? 0u : 1u,
				MaximumGameplayDeadline.count(), static_cast<std::uint64_t>(GameplayDeadline.count())},
			{"Tasks.PerTurn", "ThreadEngine", "entries", "scheduler turn", RuntimeLimitAction::Defer,
				Defaults.Tasks.PerTurn, 1, MaximumScriptTasksPerTurn, Tasks.PerTurn},
		}};
	}
} // namespace gargantuan
