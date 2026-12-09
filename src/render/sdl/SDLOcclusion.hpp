#pragma once

#include "gargantuan/render/SDLRenderer.hpp"
#include "render/sdl/SDLPipelineBuilder.hpp"
#include "render/sdl/SDLRenderPass.hpp"
#include "render/sdl/SDLSceneDepth.hpp"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_inverse.hpp>

namespace gargantuan {
	// Per-view optional resources. SDL release retires in-flight uses; no fence wait
	// or CPU readback is needed when quality changes, targets resize, or disable.
	class SDLOcclusion final {
	  public:
		static constexpr std::uint32_t MaximumDimension = 8192;
		SDL_GPUTexture *Depth = nullptr;
		SDL_GPUTexture *DepthStencil = nullptr;
		SDL_GPUTexture *Visibility = nullptr;
		SDL_GPUSampler *Sampler = nullptr;
		std::uint32_t Width = 0, Height = 0;
		bool Active = false;

		bool Prepare(SDL_GPUDevice *Gpu, SDLFrameContext &Context) {
			Active = false;
			const auto &Settings = Context.Projection.GetFrame().Environment.Occlusion;
			const bool Requested = (Settings.Enabled && Settings.Strength > 0 && Context.EffectsQuality.AmbientOcclusion) ||
				(Settings.ContactShadowsEnabled && Settings.ContactShadowStrength > 0 && Context.EffectsQuality.ContactShadows &&
					Context.Projection.GetFrame().Environment.SunIntensity > 0);
			if (!Requested) { ReleaseTargets(Gpu, Context.Metrics); return false; }
			if (!Context.Width || !Context.Height || Context.Width > MaximumDimension || Context.Height > MaximumDimension || Failed) {
				ReleaseTargets(Gpu, Context.Metrics); return false;
			}
			const auto Budget = GetRenderOcclusionQuality(Settings, Context.EffectsQuality,
				Context.Projection.GetFrame().Environment.SunIntensity > 0);
			Samples = Budget.Samples;
			auto Divisor = Budget.ResolutionDivisor;
			// Cap optional logical target storage at 128 MiB (8,388,608 pixels).
			while (Divisor < 4 && std::uint64_t((Context.Width + Divisor - 1) / Divisor) *
				((Context.Height + Divisor - 1) / Divisor) > 8388608) ++Divisor;
			const auto NewWidth = (Context.Width + Divisor - 1) / Divisor;
			const auto NewHeight = (Context.Height + Divisor - 1) / Divisor;
			if (Depth && Width == NewWidth && Height == NewHeight) return true;
			ReleaseTargets(Gpu, Context.Metrics);
			constexpr auto Usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
			if (!SDL_GPUTextureSupportsFormat(Gpu, SDL_GPU_TEXTUREFORMAT_R32_FLOAT, SDL_GPU_TEXTURETYPE_2D, Usage) ||
				!SDL_GPUTextureSupportsFormat(Gpu, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, SDL_GPU_TEXTURETYPE_2D, Usage)) {
				Failed = true; return false;
			}
			try {
				if (!Pipeline) {
					Shader.VertexFilepath = GetSDLShaderPath("scene-resolve.vert");
					Shader.VertexUniformBufferCount = 0;
					Shader.FragmentFilepath = GetSDLShaderPath("screen-occlusion.frag");
					Shader.FragmentUniformBufferCount = 1;
					Shader.FragmentSamplerCount = 1;
					Shader.Init(Gpu, Context.Metrics);
					SDLPipelineBuilder Builder;
					Builder.SetVertexShader(Shader.VertexShader).SetFragmentShader(Shader.FragmentShader)
						.SetColorEnabled(true).SetColorFormat(SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT);
					auto Info = Builder.BuildInfo();
					Info.vertex_input_state = {};
					Info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
					Pipeline = SDL_CreateGPUGraphicsPipeline(Gpu, &Info);
					if (Pipeline && Context.Metrics) ++Context.Metrics->PipelineCreations;
				}
				if (!Sampler) {
					const SDL_GPUSamplerCreateInfo Info{
						.min_filter = SDL_GPU_FILTER_NEAREST, .mag_filter = SDL_GPU_FILTER_NEAREST,
						.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST,
						.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
						.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
						.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE};
					Sampler = SDL_CreateGPUSampler(Gpu, &Info);
				}
				const SDL_GPUTextureCreateInfo DepthInfo{.type = SDL_GPU_TEXTURETYPE_2D,
					.format = SDL_GPU_TEXTUREFORMAT_R32_FLOAT, .usage = Usage,
					.width = NewWidth, .height = NewHeight, .layer_count_or_depth = 1, .num_levels = 1};
				Depth = SDL_CreateGPUTexture(Gpu, &DepthInfo);
				if (Depth && Context.Metrics) ++Context.Metrics->OcclusionTargetAllocations;
				const auto StencilInfo = GetSDLSceneDepthTargetInfo(Gpu, NewWidth, NewHeight);
				DepthStencil = SDL_CreateGPUTexture(Gpu, &StencilInfo);
				if (DepthStencil && Context.Metrics) ++Context.Metrics->OcclusionTargetAllocations;
				auto VisibilityInfo = DepthInfo; VisibilityInfo.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
				Visibility = SDL_CreateGPUTexture(Gpu, &VisibilityInfo);
				if (Visibility && Context.Metrics) ++Context.Metrics->OcclusionTargetAllocations;
				if (!Pipeline || !Sampler || !Depth || !DepthStencil || !Visibility) throw std::runtime_error(SDL_GetError());
				Width = NewWidth; Height = NewHeight;
				if (Context.Metrics) Context.Metrics->OcclusionTargetBytes = std::uint64_t(Width) * Height * 16;
				return true;
			} catch (const std::exception &) {
				ReleaseTargets(Gpu, Context.Metrics); Failed = true; return false;
			}
		}

		bool Evaluate(SDLFrameContext &Context) {
			const auto &Frame = Context.Projection.GetFrame();
			const auto &Settings = Frame.Environment.Occlusion;
			struct alignas(16) Uniforms {
				glm::mat4 InverseProjection, Projection;
				glm::vec4 RadiusStrengthBiasSamples, Contact, SunDirection;
			};
			Uniforms Data{glm::inverse(Context.CameraProjection), Context.CameraProjection,
				{Settings.Radius, Settings.Enabled && Context.EffectsQuality.AmbientOcclusion ? Settings.Strength : 0.0f,
					Settings.Bias, static_cast<float>(Samples)},
				{Settings.ContactShadowDistance, Settings.ContactShadowsEnabled && Context.EffectsQuality.ContactShadows ?
					Settings.ContactShadowStrength : 0.0f, 0, 0},
				glm::vec4(glm::mat3(Frame.Camera.ViewMatrix) * Frame.Environment.SunDirection, Frame.Environment.SunIntensity)};
			const SDL_GPUColorTargetInfo Target{.texture = Visibility,
				.load_op = SDL_GPU_LOADOP_DONT_CARE, .store_op = SDL_GPU_STOREOP_STORE};
			auto *Pass = SDL_BeginGPURenderPass(Context.Commands, &Target, 1, nullptr);
			if (!Pass) return false;
			SDL_BindGPUGraphicsPipeline(Pass, Pipeline);
			const SDL_GPUTextureSamplerBinding Binding{Depth, Sampler};
			SDL_BindGPUFragmentSamplers(Pass, 0, &Binding, 1);
			SDL_PushGPUFragmentUniformData(Context.Commands, 0, &Data, sizeof(Data));
			SDL_DrawGPUPrimitives(Pass, 3, 1, 0, 0);
			SDL_EndGPURenderPass(Pass);
			if (Context.Metrics) { ++Context.Metrics->OcclusionPasses; ++Context.Metrics->DrawCalls; ++Context.Metrics->PipelineSwitches; }
			Active = true; return true;
		}

		void ReleaseTargets(SDL_GPUDevice *Gpu, SDLRendererMetrics *Metrics) {
			for (auto **Target : {&Depth, &DepthStencil, &Visibility}) {
				if (*Target) { SDL_ReleaseGPUTexture(Gpu, *Target); if (Metrics) ++Metrics->OcclusionTargetReleases; }
				*Target = nullptr;
			}
			Width = Height = 0; Active = false;
			if (Metrics) Metrics->OcclusionTargetBytes = 0;
		}
		void Disable(SDL_GPUDevice *Gpu, SDLRendererMetrics *Metrics) { ReleaseTargets(Gpu, Metrics); Failed = true; }
		void Destroy(SDL_GPUDevice *Gpu) {
			ReleaseTargets(Gpu, nullptr);
			if (Pipeline) SDL_ReleaseGPUGraphicsPipeline(Gpu, Pipeline);
			if (Sampler) SDL_ReleaseGPUSampler(Gpu, Sampler);
			Pipeline = nullptr; Sampler = nullptr; Shader.Destroy(Gpu);
		}
	  private:
		SDLFileShader Shader;
		std::uint32_t Samples = 8;
		SDL_GPUGraphicsPipeline *Pipeline = nullptr;
		bool Failed = false;
	};
}
