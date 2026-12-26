#include "gargantuan/classes/Instance.hpp"
#include "InstanceSchema.hpp"
#include "gargantuan/InstanceProperty.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/network/SpatialTransferProtection.hpp"
#include "gargantuan/reflection/Enums.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/reflection/RuntimeSchema.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/ObjectId.hpp"
#include "gargantuan/runtime/ServicePolicy.hpp"
#include "gargantuan/runtime/WireCodec.hpp"
#include "../runtime/PreparedPropertyCommit.hpp"

#include <any>
#include <cmath>
#include <exception>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>

namespace gargantuan {
	namespace {
		// Only the descriptor checks are common. Native and wire entry points
		// check object state and service authority in different orders.
		MutationStatus ValidateWriteAccess(const InstanceProperty &Property, Enums::Permission Permission,
			const ScriptSecurityContext &SecurityContext) {
			if (!Property.Write || Property.WritePermission == Enums::Permission::Never) return MutationStatus::ReadOnly;
			if (!Property.CanWrite(SecurityContext)) return MutationStatus::Unauthorized;
			if (static_cast<int>(Permission) < static_cast<int>(Property.WritePermission)) return MutationStatus::Unauthorized;
			if (Property.WriteAuthority == InstanceProperty::Authority::Main &&
				GetCurrentExecutionDomain() != ExecutionDomain::Main)
				return MutationStatus::WrongExecutionDomain;
			return MutationStatus::Success;
		}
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

	void Instance::AssertCanMutate() const {
		AssertAuthoritativeMutation("Instance property mutation");
		AssertIsAlive();
		if (GetCurrentScriptSecurityContext().Domain == ScriptExecutionDomain::Client &&
			GetInstanceServicePolicy(*this) == SchemaServicePolicy::Replicated)
			throw std::runtime_error("[Storage:Authority] Replicated service state is server-authoritative");
	}

	void Instance::ValidatePropertyMutation(std::string_view propertyName,const std::any &value) const {
		if (const auto Realm=OwningDataModel.lock())
			if (const auto Protection=Realm->GetSpatialTransferProtection(); Protection && !Protection->AllowsProperty(*this,propertyName,value))
				throw std::invalid_argument("[Spatial:Protection] A protected movement or collision edit requires admission");
		ValidateAdmittedSpatialProperty(propertyName,value);
	}

	void Instance::ValidateAdmittedSpatialProperty(std::string_view propertyName, const std::any &value) const {
		if (dynamic_cast<const Terrain *>(this))
			throw std::runtime_error("[Terrain:Ownership] Terrain identity properties are engine-owned");
		auto *property = const_cast<Instance *>(this)->FindProperty(std::string(propertyName));
		if (!property) throw std::invalid_argument("Property does not exist");
		if (!property->IsValueValid(value)) throw std::invalid_argument("Property validation failed");
		if (propertyName == "Name" || property->PersistencePolicy == InstanceProperty::Persistence::Saved)
			if (auto dataModel = GetDataModel()) dataModel->EnsureAuthoritativeRevisionAvailable();
	}

	MutationStatus Instance::ApplyPropertyMutation(
		std::string_view propertyName,
		const std::any &value,
		Enums::Permission permission,
		const ScriptSecurityContext &securityContext
	) {
		if (Destroyed || DestroyingState) return MutationStatus::StaleObject;
		if (dynamic_cast<Terrain *>(this)) return MutationStatus::ProtectedObject;
		if (securityContext.Domain == ScriptExecutionDomain::Client &&
			GetInstanceServicePolicy(*this) == SchemaServicePolicy::Replicated) return MutationStatus::Unauthorized;
		auto *Property = FindProperty(std::string(propertyName));
		if (!Property) return MutationStatus::InvalidProperty;
		return ApplyResolvedPropertyMutation(*Property, value, permission, securityContext);
	}

	MutationStatus Instance::ApplyResolvedPropertyMutation(
		const InstanceProperty &Property, const std::any &value, Enums::Permission permission,
		const ScriptSecurityContext &securityContext
	) {
		const auto *property = &Property;
		const std::string_view propertyName = Property.Name;
		if (Destroyed || DestroyingState) return MutationStatus::StaleObject;
		if (dynamic_cast<Terrain *>(this)) return MutationStatus::ProtectedObject;
		if (securityContext.Domain == ScriptExecutionDomain::Client &&
			GetInstanceServicePolicy(*this) == SchemaServicePolicy::Replicated) return MutationStatus::Unauthorized;
		const auto Access = ValidateWriteAccess(Property, permission, securityContext);
		if (Access != MutationStatus::Success) return Access;
		if (!property->IsValueValid(value)) return MutationStatus::ValidationFailed;
		if (property->WriteObjectReference) {
			if (!property->DecodeObjectReference) return MutationStatus::ValidationFailed;
			try {
				auto Referenced = property->DecodeObjectReference(value);
				if (Referenced) {
					if (Referenced->GetDestroyed() || Referenced->IsDestroying()) return MutationStatus::StaleObject;
					if (dynamic_cast<Terrain *>(Referenced.get()) &&
						(property->PersistencePolicy == InstanceProperty::Persistence::Saved ||
							property->ReplicationPolicy == InstanceProperty::Replication::FutureReplicated))
						return MutationStatus::ValidationFailed;
					if (propertyName != "Parent" && Referenced->GetReplicationScopeId() != GetReplicationScopeId())
						return MutationStatus::ValidationFailed;
				}
			} catch (const std::exception &) {
				return MutationStatus::ValidationFailed;
			}
		}
		if (property->CustomSchemaPropertyType) {
			return ApplyCustomClassPropertyMutation(
				property->DeclaringSchemaId,
				property->DeclaringDefinitionVersion,
				propertyName,
				InstanceSchema::CustomAnyToWireValue(
					static_cast<SchemaExtensionPropertyType>(*property->CustomSchemaPropertyType), value
				),
				securityContext
			);
		}
		if (property->Read) {
			auto current = EncodeNativeWireValue(property->Read(this));
			auto requested = EncodeNativeWireValue(value);
			if (current && requested && *current == *requested) return MutationStatus::Success;
		}
		property->Write(this, value);
		return MutationStatus::Success;
	}

	MutationStatus Instance::ApplyPropertyWireMutation(
		std::string_view PropertyName,
		const WireValue &Value,
		Enums::Permission Permission,
		const ScriptSecurityContext &SecurityContext
	) {
		const auto Validation = ValidatePropertyWireMutation(PropertyName, Value, Permission, SecurityContext);
		if (Validation != MutationStatus::Success) return Validation;
		auto *Property = FindProperty(std::string(PropertyName));

		if (const auto *EnumValue = std::get_if<WireEnumItem>(&Value)) {
			auto Item = Enums::GetEnums().at(*Property->NativeEnumType)->FromName(EnumValue->Item);
			auto [CurrentType, CurrentValue] = Property->ReadEnumValue(this);
			if (CurrentType == EnumValue->EnumType && CurrentValue == Item->Value) return MutationStatus::Success;
			Property->WriteEnumValue(this, Item->Value);
			return MutationStatus::Success;
		}

		const auto *Reference = std::get_if<WireObjectReference>(&Value);
		if (std::holds_alternative<std::monostate>(Value) || Reference) {
			std::shared_ptr<Instance> Referenced;
			if (Reference) Referenced = ObjectRegistry::Get().Lookup(Reference->Object.ToObjectId());
			if (Property->ReadObjectReference(this) == Referenced) return MutationStatus::Success;
			Property->WriteObjectReference(this, Referenced);
			return MutationStatus::Success;
		}

		auto Native = DecodeNativeWireValue(Value);
		return ApplyPropertyMutation(PropertyName, *Native, Permission, SecurityContext);
	}

	MutationStatus Instance::ValidatePropertyWireMutation(
		std::string_view PropertyName,
		const WireValue &Value,
		Enums::Permission Permission,
		const ScriptSecurityContext &SecurityContext
	) const {
		if (SecurityContext.Domain == ScriptExecutionDomain::Client &&
			GetInstanceServicePolicy(*this) == SchemaServicePolicy::Replicated) return MutationStatus::Unauthorized;
		if (Destroyed || DestroyingState) return MutationStatus::StaleObject;
		if (dynamic_cast<const Terrain *>(this)) return MutationStatus::ProtectedObject;
		auto *Property = const_cast<Instance *>(this)->FindProperty(std::string(PropertyName));
		if (!Property) return MutationStatus::InvalidProperty;
		const auto Access = ValidateWriteAccess(*Property, Permission, SecurityContext);
		if (Access != MutationStatus::Success) return Access;

		if (const auto *EnumValue = std::get_if<WireEnumItem>(&Value)) {
			if (Property->SemanticType != InstanceProperty::DataType::NativeEnum ||
				!Property->NativeEnumType || *Property->NativeEnumType != EnumValue->EnumType ||
				!Property->WriteEnumValue || !Property->ReadEnumValue)
				return MutationStatus::ValidationFailed;
			auto EnumType = Enums::GetEnums().find(*Property->NativeEnumType);
			if (EnumType == Enums::GetEnums().end()) return MutationStatus::ValidationFailed;
			auto Item = EnumType->second->FromName(EnumValue->Item);
			if (!Item) return MutationStatus::ValidationFailed;
			return MutationStatus::Success;
		}

		const auto *Reference = std::get_if<WireObjectReference>(&Value);
		if (std::holds_alternative<std::monostate>(Value) || Reference) {
			if (Property->SemanticType != InstanceProperty::DataType::ObjectReference ||
				!Property->WriteObjectReference || !Property->ObjectReferenceClassSchemaId)
				return MutationStatus::ValidationFailed;
			std::shared_ptr<Instance> Referenced;
			if (Reference) {
				Referenced = ObjectRegistry::Get().Lookup(Reference->Object.ToObjectId());
				if (!Referenced || Referenced->GetDestroyed() || Referenced->IsDestroying())
					return MutationStatus::StaleObject;
				if (dynamic_cast<Terrain *>(Referenced.get()) &&
					(Property->PersistencePolicy == InstanceProperty::Persistence::Saved ||
						Property->ReplicationPolicy == InstanceProperty::Replication::FutureReplicated))
					return MutationStatus::ValidationFailed;
				auto *ReferencedClass = InstanceClassRegistry::GetDefinition(Referenced.get());
				if (!ReferencedClass || !GetActiveRuntimeSchemaRegistry().IsClassDerivedFrom(
						ReferencedClass->Id, *Property->ObjectReferenceClassSchemaId
					)) return MutationStatus::ValidationFailed;
				if (PropertyName != "Parent" && Referenced->GetReplicationScopeId() != GetReplicationScopeId())
					return MutationStatus::ValidationFailed;
			} else if (!Property->Nullable) return MutationStatus::ValidationFailed;
			return MutationStatus::Success;
		}

		if (Property->SemanticType == InstanceProperty::DataType::NativeEnum ||
			Property->SemanticType == InstanceProperty::DataType::SchemaEnum ||
			Property->SemanticType == InstanceProperty::DataType::ObjectReference)
			return MutationStatus::ValidationFailed;
		auto Native = DecodeNativeWireValue(Value);
		if (!Native) return MutationStatus::ValidationFailed;
		return Property->IsValueValid(*Native) ? MutationStatus::Success : MutationStatus::ValidationFailed;
	}

	bool Instance::IsPropertyModified(std::string propertyName) {
		return true;
		// auto property = FindProperty(propertyName);

		// if (!property) throw std::runtime_error("Property does not exist");
		// if (property->Signal) throw std::runtime_error("Property is a signal");
		// if (!property->Read || property->ReadPermission == Enums::Permission::Never) {
		// 	throw std::runtime_error("Property is read-only");
		// };

		// return property->Read(this) != property->Unmodified;
	};

	std::shared_ptr<Signal<std::monostate>> Instance::GetPropertyChangedSignal(std::string propertyName) {
		if (PropertyChangedSignals.contains(propertyName)) return PropertyChangedSignals[propertyName];

		auto signal = std::make_shared<Signal<std::monostate>>();
		auto property = FindProperty(propertyName);

		if (!property) throw std::runtime_error("Property does not exist");
		PropertyChangedSignals.emplace(propertyName, signal);
		return signal;
	};

	void Instance::ResetPropertyToDefault(std::string propertyName) {
		RequireFrozenRuntimeSchema("ResetPropertyToDefault");
		const auto *Class = InstanceClassRegistry::GetDefinition(this);
		const auto *Property = FindProperty(propertyName);
		// The qualified reset surface is persistent generated native state. A
		// default value alone does not authorize contextual/custom/derived writes.
		if (!Class || Class->ConstructionKind != SchemaClassConstructionKind::Native || !Property ||
			(Property->PersistencePolicy != InstanceProperty::Persistence::Saved && propertyName != "Name") ||
			!PreparedPropertyCommit::SupportsProperty(*Property))
			throw std::runtime_error("Property has no supported authoritative reset default");
		const auto *Default = GetActiveRuntimeSchemaRegistry().ResolveEffectivePropertyDefault(
			Class->Id, Class->DefinitionVersion, Property->DeclaringSchemaId,
			Property->DeclaringDefinitionVersion, propertyName);
		const auto Value = Default ? EncodePropertyDefault(*Property, *Default) : std::nullopt;
		if (!Value) throw std::runtime_error("Effective property default is unavailable");
		// Ordinary wire mutation preserves enum normalization/no-ops as well as
		// native validation, permissions, revision, journal and notifications.
		const auto status = ApplyPropertyWireMutation(propertyName, *Value, Enums::Permission::Engine);
		if (status != MutationStatus::Success) throw std::runtime_error("Default property mutation rejected");
	};

	const InstanceProperty *Instance::FindProperty(std::string name) {
		const InstanceClassDefinition *definition = InstanceClassRegistry::GetDefinition(this);
		if (!definition) return nullptr;

		auto it = definition->AllProperties.find(name);
		return it != definition->AllProperties.end() ? it->second : nullptr;
	}
}
