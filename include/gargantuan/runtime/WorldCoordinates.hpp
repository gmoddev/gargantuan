// Copyright (c) 2027 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/runtime/ObjectId.hpp"

#include <glm/vec3.hpp>

#include <cmath>
#include <cstdint>
#include <optional>

namespace gargantuan {
	// A fixed reference for one local simulation. Its integer metres are exact in
	// binary64. Spatial cells, terrain samples and ObjectIds remain independent.
	struct WorldOrigin {
		std::int32_t X{}, Y{}, Z{};

		static constexpr std::int32_t MaximumComponent = 1 << 24;
		static constexpr double LocalLimit = 2048.0;

		bool operator==(const WorldOrigin &) const = default;

		[[nodiscard]] constexpr bool IsValid() const noexcept {
			const auto Valid = [](std::int32_t V) { return V >= -MaximumComponent && V <= MaximumComponent; };
			return Valid(X) && Valid(Y) && Valid(Z);
		}

		[[nodiscard]] glm::dvec3 Position() const noexcept { return {X, Y, Z}; }

		[[nodiscard]] static bool ContainsLocal(glm::dvec3 Point) noexcept {
			// Positive comparisons also exclude NaN.
			return std::abs(Point.x) <= LocalLimit && std::abs(Point.y) <= LocalLimit &&
				std::abs(Point.z) <= LocalLimit;
		}

		[[nodiscard]] std::optional<glm::dvec3> ToLocal(glm::dvec3 Absolute) const noexcept {
			const glm::dvec3 Local = Absolute - Position();
			if (!IsValid() || !ContainsLocal(Local)) return {};
			return Local;
		}

		[[nodiscard]] std::optional<glm::dvec3> ToWorld(glm::dvec3 Local) const noexcept {
			if (!IsValid() || !ContainsLocal(Local)) return {};
			return Position() + Local;
		}

		// For new independent captures. The tie at +64 belongs to the next
		// interval on both sides of zero. This never changes a live origin.
		[[nodiscard]] static std::optional<WorldOrigin> Near(glm::dvec3 Point) noexcept {
			const auto Axis = [](double V) -> std::optional<std::int32_t> {
				if (!(std::abs(V) <= MaximumComponent)) return {};
				const double Lower = std::floor(V / 128.0) * 128.0;
				return static_cast<std::int32_t>(V - Lower >= 64.0 ? Lower + 128.0 : Lower);
			};
			const auto X = Axis(Point.x), Y = Axis(Point.y), Z = Axis(Point.z);
			if (!X || !Y || !Z) return {};
			return WorldOrigin{*X, *Y, *Z};
		}
	};

	// A receipt for local work, never a persisted identity or permission.
	// Origin is immutable within Scope. Domain may detach and reactivate.
	struct WorldFrame {
		WorldOrigin Origin;
		ObjectId Scope, Domain;
		std::uint64_t Activation{};

		bool operator==(const WorldFrame &) const = default;
	};
}
