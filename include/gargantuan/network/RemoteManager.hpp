#pragma once

#include "gargantuan/network/RemoteProtocol.hpp"
#include "gargantuan/network/Scheduler.hpp"
#include "gargantuan/network/Transport.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace gargantuan {
	class Instance;
	class Player;
	class RemoteBase;
}

namespace gargantuan::network {
	inline constexpr std::uint32_t MaximumRemoteCallsPerPeerPerSecond = 1024;
	inline constexpr std::uint32_t MaximumRemoteCallsPerRemotePerSecond = 256;
	inline constexpr std::uint32_t MaximumRemoteCallsPerManagerPerSecond = 8192;
	inline constexpr std::uint32_t MaximumConcurrentRemoteHandlersPerPeer = 64;
	inline constexpr std::size_t MaximumConcurrentRemoteHandlersPerManager = 4096;
	inline constexpr std::size_t MaximumRemoteInFlightRequestsPerManager = 8192;
	inline constexpr std::size_t MaximumRemotePeers = 512;
	inline constexpr std::size_t MaximumRemotePeerSlots = 16 * 1024;
	inline constexpr std::size_t MaximumQueuedRemoteDispatchMessages = 8192;
	inline constexpr std::size_t MaximumQueuedRemoteDispatchBytes = 32 * 1024 * 1024;
	inline constexpr std::size_t MaximumRetainedRemoteArgumentBytes = 64 * 1024 * 1024;
	inline constexpr std::size_t MaximumRemoteBroadcastSubmissionsPerSecond = 4096;
	inline constexpr std::size_t MaximumRemoteBroadcastBytesPerSecond = 16 * 1024 * 1024;
	inline constexpr std::size_t MaximumRemoteGeneratedReliableMessagesPerSecond = 4096;
	inline constexpr std::size_t MaximumRemoteGeneratedReliableBytesPerSecond = 32 * 1024 * 1024;

	enum class RemoteManagerRole : std::uint8_t { Server, Client };

	enum class RemoteSendStatus : std::uint8_t {
		Accepted,
		DeferredForMaterialization,
		DroppedUnreliable,
		InvalidPeer,
		UnknownRemote,
		UnpublishedRemote,
		WrongRemoteKind,
		InvalidArguments,
		InvisibleReference,
		ReferenceNotMaterialized,
		RateLimited,
		RequestLimitExceeded,
		SchedulerRejected,
	};

	struct RemoteSendResult {
		RemoteSendStatus Status = RemoteSendStatus::SchedulerRejected;
		std::optional<RemoteRequestId> Request;
		std::optional<DisconnectInfo> TerminalDisconnect;
		[[nodiscard]] bool Accepted() const {
			return Status == RemoteSendStatus::Accepted || Status == RemoteSendStatus::DeferredForMaterialization;
		}
	};

	[[nodiscard]] std::string_view GetRemoteSendStatusName(RemoteSendStatus Status);
	[[nodiscard]] std::string_view GetRemoteSendStatusCode(RemoteSendStatus Status);

	struct RemotePeerContext {
		ConnectionId Connection;
		ReplicationEpoch Epoch;
	};

	struct RemoteInvocation {
		RemotePeerContext Peer;
		ObjectId Remote;
		std::vector<RemoteValue> Arguments;
		RemotePublicationId Publication;
	};

	struct RemoteRequestResult {
		RemoteRequestOutcome Outcome;
		std::vector<RemoteValue> Results;
	};

	struct RemoteRequestHandle {
		ConnectionId Connection;
		RemoteRequestId Request;
		auto operator<=>(const RemoteRequestHandle &) const = default;
	};

	// Main-owned cumulative observations at the actual ownership transitions.
	// Residence is diagnostic: existing request/work deadlines expire on Pump,
	// and do not create a new handler execution or dispatch latency guarantee.
	struct RemoteOwnershipMetrics {
		std::uint64_t DispatchMessagesHigh = 0, DispatchBytesHigh = 0;
		std::uint64_t DeferredMessagesHigh = 0, DeferredBytesHigh = 0;
		std::uint64_t OutgoingRequestsHigh = 0, IncomingHandlersHigh = 0;
		std::uint64_t PeerDispatchMessagesHigh = 0, PeerDispatchBytesHigh = 0;
		std::uint64_t PeerDeferredBytesHigh = 0, PeerOutgoingRequestsHigh = 0, PeerIncomingHandlersHigh = 0;
		std::uint64_t DispatchAccepted = 0, DispatchReleased = 0, DeferredAccepted = 0, DeferredReleased = 0;
		std::uint64_t HandlersStarted = 0, HandlersReleased = 0, HandlersExpired = 0, DeferredExpired = 0;
		std::uint64_t DispatchResidenceMaximumMicroseconds = 0, DeferredResidenceMaximumMicroseconds = 0;
		std::uint64_t OutgoingResidenceMaximumMicroseconds = 0, HandlerResidenceMaximumMicroseconds = 0;
		std::uint64_t DeadlineOvershootMaximumMicroseconds = 0, BoundViolations = 0;
	};
	struct RemoteMetrics {
		bool Observed = false;
		RemoteOwnershipMetrics Ownership;
		std::uint64_t ReliableEventsAccepted = 0;
		std::uint64_t ReliableEventsRejected = 0;
		std::uint64_t UnreliableEventsAccepted = 0;
		std::uint64_t UnreliableEventsDropped = 0;
		std::uint64_t SequencedEventsAccepted = 0;
		std::uint64_t SequencedEventsSuperseded = 0;
		std::uint64_t SequencedEventsStaleRejected = 0;
		std::uint64_t RequestsStarted = 0;
		std::uint64_t RequestsCompleted = 0;
		std::uint64_t RequestsTimedOut = 0;
		std::uint64_t RequestsCancelled = 0;
		std::uint64_t HandlerErrors = 0;
		std::uint64_t RateLimitRejections = 0;
		std::uint64_t VisibilityRejections = 0;
		std::uint64_t ProtocolRejections = 0;
		std::uint64_t ResourceRejections = 0;
		std::uint64_t BroadcastInvocations = 0;
		std::uint64_t BroadcastPeerSubmissions = 0;
		std::size_t QueuedDispatchMessages = 0;
		std::size_t QueuedDispatchBytes = 0;
		std::size_t QueuedDispatchArgumentBytes = 0;
		std::size_t DeferredReliableMessages = 0;
		std::size_t DeferredReliableBytes = 0;
		std::size_t DeferredReliableArgumentBytes = 0;
		std::size_t InFlightRequests = 0;
		std::size_t IncomingHandlers = 0;
	};

	namespace detail { class RemoteInterest; }

	class RemoteManager {
	  public:
		using VisibilityCheck = std::function<bool(ConnectionId, ObjectId)>;
		using ObjectResolver = std::function<std::shared_ptr<Instance>(ObjectId)>;
		using Clock = std::function<std::chrono::steady_clock::time_point()>;
		using EventHandler = std::function<void(const RemoteInvocation &)>;
		using RequestReply = std::function<bool(std::vector<RemoteValue>, std::optional<StructuredRemoteError>)>;
		using OutgoingReferenceMapper = std::function<std::optional<ObjectId>(const Instance &)>;
		using RequestHandler = std::function<void(const RemoteInvocation &, RequestReply)>;
		using RequestCompletion = std::function<void(RemoteRequestResult)>;
		using TerminalHandler = std::function<void(ConnectionId, const DisconnectInfo &)>;
		using PlayerLookup = std::function<std::shared_ptr<Player>(const RemotePeerContext &)>;
		using PeerLookup = std::function<std::optional<RemotePeerContext>(const Player &)>;

		RemoteManager(
			RemoteManagerRole Role,
			INetworkScheduler &Scheduler,
			VisibilityCheck IsVisible,
			ObjectResolver ResolveObject,
			Clock GetTime = {}
		);
		~RemoteManager();

		bool AddPeer(ConnectionId Connection, ReplicationEpoch Epoch, NetworkLimits Limits);
		bool RemovePeer(ConnectionId Connection);
		bool RegisterRemote(ObjectId Remote, RemoteInstanceKind Kind);
		bool UnregisterRemote(ObjectId Remote);
		bool PublishRemote(ConnectionId Connection, ObjectId Remote, bool Materialized = true);
		bool UnpublishRemote(ConnectionId Connection, ObjectId Remote);
		bool MarkMaterialized(ConnectionId Connection, ObjectId Object);
		bool MarkUnmaterialized(ConnectionId Connection, ObjectId Object);

		bool SetEventHandler(ObjectId Remote, EventHandler Handler);
		bool SetRequestHandler(ObjectId Remote, RequestHandler Handler);
		void SetTerminalHandler(TerminalHandler Handler);
		void SetOutgoingReferenceMapper(OutgoingReferenceMapper Mapper);
		[[nodiscard]] std::optional<ObjectId> MapOutgoingReference(const Instance &Object) const;

		RemoteSendResult SendEvent(ConnectionId Connection, ObjectId Remote, std::vector<RemoteValue> Arguments);
		std::vector<RemoteSendResult> Broadcast(ObjectId Remote, std::vector<RemoteValue> Arguments);
		RemoteSendResult StartRequest(
			ConnectionId Connection,
			ObjectId Remote,
			std::vector<RemoteValue> Arguments,
			RequestCompletion Completion,
			std::chrono::milliseconds Deadline = DefaultRemoteRequestDeadline
		);
		bool CancelRequest(RemoteRequestHandle Handle);

		bool HandleTransportEvent(const TransportEvent &Event);
		std::size_t Pump(std::size_t MaximumMessages = NativeMaximumNetworkMessagesPerTick);
		[[nodiscard]] RemoteMetrics GetMetrics() const;
		[[nodiscard]] RemoteManagerRole GetRole() const;
		[[nodiscard]] std::shared_ptr<Instance> ResolveObject(ObjectId Object) const;
		// Installed by the authoritative server session. A standalone manager has no gameplay identity.
		void SetPlayerResolvers(PlayerLookup ResolvePlayer, PeerLookup ResolvePeer);
		[[nodiscard]] std::shared_ptr<Player> ResolvePlayer(const RemotePeerContext &Peer) const;
		[[nodiscard]] std::optional<RemotePeerContext> ResolvePeer(const Player &PlayerValue) const;
		[[nodiscard]] bool IsCurrentPublication(
			const RemotePeerContext &Peer, ObjectId Remote, RemotePublicationId Publication
		) const;
		[[nodiscard]] std::weak_ptr<void> GetLifetimeToken() const;

	  private:
		friend class ::gargantuan::RemoteBase;
		friend class GameSession;
		friend class detail::RemoteInterest;
		[[nodiscard]] bool IsRegistered(ObjectId Remote) const;
		bool VisitRegistrations(ConnectionId Connection, const std::function<void(ObjectId, bool)> &Visit) const;
		void SetLiveAudience(VisibilityCheck Audience);
		static bool AdvancePublication(RemotePublicationId &Publication);
		bool SeedPublication(ConnectionId Connection, ObjectId Remote, RemotePublicationId Last);
		bool RetireAccepted(ConnectionId Connection, ObjectId Object, bool Pending = false);
		bool ReleaseRegistration(ObjectId Remote, std::optional<ConnectionId> ReplicaPeer);
		bool FinishReplicaRetirement(ConnectionId Connection, ObjectId Remote, bool Unpublished);
		struct Implementation;
		std::shared_ptr<Implementation> State;
		PlayerLookup FindPlayer;
		PeerLookup FindPeer;
		void DrainSchedulerTerminals();
	};
}
