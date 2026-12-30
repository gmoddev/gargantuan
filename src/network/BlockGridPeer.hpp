// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/blockgrid/AssetAudience.hpp"
#include "gargantuan/network/BlockGridStream.hpp"
#include "gargantuan/network/SpatialTransfer.hpp"

#include <functional>
#include <map>
#include <utility>

namespace gargantuan {
	class BlockGrid;
}
namespace gargantuan::network {
	struct NetworkStatistics;
	[[nodiscard]] std::size_t GridFragmentBudget(const NetworkStatistics &Native, std::size_t ScheduledBytes,
		std::uint64_t TicksSinceProgress, std::uint64_t IntervalMicroseconds);

	struct GridInterest {
		std::array<glm::vec3,4> Centers{};
		std::size_t Count{};
		std::optional<SpatialDestinationBounds> Destination;
		std::optional<SpatialDestinationBounds> ControlledMotion;
	};
	[[nodiscard]] blockgrid::ReplicaCoverage SelectGridCoverage(const blockgrid::Field& Field,const CFrame& Pose,
		float CellSize,const GridInterest& Interest);
	[[nodiscard]] std::optional<blockgrid::Region> GridLocalBounds(const CFrame& Pose,float CellSize,const SpatialDestinationBounds& Bounds);
	// Borrowed for one server grid pass. Never carries a grant, transfer,
	// installation, placement or collision receipt between connections.
	struct GridProjectionBatch {
		static constexpr std::size_t MaximumBufferBytes = 64 * 1024;
		ObjectId Source;
		std::uint64_t Revision{}, Membership{}, Configuration{};
		GridReplicaContent View;
	};
	[[nodiscard]] std::optional<GridReplicaContent> PrepareGridReplica(const BlockGrid &Grid,
		const blockgrid::ReplicaCoverage &Coverage, const blockgrid::SharedAssetPins *Audience, GridProjectionBatch *Batch);

	// One live transfer per peer, at most eight reusable public baselines.
	class BlockGridPeer {
	  public:
		static constexpr std::size_t MaximumGrids = 8;
		using Resolve = std::function<std::shared_ptr<BlockGrid>(ObjectId)>;
		using Send = std::function<bool(const GridStreamMessage &)>;
		BlockGridPeer(bool Server, std::uint64_t Epoch, ObjectId Domain,
			std::shared_ptr<const blockgrid::SharedAssetPins> SharedAssets = {}, std::uint64_t GrantGeneration = 0);
		struct MotionDependency {
			ObjectId Grid;
			std::uint64_t Serial{};
			bool operator==(const MotionDependency &) const = default;
		};
		// Only the authoritative challenge may project a fully queued replacement.
		// Admission, client verification and transfers always require GetBinding.
		[[nodiscard]] std::optional<SpatialAppliedBinding> GetMotionSource(const BlockGrid &Grid,bool Empty,
			const SpatialDestinationBounds &Bounds,MotionDependency &Pending) const;
		[[nodiscard]] bool HasInstalled(const MotionDependency &Pending,const SpatialDestinationBounds &Bounds) const;
		bool ConsumeMotionProgress() { return std::exchange(MotionProgress,false); }
		void Track(ObjectId Grid);
		void Forget(ObjectId Grid);
		void Retire();
		void Prune(const Resolve &Find);
		void Receive(const GridStreamMessage &Message, const Resolve &Find, std::uint64_t Tick);
		void Pump(const Resolve &Find, const Send &Queue, std::uint64_t Tick,const GridInterest& Interest={},
			GridProjectionBatch *Batch=nullptr, std::size_t FragmentBudget=MaximumGridStreamFragment,
			const std::function<std::size_t()> &FirstFragmentBudget={});
		[[nodiscard]] std::optional<std::uint64_t> PendingFragmentTicks(std::uint64_t Tick) const;
		[[nodiscard]] bool IsInstalled(ObjectId Source, const BlockGrid &Grid) const;
		[[nodiscard]] std::optional<SpatialAppliedBinding> GetBinding(ObjectId Source, const BlockGrid &Grid, bool Empty) const;
		[[nodiscard]] std::optional<SpatialAppliedBinding> GetBinding(ObjectId Source,const BlockGrid& Grid,bool Empty,
			const SpatialDestinationBounds& Bounds) const;

	  private:
		struct Entry {
			std::uint64_t Subscription{}, Revision{}, Configuration{}, MotionRevision{}, LastSerial{}, MotionTick{};
			AssetContentId Placement;
			std::weak_ptr<BlockGrid> Replica;
			std::weak_ptr<BlockGrid> Owner;
			bool Requested{};
			std::uint64_t SourceRevision{};
			std::uint64_t LocalMembership{},WireMembership{};
			bool Unavailable{};
			std::shared_ptr<const blockgrid::ReplicaCoverage> DeniedCoverage;
			GridTransferFence Fence;
			GridReplicaContent Known;
			mutable std::optional<blockgrid::Region> ReceiptRectangle;
			mutable std::uint64_t ReceiptSerial{},ReceiptFieldRevision{},ReceiptMotionRevision{},ReceiptFenceGeneration{};
			mutable AssetContentId ReceiptDigest;
		};
		struct Transfer {
			GridStreamMessage Offer;
			GridReplicaContent Content;
			std::optional<blockgrid::Field> PendingField;
			std::optional<std::uint64_t> InstalledFieldRevision;
			std::size_t Cursor{};
			std::uint64_t ProgressTick{};
			std::uint64_t SourceRevision{};
			std::optional<AssetContentId> ControllerDigest;
			bool Offered{}, Installed{}, Publishing{};
		};
		bool Server;
		bool Retired{}, MotionProgress{};
		std::uint64_t Epoch{}, NextToken{1};
		ObjectId Domain, LastServed;
		std::uint64_t GrantGeneration{};
		std::shared_ptr<const blockgrid::SharedAssetPins> SharedAssets;
		std::map<ObjectId, Entry> Grids;
		std::shared_ptr<Transfer> Active;
		GridStreamReceiver Receiver;
		[[nodiscard]] bool FencesInstalled(ObjectId Source,const SpatialDestinationBounds* Bounds=nullptr) const;
		[[nodiscard]] GridTransferFence CurrentFence(ObjectId Id,const BlockGrid& Grid,const Resolve& Find) const;
		[[nodiscard]] std::optional<SpatialAppliedBinding> Binding(ObjectId Source,const BlockGrid& Grid,bool Empty,
			const SpatialDestinationBounds* Bounds) const;
		[[nodiscard]] std::optional<SpatialAppliedBinding> GetFootprint(ObjectId Source,const BlockGrid &Grid,bool Empty,
			const SpatialDestinationBounds &Bounds,const Entry &Installed,std::uint64_t Serial) const;
		[[nodiscard]] bool HasCurrentController(const Entry &Installed,const blockgrid::Field &Field) const;
		[[nodiscard]] std::uint64_t Token();
		void ReceiveServer(const GridStreamMessage &Message, const Resolve &Find);
		void ReceiveClient(const GridStreamMessage &Message, const Resolve &Find, std::uint64_t Tick);
	};
}
