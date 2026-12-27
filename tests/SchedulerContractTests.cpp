#include "gargantuan/network/Scheduler.hpp"
#include "gargantuan/network/SimulatedTransport.hpp"
#include "../src/runtime/RuntimeWorkDiagnostics.hpp"
#include "../src/runtime/PublicationLatencyDiagnostics.hpp"
#include "../src/network/SessionSendAllowance.hpp"
#include "../src/network/ReliableServiceFeedback.hpp"
#include "ReliableByteAdmissionFixture.hpp"
#include "OrdinaryServicePolicyFixture.hpp"

#include <algorithm>
#include <array>
#include <deque>
#include <iostream>
#include <map>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

namespace {
	using namespace gargantuan::network;

	int Failures = 0;

	void Check(bool Condition, const char *Message) {
		if (!Condition) {
			std::cerr << "FAIL: " << Message << '\n';
			++Failures;
		}
	}

	NetworkLimits TestLimits(
		std::size_t ReliableBytes = 64,
		std::size_t UnreliableBytes = 32,
		std::size_t ReliableQueueBytes = 256,
		std::size_t TickBytes = 128,
		std::uint32_t TickMessages = 4
	) {
		return {
			.MaximumReliableMessageBytes = ReliableBytes,
			.MaximumUnreliableMessageBytes = UnreliableBytes,
			.MaximumQueuedReliableBytes = ReliableQueueBytes,
			.MaximumInFlightRemoteRequests = 16,
			.MaximumDecodedMessageBytes = std::max(ReliableBytes, UnreliableBytes),
			.MaximumSendBytesPerTick = TickBytes,
			.MaximumReceiveBytesPerTick = TickBytes,
			.MaximumMessagesPerTick = TickMessages,
		};
	}

	std::optional<NetworkMessageIntent> Intent(
		ConnectionId Connection,
		DeliveryMode Delivery,
		TrafficClass Traffic,
		unsigned int Value,
		const NetworkLimits &Limits,
		std::size_t Bytes = 1,
		MessageOrder Order = std::monostate{}
	) {
		std::vector<std::byte> Payload(Bytes, static_cast<std::byte>(Value & 0xff));
		return MakeNetworkMessageIntent(Connection, Delivery, Traffic, std::move(Order), std::move(Payload), Limits);
	}

	class RecordingTransport final : public IGameTransport {
	  public:
		explicit RecordingTransport(ConnectionId Connection) : ActiveConnection(Connection) {
			Statistics.BytesSent = 0;
			Statistics.MessagesSent = 0;
			Statistics.DroppedUnreliableMessages = 0;
		}

		TransportOperationResult Start(const TransportStartConfiguration &) override {
			return {.Status = TransportOperationStatus::Succeeded};
		}

		TransportOperationResult Stop(DisconnectInfo Information) override {
			return {.Status = TransportOperationStatus::Succeeded, .TerminalDisconnect = std::move(Information)};
		}

		TransportOperationResult Disconnect(ConnectionId Connection, DisconnectInfo Information) override {
			if (Connection != ActiveConnection) return {.Status = TransportOperationStatus::InvalidConnection};
			return {.Status = TransportOperationStatus::Succeeded, .TerminalDisconnect = std::move(Information)};
		}

		TransportOperationResult Send(const NetworkMessageIntent &Message) override {
			if (Message.Delivery() == DeliveryMode::ReliableOrdered && Message.Traffic() != TrafficClass::StructuralReplication)
				ServiceAttempts.push_back(gargantuan::runtime_detail::ActiveOrdinaryService);
			if (gargantuan::runtime_detail::ActiveOrdinaryDemand.Sequence)
				OrdinaryAttempts.push_back(gargantuan::runtime_detail::ActiveOrdinaryDemand);
			if (Message.Destination() != ActiveConnection)
				return {.Status = TransportOperationStatus::InvalidConnection};
			if (NextSendStatus != TransportOperationStatus::Succeeded) {
				auto Status = NextSendStatus;
				auto Disconnect = std::move(NextTerminalDisconnect);
				NextSendStatus = TransportOperationStatus::Succeeded;
				return {.Status = Status, .TerminalDisconnect = std::move(Disconnect)};
			}
			SubmittedTraffic.push_back(Message.Traffic());
			SubmittedValues.push_back(std::to_integer<unsigned int>(Message.Payload().front()));
			++*Statistics.MessagesSent;
			*Statistics.BytesSent += Message.Payload().size();
			return {.Status = TransportOperationStatus::Succeeded};
		}

		std::vector<gargantuan::runtime_detail::OrdinaryDemandTag> OrdinaryAttempts;
		std::vector<gargantuan::runtime_detail::OrdinaryServiceMetadata> ServiceAttempts;
		std::size_t PollEvents(std::span<TransportEvent>) override { return 0; }

		std::optional<std::size_t> GetAvailableDatagramBytes(ConnectionId Connection) const override {
			return Connection == ActiveConnection ? std::optional<std::size_t>(64) : std::nullopt;
		}

		std::optional<NetworkStatistics> GetStatistics(ConnectionId Connection) const override {
			return Connection == ActiveConnection ? std::optional(Statistics) : std::nullopt;
		}

		ConnectionId ActiveConnection;
		TransportOperationStatus NextSendStatus = TransportOperationStatus::Succeeded;
		std::optional<DisconnectInfo> NextTerminalDisconnect;
		std::vector<TrafficClass> SubmittedTraffic;
		std::vector<unsigned int> SubmittedValues;
		NetworkStatistics Statistics;
	};

	struct SequenceKey {
		std::uint8_t Domain = 0;
		std::uint64_t Channel = 0;
		std::uint64_t Publication = 0;
		auto operator<=>(const SequenceKey &) const = default;
	};

	std::optional<std::pair<SequenceKey, std::uint64_t>> SequencedKey(const MessageOrder &Order) {
		if (const auto *Realtime = std::get_if<RealtimeStateOrder>(&Order))
			return std::pair(SequenceKey{1, Realtime->Channel.Value(), 0}, Realtime->Sequence.Value());
		if (const auto *Remote = std::get_if<RemoteEventOrder>(&Order))
			return std::pair(
				SequenceKey{2, Remote->Channel.Value(), Remote->Publication.Value()}, Remote->Sequence.Value()
			);
		return std::nullopt;
	}

	class SchedulerPolicyHarness final : public INetworkScheduler {
	  public:
		explicit SchedulerPolicyHarness(IGameTransport &Value) : Transport(Value) {}

		bool RegisterConnection(ConnectionId Connection, const NetworkLimits &Limits) override {
			if (!Connection.IsValid() || !Limits.IsValid()) return false;
			for (const auto &[Existing, Value] : Connections)
				if (Existing.Slot == Connection.Slot && Value.Active) return false;
			return Connections.emplace(Connection, ConnectionQueue{.Limits = Limits}).second;
		}

		SchedulerSubmitResult Submit(NetworkMessageIntent Message) override {
			auto Iterator = Connections.find(Message.Destination());
			if (Iterator == Connections.end() || !Iterator->second.Active)
				return {SchedulerSubmitStatus::InvalidConnection};
			auto &Connection = Iterator->second;
			if (!MakeNetworkMessageIntent(Message.Destination(), Message.Delivery(), Message.Traffic(),
				Message.Order(), Message.Payload(), Connection.Limits)) {
				++Connection.Statistics.IntentsRejected;
				return {SchedulerSubmitStatus::IntentRejected};
			}

			const auto Bytes = Message.Payload().size();
			if (Message.Delivery() == DeliveryMode::ReliableOrdered) {
				if (Bytes > Connection.Limits.MaximumQueuedReliableBytes -
					Connection.Statistics.QueuedReliableBytes) {
					++Connection.Statistics.IntentsRejected;
					++Connection.Statistics.ReliableBacklogExhaustions;
					Clear(Connection);
					Connection.Active = false;
					return {
						SchedulerSubmitStatus::ReliableBacklogExhausted,
						DisconnectInfo{DisconnectReason::ResourceExhaustion, "Reliable scheduler backlog exhausted"},
					};
				}
				Queue(Connection, std::move(Message));
				Connection.Statistics.QueuedReliableBytes += Bytes;
				++Connection.Statistics.IntentsAccepted;
				return {SchedulerSubmitStatus::Accepted};
			}

			if (Message.Delivery() == DeliveryMode::UnreliableSequenced) {
				auto Incoming = SequencedKey(Message.Order());
				if (!Incoming) return RejectUnreliable(Connection);
				for (auto &QueueValue : Connection.Queues) {
					for (auto Existing = QueueValue.begin(); Existing != QueueValue.end(); ++Existing) {
						auto Key = SequencedKey(Existing->Order());
						if (!Key || Key->first != Incoming->first) continue;
						if (Incoming->second <= Key->second) return RejectUnreliable(Connection);
						const auto ExistingBytes = Existing->Payload().size();
						if (Bytes > Connection.Limits.MaximumSendBytesPerTick -
							(Connection.Statistics.QueuedUnreliableBytes - ExistingBytes))
							return RejectUnreliable(Connection);
						QueueValue.erase(Existing);
						Connection.Statistics.QueuedUnreliableBytes -= ExistingBytes;
						--Connection.Statistics.QueuedUnreliableMessages;
						--Connection.Statistics.QueuedMessages;
						Queue(Connection, std::move(Message));
						Connection.Statistics.QueuedUnreliableBytes += Bytes;
						++Connection.Statistics.IntentsAccepted;
						++Connection.Statistics.SequencedStatesSuperseded;
						return {SchedulerSubmitStatus::AcceptedWithSupersession};
					}
				}
			}

			if (Connection.Statistics.QueuedUnreliableMessages >= Connection.Limits.MaximumMessagesPerTick ||
				Bytes > Connection.Limits.MaximumSendBytesPerTick - Connection.Statistics.QueuedUnreliableBytes)
				return RejectUnreliable(Connection);
			Queue(Connection, std::move(Message));
			Connection.Statistics.QueuedUnreliableBytes += Bytes;
			++Connection.Statistics.IntentsAccepted;
			return {SchedulerSubmitStatus::Accepted};
		}

		SchedulerFlushResult Flush(ConnectionId ConnectionIdValue, SchedulerTickBudget Budget) override {
			auto Iterator = Connections.find(ConnectionIdValue);
			if (Iterator == Connections.end() || !Iterator->second.Active)
				return {.Status = SchedulerFlushStatus::InvalidConnection};
			auto &Connection = Iterator->second;
			if (!Budget.IsValidFor(Connection.Limits))
				return {.Status = SchedulerFlushStatus::InvalidBudget};

			SchedulerFlushResult Result{.Status = SchedulerFlushStatus::Drained};
			for (auto &QueueValue : Connection.Queues) {
				while (!QueueValue.empty()) {
					const auto &Message = QueueValue.front();
					const auto Bytes = Message.Payload().size();
					if (Result.MessagesSubmitted == Budget.MaximumMessages ||
						Bytes > Budget.MaximumBytes - Result.BytesSubmitted) {
						Result.Status = SchedulerFlushStatus::BudgetLimited;
						++Connection.Statistics.BudgetLimitedFlushes;
						return Result;
					}

					auto Submission = Transport.Send(Message);
					if (Submission.Status == TransportOperationStatus::WouldBlock) {
						Result.Status = SchedulerFlushStatus::TransportBackpressured;
						++Connection.Statistics.TransportBackpressureEvents;
						return Result;
					}
					if (!Submission.Succeeded()) {
						Result.Status = SchedulerFlushStatus::TerminalFailure;
						Result.TerminalDisconnect = Submission.TerminalDisconnect.value_or(DisconnectInfo{
							DisconnectReason::TransportFailure, "Transport rejected scheduler submission"});
						Clear(Connection);
						Connection.Active = false;
						return Result;
					}

					if (Message.Delivery() == DeliveryMode::ReliableOrdered) {
						Connection.Statistics.QueuedReliableBytes -= Bytes;
						--Connection.Statistics.QueuedReliableMessages;
					} else {
						Connection.Statistics.QueuedUnreliableBytes -= Bytes;
						--Connection.Statistics.QueuedUnreliableMessages;
					}
					QueueValue.pop_front();
					--Connection.Statistics.QueuedMessages;
					++Connection.Statistics.MessagesSubmittedToTransport;
					++Result.MessagesSubmitted;
					Result.BytesSubmitted += Bytes;
				}
			}
			return Result;
		}

		bool CancelConnection(ConnectionId Connection) override {
			return Connections.erase(Connection) != 0;
		}

		std::optional<SchedulerStatistics> GetStatistics(ConnectionId Connection) const override {
			auto Iterator = Connections.find(Connection);
			if (Iterator == Connections.end()) return std::nullopt;
			return Iterator->second.Statistics;
		}

	  private:
		struct ConnectionQueue {
			NetworkLimits Limits;
			std::array<std::deque<NetworkMessageIntent>, 6> Queues;
			SchedulerStatistics Statistics;
			bool Active = true;
		};

		static void Queue(ConnectionQueue &Connection, NetworkMessageIntent Message) {
			const auto Precedence = SchedulerTrafficPrecedence(Message.Traffic());
			if (Message.Delivery() == DeliveryMode::ReliableOrdered)
				++Connection.Statistics.QueuedReliableMessages;
			else ++Connection.Statistics.QueuedUnreliableMessages;
			Connection.Queues[*Precedence].push_back(std::move(Message));
			++Connection.Statistics.QueuedMessages;
		}

		static SchedulerSubmitResult RejectUnreliable(ConnectionQueue &Connection) {
			++Connection.Statistics.IntentsRejected;
			++Connection.Statistics.UnreliableMessagesDroppedBeforeTransport;
			return {SchedulerSubmitStatus::DroppedUnreliable};
		}

		static void Clear(ConnectionQueue &Connection) {
			for (auto &QueueValue : Connection.Queues) QueueValue.clear();
			Connection.Statistics.QueuedReliableBytes = 0;
			Connection.Statistics.QueuedReliableMessages = 0;
			Connection.Statistics.QueuedUnreliableBytes = 0;
			Connection.Statistics.QueuedUnreliableMessages = 0;
			Connection.Statistics.QueuedMessages = 0;
		}

		IGameTransport &Transport;
		std::map<ConnectionId, ConnectionQueue> Connections;
	};

	std::vector<TransportEvent> Drain(const std::shared_ptr<SimulatedTransport> &Transport) {
		std::array<TransportEvent, 64> Buffer;
		std::vector<TransportEvent> Result;
		for (;;) {
			const auto Count = Transport->PollEvents(Buffer);
			Result.insert(Result.end(), std::make_move_iterator(Buffer.begin()),
				std::make_move_iterator(Buffer.begin() + static_cast<std::ptrdiff_t>(Count)));
			if (Count < Buffer.size()) return Result;
		}
	}

	ConnectionId ConnectedId(const std::vector<TransportEvent> &Events) {
		for (const auto &Event : Events)
			if (const auto *State = std::get_if<ConnectionStateEvent>(&Event);
				State && State->Current == ConnectionState::Connected) return State->Connection;
		return {};
	}

	// Model the actual scheduler metadata used for grid and ready traffic.
	// Only the fixture knows that KnownMotion already has a materialized subject.
	void TestStructuralServiceShadow() {
		const ConnectionId Peer{41, 1}, Other{42, 1};
		RecordingTransport Transport(Peer);
		NetworkScheduler Scheduler(Transport);
		const auto Limits = TestLimits(64, 32, 256, 96, 8);
		Check(Scheduler.RegisterConnection(Peer, Limits) && Scheduler.RegisterConnection(Other, Limits),
			"service comparison registers independent peers");
		enum Tag : unsigned { FirstFragment, SecondFragment, ReadyAck, Lifecycle, KnownMotion, NewMotion, Count };
		struct Offer { TrafficClass Traffic; std::size_t Bytes; };
		const std::array<Offer, Count> Offers{{
			{TrafficClass::Control, 64}, {TrafficClass::Control, 64}, {TrafficClass::Control, 8},
			{TrafficClass::StructuralReplication, 48}, {TrafficClass::RealtimeState, 24}, {TrafficClass::RealtimeState, 24},
		}};
		auto Queue = [&](ConnectionId Id, unsigned Index) {
			const auto &Item = Offers[Index];
			const bool Motion = Item.Traffic == TrafficClass::RealtimeState;
			auto Message = Intent(Id, Motion ? DeliveryMode::UnreliableSequenced : DeliveryMode::ReliableOrdered,
				Item.Traffic, Index, Limits, Item.Bytes,
				Motion ? MessageOrder(RealtimeStateOrder{StateChannelId(Index + 1), RealtimeStateSequence(1)}) : MessageOrder{});
			Check(Message && Scheduler.Submit(std::move(*Message)).Accepted(), "mixed traffic accepted");
		};
		// Arrival is deliberately different from service precedence.
		for (const auto Index : {KnownMotion, NewMotion, Lifecycle, FirstFragment, SecondFragment, ReadyAck})
			Queue(Peer, Index);
		detail::SessionSendAllowance Allowance;
		Transport.NextSendStatus = TransportOperationStatus::WouldBlock;
		Check(Allowance.Flush(Scheduler, Peer, Limits).Status == SchedulerFlushStatus::TransportBackpressured &&
			Allowance.Flush(Scheduler, Peer, Limits).MessagesSubmitted == 0 && Transport.SubmittedValues.empty(),
			"blocked control stops this peer for the entire step");
		Transport.ActiveConnection = Other;
		Queue(Other, KnownMotion);
		Check(Scheduler.Flush(Other, SchedulerTickBudget::FromNetworkLimits(Limits)).MessagesSubmitted == 1 &&
			Transport.SubmittedValues == std::vector<unsigned>{KnownMotion}, "another peer retains its own motion opportunity");
		Transport.ActiveConnection = Peer;
		Transport.SubmittedValues.clear();

		std::array<unsigned, Count> Actual{}, Shadow{};
		for (unsigned Tick = 1; Tick <= 3; ++Tick) {
			// Shadow may fill a residual with proven independent motion. Keep
			// the reliable prefix, including the acknowledgement, strictly FIFO.
			auto Remaining = Limits.MaximumSendBytesPerTick;
			for (unsigned Index = 0; Index < Count; ++Index) {
				if (Shadow[Index]) continue;
				if (Offers[Index].Bytes > Remaining) break;
				Shadow[Index] = Tick;
				Remaining -= Offers[Index].Bytes;
			}
			if (!Shadow[KnownMotion] && Offers[KnownMotion].Bytes <= Remaining)
				Shadow[KnownMotion] = Tick;
			Allowance.Reset();
			const auto Before = Transport.SubmittedValues.size();
			const auto Result = Allowance.Flush(Scheduler, Peer, Limits);
			Check(Result.IsValidFor(SchedulerTickBudget::FromNetworkLimits(Limits)) &&
				Result.MessagesSubmitted == Transport.SubmittedValues.size() - Before, "production stays inside both caps");
			for (auto I = Before; I < Transport.SubmittedValues.size(); ++I)
				Actual.at(Transport.SubmittedValues[I]) = Tick;
		}
		Check(Transport.SubmittedValues == std::vector<unsigned>{FirstFragment, SecondFragment, ReadyAck,
			Lifecycle, KnownMotion, NewMotion} && Actual == std::array<unsigned, Count>{1, 2, 2, 3, 3, 3},
			"production retains the reliable prefix and structural prerequisites");
		Check(Shadow == std::array<unsigned, Count>{1, 2, 2, 3, 1, 3},
			"only explicitly independent motion can take the earlier shadow slot");
		std::cout << "[Network:ServiceShadow] actual_motion=" << Actual[KnownMotion] << " shadow_motion=" << Shadow[KnownMotion]
			<< " ack=" << Actual[ReadyAck] << " dependent=" << Actual[NewMotion] << '\n';
	}

	std::vector<unsigned int> RunPolicyTrace() {
		const ConnectionId Connection{9, 1};
		RecordingTransport Transport(Connection);
		SchedulerPolicyHarness Scheduler(Transport);
		auto Limits = TestLimits(8, 8, 64, 8, 2);
		Scheduler.RegisterConnection(Connection, Limits);
		for (unsigned int Value = 1; Value <= 6; ++Value) {
			auto Message = Intent(Connection, DeliveryMode::ReliableOrdered,
				Value == 6 ? TrafficClass::Control : TrafficClass::Background, Value, Limits);
			Scheduler.Submit(std::move(*Message));
		}
		while (Scheduler.Flush(Connection, SchedulerTickBudget{8, 2}).Status ==
			SchedulerFlushStatus::BudgetLimited) {}
		return Transport.SubmittedValues;
	}
}

int main() {
	TestStructuralServiceShadow();
	try { gargantuan::test::TestOrdinaryServicePolicy(); }
	catch (const std::exception &Failure) { Check(false, Failure.what()); }
	{
		using namespace gargantuan::runtime_detail;
		Check(!ActivePublicationLatency, "no-sink source policy fixture has no diagnostic observer");
		const ConnectionId Connection{31, 1};
		RecordingTransport Transport(Connection); NetworkScheduler Scheduler(Transport);
		const auto Limits = TestLimits(64, 32, 256, 128, 16);
		Check(Scheduler.RegisterConnection(Connection, Limits), "no-sink scheduler registers its generation");
		Check(Scheduler.Submit(*Intent(Connection, DeliveryMode::ReliableOrdered, TrafficClass::ReliableApplication, 1, Limits)).Accepted(),
			"bootstrap is accepted before source declaration");
		auto Global = std::make_shared<detail::OrdinaryServiceBudget>();
		auto Policy = std::make_shared<detail::OrdinaryServicePolicy>(Global);
		Check(detail::ReliableServiceFeedbackAccess::DeclareOrdinaryPolicy(Scheduler, Connection, Policy) && Policy->SetReady(true),
			"Ready binds one Main-owned source policy independently of diagnostics");
		Check(!detail::ReliableServiceFeedbackAccess::DeclareOrdinaryPolicy(Scheduler, Connection,
			std::make_shared<detail::OrdinaryServicePolicy>(Global)), "same generation cannot replace its policy to refill budgets");
		Check(Scheduler.Submit(*Intent(Connection, DeliveryMode::ReliableOrdered, TrafficClass::ReliableApplication, 2, Limits)).Accepted(),
			"normal source work is accepted with no diagnostic sink");
		const auto Anchor = detail::ReliableServiceFeedbackAccess::OldestProtectedOrdinary(Scheduler, Connection);
		Check(Anchor && *Anchor && detail::ReliableServiceFeedbackAccess::OldestQualifiedOrdinary(Scheduler, Connection) ==
			std::optional<std::uint64_t>(0), "production queue clock exists without certificate identity");
		Global->SetNormal(false);
		Check(Scheduler.Submit(*Intent(Connection, DeliveryMode::ReliableOrdered, TrafficClass::ReliableApplication, 3, Limits)).Accepted(),
			"out-of-class overload remains accepted");
		Transport.NextSendStatus = TransportOperationStatus::WouldBlock;
		(void)Scheduler.Flush(Connection, SchedulerTickBudget::FromNetworkLimits(Limits));
		Check(detail::ReliableServiceFeedbackAccess::OldestProtectedOrdinary(Scheduler, Connection) == Anchor,
			"WouldBlock and policy churn retain the original protected queue anchor");
		(void)Scheduler.Flush(Connection, SchedulerTickBudget::FromNetworkLimits(Limits));
		Check(Transport.ServiceAttempts.size() == 4 && Transport.ServiceAttempts[0].AcceptedAtMicroseconds &&
			Transport.ServiceAttempts[0].AcceptedAtMicroseconds == Transport.ServiceAttempts[1].AcceptedAtMicroseconds &&
			!Transport.ServiceAttempts[0].Protected && !Transport.ServiceAttempts[1].Protected &&
			Transport.ServiceAttempts[2].Protected && Transport.ServiceAttempts[2].AcceptedAtMicroseconds == *Anchor &&
			!Transport.ServiceAttempts[3].Protected && Transport.ServiceAttempts[3].AcceptedAtMicroseconds &&
			Transport.ServiceAttempts[0].Origin == 2 && Transport.ServiceAttempts[2].Origin == 2 &&
			!ActiveOrdinaryService.AcceptedAtMicroseconds,
			"bootstrap is never retagged after Ready and all queued origins remain frozen through handoff");
		Check(detail::ReliableServiceFeedbackAccess::OldestProtectedOrdinary(Scheduler, Connection) ==
			std::optional<std::uint64_t>(0) && !detail::ReliableServiceFeedbackAccess::OldestProtectedOrdinary(Scheduler, {31, 2}),
			"drained source clocks and invalid generations remain distinct");
		const auto Accepted = detail::ReliableServiceFeedbackAccess::Accepted(Scheduler, Connection);
		Check(Accepted && Accepted->All == 99 && Accepted->Gameplay == 99 && !Accepted->Structural,
			"bootstrap, protected and overload BODY bytes remain fully accepted and funded");
	}
	{
		using namespace gargantuan::runtime_detail;
		struct State { std::uint64_t Entry = 0, Exit = 0; } Capture;
		PublicationLatencySink Sink{&Capture,
			[](void *, ConnectionId) noexcept { return true; },
			[](void *, PublicationLatencyRecord) noexcept {},
			[](void *, const char *, ConnectionId, std::span<const std::byte>, std::uint64_t) noexcept {},
			[](void *Context, ConnectionId, std::span<const std::byte>) noexcept {
				auto &Value = *static_cast<State *>(Context);
				Value.Entry = PublicationLatencyNow() / 1'000;
				// Force a microsecond boundary inside the optional callback. This
				// bounded clock probe is not a wall-time performance allowance.
				for (unsigned I = 0; I < 10'000; ++I) {
					Value.Exit = PublicationLatencyNow() / 1'000;
					if (Value.Exit > Value.Entry) break;
				}
				return OrdinaryDemandTag{1, 1, UINT64_MAX / 2, true};
			}};
		auto *Previous = ActivePublicationLatency; ActivePublicationLatency = &Sink;
		const ConnectionId Connection{32, 1};
		RecordingTransport Transport(Connection); NetworkScheduler Scheduler(Transport); const auto Limits = TestLimits();
		auto Global = std::make_shared<detail::OrdinaryServiceBudget>();
		auto Policy = std::make_shared<detail::OrdinaryServicePolicy>(Global); Policy->SetReady(true);
		Check(Scheduler.RegisterConnection(Connection, Limits) &&
			detail::ReliableServiceFeedbackAccess::DeclareOrdinaryPolicy(Scheduler, Connection, Policy),
			"acceptance-clock callback fixture binds declared source policy");
		Check(Scheduler.Submit(*Intent(Connection, DeliveryMode::ReliableOrdered, TrafficClass::ReliableApplication, 1, Limits)).Accepted(),
			"optional callback cannot replace the accepted message clock");
		const auto ProtectedAt = detail::ReliableServiceFeedbackAccess::OldestProtectedOrdinary(Scheduler, Connection);
		const auto QualifiedAt = detail::ReliableServiceFeedbackAccess::OldestQualifiedOrdinary(Scheduler, Connection);
		Check(ProtectedAt && *ProtectedAt && ProtectedAt == QualifiedAt && *ProtectedAt <= Capture.Entry &&
			Capture.Exit > Capture.Entry && *ProtectedAt < Capture.Exit && *ProtectedAt != UINT64_MAX / 2,
			"one actual acceptance clock precedes callback delay and replaces a supplied diagnostic timestamp");
		(void)Scheduler.Flush(Connection, SchedulerTickBudget::FromNetworkLimits(Limits));
		Check(Transport.ServiceAttempts.size() == 1 && Transport.OrdinaryAttempts.size() == 1 &&
			Transport.ServiceAttempts[0].AcceptedAtMicroseconds == *ProtectedAt &&
			Transport.OrdinaryAttempts[0].AcceptedAtMicroseconds == *ProtectedAt,
			"native handoff preserves the same frozen private and certificate acceptance clock");
		ActivePublicationLatency = Previous;
	}
	{
		using namespace gargantuan::runtime_detail;
		struct State { std::uint64_t Phase = 1, Sequence = 0; } Capture;
		PublicationLatencySink Sink{&Capture,
			[](void *, ConnectionId) noexcept { return true; },
			[](void *, PublicationLatencyRecord) noexcept {},
			[](void *, const char *, ConnectionId, std::span<const std::byte>, std::uint64_t) noexcept {},
			[](void *Context, ConnectionId, std::span<const std::byte>) noexcept {
				auto &Value = *static_cast<State *>(Context); return OrdinaryDemandTag{++Value.Sequence, Value.Phase, 0, true};
			}};
		auto *Previous = ActivePublicationLatency; ActivePublicationLatency = &Sink;
		RecordingTransport Transport({1, 1}); NetworkScheduler Scheduler(Transport); const auto Limits = TestLimits();
		Check(Scheduler.RegisterConnection({1, 1}, Limits), "ordinary phase fixture registers production scheduler");
		Check(Scheduler.Submit(*Intent({1, 1}, DeliveryMode::ReliableOrdered, TrafficClass::ReliableApplication, 1, Limits)).Accepted(),
			"ordinary phase fixture accepts queued work");
		const auto QueuedAt = detail::ReliableServiceFeedbackAccess::OldestQualifiedOrdinary(Scheduler, {1, 1});
		Check(QueuedAt && *QueuedAt != 0, "qualified ordinary queue exposes its original scheduler acceptance anchor");
		Capture.Phase = 0; // Phase ends with a legitimate pending reliable tail.
		Transport.NextSendStatus = TransportOperationStatus::WouldBlock;
		(void)Scheduler.Flush({1, 1}, SchedulerTickBudget::FromNetworkLimits(Limits));
		Check(detail::ReliableServiceFeedbackAccess::OldestQualifiedOrdinary(Scheduler, {1, 1}) == QueuedAt,
			"WouldBlock neither removes nor retimestamps the oldest qualified queue anchor");
		(void)Scheduler.Flush({1, 1}, SchedulerTickBudget::FromNetworkLimits(Limits));
		Check(Transport.OrdinaryAttempts.size() == 2 && Capture.Sequence == 1 &&
			Transport.OrdinaryAttempts[0].Sequence == 1 && Transport.OrdinaryAttempts[1].Sequence == 1 &&
			Transport.OrdinaryAttempts[0].Phase == 1 && Transport.OrdinaryAttempts[1].Phase == 1 &&
			Transport.OrdinaryAttempts[0].AcceptedAtMicroseconds != 0 &&
			Transport.OrdinaryAttempts[0].AcceptedAtMicroseconds == Transport.OrdinaryAttempts[1].AcceptedAtMicroseconds &&
			Transport.OrdinaryAttempts[0].Qualified && Transport.OrdinaryAttempts[1].Qualified &&
			ActiveOrdinaryDemand.Sequence == 0 && ActiveOrdinaryDemand.Phase == 0,
			"production scheduler retains original phase and one identity across retry and restores ephemeral send scope");
		const auto Drained = detail::ReliableServiceFeedbackAccess::OldestQualifiedOrdinary(Scheduler, {1, 1});
		Check(Drained && *Drained == 0, "queue evidence returns zero after handoff without claiming native completion");
		Check(!detail::ReliableServiceFeedbackAccess::OldestQualifiedOrdinary(Scheduler, {1, 2}),
			"queue evidence rejects another generation of the same slot");
		ActivePublicationLatency = Previous;
	}
	{
		using namespace gargantuan::runtime_detail;
		struct State {
			std::uint64_t Sequence = 0, At = 1'000'000;
			bool Qualified = false;
		} Capture;
		PublicationLatencySink Sink{&Capture,
			[](void *, ConnectionId) noexcept { return true; },
			[](void *, PublicationLatencyRecord) noexcept {},
			[](void *, const char *, ConnectionId, std::span<const std::byte>, std::uint64_t) noexcept {},
			[](void *Context, ConnectionId, std::span<const std::byte>) noexcept {
				auto &Value = *static_cast<State *>(Context);
				return OrdinaryDemandTag{++Value.Sequence, 1, Value.At, Value.Qualified};
			}};
		auto *Previous = ActivePublicationLatency; ActivePublicationLatency = &Sink;
		const ConnectionId Connection{7, 1};
		RecordingTransport Transport(Connection); NetworkScheduler Scheduler(Transport);
		const auto Limits = TestLimits(64, 32, 256, 128, 16);
		Check(Scheduler.RegisterConnection(Connection, Limits), "multi-priority queue evidence fixture registers");
		Check(Scheduler.Submit(*Intent(Connection, DeliveryMode::ReliableOrdered, TrafficClass::Background, 1, Limits)).Accepted(),
			"unqualified ordinary message precedes qualified work in one FIFO deque");
		Capture.Qualified = true; Capture.At += 100;
		Check(Scheduler.Submit(*Intent(Connection, DeliveryMode::ReliableOrdered, TrafficClass::Background, 2, Limits)).Accepted(),
			"qualified ordinary message follows the unqualified head");
		const auto ActualAnchor = detail::ReliableServiceFeedbackAccess::OldestQualifiedOrdinary(Scheduler, Connection);
		Check(ActualAnchor && *ActualAnchor && *ActualAnchor != Capture.At,
			"unqualified head cannot conceal a qualified queue deadline and diagnostics cannot supply its clock");
		for (const auto Traffic : {TrafficClass::Control, TrafficClass::ReliableApplication,
			TrafficClass::RealtimeState, TrafficClass::EphemeralApplication, TrafficClass::StructuralReplication}) {
			Capture.At += 100;
			Check(Scheduler.Submit(*Intent(Connection, DeliveryMode::ReliableOrdered, Traffic, 3, Limits)).Accepted(),
				"each remaining scheduler priority receives a bounded message");
		}
		Check(detail::ReliableServiceFeedbackAccess::OldestQualifiedOrdinary(Scheduler, Connection) == ActualAnchor,
			"minimum across all six queues is independent of precedence and excludes structural traffic");
		(void)Scheduler.Flush(Connection, SchedulerTickBudget::FromNetworkLimits(Limits));
		const auto Drained = detail::ReliableServiceFeedbackAccess::OldestQualifiedOrdinary(Scheduler, Connection);
		Check(Drained && *Drained == 0, "all priority queues drain their qualified anchor evidence");
		Check(!detail::ReliableServiceFeedbackAccess::OldestQualifiedOrdinary(Scheduler, {7, 2}) &&
			!detail::ReliableServiceFeedbackAccess::OldestQualifiedOrdinary(Scheduler, {8, 1}),
			"invalid generations and absent slots do not return empty valid certificates");
		ActivePublicationLatency = Previous;
	}
	try { gargantuan::test::TestReliableByteAdmission(); }
	catch (const std::exception &Failure) { Check(false, Failure.what()); }
	{
		const ConnectionId Connection{900, 1};
		RecordingTransport Transport(Connection);
		NetworkScheduler Scheduler(Transport);
		const auto Limits = TestLimits(64, 32, 256, 128, 4);
		Check(Scheduler.RegisterConnection(Connection, Limits), "session allowance registers its exact peer");
		detail::SessionSendAllowance Allowance;
		auto Queue = [&](unsigned int Value, TrafficClass Traffic, std::size_t Bytes) {
			auto Message = Intent(Connection, Traffic == TrafficClass::RealtimeState ? DeliveryMode::UnreliableSequenced
				: DeliveryMode::ReliableOrdered, Traffic, Value, Limits, Bytes,
				Traffic == TrafficClass::RealtimeState ? MessageOrder(RealtimeStateOrder{StateChannelId(1), RealtimeStateSequence(Value)})
				: MessageOrder{});
			Check(Message && Scheduler.Submit(std::move(*Message)).Accepted(), "bounded session probe queues normally");
		};
		Queue(1, TrafficClass::StructuralReplication, 64);
		const auto Early = Allowance.Flush(Scheduler, Connection, Limits);
		Queue(3, TrafficClass::RealtimeState, 32);
		Queue(2, TrafficClass::ReliableApplication, 32);
		const auto Late = Allowance.Flush(Scheduler, Connection, Limits);
		Check(Early.BytesSubmitted + Late.BytesSubmitted == 128 &&
			Early.MessagesSubmitted + Late.MessagesSubmitted == 3 &&
			Transport.SubmittedValues == std::vector<unsigned int>({1, 2, 3}),
			"late gameplay reaches transport with only residual capacity and structural-first order");
		Queue(4, TrafficClass::ReliableApplication, 1);
		Check(Allowance.Flush(Scheduler, Connection, Limits).Status == SchedulerFlushStatus::BudgetLimited &&
			Transport.SubmittedValues.size() == 3, "repeated service cannot mint a fresh byte allowance");
		Allowance.Reset();
		Check(Allowance.Flush(Scheduler, Connection, Limits).MessagesSubmitted == 1 &&
			Scheduler.GetStatistics(Connection)->QueuedMessages == 0, "remaining reliable work drains next step without duplication");
		Allowance.Reset();
		Queue(5, TrafficClass::StructuralReplication, 64);
		Transport.NextSendStatus = TransportOperationStatus::WouldBlock;
		Check(Allowance.Flush(Scheduler, Connection, Limits).Status == SchedulerFlushStatus::TransportBackpressured,
			"structural backpressure is preserved");
		Queue(6, TrafficClass::ReliableApplication, 16);
		Check(Allowance.Flush(Scheduler, Connection, Limits).MessagesSubmitted == 0 &&
			Scheduler.GetStatistics(Connection)->QueuedMessages == 2, "late work cannot retry/overtake a blocked structural flush");
		Allowance.Reset();
		Check(Allowance.Flush(Scheduler, Connection, Limits).MessagesSubmitted == 2 &&
			Transport.SubmittedValues == std::vector<unsigned int>({1, 2, 3, 4, 5, 6}),
			"backpressured reliable work recovers in order at the next service step");
		Scheduler.CancelConnection(Connection);
		Allowance.Reset();
		Check(Allowance.Flush(Scheduler, Connection, Limits).Status == SchedulerFlushStatus::InvalidConnection,
			"allowance cannot revive a disconnected generation");
		std::cout << "[Network:SessionAllowance] bytes=" << sizeof(Allowance) << "\n";
	}
	{
		const ConnectionId Connection{901, 1};
		RecordingTransport Transport(Connection);
		NetworkScheduler Scheduler(Transport);
		const auto Limits = TestLimits(8, 8, 64, 128, 1);
		Scheduler.RegisterConnection(Connection, Limits);
		detail::SessionSendAllowance Allowance;
		for (unsigned int Value : {1u, 2u}) {
			auto Message = Intent(Connection, DeliveryMode::ReliableOrdered, TrafficClass::ReliableApplication, Value, Limits);
			Scheduler.Submit(std::move(*Message));
			Allowance.Flush(Scheduler, Connection, Limits);
		}
		Check(Transport.SubmittedValues == std::vector<unsigned int>({1}) &&
			Scheduler.GetStatistics(Connection)->QueuedMessages == 1, "shared message cap binds despite unused bytes");
		Allowance.Reset();
		Check(Allowance.Flush(Scheduler, Connection, Limits).MessagesSubmitted == 1, "message-limited work makes next-step progress");
	}
	{
		using namespace gargantuan::runtime_detail;
		RecordingTransport Transport({1, 1});
		NetworkScheduler Scheduler(Transport);
		const auto Limits = TestLimits(64, 32, 256, 64, 4);
		Check(Scheduler.RegisterConnection(Transport.ActiveConnection, Limits), "diagnostic scheduler connection registers");
		WorkSample Sample{};
		WorkCapture Capture(&Sample);
		{
			WorkProducerScope Producer(WorkProducer::Structural);
			Check(Scheduler.Submit(*Intent(Transport.ActiveConnection, DeliveryMode::ReliableOrdered,
				TrafficClass::StructuralReplication, 1, Limits, 64, ReliableReplicationOrder{ReliableReplicationSequence{1}})).Accepted(),
				"diagnostic structural message accepted");
		}
		{
			WorkProducerScope Producer(WorkProducer::RpcResponse);
			Check(Scheduler.Submit(*Intent(Transport.ActiveConnection, DeliveryMode::ReliableOrdered,
				TrafficClass::ReliableApplication, 2, Limits, 8)).Accepted(), "diagnostic RPC accepted");
		}
		Check(Scheduler.Flush(Transport.ActiveConnection, {64, 4}).Status == SchedulerFlushStatus::BudgetLimited,
			"diagnostic annotation does not reorder RPC ahead of structural bytes");
		Transport.NextSendStatus = TransportOperationStatus::WouldBlock;
		Check(Scheduler.Flush(Transport.ActiveConnection, {64, 4}).Status == SchedulerFlushStatus::TransportBackpressured,
			"diagnostic annotation preserves transport backpressure");
		Check(Scheduler.Flush(Transport.ActiveConnection, {64, 4}).Status == SchedulerFlushStatus::Drained,
			"diagnostic annotated backlog drains");
		const auto &Structural = Sample.Producers[static_cast<std::size_t>(WorkProducer::Structural)];
		const auto &Rpc = Sample.Producers[static_cast<std::size_t>(WorkProducer::RpcResponse)];
		Check(Structural.Enqueued == 1 && Structural.Serviced == 1 && Structural.ServicedBytes == 64 &&
			Rpc.Enqueued == 1 && Rpc.Serviced == 1 && Rpc.ServicedBytes == 8 && Rpc.BudgetDeferrals == 1 &&
			Rpc.CapacityDeferrals == 1 && Rpc.QueueDepthMaximum == 1 && Transport.SubmittedValues == std::vector<unsigned int>{1, 2},
			"bounded producer counters account exactly without affecting selection or wire order");
		Check(Scheduler.CancelConnection(Transport.ActiveConnection), "diagnostic queue cancels with its peer");
	}
	using namespace gargantuan::network;
	using namespace std::chrono_literals;

	static_assert(std::is_abstract_v<INetworkScheduler>);
	static_assert(!std::is_pointer_v<SchedulerTickBudget>);

	auto Limits = TestLimits();
	auto Budget = SchedulerTickBudget::FromNetworkLimits(Limits);
	Check(Budget.IsValidFor(Limits) && !SchedulerTickBudget{63, 1}.IsValidFor(Limits),
		"scheduler tick budgets are explicit, bounded, and large enough for one valid message");
	Check(SchedulerTrafficPrecedence(TrafficClass::Control) == 0 &&
		SchedulerTrafficPrecedence(TrafficClass::StructuralReplication) == 1 &&
		SchedulerTrafficPrecedence(TrafficClass::Background) == 5 &&
		!SchedulerTrafficPrecedence(static_cast<TrafficClass>(255)),
		"traffic precedence is semantic and unknown classes fail closed");
	Check(SchedulerSubmitResult{SchedulerSubmitStatus::Accepted}.IsValid() &&
		!SchedulerSubmitResult{SchedulerSubmitStatus::ReliableBacklogExhausted}.IsValid(),
		"terminal reliable exhaustion requires a structured resource disconnect");
	Check(!SchedulerFlushResult{
		.Status = SchedulerFlushStatus::InvalidConnection,
		.MessagesSubmitted = 1,
		.BytesSubmitted = 1,
	}.IsValidFor(Budget), "failed flush results cannot claim that work was submitted");
	const SchedulerStatistics AccountedQueue{
		.QueuedReliableBytes = 64,
		.QueuedReliableMessages = 64,
		.QueuedMessages = 64,
	};
	auto ImpossibleQueue = AccountedQueue;
	++ImpossibleQueue.QueuedReliableMessages;
	++ImpossibleQueue.QueuedMessages;
	Check(AccountedQueue.IsValidFor(Limits) && !ImpossibleQueue.IsValidFor(Limits),
		"reliable message-count validity derives from queued bytes rather than a byte limit used as a count");

	{
		const ConnectionId Connection{1, 1};
		RecordingTransport Transport(Connection);
		SchedulerPolicyHarness Scheduler(Transport);
		Check(!Scheduler.RegisterConnection({}, Limits) && Scheduler.RegisterConnection(Connection, Limits) &&
			!Scheduler.RegisterConnection(Connection, Limits) && !Scheduler.RegisterConnection({1, 2}, Limits),
			"connection registration rejects invalid, duplicate, and live same-slot generations");
		auto Stale = Intent({1, 2}, DeliveryMode::ReliableOrdered, TrafficClass::Control, 1, Limits);
		Check(Stale && Scheduler.Submit(std::move(*Stale)).Status == SchedulerSubmitStatus::InvalidConnection,
			"invalid or stale connection identity fails closed at submission");

		auto WiderLimits = TestLimits(128, 64, 256, 128, 4);
		auto Oversized = Intent(Connection, DeliveryMode::ReliableOrdered, TrafficClass::Control,
			1, WiderLimits, 128);
		Check(Oversized && Scheduler.Submit(std::move(*Oversized)).Status == SchedulerSubmitStatus::IntentRejected,
			"an intent constructed under wider limits is revalidated against its registered session");
	}

	{
		const ConnectionId Connection{2, 1};
		RecordingTransport Transport(Connection);
		SchedulerPolicyHarness Scheduler(Transport);
		auto PolicyLimits = TestLimits(8, 8, 64, 8, 1);
		Scheduler.RegisterConnection(Connection, PolicyLimits);
		for (auto [Traffic, Value] : std::array{
			std::pair{TrafficClass::Background, 1u},
			std::pair{TrafficClass::ReliableApplication, 2u},
			std::pair{TrafficClass::StructuralReplication, 3u},
			std::pair{TrafficClass::Control, 4u},
		}) {
			auto Message = Intent(Connection, DeliveryMode::ReliableOrdered, Traffic, Value, PolicyLimits);
			Check(Message && Scheduler.Submit(std::move(*Message)).Accepted(), "reliable policy work is admitted");
		}
		for (unsigned int Tick = 0; Tick < 4; ++Tick)
			Scheduler.Flush(Connection, SchedulerTickBudget{8, 1});
		Check(Transport.SubmittedValues == std::vector<unsigned int>({4, 3, 2, 1}),
			"control and structural traffic have deterministic precedence over background work");
		auto Statistics = Scheduler.GetStatistics(Connection);
		Check(Statistics && Statistics->BudgetLimitedFlushes == 3 && Statistics->QueuedMessages == 0,
			"low-priority work remains bounded across budget-limited ticks and drains predictably");
	}

	{
		const ConnectionId Connection{3, 1};
		RecordingTransport Transport(Connection);
		SchedulerPolicyHarness Scheduler(Transport);
		auto QueueLimits = TestLimits(4, 4, 8, 4, 1);
		Scheduler.RegisterConnection(Connection, QueueLimits);
		for (unsigned int Value = 1; Value <= 2; ++Value) {
			auto Message = Intent(Connection, DeliveryMode::ReliableOrdered,
				TrafficClass::ReliableApplication, Value, QueueLimits, 4);
			Check(Message && Scheduler.Submit(std::move(*Message)).Accepted(),
				"reliable scheduler queue accepts work within its byte ceiling");
		}
		auto Overflow = Intent(Connection, DeliveryMode::ReliableOrdered,
			TrafficClass::ReliableApplication, 3, QueueLimits, 4);
		auto Result = Scheduler.Submit(std::move(*Overflow));
		Check(Result.Status == SchedulerSubmitStatus::ReliableBacklogExhausted && Result.IsTerminal() &&
			Result.TerminalDisconnect->Reason == DisconnectReason::ResourceExhaustion,
			"hard reliable backlog exhaustion is structured and terminal rather than a silent drop");
		auto Statistics = Scheduler.GetStatistics(Connection);
		Check(Statistics && Statistics->QueuedMessages == 0 && Statistics->QueuedReliableBytes == 0 &&
			Statistics->ReliableBacklogExhaustions == 1,
			"terminal reliable exhaustion clears queued scheduler state safely");
	}

	{
		const ConnectionId Connection{4, 1};
		RecordingTransport Transport(Connection);
		SchedulerPolicyHarness Scheduler(Transport);
		auto QueueLimits = TestLimits(8, 8, 64, 8, 2);
		Scheduler.RegisterConnection(Connection, QueueLimits);
		auto Message = Intent(Connection, DeliveryMode::ReliableOrdered,
			TrafficClass::ReliableApplication, 1, QueueLimits);
		Scheduler.Submit(std::move(*Message));
		Transport.NextSendStatus = TransportOperationStatus::WouldBlock;
		auto Backpressure = Scheduler.Flush(Connection, SchedulerTickBudget{8, 2});
		auto Before = Scheduler.GetStatistics(Connection);
		Check(Backpressure.Status == SchedulerFlushStatus::TransportBackpressured && Before &&
			Before->QueuedMessages == 1 && Before->TransportBackpressureEvents == 1,
			"temporary transport backpressure retains accepted reliable work for a later flush");
		auto Drained = Scheduler.Flush(Connection, SchedulerTickBudget{8, 2});
		Check(Drained.Status == SchedulerFlushStatus::Drained && Transport.SubmittedValues ==
			std::vector<unsigned int>({1}), "a later flush drains temporarily backpressured reliable work exactly once");
	}

	{
		const ConnectionId Connection{41, 1};
		RecordingTransport Transport(Connection);
		SchedulerPolicyHarness Scheduler(Transport);
		auto QueueLimits = TestLimits(8, 8, 64, 8, 2);
		Scheduler.RegisterConnection(Connection, QueueLimits);
		for (unsigned int Value = 1; Value <= 2; ++Value) {
			auto Message = Intent(Connection, DeliveryMode::ReliableOrdered,
				TrafficClass::ReliableApplication, Value, QueueLimits);
			Scheduler.Submit(std::move(*Message));
		}
		Transport.NextSendStatus = TransportOperationStatus::ResourceExhausted;
		Transport.NextTerminalDisconnect = DisconnectInfo{
			DisconnectReason::ResourceExhaustion, "transport queue failed"};
		auto Failure = Scheduler.Flush(Connection, SchedulerTickBudget{8, 2});
		auto Statistics = Scheduler.GetStatistics(Connection);
		auto Later = Intent(Connection, DeliveryMode::ReliableOrdered,
			TrafficClass::Control, 3, QueueLimits);
		Check(Failure.Status == SchedulerFlushStatus::TerminalFailure && Failure.IsTerminal() && Statistics &&
			Statistics->QueuedMessages == 0 && Statistics->QueuedReliableBytes == 0 &&
			Scheduler.Submit(std::move(*Later)).Status == SchedulerSubmitStatus::InvalidConnection,
			"terminal transport failure clears scheduler state and rejects later work for that generation");
		const ConnectionId Replacement{41, 2};
		Check(Scheduler.RegisterConnection(Replacement, QueueLimits) && Scheduler.CancelConnection(Connection) &&
			Scheduler.GetStatistics(Replacement).has_value(),
			"cancelling stale terminal state cannot remove a newer registered generation in the same slot");
	}

	{
		const ConnectionId Connection{5, 1};
		RecordingTransport Transport(Connection);
		SchedulerPolicyHarness Scheduler(Transport);
		auto QueueLimits = TestLimits(8, 8, 64, 8, 2);
		Scheduler.RegisterConnection(Connection, QueueLimits);
		for (unsigned int Value = 1; Value <= 3; ++Value) {
			auto Message = Intent(Connection, DeliveryMode::UnreliableUnordered,
				TrafficClass::EphemeralApplication, Value, QueueLimits);
			auto Result = Scheduler.Submit(std::move(*Message));
			Check((Value <= 2 && Result.Accepted()) ||
				(Value == 3 && Result.Status == SchedulerSubmitStatus::DroppedUnreliable),
				"ordinary unreliable admission drops excess congestion before transport");
		}
		auto Statistics = Scheduler.GetStatistics(Connection);
		auto TransportStatistics = Transport.GetStatistics(Connection);
		Check(Statistics && Statistics->QueuedMessages == 2 && Statistics->QueuedUnreliableMessages == 2 &&
			Statistics->IsValidFor(QueueLimits) &&
			Statistics->UnreliableMessagesDroppedBeforeTransport == 1 && TransportStatistics &&
			TransportStatistics->DroppedUnreliableMessages == 0,
			"scheduler drops remain separate from transport drop statistics and do not accumulate");
	}

	{
		const ConnectionId Connection{6, 1};
		RecordingTransport Transport(Connection);
		SchedulerPolicyHarness Scheduler(Transport);
		auto QueueLimits = TestLimits(8, 8, 64, 8, 4);
		Scheduler.RegisterConnection(Connection, QueueLimits);
		auto Control = Intent(Connection, DeliveryMode::ReliableOrdered, TrafficClass::Control,
			9, QueueLimits);
		auto Older = Intent(Connection, DeliveryMode::UnreliableSequenced, TrafficClass::RealtimeState,
			1, QueueLimits, 1, RealtimeStateOrder{StateChannelId(7), RealtimeStateSequence(1)});
		auto Newer = Intent(Connection, DeliveryMode::UnreliableSequenced, TrafficClass::RealtimeState,
			2, QueueLimits, 1, RealtimeStateOrder{StateChannelId(7), RealtimeStateSequence(2)});
		auto Newest = Intent(Connection, DeliveryMode::UnreliableSequenced, TrafficClass::RealtimeState,
			3, QueueLimits, 1, RealtimeStateOrder{StateChannelId(7), RealtimeStateSequence(3)});
		auto Stale = Intent(Connection, DeliveryMode::UnreliableSequenced, TrafficClass::RealtimeState,
			3, QueueLimits, 1, RealtimeStateOrder{StateChannelId(7), RealtimeStateSequence(1)});
		Check(Scheduler.Submit(std::move(*Control)).Accepted() && Scheduler.Submit(std::move(*Older)).Accepted() &&
			Scheduler.Submit(std::move(*Newer)).Status == SchedulerSubmitStatus::AcceptedWithSupersession &&
			Scheduler.Submit(std::move(*Newest)).Status == SchedulerSubmitStatus::AcceptedWithSupersession &&
			Scheduler.Submit(std::move(*Stale)).Status == SchedulerSubmitStatus::DroppedUnreliable,
			"repeated newer unsent state deterministically supersedes older state in the same channel");
		auto Limited = Scheduler.Flush(Connection, SchedulerTickBudget{8, 1});
		auto Final = Intent(Connection, DeliveryMode::UnreliableSequenced, TrafficClass::RealtimeState,
			4, QueueLimits, 1, RealtimeStateOrder{StateChannelId(7), RealtimeStateSequence(4)});
		Check(Limited.Status == SchedulerFlushStatus::BudgetLimited &&
			Scheduler.Submit(std::move(*Final)).Status == SchedulerSubmitStatus::AcceptedWithSupersession,
			"a newer state supersedes retained state after a higher-priority budget-limited flush");
		Scheduler.Flush(Connection, SchedulerTickBudget{8, 4});
		auto Statistics = Scheduler.GetStatistics(Connection);
		Check(Transport.SubmittedValues == std::vector<unsigned int>({9, 4}) && Statistics &&
			Statistics->SequencedStatesSuperseded == 3 &&
			Statistics->UnreliableMessagesDroppedBeforeTransport == 1 && Statistics->QueuedMessages == 0 &&
			Statistics->QueuedUnreliableMessages == 0 && Statistics->IsValidFor(QueueLimits),
			"only the newest retained sequence reaches transport without count or byte drift");
	}

	{
		const ConnectionId Connection{61, 1};
		RecordingTransport Transport(Connection);
		NetworkScheduler Scheduler(Transport);
		auto QueueLimits = TestLimits(8, 8, 64, 8, 4);
		Scheduler.RegisterConnection(Connection, QueueLimits);
		const StateChannelId Channel{88};
		auto OldPublication = Intent(
			Connection,
			DeliveryMode::UnreliableSequenced,
			TrafficClass::RealtimeState,
			100,
			QueueLimits,
			1,
			RemoteEventOrder{Channel, RemotePublicationId(1), RemoteEventSequence(100)}
		);
		auto NewPublication = Intent(
			Connection,
			DeliveryMode::UnreliableSequenced,
			TrafficClass::RealtimeState,
			1,
			QueueLimits,
			1,
			RemoteEventOrder{Channel, RemotePublicationId(2), RemoteEventSequence(1)}
		);
		Check(
			OldPublication && NewPublication && Scheduler.Submit(std::move(*OldPublication)).Accepted() &&
				Scheduler.Submit(std::move(*NewPublication)).Accepted(),
			"a new Remote publication owns a distinct scheduler supersession domain"
		);
		Scheduler.Flush(Connection, SchedulerTickBudget{8, 4});
		Check(
			Transport.SubmittedValues == std::vector<unsigned int>({100, 1}),
			"old high sequence cannot supersede new low sequence across publication lifetimes"
		);
	}

	{
		const ConnectionId Connection{7, 1};
		RecordingTransport Transport(Connection);
		SchedulerPolicyHarness Scheduler(Transport);
		auto BurstLimits = TestLimits(1, 1, 6000, 4096, 4096);
		Scheduler.RegisterConnection(Connection, BurstLimits);
		bool Accepted = true;
		for (unsigned int Value = 0; Value < 5000; ++Value) {
			auto Message = Intent(Connection, DeliveryMode::ReliableOrdered,
				TrafficClass::Background, Value, BurstLimits);
			Accepted = Accepted && Message && Scheduler.Submit(std::move(*Message)).Accepted();
		}
		auto First = Scheduler.Flush(Connection, SchedulerTickBudget{4096, 4096});
		auto Second = Scheduler.Flush(Connection, SchedulerTickBudget{4096, 4096});
		auto Statistics = Scheduler.GetStatistics(Connection);
		Check(Accepted && First.Status == SchedulerFlushStatus::BudgetLimited &&
			First.MessagesSubmitted == 4096 && First.BytesSubmitted == 4096 &&
			Second.Status == SchedulerFlushStatus::Drained && Second.MessagesSubmitted == 904 && Statistics &&
			Statistics->QueuedMessages == 0 && Statistics->QueuedReliableBytes == 0 &&
			Statistics->QueuedReliableMessages == 0 && Statistics->IsValidFor(BurstLimits),
			"a bounded 5000-message producer burst never exceeds per-tick budgets and drains predictably");
	}

	{
		const ConnectionId Connection{70, 1};
		RecordingTransport Transport(Connection);
		NetworkScheduler Scheduler(Transport, 64);
		auto FairLimits = TestLimits(1, 1, 64, 32, 32);
		Check(Scheduler.RegisterConnection(Connection, FairLimits), "production scheduler registers fairness peer");
		for (unsigned int Value = 1; Value <= 16; ++Value) {
			auto Structural = Intent(
				Connection,
				DeliveryMode::ReliableOrdered,
				TrafficClass::StructuralReplication,
				Value,
				FairLimits
			);
			Check(Structural && Scheduler.Submit(std::move(*Structural)).Accepted(), "structural burst is admitted");
		}
		for (unsigned int Value = 101; Value <= 102; ++Value) {
			auto Application = Intent(
				Connection,
				DeliveryMode::ReliableOrdered,
				TrafficClass::ReliableApplication,
				Value,
				FairLimits
			);
			Check(Application && Scheduler.Submit(std::move(*Application)).Accepted(), "reliable application work is admitted");
		}
		auto FairFlush = Scheduler.Flush(Connection, SchedulerTickBudget{9, 9});
		Check(
			FairFlush.Status == SchedulerFlushStatus::BudgetLimited &&
				Transport.SubmittedValues == std::vector<unsigned int>({1, 2, 3, 4, 5, 6, 7, 8, 101}),
			"bounded structural precedence guarantees reliable application service during sustained replication"
		);
	}

	{
		const ConnectionId PeerA{71, 1};
		const ConnectionId PeerB{72, 1};
		const ConnectionId PeerC{73, 1};
		RecordingTransport Transport(PeerA);
		NetworkScheduler Scheduler(Transport, 8);
		auto AggregateLimits = TestLimits(4, 4, 8, 4, 4);
		Check(
			Scheduler.RegisterConnection(PeerA, AggregateLimits) &&
				Scheduler.RegisterConnection(PeerB, AggregateLimits) &&
				Scheduler.RegisterConnection(PeerC, AggregateLimits),
			"production scheduler registers aggregate-budget peers"
		);
		for (const auto Peer : {PeerA, PeerB}) {
			auto Message = Intent(
				Peer, DeliveryMode::ReliableOrdered, TrafficClass::ReliableApplication, Peer.Slot, AggregateLimits, 4
			);
			Check(Message && Scheduler.Submit(std::move(*Message)).Accepted(), "aggregate reliable work fits ceiling");
		}
		auto Overflow = Intent(
			PeerB, DeliveryMode::ReliableOrdered, TrafficClass::ReliableApplication, 9, AggregateLimits, 1
		);
		auto OverflowResult = Scheduler.Submit(std::move(*Overflow));
		Check(
			OverflowResult.Status == SchedulerSubmitStatus::ReliableBacklogExhausted &&
				OverflowResult.IsTerminal(),
			"aggregate reliable queue exhaustion is bounded and terminal for the submitting peer"
		);
		auto Replacement = Intent(
			PeerC, DeliveryMode::ReliableOrdered, TrafficClass::ReliableApplication, 10, AggregateLimits, 4
		);
		Check(
			Replacement && Scheduler.Submit(std::move(*Replacement)).Accepted(),
			"terminal peer cleanup releases its aggregate reliable queue charge"
		);
	}

	{
		SimulatedTransportConfiguration Configuration;
		Configuration.BaseLatency = 10ms;
		Configuration.BandwidthBytesPerSecond = MaximumSimulatedBandwidthBytesPerSecond;
		auto Network = SimulatedNetwork::Create(Configuration);
		auto Server = Network->CreateTransport();
		auto Client = Network->CreateTransport();
		auto SessionLimits = TestLimits(8, 8, 64, 8, 4);
		Check(Server->Start({TransportRole::Server, {"scheduler-proof", 1}, SessionLimits, {}}).Succeeded() &&
			Client->Start({TransportRole::Client, {"scheduler-proof", 1}, SessionLimits, {}}).Succeeded(),
			"scheduler proof establishes an in-memory transport pair");
		Network->Pump();
		auto ServerConnection = ConnectedId(Drain(Server));
		auto ClientConnection = ConnectedId(Drain(Client));
		SchedulerPolicyHarness Scheduler(*Client);
		Scheduler.RegisterConnection(ClientConnection, SessionLimits);
		auto Message = Intent(ClientConnection, DeliveryMode::ReliableOrdered,
			TrafficClass::Control, 9, SessionLimits);
		Check(Message && Scheduler.Submit(std::move(*Message)).Accepted() && Drain(Server).empty() &&
			Client->GetStatistics(ClientConnection)->MessagesSent == 0,
			"Submit queues semantic intent and does not imply immediate transport submission or delivery");
		auto Flush = Scheduler.Flush(ClientConnection, SchedulerTickBudget{8, 4});
		Check(Flush.Status == SchedulerFlushStatus::Drained && Flush.MessagesSubmitted == 1 &&
			Drain(Server).empty() && Client->GetStatistics(ClientConnection)->MessagesSent == 1,
			"Flush makes eligible work available to transport but is not a remote acknowledgement");
		(void)Network->Advance(11ms);
		Network->Pump();
		bool Received = false;
		for (const auto &Event : Drain(Server))
			if (const auto *MessageEvent = std::get_if<ReceivedMessageEvent>(&Event))
				Received = MessageEvent->Connection == ServerConnection &&
					std::to_integer<unsigned int>(MessageEvent->Payload.front()) == 9;
		Check(Received, "the simulator delivers flushed work only after explicit deterministic time and pump");
	}

	Check(RunPolicyTrace() == RunPolicyTrace(),
		"identical scheduler state, intent order, limits, and ticks produce identical submission traces");

	if (Failures == 0) std::cout << "All scheduler contract tests passed\n";
	return Failures == 0 ? 0 : 1;
}
