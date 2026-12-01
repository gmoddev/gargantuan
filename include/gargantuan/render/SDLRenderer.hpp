// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "gargantuan/render/Renderer.hpp"
#include "gargantuan/runtime/PlayerSettings.hpp"

#include <memory>
#include <array>
#include <functional>
#include <cstdint>
#include <string>

namespace gargantuan {
	struct SDLRendererOptions {
		bool Offscreen = false;
		bool WaitForGpuCompletion = false;
		bool DebugDevice = true;
		std::uint32_t InjectPaletteUploadFailures = 0;
		std::uint32_t InjectShaderCreationFailures = 0;
		std::uint32_t InjectPipelineCreationFailures = 0;
		bool EnableHdrScene = true;
		bool EnableOpaqueGrouping = true;
		bool ProfileDetailed = false;
		bool UseCompactTraversal = false;
		bool EnableInstancing = false;
		bool EnableSceneEnvelope = false;
		bool UseContiguousInstancing = false;
		// Qualification callback for the pixel at (24,24) of the image submitted
		// to a real swapchain. Enabling it adds a transfer and GPU fence.
		std::function<void(std::array<std::uint8_t, 3>)> PresentedPixel;
	};

	struct SDLRendererMetrics {
		std::uint64_t FramesSubmitted = 0;
		std::uint64_t FullResyncs = 0;
		std::uint64_t VertexBufferCreations = 0;
		std::uint64_t IndexBufferCreations = 0;
		std::uint64_t TransferBufferCreations = 0;
		std::uint64_t BufferReallocations = 0;
		std::uint64_t BufferCycleRequests = 0;
		std::uint64_t TextureCreations = 0;
		std::uint64_t TextureUpdates = 0;
		std::uint64_t TextureReleases = 0;
		std::uint64_t UploadOperations = 0;
		std::uint64_t UploadedBytes = 0;
		std::uint64_t DrawCalls = 0;
		std::uint64_t UiBatches = 0;
		std::uint64_t ViewportRenders = 0;
		std::uint64_t ViewportFailures = 0;
		std::uint64_t ViewportTargetAllocations = 0;
		std::uint64_t ViewportTargetReleases = 0;
		std::uint64_t ViewportTargetBytes = 0;
		std::uint64_t CpuViewportNanoseconds = 0;
		std::uint64_t ScissorChanges = 0;
		std::uint64_t PipelineSwitches = 0;
		std::uint64_t PipelineCreations = 0;
		std::uint64_t ShaderCreations = 0;
		std::uint64_t EnvironmentApplications = 0;
		std::uint64_t SkyDraws = 0;
		std::uint64_t GpuSkinningRigs = 0;
		std::uint64_t CpuFallbackRigs = 0;
		std::uint64_t PaletteBufferCreations = 0;
		std::uint64_t PaletteTransferBufferCreations = 0;
		std::uint64_t PaletteUploads = 0;
		std::uint64_t PaletteUploadBytes = 0;
		std::uint64_t PaletteResourceReleases = 0;
		std::uint64_t PaletteScratchAllocations = 0;
		std::uint64_t FallbackTransitions = 0;
		std::uint64_t StalePoseDrops = 0;
		std::uint64_t SkinnedSourceResourceCreations = 0;
		std::uint64_t CpuSkinnedVertexUploads = 0;
		std::uint64_t MainShadowPoseMismatches = 0;
		std::uint64_t ShadowPoseChecks = 0;
		std::uint64_t CpuProjectionNanoseconds = 0;
		std::uint64_t CpuVisibilityNanoseconds = 0;
		std::uint64_t CpuMeshTransferNanoseconds = 0;
		std::uint64_t CpuTextureTransferNanoseconds = 0;
		std::uint64_t CpuUiPreparationNanoseconds = 0;
		std::uint64_t CpuSubmissionNanoseconds = 0;
		std::uint64_t GpuCompletionWaitNanoseconds = 0;
		std::uint64_t LastProjectionNanoseconds = 0;
		std::uint64_t LastVisibilityNanoseconds = 0;
		std::uint64_t LastMeshTransferNanoseconds = 0;
		std::uint64_t LastTextureTransferNanoseconds = 0;
		std::uint64_t LastUiPreparationNanoseconds = 0;
		std::uint64_t LastSubmissionNanoseconds = 0;
		std::uint64_t LastGpuCompletionWaitNanoseconds = 0;
		std::uint64_t LastPresentationWaitNanoseconds = 0;
		// Inclusive CPU recording phases. These are host clocks, never GPU timestamps.
		std::uint64_t LastShadowClassificationNanoseconds = 0;
		std::uint64_t LastProjectionValidationNanoseconds = 0;
		std::uint64_t LastProjectionMutationNanoseconds = 0;
		std::uint64_t LastMeshApplicationNanoseconds = 0;
		std::uint64_t LastPaletteApplicationNanoseconds = 0;
		std::uint64_t LastCommandAcquireNanoseconds = 0;
		std::uint64_t LastShadowRecordingNanoseconds = 0;
		std::uint64_t LastSkyRecordingNanoseconds = 0;
		std::uint64_t LastOpaqueRecordingNanoseconds = 0;
		std::uint64_t LastResolveRecordingNanoseconds = 0;
		std::uint64_t LastGuiRecordingNanoseconds = 0;
		std::uint64_t LastGpuSubmitNanoseconds = 0;
		std::uint64_t LastInstanceApplicationNanoseconds = 0;
		std::uint64_t LastInstanceUploadNanoseconds = 0;
		std::uint64_t LastInstancePreparationNanoseconds = 0;
		std::uint64_t LastInstanceTraversalNanoseconds = 0;
		std::uint64_t LastInstanceCandidateNanoseconds = 0;
		std::uint64_t LastInstanceVisibleUploadNanoseconds = 0;
		// ProfileDetailed samples one of every 128 candidate records. These
		// timings are sampled host work, not whole-frame phase durations.
		std::uint64_t LastInstanceSampleSourceNanoseconds = 0;
		std::uint64_t LastInstanceSampleCullNanoseconds = 0;
		std::uint64_t LastInstanceSampleEligibilityNanoseconds = 0;
		std::uint64_t LastInstanceSampleSlotNanoseconds = 0;
		std::uint64_t LastInstanceSampleBatchNanoseconds = 0;
		std::uint64_t InstanceSampleObjects = 0;
		std::uint64_t InstanceSampleCullTests = 0;
		std::uint64_t InstanceSampleEligibilityChecks = 0;
		std::uint64_t InstanceSampleSlotLookups = 0;
		std::uint64_t InstanceSampleBatchAdmissions = 0;
		// Fine timings are populated only with ProfileDetailed; clock overhead is
		// intentionally excluded from normal performance qualification.
		std::uint64_t LastCameraTraversalNanoseconds = 0;
		std::uint64_t LastCameraCullNanoseconds = 0;
		std::uint64_t LastCameraResidencyNanoseconds = 0;
		std::uint64_t LastOpaqueGroupingNanoseconds = 0;
		std::uint64_t LastWorldDrawRecordingNanoseconds = 0;
		std::uint64_t LastTransparentNanoseconds = 0;
		std::uint64_t CameraVisitedObjects = 0;
		std::uint64_t CameraHiddenObjects = 0;
		std::uint64_t CameraFrustumTests = 0;
		std::uint64_t CameraMeshLookups = 0;
		std::uint64_t WorldPrimitiveDraws = 0;
		std::uint64_t CameraCulledObjects = 0;
		std::uint64_t EnvelopeRejections = 0;
		std::uint64_t EnvelopeBuildNanoseconds = 0;
		std::uint64_t EnvelopeRebuilds = 0;
		std::uint64_t WorldGeometryBindings = 0;
		std::uint64_t WorldMaterialBindings = 0;
		std::uint64_t InstancedDrawCalls = 0;
		std::uint64_t ContiguousInstancedDrawCalls = 0;
		std::uint64_t MaximumInstancedBatchSize = 0;
		std::uint64_t InstancedObjects = 0;
		std::uint64_t InstanceUploadBytes = 0;
		std::uint64_t VisibleIndexUploadBytes = 0;
		std::uint64_t HdrSceneBytes = 0;
		std::uint64_t SceneResolveDraws = 0;
		std::uint64_t WorldAntialiasingDraws = 0;
		std::uint64_t IblBuilds = 0;
		std::uint64_t IblCacheHits = 0;
		std::uint64_t IblPreprocessPasses = 0;
		std::uint64_t IblLastPrepareNanoseconds = 0;
		std::uint64_t OpaqueGroupingCandidates = 0;
		std::uint64_t OpaqueGroupedObjects = 0;
		std::uint64_t OpaqueGroupingUnprovenBounds = 0;
		std::uint64_t OpaqueGroupingConflictBarriers = 0;
		std::uint64_t OpaqueGroupingBudgetBarriers = 0;
		std::uint64_t OpaqueGroupingPairTests = 0;
		std::uint64_t OpaqueGroupingDepthProofs = 0;
		std::uint64_t VisibleLocalLights = 0;
		std::uint64_t OverBudgetLightTiles = 0;
		std::uint64_t DroppedLightTileIndices = 0;
		std::uint64_t LocalLightUploadBytes = 0;
		std::uint64_t LastLocalLightGridNanoseconds = 0;
		std::uint64_t MaterialViewBytes = 0;
		std::uint64_t TerrainBlendDrawCalls = 0;
		std::uint64_t GeometryVariantDrawCalls = 0;
		std::uint64_t TerrainBlendPalettesReady = 0;
		std::uint64_t TerrainBlendPaletteBytes = 0;
		std::uint64_t TerrainBlendUnsupportedPalettes = 0;
		std::uint64_t MaterialPreparationBytes = 0;
		std::uint64_t LastOptionalVisualUploadBytes = 0;
		std::uint64_t LastOptionalVisualResources = 0;
		std::uint64_t LastOptionalVisualMipPixels = 0;
		std::uint64_t MaterialSourceBytes = 0;
		std::uint64_t MaterialViewFallbacks = 0;
		std::uint64_t MaterialUploadStagingBytes = 0;
		std::uint64_t ShadowMapBuilds = 0;
		std::uint64_t ShadowCacheHits = 0;
		std::uint64_t ShadowMapPasses = 0;
		std::uint64_t ShadowCasterDraws = 0;
		std::uint64_t SolidShadowCasterDraws = 0;
		std::uint64_t ResidentReflectionProbes = 0;
		std::uint64_t ProbeArrayBytes = 0;
		std::uint64_t ProbeUploadBytes = 0;
		std::uint64_t ProbeUpdates = 0;
		std::uint64_t ProbePreprocessBuilds = 0;
		std::uint64_t LastProbePreparationNanoseconds = 0;
		std::uint64_t MaterialViewEvictions = 0;
		std::uint64_t DeferredMaterialViewUploads = 0;
		std::uint64_t MaterialSourceEvictions = 0;
		std::uint64_t MaterialSourceRehydrates = 0;
	};

	class SDLRenderer final : public BaseRenderer, public PlayerDisplayProvider {
	  public:
		explicit SDLRenderer(const Vector2 &ViewportSize);
		SDLRenderer(const Vector2 &ViewportSize, SDLRendererOptions Options);
		~SDLRenderer() override;

		using BaseRenderer::Draw;
		void Draw(RenderPublicationPtr Publication) override;
		// Consume every incremental publication even between capped presentations.
		void Draw(RenderPublicationPtr Publication, bool Present);
		[[nodiscard]] PlayerSettingsCapabilities GetPlayerSettingsCapabilities() const override;
		[[nodiscard]] PlayerDisplaySettings GetPlayerDisplaySettings() const override;
		[[nodiscard]] std::string GetEffectivePlayerAntialiasing() const override;
		std::string ApplyPlayerDisplaySettings(const PlayerDisplaySettings &Settings) override;
		void SetPlayerGraphicsSettings(const PlayerGraphicsSettings &Settings);
		void Resize(int WidthValue, int HeightValue) override;
		void Destroy() override;
		[[nodiscard]] RendererCapabilities GetCapabilities() const override { return {true, true}; }
		[[nodiscard]] RenderAnimationVisibilityFeedback GetAnimationVisibilityFeedback() const override;
		[[nodiscard]] std::string GetDriverName() const;
		[[nodiscard]] std::uint64_t GetSubmittedFrames() const;
		[[nodiscard]] SDLRendererMetrics GetMetrics() const;
		void WaitForIdle();
		[[nodiscard]] std::pair<std::uint32_t, std::uint32_t> GetViewportSize() const override;

	  private:
		friend struct SDLRendererTestAccess;
		void SetSolidShadowDepthExperimentForTesting(bool Enabled);
		struct Backend;
		std::unique_ptr<Backend> State;
	};
}
