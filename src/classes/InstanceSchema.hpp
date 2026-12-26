#pragma once

#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/runtime/WireValue.hpp"

#include <any>
#include <cmath>
#include <stdexcept>
#include <string>

namespace gargantuan::InstanceSchema {
	// Destroyed receivers still need a class name for diagnostics. GetClassName checks liveness.
	inline std::string GetDiagnosticClassName(const Instance *InstanceValue) {
		auto *Definition = InstanceClassRegistry::GetDefinition(const_cast<Instance *>(InstanceValue));
		if (!Definition) return "Instance";
		return Definition->ConstructionKind == SchemaClassConstructionKind::CustomData
			? Definition->CanonicalName : Definition->ClassName;
	}

	inline WireValue CustomAnyToWireValue(SchemaExtensionPropertyType Type, const std::any &Value) {
		switch (Type) {
			case SchemaExtensionPropertyType::Boolean:
				if (const auto *Typed = std::any_cast<bool>(&Value)) return *Typed;
				break;
			case SchemaExtensionPropertyType::Integer:
				if (const auto *Typed = std::any_cast<int>(&Value)) return *Typed;
				break;
			case SchemaExtensionPropertyType::Number:
				if (const auto *Typed = std::any_cast<double>(&Value); Typed && std::isfinite(*Typed)) return *Typed;
				break;
			case SchemaExtensionPropertyType::String:
				if (const auto *Typed = std::any_cast<std::string>(&Value)) return *Typed;
				break;
		}
		throw std::invalid_argument("Custom class property value has the wrong native type");
	}
}
