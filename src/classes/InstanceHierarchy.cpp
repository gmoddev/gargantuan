#include "gargantuan/classes/Instance.hpp"
#include "InstanceHierarchy.hpp"
#include "InstanceSchema.hpp"
#include "gargantuan/InstanceProperty.hpp"
#include "gargantuan/blockgrid/Assembly.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Player.hpp"
#include "gargantuan/classes/PlayerGui.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/classes/ViewportFrame.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/gui/PlayerGuiScope.hpp"
#include "gargantuan/network/SpatialTransferProtection.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "gargantuan/runtime/ServicePolicy.hpp"
#include "gargantuan/runtime/SpatialDomainMember.hpp"
#include "gargantuan/runtime/TagIndex.hpp"
#include "gargantuan/services/Players.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace gargantuan {
	namespace {
		bool IsProtectedGuiReplicaHierarchy(const Instance &Object) {
			return dynamic_cast<const DataModel *>(&Object) || dynamic_cast<const Players *>(&Object) ||
				dynamic_cast<const Player *>(&Object) || dynamic_cast<const PlayerGui *>(&Object) ||
				FindPlayerGuiScope(Object);
		}
	}

	void InstanceHierarchy::ValidateGuiDestruction(const Instance &Object) {
		if (GetCurrentScriptSecurityContext().Domain == ScriptExecutionDomain::Client &&
			Object.IsReplicaMaterialization() && IsProtectedGuiReplicaHierarchy(Object))
			throw std::runtime_error("[Gui:Ownership] Replicated player GUI hierarchy is server-owned");
		if (dynamic_cast<const PlayerGui *>(&Object) &&
			GetCurrentScriptSecurityContext().Domain != ScriptExecutionDomain::Core) {
			const auto Owner = Object.ParentReference.lock();
			if (Owner && !Owner->IsDestroying())
				throw std::runtime_error("[Gui:Ownership] PlayerGui is owned by its Player lifecycle");
		}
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
