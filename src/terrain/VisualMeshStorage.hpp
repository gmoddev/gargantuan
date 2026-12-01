#pragma once
#include "gargantuan/terrain/Surface.hpp"
#include "terrain/VisualMeshCodec.hpp"
#include <algorithm>
#include <bit>
#include <limits>

namespace gargantuan::terrain {
    // Worker-owned derived outputs only. Release growth slack before immutable
    // admission; all positions, topology, normals and material identities remain
    // exact. Canonical extraction and authoritative field storage are untouched.
    inline void CompactVisualMeshStorage(SurfaceMesh&Mesh){
        if(Mesh.Vertices.capacity()!=Mesh.Vertices.size())std::vector<SurfaceVertex>(Mesh.Vertices.begin(),Mesh.Vertices.end()).swap(Mesh.Vertices);
        if(Mesh.Indices.capacity()!=Mesh.Indices.size())std::vector<std::uint32_t>(Mesh.Indices.begin(),Mesh.Indices.end()).swap(Mesh.Indices);
    }

    // Final worker-owned presentation output only, after reconstruction and all
    // transition/cut operations. Every renderer consumes position, normal and
    // material; the canonical Base retains its distinct reconstruction metadata.
    // Bitwise keys preserve signed zero and every normal/material discontinuity.
    // No triangles, corner order, field data or canonical samples are changed.
    inline SurfaceStatus CompactVisualPresentationVertices(SurfaceMesh &Mesh,std::stop_token Stop={},std::size_t WorkBudget=std::numeric_limits<std::size_t>::max()){
        constexpr auto MaximumVertices=MaximumPackedVisualMeshVertices,MaximumIndices=MaximumPackedVisualMeshIndices;
        if(Mesh.Vertices.size()>MaximumVertices||Mesh.Indices.size()>MaximumIndices)return SurfaceStatus::WorkLimit;
        // Order, Remap and the largest possible replacement vertex vector
        // coexist with the separately charged input. Reject before allocation.
        if(Mesh.Vertices.size()>WorkBudget/(sizeof(SurfaceVertex)+2*sizeof(std::uint32_t)))return SurfaceStatus::WorkLimit;
        if(std::ranges::any_of(Mesh.Indices,[&](auto I){return I>=Mesh.Vertices.size();}))return SurfaceStatus::InvalidInput;
        if(Stop.stop_requested())return SurfaceStatus::Canceled;
        try{
            const auto Key=[&](std::uint32_t I){const auto&V=Mesh.Vertices[I];
                return std::array<std::uint32_t,7>{std::bit_cast<std::uint32_t>(V.Position.X),std::bit_cast<std::uint32_t>(V.Position.Y),
                    std::bit_cast<std::uint32_t>(V.Position.Z),std::bit_cast<std::uint32_t>(V.Normal.X),
                    std::bit_cast<std::uint32_t>(V.Normal.Y),std::bit_cast<std::uint32_t>(V.Normal.Z),V.Material};};
            std::vector<std::uint32_t> Order;Order.reserve(Mesh.Vertices.size());
            for(std::size_t I=0;I<Mesh.Vertices.size();++I)Order.push_back(static_cast<std::uint32_t>(I));
            std::ranges::sort(Order,[&](auto A,auto B){const auto X=Key(A),Y=Key(B);return X<Y||(X==Y&&A<B);});
            std::vector<std::uint32_t> Remap(Mesh.Vertices.size());std::size_t Unique{};
            for(std::size_t I=0;I<Order.size();){const auto First=Order[I];const auto K=Key(First);++Unique;
                do{Remap[Order[I++]]=First;}while(I<Order.size()&&Key(Order[I])==K);}
            if(Unique==Mesh.Vertices.size())return Stop.stop_requested()?SurfaceStatus::Canceled:SurfaceStatus::Success;
            std::vector<SurfaceVertex> Vertices;Vertices.reserve(Unique);
            for(std::size_t I=0;I<Mesh.Vertices.size();++I){const auto Canonical=Remap[I];
                if(Canonical==I){Remap[I]=static_cast<std::uint32_t>(Vertices.size());Vertices.push_back(Mesh.Vertices[I]);}
                else Remap[I]=Remap[Canonical];}
            if(Stop.stop_requested())return SurfaceStatus::Canceled;
            for(auto&I:Mesh.Indices)I=Remap[I];
            Mesh.Vertices.swap(Vertices);
            return SurfaceStatus::Success;
        }catch(const std::bad_alloc&){return SurfaceStatus::AllocationFailure;}
    }
}
