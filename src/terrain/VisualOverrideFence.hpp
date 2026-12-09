#pragma once
#include "gargantuan/terrain/RegionSource.hpp"
#include "gargantuan/runtime/VisualTile.hpp"
#include <algorithm>
#include <set>

namespace gargantuan::terrain {
    struct VisualOverrideIdentity {
        ChunkKey Key;
        AssetContentId Digest;
        bool Clear{};
        bool operator==(const VisualOverrideIdentity&)const=default;
    };
    inline bool VisualReadsOverride(VisualTileKey Tile,ChunkKey Key){
        const auto S=Tile.Stride(),N=Tile.Span();
        const std::array Low{Tile.X*N-S,Tile.Y*N-S,Tile.Z*N-S},High{Tile.X*N+34*S,Tile.Y*N+34*S,Tile.Z*N+34*S};
        const std::array P{Key.X*32,Key.Y*32,Key.Z*32};
        for(unsigned A=0;A<3;++A)if((Tile.Kind!=VisualTileKind::ExteriorHeight||A!=1)&&(P[A]>=High[A]||P[A]+32<=Low[A]))return false;
        return true;
    }
    inline std::vector<VisualOverrideIdentity> CaptureVisualOverrides(const SourceRegionMap&Overrides){
        std::vector<VisualOverrideIdentity> Result;Result.reserve(Overrides.size());
        for(const auto&[K,V]:Overrides)Result.push_back({K,V.Digest,!V.Bytes});return Result;
    }
    inline std::vector<ChunkKey> ChangedVisualOverrides(std::span<const VisualOverrideIdentity> Before,std::span<const VisualOverrideIdentity> After){
        std::vector<ChunkKey> Result;std::size_t A{},B{};
        while(A<Before.size()||B<After.size()){
            if(B==After.size()||(A<Before.size()&&Before[A].Key<After[B].Key))Result.push_back(Before[A++].Key);
            else if(A==Before.size()||After[B].Key<Before[A].Key)Result.push_back(After[B++].Key);
            else{if(Before[A]!=After[B])Result.push_back(Before[A].Key);++A;++B;}
        }return Result;
    }
    // Absence and explicit clear remain different identities. No chunk absence
    // is interpreted as canonical air, and no global source revision is a
    // substitute for validating the immutable regional read closure.
    inline std::vector<VisualOverrideIdentity> CaptureVisualOverrideClosure(std::span<const VisualOverrideIdentity> Overrides,std::span<const VisualTileKey> Tiles){
        std::vector<VisualOverrideIdentity> Result;
        for(const auto&V:Overrides)if(std::ranges::any_of(Tiles,[&](auto K){return VisualReadsOverride(K,V.Key);}))Result.push_back(V);
        return Result;
    }
    inline std::shared_ptr<const SourceRegionMap> CaptureVisualOverridePins(const SourceRegionMap&Overrides,VisualTileKey Tile){
        auto Result=std::make_shared<SourceRegionMap>();
        for(const auto&[K,V]:Overrides)if(VisualReadsOverride(Tile,K))Result->emplace(K,V);
        return Result;
    }
    inline std::size_t GetVisualOverridePinBytes(const SourceRegionMap&Overrides){
        auto Result=sizeof(SourceRegionMap)+Overrides.size()*(sizeof(SourceRegionMap::value_type)+3*sizeof(void*));
        std::set<const std::vector<std::uint8_t>*> Pins;
        for(const auto&[K,V]:Overrides)if(V.Bytes&&Pins.insert(V.Bytes.get()).second)Result+=sizeof(std::vector<std::uint8_t>)+V.Bytes->capacity();
        return Result;
    }
}
