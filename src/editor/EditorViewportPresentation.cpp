// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorViewportPresentation.hpp"

#include "editor/EditorHostSchedule.hpp"
#include "gargantuan/render/PlayerEffectsQuality.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "terrain/ThroughputTrace.hpp"

#include <limits>
#include <stdexcept>

namespace gargantuan {
	using editor_detail::MaximumGuiPreviewFrames;

	void EditorHost::RetirePresentedEditFrames(bool CancelImages) {
		PresentationState->RetirePicks();
		if (!CancelImages) return;
		if (ViewportRenderer) ViewportRenderer->CancelPresentations();
		if (ViewportCancelForTesting) ViewportCancelForTesting();
		PresentationState->Cancel();
	}

	void EditorHost::AdvanceViewportGeneration() {
		if (ViewportRenderer) ViewportRenderer->ResetTemporalHistory();
		if (GuiPreview) GuiPreview->DisplayedFrames.clear();
		RetirePresentedEditFrames();
		ViewportGeneration = ViewportGeneration == std::numeric_limits<std::uint64_t>::max()
			? 1 : ViewportGeneration + 1;
		ViewportFrameNumber = 0;
		PresentationState->ResetIdentity();
		LastViewportPublication.reset();
		ViewportProjection.Clear();
		ViewportPublisher->RequestFullResync();
		if (ActivePlaySession && ActivePlaySession->GetState() == PlaySessionState::Running)
			ActivePlaySession->RequestRenderFullResync();
		Schedule->RequestViewport(std::chrono::steady_clock::now());
	}

	void EditorHost::EnsureViewportRenderer() {
		if (ViewportRenderer) return;
		auto Candidate = std::make_unique<EditorViewportRenderer>(ViewportWidth, ViewportHeight);
		Candidate->SetEffectsQuality(GetPlayerEffectsQuality(ViewportEffectsSettings));
		Candidate->SetGraphicsQuality(ViewportGraphicsSettings);
		ViewportRenderer = std::move(Candidate);
		if (!ActivePlaySession || ActivePlaySession->GetState() != PlaySessionState::Running) {
			ViewportPublisher->RequestFullResync();
			return;
		}
		// A CPU-only consumer may have advanced past the full publication before
		// native capture was enabled. A new native renderer cannot start mid-chain.
		if (ViewportProjection.GetLastPublicationId() != InvalidRenderPublicationId) {
			LastViewportPublication.reset();
			ViewportProjection.Clear();
			ActivePlaySession->RequestRenderFullResync();
		}
	}

	void EditorHost::ConsumePlayRenderPublications(EditorViewportRenderer *Renderer) {
		terrain::trace::Scope Trace("HostConsumePlayPublications", ViewportGeneration);
		if (!ActivePlaySession || ActivePlaySession->GetState() != PlaySessionState::Running ||
			ViewportWidth == 0 || ViewportHeight == 0) return;
		auto Publications = ActivePlaySession->TakeRenderPublications();
		if (Publications.empty()) return;
		for (auto &Publication : Publications) {
			if (!Publication) continue;
			if (ViewportProjection.GetLastPublicationId() != Publication->Id)
				(void)ViewportProjection.Apply(*Publication);
			const bool CurrentFull = Publication->FullResync &&
				Publication->Frame.ViewportWidth == ViewportWidth && Publication->Frame.ViewportHeight == ViewportHeight;
			if (Renderer && (!Renderer->GetPresentationReadiness().RequiresFullResync || CurrentFull))
				Renderer->ApplyPublication(Publication);
			else if (ViewportApplyForTesting) ViewportApplyForTesting(Publication);
			LastViewportPublication = std::move(Publication);
		}
	}

	std::optional<LatestFrameMailboxLayout::Mode> EditorHost::ViewportMode() const {
		// A session that quit or failed still owns the surface until Stop.
		// Its retired Play generation cannot silently fall back to Edit.
		if (!ActivePlaySession) return LatestFrameMailboxLayout::Mode::Edit;
		if (ActivePlaySession->GetState() == PlaySessionState::Running) return LatestFrameMailboxLayout::Mode::Play;
		return std::nullopt;
	}

	std::optional<LatestFrameMailboxLayout::Mode> EditorHost::ReadyViewport() const {
		if (!Schedule->Presenting() || !ViewportLatestFrameMailbox || !World || !ViewportCamera ||
			ViewportWidth == 0 || ViewportHeight == 0) return std::nullopt;
		return ViewportMode();
	}

	EditorViewportPresentationReadiness EditorHost::ViewportReadiness() const {
		if (ViewportReadinessForTesting) return ViewportReadinessForTesting();
		if (ViewportRenderer) return ViewportRenderer->GetPresentationReadiness();
		return {true, false};
	}

	void EditorHost::PumpViewportPresentation() {
		terrain::trace::Scope Trace("HostPumpViewport", ViewportGeneration);
		try {
			// Poll even between submission deadlines, and retire cancelled work while
			// stopped. No incomplete fence is waited here.
			CompleteViewportPresentation();
			const auto Surface = ReadyViewport();
			if (!Surface) return;
			const auto Now = std::chrono::steady_clock::now();
			if (!Schedule->BeginViewport(Now)) return;
			if (ViewportPresentationCheckpointForTesting)
				ViewportPresentationCheckpointForTesting("BeforeCapture");
			if (!ViewportCaptureForTesting && !ViewportSubmitForTesting) EnsureViewportRenderer();
			const auto Readiness = ViewportReadiness();
			const bool Playing = *Surface == LatestFrameMailboxLayout::Mode::Play;
			if (!Playing && (!Readiness.Available || Readiness.Pending >= PresentationState->EditImageLimit)) {
				// Keep the Edit delta base until admission. Play still has to drain
				// semantic publications even when the optional image cannot fit.
				Schedule->RetryEdit(Now);
				return;
			}
			auto Pending = PresentationState->Begin(ViewportGeneration, GuiPreview != nullptr);
			if (!PrepareViewportFrame(Pending, Readiness, Playing)) return;
			SubmitViewportFrame(std::move(Pending));
			if (ActivePlaySession) ActivePlaySession->PollSourcePreparation();
		} catch (const std::exception &Error) {
			PresentationState->Failed(Error);
			ViewportRenderer.reset();
			LastViewportPublication.reset();
			ViewportProjection.Clear();
			ViewportPublisher->RequestFullResync();
			if (ActivePlaySession) ActivePlaySession->RequestRenderFullResync();
		}
	}

	bool EditorHost::PrepareViewportFrame(PendingViewportFrame &Pending,
		const EditorViewportPresentationReadiness &Readiness, bool Playing) {
		auto WorkspaceService = std::dynamic_pointer_cast<Workspace>(World->GetService("Workspace"));
		if (!WorkspaceService) throw std::runtime_error("Project has no Workspace for viewport presentation");
		auto &Metadata = Pending.Metadata;
		if (Playing) {
			// Drain semantic deltas before RequestRenderFullResync, which clears
			// PlaySession's pending queue. Never enqueue native uploads while busy.
			ConsumePlayRenderPublications(!Readiness.Available ||
				ViewportCaptureForTesting || ViewportSubmitForTesting
				? nullptr : ViewportRenderer.get());
			const bool CurrentFull = LastViewportPublication && LastViewportPublication->FullResync &&
				LastViewportPublication->Frame.ViewportWidth == ViewportWidth &&
				LastViewportPublication->Frame.ViewportHeight == ViewportHeight;
			// Resize already asks Play for a full current-sized scene. Admit it
			// before asking for recovery again; a second request would rebuild
			// that same scene on the next simulation step and delay completion.
			if (Readiness.Available && ViewportReadiness().RequiresFullResync && !CurrentFull) {
				if (!PresentationState->NativeResyncRequested) {
					ActivePlaySession->RequestRenderFullResync();
					PresentationState->NativeResyncRequested = true;
				}
				ConsumePlayRenderPublications(ViewportSubmitForTesting ? nullptr : ViewportRenderer.get());
			}
			if (!LastViewportPublication) return false;
			Metadata.Mode = LatestFrameMailboxLayout::Mode::Play;
			Metadata.PlaySessionId = ActivePlaySession->GetId().Value;
		} else {
			if (Readiness.Available && Readiness.RequiresFullResync && !PresentationState->NativeResyncRequested) {
				ViewportPublisher->RequestFullResync();
				PresentationState->NativeResyncRequested = true;
			}
			PublishEditViewport(*WorkspaceService, *ViewportCamera);
			Pending.EditSource = LastEditViewportSource;
			Metadata.Mode = LatestFrameMailboxLayout::Mode::Edit;
			if (GuiPreview && GuiPreview->DisplayedLayout) {
				const auto Revision = GuiPreview->Runtime.IsPresentedLayoutCurrent() ? World->GetAuthoritativeRevision() : 0;
				Pending.GuiFrame = GuiPreviewState::DisplayedFrame{
					0, Revision, GuiPreview->Placement, GuiPreview->DisplayedLayout};
			}
		}
		Metadata.CameraRevision = ViewportCameraRevision;
		Metadata.SourceRevision = LastViewportPublication->Id;
		if (ViewportProjection.GetLastPublicationId() != LastViewportPublication->Id)
			(void)ViewportProjection.Apply(*LastViewportPublication);
		terrain::trace::Event("HostViewportPrepared", Metadata.SourceRevision, Metadata.CameraRevision,
			ViewportWidth, ViewportHeight, static_cast<std::int64_t>(Metadata.Mode), Metadata.Generation);
		return true;
	}

	void EditorHost::SubmitViewportFrame(PendingViewportFrame Pending) {
		if (ViewportCaptureForTesting) {
			const auto Captured = ViewportCaptureForTesting(LastViewportPublication);
			if (ViewportPresentationCheckpointForTesting)
				ViewportPresentationCheckpointForTesting("AfterCapture");
			PublishViewportPresentation(Captured, Pending);
			return;
		}
		const auto Admitted = ViewportReadiness();
		if (Admitted.Available && Admitted.RequiresFullResync &&
			(!LastViewportPublication->FullResync || LastViewportPublication->Frame.ViewportWidth != ViewportWidth ||
			 LastViewportPublication->Frame.ViewportHeight != ViewportHeight)) {
			return;
		}
		const auto Ticket = ViewportSubmitForTesting
			? ViewportSubmitForTesting(LastViewportPublication)
			: ViewportRenderer->TrySubmitPresentation(LastViewportPublication);
		if (Ticket) {
			terrain::trace::Event("HostViewportSubmitted", Ticket->Sequence, Pending.Metadata.SourceRevision,
				Ticket->Slot, 0, 0, Pending.Metadata.CameraRevision);
			PresentationState->Submitted(*Ticket, std::move(Pending));
		}
		if (ViewportPresentationCheckpointForTesting)
			ViewportPresentationCheckpointForTesting("AfterCapture");
	}

	void EditorHost::CompleteViewportPresentation() {
		const auto Complete = ViewportCompleteForTesting ? ViewportCompleteForTesting()
			: (ViewportRenderer ? ViewportRenderer->TakeLatestPresentation() : std::nullopt);
		if (!Complete) return;
		auto Pending = PresentationState->Take(Complete->Ticket);
		if (Pending) PublishViewportPresentation(Complete->Capture, *Pending);
	}

	void EditorHost::PublishViewportPresentation(const EditorViewportCaptureView &Captured, const PendingViewportFrame &Pending) {
		terrain::trace::Scope Trace("HostPublishViewport", Pending.Metadata.Generation,
			Pending.Metadata.SourceRevision, Captured.Width, Captured.Height);
		auto Metadata = Pending.Metadata;
		if (!Schedule->Presenting() || !ViewportLatestFrameMailbox || Metadata.Generation != ViewportGeneration ||
			Pending.CapturingGui != (GuiPreview != nullptr)) return;
		const bool Playing = Metadata.Mode == LatestFrameMailboxLayout::Mode::Play;
		if (ViewportMode() != Metadata.Mode ||
			(Playing && Metadata.PlaySessionId != ActivePlaySession->GetId().Value)) return;
		Metadata.RenderSubmission = Captured.RenderSubmission;
		Metadata.GpuReadbackWait = Captured.GpuReadbackWait;
		Metadata.CpuExtraction = Captured.CpuExtraction;
		if (ViewportPresentationCheckpointForTesting)
			ViewportPresentationCheckpointForTesting("BeforePublish");
		ViewportFrameNumber = ViewportLatestFrameMailbox->Publish(Captured.Width, Captured.Height, Captured.BgraPixels, Metadata);
		terrain::trace::Event("HostMailboxPublished", Metadata.Generation, ViewportFrameNumber,
			Captured.Width, Captured.Height, static_cast<std::int64_t>(Metadata.Mode), Metadata.SourceRevision);
		if (Playing) ActivePlaySession->AcknowledgePresentation(Metadata.SourceRevision);
		if (Metadata.Mode == LatestFrameMailboxLayout::Mode::Edit) {
			if (GuiPreview && Pending.GuiFrame) {
				auto Frame = *Pending.GuiFrame;
				Frame.Number = ViewportFrameNumber;
				auto &Frames = GuiPreview->DisplayedFrames;
				if (Frames.size() == MaximumGuiPreviewFrames) Frames.pop_front();
				Frames.push_back(std::move(Frame));
			} else {
				PresentationState->RememberEdit(ViewportFrameNumber, Pending);
			}
		}
		PresentationState->Published(Metadata);
	}

	void EditorHost::PumpViewportPresentationForTesting() {
		Schedule->RequestPlay(std::chrono::steady_clock::now());
		Schedule->RequestViewport(std::chrono::steady_clock::now());
		PumpTerrainAuthoring();
		PumpPlaySession();
		PumpViewportPresentation();
	}

	void EditorHost::SetViewportEditImageLimitForTesting(std::uint32_t Limit) {
		if (Limit < 1 || Limit > EditorViewportPresentationSlots)
			throw std::invalid_argument("[EditorHost:Presentation] Invalid Edit image limit");
		PresentationState->EditImageLimit = Limit;
	}
}
