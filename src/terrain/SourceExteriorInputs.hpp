#pragma once
#include "terrain/VisualOverrideFence.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <memory>

namespace gargantuan::terrain {
    struct RenderState;
    // Construction binding alone grants no freshness. The caller must first
    // validate the current complete negative-read closure. Only a sealed null
    // row outside that exact read envelope has no positive membership fact.
    template<class Row,class Needed>bool SourceExteriorHeightRowRequiresMembership(const Row&H,bool RowsBound,bool Envelope,bool HasTarget,Needed&&Read){
        return !(RowsBound&&Envelope&&HasTarget&&!H.Payload&&!Read(H.Key));
    }
    template<class Metadata,class Keys>bool SourceExteriorHeightMetadataCurrent(const Metadata&Value,const Keys&Current){
        return Value&&Value->size()==Current.size()&&std::ranges::equal(*Value,Current);
    }
    // Construction-time binding, not a currentness certificate. Full capture
    // seals its exact chart; localized worker input seals an ordered subset.
    // Main must still compare COMPLETE current metadata before reusing it.
    template<class Rows,class Metadata>bool SourceExteriorHeightRowsBound(const Rows&Values,const Metadata&Layout,GridSpec Grid,bool Subset=false){
        if(!Layout||!Grid.IsValid()||Layout->size()>2048||Values.size()>2048||
            (!Subset&&Values.size()!=Layout->size())||!std::ranges::is_sorted(*Layout)||
            std::adjacent_find(Layout->begin(),Layout->end())!=Layout->end()||
            !std::ranges::all_of(*Layout,[](auto K){return K.IsValid()&&K.Kind==VisualTileKind::ExteriorHeight;}))return false;
        std::size_t N{};std::optional<VisualTileKey>Prior;
        for(const auto&H:Values){
            if(!H.Key.IsValid()||H.Key.Kind!=VisualTileKind::ExteriorHeight||(Prior&&!(*Prior<H.Key)))return false;Prior=H.Key;
            if(H.YOrigin!=H.Key.Minimum(Grid.GetSpacing()).y||
                (Subset?!std::ranges::binary_search(*Layout,H.Key):(*Layout)[N]!=H.Key))return false;
            ++N;
        }
        return true;
    }
    inline bool SourceExteriorPhysicalReadCurrent(const std::weak_ptr<const RenderState>&Before,bool HadPhysical,
        const std::shared_ptr<const RenderState>&Current){
        return (!HadPhysical||!Before.expired())&&Before.lock()==Current;
    }
    // Retention only: the caller must already own a closed immutable parent
    // read set. This does not establish closure for arbitrary input rows.
    template<class Rows,class Reads>bool SourceExteriorHeightPositiveReadsRetained(const Rows&Before,const Rows&After,Reads&&Needed){
        for(const auto&H:Before)if(H.Payload&&Needed(H.Key)){
            const auto At=std::ranges::find(After,H.Key,[](const auto&V){return V.Key;});
            if(At==After.end()||At->Generation!=H.Generation||At->YOrigin!=H.YOrigin||At->Payload!=H.Payload)return false;
        }
        return true;
    }
    inline bool ExteriorReadsOverride(ExteriorHeightKey Key,ChunkKey Chunk){
        const auto S=Key.Stride(),N=Key.Span();
        return Chunk.X*32<Key.X*N+34*S&&Chunk.X*32+32>Key.X*N-S&&
            Chunk.Z*32<Key.Z*N+34*S&&Chunk.Z*32+32>Key.Z*N-S;
    }
    inline bool ExteriorHasOverrides(const RegionSource&Source,ExteriorHeightKey Key){
        return std::ranges::any_of(Source.GetOverrides(),[&](const auto&V){return ExteriorReadsOverride(Key,V.first);});
    }
    inline std::optional<ExteriorHeightRequest>CaptureExteriorRequest(const RegionSource&Source,ExteriorHeightKey Key,
        std::uint64_t Epoch,std::uint64_t Generation){
        if(!Source.GetExteriorHeight()||!Key.IsValid()||!Epoch||!Generation)return {};
        // Exact regional override identity includes all Y slabs, absence vs
        // explicit clear, and negative keys. No live map escapes Main.
        std::array<std::uint8_t,512*(3*8+32+1)>Bytes;std::size_t At{};
        const auto Put=[&](std::uint64_t V){for(unsigned I=0;I<8;++I)Bytes[At++]=std::uint8_t(V>>(I*8));};
        for(const auto&[K,V]:Source.GetOverrides())if(ExteriorReadsOverride(Key,K)){
            if(Bytes.size()-At<57)return {};
            Put(std::bit_cast<std::uint64_t>(K.X));Put(std::bit_cast<std::uint64_t>(K.Y));Put(std::bit_cast<std::uint64_t>(K.Z));
            std::copy(V.Digest.Bytes.begin(),V.Digest.Bytes.end(),Bytes.begin()+At);At+=32;Bytes[At++]=!V.Bytes;
        }
        ExteriorHeightRequest R{Key,Source.GetBinding(),Source.GetExteriorHeightBinding(),
            AssetContentId::Hash(std::span<const std::uint8_t>(Bytes.data(),At)),Epoch,Generation};
        return R.IsValid()?std::optional(R):std::nullopt;
    }
    inline VisualTileKey ExteriorRenderKey(ExteriorHeightKey Key,const ExteriorHeightDefinition&D,GridSpec Grid){
        const auto Y=std::floor(D.MinimumY/(Key.Span()*Grid.GetSpacing()));
        return {Key.X,std::int64_t(Y),Key.Z,Key.Level,VisualTileKind::ExteriorHeight};
    }
}
