#pragma once
#include "gargantuan/terrain/ExteriorHeightSource.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace gargantuan::terrain {
    inline bool ExteriorHeightCoreContact(ExteriorHeightKey A,ExteriorHeightKey B) noexcept {
        if(!A.IsValid()||!B.IsValid())return true;
        const auto Ax=A.X*A.Span(),Az=A.Z*A.Span(),Bx=B.X*B.Span(),Bz=B.Z*B.Span();
        return Ax<=Bx+B.Span()&&Bx<=Ax+A.Span()&&Az<=Bz+B.Span()&&Bz<=Az+A.Span();
    }
    // Native metadata only: all COMPLETE Wanted keys, before KnownAir/capacity
    // filtering. A rectangle overapproximates gaps; overlap/unknown never proves
    // independence. No address list, worker callback or authority is retained.
    struct SourcePhysicalDemandEnvelope {
        enum class Kind { Unknown,Empty,Bounded };
        Kind State{Kind::Unknown};
        std::int64_t MinX{},MinZ{},MaxX{},MaxZ{}; // closed sample-coordinate cores
        void Reset()noexcept{State=Kind::Unknown;}
        void Begin()noexcept{State=Kind::Empty;}
        void Include(ChunkKey K)noexcept{
            if(State==Kind::Unknown)return;
            if(!IsValid(K)){Reset();return;}
            const auto X=K.X*32,Z=K.Z*32;
            if(State==Kind::Empty){MinX=X;MinZ=Z;MaxX=X+32;MaxZ=Z+32;State=Kind::Bounded;}
            else{MinX=std::min(MinX,X);MinZ=std::min(MinZ,Z);MaxX=std::max(MaxX,X+32);MaxZ=std::max(MaxZ,Z+32);}
        }
        [[nodiscard]] bool Contacts(ExteriorHeightKey K)const noexcept{
            if(State==Kind::Unknown||!K.IsValid())return true;
            if(State==Kind::Empty)return false;
            const auto X=K.X*K.Span(),Z=K.Z*K.Span();
            return X<=MaxX&&MinX<=X+K.Span()&&Z<=MaxZ&&MinZ<=Z+K.Span();
        }
    };
    static_assert(sizeof(SourcePhysicalDemandEnvelope)<=64);

    // Complete superset of height numeric/decision reads in the reviewed
    // NO-potential-level0-anchor subset. Mixed/unknown callers must use their
    // existing exhaustive capture. World H/YOrigin, sample XZ keys, Grid units.
    inline bool ExteriorHeightReadPotential(const ExteriorHeightDefinition&D,GridSpec Grid,
        ExteriorHeightKey Target,double YOrigin,ExteriorHeightKey Peer)noexcept{
        if(!Grid.IsValid()||!Target.IsValid()||!Peer.IsValid()||!std::isfinite(YOrigin)||
            std::abs(YOrigin)>4194304||double(float(YOrigin))!=YOrigin||
            !std::numeric_limits<float>::is_iec559||!std::numeric_limits<double>::is_iec559||
            std::numeric_limits<float>::digits!=24||std::numeric_limits<double>::digits!=53||
            !std::isfinite(D.MinimumY)||!std::isfinite(D.MaximumY)||D.MinimumY>=D.MaximumY)return true;
        const auto H0=std::max(std::abs(D.MinimumY),std::abs(D.MaximumY));
        if(H0>MaximumSampleCoordinate*Grid.GetSpacing())return true;
        if(ExteriorHeightCoreContact(Target,Peer))return true; // includes all same-level halo/corner peers
        const auto S=Grid.GetSpacing(),W=Target.Span()*S,V=Peer.Span()*S;
        const auto X=Target.X*W,Z=Target.Z*W,A=Peer.X*V,B=Peer.Z*V;
        const auto Height=4*(1+H0);
        const auto Magnitude=2*(1+std::abs(YOrigin)+W)+Height;
        const auto M=std::max({std::abs(X),std::abs(Z),Magnitude});
        const auto Relative=std::max({std::abs(A-X),std::abs(YOrigin),std::abs(B-Z)});
        auto Pad=.25*Peer.Stride()*S;
        // Same grouping as Masters::Intersects, with a monotone top bound.
        Pad+=64*std::numeric_limits<float>::epsilon()*(M+Magnitude+Relative+4*Pad);
        Pad=std::nextafter(Pad,std::numeric_limits<double>::infinity());
        return X<=A+V+Pad&&A-Pad<=X+W&&Z<=B+V+Pad&&B-Pad<=Z+W;
    }

    // A conservative union of the ORIGINAL target-side read charts. Used only
    // to skip a complete negative scan inside one immutable Main query. A
    // contact/unknown result still executes the original per-target predicate.
    struct ExteriorHeightReadUnion {
        bool Known{true},Empty{true};double Spacing{};
        std::array<double,2>Minimum{},MaximumOrigin{},MaximumCore{};
        double MaximumMagnitude{},MaximumM{},MaximumAbsY{};
        void Include(const ExteriorHeightDefinition&D,GridSpec Grid,ExteriorHeightKey Target,double YOrigin)noexcept{
            if(!Known)return;
            if(!Grid.IsValid()||!Target.IsValid()||!std::isfinite(YOrigin)||std::abs(YOrigin)>4194304||
                double(float(YOrigin))!=YOrigin||!std::numeric_limits<float>::is_iec559||!std::numeric_limits<double>::is_iec559||
                std::numeric_limits<float>::digits!=24||std::numeric_limits<double>::digits!=53||
                !std::isfinite(D.MinimumY)||!std::isfinite(D.MaximumY)||D.MinimumY>=D.MaximumY){Known=false;return;}
            const auto H0=std::max(std::abs(D.MinimumY),std::abs(D.MaximumY)),S=Grid.GetSpacing();
            if(H0>MaximumSampleCoordinate*S||(!Empty&&Spacing!=S)){Known=false;return;}
            const auto W=Target.Span()*S,X=Target.X*W,Z=Target.Z*W;
            const auto Magnitude=2*(1+std::abs(YOrigin)+W)+4*(1+H0);
            const auto M=std::max({std::abs(X),std::abs(Z),Magnitude});
            if(Empty){Minimum=MaximumOrigin={X,Z};MaximumCore={X+W,Z+W};Spacing=S;Empty=false;}
            else for(unsigned Axis=0;Axis<2;++Axis){const auto Origin=Axis?Z:X;
                Minimum[Axis]=std::min(Minimum[Axis],Origin);MaximumOrigin[Axis]=std::max(MaximumOrigin[Axis],Origin);
                MaximumCore[Axis]=std::max(MaximumCore[Axis],Origin+W);}
            MaximumMagnitude=std::max(MaximumMagnitude,Magnitude);MaximumM=std::max(MaximumM,M);
            MaximumAbsY=std::max(MaximumAbsY,std::abs(YOrigin));
        }
        [[nodiscard]]bool Disjoint(ExteriorHeightKey Peer,GridSpec Grid)const noexcept{
            if(!Known||!Grid.IsValid()||!Peer.IsValid()||(!Empty&&Spacing!=Grid.GetSpacing()))return false;
            if(Empty)return true;
            const auto V=Peer.Span()*Spacing,A=Peer.X*V,B=Peer.Z*V;
            // IEEE monotonic extrema bound every original abs(Peer-Target).
            const auto Relative=std::max({std::abs(A-Minimum[0]),std::abs(A-MaximumOrigin[0]),MaximumAbsY,
                std::abs(B-Minimum[1]),std::abs(B-MaximumOrigin[1])});
            auto Pad=.25*Peer.Stride()*Spacing;
            Pad+=64*std::numeric_limits<float>::epsilon()*(MaximumM+MaximumMagnitude+Relative+4*Pad);
            Pad=std::nextafter(Pad,std::numeric_limits<double>::infinity());
            // Preserve the original floating-point grouping on both sides.
            return Minimum[0]>A+V+Pad||A-Pad>MaximumCore[0]||Minimum[1]>B+V+Pad||B-Pad>MaximumCore[1];
        }
    };
    static_assert(sizeof(ExteriorHeightReadUnion)<=128);
}
