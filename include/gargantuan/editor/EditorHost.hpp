// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/editor/LatestFrameMailbox.hpp"
#include "gargantuan/editor/PlaySession.hpp"
#include "gargantuan/editor/SharedFrameRing.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"

#include <array>
#include <cstddef>
#include <chrono>
#include <functional>
#include <istream>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>

namespace gargantuan {
	class SemanticSpatialResolver;
	class Workspace;
	inline constexpr std::uint32_t EditorHostProtocolVersion = 1;
	inline constexpr std::uint32_t EditorHostPropertyBatchVersion = 1;
	inline constexpr std::size_t EditorHostMaximumTeamAuthors = 8;
	inline constexpr std::size_t EditorHostMaximumRequestBytes = 1024 * 1024;
	inline constexpr std::size_t EditorHostMaximumResponseBytes = 8 * 1024 * 1024;
	inline constexpr std::uint32_t EditorHostMaximumViewportWidth = 3840;
	inline constexpr std::uint32_t EditorHostMaximumViewportHeight = 2160;
	inline constexpr std::uint64_t EditorHostMaximumViewportPixels = 3840ull * 2160ull;
	inline constexpr std::string_view EditorHostResponsePrefix = "GARGANTUAN_EDITOR/1 ";

	struct EditorNodeDevelopmentPersistence final {
		ProjectId Project;
		std::filesystem::path ProjectRoot;
		std::function<std::shared_ptr<IPersistenceProvider>()> Admit;
	};

	class EditorHost {
	  public:
		explicit EditorHost(std::string sessionToken);
		EditorHost(std::string sessionToken, bool AudioEnabled,
			std::optional<EditorNodeDevelopmentPersistence> NodeDevelopment = std::nullopt);
		EditorHost(std::string sessionToken, ScriptSecurityContext studioSecurity);
		~EditorHost();

		[[nodiscard]] std::string HandleRequest(std::string_view request);
		int Run(std::istream &input, std::ostream &output, std::function<void()> ProcessObserver = {});
		void PumpPlaySessionForTesting();
		void PumpViewportPresentationForTesting();
		void SetPersistenceCheckpointForTesting(std::function<void()> checkpoint) {
			PersistenceCheckpointForTesting = std::move(checkpoint);
		}
		void SetViewportPresentationCheckpointForTesting(std::function<void(std::string_view)> Checkpoint) {
			ViewportPresentationCheckpointForTesting = std::move(Checkpoint);
		}
		void SetViewportEditImageLimitForTesting(std::uint32_t Limit);
		void SetViewportCaptureForTesting(
			std::function<EditorViewportCaptureView(RenderPublicationPtr)> Capture,
			std::function<void(RenderPublicationPtr)> Apply = {}
		) {
			ViewportCaptureForTesting = std::move(Capture);
			ViewportApplyForTesting = std::move(Apply);
		}
		void SetViewportAsyncForTesting(
			std::function<std::optional<EditorViewportPresentationTicket>(RenderPublicationPtr)> Submit,
			std::function<std::optional<EditorViewportPresentationFrame>()> Complete,
			std::function<void()> Cancel,
			std::function<void(RenderPublicationPtr)> Apply = {},
			std::function<EditorViewportPresentationReadiness()> Readiness = {}
		) {
			ViewportSubmitForTesting = std::move(Submit);
			ViewportCompleteForTesting = std::move(Complete);
			ViewportCancelForTesting = std::move(Cancel);
			ViewportApplyForTesting = std::move(Apply);
			ViewportReadinessForTesting = std::move(Readiness);
		}

	  private:
		struct PackageJob;
		struct AnimationPreviewJob;
		struct GuiPreviewState;
		struct GridClipboardState;
		std::unique_ptr<GridClipboardState> GridClipboard;
		struct TerrainAuthoringState;
		std::unique_ptr<TerrainAuthoringState> TerrainAuthoring;
		std::unique_ptr<AnimationPreviewJob> ActiveAnimationPreview;
		std::uint64_t NextAnimationPreviewId = 1;
		std::string SessionToken;
		static constexpr std::uint64_t TransactionOwner = 1;
		std::unique_ptr<DiskFilesystem> Filesystem;
		std::optional<Project> CurrentProject;
		std::shared_ptr<DataModel> World;
		std::uint64_t PersistedRevision = 0;
		std::optional<std::string> ActivePreRunSource;
		std::uint64_t ActivePreRunSchemaGeneration = 0;
		std::function<void()> PersistenceCheckpointForTesting;
		std::function<void(std::string_view)> ViewportPresentationCheckpointForTesting;
		std::function<EditorViewportCaptureView(RenderPublicationPtr)> ViewportCaptureForTesting;
		std::function<void(RenderPublicationPtr)> ViewportApplyForTesting;
		std::function<std::optional<EditorViewportPresentationTicket>(RenderPublicationPtr)> ViewportSubmitForTesting;
		std::function<std::optional<EditorViewportPresentationFrame>()> ViewportCompleteForTesting;
		std::function<void()> ViewportCancelForTesting;
		std::function<EditorViewportPresentationReadiness()> ViewportReadinessForTesting;
		std::optional<ChangeCursor> Cursor;
		std::array<std::optional<ChangeCursor>, EditorHostMaximumTeamAuthors> TeamCursors{};
		MutationGateway Mutations;
		ScriptSecurityContext StudioSecurity = ScriptSecurityContext::StudioCoreUi();
		bool AudioEnabled = false;
		std::optional<EditorNodeDevelopmentPersistence> NodeDevelopment;
		std::optional<RenderCameraInput> ViewportCamera;
		std::unique_ptr<RenderPublisher> ViewportPublisher = std::make_unique<RenderPublisher>();
		std::shared_ptr<SemanticSpatialResolver> ViewportSpatial;
		std::unique_ptr<GuiPreviewState> GuiPreview;
		std::vector<RenderTextureRemove> RetiredGuiPreviewTextures;
		bool GuiPreviewFramePublished = false;
		std::uint64_t NextGuiPreviewPlacementGeneration = 1;
		RenderPublicationPtr LastViewportPublication;
		std::shared_ptr<const terrain::RenderState> DefaultViewportTerrain;
		RenderProjection ViewportProjection;
		std::unique_ptr<EditorViewportRenderer> ViewportRenderer;
		PlayerGraphicsSettings ViewportEffectsSettings;
		std::optional<PlayerGraphicsSettings> ViewportGraphicsSettings;
		std::unique_ptr<SharedFrameRing> ViewportFrameRing;
		std::unique_ptr<LatestFrameMailbox> ViewportLatestFrameMailbox;
		std::uint32_t ViewportWidth = 0;
		std::uint32_t ViewportHeight = 0;
		std::uint64_t ViewportFrameNumber = 0;
		struct EditViewportSource {
			ObjectId Domain;
			std::uint64_t Activation = 0, WorldRevision = 0;
		};
		EditViewportSource LastEditViewportSource;
		struct PendingViewportFrame;
		std::array<std::unique_ptr<PendingViewportFrame>, EditorViewportPresentationSlots> PendingViewportFrames;
		struct PresentedEditFrame {
			std::uint64_t Sequence = 0, Generation = 0, CameraRevision = 0;
			EditViewportSource Source;
		};
		// A small history tolerates the normal lag between compositor admission and a pointer press.
		std::array<PresentedEditFrame, 32> PresentedEditFrames{};
		std::uint64_t PresentedEditEpoch = 0;
		std::uint64_t ViewportGeneration = 1;
		std::uint64_t ViewportCameraRevision = 0;
		std::uint64_t ViewportProducedFrames = 0;
		std::uint64_t ViewportPresentationFailures = 0;
		std::uint64_t ViewportResizeCount = 0;
		std::uint64_t ViewportLastRenderSubmissionUs = 0;
		std::uint64_t ViewportLastGpuReadbackUs = 0;
		std::uint64_t ViewportLastCpuExtractionUs = 0;
		std::uint64_t ViewportLastPlaySessionId = 0;
		std::uint64_t ViewportLastCameraRevision = 0;
		std::uint64_t ViewportLastSourceRevision = 0;
		LatestFrameMailboxLayout::Mode ViewportLastMode = LatestFrameMailboxLayout::Mode::Edit;
		std::string ViewportLastFailure;
		std::string ViewportMostRecentFailure;
		bool ViewportPresentationActive = false;
		bool ViewportNativeResyncRequested = false;
		std::uint32_t ViewportEditImageLimit = 1;
		std::chrono::steady_clock::time_point NextViewportFrame{};
		std::chrono::steady_clock::time_point NextPlayStep{};
		std::chrono::microseconds ViewportFrameInterval{6944};
		std::unique_ptr<PlaySession> ActivePlaySession;
		PlaySessionId LastPlaySessionId;
		PlaySessionState LastPlaySessionState = PlaySessionState::Stopped;
		std::uint64_t NextPlaySessionId = 1;
		std::unique_ptr<PackageJob> ActivePackageJob;
		std::uint64_t NextPackageJobId = 1;

		void AdvanceViewportGeneration();
		void RetirePresentedEditFrames(bool CancelImages = true);
		bool HasNodeDevelopmentPersistence() const;
		bool MatchesNodeDevelopmentProject(const std::optional<Project> &Candidate) const;
		void ResetAuthoringCursors();
		void ResetViewportSpatial();
		void ResetEditorViewportDocument();
		void StepViewportSpatial();
		void ResetGuiPreview();
		void PublishEditViewport(Workspace &WorkspaceService, const RenderCameraInput &Camera);
		void RecordGuiPreviewFrame(std::uint64_t FrameNumber);
		void EnsureViewportRenderer();
		void ConsumePlayRenderPublications(EditorViewportRenderer *Renderer);
		void CompleteViewportPresentation();
		void PublishViewportPresentation(const EditorViewportCaptureView &Capture, const PendingViewportFrame &Pending);
		void PumpTerrainAuthoring();
		void PumpPlaySession();
		void PumpViewportPresentation();
	};
}
