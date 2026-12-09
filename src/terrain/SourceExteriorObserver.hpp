#pragma once
#include "gargantuan/terrain/RegionSource.hpp"
#include <array>
#include <functional>

namespace gargantuan::terrain {
    // Main-only: runtime density knowledge is keyed by the exact current
    // override digest. Paint may retain that knowledge; restored/unknown or
    // geometry-changing leaves cannot borrow baseline density equivalence.
    // A view above their bounded contour support may prove exterior eligibility
    // spatially; all-Y edited geometry dependencies remain unchanged.
    inline ExteriorObserverProof ProveSourceExteriorObserver(const RegionSource&Source,WorldPoint Eye,
        const std::function<std::optional<Sample>(SamplePoint)>&ReadVerified){
        if(!Source.GetExteriorHeight())return {};
        std::array<ChunkKey,512>Modified;std::size_t Count{};
        for(const auto&[Key,Value]:Source.GetOverrides())if(Source.GetDensityRelation(Key)!=SourceDensityRelation::Unchanged){
            if(Count==Modified.size())return {ExteriorObserverStatus::WorkLimit,0};
            Modified[Count++]=Key;
        }
        return ProveExteriorObserver(*Source.GetExteriorHeight(),Source.GetDefinition().Grid,Eye,ReadVerified,
            std::span<const ChunkKey>(Modified.data(),Count));
    }
#if defined(GARGANTUAN_WORK_TRACE)
    // Fixed diagnostic only. The reference_wrapper passed to std::function
    // does not allocate; every original read is called once and returned as-is.
    struct SourceExteriorObserverDiagnostic {
        enum class Failure:std::uint8_t{None,Unknown,Invalid,Nonpositive,Exception};
        Failure Failed{};SamplePoint Point{};Sample Value{};
        bool operator==(const SourceExteriorObserverDiagnostic&)const=default;
    };
    inline ExteriorObserverProof ObserveSourceExteriorObserver(const RegionSource&Source,WorldPoint Eye,
        const std::function<std::optional<Sample>(SamplePoint)>&ReadVerified,SourceExteriorObserverDiagnostic&Diagnostic){
        Diagnostic={};
        if(!ReadVerified)return ProveSourceExteriorObserver(Source,Eye,ReadVerified);
        struct Reader {
            const std::function<std::optional<Sample>(SamplePoint)>&Read;
            SourceExteriorObserverDiagnostic&Diagnostic;
            std::optional<Sample>operator()(SamplePoint Point)const{
                using Failure=SourceExteriorObserverDiagnostic::Failure;
                try{
                    auto Value=Read(Point);
                    if(Diagnostic.Failed==Failure::None&&(!Value||!IsValid(*Value)||Value->Density<=0)){
                        Diagnostic.Failed=!Value?Failure::Unknown:!IsValid(*Value)?Failure::Invalid:Failure::Nonpositive;
                        Diagnostic.Point=Point;if(Value)Diagnostic.Value=*Value;
                    }
                    return Value;
                }catch(...){Diagnostic.Failed=Failure::Exception;Diagnostic.Point=Point;throw;}
            }
        }Observed{ReadVerified,Diagnostic};
        const std::function<std::optional<Sample>(SamplePoint)>Read(std::ref(Observed));
        return ProveSourceExteriorObserver(Source,Eye,Read);
    }
#endif
}
