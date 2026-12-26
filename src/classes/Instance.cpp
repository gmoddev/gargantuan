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
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/ObjectId.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"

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

	void Instance::SetDetachedTagsForAdoption(std::vector<std::string> Tags) {
		if (GetDataModel()) throw std::invalid_argument("Detached tags can only be assigned before DataModel adoption");
		if (Tags.size() > MaximumTagsPerInstance) throw std::length_error("Detached tag state exceeds its count limit");
		std::sort(Tags.begin(), Tags.end());
		if (std::adjacent_find(Tags.begin(), Tags.end()) != Tags.end())
			throw std::invalid_argument("Detached tag state contains a duplicate tag");
		for (const auto &Tag : Tags) ValidateTagName(Tag);
		DetachedTags = std::move(Tags);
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
}
