// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "terrain/RenderStage.hpp"
#include <cmath>

namespace gargantuan::terrain {
    enum class VisualGroundResult:unsigned {Absent,Present,Unknown};
    struct VisualGroundSample {VisualGroundResult Result{};double Height{};};
    // Diagnostic support of an XZ point by actual immutable upward-facing
    // render triangles. Bounds only reject; they never establish coverage.
    // No source/collision/GPU readiness or screen-visibility claim is made.
    inline VisualGroundSample ProbeVisualGround(const RenderChunk&Chunk,glm::dvec2 Point,std::size_t&Triangles)noexcept{
        const auto&Mesh=Chunk.Resource;
        if(!Chunk.Draw.Visible)return {};
        if(!Mesh.HasIndexData()||!Mesh.Vertices)return {VisualGroundResult::Unknown};
        const auto Count=Mesh.GetIndexCount();if(Count%3)return {VisualGroundResult::Unknown};
        const glm::dmat4 Model(Chunk.Draw.Item.ModelMatrix);
        glm::dvec3 Low(std::numeric_limits<double>::infinity()),High(-std::numeric_limits<double>::infinity());
        for(unsigned Corner=0;Corner<8;++Corner){const glm::dvec3 P{
            Corner&1?Mesh.Bounds.Maximum.x:Mesh.Bounds.Minimum.x,
            Corner&2?Mesh.Bounds.Maximum.y:Mesh.Bounds.Minimum.y,
            Corner&4?Mesh.Bounds.Maximum.z:Mesh.Bounds.Minimum.z};
            const auto World=Model*glm::dvec4(P,1);
            if(!std::isfinite(World.x)||!std::isfinite(World.y)||!std::isfinite(World.z)||World.w!=1)return {VisualGroundResult::Unknown};
            Low=glm::min(Low,glm::dvec3(World));High=glm::max(High,glm::dvec3(World));
        }
        if(!std::isfinite(Point.x)||!std::isfinite(Point.y))return {VisualGroundResult::Unknown};
        if(Point.x<Low.x||Point.x>High.x||Point.y<Low.z||Point.y>High.z)return {};
        for(std::size_t N=0;N<Count;N+=3){
            if(!Triangles)return {VisualGroundResult::Unknown};--Triangles;
            const auto A=Mesh.GetIndex(N),B=Mesh.GetIndex(N+1),C=Mesh.GetIndex(N+2);
            if(A>=Mesh.Vertices->size()||B>=Mesh.Vertices->size()||C>=Mesh.Vertices->size())return {VisualGroundResult::Unknown};
            const auto&VA=(*Mesh.Vertices)[A];const auto&VB=(*Mesh.Vertices)[B];const auto&VC=(*Mesh.Vertices)[C];
            const auto Normal=Model*glm::dvec4(glm::dvec3(VA.Normal+VB.Normal+VC.Normal),0);
            if(!std::isfinite(Normal.y))return {VisualGroundResult::Unknown};
            if(Normal.y<=0)continue;
            const glm::dvec3 P(Model*glm::dvec4(glm::dvec3(VA.Position),1)),Q(Model*glm::dvec4(glm::dvec3(VB.Position),1)),R(Model*glm::dvec4(glm::dvec3(VC.Position),1));
            const auto Denominator=(Q.z-R.z)*(P.x-R.x)+(R.x-Q.x)*(P.z-R.z);
            if(!std::isfinite(Denominator)||!std::isfinite(P.y)||!std::isfinite(Q.y)||!std::isfinite(R.y))return {VisualGroundResult::Unknown};
            if(std::abs(Denominator)<1e-12)continue;
            const auto U=((Q.z-R.z)*(Point.x-R.x)+(R.x-Q.x)*(Point.y-R.z))/Denominator;
            const auto V=((R.z-P.z)*(Point.x-R.x)+(P.x-R.x)*(Point.y-R.z))/Denominator;
            if(U>=-1e-9&&V>=-1e-9&&U+V<=1+1e-9)return {VisualGroundResult::Present,U*P.y+V*Q.y+(1-U-V)*R.y};
        }
        return {};
    }
}
