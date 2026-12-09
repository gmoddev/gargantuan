// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "render/sdl/SDLTextureCache.hpp"
#include "gargantuan/Log.hpp"
#include "gargantuan/render/SDLRenderer.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cstring>
#include <unordered_set>
#include <utility>

namespace gargantuan {
    namespace {
        constexpr std::uint64_t MaximumPaletteBytes = 32ull * 1024 * 1024;
        constexpr std::uint64_t MaximumCpuPreparationBytes = 16ull * 1024 * 1024;
        std::array<std::optional<RenderTextureIdentity>, 5> References(const RenderMaterialState &Material) {
            return {Material.BaseColorTexture, Material.NormalTexture, Material.MetallicRoughnessTexture,
                Material.EmissiveTexture, Material.OcclusionTexture};
        }
    }

    std::optional<SDLTerrainBlendBinding> SDLTextureCache::FindTerrainBlendPalette(
        const std::shared_ptr<const RenderTerrainBlendPalette> &Palette) {
        if (!Palette || Palette->Layers.empty() || Palette->Layers.size() > RenderTerrainBlendPalette::MaximumLayers)
            return std::nullopt;
        auto Found = std::ranges::find(TerrainPalettes, Palette, &TerrainPaletteView::Palette);
        if (Found == TerrainPalettes.end()) {
            if (TerrainPalettes.size() == 4) {
                Found = std::ranges::min_element(TerrainPalettes, {}, &TerrainPaletteView::LastDemandEpoch);
                if (MaterialEpoch <= 1 || Found->LastDemandEpoch >= MaterialEpoch - 1) return std::nullopt;
                DestroyTerrainPalette(*Found);
                *Found = {};
            } else {
                try { TerrainPalettes.emplace_back(); } catch (const std::bad_alloc &) { return std::nullopt; }
                Found = std::prev(TerrainPalettes.end());
            }
            Found->Palette = Palette;
        }
        Found->LastDemandEpoch = MaterialEpoch;
        if (Found->Ready.Textures[0]) return Found->Ready;
        return std::nullopt;
    }

    void SDLTextureCache::CancelTerrainPalette(TerrainPaletteView &View) {
        if (!View.Preparing) return;
        auto &Work = *View.Preparing;
        for (auto *Texture : Work.Textures) if (Texture) {
            SDL_ReleaseGPUTexture(Gpu, Texture);
            if (Metrics) ++Metrics->TextureReleases;
        }
        MaterialViewBytes -= Work.TextureBytes;
        MaterialPreparationBytes -= Work.CpuBytes;
        TerrainPaletteSourceBytes -= Work.SourceBytes;
        View.Preparing.reset();
    }

    void SDLTextureCache::DestroyTerrainPalette(TerrainPaletteView &View) {
		if (std::ranges::any_of(View.Ready.Textures, [](auto *Texture) { return Texture != nullptr; })) BumpMaterialViewGeneration();
        CancelTerrainPalette(View);
        for (auto *Texture : View.Ready.Textures) if (Texture) {
            SDL_ReleaseGPUTexture(Gpu, Texture);
            if (Metrics) ++Metrics->TextureReleases;
        }
        MaterialViewBytes -= View.ReadyBytes;
        View.Ready = {};
        View.ReadyBytes = 0;
    }

    bool SDLTextureCache::EvictStaleTerrainPalette() {
        if (MaterialEpoch <= 1) return false;
        TerrainPaletteView *Oldest = nullptr;
        for (auto &View : TerrainPalettes) {
            const bool OwnsResources = View.ReadyBytes || (View.Preparing &&
                (View.Preparing->TextureBytes || View.Preparing->CpuBytes || View.Preparing->SourceBytes));
            if (!OwnsResources || View.LastDemandEpoch >= MaterialEpoch - 1) continue;
            if (!Oldest || View.LastDemandEpoch < Oldest->LastDemandEpoch) Oldest = &View;
        }
        if (!Oldest) return false;
        DestroyTerrainPalette(*Oldest);
        ++MaterialViewEvictions;
        return true;
    }

    void SDLTextureCache::FinishTerrainPalettes(bool Failed) {
        for (auto &View : TerrainPalettes) {
            if (!View.Preparing) continue;
            if (Failed) { CancelTerrainPalette(View); ++MaterialViewFallbacks; continue; }
            if (View.Preparing->Channel != 5) continue;
            auto Ready = std::move(View.Preparing);
            DestroyTerrainPalette(View);
            View.Ready.Textures = Ready->Textures;
			BumpMaterialViewGeneration();
            View.Ready.Samplers = Ready->Samplers;
            View.ReadyBytes = Ready->TextureBytes;
            for (unsigned Channel = 0; Channel < 5; ++Channel) {
                auto &Revisions = View.ReadyRevisions[Channel];
                Revisions.clear();
                for (const auto &Source : Ready->Sources[Channel]) Revisions.push_back(Source.Revision);
            }
            MaterialPreparationBytes -= Ready->CpuBytes;
            TerrainPaletteSourceBytes -= Ready->SourceBytes;
        }
    }

    void SDLTextureCache::PrepareTerrainPalettes(SDL_GPUCopyPass *CopyPass, SDLVisualUploadBudget &Budget) {
        for (auto &View : TerrainPalettes) {
            if (MaterialEpoch > 2 && View.LastDemandEpoch < MaterialEpoch - 2) {
                CancelTerrainPalette(View);
                continue;
            }
            if (View.Unsupported) continue;
            const auto Unsupported = [&] {
                CancelTerrainPalette(View);
                View.Unsupported = true;
                ++MaterialViewFallbacks;
                LOG_WARN(App, "[Render:TerrainBlend] Palette unsupported: incompatible extent, format, sampler, source or bounded capacity; preserving supported fallback");
            };
            bool Current = View.Ready.Textures[0] != nullptr;
            bool Stale = false;
            for (unsigned Channel = 0; Channel < 5; ++Channel) {
                for (std::size_t Layer = 0; Layer < View.Palette->Layers.size(); ++Layer) {
                    const auto Reference = References(View.Palette->Layers[Layer].Material)[Channel];
                    const auto Found = Reference ? Textures.find(*Reference) : Textures.end();
                    const auto Revision = Found == Textures.end() ? 0 : Found->second.Revision;
                    Current &= View.ReadyRevisions[Channel].size() > Layer && View.ReadyRevisions[Channel][Layer] == Revision;
                    if (View.Preparing) Stale |= View.Preparing->Sources[Channel][Layer].Revision != Revision;
                }
            }
            if (Stale) CancelTerrainPalette(View);
            if (Current && !View.Preparing) continue;
            if (!View.Preparing) {
                std::unique_ptr<TerrainPalettePreparation> Work;
                try {
                    Work = std::make_unique<TerrainPalettePreparation>();
                    std::unordered_set<const void *> UniqueSources;
                    for (unsigned Channel = 0; Channel < 5; ++Channel) {
                        View.ReadyRevisions[Channel].reserve(View.Palette->Layers.size());
                        std::uint32_t Width = 0, Height = 0;
                        bool SamplerSet = false;
                        for (const auto &Layer : View.Palette->Layers) {
                            const auto Reference = References(Layer.Material)[Channel];
                            TerrainLayerSource Input;
                            Input.Texture = Reference;
                            if (Reference) {
                                const auto Found = Textures.find(*Reference);
                                if (Found == Textures.end() || Found->second.Format != RenderTextureFormat::Rgba8Unorm) {
                                    Unsupported(); Work.reset(); break;
                                }
                                auto &Value = Found->second;
                                if (!GetMaterialMipLayout(Value.Width, Value.Height, 8u * 1024 * 1024) ||
                                    (Width && (Width != Value.Width || Height != Value.Height)) ||
                                    (SamplerSet && Work->Samplers[Channel] != Layer.Material.TextureSamplers[Channel])) {
                                    Unsupported(); Work.reset(); break;
                                }
                                Width = Value.Width; Height = Value.Height;
                                Work->Samplers[Channel] = Layer.Material.TextureSamplers[Channel]; SamplerSet = true;
                                if (!Value.GetSource() && !TryRetainSource(Value, Value.Revision)) { Work.reset(); break; }
                                // Freeze the existing copy-on-write patch without copying its pixels.
                                // A later update clones this immutable Source before its first patch.
                                if (Value.PatchedSource) Value.Source = std::shared_ptr<const std::vector<std::uint8_t>>(std::move(Value.PatchedSource));
                                Input.Pixels = Value.Source;
                                Input.Revision = Value.Revision;
                                if (UniqueSources.insert(Input.Pixels.get()).second) Work->SourceBytes += Input.Pixels->size();
                            }
                            Work->Sources[Channel].push_back(std::move(Input));
                        }
                        if (!Work) break;
                        const auto Layout = GetMaterialMipLayout(Width ? Width : 1, Height ? Height : 1, 8u * 1024 * 1024);
                        if (!Layout) { Unsupported(); Work.reset(); break; }
                        Work->Layouts[Channel] = *Layout;
                    }
                } catch (const std::bad_alloc &) { ++MaterialViewFallbacks; continue; }
                if (!Work) continue;
                std::uint64_t Bytes = 0;
                for (const auto &Layout : Work->Layouts) Bytes += static_cast<std::uint64_t>(Layout.Bytes) * View.Palette->Layers.size();
                if (Bytes > MaximumPaletteBytes) { Unsupported(); continue; }
                Entry Except;
                if (Work->SourceBytes > MaterialSourceBudget - TerrainPaletteSourceBytes ||
                    !EvictRetainedSources(Work->SourceBytes, Except)) continue;
                TerrainPaletteSourceBytes += Work->SourceBytes;
                View.Preparing = std::move(Work);
            }
            auto &Work = *View.Preparing;
            if (Work.Channel == 5) continue;
            const auto Channel = Work.Channel;
            const auto &Layout = Work.Layouts[Channel];
            const bool Srgb = Channel == 0 || Channel == 3;
            if (!Work.Textures[Channel]) {
                const auto Bytes = static_cast<std::uint64_t>(Layout.Bytes) * View.Palette->Layers.size();
                Entry Except;
                if (!Budget.Resources || Bytes > UINT32_MAX || !EvictMaterialViews(static_cast<std::uint32_t>(Bytes), Except)) continue;
                const auto Format = Srgb ? SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
                if (!SDL_GPUTextureSupportsFormat(Gpu, Format, SDL_GPU_TEXTURETYPE_2D_ARRAY, SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
                    Unsupported(); continue;
                }
                if (!Budget.Claim(0, 1)) continue;
                const SDL_GPUTextureCreateInfo Info{.type = SDL_GPU_TEXTURETYPE_2D_ARRAY, .format = Format,
                    .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER, .width = Layout.Levels[0].Width, .height = Layout.Levels[0].Height,
                    .layer_count_or_depth = static_cast<std::uint32_t>(View.Palette->Layers.size()), .num_levels = Layout.Count};
                Work.Textures[Channel] = SDL_CreateGPUTexture(Gpu, &Info);
                if (!Work.Textures[Channel]) { CancelTerrainPalette(View); ++MaterialViewFallbacks; continue; }
                MaterialViewBytes += Bytes; Work.TextureBytes += Bytes;
                if (Metrics) ++Metrics->TextureCreations;
            }
            if (!Work.Pixels) {
                if (MaterialPreparationBytes > MaximumCpuPreparationBytes - Layout.Bytes) continue;
                try { Work.Pixels.reset(new std::uint8_t[Layout.Bytes]); }
                catch (const std::bad_alloc &) { ++MaterialViewFallbacks; continue; }
                MaterialPreparationBytes += Layout.Bytes; Work.CpuBytes = Layout.Bytes;
            }
            const auto Total = Layout.Bytes / 4;
            if (Work.PreparedPixels < Total && Budget.MipPixels) {
                const auto Count = std::min(Budget.MipPixels, Total - Work.PreparedPixels);
                (void)Budget.Claim(0, 0, Count);
                const auto &Input = Work.Sources[Channel][Work.Layer];
                const auto BasePixels = Layout.Levels[0].Width * Layout.Levels[0].Height;
                if (!Input.Pixels && Work.PreparedPixels < BasePixels) {
                    const auto End = std::min(BasePixels, Work.PreparedPixels + Count);
                    const std::array<std::uint8_t, 4> Constant = Channel == 1 ? std::array<std::uint8_t, 4>{128, 128, 255, 255} :
                        std::array<std::uint8_t, 4>{255, 255, 255, 255};
                    for (auto Pixel = Work.PreparedPixels; Pixel < End; ++Pixel)
                        std::ranges::copy(Constant, Work.Pixels.get() + Pixel * 4);
                }
                const std::span<const std::uint8_t> Source = Input.Pixels ? std::span(*Input.Pixels) :
                    std::span<const std::uint8_t>(Work.Pixels.get(), BasePixels * 4);
                if (!BuildMaterialMipPixels({Work.Pixels.get(), Layout.Bytes}, Source, Layout, Srgb, Work.PreparedPixels, Count)) {
                    Unsupported(); continue;
                }
                Work.PreparedPixels += Count;
            }
            if (Work.PreparedPixels < Total) continue;
            if (!Work.UploadLevel && !Work.UploadPixel && Layout.Bytes <= Budget.Bytes && Budget.Resources &&
                Budget.Claim(Layout.Bytes, 1)) {
                auto *Transfer = GetMaterialTransfer(Layout.Bytes, false);
                if (!Transfer) continue;
                auto *Mapped = SDL_MapGPUTransferBuffer(Gpu, Transfer, false);
                if (!Mapped) continue;
                std::memcpy(Mapped, Work.Pixels.get(), Layout.Bytes);
                SDL_UnmapGPUTransferBuffer(Gpu, Transfer);
                for (std::uint32_t Level = 0; Level < Layout.Count; ++Level) {
                    const auto &Mip = Layout.Levels[Level];
                    const SDL_GPUTextureTransferInfo Source{.transfer_buffer = Transfer, .offset = Mip.Offset,
                        .pixels_per_row = Mip.Width, .rows_per_layer = Mip.Height};
                    const SDL_GPUTextureRegion Destination{.texture = Work.Textures[Channel], .mip_level = Level,
                        .layer = Work.Layer, .w = Mip.Width, .h = Mip.Height, .d = 1};
                    SDL_UploadToGPUTexture(CopyPass, &Source, &Destination, false);
                }
                if (Metrics) { Metrics->UploadOperations += Layout.Count; Metrics->UploadedBytes += Layout.Bytes; }
                Work.UploadLevel = Layout.Count;
            }
            while (Work.UploadLevel < Layout.Count && Budget.Resources && Budget.Bytes >= 4) {
                const auto &Mip = Layout.Levels[Work.UploadLevel];
                const auto X = Work.UploadPixel % Mip.Width, Y = Work.UploadPixel / Mip.Width;
                const auto Available = static_cast<std::uint32_t>(Budget.Bytes / 4);
                const auto Width = std::min(Mip.Width - X, Available);
                const auto Height = !X && Width == Mip.Width ? std::min(Mip.Height - Y, Available / Width) : 1u;
                const auto Bytes = Width * Height * 4;
                if (!Budget.Claim(Bytes, 1)) break;
                auto *Transfer = GetMaterialTransfer(Bytes, false);
                if (!Transfer) break;
                auto *Mapped = SDL_MapGPUTransferBuffer(Gpu, Transfer, false);
                if (!Mapped) break;
                std::memcpy(Mapped, Work.Pixels.get() + Mip.Offset + Work.UploadPixel * 4, Bytes);
                SDL_UnmapGPUTransferBuffer(Gpu, Transfer);
                const SDL_GPUTextureTransferInfo Source{.transfer_buffer = Transfer, .pixels_per_row = Width, .rows_per_layer = Height};
                const SDL_GPUTextureRegion Destination{.texture = Work.Textures[Channel], .mip_level = Work.UploadLevel,
                    .layer = Work.Layer, .x = X, .y = Y, .w = Width, .h = Height, .d = 1};
                SDL_UploadToGPUTexture(CopyPass, &Source, &Destination, false);
                if (Metrics) { ++Metrics->UploadOperations; Metrics->UploadedBytes += Bytes; }
                Work.UploadPixel += Width * Height;
                if (Work.UploadPixel == Mip.Width * Mip.Height) { ++Work.UploadLevel; Work.UploadPixel = 0; }
            }
            if (Work.UploadLevel == Layout.Count) {
                Work.Pixels.reset(); MaterialPreparationBytes -= Work.CpuBytes; Work.CpuBytes = 0;
                Work.PreparedPixels = 0; Work.UploadLevel = 0; Work.UploadPixel = 0;
                if (++Work.Layer == View.Palette->Layers.size()) { Work.Layer = 0; ++Work.Channel; }
            }
        }
    }
}
