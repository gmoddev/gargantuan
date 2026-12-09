// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/runtime/VisualTile.hpp"
#include <algorithm>
#include <cstdint>
#include <optional>

namespace gargantuan::terrain {
    // Private procedural-hybrid issue ordering only. Three is a calibrated
    // service bound, not geometry/currentness authority or a time guarantee.
    struct SourceVisualGenerationCandidate {VisualTileKey Key;unsigned Tier{};double Score{};};
    inline bool BeforeSourceVisualGeneration(const SourceVisualGenerationCandidate&A,const SourceVisualGenerationCandidate&B,bool RequiredVolumeFirst=false){
        if(A.Tier!=B.Tier)return A.Tier<B.Tier;
        // Tier1 volume is an actionable required visual/collar dependency.
        // Coarse optional height must not continually outrank this role merely
        // because its level is larger. Preserve all ordering within each role.
        if(RequiredVolumeFirst&&A.Tier==1&&A.Key.Kind!=B.Key.Kind)return A.Key.Kind==VisualTileKind::Volume;
        return A.Key.Level>B.Key.Level||(A.Key.Level==B.Key.Level&&(A.Score<B.Score||(A.Score==B.Score&&A.Key<B.Key)));
    }
    inline bool KeepSourceVisualGenerationCandidate(unsigned Tier,bool CanRefine,bool Coarse,bool HasOverrides){
        // Protected coarse overrides preserve the original quiescent drain
        // barrier; only noncritical work may be skipped for actionability.
        return Tier<=1||CanRefine||!Coarse||!HasOverrides;
    }
    struct SourceVisualGenerationSelection {
        enum Role:unsigned{Canonical=1,RequiredVolume=2,Height=4,NoncriticalVolume=8};
        std::optional<SourceVisualGenerationCandidate>Original,Volume,Root;
        unsigned Roles{};
        bool RequiredVolumeFirst{};
        void Consider(VisualTileKey Key,unsigned Tier,double Score,bool RootDependency=false){
            const SourceVisualGenerationCandidate Value{Key,Tier,Score};
            if(!Original||BeforeSourceVisualGeneration(Value,*Original,RequiredVolumeFirst))Original=Value;
            if(RootDependency&&Key.Kind==VisualTileKind::ExteriorHeight&&
                (!Root||BeforeSourceVisualGeneration(Value,*Root)))Root=Value;
            if(Key.Kind==VisualTileKind::ExteriorHeight)Roles|=Height;
            else if(Tier<=1)Roles|=Tier?RequiredVolume:Canonical;
            else{Roles|=NoncriticalVolume;if(!Volume||BeforeSourceVisualGeneration(Value,*Volume))Volume=Value;}
        }
        [[nodiscard]] std::optional<SourceVisualGenerationCandidate>Choose(unsigned Debt,bool Fair,bool RootTurn=false)const{
            if(Fair&&Debt>=3&&Original&&Original->Key.Kind==VisualTileKind::ExteriorHeight&&Volume&&
                !(Roles&(Canonical|RequiredVolume)))return Volume;
            // This is request ordering, never a source/readiness certificate.
            // Owed volume service and protected canonical inputs stay first.
            if(Fair&&RootTurn&&Root&&Original&&Original->Key.Kind==VisualTileKind::ExteriorHeight&&
                !(Roles&(Canonical|RequiredVolume)))return Root;
            return Original;
        }
    };
    inline std::uint8_t AdvanceSourceVisualGenerationDebt(std::uint8_t Debt,const SourceVisualGenerationCandidate&Issued,
        unsigned Roles,bool Fair){
        if(!Fair)return Debt;
        if(Issued.Key.Kind==VisualTileKind::ExteriorHeight&&(Roles&SourceVisualGenerationSelection::NoncriticalVolume))
            return std::uint8_t(std::min<unsigned>(3,unsigned(Debt)+1));
        if(Issued.Key.Kind==VisualTileKind::Volume&&Issued.Tier>1)return 0;
        return Debt; // protected volume service never erases accumulated debt
    }
}
