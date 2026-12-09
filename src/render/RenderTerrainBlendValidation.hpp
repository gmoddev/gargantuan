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
        if(!IsTerrainMaterialFieldMode(Blend.MaterialMode))return false;
        if (Create.Mesh.Domain != RenderMeshDomain::Terrain || Create.SkinInfluences || !Blend.Palette ||
            !Create.Vertices || !Create.AreIndicesInRange(Create.Vertices->size()) ||
            Blend.Palette->Layers.empty() || Blend.Palette->Layers.size() > RenderTerrainBlendPalette::MaximumLayers ||
            Blend.Ranges.empty() || Blend.Ranges.size() > RenderTerrainBlend::MaximumRanges) return false;
        std::uint32_t PreviousId = 0;
        if (Blend.MaterialField) {
            const auto E=Blend.MaterialExtent;
            if(!std::isfinite(Blend.MaterialSpacing) || Blend.MaterialSpacing<.5f || Blend.MaterialSpacing>1048576.f)return false;
            if(Blend.MaterialMode==TerrainMaterialFieldMode::SurfaceLayersTransitionV1){
                if(!IsTerrainMaterialTransitionLayoutValid(Blend.TransitionLayout,Blend.TransitionViewCount,Blend.MaterialSpacing))return false;
                std::uint32_t Y=1;
                for(unsigned I=0;I<Blend.TransitionViewCount;++I){const auto&V=Blend.TransitionViews[I];
                    if(!IsTerrainMaterialViewValid(V,std::size_t(V.Extent[0])*V.Extent[1]*V.Extent[2])||Blend.TransitionAtlasY[I]!=Y||
                        !IsTerrainMaterialRegionWidthValid(Blend.TransitionLayout.Widths[I],V)||(I&&!TerrainMaterialViewBefore(Blend.TransitionViews[I-1],V)))return false;
                    Y+=V.Extent[1];}
                if(E!=glm::uvec3(35,Y,35)||Blend.MaterialField->size()!=std::size_t(E.x)*E.y*E.z||Blend.MaterialField->size()>MaximumTerrainMaterialAtlasSamples)return false;
                if(!IsTerrainMaterialTransitionGeometryValid(Blend.TransitionLayout,Blend.MaterialSpacing,Blend.TransitionViewCount,Create.GetIndexCount(),
                    [&](auto I)->const auto&{return Blend.TransitionViews[I];},[&](auto I){const auto&P=(*Create.Vertices)[Create.GetIndex(I)].Position;return std::array<double,3>{P.x,P.y,P.z};}))return false;
            }else if(Blend.TransitionViewCount||!IsTerrainMaterialFieldShape(Blend.MaterialMode,E.x,E.y,E.z,Blend.MaterialField->size()))return false;
            for(const auto Slot:*Blend.MaterialField) if(Slot!=255 && Slot>=Blend.Palette->Layers.size()) return false;
        } else if(Blend.MaterialMode!=TerrainMaterialFieldMode::VolumeV1||Blend.MaterialExtent!=glm::uvec3{}) return false;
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
