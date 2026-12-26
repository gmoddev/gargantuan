#pragma once

#include "gargantuan/classes/Instance.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <string>

namespace gargantuan {
	// The owning unique_ptr needs a complete type for construction, reset
	// and destruction. Only the native observation methods access the map.
	struct Instance::PropertyObservationState {
		std::map<std::string, std::map<std::uint64_t, std::function<void()>>> Subscribers;
	};
}
