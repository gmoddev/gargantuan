#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace gargantuan::terrain {
    // Scheduling metadata only. No output, input pin, timer or readiness fact.
    struct ExteriorPreparationPressure {
        std::size_t Payload{},Geometry{},Converted{},Work{};
    };
    enum class ExteriorPreparationDeferral : std::uint8_t {None,Admission,Work,Allocation};
    struct ExteriorPreparationRecovery {
    private:
        struct Entry{ExteriorPreparationDeferral Kind{};ExteriorPreparationPressure Baseline;};
        // Ordinary Plan=1/Build=2. One stage cannot erase the other stage's
        // stable denial and create alternating failed preparation every Step.
        std::array<Entry,2> Entries;
    public:
        void Reset()noexcept{*this={};}
        void Reset(std::uint8_t Stage)noexcept{if(Stage>=1&&Stage<=Entries.size())Entries[Stage-1]={};}
        bool IsDeferred(std::uint8_t Stage)const noexcept{return Stage>=1&&Stage<=Entries.size()&&Entries[Stage-1].Kind!=ExteriorPreparationDeferral::None;}
        bool IsDeferred()const noexcept{return IsDeferred(1)||IsDeferred(2);}
        void Defer(ExteriorPreparationDeferral Why,std::uint8_t WorkStage,ExteriorPreparationPressure IdleFootprint)noexcept{
            if(WorkStage>=1&&WorkStage<=Entries.size())Entries[WorkStage-1]={Why,IdleFootprint};
        }
        bool Eligible(std::uint8_t WorkStage,ExteriorPreparationPressure Current)noexcept{
            if(!IsDeferred(WorkStage))return true;
            const auto&[Kind,Baseline]=Entries[WorkStage-1];
            // The owner records this footprint after actual completion and
            // excludes the collected Work. Its own pin release cannot rearm it.
            if(Current.Work>Baseline.Work)return true;
            if(Kind==ExteriorPreparationDeferral::Work)return false;
            // Resource pressure becoming worse, unrelated new output and mere
            // passage of time cannot rearm the same failed attempt.
            return Current.Payload<Baseline.Payload||Current.Geometry<Baseline.Geometry||Current.Converted<Baseline.Converted;
        }
    };
}
