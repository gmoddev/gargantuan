// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/render/RenderPublication.hpp"
#include "terrain/EditCoordinator.hpp"
#include "gargantuan/runtime/VisualTile.hpp"

#include <map>
#include <limits>
#include <functional>

namespace gargantuan::terrain {
    class TerrainMaterialPalette;
    struct PackedVisualMesh;
    enum class TerrainMaterialRenderMode : std::uint8_t { Tint, PrimitivePbr, BlendedPbr };

    struct RenderChunk {
        RenderMeshCreate Resource;
        RenderObjectCreate Draw;
        std::size_t Bytes{};
        std::size_t AdmissionBytes{};
        std::weak_ptr<const SurfaceMesh> Source;
    };

    struct RenderVisualVariant {
        RenderChunk Fine;
        RenderChunk Reduced;
    };

    struct RenderState {
        std::map<ChunkKey, RenderChunk> Chunks;
        std::map<VisualTileKey, RenderChunk> VisualTiles;
        std::map<ChunkKey, RenderVisualVariant> VisualVariants;
        std::shared_ptr<const RenderTerrainDraws> Draws;
        std::size_t Bytes{};
        std::size_t AdmissionBytes{};
        std::size_t VisualVariantBytes{};
    };

    enum class RenderVisualAction : std::uint8_t { Warm, Fine, Reduced, Evict };
    struct VisualTilePublicationCandidate {
        VisualTileKey Key;
        std::shared_ptr<const SurfaceMesh> Visual;
        std::shared_ptr<const PackedVisualMesh> PackedVisual;
    };
    struct VisualPublicationTransfer {
        std::size_t SourceBytes{};
        std::size_t MetadataBytes{};
        std::function<std::size_t(std::size_t)> Consume;
    };

    struct RenderVisualChange {
        ChunkKey Key;
        RenderMeshIdentity ExpectedFine;
        RenderVisualAction Action{};
        std::shared_ptr<const SurfaceMesh> Fine;
        std::shared_ptr<const SurfaceMesh> Reduced;
    };

    struct VisualPreparationInfo {
        std::size_t RetainedInputBytes{}, PreparedRenderBytes{}, ReservedPreparationBytes{}, PeakPreparationBytes{};
        std::size_t MetadataBytes{}, RetainedOldRenderBytes{}, OldSnapshotMetadataBytes{};
        bool Complete{}, CapturedCurrent{};
    };

    // One copy-on-write publication owner per terrain scope. This holds only
    // renderer-neutral immutable CPU values. The GPU cache retires buffers.
    class RenderStage final : public CohortPublisher {
    public:
        static constexpr std::size_t MaximumBytes = 32 * 1024 * 1024;
        static constexpr std::size_t MaximumPhysicalChunks = EditCoordinator::MaximumActiveChunks;
        // Explicitly selected optional hierarchy conversion only. Fine chunks,
        // legacy variants and optional preparation retain separate limits.
        static constexpr std::size_t MaximumVisualTileBytes = 512 * 1024 * 1024;
        static constexpr std::size_t MaximumVisualPreparationBytes = 128 * 1024 * 1024;
        static constexpr std::size_t MaximumVisualVariants = 16;
        static constexpr std::size_t MaximumVisualVariantBytes = 4 * 1024 * 1024;
        static constexpr std::size_t MaximumWarmVariants = 2;
        static constexpr std::size_t MaximumWarmBytes = 256 * 1024;

        explicit RenderStage(ObjectId Owner);
        RenderStage(ObjectId Owner, std::shared_ptr<const TerrainMaterialPalette> Palette,
            TerrainMaterialRenderMode Mode = TerrainMaterialRenderMode::Tint);
        ~RenderStage() override;
        RenderStage(const RenderStage &) = delete;
        RenderStage &operator=(const RenderStage &) = delete;
        [[nodiscard]] std::expected<std::unique_ptr<StagedPublication>, EditStatus>
        Stage(GridSpec Grid, std::span<const ChunkPublicationCandidate> Chunks) override;
        [[nodiscard]] std::expected<std::shared_ptr<PublicationPreparation>, EditStatus>
        ReservePreparation(GridSpec Grid,std::span<const ChunkPublicationCandidate> Chunks) override;
        [[nodiscard]] std::expected<std::unique_ptr<StagedPublication>, EditStatus>
        StagePrepared(GridSpec Grid,std::span<const ChunkPublicationCandidate> Chunks,
            const std::shared_ptr<PublicationPreparation> &Preparation) override;
        // Warm publishes an inactive resource. A later stage may bind it.
        // Fine replacements and visual changes have disjoint, sorted keys.
        [[nodiscard]] std::expected<std::unique_ptr<StagedPublication>, EditStatus>
        StageVisualDensity(GridSpec Grid, std::span<const ChunkPublicationCandidate> Chunks,
            std::span<const RenderVisualChange> Changes,
            std::size_t AggregateAdmissionLimit = MaximumBytes + MaximumVisualVariantBytes,
            std::size_t OtherChunkCount = 0,const std::shared_ptr<PublicationPreparation> &Preparation = {});
        [[nodiscard]] std::expected<std::unique_ptr<StagedPublication>, EditStatus>
        StageVisualTiles(GridSpec Grid, std::span<const VisualTilePublicationCandidate> Tiles,
            std::size_t AggregateAdmissionLimit, std::size_t OtherChunkCount = 0,
            std::size_t MaximumPreparationBytes=std::numeric_limits<std::size_t>::max(),
            const VisualPublicationTransfer* Transfer=nullptr);
        // Main reserves immutable input/old-state ownership and complete output
        // headroom before existing workers decode/convert the private candidate.
        [[nodiscard]] std::expected<std::shared_ptr<PublicationPreparation>, EditStatus>
        ReserveVisualTiles(GridSpec Grid, std::span<const VisualTilePublicationCandidate> Tiles,
            std::size_t AggregateAdmissionLimit, std::size_t OtherChunkCount, std::size_t MaximumPreparationBytes);
        [[nodiscard]] std::expected<std::unique_ptr<StagedPublication>, EditStatus>
        StagePreparedVisualTiles(GridSpec Grid, std::span<const VisualTilePublicationCandidate> Tiles,
            std::size_t AggregateAdmissionLimit, std::size_t OtherChunkCount, std::size_t MaximumPreparationBytes,
            const std::shared_ptr<PublicationPreparation> &Preparation);
        [[nodiscard]] static VisualPreparationInfo GetVisualPreparationInfo(
            const std::shared_ptr<PublicationPreparation> &Preparation);
        [[nodiscard]] std::shared_ptr<const RenderState> Capture() const noexcept;
        [[nodiscard]] bool SetModeIfEmpty(TerrainMaterialRenderMode Mode);

    private:
        friend class TerrainRenderPreview;
        RenderStage();
        class Token;
        class Preparation;
        class VisualPreparation;
        struct Impl;
        std::shared_ptr<Impl> State;
    };

    // A detached editor preview can be prepared before the replacement scene
    // has its canonical Terrain instance. Bind once before publishing draws.
    class TerrainRenderPreview final {
    public:
        TerrainRenderPreview() = default;
        TerrainRenderPreview(TerrainRenderPreview &&) noexcept = default;
        TerrainRenderPreview &operator=(TerrainRenderPreview &&) noexcept = default;
        [[nodiscard]] static std::expected<TerrainRenderPreview, EditStatus> Prepare(const Field &Storage,
            std::shared_ptr<const TerrainMaterialPalette> Palette = {}, bool CaptureMaterials = false);
        [[nodiscard]] std::shared_ptr<const RenderState> Bind(ObjectId Owner) && noexcept;

    private:
        std::shared_ptr<RenderState> State;
        std::shared_ptr<RenderTerrainDraws> Draws;
    };

    [[nodiscard]] std::shared_ptr<const RenderState> GetFineTerrainRenderState(
        const std::shared_ptr<const RenderState> &State);
    void AppendTerrainRenderState(RenderPublication &Publication, const std::shared_ptr<const RenderState> &Before,
        const std::shared_ptr<const RenderState> &After);
}
