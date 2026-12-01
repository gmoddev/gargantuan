#include "terrain/transitions/TransitionCell.hpp"
#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/vec3.hpp>
namespace gargantuan::terrain {
    namespace Tables {
#include "TransvoxelTables.inc"
    }
    namespace {
        constexpr std::array<unsigned,13> Samples{{0,1,2,3,4,5,6,7,8,0,2,6,8}};
        constexpr std::array<unsigned,9> Bits{{0,1,2,5,8,7,6,3,4}};
        glm::dvec3 Point(SurfacePoint P){return {P.X,P.Y,P.Z};}
        SurfacePoint Point(glm::dvec3 P){return {float(P.x),float(P.y),float(P.z)};}
        double Density(Sample S){return S.Density==0?.5:double(S.Density);}
        std::optional<unsigned> CoarseEdge(unsigned A,unsigned B){
            if(A>B)std::swap(A,B);
            if(A==9&&B==10)return 0;if(A==9&&B==11)return 1;
            if(A==10&&B==12)return 2;if(A==11&&B==12)return 3;return {};
        }
        std::optional<unsigned> FineEdge(unsigned A,unsigned B){
            if(A>=9||B>=9)return {};if(A>B)std::swap(A,B);
            if(A/3==B/3&&B==A+1)return (A/3)*2+A%3;
            if(A%3==B%3&&B==A+3)return 6+(A%3)*2+A/3;return {};
        }
    }
    SurfaceStatus BuildTransitionCell(const TransitionCellInput&Input,const SurfaceLimits&Limits,SurfaceMesh&Output,std::stop_token Stop){
        for(unsigned I=0;I<9;++I)if(!IsValid(Input.Samples[I])||!std::isfinite(glm::length(Point(Input.Positions[I])))||!std::isfinite(glm::length(Point(Input.Normals[I]))))return SurfaceStatus::InvalidInput;
        const auto U=Point(Input.Positions[1])-Point(Input.Positions[0]),V=Point(Input.Positions[3])-Point(Input.Positions[0]);
        const auto Cross=glm::cross(U,V);if(glm::dot(Cross,Cross)<=1e-18)return SurfaceStatus::InvalidInput;
        for(unsigned I=0;I<9;++I)if(glm::length(Point(Input.Positions[I])-(Point(Input.Positions[0])+double(I%3)*U+double(I/3)*V))>1e-5*std::max(glm::length(U),glm::length(V)))return SurfaceStatus::InvalidInput;
        unsigned Case{};for(unsigned I=0;I<9;++I)Case|=(Input.Samples[Bits[I]].Density<0?1u:0u)<<I;
        const auto Class=Tables::transitionCellClass[Case];const auto&Data=Tables::transitionCellData[Class&127];
        if(Data.GetVertexCount()>Limits.MaxVertices||Data.GetTriangleCount()*3>Limits.MaxIndices)return SurfaceStatus::WorkLimit;
        try{
            SurfaceMesh Result;
            for(long I=0;I<Data.GetVertexCount();++I){
                if(Stop.stop_requested())return SurfaceStatus::Canceled;
                const auto Edge=Tables::transitionVertexData[Case][I];const unsigned A=(Edge>>4)&15,B=Edge&15;
                if(A>=13||B>=13)return SurfaceStatus::InvalidInput;
                const auto DA=Density(Input.Samples[Samples[A]]),DB=Density(Input.Samples[Samples[B]]);
                if((DA<0)==(DB<0)||DA==DB)return SurfaceStatus::InvalidInput;
                const auto T=DA/(DA-DB);const auto SA=Samples[A],SB=Samples[B];
                auto Normal=(1-T)*Point(Input.Normals[SA])+T*Point(Input.Normals[SB]);const auto Length=glm::length(Normal);if(Length>0)Normal/=Length;else Normal=glm::normalize(Cross);
                SurfaceVertex Vertex{Point((1-T)*Point(Input.Positions[SA])+T*Point(Input.Positions[SB])),Point(Normal),DA<0?Input.Samples[SA].Material:Input.Samples[SB].Material};
                if(const auto C=CoarseEdge(A,B);C&&Input.CoarseCrossings[*C])Vertex=*Input.CoarseCrossings[*C];
                if(const auto F=FineEdge(A,B);F&&Input.FineCrossings[*F])Vertex=*Input.FineCrossings[*F];
                if(!Vertex.Material||!std::isfinite(glm::length(Point(Vertex.Position)))||!std::isfinite(glm::length(Point(Vertex.Normal))))return SurfaceStatus::InvalidInput;
                Result.Vertices.push_back(Vertex);
            }
            const bool Reverse=Input.ReverseWinding!=bool(Class&128);
            for(long I=0;I<Data.GetTriangleCount();++I){
                const auto A=Data.vertexIndex[I*3],B=Data.vertexIndex[I*3+1],C=Data.vertexIndex[I*3+2];
                if(A>=Result.Vertices.size()||B>=Result.Vertices.size()||C>=Result.Vertices.size())return SurfaceStatus::InvalidInput;
                const auto Cross=glm::cross(Point(Result.Vertices[B].Position)-Point(Result.Vertices[A].Position),Point(Result.Vertices[C].Position)-Point(Result.Vertices[A].Position));
                if(glm::dot(Cross,Cross)<=1e-16)continue;
                Result.Indices.insert(Result.Indices.end(),{std::uint32_t(A),std::uint32_t(Reverse?C:B),std::uint32_t(Reverse?B:C)});
            }
            Output=std::move(Result);return SurfaceStatus::Success;
        }catch(const std::bad_alloc&){return SurfaceStatus::AllocationFailure;}
    }
}
