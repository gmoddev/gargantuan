#pragma once
#include "gargantuan/terrain/ChunkCodec.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <limits>
#include <optional>
#include <string_view>
#include <utility>
#include <type_traits>

namespace gargantuan::terrain {
    // Completion time belongs to the worker, not the later Main collection
    // opportunity. FinishedAt is immutable and readable only after Done.acquire.
    // Exactly one terminal owner calls Finish (worker or rejected submission).
    struct SourceVisualWorkCompletion {
        using Clock=std::chrono::steady_clock;
        std::atomic<bool>Done{};
    private:
        Clock::time_point FinishedAt{};
    public:
        void Finish(Clock::time_point At=Clock::now())noexcept{
            FinishedAt=At;Done.store(true,std::memory_order_release);
        }
        bool Expired(Clock::time_point Deadline,Clock::time_point Now)const noexcept{
            return Done.load(std::memory_order_acquire)?FinishedAt>=Deadline:Now>=Deadline;
        }
        bool CanWaitForPhysical(bool Busy,bool Current,bool Canceled,Clock::time_point Deadline,Clock::time_point Now)const noexcept{
            return Busy&&Current&&!Canceled&&Now<Deadline&&Done.load(std::memory_order_acquire)&&!Expired(Deadline,Now);
        }
    };
    // Done can change after a different typed collector's earlier poll. Kind
    // is immutable: completion never turns a Plan/Build into baseline data.
    // Preserve that owner and all reservations for its own collector.
    template<class Owner,class Kind,class Collect>
    bool CollectSourceVisualBaseline(Owner&Slot,Kind&&IsBaseline,Collect&&Admit){
        if(!Slot||!IsBaseline(*Slot)||!Slot->Done.load(std::memory_order_acquire))return false;
        auto Job=std::move(Slot);Admit(Job);return true;
    }
    // External claims retain no numerical payload here. Busy completions add
    // only fixed, ledger-charged metadata. External claim capacity is distinct
    // from native preparation owners and Compute VM count.
    inline constexpr std::size_t MaximumSourceVisualGenerating=4;
    inline constexpr std::size_t MaximumSourceVisualPreparations=16;
    inline std::size_t GetSourceVisualPreparationWidth(){
        const auto*Value=std::getenv("GARGANTUAN_TERRAIN_PREPARATION_WIDTH");
        return Value&&std::string_view(Value)=="16"?16u:Value&&std::string_view(Value)=="8"?8u:4u;
    }
    inline std::size_t GetSourceVisualPreparationLimit(std::size_t Resident,std::size_t Prepared,std::size_t Width){
        constexpr std::size_t MiB=1024u*1024u;
        if(Width==16&&Resident>=768*MiB&&Prepared==128*MiB)return 16;
        return (Width==8||Width==16)&&Resident>=384*MiB&&Prepared>=128*MiB?8u:4u;
    }
    inline std::size_t GetSourceVisualPreparationBudget(std::size_t Resident,std::size_t Prepared,std::size_t Width){
        // Selected source CPU reservation only; renderer conversion keeps its
        // declared local/global limits. Every admitted owner still fits the
        // complete1GiB source ledger, on its single Main mutation owner.
        return GetSourceVisualPreparationLimit(Resident,Prepared,Width)==16?Prepared+128u*1024u*1024u:Prepared;
    }
    inline constexpr std::size_t GetSourceVisualPlanDiscoveryWindow(std::size_t Width,bool Broad){
        return Width>4?(Broad?128u:32u):16u;
    }
    inline constexpr std::size_t GetSourceVisualPlanProbeLimit(std::string_view Value){
        return Value=="4"?4u:Value=="8"?8u:128u;
    }
    inline constexpr std::size_t GetSourceVisualCollectionLimit(std::string_view Value){
        return Value=="4"?4u:Value=="8"?8u:MaximumSourceVisualPreparations;
    }
    inline constexpr std::size_t GetSourceVisualPlanAdmissionLimit(std::string_view Value){
        return Value=="4"?4u:Value=="8"?8u:MaximumSourceVisualPreparations;
    }
    inline constexpr auto GetSourceVisualPublicationDelay(std::string_view Value){
        return std::chrono::milliseconds(Value=="256"?256:64);
    }
    inline constexpr std::size_t MaximumSourceVisualClaims=16;
    inline std::size_t GetSourceVisualClaimLimit(){
        const auto*Value=std::getenv("GARGANTUAN_TERRAIN_SOURCE_CLAIMS");
        return Value&&std::string_view(Value)=="16"?16u:Value&&std::string_view(Value)=="8"?8u:MaximumSourceVisualGenerating;
    }
    inline bool CanRefineSourceVisualGeneration(bool NativeBusy,std::size_t Generating){return !NativeBusy&&!Generating;}
    // One Main scheduling opportunity per validated completion that observes
    // Busy, in first-observation FIFO order. Metadata only: no provider buffer
    // is retained. Offered entries remain until their exact token terminates,
    // preventing retry-based rearming while the other tokens progress. The
    // short grace starts at the first free eligible slot, never at Busy and
    // never extended by retries or additional native polls. A
    // provider that does not retry cannot hold native preparation indefinitely.
    template<class Identity>
    class SourceVisualCompletionHandoff {
        using Clock=std::chrono::steady_clock;
        struct Entry{Identity Value;bool Started{},Offered{};Clock::time_point RetryAfter{};};
        std::array<std::optional<Entry>,MaximumSourceVisualClaims> Waiting;
        const std::size_t Capacity;
        std::size_t Count{},Selected{MaximumSourceVisualClaims};
        void Erase(std::size_t Index){
            for(auto I=Index;I+1<Count;++I)Waiting[I]=std::move(Waiting[I+1]);
            Waiting[--Count].reset();Selected=MaximumSourceVisualClaims;
        }
    public:
        explicit SourceVisualCompletionHandoff(std::size_t Limit=MaximumSourceVisualGenerating):
            Capacity(Limit==MaximumSourceVisualGenerating||Limit==8||Limit==MaximumSourceVisualClaims?Limit:0){}
        static constexpr auto RetryGrace=std::chrono::milliseconds(8);
        enum class Opportunity{None,Grace,Due};
        bool Observe(const Identity&Value){
            for(std::size_t I=0;I<Count;++I)if(Waiting[I]->Value==Value)return true;
            if(Count==Capacity)return false;
            Waiting[Count++].emplace(Entry{Value});return true;
        }
        void Remove(const Identity&Value){for(std::size_t I=0;I<Count;++I)if(Waiting[I]->Value==Value){Erase(I);return;}}
        void Reset(){for(auto&Entry:Waiting)Entry.reset();Count=0;Selected=MaximumSourceVisualClaims;}
        std::size_t Size()const{return Count;}
        const Identity*Get()const{return Count?&Waiting[Selected<Count?Selected:0]->Value:nullptr;}
        template<class Current>
        void Prune(Current IsCurrent){for(std::size_t I=0;I<Count;)if(!IsCurrent(Waiting[I]->Value))Erase(I);else ++I;}
        template<class Current>
        Opportunity Offer(Current IsCurrent,Clock::time_point Now){
            Prune(IsCurrent);Selected=MaximumSourceVisualClaims;
            for(std::size_t I=0;I<Count;++I){auto&Entry=*Waiting[I];if(Entry.Offered)continue;
                Selected=I;
                if(!Entry.Started){Entry.Started=true;Entry.RetryAfter=Now+RetryGrace;}
                if(Now<Entry.RetryAfter)return Opportunity::Grace;
                Entry.Offered=true;return Opportunity::Due;
            }
            return Opportunity::None;
        }
    };
    // Private lifecycle boundary, including capture/std::function construction.
    // JobSystem publishes no job if Submit throws. The already-published Main
    // owner must become terminal without dropping pins before collection.
    template<class Submit,class Reject>
    bool SubmitSourceVisualWork(Submit&&Queue,Reject&&Rejected) noexcept{
        static_assert(std::is_nothrow_invocable_v<Reject>);
        try{std::forward<Submit>(Queue)();return true;}
        catch(...){std::forward<Reject>(Rejected)();return false;}
    }
    template<class Runtime,class Work,class Reject>
    bool SubmitSourceVisualWork(Runtime&Owner,Work&&Run,Reject&&Rejected)noexcept{
        static_assert(std::is_nothrow_invocable_v<Reject>);
        try{Owner.QueueSourceVisualRead(std::forward<Work>(Run),Rejected);return true;}
        catch(...){std::forward<Reject>(Rejected)();return false;}
    }
    template<class Key,class WantedRange,class InputRange>
    bool IsSourceVisualGenerationInputHeld(const Key&Value,const WantedRange&Wanted,const InputRange&Inputs){
        return Wanted.contains(Value)||std::ranges::find(Inputs,Value)!=std::ranges::end(Inputs);
    }
    inline constexpr std::size_t MinimumSourceVisualWorkBytes=4u*1024u*1024u;
    inline constexpr std::size_t StandardSourceVisualWorkBytes=8u*1024u*1024u;
    inline constexpr std::size_t MaximumSourceVisualWorkBytes=16u*1024u*1024u;
    // One worker/lease, with earlier immutable packed outputs still live.
    // Exhaustion defers an unstarted/reduced-budget child, never widens work.
    struct SourceVisualBuildBatchBudget {
        std::size_t Limit{},Retained{};
        [[nodiscard]] std::size_t Remaining()const noexcept{return Retained<=Limit?Limit-Retained:0;}
        bool Retain(std::size_t Bytes)noexcept{
            if(Retained>Limit||Bytes>Limit-Retained)return false;
            Retained+=Bytes;return true;
        }
    };
    inline constexpr std::size_t MinimumSourceVisualPayloadBytes=64u*1024u*1024u;
    inline constexpr std::size_t MaximumSourceVisualPayloadBytes=1024u*1024u*1024u;
    inline std::size_t GetSourceVisualPayloadBudget(std::size_t Resident,std::size_t Prepared){
        // CPU source/face/plan retention is separate from converted/GPU geometry.
        // The explicit384MiB exterior profile's actual1024m closure exceeds the
        // old512MiB CPU envelope. Permit bounded1GiB coexistence without granting
        // additional geometry, VM, work-slot or publication capacity. Smaller
        // profiles retain the exact historical formula and overflow behavior.
        if(Resident>=384u*1024u*1024u)return MaximumSourceVisualPayloadBytes;
        constexpr std::size_t LegacyMaximum=512u*1024u*1024u;
        if(Prepared>=LegacyMaximum-Resident)return LegacyMaximum;
        return std::max(MinimumSourceVisualPayloadBytes,Resident+Prepared);
    }
    inline bool FitsSourceVisualPayload(std::size_t Used,std::size_t Reserved,std::size_t Limit){
        return Used<=Limit&&Reserved<=Limit-Used;
    }
    inline constexpr std::size_t MaximumVisualAuthoredSampleCacheBytes=4096u*(sizeof(std::pair<const SamplePoint,Sample>)+4*sizeof(void*));
    inline std::size_t GetSourceVisualWorkBudget(std::size_t TerrainPreparedBytes){
        if(TerrainPreparedBytes<MinimumSourceVisualWorkBytes)return 0;
        const auto Standard=TerrainPreparedBytes>=StandardSourceVisualWorkBytes?StandardSourceVisualWorkBytes:MinimumSourceVisualWorkBytes;
        // One optional owner: larger configured preparation profiles can use
        // a bounded eighth of that allowance for exact Plan/output/pack coexistence.
        return std::max(Standard,std::min(MaximumSourceVisualWorkBytes,TerrainPreparedBytes/8));
    }
    // ReadAuthored verification and caller decoding are sequential. Reserve
    // their larger decoded-write/dense-page peak together with retained inputs.
    inline std::size_t GetVisualAuthoredReadWorkBytes(std::size_t Live,std::size_t Cache,std::size_t Encoded){
        if(Encoded>MaximumChunkArtifactBytes)return std::numeric_limits<std::size_t>::max();
        constexpr std::size_t Decode=32u*32u*32u*(sizeof(SampleWrite)+sizeof(Sample))+65536u;
        const auto Maximum=std::numeric_limits<std::size_t>::max();
        if(Live>Maximum-Decode||Cache>Maximum-Decode-Live||Encoded>Maximum-Decode-Live-Cache)return Maximum;
        return Live+Cache+Encoded+Decode;
    }
}
