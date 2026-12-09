#pragma once
#include "terrain/ExteriorHeightReadEnvelope.hpp"
#include "gargantuan/runtime/VisualTile.hpp"
#include <span>

namespace gargantuan::terrain {
    // Operation-local geometry accelerator, not a freshness/absence witness.
    // Callers retain the original pure broad/no-anchor footprint predicate.
    // Anchored arbitrary dependency sets must not use spatial exclusion.
    // Unknown input runs the original predicate fully.
    class SourceHeightChangeCandidates {
        std::span<const VisualTileKey> Changes;
        unsigned Levels{};
        bool Known{};
    public:
        explicit SourceHeightChangeCandidates(std::span<const VisualTileKey> Values):Changes(Values){
            Known=std::ranges::is_sorted(Changes)&&std::ranges::all_of(Changes,[](auto K){
                return K.IsValid()&&K.Kind==VisualTileKind::ExteriorHeight&&ExteriorHeightKey{K.X,K.Z,K.Level}.IsValid();});
            if(Known)for(const auto K:Changes)Levels|=1u<<K.Level;
        }
        template<class Exact>bool Any(VisualTileKey Target,const ExteriorHeightDefinition*Definition,GridSpec Grid,Exact&&Predicate)const{
            const auto Full=[&]{return std::ranges::any_of(Changes,Predicate);};
            if(!Known||!Definition||!Grid.IsValid()||!Target.IsValid()||Target.Kind!=VisualTileKind::ExteriorHeight)return Full();
            const auto S=Grid.GetSpacing();const auto A=Target.Minimum(S);const auto Width=Target.Span()*S;
            ExteriorHeightReadUnion Bounds;Bounds.Include(*Definition,Grid,{Target.X,Target.Z,Target.Level},A.y);
            if(!Bounds.Known||Bounds.Empty)return Full();
            for(unsigned Level=0;Level<=VisualTileKey::MaximumLevel;++Level){
                if(!(Levels&(1u<<Level)))continue;
                const auto Stride=std::int64_t(1)<<Level,Span=32*Stride;
                const auto PeerWidth=Span*S,PeerBound=(double(VisualTileKey::CoordinateLimit)+Span)*S;
                // Every valid peer minimum is bounded on all THREE axes.
                // 3*PeerBound strictly bounds its Euclidean length. Include
                // the old broad footprint as well as the no-anchor envelope.
                auto Pad=.25*Stride*S+128*std::numeric_limits<float>::epsilon()*
                    (1+glm::length(glm::abs(A))+3*PeerBound+Width+PeerWidth);
                const auto Relative=std::max({PeerBound+std::abs(A.x),PeerBound+std::abs(A.z),Bounds.MaximumAbsY});
                auto ReadPad=.25*Stride*S;
                ReadPad+=64*std::numeric_limits<float>::epsilon()*(Bounds.MaximumM+Bounds.MaximumMagnitude+Relative+4*ReadPad);
                Pad=std::nextafter(std::max(Pad,ReadPad),std::numeric_limits<double>::infinity());
                if(!std::isfinite(Pad)||!std::isfinite(PeerBound))return Full();
                // The projection uses this FIXED level width, so it remains
                // monotone in integer X across interleaved levels/Y/Z values.
                const auto Begin=std::ranges::lower_bound(Changes,A.x,{},[&](auto K){return K.X*PeerWidth+PeerWidth+Pad;});
                const auto End=std::ranges::upper_bound(Changes,A.x+Width,{},[&](auto K){return K.X*PeerWidth-Pad;});
                for(auto At=Begin;At<End;++At)if(At->Level==Level&&Predicate(*At))return true;
            }
            return false;
        }
    };
    static_assert(sizeof(SourceHeightChangeCandidates)<=32);
}
