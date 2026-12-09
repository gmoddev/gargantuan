#pragma once
#include <cstddef>
#include "gargantuan/terrain/Surface.hpp"
#include "gargantuan/runtime/VisualTile.hpp"

namespace gargantuan::terrain {
    struct SourceVisualCapacity {
        std::size_t Leaves{192},Records{256},Certificates{512};
        bool operator==(const SourceVisualCapacity&)const=default;
    };
    // Calibrated finite planning metadata profiles. Geometry, payload, worker
    // and renderer admission remain separate and can deny these maxima.
    inline SourceVisualCapacity GetSourceVisualCapacity(std::size_t TerrainResidentBytes){
        constexpr std::size_t MiB=1024u*1024u;
        if(TerrainResidentBytes>=128*MiB)return {1024,1536,2048};
        if(TerrainResidentBytes>=80*MiB)return {768,1024,2048};
        if(TerrainResidentBytes>=40*MiB)return {320,512,1024};
        if(TerrainResidentBytes>=24*MiB)return {256,384,768};
        return {};
    }
    // Shared height+volume metadata, distinct from either pure planner's bound.
    // High's actual512m plan exhausted1024 combined leaves while byte capacity
    // remained available. At>=256MiB the combined leaf partition can hold both
    // complete pure outputs; live/query records and certificates stay fixed.
    // Below the explicit384MiB exterior tier each pure planner stays<=1024/1536.
    inline SourceVisualCapacity GetSourceExteriorCapacity(std::size_t TerrainResidentBytes){
        // The1024m actual-game height plan exceeds1024leaves while global
        // byte headroom remains. This selected high profile admits one2K height
        // and one2K restricted-volume partition; bytes and final
        // publication remain independently charged and may still deny work.
        if(TerrainResidentBytes>=384u*1024u*1024u)return {4096,4096,2048};
        if(TerrainResidentBytes>=256u*1024u*1024u)return {2048,2304,2048};
        if(TerrainResidentBytes>=128u*1024u*1024u)return {1536,2304,2048};
        return GetSourceVisualCapacity(TerrainResidentBytes);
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
