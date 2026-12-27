#include "gargantuan/classes/Instance.hpp"
#include "InstanceSchema.hpp"
#include "InstanceSignals.hpp"
#include "gargantuan/InstanceProperty.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/reflection/Enums.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/WireCodec.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace gargantuan {
	namespace {
		WireValue EncodeCommittedProperty(Instance *instance, const InstanceProperty &property) {
			if (!property.Read) throw std::runtime_error("Committed property is not readable");
			if (property.ReadObjectReference) {
				auto referenced = property.ReadObjectReference(instance);
				return referenced
					? WireValue(WireObjectReference{WireObjectId::FromObjectId(referenced->GetObjectId())})
					: WireValue(std::monostate{});
			}
			if (property.ReadEnumValue) {
				auto [enumName, enumValue] = property.ReadEnumValue(instance);
				auto enumType = Enums::GetEnums().find(enumName);
				if (enumType == Enums::GetEnums().end()) throw std::runtime_error("Committed enum type is not registered");
				auto item = enumType->second->FromValue(enumValue);
				if (!item) throw std::runtime_error("Committed enum value is not registered");
				return WireEnumItem{enumName, std::string(item->Name)};
			}
			auto encoded = EncodeNativeWireValue(property.Read(instance));
			if (!encoded) throw std::runtime_error("Committed property has no wire encoding");
			return std::move(*encoded);
		}
	}

	ObjectCreatedChange InstanceSchema::EncodeCreation(const SchemaClassDefinition *Definition) {
		if (!Definition) return {"Instance", SchemaId{}, 0};
		return {GetClassName(*Definition), Definition->Id, Definition->DefinitionVersion};
	}

	void Instance::NotifyPropertyCommitted(std::string_view propertyName) {
		AssertAuthoritativeMutation("Instance property mutation");
		auto *property = FindProperty(std::string(propertyName));
		if (!property) throw std::runtime_error("Committed property does not exist");
		const bool replicated = property->ReplicationPolicy == InstanceProperty::Replication::FutureReplicated;
		// Journal publication and the revision belong to the same synchronous write.
		// Drop this temporary owner before any observer can retire the world.
		auto Realm = replicated ? GetDataModel() : nullptr;
		const auto Scope = Realm ? Realm->GetObjectId() : ObjectId{};
		if (!ChangeJournal::DiscardsPayload(Scope)) {
			auto committedValue = EncodeCommittedProperty(this, *property);
			ChangeJournal::Get().Commit(
				Scope,
				GetObjectId(),
				PropertyUpdatedChange{
					std::string(propertyName),
					std::move(committedValue),
					replicated,
				}
			);
		}
		if (propertyName == "Name" || property->PersistencePolicy == InstanceProperty::Persistence::Saved) {
			if (!Realm) Realm = GetDataModel();
			if (Realm) Realm->AdvanceAuthoritativeRevision();
		}
		Realm.reset();
		NotifyNativePropertyCommitted(propertyName);
		if (auto Signal = InstanceSignals::FindPropertySignal(*this, std::string(propertyName))) {
			Signal->Fire({});
		}
	}

	void Instance::PublishReplicationSubtree(ObjectId scope) {
		if (!scope.IsValid() || ChangeJournal::DiscardsPayload(scope)) return;
		std::vector<std::pair<ObjectId, ChangePayload>> Changes;
		std::function<void(Instance *)> Append = [&](Instance *Current) {
			auto *definition = InstanceClassRegistry::GetDefinition(Current);
			if (!definition) throw std::runtime_error("Replicated object has no class definition");
			const auto objectId = Current->GetObjectId();
			Changes.emplace_back(objectId, InstanceSchema::EncodeCreation(definition));
			for (const auto &[name, property] : definition->AllProperties) {
				if (property->CustomSchemaPropertyType) continue;
				if (property->ReplicationPolicy != InstanceProperty::Replication::FutureReplicated ||
					!property->Read || !property->Write)
					continue;
				Changes.emplace_back(objectId, PropertyUpdatedChange{
					name,
					EncodeCommittedProperty(Current, *property),
					true,
					property->CustomSchemaPropertyType ? std::optional(property->DeclaringSchemaId) : std::nullopt,
					property->CustomSchemaPropertyType ? property->DeclaringDefinitionVersion : 0,
				});
			}
			for (const auto &[name, value] : Current->Attributes)
				Changes.emplace_back(objectId, AttributeUpdatedChange{name, value});
			for (const auto &[extensionId, values] : Current->ExtensionValues) {
				auto *extension = GetActiveRuntimeSchemaRegistry().FindExtensionById(extensionId);
				if (!extension) throw std::runtime_error("Instance contains state for a missing extension definition");
				for (const auto &[name, value] : values)
					Changes.emplace_back(objectId, ExtensionPropertyUpdatedChange{
						extensionId, extension->DefinitionVersion, name, value
					});
			}
			for (const auto &[declaringClassId, values] : Current->CustomPropertyValues) {
				auto *declaringClass = GetActiveRuntimeSchemaRegistry().FindClassById(declaringClassId);
				if (!declaringClass) throw std::runtime_error("Instance contains state for a missing custom class definition");
				for (const auto &[name, value] : values)
					Changes.emplace_back(objectId, PropertyUpdatedChange{
						name, value, true, declaringClassId, declaringClass->DefinitionVersion
					});
			}
			auto parent = Current->ParentReference.lock();
			Changes.emplace_back(objectId, ObjectReparentedChange{
				parent ? std::optional(parent->GetObjectId()) : std::nullopt
			});
			if (auto dataModel = Current->GetDataModel()) {
				for (const auto &name : dataModel->Tags.GetTags(scope, objectId, ScriptSecurityContext::CoreTrusted()))
					Changes.emplace_back(objectId, TagAddedChange{name});
			}
			for (const auto &child : Current->Children) Append(child.get());
		};
		Append(this);
		ChangeJournal::Get().CommitBatch(scope, std::move(Changes));
	}

	std::optional<WireValue> Instance::ReadPropertyWireValue(std::string_view PropertyName) const {
		auto *Property = const_cast<Instance *>(this)->FindProperty(std::string(PropertyName));
		if (!Property || !Property->Read) return std::nullopt;
		return EncodeCommittedProperty(const_cast<Instance *>(this), *Property);
	}
}
