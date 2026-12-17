#pragma once

#include "gargantuan/InstanceProperty.hpp"
#include "gargantuan/datatypes/CFrame.hpp"
#include "gargantuan/datatypes/Color3.hpp"
#include "gargantuan/datatypes/UDim2.hpp"
#include "gargantuan/datatypes/Vector2.hpp"

#include <algorithm>
#include <any>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace gargantuan::Interpolation {

	using Function = std::any (*)(const std::any &, const std::any &, float);

	// Value kernels have no property, clock, VM or playback ownership. Callers
	// validate inputs and outputs against their own property/state contracts.
	template <typename T> std::any Blend(const std::any &Start, const std::any &Goal, float Alpha) {
		if (!std::isfinite(Alpha)) throw std::invalid_argument("[Tween:Interpolation] Alpha must be finite");
		if (Start.type() != typeid(T) || Goal.type() != typeid(T))
			throw std::invalid_argument("[Tween:Interpolation] Values have incompatible native types");
		if (Alpha == 0.0f) return Start;
		if (Alpha == 1.0f) return Goal;
		const auto &From = std::any_cast<const T &>(Start);
		const auto &To = std::any_cast<const T &>(Goal);
		if constexpr (std::is_same_v<T, int>) {
			const auto Value = std::round(std::lerp(static_cast<double>(From), static_cast<double>(To), Alpha));
			return static_cast<int>(std::clamp(Value, static_cast<double>(std::numeric_limits<int>::min()),
				static_cast<double>(std::numeric_limits<int>::max())));
		} else if constexpr (std::is_floating_point_v<T>) {
			const auto Value = std::lerp(static_cast<double>(From), static_cast<double>(To), Alpha);
			if (!std::isfinite(Value) || std::abs(Value) > std::numeric_limits<T>::max())
				throw std::invalid_argument("[Tween:Interpolation] Interpolation exceeds the native numeric range");
			return static_cast<T>(Value);
		} else if constexpr (std::is_same_v<T, glm::vec3>) {
			return glm::mix(From, To, Alpha);
		} else {
			return From.Lerp(To, Alpha);
		}
	}

	inline Function Find(InstanceProperty::DataType Type, const std::any &Value) {
		using TypeId = InstanceProperty::DataType;
		switch (Type) {
		case TypeId::Integer: return Value.type() == typeid(int) ? &Blend<int> : nullptr;
		case TypeId::Number:
			if (Value.type() == typeid(float)) return &Blend<float>;
			return Value.type() == typeid(double) ? &Blend<double> : nullptr;
		case TypeId::Vector2: return Value.type() == typeid(Vector2) ? &Blend<Vector2> : nullptr;
		case TypeId::Vector3: return Value.type() == typeid(glm::vec3) ? &Blend<glm::vec3> : nullptr;
		case TypeId::Color3: return Value.type() == typeid(Color3) ? &Blend<Color3> : nullptr;
		case TypeId::UDim: return Value.type() == typeid(UDim) ? &Blend<UDim> : nullptr;
		case TypeId::UDim2: return Value.type() == typeid(UDim2) ? &Blend<UDim2> : nullptr;
		case TypeId::CFrame: return Value.type() == typeid(CFrame) ? &Blend<CFrame> : nullptr;
		default: return nullptr;
		}
	}
}
