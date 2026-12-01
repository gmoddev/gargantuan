#pragma once
#include <cstddef>
#include "gargantuan/terrain/Surface.hpp"
#include "gargantuan/runtime/VisualTile.hpp"

namespace gargantuan::terrain {
    struct SourceVisualCapacity {
        std::size_t Leaves{192},Records{256},Certificates{512};
        bool operator==(const SourceVisualCapacity&)const=default;
    };
    // Calibrated immutable planning metadata bounds. Geometry, payload, worker
    // and renderer admission remain separate and can deny these maxima.
    inline SourceVisualCapacity GetSourceVisualCapacity(std::size_t TerrainResidentBytes){
        constexpr std::size_t MiB=1024u*1024u;
        if(TerrainResidentBytes>=80*MiB)return {768,1024,2048};
        if(TerrainResidentBytes>=40*MiB)return {320,512,1024};
        if(TerrainResidentBytes>=24*MiB)return {256,384,768};
        return {};
    }
    inline bool RefineVisualExtractionWorkLimit(std::uint8_t Level,SurfaceStatus Status){
        return Level>0&&Status==SurfaceStatus::WorkLimit;
    }
    // A cache reload has the same source/override identity. It cannot erase a
    // previously established need for exact refinement of this coarse tile.
    inline bool PreserveVisualRefinement(bool Previous,bool Discovered){return Previous||Discovered;}
    inline unsigned GetSourceVisualRequestTier(VisualTileKey Key,std::span<const VisualTileKey>Required,bool Priority,bool Refinement=false,bool RequiredVolume=false){
        if(!Key.Level&&std::ranges::find(Required,Key)!=Required.end())return 0;
        if(RequiredVolume)return 1;
        if(Refinement)return 2;
        return Priority?3:4;
    }
}
