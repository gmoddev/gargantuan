#pragma once

#include "gargantuan/network/ReplicationProtocol.hpp"
#include "gargantuan/runtime/WorldCoordinates.hpp"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace gargantuan {
	class Instance;
}

namespace gargantuan::network {
	namespace detail {
		class GameSessionTestAccess;
		class DecodedReplicationFrame;
		class ReplicaTransaction;
	}
	enum class ReplicaApplyStatus : std::uint8_t {
		Applied,
		MalformedFrame,
		SchemaMismatch,
		StaleEpoch,
		StaleSequence,
		OutOfOrderSequence,
		SemanticRejection,
		// The receiver and sequence advanced before a local native observer threw.
		CommittedObserverFailure,
	};

	struct ReplicaApplyResult {
		ReplicaApplyStatus Status = ReplicaApplyStatus::SemanticRejection;
		std::size_t AppliedOperations = 0;
		std::string Message;
		[[nodiscard]] bool Succeeded() const {
			return Status == ReplicaApplyStatus::Applied;
		}
	};

	struct ReplicaMetrics {
		std::uint64_t FramesApplied = 0;
		std::uint64_t OperationsApplied = 0;
		std::uint64_t RejectedStaleOperations = 0;
		std::uint64_t RejectedInvalidReferences = 0;
		std::uint64_t CandidateCopyNanoseconds = 0;
		std::uint64_t SemanticValidationNanoseconds = 0;
		std::uint64_t ValidationLoadNanoseconds = 0;
		std::uint64_t LiveApplyNanoseconds = 0;
		SnapshotLoadProfile ValidationLoad;
	};

	class ReplicaApplier {
	  public:
		ReplicaApplier() = default;
		explicit ReplicaApplier(std::optional<WorldOrigin> Reference) : Origin(Reference) {}
		using BeforePublish = std::function<void(ObjectId, const std::shared_ptr<Instance> &)>;
		[[nodiscard]] ReplicaApplyResult ApplyBytes(std::span<const std::byte> Bytes);
		[[nodiscard]] ReplicaApplyResult ApplyFrame(const ReplicationFrame &Frame, const BeforePublish &Prepare = {});
		[[nodiscard]] ReplicaApplyResult ApplyFrameWithDeferredSignals(const ReplicationFrame &Frame, const BeforePublish &Prepare);
		void Reset();

		[[nodiscard]] std::shared_ptr<Instance> GetReplicaRoot() const {
			return Receiver.Root;
		}
		[[nodiscard]] std::shared_ptr<Instance> Resolve(ObjectId SourceObject) const;
		[[nodiscard]] std::optional<ObjectId> GetSourceObject(const Instance &Object) const;
		[[nodiscard]] ReplicationEpoch GetEpoch() const {
			return Epoch;
		}
		[[nodiscard]] ReliableReplicationSequence GetNextSequence() const {
			return NextSequence;
		}
		[[nodiscard]] const ReplicaMetrics &GetMetrics() const {
			return Metrics;
		}

	  private:
		friend class detail::GameSessionTestAccess;
		friend class detail::DecodedReplicationFrame;
		[[nodiscard]] SnapshotLoadResult Preflight(const detail::ReplicaTransaction &Transaction);
		[[nodiscard]] ReplicaApplyResult DispatchAfterCommit(auto Apply);
		[[nodiscard]] ReplicaApplyResult ApplyValidatedFrame(const ReplicationFrame &Frame, const BeforePublish &Prepare);
		void CommitIncremental(const ReplicationFrame &Frame, const BeforePublish &Prepare);

		// Negotiated before any structural bytes may reach this receiver.
		std::optional<WorldOrigin> Origin;
		Snapshot SemanticState;
		// Generation of the last complete materialization of this semantic
		// graph. Never infer validation from the mutable client receiver.
		std::uint64_t ValidatedGeneration = 0;
		// Sorted offsets into SemanticState only. Invalidated on layout change and Reset.
		std::vector<std::size_t> SemanticOrder;
		SnapshotLoadResult Receiver;
		// Local identity only while synchronous incremental observers can reenter.
		ObjectId ApplyingRoot;
		ReplicationEpoch Epoch;
		ReliableReplicationSequence NextSequence;
		ReplicaMetrics Metrics;
	};
}
