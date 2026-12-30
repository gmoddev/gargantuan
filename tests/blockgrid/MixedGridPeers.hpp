// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "PixelGridFixture.hpp"
#include "../../src/network/BlockGridPeer.hpp"
#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/network/ReplicaApplier.hpp"
#include "gargantuan/network/ReplicationCoordinator.hpp"
#include "gargantuan/render/Renderer.hpp"
#include <vector>

namespace gargantuan::gridtest {
	// The regular structural baseline establishes both shells. A separate
	// installation and reliable message sequence belongs to each recipient.
	class GridRecipient {
		using Peer = network::BlockGridPeer;
		using Grid = std::shared_ptr<BlockGrid>;
		network::ReplicaApplier Replica;
		HeadlessRenderer View{Vector2(64, 64)};
		std::unique_ptr<Engine> Runtime;
		Peer Out, In;
		std::vector<Grid> Sources, Shells;
		std::shared_ptr<DataModel> Client;

	  public:
		std::size_t Bytes{}, Fragments{}, Installs{}, Cancellations{}, Retaining{};
		std::uint64_t Tick{};
		bool HoldConfirmation{};
		bool HoldFragment{};
		std::size_t Refusals{};
		std::size_t BudgetReads{};
		std::optional<std::size_t> Forecast;

		GridRecipient(network::ReplicationCoordinator &Coordinator, network::ConnectionId Id,
					  std::uint64_t Epoch, const std::vector<Grid> &Owners)
			: Out(true, Epoch, {}), In(false, Epoch, {}), Sources(Owners) {
			const auto Initial = Coordinator.AddPeer(Id, network::ReplicationEpoch(Epoch));
			Check(Initial.Succeeded() && Replica.ApplyFrame(*Initial.Frame).Succeeded(), "missing mixed baseline");
			Client = std::dynamic_pointer_cast<DataModel>(Replica.GetReplicaRoot());
			Check(Client != nullptr, "missing replica world");
			Runtime = std::make_unique<Engine>(Client, &View, nullptr,
				EngineProviderConfiguration{.Mode = RuntimeMode::Offline, .AdmitSpatialContent = true});
			for (const auto &Source : Sources) {
				auto Shell = std::dynamic_pointer_cast<BlockGrid>(Replica.Resolve(Source->GetObjectId()));
				Check(Shell && Shell->IsReplicaMaterialization() && !Shell->HasReplicaField(), "premature mixed install");
				Shells.push_back(std::move(Shell));
				In.Track(Source->GetObjectId());
			}
		}

		void Step(std::size_t Budget = network::MaximumGridStreamFragment, network::GridProjectionBatch *Batch = nullptr,
				  const network::GridInterest &Interest = {}) {
			++Tick;
			const auto Lookup = [&](ObjectId Id, bool FromServer) -> Grid {
				for (std::size_t I = 0; I < Sources.size(); ++I)
					if (Sources[I]->GetObjectId() == Id) return FromServer ? Sources[I] : Shells[I];
				return {};
			};
			const Peer::Resolve Source = [&](ObjectId Id) { return Lookup(Id, true); };
			const Peer::Resolve Target = [&](ObjectId Id) { return Lookup(Id, false); };
			const auto Pass = [&](Peer &Receiver, const Peer::Resolve &Find, const network::GridStreamMessage &Message) {
				if (HoldConfirmation && Message.Kind == network::GridStreamKind::Installed) return false;
				if (HoldFragment && Message.Kind == network::GridStreamKind::Fragment) {
					++Refusals;
					return false;
				}
				const auto Packet = network::EncodeGridStream(Message);
				const auto Parsed = network::DecodeGridStream(Packet);
				Check(Parsed.has_value(), "mixed grid stream decode");
				Bytes += Packet.size();
				Fragments += Parsed->Kind == network::GridStreamKind::Fragment;
				Installs += Parsed->Kind == network::GridStreamKind::Installed;
				Cancellations += Parsed->Kind == network::GridStreamKind::Forget;
				Retaining += Parsed->Kind == network::GridStreamKind::Offer && Parsed->RetainsController;
				Receiver.Receive(*Parsed, Find, Tick);
				return true;
			};
			In.Pump(Target, [&](const auto &M) { return Pass(Out, Source, M); }, Tick);
			Out.Pump(Source, [&](const auto &M) { return Pass(In, Target, M); }, Tick, Interest, Batch, Budget, [&] {
				++BudgetReads;
				return Forecast.value_or(Budget);
			});
		}

		bool AdmitsEmpty(std::size_t I, const SpatialDestinationBounds &Bounds) const {
			return Out.GetBinding(Sources.at(I)->GetObjectId(), *Sources[I], true, Bounds).has_value();
		}

		bool Current(std::size_t I) const {
			return Out.IsInstalled(Sources.at(I)->GetObjectId(), *Sources[I]) && Shells[I]->HasReplicaField();
		}

		void Verify() const {
			const auto Profile = blockgrid::DataProfile::RelevantPeers;
			for (std::size_t I = 0; I < Sources.size(); ++I) {
				Check(Current(I), "stale installation");
				Check(blockgrid::Encode(Sources[I]->GetField(), Profile) == blockgrid::Encode(Shells[I]->GetField(), Profile),
					  "mixed public bytes diverged");
			}
		}

		void Drain() {
			for (int I = 0; I < 160; ++I) {
				std::size_t Next = 0;
				while (Next < Sources.size() && Current(Next)) ++Next;
				if (Next == Sources.size()) break;
				Step();
			}
			Verify();
		}

		void Inspect(std::string_view Code) const { Run(Client, Code, "=MixedReplica", RuntimeMode::NetworkClient); }

		void Retire() {
			In.Retire();
			Out.Retire();
			for (const auto &Shell : Shells) Check(!Shell->HasReplicaField(), "retained retired field");
		}
	};
}
