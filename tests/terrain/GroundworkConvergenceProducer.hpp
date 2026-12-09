// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "GroundworkConvergenceCodec.hpp"
#include <chrono>
#include <cstdlib>
#include <optional>

// Native test producer, not a second production source owner. Mirrors the
// SourceProducer's bounded four/eight-slot, physical-first, two-pass policy. Actual
// source tokens and Complete/Busy/Stale remain owned by SourceResidency.
namespace gargantuan::terrain::test {
    struct GroundworkConvergenceProducerStats {
        std::size_t NativeClaims{}, NumericalSubmissions{}, Completed{}, Stale{}, Busy{}, Retries{}, AirClaims{};
        std::size_t MaxSlots{}, PeakCopiedBytes{}, PeakVmBytes{}, Workers{};
        double ComputeSeconds{}, QueueSeconds{};
        double ReadyFullSeconds{},ReadySlotSeconds{};std::size_t ReadyFullIntervals{};
        bool Drained{};
    };
    class GroundworkConvergenceProducer final {
        using Clock=std::chrono::steady_clock;
        enum class State { Claimed, Queued, Ready };
        struct Slot {
            SourceGenerationRequest Request;
            std::uint64_t Sequence{};
            Clock::time_point Deadline, RetryAt{};
            unsigned Retries{};
            State Status{State::Claimed};
            std::optional<ConvergenceSourceInput> Input;
            std::shared_ptr<ComputeJob> Job;
            std::vector<std::uint8_t> Data;
            bool Removed{};
        };
        SourceResidency& Residency;
        SpatialResidencyAudience Issuer;
        ComputeRuntime Runtime;
        std::shared_ptr<ComputePool> Pool;
        std::string Identity;
        std::vector<Slot> Slots;
        const std::size_t PipelineDepth;
        std::uint64_t Sequence{};
        GroundworkConvergenceProducerStats Stats;
        bool Closed{};
        std::optional<Clock::time_point>ReadyFullSince;
        std::optional<Clock::time_point>ReadyHeldSince;std::size_t HeldReady{};

        void Observe(std::size_t TransientBytes=0) {
            RequireConvergenceSource(Slots.size()<=PipelineDepth,"native producer exceeded its explicit pipeline bound");
            Stats.MaxSlots=std::max(Stats.MaxSlots,Slots.size());
            std::size_t Bytes=sizeof(*this)+Slots.capacity()*sizeof(Slot)+TransientBytes;
            for(const auto&S:Slots){
                RequireConvergenceSource(S.Request.Token.size()<=80,"unbounded native source token");
                Bytes+=S.Request.Token.capacity()+S.Data.capacity();
                if(S.Input)Bytes+=S.Input->Bytes.capacity();
            }
            // Copy/storage observation, including explicit transient result
            // capacity at Poll. Compute's independent transfer ledger already
            // charges that result: these figures must not be added together as
            // disjoint aggregate memory. VM/snapshot ledgers remain separate.
            Stats.PeakCopiedBytes=std::max(Stats.PeakCopiedBytes,Bytes);
        }
        std::vector<std::size_t> Ordered() const {
            std::vector<std::size_t> Order;Order.reserve(PipelineDepth);
            for(std::size_t N=0;N<Slots.size();++N)if(!Slots[N].Removed)Order.push_back(N);
            std::ranges::sort(Order,[&](auto A,auto B){
                if(Slots[A].Request.Visual!=Slots[B].Request.Visual)return !Slots[A].Request.Visual;
                return Slots[A].Sequence<Slots[B].Sequence;
            });
            return Order;
        }
        void Fill() {
            for(unsigned Attempt=0;Attempt<4&&Slots.size()<PipelineDepth;++Attempt){
                auto Request=Residency.TakeRequest(Issuer);if(!Request)break;
                RequireConvergenceSource(Sequence!=UINT64_MAX,"native producer sequence exhausted");
                Slot S;S.Request=std::move(*Request);S.Sequence=++Sequence;
                S.Deadline=Clock::now()+std::chrono::seconds(10);
                Slots.push_back(std::move(S));++Stats.NativeClaims;
            }
            Observe();
        }
        void Start(Slot&S) {
            if(S.Status!=State::Claimed||Clock::now()<S.RetryAt)return;
            RequireConvergenceSource(Clock::now()<S.Deadline,"native producer claim deadline");
            const auto&R=S.Request;
            if(!R.Exterior&&(R.Bounds.MaxExclusive.Y<=-16||R.Bounds.Min.Y>=64)){
                // Exact SourceSampler known-air route, including visual halos.
                // Not every negative-Y support tile is known air.
                const auto Count=std::size_t(R.SamplesPerAxis)*R.SamplesPerAxis*R.SamplesPerAxis;
                RequireConvergenceSource(Count<=35*35*35,"native producer air-buffer bound");
                S.Data.assign(Count*6,0);
                for(std::size_t At=0;At<S.Data.size();At+=6){S.Data[At]=255;S.Data[At+1]=127;}
                S.Status=State::Ready;++Stats.AirClaims;Observe();return;
            }
            if(!S.Input)S.Input=EncodeConvergenceSource(R,"871904");
            auto Submitted=Pool->Submit(S.Input->Bytes);
            if(!Submitted){RequireConvergenceSource(Submitted.error()==ComputeStatus::Unavailable,
                "native numerical submission failed");return;}
            S.Job=std::move(*Submitted);S.Input.reset();S.Status=State::Queued;
            ++Stats.NumericalSubmissions;Observe();
        }
        void Poll(Slot&S) {
            if(S.Status!=State::Queued)return;
            auto Result=S.Job->Poll();if(Result.Status==ComputeStatus::Pending)return;
            Stats.ComputeSeconds+=Result.ExecutionSeconds;Stats.QueueSeconds+=Result.QueueSeconds;
            Stats.PeakVmBytes=std::max(Stats.PeakVmBytes,Result.PeakVmBytes);
            S.Job->Consume();S.Job.reset();
            if(Result.Status==ComputeStatus::DeadlineExceeded&&S.Retries<2){
                const auto Retry=Clock::now()+std::chrono::milliseconds(25u<<S.Retries);
                if(Retry<S.Deadline){++S.Retries;++Stats.Retries;S.RetryAt=Retry;S.Status=State::Claimed;return;}
            }
            RequireConvergenceSource(Result.Status==ComputeStatus::Ok,
                GetComputeStatusName(Result.Status));
            // Same immutable native framing as the frozen public codec. Copy
            // before releasing Result's transfer lease; never keep a span into
            // a consumed result beside the Busy data buffer.
            const auto Input=EncodeConvergenceSource(S.Request,"871904");
            const auto Payload=ConvergenceSourcePayload(Input,Result,Identity);
            const auto TransientBytes=Input.Bytes.capacity()+Result.Buffer->capacity();Observe(TransientBytes);
            S.Data.assign(Payload.begin(),Payload.end());S.Status=State::Ready;Observe(TransientBytes);
        }
        void Complete(std::uint64_t After=0) {
            for(auto N:Ordered()){
                auto&S=Slots[N];if(S.Sequence<=After||S.Status!=State::Ready)continue;
                const auto Result=Residency.Complete(S.Request.Token,Issuer,S.Data);
                if(Result=="Busy"){++Stats.Busy;continue;}
                RequireConvergenceSource(Result.empty()||Result=="Stale","native source completion denied");
                if(Result.empty())++Stats.Completed;else ++Stats.Stale;
                S.Removed=true;
            }
            std::erase_if(Slots,[](const auto&S){return S.Removed;});Observe();
        }
    public:
        GroundworkConvergenceProducer(SourceResidency&Owner,ComputeProgram Program,SpatialResidencyAudience Audience,std::size_t Depth=4)
            :Residency(Owner),Issuer(Audience),Identity(Program.Identity),PipelineDepth(Depth){
            RequireConvergenceSource(Depth==4||Depth==8||Depth==16,"unsupported bounded native source pipeline");
            const auto*Workers=std::getenv("GARGANTUAN_GROUNDWORK_COMPUTE_WORKERS");
            RequireConvergenceSource(!Workers||std::string_view(Workers)=="4"||std::string_view(Workers)=="8","invalid experimental source worker count");
            ComputeOptions Options;Options.Workers=Workers&&std::string_view(Workers)=="8"?8:4;Options.MemoryBytes=64u*1024u*1024u;
            Stats.Workers=Options.Workers;
            Options.Deadline=std::chrono::milliseconds(1000);
            auto Created=Runtime.CreatePool(Options,[&]{return std::expected<ComputeProgram,ComputeStatus>(std::move(Program));});
            RequireConvergenceSource(bool(Created),"native Groundwork Compute pool denied");
            Pool=std::move(*Created);Slots.reserve(PipelineDepth);Observe();
        }
        ~GroundworkConvergenceProducer(){Close();}
        GroundworkConvergenceProducer(const GroundworkConvergenceProducer&)=delete;
        GroundworkConvergenceProducer&operator=(const GroundworkConvergenceProducer&)=delete;
        void Step() {
            trace::Scope ProducerTrace("TestGroundworkProducerStep");
            RequireConvergenceSource(!Closed,"closed native producer stepped");
            if(ReadyFullSince){Stats.ReadyFullSeconds+=std::chrono::duration<double>(Clock::now()-*ReadyFullSince).count();ReadyFullSince.reset();}
            if(ReadyHeldSince){Stats.ReadySlotSeconds+=HeldReady*std::chrono::duration<double>(Clock::now()-*ReadyHeldSince).count();ReadyHeldSince.reset();}
            Runtime.Pump();
            for(auto N:Ordered())Poll(Slots[N]);
            Fill();for(auto N:Ordered())Start(Slots[N]);
            const auto Before=Slots.size();Complete();
            if(Slots.size()<Before){
                const auto BeforeRefill=Sequence;Fill();
                for(auto N:Ordered())if(Slots[N].Sequence>BeforeRefill)Start(Slots[N]);
                // No second poll or retry of an old Busy buffer this Step.
                Complete(BeforeRefill);
            }
            Observe();
            HeldReady=std::ranges::count_if(Slots,[](const auto&S){return S.Status==State::Ready;});
            if(HeldReady){ReadyHeldSince=Clock::now();trace::Event("TestGroundworkNumericalReadyState",HeldReady,Slots.size());}
            if(Slots.size()==PipelineDepth&&std::ranges::all_of(Slots,[](const auto&S){return S.Status==State::Ready;})){
                ReadyFullSince=Clock::now();++Stats.ReadyFullIntervals;
                trace::Event("TestGroundworkNumericalReadyFull",Slots.size(),Stats.ReadyFullIntervals);
            }
        }
        void Close() noexcept {
            if(Closed)return;Closed=true;
            if(ReadyFullSince){Stats.ReadyFullSeconds+=std::chrono::duration<double>(Clock::now()-*ReadyFullSince).count();ReadyFullSince.reset();}
            if(ReadyHeldSince){Stats.ReadySlotSeconds+=HeldReady*std::chrono::duration<double>(Clock::now()-*ReadyHeldSince).count();ReadyHeldSince.reset();}
            for(auto&S:Slots){
                if(S.Job)static_cast<void>(S.Job->Cancel());
            }
            Slots.clear();if(Pool)Pool->Close();Pool.reset();Runtime.Shutdown();
            const auto I=Runtime.GetInfo();
            Stats.Drained=!I.ReservedJobs&&!I.ReservedTransferBytes&&!I.GlobalVmSlots&&
                !I.GlobalHeapReservation&&!I.GlobalSnapshotReservation;
            // Match Lua Close: the source owner retires its outstanding native
            // claims when the fixture withdraws demand, not through invented
            // successful completions or a test producer FailRequest loop.
        }
        [[nodiscard]] std::size_t CurrentSlots()const noexcept{return Slots.size();}
        [[nodiscard]] const GroundworkConvergenceProducerStats&GetStats()const noexcept{return Stats;}
    };
}
