// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/render/RenderPublication.hpp"
#include <cmath>

namespace gargantuan {
    template<class MaterialValidator>
    bool IsTerrainBlendValid(const RenderMeshCreate &Create, MaterialValidator &&ValidateMaterial) {
        if (!Create.TerrainBlend) return true;
        const auto &Blend = *Create.TerrainBlend;
        if (Create.Mesh.Domain != RenderMeshDomain::Terrain || Create.SkinInfluences || !Blend.Palette ||
            !Create.Vertices || !Create.AreIndicesInRange(Create.Vertices->size()) ||
            Blend.Palette->Layers.empty() || Blend.Palette->Layers.size() > RenderTerrainBlendPalette::MaximumLayers ||
            Blend.Ranges.empty() || Blend.Ranges.size() > RenderTerrainBlend::MaximumRanges) return false;
        std::uint32_t PreviousId = 0;
        if (Blend.MaterialField) {
            const auto E=Blend.MaterialExtent;
            if(E.x<4 || E.y<4 || E.z<4 || E.x>35 || E.y>35 || E.z>35 ||
                std::size_t(E.x)*E.y*E.z!=Blend.MaterialField->size() ||
                !std::isfinite(Blend.MaterialSpacing) || Blend.MaterialSpacing<.5f || Blend.MaterialSpacing>1048576.f) return false;
            for(const auto Slot:*Blend.MaterialField) if(Slot!=255 && Slot>=Blend.Palette->Layers.size()) return false;
        } else if(Blend.MaterialExtent!=glm::uvec3{}) return false;
        bool First = true;
        for (const auto &Layer : Blend.Palette->Layers) {
            const auto &Material = Layer.Material;
            if ((!First && Layer.MaterialId <= PreviousId) || !ValidateMaterial(Material) ||
                Material.OpacityMode != RenderOpacityMode::Opaque || Material.ShadingModel != RenderShadingModel::MetallicRoughness ||
                ((Material.BaseColorTexture || Material.NormalTexture || Material.MetallicRoughnessTexture ||
                    Material.EmissiveTexture || Material.OcclusionTexture) && Material.WorldTextureScale <= 0.f)) return false;
            PreviousId = Layer.MaterialId; First = false;
        }
        std::size_t Cursor = 0;
        for (const auto &Range : Blend.Ranges) {
            if (Range.FirstIndex != Cursor || !Range.IndexCount || Range.IndexCount % 3 ||
                Range.IndexCount > Create.GetIndexCount() - Cursor || !Range.LayerCount || Range.LayerCount > 3) return false;
            for (unsigned Index = 0; Index < Range.LayerCount; ++Index)
                if (Range.Layers[Index] >= Blend.Palette->Layers.size() ||
                    (Index && Range.Layers[Index] <= Range.Layers[Index - 1])) return false;
            for (std::size_t Index = Cursor; Index < Cursor + Range.IndexCount; ++Index) {
                const auto Weight = (*Create.Vertices)[Create.GetIndex(Index)].TextureCoordinate;
                if (!std::isfinite(Weight.x) || !std::isfinite(Weight.y) || Weight.x < 0.f || Weight.y < 0.f ||
                    Weight.x + Weight.y > 1.00001f || (Range.LayerCount == 1 && Weight != glm::vec2(1.f, 0.f)) ||
                    (Range.LayerCount == 2 && std::abs(Weight.x + Weight.y - 1.f) > 1e-5f)) return false;
            }
            Cursor += Range.IndexCount;
        }
        return Cursor == Create.GetIndexCount();
    }
}
