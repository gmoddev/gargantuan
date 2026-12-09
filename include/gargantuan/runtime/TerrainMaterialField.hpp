#pragma once
#include <cstddef>
#include <cstdint>
#include <array>
#include <cmath>
#include <limits>

namespace gargantuan {
    // Closed derived-display contracts, never authoritative density formats.
    enum class TerrainMaterialFieldMode:std::uint8_t {VolumeV1=1,SurfaceLayersV1=2,SurfaceLayersTransitionV1=3};
    inline constexpr std::size_t MaximumTerrainMaterialTransitionViews=8;
    inline constexpr std::size_t MaximumTerrainMaterialAtlasSamples=35u*(1u+35u*MaximumTerrainMaterialTransitionViews)*35u;
    static_assert(MaximumTerrainMaterialTransitionViews<=8,"height material witness mask is eight bits");
    constexpr bool IsSurfaceMaterialField(TerrainMaterialFieldMode Mode){return Mode==TerrainMaterialFieldMode::SurfaceLayersV1||Mode==TerrainMaterialFieldMode::SurfaceLayersTransitionV1;}
    constexpr bool IsTerrainMaterialFieldMode(TerrainMaterialFieldMode Mode){
        return Mode==TerrainMaterialFieldMode::VolumeV1||IsSurfaceMaterialField(Mode);
    }
    constexpr bool IsTerrainMaterialFieldShape(TerrainMaterialFieldMode Mode,std::uint32_t X,std::uint32_t Y,std::uint32_t Z,std::size_t Count){
        if(IsSurfaceMaterialField(Mode))return X==35&&Y==1&&Z==35&&Count==35u*35u;
        return Mode==TerrainMaterialFieldMode::VolumeV1&&X>=4&&Y>=4&&Z>=4&&X<=35&&Y<=35&&Z<=35&&std::size_t(X)*Y*Z==Count;
    }
    // Origin is the master's CORE geometric origin in this mesh's chart, not
    // stored halo sample0. Shader texel addressing adds1. Core maximum is
    // Origin+(Extent-3)*Spacing; SurfaceLayers ignores Y. AtlasY is derived.
    struct TerrainMaterialFieldView {
        TerrainMaterialFieldMode Mode{TerrainMaterialFieldMode::VolumeV1};
        std::array<std::uint32_t,3> Extent{};
        std::array<double,3> Origin{};
        double Spacing{1};
        bool operator==(const TerrainMaterialFieldView&)const=default;
    };
    struct TerrainMaterialTransitionLayout {
        // Per-view finite WORLD region falloff width, rebased with its chart.
        // Native cohort proof must propagate all higher-priority regions to
        // every affected height tile/master, including diagonal neighbors.
        std::array<double,MaximumTerrainMaterialTransitionViews> Widths{};
        bool operator==(const TerrainMaterialTransitionLayout&)const=default;
    };
    inline bool IsTerrainMaterialViewValid(const TerrainMaterialFieldView&View,std::size_t Samples){
        if(View.Mode!=TerrainMaterialFieldMode::VolumeV1&&View.Mode!=TerrainMaterialFieldMode::SurfaceLayersV1)return false;
        if(!IsTerrainMaterialFieldShape(View.Mode,View.Extent[0],View.Extent[1],View.Extent[2],Samples)||
            !std::isfinite(View.Spacing)||View.Spacing<.5||View.Spacing>1048576.)return false;
        for(const auto V:View.Origin)if(!std::isfinite(V)||std::abs(V)>33554432.)return false;
        return true;
    }
    inline bool IsTerrainMaterialTransitionLayoutValid(const TerrainMaterialTransitionLayout&Layout,std::size_t Views,double Spacing){
        if(!Views||Views>MaximumTerrainMaterialTransitionViews||!std::isfinite(Spacing)||Spacing<.5||Spacing>1048576.)return false;
        for(unsigned I=0;I<MaximumTerrainMaterialTransitionViews;++I){const auto W=Layout.Widths[I];if(!std::isfinite(W)||(I>=Views?W!=0:W<=0||W>262144.||static_cast<float>(W)<=0))return false;}
        return true;
    }
    inline bool IsTerrainMaterialRegionWidthValid(double Width,const TerrainMaterialFieldView&View){
        if(!std::isfinite(Width)||!std::isfinite(View.Spacing)||View.Spacing<.5||View.Spacing>1048576.||Width<=0||Width>.25*View.Spacing)return false;
        const auto Normalized=static_cast<float>(Width)/static_cast<float>(View.Spacing);
        return std::isfinite(Normalized)&&Normalized>=std::numeric_limits<float>::min();
    }
    // Stable translation-invariant order: height first (coarsest last), then
    // canonical volume; ties use core origin. Canonical overlap coherence and
    // propagated higher-priority layouts are OWNER proofs, never inferred here.
    inline bool TerrainMaterialViewBefore(const TerrainMaterialFieldView&A,const TerrainMaterialFieldView&B){
        if(A.Mode!=B.Mode)return A.Mode==TerrainMaterialFieldMode::SurfaceLayersV1;
        if(A.Spacing!=B.Spacing)return A.Spacing<B.Spacing;
        for(const auto Axis:{0u,2u,1u}){if(Axis==1&&A.Mode==TerrainMaterialFieldMode::SurfaceLayersV1)continue;
            if(A.Origin[Axis]!=B.Origin[Axis])return A.Origin[Axis]<B.Origin[Axis];}
        return A.Extent<B.Extent;
    }
    inline double TerrainMaterialRegionInfluence(const TerrainMaterialFieldView&V,double Width,const std::array<double,3>&Point){
        double Result=1;for(unsigned A=0;A<3;++A){if(A==1&&V.Mode==TerrainMaterialFieldMode::SurfaceLayersV1)continue;
            const auto P=(Point[A]-V.Origin[A])/V.Spacing,Core=double(V.Extent[A])-3;
            const auto Distance=P<0?-P:P>Core?P-Core:0.;const auto T=Distance/(Width/V.Spacing);
            if(T>=1)return 0;if(T>0)Result*=1-T*T*(3-2*T);
        }return Result;
    }
    // Clip each actual triangle to every finite expanded native core before
    // checking full stencil support. Positive mass, source/material revisions
    // and global cohort/layout closure remain separate native owner witnesses.
    template<class GetView,class GetPoint>
    bool IsTerrainMaterialTransitionGeometryValid(const TerrainMaterialTransitionLayout&Layout,double Spacing,
        std::size_t Views,std::size_t IndexCount,GetView View,GetPoint Point){
        using Position=std::array<double,3>;if(!std::isfinite(Spacing)||Spacing<.5||Spacing>1048576.||IndexCount%3)return false;const auto Span=32*Spacing;
        if(!IsTerrainMaterialTransitionLayoutValid(Layout,Views,Spacing))return false;
        for(std::size_t Triangle=0;Triangle<IndexCount;Triangle+=3){std::array<Position,12> Original{};
            for(unsigned I=0;I<3;++I){Original[I]=Point(Triangle+I);for(const auto V:Original[I])if(!std::isfinite(V))return false;
                if(Original[I][0]<0||Original[I][0]>Span||Original[I][2]<0||Original[I][2]>Span)return false;}
            for(std::size_t At=0;At<Views;++At){const auto&Chart=View(At);const auto Width=Layout.Widths[At]/Chart.Spacing;
                auto Polygon=Original;std::size_t Count=3;
                for(unsigned Plane=0;Plane<6&&Count;++Plane){const auto Axis=Plane/2;if(Axis==1&&Chart.Mode==TerrainMaterialFieldMode::SurfaceLayersV1)continue;
                    const auto Distance=[&](const Position&P){const auto V=(P[Axis]-Chart.Origin[Axis])/Chart.Spacing;return Plane&1?double(Chart.Extent[Axis])-3+Width-V:V+Width;};
                    std::array<Position,12> Next{};std::size_t N=0;
                    auto Previous=Polygon[Count-1];auto PreviousD=Distance(Previous);
                    for(std::size_t I=0;I<Count;++I){const auto Current=Polygon[I];const auto D=Distance(Current);
                        if((D>=0)!=(PreviousD>=0)){if(N==Next.size())return false;const auto T=PreviousD/(PreviousD-D);Position Q{};
                            for(unsigned Axis=0;Axis<3;++Axis)Q[Axis]=Previous[Axis]+T*(Current[Axis]-Previous[Axis]);Next[N++]=Q;}
                        if(D>=0){if(N==Next.size())return false;Next[N++]=Current;}Previous=Current;PreviousD=D;
                    }Polygon=Next;Count=N;
                }
                for(std::size_t I=0;I<Count;++I)for(unsigned Axis=0;Axis<3;++Axis){if(Axis==1&&Chart.Mode==TerrainMaterialFieldMode::SurfaceLayersV1)continue;
                    const auto P=(Polygon[I][Axis]-Chart.Origin[Axis])/Chart.Spacing;
                    if(!std::isfinite(P)||P<-.5||P>double(Chart.Extent[Axis])-2.5)return false;}
            }
        }return true;
    }
}
