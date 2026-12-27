#pragma once

#include "gargantuan/network/ReplicaApplier.hpp"
#include "../runtime/SnapshotValidation.hpp"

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
		[[nodiscard]] const Snapshot *PreflightCandidate(const Snapshot &Committed) const {
			if (Reuse) return nullptr;
			return Edits.empty() ? &Candidate : &Committed;
		}
		[[nodiscard]] std::span<const runtime_detail::ReplicaPropertyEdit> PropertyEdits() const { return Edits; }
		void Commit(Snapshot &Committed, std::vector<std::size_t> &Order) noexcept;

	  private:
		Snapshot Candidate;
		std::vector<runtime_detail::ReplicaPropertyEdit> Edits;
		bool Reuse = false;
		bool LayoutChanged = false;
	};
}
