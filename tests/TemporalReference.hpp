#pragma once

#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/render/RenderPublication.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>

namespace gargantuan {

// Qualification-only off-axis geometry reference. Each public raw capture stays
// within the production 256x256 cap; only the test stitches a bounded color image.
// Root crosschecks this image against a separately rendered full-size RGB view.
// It is not a general tiled-rendering feature: FOV-derived sky rays or other
// screen-space effects require their own equivalence qualification.
inline EditorViewportRadianceFrame CaptureTemporalReference(
    EditorViewportRenderer &TileView,
    const RenderPublication &CanonicalFull,
    unsigned Size,
    unsigned Scale,
    std::uint64_t &Sequence
) {
    if (!Size || Size > 256 || !Scale || Scale > 4 || Size > 1024 / Scale)
        throw std::invalid_argument("[Renderer:TemporalReference] Invalid bounded reference extent");
    if (!CanonicalFull.FullResync || CanonicalFull.BaseId != 0)
        throw std::invalid_argument("[Renderer:TemporalReference] A complete canonical full scene is required");
    const auto Tiles = static_cast<std::uint64_t>(Scale) * Scale;
    if (Sequence > std::numeric_limits<std::uint64_t>::max() - Tiles)
        throw std::overflow_error("[Renderer:TemporalReference] Publication sequence exhausted");
    if (TileView.GetEffectiveAntialiasing() != "Off")
        throw std::invalid_argument("[Renderer:TemporalReference] Reference view must use antialiasing Off");

    const auto High = Size * Scale;
    const auto Components = static_cast<std::size_t>(High) * High * 4;
    if (Components > (16u * 1024u * 1024u) / sizeof(float))
        throw std::invalid_argument("[Renderer:TemporalReference] Stitched color exceeds 16 MiB");
    EditorViewportRadianceFrame Result;
    Result.Width = Result.Height = High;
    Result.RgbaPixels.resize(Components);
    // Depth has no stitched-image contract and is deliberately not retained.
    TileView.Resize(Size, Size);
    for (unsigned Y = 0; Y < Scale; ++Y) for (unsigned X = 0; X < Scale; ++X) {
        auto Tile = std::make_shared<RenderPublication>(CanonicalFull);
        Tile->Id = ++Sequence;
        Tile->BaseId = 0;
        Tile->FullResync = true;
        Tile->Frame.ViewportWidth = Tile->Frame.ViewportHeight = Size;
        glm::mat4 Crop{1.0f};
        const auto Factor = static_cast<float>(Scale);
        const auto CenterX = -1.0f + (2.0f * X + 1.0f) / Factor;
        const auto CenterY = 1.0f - (2.0f * Y + 1.0f) / Factor;
        Crop[0][0] = Crop[1][1] = Factor;
        Crop[3][0] = -Factor * CenterX;
        Crop[3][1] = -Factor * CenterY;
        auto &Camera = Tile->Frame.Camera;
        Camera.ProjectionMatrix = Crop * CanonicalFull.Frame.Camera.ProjectionMatrix;
        Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
        const auto Image = TileView.CaptureRadiance(std::move(Tile));
        const auto TileComponents = static_cast<std::size_t>(Size) * Size * 4;
        if (Image.Width != Size || Image.Height != Size || Image.RgbaPixels.size() != TileComponents)
            throw std::runtime_error("[Renderer:TemporalReference] Native tile capture extent differs");
        for (unsigned Row = 0; Row < Size; ++Row) {
            const auto Source = static_cast<std::size_t>(Row) * Size * 4;
            const auto Destination = (static_cast<std::size_t>(Y * Size + Row) * High + X * Size) * 4;
            std::copy_n(Image.RgbaPixels.data() + Source, static_cast<std::size_t>(Size) * 4,
                Result.RgbaPixels.data() + Destination);
        }
    }
    return Result;
}

}
