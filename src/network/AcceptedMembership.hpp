#pragma once

#include "gargantuan/network/ReplicationCoordinator.hpp"

#include <vector>

namespace gargantuan::network::detail {
	// One accepted structural frame. Includes implicit descendants of removals.
	struct AcceptedMembership {
		std::vector<ObjectId> Entering;
		std::vector<ObjectId> Leaving;

		[[nodiscard]] ReplicationScheduleResult Commit(
			ReplicationCoordinator &Coordinator, ConnectionId Connection, ReliableReplicationSequence Sequence
		) {
			Entering.clear();
			Leaving.clear();
			return Coordinator.CommitAccepted(Connection, Sequence, this);
		}
	};
}
