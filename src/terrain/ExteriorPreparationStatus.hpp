#pragma once
#include "terrain/ExteriorHeightCover.hpp"
#include "terrain/VisualMeshCodec.hpp"
#include <utility>

namespace gargantuan::terrain {
    // Preserve the failure cause across numerical decode/material/codec stages.
    // A structural error cannot wait forever under a WorkLimit default, and an
    // allocator failure must retain release-based retry eligibility.
    inline ExteriorHeightCoverFailure GetExteriorPreparationFailure(SurfaceStatus Status)noexcept{
        switch(Status){
        case SurfaceStatus::WorkLimit:return ExteriorHeightCoverFailure::WorkLimit;
        case SurfaceStatus::Canceled:return ExteriorHeightCoverFailure::Canceled;
        case SurfaceStatus::AllocationFailure:return ExteriorHeightCoverFailure::AllocationFailure;
        case SurfaceStatus::Degenerate:return ExteriorHeightCoverFailure::InvalidBoundary;
        case SurfaceStatus::InvalidInput:return ExteriorHeightCoverFailure::InvalidInput;
        case SurfaceStatus::Success:break;
        }
        return ExteriorHeightCoverFailure::InvalidInput;
    }
    template<class T>
    std::expected<T,ExteriorHeightCoverFailure> ExteriorPreparationResult(std::expected<T,SurfaceStatus> Result,SurfaceStatus&Status){
        Status=Result?SurfaceStatus::Success:Result.error();
        if(!Result)return std::unexpected(GetExteriorPreparationFailure(Status));
        return std::move(*Result);
    }
    inline std::expected<void,ExteriorHeightCoverFailure> CompactExteriorMaterials(SurfaceMesh&Mesh,SurfaceStatus&Status){
        Status=CompactSurfaceMaterialField(Mesh);
        if(Status!=SurfaceStatus::Success)return std::unexpected(GetExteriorPreparationFailure(Status));
        return {};
    }
    inline std::expected<std::shared_ptr<const PackedVisualMesh>,ExteriorHeightCoverFailure>
    PackExteriorMesh(const SurfaceMesh&Mesh,std::size_t Limit,std::stop_token Stop,SurfaceStatus&Status){
        return ExteriorPreparationResult(PackVisualMesh(Mesh,Limit,Stop),Status);
    }
}
