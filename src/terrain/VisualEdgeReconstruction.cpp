#include "terrain/VisualEdgeReconstruction.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <glm/geometric.hpp>
namespace gargantuan::terrain {
    namespace {
        double Density(Sample S){return S.Density==0?.5:double(S.Density);}
        glm::dvec3 Point(SurfacePoint P){return {P.X,P.Y,P.Z};}
        std::int64_t&Axis(SamplePoint&P,unsigned A){return A==0?P.X:A==1?P.Y:P.Z;}
        std::int64_t Axis(const SamplePoint&P,unsigned A){return A==0?P.X:A==1?P.Y:P.Z;}
        float&Axis(SurfacePoint&P,unsigned A){return A==0?P.X:A==1?P.Y:P.Z;}
    }
    SurfaceStatus ReconstructVisualEdges(const SurfaceMesh&Source,VisualTileKey Key,GridSpec Grid,
        const VisualSampleReader&Read,SurfaceMesh&Output,std::stop_token Stop){
        if(!Key.IsValid()||!Grid.IsValid()||!Read||Source.Indices.size()%3)return SurfaceStatus::InvalidInput;
        try{
            SurfaceMesh Result=Source;
            const auto Stride=Key.Stride();const SamplePoint Origin{Key.X*Key.Span(),Key.Y*Key.Span(),Key.Z*Key.Span()};
            std::map<SamplePoint,Sample> Cache;
            const auto SampleAt=[&](SamplePoint P)->std::optional<Sample>{
                if(!IsValid(P))return AirSample;
                const auto At=Cache.find(P);if(At!=Cache.end())return At->second;
                auto Value=Read(P);if(!Value||!IsValid(*Value))return {};
                if(Cache.size()==4096)Cache.erase(Cache.begin());Cache.emplace(P,*Value);return Value;
            };
            for(auto&V:Result.Vertices){
                if(Stop.stop_requested())return SurfaceStatus::Canceled;
                if(V.EdgeAxis>2)continue;
                SamplePoint A{Origin.X+std::int64_t(std::llround(V.Position.X/Grid.GetSpacing()))*Stride,
                    Origin.Y+std::int64_t(std::llround(V.Position.Y/Grid.GetSpacing()))*Stride,
                    Origin.Z+std::int64_t(std::llround(V.Position.Z/Grid.GetSpacing()))*Stride};
                Axis(A,V.EdgeAxis)=Axis(Origin,V.EdgeAxis)+V.EdgeStart*Stride;
                auto B=A;Axis(B,V.EdgeAxis)+=Stride;
                auto DA=SampleAt(A),DB=SampleAt(B);if(!DA||!DB)return SurfaceStatus::InvalidInput;
                if((DA->Density<0)==(DB->Density<0))return SurfaceStatus::Degenerate;
                while(Axis(B,V.EdgeAxis)-Axis(A,V.EdgeAxis)>1){auto M=A;Axis(M,V.EdgeAxis)=(Axis(A,V.EdgeAxis)+Axis(B,V.EdgeAxis))/2;
                    // Integer floor midpoint remains strictly between negative
                    // endpoints too; all coordinates fit the bounded lattice.
                    if(Axis(M,V.EdgeAxis)<=Axis(A,V.EdgeAxis))Axis(M,V.EdgeAxis)=Axis(A,V.EdgeAxis)+1;
                    auto D=SampleAt(M);if(!D)return SurfaceStatus::InvalidInput;
                    if((D->Density<0)==(DA->Density<0)){A=M;DA=D;}else{B=M;DB=D;}}
                const auto T=Density(*DA)/(Density(*DA)-Density(*DB));
                Axis(V.Position,V.EdgeAxis)=float((Axis(A,V.EdgeAxis)+T-Axis(Origin,V.EdgeAxis))*Grid.GetSpacing()/Stride);
                glm::dvec3 Gradient{};
                for(unsigned D=0;D<3;++D){auto Low=A,High=A;--Axis(Low,D);++Axis(High,D);auto L=SampleAt(Low),H=SampleAt(High);if(!L||!H)return SurfaceStatus::InvalidInput;Gradient[D]=Density(*H)-Density(*L);}
                const auto Length=glm::length(Gradient);if(Length>0){Gradient/=Length;V.Normal={float(Gradient.x),float(Gradient.y),float(Gradient.z)};}
            }
            for(std::size_t I=0;I<Source.Indices.size();I+=3){
                const auto A=Source.Indices[I],B=Source.Indices[I+1],C=Source.Indices[I+2];
                if(A>=Source.Vertices.size()||B>=Source.Vertices.size()||C>=Source.Vertices.size())return SurfaceStatus::InvalidInput;
                const auto Before=glm::cross(Point(Source.Vertices[B].Position)-Point(Source.Vertices[A].Position),Point(Source.Vertices[C].Position)-Point(Source.Vertices[A].Position));
                const auto After=glm::cross(Point(Result.Vertices[B].Position)-Point(Result.Vertices[A].Position),Point(Result.Vertices[C].Position)-Point(Result.Vertices[A].Position));
                if(glm::dot(After,After)<=1e-14||glm::dot(Before,After)<=0)return SurfaceStatus::Degenerate;
            }
            Output=std::move(Result);return SurfaceStatus::Success;
        }catch(const std::bad_alloc&){return SurfaceStatus::AllocationFailure;}
    }
}
