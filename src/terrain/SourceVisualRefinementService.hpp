// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/runtime/VisualTile.hpp"
#include <cstddef>

namespace gargantuan::terrain {
    // Current desired-Tile scheduling provenance only, never geometry demand
    // or a currentness proof. No allocation or historical parent collection.
    template<class Tiles,class Keys>
    bool HasSourceVisualRefinementService(VisualTileKey Key,const Tiles&Current,const Keys&Forced){
        if(Key.Kind!=VisualTileKind::Volume)return false;
        for(;;){
            if(Forced.contains(Key))return true;
            if(const auto At=Current.find(Key);At!=Current.end()&&At->second.RefinementService)return true;
            if(Key.Level==VisualTileKey::MaximumLevel)return false;
            const auto Half=[](std::int64_t V){return V/2-(V%2<0);};
            Key={Half(Key.X),Half(Key.Y),Half(Key.Z),std::uint8_t(Key.Level+1)};
        }
    }
    template<class Keys,class Tiles>
    std::size_t InheritSourceVisualRefinementService(const Keys&Needed,Tiles&Current,Tiles&Added,const Keys&Forced){
        // Call ONLY after all candidate allocations/admission, before pruning
        // old parents. All desired siblings inherit before any parent retires.
        std::size_t Inherited{};
        for(const auto Key:Needed){
            const bool Service=HasSourceVisualRefinementService(Key,Current,Forced);
            if(const auto At=Current.find(Key);At!=Current.end()){Inherited+=Service&&!At->second.RefinementService;At->second.RefinementService=Service;}
            else if(const auto At=Added.find(Key);At!=Added.end()){Inherited+=Service&&!At->second.RefinementService;At->second.RefinementService=Service;}
        }
        for(auto&[Key,Tile]:Current)if(!Needed.contains(Key))Tile.RefinementService=false;
        return Inherited;
    }
}
