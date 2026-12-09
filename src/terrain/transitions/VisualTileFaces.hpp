#pragma once
#include "gargantuan/runtime/VisualTile.hpp"
#include "gargantuan/terrain/Surface.hpp"
#include <array>
#include <memory>
#include <limits>
namespace gargantuan::terrain {
    inline constexpr std::size_t VisualFaceSide=33,VisualFaceSamples=VisualFaceSide*VisualFaceSide;
    // Exact existing transition rejection: the fine 3x3 component disappears
    // at the four coarse corners. This is a refinement proof, never an air or
    // topology-compatibility proof. The full transition builder remains oracle.
    template<class Phase>
    [[nodiscard]] bool HasDisappearingVisualTransitionComponent(Phase IsSolid){
        const bool Corner=IsSolid(0);
        if(IsSolid(2)!=Corner||IsSolid(6)!=Corner||IsSolid(8)!=Corner)return false;
        for(unsigned I=0;I<9;++I)if(IsSolid(I)!=Corner)return true;
        return false;
    }
    struct VisualTileFace {
        std::array<Sample,VisualFaceSamples> Samples;
        std::array<SurfacePoint,VisualFaceSamples> Normals;
    };
    struct VisualTileFaces { std::array<VisualTileFace,6> Faces; };
    // Face order-X,+X,-Y,+Y,-Z,+Z. U cross V points out of the tile.
    [[nodiscard]] constexpr unsigned VisualFaceU(unsigned Face){constexpr std::array<unsigned,6>A{2,1,0,2,1,0};return A[Face];}
    [[nodiscard]] constexpr unsigned VisualFaceV(unsigned Face){constexpr std::array<unsigned,6>A{1,2,2,0,0,1};return A[Face];}
    [[nodiscard]] constexpr std::array<int,3> VisualFacePoint(unsigned Face,int U,int V){
        std::array<int,3>P{};P[Face/2]=(Face&1)?32:0;P[VisualFaceU(Face)]=U;P[VisualFaceV(Face)]=V;return P;
    }
    [[nodiscard]] std::shared_ptr<const VisualTileFaces> CaptureVisualTileFaces(std::span<const Sample> Halo,std::stop_token Stop={});
    struct VisualTileSurface {
        VisualTileKey Key;
        std::shared_ptr<const SurfaceMesh> Mesh;
        std::shared_ptr<const VisualTileFaces> Faces;
    };
    // Returns Degenerate for a contour mismatch requiring refinement. This
    // never publishes a mismatched MC33/transition-cell boundary.
    [[nodiscard]] SurfaceStatus BuildVisualTransitionFace(const VisualTileSurface&Fine,unsigned Face,
        const VisualTileSurface&Coarse,const SurfaceLimits&Limits,SurfaceMesh&Output,std::stop_token Stop={},
        std::size_t MaximumWorkBytes=std::numeric_limits<std::size_t>::max());
}
