// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
// Draft: parent owns installation into tests/, CMake and native execution.
#include "render/sdl/SDLShadowVisibility.hpp"
#include "render/sdl/SDLShadowCasterCoverage.hpp"
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <algorithm>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>

namespace {
	using namespace gargantuan;
	constexpr ObjectId GpuRig{60001,1}, CpuRig{60002,1};
	constexpr RenderMeshIdentity Source{70001,1}, Posed{70002,1};
	void Require(bool Value,const std::string &Message) { if (!Value) throw std::runtime_error(Message); }
	RenderItem Item(ObjectId Object,glm::vec3 Position) {
		RenderItem Value{.Object=Object};
		Value.ModelMatrix=glm::translate(glm::mat4(1),Position);
		Value.InverseModelMatrix=glm::inverse(Value.ModelMatrix);
		return Value;
	}
	RenderPublication Scene(glm::vec3 Origin={},std::uint32_t Count=1536) {
		RenderPublication Value{.Id=1,.FullResync=true,.Frame={.ViewportWidth=64,.ViewportHeight=64}};
		Value.Frame.Camera.ProjectionMatrix=glm::perspectiveRH_ZO(glm::radians(60.f),1.f,.1f,1000.f);
		Value.Frame.Camera.ViewMatrix=glm::translate(glm::mat4(1),-Origin);
		Value.Frame.Camera.ViewProjectionMatrix=Value.Frame.Camera.ProjectionMatrix*Value.Frame.Camera.ViewMatrix;
		std::mt19937 Random(0x527);
		std::uniform_real_distribution<float> X(-200,200),Y(-80,80),Z(-250,250),Angle(-3,3);
		for (std::uint32_t I=1;I<=Count;++I) {
			const float PX=X(Random),PY=Y(Random),PZ=Z(Random);
			auto Object=RenderObjectCreate{.Item=Item({I,1},Origin+glm::vec3(PX,PY,PZ))};
			Object.Item.ModelMatrix=glm::rotate(Object.Item.ModelMatrix,Angle(Random),glm::normalize(glm::vec3(1,2,3)));
			Object.Item.ModelMatrix=glm::scale(Object.Item.ModelMatrix,{I%2?1.f:-2.f,.5f,1.5f});
			if (I%17==0) Object.Item.ModelMatrix[1].x+=.2f; // affine shear
			Object.Item.InverseModelMatrix=glm::inverse(Object.Item.ModelMatrix);
			Value.Creates.push_back(Object);
		}
		const auto Place=[&](std::size_t Index,glm::vec3 Position) { Value.Creates.at(Index).Item=Item({std::uint32_t(Index+1),1},Origin+Position); };
		Place(0,{0,0,-10}); Place(1,{100,0,-10}); Place(2,{0,0,-10});
		Value.Creates[2].Item.Color.a=0; // solid alpha-zero casters are not camera candidates
		Place(3,{0,0,-50000}); // depth is intentionally outside the receiver split
		Place(4,{0,0,-10}); Value.Creates[4].Item.ModelMatrix[0].w=.125f;
		Value.Creates[4].Item.InverseModelMatrix=glm::inverse(Value.Creates[4].Item.ModelMatrix);
		Place(5,{2000000,0,-10}); // untrusted index range stays unknown
		Place(6,{0,0,0}); Place(7,{0,0,20}); Place(8,{1000,0,20});
		Place(9,{10.6f,0,-10}); // tests the resolution-dependent footprint guard
		Place(10,{0,0,-10}); Value.Creates[10].Visible=false;
		Place(11,{16,0,-10}); // cancellation witness for a large light-plane coefficient
		auto Vertices=std::make_shared<const std::vector<RenderVertex>>(
			std::initializer_list<RenderVertex>{{{-.5f,-.5f,0}},{{.5f,-.5f,0}},{{0,.5f,0}}});
		auto Indices=std::make_shared<const std::vector<std::uint32_t>>(std::initializer_list<std::uint32_t>{0,1,2});
		auto Influences=std::make_shared<std::vector<RenderSkinInfluence>>(3);
		for (auto &Influence:*Influences) Influence.Weights={1,0,0,0};
		RenderSkeletonIdentity Skeleton; Skeleton.Bytes[0]=1;
		const RenderBounds Bounds{glm::vec3(-.5f),glm::vec3(.5f)};
		Value.MeshCreates.push_back({Source,1,1,Vertices,Indices,Bounds,Influences,Skeleton,1});
		Value.MeshCreates.push_back({Posed,1,1,Vertices,Indices,Bounds});
		auto Palette=std::make_shared<const std::vector<RenderSkinPaletteEntry>>(1);
		for (const auto Mode:{RenderAnimationSkinningMode::GpuPalette,RenderAnimationSkinningMode::CpuFallback}) {
			const bool Cpu=Mode==RenderAnimationSkinningMode::CpuFallback;
			const auto Object=Cpu?CpuRig:GpuRig;
			Value.Creates.push_back({.Item=Item(Object,Origin+glm::vec3(600,0,-10)),.Mesh=Cpu?Posed:Source});
			Value.AnimationPoseUpdates.push_back({.Object=Object,.SourceMesh=Source,.PosedMesh=Cpu?Posed:RenderMeshIdentity{},
				.PoseRevision=1,.Palette={Skeleton,Palette},.Mode=Mode});
		}
		return Value;
	}
	glm::mat4 Light(bool Perspective,glm::vec3 Position={},glm::vec3 Direction={0,0,-1}) {
		const auto Projection=Perspective?glm::perspectiveRH_ZO(glm::radians(55.f),1.f,.1f,100.f):
			glm::orthoRH_ZO(-10.f,10.f,-10.f,10.f,.1f,100.f);
		return Projection*glm::lookAtRH(Position,Position+Direction,glm::vec3(0,1,0));
	}
	std::size_t CheckSuperset(RenderProjection &Projection,SDLShadowVisibilityQuery &Query,const glm::mat4 &Matrix,
		std::uint32_t Resolution,glm::vec3 Origin,const std::string &Case) {
		const bool Indexed=QuerySDLShadowVisibility(Projection,Matrix,Resolution,Origin,Query,RenderVisibilityMode::Indexed);
		if (glm::any(glm::greaterThan(glm::abs(Origin),glm::vec3(1e6f)))) {
			Require(!Indexed && Query.Candidates.empty() && Query.Queries==0,
				Case+": extreme relative-origin input must select the unchanged linear shadow scan before any index query");
			return Projection.GetSize(); // unchanged linear discovery visits the full ordinary population
		}
		Require(Indexed,
			Case+": valid forced-indexed light query fell back");
		const auto &Order=Projection.GetCompactTraversal();
		std::vector<ObjectId> Expected,Actual;
		for (const auto &Record:Order)
			if (SDLShadowCasterMayAffect(Projection,Record.Projected->Item,Record.Projected->Mesh,Matrix,Resolution,Origin))
				Expected.push_back(Record.Object);
		std::size_t Previous=0; bool First=true;
		for (const auto &Candidate:Query.Candidates) {
			Require(Candidate.Ordinal<Order.size() && Candidate.Traversal.Object==Order[Candidate.Ordinal].Object &&
				Candidate.Traversal.Projected==&Projection.GetObjects().at(Candidate.Traversal.Object),
				Case+": light candidate lost original ordinal, generation or projection ownership");
			Require(First || Previous<Candidate.Ordinal,Case+": light union changed order or duplicated an ordinal");
			Previous=Candidate.Ordinal; First=false;
			const auto &Object=*Candidate.Traversal.Projected;
			if (SDLShadowCasterMayAffect(Projection,Object.Item,Object.Mesh,Matrix,Resolution,Origin)) Actual.push_back(Object.Item.Object);
		}
		Require(Actual==Expected,Case+": candidate query omitted geometry retained by the actual shadow oracle");
		Require(Query.Candidates.size()<=Projection.GetSize(),Case+": union exceeded the ordinary population bound");
		for (const auto &[Object,Pose]:Projection.GetAnimationPoses()) {
			(void)Pose;
			Require(std::ranges::any_of(Query.Candidates,[&](const auto &Candidate){return Candidate.Traversal.Object==Object;}),
				Case+": camera bounds removed an unconditional shadow-oracle rig");
		}
		Require(QuerySDLShadowVisibility(Projection,Matrix,Resolution,Origin,Query,RenderVisibilityMode::Indexed),
			Case+": repeated light query unexpectedly fell back");
		const auto Capacity=Query.CapacityBytes(); // warm both union swap buffers first
		Require(QuerySDLShadowVisibility(Projection,Matrix,Resolution,Origin,Query,RenderVisibilityMode::Indexed) &&
			Query.CapacityBytes()==Capacity,Case+": identical warmed light query grew caller scratch");
		return Query.Candidates.size();
	}
	void CheckMatrixAndOriginCoverage() {
		SDLShadowVisibilityQuery Query;
		for (const glm::vec3 Origin:{glm::vec3(0),glm::vec3(900000,2000,-900000),glm::vec3(1e12f,2e11f,-1e12f)}) {
			RenderProjection Projection; const auto Initial=Scene(Origin); (void)Projection.Apply(Initial);
			for (const bool Perspective:{false,true}) for (const unsigned Resolution:{0u,1u,64u,2048u})
			for (const glm::vec3 Position:{glm::vec3(0),glm::vec3(100,0,0),glm::vec3(0,0,20)}) {
				const auto Name=std::string(Perspective?"perspective":"ortho")+"/resolution="+std::to_string(Resolution)+
					"/origin="+std::to_string(Origin.x)+"/lightx="+std::to_string(Position.x);
				CheckSuperset(Projection,Query,Light(Perspective,Position),Resolution,Origin,Name);
			}
			CheckSuperset(Projection,Query,Light(true,{},glm::normalize(glm::vec3(1,.25f,-1))),512,Origin,"oblique spot");
			CheckSuperset(Projection,Query,Light(false,{},glm::normalize(glm::vec3(1,.25f,-1))),512,Origin,"oblique orthographic");
			CheckSuperset(Projection,Query,Light(true)*1e35f,64,Origin,"huge finite plane coefficients");
			CheckSuperset(Projection,Query,Light(false)*1e-30f,64,Origin,"tiny positive constant W");
			auto Cancellation=Light(false); Cancellation[0][0]=1e12f; Cancellation[3][0]=-16e12f;
			CheckSuperset(Projection,Query,Cancellation,2048,Origin,"large-coefficient relative/world cancellation");
			if (Origin==glm::vec3(0)) {
				Require(CheckSuperset(Projection,Query,Light(false),2048,Origin,"selective ordinary light")<Projection.GetSize()/2,
					"selective light fixture must exercise actual broad rejection");
				const auto &OffCamera=Projection.GetObjects().at({2,1});
				Require(OutsideRenderView(GetRenderClipPlanes(Initial.Frame.Camera),OffCamera.Item.ModelMatrix,
					RenderBounds{glm::vec3(-.5f),glm::vec3(.5f)}),"off-camera shadow witness must be outside camera");
				CheckSuperset(Projection,Query,Light(false,{100,0,0}),2048,Origin,"off-camera light witness");
				Require(std::ranges::any_of(Query.Candidates,[](const auto &C){return C.Traversal.Object==ObjectId{2,1};}),
					"camera-invisible caster was not discovered by its independent light");
				CheckSuperset(Projection,Query,Light(false),2048,Origin,"alpha-zero raw witness");
				Require(std::ranges::any_of(Query.Candidates,[](const auto &C){return C.Traversal.Object==ObjectId{3,1};}),
					"solid alpha-zero caster lost its independent shadow eligibility");
			}
		}
	}
	void CheckExtremeOriginCancellation() {
		// CPU conservative-oracle regression; no native pixel/GPU defect is
		// asserted. Keep the object itself SMALL/known to the world index while
		// the independent light origin is huge, otherwise an unknown object bound
		// would mask the algebraic rearrangement gap.
		RenderProjection Projection;
		RenderPublication Initial{.Id=1,.FullResync=true,.Frame={.ViewportWidth=64,.ViewportHeight=64}};
		Initial.Creates.push_back({.Item=Item({1,1},{100,0,0})}); (void)Projection.Apply(Initial);
		const auto &Object=Projection.GetObjects().at({1,1});
		Require(GetRenderVisibilityBounds(Object.Item.ModelMatrix,RenderBounds{glm::vec3(-.5f),glm::vec3(.5f)}).has_value(),
			"extreme-origin regression must retain a known small world bound");
		glm::mat4 Rows(0);
		Rows[0]={.125f,-.125f,0,0}; Rows[1]={0,0,.125f,0};
		Rows[2]={.01f,.01f,0,0}; Rows[3]={0,0,0,1};
		const auto Matrix=glm::transpose(Rows);
		SDLShadowVisibilityQuery Query;
		for (const float Magnitude:{1e12f,1e30f}) {
			const glm::vec3 Origin{Magnitude,Magnitude,0};
			if (Magnitude==1e30f)
				Require(SDLShadowCasterMayAffect(Projection,Object.Item,Object.Mesh,Matrix,2048,Origin),
					"huge-origin constructor must actually be retained by the original relative-model shadow oracle");
			Require(!QuerySDLShadowVisibility(Projection,Matrix,2048,Origin,Query,RenderVisibilityMode::Indexed) &&
				Query.Candidates.empty() && Query.Queries==0,
				"known-small-model huge-origin cancellation must fall back before broad index rejection");
		}
	}
	void CheckLifecycleAndFallback() {
		RenderProjection Projection; auto Initial=Scene(); (void)Projection.Apply(Initial);
		SDLShadowVisibilityQuery Query;
		Require(!Projection.GetIndexedVisibilityCandidate(CpuRig),"cold ordinal lookup must not silently build an index");
		CheckSuperset(Projection,Query,Light(false),512,{},"initial lifecycle");
		Require(Projection.GetIndexedVisibilityCandidate(CpuRig).has_value(),"prepared rig identity must resolve without a scan");
		RenderPublication Delta{.Id=2,.BaseId=1,.Frame=Initial.Frame};
		for (unsigned I=1;I<=16;++I) {
			const auto &Current=Projection.GetObjects().at({I,1}); auto Changed=Current.Item;
			Changed.ModelMatrix[3].x+=100; Changed.InverseModelMatrix=glm::inverse(Changed.ModelMatrix);
			Delta.Updates.push_back({Changed.Object,RenderUpdateDomain::Transform,Changed,Current.Mesh,Current.Material,Current.Visible});
		}
		Delta.Removes.push_back({{20,1}});
		auto Replacement=Initial.Creates[19]; Replacement.Item.Object.Generation=2; Delta.Creates.push_back(Replacement);
		Delta.AnimationPoseUpdates=Initial.AnimationPoseUpdates;
		for (auto &Pose:Delta.AnimationPoseUpdates) Pose.PoseRevision=2;
		(void)Projection.Apply(Delta);
		Require(!Projection.GetIndexedVisibilityCandidate({20,1}),"stale generation must not resolve through its replacement ordinal");
		Require(!Projection.GetIndexedVisibilityCandidate({20,2}),"dirty structural order must not resolve a new ordinal before query refresh");
		CheckSuperset(Projection,Query,Light(true),512,{},"motion/pose/generation updates");
		Require(Projection.GetIndexedVisibilityCandidate({20,2}).has_value(),"refreshed replacement must acquire its current ordinal");
		RenderPublication RemovePose{.Id=3,.BaseId=2,.Frame=Initial.Frame}; RemovePose.AnimationPoseRemoves.push_back({CpuRig});
		(void)Projection.Apply(RemovePose); CheckSuperset(Projection,Query,Light(false),512,{},"CPU pose removal");
		Require(!std::ranges::any_of(Query.Candidates,[](const auto &C){return C.Traversal.Object==CpuRig;}),
			"removed CPU pose must stop receiving unconditional shadow-oracle admission");
		RenderPublication RestorePose{.Id=4,.BaseId=3,.Frame=Initial.Frame}; RestorePose.AnimationPoseUpdates.push_back(Initial.AnimationPoseUpdates[1]);
		(void)Projection.Apply(RestorePose); CheckSuperset(Projection,Query,Light(false),512,{},"CPU pose restore");
		Initial.Id=10; (void)Projection.Apply(Initial); CheckSuperset(Projection,Query,Light(true),512,{},"full resync");
		Require(!QuerySDLShadowVisibility(Projection,Light(false),512,{},Query,RenderVisibilityMode::Linear) && Query.Candidates.empty(),
			"linear control must request the unchanged shadow scan");
		auto Invalid=Light(true); Invalid[0].x=std::numeric_limits<float>::quiet_NaN();
		Require(!QuerySDLShadowVisibility(Projection,Invalid,512,{},Query,RenderVisibilityMode::Indexed) && Query.Candidates.empty(),
			"nonfinite light transform must fail to the old scan");
		Require(!QuerySDLShadowVisibility(Projection,Light(true),512,{std::numeric_limits<float>::infinity(),0,0},Query,RenderVisibilityMode::Indexed),
			"nonfinite light origin must fail to the old scan");
		auto NoPositiveW=glm::mat4(1); NoPositiveW[3].w=0;
		Require(!QuerySDLShadowVisibility(Projection,NoPositiveW,512,{},Query,RenderVisibilityMode::Indexed),
			"nonpositive constant W must retain conservative linear behavior");
		Projection.Clear();
		CheckSuperset(Projection,Query,Light(false),512,{},"cleared projection");
		RenderProjection Small; (void)Small.Apply(Scene({},32));
		Require(!QuerySDLShadowVisibility(Small,Light(false),512,{},Query,RenderVisibilityMode::Automatic),
			"small automatic shadow scenes preserve the linear control");
	}
	void CheckMissingMetadataDefense() {
		// Publication validation forbids an ordinary binding whose mesh is missing.
		// Exercise the actual oracle's defensive result and the index's explicit
		// unknown-bound carrier separately, without forging an authoritative map.
		RenderProjection Empty; const auto Missing=Item({1,1},{1000,0,-10});
		Require(SDLShadowCasterMayAffect(Empty,Missing,RenderMeshIdentity{99,1},Light(false),512),
			"missing mesh metadata must conservatively remain an oracle candidate");
		RenderVisibilityIndex Unknown; Unknown.Upsert(Missing.Object,0,std::nullopt,RenderMeshIdentity{99,1});
		RenderBroadClipPlanes Far{}; Far[0]={1,0,0,-1e12};
		std::vector<RenderVisibilityIdentity> Candidates; RenderVisibilityStatistics Stats; Unknown.Query(Far,Candidates,Stats);
		Require(Candidates.size()==1 && Candidates[0].Object==Missing.Object,"missing-bound carrier was spatially rejected");
		RenderPublication Invalid{.Id=1,.FullResync=true,.Frame={.ViewportWidth=64,.ViewportHeight=64}};
		Invalid.Creates.push_back({.Item=Missing,.Mesh=RenderMeshIdentity{99,1}});
		bool Rejected=false; try {(void)Empty.Apply(Invalid);} catch (const std::invalid_argument &) {Rejected=true;}
		Require(Rejected && Empty.GetSize()==0,"missing mesh binding must remain rejected at publication validation");
	}
}
int main() try {
	CheckMatrixAndOriginCoverage(); CheckExtremeOriginCancellation(); CheckLifecycleAndFallback(); CheckMissingMetadataDefense();
	std::cout<<"[Renderer:ShadowVisibility] Actual-oracle superset, legacy order, poses, origins and fallback passed\n";
	return 0;
} catch (const std::exception &Error) {
	std::cerr<<"[Renderer:ShadowVisibility] "<<Error.what()<<'\n'; return 1;
}
