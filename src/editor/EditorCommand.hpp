// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "serialization/JsonCodec.hpp"

#include <cstdint>
#include <glm/vec3.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gargantuan { class DataModel; }

namespace gargantuan::editor_detail {
	using Json = JsonCodec::Json;
	using JsonCodec::HasOnlyFields;

	[[nodiscard]] Json ErrorResponse(const Json &RequestId, std::string Code, std::string Message);
	[[nodiscard]] Json SuccessResponse(const Json &RequestId, Json Result);
	[[nodiscard]] std::string SerializeBoundedResponse(Json Response, bool *Encoded = nullptr);

	[[nodiscard]] std::optional<std::uint64_t> DecodeCanonicalDecimal(const Json &Value, bool AllowZero = false);
	[[nodiscard]] std::optional<glm::vec3> DecodeVector3(const Json &Value);
	[[nodiscard]] std::string EncodeBase64(const std::vector<std::uint8_t> &Bytes);

	// Borrowed for one synchronous dispatch. Never retain this in a preview or worker.
	struct EditorCommand final {
		const Json &RequestId;
		std::string_view Method;
		const Json &Params;
		const ScriptSecurityContext &Security;
		std::optional<std::uint64_t> ExpectedRevision;

		[[nodiscard]] bool ConflictsWith(const DataModel &World) const;

		[[nodiscard]] std::string Fail(std::string Code, std::string Message) const;
		[[nodiscard]] std::string Reply(Json Result) const;
	};
}
