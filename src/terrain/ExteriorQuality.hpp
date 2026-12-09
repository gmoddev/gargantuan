#pragma once
#include "gargantuan/render/RenderPublication.hpp"
#include "gargantuan/terrain/ExteriorHeightSource.hpp"
#include <algorithm>
#include <cmath>
#include <expected>
#include <limits>
#include <numbers>
#include <stop_token>
#include <glm/common.hpp>
#include <glm/geometric.hpp>

namespace gargantuan::terrain {
    struct ExteriorQualityView {
        glm::dvec3 Position{},Forward{},Right{},Up{};
        std::uint32_t Width{},Height{};double VerticalFov{},NearPlane{},MaximumPixels{};
        bool IsValid()const{
            return Width&&Height&&Width<=32768&&Height<=32768&&std::isfinite(VerticalFov)&&VerticalFov>=1&&VerticalFov<=179&&
                std::isfinite(NearPlane)&&NearPlane>0&&std::isfinite(MaximumPixels)&&MaximumPixels>=0;
        }
    };
    // The owner's existing projection predicate, shared by final admission and
    // the optimistic rejection-only check. Omitting Round is NEVER acceptance.
    inline bool IsExteriorQualityAllowed(const ExteriorQualityView&View,glm::dvec3 Origin,const RenderBounds&Bounds,
        double Error,bool IncludeOutputRoundoff=true){
        if(!View.IsValid()||!std::isfinite(Error)||Error<0)return false;
        const auto TanY=std::tan(View.VerticalFov*std::numbers::pi/360.),TanX=TanY*double(View.Width)/View.Height;
        const auto Magnitude=1+glm::length(glm::abs(Origin))+glm::length(glm::abs(glm::dvec3(Bounds.Minimum)))+
            glm::length(glm::abs(glm::dvec3(Bounds.Maximum)));
        const auto Round=IncludeOutputRoundoff?64*std::numeric_limits<float>::epsilon()*Magnitude:0.;
        const auto DepthError=std::abs(View.Forward.y)*Error+Round,
            XError=std::abs(View.Right.y)*Error+Round,YError=std::abs(View.Up.y)*Error+Round;
        glm::dvec3 Low(std::numeric_limits<double>::infinity()),High(-std::numeric_limits<double>::infinity());
        for(unsigned I=0;I<8;++I){const glm::dvec3 P=Origin+glm::dvec3((I&1)?Bounds.Maximum.x:Bounds.Minimum.x,
                (I&2)?Bounds.Maximum.y:Bounds.Minimum.y,(I&4)?Bounds.Maximum.z:Bounds.Minimum.z)-View.Position;
            const glm::dvec3 V(glm::dot(P,View.Right),glm::dot(P,View.Up),glm::dot(P,View.Forward));Low=glm::min(Low,V);High=glm::max(High,V);}
        Low-=glm::dvec3(XError,YError,DepthError);High+=glm::dvec3(XError,YError,DepthError);
        const auto MinimumAbs=[](double A,double B){return A<=0&&B>=0?0.:std::min(std::abs(A),std::abs(B));};
        const auto Depth=std::max({View.NearPlane,Low.z,MinimumAbs(Low.x,High.x)/TanX,MinimumAbs(Low.y,High.y)/TanY});
        if(Depth>High.z)return true;
        if(Depth<=DepthError)return false;
        const auto X=XError+TanX*DepthError,Y=YError+TanY*DepthError;
        const auto Pixels=double(View.Height)/(2*TanY)*std::hypot(X,Y)/(Depth-DepthError);
        return std::isfinite(Pixels)&&Pixels<=View.MaximumPixels;
    }
    // HeightSurface's fixed30x30 interior always references every grid control
    // X,Z in[1,31]; outer constraints replace only row/column0/32. Compute once
    // from immutable decoded payload using its EXACT f32 output chart.
    inline std::expected<RenderBounds,ExteriorHeightError>GetExteriorInteriorBounds(const ExteriorHeightPayload&Payload,
        GridSpec Grid,ExteriorHeightKey Key,double YOrigin,std::stop_token Stop={}){
        if(!Grid.IsValid()||!Key.IsValid()||!std::isfinite(YOrigin)||std::abs(YOrigin)>4194304||double(float(YOrigin))!=YOrigin)
            return std::unexpected(ExteriorHeightError::Invalid);
        const auto Step=Key.Stride()*Grid.GetSpacing();
        RenderBounds Bounds{glm::vec3(std::numeric_limits<float>::infinity()),glm::vec3(-std::numeric_limits<float>::infinity())};
        for(int Z=1;Z<=31;++Z){if(Stop.stop_requested())return std::unexpected(ExteriorHeightError::Canceled);
            for(int X=1;X<=31;++X){const auto H=Payload.Nodes[std::size_t(X+1+35*(Z+1))].Height;
                if(!std::isfinite(H)||std::abs(H)>4194304||std::abs(H-YOrigin)>8388608)return std::unexpected(ExteriorHeightError::Invalid);
                const glm::vec3 P(float(X*Step),float(H-YOrigin),float(Z*Step));
                Bounds.Minimum=glm::min(Bounds.Minimum,P);Bounds.Maximum=glm::max(Bounds.Maximum,P);
            }}
        return Bounds;
    }
}
