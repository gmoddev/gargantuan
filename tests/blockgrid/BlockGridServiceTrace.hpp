// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "../../src/runtime/PublicationLatencyDiagnostics.hpp"
#include "gargantuan/network/BlockGridStream.hpp"
#include "gargantuan/network/CharacterProtocol.hpp"
#include "gargantuan/network/GameSession.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <list>
#include <stdexcept>
#include <string_view>

namespace gargantuan::blockgrid::test {
	using namespace network;

	// Exact payload matching belongs to this short, lossless fixture only.
	// No borrowed span survives the adapter call or enters the engine.
	struct ServicePeer {
		struct Flight {
			std::vector<std::byte> Bytes;
			std::uint64_t Tick, At;
			int Sample;
		};
		struct Latency { int Sample; std::uint64_t Ticks, Ns; };
		std::array<Latency, 1024> Motion{};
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
				GridBytes += Payload.size();
				++Grids;
			}
			if (Sample >= 0 && IsMotion(Payload)) ++MotionSent;
			if (Ordered) ++Accepted;
			(Ordered ? Reliable : Unreliable).push_back({{Payload.begin(), Payload.end()}, Tick, At, Sample});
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
				Motion[MotionCount++] = {Item->Sample, Tick - Item->Tick, At - Item->At};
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
					if (std::string_view(Stage) == "ClientCallback")
						static_cast<ServicePeer *>(Context)->Receive(Id, Payload, At);
				}};
			struct Restore {
				PublicationLatencySink *Previous = ActivePublicationLatency;
				~Restore() { ActivePublicationLatency = Previous; }
			} Scope;
			ActivePublicationLatency = &Sink;
			(void)Session.Poll();
			if (Invalid) throw std::runtime_error("unexpected, reordered or stale callback");
		}
	};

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
