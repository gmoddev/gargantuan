#include "gargantuan/classes/Instance.hpp"
#include "InstanceHierarchy.hpp"
#include "InstanceSchema.hpp"
#include "InstanceSignals.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/datatypes/Signal.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/ObjectId.hpp"

#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

namespace gargantuan {
	namespace {
		bool IsNativeDataModelDefinition(const SchemaClassDefinition *definition) {
			static const auto DataModelId = SchemaId::FromNativeName("Engine", "DataModel");
			return definition && definition->Id == DataModelId;
		}
	}

	Instance::Instance() { RequireFrozenRuntimeSchema("Instance construction"); }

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
			if (scope.IsValid()) ChangeJournal::Get().Commit(scope, Id, InstanceSchema::EncodeCreation(definition));
		}
		return Id;
	}

	void Instance::Destroy() {
		AssertAuthoritativeMutation("Instance::Destroy");
		if (Destroyed || DestroyingState) return;
		auto *TerrainValue = InstanceHierarchy::ValidateDestruction(*this);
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
}
