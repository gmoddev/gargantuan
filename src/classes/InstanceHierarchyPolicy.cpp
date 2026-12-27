#include "gargantuan/classes/Instance.hpp"
#include "InstanceHierarchy.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Player.hpp"
#include "gargantuan/classes/PlayerGui.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/classes/ViewportFrame.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/gui/PlayerGuiScope.hpp"
#include "gargantuan/network/SpatialTransferProtection.hpp"
#include "gargantuan/runtime/ServicePolicy.hpp"
#include "gargantuan/runtime/SpatialDomainMember.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "gargantuan/services/Players.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <algorithm>
#include <memory>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace gargantuan {
	namespace {
		bool IsProtectedGuiReplicaHierarchy(const Instance &Object) {
			return dynamic_cast<const DataModel *>(&Object) || dynamic_cast<const Players *>(&Object) ||
				dynamic_cast<const Player *>(&Object) || dynamic_cast<const PlayerGui *>(&Object) ||
				FindPlayerGuiScope(Object);
		}
	}

	void InstanceHierarchy::ValidateParentTarget(const Instance &Object, const std::shared_ptr<Instance> &NewParent) {
		if (GetCurrentScriptSecurityContext().Domain == ScriptExecutionDomain::Client &&
			(GetInstanceServicePolicy(Object) == SchemaServicePolicy::Replicated ||
				(NewParent && GetInstanceServicePolicy(*NewParent) == SchemaServicePolicy::Replicated)))
			throw std::runtime_error("[Storage:Authority] Replicated service state is server-authoritative");
		if (Object.IsDestroying() && NewParent) throw std::runtime_error("A destroying Instance cannot be reparented");
		if (NewParent) NewParent->AssertIsAlive();
	}

	void InstanceHierarchy::ValidateGuiReparent(const Instance &Object, const std::shared_ptr<Instance> &OldParent,
		const std::shared_ptr<Instance> &NewParent) {
		if (GetCurrentScriptSecurityContext().Domain == ScriptExecutionDomain::Client && Object.IsReplicaMaterialization() &&
			(IsProtectedGuiReplicaHierarchy(Object) ||
				(NewParent && (dynamic_cast<PlayerGui *>(NewParent.get()) || FindPlayerGuiScope(*NewParent)))))
			throw std::runtime_error("[Gui:Ownership] Replicated player GUI hierarchy is server-owned");
		if (dynamic_cast<const PlayerGui *>(&Object) && !Object.IsDestroying()) {
			const auto Owner = std::dynamic_pointer_cast<Player>(NewParent);
			if (!Owner || OldParent || Owner->GetPlayerGui() ||
				GetCurrentScriptSecurityContext().Domain != ScriptExecutionDomain::Core)
				throw std::runtime_error("[Gui:Ownership] PlayerGui requires a unique engine-owned Player parent");
		}
	}

	void InstanceHierarchy::ValidateSpatialReparent(const DataModel &Model, const Instance &Self,
		const std::shared_ptr<Instance> &NewParent, std::span<const std::shared_ptr<Instance>> Subtree) {
		const auto Protection = Model.GetSpatialTransferProtection();
		if (!Protection) return;
		const auto Destination = NewParent ? WorldRoot::GetEffectiveWorld(*NewParent) : nullptr;
		std::unordered_map<const Instance *, std::shared_ptr<WorldRoot>> Worlds;
		for (const auto &Node : Subtree) {
			auto Next = Node.get() == &Self ? Destination : Worlds.at(Node->ParentReference.lock().get());
			if (!NewParent || dynamic_cast<ViewportFrame *>(Node.get())) Next.reset();
			else if (auto Root = std::dynamic_pointer_cast<WorldRoot>(Node)) Next = std::move(Root);
			else if (const auto *Member = dynamic_cast<const SpatialDomainMember *>(Node.get()); Member && Member->HasAssignedRegion())
				Next = Member->GetAssignedRegion().value_or(nullptr);
			if (!Protection->AllowsReparent(*Node, Next.get()))
				throw std::invalid_argument("[Spatial:Protection] Reparenting would change a protected spatial participant");
			Worlds.emplace(Node.get(), std::move(Next));
		}
	}

	void InstanceHierarchy::ValidateClear(std::span<const std::shared_ptr<Instance>> Children) {
		if (GetCurrentScriptSecurityContext().Domain == ScriptExecutionDomain::Client &&
			std::ranges::any_of(Children, [](const auto &Child) {
				return Child->IsReplicaMaterialization() && IsProtectedGuiReplicaHierarchy(*Child);
			}))
			throw std::runtime_error("[Gui:Ownership] Replicated player GUI hierarchy is server-owned");
	}

	Terrain *InstanceHierarchy::ValidateDestruction(Instance &Object) {
		auto *TerrainValue = dynamic_cast<Terrain *>(&Object);
		if (TerrainValue) {
			const auto Owner = Object.ParentReference.lock();
			if (!Owner || !Owner->IsDestroying())
				throw std::runtime_error("[Terrain:Ownership] Terrain retires with its world");
		}
		if (const auto *WorkspaceValue = dynamic_cast<Workspace *>(&Object);
			WorkspaceValue && WorkspaceValue->GetTerrain() &&
			GetCurrentScriptSecurityContext().Domain != ScriptExecutionDomain::Core) {
			const auto Owner = Object.ParentReference.lock();
			if (!Owner || !Owner->IsDestroying())
				throw std::runtime_error("[Terrain:Ownership] The terrain Workspace is engine-owned");
		}
		if (GetCurrentScriptSecurityContext().Domain == ScriptExecutionDomain::Client &&
			Object.IsReplicaMaterialization() && IsProtectedGuiReplicaHierarchy(Object))
			throw std::runtime_error("[Gui:Ownership] Replicated player GUI hierarchy is server-owned");
		if (dynamic_cast<const PlayerGui *>(&Object) &&
			GetCurrentScriptSecurityContext().Domain != ScriptExecutionDomain::Core) {
			const auto Owner = Object.ParentReference.lock();
			if (Owner && !Owner->IsDestroying())
				throw std::runtime_error("[Gui:Ownership] PlayerGui is owned by its Player lifecycle");
		}
		if (GetCurrentScriptSecurityContext().Domain == ScriptExecutionDomain::Client &&
			GetInstanceServicePolicy(Object) == SchemaServicePolicy::Replicated)
			throw std::runtime_error("[Storage:Authority] Replicated service state is server-authoritative");
		if (!TerrainValue) {
			if (auto Model = Object.GetDataModel()) Model->EnsureAuthoritativeRevisionAvailable();
		}
		if (const auto Realm = Object.GetDataModel()) {
			if (const auto Protection = Realm->GetSpatialTransferProtection()) Protection->CheckDestruction(Object);
		}
		return TerrainValue;
	}
}
