#include "render/sdl/SDLShadowResources.hpp"
#include "render/sdl/SDLRenderPass.hpp"
#include "render/sdl/SDLSpotShadowAtlas.hpp"
#include "render/sdl/SDLDirectionalShadowCache.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include <SDL3/SDL_log.h>
#include <algorithm>
#include <stdexcept>

namespace gargantuan {
	SDL_GPUTexture *SDLShadowResources::Create(SDL_GPUDevice *Gpu, const SDL_GPUTextureCreateInfo &Info) {
		auto *Texture = SDL_CreateGPUTexture(Gpu, &Info);
		if (Texture) ++Allocations; else ++Denials;
		return Texture;
	}

	void SDLShadowResources::Release(SDL_GPUDevice *Gpu, SDL_GPUTexture *&Texture) {
		if (!Texture) return;
		SDL_ReleaseGPUTexture(Gpu, Texture);
		Texture = nullptr;
		++Releases;
	}

	void SDLShadowResources::UpdateMetrics(SDLRendererMetrics &Metrics) const {
		Metrics.LegacyShadowBytes = LogicalLegacyBytes();
		Metrics.CascadeShadowBytes = LogicalDirectionalBytes();
		Metrics.LocalShadowBytes = LogicalLocalBytes();
		Metrics.ShadowFallbackBytes = (Fallback ? 4u : 0u) + (LegacyFallback ? 4u : 0u);
		Metrics.ShadowTargetBytes = Metrics.LegacyShadowBytes + Metrics.CascadeShadowBytes +
			Metrics.LocalShadowBytes + Metrics.ShadowFallbackBytes;
		Metrics.ShadowTargetAllocations = Allocations;
		Metrics.ShadowTargetReleases = Releases;
		Metrics.ShadowTargetDenials = Denials;
	}

	bool SDLShadowResources::EnsureLegacy(SDL_GPUDevice *Gpu) {
		if (Legacy) return true;
		if (LegacyFailed) return false;
		LegacyFailed = true;
		constexpr auto Usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
		if (InjectedLegacyAllocationFailures) {
			--InjectedLegacyAllocationFailures;
			++Denials;
		} else if (!SDL_GPUTextureSupportsFormat(Gpu, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTURETYPE_2D, Usage)) {
			++Denials;
		} else {
			const SDL_GPUTextureCreateInfo Info{.type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT,
				.usage = Usage, .width = 2048, .height = 2048, .layer_count_or_depth = 1, .num_levels = 1};
			Legacy = Create(Gpu, Info);
			if (Legacy) { LegacyFailed = false; return true; }
		}
		SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "[Renderer:Shadow] Optional legacy target unavailable; retaining direct and local lighting.");
		return false;
	}

	void SDLShadowResources::PrepareFrame(SDL_GPUDevice *Gpu, SDLFrameContext &Frame, SDLSpotShadowAtlas &Atlas) {
		if (!Fallback) {
			const SDL_GPUTextureCreateInfo Info{
				.type = SDL_GPU_TEXTURETYPE_2D_ARRAY, .format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT,
				.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
				.width = 1, .height = 1, .layer_count_or_depth = 1, .num_levels = 1,
			};
			Fallback = Create(Gpu, Info);
			if (!Fallback) throw std::runtime_error("[Renderer:Shadow] Could not create the array fallback");
		}
		if (FallbackNeedsInitialization) {
			const SDL_GPUDepthStencilTargetInfo Target{
				.texture = Fallback, .clear_depth = 1, .load_op = SDL_GPU_LOADOP_CLEAR,
				.store_op = SDL_GPU_STOREOP_STORE, .stencil_load_op = SDL_GPU_LOADOP_DONT_CARE,
				.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE,
			};
			auto *Pass = SDL_BeginGPURenderPass(Frame.Commands, nullptr, 0, &Target);
			if (!Pass) throw std::runtime_error("[Renderer:Shadow] Could not clear the array fallback");
			SDL_EndGPURenderPass(Pass);
		}
		Frame.CascadeShadowTexture = Fallback;
		Frame.LocalShadowTexture = Fallback;
		Frame.CascadedShadows = Frame.Projection.GetFrame().Environment.DirectionalShadows.CascadeCount > 0;
		Frame.SpotShadowAtlas = nullptr;
		Frame.LegacyShadowAvailable = Frame.LegacyHasCasters = false;
		// Every shader variant retains valid initialized legacy/array descriptors,
		// including cold Off, cascades and optional legacy-allocation denial.
		if (!LegacyFallback) {
			const SDL_GPUTextureCreateInfo Info{.type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT,
				.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
				.width = 1, .height = 1, .layer_count_or_depth = 1, .num_levels = 1};
			LegacyFallback = Create(Gpu, Info); LegacyFallbackNeedsInitialization = true;
			if (!LegacyFallback) throw std::runtime_error("[Renderer:Shadow] Could not create the legacy fallback");
		}
		if (LegacyFallbackNeedsInitialization) {
			const SDL_GPUDepthStencilTargetInfo Target{.texture = LegacyFallback, .clear_depth = 1, .load_op = SDL_GPU_LOADOP_CLEAR,
				.store_op = SDL_GPU_STOREOP_STORE, .stencil_load_op = SDL_GPU_LOADOP_DONT_CARE, .stencil_store_op = SDL_GPU_STOREOP_DONT_CARE};
			auto *Pass = SDL_BeginGPURenderPass(Frame.Commands, nullptr, 0, &Target);
			if (!Pass) throw std::runtime_error("[Renderer:Shadow] Could not initialize the legacy fallback");
			SDL_EndGPURenderPass(Pass);
		}
		Frame.ShadowMapTexture = LegacyFallback;
		const bool WantsLegacy = Frame.PlayerShadowsEnabled && !Frame.CascadedShadows;
		if (!WantsLegacy) {
			LegacyFailed = false;
			if (Legacy) { Release(Gpu, Legacy); Frame.ShadowCache.Invalidate(); }
		}
		if (!Frame.PlayerShadowsEnabled) {
			Frame.CascadedShadows = Frame.CascadeHasCasters = Frame.LegacyHasCasters = false;
			Frame.CascadePlan = {};
			if (Directional) { Release(Gpu, Directional); DirectionalResolution = 0; }
			Release(Gpu, Local);
			Frame.ShadowCache.Invalidate(); Atlas.Invalidate();
			return;
		}
		const auto &State = Frame.Projection.GetFrame();
		const auto &Settings = State.Environment.DirectionalShadows;
		if (Settings.CascadeCount) {
			const auto Plan = MakeSDLDirectionalCascadePlan(State.Camera, State.Environment.SunDirection,
				static_cast<float>(Frame.Width) / Frame.Height, {
					.Count = Settings.CascadeCount, .Resolution = Settings.Resolution,
					.MaximumDistance = Settings.Distance, .SplitLambda = Settings.SplitLambda,
					.TransitionFraction = Settings.TransitionFraction,
				});
			if (Plan && EnsureDirectional(Gpu, Settings.Resolution)) {
				Frame.CascadePlan = *Plan;
				Frame.CascadeShadowTexture = Directional;
			}
		} else if (Directional) {
			Release(Gpu, Directional); DirectionalResolution = 0;
			Frame.ShadowCache.Invalidate();
		}
		if (WantsLegacy) {
			const bool HadLegacy = Legacy != nullptr;
			if (EnsureLegacy(Gpu)) {
				if (!HadLegacy) Frame.ShadowCache.Invalidate();
				Frame.ShadowMapTexture = Legacy;
				Frame.LegacyShadowAvailable = true;
			} else Frame.ShadowCache.Invalidate();
		}
		const auto &Lights = State.Environment.LocalLights;
		const bool WantsLocal = Lights && std::ranges::any_of(*Lights, [](const auto &Light) {
			return Light.Kind == RenderLocalLightKind::Spot && Light.ShadowEnabled && Light.Intensity > 0;
		});
		if (WantsLocal && EnsureLocal(Gpu)) {
			Frame.LocalShadowTexture = Local;
			Frame.SpotShadowAtlas = &Atlas;
		} else {
			Atlas.Invalidate();
			Release(Gpu, Local);
		}
	}
}
