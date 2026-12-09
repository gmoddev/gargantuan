// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, you can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "render/sdl/SDLDirectionalCascadePlan.hpp"

#include <SDL3/SDL_gpu.h>

#include <cstdint>

namespace gargantuan {
	struct SDLFrameContext;
	struct SDLRendererMetrics;
	class SDLSpotShadowAtlas;
	// Each spotlight owns one complete depth layer. This avoids partial-layer
	// clears, fragmentation, and stale neighbors when only one light updates.
	inline constexpr std::uint32_t MaximumShadowedSpotlights = 8;
	inline constexpr std::uint32_t SpotlightShadowResolution = 1024;

	class SDLShadowResources final {
	  public:
		void PrepareFrame(SDL_GPUDevice *Gpu, SDLFrameContext &Frame, SDLSpotShadowAtlas &Atlas);
		void OnFrameSubmitted() { FallbackNeedsInitialization = false; LegacyFallbackNeedsInitialization = false; }
		[[nodiscard]] bool EnsureDirectional(SDL_GPUDevice *Gpu, std::uint32_t Resolution) {
			if (Directional && DirectionalResolution == Resolution) return true;
			if (Resolution < 256 || Resolution > 4096) { ++Denials; return false; }
			constexpr auto Usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
			if (!SDL_GPUTextureSupportsFormat(Gpu, SDL_GPU_TEXTUREFORMAT_D32_FLOAT,
				SDL_GPU_TEXTURETYPE_2D_ARRAY, Usage)) { ++Denials; return false; }
			const SDL_GPUTextureCreateInfo Info{
				.type = SDL_GPU_TEXTURETYPE_2D_ARRAY,
				.format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT,
				.usage = Usage,
				.width = Resolution,
				.height = Resolution,
				.layer_count_or_depth = MaximumDirectionalCascades,
				.num_levels = 1,
			};
			auto *Replacement = Create(Gpu, Info);
			if (!Replacement) return false;
			Release(Gpu, Directional);
			Directional = Replacement;
			DirectionalResolution = Resolution;
			return true;
		}

		[[nodiscard]] bool EnsureLocal(SDL_GPUDevice *Gpu) {
			if (Local) return true;
			constexpr auto Usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
			if (!SDL_GPUTextureSupportsFormat(Gpu, SDL_GPU_TEXTUREFORMAT_D32_FLOAT,
				SDL_GPU_TEXTURETYPE_2D_ARRAY, Usage)) { ++Denials; return false; }
			const SDL_GPUTextureCreateInfo Info{
				.type = SDL_GPU_TEXTURETYPE_2D_ARRAY,
				.format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT,
				.usage = Usage,
				.width = SpotlightShadowResolution,
				.height = SpotlightShadowResolution,
				.layer_count_or_depth = MaximumShadowedSpotlights,
				.num_levels = 1,
			};
			Local = Create(Gpu, Info);
			return Local != nullptr;
		}

		void Destroy(SDL_GPUDevice *Gpu) {
			Release(Gpu, Legacy);
			Release(Gpu, Directional);
			Release(Gpu, Local);
			Release(Gpu, Fallback);
			Release(Gpu, LegacyFallback);
			FallbackNeedsInitialization = true;
			LegacyFallbackNeedsInitialization = true;
			DirectionalResolution = 0;
			LegacyFailed = false;
			InjectedLegacyAllocationFailures = 0;
		}

		[[nodiscard]] SDL_GPUTexture *GetDirectional() const { return Directional; }
		[[nodiscard]] SDL_GPUTexture *GetLocal() const { return Local; }
		[[nodiscard]] std::uint64_t LogicalLegacyBytes() const { return Legacy ? 2048ull * 2048 * 4 : 0; }
		[[nodiscard]] std::uint64_t LogicalDirectionalBytes() const {
			return Directional ? std::uint64_t(DirectionalResolution) * DirectionalResolution * MaximumDirectionalCascades * 4 : 0;
		}
		[[nodiscard]] std::uint64_t LogicalLocalBytes() const {
			return Local ? std::uint64_t(SpotlightShadowResolution) * SpotlightShadowResolution * MaximumShadowedSpotlights * 4 : 0;
		}
		void UpdateMetrics(SDLRendererMetrics &Metrics) const;
		void InjectLegacyAllocationFailureForTesting() { ++InjectedLegacyAllocationFailures; }

	  private:
		[[nodiscard]] SDL_GPUTexture *Create(SDL_GPUDevice *Gpu, const SDL_GPUTextureCreateInfo &Info);
		void Release(SDL_GPUDevice *Gpu, SDL_GPUTexture *&Texture);
		[[nodiscard]] bool EnsureLegacy(SDL_GPUDevice *Gpu);
		SDL_GPUTexture *Legacy = nullptr;
		SDL_GPUTexture *Directional = nullptr;
		SDL_GPUTexture *Local = nullptr;
		SDL_GPUTexture *Fallback = nullptr;
		SDL_GPUTexture *LegacyFallback = nullptr;
		bool FallbackNeedsInitialization = true;
		bool LegacyFallbackNeedsInitialization = true;
		std::uint32_t DirectionalResolution = 0;
		std::uint32_t InjectedLegacyAllocationFailures = 0;
		bool LegacyFailed = false;
		std::uint64_t Allocations = 0, Releases = 0, Denials = 0;
	};
}
