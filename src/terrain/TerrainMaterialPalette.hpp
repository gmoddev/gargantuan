// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/assets/AssetTypes.hpp"
#include "terrain/EditCoordinator.hpp"

#include <algorithm>

namespace gargantuan {
    class AssetService;
    class Workspace;

    namespace terrain {
        inline constexpr std::string_view TerrainMaterialBindingsAttribute = "TerrainMaterialBindings";
        [[nodiscard]] AssetContentId GetDefaultTerrainMaterialContract();

        // Linear swatches. Field material identities remain independent.
        inline constexpr std::array<std::array<std::uint8_t, 4>, 6> TerrainSwatches{{
            {107, 99, 82, 255},
            {61, 94, 41, 255},
            {97, 94, 84, 255},
            {89, 59, 36, 255},
            {161, 135, 79, 255},
            {199, 209, 217, 255},
        }};

        struct TerrainMaterialBinding {
            MaterialId Id{};
            AssetId Asset;
            float TextureScale{};
        };

        // Private renderer snapshot. IDs are terrain sample values; assets
        // supply the appearance of selected IDs without changing the field.
        class TerrainMaterialPalette final {
        public:
            static constexpr std::size_t MaximumBindings = 64;
            static constexpr std::size_t MaximumChunkMaterials = 4;

            // Resolve a complete opt-in snapshot from the current project
            // catalog. Zero-scale entries use factors; positive scales retain
            // opaque PBR texture identities for world-space projection.
            [[nodiscard]] static std::expected<std::shared_ptr<const TerrainMaterialPalette>, EditStatus>
            Resolve(AssetService &Assets, std::span<const TerrainMaterialBinding> Bindings);

            [[nodiscard]] bool HasTexturedBindings() const noexcept { return Textured; }
            [[nodiscard]] AssetContentId GetContract() const noexcept { return Contract; }
            [[nodiscard]] std::array<MaterialId,MaximumBindings>CaptureIds()const noexcept{
                std::array<MaterialId,MaximumBindings>Result{};
                for(std::size_t I=0;I<Entries.size();++I)Result[I]=Entries[I].Id;
                return Result;
            }

            [[nodiscard]] std::shared_ptr<const RenderTerrainBlendPalette> CaptureBlendPalette() const {
                auto Result = std::make_shared<RenderTerrainBlendPalette>();
                Result->Layers.reserve(Entries.size());
                for (const auto &Value : Entries) Result->Layers.push_back({Value.Id, Value.Material});
                return Result;
            }

            [[nodiscard]] std::uint8_t Find(MaterialId Id) const noexcept {
                const auto Found = std::ranges::lower_bound(Entries, Id, {}, &Entry::Id);
                return Found != Entries.end() && Found->Id == Id ? static_cast<std::uint8_t>(Found - Entries.begin() + 1) : 0;
            }

            [[nodiscard]] std::optional<AssetId> GetBaseColorImage(std::uint8_t Slot) const noexcept {
                return Entries[Slot - 1].BaseColorImage;
            }

            // Pass a nonzero slot from Find on this snapshot.
            [[nodiscard]] const RenderMaterialState &GetMaterial(std::uint8_t Slot) const noexcept {
                return Entries[Slot - 1].Material;
            }
            [[nodiscard]] const std::array<std::uint8_t, 4> &GetTint(std::uint8_t Slot) const noexcept {
                return Entries[Slot - 1].Tint;
            }

        private:
            struct Entry {
                MaterialId Id;
                RenderMaterialState Material;
                std::array<std::uint8_t, 4> Tint;
                std::optional<AssetId> BaseColorImage;
            };

            std::vector<Entry> Entries;
            bool Textured{};
            AssetContentId Contract;
        };

        // Read the ordinary serialized Workspace attribute once during startup.
        // A null palette selects the built-in tint.
        [[nodiscard]] std::expected<std::shared_ptr<const TerrainMaterialPalette>, EditStatus>
        ResolveTerrainMaterialBindings(const Workspace &World, AssetService &Assets);
    }
}
