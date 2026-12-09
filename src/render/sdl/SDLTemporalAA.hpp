#pragma once

#include "gargantuan/render/SDLRenderer.hpp"
#include "render/sdl/SDLPipelineBuilder.hpp"
#include "render/sdl/SDLRenderPass.hpp"
#include "render/sdl/SDLSceneColor.hpp"
#include "render/sdl/SDLTemporalState.hpp"
#include <SDL3/SDL.h>
#include <glm/gtc/matrix_inverse.hpp>
#include <array>
#include <cstring>
#include <stdexcept>

namespace gargantuan {

	// GPU resources live beside the existing per-view scene resolve. The CPU
	// temporal witness is owned by that view's existing backend, never here.
	class SDLTemporalAA final {
		struct alignas(16) Uniforms {
			glm::mat4 InverseCurrentViewProjection;
			glm::mat4 PreviousUnjitteredViewProjection;
			glm::mat4 InversePreviousUnjitteredViewProjection;
			glm::vec4 Dimensions, JitterAndHistory, MaskDimensions;
		};
		static_assert(sizeof(Uniforms) == 240);
	  public:
		bool Prepare(SDL_GPUDevice *Gpu, SDLFrameContext &Context) {
			Metrics = Context.Metrics;
			if (!Context.TemporalRequested) {
				ReleaseImages(Gpu);
				FailedWidth = FailedHeight = 0;
				Unavailable = false;
				return false;
			}
			const auto W = Context.Width, H = Context.Height;
			if (Width == W && Height == H && Color[0] && Color[1] && Depth[0] && Depth[1] && Mask && Transfer)
				return true;
			if (!W || !H || W > 4096 || H > 4096 || (FailedWidth == W && FailedHeight == H)) return false;
			ReleaseImages(Gpu);
			FailedWidth = W; FailedHeight = H;
			const auto MW = (W + 15) / 16, MH = (H + 15) / 16;
			const auto Pitch = (MW + 255) & ~255u;
			const std::uint64_t Bytes = static_cast<std::uint64_t>(W) * H * 24;
			if (Bytes + static_cast<std::uint64_t>(MW) * MH + static_cast<std::uint64_t>(Pitch) * MH > 256ull * 1024 * 1024)
				return false;
			if (!PreparePipeline(Gpu)) return false;
			for (std::size_t Index = 0; Index < 2; ++Index) {
				Color[Index] = Allocate(Gpu, SDLHdrSceneFormat, W, H);
				Depth[Index] = Allocate(Gpu, SDL_GPU_TEXTUREFORMAT_R32_FLOAT, W, H);
				if (!Color[Index] || !Depth[Index]) { ReleaseImages(Gpu); return false; }
			}
			Mask = Allocate(Gpu, SDL_GPU_TEXTUREFORMAT_R8_UNORM, MW, MH, SDL_GPU_TEXTUREUSAGE_SAMPLER);
			const SDL_GPUTransferBufferCreateInfo Info{.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = Pitch * MH};
			Transfer = SDL_CreateGPUTransferBuffer(Gpu, &Info);
			if (!Mask || !Transfer) { ReleaseImages(Gpu); return false; }
			if (Metrics) { ++Metrics->TransferBufferCreations; ++Metrics->TemporalAllocations; }
			Width = W; Height = H; MaskWidth = MW; MaskHeight = MH; MaskPitch = Pitch;
			FailedWidth = FailedHeight = 0;
			UpdateBytes();
			return true;
		}
		SDL_GPUTexture *Draw(SDL_GPUDevice *Gpu, SDLFrameContext &Context) {
			Pending = false;
			if (!Context.TemporalReady || !Context.TemporalFrame) return nullptr;
			const auto &Frame = *Context.TemporalFrame;
			if (!Pipeline || !Context.DepthTexture || Width != Context.Width || Height != Context.Height ||
				Frame.MaskWidth != MaskWidth || Frame.MaskHeight != MaskHeight ||
				Frame.RejectionMask.size() != static_cast<std::size_t>(MaskWidth) * MaskHeight)
				throw std::runtime_error("[Renderer:Temporal] Invalid prepared view or rejection-mask witness");
			auto *Mapped = static_cast<std::uint8_t *>(SDL_MapGPUTransferBuffer(Gpu, Transfer, true));
			if (!Mapped) throw std::runtime_error("[Renderer:Temporal] Could not map rejection mask");
			for (std::uint32_t Row = 0; Row < MaskHeight; ++Row) {
				std::memset(Mapped + Row * MaskPitch, 255, MaskPitch);
				std::memcpy(Mapped + Row * MaskPitch, Frame.RejectionMask.data() + Row * MaskWidth, MaskWidth);
			}
			SDL_UnmapGPUTransferBuffer(Gpu, Transfer);
			auto *Copy = SDL_BeginGPUCopyPass(Context.Commands);
			if (!Copy) throw std::runtime_error("[Renderer:Temporal] Could not begin rejection-mask upload");
			const SDL_GPUTextureTransferInfo Source{.transfer_buffer = Transfer, .pixels_per_row = MaskPitch, .rows_per_layer = MaskHeight};
			const SDL_GPUTextureRegion Destination{.texture = Mask, .w = MaskWidth, .h = MaskHeight, .d = 1};
			SDL_UploadToGPUTexture(Copy, &Source, &Destination, true);
			SDL_EndGPUCopyPass(Copy);
			const bool Valid = HaveHistory && Frame.HistoryValid && Frame.Sequence == CommittedSequence + 1;
			const auto WriteIndex = 1u - ReadIndex;
			const std::array<SDL_GPUColorTargetInfo, 2> Targets{{
				{.texture = Color[WriteIndex], .load_op = SDL_GPU_LOADOP_DONT_CARE, .store_op = SDL_GPU_STOREOP_STORE},
				{.texture = Depth[WriteIndex], .load_op = SDL_GPU_LOADOP_DONT_CARE, .store_op = SDL_GPU_STOREOP_STORE}}};
			auto *Pass = SDL_BeginGPURenderPass(Context.Commands, Targets.data(), 2, nullptr);
			if (!Pass) throw std::runtime_error("[Renderer:Temporal] Could not begin reconstruction pass");
			const std::array<SDL_GPUTextureSamplerBinding, 5> Bindings{{
				{Context.HdrSceneTexture, LinearSampler}, {Context.DepthTexture, NearestSampler},
				{Color[ReadIndex], LinearSampler}, {Depth[ReadIndex], NearestSampler}, {Mask, NearestSampler}}};
			const Uniforms Data{Frame.InverseCurrentViewProjection, Frame.PreviousUnjitteredViewProjection,
				glm::inverse(Frame.PreviousUnjitteredViewProjection),
				glm::vec4(static_cast<float>(Width), static_cast<float>(Height), 1.0f / Width, 1.0f / Height),
				glm::vec4(Frame.JitterPixels, Valid ? 1.0f : 0.0f, 0.9f),
				glm::vec4(static_cast<float>(MaskWidth), static_cast<float>(MaskHeight), 16, 0)};
			SDL_BindGPUGraphicsPipeline(Pass, Pipeline);
			SDL_BindGPUFragmentSamplers(Pass, 0, Bindings.data(), static_cast<Uint32>(Bindings.size()));
			SDL_PushGPUFragmentUniformData(Context.Commands, 0, &Data, sizeof(Data));
			SDL_DrawGPUPrimitives(Pass, 3, 1, 0, 0);
			SDL_EndGPURenderPass(Pass);
			Pending = true; PendingSequence = Frame.Sequence;
			if (Metrics) {
				++Metrics->TemporalPasses; ++Metrics->WorldAntialiasingDraws;
				++Metrics->DrawCalls; ++Metrics->PipelineSwitches; ++Metrics->UploadOperations;
				Metrics->TemporalMaskUploadBytes += static_cast<std::uint64_t>(MaskWidth) * MaskHeight;
				Metrics->UploadedBytes += static_cast<std::uint64_t>(MaskWidth) * MaskHeight;
				if (!Valid) ++Metrics->TemporalHistoryRejectFrames;
			}
			return Color[WriteIndex];
		}
		void OnFrameSubmitted() {
			if (!Pending) return;
			ReadIndex = 1u - ReadIndex; HaveHistory = true; Pending = false; CommittedSequence = PendingSequence;
		}
		void ResetHistory(bool RetryResources = false) {
			HaveHistory = Pending = false; CommittedSequence = PendingSequence = 0;
			if (RetryResources) { FailedWidth = FailedHeight = 0; Unavailable = false; }
		}
		void OnFrameAborted() { ResetHistory(); }
		void Resize(SDL_GPUDevice *Gpu) { ReleaseImages(Gpu); FailedWidth = FailedHeight = 0; Unavailable = false; }
		void Destroy(SDL_GPUDevice *Gpu) {
			ReleaseImages(Gpu);
			if (Pipeline) SDL_ReleaseGPUGraphicsPipeline(Gpu, Pipeline);
			if (LinearSampler) SDL_ReleaseGPUSampler(Gpu, LinearSampler);
			if (NearestSampler) SDL_ReleaseGPUSampler(Gpu, NearestSampler);
			Pipeline = nullptr; LinearSampler = NearestSampler = nullptr; Shader.Destroy(Gpu);
		}
	  private:
		SDL_GPUTexture *Allocate(SDL_GPUDevice *Gpu, SDL_GPUTextureFormat Format, std::uint32_t W, std::uint32_t H,
			SDL_GPUTextureUsageFlags Usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER) {
			if (!SDL_GPUTextureSupportsFormat(Gpu, Format, SDL_GPU_TEXTURETYPE_2D, Usage)) return nullptr;
			const SDL_GPUTextureCreateInfo Info{.type = SDL_GPU_TEXTURETYPE_2D, .format = Format, .usage = Usage,
				.width = W, .height = H, .layer_count_or_depth = 1, .num_levels = 1};
			auto *Result = SDL_CreateGPUTexture(Gpu, &Info);
			if (Result && Metrics) { ++Metrics->TextureCreations; ++Metrics->TemporalAllocations; }
			return Result;
		}
		void ReleaseImages(SDL_GPUDevice *Gpu) {
			for (auto *Images : {&Color, &Depth}) for (auto *&Texture : *Images) {
				if (Texture) { SDL_ReleaseGPUTexture(Gpu, Texture); if (Metrics) ++Metrics->TextureReleases; }
				Texture = nullptr;
			}
			if (Mask) { SDL_ReleaseGPUTexture(Gpu, Mask); if (Metrics) ++Metrics->TextureReleases; }
			if (Transfer) SDL_ReleaseGPUTransferBuffer(Gpu, Transfer);
			Mask = nullptr; Transfer = nullptr;
			Width = Height = MaskWidth = MaskHeight = MaskPitch = ReadIndex = 0;
			ResetHistory(); UpdateBytes();
		}
		void UpdateBytes() {
			if (!Metrics) return;
			Metrics->TemporalHistoryBytes = static_cast<std::uint64_t>(Width) * Height * 24;
			Metrics->TemporalMaskBytes = static_cast<std::uint64_t>(MaskWidth) * MaskHeight;
			Metrics->TemporalTransferBytes = static_cast<std::uint64_t>(MaskPitch) * MaskHeight;
		}
		bool PreparePipeline(SDL_GPUDevice *Gpu) {
			if (Pipeline && LinearSampler && NearestSampler) return true;
			if (Unavailable) return false;
			Unavailable = true;
			try {
				Shader.VertexFilepath = GetSDLShaderPath("scene-resolve.vert"); Shader.VertexUniformBufferCount = 0;
				Shader.FragmentFilepath = GetSDLShaderPath("temporal-resolve.frag");
				Shader.FragmentSamplerCount = 5; Shader.FragmentUniformBufferCount = 1; Shader.Init(Gpu, Metrics);
				SDLPipelineBuilder Builder;
				Builder.SetVertexShader(Shader.VertexShader).SetFragmentShader(Shader.FragmentShader)
					.SetColorEnabled(true).SetColorFormat(SDLHdrSceneFormat);
				auto Info = Builder.BuildInfo(); Info.vertex_input_state = {};
				Info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
				const std::array<SDL_GPUColorTargetDescription, 2> Targets{{
					{.format = SDLHdrSceneFormat}, {.format = SDL_GPU_TEXTUREFORMAT_R32_FLOAT}}};
				Info.target_info.num_color_targets = 2; Info.target_info.color_target_descriptions = Targets.data();
				Pipeline = SDL_CreateGPUGraphicsPipeline(Gpu, &Info);
				SDL_GPUSamplerCreateInfo Sampler{.min_filter = SDL_GPU_FILTER_LINEAR, .mag_filter = SDL_GPU_FILTER_LINEAR,
					.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST, .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
					.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE, .address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE};
				LinearSampler = SDL_CreateGPUSampler(Gpu, &Sampler);
				Sampler.min_filter = Sampler.mag_filter = SDL_GPU_FILTER_NEAREST;
				NearestSampler = SDL_CreateGPUSampler(Gpu, &Sampler);
				if (!Pipeline || !LinearSampler || !NearestSampler) throw std::runtime_error(SDL_GetError());
				if (Metrics) ++Metrics->PipelineCreations;
				Unavailable = false;
				return true;
			} catch (const std::exception &Error) {
				Destroy(Gpu);
				SDL_LogWarn(SDL_LOG_CATEGORY_RENDER, "[Renderer:Temporal] Optional reconstruction unavailable: %s", Error.what());
				return false;
			}
		}
		SDLRendererMetrics *Metrics = nullptr;
		SDLFileShader Shader;
		SDL_GPUGraphicsPipeline *Pipeline = nullptr;
		SDL_GPUSampler *LinearSampler = nullptr, *NearestSampler = nullptr;
		std::array<SDL_GPUTexture *, 2> Color{}, Depth{};
		SDL_GPUTexture *Mask = nullptr;
		SDL_GPUTransferBuffer *Transfer = nullptr;
		std::uint32_t Width = 0, Height = 0, MaskWidth = 0, MaskHeight = 0, MaskPitch = 0, ReadIndex = 0;
		std::uint32_t FailedWidth = 0, FailedHeight = 0;
		std::uint64_t CommittedSequence = 0, PendingSequence = 0;
		bool HaveHistory = false, Pending = false, Unavailable = false;
	};
}
