#include "gargantuan/classes/Instance.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/reflection/RuntimeSchema.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/AttributeValidation.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/ServicePolicy.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace gargantuan {
	namespace {
		const SchemaClassDefinition &GetInstanceSchemaClass(const Instance *instance) {
			auto *definition = InstanceClassRegistry::GetDefinition(const_cast<Instance *>(instance));
			if (!definition) throw std::runtime_error("Instance has no runtime schema class definition");
			return *definition;
		}

		std::size_t ValidateExtensionOverrides(
			const Instance *instance,
			const std::map<SchemaId, std::map<std::string, WireValue>> &overrides
		) {
			const auto &registry = GetActiveRuntimeSchemaRegistry();
			const auto &classDefinition = GetInstanceSchemaClass(instance);
			std::size_t count = 0;
			std::size_t bytes = 0;
			for (const auto &[extensionId, values] : overrides) {
				auto *extension = registry.FindExtensionById(extensionId);
				if (!extension || !registry.IsExtensionApplicableToClass(extensionId, classDefinition.Id))
					throw std::invalid_argument("Extension override does not apply to the Instance class");
				for (const auto &[name, value] : values) {
					auto *property = registry.FindExtensionProperty(extensionId, name);
					if (!property) throw std::invalid_argument("Extension override names an unknown property");
					if (value == property->DefaultValue)
						throw std::invalid_argument("Extension override redundantly stores its schema default");
					++count;
					bytes += sizeof(SchemaId) + sizeof(extension->DefinitionVersion) + name.size() +
						ValidateSchemaExtensionPropertyValue(property->Type, value);
					if (count > MaximumExtensionOverridesPerInstance ||
						bytes > MaximumExtensionOverrideBytesPerInstance)
						throw std::invalid_argument("Instance exceeds its extension override limits");
				}
			}
			return bytes;
		}

		std::size_t ValidateCustomPropertyOverrides(
			const Instance *instance,
			const std::map<SchemaId, std::map<std::string, WireValue>> &overrides
		) {
			const auto &registry = GetActiveRuntimeSchemaRegistry();
			const auto &classDefinition = GetInstanceSchemaClass(instance);
			std::size_t count = 0;
			std::size_t bytes = 0;
			for (const auto &[declaringClassId, values] : overrides) {
				auto *declaringClass = registry.FindClassById(declaringClassId);
				if (!declaringClass || declaringClass->ConstructionKind != SchemaClassConstructionKind::CustomData ||
					!registry.IsClassDerivedFrom(classDefinition.Id, declaringClassId))
					throw std::invalid_argument("Custom property override does not belong to the Instance class");
				for (const auto &[name, value] : values) {
					auto *property = registry.FindCustomClassProperty(declaringClassId, name);
					if (!property) throw std::invalid_argument("Custom property override names an unknown property");
					if (value == property->DefaultValue)
						throw std::invalid_argument("Custom property override redundantly stores its schema default");
					++count;
					bytes += sizeof(SchemaId) + sizeof(declaringClass->DefinitionVersion) + name.size() +
						ValidateSchemaExtensionPropertyValue(property->Type, value);
					if (count > MaximumCustomPropertyOverridesPerInstance ||
						bytes > MaximumCustomPropertyOverrideBytesPerInstance)
						throw std::invalid_argument("Instance exceeds its custom property override limits");
				}
			}
			return bytes;
		}
	}

	std::optional<WireValue> Instance::GetAttributeValue(
		std::string_view name,
		const ScriptSecurityContext &securityContext
	) const {
		if (!securityContext.HasCapability(ScriptCapability::ReadDataModel))
			throw std::runtime_error("Attribute read requires ReadDataModel");
		AssertIsAlive();
		ValidateAttributeName(name);
		auto found = Attributes.find(std::string(name));
		return found == Attributes.end() ? std::nullopt : std::optional(found->second);
	}

	std::map<std::string, WireValue> Instance::GetAttributeValues(const ScriptSecurityContext &securityContext) const {
		if (!securityContext.HasCapability(ScriptCapability::ReadDataModel))
			throw std::runtime_error("Attribute read requires ReadDataModel");
		AssertIsAlive();
		return Attributes;
	}

	std::shared_ptr<Signal<std::monostate>> Instance::GetAttributeSignal(
		std::string_view name,
		const ScriptSecurityContext &securityContext
	) {
		if (!securityContext.HasCapability(ScriptCapability::ReadDataModel))
			throw std::runtime_error("Attribute signal access requires ReadDataModel");
		AssertIsAlive();
		ValidateAttributeName(name);
		if (auto found = AttributeChangedSignals.find(std::string(name)); found != AttributeChangedSignals.end())
			return found->second;
		if (AttributeChangedSignals.size() >= MaximumAttributeSignalsPerInstance)
			throw std::invalid_argument("Instance exceeds its attribute signal count limit");
		auto signal = std::make_shared<Signal<std::monostate>>();
		AttributeChangedSignals.emplace(std::string(name), signal);
		return signal;
	}

	MutationStatus Instance::ApplyAttributeMutation(
		std::string_view name,
		std::optional<WireValue> value,
		const ScriptSecurityContext &securityContext
	) {
		if (GetCurrentExecutionDomain() != ExecutionDomain::Main) return MutationStatus::WrongExecutionDomain;
		if (!securityContext.HasCapability(ScriptCapability::MutateDataModel)) return MutationStatus::Unauthorized;
		if (dynamic_cast<Terrain *>(this)) return MutationStatus::ProtectedObject;
		if (securityContext.Domain == ScriptExecutionDomain::Client &&
			GetInstanceServicePolicy(*this) == SchemaServicePolicy::Replicated) return MutationStatus::Unauthorized;
		AssertIsAlive();
		ValidateAttributeName(name);
		if (value) (void)ValidateAttributeValue(*value);

		auto candidate = Attributes;
		auto found = candidate.find(std::string(name));
		if (value) {
			if (found != candidate.end() && found->second == *value) return MutationStatus::Success;
			candidate[std::string(name)] = *value;
		} else {
			if (found == candidate.end()) return MutationStatus::Success;
			candidate.erase(found);
		}
		(void)ValidateAttributeCollection(candidate);
		if (auto dataModel = GetDataModel()) dataModel->EnsureAuthoritativeRevisionAvailable();
		Attributes.swap(candidate);
		try {
			ChangeJournal::Get().Commit(GetReplicationScopeId(), GetObjectId(), AttributeUpdatedChange{
				std::string(name), value
			});
		} catch (...) {
			Attributes.swap(candidate);
			throw;
		}
		if (auto dataModel = GetDataModel()) dataModel->AdvanceAuthoritativeRevision();
		auto signal = AttributeChangedSignals.find(std::string(name));
		if (signal != AttributeChangedSignals.end()) signal->second->Fire({});
		return MutationStatus::Success;
	}

	WireValue Instance::GetExtensionPropertyValue(
		SchemaId extensionId,
		std::string_view propertyName,
		const ScriptSecurityContext &securityContext
	) const {
		if (!securityContext.HasCapability(ScriptCapability::ReadDataModel))
			throw std::runtime_error("Extension property read requires ReadDataModel");
		AssertIsAlive();
		const auto &registry = GetActiveRuntimeSchemaRegistry();
		const auto &classDefinition = GetInstanceSchemaClass(this);
		if (!registry.IsExtensionApplicableToClass(extensionId, classDefinition.Id))
			throw std::invalid_argument("Extension does not apply to the Instance class");
		auto *property = registry.FindExtensionProperty(extensionId, propertyName);
		if (!property) throw std::invalid_argument("Extension property does not exist");
		auto extension = ExtensionValues.find(extensionId);
		if (extension != ExtensionValues.end()) {
			auto value = extension->second.find(std::string(propertyName));
			if (value != extension->second.end()) return value->second;
		}
		return property->DefaultValue;
	}

	std::map<SchemaId, std::map<std::string, WireValue>> Instance::GetExtensionPropertyOverrides(
		const ScriptSecurityContext &securityContext
	) const {
		if (!securityContext.HasCapability(ScriptCapability::ReadDataModel))
			throw std::runtime_error("Extension property read requires ReadDataModel");
		AssertIsAlive();
		(void)ValidateExtensionOverrides(this, ExtensionValues);
		return ExtensionValues;
	}

	MutationStatus Instance::ApplyExtensionPropertyMutation(
		SchemaId extensionId,
		std::uint32_t definitionVersion,
		std::string_view propertyName,
		WireValue value,
		const ScriptSecurityContext &securityContext
	) {
		if (GetCurrentExecutionDomain() != ExecutionDomain::Main) return MutationStatus::WrongExecutionDomain;
		if (!securityContext.HasCapability(ScriptCapability::MutateDataModel)) return MutationStatus::Unauthorized;
		if (dynamic_cast<Terrain *>(this)) return MutationStatus::ProtectedObject;
		if (securityContext.Domain == ScriptExecutionDomain::Client &&
			GetInstanceServicePolicy(*this) == SchemaServicePolicy::Replicated) return MutationStatus::Unauthorized;
		AssertIsAlive();
		const auto &registry = GetActiveRuntimeSchemaRegistry();
		auto *extension = registry.FindExtensionById(extensionId);
		if (!extension || extension->DefinitionVersion != definitionVersion) return MutationStatus::InvalidProperty;
		const auto &classDefinition = GetInstanceSchemaClass(this);
		if (!registry.IsExtensionApplicableToClass(extensionId, classDefinition.Id))
			return MutationStatus::InvalidProperty;
		auto *property = registry.FindExtensionProperty(extensionId, propertyName);
		if (!property) return MutationStatus::InvalidProperty;
		try { (void)ValidateSchemaExtensionPropertyValue(property->Type, value); }
		catch (const std::invalid_argument &) { return MutationStatus::ValidationFailed; }

		auto current = property->DefaultValue;
		if (auto extensionValues = ExtensionValues.find(extensionId); extensionValues != ExtensionValues.end()) {
			if (auto found = extensionValues->second.find(std::string(propertyName)); found != extensionValues->second.end())
				current = found->second;
		}
		if (current == value) return MutationStatus::Success;

		auto candidate = ExtensionValues;
		if (value == property->DefaultValue) {
			auto found = candidate.find(extensionId);
			if (found != candidate.end()) {
				found->second.erase(std::string(propertyName));
				if (found->second.empty()) candidate.erase(found);
			}
		} else {
			candidate[extensionId][std::string(propertyName)] = value;
		}
		(void)ValidateExtensionOverrides(this, candidate);
		if (auto dataModel = GetDataModel()) dataModel->EnsureAuthoritativeRevisionAvailable();
		ExtensionValues.swap(candidate);
		try {
			ChangeJournal::Get().Commit(GetReplicationScopeId(), GetObjectId(), ExtensionPropertyUpdatedChange{
				extensionId, definitionVersion, std::string(propertyName), std::move(value)
			});
		} catch (...) {
			ExtensionValues.swap(candidate);
			throw;
		}
		if (auto dataModel = GetDataModel()) dataModel->AdvanceAuthoritativeRevision();
		return MutationStatus::Success;
	}

	WireValue Instance::GetCustomClassPropertyValue(
		SchemaId declaringClassId,
		std::string_view propertyName,
		const ScriptSecurityContext &securityContext
	) const {
		if (!securityContext.HasCapability(ScriptCapability::ReadDataModel))
			throw std::runtime_error("Custom class property read requires ReadDataModel");
		AssertIsAlive();
		const auto &registry = GetActiveRuntimeSchemaRegistry();
		const auto &classDefinition = GetInstanceSchemaClass(this);
		if (!registry.IsClassDerivedFrom(classDefinition.Id, declaringClassId))
			throw std::invalid_argument("Custom property does not apply to the Instance class");
		auto *property = registry.FindCustomClassProperty(declaringClassId, propertyName);
		if (!property) throw std::invalid_argument("Custom class property does not exist");
		if (auto owner = CustomPropertyValues.find(declaringClassId); owner != CustomPropertyValues.end())
			if (auto value = owner->second.find(std::string(propertyName)); value != owner->second.end())
				return value->second;
		return property->DefaultValue;
	}

	std::map<SchemaId, std::map<std::string, WireValue>> Instance::GetCustomClassPropertyOverrides(
		const ScriptSecurityContext &securityContext
	) const {
		if (!securityContext.HasCapability(ScriptCapability::ReadDataModel))
			throw std::runtime_error("Custom class property read requires ReadDataModel");
		AssertIsAlive();
		(void)ValidateCustomPropertyOverrides(this, CustomPropertyValues);
		return CustomPropertyValues;
	}

	MutationStatus Instance::ApplyCustomClassPropertyMutation(
		SchemaId declaringClassId,
		std::uint32_t definitionVersion,
		std::string_view propertyName,
		WireValue value,
		const ScriptSecurityContext &securityContext
	) {
		if (GetCurrentExecutionDomain() != ExecutionDomain::Main) return MutationStatus::WrongExecutionDomain;
		if (!securityContext.HasCapability(ScriptCapability::MutateDataModel)) return MutationStatus::Unauthorized;
		if (securityContext.Domain == ScriptExecutionDomain::Client &&
			GetInstanceServicePolicy(*this) == SchemaServicePolicy::Replicated) return MutationStatus::Unauthorized;
		AssertIsAlive();
		const auto &registry = GetActiveRuntimeSchemaRegistry();
		auto *declaringClass = registry.FindClassById(declaringClassId);
		if (!declaringClass || declaringClass->ConstructionKind != SchemaClassConstructionKind::CustomData ||
			declaringClass->DefinitionVersion != definitionVersion) return MutationStatus::InvalidProperty;
		const auto &classDefinition = GetInstanceSchemaClass(this);
		if (!registry.IsClassDerivedFrom(classDefinition.Id, declaringClassId)) return MutationStatus::InvalidProperty;
		auto *property = registry.FindCustomClassProperty(declaringClassId, propertyName);
		if (!property) return MutationStatus::InvalidProperty;
		try { (void)ValidateSchemaExtensionPropertyValue(property->Type, value); }
		catch (const std::invalid_argument &) { return MutationStatus::ValidationFailed; }

		auto current = property->DefaultValue;
		if (auto owner = CustomPropertyValues.find(declaringClassId); owner != CustomPropertyValues.end())
			if (auto found = owner->second.find(std::string(propertyName)); found != owner->second.end()) current = found->second;
		if (current == value) return MutationStatus::Success;
		auto candidate = CustomPropertyValues;
		if (value == property->DefaultValue) {
			if (auto owner = candidate.find(declaringClassId); owner != candidate.end()) {
				owner->second.erase(std::string(propertyName));
				if (owner->second.empty()) candidate.erase(owner);
			}
		} else candidate[declaringClassId][std::string(propertyName)] = value;
		(void)ValidateCustomPropertyOverrides(this, candidate);
		if (auto dataModel = GetDataModel()) dataModel->EnsureAuthoritativeRevisionAvailable();
		CustomPropertyValues.swap(candidate);
		try {
			ChangeJournal::Get().Commit(GetReplicationScopeId(), GetObjectId(), PropertyUpdatedChange{
				std::string(propertyName), value, true, declaringClassId, definitionVersion
			});
		} catch (...) {
			CustomPropertyValues.swap(candidate);
			throw;
		}
		if (auto dataModel = GetDataModel()) dataModel->AdvanceAuthoritativeRevision();
		NotifyNativePropertyCommitted(propertyName);
		GetPropertyChangedSignal(std::string(propertyName))->Fire({});
		return MutationStatus::Success;
	}
}
