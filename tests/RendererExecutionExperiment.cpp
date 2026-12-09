// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
// Component experiment only: no Engine, render owner, device or live Instances.
#include "gargantuan/render/RenderVisibility.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/JobSystem.hpp"
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <array>
#include <charconv>
#include <chrono>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>

namespace {
	using namespace gargantuan;
	using Clock=std::chrono::steady_clock;
	using Nanoseconds=std::uint64_t;
	struct Options { unsigned Views=4,Repetitions=3; bool Quick=false; float Motion=1; };
	void Require(bool Value,const char *Message) { if (!Value) throw std::runtime_error(Message); }
	Nanoseconds Elapsed(Clock::time_point Start) {
		return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-Start).count();
	}
	std::uint64_t Mix(std::uint64_t Hash,std::uint64_t Value) {
		return (Hash^Value)*1099511628211ull;
	}
	std::uint64_t IdentityHash(std::uint64_t Hash,ObjectId Object,std::size_t Ordinal) {
		return Mix(Mix(Mix(Hash,Object.Slot),Object.Generation),Ordinal);
	}
	constexpr std::uint64_t HashSeed=14695981039346656037ull;
	struct Object { ObjectId Id; glm::mat4 Model{1}; };
	constexpr RenderBounds LocalBounds{glm::vec3(-.5f),glm::vec3(.5f)};
	struct Delta { std::size_t Ordinal{}; glm::mat4 Model{1}; std::optional<RenderVisibilityBounds> Bounds; };
	struct QueryResult {
		std::uint64_t Candidates{},Selected{},CandidateHash=HashSeed,SelectedHash=HashSeed,Nodes{},Planes{};
		Nanoseconds IndexQueryNs{},OracleAndHashNs{};
	};
	struct QueryScratch { std::vector<RenderVisibilityIdentity> Candidates; QueryResult Result; };
	struct DispatchTime { Nanoseconds SubmitNs{},WaitAndDrainNs{},WallNs{}; };
	struct PendingGroup {
		JobSystem &Jobs;
		std::shared_ptr<JobGroup> Group=std::make_shared<JobGroup>();
		bool Finished=false;
		~PendingGroup() { if (!Finished) { Group->Wait(); Jobs.Drain(); } }
		void Finish() {
			Group->Wait(); Jobs.Drain(); Finished=true;
			if (const auto Error=Group->GetFirstException()) std::rethrow_exception(Error);
		}
	};
	template<class Function> DispatchTime Dispatch(JobSystem &Jobs,unsigned Count,Function Work) {
		const auto Start=Clock::now(); PendingGroup Pending{Jobs};
		for (unsigned I=0;I<Count;++I) Jobs.Submit([&,I] {
			Require(GetCurrentExecutionDomain()==ExecutionDomain::Worker,"job did not run in the existing Worker domain");
			Work(I);
		},Pending.Group);
		const auto Submitted=Clock::now(); Pending.Finish(); const auto End=Clock::now();
		return {std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Submitted-Start).count()),
			std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(End-Submitted).count()),
			std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(End-Start).count())};
	}
	std::array<RenderClipPlanes,4> Views() {
		std::array<RenderClipPlanes,4> Result;
		for (unsigned I=0;I<Result.size();++I) {
			RenderCameraSnapshot Camera;
			const glm::vec3 Position{(float(I)-1.5f)*.5f,0,0};
			Camera.ViewMatrix=glm::lookAtRH(Position,Position+glm::vec3(0,0,-1),glm::vec3(0,1,0));
			Camera.ProjectionMatrix=glm::perspectiveRH_ZO(glm::radians(60.f),16.f/9,.1f,1000.f);
			Result[I]=GetRenderClipPlanes(Camera);
		}
		return Result;
	}
	std::vector<Object> Objects(std::size_t Count,bool FullyVisible) {
		std::vector<Object> Result; Result.reserve(Count);
		for (std::size_t I=0;I<Count;++I) {
			const bool Near=FullyVisible || I<100;
			const glm::vec3 Position{Near?(float(I%19)-9)*.05f:1000+float(I%1000)*2,
				Near?(float((I/19)%19)-9)*.05f:float(I/1000)*2,-20-float(I%7)*.05f};
			Result.push_back({{std::uint32_t(I+1),1},glm::translate(glm::mat4(1),Position)});
		}
		return Result;
	}
	void Query(const RenderVisibilityIndex &Index,const std::vector<Object> &Input,const RenderClipPlanes &Planes,QueryScratch &Scratch) {
		RenderVisibilityStatistics Stats; const auto Start=Clock::now();
		Index.Query(Planes,Scratch.Candidates,Stats); const auto Queried=Clock::now();
		QueryResult Result; Result.Candidates=Scratch.Candidates.size(); Result.Nodes=Stats.NodesVisited; Result.Planes=Stats.BroadPlaneTests;
		for (const auto &Candidate:Scratch.Candidates) {
			Require(Candidate.Ordinal<Input.size() && Input[Candidate.Ordinal].Id==Candidate.Object,"query returned a stale identity/ordinal");
			Result.CandidateHash=IdentityHash(Result.CandidateHash,Candidate.Object,Candidate.Ordinal);
			const auto &Object=Input[Candidate.Ordinal];
			if (!OutsideRenderView(Planes,Object.Model,LocalBounds)) {
				++Result.Selected; Result.SelectedHash=IdentityHash(Result.SelectedHash,Candidate.Object,Candidate.Ordinal);
			}
		}
		Result.IndexQueryNs=std::chrono::duration_cast<std::chrono::nanoseconds>(Queried-Start).count();
		Result.OracleAndHashNs=Elapsed(Queried); Scratch.Result=Result;
	}
	std::array<QueryResult,4> Oracle(const std::vector<Object> &Input,const std::array<RenderClipPlanes,4> &Planes,unsigned Count) {
		std::array<QueryResult,4> Result;
		for (unsigned View=0;View<Count;++View) for (std::size_t I=0;I<Input.size();++I)
			if (!OutsideRenderView(Planes[View],Input[I].Model,LocalBounds)) {
				++Result[View].Selected; Result[View].SelectedHash=IdentityHash(Result[View].SelectedHash,Input[I].Id,I);
			}
		return Result;
	}
	void Check(const std::vector<QueryScratch> &Scratch,const std::array<QueryResult,4> &Expected) {
		for (std::size_t I=0;I<Scratch.size();++I)
			Require(Scratch[I].Result.Selected==Expected[I].Selected && Scratch[I].Result.SelectedHash==Expected[I].SelectedHash,
				"spatial query disagrees with unchanged local-box linear oracle");
	}
	void Same(const std::vector<QueryScratch> &A,const std::vector<QueryScratch> &B) {
		Require(A.size()==B.size(),"execution modes used different view counts");
		for (std::size_t I=0;I<A.size();++I) {
			const auto &X=A[I].Result; const auto &Y=B[I].Result;
			Require(X.Candidates==Y.Candidates && X.CandidateHash==Y.CandidateHash && X.Selected==Y.Selected && X.SelectedHash==Y.SelectedHash,
				"worker execution changed candidate/result counts or exact legacy-order hash");
		}
	}
	std::uint64_t ScratchBytes(const std::vector<QueryScratch> &Scratch) {
		std::uint64_t Result=Scratch.capacity()*sizeof(QueryScratch);
		for (const auto &Value:Scratch) Result+=Value.Candidates.capacity()*sizeof(RenderVisibilityIdentity);
		return Result;
	}
	std::uint64_t IndexBytes(const std::vector<RenderVisibilityIndex> &Copies) {
		std::uint64_t Result=Copies.capacity()*sizeof(RenderVisibilityIndex);
		for (const auto &Index:Copies) Result+=Index.GetStatistics().CapacityBytes;
		return Result;
	}
	struct Row {
		std::string Mode;
		std::size_t Count{},Changed{}; bool FullyVisible=false;
		unsigned Workers{},PoolWorkers{},ViewCount{},Repetition{};
		float Motion{};
		Nanoseconds PoolStartNs{},CaseBuildNs{},CaseInitialCloneNs{},CaseWarmNs{},CasePersistentRetireNs{};
		Nanoseconds OwnerUpdateNs{},CopyUpdateNs{},FrameCloneNs{},RetireNs{},SerialWallNs{};
		DispatchTime Dispatch;
		std::uint64_t IndexEstimateBytes{},ResultVectorBytes{},InputPayloadBytes{};
		std::array<QueryResult,4> Result;
	};
	void Print(const Row &Row) {
		std::uint64_t Candidates=0,Selected=0,Nodes=0,Planes=0,CH=HashSeed,SH=HashSeed,Kernel=0,Finalize=0;
		for (unsigned I=0;I<Row.ViewCount;++I) {
			const auto &Value=Row.Result[I]; Candidates+=Value.Candidates; Selected+=Value.Selected; Nodes+=Value.Nodes; Planes+=Value.Planes;
			CH=Mix(CH,Value.CandidateHash); SH=Mix(SH,Value.SelectedHash); Kernel+=Value.IndexQueryNs; Finalize+=Value.OracleAndHashNs;
		}
		const auto FrameTotal=Row.OwnerUpdateNs+Row.CopyUpdateNs+Row.FrameCloneNs+Row.RetireNs+Row.SerialWallNs+Row.Dispatch.WallNs;
		std::cout<<Row.Mode<<','<<Row.Workers<<','<<Row.PoolWorkers<<','<<Row.ViewCount<<','<<Row.Count<<','<<(Row.FullyVisible?"fully-visible":"fixed100")
			<<','<<Row.Changed<<','<<Row.Motion<<','<<Row.Repetition<<','<<Row.PoolStartNs<<','<<Row.CaseBuildNs<<','<<Row.CaseInitialCloneNs
			<<','<<Row.CaseWarmNs<<','<<Row.CasePersistentRetireNs<<','<<Row.OwnerUpdateNs<<','<<Row.CopyUpdateNs<<','<<Row.FrameCloneNs
			<<','<<Row.RetireNs<<','<<Row.SerialWallNs<<','<<Row.Dispatch.SubmitNs<<','<<Row.Dispatch.WaitAndDrainNs<<','<<Row.Dispatch.WallNs
			<<','<<FrameTotal<<','<<Kernel<<','<<Finalize<<','<<Nodes<<','<<Planes<<','<<Candidates<<','<<Selected<<','<<CH<<','<<SH
			<<','<<Row.IndexEstimateBytes<<','<<Row.ResultVectorBytes<<','<<Row.InputPayloadBytes<<'\n';
	}
	void ScheduleBaseline(JobSystem &Jobs,unsigned Workers,const Options &Settings,Nanoseconds StartNs) {
		std::array<unsigned,4> Results{};
		(void)Dispatch(Jobs,Settings.Views,[&](unsigned I){Results[I]=I+1;});
		for (unsigned I=0;I<Settings.Repetitions*4;++I) {
			Results={}; const auto Time=Dispatch(Jobs,Settings.Views,[&](unsigned J){Results[J]=J+1;});
			for (unsigned J=0;J<Settings.Views;++J) Require(Results[J]==J+1,"group returned before every scheduling control completed");
			Row Sample; Sample.Mode="schedule-only"; Sample.Workers=Sample.PoolWorkers=Workers; Sample.ViewCount=Settings.Views;
			Sample.Repetition=I; Sample.PoolStartNs=StartNs; Sample.Dispatch=Time; Print(Sample);
		}
	}
	void RunCase(JobSystem &Jobs,unsigned Workers,const Options &Settings,Nanoseconds StartNs,std::size_t Count,bool FullyVisible,unsigned ChangedPercent) {
		auto Input=Objects(Count,FullyVisible); const auto Original=Input; const auto Planes=Views();
		RenderVisibilityIndex Master; const auto BuildStart=Clock::now();
		for (std::size_t I=0;I<Input.size();++I) Master.Upsert(Input[I].Id,I,GetRenderVisibilityBounds(Input[I].Model,LocalBounds));
		const auto BuildNs=Elapsed(BuildStart); Require(Master.Verify(),"serial owner index is structurally invalid");
		std::vector<QueryScratch> Serial(Settings.Views),Reused(Settings.Views),Cloned(Settings.Views);
		const auto SerialWarmStart=Clock::now();
		for (unsigned I=0;I<Settings.Views;++I) Query(Master,Input,Planes[I],Serial[I]);
		const auto SerialWarmNs=Elapsed(SerialWarmStart);
		std::vector<RenderVisibilityIndex> Copies; const auto CopyStart=Clock::now();
		Copies.reserve(Settings.Views); for (unsigned I=0;I<Settings.Views;++I) Copies.push_back(Master);
		const auto InitialCloneNs=Elapsed(CopyStart); const auto ParallelWarmStart=Clock::now();
		(void)Dispatch(Jobs,Settings.Views,[&](unsigned I){Query(Copies[I],Input,Planes[I],Reused[I]);});
		const auto ParallelWarmNs=Elapsed(ParallelWarmStart); Same(Serial,Reused);
		Check(Serial,Oracle(Input,Planes,Settings.Views));
		std::vector<Row> Rows; Rows.reserve(Settings.Repetitions*3);
		std::vector<Delta> Changes; const auto Changed=Count*ChangedPercent/100; Changes.reserve(Changed);
		for (unsigned Repetition=0;Repetition<Settings.Repetitions;++Repetition) {
			Changes.clear();
			for (std::size_t I=0;I<Changed;++I) {
				const auto Ordinal=(I*7919+Repetition*17)%Count; auto Model=Original[Ordinal].Model;
				Model[3].y+=(Repetition+1)*Settings.Motion; Changes.push_back({Ordinal,Model,{}});
			}
			const auto UpdateStart=Clock::now();
			for (auto &Change:Changes) {
				Input[Change.Ordinal].Model=Change.Model; Change.Bounds=GetRenderVisibilityBounds(Change.Model,LocalBounds);
				Master.Upsert(Input[Change.Ordinal].Id,Change.Ordinal,Change.Bounds);
			}
			const auto OwnerUpdateNs=Elapsed(UpdateStart); const auto FanoutStart=Clock::now();
			for (auto &Copy:Copies) for (const auto &Change:Changes) Copy.Upsert(Input[Change.Ordinal].Id,Change.Ordinal,Change.Bounds);
			const auto CopyUpdateNs=Elapsed(FanoutStart); const auto Expected=Oracle(Input,Planes,Settings.Views);
			// Rotate A/B order; all modes observe the exact same accepted object values.
			for (unsigned Offset=0;Offset<3;++Offset) {
				const unsigned Mode=(Repetition+Offset)%3; Row Sample;
				Sample.Mode=Mode==0?"A-serial":Mode==1?"B-reused-exclusive-copies":"B-frame-cloned-exclusive-copies";
				Sample.Count=Count; Sample.Changed=Changed; Sample.FullyVisible=FullyVisible; Sample.Workers=Mode==0?0:Workers; Sample.PoolWorkers=Workers;
				Sample.ViewCount=Settings.Views; Sample.Motion=Settings.Motion; Sample.Repetition=Repetition; Sample.PoolStartNs=StartNs; Sample.CaseBuildNs=BuildNs;
				Sample.OwnerUpdateNs=OwnerUpdateNs; Sample.InputPayloadBytes=Input.capacity()*sizeof(Object);
				Sample.IndexEstimateBytes=Master.GetStatistics().CapacityBytes;
				if (Mode==0) {
					const auto Start=Clock::now(); for (unsigned I=0;I<Settings.Views;++I) Query(Master,Input,Planes[I],Serial[I]);
					Sample.SerialWallNs=Elapsed(Start); Sample.CaseWarmNs=SerialWarmNs; Check(Serial,Expected);
					Sample.ResultVectorBytes=ScratchBytes(Serial); for (unsigned I=0;I<Settings.Views;++I) Sample.Result[I]=Serial[I].Result;
				} else if (Mode==1) {
					Sample.CopyUpdateNs=CopyUpdateNs; Sample.CaseInitialCloneNs=InitialCloneNs; Sample.CaseWarmNs=ParallelWarmNs;
					Sample.Dispatch=Dispatch(Jobs,Settings.Views,[&](unsigned I){Query(Copies[I],Input,Planes[I],Reused[I]);});
					Check(Reused,Expected); Sample.IndexEstimateBytes+=IndexBytes(Copies); Sample.ResultVectorBytes=ScratchBytes(Reused);
					for (unsigned I=0;I<Settings.Views;++I) Sample.Result[I]=Reused[I].Result;
				} else {
					std::vector<RenderVisibilityIndex> FrameCopies; const auto Start=Clock::now();
					FrameCopies.reserve(Settings.Views); for (unsigned I=0;I<Settings.Views;++I) FrameCopies.push_back(Master);
					Sample.FrameCloneNs=Elapsed(Start);
					Sample.Dispatch=Dispatch(Jobs,Settings.Views,[&](unsigned I){Query(FrameCopies[I],Input,Planes[I],Cloned[I]);});
					Check(Cloned,Expected); Sample.IndexEstimateBytes+=IndexBytes(FrameCopies); Sample.ResultVectorBytes=ScratchBytes(Cloned);
					for (unsigned I=0;I<Settings.Views;++I) Sample.Result[I]=Cloned[I].Result;
					const auto Retire=Clock::now(); { std::vector<RenderVisibilityIndex> Empty; FrameCopies.swap(Empty); }
					Sample.RetireNs=Elapsed(Retire);
				}
				Rows.push_back(Sample);
			}
			Same(Serial,Reused); Same(Serial,Cloned);
		}
		Jobs.Drain(); const auto RetireStart=Clock::now();
		{ std::vector<RenderVisibilityIndex> Empty; Copies.swap(Empty); }
		const auto RetireNs=Elapsed(RetireStart);
		for (auto &Sample:Rows) { if (Sample.Mode=="B-reused-exclusive-copies") Sample.CasePersistentRetireNs=RetireNs; Print(Sample); }
	}
	Options Parse(int Count,char **Arguments) {
		Options Result;
		for (int I=1;I<Count;++I) {
			const std::string_view Argument(Arguments[I]);
			if (Argument=="--quick") Result.Quick=true;
			else if (Argument=="--views=2") Result.Views=2;
			else if (Argument=="--views=4") Result.Views=4;
			else if (Argument=="--motion=retained") Result.Motion=.01f;
			else if (Argument=="--motion=reinsert") Result.Motion=1;
			else if (Argument.starts_with("--repetitions=")) {
				const auto Value=Argument.substr(14); unsigned Parsed=0;
				const auto [End,Error]=std::from_chars(Value.data(),Value.data()+Value.size(),Parsed);
				Require(Error==std::errc{} && End==Value.data()+Value.size() && Parsed>=1 && Parsed<=7,"repetitions must be1..7"); Result.Repetitions=Parsed;
			} else throw std::invalid_argument("unknown experiment option: "+std::string(Argument));
		}
		return Result;
	}
}
int main(int Count,char **Arguments) try {
	const auto Settings=Parse(Count,Arguments);
	Require(GetCurrentExecutionDomain()==ExecutionDomain::Main,"experiment owner must remain on Main");
	std::cout<<"Mode,Workers,PoolWorkers,Views,Objects,Visibility,Changed,Motion,Repetition,PoolStartNs,CaseColdBuildNs,CaseInitialCloneNs,CaseWarmupNs,CasePersistentRetireNs,OwnerUpdateNs,CopyFanoutUpdateNs,FrameCloneNs,FrameCloneRetireNs,SerialWallNs,SubmitNs,WaitAndDrainNs,DispatchWallNs,FrameTotalNs,SumIndexQueryNs,SumOracleAndHashNs,NodesVisited,BroadPlaneTests,Candidates,Selected,CandidateOrderHash,ResultOrderHash,IndexPayloadEstimateBytes,ResultVectorCapacityBytes,InputPayloadBytes\n";
	for (const unsigned Workers:{2u,4u}) {
		const auto Start=Clock::now(); JobSystem Jobs(Workers); const auto StartNs=Elapsed(Start);
		Require(Jobs.GetWorkerCount()==Workers,"native pool worker count differs from requested experiment bound");
		ScheduleBaseline(Jobs,Workers,Settings,StartNs);
		for (const std::size_t Objects:(Settings.Quick?std::vector<std::size_t>{100,1000}:std::vector<std::size_t>{100,1000,10000,100000}))
		for (const bool FullyVisible:{false,true}) for (const unsigned Changed:{0u,1u,100u})
			RunCase(Jobs,Workers,Settings,StartNs,Objects,FullyVisible,Changed);
		Jobs.Drain(); Jobs.Shutdown(true);
	}
	std::cerr<<"[Renderer:ExecutionExperiment] Component-only oracle/order controls passed; no GPU or Engine overlap measured\n";
	return 0;
} catch (const std::exception &Error) { std::cerr<<"[Renderer:ExecutionExperiment] "<<Error.what()<<'\n'; return 1; }
