#pragma once
#include "terrain/SourceResidency.hpp"
namespace gargantuan::terrain {
    // Optional level-keyed representation under the same SourceResidency owner,
    // issuer and source lifetime. No second demand registry or physical pages.
    class SourceVisualHierarchy final {
    public:
        SourceVisualHierarchy(std::shared_ptr<RegionSource>,std::shared_ptr<SourceDurability>,Field&,TerrainRuntime&,SourceResidency::IssuerCheck,
            std::function<std::optional<Sample>(SamplePoint)> ReadVerified={},std::function<bool(ExteriorHeightKey)> PhysicalContact={},
            std::function<std::optional<Sample>(SamplePoint)> ReadCommitted={});
        ~SourceVisualHierarchy();
        void Update(const RenderCameraInput&,const WorldVisualPolicy*,std::uint64_t,std::uint32_t ViewWidth=640,std::uint32_t ViewHeight=360);
        void Step(bool PhysicalBusy);
        void SetPhysicalBusy(bool);
        void SuspendSourceGeneration();
        std::optional<SourceGenerationRequest> TakeRequest(SpatialResidencyAudience);
        std::string Complete(std::string_view,SpatialResidencyAudience,std::span<const std::uint8_t>);
        bool FailRequest(std::string_view,SpatialResidencyAudience);
        std::size_t RetryFailures();
        SourceVisualInfo GetInfo()const;
    private:
        struct Impl;std::unique_ptr<Impl> State;
    };
}
