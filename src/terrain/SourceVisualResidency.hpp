// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "terrain/SourceResidency.hpp"
#include "gargantuan/runtime/WorldVisualPolicy.hpp"
#include <chrono>
#include <functional>

namespace gargantuan::terrain {
    class SourceVisualHierarchy;
    // Private derived visual work under the existing source owner. It never
    // materializes Field pages or supplies collision/readiness coverage.
    class SourceVisualResidency final {
    public:
        using Clock = std::chrono::steady_clock;
        // Internal deterministic-clock seam for legacy owner qualification.
        // A supplied callable owns its state and is thread-safe/nonthrowing;
        // the default uses the ordinary steady clock on Main and the worker.
        using TimeSource = std::function<Clock::time_point()>;
        static constexpr std::size_t MaximumTargets = 16, MaximumLeaves = 128;
        static constexpr std::size_t MaximumBytes = 64 * 1024 * 1024;
        static constexpr std::size_t MaximumWorkBytes = 32 * 1024 * 1024;
        SourceVisualResidency(std::shared_ptr<RegionSource> Source, std::shared_ptr<SourceDurability> Durable,
            Field &Field, TerrainRuntime &Runtime, SourceResidency::IssuerCheck Check,
            std::function<std::optional<Sample>(SamplePoint)> ReadVerified={},
            std::function<bool(ExteriorHeightKey)> PhysicalContact={}, TimeSource Time={},
            std::function<std::optional<Sample>(SamplePoint)> ReadCommitted={});
        ~SourceVisualResidency();
        void Update(const RenderCameraInput &Camera, std::uint32_t Width, std::uint32_t Height,
            const WorldVisualPolicy *Policy, std::uint64_t Revision);
        void Step(bool PhysicalBusy);
        void SetPhysicalBusy(bool Value);
        void SuspendSourceGeneration();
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
