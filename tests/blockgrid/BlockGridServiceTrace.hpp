// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "../../src/network/GnsServiceDiagnostics.hpp"
#include "../../src/runtime/PublicationLatencyDiagnostics.hpp"
#include "gargantuan/network/BlockGridStream.hpp"
#include "gargantuan/network/CharacterProtocol.hpp"
#include "gargantuan/network/GameSession.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <list>
#include <memory>
#include <ostream>
#include <stdexcept>
#include <string_view>

namespace gargantuan::blockgrid::test {
	using namespace network;

	// Opt in on the moving connection only. GNS status reads take locks, so
	// keep this separate from the ordinary timing control. Correlate a single
	// connection generation by native message number and the exact flight.
	struct NativeTiming {
		struct Frame {
			int Sample;
			network::detail::GnsServiceRecord Queued, Received;
			std::uint64_t Accepted = 0, Callback = 0, Handled = 0;
		};
		std::array<Frame, 1024> Frames{};
		std::size_t Count = 0;
		Frame *Handling = nullptr;
		network::detail::GnsServiceRecord Last;
		bool Invalid = false;

		struct Scope {
			network::detail::GnsServiceSink *Previous = network::detail::ActiveGnsService;
			network::detail::GnsServiceSink Observer{};
			explicit Scope(NativeTiming *Timing, bool Sending = false) {
				if (!Timing) return;
				Observer.Context = Timing;
				Observer.Interested = Sending ? SendingState : ReceivingState;
				Observer.Record = [](void *Context, network::detail::GnsServiceRecord Record, std::span<const std::byte>) noexcept {
					auto &Self = *static_cast<NativeTiming *>(Context);
					if (std::string_view(Record.Stage) == "GnsQueued") {
						Self.Last = Record;
						return;
					}
					for (auto I = Self.Count; I > 0; --I) {
						auto &Entry = Self.Frames[I - 1];
						if (Entry.Queued.MessageNumber != Record.MessageNumber) continue;
						if (Entry.Received.Nanoseconds) Self.Invalid = true;
						Entry.Received = Record;
						return;
					}
					// Warmup and drain traffic have no measured flight.
				};
				network::detail::ActiveGnsService = &Observer;
			}
			~Scope() { network::detail::ActiveGnsService = Previous; }
			static bool SendingState(void *, const char *Stage, std::span<const std::byte> Payload) noexcept;
			static bool ReceivingState(void *, const char *Stage, std::span<const std::byte> Payload) noexcept;
		};

		Frame *Accept(int Sample, ConnectionId Server, std::uint64_t At) {
			if (Count == Frames.size() || Last.Connection != Server || Last.MessageNumber <= 0 ||
				!Last.Nanoseconds || Last.Nanoseconds > At || (Count && Last.MessageNumber <= Frames[Count - 1].Queued.MessageNumber))
				throw std::runtime_error("missing or ambiguous native submission");
			auto &Entry = Frames[Count++];
			Entry.Sample = Sample;
			Entry.Queued = Last;
			Entry.Accepted = At;
			return &Entry;
		}

		void Report(std::ostream &Out, ConnectionId Local, std::size_t Expected) const {
			if (Invalid || Count != Expected) throw std::runtime_error("native trace count mismatch");
			for (std::size_t I = 0; I < Count; ++I) {
				const auto &Entry = Frames[I];
				const auto &Q = Entry.Queued;
				const auto &R = Entry.Received;
				if (R.Connection != Local || R.ReceiveAgeUs < 0 || R.Bytes != Q.Bytes || R.Nanoseconds < Entry.Accepted ||
					Entry.Callback < R.Nanoseconds || Entry.Handled < Entry.Callback)
					throw std::runtime_error("incomplete native receive or callback");
				Out << "[Network:ServiceNative] i=" << Entry.Sample << " number=" << Q.MessageNumber
					<< " rate=" << Q.Rate << " min=" << Q.RateMin << " max=" << Q.RateMax << " pending=" << Q.PendingReliable
					<< " unacked=" << Q.UnackedReliable << " pendingUnreliable=" << Q.PendingUnreliable << " queueUs=" << Q.QueueUs
					<< " accepted=" << Entry.Accepted << " observed=" << R.Nanoseconds << " ageUs=" << R.ReceiveAgeUs
					<< " callback=" << Entry.Callback << " handled=" << Entry.Handled << '\n';
			}
		}
	};

	// Exact payload matching belongs to this short, lossless fixture only.
	// No borrowed span survives the adapter call or enters the engine.
	struct ServicePeer {
		struct Flight {
			std::vector<std::byte> Bytes;
			std::uint64_t Tick, At;
			int Sample;
			NativeTiming::Frame *Native;
		};
		struct Latency { int Sample; std::uint64_t Ticks, Ns, Callback; };
		struct GridTraffic {
			std::size_t Frames{}, Bytes{}, Fragments{}, Literal{}, Largest{}, Cancellations{}, Offers{}, Retaining{};
			void Observe(std::span<const std::byte> Payload) {
				const auto Frame = DecodeGridStream(Payload);
				if (!Frame) throw std::runtime_error("malformed outbound grid frame");
				++Frames;
				Bytes += Payload.size();
				if (Frame->Kind == GridStreamKind::Forget) ++Cancellations;
				if (Frame->Kind == GridStreamKind::Offer) {
					++Offers;
					if (Frame->RetainsController) ++Retaining;
				}
				if (Frame->Kind != GridStreamKind::Fragment) return;
				++Fragments;
				Literal += Frame->Fragment.size();
				Largest = std::max(Largest, Frame->Fragment.size());
			}
			void Report(std::ostream &Out, const char *Window, const char *Peer, std::uint64_t Duration) const {
				Out << "[Network:ServiceBulk] phase=" << Window << " peer=" << Peer << " ns=" << Duration
					<< " frames=" << Frames << " bytes=" << Bytes << " fragments=" << Fragments << " literal=" << Literal
					<< " largest=" << Largest << " cancels=" << Cancellations << '\n';
			}
		} Traffic;
		std::array<Latency, 1024> Motion{};
		std::unique_ptr<NativeTiming> Timing;
		std::list<Flight> Reliable, Unreliable;
		ConnectionId Server, Local;
		bool Stopping = false, Closed = false, Invalid = false, Blocked = false;
		unsigned BlocksLeft = 0, Blocks = 0, Recovered = 0, RejectedAfterStop = 0;
		std::vector<std::byte> Held;
		std::uint64_t HeldAt = 0, RecoveryNs = 0, Tick = 0;
		std::size_t Bytes = 0, Messages = 0, GridBytes = 0, MotionCount = 0;
		std::size_t Accepted = 0, Delivered = 0, Grids = 0, MotionSent = 0;
		int Sample = -1;

		void Begin(std::uint64_t Now, int Index) {
			Bytes = Messages = GridBytes = 0;
			Tick = Now;
			Sample = Index;
			Blocked = false;
		}

		bool Refuse(std::span<const std::byte> Payload) {
			if (Blocked || Closed) throw std::runtime_error("retry in a blocked step or send after close");
			if (Held.empty() && BlocksLeft && IsGridStream(Payload)) {
				Held.assign(Payload.begin(), Payload.end());
				HeldAt = runtime_detail::PublicationLatencyNow();
			}
			if (Held.empty()) return false;
			if (!std::ranges::equal(Payload, Held)) throw std::runtime_error("blocked grid head changed");
			if (!BlocksLeft) return false;
			--BlocksLeft;
			++Blocks;
			Blocked = true;
			return true;
		}

		static bool IsMotion(std::span<const std::byte> Payload) noexcept {
			return Payload.size() >= 7 && std::memcmp(Payload.data(), "GCHR", 4) == 0 &&
				static_cast<CharacterMessageKind>(Payload[6]) == CharacterMessageKind::StateFrame;
		}

		void Accept(const NetworkMessageIntent &Message, std::uint64_t At) {
			if (!Held.empty()) {
				RecoveryNs = At - HeldAt;
				Held.clear();
				++Recovered;
			}
			const auto &Payload = Message.Payload();
			const bool Ordered = Message.Delivery() == DeliveryMode::ReliableOrdered;
			Bytes += Payload.size();
			++Messages;
			if (IsGridStream(Payload)) {
				if (!Ordered) throw std::runtime_error("grid lost reliable delivery");
				Traffic.Observe(Payload);
				GridBytes += Payload.size();
				++Grids;
			}
			NativeTiming::Frame *Native = nullptr;
			if (Sample >= 0 && IsMotion(Payload)) {
				++MotionSent;
				if (Timing) Native = Timing->Accept(Sample, Server, At);
			}
			if (Ordered) ++Accepted;
			(Ordered ? Reliable : Unreliable).push_back({{Payload.begin(), Payload.end()}, Tick, At, Sample, Native});
		}

		void Receive(ConnectionId Id, std::span<const std::byte> Payload, std::uint64_t At) noexcept {
			if (!Local.IsValid()) Local = Id;
			if (Stopping || Closed || Local != Id) { Invalid = true; return; }
			const auto Match = [&](const Flight &Item) { return std::ranges::equal(Payload, Item.Bytes); };
			const bool Ordered = !Reliable.empty() && Match(Reliable.front());
			auto &Queue = Ordered ? Reliable : Unreliable;
			auto Item = Ordered ? Queue.begin() : std::find_if(Queue.begin(), Queue.end(), Match);
			if (Item == Queue.end()) { Invalid = true; return; }
			if (Item->Sample >= 0 && IsMotion(Payload)) {
				if (MotionCount == Motion.size()) { Invalid = true; return; }
				Motion[MotionCount++] = {Item->Sample, Tick - Item->Tick, At - Item->At, At};
			}
			if (Timing && Item->Native) {
				Item->Native->Callback = At;
				Timing->Handling = Item->Native;
			}
			if (Ordered) ++Delivered;
			Queue.erase(Item);
		}

		void Poll(GameSession &Session) {
			using namespace runtime_detail;
			PublicationLatencySink Sink{this,
				[](void *, ConnectionId) noexcept { return true; },
				[](void *, PublicationLatencyRecord) noexcept {},
				[](void *Context, const char *Stage, ConnectionId Id, std::span<const std::byte> Payload,
					std::uint64_t At) noexcept {
					auto &Peer = *static_cast<ServicePeer *>(Context);
					if (std::string_view(Stage) == "ClientCallback") Peer.Receive(Id, Payload, At);
					else if (Peer.Timing && Peer.Timing->Handling && std::string_view(Stage) == "ClientHandled") {
						Peer.Timing->Handling->Handled = At;
						Peer.Timing->Handling = nullptr;
					}
				}};
			struct Restore {
				PublicationLatencySink *Previous = ActivePublicationLatency;
				~Restore() { ActivePublicationLatency = Previous; }
			} Scope;
			ActivePublicationLatency = &Sink;
			NativeTiming::Scope Record(Timing.get());
			(void)Session.Poll();
			if (Invalid) throw std::runtime_error("unexpected, reordered or stale callback");
		}
	};

	inline bool NativeTiming::Scope::SendingState(void *, const char *Stage, std::span<const std::byte> Payload) noexcept {
		return std::string_view(Stage) == "GnsQueued" && ServicePeer::IsMotion(Payload);
	}
	inline bool NativeTiming::Scope::ReceivingState(void *, const char *Stage, std::span<const std::byte> Payload) noexcept {
		return std::string_view(Stage) == "GnsReceive" && ServicePeer::IsMotion(Payload);
	}

	class ServiceTransport final : public IGameTransport {
	  public:
		explicit ServiceTransport(std::shared_ptr<IGameTransport> Value) : Inner(std::move(Value)) {}
		std::array<ServicePeer, 3> Peers;
		std::size_t Joined = 0;
		TransportOperationResult Start(const TransportStartConfiguration &Config) override {
			Limits = Config.AdvertisedLimits;
			return Inner->Start(Config);
		}
		TransportOperationResult Stop(DisconnectInfo Info) override { return Inner->Stop(std::move(Info)); }
		TransportOperationResult Disconnect(ConnectionId Id, DisconnectInfo Info) override {
			return Inner->Disconnect(Id, std::move(Info));
		}
		TransportOperationResult Send(const NetworkMessageIntent &Message) override {
			auto &Peer = FindPeer(Message.Destination());
			if (Peer.Refuse(Message.Payload())) return {.Status = TransportOperationStatus::WouldBlock};
			NativeTiming::Scope Record(Peer.Timing.get(), true);
			const auto Result = Inner->Send(Message);
			if (Result.Succeeded()) {
				Peer.Accept(Message, runtime_detail::PublicationLatencyNow());
				if (Peer.Bytes > Limits.MaximumSendBytesPerTick || Peer.Messages > Limits.MaximumMessagesPerTick)
					throw std::runtime_error("server exceeded one peer's negotiated step allowance");
			} else if (Result.Status != TransportOperationStatus::WouldBlock) {
				if (!Peer.Stopping) throw std::runtime_error("transport rejected live service traffic");
				++Peer.RejectedAfterStop;
			}
			return Result;
		}
		std::size_t PollEvents(std::span<TransportEvent> Output) override {
			const auto Count = Inner->PollEvents(Output);
			for (const auto &Event : Output.first(Count)) {
				if (const auto *State = std::get_if<ConnectionStateEvent>(&Event)) {
					// The three joins are serialized by the test.
					if (State->Current == ConnectionState::Connected) Peers.at(Joined++).Server = State->Connection;
					if (State->Current == ConnectionState::Closed) FindPeer(State->Connection).Closed = true;
				}
			}
			return Count;
		}
		std::optional<std::size_t> GetAvailableDatagramBytes(ConnectionId Id) const override {
			return Inner->GetAvailableDatagramBytes(Id);
		}
		std::optional<NetworkStatistics> GetStatistics(ConnectionId Id) const override { return Inner->GetStatistics(Id); }
	  private:
		ServicePeer &FindPeer(ConnectionId Id) {
			for (auto &Peer : Peers) if (Peer.Server == Id) return Peer;
			throw std::runtime_error("unexpected service connection");
		}
		std::shared_ptr<IGameTransport> Inner;
		NetworkLimits Limits;
	};
}
