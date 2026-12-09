#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gargantuan::population {

	inline constexpr std::uint8_t ActivityKindCount = 8;

	struct IndividualId {
		std::uint64_t World = 0;
		std::uint64_t Value = 0;
		bool operator==(const IndividualId &) const = default;
	};

	struct PopulationHandle {
		std::uint64_t Scope = 0;
		std::uint32_t Slot = 0;
		std::uint32_t Generation = 0;
		bool operator==(const PopulationHandle &) const = default;
	};

	struct LogicalPosition {
		double X = 0;
		double Y = 0;
		double Z = 0;
		bool operator==(const LogicalPosition &) const = default;
	};

	struct CharacterAssociation {
		std::uint32_t Slot = 0;
		std::uint32_t Generation = 0;
		bool operator==(const CharacterAssociation &) const = default;
	};

	enum class Fidelity : std::uint8_t { Full, Reduced, Abstract, Dormant };
	enum class Status : std::uint8_t {
		Ok, InvalidArgument, Capacity, StaleHandle, RevisionConflict, DuplicateIdentity,
		NotFound, ActivityExists, QueueFull, StaleDelivery, Paused, Stopped,
		RevisionExhausted, CursorStale,
	};
	[[nodiscard]] const char *StatusName(Status Value) noexcept;

	struct RecordValue {
		std::uint64_t Template = 0;
		std::uint64_t Group = 0;
		std::uint32_t Partition = 0;
		std::uint32_t SchemaVersion = 1;
		LogicalPosition Position;
		Fidelity SimulationFidelity = Fidelity::Dormant;
		CharacterAssociation Character;
		bool operator==(const RecordValue &) const = default;
	};

	struct IndividualRecord {
		PopulationHandle Handle;
		IndividualId Individual;
		std::uint64_t Revision = 1;
		std::uint64_t OwnershipEpoch = 1;
		RecordValue Value;
	};

	struct Configuration {
		std::uint32_t MaximumRecords = 100'000;
		std::uint32_t MaximumPartitions = 64;
		std::uint32_t MaximumActivities = 100'000;
		std::uint32_t MaximumDeliveries = 256;
		std::uint32_t MaximumQueryResults = 256;
		std::uint32_t MaximumQueryScans = 4'096;
		std::uint32_t MaximumGameDataBytes = 4'096;
		std::uint64_t MaximumTotalGameDataBytes = 16 * 1024 * 1024;
		double MaximumAdvanceSeconds = 86'400;
	};

	struct MutationResult {
		Status Code = Status::Ok;
		PopulationHandle Handle;
		std::uint64_t Revision = 0;
	};

	struct ActivitySpec {
		std::uint8_t Kind = 0;
		double DueTime = 0;
		std::uint64_t Payload = 0;
		bool Replaceable = false;
		bool Urgent = false;
	};

	struct ActivityResult {
		Status Code = Status::Ok;
		std::uint64_t ActivityId = 0;
	};

	struct ActivityView {
		std::uint64_t ActivityId = 0;
		ActivitySpec Activity;
		bool Claimed = false;
	};

	struct ActivityDelivery {
		PopulationHandle Handle;
		IndividualId Individual;
		std::uint64_t ActivityId = 0;
		std::uint64_t Attempt = 0;
		std::uint64_t OwnershipEpoch = 0;
		std::uint64_t RecordRevision = 0;
		std::uint32_t Partition = 0;
		ActivitySpec Activity;
		double ServiceTime = 0;
	};

	enum class Disposition : std::uint8_t { Complete, Retry, Cancel };

	struct ServiceBudget {
		std::uint32_t MaximumEvents = 64;
		std::uint32_t MaximumSelectionVisits = 4'096;
		std::uint64_t MaximumNanoseconds = 1'000'000;
	};

	struct ServiceResult {
		Status Code = Status::Ok;
		std::vector<ActivityDelivery> Events;
		std::uint32_t SelectionVisits = 0;
		bool Deferred = false;
	};

	struct QueryFilter {
		std::optional<std::uint32_t> Partition;
		std::optional<std::uint64_t> Group;
		std::optional<Fidelity> SimulationFidelity;
		std::optional<bool> HasCharacter;
		bool operator==(const QueryFilter &) const = default;
	};

	struct QueryCursor {
		std::uint64_t Scope = 0;
		std::uint64_t CatalogRevision = 0;
		std::uint32_t NextSlot = 0;
		std::optional<QueryFilter> CapturedFilter;
	};

	struct QueryResult {
		Status Code = Status::Ok;
		std::vector<IndividualRecord> Records;
		QueryCursor Next;
		std::uint32_t Scanned = 0;
		bool Complete = false;
	};

	struct Diagnostics {
		std::uint64_t LiveRecords = 0;
		std::uint64_t PendingActivities = 0;
		std::uint64_t ClaimedActivities = 0;
		std::uint64_t CompletedActivities = 0;
		std::uint64_t CancelledActivities = 0;
		std::uint64_t ReplacedActivities = 0;
		std::uint64_t RejectedOperations = 0;
		std::uint64_t StaleCompletions = 0;
		std::uint64_t SelectionVisits = 0;
		std::uint64_t IdentityProbeVisits = 0;
		std::uint64_t IdentityRelocations = 0;
		std::uint64_t GameDataBytes = 0;
		std::uint64_t OwnedCapacityBytes = 0;
		double SimulationTime = 0;
		double MaximumLateness = 0;
		bool Paused = false;
		bool Stopped = false;
	};

	// Main-owned compact mechanism. It owns no Instance, worker, VM or game policy.
	class PopulationRuntime final {
	  public:
		// The trusted owning runtime must allocate a unique nonzero Scope per owner lifetime.
		explicit PopulationRuntime(Configuration Limits, std::uint64_t Scope);
		~PopulationRuntime();
		PopulationRuntime(const PopulationRuntime &) = delete;
		PopulationRuntime &operator=(const PopulationRuntime &) = delete;

		[[nodiscard]] MutationResult Create(IndividualId Individual, const RecordValue &Value = {});
		[[nodiscard]] std::optional<IndividualRecord> Get(PopulationHandle Handle) const;
		[[nodiscard]] std::optional<IndividualRecord> Find(IndividualId Individual) const;
		[[nodiscard]] MutationResult Update(PopulationHandle Handle, std::uint64_t ExpectedRevision, const RecordValue &Value);
		[[nodiscard]] MutationResult Remove(PopulationHandle Handle, std::uint64_t ExpectedRevision);
		[[nodiscard]] MutationResult Transfer(PopulationHandle Handle, std::uint64_t ExpectedRevision, std::uint32_t Partition);
		[[nodiscard]] MutationResult SetGameData(PopulationHandle Handle, std::uint64_t ExpectedRevision, std::string_view Bytes);
		[[nodiscard]] std::optional<std::string> GetGameData(PopulationHandle Handle) const;

		[[nodiscard]] ActivityResult Schedule(PopulationHandle Handle, std::uint64_t ExpectedRevision, const ActivitySpec &Activity);
		[[nodiscard]] std::vector<ActivityView> GetActivities(PopulationHandle Handle) const;
		// Zero targets the current activity by intentional native policy; public delayed commands use its exact ID.
		[[nodiscard]] Status Cancel(PopulationHandle Handle, std::uint8_t Kind, std::uint64_t ExpectedActivityId = 0);
		[[nodiscard]] Status Advance(double DeltaSeconds, bool Paused = false);
		[[nodiscard]] ServiceResult Acquire(const ServiceBudget &Budget = {});
		[[nodiscard]] Status Complete(const ActivityDelivery &Delivery, Disposition Outcome, double RetryDueTime = 0);

		[[nodiscard]] QueryResult Query(const QueryFilter &Filter = {}, QueryCursor Cursor = {}, std::uint32_t Limit = 256,
			std::uint32_t MaximumScans = 4'096) const;
		[[nodiscard]] Diagnostics GetDiagnostics() const;
		[[nodiscard]] const Configuration &GetConfiguration() const;
		void Shutdown();
		// Shutdown immediately invalidates access. Retire releases at most this many records.
		[[nodiscard]] std::uint32_t Retire(std::uint32_t MaximumRecords);

	  private:
		struct Implementation;
		std::unique_ptr<Implementation> State;
	};
}
