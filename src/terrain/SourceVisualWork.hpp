#pragma once
#include "gargantuan/terrain/ChunkCodec.hpp"
#include <algorithm>
#include <limits>
#include <utility>

namespace gargantuan::terrain {
    inline constexpr std::size_t MinimumSourceVisualWorkBytes=4u*1024u*1024u;
    inline constexpr std::size_t MaximumSourceVisualWorkBytes=8u*1024u*1024u;
    inline constexpr std::size_t MinimumSourceVisualPayloadBytes=64u*1024u*1024u;
    inline constexpr std::size_t MaximumSourceVisualPayloadBytes=128u*1024u*1024u;
    inline std::size_t GetSourceVisualPayloadBudget(std::size_t Resident,std::size_t Prepared){
        if(Resident>=MaximumSourceVisualPayloadBytes||Prepared>=MaximumSourceVisualPayloadBytes-Resident)return MaximumSourceVisualPayloadBytes;
        return std::max(MinimumSourceVisualPayloadBytes,Resident+Prepared);
    }
    inline bool FitsSourceVisualPayload(std::size_t Used,std::size_t Reserved,std::size_t Limit){
        return Used<=Limit&&Reserved<=Limit-Used;
    }
    inline constexpr std::size_t MaximumVisualAuthoredSampleCacheBytes=4096u*(sizeof(std::pair<const SamplePoint,Sample>)+4*sizeof(void*));
    inline std::size_t GetSourceVisualWorkBudget(std::size_t TerrainPreparedBytes){
        if(TerrainPreparedBytes<MinimumSourceVisualWorkBytes)return 0;
        return TerrainPreparedBytes>=MaximumSourceVisualWorkBytes?MaximumSourceVisualWorkBytes:MinimumSourceVisualWorkBytes;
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
