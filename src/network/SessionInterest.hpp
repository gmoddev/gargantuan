#pragma once

#include "AcceptedMembership.hpp"
#include "gargantuan/network/RemoteManager.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "../runtime/RuntimeWorkDiagnostics.hpp"

#include <map>
#include <set>

namespace gargantuan::network::detail {
	// Both endpoints retire before entering in ObjectId order. Active
	// Characters remain eligible through speculative selection changes. The
	// caller checks current RootPart and accepted audience, including on idle.
	inline bool SynchronizeCharacters(
		std::set<ObjectId> &Active, const auto &Candidates, auto Eligible, auto Leave, auto Enter
	) {
		for (auto It = Active.begin(); It != Active.end();) {
			if (Eligible(*It)) {
				++It;
				continue;
			}
			if (!Leave(*It)) return false;
			It = Active.erase(It);
		}
		for (const auto Character : Candidates) {
			if (Active.contains(Character) || !Eligible(Character)) continue;
			if (!Enter(Character)) return false;
			Active.insert(Character);
		}
		return true;
	}

	// The coordinator owns structural knowledge. The manager owns all
	// registrations and publications. Keep only new work until graph service.
	class RemoteInterest {
	  public:
		// Structural frames may cross in flight with Ready. Remember only
		// publications that ended before the peer had a gameplay manager.
		bool RememberLeave(ObjectId Id) {
			if (!Id.IsValid() || (BeforeReady.size() >= MaximumSnapshotObjects && !BeforeReady.contains(Id))) return false;
			return RemoteManager::AdvancePublication(BeforeReady[Id]);
		}

		bool Attach(RemoteManager &Manager, ConnectionId Connection) {
			for (const auto &[Id, Last] : BeforeReady)
				if (!Manager.SeedPublication(Connection, Id, Last)) return false;
			BeforeReady.clear();
			return true;
		}

		bool Enter(RemoteManager &Manager, ConnectionId Connection, ObjectId Id) {
			if (!Manager.MarkMaterialized(Connection, Id)) return false;
			if (Manager.IsRegistered(Id)) Pending.insert(Id);
			return true;
		}

		bool Apply(RemoteManager &Manager, ConnectionId Connection, const AcceptedMembership &Changes, bool Ready) {
			runtime_detail::WorkScope Work(runtime_detail::WorkPhase::RemoteMaterialization);
			if (!Ready) {
				for (const auto Id : Changes.Leaving)
					if (Manager.IsRegistered(Id) && !RememberLeave(Id)) return false;
				return true;
			}
			for (const auto Id : Changes.Entering) {
				runtime_detail::CountWork(runtime_detail::WorkCounter::RemoteRegistryExamined);
				if (!Enter(Manager, Connection, Id)) return false;
			}
			for (const auto Id : Changes.Leaving) {
				runtime_detail::CountWork(runtime_detail::WorkCounter::RemoteRegistryExamined);
				if (!Manager.RetireAccepted(Connection, Id, Pending.erase(Id) != 0)) return false;
			}
			return true;
		}

		bool Synchronize(
			RemoteManager &Manager, ConnectionId Connection, const ReplicationCoordinator &Coordinator, bool Spatial
		) {
			if (Spatial) {
				// Grants can change without a structural transition. Collect first
				// so callbacks cannot invalidate traversal. Retire in ObjectId order.
				Pending.clear();
				std::set<ObjectId> Retiring;
				if (!Manager.VisitRegistrations(Connection, [&](ObjectId Id, bool Published) {
					runtime_detail::CountWork(runtime_detail::WorkCounter::GraphRemotes);
					const bool Allowed = Coordinator.CanDeliverSpatialContent(Connection, Id);
					if (Allowed && !Published) Pending.insert(Id);
					if (!Allowed && Published) Retiring.insert(Id);
				})) return false;
				for (const auto Id : Retiring)
					if (!Manager.RetireAccepted(Connection, Id)) return false;
			}
			for (const auto Id : Pending) {
				if (!Spatial) runtime_detail::CountWork(runtime_detail::WorkCounter::GraphRemotes);
				if (Manager.IsRegistered(Id) && !Manager.PublishRemote(Connection, Id, true)) return false;
			}
			Pending.clear();
			return true;
		}

	  private:
		std::map<ObjectId, RemotePublicationId> BeforeReady;
		std::set<ObjectId> Pending;
	};
}
