#pragma once

#include "gargantuan/animation/RootMotion.hpp"
#include "gargantuan/classes/Character.hpp"
#include "gargantuan/network/CharacterProtocol.hpp"
#include "gargantuan/network/Limits.hpp"
#include "gargantuan/network/Scheduler.hpp"
#include "gargantuan/network/Transport.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace gargantuan {
	class KinematicCharacter;
	class WorldRoot;
}

namespace gargantuan::network {
	inline constexpr std::size_t MaximumCharacterPredictionHistory = 64;
	inline constexpr std::size_t MaximumPendingCharacterActions = 8;
	inline constexpr std::size_t MaximumNetworkCharacters = 4096;
	inline constexpr std::size_t MaximumCharacterNetworkPeers = 1024;
	inline constexpr std::uint32_t MaximumCharacterCommandsPerTick = 4;
	inline constexpr std::uint64_t MaximumCharacterCommandTickLead = 8;
	inline constexpr float MaximumHardCorrectionDistance = 8.0f;
	inline constexpr float MaximumSmoothPresentationCorrectionDistance = 1.0f;
	inline constexpr float TinyPresentationCorrectionDistance = 0.01f;
	inline constexpr std::size_t MaximumRemoteCharacterSnapshots = 4;
	inline constexpr std::uint64_t MaximumRemoteCharacterSnapshotWindowTicks = 15;
	inline constexpr std::uint32_t DefaultCharacterSimulationTicksPerSecond = 60;
	inline constexpr std::uint32_t DefaultCharacterStateUpdatesPerSecond = 20;
	inline constexpr std::uint64_t DefaultCharacterAbsoluteRefreshTicks = 60;
	inline constexpr std::uint64_t DefaultRemoteInterpolationDelayTicks = 6;
	inline constexpr std::uint64_t DefaultRemoteExtrapolationLimitTicks = 6;
	inline constexpr std::uint64_t DefaultCharacterInputFreshnessTicks = 6;
	inline constexpr std::uint32_t DefaultReducedCharacterStateUpdatesPerSecond = 10;
	inline constexpr std::uint32_t DefaultLowCharacterStateUpdatesPerSecond = 5;
	inline constexpr std::uint64_t DefaultCharacterImportanceUpdateTicks = 6;
	inline constexpr std::uint64_t DefaultCharacterPromotionTicks = 6;
	inline constexpr float DefaultFullRateCharacterDistance = 64.0f;
	inline constexpr float DefaultReducedRateCharacterDistance = 160.0f;
	inline constexpr float DefaultCharacterImportanceHysteresis = 16.0f;
	inline constexpr std::size_t MaximumCharacterPublicationFocusPoints = 4;
	inline constexpr std::size_t DefaultCharacterPublicationStatesPerPeerTick = 512;
	inline constexpr std::size_t DefaultCharacterPublicationStatesPerTick = 8192;
	inline constexpr std::size_t DefaultCharacterPublicationPeerQuantum = 510;
	inline constexpr std::size_t MaximumCharacterPublicationStatesPerPeerTick = MaximumNetworkCharacters;
	inline constexpr std::size_t MaximumCharacterPublicationStatesPerTick = 65536;
	inline constexpr std::size_t CharacterPublicationWheelSlots = 64;
	inline constexpr std::uint64_t TinyCorrectionSmoothingTicks = 3;
	inline constexpr std::uint64_t SmallCorrectionSmoothingTicks = 6;

	enum class CharacterPublicationTier : std::uint8_t { FullRate, ReducedRate, LowRate };

	struct CharacterNetworkConfiguration {
		std::uint32_t SimulationTicksPerSecond = DefaultCharacterSimulationTicksPerSecond;
		std::uint32_t StateUpdatesPerSecond = DefaultCharacterStateUpdatesPerSecond;
		std::uint32_t ReducedStateUpdatesPerSecond = DefaultReducedCharacterStateUpdatesPerSecond;
		std::uint32_t LowStateUpdatesPerSecond = DefaultLowCharacterStateUpdatesPerSecond;
		std::uint64_t AbsoluteRefreshTicks = DefaultCharacterAbsoluteRefreshTicks;
		std::uint64_t RemoteInterpolationDelayTicks = DefaultRemoteInterpolationDelayTicks;
		std::uint64_t RemoteExtrapolationLimitTicks = DefaultRemoteExtrapolationLimitTicks;
		std::uint64_t InputFreshnessTicks = DefaultCharacterInputFreshnessTicks;
		std::uint64_t ImportanceUpdateTicks = DefaultCharacterImportanceUpdateTicks;
		std::uint64_t PromotionTicks = DefaultCharacterPromotionTicks;
		float FullRateDistance = DefaultFullRateCharacterDistance;
		float ReducedRateDistance = DefaultReducedRateCharacterDistance;
		float ImportanceHysteresis = DefaultCharacterImportanceHysteresis;
		std::size_t MaximumStateFrameBytes = MaximumCharacterStateFrameBytes;
		std::size_t MaximumPublicationStatesPerPeerTick = DefaultCharacterPublicationStatesPerPeerTick;
		std::size_t MaximumPublicationStatesPerTick = DefaultCharacterPublicationStatesPerTick;
		std::size_t PublicationPeerQuantum = DefaultCharacterPublicationPeerQuantum;
		std::optional<WorldOrigin> Origin;

		[[nodiscard]] bool IsValid() const;
		[[nodiscard]] std::uint64_t PublicationIntervalTicks() const;
		[[nodiscard]] std::uint64_t PublicationIntervalTicks(CharacterPublicationTier Tier) const;
	};

	struct CharacterActionDefinition {
		std::uint32_t Token = 0;
		AssetId Animation;
		AssetContentId ContentRevision;
		std::uint32_t DurationTicks = 0;
		std::function<std::optional<RootMotionDelta>(std::uint64_t FromTick, std::uint64_t ToTick)> EvaluateRootMotion;

		[[nodiscard]] bool IsValid() const;
	};

	using CharacterMovementPolicy = std::function<
		CharacterMotionRequest(const CharacterInputCommand &Command, const KinematicCharacter &Character)>;
	using CharacterActionPolicy =
		std::function<std::optional<std::uint32_t>(ConnectionId Connection, const CharacterActionRequest &Request)>;
	using CharacterTerminalHandler = std::function<void(ConnectionId, const DisconnectInfo &)>;

	struct CharacterNetworkMetrics {
		// Client-local admission diagnostics, distinct from server policy results.
		std::uint64_t ActionSubmissionAttempts = 0;
		std::uint64_t ActionSubmissionNoControl = 0;
		std::uint64_t ActionSubmissionSuspended = 0;
		std::uint64_t ActionSubmissionInvalid = 0;
		std::uint64_t ActionSubmissionPendingFull = 0;
		std::uint64_t ActionSubmissionSchedulerRejected = 0;
		std::uint64_t CommandsReceived = 0;
		std::uint64_t CommandsAccepted = 0;
		std::uint64_t StaleCommandsRejected = 0;
		std::uint64_t UnauthorizedCommandsRejected = 0;
		std::uint64_t RateLimitedCommands = 0;
		std::uint64_t ActionRequestsAccepted = 0;
		std::uint64_t ActionRequestsRejected = 0;
		std::uint64_t AuthoritativeStatesSent = 0;
		std::uint64_t StatesConsidered = 0;
		std::uint64_t StatesSuppressedUnchanged = 0;
		std::uint64_t AbsoluteStatesSent = 0;
		std::uint64_t DeltaStatesSent = 0;
		std::uint64_t SemanticStateBytes = 0;
		std::uint64_t CompactStateBytes = 0;
		std::uint64_t StateFramesEmitted = 0;
		std::uint64_t StatesInFrames = 0;
		std::uint64_t BatchSplits = 0;
		std::uint64_t SchedulerSubmissions = 0;
		std::uint64_t BaselineMisses = 0;
		std::uint64_t StaleStatesDropped = 0;
		std::uint64_t MaterializationEpochMismatches = 0;
		std::uint64_t LastExpectedMaterializationEpoch = 0;
		std::uint64_t LastReceivedMaterializationEpoch = 0;
		std::uint64_t InterpolationBufferUnderruns = 0;
		std::uint64_t InterpolationResets = 0;
		std::uint64_t LocalSmoothCorrections = 0;
		std::uint64_t HardPresentationResets = 0;
		std::uint64_t MalformedFramesRejected = 0;
		std::uint64_t PredictionCorrections = 0;
		std::uint64_t HardResets = 0;
		std::uint64_t PredictedCommandsReplayed = 0;
		std::uint64_t HistoryOverflows = 0;
		std::uint64_t InputFreshnessTimeouts = 0;
		std::uint64_t MovementPolicyErrors = 0;
		std::uint64_t ImportanceEvaluations = 0;
		std::uint64_t ImportanceTierTransitions = 0;
		std::uint64_t TemporaryPromotions = 0;
		std::uint64_t ForcedSemanticPublications = 0;
		std::uint64_t DueStates = 0;
		std::uint64_t StateSnapshotsBuilt = 0;
		std::uint64_t StateSnapshotRelationshipUses = 0;
		std::uint64_t FullRateStatesSent = 0;
		std::uint64_t ReducedRateStatesSent = 0;
		std::uint64_t LowRateStatesSent = 0;
		std::uint64_t FullRateStateBytes = 0;
		std::uint64_t ReducedRateStateBytes = 0;
		std::uint64_t LowRateStateBytes = 0;
		std::uint64_t FullRateStateAgeTicks = 0;
		std::uint64_t ReducedRateStateAgeTicks = 0;
		std::uint64_t LowRateStateAgeTicks = 0;
		std::uint64_t MaximumFullRateStateAgeTicks = 0;
		std::uint64_t MaximumReducedRateStateAgeTicks = 0;
		std::uint64_t MaximumLowRateStateAgeTicks = 0;
		std::uint64_t StateAgeSamples = 0;
		std::uint64_t StateAgeTicks = 0;
		std::uint64_t MaximumStateAgeTicks = 0;
		std::uint64_t FullRateRelationships = 0;
		std::uint64_t ReducedRateRelationships = 0;
		std::uint64_t LowRateRelationships = 0;
		std::uint64_t RemoteExtrapolations = 0;
		std::uint64_t RemoteExtrapolationHolds = 0;
		std::uint64_t BytesIn = 0;
		std::uint64_t BytesOut = 0;
		std::uint64_t ProtocolRejects = 0;
		std::uint64_t ProtocolDecodeCpuNanoseconds = 0;
		std::uint64_t CommandAdmissionCpuNanoseconds = 0;
		std::uint64_t MovementCpuNanoseconds = 0;
		std::uint64_t RootMotionCpuNanoseconds = 0;
		std::uint64_t StateEncodeCpuNanoseconds = 0;
		std::uint64_t StateChangeDetectionCpuNanoseconds = 0;
		std::uint64_t StateFrameAssemblyCpuNanoseconds = 0;
		std::uint64_t ImportanceEvaluationCpuNanoseconds = 0;
		std::uint64_t DueSetCpuNanoseconds = 0;
		std::uint64_t SchedulerSubmitCpuNanoseconds = 0;
		std::uint64_t PublicationBudgetTicks = 0;
		std::uint64_t PublicationBudgetAvailable = 0;
		std::uint64_t PublicationBudgetConsumed = 0;
		std::uint64_t PublicationStatesSelected = 0;
		std::uint64_t PublicationStatesAccepted = 0;
		std::uint64_t PublicationRequiredStatesSelected = 0;
		std::uint64_t PublicationRequiredStatesAccepted = 0;
		std::uint64_t PublicationOfferedStates = 0;
		std::uint64_t PublicationStatesDeferred = 0;
		std::uint64_t PublicationOverdueRelationships = 0;
		std::uint64_t PublicationDeadlineMisses = 0;
		std::uint64_t PublicationDeadlineEscalations = 0;
		std::uint64_t PublicationFullRateDeadlineMisses = 0;
		std::uint64_t PublicationReducedRateDeadlineMisses = 0;
		std::uint64_t PublicationLowRateDeadlineMisses = 0;
		std::uint64_t PublicationLatencySamples = 0;
		std::uint64_t PublicationLatencyTicks = 0;
		std::uint64_t MaximumPublicationLatencyTicks = 0;
		std::uint64_t PublicationLatencyOneToThree = 0;
		std::uint64_t PublicationLatencyFourToSix = 0;
		std::uint64_t PublicationLatencySevenToTwelve = 0;
		std::uint64_t PublicationLatencyOverTwelve = 0;
		std::uint64_t PublicationOwnerAgeSamples = 0;
		std::uint64_t PublicationOwnerAgeTicks = 0;
		std::uint64_t MaximumPublicationOwnerAgeTicks = 0;
		std::uint64_t PublicationOwnerDeferrals = 0;
		std::uint64_t PublicationPeerFairnessRotations = 0;
		std::uint64_t PublicationGlobalBudgetExhaustions = 0;
		std::uint64_t PublicationSchedulerRejections = 0;
		std::uint64_t PublicationLargeTickRebuilds = 0;
		std::uint64_t PublicationActiveRelationships = 0;
		std::uint64_t PublicationCurrentDueRelationships = 0;
		std::uint64_t PublicationCurrentOverdueRelationships = 0;
		std::uint64_t PublicationCurrentForcedRelationships = 0;
		std::uint64_t MaximumCurrentPublicationAgeTicks = 0;
		std::uint64_t MaximumCurrentOwnerPublicationAgeTicks = 0;
		std::uint64_t PublicationDueDiscoveryCpuNanoseconds = 0;
		std::uint64_t PublicationSelectionCpuNanoseconds = 0;
		std::uint64_t PublicationSnapshotCpuNanoseconds = 0;
		std::uint64_t PublicationCommitCpuNanoseconds = 0;
		std::uint64_t ReconciliationCpuNanoseconds = 0;
		std::uint64_t ReplayCpuNanoseconds = 0;
		std::uint64_t InterpolationCpuNanoseconds = 0;
	};

	struct CharacterPublicationSchedulingState {
		CharacterPublicationTier Tier = CharacterPublicationTier::FullRate;
		std::uint64_t LastAcceptedPublicationTick = 0;
		std::uint64_t DesiredDueTick = 0;
		std::uint64_t HardDeadlineTick = 0;
		bool HasPublished = false;
		bool Due = false;
		bool Forced = false;
	};

	struct CharacterActionResolution {
		ObjectId Character;
		std::uint32_t RequestedActionToken = 0;
		bool Accepted = false;
		std::optional<CharacterActionState> AuthoritativeAction;
	};

	struct CharacterActionEnded {
		ObjectId Character;
		std::uint32_t ActionToken = 0;
	};

	struct CharacterActionPresentation {
		CharacterActionState Action;
		std::uint64_t PhaseTick = 0;
		bool Predicted = false;
	};

	class AuthoritativeCharacterNetwork final {
	  public:
		AuthoritativeCharacterNetwork(
			INetworkScheduler &Scheduler,
			NetworkLimits Limits,
			CharacterMovementPolicy MovementPolicy,
			CharacterActionPolicy ActionPolicy = {},
			CharacterNetworkConfiguration Configuration = {}
		);
		~AuthoritativeCharacterNetwork();

		bool AddPeer(ConnectionId Connection);
		bool RemovePeer(ConnectionId Connection, std::uint64_t AuthoritativeTick);
		bool RegisterCharacter(const std::shared_ptr<KinematicCharacter> &Character);
		bool UnregisterCharacter(ObjectId Character, std::uint64_t AuthoritativeTick);
		bool MarkMaterialized(ConnectionId Connection, ObjectId Character, StateChannelId Channel);
		bool MarkUnmaterialized(ConnectionId Connection, ObjectId Character, std::uint64_t AuthoritativeTick = 0);
		bool SetPeerPublicationFocus(ConnectionId Connection, std::span<const glm::vec3> FocusPoints);
		[[nodiscard]] std::optional<CharacterControlEpoch>
		BindControl(ConnectionId Connection, ObjectId Character, std::uint64_t AuthoritativeTick);
		bool RevokeControl(ObjectId Character, std::uint64_t AuthoritativeTick);
		void SetSpatialTransferFence(ObjectId Character, bool Enabled);
		bool RegisterAction(CharacterActionDefinition Definition);
		void SetTerminalHandler(CharacterTerminalHandler Handler);
		bool StartServerAction(ObjectId Character, std::uint32_t ActionToken, std::uint64_t AuthoritativeTick);
		bool HandleTransportEvent(const TransportEvent &Event);
		void Step(WorldRoot &World, std::uint64_t AuthoritativeTick);
		bool
		PublishState(ObjectId Character, std::uint64_t AuthoritativeTick, bool Teleport = false, bool Reliable = false);

		[[nodiscard]] CharacterNetworkMetrics GetMetrics() const;
		[[nodiscard]] std::optional<CharacterPublicationTier>
		GetPublicationTier(ConnectionId Connection, ObjectId Character) const;
		[[nodiscard]] std::optional<CharacterPublicationSchedulingState>
		GetPublicationSchedulingState(ConnectionId Connection, ObjectId Character) const;

	  private:
		struct PeerState;
		struct CharacterState;
		INetworkScheduler &Scheduler;
		NetworkLimits Limits;
		CharacterMovementPolicy MovementPolicy;
		CharacterActionPolicy ActionPolicy;
		CharacterNetworkConfiguration Configuration;
		std::map<ConnectionId, PeerState> Peers;
		std::map<ObjectId, CharacterState> Characters;
		std::map<std::uint32_t, CharacterActionDefinition> Actions;
		std::optional<ConnectionId> PublicationPeerCursor;
		CharacterControlEpoch NextControlEpoch{1};
		std::uint64_t LastAuthoritativeTick = 0;
		CharacterNetworkMetrics Metrics;
		CharacterTerminalHandler OnTerminal;

		bool Queue(ConnectionId Connection, const CharacterMessage &Message, StateChannelId Channel, bool Reliable);
		bool QueueStateFrame(
			ConnectionId Connection, const CharacterStateFrame &Frame, StateChannelId Channel, bool Reliable = false
		);
		bool HandleMessage(ConnectionId Connection, const ReceivedMessageEvent &Event, CharacterMessage Message);
		bool SendControl(ConnectionId Connection, const CharacterControlTransition &Transition);
		[[nodiscard]] std::optional<CharacterAuthoritativeState>
		BuildState(ObjectId Character, std::uint64_t AuthoritativeTick, bool Teleport = false);
		void UpdateImportance(std::uint64_t AuthoritativeTick);
		void PromoteCharacter(ObjectId Character, CharacterState &State, std::uint64_t AuthoritativeTick);
		void MakeRelationshipDue(
			PeerState &Peer, ConnectionId Connection, ObjectId Character, std::uint64_t AuthoritativeTick, bool Forced
		);
		void ScheduleRelationship(
			PeerState &Peer,
			ConnectionId Connection,
			ObjectId Character,
			std::uint64_t AuthoritativeTick,
			bool IncludeCurrentPhase
		);
		void RefreshRelationshipSchedule(
			PeerState &Peer, ConnectionId Connection, ObjectId Character, std::uint64_t AuthoritativeTick
		);
		void PublishStateFrames(std::uint64_t AuthoritativeTick);
	};

	class PredictedCharacterNetwork final {
	  public:
		PredictedCharacterNetwork(
			INetworkScheduler &Scheduler,
			NetworkLimits Limits,
			CharacterMovementPolicy MovementPolicy,
			CharacterNetworkConfiguration Configuration = {}
		);
		~PredictedCharacterNetwork();

		bool AddPeer(ConnectionId Connection);
		bool RemovePeer(ConnectionId Connection);
		bool MarkMaterialized(ObjectId Character, const std::shared_ptr<KinematicCharacter> &Replica);
		bool MarkUnmaterialized(ObjectId Character);
		void SetSpatialTransferFence(ObjectId Character, bool Enabled);
		bool RegisterAction(CharacterActionDefinition Definition, bool Predictable = true);
		void SetTerminalHandler(CharacterTerminalHandler Handler);
		bool HandleTransportEvent(const TransportEvent &Event);
		bool SubmitInput(
			ConnectionId Connection,
			WorldRoot &World,
			std::uint64_t SimulationTick,
			float DeltaSeconds,
			glm::vec2 MoveIntent,
			float FacingYawRadians,
			bool JumpRequested,
			float VerticalIntent = 0.0f,
			std::uint8_t MovementMode = 0
		);
		bool RequestAction(ConnectionId Connection, std::uint32_t ActionToken, std::uint64_t SimulationTick);
		void SetPredictionEnabled(bool Enabled);
		void Reconcile(WorldRoot &World);
		void UpdatePresentation(std::uint64_t PresentationTick);

		[[nodiscard]] std::optional<CharacterControlTransition> GetControl(ConnectionId Connection) const;
		[[nodiscard]] std::optional<CharacterActionState> GetAuthoritativeAction(ObjectId Character) const;
		[[nodiscard]] std::optional<CharacterActionPresentation> GetPresentationAction(ObjectId Character) const;
		[[nodiscard]] std::size_t GetPredictionHistorySize(ConnectionId Connection) const;
		[[nodiscard]] std::size_t GetPresentationSnapshotCount(ObjectId Character) const;
		[[nodiscard]] std::vector<CharacterActionResolution> DrainActionResolutions();
		[[nodiscard]] std::vector<CharacterActionEnded> DrainActionEndings();
		[[nodiscard]] CharacterNetworkMetrics GetMetrics() const {
			return Metrics;
		}

	  private:
		struct PeerState;
		struct ReplicaState;
		INetworkScheduler &Scheduler;
		NetworkLimits Limits;
		CharacterMovementPolicy MovementPolicy;
		CharacterNetworkConfiguration Configuration;
		std::map<ConnectionId, PeerState> Peers;
		std::map<ObjectId, ReplicaState> Replicas;
		struct RegisteredAction {
			CharacterActionDefinition Definition;
			bool Predictable = true;
		};
		std::map<std::uint32_t, RegisteredAction> Actions;
		std::vector<CharacterActionResolution> ActionResolutions;
		std::vector<CharacterActionEnded> ActionEndings;
		bool PredictionEnabled = true;
		CharacterNetworkMetrics Metrics;
		CharacterTerminalHandler OnTerminal;

		bool Queue(ConnectionId Connection, const CharacterMessage &Message, StateChannelId Channel, bool Reliable);
		bool HandleMessage(ConnectionId Connection, const ReceivedMessageEvent &Event, CharacterMessage Message);
		bool HandleState(
			PeerState &Peer,
			const ReceivedMessageEvent &Event,
			CharacterAuthoritativeState State,
			bool ReliableState,
			bool FramedState = false
		);
		bool Predict(PeerState &Peer, WorldRoot &World, const CharacterInputCommand &Command, bool Record);
		void HardReset(PeerState &Peer);
	};
}
