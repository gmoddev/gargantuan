// Copyright (c) 2027 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/assets/CoordinateScene.hpp"
#include "gargantuan/runtime/WorldCoordinates.hpp"
#include "serialization/JsonCodec.hpp"

#include <bit>
#include <limits>
#include <stdexcept>
#include <string>

namespace gargantuan::InstanceSerialization::CoordinateCodec {
	using Json = JsonCodec::Json;
	inline constexpr char Header[] = "WorldCoordinates";
	inline constexpr char Translation[] = "LocalPosition64";
	static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);

	inline void Wrap(Json &Document, WorldOrigin Origin) {
		Document[Header] = Json{{"BaseVersion", Document.at("Version")}, {"MetresPerUnit", 1},
			{"Origin", Json::array({Origin.X, Origin.Y, Origin.Z})}};
		Document["Version"] = CoordinateSceneVersion;
	}

	// The caller explicitly requested a coordinate scene. No fallback to a
	// compact reader and no relaxation of terrain, grid or object validation.
	inline std::optional<WorldOrigin> Unwrap(Json &Document) {
		if (!Document.contains("Version") || !Document.at("Version").is_number_integer() ||
			Document.at("Version") != CoordinateSceneVersion || !Document.contains(Header)) return {};
		const auto &Info = Document.at(Header);
		if (!Info.is_object() || Info.size() != 3 || !JsonCodec::HasOnlyFields(Info, {"BaseVersion", "MetresPerUnit", "Origin"}))
			return {};
		const auto &Version = Info.at("BaseVersion");
		const auto &Units = Info.at("MetresPerUnit");
		const auto &Components = Info.at("Origin");
		if (!Version.is_number_integer() || Version < 5 || Version > SegmentedGridSceneVersion ||
			!Units.is_number_integer() || Units != 1 || !Components.is_array() || Components.size() != 3) return {};
		for (const auto &Axis : Components) {
			if (!Axis.is_number_integer()) return {};
			// Check before narrowing, including the unsigned JSON integer case.
			const auto Metres = Axis.get<double>();
			if (!(std::abs(Metres) <= WorldOrigin::MaximumComponent)) return {};
		}
		const WorldOrigin Result{Components[0].get<std::int32_t>(), Components[1].get<std::int32_t>(),
			Components[2].get<std::int32_t>()};
		Document["Version"] = Version.get<int>();
		return Result;
	}

	// Three IEEE binary64 values, X then Y then Z, 16 most-significant-first
	// lower-case hex digits each. Avoid locale, decimal conversion and JSON
	// clients rounding 64-bit integers through a double.
	inline std::string Encode(glm::dvec3 Point) {
		if (!WorldOrigin::ContainsLocal(Point))
			throw std::invalid_argument("[World:Save] Local translation out of bounds");
		constexpr char Digits[] = "0123456789abcdef";
		std::string Result;
		Result.reserve(48);
		for (int Axis = 0; Axis < 3; ++Axis) {
			const auto Bits = std::bit_cast<std::uint64_t>(Point[Axis]);
			for (int Shift = 60; Shift >= 0; Shift -= 4) Result.push_back(Digits[(Bits >> Shift) & 15]);
		}
		return Result;
	}

	inline std::optional<glm::dvec3> Decode(const Json &Value) {
		if (!Value.is_string()) return {};
		const auto &Text = Value.get_ref<const std::string &>();
		if (Text.size() != 48) return {};
		glm::dvec3 Result{};
		for (int Axis = 0; Axis < 3; ++Axis) {
			std::uint64_t Bits = 0;
			for (int I = 0; I < 16; ++I) {
				const char Digit = Text[16 * Axis + I];
				if (Digit >= '0' && Digit <= '9') Bits = (Bits << 4) | (Digit - '0');
				else if (Digit >= 'a' && Digit <= 'f') Bits = (Bits << 4) | (Digit - 'a' + 10);
				else return {};
			}
			Result[Axis] = std::bit_cast<double>(Bits);
		}
		if (!WorldOrigin::ContainsLocal(Result)) return {};
		return Result;
	}
}
