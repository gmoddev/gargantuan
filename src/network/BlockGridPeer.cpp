// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "BlockGridPeer.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/network/ReliableServiceProfile.hpp"
#include "gargantuan/network/Statistics.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <stdexcept>

namespace gargantuan::network {
	namespace {
		// Explicit origins exclude the controller rectangle. The manifest
		// stores one range per occupied page after its coverage and schema.
		bool OnlyFocusPages(const GridReplicaContent &View) {
			return std::ranges::all_of(*View.Records, [&](const auto &Page) {
				return std::ranges::binary_search(View.Coverage->Origins, Page.Origin, blockgrid::CellOrder{});
			});
		}

		AssetContentId ReceiptContent(const AssetContentId& Cells,std::uint64_t Motion,std::uint64_t Fence) {
			std::array<std::uint8_t,32+16> Bytes{};
			std::ranges::copy(Cells.Bytes,Bytes.begin());
			for (unsigned I=0;I<8;++I) {
				Bytes[32+I]=static_cast<std::uint8_t>(Motion>>(I*8));
				Bytes[40+I]=static_cast<std::uint8_t>(Fence>>(I*8));
			}
			return AssetContentId::Hash(Bytes);
		}
		AssetContentId PlacementDigest(const BlockGrid &Grid, const CFrame &Pose) {
			std::array<std::uint8_t, 13 * sizeof(float) + 2> Bytes{};
			std::size_t Cursor{};
			auto Put = [&](float Value) {
				const auto Bits = std::bit_cast<std::uint32_t>(Value == 0.f ? 0.f : Value);
				for (unsigned Shift = 0; Shift < 32; Shift += 8)
					Bytes[Cursor++] = static_cast<std::uint8_t>(Bits >> Shift);
			};
			for (int Axis = 0; Axis < 3; ++Axis)
				Put(Pose.Position[Axis]);
			for (int Column = 0; Column < 3; ++Column)
				for (int Row = 0; Row < 3; ++Row)
					Put(Pose.Rotation[Column][Row]);
			Put(Grid.GetCellSize());
			Bytes[Cursor++] = Grid.GetCanCollide();
			Bytes[Cursor] = Grid.GetCanQuery();
			return AssetContentId::Hash(Bytes);
		}
	}
	BlockGridPeer::BlockGridPeer(bool IsServer, std::uint64_t SessionEpoch, ObjectId GrantedDomain,
		std::shared_ptr<const blockgrid::SharedAssetPins> Pins, std::uint64_t Generation)
		: Server(IsServer), Epoch(SessionEpoch), Domain(GrantedDomain), GrantGeneration(Generation), SharedAssets(std::move(Pins)) {}
	std::uint64_t BlockGridPeer::Token() {
		if (!NextToken) throw std::overflow_error("[BlockGrid:Network] Transfer tokens exhausted");
		return NextToken++;
	}
	void BlockGridPeer::Track(ObjectId Grid) {
		if (Retired || Server || Grids.contains(Grid)) return;
		if (Grids.size() >= MaximumGrids) throw std::length_error("[BlockGrid:Network] Grid shell budget exhausted");
		Grids.emplace(Grid, Entry{.Subscription = Token()});
	}
	void BlockGridPeer::Forget(ObjectId Grid) {
		if (Active && Active->Offer.Scope.Grid == Grid) {
			Active.reset();
			Receiver.Cancel();
		}
		if (const auto It = Grids.find(Grid); It != Grids.end()) {
			const auto Shell = It->second.Replica.lock();
			Grids.erase(It);
			if (Shell && !Shell->IsDestroying() && !Shell->GetDestroyed()) Shell->RetireReplicaContent();
		}
	}
	void BlockGridPeer::Retire() {
		Retired=true;
		while (!Grids.empty())
			Forget(Grids.begin()->first);
	}
	bool BlockGridPeer::IsInstalled(ObjectId Source, const BlockGrid &Grid) const {
		const auto Found = Grids.find(Source);
		return Server && Found!=Grids.end() && Found->second.Owner.lock().get()==&Grid && Grid.EnsureAssetBindings() && FencesInstalled(Source);
	}
	GridTransferFence BlockGridPeer::CurrentFence(ObjectId Id,const BlockGrid& Grid,const Resolve& Find) const {
		const auto Stamp=Grid.GetPublicationTransfer();
		if (!Stamp) return {};
		const auto Other=Stamp->Grids[Stamp->Grids[0]==Id?1:0];
		// A withheld participant never discloses its ID. The known grid may render, but cannot attest the paired landing.
		return {Stamp->WorldRevision,Grids.contains(Other) && Find(Other)?Other:ObjectId{}};
	}
	bool BlockGridPeer::HasCurrentController(const Entry &E,const blockgrid::Field &Field) const {
		const auto Revision=Field.GetPublicRevision();
		if (E.SourceRevision==Revision) return true;
		// An attempt can precede grid service. Compare the exact installed rectangle,
		// including implicit air and public schema, without blessing any camera pages.
		if (!E.ReceiptRectangle || E.ReceiptRectangle!=E.Known.Coverage->Rectangle || E.ReceiptSerial!=E.LastSerial ||
			E.ReceiptMotionRevision!=E.MotionRevision || E.ReceiptFenceGeneration!=E.Fence.Generation) return false;
		if (E.ReceiptFieldRevision!=Revision) {
			const auto Current=CaptureGridReplica(Field,{.Rectangle=E.ReceiptRectangle},{});
			if (!Current) return false;
			const auto Digest=ReceiptContent(Current->Digest,E.MotionRevision,E.Fence.Generation);
			// Cache even a changed source for the next challenge, never as installed evidence.
			if (Digest!=E.ReceiptDigest) E.ReceiptSerial=0;
			E.ReceiptDigest=Digest;
			E.ReceiptFieldRevision=Revision;
		}
		return E.ReceiptSerial!=0;
	}
	bool BlockGridPeer::FencesInstalled(ObjectId Source,const SpatialDestinationBounds* Bounds) const {
		std::array<ObjectId,MaximumGrids> Seen{};
		std::size_t Count{};
		auto Id=Source;
		for (;;) {
			if (std::find(Seen.begin(),Seen.begin()+Count,Id)!=Seen.begin()+Count) return true;
			const auto It=Grids.find(Id);
			if (It==Grids.end() || !It->second.Known.Bytes || It->second.Unavailable || Count==Seen.size()) return false;
			const auto& E=It->second;
			const auto Grid=Server?E.Owner.lock():E.Replica.lock();
			if (!Grid || !E.Known.Coverage || !E.WireMembership || E.LocalMembership!=Grid->GetDomainMembershipRevision()) return false;
			const auto Local=Bounds?GridLocalBounds(Grid->GetCFrame(),Grid->GetCellSize(),*Bounds):std::nullopt;
			if (Bounds && (!Local || !E.Known.Coverage->Contains(*Local))) return false;
			if (Active && Active->Offer.Fence.Other==Id && !Active->Offer.RetainsController) return false;
			if (Active && Active->Offer.Scope.Grid==Id) {
				// An independent camera can refresh its supplemental pages while the
				// installed controller rectangle and all authority stamps still agree.
				const auto& Offer=Active->Offer;
				if (!Local || !Offer.RetainsController || !E.Known.Coverage->Rectangle || Offer.Fence!=E.Fence || Offer.Membership!=E.WireMembership ||
					Offer.Configuration!=E.Configuration || Offer.MotionRevision!=E.MotionRevision ||
					Offer.Placement!=E.Placement || !blockgrid::ReplicaCoverage{.Rectangle=E.Known.Coverage->Rectangle}.Contains(*Local) ||
					(Active->Content.Coverage && (Active->Content.Coverage->Rectangle!=E.Known.Coverage->Rectangle ||
					!Active->Content.Coverage->Contains(*Local)))) return false;
			}
			if (Server) {
				if (E.Configuration!=Grid->GetConfigurationRevision() || E.MotionRevision!=Grid->GetAssemblyRevision()) return false;
				if (E.SourceRevision!=Grid->GetField().GetPublicRevision() &&
					(!Local || !blockgrid::ReplicaCoverage{.Rectangle=E.Known.Coverage->Rectangle}.Contains(*Local) ||
					 !HasCurrentController(E,Grid->GetField()))) return false;
				const auto Stamp=Grid->GetPublicationTransfer();
				if ((Stamp?Stamp->WorldRevision:0)!=E.Fence.Generation) return false;
			} else {
				const auto Projection=Grid->GetAssemblyProjection();
				if (!Grid->HasReplicaField() || !Projection || Projection->Revision!=E.MotionRevision ||
					PlacementDigest(*Grid,Grid->GetCFrame())!=E.Placement) return false;
			}
			for (const auto& [Other,Peer]:Grids)
				if (Peer.Fence.Other==Id && Peer.Fence.Generation>E.Fence.Generation) return false;
			Seen[Count++]=Id;
			if (!E.Fence.Generation) return true;
			if (!E.Fence.Other.IsValid()) return false;
			const auto Other=Grids.find(E.Fence.Other);
			if (Other==Grids.end() || Other->second.Fence.Generation<E.Fence.Generation) return false;
			Id=E.Fence.Other;
		}
	}
	std::optional<SpatialAppliedBinding> BlockGridPeer::GetBinding(ObjectId Source, const BlockGrid &Grid, bool Empty) const {
		return Binding(Source,Grid,Empty,nullptr);
	}
	std::optional<SpatialAppliedBinding> BlockGridPeer::GetBinding(ObjectId Source,const BlockGrid& Grid,bool Empty,
		const SpatialDestinationBounds& Bounds) const {
		return Binding(Source,Grid,Empty,&Bounds);
	}
	std::optional<SpatialAppliedBinding> BlockGridPeer::Binding(ObjectId Source,const BlockGrid& Grid,bool Empty,
		const SpatialDestinationBounds* Bounds) const {
		const auto Found = Grids.find(Source);
		if (Found == Grids.end()) return {};
		const auto &Entry = Found->second;
		if (!Entry.Known.Coverage || (!Bounds && !Entry.Known.Coverage->Whole) ||
			!FencesInstalled(Source,Bounds) || !Grid.EnsureAssetBindings()) return {};
		if (Server) {
			if (Entry.Owner.lock().get()!=&Grid) return {};
		} else {
			const auto Motion = Grid.GetAssemblyProjection();
			if (Entry.Replica.lock().get()!=&Grid || !Grid.HasReplicaField() || !Motion || Motion->Revision!=Entry.MotionRevision ||
				PlacementDigest(Grid,Grid.GetCFrame())!=Entry.Placement) return {};
		}
		if (Bounds && Entry.Known.Coverage->Rectangle) return GetFootprint(Source,Grid,Empty,*Bounds,Entry,Entry.LastSerial);
		return SpatialAppliedBinding{{WireObjectId::FromObjectId(Source),SpatialCollisionProvider::BlockGrid},
			ReceiptContent(Entry.Known.Digest,Entry.MotionRevision,Entry.Fence.Generation),Entry.Revision,Entry.Configuration,true,Empty};
	}
	std::optional<SpatialAppliedBinding> BlockGridPeer::GetFootprint(ObjectId Source,const BlockGrid &Grid,bool Empty,
		const SpatialDestinationBounds &Bounds,const Entry &Installed,std::uint64_t Serial) const {
		const auto Window=SelectGridCoverage(Grid.GetField(),Grid.GetCFrame(),Grid.GetCellSize(),GridInterest{.Destination=Bounds});
		if (!Window.Rectangle || !Installed.Known.Coverage->Contains(*Window.Rectangle)) return {};
		const auto Revision=Grid.GetField().GetPublicRevision();
		if (Installed.ReceiptFieldRevision!=Revision || Installed.ReceiptRectangle!=Window.Rectangle ||
			Installed.ReceiptMotionRevision!=Installed.MotionRevision || Installed.ReceiptFenceGeneration!=Installed.Fence.Generation) {
			const auto Exact=CaptureGridReplica(Grid.GetField(),Window,{});
			if (!Exact) return {};
			Installed.ReceiptRectangle=Window.Rectangle;
			Installed.ReceiptFieldRevision=Revision;
			Installed.ReceiptMotionRevision=Installed.MotionRevision;
			Installed.ReceiptFenceGeneration=Installed.Fence.Generation;
			Installed.ReceiptDigest=ReceiptContent(Exact->Digest,Installed.MotionRevision,Installed.Fence.Generation);
		}
		Installed.ReceiptSerial=Serial;
		// Both peers derive this immutable content identity from precisely the
		// requested footprint. Other views have their own delivery revisions.
		return SpatialAppliedBinding{{WireObjectId::FromObjectId(Source),SpatialCollisionProvider::BlockGrid},
			Installed.ReceiptDigest,Installed.WireMembership,Installed.Configuration,true,Empty};
	}
	std::optional<SpatialAppliedBinding> BlockGridPeer::GetMotionSource(const BlockGrid &Grid,bool Empty,
		const SpatialDestinationBounds &Bounds,MotionDependency &Pending) const {
		const auto Id=Grid.GetObjectId();
		if (!Server) return {};
		if (!Active || Active->Offer.Scope.Grid!=Id || Active->Offer.RetainsController)
			return GetBinding(Id,Grid,Empty,Bounds);
		// Prepare a challenge from the server's own applied collision. Restrict it to
		// the same authorized rectangle and lifetime, with no bilateral dependency.
		const auto &Offer=Active->Offer;
		const auto Found=Grids.find(Id);
		if (!Active->Offered || Active->Cursor!=Offer.Size-Offer.Suffix || Found==Grids.end() ||
			Offer.Fence.Generation || Grid.GetPublicationTransfer() || !Grid.EnsureAssetBindings() ||
			Active->SourceRevision!=Grid.GetField().GetPublicRevision()) return {};
		const auto &E=Found->second;
		if (E.Owner.lock().get()!=&Grid || E.Unavailable || E.Fence.Generation || !E.Known.Coverage ||
			!E.Known.Coverage->Rectangle || E.Known.Coverage->Rectangle!=Active->Content.Coverage->Rectangle ||
			Offer.Membership!=E.WireMembership || E.LocalMembership!=Offer.Membership ||
			Offer.Membership!=Grid.GetDomainMembershipRevision() ||
			Offer.Configuration!=E.Configuration || E.Configuration!=Grid.GetConfigurationRevision() ||
			Offer.MotionRevision!=E.MotionRevision || E.MotionRevision!=Grid.GetAssemblyRevision() ||
			Offer.Placement!=E.Placement) return {};
		for (const auto &[Other,Peer]:Grids) if (Peer.Fence.Other==Id) return {};
		Pending={Id,Offer.Serial};
		return GetFootprint(Id,Grid,Empty,Bounds,E,Offer.Serial);
	}
	bool BlockGridPeer::HasInstalled(const MotionDependency &Pending,const SpatialDestinationBounds &Bounds) const {
		const auto It=Grids.find(Pending.Grid);
		return Server && It!=Grids.end() && It->second.LastSerial==Pending.Serial && FencesInstalled(Pending.Grid,&Bounds);
	}
	void BlockGridPeer::Receive(const GridStreamMessage &Message, const Resolve &Find, std::uint64_t Tick) {
		if (Retired) return;
		if (Message.Scope.Epoch != Epoch || Message.Scope.Domain != Domain || Message.Scope.GrantGeneration != GrantGeneration)
			throw std::invalid_argument("[BlockGrid:Network] Transfer outside the session grant");
		if (Server)
			ReceiveServer(Message, Find);
		else
			ReceiveClient(Message, Find, Tick);
	}
	void BlockGridPeer::ReceiveServer(const GridStreamMessage &M, const Resolve &Find) {
		if (M.Kind != GridStreamKind::Request && M.Kind != GridStreamKind::Installed)
			throw std::invalid_argument("[BlockGrid:Network] Message has no server-side consumer");
		const auto Id = M.Scope.Grid;
		if (!Find(Id)) {
			Forget(Id);
			return;
		} // A reliable reply can cross a later structural departure.
		auto Found = Grids.find(Id);
		if (M.Kind == GridStreamKind::Request) {
			if (M.Base.IsValid() || M.Serial != M.Subscription)
				throw std::invalid_argument("[BlockGrid:Network] Invalid fresh subscription");
			if (Found != Grids.end()) {
				if (M.Subscription <= Found->second.Subscription) return;
				Forget(Id);
			}
			if (Grids.size() >= MaximumGrids)
				throw std::length_error("[BlockGrid:Network] Grid request budget exhausted");
			Grids.emplace(Id, Entry{.Subscription = M.Subscription, .Requested = true});
			return;
		}
		if (Found == Grids.end() || Found->second.Subscription != M.Subscription) return;
		if (M.Serial <= Found->second.LastSerial) return;
		if (!Active || !Active->Offered || Active->Offer.Scope != M.Scope || Active->Offer.Serial != M.Serial ||
			Active->Offer.Revision != M.Revision || Active->Offer.Target != M.Target ||
			Active->Offer.Configuration != M.Configuration || Active->Offer.Placement != M.Placement ||
			Active->Offer.MotionRevision != M.MotionRevision || Active->Offer.Membership!=M.Membership ||
			Active->Offer.RetainsController!=M.RetainsController || Active->Offer.Fence!=M.Fence ||
			Active->Cursor != Active->Offer.Size - Active->Offer.Suffix)
			throw std::invalid_argument("[BlockGrid:Network] Invalid installation acknowledgment");
		Found->second.Known = std::move(Active->Content);
		Found->second.Revision = M.Revision;
		Found->second.Configuration = M.Configuration;
		Found->second.MotionRevision = M.MotionRevision;
		Found->second.LocalMembership=Found->second.WireMembership=M.Membership;
		Found->second.Placement = M.Placement;
		// A confirmed rectangle-only transfer is already the exact projection
		// GetFootprint would capture. Seed its comparison cache even when no
		// movement challenge has run before a supplemental edit. Never use a
		// camera-inclusive digest as evidence about the controller rectangle.
		const auto& Coverage=Found->second.Known.Coverage;
		if (Coverage && Coverage->Rectangle && !Coverage->Whole && (Coverage->Origins.empty() || Active->ControllerDigest)) {
			auto& Installed=Found->second;
			Installed.ReceiptRectangle=Coverage->Rectangle;
			Installed.ReceiptSerial=M.Serial;
			Installed.ReceiptFieldRevision=Active->SourceRevision;
			Installed.ReceiptMotionRevision=M.MotionRevision;
			Installed.ReceiptFenceGeneration=M.Fence.Generation;
			Installed.ReceiptDigest=ReceiptContent(Active->ControllerDigest.value_or(Installed.Known.Digest),
				M.MotionRevision,M.Fence.Generation);
		} else if (M.RetainsController && Found->second.ReceiptSerial==Found->second.LastSerial)
			Found->second.ReceiptSerial=M.Serial;
		Found->second.LastSerial = M.Serial;
		Found->second.Fence=M.Fence;
		Found->second.SourceRevision=Active->SourceRevision;
		MotionProgress=true;
		Active.reset();
	}
	void BlockGridPeer::ReceiveClient(const GridStreamMessage &M, const Resolve &Find, std::uint64_t Tick) {
		if (M.Kind != GridStreamKind::Offer && M.Kind != GridStreamKind::Fragment && M.Kind != GridStreamKind::Forget &&
			M.Kind != GridStreamKind::Unavailable)
			throw std::invalid_argument("[BlockGrid:Network] Message has no client-side consumer");
		auto Found = Grids.find(M.Scope.Grid);
		if (Found == Grids.end() || Found->second.Subscription != M.Subscription) return;
		auto Grid = Find(M.Scope.Grid);
		if (!Grid) {
			Forget(M.Scope.Grid);
			return;
		}
		auto &Entry = Found->second;
		if (Entry.LocalMembership && Entry.LocalMembership!=Grid->GetDomainMembershipRevision()) {
			Forget(M.Scope.Grid);
			if (Find(M.Scope.Grid)==Grid) Track(M.Scope.Grid);
			return;
		}
		Entry.Replica = Grid;
		if (M.Kind == GridStreamKind::Forget) {
			if (M.Serial < Entry.LastSerial) return;
			if (Active && (Active->Offer.Scope != M.Scope || Active->Offer.Serial != M.Serial))
				throw std::invalid_argument("[BlockGrid:Network] Cancellation does not identify the live offer");
			if (!Active && M.Serial != Entry.LastSerial)
				throw std::invalid_argument("[BlockGrid:Network] Unknown cancellation");
			Active.reset();
			Receiver.Cancel();
			Entry.Known = {};
			Entry.Revision = Entry.Configuration = Entry.MotionRevision = 0;
			Entry.LastSerial = M.Serial;
			Grid->RetireReplicaContent();
			return;
		}
		if (!Entry.Requested || M.Serial <= Entry.LastSerial)
			throw std::invalid_argument("[BlockGrid:Network] Unrequested transfer");
		if (M.Kind == GridStreamKind::Unavailable) {
			if (Active) throw std::invalid_argument("[BlockGrid:Network] Availability changed during an active offer");
			Entry.Known = {};
			Entry.Revision = Entry.Configuration = Entry.MotionRevision = 0;
			Entry.LastSerial = M.Serial;
			Grid->RetireReplicaContent();
			return;
		}
		if (M.Kind == GridStreamKind::Offer) {
			if (M.RetainsController && (!Entry.Known.Coverage || !Entry.Known.Coverage->Rectangle ||
				M.Base!=Entry.Known.Digest || M.Membership!=Entry.WireMembership || M.Configuration!=Entry.Configuration ||
				M.MotionRevision!=Entry.MotionRevision || M.Placement!=Entry.Placement || M.Fence!=Entry.Fence))
				throw std::invalid_argument("[BlockGrid:Network] Unverified controller baseline");
			if (Active || M.Revision < Entry.Revision || M.Configuration < Entry.Configuration || M.Membership<Entry.WireMembership ||
				M.MotionRevision < Entry.MotionRevision ||
				(M.Revision == Entry.Revision && M.Configuration == Entry.Configuration &&
				 M.MotionRevision == Entry.MotionRevision && M.Fence==Entry.Fence))
				throw std::invalid_argument("[BlockGrid:Network] Unexpected revision");
			Active=std::make_shared<Transfer>(Transfer{.Offer=M,.ProgressTick=Tick});
			Entry.LocalMembership=Grid->GetDomainMembershipRevision();
			if (Grid->HasReplicaField() && Entry.Known.Bytes && Entry.Known.Digest == M.Target && M.Base == M.Target &&
				M.Prefix == M.Size && M.Size == Entry.Known.Bytes->size()) {
				Active->Content = Entry.Known;
				return;
			}
			Receiver.Begin(M, M.Scope, &Entry.Known);
		} else {
			if (!Active || Active->Installed) throw std::invalid_argument("[BlockGrid:Network] Unsolicited fragment");
			Receiver.Append(M);
			Active->ProgressTick = Tick;
		}
		if (Receiver.Complete()) {
			auto Result = Receiver.Finish();
			if (Active->Offer.RetainsController && Result.Content.Coverage->Rectangle!=Entry.Known.Coverage->Rectangle)
				throw std::invalid_argument("[BlockGrid:Network] Retained controller rectangle changed");
			Active->PendingField.emplace(std::move(Result.Field));
			Active->Content = std::move(Result.Content);
		}
	}
	void BlockGridPeer::Prune(const Resolve &Find) {
		// Forget publishes replica retirement. Its callbacks may remove further subscriptions.
		std::array<ObjectId,MaximumGrids> Original{};
		std::size_t Count{};
		for (const auto &[Id,Entry] : Grids) Original[Count++]=Id;
		for (std::size_t I=0;I<Count;++I) {
			const auto Id=Original[I];
			const auto Current=Grids.find(Id);
			if (Current==Grids.end()) continue;
			const auto Grid=Find(Id);
			if (!Grid) Forget(Id);
			else if (!Server && Current->second.LocalMembership && Current->second.LocalMembership!=Grid->GetDomainMembershipRevision()) {
				Forget(Id);
				if (Find(Id)==Grid) Track(Id);
			}
		}
	}
	std::optional<GridReplicaContent> PrepareGridReplica(const BlockGrid &Grid,
		const blockgrid::ReplicaCoverage &Coverage, const blockgrid::SharedAssetPins *Audience, GridProjectionBatch *Batch) {
		const auto &Field = Grid.GetField();
		const auto Capture = [&] {
			return CaptureGridReplica(Field, Coverage, [&](const blockgrid::Field &Schema) {
				return blockgrid::AdmitsAssetPins(Schema, Audience);
			});
		};
		// Asset admission depends on the recipient's selected schema and pins.
		// A field without asset bindings cannot select an asset-bearing schema.
		if (!Batch || Field.HasAssetBindings()) return Capture();
		const auto Id = Grid.GetObjectId();
		const auto Membership = Grid.GetDomainMembershipRevision();
		if (!Id.IsValid() || !Membership) return Capture();
		const auto Revision = Field.GetPublicRevision();
		const auto Configuration = Grid.GetConfigurationRevision();
		if (Batch->Source == Id && Batch->Revision == Revision && Batch->Membership == Membership &&
			Batch->Configuration == Configuration && Batch->View.Coverage && *Batch->View.Coverage == Coverage)
			return Batch->View;

		auto Result = Capture();
		Batch->View = {};
		if (Result) {
			const auto Bytes = Result->Bytes->capacity() + Result->Records->capacity() * sizeof(blockgrid::ReplicaPageRange)
				+ Result->Coverage->Origins.capacity() * sizeof(blockgrid::Cell);
			if (Bytes <= GridProjectionBatch::MaximumBufferBytes)
				*Batch = {Id, Revision, Membership, Configuration, *Result};
		}
		return Result;
	}

	std::optional<std::uint64_t> BlockGridPeer::PendingFragmentTicks(std::uint64_t Tick) const {
		if (!Server || !Active || !Active->Offered || Active->Cursor == Active->Offer.Size - Active->Offer.Suffix)
			return std::nullopt;
		return Tick - Active->ProgressTick;
	}

	std::size_t GridFragmentBudget(const NetworkStatistics &Native, std::size_t ScheduledBytes,
		std::uint64_t TicksSinceProgress, std::uint64_t IntervalMicroseconds) {
		if (!Native.EstimatedSendRateBytesPerSecond || !Native.QueuedReliableBytes) return MaximumGridStreamFragment;

		// Offer one observed service interval of link capacity. During rapid
		// catch-up, tiny slices can outlive the grant and be canceled unpublished.
		// Preserve the original fragment size below one eighth of a full fragment.
		const auto Rate = *Native.EstimatedSendRateBytesPerSecond;
		const auto Elapsed = std::min<std::uint64_t>(IntervalMicroseconds, 1'000'000);
		const auto Slice = static_cast<std::size_t>(Rate * Elapsed / 1'000'000);
		if (Slice < MaximumGridStreamFragment / 8) return MaximumGridStreamFragment;

		// Account for previous reliable work and reserve codec and service headers.
		constexpr std::size_t Headers = 128 + ReliableServiceEnvelopeBytes;
		constexpr std::size_t MinimumLiteral = 512;
		std::size_t Available = Rate / 15;
		Available -= std::min(Available, *Native.QueuedReliableBytes);
		Available -= std::min(Available, ScheduledBytes);
		Available -= std::min(Available, Headers);

		// Avoid tiny frames. Under sustained competing traffic give a stalled
		// transfer a small opportunity every eight ticks, still subject to all hard caps.
		if (Available < MinimumLiteral) return TicksSinceProgress >= 8 ? MinimumLiteral : 0;
		return std::min({Slice, Available, MaximumGridStreamFragment});
	}

	void BlockGridPeer::Pump(const Resolve &Find, const Send &Queue, std::uint64_t Tick,const GridInterest& Interest,
		GridProjectionBatch *Batch, std::size_t FragmentBudget,const std::function<std::size_t()> &FirstFragmentBudget) {
		Prune(Find);
		if (Active && Tick - Active->ProgressTick > 600)
			throw std::runtime_error("[BlockGrid:Network] Grid transfer timed out");
		if (!Server) {
			if (Active && Active->Content.Bytes) {
				const auto Held=Active;
				if (Held->Publishing) return;
				const auto &Offer=Held->Offer;
				const auto Id=Offer.Scope.Grid;
				const auto Grid=Find(Id);
				if (!Grid || !Offer.Assembly || PlacementDigest(*Grid,Offer.Assembly->Pose)!=Offer.Placement) return;
				const auto Membership=Grid->GetDomainMembershipRevision();
				const auto Current=[&] {
					return Active==Held && !Retired && !Grid->GetDestroyed() && !Grid->IsDestroying() &&
						Grid->GetDomainMembershipRevision()==Membership && Find(Id)==Grid;
				};
				// Publish field and pose together. A callback can close the session, retire the
				// subscription or poll again before native collision is acknowledged.
				struct Publication {
					bool &Flag;
					explicit Publication(bool &Value) : Flag(Value) { Flag=true; }
					~Publication() { Flag=false; }
				} Guard(Held->Publishing);
				ScopedSignalDeferral Signals;
				if (Held->PendingField) {
					Grid->InstallReplicaField(std::move(*Held->PendingField),Held->Content.Coverage);
					Held->PendingField.reset();
				}
				(void)Grid->ApplyReplicaAssemblyProjection(*Offer.Assembly);
				if (!Held->InstalledFieldRevision) Held->InstalledFieldRevision=Grid->GetField().GetRevision();
				const auto Configuration=Grid->GetConfigurationRevision();
				Signals.Commit();
				if (!Current()) return;
				if (!Grid->HasReplicaField() || Grid->GetField().GetRevision()!=*Held->InstalledFieldRevision) {
					Forget(Id);
					if (Find(Id)==Grid) Track(Id);
					return;
				}
				if (Grid->GetConfigurationRevision()!=Configuration || PlacementDigest(*Grid,Grid->GetCFrame())!=Offer.Placement) return;
				const auto InstalledMotion=Grid->GetAssemblyProjection();
				const auto World=WorldRoot::GetEffectiveWorld(*Grid);
				if (!InstalledMotion || InstalledMotion->Revision!=Offer.MotionRevision || !World ||
					!Grid->EnsureAssetBindings() || !World->VerifyReplicaGridInstallation(*Grid) || !Current()) return;
				Held->Installed=true;
				auto Ack=Offer;
				Ack.Kind=GridStreamKind::Installed;
				if (!Queue(Ack) || !Current()) return;
				auto &Entry=Grids.at(Id);
				Entry.Known=std::move(Held->Content);
				Entry.Revision=Offer.Revision;
				Entry.Configuration=Offer.Configuration;
				Entry.MotionRevision=Offer.MotionRevision;
				Entry.WireMembership=Offer.Membership;
				Entry.Placement=Offer.Placement;
				Entry.Fence=Offer.Fence;
				Entry.LastSerial=Offer.Serial;
				Active.reset();
			}
			for (auto &[Id, Entry] : Grids) {
				if (Entry.Requested) continue;
				GridStreamMessage Request{
					.Kind = GridStreamKind::Request,
					.Scope = {Epoch, Id, Domain, GrantGeneration},
					.Subscription = Entry.Subscription,
					.Serial = Entry.Subscription
				};
				if (Queue(Request)) Entry.Requested = true;
				break;
			}
			return;
		}
		if (!Active && !Grids.empty()) {
			auto It = Grids.upper_bound(LastServed);
			for (std::size_t I = 0; I < Grids.size(); ++I) {
				if (It == Grids.end()) It = Grids.begin();
				auto &[Id, Entry] = *It++;
				auto Grid = Find(Id);
				if (!Grid) continue;
				Entry.Owner=Grid;
				const auto &Field = Grid->GetField();
				const auto Revision = Field.GetPublicRevision();
				auto Coverage=SelectGridCoverage(Field,Grid->GetCFrame(),Grid->GetCellSize(),Interest);
				const auto Fence=CurrentFence(Id,*Grid,Find);
				const auto Membership=Grid->GetDomainMembershipRevision();
				const bool SameLifetime=Membership==Entry.WireMembership;
				std::vector<blockgrid::Cell> MatchingFocus;
				if (Interest.ControlledMotion && Coverage.Rectangle &&
					(!Entry.Known.Coverage || Entry.Known.Coverage->Rectangle!=Coverage.Rectangle)) {
					// Always prepare the footprint first. Limit speculative capture
					// of edited pages to small sources with the same authorized focus.
					if (!Interest.Destination && !Fence.Generation && Entry.Fence==Fence && SameLifetime &&
						(Entry.SourceRevision==Revision || Field.GetSnapshotBytes()<=GridProjectionBatch::MaximumBufferBytes) &&
						Grid->GetConfigurationRevision()==Entry.Configuration &&
						Grid->GetAssemblyRevision()==Entry.MotionRevision && !Field.HasAssetBindings() &&
						Entry.Known.Coverage && Entry.Known.Coverage->Rectangle &&
						Entry.Known.Coverage->Origins==Coverage.Origins && Entry.Known.Bytes &&
						Entry.Known.Bytes->size()<=MaximumGridStreamFragment)
						MatchingFocus=std::move(Coverage.Origins);
					Coverage.Origins.clear();
				}
				const bool SameSelection=Entry.Known.Coverage && *Entry.Known.Coverage==Coverage;
				const bool SameContent=SameSelection && Entry.SourceRevision==Revision;
				const bool Ready=Grid->EnsureAssetBindings();
				if (Entry.Unavailable && Entry.SourceRevision==Revision && Entry.DeniedCoverage && *Entry.DeniedCoverage==Coverage) continue;
				const auto MotionRevision=Grid->GetAssemblyRevision();
				if (Ready && SameLifetime && SameContent && Grid->GetConfigurationRevision()==Entry.Configuration && Fence==Entry.Fence &&
					(MotionRevision==Entry.MotionRevision || Tick-Entry.MotionTick<3)) continue;
				std::optional<GridReplicaContent> Next;
				if (Ready) {
					if (SameContent) Next=Entry.Known;
					else Next=PrepareGridReplica(*Grid,Coverage,SharedAssets.get(),Batch);
				}
				if (!Next) {
					if (Entry.Unavailable) {
						Entry.SourceRevision=Revision;
						Entry.DeniedCoverage=Ready?std::make_shared<const blockgrid::ReplicaCoverage>(Coverage):nullptr;
						continue;
					}
					GridStreamMessage Closed{.Kind = GridStreamKind::Unavailable, .Scope = {Epoch, Id, Domain, GrantGeneration},
						.Subscription = Entry.Subscription, .Serial = Token()};
					if (Queue(Closed)) {
						Entry.Unavailable = true;
						Entry.Known = {};
						Entry.Configuration = Entry.Revision = Entry.MotionRevision = 0;
						Entry.LastSerial = Closed.Serial;
						Entry.SourceRevision=Revision;
						Entry.DeniedCoverage=Ready?std::make_shared<const blockgrid::ReplicaCoverage>(Coverage):nullptr;
						LastServed = Id;
					}
					return;
				}
				std::optional<AssetContentId> ControllerDigest;
				std::optional<GridReplicaContent> EditedView;
				if (!MatchingFocus.empty() && Next->Records->empty()) {
					const blockgrid::ReplicaCoverage Combined{.Origins=std::move(MatchingFocus),.Rectangle=Coverage.Rectangle};
					auto View=PrepareGridReplica(*Grid,Combined,SharedAssets.get(),Batch);
					if (View && View->Bytes->size()<=MaximumGridStreamFragment && OnlyFocusPages(Entry.Known)) {
						if (Entry.SourceRevision!=Revision) EditedView=std::move(View);
						else {
							ControllerDigest=Next->Digest;
							Next=std::move(View);
						}
					}
				}
				Entry.Unavailable = false;
				Entry.DeniedCoverage.reset();
				const bool SameProjection=Entry.Known.Bytes && Next->Digest==Entry.Known.Digest;
				if (SameProjection) {
					Entry.SourceRevision=Revision;
					if (SameLifetime && Grid->GetConfigurationRevision()==Entry.Configuration && Fence==Entry.Fence &&
						(MotionRevision==Entry.MotionRevision || Tick-Entry.MotionTick<3)) continue;
					Next=Entry.Known;
				}
				const auto Motion = Grid->GetAssemblyProjection();
				if (!Motion) continue;
				if ((!SameProjection || !SameLifetime) && Entry.Revision==std::numeric_limits<std::uint64_t>::max())
					throw std::overflow_error("[BlockGrid:Network] View revision exhausted");
				const auto Serial=Token();
				const auto Placement=PlacementDigest(*Grid,Motion->Pose);
				const auto Describe=[&](const GridReplicaContent &Target) {
					return MakeGridOffer({Epoch,Id,Domain,GrantGeneration},Entry.Subscription,Serial,
						Entry.Revision+unsigned(!SameProjection || !SameLifetime),Grid->GetConfigurationRevision(),
						Placement,*Motion,Target,&Entry.Known);
				};
				auto Offer=Describe(*Next);
				if (EditedView) {
					auto Joint=Describe(*EditedView);
					// No extra literal ranges ahead of controller confirmation. The
					// next pass still enforces the actual budget and queue limits.
					if (Joint.Reuse.empty() && Joint.Size-Joint.Prefix-Joint.Suffix<=
						(FirstFragmentBudget ? std::min(FirstFragmentBudget(),FragmentBudget) : FragmentBudget)) {
						ControllerDigest=Next->Digest;
						Next=std::move(EditedView);
						Offer=std::move(Joint);
					}
				}
				Offer.Fence=Fence;
				Offer.Membership=Membership;
				Offer.RetainsController=Interest.ControlledMotion && !Interest.Destination && SameLifetime && Entry.Known.Coverage &&
					Coverage.Rectangle && Entry.Known.Coverage->Rectangle==Coverage.Rectangle && Offer.Base==Entry.Known.Digest &&
					Offer.Configuration==Entry.Configuration && Offer.MotionRevision==Entry.MotionRevision &&
					Offer.Placement==Entry.Placement && Fence==Entry.Fence && HasCurrentController(Entry,Field);
				Active=std::make_shared<Transfer>(
					Transfer{.Offer=Offer,.Content=std::move(*Next),.Cursor=NextGridLiteral(Offer,Offer.Prefix).first,
						.ProgressTick=Tick,.SourceRevision=Revision,.ControllerDigest=ControllerDigest}
				);
				LastServed = Id;
				Entry.MotionTick = Tick;
				break;
			}
		}
		if (!Active) return;
		auto &Transfer = *Active;
		const auto Grid = Find(Transfer.Offer.Scope.Grid);
		if (!Grid) return;
		// A current controller offer owns a bounded snapshot of the secondary
		// hints at admission. A moving camera coalesces behind it. Domain grants,
		// controller content, configuration and bilateral fences still revoke it.
		const bool ControllerOffer=Interest.ControlledMotion && !Interest.Destination && Transfer.Content.Coverage->Rectangle;
		const auto Desired=SelectGridCoverage(Grid->GetField(),Grid->GetCFrame(),Grid->GetCellSize(),
			ControllerOffer?GridInterest{.ControlledMotion=Interest.ControlledMotion}:Interest);
		const bool SameController=ControllerOffer && Desired.Rectangle==Transfer.Content.Coverage->Rectangle;
		const bool SameOwner=Grid->GetDomainMembershipRevision()==Transfer.Offer.Membership &&
			Grid->GetConfigurationRevision()==Transfer.Offer.Configuration && Grid->EnsureAssetBindings() &&
			Transfer.Offer.Fence==CurrentFence(Transfer.Offer.Scope.Grid,*Grid,Find);
		// A final camera fragment can coincide with a new movement request.
		// Spend the Forget pass on that fragment or its reply only while the
		// focus is still granted. Neither action confirms the new rectangle.
		bool FinishCamera = false;
		if (SameOwner && ControllerOffer && !SameController && Desired.Rectangle &&
			Transfer.Offered && Transfer.Offer.RetainsController && !Transfer.Offer.Fence.Generation &&
			Tick-Transfer.ProgressTick==1 &&
			Grid->GetAssemblyRevision()==Transfer.Offer.MotionRevision && !Grid->GetField().HasAssetBindings() &&
			HasCurrentController(Grids.at(Transfer.Offer.Scope.Grid),Grid->GetField())) {
			const auto &Previous = Grids.at(Transfer.Offer.Scope.Grid).Known;
			const auto &View = Transfer.Content;
			const auto Left = Transfer.Offer.Size - Transfer.Offer.Suffix - Transfer.Cursor;
			// Only finish a single contiguous run of previously selected focus
			// data. Never send a header, changed source or old controller page.
			const bool LastLiteral = Left && Left <= FragmentBudget && Transfer.Offer.Size <= MaximumGridStreamFragment &&
				Transfer.SourceRevision == Grid->GetField().GetPublicRevision() &&
				NextGridLiteral(Transfer.Offer, Transfer.Cursor).second == Left &&
				Previous.Coverage->Origins == View.Coverage->Origins && !View.Records->empty() &&
				Transfer.Cursor >= View.Records->front().Offset && OnlyFocusPages(View);
			const auto Requested=SelectGridCoverage(Grid->GetField(),Grid->GetCFrame(),Grid->GetCellSize(),Interest);
			if ((!Left || LastLiteral) && Requested.Rectangle==Desired.Rectangle && Requested.Origins==View.Coverage->Origins) {
				const auto Landing=CaptureGridReplica(Grid->GetField(),Desired,{});
				if (Landing && Landing->Records->empty()) {
					if (!Left) return;
					FinishCamera = true;
				}
			}
		}
		bool Current=SameOwner && (SameController || FinishCamera || *Transfer.Content.Coverage==Desired);
		if (Current && Grid->GetField().GetPublicRevision()!=Transfer.SourceRevision) {
			const auto Updated=PrepareGridReplica(*Grid,*Transfer.Content.Coverage,SharedAssets.get(),Batch);
			Current=Updated && Updated->Digest==Transfer.Content.Digest;
			if (Current) Transfer.SourceRevision=Grid->GetField().GetPublicRevision();
			else if (Updated && SameController && Transfer.Offered &&
				!Transfer.Offer.Fence.Generation && Grid->GetAssemblyRevision()==Transfer.Offer.MotionRevision) {
				// Canceling a supplemental refresh would retire the controller too.
				// Finish only its admitted snapshot. Keep the old source revision so
				// the latest camera pages still need a separate delivery.
				if (Transfer.Offer.RetainsController)
					Current=HasCurrentController(Grids.at(Transfer.Offer.Scope.Grid),Grid->GetField());
				else if (Transfer.ControllerDigest) {
					// A camera edit need not cancel a new, still unacknowledged
					// footprint. Recheck its exact projection before continuing.
					const auto Core=CaptureGridReplica(Grid->GetField(),{.Rectangle=Desired.Rectangle},{});
					Current=Core && Core->Digest==*Transfer.ControllerDigest;
				}
			}
		}
		if (!Current) {
			if (Transfer.Offered) {
				auto Cancel = Transfer.Offer;
				Cancel.Kind = GridStreamKind::Forget;
				if (!Queue(Cancel)) return;
				auto &Entry = Grids.at(Cancel.Scope.Grid);
				Entry.Known = {};
				Entry.Configuration = Entry.Revision = Entry.MotionRevision = 0;
				Entry.LastSerial = Cancel.Serial;
			}
			Active.reset();
			return;
		}
		if (!Transfer.Offered) {
			if (Queue(Transfer.Offer)) {
				Transfer.Offered = true;
				Transfer.ProgressTick = Tick;
			}
			return;
		}
		const auto End = Transfer.Offer.Size - Transfer.Offer.Suffix;
		if (Transfer.Cursor == End || !FragmentBudget) return;
		auto Fragment = Transfer.Offer;
		Fragment.Kind = GridStreamKind::Fragment;
		Fragment.Offset = static_cast<std::uint32_t>(Transfer.Cursor);
		const auto Count = std::min({MaximumGridStreamFragment, FragmentBudget, NextGridLiteral(Transfer.Offer,Transfer.Cursor).second});
		Fragment.Fragment = std::span(*Transfer.Content.Bytes).subspan(Transfer.Cursor, Count);
		if (Queue(Fragment)) {
			Transfer.Cursor = NextGridLiteral(Transfer.Offer,Transfer.Cursor+Count).first;
			Transfer.ProgressTick = Tick;
			if (SameController && !Transfer.Offer.RetainsController && Transfer.Cursor==End) MotionProgress=true;
		}
	}
}
