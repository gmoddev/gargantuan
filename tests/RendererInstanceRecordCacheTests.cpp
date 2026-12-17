// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "render/sdl/SDLInstanceRecordCache.hpp"
#include "gargantuan/render/RenderDirtyAccumulator.hpp"

#include <cmath>
#include <chrono>
#include <iostream>
#include <string_view>

namespace {
	int Failures = 0;
	void Check(bool Condition, const char *Message) {
		if (Condition) return;
		std::cerr << "[Renderer:InstanceRecordTest] " << Message << '\n';
		++Failures;
	}

	gargantuan::RenderFrameState Frame() { return {.ViewportWidth = 640, .ViewportHeight = 360}; }

	gargantuan::RenderObjectCreate Create(std::uint32_t Slot, std::uint32_t Generation = 1) {
		gargantuan::RenderObjectCreate Result;
		Result.Item.Object = {Slot, Generation};
		return Result;
	}

	gargantuan::RenderObjectUpdate Update(std::uint32_t Slot, float Position, std::uint32_t Generation = 1) {
		gargantuan::RenderObjectUpdate Result;
		Result.Object = {Slot, Generation};
		Result.Domains = gargantuan::RenderUpdateDomain::Transform;
		Result.Item.Object = Result.Object;
		Result.Item.ModelMatrix[3].x = Position;
		Result.Item.InverseModelMatrix[3].x = -Position;
		return Result;
	}
}

int main(int Argc, char **Argv) {
	using namespace gargantuan;
	if (Argc == 2 && std::string_view(Argv[1]) == "--sweep") {
		std::cout << "Policy,Records,DirtyPercent,DirtyRecords,Distribution,Full,Ranges,Bytes,PlanMeanNs,PackMeanNs,Checksum\n";
		for (const std::uint32_t Count : {1000u,10000u,50000u,131072u}) for (const auto Percent : {0u,1u,10u,100u})
		for (const bool Fragmented : {false,true}) for (unsigned Policy=0;Policy<3;++Policy) {
			SDLInstanceRecordCache Values(1.f, Policy==1);
			RenderPublication Initial{.Id=1,.FullResync=true,.Frame=Frame()};
			for (std::uint32_t Slot=1;Slot<=Count;++Slot) Initial.Creates.push_back(Create(Slot));
			if (!Values.Apply(Initial)) return 1;
			Values.MarkUploaded();
			RenderPublication Delta{.Id=2,.BaseId=1,.Frame=Frame()};
			const auto Dirty=Count*Percent/100;
			for (std::uint32_t Index=0;Index<Dirty;++Index)
				Delta.Updates.push_back(Update(1+static_cast<std::uint32_t>(Fragmented?std::uint64_t(Index)*Count/Dirty:Index),1.f));
			if (!Values.Apply(Delta)) return 1;
			std::uint32_t ActualDirty=0;
			for (std::uint32_t Slot=0;Slot<Count;++Slot) ActualDirty+=Values.Get(Slot)->ModelMatrix[3].x==1.f;
			if (ActualDirty!=Dirty) {
				std::cerr<<"[Renderer:Sweep] Workload dirty-record count differs from requested count\n";
				return 1;
			}
			if (Policy==2 && Dirty) Values.MarkFullUpload();
			const auto Plan=Values.PlanUpload();
			std::vector<std::byte> Staging(std::size_t(Count)*sizeof(SDLInstanceRecord));
			std::uint64_t PlanNs=0,PackNs=0,Checksum=0;
			constexpr unsigned Repeats=20;
			for (unsigned Repeat=0;Repeat<Repeats;++Repeat) {
				const auto Begin=std::chrono::steady_clock::now();
				const auto Current=Values.PlanUpload();
				const auto Packed=std::chrono::steady_clock::now();
				for (const auto &Range:Current.Ranges) for (std::uint32_t Slot=Range.First;Slot<Range.First+Range.Count;++Slot)
					std::memcpy(Staging.data()+std::size_t(Slot)*sizeof(SDLInstanceRecord),Values.Get(Slot),sizeof(SDLInstanceRecord));
				const auto End=std::chrono::steady_clock::now();
				PlanNs+=std::chrono::duration_cast<std::chrono::nanoseconds>(Packed-Begin).count();
				PackNs+=std::chrono::duration_cast<std::chrono::nanoseconds>(End-Packed).count();
				Checksum+=Current.Bytes+Current.Ranges.size();
				if (!Current.Ranges.empty()) Checksum+=std::to_integer<unsigned>(Staging[Current.Ranges.front().First*sizeof(SDLInstanceRecord)]);
			}
			std::cout<<(Policy==0?"Current":Policy==1?"Bounded":"Full")<<','<<Count<<','<<Percent<<','<<ActualDirty<<','
				<<(Fragmented?"Fragmented":"Contiguous")<<','<<Plan.Full<<','<<Plan.Ranges.size()<<','<<Plan.Bytes<<','
				<<PlanNs/Repeats<<','<<PackNs/Repeats<<','<<Checksum<<'\n';
		}
		return 0;
	}
	SDLInstanceRecordCache Cache(2.0f);
	RenderPublication Full{.Id = 1, .FullResync = true, .Frame = Frame()};
	for (std::uint32_t Slot = 1; Slot <= 100; ++Slot) Full.Creates.push_back(Create(Slot));
	Check(Cache.Apply(Full), "full resync admitted bounded records");
	Check(Cache.ActiveCount() == 100 && Cache.SlotCount() == 100, "full resync allocated one slot per identity");
	Check(Cache.PlanUpload().Full && Cache.PlanUpload().Bytes == 100 * sizeof(SDLInstanceRecord),
		"full resync requests complete first upload");
	Cache.MarkUploaded();
	Check(Cache.PlanUpload().Bytes == 0, "quiet publication does not upload records");

	RenderPublication Sparse{.Id = 2, .BaseId = 1, .Frame = Frame()};
	Sparse.Updates.push_back(Update(37, 4.0f));
	Sparse.Updates.push_back(Update(39, 8.0f));
	Check(Cache.Apply(Sparse), "sparse update admitted");
	const auto Slot37 = Cache.Find({37, 1});
	const auto Slot39 = Cache.Find({39, 1});
	const auto SparsePlan = Cache.PlanUpload();
	Check(Slot37 && Slot39 && SparsePlan.Ranges.size() == 2 && !SparsePlan.Full &&
		SparsePlan.Bytes == 2 * sizeof(SDLInstanceRecord), "two distant changes remain sparse uploads");
	Check(Slot37 && Cache.Get(*Slot37)->ModelMatrix[3].x == 4.0f,
		"transform update changes only its stable record");
	Cache.MarkUploaded();
	Check(Cache.Apply(Sparse) && Cache.PlanUpload().Bytes == 0,
		"repeated equal values do not dirty instance records");
	RenderPublication MaterialWithTransformDomain{.Id = 20, .BaseId = 2, .Frame = Frame()};
	auto MaterialChange = Update(37, 4.0f);
	MaterialChange.Material.BaseColorFactor.x = 0.25f;
	MaterialWithTransformDomain.Updates.push_back(MaterialChange);
	Check(Cache.Apply(MaterialWithTransformDomain) && Slot37 &&
		Cache.PlanUpload().Bytes == sizeof(SDLInstanceRecord) &&
		Cache.Get(*Slot37)->Color.x == 0.25f,
		"transform-domain publication still packs all changed material values");
	Cache.MarkUploaded();
	Check(Cache.Apply(MaterialWithTransformDomain) && Cache.PlanUpload().Bytes == 0,
		"bitwise equal full payload stays clean on repeat");
	RenderPublication PositiveZero{.Id = 21, .BaseId = 20, .Frame = Frame()};
	auto ZeroScale = Update(39, 8.0f);
	ZeroScale.Material.NormalScale = 0.0f;
	PositiveZero.Updates.push_back(ZeroScale);
	Check(Cache.Apply(PositiveZero), "positive zero update admitted");
	Cache.MarkUploaded();
	RenderPublication NegativeZero{.Id = 22, .BaseId = 21, .Frame = Frame()};
	ZeroScale.Material.NormalScale = -0.0f;
	NegativeZero.Updates.push_back(ZeroScale);
	Check(Cache.Apply(NegativeZero) && Slot39 &&
		Cache.PlanUpload().Bytes == sizeof(SDLInstanceRecord) &&
		std::signbit(Cache.Get(*Slot39)->MaterialControls.x),
		"signed-zero byte difference safely uploads the exact new payload");
	Cache.MarkUploaded();
	Check(Cache.Apply(NegativeZero) && Cache.PlanUpload().Bytes == 0,
		"repeating the new signed-zero payload remains clean");

	RenderPublication Replace{.Id = 3, .BaseId = 2, .Frame = Frame()};
	Replace.Removes.push_back({{37, 1}});
	Replace.Creates.push_back(Create(37, 2));
	Check(Cache.Apply(Replace) && !Cache.Find({37, 1}) && Cache.Find({37, 2}) == Slot37,
		"generation-safe removal and reinsertion reuse only the native slot");
	Cache.MarkUploaded();

	RenderPublication Dense{.Id = 4, .BaseId = 3, .Frame = Frame()};
	for (std::uint32_t Slot = 40; Slot < 70; ++Slot) Dense.Updates.push_back(Update(Slot, 1.0f));
	Check(Cache.Apply(Dense) && Cache.PlanUpload().Full &&
		Cache.PlanUpload().Bytes == 100 * sizeof(SDLInstanceRecord),
		"dense updates select one complete upload");
	Cache.MarkUploaded();
	Cache.MarkFullUpload();
	Check(Cache.PlanUpload().Full, "renderer recreation requests complete record upload");
	Cache.Clear();
	Check(Cache.ActiveCount() == 0 && Cache.PlanUpload().Bytes == 0, "clear retires all slots and upload work");

	RenderPublication Overflow{.Id = 5, .FullResync = true, .Frame = Frame()};
	for (std::uint32_t Slot = 1; Slot <= SDLInstanceRecordCache::MaximumRecords + 1; ++Slot)
		Overflow.Creates.push_back(Create(Slot));
	Check(!Cache.Apply(Overflow) && !Cache.IsAvailable() && Cache.ActiveCount() == 0,
		"capacity exhaustion disables only optional native instancing");
	Check(Cache.Apply(Full) && Cache.IsAvailable(), "next full resync restores optional record cache");
	RenderPublication OneRange{.Id = 6, .FullResync = true, .Frame = Frame()};
	auto Single = Create(101);
	Single.Material.BaseColorFactor = {1.0f, 0.0f, 0.0f, 1.0f};
	RenderPrimitiveMaterialState Range{};
	Range.Material.BaseColorFactor = {0.0f, 1.0f, 0.0f, 1.0f};
	Single.Primitives = std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(
		std::initializer_list<RenderPrimitiveMaterialState>{Range});
	OneRange.Creates.push_back(Single);
	Check(Cache.Apply(OneRange) && Cache.Find({101, 1}) &&
		Cache.Get(*Cache.Find({101, 1}))->Color == Range.Material.BaseColorFactor,
		"one-range draw uses the authored primitive material");
	SDLInstanceRecordCache LogicalCache(1.f);
	RenderPublication LogicalFull{.Id=100,.FullResync=true,.Frame=Frame()};
	auto Logical=Create(1);Logical.LogicalInstance=1;Logical.Item.ModelMatrix[3].x=12;
	LogicalFull.Creates.push_back(Create(1));
	// Keep the existing sparse-upload threshold meaningful: one dirty record in
	// a two-record closure intentionally selects the ordinary full-upload path.
	for (std::uint32_t Slot=2;Slot<=7;++Slot) LogicalFull.Creates.push_back(Create(Slot));
	LogicalFull.BlockGridDraws=std::make_shared<const std::vector<RenderObjectCreate>>(std::initializer_list{Logical});
	Check(LogicalCache.Apply(LogicalFull) && LogicalCache.Find({1,1}) && LogicalCache.FindLogical(1) &&
		LogicalCache.Find({1,1})!=LogicalCache.FindLogical(1),"logical identity never aliases ordinary ObjectId slots");
	LogicalCache.MarkUploaded();
	RenderPublication LogicalUpdate{.Id=101,.BaseId=100,.Frame=Frame()};
	Logical.Item.ModelMatrix[3].x=14;
	LogicalUpdate.BlockGridDraws=std::make_shared<const std::vector<RenderObjectCreate>>(std::initializer_list{Logical});
	const auto LogicalSlot=LogicalCache.FindLogical(1);
	Check(LogicalCache.Apply(LogicalUpdate) && LogicalCache.FindLogical(1)==LogicalSlot &&
		LogicalCache.Get(*LogicalSlot)->ModelMatrix[3].x==14 && LogicalCache.PlanUpload().Bytes==sizeof(SDLInstanceRecord),
		"logical replacement updates its stable slot with bounded dirty upload");
	RenderPublication LogicalRemove{.Id=102,.BaseId=101,.Frame=Frame()};
	LogicalRemove.BlockGridDraws=std::make_shared<const std::vector<RenderObjectCreate>>();
	Check(LogicalCache.Apply(LogicalRemove) && !LogicalCache.FindLogical(1) && LogicalCache.Find({1,1}),
		"empty logical closure retires only logical slots");
	Check(LogicalCache.Apply(LogicalFull) && LogicalCache.FindLogical(1),"full resync restores the exact logical closure");
	RenderPublication Priority{.Id=103,.FullResync=true,.Frame=Frame()};
	for(std::uint32_t I=1;I<SDLInstanceRecordCache::MaximumRecords;++I) Priority.Creates.push_back(Create(I));
	Priority.BlockGridDraws=LogicalFull.BlockGridDraws;
	Check(LogicalCache.Apply(Priority) && LogicalCache.ActiveCount()==SDLInstanceRecordCache::MaximumRecords &&
		LogicalCache.FindLogical(1),"logical and ordinary slots share one fixed record ceiling");
	RenderPublication Preempt{.Id=104,.BaseId=103,.Frame=Frame()};Preempt.Creates.push_back(Create(SDLInstanceRecordCache::MaximumRecords));
	Check(LogicalCache.Apply(Preempt) && LogicalCache.Find({SDLInstanceRecordCache::MaximumRecords,1}) &&
		!LogicalCache.FindLogical(1) && LogicalCache.IsAvailable(),"ordinary publication preempts optional logical slot instead of disabling cache");
	RenderPublication Free{.Id=105,.BaseId=104,.Frame=Frame()};Free.Removes.push_back({{1,1}});
	Check(LogicalCache.Apply(Free) && LogicalCache.FindLogical(1) && LogicalCache.ActiveCount()==SDLInstanceRecordCache::MaximumRecords,
		"retained logical closure refills freed capacity without a redundant source publication");
	Check(LogicalCache.Apply(Full) && !LogicalCache.FindLogical(1),"ordinary-only full resync withdraws prior logical closure");
	{
		SDLInstanceRecordCache LargeCache(1.f);
		auto Draws=std::make_shared<RenderTerrainDraws>();Draws->reserve(MaximumRenderLogicalBlockGridInstances);
		for(std::uint64_t I=1;I<=MaximumRenderLogicalBlockGridInstances;++I){auto Draw=Create(1);Draw.LogicalInstance=I;Draws->push_back(Draw);}
		RenderPublication Large{.Id=200,.FullResync=true,.Frame=Frame()};Large.BlockGridDraws=Draws;
		Check(LargeCache.Apply(Large)&&LargeCache.ActiveCount()==131072&&LargeCache.FindLogical(131072)&&
			*LargeCache.FindLogical(131072)>65535&&LargeCache.PlanUpload().Bytes==29'360'128,
			"large logical closure must use32-bit slots and exact224-byte record uploads");
		LargeCache.MarkUploaded();
		Check(!LargeCache.PlanUpload().Bytes,"submitted large closure retained dirty upload work");
		LargeCache.MarkFullUpload();
		Check(LargeCache.PlanUpload().Full&&LargeCache.PlanUpload().Bytes==131072*sizeof(SDLInstanceRecord),
			"aborted/recreated large upload lost the bounded complete recovery plan");
		LargeCache.MarkUploaded();
		RenderPublication Ordinary{.Id=201,.BaseId=200,.Frame=Frame()};Ordinary.Creates.push_back(Create(900000));
		Check(LargeCache.Apply(Ordinary)&&LargeCache.Find({900000,1})&&LargeCache.ActiveCount()==131072&&LargeCache.IsAvailable(),
			"ordinary draw failed to preempt optional large logical capacity");
		std::uint64_t Missing{};for(std::uint64_t I=1;I<=131072;++I)if(!LargeCache.FindLogical(I)){Check(!Missing,"more than one optional slot was preempted");Missing=I;}
		Check(Missing!=0,"ordinary priority did not expose a logical no-slot fallback");
		RenderPublication Release{.Id=202,.BaseId=201,.Frame=Frame()};Release.Removes.push_back({{900000,1}});
		Check(LargeCache.Apply(Release)&&LargeCache.FindLogical(Missing)&&LargeCache.ActiveCount()==131072,
			"retained large logical closure did not recover after ordinary retirement");
		Check(RenderDirtyLimits{}.MaximumPublicationBytes==64*1024*1024&&MaximumRenderBlockGridPages==4096&&MaximumRenderTerrainChunks==4096,
			"logical calibration must preserve publication/ordinary budgets and the current Terrain display bound");
		std::cout<<"[Renderer:LogicalCapacityInventory] InstanceValueBytes="<<sizeof(RenderObjectCreate)
			<<" PrimitiveRangeBytes="<<sizeof(RenderPrimitiveMaterialState)<<" RecordBytes="<<sizeof(SDLInstanceRecord)
			<<" LogicalLimit="<<MaximumRenderLogicalBlockGridInstances<<" TileParts="<<MaximumRenderLogicalBlockGridTileParts
			<<" PublicationLimit="<<RenderDirtyLimits{}.MaximumPublicationBytes
			<<" DrawValuesAtLimit="<<131072*sizeof(RenderObjectCreate)
			<<" OneRangeBindingsAtLimit="<<131072*(sizeof(RenderObjectCreate)+sizeof(RenderPrimitiveMaterialState))<<'\n';
	}
	if (Failures) return 1;
	{
		SDLInstanceRecordCache Control(1.f), Bounded(1.f, true), Independent(1.f, true);
		RenderPublication Initial{.Id=300,.FullResync=true,.Frame=Frame()};
		for (std::uint32_t Slot=1;Slot<=50'000;++Slot) Initial.Creates.push_back(Create(Slot));
		Check(Control.Apply(Initial) && Bounded.Apply(Initial) && Independent.Apply(Initial), "independent consumers seed complete records");
		Control.MarkUploaded(); Bounded.MarkUploaded(); Independent.MarkUploaded();
		RenderPublication Fragmented{.Id=301,.BaseId=300,.Frame=Frame()};
		for (std::uint32_t Slot=1;Slot<=50'000;Slot+=100) Fragmented.Updates.push_back(Update(Slot,4.f));
		Check(Control.Apply(Fragmented) && Bounded.Apply(Fragmented), "fragmented delta admitted by both planners");
		const auto Plan=Bounded.PlanUpload();
		Check(Control.PlanUpload().Full && Control.PlanUpload().Bytes==11'200'000 && !Plan.Full &&
			Plan.Ranges.size()==500 && Plan.Bytes==112'000, "bounded direct plan avoids fragmented one-percent full fallback");
		for (const auto &Range:Plan.Ranges) for (std::uint32_t Slot=Range.First;Slot<Range.First+Range.Count;++Slot)
			Check(Control.Get(Slot) && Bounded.Get(Slot) && std::memcmp(Control.Get(Slot),Bounded.Get(Slot),sizeof(SDLInstanceRecord))==0,
				"direct planning changed packed bytes");
		Check(Independent.PlanUpload().Bytes==0, "one consumer cannot acknowledge or dirty another consumer");
		Check(Independent.Apply(Fragmented), "second consumer applies the same pending delta");
		Bounded.MarkUploaded();
		Check(Independent.PlanUpload().Bytes==112'000, "first acknowledgement cannot clear a second consumer's work");
		Independent.MarkUploaded();
		Check(Bounded.Apply(Fragmented) && Bounded.PlanUpload().Bytes==0, "bounded static/equal delta preserves zero uploads");
		Bounded.MarkFullUpload();
		Check(Bounded.PlanUpload().Full && Bounded.PlanUpload().Bytes==11'200'000, "bounded abort/recreation still requests complete recovery");
		Bounded.MarkUploaded();
		Fragmented.Updates.clear();
		for (std::uint32_t Slot=1;Slot<=50'000;Slot+=10) Fragmented.Updates.push_back(Update(Slot,8.f));
		Check(Bounded.Apply(Fragmented) && Bounded.PlanUpload().Full, "saturated direct command bound retains complete fallback");
		Bounded.MarkUploaded();
		RenderPublication Reuse{.Id=302,.BaseId=301,.Frame=Frame()};
		Reuse.Removes.push_back({{101,1}}); Reuse.Creates.push_back(Create(101,2));
		Check(Bounded.Apply(Reuse) && !Bounded.Find({101,1}) && Bounded.Find({101,2}) &&
			!Bounded.PlanUpload().Full && Bounded.PlanUpload().Bytes==sizeof(SDLInstanceRecord),
			"bounded dirty slots preserve sparse generation-safe reuse");
		Check(Bounded.Apply(Initial) && Bounded.PlanUpload().Full, "bounded full resync is complete after reuse");
	}
	for (const auto Dirty : {2048u,2049u,2500u,2501u}) {
		SDLInstanceRecordCache Boundary(1.f,true);
		const auto Count=Dirty<2500?131072u:10000u;
		RenderPublication Initial{.Id=400,.FullResync=true,.Frame=Frame()};
		for (std::uint32_t Slot=1;Slot<=Count;++Slot) Initial.Creates.push_back(Create(Slot));
		Check(Boundary.Apply(Initial), "boundary initialization failed"); Boundary.MarkUploaded();
		RenderPublication Delta{.Id=401,.BaseId=400,.Frame=Frame()};
		for (std::uint32_t Index=0;Index<Dirty;++Index) Delta.Updates.push_back(Update(1+(Dirty<2500?Index*63:Index),2.f));
		Check(Boundary.Apply(Delta), "boundary updates failed");
		const auto Plan=Boundary.PlanUpload();
		Check(Plan.Full==(Dirty==2049 || Dirty==2501), "range/quarter-density boundary selected the wrong fallback");
	}
	{
		SDLInstanceRecordCache Economic(1.f,true);
		RenderPublication Initial{.Id=500,.FullResync=true,.Frame=Frame()};
		for (std::uint32_t Slot=1;Slot<=10000;++Slot) Initial.Creates.push_back(Create(Slot));
		Check(Economic.Apply(Initial), "economic crossover initialization failed"); Economic.MarkUploaded();
		RenderPublication Delta{.Id=501,.BaseId=500,.Frame=Frame()};
		for (std::uint32_t Slot=1;Slot<=10000;Slot+=10) Delta.Updates.push_back(Update(Slot,2.f));
		Check(Economic.Apply(Delta) && Economic.PlanUpload().Full && Economic.PlanUpload().Bytes==2'240'000,
			"1000 fragmented copies with low aggregate savings must retain the measured full-copy control");
	}
	for (const auto Count : {9731u,9732u}) {
		SDLInstanceRecordCache EconomicBoundary(1.f,true);
		RenderPublication Initial{.Id=600,.FullResync=true,.Frame=Frame()};
		for (std::uint32_t Slot=1;Slot<=Count;++Slot) Initial.Creates.push_back(Create(Slot));
		Check(EconomicBoundary.Apply(Initial), "economic boundary initialization failed"); EconomicBoundary.MarkUploaded();
		RenderPublication Delta{.Id=601,.BaseId=600,.Frame=Frame()};
		for (std::uint32_t Index=0;Index<260;++Index) Delta.Updates.push_back(Update(1+Index*2,2.f));
		Check(EconomicBoundary.Apply(Delta), "economic boundary update failed");
		Check(EconomicBoundary.PlanUpload().Full==(Count==9731),
			"fragmented savings must admit equality and reject one record below the bounded threshold");
	}
	if (Failures) return 1;
	std::cout << "[Renderer:InstanceRecordTest] PASS\n";
}
