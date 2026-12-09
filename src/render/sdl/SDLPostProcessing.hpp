#pragma once

#include "gargantuan/render/SDLRenderer.hpp"
#include "render/sdl/SDLPipelineBuilder.hpp"
#include "render/sdl/SDLRenderPass.hpp"
#include "render/sdl/SDLSceneColor.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <stdexcept>

namespace gargantuan {
	// One owner per resolve pass/view. No graph, global history, CPU readback or full-resolution effects target.
	class SDLPostProcessing final {
		struct Target {
			SDL_GPUTexture *Texture = nullptr;
			std::uint32_t Width = 0, Height = 0;
		};
		struct alignas(16) Uniforms {
			glm::vec4 Parameters, Controls, Dimensions;
		};

	  public:
		struct Output {
			SDL_GPUTexture *Bloom = nullptr;
			SDL_GPUTexture *Exposure = nullptr;
		};
		void Destroy(SDL_GPUDevice *Gpu) {
			ReleaseBloom(Gpu);
			ReleaseExposure(Gpu);
			if (Pipeline) SDL_ReleaseGPUGraphicsPipeline(Gpu, Pipeline);
			Pipeline = nullptr;
			Shader.Destroy(Gpu);
			if (Sampler) SDL_ReleaseGPUSampler(Gpu, Sampler);
			Sampler = nullptr;
		}
		void Resize(SDL_GPUDevice *Gpu) {
			ReleaseBloom(Gpu);
			ReleaseExposure(Gpu);
			FailedBloomWidth = FailedExposureWidth = 0;
		}
		void OnFrameSubmitted() {
			if (!PendingExposure) return;
			HistoryIndex = 1 - HistoryIndex;
			HaveHistory = true;
			PendingExposure = false;
			LastTick = SDL_GetTicksNS();
		}
		void OnFrameAborted() {
			PendingExposure = false;
		}
		Output Draw(SDL_GPUDevice *Gpu, SDLFrameContext &Context) {
			Metrics = Context.Metrics;
			const auto &Settings = Context.Projection.GetFrame().Environment.PostProcessing;
			const bool BloomEnabled = Context.EffectsQuality.Bloom && Settings.BloomEnabled &&
									  Settings.BloomIntensity > 0;
			const bool ExposureEnabled = Context.EffectsQuality.AutoExposure && Settings.AutoExposureEnabled;
			if (!BloomEnabled) {
				ReleaseBloom(Gpu);
				FailedBloomWidth = 0;
			}
			if (!ExposureEnabled) {
				ReleaseExposure(Gpu);
				FailedExposureWidth = 0;
			}
			Output Result;
			PendingExposure = false;
			if ((!BloomEnabled && !ExposureEnabled) || !PreparePipeline(Gpu)) return Result;
			// At exact zero spread every upsample discards its wider input. Only
			// the original thresholded Down[0] contributes to the final resolve.
			const auto BloomLevels = Settings.BloomSpread == 0 ? 1u : Context.EffectsQuality.BloomLevels;
			if (BloomEnabled && PrepareBloom(Gpu, Context.Width, Context.Height, BloomLevels)) {
				auto *Source = Context.HdrSceneTexture;
				for (std::uint32_t Level = 0; Level < BloomCount; ++Level) {
					Record(
						Context,
						Down[Level],
						Source,
						Source,
						{glm::vec4(Level == 0 ? 0.0f : 1.0f, Settings.BloomThreshold, 0, 0), {}, {}}
					);
					Source = Down[Level].Texture;
					if (Metrics) ++Metrics->BloomPasses;
				}
				for (std::uint32_t Level = BloomCount - 1; Level > 0; --Level) {
					Record(
						Context,
						Up[Level - 1],
						Down[Level - 1].Texture,
						Source,
						{glm::vec4(2, 0, Settings.BloomSpread, 0), {}, {}}
					);
					Source = Up[Level - 1].Texture;
					if (Metrics) ++Metrics->BloomPasses;
				}
				Result.Bloom = Source;
			}
			if (ExposureEnabled && PrepareExposure(Gpu, Context.Width, Context.Height)) {
				auto *Source = Context.HdrSceneTexture;
				for (std::uint32_t Level = 0; Level < LuminanceCount; ++Level) {
					Record(
						Context,
						Luminance[Level],
						Source,
						Source,
						{glm::vec4(Level == 0 ? 3.0f : 4.0f, 0, 0, 0), {}, {}}
					);
					Source = Luminance[Level].Texture;
					if (Metrics) ++Metrics->ExposurePasses;
				}
				const auto Elapsed =
					HaveHistory ? std::clamp(static_cast<float>((SDL_GetTicksNS() - LastTick) * 1e-9), 0.0f, 0.25f)
								: 0.0f;
				Record(
					Context,
					History[1 - HistoryIndex],
					Source,
					HaveHistory ? History[HistoryIndex].Texture : Source,
					{glm::vec4(5, 0, 0, Elapsed),
					 glm::vec4(
						 Settings.ExposureKey,
						 Settings.ExposureMinimum,
						 Settings.ExposureMaximum,
						 Settings.ExposureAdaptation
					 ),
					 glm::vec4(0, 0, HaveHistory ? 1.0f : 0.0f, 0)}
				);
				Result.Exposure = History[1 - HistoryIndex].Texture;
				PendingExposure = true;
				if (Metrics) ++Metrics->ExposurePasses;
			}
			UpdateBytes();
			return Result;
		}

	  private:
		bool PreparePipeline(SDL_GPUDevice *Gpu) {
			if (Pipeline) return true;
			if (Unavailable) return false;
			Unavailable = true;
			if (!SupportsSDLHdrScene(Gpu)) return false;
			try {
				Shader.VertexFilepath = GetSDLShaderPath("scene-resolve.vert");
				Shader.VertexUniformBufferCount = 0;
				Shader.FragmentFilepath = GetSDLShaderPath("post-process.frag");
				Shader.FragmentSamplerCount = 2;
				Shader.FragmentUniformBufferCount = 1;
				Shader.Init(Gpu, Metrics);
				SDLPipelineBuilder Builder;
				Builder.SetVertexShader(Shader.VertexShader)
					.SetFragmentShader(Shader.FragmentShader)
					.SetColorEnabled(true)
					.SetColorFormat(SDLHdrSceneFormat);
				auto Info = Builder.BuildInfo();
				Info.vertex_input_state = {};
				Info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
				Pipeline = SDL_CreateGPUGraphicsPipeline(Gpu, &Info);
				const SDL_GPUSamplerCreateInfo SamplerInfo{
					.min_filter = SDL_GPU_FILTER_LINEAR,
					.mag_filter = SDL_GPU_FILTER_LINEAR,
					.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST,
					.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
					.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
					.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
				};
				Sampler = SDL_CreateGPUSampler(Gpu, &SamplerInfo);
				if (Pipeline && Metrics) ++Metrics->PipelineCreations;
			} catch (const std::exception &Error) {
				SDL_LogWarn(
					SDL_LOG_CATEGORY_RENDER, "[Renderer:PostProcessing] Optional effects unavailable: %s", Error.what()
				);
			}
			if (!Pipeline || !Sampler) {
				Destroy(Gpu);
				return false;
			}
			return true;
		}
		bool Allocate(SDL_GPUDevice *Gpu, Target &Value, std::uint32_t Width, std::uint32_t Height) {
			Value = {CreateSDLHdrScene(Gpu, Width, Height), Width, Height};
			if (Value.Texture && Metrics) {
				++Metrics->TextureCreations;
				++Metrics->PostProcessAllocations;
			}
			return Value.Texture != nullptr;
		}
		void Release(SDL_GPUDevice *Gpu, Target &Value) {
			if (Value.Texture) {
				SDL_ReleaseGPUTexture(Gpu, Value.Texture);
				if (Metrics) ++Metrics->TextureReleases;
			}
			Value = {};
		}
		void ReleaseBloom(SDL_GPUDevice *Gpu) {
			for (auto &Value : Down)
				Release(Gpu, Value);
			for (auto &Value : Up)
				Release(Gpu, Value);
			BloomCount = BloomWidth = BloomHeight = 0;
			UpdateBytes();
		}
		void ReleaseExposure(SDL_GPUDevice *Gpu) {
			for (auto &Value : Luminance)
				Release(Gpu, Value);
			for (auto &Value : History)
				Release(Gpu, Value);
			LuminanceCount = ExposureWidth = ExposureHeight = HistoryIndex = 0;
			HaveHistory = PendingExposure = false;
			UpdateBytes();
		}
		bool PrepareBloom(SDL_GPUDevice *Gpu, std::uint32_t Width, std::uint32_t Height, std::uint32_t Levels) {
			Levels = std::clamp(Levels, 1u, 6u);
			if (BloomWidth == Width && BloomHeight == Height && BloomCount == Levels) return true;
			if (FailedBloomWidth == Width && FailedBloomHeight == Height && FailedBloomLevels == Levels) return false;
			ReleaseBloom(Gpu);
			FailedBloomWidth = Width;
			FailedBloomHeight = Height;
			FailedBloomLevels = Levels;
			auto W = Width, H = Height;
			std::uint64_t Bytes = 0;
			for (std::uint32_t Level = 0; Level < Levels; ++Level) {
				W = std::max(1u, (W + 1) / 2);
				H = std::max(1u, (H + 1) / 2);
				Bytes += static_cast<std::uint64_t>(W) * H * 8 * (Level + 1 < Levels ? 2 : 1);
			}
			if (Bytes > 64 * 1024 * 1024) return false;
			W = Width;
			H = Height;
			for (std::uint32_t Level = 0; Level < Levels; ++Level) {
				W = std::max(1u, (W + 1) / 2);
				H = std::max(1u, (H + 1) / 2);
				if (!Allocate(Gpu, Down[Level], W, H) || (Level + 1 < Levels && !Allocate(Gpu, Up[Level], W, H))) {
					ReleaseBloom(Gpu);
					return false;
				}
			}
			BloomWidth = Width;
			BloomHeight = Height;
			BloomCount = Levels;
			FailedBloomWidth = 0;
			return true;
		}
		bool PrepareExposure(SDL_GPUDevice *Gpu, std::uint32_t Width, std::uint32_t Height) {
			if (ExposureWidth == Width && ExposureHeight == Height) return true;
			if (FailedExposureWidth == Width && FailedExposureHeight == Height) return false;
			ReleaseExposure(Gpu);
			FailedExposureWidth = Width;
			FailedExposureHeight = Height;
			auto W = std::max(1u, (Width + 3) / 4), H = std::max(1u, (Height + 3) / 4);
			if (static_cast<std::uint64_t>(W) * H * 8 > 16 * 1024 * 1024) return false;
			do {
				if (LuminanceCount == Luminance.size() || !Allocate(Gpu, Luminance[LuminanceCount], W, H)) {
					ReleaseExposure(Gpu);
					return false;
				}
				++LuminanceCount;
				if (W == 1 && H == 1) break;
				W = std::max(1u, (W + 1) / 2);
				H = std::max(1u, (H + 1) / 2);
			} while (true);
			if (!Allocate(Gpu, History[0], 1, 1) || !Allocate(Gpu, History[1], 1, 1)) {
				ReleaseExposure(Gpu);
				return false;
			}
			ExposureWidth = Width;
			ExposureHeight = Height;
			FailedExposureWidth = 0;
			return true;
		}
		void Record(
			SDLFrameContext &Context,
			const Target &Output,
			SDL_GPUTexture *Source,
			SDL_GPUTexture *Secondary,
			Uniforms Data
		) {
			Data.Dimensions.x = static_cast<float>(Output.Width);
			Data.Dimensions.y = static_cast<float>(Output.Height);
			const SDL_GPUColorTargetInfo TargetInfo{
				.texture = Output.Texture, .load_op = SDL_GPU_LOADOP_DONT_CARE, .store_op = SDL_GPU_STOREOP_STORE
			};
			auto *Pass = SDL_BeginGPURenderPass(Context.Commands, &TargetInfo, 1, nullptr);
			if (!Pass) throw std::runtime_error("[Renderer:PostProcessing] Could not begin optional effect pass");
			const std::array<SDL_GPUTextureSamplerBinding, 2> Bindings{{{Source, Sampler}, {Secondary, Sampler}}};
			SDL_BindGPUGraphicsPipeline(Pass, Pipeline);
			SDL_BindGPUFragmentSamplers(Pass, 0, Bindings.data(), Bindings.size());
			SDL_PushGPUFragmentUniformData(Context.Commands, 0, &Data, sizeof(Data));
			SDL_DrawGPUPrimitives(Pass, 3, 1, 0, 0);
			SDL_EndGPURenderPass(Pass);
			if (Metrics) {
				++Metrics->PostProcessPasses;
				++Metrics->DrawCalls;
				++Metrics->PipelineSwitches;
			}
		}
		void UpdateBytes() {
			if (!Metrics) return;
			std::uint64_t Bytes = 0;
			const auto Add = [&](const auto &Values) {
				for (const auto &Value : Values)
					if (Value.Texture) Bytes += static_cast<std::uint64_t>(Value.Width) * Value.Height * 8;
			};
			Add(Down);
			Add(Up);
			Add(Luminance);
			Add(History);
			Metrics->PostProcessBytes = Bytes;
		}
		SDLRendererMetrics *Metrics = nullptr;
		SDLFileShader Shader;
		SDL_GPUGraphicsPipeline *Pipeline = nullptr;
		SDL_GPUSampler *Sampler = nullptr;
		std::array<Target, 6> Down;
		std::array<Target, 5> Up;
		std::array<Target, 16> Luminance;
		std::array<Target, 2> History;
		std::uint32_t BloomCount = 0, BloomWidth = 0, BloomHeight = 0, LuminanceCount = 0, ExposureWidth = 0,
					  ExposureHeight = 0, HistoryIndex = 0;
		std::uint32_t FailedBloomWidth = 0, FailedBloomHeight = 0, FailedBloomLevels = 0, FailedExposureWidth = 0,
					  FailedExposureHeight = 0;
		std::uint64_t LastTick = 0;
		bool Unavailable = false, HaveHistory = false, PendingExposure = false;
	};
}
