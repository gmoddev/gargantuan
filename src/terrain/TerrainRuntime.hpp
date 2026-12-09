// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/runtime/JobSystem.hpp"
#include "gargantuan/assets/AssetTypes.hpp"
#include "terrain/RenderStage.hpp"
#include "gargantuan/runtime/WorldVisualPolicy.hpp"
#include <functional>
#include <stdexcept>

namespace gargantuan {
    class PhysicsWorld;
    struct RenderCameraInput;
}

namespace gargantuan::terrain {
    class PhysicsStage;
    class VisualDensityView;
    class RegionSource;

    class TerrainRuntime final {
    public:
        // Main-only, before a runtime or query path is exposed. A denial
        // destroys every native body prepared for this candidate.
        [[nodiscard]] static std::expected<std::unique_ptr<TerrainRuntime>, EditStatus>
        Start(Field &World, ObjectId TerrainOwner, PhysicsWorld &Physics, bool AllowEdits,
            bool AllowReplicaReplacement = false, bool ExperimentalVisualDensity = false,
            std::shared_ptr<const TerrainMaterialPalette> Palette = {}, bool MaterialBlending = false);
        ~TerrainRuntime();

        [[nodiscard]] std::expected<EditTicket, EditStatus> Submit(EditRequest Request,
            std::optional<Revision> ExpectedRevision = std::nullopt);
        [[nodiscard]] bool Cancel(EditTicket Ticket) noexcept;
        // Native residency is physical publication, never a logical source edit.
        [[nodiscard]] std::expected<EditTicket, EditStatus> SubmitMaterialization(EditRequest Request, bool RequireDisjoint = false);
        [[nodiscard]] std::expected<EditTicket, EditStatus> SubmitSourceMaterialization(ChunkKey Key,
            std::vector<SampleWrite> Writes, bool RequireDisjoint = false);
        void BindLogicalSource(std::shared_ptr<RegionSource> Source);
        // SourceResidency certifies complete canonical halo support. This is
        // a presentation mask; physical support and admission charges stay put.
        void SetSourceVisualCoverage(std::vector<ChunkKey> Keys);
        void QueueSourceRead(std::function<void()> Work) { Jobs.Submit(std::move(Work)); }
        void QueueSourceVisualRead(std::function<void()> Work,std::function<void()> Rejected) {
            if(!Work||!Rejected)throw std::invalid_argument("[Terrain:Preparation] Invalid visual work submission");
            Jobs.Submit(std::move(Work));
        }
        [[nodiscard]] AssetContentId GetMaterialContract() const noexcept { return MaterialContract; }
        [[nodiscard]] std::array<MaterialId,64>CaptureVisualMaterialIds()const noexcept;
        [[nodiscard]] std::vector<SampleBox> GetSourceEditBounds() const;
        [[nodiscard]] bool NeedsPoll() const noexcept { return Edits && Edits->NeedsPoll(); }
        [[nodiscard]] std::vector<EditReceipt> Poll();
        [[nodiscard]] std::shared_ptr<const RenderState> CaptureRender() const noexcept;
        [[nodiscard]] std::shared_ptr<const RenderState> CapturePhysicalRender() const noexcept;
        [[nodiscard]] std::shared_ptr<const RenderState> CaptureRetainedPhysicalRender() const noexcept { return Render.Capture(); }
        [[nodiscard]] std::size_t GetSourceVisualMaskBytes()const noexcept{return SourceVisualCoverage.capacity()*sizeof(ChunkKey);}
        [[nodiscard]] const PhysicsStage &GetPhysicsStage() const noexcept { return *Physics; }
        [[nodiscard]] EditCoordinator::ResourceInfo GetEditResourceInfo() const noexcept {
            return Edits ? Edits->GetResourceInfo() : EditCoordinator::ResourceInfo{};
        }
        [[nodiscard]] std::expected<void, EditStatus> InstallReplica(
            GridSpec Grid, std::vector<ChunkPublicationCandidate> Prepared, Revision Publication);
        void UpdateVisualDensity(const RenderCameraInput &Camera, std::uint32_t Width, std::uint32_t Height);
        [[nodiscard]] bool CanConfigureMaterialBlending(bool Value) const noexcept;
        [[nodiscard]] bool ConfigureVisuals(const WorldVisualPolicy *Policy, std::uint64_t Revision);
        [[nodiscard]] EditStatus PublishDistantVisuals(std::span<const ChunkPublicationCandidate> Changes,
            std::size_t SourceGeometryBytes = 0);
        void ClearDistantVisuals();
        [[nodiscard]] bool HasVisualPreparation() const noexcept;
        [[nodiscard]] std::uint64_t GetVisualCapacityRevision() const noexcept { return VisualCapacityRevision; }
        [[nodiscard]] bool HasDistantVisual(ChunkKey Key, const std::shared_ptr<const SurfaceMesh> &Source) const noexcept;
        [[nodiscard]] EditStatus PublishVisualTiles(std::span<const VisualTilePublicationCandidate> Changes,std::size_t SourceGeometryBytes,
            VisualPublicationTransfer Transfer={});
        // Main reserves immutable publication inputs. SourceResidency queues
        // Prepare on existing workers, then Main revalidates before admission.
        [[nodiscard]] std::expected<std::shared_ptr<PublicationPreparation>,EditStatus>
        ReserveVisualTilePreparation(std::span<const VisualTilePublicationCandidate> Changes,std::size_t SourceGeometryBytes);
        [[nodiscard]] EditStatus PublishPreparedVisualTiles(std::span<const VisualTilePublicationCandidate> Changes,
            std::size_t SourceGeometryBytes,const std::shared_ptr<PublicationPreparation>&Preparation);
        [[nodiscard]] bool HasVisualTile(VisualTileKey Key,const std::shared_ptr<const SurfaceMesh> &Source) const noexcept;

    private:
        friend class SourceResidency;
        [[nodiscard]] bool HasPendingEditDependency(ChunkKey Key)const noexcept;
        TerrainRuntime(Field &World, ObjectId TerrainOwner, PhysicsWorld &Physics, bool AllowEdits,
            bool AllowReplicaReplacement, bool ExperimentalVisualDensity,
            std::shared_ptr<const TerrainMaterialPalette> Palette, bool MaterialBlending);
        const ObjectId VisualOwner;
        const GridSpec Grid;
        const bool AllowEdits;
        const bool AllowReplicaReplacement;
        const AssetContentId MaterialContract;
        std::unique_ptr<PhysicsStage> Physics;
        RenderStage Render;
        std::unique_ptr<RenderStage> DistantRender;
        std::shared_ptr<const TerrainMaterialPalette> VisualPalette;
        std::optional<WorldVisualPolicy> VisualPolicy;
        std::uint64_t VisualPolicyRevision{};
        bool MaterialBlending{};
        Revision DistantPublication{};
        std::uint64_t VisualCapacityRevision{};
        mutable std::shared_ptr<const RenderState> CombinedRender, CombinedFine, CombinedDistant;
        JobSystem Jobs{2, JobSystem::StartPolicy::OnFirstSubmission};
        std::optional<EditCoordinator> Edits;
        std::shared_ptr<RegionSource> LogicalSource;
        std::vector<ChunkKey> SourceVisualCoverage;
        mutable std::shared_ptr<const RenderState> SourceFineInput,SourceFineRender;
        std::vector<std::pair<EditTicket, SampleBox>> SourceEdits;
        std::unique_ptr<VisualDensityView> Detail;
        Revision VisualPublication{};
        bool VisualAdmissionLogged{};
        Revision ReplicaPublication{};
        std::map<ChunkKey, std::shared_ptr<const SurfaceMesh>> ReplicaSurfaces;
    };
}
