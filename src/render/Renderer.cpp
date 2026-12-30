// #define GLM_FORCE_DEPTH_ZERO_TO_ONE

#include "gargantuan/render/SDLRenderer.hpp"
#include "gargantuan/render/PlayerEffectsQuality.hpp"

#include "gargantuan/Log.hpp"
#include "render/sdl/SDLDirectionalShadowCache.hpp"
#include "render/sdl/SDLInstanceGpuCache.hpp"
#include "render/sdl/SDLMaterialSamplers.hpp"
#include "render/sdl/SDLMeshCache.hpp"
#include "render/sdl/SDLResourceEconomics.hpp"
#include "render/sdl/SDLRenderPass.hpp"
#include "render/sdl/SDLSceneColor.hpp"
#include "render/sdl/SDLSceneDepth.hpp"
#include "render/sdl/SDLShadowResources.hpp"
#include "render/sdl/SDLSpotShadowAtlas.hpp"
#include "render/sdl/SDLSkinPaletteCache.hpp"
#include "render/sdl/SDLTextureCache.hpp"
#include "render/sdl/SDLTemporalState.hpp"
#include "render/sdl/SDLViewportRenderer.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>

#include <atomic>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace gargantuan {
	namespace {
		using Clock = std::chrono::steady_clock;

		std::uint64_t Nanoseconds(Clock::duration Duration) {
			return static_cast<std::uint64_t>(
				std::chrono::duration_cast<std::chrono::nanoseconds>(Duration).count()
			);
		}

		std::uint64_t NextVisibilityGeneration() {
			static std::atomic<std::uint64_t> Next{1};
			const auto Result = Next.fetch_add(1, std::memory_order_relaxed);
			if (Result == 0) throw std::overflow_error("Renderer visibility generation exhausted");
			return Result;
		}
	}

	void BaseRenderer::Draw(RenderSnapshotPtr Snapshot) {
		if (!Snapshot) throw std::invalid_argument("Renderer compatibility draw requires an immutable RenderSnapshot");
		auto Publication = std::make_shared<RenderPublication>();
		Publication->Id = Snapshot->Id;
		Publication->FullResync = true;
		Publication->Frame = {
			Snapshot->ViewportWidth, Snapshot->ViewportHeight, 1.0f, Snapshot->Camera, Snapshot->Environment,
			Snapshot->BoundedVisualPreparation,
		};
		Publication->Frame.Water = Snapshot->Water;
		Publication->EnvironmentChanged = true;
		Publication->Diagnostics = Snapshot->Diagnostics;
		Publication->Creates.reserve(Snapshot->Items.size());
		for (const auto &Item : Snapshot->Items) {
			RenderMaterialState Material;
			Material.BaseColorFactor = Item.Color;
			Material.OpacityMode = Item.Color.a < 1.0f ? RenderOpacityMode::Transparent : RenderOpacityMode::Opaque;
			Publication->Creates.push_back({Item, std::nullopt, Material});
		}
		Draw(std::shared_ptr<const RenderPublication>(std::move(Publication)));
	}

	struct SDLRenderer::Backend final {
		int Width = 0;
		int Height = 0;
		SDL_Window *Window = nullptr;
		SDL_GPUDevice *Gpu = nullptr;
		SDL_GPUTextureFormat SwapchainFormat = SDL_GPU_TEXTUREFORMAT_INVALID;
		SDLRendererOptions Options;
		SDL_GPUPresentMode PresentMode = SDL_GPU_PRESENTMODE_VSYNC;
		std::optional<PlayerDisplaySettings> RequestedDisplay;
		bool Present = true;
		PlayerGraphicsSettings PlayerGraphics;
		bool UseSolidShadowDepth = true;
		bool WindowClaimed = false;
		SDL_GPUTexture *ColorTexture = nullptr;
		SDL_GPUTransferBuffer *PixelDownload = nullptr;
		SDL_GPUTexture *HdrSceneTexture = nullptr;
		bool HdrSceneEnabled = false;
		SDL_GPUTexture *DepthTexture = nullptr;
		bool TemporalDepthSampleable = false, TemporalDepthAttempted = false;
		bool TemporalPolicyActive = false;
		bool TemporalFallback = false;
		bool TemporalMetadataUnavailable = false;
		bool TemporalHaveResourceWitness = false;
		std::uint64_t TemporalResidencyWitness = 0, TemporalMaskWitness = 0;
		std::uint64_t TemporalCandidateResidency = 0, TemporalCandidateMask = 0;
		std::uint64_t TemporalMaterialWitness = 0, TemporalCandidateMaterial = 0;
		SDLTemporalState Temporal;
		SDL_GPUSampler *ShadowSampler = nullptr;
		std::vector<std::unique_ptr<SDLRenderPass>> RenderPasses;
		std::unique_ptr<SDLMeshCache> MeshResources;
		std::unique_ptr<SDLInstanceGpuCache> InstanceResources;
		std::unique_ptr<SDLTextureCache> TextureResources;
		SDLMaterialSamplers MaterialSamplers;
		std::unique_ptr<SDLSkinPaletteCache> SkinPalettes;
		RenderProjection Projection;
		SDLViewportRenderer Viewports;
		std::vector<ObjectId> VisibleAnimationObjects;
		std::uint64_t VisibilityGeneration = 0;
		RenderPublicationId VisibilityPublication = InvalidRenderPublicationId;
		bool VisibilityComplete = false;
		SDLDirectionalShadowCache ShadowCache;
		std::uint64_t MaskViewGeneration = 0;
		SDLShadowResources ShadowResources;
		SDLSpotShadowAtlas SpotShadowAtlas;
		std::unordered_map<ObjectId, std::uint64_t> ShadowPoseRevisions;
		SDLRendererMetrics Metrics;
		SDLVisualUploadBudget VisualUploadBudget;
		SDLGridFrameCosts GridCosts;
		bool TrackGridCosts = false;
		std::uint32_t RemainingPaletteUploadFailures = 0;
		std::uint32_t RemainingShaderCreationFailures = 0;
		std::uint32_t RemainingPipelineCreationFailures = 0;
		bool RequiresFullResync = false;
		bool PostShadowFailure = false;
	};

	const std::vector<SDLRenderPassDefinition> &GetSDLRenderPassConstructors() {
		static const std::vector<SDLRenderPassDefinition> Constructors{
			{CreateShadowPass, SDLPassTarget::Scene, SDLPassPhase::Shadow},
			{CreateSkyPass, SDLPassTarget::Scene, SDLPassPhase::Sky},
			{CreateOpaquePass, SDLPassTarget::Scene, SDLPassPhase::Opaque},
			{CreateSceneResolvePass, SDLPassTarget::Resolve, SDLPassPhase::Resolve},
			{CreateGuiPass, SDLPassTarget::Output, SDLPassPhase::Gui},
		};
		return Constructors;
	}

	SDLRenderer::SDLRenderer(const Vector2 &ViewportSize) : SDLRenderer(ViewportSize, {}) {}

	SDLRenderer::SDLRenderer(const Vector2 &ViewportSize, SDLRendererOptions Options)
		: BaseRenderer(ViewportSize), State(std::make_unique<Backend>()) {
		static constexpr auto WindowFlags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_HIGH_PIXEL_DENSITY;
		static constexpr auto ShaderFormats = SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_METALLIB |
			SDL_GPU_SHADERFORMAT_MSL;

		ApplySDLResourceEconomicsControls(Options.ReleaseMeshUploadStaging, Options.BoundedInstanceUploads);
		State->Options = Options;
		State->VisibilityGeneration = NextVisibilityGeneration();
		State->VisibleAnimationObjects.reserve(4'096);
		State->RemainingPaletteUploadFailures = Options.InjectPaletteUploadFailures;
		State->RemainingShaderCreationFailures = Options.InjectShaderCreationFailures;
		State->RemainingPipelineCreationFailures = Options.InjectPipelineCreationFailures;
		State->Gpu = SDL_CreateGPUDevice(ShaderFormats, Options.DebugDevice, nullptr);
		if (!State->Gpu) throw std::runtime_error(std::format("Failed to create GPU device: {}", SDL_GetError()));

		try {
			if (!Options.Offscreen) {
				State->Window = SDL_CreateWindow("Gargantuan", ViewportSize.GetX(), ViewportSize.GetY(), WindowFlags);
				if (!State->Window) throw std::runtime_error(std::format("Failed to create window: {}", SDL_GetError()));
				if (!SDL_ClaimWindowForGPUDevice(State->Gpu, State->Window))
					throw std::runtime_error(std::format("Failed to claim window for GPU: {}", SDL_GetError()));
				State->WindowClaimed = true;
				State->SwapchainFormat = SDL_GetGPUSwapchainTextureFormat(State->Gpu, State->Window);
			} else State->SwapchainFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
			if (Options.PresentedPixel) {
				if (Options.Offscreen) throw std::invalid_argument("Presented pixel sampling requires a window");
				const SDL_GPUTransferBufferCreateInfo Transfer{.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = 256};
				State->PixelDownload = SDL_CreateGPUTransferBuffer(State->Gpu, &Transfer);
				if (!State->PixelDownload) throw std::runtime_error(SDL_GetError());
			}

			State->HdrSceneEnabled = Options.EnableHdrScene && SupportsSDLHdrScene(State->Gpu);
			if (Options.EnableInstancing) {
				const auto SceneFormat = State->HdrSceneEnabled ? SDLHdrSceneFormat : State->SwapchainFormat;
				const float OutputMode = SceneFormat == SDLHdrSceneFormat ? 2.0f :
					SDLTargetEncodesSrgb(SceneFormat) ? 0.0f : 1.0f;
				State->InstanceResources = std::make_unique<SDLInstanceGpuCache>(State->Gpu, OutputMode, Options.BoundedInstanceUploads);
			}
			State->MeshResources = std::make_unique<SDLMeshCache>(State->Gpu, &State->Metrics, nullptr, Options.ReleaseMeshUploadStaging);
			State->TextureResources = std::make_unique<SDLTextureCache>(State->Gpu, &State->Metrics);
			State->SkinPalettes = std::make_unique<SDLSkinPaletteCache>(
				State->Gpu, &State->Metrics, &State->RemainingPaletteUploadFailures);

			SDL_GPUSamplerCreateInfo SamplerInfo{
				.min_filter = SDL_GPU_FILTER_LINEAR,
				.mag_filter = SDL_GPU_FILTER_LINEAR,
				.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR,
				.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
				.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
				.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
				.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL,
				.enable_compare = true,
			};
			State->ShadowSampler = SDL_CreateGPUSampler(State->Gpu, &SamplerInfo);
			if (!State->ShadowSampler)
				throw std::runtime_error(std::format("Failed to create shadow resources: {}", SDL_GetError()));

			int InitialWidth = static_cast<int>(ViewportSize.GetX());
			int InitialHeight = static_cast<int>(ViewportSize.GetY());
			if (!Options.Offscreen && !SDL_GetWindowSizeInPixels(State->Window, &InitialWidth, &InitialHeight))
				throw std::runtime_error(std::format("Failed to query renderer window size: {}", SDL_GetError()));
			Resize(InitialWidth, InitialHeight);

			for (const auto &Definition : GetSDLRenderPassConstructors()) {
				if (Definition.Target == SDLPassTarget::Resolve && !State->HdrSceneEnabled) continue;
				if (State->RemainingShaderCreationFailures > 0) {
					--State->RemainingShaderCreationFailures;
					throw std::runtime_error("[Render:Shader] injected shader creation failure");
				}
				const auto Format = State->HdrSceneEnabled && Definition.Target == SDLPassTarget::Scene
					? SDLHdrSceneFormat : State->SwapchainFormat;
				auto Pass = Definition.Construct(State->Gpu, Format, &State->Metrics);
				if (!Pass) throw std::runtime_error("Failed to construct renderer pass");
				if (State->RemainingPipelineCreationFailures > 0) {
					--State->RemainingPipelineCreationFailures;
					Pass->Destroy(State->Gpu);
					throw std::runtime_error("[Render:Pipeline] injected pipeline creation failure");
				}
				State->RenderPasses.push_back(std::move(Pass));
			}
		} catch (...) {
			Destroy();
			throw;
		}
	}

	SDLRenderer::~SDLRenderer() { Destroy(); }

	void SDLRenderer::Destroy() {
		if (!State) return;
		State->VisibilityComplete = false;
		State->VisibleAnimationObjects.clear();
		if (State->Gpu) SDL_WaitForGPUIdle(State->Gpu);
		if (State->Gpu) State->Viewports.Destroy(State->Gpu, State->Metrics);
		if (State->MeshResources) {
			State->MeshResources->Destroy();
			State->MeshResources.reset();
		}
		if (State->InstanceResources) {
			State->InstanceResources->Destroy();
			State->InstanceResources.reset();
		}
		if (State->TextureResources) {
			State->TextureResources->Destroy();
			State->TextureResources.reset();
		}
		if (State->SkinPalettes) {
			State->SkinPalettes->Destroy();
			State->SkinPalettes.reset();
		}
		for (auto &Pass : State->RenderPasses) if (Pass) Pass->Destroy(State->Gpu);
		State->RenderPasses.clear();
		if (State->Gpu) State->ShadowResources.Destroy(State->Gpu);
		if (State->Gpu) State->MaterialSamplers.Destroy(State->Gpu);
		if (State->PixelDownload && State->Gpu) SDL_ReleaseGPUTransferBuffer(State->Gpu, State->PixelDownload);
		if (State->ColorTexture && State->Gpu) SDL_ReleaseGPUTexture(State->Gpu, State->ColorTexture);
		if (State->HdrSceneTexture && State->Gpu) SDL_ReleaseGPUTexture(State->Gpu, State->HdrSceneTexture);
		if (State->DepthTexture && State->Gpu) SDL_ReleaseGPUTexture(State->Gpu, State->DepthTexture);
		if (State->ShadowSampler && State->Gpu) SDL_ReleaseGPUSampler(State->Gpu, State->ShadowSampler);
		State->ColorTexture = nullptr;
		State->HdrSceneTexture = nullptr;
		State->Metrics.HdrSceneBytes = 0;
		State->DepthTexture = nullptr;
		State->ShadowSampler = nullptr;
		if (State->WindowClaimed && State->Gpu && State->Window)
			SDL_ReleaseWindowFromGPUDevice(State->Gpu, State->Window);
		State->WindowClaimed = false;
		if (State->Gpu) SDL_DestroyGPUDevice(State->Gpu);
		State->Gpu = nullptr;
		if (State->Window) SDL_DestroyWindow(State->Window);
		State->Window = nullptr;
		State->Width = 0;
		State->Height = 0;
		State->SwapchainFormat = SDL_GPU_TEXTUREFORMAT_INVALID;
	}

	void SDLRenderer::Draw(RenderPublicationPtr Publication, bool Present) {
		if (!State) throw std::logic_error("SDLRenderer is not initialized");
		State->Present = Present;
		try { Draw(std::move(Publication)); }
		catch (...) { State->Present = true; throw; }
		State->Present = true;
	}

	void SDLRenderer::ResetTemporalHistory() {
		if (!State) return;
		if (State->TemporalPolicyActive || State->Temporal.Sequence) ++State->Metrics.TemporalResets;
		State->Temporal.Reset();
		State->TemporalMetadataUnavailable = false;
		State->TemporalHaveResourceWitness = false;
		State->Metrics.TemporalSubmittedSequence = 0;
		State->Metrics.TemporalCpuCapacityBytes = State->Temporal.GetCpuCapacityBytes();
		for (auto &Pass : State->RenderPasses) Pass->ResetTemporalHistory();
	}

	void SDLRenderer::Draw(RenderPublicationPtr Publication) {
		if (!Publication) throw std::invalid_argument("SDLRenderer requires an immutable RenderPublication");
		if (!State || !State->Gpu || (!State->Options.Offscreen && !State->Window) || !State->MeshResources ||
			!State->TextureResources || !State->SkinPalettes)
			throw std::logic_error("SDLRenderer is not initialized");
		if (State->RequiresFullResync && !Publication->FullResync)
			throw std::logic_error("SDLRenderer requires a full RenderPublication after resource recovery");
		State->TextureResources->BeginMaskDraw();
		State->Metrics.LastProjectionNanoseconds = 0;
		State->Metrics.LastVisibilityNanoseconds = 0;
		State->Metrics.LastMeshTransferNanoseconds = 0;
		State->Metrics.LastTextureTransferNanoseconds = 0;
		State->Metrics.LastUiPreparationNanoseconds = 0;
		State->Metrics.LastSubmissionNanoseconds = 0;
		State->Metrics.LastGpuCompletionWaitNanoseconds = 0;
		State->Metrics.LastPresentationWaitNanoseconds = 0;
		State->Metrics.LastShadowClassificationNanoseconds = 0;
		State->Metrics.LastProjectionValidationNanoseconds = 0;
		State->Metrics.LastProjectionMutationNanoseconds = 0;
		State->Metrics.LastMeshApplicationNanoseconds = 0;
		State->Metrics.LastPaletteApplicationNanoseconds = 0;
		State->Metrics.LastCommandAcquireNanoseconds = 0;
		State->Metrics.LastShadowRecordingNanoseconds = 0;
		State->Metrics.LastSkyRecordingNanoseconds = 0;
		State->Metrics.LastOpaqueRecordingNanoseconds = 0;
		State->Metrics.LastResolveRecordingNanoseconds = 0;
		State->Metrics.LastGuiRecordingNanoseconds = 0;
		State->Metrics.LastGpuSubmitNanoseconds = 0;
		State->Metrics.LastInstanceApplicationNanoseconds = 0;
		State->Metrics.LastInstanceUploadNanoseconds = 0;
		State->Metrics.LastInstancePreparationNanoseconds = 0;
		State->Metrics.LastInstanceTraversalNanoseconds = 0;
		State->Metrics.LastInstanceCandidateNanoseconds = 0;
		State->Metrics.LastInstanceVisibleUploadNanoseconds = 0;
		State->Metrics.LastInstanceSampleSourceNanoseconds = 0;
		State->Metrics.LastInstanceSampleCullNanoseconds = 0;
		State->Metrics.LastInstanceSampleEligibilityNanoseconds = 0;
		State->Metrics.LastInstanceSampleSlotNanoseconds = 0;
		State->Metrics.LastInstanceSampleBatchNanoseconds = 0;
		State->Metrics.LastCameraTraversalNanoseconds = 0;
		State->Metrics.LastCameraCullNanoseconds = 0;
		State->Metrics.LastCameraResidencyNanoseconds = 0;
		State->Metrics.LastOpaqueGroupingNanoseconds = 0;
		State->Metrics.LastWorldDrawRecordingNanoseconds = 0;
		State->Metrics.LastTransparentNanoseconds = 0;
		try {
			if (!Publication->FullResync) for (const auto &Update : Publication->AnimationPoseUpdates) {
				const auto *Existing = State->Projection.GetAnimationPose(Update.Object);
				if (Existing && Update.PoseRevision <= Existing->PoseRevision)
					++State->Metrics.StalePoseDrops;
			}
			const auto ProjectionStart = Clock::now();
			State->ShadowCache.ApplyPublication(State->Projection, *Publication);
			State->SpotShadowAtlas.ApplyPublication(State->Projection, *Publication);
			if (Publication->TerrainDraws || Publication->BlockGridDraws) {
				State->ShadowCache.Invalidate();
				State->SpotShadowAtlas.Invalidate();
			}
			State->Metrics.LastShadowClassificationNanoseconds = Nanoseconds(Clock::now() - ProjectionStart);
			const auto Changes = State->Projection.Apply(*Publication);
			State->VisualUploadBudget.Reset(State->Projection.GetFrame().BoundedVisualPreparation);
			if (State->Options.EnableInstancing && State->InstanceResources) {
				const auto InstanceStart = Clock::now();
				(void)State->InstanceResources->Apply(*Publication);
				State->Metrics.LastInstanceApplicationNanoseconds = Nanoseconds(Clock::now() - InstanceStart);
			}
			State->Metrics.LastProjectionValidationNanoseconds = Changes.ValidationNanoseconds;
			State->Metrics.LastProjectionMutationNanoseconds = Changes.MutationNanoseconds;
			State->Metrics.EnvironmentApplications += Changes.EnvironmentsUpdated;
			State->Metrics.LastProjectionNanoseconds = Nanoseconds(Clock::now() - ProjectionStart);
			State->Metrics.CpuProjectionNanoseconds += State->Metrics.LastProjectionNanoseconds;
			if (State->TrackGridCosts) {
				State->GridCosts.MeshBytes = State->Metrics.UploadedBytes;
				State->GridCosts.CameraTriangles = State->Metrics.CameraIndexedTriangles;
			}
			const auto MeshStart = Clock::now();
			State->MeshResources->ApplyPublication(*Publication);
			State->MeshResources->UploadToGpu();
			State->Metrics.LastMeshApplicationNanoseconds = Nanoseconds(Clock::now() - MeshStart);
			if (State->TrackGridCosts) {
				State->GridCosts.MeshApplication = State->Metrics.LastMeshApplicationNanoseconds;
				State->GridCosts.NarrowBatchSaving = State->MeshResources->NarrowBatchSaving();
				State->GridCosts.MeshBytes = State->Metrics.UploadedBytes - State->GridCosts.MeshBytes;
			}
			const auto PaletteStart = Clock::now();
			State->SkinPalettes->ApplyPublication(*Publication);
			State->Metrics.LastPaletteApplicationNanoseconds = Nanoseconds(Clock::now() - PaletteStart);
			State->Metrics.LastMeshTransferNanoseconds = Nanoseconds(Clock::now() - MeshStart);
			State->Metrics.CpuMeshTransferNanoseconds += State->Metrics.LastMeshTransferNanoseconds;
			const auto TextureStart = Clock::now();
			State->MeshResources->VisitTerrainBlendPalettes(State->Projection,[&](const auto &Palette) {
				(void)State->TextureResources->FindTerrainBlendPalette(Palette);
			});
			State->TextureResources->ApplyPublication(*Publication, &State->VisualUploadBudget);
			const auto MaskGeneration = State->TextureResources->GetMaskViewGeneration();
			if (MaskGeneration != State->MaskViewGeneration) {
				State->ShadowCache.Invalidate();
				State->SpotShadowAtlas.Invalidate();
				State->MaskViewGeneration = MaskGeneration;
			}
			State->Metrics.LastTextureTransferNanoseconds = Nanoseconds(Clock::now() - TextureStart);
			State->Metrics.CpuTextureTransferNanoseconds += State->Metrics.LastTextureTransferNanoseconds;
			State->RequiresFullResync = false;
			if (Publication->FullResync) State->ShadowPoseRevisions.clear();
			for (const auto &Remove : Publication->Removes)
				State->ShadowPoseRevisions.erase(Remove.Object);
		} catch (...) {
			ResetTemporalHistory();
			State->Viewports.Destroy(State->Gpu, State->Metrics);
			State->Projection.Clear();
			State->MeshResources->Destroy();
			if (State->InstanceResources) State->InstanceResources->Destroy();
			State->TextureResources->Destroy();
			State->SkinPalettes->Destroy();
			State->ShadowCache.Invalidate();
			State->SpotShadowAtlas.Invalidate();
			State->ShadowPoseRevisions.clear();
			State->VisibilityComplete = false;
			State->VisibleAnimationObjects.clear();
			State->RequiresFullResync = true;
			throw;
		}
		const auto VisibilityStart = Clock::now();
		State->VisibilityComplete = State->Projection.BuildAnimationVisibilityFeedback(
			State->VisibleAnimationObjects, 4'096
		);
		State->VisibilityPublication = State->Projection.GetLastPublicationId();
		State->Metrics.LastVisibilityNanoseconds = Nanoseconds(Clock::now() - VisibilityStart);
		State->Metrics.CpuVisibilityNanoseconds += State->Metrics.LastVisibilityNanoseconds;
		if (!State->Present || !State->DepthTexture) return;

		const auto SubmissionStart = Clock::now();
		auto *Commands = SDL_AcquireGPUCommandBuffer(State->Gpu);
		State->Metrics.LastCommandAcquireNanoseconds = Nanoseconds(Clock::now() - SubmissionStart);
		if (!Commands) {
			LOG_ERROR(App, "[Render:SDL] Failed to acquire command buffer: %s", SDL_GetError());
			return;
		}

		State->Metrics.GpuSkinningRigs = State->SkinPalettes->GetGpuRigCount();
		State->Metrics.CpuFallbackRigs = 0;
		for (const auto &[Object, Pose] : State->Projection.GetAnimationPoses()) {
			(void)Object;
			if (Pose.Mode == RenderAnimationSkinningMode::CpuFallback) ++State->Metrics.CpuFallbackRigs;
		}
		SDLFrameContext Frame(
			State->Projection, *State->MeshResources, *State->SkinPalettes, State->ShadowCache, State->ShadowPoseRevisions);
		Frame.EnableOpaqueGrouping = State->Options.EnableOpaqueGrouping;
		Frame.ProfileDetailed = State->Options.ProfileDetailed;
		Frame.UseSolidShadowDepth = State->UseSolidShadowDepth;
		Frame.PlayerShadowsEnabled = GetEffectivePlayerShadowQuality(State->PlayerGraphics) != "Off";
		Frame.PlayerAntialiasing = State->HdrSceneEnabled && State->PlayerGraphics.Antialiasing == "FXAA";
		Frame.EffectsQuality = GetPlayerEffectsQuality(State->PlayerGraphics);
		Frame.UseCompactTraversal = State->Options.UseCompactTraversal;
		Frame.VisibilityMode = State->Options.VisibilityMode;
		Frame.EnableInstancing = State->Options.EnableInstancing && State->InstanceResources &&
			State->InstanceResources->GetRecords().IsAvailable();
		Frame.EnableSceneEnvelope = State->Options.EnableSceneEnvelope;
		Frame.UseContiguousInstancing = State->Options.UseContiguousInstancing;
		Frame.ReuseInstancePreparation = State->Options.ReuseInstancePreparation;
		Frame.EnableShadowVisibilityIndex = State->Options.EnableShadowVisibilityIndex;
		Frame.Commands = Commands;
		Frame.HdrSceneTexture = State->HdrSceneTexture;
		Frame.DepthTexture = State->DepthTexture;
		Frame.ShadowSampler = State->ShadowSampler;
		Frame.TextureResources = State->TextureResources.get();
		Frame.VisualUploadBudget = &State->VisualUploadBudget;
		Frame.InstanceResources = State->InstanceResources.get();
		Frame.MaterialSamplers = &State->MaterialSamplers;
		Frame.Metrics = &State->Metrics;
		if (State->Options.Offscreen) {
			Frame.SwapchainTexture = State->ColorTexture;
			Frame.Width = static_cast<std::uint32_t>(State->Width);
			Frame.Height = static_cast<std::uint32_t>(State->Height);
		} else {
			const auto PresentationStart = Clock::now();
			const bool Acquired = SDL_WaitAndAcquireGPUSwapchainTexture(Frame.Commands, State->Window, &Frame.SwapchainTexture, &Frame.Width, &Frame.Height);
			State->Metrics.LastPresentationWaitNanoseconds = Nanoseconds(Clock::now() - PresentationStart);
			if (!Acquired) {
			LOG_TRACE(App, "[Render:SDL] Failed to acquire swapchain texture: %s", SDL_GetError());
			SDL_CancelGPUCommandBuffer(Frame.Commands);
			return;
			}
		}
		if (!Frame.SwapchainTexture) {
			LOG_TRACE(App, "[Render:SDL] Acquired a null swapchain texture");
			SDL_CancelGPUCommandBuffer(Frame.Commands);
			return;
		}
		if (Frame.Width != static_cast<std::uint32_t>(State->Width) ||
			Frame.Height != static_cast<std::uint32_t>(State->Height) ||
			Frame.Width != State->Projection.GetFrame().ViewportWidth ||
			Frame.Height != State->Projection.GetFrame().ViewportHeight) {
			if (State->Options.Offscreen) SDL_CancelGPUCommandBuffer(Frame.Commands);
			else if (!SDL_SubmitGPUCommandBuffer(Frame.Commands))
				LOG_ERROR(App, "[Render:SDL] Failed to retire the resized swapchain image: %s", SDL_GetError());
			LOG_TRACE(App, "[Render:SDL] RenderPublication viewport does not match the acquired target");
			return;
		}
		const bool CapturePixel = State->PixelDownload && Frame.Width > 24 && Frame.Height > 24;
		auto *PresentationTarget = Frame.SwapchainTexture;
		if (CapturePixel) Frame.SwapchainTexture = State->ColorTexture;
		try {
			const bool Requested = State->HdrSceneEnabled && State->PlayerGraphics.Antialiasing == "TAA";
			if (Requested || State->TemporalPolicyActive) {
				const auto TemporalStart = Clock::now();
				if (Requested && State->TemporalHaveResourceWitness &&
					(State->TemporalResidencyWitness != State->TextureResources->GetResidencyGeneration() ||
					 State->TemporalMaterialWitness != State->TextureResources->GetMaterialViewGeneration() ||
					 State->TemporalMaskWitness != State->TextureResources->GetMaskViewGeneration())) ResetTemporalHistory();
				State->TemporalCandidateResidency = State->TextureResources->GetResidencyGeneration();
				State->TemporalCandidateMask = State->TextureResources->GetMaskViewGeneration();
				State->TemporalCandidateMaterial = State->TextureResources->GetMaterialViewGeneration();
				const bool WasSampleable = State->TemporalDepthSampleable;
				Frame.TemporalRequested = Requested && State->TemporalCandidateMaterial != ~std::uint64_t{0} && PrepareSDLTemporalSceneDepth(State->Gpu, State->DepthTexture,
					Frame.Width, Frame.Height, State->TemporalDepthSampleable, State->TemporalDepthAttempted);
				Frame.DepthTexture = State->DepthTexture;
				if (!WasSampleable && State->TemporalDepthSampleable) ++State->Metrics.TemporalDepthAllocations;
				State->Metrics.TemporalDepthBytes = State->TemporalDepthSampleable ? std::uint64_t{Frame.Width} * Frame.Height * 4 : 0;
				for (auto &Pass : State->RenderPasses) Frame.TemporalReady |= Pass->PrepareTemporal(State->Gpu, Frame);
				Frame.TemporalReady &= !State->TemporalMetadataUnavailable;
				if (Frame.TemporalReady) {
					try { State->Temporal.Begin(State->Projection, Frame.Width, Frame.Height); }
					catch (const std::bad_alloc &) {
						State->Temporal.Abort();
						State->TemporalMetadataUnavailable = true;
						Frame.TemporalReady = false;
						for (auto &Pass : State->RenderPasses) Pass->ResetTemporalHistory();
					}
					if (Frame.TemporalReady) {
						Frame.TemporalFrame = &State->Temporal;
						Frame.CameraViewProjection = State->Temporal.CurrentViewProjection;
						Frame.CameraProjection = Frame.CameraViewProjection * glm::inverse(State->Projection.GetFrame().Camera.ViewMatrix);
						Frame.PreserveSceneDepth = true;
						State->Metrics.TemporalCpuCapacityBytes = State->Temporal.GetCpuCapacityBytes();
					}
				} else if (State->TemporalPolicyActive) State->Temporal.Reset();
				if (Requested && !Frame.TemporalReady && !State->TemporalFallback)
					SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "[Renderer:Temporal] Optional history/depth unavailable; using unjittered FXAA.");
				State->TemporalFallback = Requested && !Frame.TemporalReady;
				State->Metrics.TemporalCpuCapacityBytes = State->Temporal.GetCpuCapacityBytes();
				// A failed/unsupported temporal preflight has not jittered the camera.
				Frame.PlayerAntialiasing = State->PlayerGraphics.Antialiasing == "FXAA" || (Requested && !Frame.TemporalReady);
				State->TemporalPolicyActive = Requested;
				State->Metrics.TemporalPrepareNanoseconds += Nanoseconds(Clock::now() - TemporalStart);
			}
			State->ShadowResources.PrepareFrame(State->Gpu, Frame, State->SpotShadowAtlas);
			if (Frame.EnableInstancing) {
				try {
					const auto InstanceStart = Clock::now();
					State->InstanceResources->Upload(Frame.Commands, &State->Metrics);
					State->Metrics.LastInstanceUploadNanoseconds = Nanoseconds(Clock::now() - InstanceStart);
				}
				catch (const std::exception &Error) {
					LOG_WARN(App, "[Renderer:Instances] Disabled optional instancing: %s", Error.what());
					State->InstanceResources->OnFrameAborted();
					State->Options.EnableInstancing = false;
					Frame.EnableInstancing = false;
				}
			}
			const auto &Definitions = GetSDLRenderPassConstructors();
			std::size_t DefinitionIndex = 0;
			for (std::size_t Index = 0; Index < State->RenderPasses.size(); ++Index) {
				while (Definitions[DefinitionIndex].Target == SDLPassTarget::Resolve && !State->HdrSceneEnabled)
					++DefinitionIndex;
				const auto Phase = Definitions[DefinitionIndex++].Phase;
				if (Frame.TemporalReady && Phase == SDLPassPhase::Resolve &&
					(State->TemporalCandidateResidency != State->TextureResources->GetResidencyGeneration() ||
					 State->TemporalCandidateMaterial != State->TextureResources->GetMaterialViewGeneration() ||
					 State->TemporalCandidateMask != State->TextureResources->GetMaskViewGeneration())) {
					State->Temporal.HistoryValid = false;
					State->TemporalCandidateResidency = State->TextureResources->GetResidencyGeneration();
					State->TemporalCandidateMask = State->TextureResources->GetMaskViewGeneration();
					State->TemporalCandidateMaterial = State->TextureResources->GetMaterialViewGeneration();
					++State->Metrics.TemporalResets;
				}
				if (Phase == SDLPassPhase::Gui) State->Viewports.Draw(State->Gpu, Frame);
				const auto PassStart = Clock::now();
				if (auto *Recorded = State->RenderPasses[Index]->Draw(State->Gpu, Frame)) SDL_EndGPURenderPass(Recorded);
				if (State->PostShadowFailure && Phase == SDLPassPhase::Shadow) {
					State->PostShadowFailure = false;
					throw std::runtime_error("[Renderer:Shadow] injected post-shadow failure");
				}
				const auto Elapsed = Nanoseconds(Clock::now() - PassStart);
				switch (Phase) {
					case SDLPassPhase::Shadow: State->Metrics.LastShadowRecordingNanoseconds += Elapsed; break;
					case SDLPassPhase::Sky: State->Metrics.LastSkyRecordingNanoseconds += Elapsed; break;
					case SDLPassPhase::Opaque: State->Metrics.LastOpaqueRecordingNanoseconds += Elapsed; break;
					case SDLPassPhase::Resolve: State->Metrics.LastResolveRecordingNanoseconds += Elapsed; break;
					case SDLPassPhase::Gui: State->Metrics.LastGuiRecordingNanoseconds += Elapsed; break;
				}
			}
			if (CapturePixel) {
				auto *Copy = SDL_BeginGPUCopyPass(Frame.Commands);
				if (!Copy) throw std::runtime_error(SDL_GetError());
				const SDL_GPUTextureRegion Region{.texture = State->ColorTexture, .x = 24, .y = 24, .w = 1, .h = 1, .d = 1};
				const SDL_GPUTextureTransferInfo Destination{.transfer_buffer = State->PixelDownload, .pixels_per_row = 64, .rows_per_layer = 1};
				SDL_DownloadFromGPUTexture(Copy, &Region, &Destination);
				SDL_EndGPUCopyPass(Copy);
				const SDL_GPUBlitInfo Blit{
					.source = {.texture = State->ColorTexture, .w = Frame.Width, .h = Frame.Height},
					.destination = {.texture = PresentationTarget, .w = Frame.Width, .h = Frame.Height},
					.load_op = SDL_GPU_LOADOP_DONT_CARE, .filter = SDL_GPU_FILTER_NEAREST};
				SDL_BlitGPUTexture(Frame.Commands, &Blit);
			}
		} catch (...) {
			if (Frame.TemporalRequested || State->TemporalPolicyActive) State->Temporal.Abort();
			if (State->InstanceResources) State->InstanceResources->OnFrameAborted();
			State->Viewports.OnFrameAborted();
			for (auto &Pass : State->RenderPasses) Pass->OnFrameAborted();
			if (State->Options.Offscreen) SDL_CancelGPUCommandBuffer(Frame.Commands);
			else SDL_SubmitGPUCommandBuffer(Frame.Commands);
			throw;
		}
		// Commit at accepted command submission, before optional fence waits,
		// readback extraction or presentation callbacks can fail.
		const auto CommitFrame = [&] {
			if (Frame.TemporalReady) {
				State->Metrics.TemporalValidHistoryFrames += State->Temporal.HistoryValid ? 1 : 0;
				State->Temporal.Commit();
				State->Metrics.TemporalSubmittedSequence = State->Temporal.Sequence;
				State->Metrics.TemporalCpuCapacityBytes = State->Temporal.GetCpuCapacityBytes();
				State->TemporalHaveResourceWitness = true;
				State->TemporalResidencyWitness = State->TemporalCandidateResidency;
				State->TemporalMaskWitness = State->TemporalCandidateMask;
				State->TemporalMaterialWitness = State->TemporalCandidateMaterial;
			}
			if (State->InstanceResources) State->InstanceResources->OnFrameSubmitted();
			if (State->ShadowCache.OnFrameSubmitted()) ++State->Metrics.ShadowMapBuilds;
			State->ShadowResources.OnFrameSubmitted();
			State->Viewports.OnFrameSubmitted();
			for (auto &Pass : State->RenderPasses) Pass->OnFrameSubmitted();
			(void)State->SpotShadowAtlas.OnFrameSubmitted();
			if (State->TrackGridCosts)
				State->GridCosts.CameraTriangles = State->Metrics.CameraIndexedTriangles -
												   State->GridCosts.CameraTriangles;
			++State->Metrics.FramesSubmitted;
			if (Publication->FullResync) ++State->Metrics.FullResyncs;
		};
		if (State->Options.WaitForGpuCompletion || CapturePixel) {
			const auto SubmitStart = Clock::now();
			auto *Fence = SDL_SubmitGPUCommandBufferAndAcquireFence(Frame.Commands);
			State->Metrics.LastGpuSubmitNanoseconds = Nanoseconds(Clock::now() - SubmitStart);
			State->Metrics.LastSubmissionNanoseconds = Nanoseconds(Clock::now() - SubmissionStart);
			if (!Fence) {
				if (State->TemporalPolicyActive) State->Temporal.Abort();
				if (State->InstanceResources) State->InstanceResources->OnFrameAborted();
				State->Viewports.OnFrameAborted();
				for (auto &Pass : State->RenderPasses) Pass->OnFrameAborted();
				throw std::runtime_error(std::format("Failed to submit SDL GPU frame: {}", SDL_GetError()));
			}
			CommitFrame();
			const auto WaitStart = Clock::now();
			if (!SDL_WaitForGPUFences(State->Gpu, true, &Fence, 1)) {
				SDL_ReleaseGPUFence(State->Gpu, Fence);
				ResetTemporalHistory();
				throw std::runtime_error(std::format("Failed to wait for SDL GPU frame: {}", SDL_GetError()));
			}
			State->Metrics.LastGpuCompletionWaitNanoseconds = Nanoseconds(Clock::now() - WaitStart);
			State->Metrics.GpuCompletionWaitNanoseconds += State->Metrics.LastGpuCompletionWaitNanoseconds;
			SDL_ReleaseGPUFence(State->Gpu, Fence);
			if (CapturePixel) {
				const auto *Bytes = static_cast<const std::uint8_t *>(SDL_MapGPUTransferBuffer(State->Gpu, State->PixelDownload, false));
				if (!Bytes) throw std::runtime_error(SDL_GetError());
				std::array<std::uint8_t, 3> Color{Bytes[0], Bytes[1], Bytes[2]};
				if (State->SwapchainFormat == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM ||
					State->SwapchainFormat == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB) std::swap(Color[0], Color[2]);
				SDL_UnmapGPUTransferBuffer(State->Gpu, State->PixelDownload);
				State->Options.PresentedPixel(Color);
			}
		} else {
			const auto SubmitStart = Clock::now();
			if (!SDL_SubmitGPUCommandBuffer(Frame.Commands)) {
				if (State->TemporalPolicyActive) State->Temporal.Abort();
				if (State->InstanceResources) State->InstanceResources->OnFrameAborted();
				State->Viewports.OnFrameAborted();
				for (auto &Pass : State->RenderPasses) Pass->OnFrameAborted();
				throw std::runtime_error(std::format("Failed to submit SDL GPU frame: {}", SDL_GetError()));
			}
			State->Metrics.LastGpuSubmitNanoseconds = Nanoseconds(Clock::now() - SubmitStart);
			State->Metrics.LastSubmissionNanoseconds = Nanoseconds(Clock::now() - SubmissionStart);
			CommitFrame();
		}
		State->Metrics.CpuSubmissionNanoseconds += State->Metrics.LastSubmissionNanoseconds;
	}

	PlayerSettingsCapabilities SDLRenderer::GetPlayerSettingsCapabilities() const {
		PlayerSettingsCapabilities Result;
		if (!State || !State->Gpu || !State->WindowClaimed || State->Options.Offscreen) return Result;
		Result.Available = Result.Windowed = Result.Borderless = Result.VSync = true;
		Result.RenderDistance = true;
		Result.RenderingEffects = Result.RenderQuality = true;
		Result.Antialiasing = State->HdrSceneEnabled && State->HdrSceneTexture;
		Result.ShadowQuality = SDL_GPUTextureSupportsFormat(State->Gpu, SDL_GPU_TEXTUREFORMAT_D32_FLOAT,
			SDL_GPU_TEXTURETYPE_2D_ARRAY, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER);
		Result.Immediate = SDL_WindowSupportsGPUPresentMode(State->Gpu, State->Window, SDL_GPU_PRESENTMODE_IMMEDIATE);
		Result.Mailbox = SDL_WindowSupportsGPUPresentMode(State->Gpu, State->Window, SDL_GPU_PRESENTMODE_MAILBOX);
		int Count = 0;
		auto *Displays = SDL_GetDisplays(&Count);
		if (!Displays) return Result;
		for (int Index = 0; Index < Count && Index < 32; ++Index) {
			const auto Id = Displays[Index];
			const auto *Mode = SDL_GetDesktopDisplayMode(Id);
			const auto *Name = SDL_GetDisplayName(Id);
			if (!Mode) continue;
			Result.Displays.push_back({Id, Name ? Name : "Display", static_cast<std::uint32_t>(Mode->w),
				static_cast<std::uint32_t>(Mode->h), Mode->refresh_rate});
			int ModeCount = 0;
			auto **Modes = SDL_GetFullscreenDisplayModes(Id, &ModeCount);
			Result.Exclusive = Result.Exclusive || (Modes && ModeCount > 0);
			SDL_free(Modes);
		}
		SDL_free(Displays);
		return Result;
	}

	PlayerDisplaySettings SDLRenderer::GetPlayerDisplaySettings() const {
		PlayerDisplaySettings Result;
		if (!State || !State->Window) return Result;
		int Width = 0, Height = 0;
		if (SDL_GetWindowSize(State->Window, &Width, &Height)) {
			Result.Width = static_cast<std::uint32_t>(std::max(0, Width));
			Result.Height = static_cast<std::uint32_t>(std::max(0, Height));
		}
		Result.DisplayId = SDL_GetDisplayForWindow(State->Window);
		if (SDL_GetWindowFlags(State->Window) & SDL_WINDOW_FULLSCREEN)
			Result.WindowMode = SDL_GetWindowFullscreenMode(State->Window) ? "Exclusive" : "Borderless";
		Result.PresentationMode = State->PresentMode == SDL_GPU_PRESENTMODE_IMMEDIATE ? "Immediate" :
			State->PresentMode == SDL_GPU_PRESENTMODE_MAILBOX ? "Mailbox" : "VSync";
		if (State->RequestedDisplay) {
			const auto &Requested = *State->RequestedDisplay;
			Result.Pending = Requested.WindowMode != Result.WindowMode ||
				(Requested.DisplayId && Requested.DisplayId != Result.DisplayId) ||
				(Requested.WindowMode != "Borderless" && (Requested.Width != Result.Width || Requested.Height != Result.Height));
		}
		return Result;
	}

	std::string SDLRenderer::ApplyPlayerDisplaySettings(const PlayerDisplaySettings &Settings) {
		const auto Capabilities = GetPlayerSettingsCapabilities();
		if (!Capabilities.Available) return "Unavailable";
		const auto PresentMode = Settings.PresentationMode == "VSync" ? SDL_GPU_PRESENTMODE_VSYNC :
			Settings.PresentationMode == "Immediate" ? SDL_GPU_PRESENTMODE_IMMEDIATE :
			Settings.PresentationMode == "Mailbox" ? SDL_GPU_PRESENTMODE_MAILBOX : SDL_GPUPresentMode(-1);
		if (!SDL_WindowSupportsGPUPresentMode(State->Gpu, State->Window, PresentMode)) return "UnsupportedPresentationMode";
		const auto Display = Settings.DisplayId ? Settings.DisplayId : SDL_GetDisplayForWindow(State->Window);
		if (std::ranges::none_of(Capabilities.Displays, [&](const auto &Info) { return Info.Id == Display; })) return "DisplayUnavailable";
		const SDL_DisplayMode *ExclusiveMode = nullptr;
		SDL_DisplayMode SelectedMode{};
		if (Settings.WindowMode == "Exclusive") {
			int Count = 0;
			auto **Modes = SDL_GetFullscreenDisplayModes(Display, &Count);
			for (int Index = 0; Modes && Index < Count; ++Index) {
				if (Modes[Index]->w == static_cast<int>(Settings.Width) && Modes[Index]->h == static_cast<int>(Settings.Height)) {
					SelectedMode = *Modes[Index];
					ExclusiveMode = &SelectedMode;
					break;
				}
			}
			SDL_free(Modes);
			if (!ExclusiveMode) return "UnsupportedDisplayMode";
		} else if (Settings.WindowMode != "Windowed" && Settings.WindowMode != "Borderless") return "InvalidWindowMode";
		if (Settings.Width < 320 || Settings.Width > 16384 || Settings.Height < 200 || Settings.Height > 16384) return "InvalidResolution";
		const auto Current = GetPlayerDisplaySettings();
		const bool WindowChanged = Current.WindowMode != Settings.WindowMode || Current.DisplayId != Display ||
			(Settings.WindowMode != "Borderless" && (Current.Width != Settings.Width || Current.Height != Settings.Height));
		// Validate every requested field before changing the platform. Platform
		// failures can still be partial: the public reply includes effective state.
		if (PresentMode != State->PresentMode) {
			if (!SDL_SetGPUSwapchainParameters(State->Gpu, State->Window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, PresentMode)) return "PresentationFailed";
			State->PresentMode = PresentMode;
		}
		if (WindowChanged) {
			if (!SDL_SetWindowFullscreen(State->Window, false)) return "WindowTransitionFailed";
			if (!SDL_SetWindowPosition(State->Window, SDL_WINDOWPOS_CENTERED_DISPLAY(Display), SDL_WINDOWPOS_CENTERED_DISPLAY(Display))) return "DisplayTransitionFailed";
			if (!SDL_SetWindowFullscreenMode(State->Window, ExclusiveMode)) return "DisplayTransitionFailed";
			if (Settings.WindowMode == "Windowed") {
				if (!SDL_RestoreWindow(State->Window) || !SDL_SetWindowSize(State->Window, Settings.Width, Settings.Height)) return "WindowTransitionFailed";
			} else if (!SDL_SetWindowFullscreen(State->Window, true)) return "WindowTransitionFailed";
		}
		State->RequestedDisplay = Settings;
		return {};
	}

	std::string SDLRenderer::GetEffectivePlayerAntialiasing() const {
		if (!State || !State->Gpu || !State->HdrSceneEnabled || !State->HdrSceneTexture) return "Off";
		return State->PlayerGraphics.Antialiasing == "TAA" && State->TemporalFallback ? "FXAA" : State->PlayerGraphics.Antialiasing;
	}

	void SDLRenderer::SetPlayerGraphicsSettings(const PlayerGraphicsSettings &Settings) {
		if (!State) throw std::logic_error("[Renderer:Quality] Renderer is not initialized");
		if (!IsValidRenderQuality(Settings.RenderQuality))
			throw std::invalid_argument("[Renderer:Quality] Invalid render quality");
		if (!IsValidPlayerEffects(Settings))
			throw std::invalid_argument("[Renderer:Quality] Invalid effect quality");
		if (!IsValidPlayerAntialiasing(Settings.Antialiasing))
			throw std::invalid_argument("[Renderer:Quality] Invalid antialiasing");
		if (Settings.Antialiasing != "Off" && (!State->HdrSceneEnabled || !State->HdrSceneTexture))
			throw std::invalid_argument("[Renderer:Quality] Antialiasing requires the supported HDR scene resolve");
		if (!IsValidPlayerShadowQuality(Settings.ShadowQuality))
			throw std::invalid_argument("[Renderer:Quality] Invalid shadow quality");
		if (!std::isfinite(Settings.RenderDistance) || (Settings.RenderDistance != 0 && (Settings.RenderDistance < 16 || Settings.RenderDistance > 100000)))
			throw std::invalid_argument("[Renderer:Quality] Invalid render distance");
		if (State->PlayerGraphics == Settings) return;
		if (State->PlayerGraphics.Antialiasing != Settings.Antialiasing) {
			ResetTemporalHistory();
			State->TemporalFallback = false;
			State->TemporalDepthAttempted = false;
		}
		const bool ShadowPolicyChanged = State->PlayerGraphics.ShadowQuality != Settings.ShadowQuality ||
			State->PlayerGraphics.RenderQuality != Settings.RenderQuality || State->PlayerGraphics.RenderDistance != Settings.RenderDistance ||
			GetPlayerEffectsQuality(State->PlayerGraphics).MaskMipmaps != GetPlayerEffectsQuality(Settings).MaskMipmaps;
		State->PlayerGraphics = Settings;
		if (ShadowPolicyChanged) { State->ShadowCache.Invalidate(); State->SpotShadowAtlas.Invalidate(); }
	}

	void SDLRenderer::Resize(int WidthValue, int HeightValue) {
		if (WidthValue < 1 || HeightValue < 1) return;
		if (!State || !State->Gpu || (!State->Options.Offscreen && !State->WindowClaimed))
			throw std::logic_error("Cannot resize an uninitialized SDLRenderer");
		const auto DepthInfo = GetSDLSceneDepthTargetInfo(State->Gpu,
			static_cast<std::uint32_t>(WidthValue), static_cast<std::uint32_t>(HeightValue));
		if (!State->Options.Offscreen && !SDL_SetGPUSwapchainParameters(
			State->Gpu, State->Window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, State->PresentMode
		)) throw std::runtime_error(std::format("Failed to configure renderer swapchain: {}", SDL_GetError()));
		SDL_GPUTexture *ReplacementColor = nullptr;
		if (State->Options.Offscreen || State->PixelDownload) {
			SDL_GPUTextureCreateInfo ColorInfo{
				.type = SDL_GPU_TEXTURETYPE_2D,
				.format = State->SwapchainFormat,
				.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
				.width = static_cast<std::uint32_t>(WidthValue),
				.height = static_cast<std::uint32_t>(HeightValue),
				.layer_count_or_depth = 1,
				.num_levels = 1,
			};
			ReplacementColor = SDL_CreateGPUTexture(State->Gpu, &ColorInfo);
			if (!ReplacementColor)
				throw std::runtime_error(std::format("Failed to create offscreen color target: {}", SDL_GetError()));
		}

		auto *ReplacementDepth = SDL_CreateGPUTexture(State->Gpu, &DepthInfo);
		if (!ReplacementDepth) {
			if (ReplacementColor) SDL_ReleaseGPUTexture(State->Gpu, ReplacementColor);
			throw std::runtime_error(std::format("Failed to create renderer depth target: {}", SDL_GetError()));
		}
		SDL_GPUTexture *ReplacementHdr = nullptr;
		if (State->HdrSceneEnabled) {
			ReplacementHdr = CreateSDLHdrScene(State->Gpu, static_cast<std::uint32_t>(WidthValue),
				static_cast<std::uint32_t>(HeightValue));
			if (!ReplacementHdr) {
				SDL_ReleaseGPUTexture(State->Gpu, ReplacementDepth);
				if (ReplacementColor) SDL_ReleaseGPUTexture(State->Gpu, ReplacementColor);
				throw std::runtime_error(std::format("[Renderer:HDR] Could not allocate scene color: {}", SDL_GetError()));
			}
		}
		if (State->ColorTexture) SDL_ReleaseGPUTexture(State->Gpu, State->ColorTexture);
		if (State->HdrSceneTexture) SDL_ReleaseGPUTexture(State->Gpu, State->HdrSceneTexture);
		if (State->DepthTexture) SDL_ReleaseGPUTexture(State->Gpu, State->DepthTexture);
		State->ColorTexture = ReplacementColor;
		State->HdrSceneTexture = ReplacementHdr;
		State->Metrics.HdrSceneBytes = ReplacementHdr ?
			static_cast<std::uint64_t>(WidthValue) * static_cast<std::uint64_t>(HeightValue) * 8u : 0;
		State->DepthTexture = ReplacementDepth;
		State->TemporalDepthSampleable = State->TemporalDepthAttempted = false;
		State->TemporalFallback = false;
		State->Metrics.TemporalDepthBytes = 0;
		ResetTemporalHistory();
		State->Width = WidthValue;
		State->Height = HeightValue;
	}

	std::string SDLRenderer::GetDriverName() const {
		if (!State || !State->Gpu) return "destroyed";
		const auto *Driver = SDL_GetGPUDeviceDriver(State->Gpu);
		return Driver ? Driver : "unknown";
	}

	SDLRendererDeviceInfo SDLRenderer::GetDeviceInfo() const {
		if (!State || !State->Gpu) return {"destroyed", "destroyed", "destroyed", "destroyed"};
		const auto Properties = SDL_GetGPUDeviceProperties(State->Gpu);
		return {
			SDL_GetStringProperty(Properties, SDL_PROP_GPU_DEVICE_NAME_STRING, "unknown"),
			SDL_GetStringProperty(Properties, SDL_PROP_GPU_DEVICE_DRIVER_NAME_STRING, "unknown"),
			SDL_GetStringProperty(Properties, SDL_PROP_GPU_DEVICE_DRIVER_VERSION_STRING, "unknown"),
			SDL_GetStringProperty(Properties, SDL_PROP_GPU_DEVICE_DRIVER_INFO_STRING, "unknown")
		};
	}

	std::uint64_t SDLRenderer::GetSubmittedFrames() const { return State->Metrics.FramesSubmitted; }

	RenderPreparedTextureInventory SDLRenderer::GetTextureInventory() const {
		return State && State->TextureResources ? State->TextureResources->GetReadyPreparedAccounting() : RenderPreparedTextureInventory{};
	}

	SDLRendererMeshInventory SDLRenderer::GetMeshInventory() const {
		SDLRendererMeshInventory Result;
		if (!State || !State->MeshResources) return Result;
		Result.LogicalStagingBytes = State->MeshResources->GridStagingBytes();
		std::unordered_map<std::uint64_t, std::vector<const RenderTerrainBlend *>> FieldGroups;
		const auto SameField = [](const RenderTerrainBlend &A, const RenderTerrainBlend &B) {
			return A.Palette == B.Palette &&
				A.MaterialExtent == B.MaterialExtent && A.MaterialSpacing == B.MaterialSpacing &&
				A.MaterialMode == B.MaterialMode && A.TransitionLayout == B.TransitionLayout &&
				A.TransitionViews == B.TransitionViews && A.TransitionAtlasY == B.TransitionAtlasY &&
				A.TransitionViewCount == B.TransitionViewCount &&
				(A.MaterialField == B.MaterialField || (A.MaterialField && B.MaterialField && *A.MaterialField == *B.MaterialField));
		};
		State->MeshResources->VisitOwnedMeshes([&](const SDLGpuMesh &Mesh) {
			const auto Value = Mesh.GetBackingAccounting();
			++Result.LocalMeshes;
			Result.OwnedVertexBytes += Value.OwnedVertexBytes;
			Result.OwnedVertexCapacityBytes += Value.OwnedVertexCapacityBytes;
			Result.OwnedIndexBytes += Value.OwnedIndexBytes;
			Result.OwnedIndexCapacityBytes += Value.OwnedIndexCapacityBytes;
			Result.ReferencedIndexBytes += Value.ReferencedIndexBytes;
			Result.ReferencedIndexCapacityBytes += Value.ReferencedIndexCapacityBytes;
			Result.LogicalVertexBufferBytes += Value.LogicalVertexBufferBytes;
			Result.LogicalIndexBufferBytes += Value.LogicalIndexBufferBytes;
			Result.LogicalStagingBytes += Value.LogicalUploadStagingBytes;
			Result.MaterialFieldUploads += Mesh.MaterialFieldUploads;
			Result.MaterialFieldUploadBytes += Mesh.MaterialFieldUploadBytes;
			if (Mesh.MaterialFieldSampler) ++Result.MaterialFieldSamplers;
			if (Mesh.MaterialFieldTexture && Mesh.TerrainBlend) {
				++Result.MaterialFieldTextures;
				const auto &Field = *Mesh.TerrainBlend;
				const auto Bytes = Field.MaterialField ? Field.MaterialField->size() : 1;
				Result.MaterialFieldBytes += Bytes;
				Result.MaterialFieldStagingBytes += Value.LogicalMaterialFieldStagingBytes;
				// Hash is only a diagnostic bucket; every hit requires exact bytes
				// and interpretation above. No digest establishes a reuse permit.
				std::uint64_t Hash = 14695981039346656037ull;
				if (Field.MaterialField) for (const auto Byte : *Field.MaterialField) { Hash ^= Byte; Hash *= 1099511628211ull; }
				else { Hash ^= 255u; Hash *= 1099511628211ull; }
				auto &Group = FieldGroups[Hash];
				if (std::ranges::none_of(Group, [&](const auto *Prior) { return SameField(Field, *Prior); })) {
					Group.push_back(&Field); ++Result.ExactMaterialFieldGroups;
					Result.ExactMaterialFieldBytes += Bytes;
				}
			}
		});
		return Result;
	}

	void SDLRenderer::VisitResourceBackings(const std::function<void(const void *, std::uint64_t, std::uint64_t, const char *)> &Visit) const {
		if (!State || !Visit || !State->MeshResources) return;
		if (State->TextureResources) State->TextureResources->VisitPreparedBackings(Visit);
		State->MeshResources->VisitOwnedMeshes([&](const SDLGpuMesh &Mesh) {
			if (Mesh.PublishedIndices32) Visit(Mesh.PublishedIndices32.get(), Mesh.PublishedIndices32->size()*sizeof(std::uint32_t),
				Mesh.PublishedIndices32->capacity()*sizeof(std::uint32_t), "BackendSharedMeshIndices32");
			if (Mesh.CompactIndices) Visit(Mesh.CompactIndices.get(), Mesh.CompactIndices->size()*sizeof(std::uint16_t),
				Mesh.CompactIndices->capacity()*sizeof(std::uint16_t), "BackendSharedMeshIndices16");
		});
	}

	bool SDLRenderer::SetGridRenderBudget(GridRenderBudget Value) noexcept {
		if (!Value.Valid() || !State || !State->MeshResources) return false;
		State->MeshResources->SetSharedUploadBytes(Value.SharedUploadBytes);
		return true;
	}

	SDLFrameCapacity SDLRenderer::GetFrameCapacity() const noexcept {
		if (!State || !State->Gpu) return {};
		const auto &M = State->Metrics;
		const auto &B = State->VisualUploadBudget;
		return {
			M.FramesSubmitted,
			M.FullResyncs,
			M.GridStagingBusy,
			// The full metrics snapshot obtains this cumulative counter from its owner.
			State->TextureResources ? State->TextureResources->GetDeferredMaterialViewUploads() : 0,
			M.LastGpuSubmitNanoseconds,
			M.LastGpuCompletionWaitNanoseconds,
			M.LastPresentationWaitNanoseconds,
			static_cast<std::uint32_t>(State->Width),
			static_cast<std::uint32_t>(State->Height),
			State->TextureResources && State->MeshResources && State->MeshResources->HasGridMeshes() &&
				!State->RequiresFullResync &&
				(!B.Enabled || (B.Resources && B.Bytes >= SDLVisualUploadBudget::MaximumBytes / 4 &&
								B.MipPixels >= SDLVisualUploadBudget::MaximumMipPixels / 4))
		};
	}

	void SDLRenderer::TrackGridFrameCosts(bool Enabled) noexcept {
		if (!State || State->TrackGridCosts == Enabled) return;
		State->TrackGridCosts = Enabled;
		if (State->MeshResources) State->MeshResources->TrackGridUploads(Enabled);
		State->GridCosts = {};
	}

	SDLGridFrameCosts SDLRenderer::GetGridFrameCosts() const noexcept {
		return State && State->TrackGridCosts ? State->GridCosts : SDLGridFrameCosts{};
	}

	SDLRendererMetrics SDLRenderer::GetMetrics() const {
		if (!State) return {};
		auto Metrics = State->Metrics;
		State->ShadowResources.UpdateMetrics(Metrics);
		if (State->TextureResources) {
			Metrics.MaterialViewBytes = State->TextureResources->GetMaterialViewBytes();
			Metrics.TerrainBlendPalettesReady = State->TextureResources->GetTerrainBlendReadyCount();
			Metrics.TerrainBlendPaletteBytes = State->TextureResources->GetTerrainBlendBytes();
			Metrics.TerrainBlendUnsupportedPalettes = State->TextureResources->GetTerrainBlendUnsupportedCount();
			Metrics.MaterialPreparationBytes = State->TextureResources->GetMaterialPreparationBytes();
			Metrics.LastOptionalVisualUploadBytes = State->VisualUploadBudget.Enabled ?
				SDLVisualUploadBudget::MaximumBytes - State->VisualUploadBudget.Bytes : 0;
			Metrics.LastOptionalVisualResources = State->VisualUploadBudget.Enabled ?
				SDLVisualUploadBudget::MaximumResources - State->VisualUploadBudget.Resources : 0;
			Metrics.LastOptionalVisualMipPixels = State->VisualUploadBudget.Enabled ?
				SDLVisualUploadBudget::MaximumMipPixels - State->VisualUploadBudget.MipPixels : 0;
			Metrics.MaterialSourceBytes = State->TextureResources->GetMaterialSourceBytes();
			Metrics.MaterialViewFallbacks = State->TextureResources->GetMaterialViewFallbacks();
			Metrics.MaterialUploadStagingBytes = State->TextureResources->GetMaterialUploadStagingBytes();
			Metrics.MaterialViewEvictions = State->TextureResources->GetMaterialViewEvictions();
			Metrics.DeferredMaterialViewUploads = State->TextureResources->GetDeferredMaterialViewUploads();
			Metrics.MaterialSourceEvictions = State->TextureResources->GetMaterialSourceEvictions();
			Metrics.MaterialSourceRehydrates = State->TextureResources->GetMaterialSourceRehydrates();
		}
		return Metrics;
	}

	void SDLRenderer::SetSolidShadowDepthExperimentForTesting(bool Enabled) {
		if (State) State->UseSolidShadowDepth = Enabled;
	}

	void SDLRenderer::InjectLegacyShadowAllocationFailureForTesting() {
		if (State) State->ShadowResources.InjectLegacyAllocationFailureForTesting();
	}

	void SDLRenderer::InjectPostShadowFailureForTesting() {
		if (State) State->PostShadowFailure = true;
	}

	bool SDLRenderer::HasCurrentGpuPoseForTesting(ObjectId Object, RenderPublicationId Publication, std::uint64_t Revision) const {
		if (!State || !State->SkinPalettes || !State->Metrics.FramesSubmitted ||
			State->Projection.GetLastPublicationId() != Publication) return false;
		const auto *Pose = State->Projection.GetAnimationPose(Object);
		if (!Pose || Pose->Mode != RenderAnimationSkinningMode::GpuPalette || Pose->PoseRevision != Revision ||
			!Pose->SourceMesh.IsValid() || Pose->PosedMesh.IsValid() || !Pose->Palette.Entries || Pose->Palette.Entries->empty()) return false;
		const auto Binding = State->SkinPalettes->Find(Object, Pose);
		return Binding.Buffer && Binding.GpuSkinned && Binding.PoseRevision == Revision;
	}

	RenderAnimationVisibilityFeedback SDLRenderer::GetAnimationVisibilityFeedback() const {
		if (!State) return {};
		return {
			State->VisibilityGeneration,
			State->VisibilityPublication,
			State->VisibilityComplete,
			State->VisibleAnimationObjects,
		};
	}

	void SDLRenderer::WaitForIdle() {
		if (!State || !State->Gpu) return;
		if (!SDL_WaitForGPUIdle(State->Gpu))
			throw std::runtime_error(std::format("Failed to wait for SDL GPU idle: {}", SDL_GetError()));
	}

	std::pair<std::uint32_t, std::uint32_t> SDLRenderer::GetViewportSize() const {
		if (!State) return {0, 0};
		return {static_cast<std::uint32_t>(State->Width), static_cast<std::uint32_t>(State->Height)};
	}
}
