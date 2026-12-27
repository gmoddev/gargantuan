#pragma once

#include "gargantuan/runtime/WireValue.hpp"

#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace gargantuan {
	// Source-private staging for a single admitted attribute write.
	// No-op writes have no replacement map. Instance owns the commit.
	struct AttributeCandidate {
		using Storage = std::map<std::string, WireValue>;

		AttributeCandidate(const Storage &Current, std::string_view Name, const std::optional<WireValue> &Value);

		std::string Key;
		std::optional<Storage> Values;
	};
}
