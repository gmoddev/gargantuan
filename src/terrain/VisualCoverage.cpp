#include "terrain/VisualCoverage.hpp"
#include "terrain/VisualWorkMemory.hpp"
#include "terrain/ThroughputTrace.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
namespace gargantuan::terrain {
    namespace {
        float Axis(SurfacePoint P,unsigned A){return A==0?P.X:A==1?P.Y:P.Z;}
        SurfacePoint Blend(SurfacePoint A,SurfacePoint B,float T){return {A.X+(B.X-A.X)*T,A.Y+(B.Y-A.Y)*T,A.Z+(B.Z-A.Z)*T};}
        SurfaceVertex Interpolate(const SurfaceVertex&A,const SurfaceVertex&B,float T){
            auto V=A;V.Position=Blend(A.Position,B.Position,T);V.Normal=Blend(A.Normal,B.Normal,T);
            const auto Length=std::sqrt(V.Normal.X*V.Normal.X+V.Normal.Y*V.Normal.Y+V.Normal.Z*V.Normal.Z);
            if(Length>0){V.Normal.X/=Length;V.Normal.Y/=Length;V.Normal.Z/=Length;}
            V.EdgeAxis=3;return V;
        }
        using Polygon=std::pmr::vector<SurfaceVertex>;
        std::pair<Polygon,Polygon> Split(const Polygon&P,unsigned A,float Boundary,bool Less){
            Polygon Inside{P.get_allocator().resource()},Outside{P.get_allocator().resource()};Inside.reserve(P.size()+1);Outside.reserve(P.size()+1);
            for(std::size_t I=0;I<P.size();++I){
                const auto&V=P[I];const auto&W=P[(I+1)%P.size()];
                const auto D=Axis(V.Position,A)-Boundary,E=Axis(W.Position,A)-Boundary;
                const bool In=Less?D<=0:D>=0,NextIn=Less?E<=0:E>=0;
                (In?Inside:Outside).push_back(V);
                if(In!=NextIn){const auto T=D/(D-E);auto Point=Interpolate(V,W,T);Inside.push_back(Point);Outside.push_back(Point);}
            }
            return {std::move(Inside),std::move(Outside)};
        }
    }
    SurfaceStatus SubtractVisualCoverage(const SurfaceMesh&Source,std::span<const VisualCoverageBox>Coverage,
        const SurfaceLimits&Limits,SurfaceMesh&Output,std::stop_token Stop,bool*Changed,std::size_t MaximumWorkBytes){
        if((Source.MaterialMode==TerrainMaterialFieldMode::SurfaceLayersTransitionV1)!=bool(Source.MaterialTransitions)||
            (Source.MaterialTransitions&&!IsSurfaceMaterialTransitionsValid(*Source.MaterialTransitions,Source.Spacing)))return SurfaceStatus::InvalidInput;
        if(!IsTerrainMaterialFieldMode(Source.MaterialMode)||(IsSurfaceMaterialField(Source.MaterialMode)&&
            !IsTerrainMaterialFieldShape(Source.MaterialMode,Source.MaterialExtent[0],Source.MaterialExtent[1],Source.MaterialExtent[2],GetSurfaceMaterialFieldSize(Source))))return SurfaceStatus::InvalidInput;
        if(Coverage.size()>512||Source.Indices.size()%3||Source.Indices.size()>Limits.MaxIndices||Source.Vertices.size()>Limits.MaxVertices)return SurfaceStatus::InvalidInput;
        for(const auto&B:Coverage)for(unsigned A=0;A<3;++A)
            if(!std::isfinite(Axis(B.Minimum,A))||!std::isfinite(Axis(B.Maximum,A))||Axis(B.Minimum,A)>=Axis(B.Maximum,A))return SurfaceStatus::InvalidInput;
        try{
            const auto Fixed=sizeof(SurfaceMesh)+std::size_t(Limits.MaxVertices)*sizeof(SurfaceVertex)+std::size_t(Limits.MaxIndices)*sizeof(std::uint32_t)+Source.MaterialField.size()*sizeof(MaterialId)+
                Source.Vertices.size()*sizeof(SurfaceVertex)+Source.Indices.size()*sizeof(std::uint32_t)+Source.MaterialField.size()*sizeof(MaterialId)+4096;
            VisualWorkMemory Memory(MaximumWorkBytes,Fixed);
            if(Coverage.empty()){SurfaceMesh Exact=Source;Output=std::move(Exact);if(Changed)*Changed=false;return SurfaceStatus::Success;}
            bool Modified=false;
            SurfaceMesh Result;Result.Spacing=Source.Spacing;Result.MaterialField=Source.MaterialField;
            Result.SharedMaterialField=Source.SharedMaterialField;Result.MaterialExtent=Source.MaterialExtent;
            Result.MaterialMode=Source.MaterialMode;
            Result.MaterialTransitions=Source.MaterialTransitions;
            Result.Vertices.reserve(Limits.MaxVertices);Result.Indices.reserve(Limits.MaxIndices);
            using VertexKey=std::tuple<float,float,float,float,float,float,MaterialId>;
            std::pmr::map<VertexKey,std::uint32_t> Vertices{&Memory};
            for(std::size_t T=0;T<Source.Indices.size();T+=3){
                if(Stop.stop_requested())return SurfaceStatus::Canceled;
                for(unsigned C=0;C<3;++C)if(Source.Indices[T+C]>=Source.Vertices.size())return SurfaceStatus::InvalidInput;
                std::pmr::vector<Polygon> Pieces{&Memory};Polygon Triangle{&Memory};Triangle.reserve(3);
                for(unsigned C=0;C<3;++C)Triangle.push_back(Source.Vertices[Source.Indices[T+C]]);Pieces.push_back(std::move(Triangle));
                for(const auto&Box:Coverage){
                    std::pmr::vector<Polygon> Next{&Memory};
                    for(auto&P:Pieces){
                        bool Overlaps=true;
                        for(unsigned A=0;A<3;++A){auto [Low,High]=std::ranges::minmax_element(P,{},[&](const auto&V){return Axis(V.Position,A);});
                            if(Axis(High->Position,A)<Axis(Box.Minimum,A)||Axis(Low->Position,A)>Axis(Box.Maximum,A)){Overlaps=false;break;}}
                        if(!Overlaps){Next.push_back(std::move(P));continue;}
                        Polygon Remainder(P,&Memory);std::pmr::vector<Polygon> OutsideParts{&Memory};
                        for(unsigned Face=0;Face<6&&!Remainder.empty();++Face){
                            const auto A=Face/2;const bool Less=Face&1;
                            auto [Inside,Outside]=Split(Remainder,A,Axis(Less?Box.Maximum:Box.Minimum,A),Less);
                            if(Outside.size()>=3)OutsideParts.push_back(std::move(Outside));
                            Remainder=std::move(Inside);
                        }
                        bool Area=false;
                        for(std::size_t I=1;I+1<Remainder.size();++I){
                            const auto&A=Remainder[0].Position;const auto&B=Remainder[I].Position;const auto&C=Remainder[I+1].Position;
                            const double X=(B.Y-A.Y)*(C.Z-A.Z)-(B.Z-A.Z)*(C.Y-A.Y),Y=(B.Z-A.Z)*(C.X-A.X)-(B.X-A.X)*(C.Z-A.Z),Z=(B.X-A.X)*(C.Y-A.Y)-(B.Y-A.Y)*(C.X-A.X);
                            Area|=X*X+Y*Y+Z*Z>1e-18;
                        }
                        if(!Area)Next.push_back(std::move(P));
                        else{Modified=true;for(auto&Outside:OutsideParts)Next.push_back(std::move(Outside));}
                    }
                    if(Next.size()>Limits.MaxIndices/3)return SurfaceStatus::WorkLimit;
                    Pieces=std::move(Next);if(Pieces.empty())break;
                }
                for(const auto&P:Pieces){
                    if(P.size()<3)continue;
                    const auto Indices=(P.size()-2)*3;
                    if(Indices>Limits.MaxIndices-Result.Indices.size())return SurfaceStatus::WorkLimit;
                    std::pmr::vector<std::uint32_t> PolygonIndices{&Memory};PolygonIndices.reserve(P.size());
                    for(const auto&V:P){const VertexKey Key{V.Position.X,V.Position.Y,V.Position.Z,V.Normal.X,V.Normal.Y,V.Normal.Z,V.Material};
                        auto At=Vertices.find(Key);if(At==Vertices.end()){
                            if(Result.Vertices.size()==Limits.MaxVertices)return SurfaceStatus::WorkLimit;
                            const auto Index=std::uint32_t(Result.Vertices.size());Result.Vertices.push_back(V);At=Vertices.emplace(Key,Index).first;}
                        PolygonIndices.push_back(At->second);
                    }
                    for(std::uint32_t I=1;I+1<P.size();++I)Result.Indices.insert(Result.Indices.end(),{PolygonIndices[0],PolygonIndices[I],PolygonIndices[I+1]});
                }
            }
            if(Modified)Output=std::move(Result);else{SurfaceMesh Exact=Source;Output=std::move(Exact);}
            trace::Event("SourceHierarchyCoverageWork",0,MaximumWorkBytes,0,0,0,Memory.GetPeak());
            if(Changed)*Changed=Modified;return SurfaceStatus::Success;
        }catch(const VisualWorkLimit&){return SurfaceStatus::WorkLimit;}catch(const std::bad_alloc&){return SurfaceStatus::AllocationFailure;}
    }
}
