#pragma once
#include "terrain/RenderStage.hpp"
#include "terrain/VisualPublicationCover.hpp"
#include "gargantuan/terrain/ExteriorHeightSource.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>

namespace gargantuan::terrain {
    struct ExteriorDrawFootprint{
        std::array<double,2>Minimum{},Maximum{};
    };
    struct ExteriorCommittedNoDrawState{
        VisualPublishedContent Published;
        bool HasDraw{},HasPayload{},EmptyCertificate{},PublishedMesh{},RenderRow{},DrawIdentity{};
    };
    // A missing renderer row is not a certificate. This branch recognizes only
    // committed empty-surface history for withdrawal, never new air or current
    // coverage. The caller must prove every current demand/support role absent.
    inline bool ExteriorCommittedNoDrawRetirement(const ExteriorCommittedNoDrawState&S)noexcept{
        return S.Published.Epoch&&S.Published.Generation&&!S.HasDraw&&!S.HasPayload&&S.EmptyCertificate&&
            !S.PublishedMesh&&!S.RenderRow&&!S.DrawIdentity;
    }
    // Required is the global planning input union, including durable edits.
    // BuildExteriorHeightPlan consumes a requirement only below a current root.
    // This role test grants no physical/read/coverage exemption; callers still
    // validate keys and prove all independent support roles absent.
    inline bool ExteriorHeightRequirementInRoots(ExteriorHeightKey Key,std::span<const ExteriorHeightKey>Roots)noexcept{
        return std::ranges::any_of(Roots,[&](auto Root){return Root.Contains(Key);});
    }
    inline bool ExteriorFootprintsTouch(const ExteriorDrawFootprint&A,const ExteriorDrawFootprint&B)noexcept{
        return A.Minimum[0]<=B.Maximum[0]&&B.Minimum[0]<=A.Maximum[0]&&
            A.Minimum[1]<=B.Maximum[1]&&B.Minimum[1]<=A.Maximum[1];
    }
    struct ExteriorDrawEnvelope{
        bool Known{true},Empty{true};ExteriorDrawFootprint Bounds;
        void Include(std::optional<ExteriorDrawFootprint>Value)noexcept{
            if(!Value){Known=false;return;}
            if(Empty){Bounds=*Value;Empty=false;return;}
            for(unsigned A=0;A<2;++A){Bounds.Minimum[A]=std::min(Bounds.Minimum[A],Value->Minimum[A]);
                Bounds.Maximum[A]=std::max(Bounds.Maximum[A],Value->Maximum[A]);}
        }
        bool Touches(const ExteriorDrawFootprint&Value)const noexcept{
            return !Known||(!Empty&&ExteriorFootprintsTouch(Bounds,Value));
        }
    };
    // Full numerical35-node halo, not only the clipped fallback domain. This
    // XZ support remains required before a current volume has a renderer row.
    inline std::optional<ExteriorDrawFootprint>ExteriorVolumeHaloFootprint(VisualTileKey Key,GridSpec Grid)noexcept{
        if(!Key.IsValid()||Key.Kind!=VisualTileKind::Volume||!Grid.IsValid())return {};
        const auto Low=Key.Minimum(Grid.GetSpacing());const auto Step=Key.Stride()*Grid.GetSpacing();
        ExteriorDrawFootprint Result{{Low.x-Step,Low.z-Step},{Low.x+34*Step,Low.z+34*Step}};
        for(unsigned A=0;A<2;++A)if(!std::isfinite(Result.Minimum[A])||!std::isfinite(Result.Maximum[A])||Result.Minimum[A]>Result.Maximum[A])return {};
        return Result;
    }
    inline std::optional<ExteriorDrawFootprint>ExteriorLogicalFootprint(VisualTileKey Key,GridSpec Grid)noexcept{
        if(!Key.IsValid()||!Grid.IsValid())return {};
        const auto Low=Key.Minimum(Grid.GetSpacing());const auto Span=Key.Span()*Grid.GetSpacing();
        ExteriorDrawFootprint Result{{Low.x,Low.z},{Low.x+Span,Low.z+Span}};
        for(unsigned A=0;A<2;++A)if(!std::isfinite(Result.Minimum[A])||!std::isfinite(Result.Maximum[A])||Result.Minimum[A]>Result.Maximum[A])return {};
        return Result;
    }
    // Only captured finite pure translations are supported. Both native and
    // float-rounded world endpoints bound what the actual renderer can draw.
    inline std::optional<ExteriorDrawFootprint>ExteriorPublishedFootprint(VisualTileKey Key,GridSpec Grid,const RenderChunk&Draw)noexcept{
        auto Result=ExteriorLogicalFootprint(Key,Grid);
        if(!std::numeric_limits<float>::is_iec559||!std::numeric_limits<double>::is_iec559||
            std::numeric_limits<float>::digits!=24||std::numeric_limits<double>::digits!=53)return {};
        if(!Result||!Draw.Resource.Mesh.IsValid()||!Draw.Resource.Vertices||Draw.Resource.Vertices->empty()||
            !Draw.Resource.HasIndexData()||!Draw.Resource.GetIndexCount()||!Draw.Draw.Mesh||*Draw.Draw.Mesh!=Draw.Resource.Mesh)return {};
        const auto&M=Draw.Draw.Item.ModelMatrix;const auto&B=Draw.Resource.Bounds;
        for(unsigned C=0;C<4;++C)for(unsigned R=0;R<4;++R){
            if(!std::isfinite(M[C][R]))return {};
            if(!(C==3&&R<3)&&M[C][R]!=(C==R?1.f:0.f))return {};
        }
        for(unsigned A=0;A<3;++A)if(!std::isfinite(B.Minimum[A])||!std::isfinite(B.Maximum[A])||B.Minimum[A]>B.Maximum[A])return {};
        for(unsigned A=0;A<2;++A){const auto Axis=A?2u:0u;
            const auto Low=double(B.Minimum[Axis])+double(M[3][Axis]),High=double(B.Maximum[Axis])+double(M[3][Axis]);
            const float RoundedLow=B.Minimum[Axis]+M[3][Axis],RoundedHigh=B.Maximum[Axis]+M[3][Axis];
            if(!std::isfinite(Low)||!std::isfinite(High)||!std::isfinite(RoundedLow)||!std::isfinite(RoundedHigh)||Low>High)return {};
            const auto Magnitude=1+std::max({std::abs(Low),std::abs(High),std::abs(double(M[3][Axis])),Key.Span()*Grid.GetSpacing()});
            const auto Pad=64*std::numeric_limits<float>::epsilon()*Magnitude+std::numeric_limits<float>::min();
            const auto Minimum=std::min({Result->Minimum[A],Low,double(RoundedLow)})-Pad;
            const auto Maximum=std::max({Result->Maximum[A],High,double(RoundedHigh)})+Pad;
            if(!std::isfinite(Pad)||!std::isfinite(Minimum)||!std::isfinite(Maximum))return {};
            Result->Minimum[A]=std::nextafter(Minimum,-std::numeric_limits<double>::infinity());
            Result->Maximum[A]=std::nextafter(Maximum,std::numeric_limits<double>::infinity());
        }
        return Result;
    }
    // The existing physical-demand reader accepts dyadic XZ squares. Cover the
    // actual union at the candidate's existing LOD; cap/invalid means RETAIN.
    template<class Contact>bool ExteriorPhysicalDemandTouches(const ExteriorDrawFootprint&Footprint,VisualTileKey Key,GridSpec Grid,Contact&&Value){
        if(!Key.IsValid()||!Grid.IsValid())return true;
        const auto Span=Key.Span()*Grid.GetSpacing();std::array<std::int64_t,2>Low{},High{};
        std::size_t Count=1;
        for(unsigned A=0;A<2;++A){
            if(!std::isfinite(Footprint.Minimum[A])||!std::isfinite(Footprint.Maximum[A])||Footprint.Minimum[A]>Footprint.Maximum[A])return true;
            const auto First=std::ceil(Footprint.Minimum[A]/Span)-1;
            const auto Last=std::floor(Footprint.Maximum[A]/Span);
            if(!std::isfinite(First)||!std::isfinite(Last)||First<-double(VisualTileKey::CoordinateLimit)||Last>double(VisualTileKey::CoordinateLimit)||Last<First||Last-First>=64)return true;
            Low[A]=std::int64_t(First);High[A]=std::int64_t(Last);
            const auto Width=std::size_t(High[A]-Low[A]+1);if(Width>64/Count)return true;Count*=Width;
        }
        for(auto X=Low[0];X<=High[0];++X)for(auto Z=Low[1];Z<=High[1];++Z){
            const ExteriorHeightKey Cell{X,Z,Key.Level};if(!Cell.IsValid()||Value(Cell))return true;}
        return false;
    }
}
