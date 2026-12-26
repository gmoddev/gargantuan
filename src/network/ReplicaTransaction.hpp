#pragma once

#include "gargantuan/network/ReplicaApplier.hpp"

namespace gargantuan::network::detail {
	// Private until live commit succeeds. No Instance, peer or transport ownership.
	class ReplicaTransaction {
	  public:
		void Prepare(
			const ReplicationFrame &Frame,
			const Snapshot &Committed,
			std::vector<std::size_t> &Order,
			ReplicaMetrics &Metrics
		);
		[[nodiscard]] const Snapshot *PreflightCandidate() const { return Reuse ? nullptr : &Candidate; }
		void Commit(Snapshot &Committed, std::vector<std::size_t> &Order) noexcept;

	  private:
		Snapshot Candidate;
		bool Reuse = false;
		bool LayoutChanged = false;
	};
}
