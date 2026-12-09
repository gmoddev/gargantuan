// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/assets/AssetTypes.hpp"
#include "gargantuan/render/RenderPreparedTexture.hpp"
#include <expected>
#include <span>

namespace gargantuan {
    // Disposable derived content in the existing content-addressed artifact store.
    // Canonical ContentId and AssetId never change because this bundle is cooked.
    [[nodiscard]] std::expected<std::shared_ptr<const std::vector<std::uint8_t>>, AssetDiagnostic>
    EncodePreparedTextureArtifact(const RenderPreparedTextureViews &Views,
        const AssetContentId &Source, std::uint32_t Width, std::uint32_t Height);
    [[nodiscard]] std::expected<std::shared_ptr<const RenderPreparedTextureViews>, AssetDiagnostic>
    DecodePreparedTextureArtifact(std::span<const std::uint8_t> Encoded,
        const AssetContentId &Content, const AssetContentId &Source,
        std::uint32_t Width, std::uint32_t Height);
}
