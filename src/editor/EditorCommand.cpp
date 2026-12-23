// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorCommand.hpp"

#include "gargantuan/editor/EditorHost.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"

#include <charconv>
#include <cmath>
#include <utility>

namespace gargantuan::editor_detail {
	Json ErrorResponse(const Json &RequestId, std::string Code, std::string Message) {
		if (!IsValidProtocolUtf8(Message)) Message = "EditorHost could not report the failure in UTF-8";
		return Json{
			{"Version", EditorHostProtocolVersion},
			{"RequestId", RequestId},
			{"Ok", false},
			{"Error", {{"Code", std::move(Code)}, {"Message", std::move(Message)}}},
		};
	}

	Json SuccessResponse(const Json &RequestId, Json Result) {
		Json Response{{"Version", EditorHostProtocolVersion}, {"RequestId", RequestId}, {"Ok", true}};
		// Initializer-list elements are const. Move large, already assembled results directly.
		Response["Result"] = std::move(Result);
		return Response;
	}

	std::string SerializeBoundedResponse(Json Response, bool *Encoded) {
		auto Serialized = JsonCodec::Encode(Response, "EditorHost response");
		const bool Fits = Serialized && Serialized->size() <= EditorHostMaximumResponseBytes;
		if (Encoded) *Encoded = Fits;
		if (Fits) return std::move(*Serialized);
		auto Fallback = JsonCodec::Encode(
			ErrorResponse(nullptr, "ResponseTooLarge", "EditorHost response exceeded its byte limit"),
			"EditorHost error response"
		);
		return Fallback ? std::move(*Fallback) :
			R"({"Version":1,"RequestId":null,"Ok":false,"Error":{"Code":"InternalError","Message":"Response encoding failed"}})";
	}

	std::optional<std::uint64_t> DecodeCanonicalDecimal(const Json &Value, bool AllowZero) {
		if (!Value.is_string()) return std::nullopt;
		const auto &Encoded = Value.get_ref<const std::string &>();
		if (AllowZero && Encoded == "0") return 0;
		std::uint64_t Parsed = 0;
		const auto [End, Error] = std::from_chars(Encoded.data(), Encoded.data() + Encoded.size(), Parsed);
		if (Encoded.empty() || Encoded.front() == '0' || Error != std::errc{} ||
			End != Encoded.data() + Encoded.size() || Parsed == 0) return std::nullopt;
		return Parsed;
	}

	std::optional<glm::vec3> DecodeVector3(const Json &Value) {
		if (!Value.is_array() || Value.size() != 3) return std::nullopt;
		glm::vec3 Result;
		for (std::size_t Index = 0; Index < 3; ++Index) {
			if (!Value[Index].is_number()) return std::nullopt;
			const auto Component = Value[Index].get<double>();
			if (!std::isfinite(Component) || std::abs(Component) > 1'000'000.0) return std::nullopt;
			Result[Index] = static_cast<float>(Component);
		}
		return Result;
	}

	std::string EncodeBase64(const std::vector<std::uint8_t> &Bytes) {
		static constexpr std::string_view Alphabet =
			"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		std::string Result;
		Result.reserve(((Bytes.size() + 2) / 3) * 4);
		for (std::size_t Index = 0; Index < Bytes.size(); Index += 3) {
			const std::uint32_t First = Bytes[Index];
			const std::uint32_t Second = Index + 1 < Bytes.size() ? Bytes[Index + 1] : 0;
			const std::uint32_t Third = Index + 2 < Bytes.size() ? Bytes[Index + 2] : 0;
			const std::uint32_t Value = (First << 16) | (Second << 8) | Third;
			Result.push_back(Alphabet[(Value >> 18) & 0x3f]);
			Result.push_back(Alphabet[(Value >> 12) & 0x3f]);
			Result.push_back(Index + 1 < Bytes.size() ? Alphabet[(Value >> 6) & 0x3f] : '=');
			Result.push_back(Index + 2 < Bytes.size() ? Alphabet[Value & 0x3f] : '=');
		}
		return Result;
	}

	bool EditorCommand::ConflictsWith(const DataModel &World) const {
		return ExpectedRevision && World.GetAuthoritativeRevision() != *ExpectedRevision;
	}

	std::string EditorCommand::Fail(std::string Code, std::string Message) const {
		return SerializeBoundedResponse(ErrorResponse(RequestId, std::move(Code), std::move(Message)));
	}

	std::string EditorCommand::Reply(Json Result) const {
		return SerializeBoundedResponse(SuccessResponse(RequestId, std::move(Result)));
	}
}
