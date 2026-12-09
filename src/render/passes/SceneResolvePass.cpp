#include "gargantuan/render/SDLRenderer.hpp"
#include "render/sdl/SDLPipelineBuilder.hpp"
#include "render/sdl/SDLPostProcessing.hpp"
#include "render/sdl/SDLRenderPass.hpp"
#include "render/sdl/SDLSceneColor.hpp"
#include "render/sdl/SDLTemporalAA.hpp"

#include <SDL3/SDL.h>
#include <array>
#include <format>
#include <stdexcept>

namespace gargantuan {
	namespace {
		class SceneResolvePass final : public SDLRenderPass {
		  public:
			SceneResolvePass(SDL_GPUDevice *Gpu, SDL_GPUTextureFormat OutputFormat, SDLRendererMetrics *Metrics)
				: TargetFormat(OutputFormat), EncodeSrgb(!SDLTargetEncodesSrgb(OutputFormat)) {
				try {
					Shader.VertexFilepath = GetSDLShaderPath("scene-resolve.vert");
					Shader.VertexUniformBufferCount = 0;
					Shader.FragmentFilepath = GetSDLShaderPath("scene-resolve-base.frag");
					Shader.FragmentSamplerCount = 1;
					Shader.FragmentUniformBufferCount = 1;
					Shader.Init(Gpu, Metrics);
					Pipeline = CreatePipeline(Gpu, Shader, Metrics);
					const SDL_GPUSamplerCreateInfo SamplerInfo{
						.min_filter = SDL_GPU_FILTER_NEAREST,
						.mag_filter = SDL_GPU_FILTER_NEAREST,
						.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST,
						.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
						.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
						.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
					};
					Sampler = SDL_CreateGPUSampler(Gpu, &SamplerInfo);
					if (!Pipeline || !Sampler)
						throw std::runtime_error(
							std::format("[Renderer:HDR] Could not create resolve resources: {}", SDL_GetError())
						);
				} catch (...) {
					Destroy(Gpu);
					throw;
				}
			}

			void Destroy(SDL_GPUDevice *Gpu) override {
				Temporal.Destroy(Gpu);
				PostProcessing.Destroy(Gpu);
				DestroyEffectsResolve(Gpu);
				if (Sampler) SDL_ReleaseGPUSampler(Gpu, Sampler);
				Sampler = nullptr;
				SDLRenderPass::Destroy(Gpu);
			}

			void Resize(SDL_GPUDevice *Gpu, std::uint32_t, std::uint32_t) override {
				Temporal.Resize(Gpu);
				PostProcessing.Resize(Gpu);
			}
			bool PrepareTemporal(SDL_GPUDevice *Gpu, SDLFrameContext &Context) override {
				return Temporal.Prepare(Gpu, Context);
			}
			void ResetTemporalHistory() override { Temporal.ResetHistory(true); }
			void OnFrameSubmitted() override {
				Temporal.OnFrameSubmitted();
				PostProcessing.OnFrameSubmitted();
			}
			void OnFrameAborted() override {
				Temporal.OnFrameAborted();
				PostProcessing.OnFrameAborted();
			}

			SDL_GPURenderPass *Draw(SDL_GPUDevice *Gpu, SDLFrameContext &Context) override {
				auto *SceneTexture = Context.HdrSceneTexture;
				auto *TemporalTexture = Context.TemporalReady ? Temporal.Draw(Gpu, Context) : nullptr;
				if (TemporalTexture) SceneTexture = TemporalTexture;
				const auto &Environment = Context.Projection.GetFrame().Environment;
				const auto &Settings = Environment.PostProcessing;
				const bool Grading = Settings.Saturation != 1.0f || Settings.Contrast != 1.0f ||
									 Settings.ColorBalance != glm::vec3(1.0f);
				const bool Requested = Grading ||
									   (Context.EffectsQuality.Bloom && Settings.BloomEnabled &&
										Settings.BloomIntensity > 0) ||
									   (Context.EffectsQuality.AutoExposure && Settings.AutoExposureEnabled);
				const bool EffectsAvailable = Requested && PrepareEffectsResolve(Gpu, Context.Metrics);
				SDLPostProcessing::Output Effects;
				if (Requested && !EffectsAvailable) {
					// A latched optional resolve failure must also suppress its upstream
					// bloom/metering work and retire any associated image history.
					PostProcessing.Resize(Gpu);
				} else if (TemporalTexture) {
					auto EffectsContext = Context;
					EffectsContext.HdrSceneTexture = SceneTexture;
					Effects = PostProcessing.Draw(Gpu, EffectsContext);
				} else
					Effects = PostProcessing.Draw(Gpu, Context);
				const bool UseEffects = EffectsAvailable && (Grading || Effects.Bloom || Effects.Exposure);
				const SDL_GPUColorTargetInfo Target{
					.texture = Context.SwapchainTexture,
					.load_op = SDL_GPU_LOADOP_DONT_CARE,
					.store_op = SDL_GPU_STOREOP_STORE,
				};
				auto *Pass = SDL_BeginGPURenderPass(Context.Commands, &Target, 1, nullptr);
				if (!Pass)
					throw std::runtime_error(
						std::format("[Renderer:HDR] Could not begin scene resolve: {}", SDL_GetError())
					);
				const glm::vec4 ExposureAndEncoding(
					Environment.ExposureMultiplier,
					EncodeSrgb ? 1.0f : 0.0f,
					Environment.ToneMapping == RenderToneMapping::Reinhard ? 1.0f : 0.0f,
					Context.PlayerAntialiasing && !TemporalTexture ? 1.0f : 0.0f
				);
				SDL_BindGPUGraphicsPipeline(Pass, UseEffects ? EffectsPipeline : Pipeline);
				if (UseEffects) {
					const std::array<glm::vec4, 3> Uniforms{
						{ExposureAndEncoding,
						 glm::vec4(
							 Effects.Bloom ? Settings.BloomIntensity : 0.0f,
							 Settings.Saturation,
							 Settings.Contrast,
							 Effects.Exposure ? 1.0f : 0.0f
						 ),
						 glm::vec4(Settings.ColorBalance, 0)}
					};
					const std::array<SDL_GPUTextureSamplerBinding, 3> Bindings{
						{{SceneTexture, EffectsSampler},
						 {Effects.Bloom ? Effects.Bloom : SceneTexture, EffectsSampler},
						 {Effects.Exposure ? Effects.Exposure : SceneTexture, EffectsSampler}}
					};
					SDL_BindGPUFragmentSamplers(Pass, 0, Bindings.data(), Bindings.size());
					SDL_PushGPUFragmentUniformData(Context.Commands, 0, &Uniforms, sizeof(Uniforms));
				} else {
					const SDL_GPUTextureSamplerBinding Binding{SceneTexture, Sampler};
					SDL_BindGPUFragmentSamplers(Pass, 0, &Binding, 1);
					SDL_PushGPUFragmentUniformData(
						Context.Commands, 0, &ExposureAndEncoding, sizeof(ExposureAndEncoding)
					);
				}
				SDL_DrawGPUPrimitives(Pass, 3, 1, 0, 0);
				if (Context.Metrics) {
					++Context.Metrics->SceneResolveDraws;
					if (Context.PlayerAntialiasing && !TemporalTexture) ++Context.Metrics->WorldAntialiasingDraws;
					++Context.Metrics->DrawCalls;
					++Context.Metrics->PipelineSwitches;
				}
				return Pass;
			}

		  private:
			SDL_GPUGraphicsPipeline *
			CreatePipeline(SDL_GPUDevice *Gpu, const SDLFileShader &Source, SDLRendererMetrics *Metrics) {
				SDLPipelineBuilder Builder;
				Builder.SetVertexShader(Source.VertexShader)
					.SetFragmentShader(Source.FragmentShader)
					.SetColorEnabled(true)
					.SetColorFormat(TargetFormat);
				auto Info = Builder.BuildInfo();
				Info.vertex_input_state = {};
				Info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
				auto *Result = SDL_CreateGPUGraphicsPipeline(Gpu, &Info);
				if (Result && Metrics) ++Metrics->PipelineCreations;
				return Result;
			}
			void DestroyEffectsResolve(SDL_GPUDevice *Gpu) {
				if (EffectsPipeline) SDL_ReleaseGPUGraphicsPipeline(Gpu, EffectsPipeline);
				if (EffectsSampler) SDL_ReleaseGPUSampler(Gpu, EffectsSampler);
				EffectsPipeline = nullptr;
				EffectsSampler = nullptr;
				EffectsShader.Destroy(Gpu);
			}
			bool PrepareEffectsResolve(SDL_GPUDevice *Gpu, SDLRendererMetrics *Metrics) {
				if (EffectsPipeline) return true;
				if (EffectsUnavailable) return false;
				try {
					EffectsShader.VertexFilepath = GetSDLShaderPath("scene-resolve.vert");
					EffectsShader.VertexUniformBufferCount = 0;
					EffectsShader.FragmentFilepath = GetSDLShaderPath("scene-resolve.frag");
					EffectsShader.FragmentSamplerCount = 3;
					EffectsShader.FragmentUniformBufferCount = 1;
					EffectsShader.Init(Gpu, Metrics);
					EffectsPipeline = CreatePipeline(Gpu, EffectsShader, Metrics);
					const SDL_GPUSamplerCreateInfo Info{
						.min_filter = SDL_GPU_FILTER_LINEAR,
						.mag_filter = SDL_GPU_FILTER_LINEAR,
						.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST,
						.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
						.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
						.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE
					};
					EffectsSampler = SDL_CreateGPUSampler(Gpu, &Info);
					if (!EffectsPipeline || !EffectsSampler) throw std::runtime_error(SDL_GetError());
					return true;
				} catch (const std::exception &Error) {
					EffectsUnavailable = true;
					DestroyEffectsResolve(Gpu);
					SDL_LogWarn(
						SDL_LOG_CATEGORY_GPU,
						"[Renderer:Resolve] Optional effects unavailable: %s; using ordinary resolve.",
						Error.what()
					);
					return false;
				}
			}
			SDLPostProcessing PostProcessing;
			SDLTemporalAA Temporal;
			SDLFileShader EffectsShader;
			SDL_GPUGraphicsPipeline *EffectsPipeline = nullptr;
			SDL_GPUSampler *EffectsSampler = nullptr;
			SDL_GPUSampler *Sampler = nullptr;
			SDL_GPUTextureFormat TargetFormat;
			bool EffectsUnavailable = false;
			bool EncodeSrgb;
		};
	}

	std::unique_ptr<SDLRenderPass>
	CreateSceneResolvePass(SDL_GPUDevice *Gpu, SDL_GPUTextureFormat OutputFormat, SDLRendererMetrics *Metrics) {
		return std::make_unique<SceneResolvePass>(Gpu, OutputFormat, Metrics);
	}
}
