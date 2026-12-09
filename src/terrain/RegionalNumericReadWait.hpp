#pragma once
#include "gargantuan/runtime/VisualTile.hpp"
#include <cstdint>
#include <limits>

namespace gargantuan::terrain {
    enum class RegionalNumericState:std::uint8_t{Requested,Generating,Loading,Ready,Failed};
    enum class RegionalNumericWake:std::uint8_t{None,Ready,Replacement,Removed,Context,Support,Failed};
    struct RegionalNumericContext{
        std::uint64_t Epoch{},Policy{},TargetGeneration{},Revision{};
        bool operator==(const RegionalNumericContext&)const=default;
    };
    inline void AdvanceRegionalNumericContext(std::uint64_t&Revision,bool&Exhausted)noexcept{
        if(Revision==std::numeric_limits<std::uint64_t>::max())Exhausted=true;
        else ++Revision; // exhausted owners never rearm until their Tile retires
    }
    struct RegionalNumericReadWait{
        RegionalNumericContext Context;
        VisualTileKey Key;std::uint64_t Generation{};
        static bool Transient(RegionalNumericState State,bool MustRefine){
            return !MustRefine&&(State==RegionalNumericState::Requested||State==RegionalNumericState::Generating||State==RegionalNumericState::Loading);
        }
        RegionalNumericWake Observe(RegionalNumericContext Now,bool Relevant,bool Exists,std::uint64_t CurrentGeneration,
            RegionalNumericState State,bool MustRefine)const{
            if(Context!=Now)return RegionalNumericWake::Context;
            if(!Relevant||MustRefine)return RegionalNumericWake::Support;
            if(!Exists)return RegionalNumericWake::Removed;
            if(CurrentGeneration!=Generation)return RegionalNumericWake::Replacement;
            // Ready is NUMERICAL service eligibility, never a cut/output grant.
            if(State==RegionalNumericState::Ready)return RegionalNumericWake::Ready;
            if(State==RegionalNumericState::Failed)return RegionalNumericWake::Failed;
            return RegionalNumericWake::None;
        }
    };
    static_assert(sizeof(RegionalNumericReadWait)<=128);
}
