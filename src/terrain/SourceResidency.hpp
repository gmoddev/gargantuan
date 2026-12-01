// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "terrain/SourceDurability.hpp"
#include "terrain/TerrainRuntime.hpp"
#include "gargantuan/runtime/SpatialResidency.hpp"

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
        // Native campaign diagnostics only; not part of the public Luau/wire
        // Terrain:GetSourceInfo record.
        std::size_t PublicationJobs{},PublicationPreparedBytes{},PublicationReservedBytes{};
        std::uint64_t PublicationDenials{},PublicationSuppressed{};
    };
    enum class SourceRegionState { Requested, Generating, Loading, Admitting, Ready, Retiring, Failed };
    struct SourceGenerationRequest {
        std::string Token;
        SampleBox Bounds;
        bool Visual{};
        std::uint8_t Level{};
        std::uint32_t Stride{1}, SamplesPerAxis{32};
    };
    struct SourceResidencyInfo {
        std::size_t Required{}, Requested{}, Generating{}, Loading{}, Admitting{}, Ready{}, Retiring{}, Failed{};
        std::size_t PreparedBytes{}, Jobs{};
        std::uint64_t Admissions{}, Retirements{}, Canceled{}, StaleResults{}, Failures{};
        bool DemandBudgetExceeded{};
        EditStatus LastAdmissionFailure{EditStatus::Committed};
        SourceVisualInfo Visual;
        std::size_t VerifiedFineChunks{},SupportFineChunks{},RetainedFineRenderBytes{},FinePresentationMaskBytes{};
    };

    // Terrain's provider, driven by the existing native spatial demand owner.
    // It does not own another public demand registry or execute creator Luau.
    class SourceResidency final {
    public:
        static constexpr std::size_t MaximumRegions = 128;
        static constexpr std::size_t MaximumJobs = 2;
        static constexpr std::size_t MaximumPreparedBytes = 16 * 1024 * 1024;
        using IssuerCheck = std::function<bool(SpatialResidencyAudience)>;
        SourceResidency(std::shared_ptr<RegionSource> Source, std::shared_ptr<SourceDurability> Durable,
            Field &Field, TerrainRuntime &Runtime, IssuerCheck Check);
        ~SourceResidency();
        [[nodiscard]] bool SetDemand(std::span<const SpatialDestinationBounds> Areas);
        void Step();
        [[nodiscard]] bool Consume(const EditReceipt &Receipt);
        [[nodiscard]] bool Covers(const SpatialDestinationBounds &Bounds) const;
        // Reserve tracking for a semantic edit into verified canonical air.
        // Runs before edit admission; it never mutates logical content.
        [[nodiscard]] bool TrackEdit(SampleBox Bounds);
        [[nodiscard]] std::optional<SourceGenerationRequest> TakeRequest(SpatialResidencyAudience Issuer);
        [[nodiscard]] std::string Complete(std::string_view Token, SpatialResidencyAudience Issuer,
            std::span<const std::uint8_t> Samples);
        [[nodiscard]] bool FailRequest(std::string_view Token, SpatialResidencyAudience Issuer);
        [[nodiscard]] std::size_t RetryFailures();
        [[nodiscard]] SourceResidencyInfo GetInfo() const;
        void UpdateVisualDemand(const RenderCameraInput &Camera, std::uint32_t Width, std::uint32_t Height,
            const WorldVisualPolicy *Policy, std::uint64_t Revision);
        [[nodiscard]] static std::optional<SampleBox> LatticeBounds(GridSpec Grid, const SpatialDestinationBounds &Bounds);

    private:
        struct Result;
        struct Work;
        struct Record;
        struct Packet;
        [[nodiscard]] bool KnownAir(ChunkKey Key) const;
        [[nodiscard]] bool HasPhysicalWork() const;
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
        std::map<ChunkKey, Record> Regions;
        std::vector<std::shared_ptr<Work>> Jobs;
        std::unique_ptr<Packet> Pending;
        std::string Epoch;
        std::uint64_t Sequence{};
        std::size_t Required{}, ClaimsThisStep{};
        SourceResidencyInfo Counters;
        std::unique_ptr<SourceVisualResidency> Visual;
    };
}
