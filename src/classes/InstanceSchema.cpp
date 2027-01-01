#include "gargantuan/classes/Instance.hpp"
#include "InstanceSchema.hpp"
#include "gargantuan/InstanceProperty.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"

#include <any>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <typeindex>
#include <variant>

namespace gargantuan {
	void Instance::BindRuntimeSchemaClass(SchemaId ClassId) {
		if (RuntimeSchemaClassId.IsValid()) throw std::logic_error("Instance runtime schema class is already bound");
		const auto *Definition = GetActiveRuntimeSchemaRegistry().FindClassById(ClassId);
		const auto *NativeHost = InstanceClassRegistry::GetDefinitionByType(std::type_index(typeid(*this)));
		if (!Definition || Definition->ConstructionKind != SchemaClassConstructionKind::CustomData ||
			!NativeHost || Definition->NativeHostClassId != NativeHost->Id)
			throw std::invalid_argument("Custom class cannot bind to this native host type");
		RuntimeSchemaClassId = ClassId;
		Name = Definition->CanonicalName;
	}

	// Diagnostics can describe a retired receiver. Public reads require a live object.
	std::string InstanceSchema::GetDiagnosticClassName(const Instance *Object) {
		const auto *Definition = InstanceClassRegistry::GetDefinition(const_cast<Instance *>(Object));
		return Definition ? GetClassName(*Definition) : "Instance";
	}

	std::string Instance::GetClassName() const {
		AssertIsAlive();
		const auto *Definition = InstanceClassRegistry::GetDefinition(const_cast<Instance *>(this));
		return InstanceSchema::GetClassName(*Definition);
	}

	const InstanceProperty *Instance::FindProperty(std::string Key) {
		const InstanceClassDefinition *Definition = InstanceClassRegistry::GetDefinition(this);
		if (!Definition) return nullptr;

		const auto Found = Definition->AllProperties.find(Key);
		return Found != Definition->AllProperties.end() ? Found->second : nullptr;
	}

	const Instance::Self::Method *Instance::FindMethod(std::string_view Key) {
		const InstanceClassDefinition *Definition = InstanceClassRegistry::GetDefinition(this);
		if (!Definition) return nullptr;

		const auto Found = Definition->AllMethods.find(Key);
		return Found != Definition->AllMethods.end() ? Found->second : nullptr;
	}

	WireValue InstanceSchema::CustomAnyToWireValue(SchemaExtensionPropertyType Type, const std::any &Value) {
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

	std::any InstanceSchema::CustomWireValueToAny(const WireValue &Input) {
		return std::visit([](const auto &Typed) -> std::any {
			using Value = std::decay_t<decltype(Typed)>;
			if constexpr (std::is_same_v<Value, bool> || std::is_same_v<Value, int> ||
				std::is_same_v<Value, double> || std::is_same_v<Value, std::string>) return Typed;
			else throw std::invalid_argument("Custom class property has an unsupported stored value type");
		}, Input);
	}

	InstanceProperty InstanceSchema::GetCustomPropertyDescriptor(
		SchemaId DeclaringClassId,
		std::uint32_t DefinitionVersion,
		const SchemaClassProperty &Property
	) {
		InstanceProperty Result(Property.Name);
		Result.ReflectedTypedef = Property.Type == SchemaExtensionPropertyType::Boolean ? "boolean" :
			Property.Type == SchemaExtensionPropertyType::String ? "string" : "number";
		Result.SemanticType = Property.Type == SchemaExtensionPropertyType::Boolean ? InstanceProperty::DataType::Bool :
			Property.Type == SchemaExtensionPropertyType::Integer ? InstanceProperty::DataType::Integer :
			Property.Type == SchemaExtensionPropertyType::Number ? InstanceProperty::DataType::Number :
			InstanceProperty::DataType::String;
		Result.WireType = Property.Type == SchemaExtensionPropertyType::Boolean ? "Bool" :
			Property.Type == SchemaExtensionPropertyType::Integer ? "Int" :
			Property.Type == SchemaExtensionPropertyType::Number ? "Double" : "String";
		Result.Category = "Data";
		Result.Unmodified = CustomWireValueToAny(Property.DefaultValue);
		Result.PersistencePolicy = InstanceProperty::Persistence::Saved;
		Result.ReplicationPolicy = InstanceProperty::Replication::FutureReplicated;
		Result.WriteAuthority = InstanceProperty::Authority::Main;
		Result.Editable = Property.Editable;
		Result.DeclaringSchemaId = DeclaringClassId;
		Result.DeclaringDefinitionVersion = DefinitionVersion;
		Result.CustomSchemaPropertyType = static_cast<std::uint8_t>(Property.Type);
		Result.CustomSchemaDefaultValue = Property.DefaultValue;
		const auto Name = Property.Name;
		Result.Read = [DeclaringClassId, Name](Instance *Object) {
			return CustomWireValueToAny(Object->GetCustomClassPropertyValue(DeclaringClassId, Name));
		};
		Result.Write = [](Instance *, std::any) {};
		Result.Validate = [Type = Property.Type](const std::any &Value) {
			try {
				(void)ValidateSchemaExtensionPropertyValue(Type, InstanceSchema::CustomAnyToWireValue(Type, Value));
				return true;
			} catch (const std::invalid_argument &) { return false; }
		};
		return Result;
	}
}
