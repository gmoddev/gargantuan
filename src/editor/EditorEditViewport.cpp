// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorViewportCommands.hpp"

#include "editor/EditorHostSchedule.hpp"
#include "editor/EditorTerrainAuthoring.hpp"
#include "editor/EditorViewportPresentation.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/runtime/SemanticSpatialResolver.hpp"
#include "gargantuan/services/AssetService.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <span>
#include <stdexcept>
#include <utility>

namespace gargantuan {
	using editor_detail::GetEditorTerrainPalette;
	using editor_detail::GuiPreviewPlacement;
	using editor_detail::Json;
	using editor_detail::MaximumGuiPreviewFrames;
	using JsonCodec::HasOnlyFields;

	namespace {
		GuiPreviewPlacement GetGuiPreviewPlacement(std::uint32_t Width, std::uint32_t Height,
			std::uint32_t SurfaceWidth, std::uint32_t SurfaceHeight) {
			GuiPreviewPlacement Result{Width ? Width : SurfaceWidth, Height ? Height : SurfaceHeight,
				SurfaceWidth, SurfaceHeight, 0.0f, {}};
			if (SurfaceWidth == 0 || SurfaceHeight == 0) return Result;
			Result.Scale = std::min(static_cast<float>(SurfaceWidth) / Result.Width,
				static_cast<float>(SurfaceHeight) / Result.Height);
			const float DisplayWidth = Result.Width * Result.Scale;
			const float DisplayHeight = Result.Height * Result.Scale;
			Result.Bounds = {(SurfaceWidth - DisplayWidth) * 0.5f, (SurfaceHeight - DisplayHeight) * 0.5f,
				DisplayWidth, DisplayHeight};
			return Result;
		}

		GuiRect PlaceGuiRect(const GuiRect &Rect, const GuiPreviewPlacement &Placement) {
			return {Placement.Bounds.X + Rect.X * Placement.Scale, Placement.Bounds.Y + Rect.Y * Placement.Scale,
				Rect.Width * Placement.Scale, Rect.Height * Placement.Scale};
		}

		std::shared_ptr<const RenderUiFrame> PlaceGuiPreview(const GuiPresentationSnapshot &Presentation,
			const GuiPreviewPlacement &Placement) {
			auto Frame = std::make_shared<RenderUiFrame>(Presentation.Frame);
			Frame->ViewportWidth = Placement.SurfaceWidth;
			Frame->ViewportHeight = Placement.SurfaceHeight;
			for (auto &Batch : Frame->Batches) {
				auto Clip = Placement.Bounds;
				if (Batch.Clip) {
					const auto PlacedClip = PlaceGuiRect({Batch.Clip->X, Batch.Clip->Y, Batch.Clip->Width, Batch.Clip->Height}, Placement);
					Clip = GuiRect::Intersect(Clip, PlacedClip).value_or(GuiRect{});
				}
				Batch.Clip = RenderUiClipRect{Clip.X, Clip.Y, Clip.Width, Clip.Height};
				for (auto &Vertex : Batch.Vertices) {
					Vertex.Position.x = Placement.Bounds.X + Vertex.Position.x * Placement.Scale;
					Vertex.Position.y = Placement.Bounds.Y + Vertex.Position.y * Placement.Scale;
				}
			}
			return Frame;
		}

		GuiTextureChanges CollectEditorViewportAssets(const std::shared_ptr<DataModel> &World, RenderPublisher &Publisher,
			std::span<const RenderTextureRemove> RetiredTextures) {
			auto Assets = std::dynamic_pointer_cast<AssetService>(World->GetService("AssetService"));
			if (!Assets) throw std::runtime_error("Editor viewport has no canonical AssetService");

			auto Textures = Assets->DrainTextureChanges();
			if (!RetiredTextures.empty())
				Textures.Removes.insert(Textures.Removes.end(), RetiredTextures.begin(), RetiredTextures.end());
			auto Meshes = Assets->DrainMeshChanges();
			if (!Meshes.Creates.empty() || !Meshes.Removes.empty())
				Publisher.SetAssetMeshChanges(std::move(Meshes.Creates), std::move(Meshes.Removes));
			return {std::move(Textures.Creates), std::move(Textures.Updates), std::move(Textures.Removes), Textures.UploadBytes};
		}
	}

	void EditorHost::ResetViewportSpatial() {
		ViewportPublisher->SetSpatialResolver(nullptr);
		if (ViewportSpatial) ViewportSpatial->Shutdown();
		ViewportSpatial.reset();
	}

	void EditorHost::StepViewportSpatial() {
		if (!World) return;
		if (!ViewportSpatial) {
			const auto ExistingAssets = World->FindService("AssetService");
			const auto Assets = ExistingAssets ? std::dynamic_pointer_cast<AssetService>(*ExistingAssets) : nullptr;
			if (!Assets) return;
			ViewportSpatial = std::make_shared<SemanticSpatialResolver>(Assets);
			ViewportPublisher->SetSpatialResolver(ViewportSpatial);
		}
		// The bounded visual producer registers required attachments on extraction.
		// Existing observations then update without another whole-scene walk.
		ViewportSpatial->Step();
	}

	void EditorHost::ResetGuiPreview() {
		if (!GuiPreview) return;
		auto Retired = GuiPreview->Runtime.GetPreviewTextureRemovals();
		RetiredGuiPreviewTextures.insert(RetiredGuiPreviewTextures.end(), Retired.begin(), Retired.end());
		GuiPreview.reset();
		RetirePresentedEditFrames();
	}

	void EditorHost::PublishEditViewport(Workspace &WorkspaceService, const RenderCameraInput &Camera) {
		if (GuiPreview) {
			auto &Preview = *GuiPreview;
			const auto Placement = GetGuiPreviewPlacement(Preview.Width, Preview.Height, ViewportWidth, ViewportHeight);
			const GuiViewportConfiguration Configuration{Placement.Width, Placement.Height, 1.0f, {}};
			Preview.Runtime.SetViewport(Configuration);
			(void)Preview.Runtime.Reconcile();
			const auto Presentation = Preview.Runtime.GetCommittedPresentation();
			if (!Preview.PlacedFrame || Preview.LayoutGeneration != Presentation->Generation || Preview.Placement != Placement) {
				const auto Layout = Preview.Runtime.GetPresentedLayout();
				if (Layout && Layout->Viewport == Configuration) {
					Preview.PlacedFrame = PlaceGuiPreview(*Presentation, Placement);
					Preview.DisplayedLayout = Layout;
				} else {
					Preview.PlacedFrame = std::make_shared<const RenderUiFrame>();
					Preview.DisplayedLayout.reset();
				}
				Preview.LayoutGeneration = Presentation->Generation;
				Preview.Placement = Placement;
				Preview.PlacementGeneration = NextGuiPreviewPlacementGeneration++;
			}
			Preview.Runtime.Publish(*ViewportPublisher, Preview.PlacedFrame, Preview.PlacementGeneration,
				CollectEditorViewportAssets(World, *ViewportPublisher, RetiredGuiPreviewTextures));
			GuiPreviewFramePublished = true;
		} else {
			if (GuiPreviewFramePublished) {
				ViewportPublisher->SetUiFrame(RenderUiFrame{});
				ViewportPublisher->SetViewportScenes(nullptr);
				GuiPreviewFramePublished = false;
			}
			auto Textures = CollectEditorViewportAssets(World, *ViewportPublisher, RetiredGuiPreviewTextures);
			if (!Textures.Creates.empty() || !Textures.Updates.empty() || !Textures.Removes.empty())
				ViewportPublisher->SetUiTextureChanges(std::move(Textures.Creates),
					std::move(Textures.Updates), std::move(Textures.Removes));
		}
		RetiredGuiPreviewTextures.clear();
		StepViewportSpatial();
		const auto Domain = WorkspaceService.GetCurrentSpatialRegion();
		auto &ViewWorld = Domain ? static_cast<WorldRoot &>(**Domain) : static_cast<WorldRoot &>(WorkspaceService);
		if (Domain && !ViewWorld.HasTerrainRuntime() && ViewWorld.GetOwnedTerrain()->GetField().GetStats().MaterializedPages)
			ViewWorld.InitializeTerrainRuntime(RuntimeMode::Offline, false, false, GetEditorTerrainPalette(World));
		if (Domain) ViewportPublisher->SetTerrainRenderState(ViewWorld.GetTerrainRenderState(), ViewWorld.GetPhysicalTerrainRenderState());
		else ViewportPublisher->SetTerrainRenderState(DefaultViewportTerrain);
		LastViewportPublication = ViewportPublisher->Publish(
			ViewWorld, Camera, ViewportWidth, ViewportHeight
		);
		LastEditViewportSource = {ViewWorld.GetObjectId(), ViewWorld.GetSpatialActivation(), World->GetAuthoritativeRevision()};
	}

	void EditorHost::RecordGuiPreviewFrame(std::uint64_t FrameNumber) {
		if (!GuiPreview || ActivePlaySession || !GuiPreview->DisplayedLayout) return;
		auto &Frames = GuiPreview->DisplayedFrames;
		if (Frames.size() == MaximumGuiPreviewFrames) Frames.pop_front();
		const auto Revision = GuiPreview->Runtime.IsPresentedLayoutCurrent() ? World->GetAuthoritativeRevision() : 0;
		Frames.push_back({FrameNumber, Revision, GuiPreview->Placement, GuiPreview->DisplayedLayout});
	}

	std::string EditorHost::ViewportCommands::Gui() const {
		if (Command.Method == "SetGuiPreview") {
			if (Host.ActivePlaySession)
				return Command.Fail("PlaySessionActive", "Stop Play before changing GUI preview");
			if (!HasOnlyFields(Params, {"Enabled", "Width", "Height"}) || !Params.contains("Enabled") ||
				!Params["Enabled"].is_boolean() || Params.contains("Width") != Params.contains("Height"))
				return Command.Fail("MalformedRequest", "SetGuiPreview requires Enabled and an optional dimension pair");
			std::uint32_t Width = 0, Height = 0;
			if (Params.contains("Width")) {
				const auto ParsedWidth = JsonCodec::DecodeUnsigned32(Params["Width"]);
				const auto ParsedHeight = JsonCodec::DecodeUnsigned32(Params["Height"]);
				if (!ParsedWidth || !ParsedHeight || *ParsedWidth == 0 || *ParsedHeight == 0 ||
					*ParsedWidth > EditorHostMaximumViewportWidth || *ParsedHeight > EditorHostMaximumViewportHeight ||
					static_cast<std::uint64_t>(*ParsedWidth) * *ParsedHeight > EditorHostMaximumViewportPixels)
					return Command.Fail("ViewportTooLarge", "GUI preview dimensions exceed protocol limits");
				Width = *ParsedWidth;
				Height = *ParsedHeight;
			}
			const bool Enabled = Params["Enabled"].get<bool>();
			if (Enabled && (!Host.GuiPreview || Host.GuiPreview->Width != Width || Host.GuiPreview->Height != Height)) {
				if (!Host.GuiPreview) Host.GuiPreview = std::make_unique<GuiPreviewState>(Host.World);
				Host.GuiPreview->Width = Width;
				Host.GuiPreview->Height = Height;
				Host.GuiPreview->DisplayedFrames.clear();
				Host.RetirePresentedEditFrames();
				Host.Schedule->RequestViewport(std::chrono::steady_clock::now());
			} else if (!Enabled && Host.GuiPreview) {
				Host.ResetGuiPreview();
				Host.Schedule->RequestViewport(std::chrono::steady_clock::now());
			}
		} else if (!Params.empty()) {
			return Command.Fail("MalformedRequest", "GetGuiPreview takes no parameters");
		}
		const auto Placement = GetGuiPreviewPlacement(Host.GuiPreview ? Host.GuiPreview->Width : 0,
			Host.GuiPreview ? Host.GuiPreview->Height : 0, Host.ViewportWidth, Host.ViewportHeight);
		return Command.Reply({
			{"Enabled", Host.GuiPreview != nullptr && !Host.ActivePlaySession}, {"Generation", Host.ViewportGeneration},
			{"Width", Placement.Width}, {"Height", Placement.Height},
			{"X", Placement.Bounds.X}, {"Y", Placement.Bounds.Y},
			{"DisplayWidth", Placement.Bounds.Width}, {"DisplayHeight", Placement.Bounds.Height},
		});
	}

	std::string EditorHost::ViewportCommands::PickGui() const {
		if (Host.ActivePlaySession)
			return Command.Fail("PlaySessionActive", "Stop Play before picking authored GUI");
		if (!Host.GuiPreview)
			return Command.Fail("GuiPreviewInactive", "Enable GUI preview before picking");
		if (!HasOnlyFields(Params, {"X", "Y", "Object", "FrameNumber", "Generation", "IncludeLayout"}) ||
			!Params.contains("FrameNumber") || !Params["FrameNumber"].is_number_unsigned() ||
			!Params.contains("Generation") || !Params["Generation"].is_number_unsigned() ||
			(Params.contains("IncludeLayout") && !Params["IncludeLayout"].is_boolean()))
			return Command.Fail("MalformedRequest", "PickGuiPreview requires the displayed frame identity");
		const bool IncludeLayout = Params.value("IncludeLayout", false);
		std::optional<WireObjectId> LayoutObject;
		float X = 0.0f;
		float Y = 0.0f;
		if (Params.contains("Object")) {
			LayoutObject = JsonCodec::DecodeObjectId(Params["Object"]);
			if (!IncludeLayout || !LayoutObject || Params.contains("X") || Params.contains("Y"))
				return Command.Fail("MalformedRequest", "GUI layout lookup requires only an authored object and frame identity");
		} else {
			if (!Params.contains("X") || !Params["X"].is_number() ||
				!Params.contains("Y") || !Params["Y"].is_number())
				return Command.Fail("MalformedRequest", "GUI preview pick requires pixels");
			X = Params["X"].get<float>();
			Y = Params["Y"].get<float>();
		}
		const auto FrameNumber = Params["FrameNumber"].get<std::uint64_t>();
		const auto Generation = Params["Generation"].get<std::uint64_t>();
		if (FrameNumber == 0 || Generation == 0 || !std::isfinite(X) || !std::isfinite(Y))
			return Command.Fail("MalformedRequest", "GUI preview pick values are invalid");
		const auto &Frames = Host.GuiPreview->DisplayedFrames;
		const auto Frame = std::ranges::find(Frames, FrameNumber, &GuiPreviewState::DisplayedFrame::Number);
		if (Generation != Host.ViewportGeneration || Frame == Frames.end())
			return Command.Fail("StaleFrame", "The displayed GUI preview frame is no longer available");
		const auto &Placement = Frame->Placement;
		const auto Starter = Host.World->FindFirstChildOfClass("StarterGui", false);
		const auto IsAuthored = [&](const GuiLayoutNode &Node) {
			if (!Node.Parent.IsValid() || !Node.EffectiveVisible || Node.EffectiveOpacity <= 0.0f) return false;
			const auto Object = ObjectRegistry::Get().Lookup(Node.Object);
			return Object && Starter && Object->GetDataModel() == Host.World &&
				Object->FindFirstAncestorWhichIsA("StarterGui") == Starter;
		};
		const GuiLayoutNode *Hit = nullptr;
		if (LayoutObject) {
			const auto Node = Frame->Layout->NodeByObject.find(LayoutObject->ToObjectId());
			if (Node != Frame->Layout->NodeByObject.end() && IsAuthored(Frame->Layout->Nodes[Node->second]))
				Hit = &Frame->Layout->Nodes[Node->second];
		} else if (Placement.Bounds.Contains(X, Y)) {
			const Vector2 Point((X - Placement.Bounds.X) / Placement.Scale, (Y - Placement.Bounds.Y) / Placement.Scale);
			for (auto Node = Frame->Layout->Nodes.rbegin(); Node != Frame->Layout->Nodes.rend(); ++Node) {
				if (Node->EffectiveClip && !Node->EffectiveClip->Contains(Point.GetX(), Point.GetY())) continue;
				const auto Inverse = Node->Transform.Inverse();
				if (!Inverse) continue;
				const auto Local = Inverse->Apply(Point);
				if (!Node->Bounds.Contains(Local.GetX(), Local.GetY()) || !IsAuthored(*Node)) continue;
				Hit = &*Node;
				break;
			}
		}
		if (!Hit) {
			Json Result = {{"Object", nullptr}, {"Bounds", nullptr}};
			if (IncludeLayout) Result["Revision"] = Frame->ProjectRevision;
			return Command.Reply(std::move(Result));
		}
		const auto Unclipped = PlaceGuiRect(Hit->TransformedBounds, Placement);
		auto Bounds = Unclipped;
		if (Hit->EffectiveClip)
			Bounds = GuiRect::Intersect(Bounds, PlaceGuiRect(*Hit->EffectiveClip, Placement)).value_or(GuiRect{});
		Bounds = GuiRect::Intersect(Bounds, Placement.Bounds).value_or(GuiRect{});
		Json Result = {
			{"Object", JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Hit->Object))},
			{"Bounds", {{"X", Bounds.X}, {"Y", Bounds.Y}, {"Width", Bounds.Width}, {"Height", Bounds.Height}}},
		};
		if (IncludeLayout) Result["Revision"] = Frame->ProjectRevision;
		if (IncludeLayout && Frame->ProjectRevision != 0) {
			const auto AxisAligned = [](const GuiTransform &Transform) {
				return std::abs(Transform.M00 - 1.0f) < 0.0001f && std::abs(Transform.M11 - 1.0f) < 0.0001f &&
					std::abs(Transform.M01) < 0.0001f && std::abs(Transform.M10) < 0.0001f;
			};
			const auto Parent = Frame->Layout->NodeByObject.find(Hit->Parent);
			Result["Layout"] = {
				{"Revision", Frame->ProjectRevision}, {"Scale", Placement.Scale},
				{"AxisAligned", AxisAligned(Hit->Transform) && Parent != Frame->Layout->NodeByObject.end() &&
					AxisAligned(Frame->Layout->Nodes[Parent->second].Transform)},
				{"Clipped", Bounds.Width < Unclipped.Width - 0.001f || Bounds.Height < Unclipped.Height - 0.001f},
				{"LayoutPositionsX", Hit->LayoutPositionsX}, {"LayoutPositionsY", Hit->LayoutPositionsY},
				{"LayoutSizesX", Hit->LayoutSizesX}, {"LayoutSizesY", Hit->LayoutSizesY},
				{"Width", Hit->Bounds.Width}, {"Height", Hit->Bounds.Height},
			};
		}
		return Command.Reply(std::move(Result));
	}
}
