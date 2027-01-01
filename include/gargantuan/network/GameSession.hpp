#pragma once
#include "gargantuan/blockgrid/AssetAudience.hpp"

#include "gargantuan/network/GameAdmission.hpp"
#include "gargantuan/network/Limits.hpp"
#include "gargantuan/network/GameplayInput.hpp"
#include "gargantuan/network/Outcome.hpp"
#include "gargantuan/network/ReplicaApplier.hpp"
#include "gargantuan/network/ReplicationCoordinator.hpp"
#include "gargantuan/network/ReplicationRelevance.hpp"
#include "gargantuan/network/ReliableServiceProfile.hpp"
#include "gargantuan/network/RemoteManager.hpp"
#include "gargantuan/network/Transport.hpp"
#include "gargantuan/network/SpatialTransfer.hpp"
#include "gargantuan/runtime/ObjectId.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace gargantuan {
	class DataModel;
	class Engine;
	class LuaSourceContainer;
	class Player;
}

namespace gargantuan::network {
	struct TerrainSessionData;
	namespace detail {
		class GameSessionTestAccess;
	}

	inline constexpr std::uint64_t DefaultGameSessionHandshakeTimeoutTicks = 600;
	inline constexpr std::size_t MaximumGameSessionPeers = 512;

	enum class GameSessionRole : std::uint8_t { Server, Client };
	enum class GameSessionAdmissionMode : std::uint8_t { DevelopmentLocal, Authenticated };
	enum class GameSessionStatus : std::uint8_t {
		Created,
		Starting,
		Listening,
		Connecting,
		Accepted,
		Ready,
		Closing,
		Closed,
		Failed,
	};

	struct GameSessionConfiguration {
		GameSessionRole Role = GameSessionRole::Client;
		TransportEndpoint Endpoint;
		NetworkLimits Limits;
		std::uint64_t HandshakeTimeoutTicks = DefaultGameSessionHandshakeTimeoutTicks;
		std::uint64_t ClientNonce = 0;
		ReplicationRelevanceConfiguration Relevance;
		StructuralReplicationConfiguration StructuralReplication;
		bool AllowInsecureDevelopmentNetwork = false;
		GameSessionAdmissionMode AdmissionMode = GameSessionAdmissionMode::DevelopmentLocal;
		// Startup-only trusted server dependency. Never sourced from a client frame.
		std::shared_ptr<IGameAdmissionProvider> AdmissionProvider;
		// The client presents an opaque v2 proof; Engine never interprets it.
		std::optional<std::array<std::byte, GameAdmissionProofBytes>> AdmissionProof;
		// Remote authenticated admission requires actual native transport identity.
		bool RequireServerIdentity = false;
		std::optional<TransportServerPublicKey> ExpectedServerPublicKey;
		// Trusted startup-only server input; absent means legacy/unqualified.
		std::optional<ReliableServiceProfile> ReliableService;
		// Trusted startup-only client declaration of the canonical ordinary source
		// class. It neither configures server funding nor changes the wire protocol.
		bool DeclareNormalOrdinaryService = false;
		// Native client host callback backed by trusted package code. GRPL only
		// supplies a clone's source identity and regular structural properties.
		std::function<bool(const std::shared_ptr<LuaSourceContainer> &)> HydratePlayerGuiCode;
		std::shared_ptr<const TerrainSessionData> TerrainBootstrap;
		// Trusted package admission binds both peers before replication starts.
		std::string RuntimeDistributionIdentity;
		std::function<void(ObjectId, const std::shared_ptr<LuaSourceContainer> &, bool)> HydratePackagedCode;
		// Trusted native startup policy. Only the server chooses the initial coordinate domain.
		bool SpatialContent{};
		std::function<ObjectId(const Player &)> ResolveInitialSpatialAudience;
		std::shared_ptr<const blockgrid::SharedAssetPins> SharedGridAssets;
		// A local host must opt in independently on both ends before bootstrap.
		std::optional<WorldOrigin> Origin;

		[[nodiscard]] bool IsValid() const;
		[[nodiscard]] static NetworkLimits DefaultLimits();
	};

	// Read-only connection evidence for a bounded host qualification run. The
	// nonce is client-supplied identity, not authentication or Player authority.
	struct GameSessionPeerIdentity {
		ConnectionId Connection;
		std::uint64_t Nonce = 0;
		std::uint64_t SessionEpoch = 0;
		std::uint32_t PlayerId = 0;
		bool Ready = false;
	};

	struct GameSessionMetrics {
		GameplayInputMetrics PossessionInput;
		std::uint64_t PossessionMotionAccepted = 0;
		std::uint64_t PossessionMotionNanoseconds = 0;
		std::uint64_t PossessionPoseSnapshotsAccepted = 0;
		std::uint64_t PossessionPoseBytesAccepted = 0;
		std::uint64_t ClientPossessionPoseSnapshotsApplied = 0;
		ReliableByteAdmissionMetrics ReliableAdmission;
		std::uint64_t ReliableAdmissionPeerStates = 0;
		std::uint64_t ReliableAdmissionLogicalBytes = 0;
		// Read-only aggregate queue observations. A missing native value is
		// explicit so qualification cannot mistake unavailable feedback for zero.
		std::uint64_t SchedulerQueuedReliableBytes = 0;
		std::uint64_t NativeQueuedReliableBytes = 0;
		std::uint32_t NativeQueuedReliablePeersObserved = 0;
		std::uint64_t StructuralAcceptedFeedbackBytes = 0;
		std::uint64_t StructuralFirstSentFeedbackBytes = 0;
		std::uint64_t StructuralAckedFeedbackBytes = 0;
		std::uint32_t StructuralFeedbackPeersObserved = 0;
		std::uint64_t TransportConnections = 0;
		std::uint64_t QualifiedOrdinaryQueueFailures = 0;
		std::uint64_t AcceptedPeers = 0;
		std::uint64_t ReadyPeers = 0;
		std::uint64_t RejectedHandshakes = 0;
		std::uint64_t RejectedPreAcceptanceMessages = 0;
		std::uint64_t ProtocolRejects = 0;
		std::uint64_t HandshakeTimeouts = 0;
		std::uint64_t PlayersCreated = 0;
		std::uint64_t PlayersRemoved = 0;
		std::uint64_t CharacterControlBindings = 0;
		std::uint64_t CharacterControlRevocations = 0;
		std::uint64_t ActionsPresented = 0;
		std::uint64_t ActionPresentationStops = 0;
		std::uint64_t ActionPresentationDeferrals = 0;
		std::uint64_t ClientStructuralBytesReceived = 0;
		std::uint64_t ClientStructuralDecodeNanoseconds = 0;
		std::uint64_t ClientStructuralApplyNanoseconds = 0;
		std::uint64_t ClientCharacterMessagesHandled = 0;
		std::uint64_t ClientActionSubmissionAttempts = 0;
		std::uint64_t ClientActionSubmissionNoControl = 0;
		std::uint64_t ClientActionSubmissionSuspended = 0;
		std::uint64_t ClientActionSubmissionInvalid = 0;
		std::uint64_t ClientActionSubmissionPendingFull = 0;
		std::uint64_t ClientActionSubmissionSchedulerRejected = 0;
		std::uint64_t ClientCharacterStaleStatesDropped = 0;
		std::uint64_t ClientMaterializationEpochMismatches = 0;
		std::uint64_t ClientLastExpectedMaterializationEpoch = 0;
		std::uint64_t ClientLastReceivedMaterializationEpoch = 0;
		std::uint64_t ClientCharacterHistoryOverflows = 0;
		std::uint64_t ClientRemoteMessagesHandled = 0;
		std::uint64_t ClientCharacterMaximumServiceGapNanoseconds = 0;
		std::uint64_t ClientRemoteMaximumServiceGapNanoseconds = 0;
		ReplicaMetrics ClientReplica;
		std::uint64_t SessionAcceptanceCpuNanoseconds = 0;
		std::uint64_t PlayerCreationCpuNanoseconds = 0;
		std::uint64_t ServerGraphSynchronizationCpuNanoseconds = 0;
		std::uint64_t BaselineSnapshotCpuNanoseconds = 0;
		std::uint64_t BaselineDiscoveryCpuNanoseconds = 0;
		std::uint64_t BaselineEncodeCpuNanoseconds = 0;
		std::uint64_t GameplayRegistrationCpuNanoseconds = 0;
		std::uint64_t RelevanceInitializationCpuNanoseconds = 0;
		std::uint64_t RelevantObjects = 0;
		std::uint64_t RelevanceEnters = 0;
		std::uint64_t RelevanceLeaves = 0;
		std::uint64_t RelevanceQueries = 0;
		std::uint64_t RelevanceRegionsVisited = 0;
		std::uint64_t RelevanceCandidates = 0;
		std::uint64_t RelevanceCandidateMembershipVisits = 0;
		std::uint64_t RelevanceCandidateDedupHits = 0;
		std::uint64_t SpatialRegionCount = 0;
		std::uint64_t SpatialMembershipCount = 0;
		std::uint64_t LargeSpatialObjectCount = 0;
		std::uint64_t SpatialMembershipMoves = 0;
		std::uint64_t SpatialSameRegionUpdates = 0;
		std::uint64_t SpatialRegionBucketsRemoved = 0;
		std::uint64_t SpatialPeakRegionOccupancy = 0;
		std::uint64_t SpatialQueryLimitFailures = 0;
		std::uint64_t SpatialCandidateLimitFailures = 0;
		std::uint64_t RelevanceCpuNanoseconds = 0;
		std::uint64_t RelevancePeerEvaluations = 0;
		std::uint64_t RelevanceSelectionCacheHits = 0;
		std::uint64_t RelevancePeerEvaluationsHighWater = 0;
		std::uint64_t RelevanceDeferredPeers = 0;
		std::uint64_t RelevanceDeferredPeersHighWater = 0;
		std::uint64_t RelevanceOldestPendingAgeTicks = 0;
		std::uint64_t RelevanceMaximumPendingAgeTicks = 0;
		std::uint64_t RelevanceStagingBytes = 0;
		std::uint64_t RelevanceCharacterCandidateBytes = 0;
		std::uint64_t DependencyPlanRebuilds = 0;
		std::uint64_t DependencyPlanCacheHits = 0;
		std::uint64_t MaterializedObjects = 0;
		std::uint64_t MaterializedCharacters = 0;
		std::uint64_t MaterializationBacklog = 0;
		std::uint64_t MaterializationTransitions = 0;
		std::uint64_t MaterializationCpuNanoseconds = 0;
		std::uint64_t StructuralTemplateBuilds = 0;
		std::uint64_t StructuralTemplateHits = 0;
		std::uint64_t StructuralTemplateMisses = 0;
		std::uint64_t StructuralTemplateInvalidations = 0;
		std::uint64_t StructuralTemplateBytes = 0;
		std::uint64_t PeerMaterializationPlans = 0;
		std::uint64_t PeerPatchOperations = 0;
		std::uint64_t ReferencePatchOperations = 0;
		std::uint64_t StructuralBytesEncoded = 0;
		std::uint64_t StructuralBytesReused = 0;
		std::uint64_t ScratchHighWaterBytes = 0;
		std::uint64_t StructuralSchedulingTicks = 0;
		std::uint64_t StructuralTransitionsOffered = 0;
		std::uint64_t StructuralTransitionsSelected = 0;
		std::uint64_t StructuralTransitionsPrepared = 0;
		std::uint64_t StructuralTransitionsEncoded = 0;
		std::uint64_t StructuralTransitionsAccepted = 0;
		std::uint64_t StructuralTransitionsCommitted = 0;
		std::uint64_t StructuralTransitionsDeferredByBudget = 0;
		std::uint64_t StructuralTransitionsCancelled = 0;
		std::uint64_t StructuralTransitionsReplanned = 0;
		std::uint64_t StructuralDeadlineMisses = 0;
		std::uint64_t StructuralPeerFairnessRotations = 0;
		std::uint64_t StructuralGlobalBudgetExhaustions = 0;
		std::uint64_t StructuralDependencyPlanOperations = 0;
		std::uint64_t StructuralBacklogLimitFailures = 0;
		std::uint64_t StructuralJournalLagFailures = 0;
		std::uint64_t StructuralMaximumJournalLagRecords = 0;
		std::uint64_t StructuralPendingEnters = 0;
		std::uint64_t StructuralPendingLeaves = 0;
		std::uint64_t StructuralPendingCritical = 0;
		std::uint64_t StructuralActivePeers = 0;
		std::uint64_t StructuralOldestPendingAgeTicks = 0;
		std::uint64_t StructuralCriticalOldestAgeTicks = 0;
		std::uint64_t StructuralSelectionCpuNanoseconds = 0;
		std::uint64_t StructuralMaximumTransitionsSelectedPerTick = 0;
		std::uint64_t AcceptedAncestryObjects = 0;
		std::uint64_t AcceptedAncestryLogicalBytes = 0;
		std::uint64_t CatalogRetiredObjects = 0;
		std::uint64_t CatalogRetiredHighWater = 0;
		std::uint64_t CatalogRetirementExaminations = 0;
		std::uint64_t CatalogRetirementMaximumTickExaminations = 0;
		std::uint64_t CatalogRetirementReleases = 0;
		std::uint64_t CatalogRetentionLogicalBytes = 0;
		std::uint64_t CatalogReferenceIndexBytes = 0;
		std::uint64_t PlanningWork = 0;
		std::uint64_t PlanningMaximumTickWork = 0;
		std::uint64_t PlanningServiceOpportunities = 0;
		std::uint64_t PlanningMaximumServiceGapTicks = 0;
		std::uint64_t PlanningMaximumPeerSlice = 0;
		std::uint64_t PlanningResumes = 0;
		std::uint64_t PlanningInvalidations = 0;
		std::uint64_t PlanningReadyBatches = 0;
		std::uint64_t PlanningRecords = 0;
		std::uint64_t PlanningRecordsHighWater = 0;
		std::uint64_t PlanningPeerRecordsHighWater = 0;
		std::uint64_t PlanningCpuNanoseconds = 0;
		std::uint64_t JournalRecordsExamined = 0;
		std::uint64_t JournalRecordsPerTickHighWater = 0;
		std::uint64_t JournalRecordsPerPeerTickHighWater = 0;
		std::uint64_t JournalBudgetDeferrals = 0;
		std::uint64_t JournalBacklogRecords = 0;
		std::uint64_t JournalBacklogRecordsHighWater = 0;
		// Age of a continuously nonempty peer backlog, not a per-record timestamp.
		std::uint64_t JournalOldestBacklogEpisodeAgeTicks = 0;
		std::uint64_t JournalMaximumBacklogEpisodeAgeTicks = 0;
		std::uint64_t JournalStagingBytes = 0;
		std::uint64_t CharacterImportanceEvaluations = 0;
		std::uint64_t CharacterImportanceTierTransitions = 0;
		std::uint64_t CharacterTemporaryPromotions = 0;
		std::uint64_t CharacterForcedSemanticPublications = 0;
		std::uint64_t CharacterFullRateStates = 0;
		std::uint64_t CharacterReducedRateStates = 0;
		std::uint64_t CharacterLowRateStates = 0;
		std::uint64_t CharacterStateBytes = 0;
		std::uint64_t CharacterMaximumStateAgeTicks = 0;
		std::uint64_t CharacterImportanceCpuNanoseconds = 0;
		std::uint64_t CharacterDueSetCpuNanoseconds = 0;
		std::uint64_t CharacterPublicationBudgetConsumed = 0;
		std::uint64_t CharacterPublicationStatesSelected = 0;
		std::uint64_t CharacterPublicationStatesAccepted = 0;
		std::uint64_t CharacterPublicationStatesOffered = 0;
		std::uint64_t CharacterPublicationStatesDeferred = 0;
		std::uint64_t CharacterPublicationOverdueRelationships = 0;
		std::uint64_t CharacterPublicationDeadlineMisses = 0;
		std::uint64_t CharacterPublicationLatencySamples = 0;
		std::uint64_t CharacterPublicationLatencyTicks = 0;
		std::uint64_t CharacterMaximumPublicationLatencyTicks = 0;
		std::uint64_t CharacterMaximumOwnerStateAgeTicks = 0;
		std::uint64_t CharacterPublicationOwnerDeferrals = 0;
		std::uint64_t CharacterPublicationBudgetExhaustions = 0;
		std::uint64_t CharacterPublicationSchedulerRejections = 0;
		std::uint64_t CharacterPublicationSelectionCpuNanoseconds = 0;
		std::uint64_t CharacterPublicationActiveRelationships = 0;
		std::uint64_t CharacterPublicationCurrentDueRelationships = 0;
		std::uint64_t CharacterPublicationCurrentOverdueRelationships = 0;
		std::uint64_t CharacterMaximumCurrentPublicationAgeTicks = 0;
	};

	struct GameSessionLifecycleCounts final {
		std::uint64_t AcceptedPeers = 0;
		std::uint64_t PlayersCreated = 0;
		std::uint64_t PlayersRemoved = 0;
	};

	class GameSession final {
	  public:
		GameSession(
			std::shared_ptr<IGameTransport> Transport,
			GameSessionConfiguration Configuration,
			Engine *ServerRuntime = nullptr
		);
		~GameSession();
		GameSession(const GameSession &) = delete;
		GameSession &operator=(const GameSession &) = delete;

		[[nodiscard]] TransportOperationResult Start();
		void Stop();
		std::size_t Poll();
		[[nodiscard]] std::size_t PollPrivateHold();
		void Step(std::uint64_t SimulationTick);
		bool AttachClientRuntime(Engine &Runtime);

		[[nodiscard]] GameSessionRole GetRole() const;
		[[nodiscard]] GameSessionStatus GetStatus() const;
		[[nodiscard]] const std::string &GetFailure() const;
		[[nodiscard]] std::optional<DisconnectReason> GetFailureReason() const;
		[[nodiscard]] GameSessionMetrics GetMetrics() const;
		// Stored counters only: safe to sample after Stop during host cleanup.
		[[nodiscard]] GameSessionLifecycleCounts GetLifecycleCounts() const noexcept;
		[[nodiscard]] std::shared_ptr<DataModel> GetClientDataModel() const;
		[[nodiscard]] std::optional<ConnectionId> GetPrimaryConnection() const;
		[[nodiscard]] std::shared_ptr<Player> GetAcceptedPlayer(ConnectionId Connection) const;
		[[nodiscard]] std::shared_ptr<Player> ResolveRemotePlayer(const RemotePeerContext &Peer) const;
		[[nodiscard]] std::optional<RemotePeerContext> ResolveRemotePeer(const Player &PlayerValue) const;
		[[nodiscard]] std::vector<GameSessionPeerIdentity> GetPeerIdentities() const;
		bool SetTrustedReplicationFocus(ConnectionId Connection, std::span<const glm::vec3> FocusPoints);
		// Trusted server host. The subject is resolved from the authenticated Player's current control.
		[[nodiscard]] SpatialTransferStatus RequestSpatialTransfer(ConnectionId Connection, ObjectId Destination,
			const CFrame &DestinationPose, const SpatialDestinationBounds &Bounds);
		[[nodiscard]] SpatialTransferStatus CancelSpatialTransfer(ConnectionId Connection);
		[[nodiscard]] std::optional<SpatialTransferStatus> GetSpatialTransferStatus(ConnectionId Connection) const;

	  private:
		friend class detail::GameSessionTestAccess;
		struct Implementation;
		std::unique_ptr<Implementation> State;
	};
}
