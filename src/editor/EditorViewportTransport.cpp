// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorViewportCommands.hpp"

#include "editor/EditorHostSchedule.hpp"
#include "editor/EditorViewportPresentation.hpp"

#include <algorithm>
#include <chrono>
#include <utility>

namespace gargantuan {
	using editor_detail::Json;
	using JsonCodec::HasOnlyFields;

	std::string EditorHost::ViewportCommands::Open() const {
		if (!HasOnlyFields(Params, {"Transport", "Version", "PixelFormat"}))
			return Command.Fail("UnsupportedViewportTransport", "Requested viewport transport contract is unsupported");
		const auto Transport = Params.value("Transport", "");
		const auto Version = Params.value("Version", 0u);
		const auto PixelFormat = Params.value("PixelFormat", "");
		if (Transport == "LatestFrameMailbox" && Version == LatestFrameMailboxLayout::Version &&
			PixelFormat == "BGRA8") {
			if (!LatestFrameMailbox::IsSupported())
				return Command.Fail("UnsupportedViewportTransport", "Latest-frame viewport transport is unavailable");
			try {
				const bool ReplacingCompatibilityTransport = Host.ViewportFrameRing != nullptr;
				Host.ViewportFrameRing.reset();
				if (!Host.ViewportLatestFrameMailbox) Host.ViewportLatestFrameMailbox = std::make_unique<LatestFrameMailbox>();
				if (ReplacingCompatibilityTransport) Host.AdvanceViewportGeneration();
				return Command.Reply({
					{"Transport", "LatestFrameMailbox"},
					{"Version", LatestFrameMailboxLayout::Version},
					{"Name", Host.ViewportLatestFrameMailbox->GetName()},
					{"EventName", Host.ViewportLatestFrameMailbox->GetEventName()},
					{"MappingBytes", Host.ViewportLatestFrameMailbox->GetMappingBytes()},
					{"HeaderBytes", LatestFrameMailboxLayout::HeaderBytes},
					{"SlotCount", LatestFrameMailboxLayout::SlotCount},
					{"SlotHeaderBytes", LatestFrameMailboxLayout::SlotHeaderBytes},
					{"SlotStride", LatestFrameMailboxLayout::SlotStride},
					{"MaximumPayloadBytes", LatestFrameMailboxLayout::MaximumPayloadBytes},
					{"MaximumWidth", LatestFrameMailboxLayout::MaximumWidth},
					{"MaximumHeight", LatestFrameMailboxLayout::MaximumHeight},
					{"PixelFormat", "BGRA8"},
				});
			} catch (const std::exception &Error) {
				Host.ViewportLatestFrameMailbox.reset();
				return Command.Fail("ViewportTransportUnavailable", Error.what());
			}
		}
		if (Transport != "SharedMemoryRing" || Version != SharedFrameRingLayout::Version || PixelFormat != "RGB8")
			return Command.Fail("UnsupportedViewportTransport", "Requested viewport transport contract is unsupported");
		if (!SharedFrameRing::IsSupported())
			return Command.Fail("UnsupportedViewportTransport", "Shared-memory viewport transport is unavailable");
		try {
			const bool ReplacingLatestTransport = Host.ViewportLatestFrameMailbox != nullptr;
			Host.Schedule->StopViewport();
			Host.ViewportLatestFrameMailbox.reset();
			if (!Host.ViewportFrameRing) Host.ViewportFrameRing = std::make_unique<SharedFrameRing>();
			if (ReplacingLatestTransport) Host.AdvanceViewportGeneration();
			return Command.Reply({
				{"Transport", "SharedMemoryRing"},
				{"Version", SharedFrameRingLayout::Version},
				{"Name", Host.ViewportFrameRing->GetName()},
				{"MappingBytes", Host.ViewportFrameRing->GetMappingBytes()},
				{"HeaderBytes", SharedFrameRingLayout::HeaderBytes},
				{"SlotCount", SharedFrameRingLayout::SlotCount},
				{"SlotHeaderBytes", SharedFrameRingLayout::SlotHeaderBytes},
				{"SlotStride", SharedFrameRingLayout::SlotStride},
				{"MaximumPayloadBytes", SharedFrameRingLayout::MaximumPayloadBytes},
				{"PixelFormat", "RGB8"},
			});
		} catch (const std::exception &error) {
			Host.ViewportFrameRing.reset();
			return Command.Fail("ViewportTransportUnavailable", error.what());
		}
	}

	std::string EditorHost::ViewportCommands::Close() const {
		if (!Params.empty())
			return Command.Fail("MalformedRequest", "CloseViewportTransport takes no parameters");
		const bool HadTransport = Host.Schedule->Presenting() || Host.ViewportLatestFrameMailbox || Host.ViewportFrameRing;
		Host.Schedule->StopViewport();
		Host.ViewportLatestFrameMailbox.reset();
		Host.ViewportFrameRing.reset();
		if (HadTransport) Host.AdvanceViewportGeneration();
		return Command.Reply({{"Closed", true}});
	}

	std::string EditorHost::ViewportCommands::Start() const {
		if (!HasOnlyFields(Params, {"FrameRateMode"}) || !Params.contains("FrameRateMode") ||
			!Params["FrameRateMode"].is_string())
			return Command.Fail("MalformedRequest", "StartViewportPresentation requires FrameRateMode");
		if (!Host.ViewportLatestFrameMailbox)
			return Command.Fail("ViewportTransportRequired", "Open the latest-frame viewport transport first");
		if (!Host.World || Host.ViewportWidth == 0 || Host.ViewportHeight == 0)
			return Command.Fail("ViewportRequired", "Open a project and configure the viewport first");
		const auto &Mode = Params["FrameRateMode"].get_ref<const std::string &>();
		const bool WasActive = Host.Schedule->Presenting();
		const auto Interval = Host.Schedule->StartViewport(Mode, std::chrono::steady_clock::now());
		if (!Interval) return Command.Fail("InvalidFrameRateMode", "FrameRateMode must be Adaptive, 30, 60, 120, 144, or Uncapped");
		if (!WasActive && Host.ActivePlaySession) {
			Host.ActivePlaySession->RequestRenderFullResync();
			Host.LastViewportPublication.reset();
			Host.ViewportProjection.Clear();
			Host.ViewportRenderer.reset();
		}
		return Command.Reply({
			{"Active", true}, {"Generation", Host.ViewportGeneration}, {"FrameRateMode", Mode},
			{"FrameIntervalUs", Interval->count()},
		});
	}

	std::string EditorHost::ViewportCommands::Stop() const {
		if (!Params.empty())
			return Command.Fail("MalformedRequest", "StopViewportPresentation takes no parameters");
		if (Host.Schedule->Presenting()) {
			Host.Schedule->StopViewport();
			Host.AdvanceViewportGeneration();
		}
		return Command.Reply({
			{"Active", false}, {"Generation", Host.ViewportGeneration},
		});
	}

	std::string EditorHost::ViewportCommands::State() const {
		if (!Params.empty())
			return Command.Fail("MalformedRequest", "GetViewportPresentationState takes no parameters");
		const auto Visual = Host.ViewportRenderer ? Host.ViewportRenderer->GetVisualDiagnostics() : EditorViewportVisualDiagnostics{};
		const auto &Coverage = Visual.LogicalCoverage;
		const auto Count = std::min(Coverage.OwnerCount, Coverage.Owners.size());
		Json Owners = Json::array();
		Owners.get_ref<Json::array_t &>().reserve(Count);
		for (std::size_t Index = 0; Index < Count; ++Index) {
			const auto &Owner = Coverage.Owners[Index];
			Owners.push_back({
				{"Source", JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Owner.Source))},
				{"Lifetime", Owner.Lifetime}, {"Revision", Owner.Revision}, {"Eligible", Owner.Eligible},
				{"Required", Owner.Required}, {"Held", Owner.Held}, {"Incomplete", Owner.Incomplete},
				{"CapacityBlocked", Owner.CapacityBlocked},
			});
		}
		return Command.Reply({
			{"VisualDiagnostics", {{"Version", 1}, {"BoundedPreparation", Visual.BoundedPreparation},
				{"TemporalPasses", Visual.TemporalPasses}, {"TemporalHistoryBytes", Visual.TemporalHistoryBytes},
				{"TemporalSubmittedSequence", Visual.TemporalSubmittedSequence},
				{"TerrainPublicationAvailable", Visual.TerrainPublicationAvailable}, {"TerrainPublicationComplete", Visual.TerrainPublicationComplete},
				{"TerrainRequestedDraws", Visual.TerrainRequestedDraws}, {"TerrainChosenDraws", Visual.TerrainChosenDraws},
				{"TerrainBlendPalettesReady", Visual.TerrainBlendPalettesReady},
				{"TerrainBlendPaletteBytes", Visual.TerrainBlendPaletteBytes},
				{"TerrainBlendUnsupportedPalettes", Visual.TerrainBlendUnsupportedPalettes},
				{"TerrainBlendDrawCalls", Visual.TerrainBlendDrawCalls},
				{"MaterialPreparationBytes", Visual.MaterialPreparationBytes},
				{"TerrainDraws", Visual.TerrainDraws}, {"BlockGridDraws", Visual.BlockGridDraws},
				{"LogicalBlockGridInstances", Visual.LogicalBlockGridInstances},
				{"LogicalBlockGridMeshes", Visual.LogicalBlockGridMeshes}, {"UploadedBytes", Visual.UploadedBytes},
				{"LogicalBlockGridRequired", Coverage.Required}, {"LogicalBlockGridHeld", Coverage.Held},
				{"LogicalBlockGridIncomplete", Coverage.Incomplete}, {"LogicalBlockGridCapacityBlocked", Coverage.CapacityBlocked},
				{"LogicalBlockGridCoverage", {
					{"Version", 1},
					{"World", Coverage.World.IsValid() ? JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Coverage.World)) : Json(nullptr)},
					{"Activation", Coverage.Activation}, {"PolicyRevision", Coverage.PolicyRevision},
					{"Enabled", Coverage.Enabled}, {"MaximumDistance", Coverage.MaximumDistance},
					{"ResidentBudget", Coverage.ResidentBudget}, {"PreparedBudget", Coverage.PreparedBudget},
					{"SourceCount", Coverage.SourceCount}, {"OwnerCount", Coverage.OwnerCount}, {"Owners", std::move(Owners)}
				}}
			}},
			{"Active", Host.Schedule->Presenting()},
			{"Generation", Host.ViewportGeneration},
			{"LatestSequence", Host.ViewportLatestFrameMailbox ? Host.ViewportLatestFrameMailbox->GetLatestSequence() : 0},
			{"ProducedFrames", Host.PresentationState->ProducedFrames},
			{"PresentationFailures", Host.PresentationState->Failures},
			{"ResizeCount", Host.PresentationState->ResizeCount},
			{"GpuBackend", Host.ViewportRenderer ? Json(Host.ViewportRenderer->GetGpuBackend()) : Json(nullptr)},
			{"GpuAdapter", Host.ViewportRenderer ? Json(Host.ViewportRenderer->GetGpuAdapter()) : Json(nullptr)},
			{"ReadbackFormat", Host.ViewportRenderer ? Json(Host.ViewportRenderer->UsesNativeBgra() ? "BGRA8" : "RGBA8") : Json(nullptr)},
			{"GraphicsQuality", GraphicsQuality()},
			{"CaptureGraphics", CaptureGraphics()},
			{"RenderSubmissionUs", Host.PresentationState->Last.RenderSubmission.count()},
			{"GpuReadbackUs", Host.PresentationState->Last.GpuReadbackWait.count()},
			{"CpuExtractionUs", Host.PresentationState->Last.CpuExtraction.count()},
			{"Mode", Host.PresentationState->Last.Mode == LatestFrameMailboxLayout::Mode::Play ? "Play" : "Edit"},
			{"PlaySessionId", Host.PresentationState->Last.PlaySessionId == 0
				? Json(nullptr) : Json(std::to_string(Host.PresentationState->Last.PlaySessionId))},
			{"CameraRevision", Host.PresentationState->Last.CameraRevision},
			{"SourceRevision", Host.PresentationState->Last.SourceRevision},
			{"LastFailure", Host.PresentationState->LastFailure.empty() ? Json(nullptr) : Json(Host.PresentationState->LastFailure)},
			{"MostRecentFailure", Host.PresentationState->MostRecentFailure.empty()
				? Json(nullptr) : Json(Host.PresentationState->MostRecentFailure)},
		});
	}
}
