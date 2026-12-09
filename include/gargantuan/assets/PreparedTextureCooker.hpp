// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/render/RenderPreparedTexture.hpp"
#include <expected>
#include <functional>
#include <span>
#include <string>

namespace gargantuan {
	struct PreparedTextureCookOptions {
		bool CompressBc7 = true;
		bool IncludeUncompressedFallback = false;
		std::uint32_t Quality = 1;
		std::function<bool()> Cancelled;
	};
	[[nodiscard]] RenderPreparedTextureRecipe GetPreparedTextureRecipe(const RenderTextureDigest &SourceSha256,
		const RenderPreparedTextureKey &Key,const PreparedTextureCookOptions &Options,bool Compressed);
	// Bounded offline work over caller-owned immutable decoded pixels. This does
	// not open paths, publish resources, own jobs, or confer source authority.
	[[nodiscard]] std::expected<std::shared_ptr<const RenderPreparedTextureViews>,std::string> CookPreparedTextureViews(
		std::uint32_t Width,std::uint32_t Height,std::span<const std::uint8_t> BaseRgba,
		const RenderTextureDigest &SourceSha256,std::span<const RenderPreparedTextureKey> Keys,
		const PreparedTextureCookOptions &Options = {});
}
