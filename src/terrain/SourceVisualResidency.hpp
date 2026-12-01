// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "terrain/SourceResidency.hpp"
#include "gargantuan/runtime/WorldVisualPolicy.hpp"

namespace gargantuan::terrain {
    class SourceVisualHierarchy;
    // Private derived visual work under the existing source owner. It never
    // materializes Field pages or supplies collision/readiness coverage.
    class SourceVisualResidency final {
    public:
        static constexpr std::size_t MaximumTargets = 16, MaximumLeaves = 128;
        static constexpr std::size_t MaximumBytes = 64 * 1024 * 1024;
        SourceVisualResidency(std::shared_ptr<RegionSource> Source, std::shared_ptr<SourceDurability> Durable,
            Field &Field, TerrainRuntime &Runtime, SourceResidency::IssuerCheck Check);
        ~SourceVisualResidency();
        void Update(const RenderCameraInput &Camera, std::uint32_t Width, std::uint32_t Height,
            const WorldVisualPolicy *Policy, std::uint64_t Revision);
        void Step(bool PhysicalBusy);
        void SetPhysicalBusy(bool Value);
        [[nodiscard]] std::optional<SourceGenerationRequest> TakeRequest(SpatialResidencyAudience Issuer);
        [[nodiscard]] std::string Complete(std::string_view Token, SpatialResidencyAudience Issuer,
            std::span<const std::uint8_t> Samples);
        [[nodiscard]] bool FailRequest(std::string_view Token, SpatialResidencyAudience Issuer);
        [[nodiscard]] std::size_t RetryFailures();
        [[nodiscard]] SourceVisualInfo GetInfo() const;
    private:
        struct Impl;
        std::unique_ptr<Impl> State;
        std::unique_ptr<SourceVisualHierarchy> Hierarchy;
        bool Hierarchical{};
    };
}
