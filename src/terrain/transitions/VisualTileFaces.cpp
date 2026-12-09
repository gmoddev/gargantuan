#include "terrain/transitions/VisualTileFaces.hpp"
#include "terrain/transitions/TransitionCell.hpp"
#include "terrain/ThroughputTrace.hpp"
#include "terrain/VisualWorkMemory.hpp"
#include <map>
#include <set>
#include <cmath>
#include <glm/geometric.hpp>
#include <memory_resource>
namespace gargantuan::terrain {
    namespace {
        std::size_t Index(std::array<int,3>P){return std::size_t(P[0]+1+35*(P[1]+1+35*(P[2]+1)));}
        glm::dvec3 Point(SurfacePoint P){return {P.X,P.Y,P.Z};}
        SurfacePoint Point(glm::dvec3 P){return {float(P.x),float(P.y),float(P.z)};}
        struct EdgeKey{std::array<std::int64_t,3> P;unsigned Axis;auto operator<=>(const EdgeKey&)const=default;};
        using CrossingMap=std::pmr::map<EdgeKey,SurfaceVertex>;
        CrossingMap Crossings(const VisualTileSurface&Tile,double GridSpacing,glm::dvec3 TargetOrigin,std::pmr::memory_resource*Memory){
            CrossingMap Result{Memory};if(!Tile.Mesh)return Result;
            const auto Origin=Tile.Key.Minimum(GridSpacing);const std::array<std::int64_t,3> LatticeOrigin{Tile.Key.X*Tile.Key.Span(),Tile.Key.Y*Tile.Key.Span(),Tile.Key.Z*Tile.Key.Span()};
            for(auto V:Tile.Mesh->Vertices){
                if(V.EdgeAxis>2)continue;
                auto P=LatticeOrigin;const auto Local=Point(V.Position)/Tile.Mesh->Spacing;
                for(unsigned A=0;A<3;++A)P[A]+=std::int64_t(std::llround(Local[A]))*Tile.Key.Stride();
                P[V.EdgeAxis]=LatticeOrigin[V.EdgeAxis]+V.EdgeStart*Tile.Key.Stride();
                V.Position=Point(Origin+Point(V.Position)-TargetOrigin);
                Result.emplace(EdgeKey{P,V.EdgeAxis},V);
            }return Result;
        }
        std::optional<SurfaceVertex> FindEdge(const CrossingMap&Map,std::array<std::int64_t,3>A,std::array<std::int64_t,3>B){
            unsigned Axis=3;for(unsigned I=0;I<3;++I)if(A[I]!=B[I]){if(Axis!=3)return {};Axis=I;}
            if(Axis==3)return {};if(A[Axis]>B[Axis])std::swap(A,B);
            const auto At=Map.find({A,Axis});return At==Map.end()?std::nullopt:std::optional(At->second);
        }
        using RoundedPoint=std::array<std::int64_t,3>;
        using Segment=std::pair<RoundedPoint,RoundedPoint>;
        SurfaceStatus BoundaryMatches(const VisualTileSurface&Fine,unsigned Face,const VisualTileSurface&Coarse,
            const SurfaceMesh&Patch,double Spacing,std::stop_token Stop,std::pmr::memory_resource*Memory){
            const auto Origin=Fine.Key.Minimum(Spacing);const auto Span=Fine.Key.Span()*Spacing;
            const auto Epsilon=Fine.Key.Stride()*Spacing*1e-5;
            std::pmr::map<Segment,unsigned> Edges{Memory};
            const auto Round=[&](glm::dvec3 P){return RoundedPoint{std::llround(P.x/Epsilon),std::llround(P.y/Epsilon),std::llround(P.z/Epsilon)};};
            const auto Add=[&](const SurfaceMesh&M,glm::dvec3 Offset){
                for(std::size_t I=0;I<M.Indices.size();I+=3)for(unsigned E=0;E<3;++E){
                    const auto A=Point(M.Vertices[M.Indices[I+E]].Position)+Offset,B=Point(M.Vertices[M.Indices[I+(E+1)%3]].Position)+Offset;
                    const auto Plane=(Face&1)?Span:0.;const auto U=VisualFaceU(Face),V=VisualFaceV(Face);
                    const auto Inside=[&](glm::dvec3 P){return std::abs(P[Face/2]-Plane)<=Epsilon&&P[U]>=-Epsilon&&P[V]>=-Epsilon&&P[U]<=Span+Epsilon&&P[V]<=Span+Epsilon;};
                    if(!Inside(A)||!Inside(B))continue;auto P=Round(A),Q=Round(B);if(P==Q)continue;if(Q<P)std::swap(P,Q);++Edges[{P,Q}];
                }
            };
            if(Fine.Mesh)Add(*Fine.Mesh,{});if(Coarse.Mesh)Add(*Coarse.Mesh,Coarse.Key.Minimum(Spacing)-Origin);Add(Patch,{});
            // Canonical/fine contours can subdivide the same geometric segment
            // differently. Split at every collinear endpoint before comparing;
            // an index-level comparison would reject valid planar2:1 matches.
            std::pmr::set<RoundedPoint> Points{Memory};
            for(const auto&[Edge,Count]:Edges)if(Count&1){Points.insert(Edge.first);Points.insert(Edge.second);}
            std::pmr::map<Segment,unsigned> Atomic{Memory};
            if(Edges.size()>16384||Points.size()>8192)return SurfaceStatus::WorkLimit;
            std::size_t Work{};
            for(const auto&[Edge,Count]:Edges)if(Count&1){
                if(Stop.stop_requested())return SurfaceStatus::Canceled;
                const glm::dvec3 A{double(Edge.first[0]),double(Edge.first[1]),double(Edge.first[2])},B{double(Edge.second[0]),double(Edge.second[1]),double(Edge.second[2])};
                const auto D=B-A;const auto Length=glm::dot(D,D);std::pmr::vector<std::pair<double,RoundedPoint>> Cuts{Memory};
                for(const auto&P:Points){if(++Work>2*1024*1024)return SurfaceStatus::WorkLimit;const glm::dvec3 V{double(P[0]),double(P[1]),double(P[2])};const auto T=glm::dot(V-A,D)/Length;
                    if(T>=0&&T<=1&&glm::length(glm::cross(V-A,D))<=1.5*std::sqrt(Length))Cuts.emplace_back(T,P);}
                std::ranges::sort(Cuts);
                for(std::size_t I=1;I<Cuts.size();++I){auto P=Cuts[I-1].second,Q=Cuts[I].second;if(P==Q)continue;if(Q<P)std::swap(P,Q);++Atomic[{P,Q}];}
            }
            const auto High=std::llround(Span/Epsilon);
            for(const auto&[Edge,Count]:Atomic)if(Count&1){bool Outer=false;
                for(const auto A:{VisualFaceU(Face),VisualFaceV(Face)})Outer|=(Edge.first[A]==0&&Edge.second[A]==0)||(Edge.first[A]==High&&Edge.second[A]==High);
                if(!Outer)return SurfaceStatus::Degenerate;
            }
            return SurfaceStatus::Success;
        }
    }
    std::shared_ptr<const VisualTileFaces> CaptureVisualTileFaces(std::span<const Sample>Halo,std::stop_token Stop){
        if(Halo.size()!=35*35*35)return {};
        auto Result=std::make_shared<VisualTileFaces>();
        for(unsigned Face=0;Face<6;++Face)for(int V=0;V<33;++V)for(int U=0;U<33;++U){
            if(Stop.stop_requested())return {};const auto P=VisualFacePoint(Face,U,V);const auto At=U+33*V;
            auto&Out=Result->Faces[Face];Out.Samples[At]=Halo[Index(P)];glm::dvec3 N{};
            for(unsigned A=0;A<3;++A){auto Low=P,High=P;--Low[A];++High[A];N[A]=double(Halo[Index(High)].Density)-Halo[Index(Low)].Density;}
            const auto Length=glm::length(N);Out.Normals[At]=Length>0?Point(N/Length):SurfacePoint{0,1,0};
        }return Result;
    }
    SurfaceStatus BuildVisualTransitionFace(const VisualTileSurface&Fine,unsigned Face,const VisualTileSurface&Coarse,
        const SurfaceLimits&Limits,SurfaceMesh&Output,std::stop_token Stop,std::size_t MaximumWorkBytes){
        if(Face>=6||!Fine.Key.IsValid()||!Coarse.Key.IsValid()||Coarse.Key.Level!=Fine.Key.Level+1||!Fine.Faces||!Coarse.Faces)return SurfaceStatus::InvalidInput;
        // MC33 face samples/edge identities are a VolumeV1-only contract.
        // A typed exterior surface must use its own explicit mixed-boundary seam.
        for(const auto*M:{Fine.Mesh.get(),Coarse.Mesh.get()})if(M&&M->MaterialMode!=TerrainMaterialFieldMode::VolumeV1)return SurfaceStatus::InvalidInput;
        for(const auto*M:{Fine.Mesh.get(),Coarse.Mesh.get()})if(M){
            if(M->Vertices.size()>Limits.MaxVertices||M->Indices.size()>Limits.MaxIndices||M->Indices.size()%3||std::ranges::any_of(M->Indices,[&](auto I){return I>=M->Vertices.size();})||
                std::ranges::any_of(M->Vertices,[](const auto&V){return !std::isfinite(glm::length(Point(V.Position)));}))return SurfaceStatus::InvalidInput;
        }
        const double GridSpacing=Fine.Mesh?Fine.Mesh->Spacing/Fine.Key.Stride():Coarse.Mesh?Coarse.Mesh->Spacing/Coarse.Key.Stride():1.;
        const auto FineOrigin=Fine.Key.Minimum(GridSpacing),CoarseOrigin=Coarse.Key.Minimum(GridSpacing);
        const auto FineMaximum=FineOrigin+glm::dvec3(Fine.Key.Span()*GridSpacing),CoarseMaximum=CoarseOrigin+glm::dvec3(Coarse.Key.Span()*GridSpacing);
        const auto Axis=Face/2;
        if((Face&1?FineMaximum[Axis]!=CoarseOrigin[Axis]:FineOrigin[Axis]!=CoarseMaximum[Axis]))return SurfaceStatus::InvalidInput;
        for(const auto A:{VisualFaceU(Face),VisualFaceV(Face)})if(FineOrigin[A]<CoarseOrigin[A]||FineMaximum[A]>CoarseMaximum[A])return SurfaceStatus::InvalidInput;
        const std::array<std::int64_t,3> Origin{Fine.Key.X*Fine.Key.Span(),Fine.Key.Y*Fine.Key.Span(),Fine.Key.Z*Fine.Key.Span()};
        try{
            // Geometry output has a fixed maximum capacity; all map/set/cut
            // allocations debit their actual requested bytes from this same
            // operation limit before allocation, including vector growth peaks.
            const auto FieldBytes=Fine.Mesh?Fine.Mesh->MaterialField.size()*sizeof(MaterialId):0;
            const auto Reserved=sizeof(SurfaceMesh)+std::size_t(Limits.MaxVertices)*sizeof(SurfaceVertex)+std::size_t(Limits.MaxIndices)*sizeof(std::uint32_t)+FieldBytes+16384;
            VisualWorkMemory Memory(MaximumWorkBytes,Reserved);
            SurfaceMesh Result;Result.Vertices.reserve(Limits.MaxVertices);Result.Indices.reserve(Limits.MaxIndices);
            if(Fine.Mesh){Result.MaterialField=Fine.Mesh->MaterialField;Result.SharedMaterialField=Fine.Mesh->SharedMaterialField;Result.MaterialExtent=Fine.Mesh->MaterialExtent;}
            Result.Spacing=Fine.Key.Stride()*GridSpacing;
            {
            const auto FineEdges=Crossings(Fine,GridSpacing,FineOrigin,&Memory),CoarseEdges=Crossings(Coarse,GridSpacing,FineOrigin,&Memory);
            for(int V=0;V<32;V+=2)for(int U=0;U<32;U+=2){
                if(Stop.stop_requested())return SurfaceStatus::Canceled;
                TransitionCellInput Input;std::array<std::array<std::int64_t,3>,9> Points;
                for(unsigned I=0;I<9;++I){const auto X=U+int(I%3),Y=V+int(I/3);const auto P=VisualFacePoint(Face,X,Y);auto World=Origin;
                    for(unsigned A=0;A<3;++A)World[A]+=P[A]*Fine.Key.Stride();Points[I]=World;
                    Input.Positions[I]=Point(glm::dvec3(P[0],P[1],P[2])*Result.Spacing);
                    Input.Samples[I]=Fine.Faces->Faces[Face].Samples[X+33*Y];Input.Normals[I]=Fine.Faces->Faces[Face].Normals[X+33*Y];}
                // A disappearing fine component must trigger more detail, not
                // silently cap a cave at the LOD boundary.
                if(HasDisappearingVisualTransitionComponent([&](unsigned I){return Input.Samples[I].Density<0;}))return SurfaceStatus::Degenerate;
                for(unsigned Y=0;Y<3;++Y)for(unsigned X=0;X<2;++X)Input.FineCrossings[Y*2+X]=FindEdge(FineEdges,Points[Y*3+X],Points[Y*3+X+1]);
                for(unsigned X=0;X<3;++X)for(unsigned Y=0;Y<2;++Y)Input.FineCrossings[6+X*2+Y]=FindEdge(FineEdges,Points[Y*3+X],Points[(Y+1)*3+X]);
                constexpr std::array<std::array<unsigned,2>,4> Edges{{{0,2},{0,6},{2,8},{6,8}}};
                for(unsigned E=0;E<4;++E)Input.CoarseCrossings[E]=FindEdge(CoarseEdges,Points[Edges[E][0]],Points[Edges[E][1]]);
                for(unsigned Y=0;Y<3;++Y)for(unsigned X=0;X<2;++X)if((Input.Samples[Y*3+X].Density<0)!=(Input.Samples[Y*3+X+1].Density<0)&&!Input.FineCrossings[Y*2+X])return SurfaceStatus::Degenerate;
                for(unsigned X=0;X<3;++X)for(unsigned Y=0;Y<2;++Y)if((Input.Samples[Y*3+X].Density<0)!=(Input.Samples[(Y+1)*3+X].Density<0)&&!Input.FineCrossings[6+X*2+Y])return SurfaceStatus::Degenerate;
                for(unsigned E=0;E<4;++E)if((Input.Samples[Edges[E][0]].Density<0)!=(Input.Samples[Edges[E][1]].Density<0)&&!Input.CoarseCrossings[E])return SurfaceStatus::Degenerate;
                SurfaceMesh Cell;const auto Status=BuildTransitionCell(Input,Limits,Cell,Stop);if(Status!=SurfaceStatus::Success)return Status;
                if(Cell.Vertices.size()>Limits.MaxVertices-Result.Vertices.size()||Cell.Indices.size()>Limits.MaxIndices-Result.Indices.size())return SurfaceStatus::WorkLimit;
                const auto First=std::uint32_t(Result.Vertices.size());Result.Vertices.insert(Result.Vertices.end(),Cell.Vertices.begin(),Cell.Vertices.end());
                for(const auto Index:Cell.Indices)Result.Indices.push_back(First+Index);
            }
            } // crossing maps retire before boundary maps/atomic cuts allocate.
            const auto Boundary=BoundaryMatches(Fine,Face,Coarse,Result,GridSpacing,Stop,&Memory);if(Boundary!=SurfaceStatus::Success)return Boundary;
            trace::Event("SourceHierarchyTransitionWork",0,MaximumWorkBytes,Fine.Key.Level,Face,0,Memory.GetPeak());
            Output=std::move(Result);return SurfaceStatus::Success;
        }catch(const VisualWorkLimit&){return SurfaceStatus::WorkLimit;}catch(const std::bad_alloc&){return SurfaceStatus::AllocationFailure;}
    }
}
