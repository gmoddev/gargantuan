// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "gargantuan/render/RenderProjection.hpp"
#include "gargantuan/render/RenderPublication.hpp"
#include "gargantuan/render/RenderSnapshot.hpp"
#include "gargantuan/render/RenderResourceInventory.hpp"
#include "gargantuan/runtime/ObjectId.hpp"
#include "gargantuan/runtime/PlayerSettings.hpp"

#include <cstdint>
#include <chrono>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace gargantuan {
	class WorldRoot;
	struct SDLRendererMetrics;
	struct EditorViewportFrame {
		std::uint32_t Width = 0;
		std::uint32_t Height = 0;
		std::vector<std::uint8_t> RgbPixels;
		std::chrono::microseconds RenderSubmission{}, GpuReadbackWait{}, CpuExtraction{};
	};

	struct EditorViewportCaptureView {
		std::uint32_t Width = 0;
		std::uint32_t Height = 0;
		std::span<const std::uint8_t> BgraPixels;
		std::chrono::microseconds RenderSubmission{};
		std::chrono::microseconds GpuReadbackWait{};
		std::chrono::microseconds CpuExtraction{};
		std::chrono::microseconds Total{};
	};

	inline constexpr std::uint32_t EditorViewportPresentationSlots = 3;
	struct EditorViewportPresentationTicket {
		std::uint64_t Sequence = 0;
		std::uint32_t Slot = 0;
	};
	struct EditorViewportPresentationFrame {
		EditorViewportPresentationTicket Ticket;
		EditorViewportCaptureView Capture;
	};
	struct EditorViewportPresentationReadiness {
		bool Available = false;
		bool RequiresFullResync = false;
		std::uint32_t Pending = 0;
	};
	// Host durations and owned staging, not GPU timestamps or compositor latency.
	struct EditorViewportReadbackMetrics {
		std::uint64_t Submitted = 0, Completed = 0, SkippedBusy = 0, Dropped = 0, Cancelled = 0;
		std::uint64_t Pending = 0, PeakPending = 0, StagingBytes = 0, PeakStagingBytes = 0;
		std::uint64_t ColorDownloadBytes = 0;
		std::uint64_t LastCompletionLatencyUs = 0, LastFrameAgeUs = 0, OldestPendingAgeUs = 0, LastImageAgeUs = 0;
		std::uint64_t FencePolls = 0, SynchronousWaits = 0, SynchronousWaitUs = 0;
	};

	// Offline authoring/diagnostic readback, before exposure, tone mapping and GUI.
	// Depth is conventional device Z (clear=1). Never used by normal viewport draws.
	struct EditorViewportRadianceFrame {
		std::uint32_t Width = 0, Height = 0;
		std::vector<float> RgbaPixels;
		std::vector<float> DepthPixels;
	};

	struct EditorViewportPick {
		ObjectId Object;
		float Distance = 0.0f;
		std::optional<glm::ivec3> Cell;
		std::optional<glm::ivec3> LocalNormal;
	};

	struct EditorViewportVisualDiagnostics {
		bool BoundedPreparation = false;
		std::uint64_t TerrainBlendPalettesReady = 0;
		std::uint64_t TerrainBlendPaletteBytes = 0;
		std::uint64_t TerrainBlendUnsupportedPalettes = 0;
		std::uint64_t TerrainBlendDrawCalls = 0;
		std::uint64_t MaterialPreparationBytes = 0;
		std::uint64_t TerrainDraws = 0, BlockGridDraws = 0;
		std::uint64_t LogicalBlockGridInstances = 0, LogicalBlockGridMeshes = 0;
		std::uint64_t UploadedBytes = 0;
		RenderLogicalBlockGridCoverage LogicalCoverage;
		bool TerrainPublicationAvailable = false, TerrainPublicationComplete = false;
		std::uint64_t TerrainRequestedDraws = 0, TerrainChosenDraws = 0;
		RenderPreparedTextureInventory TextureResources;
		// Passes are recorded attempts; sequence commits only on GPU submission.
		// Image bytes are logical owned history, not aggregate physical VRAM.
		std::uint64_t TemporalPasses = 0, TemporalHistoryBytes = 0, TemporalSubmittedSequence = 0;
	};

	[[nodiscard]] std::optional<EditorViewportPick> PickEditorViewport(
		const RenderSnapshot &Snapshot,
		float X,
		float Y
	);
	[[nodiscard]] std::optional<EditorViewportPick> PickEditorViewport(
		const RenderProjection &Projection,
		float X,
		float Y,
		const WorldRoot *EditWorld = nullptr
	);

	class EditorViewportRenderer final {
	  public:
		EditorViewportRenderer(std::uint32_t Width, std::uint32_t Height, bool EnableHdrScene = true,
			bool EnableInstancing = false, bool EnableSceneEnvelope = false,
			bool UseContiguousInstancing = false);
		~EditorViewportRenderer();

		EditorViewportRenderer(const EditorViewportRenderer &) = delete;
		EditorViewportRenderer &operator=(const EditorViewportRenderer &) = delete;

		void Resize(std::uint32_t Width, std::uint32_t Height);
		// Existing owner calls this for scene/project/Play epoch replacement.
		// Image-delivery cancellation and ordinary full recovery are separate.
		void ResetTemporalHistory();
		// Local preview policy. Does not edit the authoring document or schema.
		void SetEffectsQuality(const RenderEffectsQuality &Quality);
		// Optional capture policy: the seven effects plus AA/shadows. Fog and
		// RenderDistance retain their defaults. A change requires a full publication.
		void SetGraphicsQuality(std::optional<PlayerGraphicsSettings> Quality);
		[[nodiscard]] std::string GetEffectiveAntialiasing() const;
		[[nodiscard]] std::string GetEffectiveShadowQuality() const;
		void ApplyPublication(RenderPublicationPtr Publication);
		// Optional images never wait for a GPU fence. A busy ring skips native
		// publication/resource work and requires a fresh full publication to resume.
		// The host still consumes ordered semantic deltas in its CPU projection.
		// Consume returned pixels
		// before the next capture/completion query; the renderer owns their storage.
		[[nodiscard]] std::optional<EditorViewportPresentationTicket> TrySubmitPresentation(RenderPublicationPtr Publication);
		[[nodiscard]] EditorViewportPresentationReadiness GetPresentationReadiness() const;
		[[nodiscard]] std::optional<EditorViewportPresentationFrame> TakeLatestPresentation();
		// Cancellation suppresses publication; submitted storage retires at its fence.
		void CancelPresentations();
		[[nodiscard]] EditorViewportReadbackMetrics GetReadbackMetrics() const;
		[[nodiscard]] EditorViewportCaptureView CaptureBgra(RenderPublicationPtr Publication);
		[[nodiscard]] EditorViewportFrame Capture(RenderPublicationPtr Publication);
		// Bounded to 256x256; requires the native half-float HDR scene path.
		// Explicit unjittered diagnostic; resets TAA before/after, not a TAA image.
		[[nodiscard]] EditorViewportRadianceFrame CaptureRadiance(RenderPublicationPtr Publication);
		[[nodiscard]] bool UsesHdrScene() const;
		[[nodiscard]] bool UsesNativeBgra() const;
		[[nodiscard]] const char *GetGpuBackend() const;
		[[nodiscard]] const char *GetGpuAdapter() const;
		[[nodiscard]] EditorViewportVisualDiagnostics GetVisualDiagnostics() const;
		[[nodiscard]] std::optional<EditorViewportPick> Pick(float X, float Y) const;

	  private:
		friend struct EditorViewportRendererTestAccess;
		void SetCompactTraversalForTesting(bool Enabled);
		void SetVisibilityModeForTesting(RenderVisibilityMode Mode);
		[[nodiscard]] std::uint64_t GetCompactTraversalRebuildsForTesting() const;
		void SetSolidShadowDepthExperimentForTesting(bool Enabled);
		void SetShadowVisibilityIndexForTesting(bool Enabled);
		void InjectPaletteUploadFailureForTesting();
		void InjectPostShadowFailureForTesting();
		void InjectLegacyShadowAllocationFailureForTesting();
		void InjectPostSkyFailureForTesting();
		void InjectPostResolveFailureForTesting();
		void InjectTemporalDepthFailureForTesting();
		[[nodiscard]] glm::vec2 GetTemporalJitterForTesting() const;
		[[nodiscard]] std::uint64_t GetTemporalMaterialGenerationForTesting() const;
		void InjectRadianceFailureForTesting(std::uint32_t Stage);
		[[nodiscard]] SDLRendererMetrics GetMetricsForTesting() const;
		void SubmitReadback(RenderPublicationPtr Publication, std::uint32_t Slot, bool DownloadBgra = true);
		[[nodiscard]] EditorViewportCaptureView ExtractReadback(std::uint32_t Slot);
		struct Backend;
		std::unique_ptr<Backend> State;
	};
}
