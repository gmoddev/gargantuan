#pragma once

#include "gargantuan/classes/Instance.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <variant>

namespace gargantuan {
	// The owning unique_ptr needs a complete type for construction, reset
	// and destruction. Only the native observation methods access the map.
	struct Instance::PropertyObservationState {
		std::map<std::string, std::map<std::uint64_t, std::function<void()>>> Subscribers;
	};

	namespace InstanceSignals {
		// Lookup must not create a signal. Hold the result across dispatch
		// because a callback can destroy its receiver and clear this map.
		inline std::shared_ptr<Signal<std::monostate>> FindPropertySignal(
			const Instance &Object, const std::string &Name
		) {
			const auto &Signals = Object.PropertyChangedSignals;
			const auto Found = Signals.find(Name);
			return Found == Signals.end() ? nullptr : Found->second;
		}

		void DisconnectAll(Instance &Object);
	}
}
