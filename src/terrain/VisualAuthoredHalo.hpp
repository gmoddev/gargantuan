#pragma once
#include "gargantuan/runtime/VisualTile.hpp"
#include "gargantuan/terrain/Surface.hpp"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <new>

namespace gargantuan::terrain {
    inline constexpr std::size_t VisualAuthoredHaloSide=35;
    inline constexpr std::size_t VisualAuthoredHaloCount=35*35*35;
    inline constexpr std::size_t GetVisualAuthoredHaloOrderWorkBytes(){
        return sizeof(std::vector<std::uint16_t>)+VisualAuthoredHaloCount*sizeof(std::uint16_t)+65536;
    }
    inline SamplePoint GetVisualAuthoredHaloPoint(VisualTileKey Key,std::size_t Index){
        const auto S=Key.Stride(),N=Key.Span();
        return {Key.X*N-S+std::int64_t(Index%35)*S,
            Key.Y*N-S+std::int64_t(Index/35%35)*S,Key.Z*N-S+std::int64_t(Index/(35*35))*S};
    }
    // Same original X-fast destination indices, grouped by immutable canonical
    // page address. The existing two-page reader can verify/decode each page
    // once without retaining a whole coarse tile's decoded source closure.
    // Caller reserves this scratch alongside its halo/cache/read overlap.
    template<class Visit>
    SurfaceStatus VisitVisualAuthoredHalo(VisualTileKey Key,std::size_t MaximumWorkBytes,Visit&&Value,std::stop_token Stop={})try{
        static_assert(VisualAuthoredHaloCount<=std::numeric_limits<std::uint16_t>::max());
        if(!Key.IsValid()||Key.Kind!=VisualTileKind::Volume)return SurfaceStatus::InvalidInput;
        if(GetVisualAuthoredHaloOrderWorkBytes()>MaximumWorkBytes)return SurfaceStatus::WorkLimit;
        if(Stop.stop_requested())return SurfaceStatus::Canceled;
        std::vector<std::uint16_t>Order(VisualAuthoredHaloCount);
        for(std::size_t N=0;N<Order.size();++N)Order[N]=std::uint16_t(N);
        std::size_t Checks{};
        std::ranges::sort(Order,[&](auto A,auto B){
            if(!(++Checks%1024)&&Stop.stop_requested())throw SurfaceStatus::Canceled;
            const auto X=GetChunkKey(GetVisualAuthoredHaloPoint(Key,A)),Y=GetChunkKey(GetVisualAuthoredHaloPoint(Key,B));
            return X<Y||(X==Y&&A<B);
        });
        for(std::size_t N=0;N<Order.size();++N){
            if(!(N%64)&&Stop.stop_requested())return SurfaceStatus::Canceled;
            const auto At=Order[N];const auto Status=Value(std::size_t(At),GetVisualAuthoredHaloPoint(Key,At));
            if(Status!=SurfaceStatus::Success)return Status;
        }
        return SurfaceStatus::Success;
    }catch(SurfaceStatus Status){return Status;}
     catch(const std::bad_alloc&){return SurfaceStatus::AllocationFailure;}
}
