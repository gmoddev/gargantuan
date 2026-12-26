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
		using Overrides = std::map<SchemaId, std::map<std::string, WireValue>>;

		const WireValue *FindOverride(const Overrides &Values, SchemaId Owner, std::string_view Name) {
			const auto Group = Values.find(Owner);
			if (Group == Values.end()) return nullptr;
			const auto Value = Group->second.find(std::string(Name));
			return Value == Group->second.end() ? nullptr : &Value->second;
		}

		void SetOverride(Overrides &Values, SchemaId Owner, std::string_view Name,
			const WireValue &Value, const WireValue &Default) {
			if (Value == Default) {
				if (auto Group = Values.find(Owner); Group != Values.end()) {
					Group->second.erase(std::string(Name));
					if (Group->second.empty()) Values.erase(Group);
				}
			} else {
				Values[Owner][std::string(Name)] = Value;
			}
		}

		// Publish only after installing the validated candidate. The caller
		// owns the old storage through notification and decides which signals fire.
		template <class State>
		void CommitState(Instance &Object, State &Current, State &Candidate, const auto &Publish) {
			if (auto Model = Object.GetDataModel()) Model->EnsureAuthoritativeRevisionAvailable();
			Current.swap(Candidate);
			try {
				Publish();
			} catch (...) {
				Current.swap(Candidate);
				throw;
			}
			if (auto Model = Object.GetDataModel()) Model->AdvanceAuthoritativeRevision();
		}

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
		std::string_view AttributeName,
		std::optional<WireValue> Value,
		const ScriptSecurityContext &SecurityContext
	) {
		if (GetCurrentExecutionDomain() != ExecutionDomain::Main) return MutationStatus::WrongExecutionDomain;
		if (!SecurityContext.HasCapability(ScriptCapability::MutateDataModel)) return MutationStatus::Unauthorized;
		if (dynamic_cast<Terrain *>(this)) return MutationStatus::ProtectedObject;
		if (SecurityContext.Domain == ScriptExecutionDomain::Client &&
			GetInstanceServicePolicy(*this) == SchemaServicePolicy::Replicated) return MutationStatus::Unauthorized;
		AssertIsAlive();
		ValidateAttributeName(AttributeName);
		if (Value) (void)ValidateAttributeValue(*Value);

		const std::string Key(AttributeName);
		const auto Found = Attributes.find(Key);
		if (Value) {
			if (Found != Attributes.end() && Found->second == *Value) return MutationStatus::Success;
		} else if (Found == Attributes.end()) {
			return MutationStatus::Success;
		}

		auto Candidate = Attributes;
		if (Value) Candidate.insert_or_assign(Key, *Value);
		else Candidate.erase(Key);
		(void)ValidateAttributeCollection(Candidate);
		CommitState(*this, Attributes, Candidate, [&] {
			ChangeJournal::Get().Commit(GetReplicationScopeId(), GetObjectId(), AttributeUpdatedChange{
				Key, Value
			});
		});
		if (const auto FoundSignal = AttributeChangedSignals.find(Key); FoundSignal != AttributeChangedSignals.end()) {
			// Destroy can erase this entry while Fire is still using its snapshot.
			auto Signal = FoundSignal->second;
			Signal->Fire({});
		}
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
		if (const auto *Value = FindOverride(ExtensionValues, extensionId, propertyName)) return *Value;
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

		auto Current = property->DefaultValue;
		if (const auto *Stored = FindOverride(ExtensionValues, extensionId, propertyName)) Current = *Stored;
		if (Current == value) return MutationStatus::Success;

		auto Candidate = ExtensionValues;
		SetOverride(Candidate, extensionId, propertyName, value, property->DefaultValue);
		(void)ValidateExtensionOverrides(this, Candidate);
		CommitState(*this, ExtensionValues, Candidate, [&] {
			ChangeJournal::Get().Commit(GetReplicationScopeId(), GetObjectId(), ExtensionPropertyUpdatedChange{
				extensionId, definitionVersion, std::string(propertyName), std::move(value)
			});
		});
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
		if (const auto *Value = FindOverride(CustomPropertyValues, declaringClassId, propertyName)) return *Value;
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

		auto Current = property->DefaultValue;
		if (const auto *Stored = FindOverride(CustomPropertyValues, declaringClassId, propertyName)) Current = *Stored;
		if (Current == value) return MutationStatus::Success;

		auto Candidate = CustomPropertyValues;
		SetOverride(Candidate, declaringClassId, propertyName, value, property->DefaultValue);
		(void)ValidateCustomPropertyOverrides(this, Candidate);
		CommitState(*this, CustomPropertyValues, Candidate, [&] {
			ChangeJournal::Get().Commit(GetReplicationScopeId(), GetObjectId(), PropertyUpdatedChange{
				std::string(propertyName), value, true, declaringClassId, definitionVersion
			});
		});
		NotifyNativePropertyCommitted(propertyName);
		GetPropertyChangedSignal(std::string(propertyName))->Fire({});
		return MutationStatus::Success;
	}
}
