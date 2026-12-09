#pragma once
#include "terrain/transitions/VisualTileFaces.hpp"
#include "terrain/VisualPublicationNeighbors.hpp"
#include <bitset>

namespace gargantuan::terrain {
    struct VisualFaceCertificate {
        std::array<std::bitset<VisualFaceSamples>,6> Solid;
        std::array<std::int8_t,6> Uniform;
        std::bitset<6> Disappearing;
        bool Empty{};
        explicit VisualFaceCertificate(const VisualTileFaces&Faces,bool IsEmpty=false):Empty(IsEmpty){
            for(unsigned F=0;F<6;++F){for(std::size_t I=0;I<VisualFaceSamples;++I)Solid[F][I]=Faces.Faces[F].Samples[I].Density<0;
                Uniform[F]=Solid[F].none()?0:Solid[F].all()?1:-1;
                if(Uniform[F]<0)for(unsigned V=0;V<32&&!Disappearing[F];V+=2)for(unsigned U=0;U<32;U+=2)
                    if(HasDisappearingVisualTransitionComponent([&](unsigned I){return Solid[F][U+I%3+33*(V+I/3)];})){Disappearing[F]=true;break;}}
        }
        std::optional<bool> Phase(unsigned Face,VisualTileKey Key,VisualTileKey Other)const{
            if(Uniform[Face]>=0)return Uniform[Face]!=0;
            const std::array A{Key.X*Key.Span(),Key.Y*Key.Span(),Key.Z*Key.Span()},B{Other.X*Other.Span(),Other.Y*Other.Span(),Other.Z*Other.Span()};
            std::array<int,2> Low{},High{};
            const auto Floor=[](std::int64_t X,std::int64_t D){return X/D-(X%D<0);};
            const auto Ceil=[&](std::int64_t X,std::int64_t D){return -Floor(-X,D);};
            const std::array Axes{VisualFaceU(Face),VisualFaceV(Face)};
            for(unsigned I=0;I<2;++I){const auto Axis=Axes[I];
                // Closed lattice rectangle, including degenerate edge/point
                // contacts. Nonaligned contacts conservatively include their
                // surrounding cell; aligned boundaries add no unrelated cell.
                Low[I]=int(std::clamp<std::int64_t>(Floor(B[Axis]-A[Axis],Key.Stride()),0,32));
                High[I]=int(std::clamp<std::int64_t>(Ceil(B[Axis]+Other.Span()-A[Axis],Key.Stride()),0,32));}
            if(Low[0]==0&&Low[1]==0&&High[0]==32&&High[1]==32)return {};
            std::optional<bool> Result;
            for(int V=Low[1];V<=High[1];++V)for(int U=Low[0];U<=High[0];++U){
                const bool Phase=Solid[Face][U+33*V];
                if(Result&&*Result!=Phase)return {};
                Result=Phase;
            }
            return Result;
        }
    };
    // The caller must select this actual neighbor and use current source face
    // facts. Coordinates alone cannot make a same-level/edge/corner contact a
    // coarse face. Negative dyadic coordinates retain exact floor semantics.
    inline bool RequiresVisualTransitionRefinement(VisualTileKey Fine,unsigned Face,const VisualFaceCertificate&Certificate,VisualTileKey Coarse){
        const auto Neighbor=GetVisualCoveringCoarseNeighbor(Fine,Face);
        return Neighbor&&*Neighbor==Coarse&&Certificate.Disappearing[Face];
    }
    // An exemption concerns only the represented surface boundary. It does not
    // certify canonical air, collision, unsampled features or area readiness.
    inline bool HasNoVisualBoundary(VisualTileKey A,const VisualFaceCertificate&CA,VisualTileKey B,const VisualFaceCertificate&CB){
        const std::array LowA{A.X*A.Span(),A.Y*A.Span(),A.Z*A.Span()},LowB{B.X*B.Span(),B.Y*B.Span(),B.Z*B.Span()};
        bool Contact=false;
        for(unsigned Axis=0;Axis<3;++Axis){
            unsigned Face;
            if(LowA[Axis]+A.Span()==LowB[Axis])Face=Axis*2+1;
            else if(LowA[Axis]==LowB[Axis]+B.Span())Face=Axis*2;
            else continue;
            Contact=true;const auto X=CA.Phase(Face,A,B),Y=CB.Phase(Face^1,B,A);
            if(!X||!Y||*X!=*Y)return false;
        }
        return Contact;
    }
}
