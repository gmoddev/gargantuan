#pragma once
#include "terrain/VisualDensity.hpp"
#include "terrain/VisualMeshStorage.hpp"
#include <algorithm>
#include <cmath>

namespace gargantuan::terrain {
    inline constexpr double MaximumSourceVisualReductionErrorMetres=.25;

    // The immutable halo, packed callback and bounded authored decode cache
    // remain alive in the source worker. This conservative bound includes them
    // as well as reducer adjacency/candidates, three mesh generations and the
    // final overlap bins. It never borrows another work/resident partition.
    inline std::size_t GetSourceVisualReductionWorkBytes(const SurfaceMesh&Mesh){
        constexpr auto HaloSamples=35u*35u*35u;
        constexpr std::size_t Fixed=HaloSamples*(6+sizeof(Sample)+sizeof(MaterialId))+2u*32u*32u*32u*sizeof(Sample)+65536u;
        return Fixed+Mesh.Vertices.capacity()*sizeof(SurfaceVertex)+Mesh.Indices.capacity()*sizeof(std::uint32_t)+
            Mesh.Vertices.size()*(160u-sizeof(SurfaceVertex))+Mesh.Indices.size()*(64u-sizeof(std::uint32_t));
    }

    // Source must still be in its authored-spacing coordinate frame, before
    // Stride scaling. Level0/canonical physical content never calls this path.
    // Return false means exact fallback, including cancellation or unsupported
    // geometry. Source and previous output are unchanged on every denial.
    inline bool ReduceSourceVisual(const SurfaceMesh&Source,std::uint32_t Stride,std::size_t WorkBudget,
        SurfaceMesh&Output,VisualDensityMetrics&Metrics,std::stop_token Stop={}){
        if(Stride<=1||Source.Vertices.size()>8192||Source.Indices.size()>24576||Source.Indices.size()%3||
            GetSourceVisualReductionWorkBytes(Source)>WorkBudget||!std::isfinite(Source.Spacing)||Source.Spacing<=0)return false;
        // MC33 source triangles belong to one cell. Contractions move at most
        // one quarter of a cell, so each resulting face spans <2 cells/axis
        // and occupies at most eight width2 overlap bins. This bounds the
        // accepted overlap check's otherwise much larger membership ceiling.
        for(std::size_t I=0;I<Source.Indices.size();I+=3){
            std::array<SurfacePoint,3>P;
            for(unsigned C=0;C<3;++C){if(Source.Indices[I+C]>=Source.Vertices.size())return false;P[C]=Source.Vertices[Source.Indices[I+C]].Position;}
            for(unsigned Axis=0;Axis<3;++Axis){const auto A=Axis==0?P[0].X:Axis==1?P[0].Y:P[0].Z;
                const auto B=Axis==0?P[1].X:Axis==1?P[1].Y:P[1].Z;const auto C=Axis==0?P[2].X:Axis==1?P[2].Y:P[2].Z;
                if(!std::isfinite(A)||!std::isfinite(B)||!std::isfinite(C)||std::max({A,B,C})-std::min({A,B,C})>Source.Spacing*(1.+1e-5))return false;}
        }
        const auto Maximum=std::min(MaximumSourceVisualReductionErrorMetres/Stride,Source.Spacing*.25);
        SurfaceMesh Candidate;VisualDensityMetrics CandidateMetrics;
        if(BuildCappedVisualDensity(Source,32,4,Maximum,Candidate,CandidateMetrics,Stop)!=SurfaceStatus::Success||!CandidateMetrics.Collapses||
            CandidateMetrics.MaximumDisplacement>Maximum||CandidateMetrics.MaximumDisplacement*Stride>MaximumSourceVisualReductionErrorMetres)return false;
        CompactVisualMeshStorage(Candidate);
        if(Candidate.Vertices.capacity()*sizeof(SurfaceVertex)+Candidate.Indices.capacity()*sizeof(std::uint32_t)>=
            Source.Vertices.size()*sizeof(SurfaceVertex)+Source.Indices.size()*sizeof(std::uint32_t))return false;
        Output=std::move(Candidate);Metrics=CandidateMetrics;return true;
    }
}
