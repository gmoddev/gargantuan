#pragma once

#include "gargantuan/network/ReplicaApplier.hpp"

namespace gargantuan::network::detail {
	// Only the decoder can supply the storage. Session policy may inspect the
	// result but cannot substitute a caller-built frame or edit its operations.
	class DecodedReplicationFrame final {
	  public:
		explicit DecodedReplicationFrame(std::span<const std::byte> Bytes) : Frame(DecodeReplicationFrame(Bytes)) {}
		[[nodiscard]] const SerializationResult<ReplicationFrame> &Result() const { return Frame; }
		[[nodiscard]] ReplicaApplyResult Apply(
			ReplicaApplier &Target, const ReplicaApplier::BeforePublish &Prepare = {}, bool DeferSignals = false
		) const;

	  private:
		const SerializationResult<ReplicationFrame> Frame;
	};
}
