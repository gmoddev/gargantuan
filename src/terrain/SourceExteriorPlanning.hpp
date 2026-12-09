#pragma once
#include "terrain/SourceVisualCapacity.hpp"
#include "gargantuan/terrain/ExteriorHeightSource.hpp"
#include <limits>
#include <optional>
#include <set>
#include <cmath>
#include <vector>

namespace gargantuan::terrain {
    // Optional refinement demand, never an empty-space or surface certificate.
    // Keep every original all-Y domain; request canonical cells only in the
    // declared exterior top band at a mixed island's four-sided boundary.
    // The ordinary actual-geometry discovery still handles other Y levels.
    template<class Islands>
    std::optional<std::vector<VisualTileKey>>BuildSourceExteriorTopBandHints(const Islands&Values,GridSpec Grid,
        double MinimumY,double MaximumY,std::size_t Maximum){
        if(!Grid.IsValid()||!std::isfinite(MinimumY)||!std::isfinite(MaximumY)||MinimumY>MaximumY||
            Values.size()>1024||Maximum>3072)return {};
        const auto Span=32*Grid.GetSpacing(),Low=std::floor(MinimumY/Span),High=std::floor(MaximumY/Span);
        if(Low<-double(MaximumSampleCoordinate)/32||High>double(MaximumSampleCoordinate)/32||High-Low>=double(Maximum))return {};
        std::vector<VisualTileKey>Out;Out.reserve(Maximum);
        for(const auto&I:Values){if(!I.IsValid()||I.Level)return {};
            bool Boundary{};
            for(const auto O:std::array<std::array<int,2>,4>{{{-1,0},{1,0},{0,-1},{0,1}}})
                Boundary|=!Values.contains(ExteriorHeightKey{I.X+O[0],I.Z+O[1],0});
            if(!Boundary)continue;
            for(auto Y=std::int64_t(Low);Y<=std::int64_t(High);++Y){const VisualTileKey K{I.X,Y,I.Z,0};
                if(!K.IsValid()||Out.size()==Maximum)return {};Out.push_back(K);
            }
        }
        return Out;
    }
    // A pure planner's Records counts cumulative tree nodes, not live Tiles.
    // Each tree uses its selected per-profile cap; the owner separately admits
    // the actual mixed/retained Tile union against GetSourceExteriorCapacity.
    inline SourceVisualCapacity GetSourceExteriorPlanningCapacity(std::size_t TerrainResidentBytes){
        if(TerrainResidentBytes>=384u*1024u*1024u)return {2048,3072,2048};
        return GetSourceVisualCapacity(TerrainResidentBytes);
    }
    inline SourceVisualCapacity GetSourceExteriorHeightPlanningCapacity(std::size_t TerrainResidentBytes){
        if(TerrainResidentBytes>=384u*1024u*1024u)return {2048,3072,2048};
        return GetSourceVisualCapacity(TerrainResidentBytes);
    }
    // Shared height+volume leaf capacity does not enlarge either pure input.
    // Failure preserves every accepted feature; callers refuse the candidate.
    inline bool AddSourceExteriorRefinement(std::set<ExteriorHeightKey>&Targets,ExteriorHeightKey Key,
        std::size_t Maximum,bool&Changed){
        if(!Maximum||Maximum>2048||!Key.IsValid()||Targets.size()>Maximum)return false;
        const auto At=Targets.lower_bound(Key);if(At!=Targets.end()&&*At==Key)return true;
        if(Targets.size()>=Maximum)return false;
        Targets.emplace_hint(At,Key);Changed=true;return true;
    }
    inline std::size_t GetSourceExteriorRefinementWorkBytes(std::size_t Maximum){
        return !Maximum||Maximum>2048?SIZE_MAX:65536+Maximum*(sizeof(ExteriorHeightKey)+4*sizeof(void*));
    }
    inline bool StageSourceExteriorRefinement(const std::set<ExteriorHeightKey>&Current,std::set<ExteriorHeightKey>&Added,
        ExteriorHeightKey Key,std::size_t Maximum){
        if(!Maximum||Maximum>2048||!Key.IsValid()||Current.size()>Maximum)return false;
        if(Current.contains(Key)||Added.contains(Key))return true;
        if(Added.size()>=Maximum-Current.size())return false;
        Added.insert(Key);return true;
    }
    // Temporary structural staging, additional to the complete retained graph
    // and pure tree scratch. Includes union/Planned sets and change vectors,
    // candidate Needed keys/detached Tile nodes/reentry stamps, and both copied
    // refinement sets. Old/new payload pins remain independently charged.
    inline std::size_t GetSourceExteriorTileWorkBytes(std::size_t Records,std::size_t Leaves,
        std::size_t TileBytes,std::size_t Refinements){
        constexpr auto Maximum=std::numeric_limits<std::size_t>::max();
        std::size_t Result=65536;
        const auto Add=[&](std::size_t Count,std::size_t Bytes){
            if(Bytes&&Count>(Maximum-Result)/Bytes)return false;
            Result+=Count*Bytes;return true;
        };
        constexpr auto CandidateFixed=4*sizeof(VisualTileKey)+12*sizeof(void*);
        if(TileBytes>Maximum-CandidateFixed||
            !Add(Records,4*(sizeof(VisualTileKey)+4*sizeof(void*)))||
            !Add(Leaves,TileBytes+CandidateFixed)||
            !Add(Refinements,2*(sizeof(ExteriorHeightKey)+4*sizeof(void*))))return Maximum;
        return Result;
    }
    // Actual prospective execution records. Replacing one representation may
    // prune ONLY obsolete unpublished rows of that kind. Other-kind rows and
    // every existing Published row survive. A published empty certificate with
    // no Tile does not invent a new execution record. The owner stages new map
    // nodes and prunes before inserting; this helper confers no resource proof.
    template<class Current,class Desired,class Published>
    std::optional<std::set<VisualTileKey>> GetSourceExteriorTileKeys(const Current&Tiles,const Desired&Needed,
        const Published&Visible,VisualTileKind ReplacedKind,std::size_t MaximumRecords){
        if(ReplacedKind>VisualTileKind::ExteriorHeight)return {};
        std::set<VisualTileKey> Result;
        const auto Add=[&](VisualTileKey K){
            if(!K.IsValid())return false;
            if(Result.contains(K))return true;
            if(Result.size()==MaximumRecords)return false;
            Result.insert(K);return true;
        };
        for(const auto&[K,T]:Tiles){static_cast<void>(T);
            if((K.Kind!=ReplacedKind||Visible.contains(K)||Needed.contains(K))&&!Add(K))return {};
        }
        for(const auto&K:Needed)if(K.Kind!=ReplacedKind||!Add(K))return {};
        return Result;
    }
}
