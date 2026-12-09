#pragma once

#include <SDL3/SDL_gpu.h>
#include <stdexcept>

namespace gargantuan {
	// Shared by runtime/editor target recreation and both opaque pipeline variants.
	// D16 loses separated surfaces in the supported editor camera range (KI-008).
	// D32 is already required by the independent shadow path; never silently
	// downgrade scene depth. Conventional Z, LESS and clear=1 remain unchanged.
	inline constexpr SDL_GPUTextureFormat SDLSceneDepthFormat = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;

	// The ordinary target remains attachment-only. TAA opts into sampling lazily;
	// unsupported/failed optional replacement keeps the original non-temporal path.
	inline bool PrepareSDLTemporalSceneDepth(SDL_GPUDevice *Device, SDL_GPUTexture *&Depth,
		Uint32 Width, Uint32 Height, bool &Sampleable, bool &Attempted) {
		if (Sampleable) return true;
		if (Attempted || !Depth) return false;
		Attempted = true;
		const auto Usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
		if (!SDL_GPUTextureSupportsFormat(Device, SDLSceneDepthFormat, SDL_GPU_TEXTURETYPE_2D, Usage)) return false;
		const SDL_GPUTextureCreateInfo Info{.type = SDL_GPU_TEXTURETYPE_2D, .format = SDLSceneDepthFormat,
			.usage = Usage, .width = Width, .height = Height, .layer_count_or_depth = 1, .num_levels = 1};
		auto *Replacement = SDL_CreateGPUTexture(Device, &Info);
		if (!Replacement) return false;
		SDL_ReleaseGPUTexture(Device, Depth);
		Depth = Replacement;
		Sampleable = true;
		return true;
	}

	inline SDL_GPUTextureCreateInfo GetSDLSceneDepthTargetInfo(SDL_GPUDevice *Device, Uint32 Width, Uint32 Height) {
		if (!SDL_GPUTextureSupportsFormat(Device, SDLSceneDepthFormat, SDL_GPU_TEXTURETYPE_2D,
			SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET))
			throw std::runtime_error("[Render:Depth] D32_FLOAT scene depth attachment is unsupported");
		return {.type = SDL_GPU_TEXTURETYPE_2D, .format = SDLSceneDepthFormat,
			.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, .width = Width, .height = Height,
			.layer_count_or_depth = 1, .num_levels = 1};
	}
}
