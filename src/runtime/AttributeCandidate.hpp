#pragma once

#include "gargantuan/runtime/WireValue.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace gargantuan {
	class Instance;
	struct ScriptSecurityContext;
	enum class MutationStatus;

	// Stage only the changed entry. Instance owns the live map and commit.
	struct AttributeCandidate {
		using Storage = std::map<std::string, WireValue>;
		[[nodiscard]] static MutationStatus CheckWrite(Instance &Object, const ScriptSecurityContext &Context);

		AttributeCandidate(const Storage &Current, std::uint16_t CurrentBytes,
			std::string_view Name, const std::optional<WireValue> &Value);
		void Exchange(Storage &Current, std::uint16_t &CurrentBytes) noexcept;

		std::string Key;
		std::optional<std::uint16_t> Bytes;

	  private:
		Storage::node_type Entry;
	};
}
