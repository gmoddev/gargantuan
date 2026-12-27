#pragma once

#include "../cmake/gns/ServiceTimingDiagnostics.hpp"
#include "../src/runtime/PublicationLatencyDiagnostics.hpp"
#include "gargantuan/network/GameNetworkingSocketsTransport.hpp"
#include "gargantuan/network/GameSession.hpp"
#include "gargantuan/network/RemoteProtocol.hpp"

#include <array>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace gargantuan::test_detail {
#if defined(GARGANTUAN_GAMEPLAY_WORKLOAD_ALLOCATIONS)
	inline thread_local std::size_t PollPayloadSize = 0, PollPayloadAllocations = 0;
#endif

	// Optional isolated loopback workload. The callbacks observe scalars only
	// and never keep a span into a released SteamNetworkingMessage_t.
	struct GnsPollCapture {
		struct Arrival {
			network::ConnectionId Peer;
			std::uint64_t At = 0, Residence = 0;
			std::int64_t ReadyUs = -1;
			std::size_t Depth = 0, Call = 0;
		};
		struct Poll {
			std::uint64_t Acquired = 0, Wait = 0, Hold = 0, Receive = 0, Wall = 0;
			std::size_t Read = 0, Given = 0, Allocations = 0;
		};
		std::array<Arrival, 384> Arrivals{};
		std::array<Poll, 256> Calls{};
		std::size_t Count = 0, Index = 0;
		bool Invalid = false;
		runtime_detail::PublicationLatencySink Receiver{
			.Context = this, .Selected = [](void *, network::ConnectionId) noexcept { return true; },
			.NativeReceive = [](void *Context, network::ConnectionId Peer, std::span<const std::byte>,
				std::uint64_t At, std::uint64_t, std::int64_t Age, std::size_t Depth, std::int64_t) noexcept {
				auto &Self = *static_cast<GnsPollCapture *>(Context);
				if (Self.Count == Self.Arrivals.size() || Age < 0) { Self.Invalid = true; return; }
				Self.Arrivals[Self.Count++] = {Peer, At, 0, Age, Depth, Self.Index};
			}};
		SteamNetworkingSocketsLib::GargantuanServiceTimingSink Timing{
			.Context = this,
			.Record = [](void *Context, const SteamNetworkingSocketsLib::GargantuanServiceTimingRecord &Entry) noexcept {
				using namespace SteamNetworkingSocketsLib;
				if (!(Entry.Flags & GargantuanNamedCallsiteFlag)) return;
				auto &Self = *static_cast<GnsPollCapture *>(Context);
				if (!Entry.ClockValid) { Self.Invalid = true; return; }
				auto &Call = Self.Calls[Self.Index];
				if (Entry.Detail == static_cast<std::uint64_t>(GargantuanServiceCallsite::AdapterMutex)) {
					Call.Acquired = Entry.EndQpc;
					Call.Wait = Entry.EndQpc - Entry.BeginQpc;
				} else if (Entry.Detail == static_cast<std::uint64_t>(GargantuanServiceCallsite::PollReceive))
					Call.Receive += Entry.EndQpc - Entry.BeginQpc;
			},
			.CaptureCallsites = true};
	};

	inline void MeasureGnsPoll(bool Observe) {
		using namespace network;
		using namespace std::chrono_literals;
		using runtime_detail::PublicationLatencyNow;
		using Clock = std::chrono::steady_clock;
		auto Require = [](bool Valid, const char *Reason) { if (!Valid) throw std::runtime_error(Reason); };
		const auto Limits = GameSessionConfiguration::DefaultLimits();
		const GameNetworkingSocketsTransportConfiguration Config{.SendRate = 16 * 1024 * 1024};
		GameNetworkingSocketsTransport Server(Config);
		TransportStartConfiguration Start{.Role = TransportRole::Server, .Endpoint = {"127.0.0.1", 0}, .AdvertisedLimits = Limits};
		for (Start.Endpoint.Port = 38500; Start.Endpoint.Port < 38550; ++Start.Endpoint.Port)
			if (Server.Start(Start).Succeeded()) break;
		Require(Start.Endpoint.Port < 38550, "poll listener unavailable");
		Start.Role = TransportRole::Client;
		struct Peer {
			GameNetworkingSocketsTransport Client;
			ConnectionId Local, OnServer;
			std::vector<std::vector<std::byte>> Sent;
			std::size_t Delivered = 0, First = 0;
			std::uint64_t FirstNs = 0;
		};
		Peer Peers[]{{.Client = GameNetworkingSocketsTransport(Config)}, {.Client = GameNetworkingSocketsTransport(Config)}};
		std::array<TransportEvent, 128> Output;
		auto Connect = [&](GameNetworkingSocketsTransport &Adapter, ConnectionId &Id) {
			const auto Count = Adapter.PollEvents(Output);
			for (std::size_t I = 0; I < Count; ++I) {
				auto *State = std::get_if<ConnectionStateEvent>(&Output[I]);
				Require(State != nullptr, "unexpected event during connect");
				if (State->Current == ConnectionState::Connected) Id = State->Connection;
			}
		};
		for (auto &Target : Peers) {
			Require(Target.Client.Start(Start).Succeeded(), "poll client failed to start");
			const auto Until = Clock::now() + 5s;
			while (!Target.Local.IsValid() || !Target.OnServer.IsValid()) {
				Require(Clock::now() < Until, "poll connection deadline");
				Connect(Server, Target.OnServer);
				Connect(Target.Client, Target.Local);
				std::this_thread::sleep_for(1ms);
			}
		}
		Require(Peers[0].OnServer != Peers[1].OnServer, "expected two peers");
		std::uint64_t Frequency = 0;
#if defined(_WIN32)
		LARGE_INTEGER Hertz;
		Require(QueryPerformanceFrequency(&Hertz) && Hertz.QuadPart > 0, "missing poll clock");
		Frequency = static_cast<std::uint64_t>(Hertz.QuadPart);
#endif
		auto Run = [&](std::size_t Width, int A, int B) {
			std::size_t Size = 0, Total = 0;
			for (unsigned Side = 0; Side < 2; ++Side) {
				auto &Target = Peers[Side];
				Target.Sent.clear();
				Target.Delivered = Target.First = 0;
				Target.FirstNs = 0;
				for (int I = 1; I <= (Side ? B : A); ++I) {
					auto Payload = EncodeRemoteMessage({.Kind = RemoteMessageKind::Request, .Remote = {11, 1},
						.Request = RemoteRequestId(I), .Deadline = 100ms,
						.Arguments = {RemoteBuffer{std::vector<std::byte>(2027, static_cast<std::byte>(Side + 1))}}});
					Require(Payload && (!Size || Size == Payload->size()), "invalid poll payload");
					Size = Payload->size();
					Target.Sent.push_back(*Payload);
					auto Intent = MakeNetworkMessageIntent(Target.Local, DeliveryMode::ReliableOrdered,
						TrafficClass::ReliableApplication, {}, std::move(*Payload), Limits);
					Require(Intent && Target.Client.Send(*Intent).Succeeded(), "poll burst rejected");
					++Total;
				}
			}
			// Delay this reader only. Sender pending bytes exclude unacknowledged DATA.
			const auto Until = Clock::now() + 5s;
			for (auto &Target : Peers) {
				for (;;) {
					auto Stats = Target.Client.GetStatistics(Target.Local);
					Require(Stats && Stats->QueuedReliableBytes && Clock::now() < Until, "sender drain deadline");
					if (!*Stats->QueuedReliableBytes) break;
					std::this_thread::sleep_for(1ms);
				}
			}
			std::this_thread::sleep_for(32ms);
			GnsPollCapture Trace;
			std::size_t Delivered = 0;
			const auto Begin = PublicationLatencyNow();
			while (Delivered < Total) {
				Require(Trace.Index < Trace.Calls.size(), "bounded poll failed to progress");
				auto &Call = Trace.Calls[Trace.Index];
				const auto Before = Trace.Count;
				using namespace runtime_detail;
				struct ReceiverScope {
					PublicationLatencySink *Previous = ActivePublicationLatency;
					~ReceiverScope() { ActivePublicationLatency = Previous; }
				} Scope;
				ActivePublicationLatency = Observe ? &Trace.Receiver : nullptr;
				SteamNetworkingSocketsLib::GargantuanPollCallsiteScope Sites(Observe && Frequency ? &Trace.Timing : nullptr);
#if defined(GARGANTUAN_GAMEPLAY_WORKLOAD_ALLOCATIONS)
				PollPayloadAllocations = 0;
				PollPayloadSize = Size;
#endif
				const auto Started = PublicationLatencyNow();
				Call.Given = Server.PollEvents(std::span(Output).first(Width));
				const auto Returned = PublicationLatencyNow();
#if defined(_WIN32)
				if (Observe) {
					LARGE_INTEGER End;
					Require(QueryPerformanceCounter(&End) && Call.Acquired &&
						static_cast<std::uint64_t>(End.QuadPart) >= Call.Acquired, "incomplete lock sample");
					Call.Hold = static_cast<std::uint64_t>(End.QuadPart) - Call.Acquired;
				}
#endif
#if defined(GARGANTUAN_GAMEPLAY_WORKLOAD_ALLOCATIONS)
				PollPayloadSize = 0;
				Call.Allocations = PollPayloadAllocations;
#endif
				Call.Wall = Returned - Started;
				Call.Read = Trace.Count - Before;
				Require(!Trace.Invalid && Call.Given <= Width, "invalid poll observations");
				for (std::size_t I = 0; I < Call.Given; ++I) {
					auto *Event = std::get_if<ReceivedMessageEvent>(&Output[I]);
					Require(Event && IsValidTransportEvent(Output[I], Limits), "unexpected poll event");
					auto &Target = Peers[Event->Connection == Peers[0].OnServer ? 0 : 1];
					Require(Target.OnServer == Event->Connection && Target.Delivered < Target.Sent.size() &&
						Target.Sent[Target.Delivered] == Event->Payload && Event->Delivery == DeliveryMode::ReliableOrdered &&
						Event->Traffic == TrafficClass::ReliableApplication, "wrong generation, order or payload after release");
					if (!Target.Delivered) {
						Target.First = Trace.Index + 1;
						Target.FirstNs = Returned - Begin;
					}
					if (Observe) {
						Require(Delivered < Trace.Count && Trace.Arrivals[Delivered].Peer == Event->Connection,
							"native and adapter FIFO diverged");
						auto &Arrival = Trace.Arrivals[Delivered];
						Arrival.Residence = Returned - Arrival.At;
					}
					++Target.Delivered;
					++Delivered;
				}
				++Trace.Index;
				if (Delivered < Total && (Width < Output.size() || !Call.Given)) std::this_thread::sleep_for(1ms);
			}
			Require((!Observe || Trace.Count == Total) && !Server.PollEvents({}) && !Server.PollEvents(Output),
				"unexpected trailing poll events");
			std::cout << "[Network:Poll] width=" << Width << " a=" << A << " b=" << B << " size=" << Size
				<< " hz=" << Frequency << " observed=" << Observe << " calls=" << Trace.Index;
			for (const auto &Target : Peers) std::cout << ' ' << Target.First << ' ' << Target.FirstNs;
			std::cout << '\n';
			for (std::size_t I = 0; I < Trace.Index; ++I) {
				const auto &Call = Trace.Calls[I];
				std::cout << "poll " << Call.Wall << ' ' << Call.Wait << ' ' << Call.Hold << ' ' << Call.Receive
					<< ' ' << Call.Read << ' ' << Call.Given << ' ' << Call.Allocations << '\n';
			}
			for (std::size_t I = 0; I < Trace.Count; ++I) {
				const auto &Item = Trace.Arrivals[I];
				std::cout << "event " << Item.Call << ' ' << Item.Depth << ' ' << Item.ReadyUs << ' ' << Item.Residence << '\n';
			}
		};
		Run(128, 8, 1);
		for (auto Width : {128, 8}) { Run(Width, 192, 1); Run(Width, 1, 192); }
		Run(128, 192, 192);
		for (auto &Target : Peers)
			Require(Target.Client.Stop({DisconnectReason::LocalShutdown, "Poll complete"}).Succeeded(), "client stop");
		Require(Server.Stop({DisconnectReason::LocalShutdown, "Poll complete"}).Succeeded(), "poll server stop");
	}
}
