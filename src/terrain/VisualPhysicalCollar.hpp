#pragma once
#include "terrain/RenderStage.hpp"
#include <cmath>
#include <set>
#include <bit>

namespace gargantuan::terrain {
    // Select already forbids fallback through these ancestors until their
    // canonical collar descendants form a complete compatible cover. Their
    // immutable face facts remain useful; unpublished mesh payloads do not.
    inline bool IsUnpublishedCollarAncestor(VisualTileKey Key,bool PlannedLeaf,bool Published,
        std::span<const VisualTileKey> Required){
        return Key.Level&&!PlannedLeaf&&!Published&&std::ranges::any_of(Required,[&](const auto&Fine){return Key.Contains(Fine);});
    }
    template<class HasPlannedChild>
    inline bool IsUnpublishedPlannedAncestor(VisualTileKey Key,bool PlannedLeaf,bool Published,HasPlannedChild Contains){
        if(!Key.Level||PlannedLeaf||Published)return false;
        const auto Children=Key.Children();
        return std::ranges::all_of(Children,Contains);
    }
    // Only an exposed actual surface contour requires an exact neighboring
    // visual tile. Solid/air volume faces without mesh edges add no demand.
    inline std::optional<std::vector<VisualTileKey>> CaptureVisualPhysicalCollar(const RenderState&Fine,GridSpec Grid){
        if(!Grid.IsValid())return {};
        std::set<VisualTileKey> Required;
        const float Span=float(32*Grid.GetSpacing()),Epsilon=float(Grid.GetSpacing()*1e-5);
        const auto Axis=[](SurfacePoint P,unsigned A){return A==0?P.X:A==1?P.Y:P.Z;};
        for(const auto&[Key,Chunk]:Fine.Chunks){
            const auto Mesh=Chunk.Source.lock();if(!Mesh||Mesh->Spacing!=Grid.GetSpacing()||Mesh->Indices.size()%3)return {};
            // Actual surface points on two/three chunk boundary planes need
            // canonical diagonal contact too. Otherwise a remote2:1 patch can
            // alter the shared physical corner despite exact face neighbors.
            // Referenced surface vertices only: no uniform26-volume padding.
            for(const auto Index:Mesh->Indices){
                if(Index>=Mesh->Vertices.size())return {};const auto P=Mesh->Vertices[Index].Position;
                std::array<int,3> Direction{};unsigned Boundaries{};
                for(unsigned A=0;A<3;++A){if(std::abs(Axis(P,A))<=Epsilon)Direction[A]=-1;
                    else if(std::abs(Axis(P,A)-Span)<=Epsilon)Direction[A]=1;
                    Boundaries+=Direction[A]!=0;}
                if(Boundaries<2)continue;
                for(unsigned Mask=1;Mask<8;++Mask){if(std::popcount(Mask)<2)continue;
                    ChunkKey Neighbor=Key;bool Contact=true;
                    for(unsigned A=0;A<3;++A)if(Mask&(1u<<A)){if(!Direction[A]){Contact=false;break;}auto&V=A==0?Neighbor.X:A==1?Neighbor.Y:Neighbor.Z;V+=Direction[A];}
                    if(!Contact||Fine.Chunks.contains(Neighbor))continue;
                    const VisualTileKey Tile{Neighbor.X,Neighbor.Y,Neighbor.Z,0};if(!Tile.IsValid())return {};Required.insert(Tile);
                }
            }
            for(unsigned Face=0;Face<6;++Face){
                auto Neighbor=Key;auto&A=Face/2==0?Neighbor.X:Face/2==1?Neighbor.Y:Neighbor.Z;A+=(Face&1)?1:-1;
                if(Fine.Chunks.contains(Neighbor))continue;
                const auto Boundary=(Face&1)?Span:0.f;
                bool Contour=false;
                for(std::size_t I=0;I<Mesh->Indices.size()&&!Contour;I+=3)for(unsigned E=0;E<3;++E){
                    const auto A=Mesh->Indices[I+E],B=Mesh->Indices[I+(E+1)%3];
                    if(A>=Mesh->Vertices.size()||B>=Mesh->Vertices.size())return {};
                    const auto P=Mesh->Vertices[A].Position,Q=Mesh->Vertices[B].Position;
                    if(std::abs(Axis(P,Face/2)-Boundary)<=Epsilon&&std::abs(Axis(Q,Face/2)-Boundary)<=Epsilon&&
                        std::abs(P.X-Q.X)+std::abs(P.Y-Q.Y)+std::abs(P.Z-Q.Z)>Epsilon){Contour=true;break;}
                }
                if(Contour){VisualTileKey Tile{Neighbor.X,Neighbor.Y,Neighbor.Z,0};if(!Tile.IsValid())return {};Required.insert(Tile);}
            }
        }
        return std::vector<VisualTileKey>(Required.begin(),Required.end());
    }
}
