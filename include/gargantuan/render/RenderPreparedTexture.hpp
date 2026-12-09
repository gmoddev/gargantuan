// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace gargantuan {
	// Separate from canonical RenderTextureFormat. Existing artifact values0/1
	// continue to identify decoded base images, never compressed blocks.
	enum class RenderPreparedTextureStorage : std::uint8_t {
		Rgba8Unorm, Rgba8Srgb, Bc1RgbaUnorm, Bc1RgbaSrgb,
		Bc3RgbaUnorm, Bc3RgbaSrgb, Bc7RgbaUnorm, Bc7RgbaSrgb
	};
	enum class RenderPreparedTextureSemantic : std::uint8_t { LinearData, SrgbColor, NormalRgb };
	enum class RenderPreparedTextureAlpha : std::uint8_t { Unmodified, MaskCoverage };
	enum class RenderPreparedTextureCodec : std::uint8_t { None, Bc7enc, Rgbcx };
	inline constexpr std::size_t MaximumRenderPreparedTextureViews = 6;
	inline constexpr std::uint64_t MaximumRenderPreparedTextureBytes = 64ull * 1024 * 1024;
	inline constexpr std::uint32_t MaximumRenderPreparedTextureDimension = 4096;
	using RenderTextureDigest = std::array<std::uint8_t,32>;

	struct RenderPreparedTextureKey {
		RenderPreparedTextureSemantic Semantic = RenderPreparedTextureSemantic::LinearData;
		RenderPreparedTextureAlpha Alpha = RenderPreparedTextureAlpha::Unmodified;
		float AlphaCutoff = 0, FinalConstantAlpha = 1;
		// Repeat0, MirroredRepeat1, ClampToEdge2, matching material sampler values.
		std::uint8_t WrapU = 0, WrapV = 0;
		auto operator<=>(const RenderPreparedTextureKey &) const = default;
	};
	struct RenderPreparedTextureRecipe {
		RenderTextureDigest SourceSha256{}, CodecSha256{}, SettingsSha256{};
		RenderPreparedTextureCodec Codec = RenderPreparedTextureCodec::None;
		std::uint32_t PreparationVersion = 1, CodecVersion = 0, Quality = 0;
		auto operator<=>(const RenderPreparedTextureRecipe &) const = default;
	};
	struct RenderPreparedTextureMip {
		std::uint32_t Width = 0, Height = 0;
		std::uint64_t Offset = 0, Size = 0;
		auto operator<=>(const RenderPreparedTextureMip &) const = default;
	};
	struct RenderPreparedTextureView {
		RenderPreparedTextureKey Key;
		RenderPreparedTextureRecipe Recipe;
		RenderPreparedTextureStorage Storage = RenderPreparedTextureStorage::Rgba8Unorm;
		std::uint32_t Width = 0, Height = 0;
		std::vector<RenderPreparedTextureMip> Mips;
		std::shared_ptr<const std::vector<std::uint8_t>> Bytes;
	};
	using RenderPreparedTextureViews = std::vector<RenderPreparedTextureView>;

	[[nodiscard]] constexpr bool IsRenderPreparedTextureSrgb(RenderPreparedTextureStorage Format) {
		return Format==RenderPreparedTextureStorage::Rgba8Srgb || Format==RenderPreparedTextureStorage::Bc1RgbaSrgb ||
			Format==RenderPreparedTextureStorage::Bc3RgbaSrgb || Format==RenderPreparedTextureStorage::Bc7RgbaSrgb;
	}
	[[nodiscard]] constexpr std::optional<std::uint64_t> GetRenderPreparedTextureMipBytes(
		std::uint32_t Width, std::uint32_t Height, RenderPreparedTextureStorage Format) {
		if (!Width || !Height || Width>MaximumRenderPreparedTextureDimension || Height>MaximumRenderPreparedTextureDimension ||
			Format>RenderPreparedTextureStorage::Bc7RgbaSrgb) return {};
		if (Format<=RenderPreparedTextureStorage::Rgba8Srgb) return std::uint64_t(Width)*Height*4;
		return ((std::uint64_t(Width)+3)/4)*((std::uint64_t(Height)+3)/4)*
			(Format<=RenderPreparedTextureStorage::Bc1RgbaSrgb?8:16);
	}
	[[nodiscard]] inline bool IsValidRenderPreparedTextureKey(const RenderPreparedTextureKey &Key) {
		if (Key.Semantic>RenderPreparedTextureSemantic::NormalRgb || Key.Alpha>RenderPreparedTextureAlpha::MaskCoverage ||
			!std::isfinite(Key.AlphaCutoff) || !std::isfinite(Key.FinalConstantAlpha) || Key.WrapU>2 || Key.WrapV>2) return false;
		if (Key.Alpha==RenderPreparedTextureAlpha::Unmodified)
			return Key.AlphaCutoff==0 && Key.FinalConstantAlpha==1 && Key.WrapU==0 && Key.WrapV==0;
		return Key.Semantic!=RenderPreparedTextureSemantic::NormalRgb && Key.AlphaCutoff>0 && Key.AlphaCutoff<1 &&
			Key.FinalConstantAlpha>0 && Key.FinalConstantAlpha<=1;
	}
	// This validates the neutral immutable layout, not source-content authority
	// or lossy visual quality. AssetService binds source/recipe digests. MASK
	// consumption remains denied until decoded coverage qualification exists.
	[[nodiscard]] inline bool ValidateRenderPreparedTextureViews(const RenderPreparedTextureViews &Views,
		std::uint32_t Width, std::uint32_t Height, std::uint64_t *PayloadBytes = nullptr) {
		if (Views.empty() || Views.size()>MaximumRenderPreparedTextureViews) return false;
		std::uint64_t Total=0;
		for (std::size_t Index=0;Index<Views.size();++Index) {
			const auto &View=Views[Index];
			if (View.Width!=Width || View.Height!=Height || !View.Bytes || View.Mips.empty() || View.Mips.size()>13 ||
				!IsValidRenderPreparedTextureKey(View.Key) || View.Recipe.PreparationVersion!=1 ||
				View.Recipe.Codec>RenderPreparedTextureCodec::Rgbcx ||
				IsRenderPreparedTextureSrgb(View.Storage)!=(View.Key.Semantic==RenderPreparedTextureSemantic::SrgbColor)) return false;
			for (std::size_t Previous=0;Previous<Index;++Previous)
				if (Views[Previous].Key==View.Key && Views[Previous].Storage==View.Storage) return false;
			std::uint32_t MipWidth=Width,MipHeight=Height;
			std::uint64_t End=0;
			for (std::size_t Level=0;Level<View.Mips.size();++Level) {
				const auto &Mip=View.Mips[Level];
				const auto Size=GetRenderPreparedTextureMipBytes(MipWidth,MipHeight,View.Storage);
				if (!Size || Mip.Width!=MipWidth || Mip.Height!=MipHeight || Mip.Offset!=End || Mip.Size!=*Size ||
					Mip.Size>MaximumRenderPreparedTextureBytes-End) return false;
				End+=Mip.Size;
				if (MipWidth==1 && MipHeight==1) { if (Level+1!=View.Mips.size()) return false; }
				else if (Level+1==View.Mips.size()) return false;
				MipWidth=std::max(1u,MipWidth/2);MipHeight=std::max(1u,MipHeight/2);
			}
			if (End!=View.Bytes->size() || End>MaximumRenderPreparedTextureBytes-Total) return false;
			// BC7 selects one of eight modes using a low-bit unary prefix. No
			// selected mode is the reserved invalid encoding, not an authored block.
			if (View.Storage==RenderPreparedTextureStorage::Bc7RgbaUnorm || View.Storage==RenderPreparedTextureStorage::Bc7RgbaSrgb)
				for (std::size_t Offset=0;Offset<View.Bytes->size();Offset+=16) if ((*View.Bytes)[Offset]==0) return false;
			Total+=End;
		}
		if (PayloadBytes) *PayloadBytes=Total;
		return true;
	}
}
