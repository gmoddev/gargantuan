#include "render/sdl/SDLAtmosphere.hpp"

#include "gargantuan/render/SDLRenderer.hpp"
#include "render/sdl/SDLRenderPass.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <stdexcept>
#include <utility>

namespace gargantuan {
	namespace {
		constexpr std::uint32_t Width = 128;
		constexpr std::uint32_t Height = 64;
		constexpr auto Format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
		constexpr auto Usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
	}

	float SDLAtmosphere::GetCameraAltitude(float HeightValue) {
		// Five metre bins avoid rebuilding for subpixel camera bob. These bins
		// affect sky density only, never the camera/world geometry or height fog.
		return std::floor(std::clamp(HeightValue, 0.0f, 100000.0f) / 5.0f) * 5.0f;
	}

	void SDLAtmosphere::ReleaseTarget(SDLRendererMetrics *Metrics) {
		if (Lookup) {
			SDL_ReleaseGPUTexture(Gpu, std::exchange(Lookup, nullptr));
			if (Metrics) ++Metrics->TextureReleases;
		}
		ActiveKey.reset(); PendingKey.reset();
		if (Metrics) Metrics->AtmosphereLutBytes = 0;
	}

	void SDLAtmosphere::Destroy() {
		ReleaseTarget(nullptr);
		if (Sampler) SDL_ReleaseGPUSampler(Gpu, std::exchange(Sampler, nullptr));
		if (Pipeline) SDL_ReleaseGPUGraphicsPipeline(Gpu, std::exchange(Pipeline, nullptr));
		Shader.Destroy(Gpu);
	}

	bool SDLAtmosphere::EnsureResources(SDLRendererMetrics *Metrics) {
		if (Unavailable) return false;
		if (Lookup) return true;
		if (!SDL_GPUTextureSupportsFormat(Gpu, Format, SDL_GPU_TEXTURETYPE_2D, Usage)) {
			Unavailable = true;
			if (Metrics) ++Metrics->AtmosphereFailures;
			return false;
		}
		try {
			if (!Pipeline) {
				Shader.VertexFilepath = GetSDLShaderPath("ibl_fullscreen.vert");
				Shader.VertexUniformBufferCount = 0;
				Shader.FragmentFilepath = GetSDLShaderPath("atmosphere-lut.frag");
				Shader.FragmentUniformBufferCount = 1;
				Shader.Init(Gpu, Metrics);
				const SDL_GPUColorTargetDescription Color{.format = Format};
				const SDL_GPUGraphicsPipelineCreateInfo Info{
					.vertex_shader = Shader.VertexShader, .fragment_shader = Shader.FragmentShader,
					.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
					.rasterizer_state = {.cull_mode = SDL_GPU_CULLMODE_NONE},
					.multisample_state = {.sample_count = SDL_GPU_SAMPLECOUNT_1},
					.target_info = {.color_target_descriptions = &Color, .num_color_targets = 1},
				};
				Pipeline = SDL_CreateGPUGraphicsPipeline(Gpu, &Info);
				if (!Pipeline) throw std::runtime_error(SDL_GetError());
				if (Metrics) ++Metrics->PipelineCreations;
			}
			if (!Sampler) {
				const SDL_GPUSamplerCreateInfo Info{
					.min_filter = SDL_GPU_FILTER_LINEAR, .mag_filter = SDL_GPU_FILTER_LINEAR,
					.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST,
					.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_REPEAT,
					.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
					.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
				};
				Sampler = SDL_CreateGPUSampler(Gpu, &Info);
				if (!Sampler) throw std::runtime_error(SDL_GetError());
			}
			const SDL_GPUTextureCreateInfo Info{
				.type = SDL_GPU_TEXTURETYPE_2D, .format = Format, .usage = Usage,
				.width = Width, .height = Height, .layer_count_or_depth = 1, .num_levels = 1,
			};
			Lookup = SDL_CreateGPUTexture(Gpu, &Info);
			if (!Lookup) throw std::runtime_error(SDL_GetError());
			if (Metrics) { ++Metrics->TextureCreations; Metrics->AtmosphereLutBytes = Width * Height * 8; }
			return true;
		} catch (const std::exception &Error) {
			Destroy(); Unavailable = true;
			if (Metrics) ++Metrics->AtmosphereFailures;
			SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "[Renderer:Atmosphere] %s; using authored background.", Error.what());
			return false;
		}
	}

	SDL_GPUTextureSamplerBinding SDLAtmosphere::Prepare(SDLFrameContext &Frame) {
		const auto Start = std::chrono::steady_clock::now();
		const auto &Environment = Frame.Projection.GetFrame().Environment;
		const auto &Settings = Environment.Atmosphere;
		if (Frame.Metrics) Frame.Metrics->LastAtmospherePreparationNanoseconds = 0;
		if (!Settings.Enabled || !Frame.EffectsQuality.Atmosphere || Environment.Sky) {
			ReleaseTarget(Frame.Metrics);
			return {};
		}
		if (!EnsureResources(Frame.Metrics)) return {};
		const Key Current{
			glm::vec4(Settings.Density, Settings.Rayleigh, Settings.Mie, Settings.Anisotropy),
			glm::vec4(Environment.SunDirection, GetCameraAltitude(Frame.Projection.GetFrame().Camera.Position.y)),
			glm::vec4(Environment.SunColor * (Environment.SunIntensity / std::max(Environment.SunDirection.y, 0.01f)),
				static_cast<float>(std::clamp(Frame.EffectsQuality.AtmosphereSamples, 8u, 32u))),
		};
		if (ActiveKey != Current) {
			const SDL_GPUColorTargetInfo Target{
				.texture = Lookup, .load_op = SDL_GPU_LOADOP_DONT_CARE, .store_op = SDL_GPU_STOREOP_STORE,
			};
			auto *Pass = SDL_BeginGPURenderPass(Frame.Commands, &Target, 1, nullptr);
			if (!Pass) {
				if (Frame.Metrics) ++Frame.Metrics->AtmosphereFailures;
				return {};
			}
			SDL_BindGPUGraphicsPipeline(Pass, Pipeline);
			SDL_PushGPUFragmentUniformData(Frame.Commands, 0, &Current, sizeof(Current));
			SDL_DrawGPUPrimitives(Pass, 3, 1, 0, 0);
			SDL_EndGPURenderPass(Pass);
			PendingKey = Current;
			if (Frame.Metrics) {
				++Frame.Metrics->AtmosphereLutBuilds; ++Frame.Metrics->AtmosphereLutPasses;
				++Frame.Metrics->DrawCalls; ++Frame.Metrics->PipelineSwitches;
			}
		} else if (Frame.Metrics) ++Frame.Metrics->AtmosphereCacheHits;
		if (Frame.Metrics) Frame.Metrics->LastAtmospherePreparationNanoseconds =
			std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - Start).count();
		return {Lookup, Sampler};
	}

	void SDLAtmosphere::OnFrameSubmitted() {
		if (PendingKey) { ActiveKey = PendingKey; PendingKey.reset(); }
	}
	void SDLAtmosphere::OnFrameAborted() {
		// Runtime must submit partial recording to release an acquired swapchain
		// image. That recording may already overwrite this in-place lookup even
		// though no cache identity was committed. Both cancel and partial-submit
		// recovery must rebuild before trusting the target's contents again.
		PendingKey.reset();
		ActiveKey.reset();
	}
}
