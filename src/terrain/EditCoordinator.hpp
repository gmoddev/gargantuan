// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/terrain/Field.hpp"
#include "gargantuan/terrain/Surface.hpp"

#include <optional>
#include <variant>

namespace gargantuan {
    class JobSystem;
}

namespace gargantuan::terrain {
    struct SmoothEdit {
        SampleBox Bounds;
        std::uint8_t Strength{};
    };

    using EditRequest = std::variant<std::vector<SampleWrite>, SphereBrush, BoxBrush, SmoothEdit>;
    using EditTicket = std::uint64_t;

    enum class EditStatus {
        Committed,
        Canceled,
        InvalidInput,
        LimitExceeded,
        Stale,
        PreparationFailed,
        PublicationDenied,
        Unavailable,
        ReopenCapacityExceeded,
        OutstandingEditsExceeded,
        AffectedChunksExceeded,
        ActiveChunksExceeded,
        CohortGeometryBytesExceeded,
        ResidentGeometryBytesExceeded,
        RenderBytesExceeded,
        RenderChunksExceeded,
        FieldBytesExceeded,
        FieldEntriesExceeded,
        PreparedFieldBytesExceeded,
        CollisionFootprintExceeded,
        CollisionPreparedBytesExceeded,
        CollisionChunksExceeded,
        SourceOverridesExceeded,
    };

    struct EditReceipt {
        EditTicket Ticket{};
        EditStatus Status{};
        Revision CommittedRevision{};
        std::optional<Revision> ContentRevision;
    };

    // Pure admission shared by persisted scenes and runtime startup.
    [[nodiscard]] std::expected<void, EditStatus> ValidateTerrainReopenProfile(const Field &Storage);
    [[nodiscard]] std::expected<SampleBox, FieldError> GetTerrainEditBounds(GridSpec Grid, const EditRequest &Request);

    struct ChunkPublicationCandidate {
        ChunkKey Key;
        std::shared_ptr<const SurfaceMesh> Visual;
        CollisionSurfaceMesh Collision;
        bool GeometryChanged{};
        std::size_t RenderBytesFloor{};
    };

    class StagedPublication {
    public:
        virtual ~StagedPublication() = default;
        // Installation runs on Main with no simulation or query interleave.
        // Destruction without installation releases all staged resources.
        virtual void Install(Revision Value) noexcept = 0;
        [[nodiscard]] virtual bool IsInstalled() const noexcept { return true; }
    };

    class ContentPublication {
    public:
        virtual ~ContentPublication() = default;
        [[nodiscard]] virtual bool IsCurrent() const noexcept = 0;
        // Runs immediately after successful Field commit, before final provider
        // install. A quarantined physical provider must not lose logical edits.
        virtual void Install() noexcept = 0;
    };

    class PublicationPreparation {
    public:
        virtual ~PublicationPreparation() = default;
        // Worker-only immutable preparation. No live provider/world access.
        [[nodiscard]] virtual EditStatus Prepare(std::stop_token Stop) = 0;
        [[nodiscard]] virtual std::size_t GetPreparedRenderBytes() const noexcept {return 0;}
    };

    class CohortPublisher {
    public:
        virtual ~CohortPublisher() = default;
        [[nodiscard]] virtual std::expected<std::unique_ptr<ContentPublication>, EditStatus>
        PrepareContent(const PreparedEdit &) { return std::unique_ptr<ContentPublication>{}; }
        [[nodiscard]] virtual std::optional<Revision> GetContentRevision() const { return {}; }
        // Main reserves before dispatch. A null result preserves synchronous
        // custom-provider behavior without an additional worker phase.
        [[nodiscard]] virtual std::expected<std::shared_ptr<PublicationPreparation>, EditStatus>
        ReservePreparation(GridSpec, std::span<const ChunkPublicationCandidate>) { return std::shared_ptr<PublicationPreparation>{}; }
        [[nodiscard]] virtual std::expected<std::unique_ptr<StagedPublication>, EditStatus>
        StagePrepared(GridSpec Grid, std::span<const ChunkPublicationCandidate> Chunks,
            const std::shared_ptr<PublicationPreparation> &Preparation) {
            if (Preparation) return std::unexpected(EditStatus::PublicationDenied);
            return Stage(Grid, Chunks);
        }
        [[nodiscard]] virtual std::expected<std::unique_ptr<StagedPublication>, EditStatus>
        Stage(GridSpec Grid, std::span<const ChunkPublicationCandidate> Chunks) = 0;
    };

    [[nodiscard]] std::expected<void, EditStatus> PrepareTerrainPreviewCohorts(
        const Field &Storage, JobSystem &Jobs, CohortPublisher &Publisher, bool CaptureMaterials = false);

    // The caller exclusively owns the detached field throughout preparation.
    // A 3³ source neighborhood has at most 4³ contour owners.
    inline constexpr std::size_t MaximumReplicaContourChunks = 64;
    [[nodiscard]] std::expected<std::vector<ChunkPublicationCandidate>, EditStatus>
    PrepareTerrainReplica(const Field &Storage, std::stop_token Stop);

    // A terrain owner calls these methods only on Main. Workers own their
    // snapshots, stop state and results and never retain this or a Field pointer.
    class EditCoordinator final {
    public:
        static constexpr std::size_t MaximumOutstanding = 4;
        static constexpr std::size_t MaximumActiveChunks = 512;
        // One native 32-cubed source leaf plus the existing two-sample contour
        // expansion. Ordinary and semantic creator edits retain their cap of 8.
        static constexpr std::size_t MaximumSourceCohortChunks = 27;
        static constexpr std::size_t MaximumCohortGeometryBytes = 16 * 1024 * 1024;
        static constexpr std::size_t MaximumResidentVisualBytes = 64 * 1024 * 1024;
        struct ResourceInfo {
            std::size_t PendingEdits{};
            std::size_t PreparedEdits{};
            std::size_t PreparedFieldBytes{};
            std::size_t PreparedGeometryBytes{};
            std::size_t PreparedRenderBytes{};
            std::size_t ResidentGeometryBytes{};
            std::size_t ActiveChunks{};
            std::size_t RetainedVersionEntries{};
            std::size_t ReclaimableFieldEntries{};
        };
        EditCoordinator(Field &Storage, JobSystem &Jobs, bool CaptureMaterials=false);
        ~EditCoordinator();
        EditCoordinator(const EditCoordinator &) = delete;
        EditCoordinator &operator=(const EditCoordinator &) = delete;

        [[nodiscard]] std::expected<EditTicket, EditStatus> Submit(EditRequest Request,
            std::optional<Revision> ExpectedRevision = std::nullopt);
        [[nodiscard]] bool Cancel(EditTicket Ticket) noexcept;
        [[nodiscard]] std::vector<EditReceipt> Poll(CohortPublisher &Publisher);
        [[nodiscard]] bool NeedsPoll() const noexcept;
        [[nodiscard]] std::size_t GetPendingCount() const noexcept;
        [[nodiscard]] std::size_t GetActiveCount() const noexcept;
        [[nodiscard]] ResourceInfo GetResourceInfo() const noexcept;

    private:
        friend class TerrainRuntime;
        // Main-only: the immutable full contour/read closure of every still
        // pending job, including canceled or finished-but-uncollected work.
        [[nodiscard]] bool HasPendingDependency(ChunkKey Key)const noexcept;
        [[nodiscard]] bool ConfigureMaterialCapture(bool Value) noexcept;
        [[nodiscard]] bool CanConfigureMaterialCapture(bool Value) const noexcept;
        [[nodiscard]] std::expected<EditTicket, EditStatus> SubmitMaterialization(EditRequest Request, bool RequireDisjoint = false);
        [[nodiscard]] std::expected<EditTicket, EditStatus> SubmitSourceMaterialization(ChunkKey Key,
            std::vector<SampleWrite> Writes, bool RequireDisjoint = false);
        [[nodiscard]] std::expected<EditTicket, EditStatus> SubmitLogical(EditRequest Request,
            std::optional<Revision> ExpectedRevision);
        [[nodiscard]] std::expected<EditTicket, EditStatus> SubmitImpl(EditRequest Request,
            std::optional<Revision> ExpectedRevision, bool Semantic, std::optional<Revision> ExpectedLogical = {},
            bool SourceLeaf = false, bool RequireDisjoint = false);
        // Only used during detached runtime construction. Failure destroys the
        // owning publisher and any earlier batches admitted to it.
        [[nodiscard]] std::expected<void, EditStatus> BuildInitialResidency(CohortPublisher &Publisher);
        [[nodiscard]] std::map<ChunkKey, std::shared_ptr<const SurfaceMesh>> TakeResidentSurfaces();
        [[nodiscard]] const std::map<ChunkKey, std::shared_ptr<const SurfaceMesh>> &GetResidentSurfaces() const;

        struct Impl;
        std::unique_ptr<Impl> State;
    };
}
