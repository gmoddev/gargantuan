// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "TerrainMaterialProbe.hpp"
#include "terrain/TerrainBlendGeometry.hpp"
#include "render/sdl/SDLVisualUploadBudget.hpp"

namespace gargantuan {
    struct EditorViewportRendererTestAccess {
        static SDLRendererMetrics Metrics(const EditorViewportRenderer &View) { return View.GetMetricsForTesting(); }
    };
}

namespace gargantuan::terrain::test {
    inline void RunTerrainBlendProbe(const std::filesystem::path &Output) {
        using namespace materialprobe;
        Require(std::filesystem::is_directory(Output), "blend probe requires an existing output directory");
        Video Context;
        auto Palette = std::make_shared<RenderTerrainBlendPalette>();
        std::vector<RenderTextureCreate> Textures;
        const std::array Colors{std::array<std::uint8_t, 3>{83, 130, 49}, std::array<std::uint8_t, 3>{135, 83, 47},
            std::array<std::uint8_t, 3>{145, 149, 154}};
        for (unsigned Layer = 0; Layer < 3; ++Layer) {
            RenderMaterialState Material;
            Material.ShadingModel = RenderShadingModel::MetallicRoughness;
            Material.WorldTextureScale = .125f;
            Material.Metallic = Layer * .1f;
            Material.Roughness = .92f - Layer * .18f;
            Material.NormalScale = .6f + Layer * .3f;
            Material.EmissiveFactor = {.002f, .001f, .0005f};
            Material.OcclusionStrength = .6f;
            std::array<RenderTextureIdentity, 5> References;
            for (unsigned Channel = 0; Channel < 5; ++Channel) {
                auto Pixels = std::make_shared<std::vector<std::uint8_t>>(128 * 128 * 4);
                for (unsigned Y = 0; Y < 128; ++Y) for (unsigned X = 0; X < 128; ++X) {
                    const auto Index = (Y * 128 + X) * 4;
                    const bool Check = ((X / 8 + Y / 8) & 1) != 0;
                    auto Color = Channel == 0 ? Colors[Layer] :
                        Channel == 1 ? std::array<std::uint8_t, 3>{static_cast<std::uint8_t>(Check ? 140 : 116), 128, 254} :
                        Channel == 2 ? std::array<std::uint8_t, 3>{255, static_cast<std::uint8_t>(Check ? 210 : 160), 100} :
                        std::array<std::uint8_t, 3>{static_cast<std::uint8_t>(Check ? 255 : 200), 255, 255};
                    if (Channel == 0 && Check) for (auto &Value : Color) Value = static_cast<std::uint8_t>(Value * .78f);
                    for (unsigned Component = 0; Component < 3; ++Component) (*Pixels)[Index + Component] = Color[Component];
                    (*Pixels)[Index + 3] = 255;
                }
                References[Channel] = {700u + Layer * 5 + Channel, 1};
                Textures.push_back({References[Channel], 1, 128, 128, RenderTextureFormat::Rgba8Unorm, Pixels});
                Material.TextureSamplers[Channel].MinFilter = RenderTextureMinFilter::NearestMipmapNearest;
                Material.TextureSamplers[Channel].MagFilter = RenderTextureMagFilter::Nearest;
            }
            Material.BaseColorTexture = References[0]; Material.NormalTexture = References[1];
            Material.MetallicRoughnessTexture = References[2]; Material.EmissiveTexture = References[3];
            Material.OcclusionTexture = References[4];
            Palette->Layers.push_back({Layer + 1, Material});
        }
        const auto Write = [&](const std::string &Name, const EditorViewportFrame &Image) {
            std::ofstream File(Output / Name, std::ios::binary);
            File << "P6\n" << Image.Width << ' ' << Image.Height << "\n255\n";
            File.write(reinterpret_cast<const char *>(Image.RgbPixels.data()), Image.RgbPixels.size());
            Require(File.good(), "blend probe readback write");
        };
        for (const bool Cave : {false, true}) {
            EditorViewportRenderer View(Width, Height);
            auto Configuration = Frame(Cave);
            Configuration.BoundedVisualPreparation = true;
            auto First = Publish(Configuration, 1);
            First->TextureCreates = Textures;
            std::array<std::shared_ptr<const SurfaceMesh>, 2> Sources;
            const auto Make = [&](unsigned Index, std::uint32_t Generation, const SurfaceMesh &Surface) {
                const auto Geometry = MakeTerrainBlendGeometry(Surface, Palette, 8u * 1024 * 1024).value();
                const RenderMeshIdentity Mesh{500u + Index, Generation, RenderMeshDomain::Terrain};
                const glm::vec3 Origin(Index ? 0.f : -32.f, 0, 0);
                RenderItem Item{.Object = {900, 1}, .ModelMatrix = glm::translate(glm::mat4(1), Origin),
                    .InverseModelMatrix = glm::translate(glm::mat4(1), -Origin), .CastShadow = true};
                RenderBounds Bounds{glm::vec3(0), glm::vec3(32)};
                RenderMaterialState Material; Material.ShadingModel = RenderShadingModel::MetallicRoughness;
                return std::pair{RenderMeshCreate{Mesh, Generation, Generation, Geometry.Vertices, Geometry.Indices,
                    Bounds, {}, {}, 0, {}, Geometry.Blend}, RenderObjectCreate{Item, Mesh, Material, true}};
            };
            auto Draws = std::make_shared<RenderTerrainDraws>();
            for (unsigned Index = 0; Index < 2; ++Index) {
                Sources[Index] = MakeTerrain({Index ? 0 : -1, 0, 0}, Cave, true);
                auto [Mesh, Draw] = Make(Index, 1, *Sources[Index]);
                First->MeshCreates.push_back(std::move(Mesh)); Draws->push_back(std::move(Draw));
            }
            First->TerrainDraws = Draws;
            const auto Fallback = View.Capture(First);
            RenderPublicationId Id = 2;
            EditorViewportFrame Complete;
            const auto Name = Cave ? std::string("Cave") : std::string("Rolling");
            const auto Report = [&](unsigned Attempt, const SDLRendererMetrics &Metrics) {
                std::cout << "[Render:TerrainBlend] " << Name << " opportunity=" << Attempt
                    << " ready=" << Metrics.TerrainBlendPalettesReady << " typedDraws=" << Metrics.TerrainBlendDrawCalls
                    << " unsupported=" << Metrics.TerrainBlendUnsupportedPalettes << " fallbacks=" << Metrics.MaterialViewFallbacks
                    << " deferred=" << Metrics.DeferredMaterialViewUploads << " evictions=" << Metrics.MaterialViewEvictions
                    << " paletteBytes=" << Metrics.TerrainBlendPaletteBytes << " derivedBytes=" << Metrics.MaterialViewBytes
                    << " sourceBytes=" << Metrics.MaterialSourceBytes << " preparingBytes=" << Metrics.MaterialPreparationBytes
                    << " uploadBytes=" << Metrics.LastOptionalVisualUploadBytes << " resources=" << Metrics.LastOptionalVisualResources
                    << " mipPixels=" << Metrics.LastOptionalVisualMipPixels << '\n';
            };
            for (unsigned Attempt = 0; Attempt < 96; ++Attempt) {
                // Hosted Play can apply several queued immutable publications
                // before presenting once. Live palette demand must survive that
                // cadence; publication count is not a draw/lifetime boundary.
                for (unsigned Queued=0;Queued<3;++Queued) View.ApplyPublication(Publish(Configuration,Id++));
                Complete = View.Capture(Publish(Configuration, Id++));
                const auto Metrics = EditorViewportRendererTestAccess::Metrics(View);
                if (!Attempt || Attempt == 7 || Attempt == 15 || Attempt == 31 || Attempt == 63 || Attempt == 95 || Metrics.TerrainBlendDrawCalls)
                    Report(Attempt + 1, Metrics);
                Require(Metrics.LastOptionalVisualUploadBytes <= SDLVisualUploadBudget::MaximumBytes &&
                    Metrics.LastOptionalVisualResources <= SDLVisualUploadBudget::MaximumResources &&
                    Metrics.LastOptionalVisualMipPixels <= SDLVisualUploadBudget::MaximumMipPixels,
                    "all optional texture consumers share the same per-opportunity byte/resource/CPU ceilings");
                Require(Metrics.MaterialViewBytes <= 128ull * 1024 * 1024 && Metrics.MaterialSourceBytes <= 128ull * 1024 * 1024 &&
                    Metrics.MaterialPreparationBytes <= 16ull * 1024 * 1024, "blend preparation respects existing residency and candidate bounds");
                if (Metrics.TerrainBlendDrawCalls) break;
            }
            const auto Ready = EditorViewportRendererTestAccess::Metrics(View);
            Write(Name + "-Blend-Fallback.ppm", Fallback);
            Write(Name + "-Blend-Last.ppm", Complete);
            Require(Ready.TerrainBlendPalettesReady == 1 && Ready.TerrainBlendDrawCalls > 0 &&
                Ready.TerrainBlendUnsupportedPalettes == 0, "fixture must exercise completed GPU arrays and the typed shader, never count fallback as success");
            const auto Visible=View.GetVisualDiagnostics();
            Require(Visible.BoundedPreparation && Visible.TerrainBlendPalettesReady==1 &&
                Visible.TerrainBlendDrawCalls==Ready.TerrainBlendDrawCalls &&
                Visible.TerrainBlendPaletteBytes==Ready.TerrainBlendPaletteBytes && Visible.TerrainBlendUnsupportedPalettes==0,
                "public viewport diagnostics describe actual palette readiness and typed draws");
            Require(Complete.RgbPixels != Fallback.RgbPixels, "completed textured material blending visibly differs from supported tint fallback");
            Write(Name + "-Blend-Complete.ppm", Complete);

            auto Painted = *Sources[0];
            // Keep contour-vertex classifications and geometry fixed: the GPU
            // must respond to the immutable influence field, not legacy tuples.
            for(auto &Id:Painted.MaterialField) if(Id) Id=Id==3?1:Id+1;
            auto [Mesh, Draw] = Make(0, 2, Painted);
            auto Update = Publish(Configuration, Id++);
            Update->MeshRemoves.push_back({{500, 1, RenderMeshDomain::Terrain}});
            Update->MeshCreates.push_back(std::move(Mesh));
            auto PaintedDraws = std::make_shared<RenderTerrainDraws>(*Draws); PaintedDraws->front() = std::move(Draw);
            Update->TerrainDraws = PaintedDraws;
            const auto Repaint = View.Capture(Update);
            Require(Repaint.RgbPixels != Complete.RgbPixels, "native halo repaint must visibly change fields with fixed vertex labels and geometry");
            Write(Name + "-Blend-Repaint.ppm", Repaint);

            // A texture revision cancels stale candidate work. The previous complete
            // immutable palette remains visible until all replacement channels submit.
            auto Changed = std::make_shared<std::vector<std::uint8_t>>(*Textures[0].Pixels);
            for (std::size_t Pixel = 0; Pixel < Changed->size(); Pixel += 4) { (*Changed)[Pixel] = 220; (*Changed)[Pixel + 1] = 40; }
            auto Revision = Publish(Configuration, Id++);
            Revision->TextureUpdates.push_back({Textures[0].Texture, 2, 0, 0, 128, 128, Changed});
            const auto Pending = View.Capture(Revision);
            Require(Pending.RgbPixels == Repaint.RgbPixels, "incomplete replacement must not expose mixed texture revisions");
            auto Newest = std::make_shared<std::vector<std::uint8_t>>(*Changed);
            for (std::size_t Pixel = 0; Pixel < Newest->size(); Pixel += 4) { (*Newest)[Pixel] = 40; (*Newest)[Pixel + 2] = 230; }
            auto Supersede = Publish(Configuration, Id++);
            Supersede->TextureUpdates.push_back({Textures[0].Texture, 3, 0, 0, 128, 128, Newest});
            auto Revised = View.Capture(Supersede);
            for (unsigned Attempt = 0; Attempt < 96 && Revised.RgbPixels == Repaint.RgbPixels; ++Attempt)
                Revised = View.Capture(Publish(Configuration, Id++));
            Require(Revised.RgbPixels != Repaint.RgbPixels, "latest texture revision must replace the old complete palette after bounded work");
            Write(Name + "-Blend-Revision.ppm", Revised);
            std::cout << "[Render:TerrainBlend] " << Name << " native arrays, PBR maps, negative boundary, repaint and stale revision passed; bytes="
                << EditorViewportRendererTestAccess::Metrics(View).TerrainBlendPaletteBytes << '\n';
        }
    }
}
