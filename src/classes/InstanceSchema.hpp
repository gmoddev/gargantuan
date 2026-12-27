#pragma once

#include "gargantuan/reflection/RuntimeSchema.hpp"
#include "gargantuan/runtime/WireValue.hpp"

#include <any>
#include <cstdint>
#include <string>

namespace gargantuan {
	class Instance;
	struct ObjectCreatedChange;

	namespace InstanceSchema {
		// Native classes retain their short names even when a project class
		// shadows one. Identity and publication still use the frozen schema ID.
		inline std::string GetClassName(const SchemaClassDefinition &Definition) {
			return Definition.ConstructionKind == SchemaClassConstructionKind::CustomData
				? Definition.CanonicalName : Definition.ClassName;
		}

		std::string GetDiagnosticClassName(const Instance *Object);
		ObjectCreatedChange EncodeCreation(const SchemaClassDefinition *Definition);

		// The Luau adapter adds stack operations before registration.
		InstanceProperty GetCustomPropertyDescriptor(SchemaId DeclaringClassId, std::uint32_t DefinitionVersion,
			const SchemaClassProperty &Property);
		std::any CustomWireValueToAny(const WireValue &Value);
		WireValue CustomAnyToWireValue(SchemaExtensionPropertyType Type, const std::any &Value);
	}
}
