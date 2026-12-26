#include "gargantuan/classes/Instance.hpp"
#include "InstanceHierarchy.hpp"
#include "InstanceSchema.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/datatypes/Signal.hpp"
#include "gargantuan/network/SpatialTransferProtection.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/ObjectId.hpp"
#include "gargantuan/runtime/ServicePolicy.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <typeindex>
#include <utility>
#include <variant>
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
		bool IsNativeDataModelDefinition(const SchemaClassDefinition *definition) {
			static const auto DataModelId = SchemaId::FromNativeName("Engine", "DataModel");
			return definition && definition->Id == DataModelId;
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
			if (scope.IsValid()) ChangeJournal::Get().Commit(scope, Id, InstanceSchema::EncodeCreation(definition));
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
		InstanceHierarchy::ValidateGuiDestruction(*this);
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
}
