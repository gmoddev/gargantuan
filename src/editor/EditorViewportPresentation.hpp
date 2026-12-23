// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "gargantuan/editor/EditorHost.hpp"
#include "gargantuan/filesystem/Paths.hpp"
#include "gargantuan/gui/GuiRuntime.hpp"

#include <deque>
#include <utility>

namespace gargantuan {
	namespace editor_detail {
		inline constexpr std::size_t MaximumGuiPreviewFrames = 8;
		struct GuiPreviewPlacement {
			std::uint32_t Width = 0;
			std::uint32_t Height = 0;
			std::uint32_t SurfaceWidth = 0;
			std::uint32_t SurfaceHeight = 0;
			float Scale = 0.0f;
			GuiRect Bounds;

			bool operator==(const GuiPreviewPlacement &Other) const {
				return Width == Other.Width && Height == Other.Height &&
					SurfaceWidth == Other.SurfaceWidth && SurfaceHeight == Other.SurfaceHeight;
			}
		};
	}

	struct EditorHost::GuiPreviewState final {
		struct DisplayedFrame {
			std::uint64_t Number = 0;
			std::uint64_t ProjectRevision = 0;
			editor_detail::GuiPreviewPlacement Placement;
			std::shared_ptr<const GuiLayoutSnapshot> Layout;
		};

		GuiRuntime Runtime;
		std::uint32_t Width = 0;
		std::uint32_t Height = 0;
		std::uint64_t LayoutGeneration = 0;
		std::uint64_t PlacementGeneration = 0;
		editor_detail::GuiPreviewPlacement Placement;
		std::shared_ptr<const RenderUiFrame> PlacedFrame;
		std::shared_ptr<const GuiLayoutSnapshot> DisplayedLayout;
		std::deque<DisplayedFrame> DisplayedFrames;

		explicit GuiPreviewState(const std::shared_ptr<DataModel> &World)
			: Runtime(World, Paths::GetExecutableDirectory() / "runtime" / "GargantuanSans.ttf",
				GuiRuntimeMode::AuthoringPreview) {}
	};

	struct EditorHost::PendingViewportFrame {
		EditorViewportPresentationTicket Ticket;
		LatestViewportFrameMetadata Metadata;
		EditViewportSource EditSource;
		std::uint64_t EditEpoch = 0;
		bool CapturingGui = false;
		std::optional<GuiPreviewState::DisplayedFrame> GuiFrame;
	};

	// All records live on the EditorHost owner thread. Commands, render
	// admission and the shared-memory writer have no access to slot storage.
	struct EditorHost::ViewportPresentation final {
		bool NativeResyncRequested = false;
		std::uint32_t EditImageLimit = 1;
		std::uint64_t ProducedFrames = 0, Failures = 0, ResizeCount = 0;
		LatestViewportFrameMetadata Last;
		std::string LastFailure, MostRecentFailure;

		PendingViewportFrame Begin(std::uint64_t Generation, bool CapturingGui) const {
			PendingViewportFrame Frame;
			Frame.Metadata.Generation = Generation;
			Frame.EditEpoch = EditEpoch;
			Frame.CapturingGui = CapturingGui;
			return Frame;
		}

		// The renderer can drop an older completed image and reuse its slot.
		// A delayed completion must never consume the replacement's witness.
		void Submitted(EditorViewportPresentationTicket Ticket, PendingViewportFrame Frame) {
			Frame.Ticket = Ticket;
			Pending.at(Ticket.Slot) = std::move(Frame);
			NativeResyncRequested = false;
		}

		[[nodiscard]] std::optional<PendingViewportFrame> Take(EditorViewportPresentationTicket Ticket) {
			if (Ticket.Slot >= Pending.size()) return {};
			auto &Slot = Pending[Ticket.Slot];
			if (!Slot || Slot->Ticket.Sequence != Ticket.Sequence) return {};
			return std::exchange(Slot, std::nullopt);
		}

		void Cancel() { Pending = {}; }

		void RetirePicks() {
			Presented = {};
			++EditEpoch;
		}

		void RememberEdit(std::uint64_t Sequence, const PendingViewportFrame &Frame) {
			if (Frame.CapturingGui || Frame.EditEpoch != EditEpoch) return;
			Presented[Sequence % Presented.size()] = {
				Sequence, Frame.Metadata.Generation, Frame.Metadata.CameraRevision, Frame.EditSource};
		}

		[[nodiscard]] bool MatchesEdit(std::uint64_t Sequence, std::uint64_t Generation,
			std::uint64_t CameraRevision, const EditViewportSource &Source) const {
			const auto &Frame = Presented[Sequence % Presented.size()];
			return Sequence != 0 && Frame.Sequence == Sequence && Frame.Generation == Generation &&
				Frame.CameraRevision == CameraRevision && Frame.Source.Domain == Source.Domain &&
				Frame.Source.Activation == Source.Activation && Frame.Source.WorldRevision == Source.WorldRevision;
		}

		void ResetIdentity() {
			Last.Mode = LatestFrameMailboxLayout::Mode::Edit;
			Last.PlaySessionId = Last.CameraRevision = Last.SourceRevision = 0;
			NativeResyncRequested = false;
		}

		void Published(const LatestViewportFrameMetadata &Metadata) {
			++ProducedFrames;
			Last = Metadata;
			LastFailure.clear();
		}

		void Failed(const std::exception &Error) {
			++Failures;
			LastFailure = MostRecentFailure = Error.what();
			NativeResyncRequested = false;
			Cancel();
		}

	  private:
		struct PresentedEditFrame {
			std::uint64_t Sequence = 0, Generation = 0, CameraRevision = 0;
			EditViewportSource Source;
		};
		// Fixed inline witnesses avoid allocating a record on every frame.
		std::array<std::optional<PendingViewportFrame>, EditorViewportPresentationSlots> Pending;
		// Keep a short history for the lag between composition and a pointer press.
		std::array<PresentedEditFrame, 32> Presented{};
		std::uint64_t EditEpoch = 0;
	};
}
