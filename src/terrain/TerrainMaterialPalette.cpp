// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "terrain/TerrainMaterialPalette.hpp"
#include "gargantuan/runtime/AttributeValidation.hpp"
#include "gargantuan/services/AssetService.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "serialization/JsonCodec.hpp"

#include <cmath>
#include <bit>

namespace gargantuan::terrain {
    AssetContentId GetDefaultTerrainMaterialContract() {
        static const auto Value = [] {
            constexpr std::string_view Name = "GargantuanTerrainTintSchema1";
            return AssetContentId::Hash(std::span(reinterpret_cast<const std::uint8_t *>(Name.data()), Name.size()));
        }();
        return Value;
    }
    std::expected<std::shared_ptr<const TerrainMaterialPalette>, EditStatus> TerrainMaterialPalette::Resolve(
        AssetService &Assets, std::span<const TerrainMaterialBinding> Bindings) {
        if (Bindings.size() > MaximumBindings) return std::unexpected(EditStatus::LimitExceeded);
        if (Bindings.empty()) return std::shared_ptr<const TerrainMaterialPalette>{};
        try {
            std::vector<TerrainMaterialBinding> Ordered(Bindings.begin(), Bindings.end());
            std::ranges::sort(Ordered, {}, &TerrainMaterialBinding::Id);
            MaterialId Previous = 0;
            for (const auto &Binding : Ordered) {
                if (Binding.Id == Previous || !Binding.Asset.IsValid() || !std::isfinite(Binding.TextureScale) ||
                    Binding.TextureScale < 0.f || Binding.TextureScale > 16.f) return std::unexpected(EditStatus::InvalidInput);
                Previous = Binding.Id;
            }

            auto Palette = std::make_shared<TerrainMaterialPalette>();
            Palette->Entries.reserve(Ordered.size());
            std::vector<std::uint8_t> ContractBytes;
            bool ContractAvailable = true;
            const auto AddText = [&](const std::string &Text) {
                ContractBytes.insert(ContractBytes.end(), Text.begin(), Text.end()); ContractBytes.push_back(0);
            };
            const auto Add32 = [&](std::uint32_t Value) {
                for (unsigned Byte = 0; Byte < 4; ++Byte) ContractBytes.push_back(static_cast<std::uint8_t>(Value >> (8 * Byte)));
            };
            AddText("GargantuanTerrainMaterialSchema1");
            for (const auto &Binding : Ordered) {
                const auto Record = Assets.GetAsset(AssetReference::FromAssetId(Binding.Asset).Value);
                if (!Record || Record->BuiltIn || !Record->Asset || Record->ContentRevision == 0 ||
                    !Record->ContentId.IsValid() ||
                    (Record->State != AssetState::Ready && Record->State != AssetState::Stale &&
                        Record->State != AssetState::Importing))
                    return std::unexpected(EditStatus::Unavailable);
                const auto *Source = std::get_if<ImportedMaterial>(Record->Asset.get());
                if (!Source || Record->Kind != AssetKind::Material || Source->AlphaMode != AssetMaterialAlphaMode::Opaque)
                    return std::unexpected(EditStatus::InvalidInput);
                Add32(Binding.Id); AddText(Binding.Asset.ToString()); AddText(Record->ContentId.ToString());
                Add32(std::bit_cast<std::uint32_t>(Binding.TextureScale == 0.f ? 0.f : Binding.TextureScale));
                auto Dependencies = Record->Dependencies;
                if (Dependencies.size() > 64) { ContractAvailable = false; Dependencies.clear(); }
                std::ranges::sort(Dependencies);
                Dependencies.erase(std::unique(Dependencies.begin(), Dependencies.end()), Dependencies.end());
                Add32(static_cast<std::uint32_t>(Dependencies.size()));
                for (const auto Dependency : Dependencies) {
                    const auto Input = Assets.GetAsset(AssetReference::FromAssetId(Dependency).Value);
                    if (!Input || !Input->ContentId.IsValid()) ContractAvailable = false;
                    else { AddText(Dependency.ToString()); AddText(Input->ContentId.ToString()); }
                }

                // Legacy bindings retain the factor/tint profile. Explicit
                // TextureScale opts into renderer-owned world projection.
                RenderMaterialState Value;
                Value.Revision = Record->ContentRevision;
                Value.ShadingModel = RenderShadingModel::MetallicRoughness;
                Value.BaseColorFactor = glm::vec4(glm::vec3(Source->BaseColorFactor), 1.f);
                Value.Metallic = Source->MetallicFactor;
                Value.Roughness = Source->RoughnessFactor;
                Value.EmissiveFactor = Source->EmissiveFactor;
                if (Binding.TextureScale > 0.f) {
                    const auto Resolved = Assets.ResolveMaterial(AssetReference::FromAssetId(Binding.Asset).Value);
                    if (!Resolved) return std::unexpected(EditStatus::Unavailable);
                    Value = Resolved->RenderState;
                    Value.WorldTextureScale = Binding.TextureScale;
                    Palette->Textured = true;
                }
                const auto Channel = [](float Factor) {
                    return static_cast<std::uint8_t>(std::lround(std::clamp(Factor, 0.f, 1.f) * 255.f));
                };
                Palette->Entries.push_back({Binding.Id, Value, {
                    Channel(Value.BaseColorFactor.r), Channel(Value.BaseColorFactor.g), Channel(Value.BaseColorFactor.b), 255},
                    Value.BaseColorTexture ? Source->BaseColorTexture : std::nullopt});
            }
            if (ContractAvailable) Palette->Contract = AssetContentId::Hash(ContractBytes);
            return Palette;
        } catch (const std::bad_alloc &) {
            return std::unexpected(EditStatus::LimitExceeded);
        }
    }

    std::expected<std::shared_ptr<const TerrainMaterialPalette>, EditStatus>
    ResolveTerrainMaterialBindings(const Workspace &World, AssetService &Assets) {
        try {
            const auto Attribute = World.GetAttributeValue(TerrainMaterialBindingsAttribute);
            if (!Attribute) return std::shared_ptr<const TerrainMaterialPalette>{};
            const auto *Encoded = std::get_if<std::string>(&*Attribute);
            if (!Encoded) return std::unexpected(EditStatus::InvalidInput);
            if (Encoded->empty()) return std::shared_ptr<const TerrainMaterialPalette>{};

            const auto Rows = JsonCodec::Parse(*Encoded, MaximumAttributeValueBytes, TerrainMaterialBindingsAttribute);
            if (!Rows) {
                switch (Rows.error().Code) {
                    case SerializationErrorCode::LimitExceeded: return std::unexpected(EditStatus::LimitExceeded);
                    case SerializationErrorCode::InternalFailure: return std::unexpected(EditStatus::PreparationFailed);
                    default: return std::unexpected(EditStatus::InvalidInput);
                }
            }
            if (!Rows->is_array()) return std::unexpected(EditStatus::InvalidInput);
            if (Rows->size() > TerrainMaterialPalette::MaximumBindings)
                return std::unexpected(EditStatus::LimitExceeded);

            std::vector<TerrainMaterialBinding> Bindings;
            Bindings.reserve(Rows->size());
            for (const auto &Row : *Rows) {
                if (!Row.is_object() || (Row.size() != 2 && Row.size() != 3) || !Row.contains("Id") ||
                    !Row.contains("Asset") || !Row["Asset"].is_string())
                    return std::unexpected(EditStatus::InvalidInput);
                const auto Id = JsonCodec::DecodeUnsigned32(Row["Id"]);
                const auto Asset = AssetId::Parse(Row["Asset"].get_ref<const std::string &>());
                if (!Id || !*Id || !Asset) return std::unexpected(EditStatus::InvalidInput);
                if (Row.size() == 3 && (!Row.contains("TextureScale") || !Row["TextureScale"].is_number()))
                    return std::unexpected(EditStatus::InvalidInput);
                const auto Scale = Row.contains("TextureScale") ? Row["TextureScale"].get<float>() : 0.f;
                Bindings.push_back({*Id, *Asset, Scale});
            }
            return TerrainMaterialPalette::Resolve(Assets, Bindings);
        } catch (const std::bad_alloc &) {
            return std::unexpected(EditStatus::LimitExceeded);
        }
    }
}
