// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/render/RenderPublication.hpp"
#include "terrain/EditCoordinator.hpp"

#include <map>
#include <unordered_map>
#include <unordered_set>
#include <cmath>

namespace gargantuan::terrain {
    struct TerrainBlendGeometry {
        std::shared_ptr<const std::vector<RenderVertex>> Vertices;
        std::shared_ptr<const std::vector<std::uint32_t>> Indices;
        std::shared_ptr<const RenderTerrainBlend> Blend;
        std::size_t Bytes{};
    };

    // The extractor already resolves the canonical halo sample at every vertex.
    // Tuple duplication changes neither positions nor normals nor source IDs.
    // On a shared edge, absent tuple components have zero weight, independently
    // of either triangle's third vertex and local chunk origin.
    inline std::expected<TerrainBlendGeometry, EditStatus> MakeTerrainBlendGeometry(const SurfaceMesh &Surface,
        std::shared_ptr<const RenderTerrainBlendPalette> Palette, std::size_t MaximumBytes) {
        if (!Palette || Palette->Layers.empty() || Palette->Layers.size() > RenderTerrainBlendPalette::MaximumLayers ||
            Surface.Indices.empty() || Surface.Indices.size() % 3 ||
            Surface.Indices.size() > MaximumBytes / sizeof(std::uint32_t)) return std::unexpected(EditStatus::InvalidInput);
        try {
            struct Tuple {
                std::array<std::uint8_t, 3> Layers{};
                std::uint8_t Count{};
                auto operator<=>(const Tuple &) const = default;
            };
            std::map<MaterialId, std::uint8_t> Slots;
            for (std::size_t Index = 0; Index < Palette->Layers.size(); ++Index)
                if (!Slots.emplace(Palette->Layers[Index].MaterialId, static_cast<std::uint8_t>(Index)).second)
                    return std::unexpected(EditStatus::InvalidInput);
            std::shared_ptr<std::vector<std::uint8_t>> MaterialField;
            std::size_t FieldBytes=0;
            if(Surface.SharedMaterialField && (!Surface.MaterialField.empty()||!Surface.SharedMaterialField->IsValid()))
                return std::unexpected(EditStatus::InvalidInput);
            if (GetSurfaceMaterialFieldSize(Surface)) {
                const auto &Extent=Surface.MaterialExtent;
                if (std::ranges::any_of(Extent,[](auto Size){return Size<4 || Size>35;}) ||
                    std::size_t(Extent[0])*Extent[1]*Extent[2]!=GetSurfaceMaterialFieldSize(Surface) ||
                    !std::isfinite(Surface.Spacing) || Surface.Spacing<=0) return std::unexpected(EditStatus::InvalidInput);
                FieldBytes=GetSurfaceMaterialFieldSize(Surface);
                if(FieldBytes>MaximumBytes) return std::unexpected(EditStatus::RenderBytesExceeded);
                MaterialField=std::make_shared<std::vector<std::uint8_t>>();MaterialField->reserve(FieldBytes);
                for(std::size_t Index=0;Index<FieldBytes;++Index) {const auto Id=GetSurfaceMaterial(Surface,Index);
                    if(!Id) MaterialField->push_back(255);
                    else if(const auto Found=Slots.find(Id);Found!=Slots.end()) MaterialField->push_back(Found->second);
                    else return std::unexpected(EditStatus::Unavailable);
                }
            }
            std::map<Tuple, std::vector<std::uint32_t>> Groups;
            for (std::size_t Triangle = 0; Triangle < Surface.Indices.size(); Triangle += 3) {
                Tuple Key;
                for (unsigned Corner = 0; Corner < 3; ++Corner) {
                    const auto Vertex = Surface.Indices[Triangle + Corner];
                    if (Vertex >= Surface.Vertices.size()) return std::unexpected(EditStatus::InvalidInput);
                    const auto Found = Slots.find(Surface.Vertices[Vertex].Material);
                    if (Found == Slots.end()) return std::unexpected(EditStatus::Unavailable);
                    Key.Layers[Corner] = Found->second;
                }
                std::ranges::sort(Key.Layers);
                Key.Count = static_cast<std::uint8_t>(std::unique(Key.Layers.begin(), Key.Layers.end()) - Key.Layers.begin());
                std::fill(Key.Layers.begin() + Key.Count, Key.Layers.end(), 0);
                // Field reconstruction addresses the whole exact palette and is
                // independent of triangle tuples. One range avoids resubmitting
                // identical field/palette uniforms for each old classification.
                if(MaterialField) {Key.Layers={};Key.Count=1;}
                auto &Group = Groups[Key];
                if (Groups.size() > RenderTerrainBlend::MaximumRanges) return std::unexpected(EditStatus::RenderBytesExceeded);
                Group.insert(Group.end(), Surface.Indices.begin() + Triangle, Surface.Indices.begin() + Triangle + 3);
            }
            auto Vertices = std::make_shared<std::vector<RenderVertex>>();
            auto Indices = std::make_shared<std::vector<std::uint32_t>>();
            auto Blend = std::make_shared<RenderTerrainBlend>();
            Blend->Palette = std::move(Palette);
            Blend->MaterialField=std::move(MaterialField);
            Blend->MaterialExtent={Surface.MaterialExtent[0],Surface.MaterialExtent[1],Surface.MaterialExtent[2]};
            Blend->MaterialSpacing=static_cast<float>(Surface.Spacing);
            Blend->Ranges.reserve(Groups.size());
            Indices->reserve(Surface.Indices.size());
            const auto FixedBytes = FieldBytes + sizeof(RenderTerrainBlend) + Blend->Ranges.capacity() * sizeof(RenderTerrainBlendRange) +
                Indices->capacity() * sizeof(std::uint32_t);
            if (FixedBytes > MaximumBytes) return std::unexpected(EditStatus::RenderBytesExceeded);
            const auto MaximumVertices = (MaximumBytes - FixedBytes) / sizeof(RenderVertex);
            // Reserve the exact duplicate count before constructing, so a vector
            // growth policy cannot exceed the advertised derived geometry ceiling.
            std::size_t VertexCount = 0;
            // Surface indices are already dense and validated above. One bounded
            // scratch table avoids allocating/hash-walking two node sets for
            // every material tuple. Tags preserve exact source-corner emission.
            std::vector<std::uint32_t> Seen(Surface.Vertices.size(),0);
            std::uint32_t Tag=0;
            for (const auto &[Key, Group] : Groups) {
                ++Tag;std::size_t Unique=0;
                for (const auto Source : Group) if(Seen[Source]!=Tag) {Seen[Source]=Tag;++Unique;}
                if (Unique > MaximumVertices - VertexCount) return std::unexpected(EditStatus::RenderBytesExceeded);
                VertexCount += Unique;
            }
            Vertices->reserve(VertexCount);
            std::fill(Seen.begin(),Seen.end(),0);Tag=0;
            std::vector<std::uint32_t> Remapped(Surface.Vertices.size(),0);
            for (const auto &[Key, Group] : Groups) {
                const auto First = static_cast<std::uint32_t>(Indices->size());
                ++Tag;
                for (const auto Source : Group) {
                    if (Seen[Source]!=Tag) {
                        Seen[Source]=Tag;Remapped[Source]=static_cast<std::uint32_t>(Vertices->size());
                        const auto &Vertex = Surface.Vertices[Source];
                        const auto Slot = Slots.at(Vertex.Material);
                        const auto Weight = Blend->MaterialField || Slot == Key.Layers[0] ? glm::vec2(1.f, 0.f) :
                            Slot == Key.Layers[1] && Key.Count > 1 ? glm::vec2(0.f, 1.f) : glm::vec2(0.f);
                        const auto Factor = Blend->Palette->Layers[Slot].Material.BaseColorFactor;
                        const auto Channel = [](float Value) { return static_cast<std::uint8_t>(std::lround(std::clamp(Value, 0.f, 1.f) * 255.f)); };
                        Vertices->push_back({.Position = {Vertex.Position.X, Vertex.Position.Y, Vertex.Position.Z},
                            .Normal = {Vertex.Normal.X, Vertex.Normal.Y, Vertex.Normal.Z}, .TextureCoordinate = Weight,
                            .Tint = {Channel(Factor.r), Channel(Factor.g), Channel(Factor.b), 255}});
                    }
                    Indices->push_back(Remapped[Source]);
                }
                Blend->Ranges.push_back({First, static_cast<std::uint32_t>(Group.size()), Key.Layers, Key.Count});
            }
            return TerrainBlendGeometry{Vertices, Indices, Blend, FixedBytes + Vertices->capacity() * sizeof(RenderVertex)};
        } catch (const std::bad_alloc &) { return std::unexpected(EditStatus::LimitExceeded); }
    }
}
