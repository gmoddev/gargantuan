#include "gargantuan/classes/Instance.hpp"
#include "InstanceHierarchy.hpp"
#include "InstanceSchema.hpp"
#include "InstanceSignals.hpp"
#include "gargantuan/InstanceProperty.hpp"
#include "gargantuan/blockgrid/Assembly.hpp"
#include "gargantuan/classes/Character.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "gargantuan/runtime/TagIndex.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace gargantuan {
	namespace {
		std::size_t GetParentDepth(const std::shared_ptr<Instance> &Self, const std::shared_ptr<Instance> &NewParent) {
			if (NewParent == Self) throw std::invalid_argument("An Instance cannot be parented to itself");
			std::size_t ParentDepth = 0;
			for (auto Ancestor = NewParent; Ancestor; Ancestor = Ancestor->ParentReference.lock()) {
				if (Ancestor == Self) throw std::invalid_argument("An Instance cannot be parented to its descendant");
				++ParentDepth;
			}
			return ParentDepth;
		}

		// Reparent notifications consume this exact last-child-first order.
		// Publication and ancestry callbacks have their own traversal contracts.
		struct ReparentSubtree {
			std::vector<std::shared_ptr<Instance>> Nodes;
			std::size_t Depth;
		};

		ReparentSubtree CollectSubtree(const std::shared_ptr<Instance> &Self) {
			const auto ChildCount = Self->Children.size();
			if (ChildCount >= MaximumPersistenceObjects)
				throw std::length_error("Cannot set Parent: Instance subtree object-count limit would be exceeded");

			std::vector<std::shared_ptr<Instance>> Subtree;
			Subtree.reserve(ChildCount + 1);
			if (!ChildCount) {
				Subtree.emplace_back(Self);
				return {std::move(Subtree), 1};
			}

			std::vector<std::pair<std::shared_ptr<Instance>, std::size_t>> Pending;
			Pending.reserve(ChildCount);
			Pending.emplace_back(Self, 1);
			std::size_t SubtreeDepth = 0;
			while (!Pending.empty()) {
				auto [Next, Depth] = std::move(Pending.back());
				Pending.pop_back();
				SubtreeDepth = std::max(SubtreeDepth, Depth);
				const auto &Node = Subtree.emplace_back(std::move(Next));
				// Captured and pending nodes share one budget. Check before enqueueing.
				if (Node->Children.size() > MaximumPersistenceObjects - Subtree.size() - Pending.size())
					throw std::length_error("Cannot set Parent: Instance subtree object-count limit would be exceeded");
				for (const auto &Child : Node->Children) Pending.emplace_back(Child, Depth + 1);
			}
			return {std::move(Subtree), SubtreeDepth};
		}

		void ValidateAdoptionNode(const std::shared_ptr<Instance> &Node, const std::shared_ptr<DataModel> &NewDataModel,
			const std::unordered_set<const Instance *> &SubtreeNodes) {
			if (Node->GetDestroyed() || Node->IsDestroying())
				throw std::invalid_argument("Cannot adopt a destroyed Instance subtree");
			if (Node->GetDataModel())
				throw std::invalid_argument("Cannot adopt a subtree containing a DataModel-owned Instance");
			if (const auto *Actor = dynamic_cast<const Character *>(Node.get());
				Actor && !Actor->CanAdoptCoordinates(NewDataModel->GetWorldOrigin()))
				throw std::invalid_argument("[World:Adoption] Character does not belong to the destination coordinate frame");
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
				if ((ReferencedDataModel && ReferencedDataModel != NewDataModel) ||
					(!ReferencedDataModel && !SubtreeNodes.contains(Referenced.get())))
					throw std::invalid_argument(std::format(
						"Cannot adopt {}: object-reference property {} targets an Instance outside the target DataModel",
						InstanceSchema::GetDiagnosticClassName(Node.get()), PropertyName
					));
			}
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

	void Instance::FireAncestryChanged(std::shared_ptr<Instance> Moved, std::shared_ptr<Instance> NewParent) {
		if (Moved->ParentReference.lock() != NewParent) return;
		const auto ExpectedParent = ParentReference.lock();
		const auto Descendants = Children;
		// A callback can move either the original root or this receiver.
		const auto StillCurrent = [&] {
			return Moved->ParentReference.lock() == NewParent && ParentReference.lock() == ExpectedParent;
		};
		AncestryChanged->Fire({Moved, NewParent});
		if (!StillCurrent()) return;
		if (auto Signal = InstanceSignals::FindPropertySignal(*this, "Parent")) {
			Signal->Fire({});
			if (!StillCurrent()) return;
		}
		for (const auto &Descendant : Descendants) {
			if (!StillCurrent()) break;
			if (!Descendant->GetDestroyed() && Descendant->ParentReference.lock().get() == this)
				Descendant->FireAncestryChanged(Moved, NewParent);
		}
	}

	void Instance::SetParent(std::optional<std::shared_ptr<Instance>> value) {
		SetParentInternal(std::move(value), nullptr);
	}

	void Instance::SetParentInternal(std::optional<std::shared_ptr<Instance>> Value,
		std::vector<std::shared_ptr<Instance>> *DeferredNotifications) {
		AssertAuthoritativeMutation("Instance::SetParent");
		if (!DestroyingState) AssertIsAlive();

		std::shared_ptr<Instance> NewParent = Value.has_value() ? Value.value() : nullptr;
		InstanceHierarchy::ValidateParentTarget(*this, NewParent);
		auto OldParent = ParentReference.lock();
		if (OldParent == NewParent) return;
		const bool IsTerrain = dynamic_cast<Terrain *>(this) != nullptr;
		if (NewParent && dynamic_cast<Terrain *>(NewParent.get()))
			throw std::runtime_error("[Terrain:Ownership] Terrain cannot contain Instances");
		if (!DestroyingState) {
			if (IsTerrain) {
				const auto *Owner = dynamic_cast<WorldRoot *>(NewParent.get());
				if (OldParent || !Owner || Owner->TerrainChild.lock().get() != this)
					throw std::runtime_error("[Terrain:Ownership] Terrain requires its engine-owned world parent");
			}
			if (const auto *WorkspaceValue = dynamic_cast<Workspace *>(this);
				WorkspaceValue && WorkspaceValue->GetTerrain())
				throw std::runtime_error("[Terrain:Ownership] The terrain Workspace cannot be reparented");
		}
		InstanceHierarchy::ValidateGuiReparent(*this, OldParent, NewParent);
		auto OldDataModel = GetDataModel();
		auto NewDataModel = NewParent ? NewParent->GetDataModel() : OldDataModel;
		if (OldDataModel && NewParent && !NewDataModel)
			throw std::invalid_argument("Cannot parent a DataModel-owned Instance beneath a detached Instance");
		if (OldDataModel && NewParent && NewDataModel != OldDataModel)
			throw std::invalid_argument(std::format(
				"Cannot parent {} '{}' to {} '{}': target belongs to a different DataModel",
				GetClassName(), Name, NewParent->GetClassName(), NewParent->GetName()
			));
		if (!DestroyingState && !IsTerrain) {
			if (OldDataModel) OldDataModel->EnsureAuthoritativeRevisionAvailable();
			if (NewDataModel && NewDataModel != OldDataModel) NewDataModel->EnsureAuthoritativeRevisionAvailable();
		}

		std::shared_ptr<Instance> SelfValue = shared_from_this();
		const auto ParentDepth = GetParentDepth(SelfValue, NewParent);
		auto [Subtree, SubtreeDepth] = CollectSubtree(SelfValue);
		if (!DestroyingState && NewDataModel)
			InstanceHierarchy::ValidateSpatialReparent(*NewDataModel, *this, NewParent, Subtree);
		const auto OldScope = OldDataModel ? OldDataModel->GetObjectId() : ObjectId{};
		ValidateBlockGridReparent(*this, NewParent, Subtree);
		if (NewParent && NewDataModel && NewDataModel->HasDefaultNetworkSpatialProfile())
			for (const auto &Node : Subtree)
				DataModel::CheckDefaultNetworkSpatialParticipant(*Node, NewDataModel->SupportsNetworkSpatialContent());
		const bool FirstAdoption = !OldDataModel && NewDataModel;
		if (NewParent && NewDataModel && ParentDepth + SubtreeDepth > MaximumProtocolJsonDepth)
			throw std::length_error("Cannot set Parent: hierarchy depth limit would be exceeded");
		if (FirstAdoption) {
			if (!NewDataModel->CanAdoptInstances(Subtree.size()))
				throw std::length_error("Cannot set Parent: DataModel object-count limit would be exceeded");
			std::unordered_set<const Instance *> SubtreeNodes;
			SubtreeNodes.reserve(Subtree.size());
			for (const auto &Node : Subtree) SubtreeNodes.insert(Node.get());
			std::set<std::string, std::less<>> NewTagNames;
			for (const auto &Node : Subtree) {
				ValidateAdoptionNode(Node, NewDataModel, SubtreeNodes);
				if (Node->DetachedTags.size() > MaximumTagsPerInstance)
					throw std::length_error("Cannot adopt an Instance with excessive detached tag state");
				for (const auto &Tag : Node->DetachedTags) {
					ValidateTagName(Tag);
					if (NewDataModel->Tags.Find(Tag) == InvalidTagId) NewTagNames.insert(Tag);
				}
				(void)Node->GetObjectId();
			}
			if (NewTagNames.size() > MaximumDistinctTagsPerDataModel - NewDataModel->Tags.NameToId.size())
				throw std::length_error("Cannot adopt Instance subtree: DataModel distinct tag limit would be exceeded");
			std::vector<std::pair<ObjectId, std::vector<std::string>>> TagMemberships;
			TagMemberships.reserve(Subtree.size());
			for (const auto &Node : Subtree) if (!Node->DetachedTags.empty())
				TagMemberships.emplace_back(Node->GetObjectId(), Node->DetachedTags);
			// Allocate before changing ownership so appending the edge cannot fail
			// after adoption. Leave room for later siblings on a wide parent.
			auto &Siblings = NewParent->Children;
			if (Siblings.size() == Siblings.capacity()) {
				const auto Growth = std::max<std::size_t>(1, Siblings.size() / 2);
				Siblings.reserve(std::min(MaximumPersistenceObjects, Siblings.size() + Growth));
			}
			NewDataModel->AdoptInstances(Subtree.size());
			for (const auto &Node : Subtree) Node->OwningDataModel = NewDataModel;
			try { NewDataModel->Tags.AdoptDetached(NewDataModel->GetObjectId(), TagMemberships); }
			catch (...) {
				for (const auto &Node : Subtree) Node->OwningDataModel.reset();
				for (std::size_t Index = 0; Index < Subtree.size(); ++Index) NewDataModel->ReleaseInstance();
				throw;
			}
			for (const auto &Node : Subtree) Node->DetachedTags.clear();
		}
		const auto NewScope = NewDataModel ? NewDataModel->GetObjectId() : ObjectId{};
		const auto MovedId = (OldScope.IsValid() || NewScope.IsValid()) ? GetObjectId() : ObjectId{};
		if (!DestroyingState && OldScope != NewScope) {
			if (OldDataModel) {
				for (const auto &Node : Subtree) OldDataModel->Tags.RemoveAll(OldScope, Node->GetObjectId());
			}
		}

		if (OldParent != nullptr) {
			auto &OldChildren = OldParent->Children;
			if (auto It = std::find(OldChildren.begin(), OldChildren.end(), SelfValue); It != OldChildren.end()) {
				OldChildren.erase(It);
			}
		}

		ParentReference = NewParent;

		if (NewParent != nullptr) {
			NewParent->Children.push_back(SelfValue);
		}

		const auto NewParentId = NewParent ? std::optional(NewParent->GetObjectId()) : std::nullopt;
		// Terrain shells are recreated during Workspace bootstrap in each realm.
		if (!DestroyingState && !IsTerrain) {
			if (OldScope == NewScope && NewScope.IsValid()) {
				ChangeJournal::Get().Commit(NewScope, MovedId, ObjectReparentedChange{NewParentId});
			} else {
				if (OldScope.IsValid()) ChangeJournal::Get().Commit(OldScope, MovedId, ObjectDestroyedChange{});
				if (NewScope.IsValid()) PublishReplicationSubtree(NewScope);
			}
		}

		// Both paths consume the same snapshot. A deferred caller owns delivery.
		if (DeferredNotifications) *DeferredNotifications = std::move(Subtree);
		else NotifyParentChanged(SelfValue, OldParent, NewParent, Subtree);
		if (!DestroyingState && !IsTerrain) {
			if (OldDataModel) OldDataModel->AdvanceAuthoritativeRevision();
			if (NewDataModel && NewDataModel != OldDataModel) NewDataModel->AdvanceAuthoritativeRevision();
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
		InstanceHierarchy::ValidateClear(children);
		for (auto &child : children) {
			if (dynamic_cast<Terrain *>(child.get())) continue;
			child->Destroy();
		}
	}
}
