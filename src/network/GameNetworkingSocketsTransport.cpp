#include "gargantuan/network/GameNetworkingSocketsTransport.hpp"
#include "gargantuan/network/ReliableServiceProfile.hpp"
#include "GnsAckDiagnosticsAccess.hpp"
#include "GnsServiceDiagnostics.hpp"
#include "FarmCaptureEndpointAccess.hpp"
#include "ReliableServiceFeedback.hpp"
#include "OrdinaryServicePolicy.hpp"
#include "../../cmake/gns/ReliableServiceFeedback.hpp"
#include "../../cmake/gns/ServiceTimingDiagnostics.hpp"
#include "../../cmake/gns/ServerIdentity.hpp"
#include "../runtime/PublicationLatencyDiagnostics.hpp"
#include "../runtime/RuntimeWorkDiagnostics.hpp"

#include <steam/steamnetworkingsockets.h>
#include <steam/steamnetworkingsockets_flat.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace gargantuan::network {
	namespace {
		constexpr std::array<std::byte, 4> AdapterMagic{
			static_cast<std::byte>('G'), static_cast<std::byte>('G'),
			static_cast<std::byte>('N'), static_cast<std::byte>('S')
		};
		constexpr std::uint8_t AdapterEnvelopeVersion = 2;
		constexpr std::size_t AdapterEnvelopeBytes = 32;
		constexpr std::size_t BackendMaximumUnreliableFrameBytes = 1200;
		constexpr int ResourceExhaustionEndReason = k_ESteamNetConnectionEnd_AppException_Min + 1;
		constexpr int ProtocolViolationEndReason = k_ESteamNetConnectionEnd_AppException_Min + 2;
		constexpr int IncompatibleVersionEndReason = k_ESteamNetConnectionEnd_AppException_Min + 3;
		constexpr int AuthenticationFailureEndReason = k_ESteamNetConnectionEnd_AppException_Min + 4;
		static_assert(k_EResultNoConnection == 3 && k_EResultLimitExceeded == 25);

		const char *GnsResultName(int Result) noexcept {
			switch (Result) {
			case -1: return "NotCalled";
			case k_EResultOK: return "OK";
			case k_EResultIgnored: return "Ignored";
			case k_EResultNoConnection: return "NoConnection";
			case k_EResultLimitExceeded: return "LimitExceeded";
			case k_EResultInvalidParam: return "InvalidParam";
			case k_EResultInvalidState: return "InvalidState";
			default: return "Unknown";
			}
		}

		struct GlobalGnsState {
			std::recursive_mutex Mutex;
			std::uint32_t ReferenceCount = 0;
			ISteamNetworkingSockets *Interface = nullptr;
			void *ExclusivePooledOwner = nullptr;
			std::unordered_map<HSteamNetConnection, void *> ConnectionOwners;
			std::unordered_map<HSteamListenSocket, void *> ListenerOwners;
		};

		GlobalGnsState &GlobalState() {
			static GlobalGnsState State;
			return State;
		}

		TransportOperationResult Operation(TransportOperationStatus Status) {
			return {.Status = Status};
		}

		TransportOperationResult TerminalOperation(
			TransportOperationStatus Status,
			DisconnectInfo Information
		) {
			return {.Status = Status, .TerminalDisconnect = std::move(Information)};
		}

		bool CheckedAdd(std::size_t First, std::size_t Second, std::size_t &Result) {
			if (First > std::numeric_limits<std::size_t>::max() - Second) return false;
			Result = First + Second;
			return true;
		}

		void SaturatingAdd(std::uint64_t &Value, std::uint64_t Delta) {
			Value = Delta > std::numeric_limits<std::uint64_t>::max() - Value
				? std::numeric_limits<std::uint64_t>::max() : Value + Delta;
		}

		void WriteU64(std::span<std::byte, 8> Output, std::uint64_t Value) {
			for (std::size_t Index = 0; Index < Output.size(); ++Index)
				Output[Index] = static_cast<std::byte>(Value >> ((7 - Index) * 8));
		}

		std::uint64_t ReadU64(std::span<const std::byte, 8> Input) {
			std::uint64_t Result = 0;
			for (const auto Value : Input) Result = (Result << 8) | std::to_integer<std::uint8_t>(Value);
			return Result;
		}

		std::uint8_t OrderKind(const MessageOrder &Order) {
			if (std::holds_alternative<std::monostate>(Order)) return 0;
			if (std::holds_alternative<RealtimeStateOrder>(Order)) return 1;
			if (std::holds_alternative<RemoteEventOrder>(Order)) return 2;
			if (std::holds_alternative<ReliableReplicationOrder>(Order)) return 3;
			return std::numeric_limits<std::uint8_t>::max();
		}

		std::array<std::uint64_t, 3> OrderValues(const MessageOrder &Order) {
			if (const auto *Realtime = std::get_if<RealtimeStateOrder>(&Order))
				return {Realtime->Channel.Value(), 0, Realtime->Sequence.Value()};
			if (const auto *Event = std::get_if<RemoteEventOrder>(&Order))
				return {Event->Channel.Value(), Event->Publication.Value(), Event->Sequence.Value()};
			if (const auto *Reliable = std::get_if<ReliableReplicationOrder>(&Order))
				return {0, 0, Reliable->Sequence.Value()};
			return {0, 0, 0};
		}

		std::optional<MessageOrder> DecodeOrder(
			std::uint8_t Kind,
			std::uint64_t Channel,
			std::uint64_t Publication,
			std::uint64_t Sequence
		) {
			switch (Kind) {
			case 0:
				if (Channel != 0 || Publication != 0 || Sequence != 0) return std::nullopt;
				return MessageOrder{std::monostate{}};
			case 1:
				if (Channel == 0 || Publication != 0 || Sequence == 0) return std::nullopt;
				return MessageOrder{RealtimeStateOrder{StateChannelId(Channel), RealtimeStateSequence(Sequence)}};
			case 2:
				if (Channel == 0 || Publication == 0 || Sequence == 0) return std::nullopt;
				return MessageOrder{RemoteEventOrder{
					StateChannelId(Channel), RemotePublicationId(Publication), RemoteEventSequence(Sequence)
				}};
			case 3:
				if (Channel != 0 || Publication != 0 || Sequence == 0) return std::nullopt;
				return MessageOrder{ReliableReplicationOrder{ReliableReplicationSequence(Sequence)}};
			default:
				return std::nullopt;
			}
		}

		std::optional<std::vector<std::byte>> EncodeFrame(const NetworkMessageIntent &Message) {
			std::size_t FrameBytes = 0;
			if (!CheckedAdd(AdapterEnvelopeBytes, Message.Payload().size(), FrameBytes) ||
				FrameBytes > static_cast<std::size_t>(k_cbMaxSteamNetworkingSocketsMessageSizeSend)) return std::nullopt;
			std::vector<std::byte> Result(FrameBytes);
			std::copy(AdapterMagic.begin(), AdapterMagic.end(), Result.begin());
			Result[4] = static_cast<std::byte>(AdapterEnvelopeVersion);
			Result[5] = static_cast<std::byte>(Message.Delivery());
			Result[6] = static_cast<std::byte>(Message.Traffic());
			Result[7] = static_cast<std::byte>(OrderKind(Message.Order()));
			const auto [Channel, Publication, Sequence] = OrderValues(Message.Order());
			WriteU64(std::span<std::byte, 8>(Result.data() + 8, 8), Channel);
			WriteU64(std::span<std::byte, 8>(Result.data() + 16, 8), Publication);
			WriteU64(std::span<std::byte, 8>(Result.data() + 24, 8), Sequence);
			std::copy(Message.Payload().begin(), Message.Payload().end(), Result.begin() + AdapterEnvelopeBytes);
			return Result;
		}

		std::string BoundedDiagnostic(const char *Text) {
			if (!Text) return {};
			std::size_t Length = 0;
			while (Length < k_cchSteamNetworkingMaxConnectionCloseReason && Text[Length] != '\0') ++Length;
			return std::string(Text, Length);
		}

		DisconnectReason MapRemoteDisconnect(int Reason, ESteamNetworkingConnectionState State) {
			if (Reason == ResourceExhaustionEndReason) return DisconnectReason::ResourceExhaustion;
			if (Reason == AuthenticationFailureEndReason) return DisconnectReason::AuthenticationFailure;
			if (Reason == ProtocolViolationEndReason || Reason == k_ESteamNetConnectionEnd_Remote_BadCrypt)
				return DisconnectReason::ProtocolViolation;
			if (Reason == IncompatibleVersionEndReason ||
				Reason == k_ESteamNetConnectionEnd_Remote_BadProtocolVersion)
				return DisconnectReason::IncompatibleVersion;
			if (Reason == k_ESteamNetConnectionEnd_Remote_Timeout ||
				Reason == k_ESteamNetConnectionEnd_Misc_Timeout) return DisconnectReason::Timeout;
			if (State == k_ESteamNetworkingConnectionState_ClosedByPeer &&
				Reason >= k_ESteamNetConnectionEnd_App_Min && Reason <= k_ESteamNetConnectionEnd_App_Max)
				return DisconnectReason::RemoteShutdown;
			return DisconnectReason::TransportFailure;
		}

		int BackendDisconnectReason(DisconnectReason Reason) {
			switch (Reason) {
			case DisconnectReason::LocalShutdown:
			case DisconnectReason::RemoteShutdown:
				return k_ESteamNetConnectionEnd_App_Generic;
			case DisconnectReason::ResourceExhaustion:
				return ResourceExhaustionEndReason;
			case DisconnectReason::ProtocolViolation:
				return ProtocolViolationEndReason;
			case DisconnectReason::IncompatibleVersion:
				return IncompatibleVersionEndReason;
			case DisconnectReason::AuthenticationFailure:
				return AuthenticationFailureEndReason;
			case DisconnectReason::Timeout:
			case DisconnectReason::TransportFailure:
				return k_ESteamNetConnectionEnd_AppException_Generic;
			}
			return k_ESteamNetConnectionEnd_AppException_Generic;
		}

		const char *BackendDisconnectDiagnostic(DisconnectReason Reason) {
			switch (Reason) {
			case DisconnectReason::LocalShutdown:
				return "Gargantuan local shutdown";
			case DisconnectReason::RemoteShutdown:
				return "Gargantuan remote shutdown";
			case DisconnectReason::Timeout:
				return "Gargantuan timeout";
			case DisconnectReason::AuthenticationFailure:
				return "Gargantuan authentication failure";
			case DisconnectReason::ProtocolViolation:
				return "Gargantuan protocol violation";
			case DisconnectReason::ResourceExhaustion:
				return "Gargantuan resource exhaustion";
			case DisconnectReason::TransportFailure:
				return "Gargantuan transport failure";
			case DisconnectReason::IncompatibleVersion:
				return "Gargantuan incompatible version";
			}
			return "Gargantuan connection closed";
		}

		int BoundedBackendBuffer(std::size_t Bytes) {
			constexpr std::size_t BackendMinimum = 4096;
			constexpr std::size_t BackendMaximum = 0x10000000;
			return static_cast<int>(std::clamp(Bytes, BackendMinimum, BackendMaximum));
		}

		std::optional<detail::ReliableServiceFeedback> ServiceFeedback(
			ConnectionId Id, const GargantuanReliableServiceSnapshot &Native) {
			const auto &Counters = Native.Counters;
			if (!Id.IsValid() || Counters.Invalid ||
				Counters.UniqueReliableStreamBytesAcked > Counters.UniqueReliableStreamBytesFirstSent ||
				Counters.StructuralPayloadBytesAcked > Counters.StructuralPayloadBytesFirstSent ||
				Counters.StructuralPayloadBytesFirstSent > Counters.UniqueReliableStreamBytesFirstSent ||
				Counters.StructuralPayloadBytesAcked > Counters.ReliablePayloadBytesAcked ||
				Counters.ReliablePayloadBytesAcked > Counters.UniqueReliableStreamBytesAcked) return {};
			ConnectionState State;
			if (Counters.Purged) State = ConnectionState::Closed;
			else if (Native.NativeState == k_ESteamNetworkingConnectionState_Connected) State = ConnectionState::Connected;
			else if (Native.NativeState == k_ESteamNetworkingConnectionState_Connecting ||
				Native.NativeState == k_ESteamNetworkingConnectionState_FindingRoute) State = ConnectionState::Connecting;
			else return {};
			auto Result = detail::ReliableServiceFeedback{Id, Native.ObservedAtMicroseconds,
				Counters.UniqueReliableStreamBytesFirstSent, Counters.UniqueReliableStreamBytesAcked,
				Counters.StructuralPayloadBytesFirstSent, Counters.StructuralPayloadBytesAcked,
				Counters.StructuralQualifiedActiveMicroseconds,
				Counters.StructuralCurrentDeficitByteMicroseconds,
				Counters.StructuralMaximumDeficitByteMicroseconds,
				Counters.StructuralActiveGrantBytes, Counters.StructuralActiveGrantFirstSentBytes,
				Counters.StructuralActiveSinceMicroseconds,
				Counters.StructuralActiveGrantStartedAtMicroseconds, Counters.StructuralServiceFailed,
				Counters.ReliablePayloadBytesAcked, Counters.ReliableStreamBytesRetransmitted,
				Native.PendingReliableStreamBytes, Native.SentUnackedReliableStreamBytes, State,
				Counters.AttributedRetirementSequence, Counters.ActiveAttributedRetirementToken,
				Counters.ActiveAttributedMessageNumber, Counters.LastAttributedRetirementToken,
				Counters.LastAttributedRetirementMessageNumber, Counters.LastAttributedRetiredPayloadBytes};
			Result.StructuralGrantFirstSendAtMicroseconds = Counters.StructuralGrantFirstSendAtMicroseconds;
			Result.OrdinaryPayloadBytesFirstSent = Counters.OrdinaryPayloadBytesFirstSent;
			Result.ProtectedOrdinaryEverFailed = Counters.ProtectedOrdinaryEverFailed;
			Result.ProtectedOrdinaryActiveDeadlineFailed = Counters.ProtectedOrdinaryActiveDeadlineFailed;
			Result.ProtectedOrdinaryEvidenceInvalid = Counters.ProtectedOrdinaryEvidenceInvalid;
			Result.QualifiedOrdinaryRegisteredMessages = Counters.QualifiedOrdinaryRegisteredMessages;
			Result.QualifiedOrdinaryCompletedMessages = Counters.QualifiedOrdinaryCompletedMessages;
			Result.QualifiedOrdinaryPendingMessages = Counters.QualifiedOrdinaryPendingMessages;
			Result.QualifiedOrdinaryMaximumLatencyMicroseconds = Counters.QualifiedOrdinaryMaximumLatencyMicroseconds;
			Result.QualifiedOrdinaryEverFailed = Counters.QualifiedOrdinaryEverFailed;
			Result.QualifiedOrdinaryLastCompletedFailed = Counters.QualifiedOrdinaryLastCompletedFailed;
			Result.QualifiedOrdinaryActiveDeadlineFailed = Counters.QualifiedOrdinaryActiveDeadlineFailed;
			Result.QualifiedOrdinaryEvidenceInvalid = Counters.QualifiedOrdinaryEvidenceInvalid;
			Result.QualifiedOrdinaryFailureSequence = Counters.QualifiedOrdinaryFailureSequence;
			Result.QualifiedOrdinaryFailurePhase = Counters.QualifiedOrdinaryFailurePhase;
			Result.QualifiedOrdinaryFailureMessageNumber = Counters.QualifiedOrdinaryFailureMessageNumber;
			Result.QualifiedOrdinaryFailureAcceptedAtMicroseconds = Counters.QualifiedOrdinaryFailureAcceptedAtMicroseconds;
			Result.QualifiedOrdinaryFailureCompletedAtMicroseconds = Counters.QualifiedOrdinaryFailureCompletedAtMicroseconds;
			Result.QualifiedOrdinaryFailureExpectedBytes = Counters.QualifiedOrdinaryFailureExpectedBytes;
			Result.QualifiedOrdinaryFailureFirstSentBytes = Counters.QualifiedOrdinaryFailureFirstSentBytes;
			Result.NativePacketsSent = Counters.NativePacketsSent;
			Result.NativePacketBytesSent = Counters.NativePacketBytesSent;
			Result.NativeMaximumPacketBytes = Counters.NativeMaximumPacketBytes;
			Result.StructuralGrantCompletedAtMicroseconds = Counters.StructuralGrantCompletedAtMicroseconds;
			Result.StructuralCompletedGrantSequence = Counters.StructuralCompletedGrantSequence;
			Result.StructuralLastCompletedGrantToken = Counters.StructuralLastCompletedGrantToken;
			Result.StructuralLastCompletedGrantBytes = Counters.StructuralLastCompletedGrantBytes;
			Result.StructuralLastCompletedGrantActivatedAtMicroseconds =
				Counters.StructuralLastCompletedGrantActivatedAtMicroseconds;
			Result.StructuralLastCompletedGrantFirstSendAtMicroseconds =
				Counters.StructuralLastCompletedGrantFirstSendAtMicroseconds;
			Result.StructuralLastCompletedGrantCompletedAtMicroseconds =
				Counters.StructuralLastCompletedGrantCompletedAtMicroseconds;
			Result.StructuralLastCompletedGrantMaximumRunningDeficitByteMicroseconds =
				Counters.StructuralLastCompletedGrantMaximumRunningDeficitByteMicroseconds;
			Result.StructuralLastCompletedGrantFailed = Counters.StructuralLastCompletedGrantFailed;
			Result.StructuralCompletionServiceFailed = Counters.StructuralCompletionServiceFailed;
			Result.StructuralLastCompletedCompletionFailed = Counters.StructuralLastCompletedCompletionFailed;
			Result.StructuralCompletionEvidenceInvalid = Counters.StructuralCompletionEvidenceInvalid;
			Result.LastCompletedInitialTrace = Counters.LastCompletedInitialTrace;
			Result.StructuralMaximumFiniteShortfallByteMicroseconds =
				Counters.StructuralMaximumFiniteShortfallByteMicroseconds;
			Result.LastCompletedStructuralSegmentEventCount =
				Counters.LastCompletedStructuralSegmentEventCount;
			for (std::size_t Index = 0; Index < Result.LastCompletedStructuralSegmentEventCount; ++Index)
				Result.LastCompletedStructuralSegmentEvents[Index] = {
					Counters.LastCompletedStructuralSegmentEvents[Index].AtMicroseconds,
					Counters.LastCompletedStructuralSegmentEvents[Index].PayloadBytes};
			return Result;
		}
	}

	struct GameNetworkingSocketsTransport::Impl {
		struct ConnectionRecord {
			HSteamNetConnection Handle = k_HSteamNetConnection_Invalid;
			ConnectionState State = ConnectionState::Connecting;
			NetworkStatistics Statistics;
			bool FundedAckPolicyConfigured = false;
			std::shared_ptr<detail::OrdinaryServicePolicy> OrdinaryPolicy;
			bool OrdinaryPolicyInvalid = false;
			std::uint64_t NativeTerminalGeneration = 0;
			std::optional<DisconnectInfo> ClosingInformation;
			std::optional<TransportServerPublicKey> AuthenticatedServerKey;
		};

		explicit Impl(GameNetworkingSocketsTransportConfiguration Value) : Configuration(std::move(Value)) {}

		GameNetworkingSocketsTransportConfiguration Configuration;
		bool Started = false;
		bool RetainServiceTerminals = false;
		bool OwnsGlobalReference = false;
		bool NativeWorkerConfigured = false;
		bool RequireServerIdentity = false;
		std::optional<TransportServerPublicKey> ExpectedServerPublicKey;
		std::optional<TransportServerPublicKey> ServerPublicKey;
		// Serializes explicit close/Stop while either operation releases the
		// adapter mutex for a bounded native worker wait. GNS callbacks never
		// acquire this mutex.
		std::mutex LifecycleMutex;
		bool Stopping = false;
		TransportRole Role = TransportRole::Client;
		TransportEndpoint Endpoint;
		NetworkLimits Limits;
		HSteamListenSocket Listener = k_HSteamListenSocket_Invalid;
		std::unordered_map<ConnectionId, ConnectionRecord> Connections;
		std::unordered_map<HSteamNetConnection, ConnectionId> BackendConnections;
		std::vector<std::uint32_t> Generations{0};
		// One final snapshot per allocated slot, replaced on generation reuse.
		// No history growth under reconnect churn, and no live counter duplication.
		std::vector<std::optional<detail::ReliableServiceFeedback>> TerminalFeedback{1};
		std::deque<std::uint32_t> FreeSlots;
		std::deque<TransportEvent> Events;
		std::size_t PendingReceiveBytes = 0;
		ConnectionId NextReceiver;

		void Observe(ConnectionId Id, const char *Stage, std::span<const std::byte> Payload = {},
			int Delivery = -1, int Traffic = -1, std::int64_t Number = -1,
			std::int64_t ReceiveAgeUs = -1, int Result = -1,
			const SteamNetConnectionRealTimeStatus_t *KnownStatus = nullptr,
			bool SampleBackend = true) const noexcept {
			const auto *Sink = detail::ActiveGnsService;
			if (!Sink || !Sink->Record) return;
			if (Sink->Interested && !Sink->Interested(Sink->Context, Stage, Payload)) return;
			const auto Iterator = Connections.find(Id);
			if (Iterator == Connections.end()) return;
			detail::GnsServiceRecord Value{.Stage = Stage, .Connection = Id,
				.Nanoseconds = runtime_detail::PublicationLatencyNow(), .MessageNumber = Number,
				.ReceiveAgeUs = ReceiveAgeUs};
			Value.Role = static_cast<int>(Role); Value.Delivery = Delivery; Value.Traffic = Traffic;
			Value.Bytes = static_cast<std::uint32_t>(Payload.size()); Value.Result = Result;
			SteamNetConnectionRealTimeStatus_t SampledStatus{};
			if (SampleBackend && !KnownStatus &&
				SteamAPI_ISteamNetworkingSockets_GetConnectionRealTimeStatus(
					GlobalState().Interface, Iterator->second.Handle, &SampledStatus, 0, nullptr) == k_EResultOK)
				KnownStatus = &SampledStatus;
			if (KnownStatus) {
				Value.PendingReliable = KnownStatus->m_cbPendingReliable;
				Value.UnackedReliable = KnownStatus->m_cbSentUnackedReliable;
				Value.PendingUnreliable = KnownStatus->m_cbPendingUnreliable;
				Value.QueueUs = KnownStatus->m_usecQueueTime;
				Value.Rate = KnownStatus->m_nSendRateBytesPerSecond;
				Value.OutBytesPerSecond = KnownStatus->m_flOutBytesPerSec;
				Value.InBytesPerSecond = KnownStatus->m_flInBytesPerSec;
				Value.Ping = KnownStatus->m_nPing;
			}
			if (SampleBackend) {
				auto ReadConfig = [&](ESteamNetworkingConfigValue Key) {
					std::int32_t Setting = -1; std::size_t Size = sizeof(Setting);
					ESteamNetworkingConfigDataType Type{};
					const auto Result = SteamAPI_ISteamNetworkingUtils_GetConfigValue(SteamNetworkingUtils(),
						Key, k_ESteamNetworkingConfig_Connection, Iterator->second.Handle, &Type, &Setting, &Size);
					return Result > 0 && Type == k_ESteamNetworkingConfig_Int32 && Size == sizeof(Setting) ? Setting : -1;
				};
				Value.RateMin = ReadConfig(k_ESteamNetworkingConfig_SendRateMin);
				Value.RateMax = ReadConfig(k_ESteamNetworkingConfig_SendRateMax);
				Value.SendBuffer = ReadConfig(k_ESteamNetworkingConfig_SendBufferSize);
			}
			Sink->Record(Sink->Context, Value, Payload);
		}

		static void StatusChanged(SteamNetConnectionStatusChangedCallback_t *Information) {
			if (!Information) return;
			auto &Global = GlobalState();
			std::lock_guard Lock(Global.Mutex);
			void *Owner = nullptr;
			if (const auto Connection = Global.ConnectionOwners.find(Information->m_hConn);
				Connection != Global.ConnectionOwners.end()) Owner = Connection->second;
			else if (const auto ListenerOwner = Global.ListenerOwners.find(Information->m_info.m_hListenSocket);
				ListenerOwner != Global.ListenerOwners.end()) Owner = ListenerOwner->second;
			if (Owner) static_cast<Impl *>(Owner)->OnStatusChanged(*Information);
		}

		bool AcquireGlobal() {
			auto &Global = GlobalState();
			if (Global.ExclusivePooledOwner ||
				((Configuration.RequireExclusivePooledDomain || RequireServerIdentity) && Global.ReferenceCount)) return false;
			if (Global.ReferenceCount == 0) {
				SteamNetworkingErrMsg Error{};
				if (!GameNetworkingSockets_Init(nullptr, Error)) return false;
				Global.Interface = SteamNetworkingSockets();
				if (!Global.Interface) {
					GameNetworkingSockets_Kill();
					return false;
				}
			}
			if (Global.ReferenceCount == std::numeric_limits<std::uint32_t>::max()) return false;
			++Global.ReferenceCount;
			OwnsGlobalReference = true;
			if (Configuration.RequireExclusivePooledDomain || RequireServerIdentity)
				Global.ExclusivePooledOwner = this;
			return true;
		}

		void ReleaseGlobal() {
			if (!OwnsGlobalReference) return;
			auto &Global = GlobalState();
			OwnsGlobalReference = false;
			if (Global.ExclusivePooledOwner == this) Global.ExclusivePooledOwner = nullptr;
			ServerPublicKey.reset();
			RequireServerIdentity = false;
			ExpectedServerPublicKey.reset();
			if (--Global.ReferenceCount == 0) {
				Global.ConnectionOwners.clear();
				Global.ListenerOwners.clear();
				GameNetworkingSockets_Kill();
				Global.Interface = nullptr;
			}
		}

		std::optional<ConnectionId> AllocateConnection(HSteamNetConnection Handle) {
			if (Connections.size() >= Configuration.MaximumConnections) return std::nullopt;
			ConnectionId Id;
			while (!FreeSlots.empty()) {
				const auto Slot = FreeSlots.front();
				FreeSlots.pop_front();
				if (Generations[Slot] == std::numeric_limits<std::uint32_t>::max()) continue;
				Id = {Slot, ++Generations[Slot]};
				break;
			}
			if (!Id.IsValid()) {
				if (Generations.size() > Configuration.MaximumConnections) return std::nullopt;
				const auto Slot = static_cast<std::uint32_t>(Generations.size());
				Generations.push_back(1);
				Id = {Slot, 1};
			}
			ConnectionRecord Record;
			if (TerminalFeedback.size() < Generations.size()) TerminalFeedback.resize(Generations.size());
			TerminalFeedback[Id.Slot].reset();
			Record.Handle = Handle;
			Record.Statistics.BytesSent = 0;
			Record.Statistics.BytesReceived = 0;
			Record.Statistics.MessagesSent = 0;
			Record.Statistics.MessagesReceived = 0;
			Connections.emplace(Id, std::move(Record));
			BackendConnections.emplace(Handle, Id);
			GlobalState().ConnectionOwners[Handle] = this;
			return Id;
		}

		void ReleaseConnection(ConnectionId Id, HSteamNetConnection Handle) {
			GlobalState().ConnectionOwners.erase(Handle);
			BackendConnections.erase(Handle);
			Connections.erase(Id);
			if (Id.Slot < Generations.size() && Generations[Id.Slot] == Id.Generation &&
				Id.Generation != std::numeric_limits<std::uint32_t>::max() && !RetainServiceTerminals) FreeSlots.push_back(Id.Slot);
		}

		bool QueueEvent(TransportEvent Event) {
			if (const auto *Message = std::get_if<ReceivedMessageEvent>(&Event)) {
				const auto Reserved = static_cast<std::size_t>(Configuration.MaximumConnections) * 5;
				if (Events.size() >= Configuration.MaximumPendingEvents - Reserved) return false;
				std::size_t NewBytes = 0;
				if (!CheckedAdd(PendingReceiveBytes, Message->Payload.size(), NewBytes) ||
					NewBytes > Configuration.MaximumPendingReceiveBytes) return false;
				PendingReceiveBytes = NewBytes;
			}
			if (Events.size() >= Configuration.MaximumPendingEvents) return false;
			Events.push_back(std::move(Event));
			return true;
		}

		void RemoveConnectionMessageEvents(ConnectionId Id) {
			std::erase_if(Events, [&](const TransportEvent &Event) {
				const auto *Message = std::get_if<ReceivedMessageEvent>(&Event);
				if (!Message || Message->Connection != Id) return false;
				PendingReceiveBytes -= Message->Payload.size();
				return true;
			});
		}

		bool CompleteClose(ConnectionId Id, const GargantuanReliableServiceSnapshot &Final) {
			const auto Iterator = Connections.find(Id);
			if (Iterator == Connections.end() || Iterator->second.State != ConnectionState::Closing ||
				!Final.Counters.Purged) return false;
			auto &Record = Iterator->second;
			TerminalFeedback[Id.Slot] = ServiceFeedback(Id, Final);
			if (TerminalFeedback[Id.Slot] && Record.OrdinaryPolicyInvalid)
				TerminalFeedback[Id.Slot]->ProtectedOrdinaryEvidenceInvalid = true;
			// A purged but invalid receipt is terminal failure evidence, never a drain.
			if (RetainServiceTerminals && !TerminalFeedback[Id.Slot])
				TerminalFeedback[Id.Slot] = detail::ReliableServiceFeedback{
					.Connection = Id, .ObservedAtMicroseconds = Final.ObservedAtMicroseconds,
					.State = ConnectionState::Closed, .CountersValid = false};
			const auto Handle = Record.Handle;
			QueueEvent(ConnectionStateEvent{Id, ConnectionState::Closing, ConnectionState::Closed, Record.ClosingInformation->Reason});
			QueueEvent(DisconnectedEvent{Id, *Record.ClosingInformation});
			ReleaseConnection(Id, Handle);
			return true;
		}

		bool ReconcileClose(ConnectionId Id) {
			const auto Iterator = Connections.find(Id);
			if (Iterator == Connections.end() || Iterator->second.State != ConnectionState::Closing ||
				!Iterator->second.NativeTerminalGeneration || !GlobalState().Interface) return false;
			GargantuanReliableServiceSnapshot Final;
			if (!SteamNetworkingSocketsLib::GargantuanTakeNativeTerminalFeedback(
				GlobalState().Interface, Iterator->second.Handle,
				Iterator->second.NativeTerminalGeneration, Final)) return false;
			return CompleteClose(Id, Final);
		}

		void CloseConnection(ConnectionId Id, DisconnectInfo Information, bool NotifyBackend) {
			const auto Iterator = Connections.find(Id);
			if (Iterator == Connections.end()) return;
			if (Iterator->second.State == ConnectionState::Closing ||
				Iterator->second.State == ConnectionState::Closed) return;
			if (const auto *Sink = detail::ActiveGnsService; Sink && Sink->Closed)
				Sink->Closed(Sink->Context, Id, Information.Diagnostic.c_str());
			const auto Handle = Iterator->second.Handle;
			const auto Previous = Iterator->second.State;
			RemoveConnectionMessageEvents(Id);
			QueueEvent(ConnectionStateEvent{Id, Previous, ConnectionState::Closing});
			Iterator->second.State = ConnectionState::Closing;
			Iterator->second.ClosingInformation = std::move(Information);
			const auto Reason = Iterator->second.ClosingInformation->Reason;
			const auto NativeTerminalGeneration = Iterator->second.NativeTerminalGeneration;
			if (GlobalState().Interface) {
				GargantuanReliableServiceSnapshot Final;
				const bool Closed = SteamNetworkingSocketsLib::GargantuanCloseWithReliableServiceFeedback(
					GlobalState().Interface, Handle,
					NotifyBackend ? BackendDisconnectReason(Reason) : 0,
					NotifyBackend ? BackendDisconnectDiagnostic(Reason) : nullptr, Final);
				if (NativeTerminalGeneration) {
					(void)ReconcileClose(Id); // Exact generation, even if Close already purged.
					return;
				}
				if (Closed && Final.Counters.Purged) (void)CompleteClose(Id, Final);
			}
		}

		void FailConnection(ConnectionId Id, DisconnectReason Reason, std::string Diagnostic) {
			DisconnectInfo Information{Reason, std::move(Diagnostic)};
			if (!Information.IsValid()) Information = {Reason, "GameNetworkingSockets transport failure"};
			CloseConnection(Id, std::move(Information), true);
		}

		void OnStatusChanged(const SteamNetConnectionStatusChangedCallback_t &Information) {
			if (!Started || Stopping) return;
			auto IdIterator = BackendConnections.find(Information.m_hConn);
			if (Information.m_info.m_eState == k_ESteamNetworkingConnectionState_Connecting &&
				IdIterator == BackendConnections.end()) {
				if (Role != TransportRole::Server || Information.m_info.m_hListenSocket != Listener) return;
				if (Events.size() > Configuration.MaximumPendingEvents - 5) {
					SteamAPI_ISteamNetworkingSockets_CloseConnection(
						GlobalState().Interface,
						Information.m_hConn,
						ResourceExhaustionEndReason,
						"Gargantuan lifecycle event limit reached",
						false
					);
					return;
				}
				auto Id = AllocateConnection(Information.m_hConn);
				if (!Id) {
					SteamAPI_ISteamNetworkingSockets_CloseConnection(
						GlobalState().Interface,
						Information.m_hConn,
						ResourceExhaustionEndReason,
						"Gargantuan connection limit reached",
						false
					);
					return;
				}
				if (!QueueEvent(ConnectionStateEvent{*Id, ConnectionState::Connecting, ConnectionState::Authenticating}) ||
					SteamAPI_ISteamNetworkingSockets_AcceptConnection(
						GlobalState().Interface, Information.m_hConn
					) != k_EResultOK) {
					FailConnection(*Id, DisconnectReason::TransportFailure, "Unable to accept GNS connection");
				} else Connections.find(*Id)->second.State = ConnectionState::Authenticating;
				return;
			}
			if (IdIterator == BackendConnections.end()) return;
			const auto Id = IdIterator->second;
			auto Connection = Connections.find(Id);
			if (Connection == Connections.end()) return;
			switch (Information.m_info.m_eState) {
			case k_ESteamNetworkingConnectionState_Connected:
				if (Connection->second.State == ConnectionState::Connecting) {
					QueueEvent(ConnectionStateEvent{Id, ConnectionState::Connecting, ConnectionState::Authenticating});
					Connection->second.State = ConnectionState::Authenticating;
				}
			if (Connection->second.State == ConnectionState::Authenticating) {
				if (ExpectedServerPublicKey) {
					SteamNetworkingSocketsLib::GargantuanServerPublicKey Actual{};
					if (!SteamNetworkingSocketsLib::GargantuanReadAuthenticatedServerKey(
						GlobalState().Interface, Information.m_hConn, Actual) ||
						!std::equal(Actual.begin(), Actual.end(),
							reinterpret_cast<const std::uint8_t *>(ExpectedServerPublicKey->data()))) {
						FailConnection(Id, DisconnectReason::AuthenticationFailure,
							"Pinned GNS server identity mismatch");
						return;
					}
					TransportServerPublicKey Key{};
					std::memcpy(Key.data(), Actual.data(), Actual.size());
					Connection->second.AuthenticatedServerKey = Key;
				}
				if (Configuration.EnableNativeEgressWorker) {
					std::uint64_t Generation = 0;
					if (!SteamNetworkingSocketsLib::GargantuanConfigureNativeEgress(
						GlobalState().Interface, Information.m_hConn, true, &Generation,
						Configuration.EnableNativeDataArbitration) || !Generation) {
						FailConnection(Id, DisconnectReason::ResourceExhaustion,
							"Native egress connection generation unavailable");
						return;
					}
					Connection = Connections.find(Id);
					if (Connection == Connections.end()) return;
					Connection->second.NativeTerminalGeneration = Generation;
				}
				QueueEvent(ConnectionStateEvent{Id, ConnectionState::Authenticating, ConnectionState::Connected});
					Connection->second.State = ConnectionState::Connected;
				}
				break;
			case k_ESteamNetworkingConnectionState_ClosedByPeer:
			case k_ESteamNetworkingConnectionState_ProblemDetectedLocally: {
				const auto Reason = MapRemoteDisconnect(Information.m_info.m_eEndReason, Information.m_info.m_eState);
				auto Diagnostic = BoundedDiagnostic(Information.m_info.m_szEndDebug);
				if (Diagnostic.empty()) Diagnostic = "GameNetworkingSockets connection ended";
				CloseConnection(Id, {Reason, std::move(Diagnostic)}, false);
				break;
			}
			default:
				break;
			}
		}

		std::optional<ReceivedMessageEvent> DecodeMessage(ConnectionId Id, SteamNetworkingMessage_t &Message) {
			if (Message.m_cbSize <= static_cast<int>(AdapterEnvelopeBytes) || !Message.m_pData) return std::nullopt;
			const auto FrameBytes = static_cast<std::size_t>(Message.m_cbSize);
			if (FrameBytes > static_cast<std::size_t>(k_cbMaxSteamNetworkingSocketsMessageSizeSend)) return std::nullopt;
			const auto Frame = std::span(static_cast<const std::byte *>(Message.m_pData), FrameBytes);
			if (!std::equal(AdapterMagic.begin(), AdapterMagic.end(), Frame.begin()) ||
				std::to_integer<std::uint8_t>(Frame[4]) != AdapterEnvelopeVersion) return std::nullopt;
			const auto Delivery = static_cast<DeliveryMode>(std::to_integer<std::uint8_t>(Frame[5]));
			const auto Traffic = static_cast<TrafficClass>(std::to_integer<std::uint8_t>(Frame[6]));
			const auto Kind = std::to_integer<std::uint8_t>(Frame[7]);
			if (!IsValidDeliveryMode(Delivery) || !IsValidTrafficClass(Traffic)) return std::nullopt;
			const bool BackendReliable = (Message.m_nFlags & k_nSteamNetworkingSend_Reliable) != 0;
			if (BackendReliable != (Delivery == DeliveryMode::ReliableOrdered)) return std::nullopt;
			auto Order = DecodeOrder(
				Kind,
				ReadU64(std::span<const std::byte, 8>(Frame.data() + 8, 8)),
				ReadU64(std::span<const std::byte, 8>(Frame.data() + 16, 8)),
				ReadU64(std::span<const std::byte, 8>(Frame.data() + 24, 8))
			);
			if (!Order) return std::nullopt;
			const auto PayloadBytes = FrameBytes - AdapterEnvelopeBytes;
			const auto MessageLimit = Delivery == DeliveryMode::ReliableOrdered
				? Limits.MaximumReliableMessageBytes : Limits.MaximumUnreliableMessageBytes;
			if (PayloadBytes == 0 || PayloadBytes > MessageLimit ||
				PayloadBytes > Limits.MaximumDecodedMessageBytes ||
				PayloadBytes > Limits.MaximumReceiveBytesPerTick) return std::nullopt;
			// Validate the owning variant. Converting an event lvalue here
			// would allocate and copy its entire payload a second time.
			TransportEvent Result = ReceivedMessageEvent{
				.Connection = Id,
				.Delivery = Delivery,
				.Traffic = Traffic,
				.Order = std::move(*Order),
				.Payload = std::vector<std::byte>(Frame.begin() + AdapterEnvelopeBytes, Frame.end()),
			};
			if (!IsValidTransportEvent(Result, Limits)) return std::nullopt;
			return std::get<ReceivedMessageEvent>(std::move(Result));
		}

		void DrainMessages(ConnectionId Id, std::size_t &Remaining) {
			auto Connection = Connections.find(Id);
			if (Connection == Connections.end() || Connection->second.State != ConnectionState::Connected) return;
			std::uint32_t Count = 0;
			std::size_t Bytes = 0;
			while (Remaining && Count < Limits.MaximumMessagesPerTick && Bytes < Limits.MaximumReceiveBytesPerTick) {
				SteamNetworkingMessage_t *Message = nullptr;
				const auto Result = SteamAPI_ISteamNetworkingSockets_ReceiveMessagesOnConnection(
					GlobalState().Interface,
					Connection->second.Handle,
					&Message,
					1
				);
				if (Result == 0) break;
				if (Result < 0 || !Message) {
					FailConnection(Id, DisconnectReason::TransportFailure, "GNS receive operation failed");
					break;
				}
				const auto Release = [](SteamNetworkingMessage_t *Value) noexcept { Value->Release(); };
				std::unique_ptr<SteamNetworkingMessage_t, decltype(Release)> Owner(Message, Release);
				--Remaining; // Charge even a rejected message before decoding.
				// Disabled observers read no extra clocks. Selection peeks only the
				// fixed adapter/RPC prefix before DecodeMessage copies the payload.
				// The steady timestamp is after ReceiveMessagesOnConnection and
				// those fixed checks, not the earlier OS or fragment arrival time.
				if (Message->m_pData && Message->m_cbSize >= static_cast<int>(AdapterEnvelopeBytes + 32)) {
					const auto Payload = std::span(static_cast<const std::byte *>(Message->m_pData),
						static_cast<std::size_t>(Message->m_cbSize)).subspan(AdapterEnvelopeBytes);
					if (runtime_detail::PublicationRpcNativeReceiveSelected(Id, Payload)) {
						const auto DequeuedAt = runtime_detail::PublicationLatencyNow();
						const auto NativeNow = SteamAPI_ISteamNetworkingUtils_GetLocalTimestamp(SteamNetworkingUtils());
						const auto ReadyAge = Message->m_usecTimeReceived > 0 && NativeNow >= Message->m_usecTimeReceived
							? NativeNow - Message->m_usecTimeReceived : -1;
						const auto AgeSampleEnded = runtime_detail::PublicationLatencyNow();
						runtime_detail::RecordPublicationRpcNativeReceive(Id, Payload, DequeuedAt, AgeSampleEnded,
							ReadyAge, Events.size(), Message->m_nMessageNumber);
					}
				}
				auto Event = DecodeMessage(Id, *Message);
				// The farm-only publication sink records the first polled native
				// receive before GameSession dispatch, without retaining a payload.
				if (Event && Role == TransportRole::Client)
					runtime_detail::RecordPublicationPacket("ClientNativeReceive", Id, Event->Payload);
				if (Event && detail::ActiveGnsService) Observe(Id, "GnsReceive", Event->Payload,
					static_cast<int>(Event->Delivery), static_cast<int>(Event->Traffic), Message->m_nMessageNumber,
					SteamAPI_ISteamNetworkingUtils_GetLocalTimestamp(SteamNetworkingUtils()) - Message->m_usecTimeReceived);
				Owner.reset();
				if (!Event) {
					FailConnection(Id, DisconnectReason::ProtocolViolation, "Malformed GNS adapter message");
					break;
				}
				const auto PayloadBytes = Event->Payload.size();
				if (PayloadBytes > Limits.MaximumReceiveBytesPerTick - Bytes || !QueueEvent(std::move(*Event))) {
					FailConnection(Id, DisconnectReason::ResourceExhaustion, "GNS receive queue limit reached");
					break;
				}
				Connection = Connections.find(Id);
				if (Connection == Connections.end()) break;
				Bytes += PayloadBytes;
				++Count;
				SaturatingAdd(*Connection->second.Statistics.MessagesReceived, 1);
				SaturatingAdd(*Connection->second.Statistics.BytesReceived, PayloadBytes);
			}
		}
	};

	bool IsConcreteGnsEndpoint(const TransportEndpoint &Endpoint) {
		SteamNetworkingIPAddr Address;
		Address.Clear();
		if (!Endpoint.IsValid() || !SteamAPI_SteamNetworkingIPAddr_ParseString(&Address, Endpoint.Host.c_str()) || Address.m_port)
			return false;
		if (Address.IsIPv4()) return Address.GetIPv4() != 0;
		return !Address.IsIPv6AllZeros();
	}

	bool GameNetworkingSocketsTransportConfiguration::IsValid() const {
		if (EnableNativeDataArbitration && !EnableNativeEgressWorker) return false;
		if (EnableNativeEgressWorker && !RequireExclusivePooledDomain) return false;
		if (EnableNativeEgressWorker &&
			MaximumConnections > ReliableServiceProfile::PooledService().MaximumConnections) return false;
		if (SendRate && (*SendRate == 0 || *SendRate > static_cast<std::uint32_t>(std::numeric_limits<int>::max()))) return false;
		if (MaximumConnections == 0 || MaximumConnections > NativeMaximumGnsConnections ||
			MaximumPendingEvents == 0 || MaximumPendingEvents > NativeMaximumGnsPendingEvents ||
			MaximumPendingReceiveBytes == 0 ||
			MaximumPendingReceiveBytes > NativeMaximumGnsPendingReceiveBytes) return false;
		return MaximumConnections <= MaximumPendingEvents / 5;
	}

	GameNetworkingSocketsTransport::GameNetworkingSocketsTransport(
		GameNetworkingSocketsTransportConfiguration Configuration
	) : State(std::make_unique<Impl>(std::move(Configuration))) {}

	GameNetworkingSocketsTransport::~GameNetworkingSocketsTransport() {
		if (!State) return;
		if (State->Started) {
			(void)Stop({DisconnectReason::LocalShutdown, "Transport destroyed"});
			// A timed-out native OS call still owns the GNS instance and callback
			// target. Keep them alive rather than deleting referenced state.
			if (State->Started) (void)State.release();
		}
	}

	TransportOperationResult GameNetworkingSocketsTransport::Start(
		const TransportStartConfiguration &Configuration
	) {
		auto &Global = GlobalState();
		std::lock_guard Lock(Global.Mutex);
		if (State->Started) return Operation(TransportOperationStatus::InvalidState);
		if (!State->Connections.empty() || !State->Events.empty())
			return Operation(TransportOperationStatus::InvalidState);
		if (!State->Configuration.IsValid() || !Configuration.IsValid())
			return Operation(TransportOperationStatus::MessageRejected);
		if (!Configuration.OpaqueHandshakeMaterial.empty())
			return Operation(TransportOperationStatus::MessageRejected);
		State->RequireServerIdentity = Configuration.RequireServerIdentity;
		State->ExpectedServerPublicKey = Configuration.ExpectedServerPublicKey;
		SteamNetworkingIPAddr Address;
		Address.Clear();
		if (!SteamAPI_SteamNetworkingIPAddr_ParseString(&Address, Configuration.Endpoint.Host.c_str()))
			return Operation(TransportOperationStatus::MessageRejected);
		Address.m_port = Configuration.Endpoint.Port;
		if (Global.ExclusivePooledOwner ||
			((State->Configuration.RequireExclusivePooledDomain || Configuration.RequireServerIdentity) && Global.ReferenceCount))
			return TerminalOperation(TransportOperationStatus::InvalidState,
				{DisconnectReason::TransportFailure,
				 "[Network:GNS] Exclusive pooled execution domain conflicts with an active adapter"});
		if (!State->AcquireGlobal()) return TerminalOperation(
			TransportOperationStatus::TransportFailure,
			{DisconnectReason::TransportFailure, "Unable to initialize GameNetworkingSockets"}
		);
		// Every post-acquisition exit, including an allocation exception, must
		// return the process lease and close any native handle not yet committed
		// to an active adapter. The existing global mutex also serializes callbacks.
		struct StartRollback {
			Impl &Adapter;
			GlobalGnsState &Global;
			HSteamNetConnection PendingHandle = k_HSteamNetConnection_Invalid;
			bool Committed = false;
			~StartRollback() {
				if (Committed) return;
				const bool PendingOwned = std::any_of(Adapter.Connections.begin(), Adapter.Connections.end(),
					[&](const auto &Entry) { return Entry.second.Handle == PendingHandle; });
				if (PendingHandle != k_HSteamNetConnection_Invalid && !PendingOwned && Global.Interface)
					SteamAPI_ISteamNetworkingSockets_CloseConnection(Global.Interface, PendingHandle,
						ResourceExhaustionEndReason, "Adapter startup failed", false);
				for (const auto &[Id, Record] : Adapter.Connections) {
					(void)Id;
					Global.ConnectionOwners.erase(Record.Handle);
					if (Global.Interface) SteamAPI_ISteamNetworkingSockets_CloseConnection(Global.Interface,
						Record.Handle, ResourceExhaustionEndReason, "Adapter startup failed", false);
				}
				Adapter.Connections.clear();
				Adapter.BackendConnections.clear();
				if (Adapter.Listener != k_HSteamListenSocket_Invalid) {
					Global.ListenerOwners.erase(Adapter.Listener);
					if (Global.Interface) SteamAPI_ISteamNetworkingSockets_CloseListenSocket(Global.Interface, Adapter.Listener);
					Adapter.Listener = k_HSteamListenSocket_Invalid;
				}
				if (Adapter.NativeWorkerConfigured && Global.Interface) {
					(void)SteamNetworkingSocketsLib::GargantuanConfigureNativeEgressWorkers(
						Global.Interface, false, 0);
					Adapter.NativeWorkerConfigured = false;
				}
				Adapter.ReleaseGlobal();
			}
		} Rollback{*State, Global};
		if (State->Configuration.EnableNativeEgressWorker) {
			if (!SteamNetworkingSocketsLib::GargantuanConfigureNativeEgressWorkers(Global.Interface, true, 4))
				return TerminalOperation(TransportOperationStatus::TransportFailure,
					{DisconnectReason::TransportFailure,
					 "[Network:GNS] Unable to start bounded native egress workers"});
			State->NativeWorkerConfigured = true;
		}
		State->Role = Configuration.Role;
		State->Endpoint = Configuration.Endpoint;
		State->Limits = Configuration.AdvertisedLimits;
		if (Configuration.RequireServerIdentity) {
			SteamNetworkingSocketsLib::GargantuanServerPublicKey Actual{};
			if (!SteamNetworkingSocketsLib::GargantuanEnableServerIdentity(Global.Interface, Actual))
				return TerminalOperation(TransportOperationStatus::TransportFailure,
					{DisconnectReason::TransportFailure, "Unable to establish GNS server identity"});
			TransportServerPublicKey Key{};
			std::memcpy(Key.data(), Actual.data(), Actual.size());
			State->ServerPublicKey = Key;
		}

		std::array<SteamNetworkingConfigValue_t, 6> Options;
		int OptionCount = 4;
		Options[0].SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged,
			reinterpret_cast<void *>(Impl::StatusChanged));
		Options[1].SetInt32(k_ESteamNetworkingConfig_SendBufferSize,
			BoundedBackendBuffer(State->Limits.MaximumQueuedReliableBytes));
		Options[2].SetInt32(k_ESteamNetworkingConfig_RecvBufferSize,
			BoundedBackendBuffer(State->Configuration.MaximumPendingReceiveBytes));
		Options[3].SetInt32(k_ESteamNetworkingConfig_RecvMaxMessageSize,
			BoundedBackendBuffer(std::min(
				State->Limits.MaximumDecodedMessageBytes + AdapterEnvelopeBytes,
				static_cast<std::size_t>(k_cbMaxSteamNetworkingSocketsMessageSizeSend)
			)));
		if (State->Configuration.SendRate) {
			Options[4].SetInt32(k_ESteamNetworkingConfig_SendRateMin, static_cast<int>(*State->Configuration.SendRate));
			Options[5].SetInt32(k_ESteamNetworkingConfig_SendRateMax, static_cast<int>(*State->Configuration.SendRate));
			OptionCount = 6;
		}

		if (Configuration.Role == TransportRole::Server) {
			State->Listener = SteamAPI_ISteamNetworkingSockets_CreateListenSocketIP(
				Global.Interface, Address, OptionCount, Options.data()
			);
			if (State->Configuration.RetryPrivateListenPort && Configuration.RequireServerIdentity &&
				IsLoopbackTransportEndpoint(Configuration.Endpoint)) {
				for (unsigned Attempt = 1; State->Listener == k_HSteamListenSocket_Invalid && Attempt < 8; ++Attempt) {
					Address.m_port = 49152 + (static_cast<unsigned>(Address.m_port) + 4051u) % 16384u;
					State->Listener = SteamAPI_ISteamNetworkingSockets_CreateListenSocketIP(
						Global.Interface, Address, OptionCount, Options.data());
				}
				State->Endpoint.Port = Address.m_port;
			}
			if (State->Listener == k_HSteamListenSocket_Invalid) {
				return TerminalOperation(
					TransportOperationStatus::TransportFailure,
					{DisconnectReason::TransportFailure, "Unable to create GNS listen socket"}
				);
			}
			Global.ListenerOwners[State->Listener] = State.get();
		} else {
			Rollback.PendingHandle = SteamAPI_ISteamNetworkingSockets_ConnectByIPAddress(
				Global.Interface, Address, OptionCount, Options.data()
			);
			if (Rollback.PendingHandle == k_HSteamNetConnection_Invalid) {
				return TerminalOperation(
					TransportOperationStatus::TransportFailure,
					{DisconnectReason::TransportFailure, "Unable to create GNS connection"}
				);
			}
			if (!State->AllocateConnection(Rollback.PendingHandle)) {
				return TerminalOperation(
					TransportOperationStatus::ResourceExhausted,
					{DisconnectReason::ResourceExhaustion, "GNS connection identity exhausted"}
				);
			}
			Rollback.PendingHandle = k_HSteamNetConnection_Invalid;
		}
		State->NextReceiver = {};
		State->Started = true;
		Rollback.Committed = true;
		return Operation(TransportOperationStatus::Succeeded);
	}

	TransportOperationResult GameNetworkingSocketsTransport::Stop(DisconnectInfo Information) {
		using namespace SteamNetworkingSocketsLib;
		GargantuanServiceCallsiteSpan LifecycleWait(GargantuanServiceCallsite::StopLifecycleMutex);
		std::lock_guard LifecycleLock(State->LifecycleMutex);
		LifecycleWait.Finish();
		auto &Global = GlobalState();
		GargantuanServiceCallsiteSpan MutexWait(GargantuanServiceCallsite::StopAdapterMutex);
		std::unique_lock Lock(Global.Mutex);
		MutexWait.Finish();
		if (!State->Started) return Operation(TransportOperationStatus::InvalidState);
		if (!Information.IsValid()) return Operation(TransportOperationStatus::MessageRejected);
		if (!State->Stopping) {
			State->Stopping = true;
			std::vector<ConnectionId> Connections;
			Connections.reserve(State->Connections.size());
			for (const auto &[Id, Record] : State->Connections) {
				(void)Record;
				Connections.push_back(Id);
			}
			for (const auto Id : Connections) State->CloseConnection(Id, Information, true);
			if (State->Listener != k_HSteamListenSocket_Invalid) {
				Global.ListenerOwners.erase(State->Listener);
				SteamAPI_ISteamNetworkingSockets_CloseListenSocket(Global.Interface, State->Listener);
				State->Listener = k_HSteamListenSocket_Invalid;
			}
		}
		if (!State->Connections.empty()) {
			auto *Interface = Global.Interface;
			Lock.unlock(); // Native worker completion can require the GNS actor lock.
			const bool Drained = SteamNetworkingSocketsLib::GargantuanDrainNativeEgress(
				Interface, 250);
			Lock.lock();
			std::vector<ConnectionId> Closing;
			Closing.reserve(State->Connections.size());
			for (const auto &[Id, Record] : State->Connections)
				if (Record.State == ConnectionState::Closing) Closing.push_back(Id);
			for (const auto Id : Closing) (void)State->ReconcileClose(Id);
			if (!Drained || !State->Connections.empty())
				return TerminalOperation(TransportOperationStatus::TransportFailure,
					{DisconnectReason::TransportFailure,
					 "[Network:GNS] Native egress terminal reconciliation did not complete within 250 ms"});
		}
		if (State->NativeWorkerConfigured) {
			if (!SteamNetworkingSocketsLib::GargantuanConfigureNativeEgressWorkers(Global.Interface, false, 0))
				return TerminalOperation(TransportOperationStatus::TransportFailure,
					{DisconnectReason::TransportFailure,
					 "[Network:GNS] Native egress workers could not stop after terminal drain"});
			State->NativeWorkerConfigured = false;
		}
		State->Started = false;
		State->Stopping = false;
		State->ReleaseGlobal();
		return Operation(TransportOperationStatus::Succeeded);
	}

	TransportOperationResult GameNetworkingSocketsTransport::Disconnect(
		ConnectionId Connection,
		DisconnectInfo Information
	) {
		using namespace SteamNetworkingSocketsLib;
		GargantuanServiceCallsiteSpan LifecycleWait(GargantuanServiceCallsite::DisconnectLifecycleMutex);
		std::lock_guard LifecycleLock(State->LifecycleMutex);
		LifecycleWait.Finish();
		auto &Global = GlobalState();
		GargantuanServiceCallsiteSpan MutexWait(GargantuanServiceCallsite::DisconnectAdapterMutex);
		std::unique_lock Lock(Global.Mutex);
		MutexWait.Finish();
		if (!State->Started || State->Stopping) return Operation(TransportOperationStatus::InvalidState);
		if (!Information.IsValid()) return Operation(TransportOperationStatus::MessageRejected);
		if (!Connection.IsValid() || !State->Connections.contains(Connection))
			return Operation(TransportOperationStatus::InvalidConnection);
		State->CloseConnection(Connection, std::move(Information), true);
		const auto Pending = State->Connections.find(Connection);
		if (Pending != State->Connections.end() && Pending->second.State == ConnectionState::Closing) {
			if (!Pending->second.NativeTerminalGeneration)
				return TerminalOperation(TransportOperationStatus::TransportFailure,
					{DisconnectReason::TransportFailure,
					 "[Network:GNS] Native terminal purge evidence unavailable"});
			auto *Interface = Global.Interface;
			const auto Handle = Pending->second.Handle;
			const auto Generation = Pending->second.NativeTerminalGeneration;
			Lock.unlock();
			const bool Drained = SteamNetworkingSocketsLib::GargantuanDrainNativeConnection(
				Interface, Handle, Generation, 250);
			Lock.lock();
			(void)State->ReconcileClose(Connection);
			// The actor may have purged into the generation cache between the
			// first Take and Drain. Exact terminal capture is decisive in that race.
			(void)Drained;
			if (State->Connections.contains(Connection))
				return TerminalOperation(TransportOperationStatus::TransportFailure,
						{DisconnectReason::TransportFailure,
						 "[Network:GNS] Native connection purge did not complete within 250 ms"});
		}
		return Operation(TransportOperationStatus::Succeeded);
	}

	TransportOperationResult GameNetworkingSocketsTransport::Send(const NetworkMessageIntent &Message) {
		// Direct protection starts at transport entry, before adapter lock waiting.
		const auto OrdinaryEnteredAt = SteamNetworkingSocketsLib::GargantuanReliableServiceClock();
		auto DirectOrdinaryOrigin = Message.Delivery() == DeliveryMode::ReliableOrdered &&
			Message.Traffic() != TrafficClass::StructuralReplication && !runtime_detail::ActiveOrdinaryDemand.Sequence
			? runtime_detail::DirectOrdinaryDemand(Message.Destination()) : runtime_detail::OrdinaryDemandTag{};
		if (DirectOrdinaryOrigin.Sequence) DirectOrdinaryOrigin.AcceptedAtMicroseconds = OrdinaryEnteredAt;
		runtime_detail::WorkScope Work(runtime_detail::WorkPhase::TransportSend);
		detail::InitialServiceTrace InitialTrace;
		InitialTrace.Enabled = detail::ReliableServiceFeedbackAccess::Token(Message) != 0 &&
			SteamNetworkingSocketsLib::GargantuanInitialServiceTimingEnabled();
		if (InitialTrace.Enabled) InitialTrace.TransportEntered = SteamNetworkingSocketsLib::GargantuanInitialServiceClock();
		auto &Global = GlobalState();
		std::lock_guard Lock(Global.Mutex);
		if (InitialTrace.Enabled) InitialTrace.AdapterLocked = SteamNetworkingSocketsLib::GargantuanInitialServiceClock();
		std::int64_t PendingReliable = -1;
		bool HasPendingStatus = false;
		auto RecordOrdinary = [&](const char *Stage) {
			if (!runtime_detail::PublicationLatencySelected(Message.Destination())) return;
			if (Message.Delivery() == DeliveryMode::ReliableOrdered &&
				Message.Traffic() != TrafficClass::StructuralReplication) {
				// Match the simulator's successful transport-send demand boundary.
				// One complete message, including the adapter; never one per state.
				const auto Payload = Message.Payload();
				const bool Character = Payload.size() >= 7 && std::memcmp(Payload.data(), "GCHR", 4) == 0;
				const bool Remote = Payload.size() >= 7 && std::memcmp(Payload.data(), "GRMT", 4) == 0;
				runtime_detail::RecordPublicationLatency({.Stage=Stage, .Connection=Message.Destination(),
					.Sequence=runtime_detail::ActiveOrdinaryDemand.Sequence, .Epoch=runtime_detail::ActiveOrdinaryDemand.Phase,
					.Kind=Character ? 2u : Remote ? 1u : 0u,
					.Bytes=static_cast<std::uint32_t>(Payload.size() + AdapterEnvelopeBytes),
					.Operations=Character && std::to_integer<unsigned>(Payload[6]) == 5 ? 1u : 0u});
			}
		};
		auto Fail = [&](TransportOperationStatus Status, const char *Site, int BackendResult = -1) {
			if (Status != TransportOperationStatus::WouldBlock) RecordOrdinary("OrdinaryReliableRejected");
			if (std::getenv("GARGANTUAN_GNS_LIFECYCLE_TRACE")) {
				std::int64_t SentUnacked = -1, QueueUs = -1, SendRate = -1;
				int NativeStatus = -1, ConnectionStateValue = -1;
				const auto FailedConnection = State->Connections.find(Message.Destination());
				if (FailedConnection != State->Connections.end()) {
					ConnectionStateValue = static_cast<int>(FailedConnection->second.State);
					if (Global.Interface) {
						SteamNetConnectionRealTimeStatus_t Native{};
						NativeStatus = static_cast<int>(SteamAPI_ISteamNetworkingSockets_GetConnectionRealTimeStatus(
							Global.Interface, FailedConnection->second.Handle, &Native, 0, nullptr));
						if (NativeStatus == k_EResultOK) {
							PendingReliable = Native.m_cbPendingReliable;
							SentUnacked = Native.m_cbSentUnackedReliable;
							QueueUs = Native.m_usecQueueTime;
							SendRate = Native.m_nSendRateBytesPerSecond;
						}
					}
				}
				const auto Monotonic = std::chrono::duration_cast<std::chrono::nanoseconds>(
					std::chrono::steady_clock::now().time_since_epoch()).count();
				const auto Unix = std::chrono::duration_cast<std::chrono::nanoseconds>(
					std::chrono::system_clock::now().time_since_epoch()).count();
				std::fprintf(stderr, "[Network:GNS] event=send-failure unix_ns=%lld monotonic_ns=%lld slot=%u generation=%u status=%u site=%s backend_result=%d backend_result_name=%s native_status=%d connection_state=%d bytes=%zu delivery=%u traffic=%u pending_reliable=%lld sent_unacked=%lld queue_us=%lld send_rate=%lld pending_cap=%zu\n",
					static_cast<long long>(Unix), static_cast<long long>(Monotonic), Message.Destination().Slot,
					Message.Destination().Generation, static_cast<unsigned>(Status), Site, BackendResult, GnsResultName(BackendResult), NativeStatus, ConnectionStateValue,
					Message.Payload().size(), static_cast<unsigned>(Message.Delivery()), static_cast<unsigned>(Message.Traffic()),
					static_cast<long long>(PendingReliable), static_cast<long long>(SentUnacked), static_cast<long long>(QueueUs),
					static_cast<long long>(SendRate), State->Limits.MaximumQueuedReliableBytes);
			}
			return Operation(Status);
		};
		if (!State->Started) return Fail(TransportOperationStatus::InvalidState, "not-started");
		const auto Connection = State->Connections.find(Message.Destination());
		if (!Message.Destination().IsValid() || Connection == State->Connections.end())
			return Fail(TransportOperationStatus::InvalidConnection, "unknown-connection");
		if (Connection->second.State != ConnectionState::Connected)
			return Fail(TransportOperationStatus::InvalidState, "not-connected");
		const auto MessageLimit = Message.Delivery() == DeliveryMode::ReliableOrdered
			? State->Limits.MaximumReliableMessageBytes : State->Limits.MaximumUnreliableMessageBytes;
		if (Message.Payload().empty() || Message.Payload().size() > MessageLimit ||
			Message.Payload().size() > State->Limits.MaximumDecodedMessageBytes ||
			Message.Payload().size() > State->Limits.MaximumSendBytesPerTick ||
			!IsValidMessageOrder(Message.Order())) return Fail(TransportOperationStatus::MessageRejected, "message-limit-or-order");
		if (Message.Delivery() != DeliveryMode::ReliableOrdered &&
			Message.Payload().size() > BackendMaximumUnreliableFrameBytes - AdapterEnvelopeBytes)
			return Fail(TransportOperationStatus::MessageRejected, "unreliable-frame-limit");
		auto Frame = EncodeFrame(Message);
		if (!Frame) return Fail(TransportOperationStatus::MessageRejected, "frame-encoding");
		SteamNetConnectionRealTimeStatus_t PreSendStatus{};
		if (Message.Delivery() == DeliveryMode::ReliableOrdered) {
			if (SteamAPI_ISteamNetworkingSockets_GetConnectionRealTimeStatus(
					Global.Interface, Connection->second.Handle, &PreSendStatus, 0, nullptr
				) == k_EResultOK) { PendingReliable = PreSendStatus.m_cbPendingReliable; HasPendingStatus = true; }
			if (HasPendingStatus &&
				(PendingReliable < 0 || static_cast<std::size_t>(PendingReliable) >
					State->Limits.MaximumQueuedReliableBytes - std::min(
						State->Limits.MaximumQueuedReliableBytes,
						Frame->size()
					))) return Fail(TransportOperationStatus::ResourceExhausted, "pending-reliable-cap");
		}
		const auto Token = detail::ReliableServiceFeedbackAccess::Token(Message);
		const bool PooledStructuralGrant = Token && Message.Traffic() == TrafficClass::StructuralReplication;
		if (PooledStructuralGrant && !Connection->second.FundedAckPolicyConfigured) {
			const auto Profile = ReliableServiceProfile::PooledService();
			// Configure once before native attribution, on this exact connection
			// generation. Unsupported transports retain ordinary ACKs. Denial
			// never rejects a grant or changes its F1/debt lifecycle.
			SteamNetworkingSocketsLib::GargantuanConfigureFundedGrantAck(Global.Interface,
				Connection->second.Handle, Profile.Pooled.RequiredTransportReserve,
				Profile.Pooled.StructuralPool, Profile.MaximumConnections);
			Connection->second.FundedAckPolicyConfigured = true;
		}
		// An accepted POOLED_SERVICE grant must not re-enter GNS's 5 ms
		// underfilled-packet Nagle wait after its first reliable segment.
		// FULL_RESERVATION and ordinary reliable traffic have no grant token.
		const int Flags = Message.Delivery() == DeliveryMode::ReliableOrdered
			? (PooledStructuralGrant
				? k_nSteamNetworkingSend_ReliableNoNagle : k_nSteamNetworkingSend_Reliable)
			: k_nSteamNetworkingSend_Unreliable;
		// The admission read already captured the pre-send status for this grant.
		// Its diagnostic events must not repeat GNS lock-taking status/config reads
		// during the finite first-send clock. A post-send status is not inferred.
		State->Observe(Message.Destination(), "GnsBefore", Message.Payload(),
			static_cast<int>(Message.Delivery()), static_cast<int>(Message.Traffic()), -1, -1, -1,
			PooledStructuralGrant && HasPendingStatus ? &PreSendStatus : nullptr,
			!PooledStructuralGrant);
		int64 MessageNumber = -1;
		if (Token && (!detail::ReliableServiceFeedbackAccess::ActivatedAt(Message) ||
			!SteamNetworkingSocketsLib::GargantuanBeginReliableRetirementAttribution(Token,
				detail::ReliableServiceFeedbackAccess::ActivatedAt(Message), &InitialTrace)))
			return Fail(TransportOperationStatus::TransportFailure, "retirement-attribution");
		const bool ReliableSubmission = Message.Delivery() == DeliveryMode::ReliableOrdered;
		const bool DirectProtectedOrigin = ReliableSubmission &&
			Message.Traffic() != TrafficClass::StructuralReplication &&
			!runtime_detail::ActiveOrdinaryService.AcceptedAtMicroseconds;
		const auto OrdinaryService = DirectProtectedOrigin && Connection->second.OrdinaryPolicy
			? Connection->second.OrdinaryPolicy->Prepare(Frame->size(), 6, OrdinaryEnteredAt)
			: runtime_detail::ActiveOrdinaryService;
		const auto &Ordinary = runtime_detail::ActiveOrdinaryDemand.Sequence
			? runtime_detail::ActiveOrdinaryDemand : DirectOrdinaryOrigin;
		if (ReliableSubmission && !SteamNetworkingSocketsLib::GargantuanBeginReliableSubmissionMetadata(
			Message.Traffic() == TrafficClass::StructuralReplication,
			Ordinary.Qualified ? Ordinary.Sequence : 0, Ordinary.Phase, Ordinary.AcceptedAtMicroseconds,
			OrdinaryService.Protected, OrdinaryService.AcceptedAtMicroseconds, OrdinaryService.Origin)) {
			if (Token) SteamNetworkingSocketsLib::GargantuanEndReliableRetirementAttribution();
			return Fail(TransportOperationStatus::TransportFailure, "submission-metadata");
		}
		const auto Result = SteamAPI_ISteamNetworkingSockets_SendMessageToConnection(
			Global.Interface,
			Connection->second.Handle,
			Frame->data(),
			static_cast<std::uint32_t>(Frame->size()),
			Flags,
			(Token || detail::ActiveGnsService) ? &MessageNumber : nullptr
		);
		if (ReliableSubmission) SteamNetworkingSocketsLib::GargantuanEndReliableRetirementAttribution();
		State->Observe(Message.Destination(), "GnsQueued", Message.Payload(),
			static_cast<int>(Message.Delivery()), static_cast<int>(Message.Traffic()),
			MessageNumber, -1, static_cast<int>(Result), nullptr, !PooledStructuralGrant);
		switch (Result) {
		case k_EResultOK:
			if (DirectProtectedOrigin && Connection->second.OrdinaryPolicy &&
				!Connection->second.OrdinaryPolicy->Commit(Frame->size(), OrdinaryService)) {
				// The native send already succeeded: never replay or alter delivery.
				// Main affinity/no reentrancy makes this an unsupported policy state.
				Connection->second.OrdinaryPolicyInvalid = true;
			}
			RecordOrdinary("OrdinaryReliableSent");
			SaturatingAdd(*Connection->second.Statistics.MessagesSent, 1);
			SaturatingAdd(*Connection->second.Statistics.BytesSent, Message.Payload().size());
			return Operation(TransportOperationStatus::Succeeded);
		case k_EResultIgnored:
			return Operation(TransportOperationStatus::WouldBlock);
		case k_EResultLimitExceeded:
			return Fail(TransportOperationStatus::ResourceExhausted, "gns-result", static_cast<int>(Result));
		case k_EResultInvalidParam:
			return Fail(TransportOperationStatus::MessageRejected, "gns-result", static_cast<int>(Result));
		case k_EResultInvalidState:
			return Fail(TransportOperationStatus::InvalidState, "gns-result", static_cast<int>(Result));
		case k_EResultNoConnection:
			return Fail(TransportOperationStatus::InvalidConnection, "gns-result", static_cast<int>(Result));
		default:
			return Fail(TransportOperationStatus::TransportFailure, "gns-result", static_cast<int>(Result));
		}
	}

	std::size_t GameNetworkingSocketsTransport::PollEvents(std::span<TransportEvent> Output) {
		using namespace SteamNetworkingSocketsLib;
		auto &Global = GlobalState();
		GargantuanServiceCallsiteSpan MutexWait(GargantuanServiceCallsite::AdapterMutex);
		std::lock_guard Lock(Global.Mutex);
		MutexWait.Finish();
		if (State->Started && Global.Interface) {
			{
				GargantuanServiceCallsiteSpan Call(GargantuanServiceCallsite::RunCallbacks);
				SteamAPI_ISteamNetworkingSockets_RunCallbacks(Global.Interface);
			}
			std::vector<ConnectionId> Connections;
			Connections.reserve(State->Connections.size());
			for (const auto &[Id, Record] : State->Connections) {
				(void)Record;
				Connections.push_back(Id);
			}
			// Only dequeue what this caller can consume after older events.
			// A full reader resumes at the next exact peer generation. A retired
			// cursor is harmless. Callbacks and close reconciliation always run.
			auto Remaining = Output.size() - std::min(Output.size(), State->Events.size());
			if (Remaining && State->NextReceiver.IsValid()) {
				const auto First = std::find(Connections.begin(), Connections.end(), State->NextReceiver);
				std::rotate(Connections.begin(), First, Connections.end());
				State->NextReceiver = {};
			}
			for (std::size_t Index = 0; Index < Connections.size(); ++Index) {
				const auto Id = Connections[Index];
				const auto Handle = GargantuanCallsiteTimingEnabled() && State->Connections.contains(Id) ? State->Connections.at(Id).Handle : 0;
				{ GargantuanServiceCallsiteSpan Call(GargantuanServiceCallsite::PollObserve, Handle); State->Observe(Id, "GnsPoll"); }
				if (Remaining) {
					GargantuanServiceCallsiteSpan Call(GargantuanServiceCallsite::PollReceive, Handle);
					State->DrainMessages(Id, Remaining);
					if (!Remaining)
						State->NextReceiver = Index + 1 < Connections.size() ? Connections[Index + 1] : Connections.front();
				}
				{ GargantuanServiceCallsiteSpan Call(GargantuanServiceCallsite::PollReconcile, Handle); (void)State->ReconcileClose(Id); }
			}
		}
		const auto Count = std::min(Output.size(), State->Events.size());
		for (std::size_t Index = 0; Index < Count; ++Index) {
			if (const auto *Message = std::get_if<ReceivedMessageEvent>(&State->Events.front()))
				State->PendingReceiveBytes -= Message->Payload.size();
			Output[Index] = std::move(State->Events.front());
			State->Events.pop_front();
		}
		return Count;
	}

	std::optional<std::size_t> GameNetworkingSocketsTransport::GetAvailableDatagramBytes(
		ConnectionId Connection
	) const {
		auto &Global = GlobalState();
		std::lock_guard Lock(Global.Mutex);
		if (!State->Started) return std::nullopt;
		const auto Iterator = State->Connections.find(Connection);
		if (!Connection.IsValid() || Iterator == State->Connections.end() ||
			Iterator->second.State != ConnectionState::Connected) return std::nullopt;
		return std::min(
			State->Limits.MaximumUnreliableMessageBytes,
			BackendMaximumUnreliableFrameBytes - AdapterEnvelopeBytes
		);
	}

	std::optional<NetworkStatistics> GameNetworkingSocketsTransport::GetStatistics(ConnectionId Connection) const {
		auto &Global = GlobalState();
		std::lock_guard Lock(Global.Mutex);
		if (!State->Started || !Global.Interface) return std::nullopt;
		const auto Iterator = State->Connections.find(Connection);
		if (!Connection.IsValid() || Iterator == State->Connections.end()) return std::nullopt;
		auto Result = Iterator->second.Statistics;
		SteamNetConnectionRealTimeStatus_t Status{};
		if (SteamAPI_ISteamNetworkingSockets_GetConnectionRealTimeStatus(
				Global.Interface, Iterator->second.Handle, &Status, 0, nullptr
			) == k_EResultOK) {
			if (Status.m_cbPendingReliable >= 0)
				Result.QueuedReliableBytes = static_cast<std::size_t>(Status.m_cbPendingReliable);
			if (Status.m_nSendRateBytesPerSecond > 0)
				Result.EstimatedSendRateBytesPerSecond = static_cast<std::uint32_t>(Status.m_nSendRateBytesPerSecond);
			if (Status.m_nPing >= 0)
				Result.EstimatedRoundTripTime = std::chrono::milliseconds(Status.m_nPing);
		}
		return Result.IsValid() ? std::optional<NetworkStatistics>(Result) : std::nullopt;
	}

	std::optional<TransportEndpoint> GameNetworkingSocketsTransport::GetListeningEndpoint() const {
		auto &Global = GlobalState();
		std::lock_guard Lock(Global.Mutex);
		if (!State->Started || State->Listener == k_HSteamListenSocket_Invalid) return {};
		return State->Endpoint;
	}

	std::optional<TransportServerPublicKey> GameNetworkingSocketsTransport::LocalServerPublicKey() const {
		auto &Global = GlobalState();
		std::lock_guard Lock(Global.Mutex);
		return State->Started && State->Role == TransportRole::Server ? State->ServerPublicKey : std::nullopt;
	}

	std::optional<TransportServerPublicKey> GameNetworkingSocketsTransport::AuthenticatedServerPublicKey(
		ConnectionId Connection) const {
		auto &Global = GlobalState();
		std::lock_guard Lock(Global.Mutex);
		if (!State->Started || State->Role != TransportRole::Client) return std::nullopt;
		const auto Iterator = State->Connections.find(Connection);
		return Iterator != State->Connections.end() && Iterator->second.State == ConnectionState::Connected
			? Iterator->second.AuthenticatedServerKey : std::nullopt;
	}

	bool detail::NativeDiagnosticQuiescent() noexcept {
		auto &Global = GlobalState();
		std::unique_lock Lock(Global.Mutex, std::try_to_lock);
		return Lock.owns_lock() && Global.ReferenceCount == 0 && Global.Interface == nullptr;
	}

	std::optional<TransportEndpoint> detail::FarmCaptureEndpointAccess::GetDirectRemoteEndpoint(
		const GameNetworkingSocketsTransport &Transport, ConnectionId Connection
	) {
		auto &Global = GlobalState();
		std::lock_guard Lock(Global.Mutex);
		if (!Transport.State->Started || !Global.Interface ||
			Transport.State->Role != TransportRole::Server || !Connection.IsValid()) return std::nullopt;
		const auto Iterator = Transport.State->Connections.find(Connection);
		if (Iterator == Transport.State->Connections.end() ||
			Iterator->second.State != ConnectionState::Connected) return std::nullopt;
		SteamNetConnectionInfo_t Information{};
		if (!SteamAPI_ISteamNetworkingSockets_GetConnectionInfo(
				Global.Interface, Iterator->second.Handle, &Information) ||
			Information.m_eState != k_ESteamNetworkingConnectionState_Connected ||
			!Information.m_addrRemote.IsIPv4() || Information.m_addrRemote.GetIPv4() == 0 ||
			Information.m_addrRemote.m_port == 0) return std::nullopt;
		std::array<char, SteamNetworkingIPAddr::k_cchMaxString> Address{};
		SteamAPI_SteamNetworkingIPAddr_ToString(
			&Information.m_addrRemote, Address.data(), Address.size(), false);
		TransportEndpoint Result{Address.data(), Information.m_addrRemote.m_port};
		return Result.IsValid() ? std::optional<TransportEndpoint>(std::move(Result)) : std::nullopt;
	}

	bool GameNetworkingSocketsTransport::EnableReliableServiceFeedback() {
		auto &Global = GlobalState(); std::lock_guard Lock(Global.Mutex);
		if (State->Started || !State->Connections.empty()) return false;
		State->RetainServiceTerminals = true;
		return true;
	}
	bool GameNetworkingSocketsTransport::SetOrdinaryServicePolicy(ConnectionId Connection,
		std::shared_ptr<detail::OrdinaryServicePolicy> Policy) {
		auto &Global = GlobalState();
		std::lock_guard Lock(Global.Mutex);
		const auto Found = State->Connections.find(Connection);
		if (!Connection.IsValid() || !Policy || !Policy->OnOwnerThread() ||
			!State->Started || Found == State->Connections.end() || Found->second.OrdinaryPolicy) return false;
		Found->second.OrdinaryPolicy = std::move(Policy);
		return true;
	}
	bool GameNetworkingSocketsTransport::ReleaseReliableServiceFeedback(ConnectionId Connection) {
		auto &Global = GlobalState(); std::lock_guard Lock(Global.Mutex);
		if (!State->RetainServiceTerminals || !Connection.IsValid() || State->Connections.contains(Connection) ||
			Connection.Slot >= State->TerminalFeedback.size()) return false;
		auto &Final = State->TerminalFeedback[Connection.Slot];
		if (!Final || Final->Connection != Connection || Final->State != ConnectionState::Closed) return false;
		Final.reset();
		if (Connection.Generation != std::numeric_limits<std::uint32_t>::max()) State->FreeSlots.push_back(Connection.Slot);
		return true;
	}
	bool detail::GnsAckDiagnosticsAccess::FailNextFinalPacket(GameNetworkingSocketsTransport &Transport, ConnectionId Connection, bool AtSocket) {
		auto &Global = GlobalState();
		std::lock_guard Lock(Global.Mutex);
		const auto &State = *Transport.State;
		const auto Found = State.Connections.find(Connection);
		return Connection.IsValid() && State.Started && Global.Interface && Found != State.Connections.end() &&
			SteamNetworkingSocketsLib::GargantuanArmPromptFailure(Global.Interface, Found->second.Handle, AtSocket);
	}
	bool detail::GnsAckDiagnosticsAccess::PromptFinalGrantAck(GameNetworkingSocketsTransport &Transport,
		ConnectionId Connection, bool Enabled, std::uint64_t TailBudget) {
		auto &Global = GlobalState();
		std::lock_guard Lock(Global.Mutex);
		auto &State = *Transport.State;
		const auto Found = State.Connections.find(Connection);
		const auto Profile = ReliableServiceProfile::PooledService();
		const bool Configured = Connection.IsValid() && State.Started && Global.Interface && Found != State.Connections.end() &&
			SteamNetworkingSocketsLib::GargantuanConfigurePromptGrantAck(Global.Interface, Found->second.Handle, Enabled,
				Profile.Pooled.RequiredTransportReserve, Profile.Pooled.StructuralPool, TailBudget, Profile.MaximumConnections);
		if (Configured) Found->second.FundedAckPolicyConfigured = true; // Preserve explicit A/B control.
		return Configured;
	}
	bool detail::GnsAckDiagnosticsAccess::Read(GameNetworkingSocketsTransport &Transport,
		ConnectionId Connection, GargantuanAckDiagnostics &Result, bool Reset) {
		auto &Global = GlobalState();
		std::lock_guard Lock(Global.Mutex);
		const auto &State = *Transport.State;
		const auto Found = State.Connections.find(Connection);
		return Connection.IsValid() && State.Started && Global.Interface && Found != State.Connections.end() &&
			SteamNetworkingSocketsLib::GargantuanAccessAckDiagnostics(Global.Interface, Found->second.Handle, Reset, Result);
	}
	std::optional<detail::ReliableServiceFeedback> GameNetworkingSocketsTransport::ReadReliableServiceFeedback(
		ConnectionId Connection) const {
		auto &Global = GlobalState();
		// Existing adapter ownership lock, followed by GNS's existing connection
		// lock in the bridge. No new/global GNS snapshot lock is introduced.
		std::lock_guard Lock(Global.Mutex);
		const auto &State = *this->State;
		if (!Connection.IsValid()) return {};
		const auto Found = State.Connections.find(Connection);
		if (Found == State.Connections.end()) {
			if (Connection.Slot < State.TerminalFeedback.size()) {
				const auto &Final = State.TerminalFeedback[Connection.Slot];
				if (Final && Final->Connection == Connection) return Final;
			}
			return {};
		}
		if (!State.Started || !Global.Interface) return {};
		if (Found->second.State == ConnectionState::Closing) return {};
		GargantuanReliableServiceSnapshot Native;
		if (!SteamNetworkingSocketsLib::GargantuanGetReliableServiceFeedback(
			Global.Interface, Found->second.Handle, Native)) return {};
		auto Result = ServiceFeedback(Connection, Native);
		if (Result && Found->second.OrdinaryPolicyInvalid) Result->ProtectedOrdinaryEvidenceInvalid = true;
		return Result;
	}
	std::optional<detail::ReliableServiceFeedback> GameNetworkingSocketsTransport::ReadResolvedReliableServiceFeedback(
		ConnectionId Connection, std::uint64_t DeadlineMicroseconds) const {
		auto &Global = GlobalState();
		std::lock_guard Lock(Global.Mutex);
		const auto &State = *this->State;
		const auto Found = State.Connections.find(Connection);
		if (!Connection.IsValid() || !State.Started || !Global.Interface || Found == State.Connections.end() ||
			Found->second.State != ConnectionState::Connected) return {};
		GargantuanReliableServiceSnapshot Native;
		if (!SteamNetworkingSocketsLib::GargantuanReadResolvedNativeFeedback(
			Global.Interface, Found->second.Handle, DeadlineMicroseconds, Native)) return {};
		auto Result = ServiceFeedback(Connection, Native);
		if (Result && Found->second.OrdinaryPolicyInvalid) Result->ProtectedOrdinaryEvidenceInvalid = true;
		return Result;
	}
}
