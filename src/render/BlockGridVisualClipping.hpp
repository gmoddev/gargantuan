#pragma once
#include "gargantuan/render/RenderPublication.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace gargantuan::blockgrid_visual {
    struct Box {glm::vec3 Minimum,Maximum;};
    using Polygon=std::vector<RenderVertex>;
    inline RenderVertex Interpolate(const RenderVertex &A,const RenderVertex &B,float T){
        auto V=A;V.Position=glm::mix(A.Position,B.Position,T);V.Normal=glm::mix(A.Normal,B.Normal,T);
        if(glm::length(V.Normal)>0)V.Normal=glm::normalize(V.Normal);
        V.TextureCoordinate=glm::mix(A.TextureCoordinate,B.TextureCoordinate,T);V.Tangent=glm::mix(A.Tangent,B.Tangent,T);
        for(unsigned I=0;I<4;++I)V.Tint[I]=static_cast<std::uint8_t>(std::clamp(std::lround(std::lerp(float(A.Tint[I]),float(B.Tint[I]),T)),0L,255L));
        return V;
    }
    inline Polygon Clip(const Polygon &Input,unsigned Axis,float Boundary,bool KeepGreater,bool Strict=false){
        Polygon Out;if(Input.empty())return Out;Out.reserve(Input.size()+1);
        const auto Distance=[&](const RenderVertex &V){return (V.Position[Axis]-Boundary)*(KeepGreater?1.f:-1.f);};
        const auto Kept=[&](float D){return Strict?D>0:D>=0;};
        auto Previous=Input.back();auto PreviousDistance=Distance(Previous);
        for(const auto &Current:Input){const auto CurrentDistance=Distance(Current);
            if(Kept(CurrentDistance)!=Kept(PreviousDistance))Out.push_back(Interpolate(Previous,Current,PreviousDistance/(PreviousDistance-CurrentDistance)));
            if(Kept(CurrentDistance))Out.push_back(Current);Previous=Current;PreviousDistance=CurrentDistance;
        }return Out;
    }
    inline Polygon Intersect(Polygon Input,const Box &B){
        for(unsigned Axis=0;Axis<3&&!Input.empty();++Axis){Input=Clip(Input,Axis,B.Minimum[Axis],true);Input=Clip(Input,Axis,B.Maximum[Axis],false);}return Input;
    }
    // Convex native piece section. Stairs supply their two disjoint box pieces,
    // avoiding a convex hull across the missing stair quadrant.
    inline Polygon ConvexSection(const std::vector<Polygon> &Faces,unsigned Axis,float Boundary,bool KeepGreater){
        std::vector<glm::vec3> Points;float Low=std::numeric_limits<float>::max(),High=-Low;
        const auto Add=[&](glm::vec3 P){if(std::ranges::none_of(Points,[&](auto Q){return glm::length(P-Q)<1e-6f;}))Points.push_back(P);};
        for(const auto &Face:Faces){if(Face.empty())continue;auto Previous=Face.back().Position;
            for(const auto &V:Face){const auto P=V.Position;Low=std::min(Low,P[Axis]);High=std::max(High,P[Axis]);
                const auto A=Previous[Axis]-Boundary,B=P[Axis]-Boundary;
                if(std::abs(B)<1e-6f)Add(P);if((A<0&&B>0)||(A>0&&B<0))Add(glm::mix(Previous,P,A/(A-B)));Previous=P;}}
        if(Points.size()<3||(KeepGreater?High<=Boundary:Low>=Boundary))return {};
        glm::vec3 Center{};for(auto P:Points)Center+=P;Center/=float(Points.size());
        const auto U=(Axis+1)%3,V=(Axis+2)%3;
        std::ranges::sort(Points,[&](auto A,auto B){return std::atan2(A[V]-Center[V],A[U]-Center[U])<std::atan2(B[V]-Center[V],B[U]-Center[U]);});
        if(KeepGreater)std::ranges::reverse(Points);
        Polygon Out;for(auto P:Points){RenderVertex Vertex;Vertex.Position=P;Vertex.Normal=glm::vec3(0);Vertex.Normal[Axis]=KeepGreater?-1.f:1.f;Out.push_back(Vertex);}return Out;
    }
    inline std::vector<Polygon> Subtract(Polygon Input,const Box &B){
        std::vector<Polygon> Outside;
        // Disjoint halfspaces partition the polygon outside the certified box.
        // Coplanar triangles belong to the box, so exact near content wins.
        for(unsigned Axis=0;Axis<3&&!Input.empty();++Axis){
            auto Low=Clip(Input,Axis,B.Minimum[Axis],false,true);if(Low.size()>=3)Outside.push_back(std::move(Low));
            Input=Clip(Input,Axis,B.Minimum[Axis],true);
            auto High=Clip(Input,Axis,B.Maximum[Axis],true,true);if(High.size()>=3)Outside.push_back(std::move(High));
            Input=Clip(Input,Axis,B.Maximum[Axis],false);
        }return Outside;
    }
}
