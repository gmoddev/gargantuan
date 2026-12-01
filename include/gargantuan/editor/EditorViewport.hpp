// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "gargantuan/render/RenderProjection.hpp"
#include "gargantuan/render/RenderPublication.hpp"
#include "gargantuan/render/RenderSnapshot.hpp"
#include "gargantuan/runtime/ObjectId.hpp"

#include <cstdint>
#include <chrono>
#include <memory>
#include <optional>
#include <span>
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
		void ApplyPublication(RenderPublicationPtr Publication);
		[[nodiscard]] EditorViewportCaptureView CaptureBgra(RenderPublicationPtr Publication);
		[[nodiscard]] EditorViewportFrame Capture(RenderPublicationPtr Publication);
		[[nodiscard]] bool UsesHdrScene() const;
		[[nodiscard]] bool UsesNativeBgra() const;
		[[nodiscard]] const char *GetGpuBackend() const;
		[[nodiscard]] const char *GetGpuAdapter() const;
		[[nodiscard]] EditorViewportVisualDiagnostics GetVisualDiagnostics() const;
		[[nodiscard]] std::optional<EditorViewportPick> Pick(float X, float Y) const;

	  private:
		friend struct EditorViewportRendererTestAccess;
		void SetSolidShadowDepthExperimentForTesting(bool Enabled);
		void InjectPaletteUploadFailureForTesting();
		void InjectPostShadowFailureForTesting();
		void InjectPostSkyFailureForTesting();
		[[nodiscard]] SDLRendererMetrics GetMetricsForTesting() const;
		struct Backend;
		std::unique_ptr<Backend> State;
	};
}
