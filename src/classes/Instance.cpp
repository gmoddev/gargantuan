#include "gargantuan/classes/Instance.hpp"
#include "InstanceSchema.hpp"
#include <atomic>
#include <limits>
#include "gargantuan/blockgrid/Assembly.hpp"
#include "gargantuan/runtime/ServicePolicy.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/network/SpatialTransferProtection.hpp"
#include "gargantuan/classes/Player.hpp"
#include "gargantuan/classes/PlayerGui.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/classes/ViewportFrame.hpp"
#include "gargantuan/gui/PlayerGuiScope.hpp"
#include "gargantuan/services/Players.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "gargantuan/InstanceProperty.hpp"
#include "gargantuan/datatypes/Signal.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "gargantuan/runtime/AttributeValidation.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/ObjectId.hpp"
#include "gargantuan/runtime/WireCodec.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "../runtime/PreparedPropertyCommit.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace gargantuan {
	struct Instance::PropertyObservationState {
		std::map<std::string, std::map<std::uint64_t, std::function<void()>>> Subscribers;
	};

	std::function<void()> Instance::ObservePropertyCommitted(std::string Name, std::function<void()> Callback) {
		// Identity is shared across otherwise isolated runtime owners; registry
		// contents remain local to each Instance and are accessed on its Main.
		static std::atomic<std::uint64_t> LastToken{0};
		auto Previous = LastToken.load(std::memory_order_relaxed);
		do {
			if (Previous == std::numeric_limits<std::uint64_t>::max())
				throw std::overflow_error("[Reactive:Property] Subscription identity exhausted");
		} while (!LastToken.compare_exchange_weak(Previous, Previous + 1, std::memory_order_relaxed));
		const auto Token = Previous + 1;
		std::function<void()> Disconnect = [Weak = weak_from_this(), Name, Token] {
			if (auto Target = Weak.lock(); Target && Target->PropertyObservers) {
				auto &All = Target->PropertyObservers->Subscribers;
				if (auto Found = All.find(Name); Found != All.end()) {
					Found->second.erase(Token); if (Found->second.empty()) All.erase(Found);
				}
				if (All.empty()) Target->PropertyObservers.reset();
			}
		};
		if (!PropertyObservers) PropertyObservers = std::make_unique<PropertyObservationState>();
		try { PropertyObservers->Subscribers[Name].emplace(Token, std::move(Callback)); }
		catch (...) {
			auto &All = PropertyObservers->Subscribers;
			if (auto Found = All.find(Name); Found != All.end() && Found->second.empty()) All.erase(Found);
			if (All.empty()) PropertyObservers.reset();
			throw;
		}
		return Disconnect;
	}
	void Instance::NotifyNativePropertyCommitted(std::string_view Name) {
		if (!PropertyObservers) return;
		const auto Found = PropertyObservers->Subscribers.find(std::string(Name));
		if (Found == PropertyObservers->Subscribers.end()) return;
		// Only ReactiveRuntime can register. These callbacks invalidate graph
		// records without evaluation, mutation or subscriber-list reentry.
		for (const auto &[Token, Callback] : Found->second) Callback();
	}
	namespace {
		bool IsProtectedGuiReplicaHierarchy(const Instance &Object) {
			return dynamic_cast<const DataModel *>(&Object) || dynamic_cast<const Players *>(&Object) ||
				dynamic_cast<const Player *>(&Object) || dynamic_cast<const PlayerGui *>(&Object) ||
				FindPlayerGuiScope(Object);
		}
		bool IsNativeDataModelDefinition(const SchemaClassDefinition *definition) {
			static const auto DataModelId = SchemaId::FromNativeName("Engine", "DataModel");
			return definition && definition->Id == DataModelId;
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

	Instance::Instance() { RequireFrozenRuntimeSchema("Instance construction"); }

	void Instance::BindRuntimeSchemaClass(SchemaId classId) {
		if (RuntimeSchemaClassId.IsValid()) throw std::logic_error("Instance runtime schema class is already bound");
		auto *definition = GetActiveRuntimeSchemaRegistry().FindClassById(classId);
		auto *nativeHost = InstanceClassRegistry::GetDefinitionByType(std::type_index(typeid(*this)));
		if (!definition || definition->ConstructionKind != SchemaClassConstructionKind::CustomData ||
			!nativeHost || definition->NativeHostClassId != nativeHost->Id)
			throw std::invalid_argument("Custom class cannot bind to this native host type");
		RuntimeSchemaClassId = classId;
		Name = definition->CanonicalName;
	}

	Instance::~Instance() {
		if (auto DataModelValue = OwningDataModel.lock(); DataModelValue && !Destroyed)
			DataModelValue->ReleaseInstance();
		ObjectRegistry::Get().Invalidate(Id);
	}

	ObjectId Instance::GetObjectId() const {
		std::scoped_lock lock(IdentityMutex);
		if (!Id.IsValid()) {
			AssertAuthoritativeMutation("Instance identity publication");
			auto self = const_cast<Instance *>(this)->shared_from_this();
			Id = ObjectRegistry::Get().Register(self);
			auto definition = InstanceClassRegistry::GetDefinition(const_cast<Instance *>(this));
			const auto scope = IsNativeDataModelDefinition(definition) ? Id : GetReplicationScopeId();
			if (scope.IsValid()) ChangeJournal::Get().Commit(scope, Id, ObjectCreatedChange{
				definition ? (definition->ConstructionKind == SchemaClassConstructionKind::CustomData
					? definition->CanonicalName : definition->ClassName) : "Instance",
				definition ? definition->Id : SchemaId{},
				definition ? definition->DefinitionVersion : 0,
			});
		}
		return Id;
	}

	SignalConnection::Pointer Instance::OnceRetiring(DestroyingSignal::TypedCallback Callback) {
		AssertIsAlive();
		auto Connection = Destroying->Once(std::move(Callback));
		Connection->RetirementCleanup = true;
		return Connection;
	}

	void Instance::Destroy() {
		AssertAuthoritativeMutation("Instance::Destroy");
		if (Destroyed || DestroyingState) return;
		auto *TerrainValue = dynamic_cast<Terrain *>(this);
		if (TerrainValue) {
			const auto Owner = ParentReference.lock();
			if (!Owner || !Owner->IsDestroying())
				throw std::runtime_error("[Terrain:Ownership] Terrain retires with its world");
		}
		if (const auto *WorkspaceValue = dynamic_cast<Workspace *>(this);
			WorkspaceValue && WorkspaceValue->GetTerrain() &&
			GetCurrentScriptSecurityContext().Domain != ScriptExecutionDomain::Core) {
			const auto Owner = ParentReference.lock();
			if (!Owner || !Owner->IsDestroying())
				throw std::runtime_error("[Terrain:Ownership] The terrain Workspace is engine-owned");
		}
		if (GetCurrentScriptSecurityContext().Domain == ScriptExecutionDomain::Client &&
			IsReplicaMaterialization() && IsProtectedGuiReplicaHierarchy(*this))
			throw std::runtime_error("[Gui:Ownership] Replicated player GUI hierarchy is server-owned");
		if (dynamic_cast<PlayerGui *>(this) &&
			GetCurrentScriptSecurityContext().Domain != ScriptExecutionDomain::Core) {
			const auto Owner = ParentReference.lock();
			if (Owner && !Owner->IsDestroying())
				throw std::runtime_error("[Gui:Ownership] PlayerGui is owned by its Player lifecycle");
		}
		if (GetCurrentScriptSecurityContext().Domain == ScriptExecutionDomain::Client &&
			GetInstanceServicePolicy(*this) == SchemaServicePolicy::Replicated)
			throw std::runtime_error("[Storage:Authority] Replicated service state is server-authoritative");
		if (!TerrainValue)
			if (auto dataModel = GetDataModel()) dataModel->EnsureAuthoritativeRevisionAvailable();
		if (const auto Realm=GetDataModel()) if (const auto Protection=Realm->GetSpatialTransferProtection()) Protection->CheckDestruction(*this);
		DestroyingState = true;
		Destroyed = true;
		if (TerrainValue) TerrainValue->RetireField();
		auto dataModel = GetDataModel();
		const auto objectId = GetObjectId();
		const auto scope = GetReplicationScopeId();
		if (auto dataModel = GetDataModel()) dataModel->Tags.RemoveAll(scope, objectId);
		Attributes.clear();
		ExtensionValues.clear();
		CustomPropertyValues.clear();
		AttributeChangedSignals.clear();
		ObjectRegistry::Get().Invalidate(objectId);
		PropertyObservers.reset();
		if (!TerrainValue && scope.IsValid())
			ChangeJournal::Get().Commit(scope, objectId, PropertyUpdatedChange{"Destroyed", true, true});
		// Lifetime edges must be released even inside ScopedSignalDeferral.
		// Ordinary notifications can be queued past DisconnectAll. Use the
		// same one-shot connections, snapshotting before any reentrant edit.
		std::vector<SignalConnection::Pointer> Cleanup;
		for (const auto &Connection : Destroying->Connections)
			if (Connection && Connection->RetirementCleanup && Connection->Connected)
				Cleanup.push_back(Connection);
		for (const auto &Connection : Cleanup)
			if (Connection->Connected) Connection->Callback(std::monostate{});

		if (auto Found = PropertyChangedSignals.find("Destroyed");
			Found != PropertyChangedSignals.end() && Found->second) {
			auto Signal = Found->second;
			Signal->Fire({});
		}

		Destroying->Fire({});

		auto children = Children;
		for (auto &child : children) {
			child->Destroy();
		}

		SetParent(nullptr);
		if (auto Definition = InstanceClassRegistry::GetDefinition(this)) {
			for (const auto &[Name, Property] : Definition->AllProperties) {
				(void)Name;
				if (Property && Property->Signal && Property->ReadSignal) {
					if (auto Signal = Property->ReadSignal(this)) Signal->DisconnectAll();
				}
			}
		}
		for (auto &[Name, Signal] : PropertyChangedSignals) {
			(void)Name;
			if (Signal) Signal->DisconnectAll();
		}
		PropertyChangedSignals.clear();
		if (!TerrainValue && scope.IsValid()) ChangeJournal::Get().Commit(scope, objectId, ObjectDestroyedChange{});
		if (!TerrainValue && dataModel) dataModel->AdvanceAuthoritativeRevision();
		if (dataModel && dataModel.get() != this) {
			OwningDataModel.reset();
			dataModel->ReleaseInstance();
		}
	}

	void Instance::AssertIsAlive() const {
		if (Destroyed) throw std::runtime_error("Instance is destroyed");
	}

	void Instance::NotifyPropertyCommitted(std::string_view propertyName) {
		AssertAuthoritativeMutation("Instance property mutation");
		auto *property = FindProperty(std::string(propertyName));
		if (!property) throw std::runtime_error("Committed property does not exist");
		const bool replicated = property->ReplicationPolicy == InstanceProperty::Replication::FutureReplicated;
		const auto Scope = replicated ? GetReplicationScopeId() : ObjectId{};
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
		if (propertyName == "Name" || property->PersistencePolicy == InstanceProperty::Persistence::Saved)
			if (auto dataModel = GetDataModel()) dataModel->AdvanceAuthoritativeRevision();
		NotifyNativePropertyCommitted(propertyName);
		if (auto Found = PropertyChangedSignals.find(std::string(propertyName));
			Found != PropertyChangedSignals.end() && Found->second) {
			auto Signal = Found->second;
			Signal->Fire({});
		}
	}

	ObjectId Instance::GetReplicationScopeId() const {
		auto DataModelValue = GetDataModel();
		return DataModelValue ? DataModelValue->GetObjectId() : ObjectId{};
	}

	std::shared_ptr<DataModel> Instance::GetDataModel() const {
		if (auto Owner = OwningDataModel.lock()) return Owner;
		auto Root = ParentReference.lock();
		if (!Root) {
			// A detached prediction world can be stack-owned. Only a DataModel can be its own realm.
			const auto *Realm = dynamic_cast<const DataModel *>(this);
			return Realm ? std::static_pointer_cast<DataModel>(const_cast<DataModel *>(Realm)->shared_from_this()) : nullptr;
		}
		while (auto Parent = Root->ParentReference.lock()) Root = std::move(Parent);
		return std::dynamic_pointer_cast<DataModel>(Root);
	}

	void Instance::PublishReplicationSubtree(ObjectId scope) {
		if (!scope.IsValid() || ChangeJournal::DiscardsPayload(scope)) return;
		std::vector<std::pair<ObjectId, ChangePayload>> Changes;
		std::function<void(Instance *)> Append = [&](Instance *Current) {
			auto *definition = InstanceClassRegistry::GetDefinition(Current);
			if (!definition) throw std::runtime_error("Replicated object has no class definition");
			const auto objectId = Current->GetObjectId();
			Changes.emplace_back(objectId, ObjectCreatedChange{
				definition->ConstructionKind == SchemaClassConstructionKind::CustomData
					? definition->CanonicalName : definition->ClassName,
				definition->Id,
				definition->DefinitionVersion,
			});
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

	void Instance::SetDetachedTagsForAdoption(std::vector<std::string> Tags) {
		if (GetDataModel()) throw std::invalid_argument("Detached tags can only be assigned before DataModel adoption");
		if (Tags.size() > MaximumTagsPerInstance) throw std::length_error("Detached tag state exceeds its count limit");
		std::sort(Tags.begin(), Tags.end());
		if (std::adjacent_find(Tags.begin(), Tags.end()) != Tags.end())
			throw std::invalid_argument("Detached tag state contains a duplicate tag");
		for (const auto &Tag : Tags) ValidateTagName(Tag);
		DetachedTags = std::move(Tags);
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
		if (!property->Write || property->WritePermission == Enums::Permission::Never) return MutationStatus::ReadOnly;
		if (!property->CanWrite(securityContext)) return MutationStatus::Unauthorized;
		if (static_cast<int>(permission) < static_cast<int>(property->WritePermission)) return MutationStatus::Unauthorized;
		if (property->WriteAuthority == InstanceProperty::Authority::Main &&
			GetCurrentExecutionDomain() != ExecutionDomain::Main)
			return MutationStatus::WrongExecutionDomain;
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
		if (!Property->Write || Property->WritePermission == Enums::Permission::Never) return MutationStatus::ReadOnly;
		if (!Property->CanWrite(SecurityContext)) return MutationStatus::Unauthorized;
		if (static_cast<int>(Permission) < static_cast<int>(Property->WritePermission)) return MutationStatus::Unauthorized;
		if (Property->WriteAuthority == InstanceProperty::Authority::Main &&
			GetCurrentExecutionDomain() != ExecutionDomain::Main)
			return MutationStatus::WrongExecutionDomain;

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

	std::string Instance::GetClassName() const {
		AssertIsAlive();
		const InstanceClassDefinition *definition = InstanceClassRegistry::GetDefinition(const_cast<Instance *>(this));
		return definition->ConstructionKind == SchemaClassConstructionKind::CustomData
			? definition->CanonicalName : definition->ClassName;
	}

	void Instance::FireAncestryChanged(std::shared_ptr<Instance> child, std::shared_ptr<Instance> parent) {
		if (child->ParentReference.lock() != parent) return;
		const auto ExpectedParent = ParentReference.lock();
		const auto Descendants = Children;
		AncestryChanged->Fire({child, parent});
		if (child->ParentReference.lock() != parent || ParentReference.lock() != ExpectedParent) return;
		if (auto Found = PropertyChangedSignals.find("Parent");
			Found != PropertyChangedSignals.end() && Found->second) {
			auto Signal = Found->second;
			Signal->Fire({});
			if (child->ParentReference.lock() != parent || ParentReference.lock() != ExpectedParent) return;
		}
		for (const auto &Descendant : Descendants) {
			if (child->ParentReference.lock() != parent || ParentReference.lock() != ExpectedParent) break;
			if (!Descendant->GetDestroyed() && Descendant->ParentReference.lock().get() == this)
				Descendant->FireAncestryChanged(child, parent);
		}
	}

	void Instance::SetParent(std::optional<std::shared_ptr<Instance>> value) {
		SetParentInternal(std::move(value), nullptr);
	}

	void Instance::SetParentInternal(std::optional<std::shared_ptr<Instance>> value,
		std::vector<std::shared_ptr<Instance>> *DeferredNotifications) {
		AssertAuthoritativeMutation("Instance::SetParent");
		if (!DestroyingState) AssertIsAlive();

		std::shared_ptr<Instance> newParent = value.has_value() ? value.value() : nullptr;
		if (GetCurrentScriptSecurityContext().Domain == ScriptExecutionDomain::Client &&
			(GetInstanceServicePolicy(*this) == SchemaServicePolicy::Replicated ||
				(newParent && GetInstanceServicePolicy(*newParent) == SchemaServicePolicy::Replicated)))
			throw std::runtime_error("[Storage:Authority] Replicated service state is server-authoritative");
		if (DestroyingState && newParent) throw std::runtime_error("A destroying Instance cannot be reparented");
		if (newParent) newParent->AssertIsAlive();
		auto oldParent = ParentReference.lock();
		if (oldParent == newParent) return;
		const bool IsTerrain = dynamic_cast<Terrain *>(this) != nullptr;
		if (newParent && dynamic_cast<Terrain *>(newParent.get()))
			throw std::runtime_error("[Terrain:Ownership] Terrain cannot contain Instances");
		if (!DestroyingState) {
			if (IsTerrain) {
				const auto *Owner = dynamic_cast<WorldRoot *>(newParent.get());
				if (oldParent || !Owner || Owner->TerrainChild.lock().get() != this)
					throw std::runtime_error("[Terrain:Ownership] Terrain requires its engine-owned world parent");
			}
			if (const auto *WorkspaceValue = dynamic_cast<Workspace *>(this);
				WorkspaceValue && WorkspaceValue->GetTerrain())
				throw std::runtime_error("[Terrain:Ownership] The terrain Workspace cannot be reparented");
		}
		if (GetCurrentScriptSecurityContext().Domain == ScriptExecutionDomain::Client && IsReplicaMaterialization() &&
			(IsProtectedGuiReplicaHierarchy(*this) ||
				(newParent && (dynamic_cast<PlayerGui *>(newParent.get()) || FindPlayerGuiScope(*newParent)))))
			throw std::runtime_error("[Gui:Ownership] Replicated player GUI hierarchy is server-owned");
		if (dynamic_cast<PlayerGui *>(this) && !DestroyingState) {
			const auto Owner = std::dynamic_pointer_cast<Player>(newParent);
			if (!Owner || oldParent || Owner->GetPlayerGui() ||
				GetCurrentScriptSecurityContext().Domain != ScriptExecutionDomain::Core)
				throw std::runtime_error("[Gui:Ownership] PlayerGui requires a unique engine-owned Player parent");
		}
		auto oldDataModel = GetDataModel();
		auto newDataModel = newParent ? newParent->GetDataModel() : oldDataModel;
		if (oldDataModel && newParent && !newDataModel)
			throw std::invalid_argument("Cannot parent a DataModel-owned Instance beneath a detached Instance");
		if (oldDataModel && newParent && newDataModel != oldDataModel)
			throw std::invalid_argument(std::format(
				"Cannot parent {} '{}' to {} '{}': target belongs to a different DataModel",
				GetClassName(), Name, newParent->GetClassName(), newParent->GetName()
			));
		if (!DestroyingState && !IsTerrain) {
			if (oldDataModel) oldDataModel->EnsureAuthoritativeRevisionAvailable();
			if (newDataModel && newDataModel != oldDataModel) newDataModel->EnsureAuthoritativeRevisionAvailable();
		}

		std::shared_ptr<Instance> self = shared_from_this();
		if (newParent == self) throw std::invalid_argument("An Instance cannot be parented to itself");
		std::size_t ParentDepth = 0;
		for (auto ancestor = newParent; ancestor; ancestor = ancestor->ParentReference.lock()) {
			if (ancestor == self) throw std::invalid_argument("An Instance cannot be parented to its descendant");
			++ParentDepth;
		}
		std::vector<std::shared_ptr<Instance>> subtree;
		subtree.reserve(Children.size() + 1);
		std::vector<std::pair<std::shared_ptr<Instance>, std::size_t>> pending = {{self, 1}};
		std::size_t SubtreeDepth = 0;
		while (!pending.empty()) {
			auto [Node, Depth] = std::move(pending.back());
			pending.pop_back();
			SubtreeDepth = std::max(SubtreeDepth, Depth);
			subtree.push_back(Node);
			if (subtree.size() > MaximumPersistenceObjects)
				throw std::length_error("Cannot set Parent: Instance subtree object-count limit would be exceeded");
			if (Node->Children.size() > MaximumPersistenceObjects - subtree.size() - pending.size())
				throw std::length_error("Cannot set Parent: Instance subtree object-count limit would be exceeded");
			for (const auto &Child : Node->Children) pending.emplace_back(Child, Depth + 1);
		}
		if (!DestroyingState && newDataModel) if (const auto Protection=newDataModel->GetSpatialTransferProtection()) {
			const auto Destination=newParent?WorldRoot::GetEffectiveWorld(*newParent):nullptr;
			std::unordered_map<const Instance*,std::shared_ptr<WorldRoot>> Worlds;
			for (const auto &Node:subtree) {
				auto Next=Node==self?Destination:Worlds.at(Node->ParentReference.lock().get());
				if (!newParent || dynamic_cast<ViewportFrame*>(Node.get())) Next.reset();
				else if (auto Root=std::dynamic_pointer_cast<WorldRoot>(Node)) Next=std::move(Root);
				else if (const auto *Member=dynamic_cast<const SpatialDomainMember*>(Node.get()); Member && Member->HasAssignedRegion())
					Next=Member->GetAssignedRegion().value_or(nullptr);
				if (!Protection->AllowsReparent(*Node,Next.get()))
					throw std::invalid_argument("[Spatial:Protection] Reparenting would change a protected spatial participant");
				Worlds.emplace(Node.get(),std::move(Next));
			}
		}
		const auto oldScope = oldDataModel ? oldDataModel->GetObjectId() : ObjectId{};
		ValidateBlockGridReparent(*this,newParent,subtree);
		if (newParent && newDataModel && newDataModel->HasDefaultNetworkSpatialProfile())
			for (const auto &Node : subtree) DataModel::CheckDefaultNetworkSpatialParticipant(*Node, newDataModel->SupportsNetworkSpatialContent());
		bool FirstAdoption = !oldDataModel && newDataModel;
		if (newParent && newDataModel && ParentDepth + SubtreeDepth > MaximumProtocolJsonDepth)
			throw std::length_error("Cannot set Parent: hierarchy depth limit would be exceeded");
		if (FirstAdoption) {
			if (!newDataModel->CanAdoptInstances(subtree.size()))
				throw std::length_error("Cannot set Parent: DataModel object-count limit would be exceeded");
			std::unordered_set<const Instance *> SubtreeNodes;
			SubtreeNodes.reserve(subtree.size());
			for (const auto &Node : subtree) SubtreeNodes.insert(Node.get());
			std::set<std::string, std::less<>> NewTagNames;
			for (const auto &Node : subtree) {
				if (Node->GetDestroyed() || Node->IsDestroying())
					throw std::invalid_argument("Cannot adopt a destroyed Instance subtree");
				if (Node->GetDataModel())
					throw std::invalid_argument("Cannot adopt a subtree containing a DataModel-owned Instance");
				auto *Definition = InstanceClassRegistry::GetDefinition(Node.get());
				if (!Definition)
					throw std::invalid_argument("Cannot adopt an Instance with missing schema metadata");
				for (const auto &[PropertyName, Property] : Definition->AllProperties) {
					if (PropertyName == "Parent" || !Property->ReadObjectReference ||
						(Property->PersistencePolicy != InstanceProperty::Persistence::Saved &&
							Property->ReplicationPolicy != InstanceProperty::Replication::FutureReplicated)) continue;
					auto Referenced = Property->ReadObjectReference(Node.get());
					if (!Referenced) continue;
					if (Referenced->GetDestroyed() || Referenced->IsDestroying())
						throw std::invalid_argument("Cannot adopt a subtree containing a stale object reference");
					auto ReferencedDataModel = Referenced->GetDataModel();
					if ((ReferencedDataModel && ReferencedDataModel != newDataModel) ||
						(!ReferencedDataModel && !SubtreeNodes.contains(Referenced.get())))
						throw std::invalid_argument(std::format(
							"Cannot adopt {}: object-reference property {} targets an Instance outside the target DataModel",
							InstanceSchema::GetDiagnosticClassName(Node.get()), PropertyName
						));
				}
				if (Node->DetachedTags.size() > MaximumTagsPerInstance)
					throw std::length_error("Cannot adopt an Instance with excessive detached tag state");
				for (const auto &Tag : Node->DetachedTags) {
					ValidateTagName(Tag);
					if (newDataModel->Tags.Find(Tag) == InvalidTagId) NewTagNames.insert(Tag);
				}
				(void)Node->GetObjectId();
			}
			if (NewTagNames.size() > MaximumDistinctTagsPerDataModel - newDataModel->Tags.NameToId.size())
				throw std::length_error("Cannot adopt Instance subtree: DataModel distinct tag limit would be exceeded");
			std::vector<std::pair<ObjectId, std::vector<std::string>>> TagMemberships;
			TagMemberships.reserve(subtree.size());
			for (const auto &Node : subtree) if (!Node->DetachedTags.empty())
				TagMemberships.emplace_back(Node->GetObjectId(), Node->DetachedTags);
			newParent->Children.reserve(newParent->Children.size() + 1);
			newDataModel->AdoptInstances(subtree.size());
			for (const auto &Node : subtree) Node->OwningDataModel = newDataModel;
			try { newDataModel->Tags.AdoptDetached(newDataModel->GetObjectId(), TagMemberships); }
			catch (...) {
				for (const auto &Node : subtree) Node->OwningDataModel.reset();
				for (std::size_t Index = 0; Index < subtree.size(); ++Index) newDataModel->ReleaseInstance();
				throw;
			}
			for (const auto &Node : subtree) Node->DetachedTags.clear();
		}
		const auto newScope = newDataModel ? newDataModel->GetObjectId() : ObjectId{};
		const auto objectId = (oldScope.IsValid() || newScope.IsValid()) ? GetObjectId() : ObjectId{};
		if (!DestroyingState && oldScope != newScope) {
			if (oldDataModel) {
				for (const auto &node : subtree) oldDataModel->Tags.RemoveAll(oldScope, node->GetObjectId());
			}
		}

		// This whole subtree leaves the old ancestry and joins the new one, so
		// collect it once up front and reuse it for both sets of signals

		if (oldParent != nullptr) {
			auto &oldChildren = oldParent->Children;
			if (auto it = std::find(oldChildren.begin(), oldChildren.end(), self); it != oldChildren.end()) {
				oldChildren.erase(it);
			}
		}

		ParentReference = newParent;

		if (newParent != nullptr) {
			newParent->Children.push_back(self);
		}

		const auto newParentId = newParent ? std::optional(newParent->GetObjectId()) : std::nullopt;
		// This shell is recreated during Workspace bootstrap in each realm.
		if (!DestroyingState && !IsTerrain) {
			if (oldScope == newScope && newScope.IsValid()) {
				ChangeJournal::Get().Commit(newScope, objectId, ObjectReparentedChange{newParentId});
			} else {
				if (oldScope.IsValid()) ChangeJournal::Get().Commit(oldScope, objectId, ObjectDestroyedChange{});
				if (newScope.IsValid()) PublishReplicationSubtree(newScope);
			}
		}

		if (DeferredNotifications) *DeferredNotifications = std::move(subtree);
		else NotifyParentChanged(self, oldParent, newParent, subtree);
		if (!DestroyingState && !IsTerrain) {
			if (oldDataModel) oldDataModel->AdvanceAuthoritativeRevision();
			if (newDataModel && newDataModel != oldDataModel) newDataModel->AdvanceAuthoritativeRevision();
		}
	}

	void Instance::NotifyParentChanged(const std::shared_ptr<Instance> &SelfValue,
		const std::shared_ptr<Instance> &OldParent, const std::shared_ptr<Instance> &NewParent,
		const std::vector<std::shared_ptr<Instance>> &Subtree) {
		NotifyNativePropertyCommitted("Parent");
		if (OldParent) {
			OldParent->ChildRemoved->Fire(SelfValue);
			for (auto Ancestor = OldParent; Ancestor; Ancestor = Ancestor->ParentReference.lock())
				for (const auto &Node : Subtree) Ancestor->DescendantRemoved->Fire(Node);
		}
		if (NewParent) {
			NewParent->ChildAdded->Fire(SelfValue);
			for (auto Ancestor = NewParent; Ancestor; Ancestor = Ancestor->ParentReference.lock())
				for (const auto &Node : Subtree) Ancestor->DescendantAdded->Fire(Node);
		}
		FireAncestryChanged(SelfValue, NewParent);
	}

	void Instance::ClearAllChildren() {
		auto children = Children;
		if (GetCurrentScriptSecurityContext().Domain == ScriptExecutionDomain::Client &&
			std::ranges::any_of(children, [](const auto &Child) {
				return Child->IsReplicaMaterialization() && IsProtectedGuiReplicaHierarchy(*Child);
			}))
			throw std::runtime_error("[Gui:Ownership] Replicated player GUI hierarchy is server-owned");
		for (auto &child : children) {
			if (dynamic_cast<Terrain *>(child.get())) continue;
			child->Destroy();
		}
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
