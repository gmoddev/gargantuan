// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "terrain/SourceDurability.hpp"
#include "terrain/ExteriorHeightReadEnvelope.hpp"
#include "terrain/TerrainRuntime.hpp"
#include "gargantuan/runtime/SpatialResidency.hpp"
#include <array>
#include <cstdlib>
#include <string_view>

namespace gargantuan::terrain {
    class SourceVisualResidency;
    struct SourceVisualInfo {
        std::size_t Targets{}, Leaves{}, Ready{}, Bytes{}, Jobs{}, EmptyTargets{};
        double EffectiveDistance{};
        std::uint64_t Publications{}, Retirements{}, Stale{}, Failures{};
        bool CapacityLimited{}, PreparationUnsupported{};
        bool Configured{}, Available{};
        bool Hierarchical{};
        bool CollarUnavailable{};
        std::size_t CollarTargets{},CollarReady{};
        std::size_t ProofTerminals{},ProofBytes{};
        std::size_t CoveredTiles{}, CoverageRoots{}, CoveredRoots{};
        bool Exterior{},ExteriorAvailable{};
        std::size_t ExteriorTargets{},ExteriorReady{},ExteriorFallback{},ExteriorInterfaces{},ExteriorInterfacesReady{};
        std::size_t ExteriorFallbackDomains{},ExteriorFallbackDomainsReady{};
        // Native campaign diagnostics only; not part of the public Luau/wire
        // Terrain:GetSourceInfo record.
        std::size_t PublicationJobs{},PublicationPreparedBytes{},PublicationReservedBytes{};
        std::size_t ExteriorVolumeCutTargets{},ExteriorVolumeCutsCurrent{};
        std::uint64_t PublicationDenials{},PublicationSuppressed{};
        std::uint64_t TransitionPreflights{};
        std::size_t ExteriorPrepared{}; // native-only cache state, not published cover
        std::size_t ExteriorBuildBatchCount{}; // queued/active targets: local single1 or full batch<=4; not execution/readiness
        std::size_t ExteriorPlanBuildJobs{}; // queued/active immutable Plan work, optionally coalescing its own mesh; not output/readiness
        std::size_t ExteriorContinuationTargets{}; // native-only stored live-generation service hints, not readiness or eligibility
    };
    enum class SourceRegionState { Requested, Generating, Loading, Admitting, Ready, Retiring, Failed };
    struct SourceGenerationRequest {
        std::string Token;
        SampleBox Bounds;
        bool Visual{};
        std::uint8_t Level{};
        std::uint32_t Stride{1}, SamplesPerAxis{32};
        std::optional<ExteriorHeightRequest> Exterior;
    };
    struct SourceResidencyInfo {
        std::size_t MaximumRegions{128};
        std::size_t Required{}, Requested{}, Generating{}, Loading{}, Admitting{}, Ready{}, Retiring{}, Failed{};
        std::size_t PreparedBytes{}, Jobs{};
        std::uint64_t Admissions{}, Retirements{}, Canceled{}, StaleResults{}, Failures{};
        bool DemandBudgetExceeded{};
        bool VisualNumericalIntakeAllowed{}; // scheduling intent only, never readiness
        bool ProgressiveServiceEnabled{};
        std::size_t VisualDispatchWaiting{},VisualDispatchSubmitted{},VisualDispatchMetadataBytes{};
        EditStatus LastAdmissionFailure{EditStatus::Committed};
        SourceVisualInfo Visual;
        std::size_t VerifiedFineChunks{},SupportFineChunks{},RetainedFineRenderBytes{},FinePresentationMaskBytes{};
    };

    // Terrain's provider, driven by the existing native spatial demand owner.
    // It does not own another public demand registry or execute creator Luau.
    class SourceResidency final {
    public:
        static constexpr std::size_t MaximumRegions = 128;
        static constexpr std::size_t MaximumRegionLimit = 256;
        static constexpr std::size_t MaximumJobs = 2;
        static constexpr std::size_t MaximumPreparedBytes = 16 * 1024 * 1024;
        using IssuerCheck = std::function<bool(SpatialResidencyAudience)>;
        SourceResidency(std::shared_ptr<RegionSource> Source, std::shared_ptr<SourceDurability> Durable,
            Field &Field, TerrainRuntime &Runtime, IssuerCheck Check, std::size_t RegionLimit = 0);
        ~SourceResidency();
        [[nodiscard]] bool SetDemand(std::span<const SpatialDestinationBounds> Areas);
        void Step();
        // Host pause edge revokes only creator-held Generating claims.
        void SuspendSourceGeneration();
        [[nodiscard]] bool Consume(const EditReceipt &Receipt);
        [[nodiscard]] bool Covers(const SpatialDestinationBounds &Bounds) const;
        // Reserve tracking for a semantic edit into verified canonical air.
        // Runs before edit admission; it never mutates logical content.
        [[nodiscard]] bool TrackEdit(SampleBox Bounds);
        [[nodiscard]] std::optional<SourceGenerationRequest> TakeRequest(SpatialResidencyAudience Issuer,bool AllowVisual=true);
        [[nodiscard]] std::string Complete(std::string_view Token, SpatialResidencyAudience Issuer,
            std::span<const std::uint8_t> Samples);
        [[nodiscard]] bool FailRequest(std::string_view Token, SpatialResidencyAudience Issuer);
        [[nodiscard]] std::size_t RetryFailures();
        [[nodiscard]] SourceResidencyInfo GetInfo() const;
        // Physical scheduling must not evaluate optional visual-currentness graphs.
        [[nodiscard]] SourceResidencyInfo GetPhysicalInfo() const;
        // Private native owner seam, not a Terrain/Luau API. Unknown/Worker
        // conservatively means contact; callers may only use a false absence.
        [[nodiscard]] bool HasPhysicalHeightContact(ExteriorHeightKey Key) const;
        [[nodiscard]] std::optional<Sample>ReadVerifiedSample(SamplePoint Point)const;
        void UpdateVisualDemand(const RenderCameraInput &Camera, std::uint32_t Width, std::uint32_t Height,
            const WorldVisualPolicy *Policy, std::uint64_t Revision);
        [[nodiscard]] static std::optional<SampleBox> LatticeBounds(GridSpec Grid, const SpatialDestinationBounds &Bounds);

    private:
        struct Result;
        struct Work;
        struct Record;
        struct Packet;
        [[nodiscard]] bool KnownAir(ChunkKey Key) const;
        [[nodiscard]] std::optional<Sample>ReadCommittedSample(SamplePoint Point)const;
        [[nodiscard]] bool HasPhysicalWork() const;
        [[nodiscard]] bool HasPending() const;
        [[nodiscard]] bool HasPending(ChunkKey Key) const;
        [[nodiscard]] bool HasPendingTicket(EditTicket Ticket) const;
        [[nodiscard]] std::vector<Record *> Ordered();
        void NativeRead(Record &Record);
        void StartJob(Record &Record, std::function<Result(std::stop_token)> Compute);
        void Collect();
        void UpdateFineVisualCoverage();
        void Cancel(Record &Record);
        void AdvancePacket();
        void FinishPacket(Record &Record, bool Clearing, EditTicket Ticket = 0, bool WholeLeaf = false);
        [[nodiscard]] Record *Owned(std::string_view Token, SpatialResidencyAudience Issuer);
        std::shared_ptr<RegionSource> Source;
        std::shared_ptr<SourceDurability> Durable;
        Field &FieldValue;
        TerrainRuntime &Runtime;
        IssuerCheck Check;
        const std::size_t RegionLimit;
        std::map<ChunkKey, Record> Regions;
        std::vector<std::shared_ptr<Work>> Jobs;
        // At most one required admission and one retirement. Jobs, immutable
        // snapshots and their actual-drain accounting stay in EditCoordinator.
        std::array<std::unique_ptr<Packet>, 2> Pending;
        std::string Epoch;
        std::uint64_t Sequence{};
        std::size_t Required{}, ClaimsThisStep{};
        SourceResidencyInfo Counters;
        SourcePhysicalDemandEnvelope PhysicalDemand; // fixed <=64B, complete Wanted including known air
        std::unique_ptr<SourceVisualResidency> Visual;
    };
}
