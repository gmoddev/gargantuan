// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/render/RenderVisibility.hpp"
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <chrono>
#include <iostream>
#include <random>
#include <string>
#include <string_view>

namespace {
	using namespace gargantuan;
	struct Object {
		ObjectId Id;
		glm::mat4 Model{1};
		RenderBounds Local{glm::vec3(-.5f),glm::vec3(.5f)};
		bool BoundsAvailable=true;
	};
	void Require(bool Value,const char *Message) { if (!Value) throw std::runtime_error(Message); }
	RenderClipPlanes Camera(glm::vec3 Position={0,0,0}, glm::vec3 Direction={0,0,-1}, bool Orthographic=false) {
		RenderCameraSnapshot Value;
		Value.ViewMatrix=glm::lookAtRH(Position,Position+Direction,glm::vec3(0,1,0));
		Value.ProjectionMatrix=Orthographic?glm::orthoRH_ZO(-20.f,20.f,-20.f,20.f,.1f,500.f):
			glm::perspectiveRH_ZO(glm::radians(60.f),16.f/9,.1f,500.f);
		return GetRenderClipPlanes(Value);
	}
	std::vector<ObjectId> Oracle(const std::vector<Object> &Objects,const RenderClipPlanes &Planes) {
		std::vector<ObjectId> Result;
		for (const auto &Value:Objects) if (!Value.BoundsAvailable || !OutsideRenderView(Planes,Value.Model,Value.Local))
			Result.push_back(Value.Id);
		return Result;
	}
	void CheckQuery(const RenderVisibilityIndex &Index,const std::vector<Object> &Objects,const RenderClipPlanes &Planes) {
		std::vector<RenderVisibilityIdentity> Candidates;
		RenderVisibilityStatistics Stats; Index.Query(Planes,Candidates,Stats);
		std::vector<ObjectId> Selected;
		std::size_t Previous=0; bool First=true;
		for (const auto &Candidate:Candidates) {
			Require(Candidate.Ordinal<Objects.size() && Objects[Candidate.Ordinal].Id==Candidate.Object,
				"query lost generation identity or caller-provided order");
			Require(First || Previous<Candidate.Ordinal,"candidate order is not strictly legacy-ordinal order");
			Previous=Candidate.Ordinal; First=false;
			const auto &Value=Objects[Candidate.Ordinal];
			if (!Value.BoundsAvailable || !OutsideRenderView(Planes,Value.Model,Value.Local)) Selected.push_back(Value.Id);
		}
		Require(Selected==Oracle(Objects,Planes),"indexed candidate discovery omitted linear-oracle geometry");
		Require(Stats.Candidates==Candidates.size() && Stats.RejectedObjects+Stats.Candidates==Objects.size(),
			"query counters do not reconcile to the indexed population");
	}
	void Populate(RenderVisibilityIndex &Index,const std::vector<Object> &Objects,bool Validate=true) {
		for (std::size_t I=0;I<Objects.size();++I) {
			const auto &Value=Objects[I];
			Index.Upsert(Value.Id,I,Value.BoundsAvailable?GetRenderVisibilityBounds(Value.Model,Value.Local):std::nullopt);
		}
		if (Validate) Require(Index.Verify(),"dynamic AABB tree consistency failed after population");
	}
	void CheckLifecycleAndConservatism() {
		std::mt19937 Random(0x3729);
		std::uniform_real_distribution<float> Position(-200.f,200.f), Angle(-3.f,3.f), Scale(-4.f,4.f);
		std::vector<Object> Objects;
		for (std::uint32_t I=0;I<1800;++I) {
			Object Value{.Id={I+1,1}};
			const auto X=Position(Random),Y=Position(Random),Z=Position(Random);
			Value.Model=glm::translate(glm::mat4(1),{X,Y,Z});
			Value.Model=glm::rotate(Value.Model,Angle(Random),glm::normalize(glm::vec3(1,2,3)));
			Value.Model=glm::scale(Value.Model,{Scale(Random),Scale(Random),Scale(Random)});
			Objects.push_back(Value);
		}
		Objects[0].Model=glm::translate(glm::mat4(1),{0,0,-.1f});
		Objects[1].Model=glm::translate(glm::mat4(1),{0,0,.05f});
		Objects[2].BoundsAvailable=false;
		Objects[3].Model[0].w=.5f; // unsupported affine metadata must remain a candidate
		Objects[4].Model[3].x=2000000; // supported linear oracle, intentionally unindexed world range
		Objects[5].Model[0].x=1000000; Objects[5].Local={{999999,-1,-1},{1000000,1,1}};
		std::reverse(Objects.begin(),Objects.end()); // insertion/tree order must not replace legacy order
		RenderVisibilityIndex Index; Populate(Index,Objects);
		for (unsigned View=0;View<18;++View)
			CheckQuery(Index,Objects,Camera({float(View)*3,0,0},glm::normalize(glm::vec3(float(View%3)-1,0,-2)),View%3==0));
		for (unsigned Round=0;Round<4;++Round) {
			for (std::size_t I=Round;I<Objects.size();I+=17) {
				Objects[I].Model[3].x+=37; Objects[I].Model[3].z-=19;
				Objects[I].Local.Maximum+=glm::vec3(.25f);
			}
			Populate(Index,Objects); CheckQuery(Index,Objects,Camera());
		}
		for (std::size_t I=Objects.size();I>0;--I) if (I%3==0) { Index.Remove(Objects[I-1].Id); Objects.erase(Objects.begin()+I-1); }
		for (std::size_t I=0;I<Objects.size();++I) Index.SetOrdinal(Objects[I].Id,I);
		Require(Index.Verify(),"tree consistency failed after incremental removals"); CheckQuery(Index,Objects,Camera());
		for (std::size_t I=0;I<Objects.size();I+=29) {
			const auto Previous=Objects[I].Id; Index.Remove(Previous); ++Objects[I].Id.Generation;
			Index.Upsert(Objects[I].Id,I,Objects[I].BoundsAvailable?GetRenderVisibilityBounds(Objects[I].Model,Objects[I].Local):std::nullopt);
		}
		Require(Index.Verify(),"generation replacement broke free-node reuse"); CheckQuery(Index,Objects,Camera());
		Objects[0].BoundsAvailable=false; Index.Upsert(Objects[0].Id,0,std::nullopt);
		Objects[1].BoundsAvailable=true; Objects[1].Model=glm::mat4(1);
		Index.Upsert(Objects[1].Id,1,GetRenderVisibilityBounds(Objects[1].Model,Objects[1].Local));
		Require(Index.Verify(),"known/unknown transition broke fallback ownership"); CheckQuery(Index,Objects,Camera());
		for (auto &Value:Objects) { Value.Model[3]+=glm::vec4(900000,2000,-900000,0); }
		Populate(Index,Objects); CheckQuery(Index,Objects,Camera({900000,2000,-900000}));
		auto Invalid=Camera(); Invalid[0].x=std::numeric_limits<float>::quiet_NaN();
		CheckQuery(Index,Objects,Invalid);
		auto Overflow=Camera(); for (auto &Plane:Overflow) Plane*=1e35f;
		CheckQuery(Index,Objects,Overflow);
		Index.Clear(); Require(Index.Size()==0 && Index.Verify(),"clear retained live spatial identities");
		std::vector<RenderVisibilityIdentity> Empty; RenderVisibilityStatistics Stats;
		Index.Query(Camera(),Empty,Stats); Require(Empty.empty() && Stats.IndexedObjects==0,"empty query returned retired IDs");
	}
	void CheckInvalidAndDegenerate() {
		RenderVisibilityIndex Index;
		const RenderVisibilityBounds Invalid{{1,0,0},{-1,0,0}};
		Index.Upsert({1,1},0,Invalid);
		RenderBroadClipPlanes FarAway{}; FarAway[0]={1,0,0,-1000000000};
		std::vector<RenderVisibilityIdentity> Candidates; RenderVisibilityStatistics Stats;
		Index.Query(FarAway,Candidates,Stats);
		Require(Candidates.size()==1 && Stats.UnknownBounds==1,"invalid bounds became an empty spatial result");
		bool Rejected=false; try { Index.Upsert({},1,std::nullopt); } catch (const std::invalid_argument &) { Rejected=true; }
		Require(Rejected && Index.Size()==1 && Index.Verify(),"invalid identity changed the live index");
		Index.Remove({1,2}); Require(Index.Size()==1,"stale generation removed the current spatial object");
		for (std::uint32_t I=2;I<2000;++I) Index.Upsert({I,1},I-1,RenderVisibilityBounds{{-1,-1,-10},{1,1,-9}});
		Index.Upsert({2,1},1,RenderVisibilityBounds{{-1,-1,-10},{1,1,-9}},{},false);
		Require(Index.Verify(),"overlapping/zero-area insertion unbalanced tree ownership");
		Index.Query(RenderBroadClipPlanes{},Candidates,Stats);
		Require(Candidates.size()==1999 && Stats.ActiveObjects==1998 && Stats.ActiveCandidates==1998,
			"camera-inactive entries must remain raw candidates without active-cull credit");
		Index.Query(FarAway,Candidates,Stats);
		Require(Candidates.size()==1 && Stats.ActiveRejectedObjects==1997 && Stats.RejectedObjects==1998,
			"broad rejection counters incorrectly include hidden objects as camera-active");
	}
	void CheckTranslationRetention() {
		std::vector<Object> Objects;
		for (std::uint32_t I=0;I<40;++I) {
			Object Value{.Id={I+1,7}};
			Value.Model=glm::translate(glm::mat4(1),glm::vec3(float(I%5)*7-14,0,-5-float(I)));
			Value.Model=glm::scale(Value.Model,glm::vec3(I%2?-2.f:1.f,.5f,3.f));
			Objects.push_back(Value);
		}
		Objects[1].Model[3]={900000,2000,-900000,1};
		Objects[2].Model[0].x=1000000;
		Objects[2].Local={{999999,-1,-1},{1000000,1,1}}; // cancellation/product-domain control
		RenderVisibilityIndex Fast,Full;
		for (std::size_t I=0;I<Objects.size();++I) {
			const auto &Value=Objects[I];
			Fast.UpsertTransformed(Value.Id,Value.Model,&Value.Local);
			Full.UpsertTransformed(Value.Id,Value.Model,&Value.Local);
			Fast.SetOrdinal(Value.Id,I); Full.SetOrdinal(Value.Id,I);
		}
		std::uint64_t Hits=0,Fallbacks=0;
		for (unsigned Round=0;Round<80;++Round) {
			for (std::size_t I=0;I<Objects.size();++I) {
				auto &Value=Objects[I];
				Value.Model[3].y+=.01f; // repeated increments must eventually leave the anchored allowance
				const bool Active=(I+Round)%3!=0;
				if (Fast.TryRetainTranslation(Value.Id,glm::vec3(Value.Model[3]),Active)) ++Hits;
				else { ++Fallbacks; Fast.UpsertTransformed(Value.Id,Value.Model,&Value.Local,{},Active); }
				Full.UpsertTransformed(Value.Id,Value.Model,&Value.Local,{},Active);
			}
			Require(Fast.Verify() && Full.Verify(),"translation maintenance broke tree/active ownership");
			for (const auto &Planes : {Camera(),Camera({15,0,0}),Camera({900000,2000,-900000}),Camera({},glm::vec3(0,0,-1),true)}) {
				CheckQuery(Fast,Objects,Planes);
				std::vector<RenderVisibilityIdentity> A,B; RenderVisibilityStatistics SA,SB;
				Fast.Query(Planes,A,SA); Full.Query(Planes,B,SB);
				Require(A.size()==B.size() && std::equal(A.begin(),A.end(),B.begin(),[](const auto &X,const auto &Y) {
					return X.Object==Y.Object && X.Ordinal==Y.Ordinal;
				}),"translation shortcut changed the retained-fat candidate inventory");
				Require(SA.ActiveCandidates==SB.ActiveCandidates,"translation shortcut lost active metadata changes");
			}
		}
		const auto Stats=Fast.GetStatistics();
		Require(Hits>0 && Fallbacks>0 && Stats.TranslationRetained==Hits &&
			Stats.FullBoundsCalculations==Objects.size()+Fallbacks && Stats.TranslationAttempts==Hits+Fallbacks,
			"translation/full-bounds counters do not describe actual executed work");
		const auto Id=Objects.front().Id;
		Require(!Fast.TryRetainTranslation({Id.Slot,Id.Generation+1},{0,0,0},true),"stale generation reused a translation witness");
		Require(!Fast.TryRetainTranslation(Id,{2000000,0,0},true),"unsupported translation reused bounded metadata");
		Require(!Fast.TryRetainTranslation(Id,{std::numeric_limits<float>::quiet_NaN(),0,0},true),"nonfinite translation reused bounded metadata");
		Fast.Upsert(Id,0,std::nullopt);
		Require(!Fast.TryRetainTranslation(Id,{0,0,0},true),"unknown transition retained an old translation witness");
		Fast.Remove(Id); Fast.UpsertTransformed({Id.Slot,Id.Generation+1},glm::mat4(1),&Objects.front().Local);
		Require(!Fast.TryRetainTranslation(Id,{0,0,0},true),"generation replacement retained the old translation witness");
		for (const float Sign : {-1.f,1.f}) {
			RenderVisibilityIndex Boundary;
			auto Model=glm::translate(glm::mat4(1),glm::vec3(Sign*999999.9375f,0,-10));
			Boundary.UpsertTransformed(Id,Model,&Objects.front().Local);
			Model[3].x=Sign*1000000;
			Require(Boundary.TryRetainTranslation(Id,glm::vec3(Model[3]),true),"supported translation endpoint unnecessarily loses its witness");
			Model[3].x=std::nextafter(Model[3].x,Sign*std::numeric_limits<float>::infinity());
			Require(!Boundary.TryRetainTranslation(Id,glm::vec3(Model[3]),true),"fat slack crossed the supported coordinate domain");
			Boundary.UpsertTransformed(Id,Model,&Objects.front().Local);
			Require(Boundary.GetStatistics().UnknownBounds==1,"cross-domain translation inherited stale Known metadata");
		}
	}
	void Scaling(bool Full, bool Crossover=false, std::optional<std::size_t> OnlyCount={},
		std::optional<unsigned> OnlyLayout={}, std::optional<unsigned> OnlyVisible={}) {
		using Clock=std::chrono::steady_clock;
		std::cout<<"Count,VisibleFractionOrFixed,Layout,Changed,Motion,BuildNs,UpdateNs,QueryNs,OracleNs,NodesVisited,BroadPlaneTests,Candidates,Selected,CapacityBytes,ReinsertionsTotal,BoundsPolicy,FullBoundsDelta,TranslationAttemptsDelta,TranslationRetainedDelta,SelectedOrderHash\n";
		const auto Counts=Crossover?(Full?std::vector<std::size_t>{1000,10000,50000,100000}:std::vector<std::size_t>{1000}):
			(Full?std::vector<std::size_t>{100,1000,10000,50000,100000}:std::vector<std::size_t>{100,1000});
		for (const std::size_t Count : Counts)
		for (const unsigned Visible : std::vector<unsigned>{100,50,10,1,0,101})
		for (const unsigned Layout : std::vector<unsigned>{0,1,2,3})
		for (const bool Shortcut : (Crossover?std::vector<bool>{false,true}:std::vector<bool>{false})) {
			if ((OnlyCount && Count!=*OnlyCount) || (OnlyLayout && Layout!=*OnlyLayout) || (OnlyVisible && Visible!=*OnlyVisible)) continue;
			std::vector<Object> Objects; Objects.reserve(Count);
			for (std::size_t I=0;I<Count;++I) {
				Object Value{.Id={static_cast<std::uint32_t>(I+1),1}};
				const bool InView=I<(Visible==101?std::min(std::size_t(100),Count):Count*Visible/100);
				const float X=InView?(Layout==1?(float(I%23)-11)*.3f:0):
					Layout==0?1000+float(I)*10:Layout==1?1000+float(I%100):Layout==2?1000+float(I%4)*20:1000;
				const float Y=Layout==3?0:Layout==1?(float((I/23)%11)-5)*.3f:(float(I%7)-3)*.3f;
				Value.Model=glm::translate(glm::mat4(1),glm::vec3(X,Y,-10-float(I%23)*.3f));
				Objects.push_back(Value);
			}
			RenderVisibilityIndex Index;
			const auto BuildStart=Clock::now();
			if (Crossover) for (std::size_t I=0;I<Objects.size();++I) {
				Index.UpsertTransformed(Objects[I].Id,Objects[I].Model,&Objects[I].Local); Index.SetOrdinal(Objects[I].Id,I);
			} else Populate(Index,Objects,false);
			const auto Built=Clock::now();
			Require(Index.Verify(),"scaling population failed structural consistency");
			const auto Planes=Camera();
			std::vector<RenderVisibilityIdentity> Candidates;
			const auto Changes=Crossover?std::vector<std::size_t>{0,Count/100,Count*5/100,Count/10,Count/4,Count/2,Count}:
				std::vector<std::size_t>{0,std::max(std::size_t(1),Count/100),Count};
			for (const auto Changed : Changes) {
			for (const float Motion : {.01f,1.f}) {
				const auto Before=Index.GetStatistics();
				const auto UpdateStart=Clock::now();
				for (std::size_t I=0;I<Changed;++I) { Objects[I].Model[3].y+=Motion;
					if (Crossover) {
						if (!Shortcut || !Index.TryRetainTranslation(Objects[I].Id,glm::vec3(Objects[I].Model[3]),true))
							Index.UpsertTransformed(Objects[I].Id,Objects[I].Model,&Objects[I].Local);
					} else Index.Upsert(Objects[I].Id,I,GetRenderVisibilityBounds(Objects[I].Model,Objects[I].Local)); }
				const auto Updated=Clock::now();
				RenderVisibilityStatistics Stats;
				const auto QueryStart=Clock::now(); Index.Query(Planes,Candidates,Stats); const auto Queried=Clock::now();
				const auto Expected=Oracle(Objects,Planes); const auto Oracled=Clock::now();
				CheckQuery(Index,Objects,Planes);
				std::uint64_t OrderHash=14695981039346656037ull;
				for (const auto Object:Expected) { OrderHash=(OrderHash^Object.Slot)*1099511628211ull;
					OrderHash=(OrderHash^Object.Generation)*1099511628211ull; }
				const auto Ns=[](auto A,auto B){return std::chrono::duration_cast<std::chrono::nanoseconds>(B-A).count();};
				std::cout<<Count<<','<<(Visible==101?"fixed100":std::to_string(Visible))<<','
					<<std::array{"sparse","dense","clustered","overlap"}[Layout]<<','<<Changed<<','<<Motion<<','<<Ns(BuildStart,Built)
					<<','<<Ns(UpdateStart,Updated)<<','<<Ns(QueryStart,Queried)<<','<<Ns(Queried,Oracled)<<','<<Stats.NodesVisited
					<<','<<Stats.BroadPlaneTests<<','<<Stats.Candidates<<','<<Expected.size()<<','<<Stats.CapacityBytes<<','<<Stats.Reinsertions
					<<','<<(Shortcut?"AnchoredTranslation":Crossover?"FullTransformed":"LegacyWorldBounds")
					<<','<<Stats.FullBoundsCalculations-Before.FullBoundsCalculations<<','<<Stats.TranslationAttempts-Before.TranslationAttempts
					<<','<<Stats.TranslationRetained-Before.TranslationRetained<<','<<OrderHash<<'\n';
			}
			}
		}
	}
}
int main(int Count,char **Arguments) try {
	CheckLifecycleAndConservatism(); CheckInvalidAndDegenerate(); CheckTranslationRetention();
	if (Count>1 && std::string_view(Arguments[1])=="--scaling") Scaling(true);
	if (Count>1 && (std::string_view(Arguments[1])=="--crossover" || std::string_view(Arguments[1])=="--crossover-quick")) {
		std::optional<std::size_t> OnlyCount; std::optional<unsigned> OnlyLayout,OnlyVisible;
		for (int I=2;I<Count;++I) {
			const std::string_view Argument=Arguments[I];
			if (Argument.starts_with("--count=")) {
				const auto Value=Argument.substr(8);
				Require(Value=="1000" || Value=="10000" || Value=="50000" || Value=="100000","unsupported crossover count");
				OnlyCount=std::stoull(std::string(Value));
			} else if (Argument.starts_with("--layout=")) {
				const auto Value=Argument.substr(9);
				OnlyLayout.reset();
				for (unsigned Layout=0;Layout<4;++Layout) if (Value==std::array{"sparse","dense","clustered","overlap"}[Layout]) OnlyLayout=Layout;
				Require(OnlyLayout.has_value(),"unsupported crossover layout");
			} else if (Argument.starts_with("--visible=")) {
				const auto Value=Argument.substr(10);
				Require(Value=="0" || Value=="1" || Value=="10" || Value=="50" || Value=="100" || Value=="fixed100","unsupported visible fraction");
				OnlyVisible=Value=="fixed100"?101:static_cast<unsigned>(std::stoul(std::string(Value)));
			} else throw std::invalid_argument("[Renderer:Visibility] Unknown crossover argument");
		}
		Require(!OnlyCount || std::string_view(Arguments[1])=="--crossover" || *OnlyCount==1000,"quick crossover supports only1000 objects");
		Scaling(std::string_view(Arguments[1])=="--crossover",true,OnlyCount,OnlyLayout,OnlyVisible);
	}
	std::cout<<"[Renderer:Visibility] Lifecycle, conservative oracle parity, ordering and fallback passed\n";
	return 0;
} catch (const std::exception &Error) { std::cerr<<"[Renderer:Visibility] "<<Error.what()<<'\n'; return 1; }
