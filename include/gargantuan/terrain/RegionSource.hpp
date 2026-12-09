// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/terrain/Persistence.hpp"
#include "gargantuan/terrain/ExteriorHeightSource.hpp"
#include "gargantuan/terrain/ExteriorHeightArchive.hpp"

#include <map>
#include <string>

namespace gargantuan::terrain {
    inline constexpr std::size_t MaximumSourceOverrides = 512;
    inline constexpr std::size_t MaximumSourceOverrideBytes = 16 * 1024 * 1024;
    inline constexpr std::size_t MaximumSourceRootBytes = 64 * 1024;
    // Artifact envelopes also contain the escaped bounded definition. They are
    // not KV root records and need not fit the provider's 64 KiB value ceiling.
    inline constexpr std::size_t MaximumSourceEnvelopeBytes = 128 * 1024;

    enum class RegionSourceKind : std::uint8_t { Authored, Procedural };
    enum class RegionSourceError : std::uint8_t {
        Invalid, Incompatible, Unavailable, Corrupt, Budget, Stale, Failed
    };

    // Persistent logical identity. Slot is stable across source versions so an
    // incompatible replacement finds and rejects the old durable root instead
    // of accidentally opening an empty namespace. VM/native lifetimes are absent.
    struct RegionSourceDefinition {
        RegionSourceKind Kind{RegionSourceKind::Authored};
        GridSpec Grid;
        std::string Slot;
        std::string Version;
        std::string Seed;
        std::string Configuration;
        std::string MaterialContract;
        bool operator==(const RegionSourceDefinition &) const = default;
    };

    enum class SourceDensityRelation : std::uint8_t { Unknown, Unchanged, Changed };
    struct SourceRegion {
        ChunkKey Key;
        // Null is explicitly known canonical air. No result is Unavailable,
        // never implicit success. Non-null bytes are a verified GTCH v1 leaf.
        std::shared_ptr<const std::vector<std::uint8_t>> Bytes;
        AssetContentId Digest;
        // Runtime verified fact for this exact override digest/canonical source.
        // Not persisted in GTCH/CAS; restored overrides start Unknown.
        SourceDensityRelation Density{SourceDensityRelation::Unknown};
    };

    using SourceRegionMap = std::map<ChunkKey, SourceRegion>;

    struct PreparedSourceOverrides {
        std::weak_ptr<const void> SourceIdentity;
        Revision BaseRevision{};
        Revision NextRevision{};
        SourceRegionMap Regions;
        std::size_t Bytes{};
    };

    // Main owns the mutable logical overlay. Immutable source leaves and typed
    // readers have the same confined ownership contract as existing Terrain I/O.
    // Native residency/provider state belongs elsewhere and never changes this
    // source's semantic revision merely by loading or evicting pages.
    class RegionSource final {
    public:
        [[nodiscard]] static std::expected<std::shared_ptr<RegionSource>, RegionSourceError> Create(
            RegionSourceDefinition Definition, TerrainManifest Baseline = {}, TerrainArtifactReader Reader = {});
        [[nodiscard]] const RegionSourceDefinition &GetDefinition() const noexcept { return Definition; }
        [[nodiscard]] const TerrainManifest &GetBaseline() const noexcept { return Baseline; }
        [[nodiscard]] Revision GetRevision() const noexcept { return LogicalRevision; }
        [[nodiscard]] const SourceRegionMap &GetOverrides() const noexcept { return Overrides; }
        [[nodiscard]] std::size_t GetOverrideBytes() const noexcept { return OverrideBytes; }
        [[nodiscard]] bool HasAutomaticDemand() const noexcept { return AutomaticDemand; }
        void SetAutomaticDemand(bool Value) noexcept { AutomaticDemand = Value; }
        [[nodiscard]] std::size_t GetDeclaredClosureBytes() const noexcept;
        [[nodiscard]] AssetContentId GetBinding() const noexcept { return Binding; }

        // Native foundation only: opt-in immutable render descriptor. Source
        // authority/revision/overrides remain canonical. The existing visual
        // owner will consume this identity; there is no second coordinator.
        [[nodiscard]] std::expected<AssetContentId,RegionSourceError> ConfigureExteriorHeight(ExteriorHeightDefinition Value);
        [[nodiscard]] const std::optional<ExteriorHeightDefinition>&GetExteriorHeight()const noexcept{return ExteriorHeight;}
        [[nodiscard]] AssetContentId GetExteriorHeightBinding()const noexcept{return ExteriorBinding;}
        [[nodiscard]] std::size_t GetExteriorArchiveResidentBytes()const noexcept{
            return ExteriorArchive?ExteriorArchive->GetResidentBytes()+4*sizeof(void*):0;
        }
        // Worker-only immutable artifact retrieval. The existing optional owner
        // reserves manifest/payload/decoded/reframed work before invoking it.
        [[nodiscard]] std::expected<std::vector<std::uint8_t>,RegionSourceError>ReadExteriorHeight(
            const ExteriorHeightRequest&Request,std::stop_token Stop={})const;
        [[nodiscard]] std::expected<void,RegionSourceError>VerifyExteriorHeightArchive(std::stop_token Stop={})const;

        // Synchronous reader is for immutable authored artifacts. Gameplay uses
        // bounded native retrieval jobs, not filesystem reads on the VM thread.
        [[nodiscard]] std::expected<SourceRegion, RegionSourceError> ReadAuthored(ChunkKey Key) const;
        [[nodiscard]] std::optional<SourceRegion> ReadOverride(ChunkKey Key) const;
        [[nodiscard]] SourceDensityRelation GetDensityRelation(ChunkKey Key)const;
        [[nodiscard]] bool RememberDensityRelation(ChunkKey Key,AssetContentId ExpectedDigest,SourceDensityRelation Value);
        [[nodiscard]] std::uint64_t GetDensityKnowledgeRevision()const noexcept{return DensityKnowledgeRevision;}
        [[nodiscard]] std::expected<PreparedSourceOverrides, RegionSourceError> PrepareOverrides(
            const Snapshot &Preview, std::span<const ChangedChunk> Changes) const;
        [[nodiscard]] bool IsCurrent(const PreparedSourceOverrides &Prepared) const noexcept;
        [[nodiscard]] bool Install(PreparedSourceOverrides &&Prepared) noexcept;

        // CAS-root bytes also bind immutable leaf digests and explicit-air
        // overrides. A root is the atomic durability unit, not each leaf part.
        [[nodiscard]] std::expected<std::vector<std::uint8_t>, RegionSourceError> EncodeRoot(
            const PreparedSourceOverrides *Prepared = nullptr) const;
        [[nodiscard]] std::expected<void, RegionSourceError> RestoreRoot(
            std::span<const std::uint8_t> Root, const TerrainArtifactReader &OverrideReader);

        [[nodiscard]] std::expected<TerrainCapture, TerrainPersistenceError> Capture(
            ProjectId Project, TerrainDatasetId Dataset) const;
        [[nodiscard]] static bool IsEnvelope(std::span<const std::uint8_t> Bytes) noexcept;
        [[nodiscard]] static std::expected<std::shared_ptr<RegionSource>, TerrainPersistenceError> Load(
            ProjectId Project, TerrainDatasetId Dataset, AssetContentId Digest,
            const TerrainArtifactReader &Reader);

    private:
        RegionSource(RegionSourceDefinition Definition, TerrainManifest Baseline, TerrainArtifactReader Reader);
        RegionSourceDefinition Definition;
        TerrainManifest Baseline;
        TerrainArtifactReader Reader;
        std::shared_ptr<const void> Identity{std::make_shared<const int>(0)};
        AssetContentId Binding;
        SourceRegionMap Overrides;
        Revision LogicalRevision{1};
        std::size_t OverrideBytes{};
        bool AutomaticDemand{true};
        std::optional<ExteriorHeightDefinition> ExteriorHeight;
        AssetContentId ExteriorBinding;
        std::uint64_t DensityKnowledgeRevision{1};
        std::shared_ptr<const ExteriorHeightArchive>ExteriorArchive;
    };
}
