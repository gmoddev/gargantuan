#pragma once

#include "gargantuan/runtime/WireValue.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace gargantuan {
	// Stage only the changed entry. Instance owns the live map and commit.
	struct AttributeCandidate {
		using Storage = std::map<std::string, WireValue>;

		AttributeCandidate(const Storage &Current, std::uint16_t CurrentBytes,
			std::string_view Name, const std::optional<WireValue> &Value);
		void Exchange(Storage &Current, std::uint16_t &CurrentBytes) noexcept;

		std::string Key;
		std::optional<std::uint16_t> Bytes;

	  private:
		Storage::node_type Entry;
	};
}
