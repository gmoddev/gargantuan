// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "../../src/network/BlockGridPeer.hpp"
#include "RegionalGridFixture.hpp"
#include "gargantuan/assets/AssetTypes.hpp"
#include "gargantuan/blockgrid/Edit.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"
#include "gargantuan/network/Statistics.hpp"
#include <limits>
#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace gargantuan;
using namespace gargantuan::blockgrid;
using namespace gargantuan::network;
namespace {
	void Check(bool Value,const char* Label) { if (!Value) throw std::runtime_error(Label); }
	template<class Fn> void Reject(Fn Work) {
		try { Work(); } catch (const std::exception&) { return; }
		throw std::runtime_error("invalid page stream accepted");
	}
	struct Delivery { GridStreamReceiver::Result View;std::size_t Literal{},Wire{},Fragments{}; };
	Delivery Deliver(const GridReplicaContent& Data,const GridReplicaContent* Base,const GridReplicaContent* ReceiverBase,
		unsigned Serial,std::size_t* Reused=nullptr) {
		const auto Scope=GridStreamScope{77,{9,1},{10,1},6};
		const auto Source=MakeGridOffer(Scope,7,Serial,Serial,1,AssetContentId::Hash(*Data.Bytes),AssemblyProjection{},Data,Base);
		auto InvalidSource=Source;
		InvalidSource.Membership=0;
		Reject([&]{ (void)EncodeGridStream(InvalidSource); });
		const auto Packet=EncodeGridStream(Source);
		const auto Offer=DecodeGridStream(Packet);
		Check(Offer && Offer->Scope==Scope && Offer->Target==Data.Digest,"invalid scoped offer");
		GridStreamReceiver Receiver;
		Reject([&]{auto Wrong=Scope; ++Wrong.GrantGeneration;Receiver.Begin(*Offer,Wrong,ReceiverBase);});
		Receiver.Begin(*Offer,Scope,ReceiverBase);
		std::size_t Literal{},Fragments{},Wire=Packet.size(),Cursor=Offer->Prefix;
		for (;;) {
			const auto [Start,Length]=NextGridLiteral(*Offer,Cursor);
			if (!Length) break;
			const auto N=std::min(Length,MaximumGridStreamFragment);
			auto Part=*Offer;Part.Kind=GridStreamKind::Fragment;Part.Offset=static_cast<std::uint32_t>(Start);
			Part.Fragment=std::span(*Data.Bytes).subspan(Start,N);
			const auto Frame=EncodeGridStream(Part);const auto Decoded=DecodeGridStream(Frame);
			Check(Decoded.has_value(),"fragment decode failed");
			if (!Fragments) {
				auto Stale=*Decoded; ++Stale.Serial; Reject([&]{Receiver.Append(Stale);});
				Reject([&]{(void)Receiver.Finish();});
			}
			Receiver.Append(*Decoded);Literal+=N;Wire+=Frame.size();++Fragments;Cursor=Start+N;
		}
		Check(Receiver.Complete(),"partial window admitted");
		if (Reused) {
			*Reused=0;
			for (auto R:Offer->Reuse) *Reused+=R.Length;
		}
		return {Receiver.Finish(),Literal,Wire,Fragments};
	}
	void CheckFragmentBudget(const std::shared_ptr<BlockGrid> &Grid) {
		NetworkStatistics Status;
		Status.QueuedReliableBytes = 30000;
		Check(GridFragmentBudget(Status, 0, 1, 16'667) == MaximumGridStreamFragment, "unmeasured rate throttled a transport");
		Status.EstimatedSendRateBytesPerSecond = 256 * 1024;
		Status.QueuedReliableBytes.reset();
		Check(GridFragmentBudget(Status, 0, 1, 16'667) == MaximumGridStreamFragment, "missing backlog was treated as pressure");
		Status.QueuedReliableBytes = 0;
		const auto Empty = GridFragmentBudget(Status, 0, 1, 16'667);
		Check(Empty == *Status.EstimatedSendRateBytesPerSecond / 60, "idle link missed its measured slice");
		Check(GridFragmentBudget(Status, 0, 1, 0) == MaximumGridStreamFragment &&
			GridFragmentBudget(Status, 0, 1, 4'000) == MaximumGridStreamFragment &&
			GridFragmentBudget(Status, 0, 1, 33'334) == 2 * Empty &&
			GridFragmentBudget(Status, 0, 1, std::numeric_limits<std::uint64_t>::max()) == MaximumGridStreamFragment,
			"catch-up, slower service or a long pause produced an invalid allowance");
		Status.QueuedReliableBytes = 14000;
		const auto Remaining = GridFragmentBudget(Status, 0, 1, 16'667);
		Check(Remaining > 1024 && Remaining < Empty && GridFragmentBudget(Status, 1024, 1, 16'667) == Remaining - 1024,
			"bulk budget missed earlier native or scheduler bytes");
		Status.EstimatedSendRateBytesPerSecond = 16 * 1024 * 1024;
		Check(GridFragmentBudget(Status, 1024, 1, 16'667) == MaximumGridStreamFragment, "ample headroom reduced the wire maximum");
		Status.QueuedReliableBytes = std::numeric_limits<std::size_t>::max();
		Check(!GridFragmentBudget(Status, *Status.QueuedReliableBytes, 7, 16'667) &&
			GridFragmentBudget(Status, *Status.QueuedReliableBytes, 8, 16'667) == 512, "overflow or starvation under sustained pressure");

		BlockGridPeer Peer(true, 31, {});
		const auto Id = Grid->GetObjectId();
		auto Find = [&](ObjectId Source) { return Source == Id ? Grid : nullptr; };
		Peer.Receive({.Kind=GridStreamKind::Request, .Scope={31,Id,{}}, .Subscription=1, .Serial=1}, Find, 1);
		std::vector<std::byte> Packet;
		bool Accept = true;
		auto Send = [&](const GridStreamMessage &M) { Packet = EncodeGridStream(M); return Accept; };
		Peer.Pump(Find, Send, 2, {}, nullptr, 0);
		Check(DecodeGridStream(Packet).value().Kind == GridStreamKind::Offer && Peer.PendingFragmentTicks(3) == 1,
			"literal budget delayed the offer");
		Packet.clear();
		Peer.Pump(Find, Send, 3, {}, nullptr, 0);
		Check(Packet.empty() && Peer.PendingFragmentTicks(4) == 2, "deferred fragment recorded progress");
		Accept = false;
		Peer.Pump(Find, Send, 4, {}, nullptr, 7);
		const auto First = Packet;
		Check(DecodeGridStream(Packet).value().Fragment.size() == 7 && Peer.PendingFragmentTicks(5) == 3,
			"rejected fragment consumed its opportunity");
		Accept = true;
		Peer.Pump(Find, Send, 5, {}, nullptr, 7);
		Check(First == Packet && Peer.PendingFragmentTicks(6) == 1, "retry changed the pending literal");
		Peer.Pump(Find, Send, 6, {}, nullptr, 3);
		const auto Next = DecodeGridStream(Packet).value();
		Check(Next.Offset == 7 && Next.Fragment.size() == 3, "cursor advanced beyond the accepted prefix");
		Grid->SetCanQuery(!Grid->GetCanQuery());
		Peer.Pump(Find, Send, 7, {}, nullptr, 0);
		Check(DecodeGridStream(Packet).value().Kind == GridStreamKind::Forget && !Peer.PendingFragmentTicks(8),
			"pacing delayed revocation");
	}
	void CheckBatch() {
		BootstrapNativeRuntimeSchema();
		auto World = std::make_shared<DataModel>();
		const auto Space = World->GetService("Workspace");
		auto MakeGrid = [](const std::shared_ptr<Instance> &Parent) {
			auto Grid = std::make_shared<BlockGrid>();
			Grid->SetParent(Parent);
			return Grid;
		};
		const auto Grid = MakeGrid(Space);
		const ReplicaCoverage Whole{.Whole = true}, Air{.Origins = {{64, 0, 0}}};
		GridProjectionBatch Batch;
		auto View = [&](const ReplicaCoverage &Window) {
			return PrepareGridReplica(*Grid, Window, nullptr, &Batch).value();
		};
		const auto First = View(Whole);
		const auto Hit = View(Whole);
		Check(Hit.Bytes == First.Bytes && Hit.Records == First.Records && Hit.Coverage == First.Coverage,
			"equal public view was copied");
		const auto OtherWindow = View(Air);
		Check(OtherWindow.Bytes != First.Bytes && *OtherWindow.Coverage == Air && View(Whole).Bytes != First.Bytes,
			"changed air coverage reused an old grant or failed to evict");
		const auto Prior = View(Whole);
		auto Patch = std::make_shared<EditRequest>();
		Patch->Writes.push_back({SingleCell({0, 0, 0}), {Brick, 7}});
		Check(MutationGateway{}.Apply(SubmitBlockGridEditCommand{Grid->GetObjectId(), World->GetObjectId(), Patch},
			ScriptSecurityContext::CoreTrusted()).Succeeded(), "batch edit rejected");
		const auto New = View(Whole);
		Check(New.Bytes != Prior.Bytes && New.Digest != Prior.Digest && New.Digest == CaptureGridReplica(Grid->GetField()).Digest &&
			AssetContentId::Hash(*Prior.Bytes) == Prior.Digest, "batch mutated or reused an old snapshot");
		Grid->SetCanCollide(!Grid->GetCanCollide());
		const auto Configured = View(Whole);
		Check(Configured.Bytes != New.Bytes && *Configured.Bytes == *New.Bytes, "configuration did not invalidate");
		Grid->SetParent(nullptr);
		Grid->SetParent(Space);
		Check(View(Whole).Bytes != Configured.Bytes, "native membership did not invalidate");

		CheckFragmentBudget(Grid);
		const auto Replacement = std::make_shared<DataModel>();
		const auto A = MakeGrid(Space);
		const auto PreviousId = A->GetObjectId();
		const auto Old = PrepareGridReplica(*A, Whole, nullptr, &Batch).value();
		A->Destroy();
		const auto B = MakeGrid(Replacement->GetService("Workspace"));
		const auto Fresh = PrepareGridReplica(*B, Whole, nullptr, &Batch).value();
		Check(PreviousId != B->GetObjectId() && Fresh.Bytes != Old.Bytes && Fresh.Digest == Old.Digest, "equal revisions crossed worlds");
		std::weak_ptr<const std::vector<std::uint8_t>> Held;
		{
			GridProjectionBatch Temporary;
			Held = PrepareGridReplica(*B, Whole, nullptr, &Temporary)->Bytes;
			Check(!Held.expired(), "small projection was not retained");
		}
		Check(Held.expired(), "projection survived its service pass");

		auto Large = std::make_shared<BlockGrid>();
		Large->RestoreField(test::LargePublicField());
		const ReplicaCoverage Wide{.Rectangle = Region{{0, 0, 0}, {40, 40, 16}}};
		const auto Big = PrepareGridReplica(*Large, Wide, nullptr, &Batch).value();
		Check(Big.Bytes->size() > GridProjectionBatch::MaximumBufferBytes && !Batch.View.Bytes &&
			Big.Digest == CaptureGridReplica(Large->GetField(), Wide, {})->Digest,
			"large projection was dropped, cached or changed");
		const ReplicaCoverage Denied{.Rectangle = Region{{0, 0, 0}, {40, 48, 32}}};
		Check(!PrepareGridReplica(*Large, Denied, nullptr, &Batch) && !Batch.View.Bytes,
			"overfull footprint was cached or admitted");

		auto Binding = std::make_shared<AssetBinding>();
		const std::string Key(32, '1'), Digest(64, 'a');
		Binding->Material = Key;
		Binding->Pins = {{Key, Digest, static_cast<std::uint8_t>(AssetKind::Material)}};
		Definition Spec{"project:material"};
		Spec.Assets = Binding;
		Field Catalog;
		Check(Catalog.Define(Spec) && Catalog.Apply(std::array{blockgrid::Write{SingleCell({0, 0, 0}), {3, 0}}}), "asset fixture");
		auto Pinned = std::make_shared<BlockGrid>();
		Pinned->RestoreField(std::move(Catalog));
		SharedAssetPins Allowed{{Key, Digest}}, Stale{{Key, std::string(64, 'b')}};
		Check(PrepareGridReplica(*Pinned, Whole, &Allowed, &Batch) && !Batch.View.Bytes &&
			!PrepareGridReplica(*Pinned, Whole, nullptr, &Batch) && !PrepareGridReplica(*Pinned, Whole, &Stale, &Batch) &&
			PrepareGridReplica(*Pinned, Air, nullptr, &Batch), "asset admission crossed recipients or windows");
	}
}
int main() try {
	CheckBatch();
	auto Grid=test::LargePublicField();const auto Canonical=Encode(Grid,DataProfile::RelevantPeers);
	CFrame Pose;
	Pose.Position={400,50,-200};
	Pose.Rotation=glm::mat3(0,0,-1,0,1,0,1,0,0);
	auto Focus=[&](glm::vec3 Local){GridInterest I;I.Count=1;I.Centers[0]=Pose.Position+Pose.Rotation*(Local*2.f);return I;};
	const auto NearInterest=Focus(glm::vec3(12.5f));
	const auto Near=SelectGridCoverage(Grid,Pose,2,NearInterest);
	Check(Near.Origins.size()==27 && Near.Contains({{0,0,0},{24,24,24}}),"rotated two-unit interest failed");
	const auto First=*CaptureGridReplica(Grid,Near,{});
	const auto A=Deliver(First,nullptr,nullptr,10);
	Check(A.Fragments>=2 && A.Literal==First.Bytes->size() && A.View.Content.Coverage->Contains(SingleCell({12,12,12})) &&
		A.View.Field.GetValue({12,12,12},0)==17 && A.View.Field.Get({12,12,12}).Orientation==11,"large first install failed");
	const std::array LocalEdits{blockgrid::Write{SingleCell({0,0,0}),{Brick,23}},blockgrid::Write{SingleCell({23,23,23}),{Brick,22}}};
	Check(Grid.Apply(LocalEdits),"nonadjacent cells unchanged");
	const auto Edited=*CaptureGridReplica(Grid,Near,{});
	std::size_t Reused{};
	const auto B=Deliver(Edited,&First,&A.View.Content,11,&Reused);
	Check(Reused>35000 && B.Literal<4000 && B.View.Field.Get({0,0,0})==Block{Brick,23} &&
		B.View.Field.Get({23,23,23})==Block{Brick,22},"nonadjacent delta resent an unchanged middle");
	const auto Shifted=SelectGridCoverage(Grid,Pose,2,Focus({20.5f,12.5f,12.5f}));
	const auto Next=*CaptureGridReplica(Grid,Shifted,{});
	std::size_t Overlap{};
	const auto C=Deliver(Next,&Edited,&B.View.Content,12,&Overlap);
	Check(Overlap>24000 && C.Literal<16000 && C.View.Field.GetOccupiedCount()==27*512 &&
		!C.View.Content.Coverage->Contains(SingleCell({0,0,0})),"shifted view failed to reuse or retire pages");
	const auto Late=Deliver(Next,nullptr,nullptr,13);
	Check(Late.View.Content.Digest==C.View.Content.Digest && Late.View.Field.HasSameContents(C.View.Field),"late join diverged");
	GridInterest Four;
	Four.Count=4;
	Four.Centers={Focus({12.5f,12.5f,12.5f}).Centers[0],Focus({76.5f,12.5f,12.5f}).Centers[0],
		Focus({12.5f,52.5f,52.5f}).Centers[0],Focus({76.5f,52.5f,52.5f}).Centers[0]};
	Check(SelectGridCoverage(Grid,Pose,2,Four).Origins.size()==MaximumReplicaPages,"independent origins were combined incorrectly");
	const SpatialDestinationBounds MotionArea{{-5,25,-6},{7,39,7}};
	Four.ControlledMotion=MotionArea;
	const auto Controlled=SelectGridCoverage(Grid,Pose,2,Four);
	const auto SweptCells=GridLocalBounds(Pose,2,MotionArea);
	Check(SweptCells && Controlled.Contains(*SweptCells) && Controlled.Origins.size()<=MaximumReplicaPages,
		"independent focus origins displaced verified controller motion coverage");
	GridInterest Landing;Landing.Destination=SpatialDestinationBounds{glm::vec3(-400),glm::vec3(400)};
	const auto Exhausted=SelectGridCoverage(Grid,Pose,2,Landing);
	Check(!Exhausted.Whole && Exhausted.Origins.empty() && !Exhausted.Contains(SingleCell({12,12,12})),"oversized landing claimed coverage");
	Landing.Destination=SpatialDestinationBounds{NearInterest.Centers[0]-.1f,NearInterest.Centers[0]+.1f};
	const auto Exact=SelectGridCoverage(Grid,Pose,2,Landing);
	Check(Exact.Rectangle && Exact.Origins.empty() && Exact.Contains(SingleCell({12,12,12})),"exact staged destination failed");
	// Default capsule, legal half-unit blocks and a camera-independent chart rotation.
	const glm::mat3 Y{.9659258f,0,-.2588190f,0,1,0,.2588190f,0,.9659258f};
	const glm::mat3 X{1,0,0,0,.7071068f,.7071068f,0,-.7071068f,.7071068f};
	CFrame Tilt;Tilt.Rotation=Y*X;
	GridInterest Actor;Actor.ControlledMotion=SpatialDestinationBounds{{-3,-4,-3},{7,8,7}};
	Field Sparse;
	const Cell Distant{90000,0,0};
	const std::array<blockgrid::Write,2> Blocks{{{SingleCell({0,0,0}),{Stone,0}},{SingleCell(Distant),{Brick,5}}}};
	Check(Sparse.Apply(Blocks),"sparse fixture did not install");
	const auto Rect=SelectGridCoverage(Sparse,Tilt,.5f,Actor);
	Check(Rect.Rectangle && !Rect.Whole && Rect.Contains(*GridLocalBounds(Tilt,.5f,*Actor.ControlledMotion)) &&
		!Rect.Contains(SingleCell(Distant)),"sparse tilted chart failed to authorize exact controller bounds");
	auto Pages=Sparse.CapturePages(Rect).value();
	ReplicaCoverage Admitted;
	const auto Decoded=Field::DecodePages(Pages.Bytes,Admitted);
	Check(Pages.Bytes[4]==2 && Admitted==Rect && Pages.Records.size()==1 && Decoded.Get({0,0,0}).Definition==Stone &&
		Decoded.Get(Distant).Definition==Air,"compact rectangle disclosed distant occupied geometry");
	auto Broken=Pages.Bytes;
	Broken[6]|=1;
	Reject([&]{ (void)Field::DecodePages(Broken,Admitted); });
	Broken=Pages.Bytes; // max X, little endian: vastly more than 1,024 addressable pages
	Broken[18]=0;Broken[19]=0;Broken[20]=1;Broken[21]=0;
	Reject([&]{ (void)Field::DecodePages(Broken,Admitted); });
	Broken=Pages.Bytes;
	Broken[4]=3;
	Reject([&]{ (void)Field::DecodePages(Broken,Admitted); });
	Broken=Pages.Bytes;
	const auto XOffset=Pages.Records.front().Offset+2;
	for (unsigned I=0;I<4;++I) Broken[XOffset+I]=static_cast<std::uint8_t>(Distant.X>>(I*8));
	Reject([&]{ (void)Field::DecodePages(Broken,Admitted); });
	Field Dense;
	std::vector<blockgrid::Write> DenseWrites;
	const auto [Low,High]=*Rect.Rectangle;
	for(int Z=Low.Z;Z<High.Z;Z+=LeafSide) for(int V=Low.Y;V<High.Y;V+=LeafSide) for(int U=Low.X;U<High.X;U+=LeafSide)
		DenseWrites.push_back({SingleCell({U,V,Z}),{Stone,0}});
	Check(DenseWrites.size()==120 && Dense.Apply(DenseWrites) && !Dense.CapturePages(Rect),
		"occupied-page exhaustion must fail without certifying any partial rectangle");
	std::cout<<"[BlockGrid:RegionalWire] canonical="<<Canonical.size()<<" firstWire="<<A.Wire<<" firstFragments="<<A.Fragments
		<<" editWire="<<B.Wire<<" editLiterals="<<B.Literal<<" editPageReuse="<<Reused
		<<" shiftWire="<<C.Wire<<" shiftLiterals="<<C.Literal<<" shiftPageReuse="<<Overlap<<" lateWire="<<Late.Wire<<"\n";
} catch (const std::exception& E) { std::cerr<<"[BlockGrid:RegionalWire] "<<E.what()<<'\n';return 1; }
