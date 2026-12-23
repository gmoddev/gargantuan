// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorViewportCommands.hpp"

#include "editor/EditorHostSchedule.hpp"
#include "editor/EditorViewportPresentation.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/render/PlayerEffectsQuality.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "terrain/ThroughputTrace.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iterator>
#include <limits>
#include <utility>

namespace gargantuan {
	using editor_detail::DecodeCanonicalDecimal;
	using editor_detail::DecodeVector3;
	using editor_detail::EncodeBase64;
	using editor_detail::Json;
	using JsonCodec::HasOnlyFields;

	namespace {
		struct QualityField {
			const char *Name;
			std::string PlayerGraphicsSettings::*Member;
			bool GraphicsOnly = false;
		};

		// The graphics reply follows this order. The legacy effects request
		// recognizes the shared fields only, even if a newer option is valid.
		constexpr QualityField QualityFields[]{
			{"RenderQuality", &PlayerGraphicsSettings::RenderQuality},
			{"BloomQuality", &PlayerGraphicsSettings::BloomQuality},
			{"AmbientOcclusionQuality", &PlayerGraphicsSettings::AmbientOcclusionQuality},
			{"AtmosphereQuality", &PlayerGraphicsSettings::AtmosphereQuality},
			{"ContactShadowQuality", &PlayerGraphicsSettings::ContactShadowQuality},
			{"ReflectionQuality", &PlayerGraphicsSettings::ReflectionQuality},
			{"AutoExposure", &PlayerGraphicsSettings::AutoExposure},
			{"SurfaceVariation", &PlayerGraphicsSettings::SurfaceVariation},
			{"FoliageFiltering", &PlayerGraphicsSettings::FoliageFiltering},
			{"Antialiasing", &PlayerGraphicsSettings::Antialiasing, true},
			{"ShadowQuality", &PlayerGraphicsSettings::ShadowQuality, true},
		};

		enum class QualityInput { Effects, Graphics };

		const char *ReadQuality(const Json &Value, QualityInput Input, PlayerGraphicsSettings &Candidate) {
			const bool Graphics = Input == QualityInput::Graphics;
			const auto *Unknown = Graphics ? "Unknown viewport graphics quality option" : "Unknown viewport effect quality option";
			if (!Value.is_object()) return Unknown;
			// Reject unknown options before malformed values, regardless of key order.
			for (auto It = Value.begin(); It != Value.end(); ++It) {
				const auto Field = std::ranges::find(QualityFields, It.key(), &QualityField::Name);
				if (Field == std::end(QualityFields) || (Field->GraphicsOnly && !Graphics)) return Unknown;
			}
			for (const auto &Field : QualityFields) {
				const auto It = Value.find(Field.Name);
				if (It == Value.end()) continue;
				if (!It->is_string() || It->get_ref<const std::string &>().size() > 16)
					return Graphics ? "Viewport graphics quality must be a bounded string" :
						"Viewport effect quality must be a bounded string";
				Candidate.*Field.Member = It->get_ref<const std::string &>();
			}
			return nullptr;
		}
	}

	Json EditorHost::ViewportCommands::GraphicsQuality() const {
		const auto &Quality = Host.ViewportGraphicsSettings;
		if (!Quality) return nullptr;
		auto Result = Json::object();
		for (const auto &Field : QualityFields) Result[Field.Name] = (*Quality).*Field.Member;
		return Result;
	}

	Json EditorHost::ViewportCommands::CaptureGraphics() const {
		const auto &Renderer = Host.ViewportRenderer;
		if (!Renderer) return nullptr;
		return {{"OverrideActive", Host.ViewportGraphicsSettings.has_value()},
			{"Antialiasing", Renderer->GetEffectiveAntialiasing()}, {"ShadowQuality", Renderer->GetEffectiveShadowQuality()}};
	}

	std::optional<std::string> EditorHost::ViewportCommands::TryHandle() {
		// Domain inspection has its own read capability and Play identity rules.
		if (Command.Method == "GetSpatialDomainState" || Command.Method == "SetEditorSpatialView")
			return SpatialDomain();

		// Keep dispatch and admission together. Transport negotiation and state
		// queries are valid before OpenProject. Start checks its mailbox first.
		enum class Scope { Session, Document };
		struct Route {
			std::string_view Name;
			Scope Required;
			std::string (ViewportCommands::*Invoke)() const;
		};
		static constexpr Route Routes[] = {
			{"SetViewportCamera", Scope::Document, &ViewportCommands::SetCamera},
			{"CaptureViewport", Scope::Document, &ViewportCommands::Capture},
			{"ConfigureViewport", Scope::Document, &ViewportCommands::Configure},
			{"PickViewport", Scope::Document, &ViewportCommands::Pick},
			{"PickPresentedViewportV1", Scope::Document, &ViewportCommands::Pick},
			{"SetGuiPreview", Scope::Document, &ViewportCommands::Gui},
			{"GetGuiPreview", Scope::Document, &ViewportCommands::Gui},
			{"PickGuiPreview", Scope::Document, &ViewportCommands::PickGui},
			{"GetViewportPresentationState", Scope::Session, &ViewportCommands::State},
			{"OpenViewportTransport", Scope::Session, &ViewportCommands::Open},
			{"CloseViewportTransport", Scope::Session, &ViewportCommands::Close},
			{"StartViewportPresentation", Scope::Session, &ViewportCommands::Start},
			{"StopViewportPresentation", Scope::Session, &ViewportCommands::Stop},
		};
		const auto Found = std::ranges::find(Routes, Command.Method, &Route::Name);
		if (Found == std::end(Routes)) return std::nullopt;
		if (!Command.Security.HasCapability(ScriptCapability::ViewportControl))
			return Command.Fail("Unauthorized", "Viewport access requires ViewportControl");
		if (Found->Required == Scope::Document) {
			if (!Host.World) return Command.Fail("ProjectRequired", "OpenProject must succeed first");
			Space = std::dynamic_pointer_cast<Workspace>(Host.World->GetService("Workspace"));
			if (!Space || !Host.ViewportCamera)
				return Command.Fail("InvalidProject", "Project has no valid editor viewport state");
		}
		return (this->*Found->Invoke)();
	}

	std::optional<std::string> EditorHost::ViewportCommands::CheckPresentedFrame(
		const Json &Identity, const WorldRoot &ViewWorld
	) const {
		if (!Identity.contains("Mailbox") || !Identity["Mailbox"].is_string() ||
			!Identity.contains("FrameNumber") || !Identity["FrameNumber"].is_number_unsigned() ||
			!Identity.contains("Generation") || !Identity["Generation"].is_number_unsigned() ||
			!Identity.contains("CameraRevision") || !Identity["CameraRevision"].is_number_unsigned())
			return Command.Fail("MalformedRequest", "Presented frame identity is required");
		const auto Sequence = Identity["FrameNumber"].get<std::uint64_t>();
		if (!Host.Schedule->Presenting() || !Host.ViewportLatestFrameMailbox ||
			Identity["Mailbox"] != Host.ViewportLatestFrameMailbox->GetName() ||
			Identity["Generation"] != Host.ViewportGeneration || Identity["CameraRevision"] != Host.ViewportCameraRevision ||
			!Host.PresentationState->MatchesEdit(Sequence, Host.ViewportGeneration, Host.ViewportCameraRevision,
				{ViewWorld.GetObjectId(), ViewWorld.GetSpatialActivation(), Host.World->GetAuthoritativeRevision()}))
			return Command.Fail("StaleFrame", "The displayed frame is no longer current");
		return std::nullopt;
	}

	std::string EditorHost::ViewportCommands::SpatialDomain() const {
		const bool SetView = Command.Method == "SetEditorSpatialView";
		if (Command.Security.Domain != ScriptExecutionDomain::Studio ||
			!Command.Security.HasCapability(ScriptCapability::EditorCommands) ||
			!Command.Security.HasCapability(ScriptCapability::ReadDataModel))
			return Command.Fail("Unauthorized", "Domain inspection requires Studio read access");
		const bool Play = Params.contains("PlaySessionId");
		if (SetView && !Command.Security.HasCapability(ScriptCapability::ViewportControl))
			return Command.Fail("Unauthorized", "Changing the editor view requires ViewportControl");
		if (SetView && (Play || Host.ActivePlaySession || Host.ActiveAnimationPreview || Host.GuiPreview))
			return Command.Fail("ViewUnavailable", "Change the edit view after leaving Play or preview");
		auto Realm = Host.World;
		std::shared_ptr<WorldRoot> Selected;
		if (Play) {
			const auto Id = DecodeCanonicalDecimal(Params["PlaySessionId"]);
			if (!HasOnlyFields(Params, {"PlaySessionId"}) || !Id)
				return Command.Fail("MalformedRequest", "Use only the active PlaySessionId to inspect the Play view");
			if (!Host.ActivePlaySession || Host.ActivePlaySession->GetId().Value != *Id ||
				Host.ActivePlaySession->GetState() != PlaySessionState::Running)
				return Command.Fail("StalePlaySession", "The selected Play session is no longer running");
			Realm = Host.ActivePlaySession->GetWorld();
		} else {
			if (!Params.contains("Object") || !Params.contains("Scope") ||
				!HasOnlyFields(Params, {"Scope", "Object"}))
				return Command.Fail("MalformedRequest", "The selected domain requires an edit-world scope and object");
			const auto Scope = JsonCodec::DecodeObjectId(Params["Scope"]);
			const auto Id = JsonCodec::DecodeObjectId(Params["Object"]);
			if (!Scope || !Id || !Realm || Scope->ToObjectId() != Realm->GetObjectId())
				return Command.Fail("StaleDomain", "The edit-world scope is no longer current");
			Selected = std::dynamic_pointer_cast<WorldRoot>(ObjectRegistry::Get().Lookup(Id->ToObjectId()));
			if (!Selected || SpatialRegion::FindAttachedWorld(*Selected) != Realm)
				return Command.Fail("StaleDomain", "The selected domain is no longer attached to this world");
		}
		const auto Default = Realm ? std::dynamic_pointer_cast<Workspace>(Realm->FindFirstChildOfClass("Workspace", false)) : nullptr;
		if (!Default) return Command.Fail("DomainUnavailable", "The world has no Workspace");
		if (!Play && Selected != Default && !std::dynamic_pointer_cast<SpatialRegion>(Selected))
			return Command.Fail("InvalidDomain", "Select Workspace or an independent SpatialRegion");
		if (SetView) {
			const auto Region = std::dynamic_pointer_cast<SpatialRegion>(Selected);
			if (Default->GetCurrentSpatialRegion().value_or(nullptr) != Region) {
				Default->SetCurrentSpatialRegion(Region ? std::optional(Region) : std::nullopt);
				Host.RetirePresentedEditFrames();
				Host.LastViewportPublication.reset();
			}
		}
		const auto Viewed = Default->GetCurrentSpatialRegion();
		const std::shared_ptr<WorldRoot> View = Viewed ? std::static_pointer_cast<WorldRoot>(*Viewed) : Default;
		if (Play) Selected = View;
		const auto Requests = Selected->GetSpatialDemandStatistics(SpatialResidencyClock::now());
		return Command.Reply({
			{"Scope", JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Realm->GetObjectId()))},
			{"Object", JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Selected->GetObjectId()))},
			{"Name", Selected->GetName()}, {"World", Play ? "Play" : "Edit"}, {"Viewed", Selected == View},
			{"Activation", std::to_string(Selected->GetSpatialActivation())},
			{"TrackedParts", Selected->TrackedParts.size()}, {"RegisteredGrids", Selected->GetRegisteredBlockGridCount()},
			{"TerrainCollision", Selected->IsTerrainCollisionReady()},
			{"Requests", {{"Pending", Requests.Pending}, {"Ready", Requests.Ready}, {"Unavailable", Requests.Unavailable}}}
		});
	}

	std::string EditorHost::ViewportCommands::Configure() const {
		auto &Camera = *Host.ViewportCamera;
		if (!HasOnlyFields(Params, {"Width", "Height", "EffectsQuality", "GraphicsQuality"}) ||
			!Params.contains("Width") || !Params["Width"].is_number_unsigned() ||
			!Params.contains("Height") || !Params["Height"].is_number_unsigned())
			return Command.Fail("MalformedRequest", "Viewport dimensions must be unsigned");
		auto Width = JsonCodec::DecodeUnsigned32(Params["Width"]);
		auto Height = JsonCodec::DecodeUnsigned32(Params["Height"]);
		const bool UsesCompatibilityCapture = !Host.ViewportLatestFrameMailbox;
		if (!Width || !Height || *Width == 0 || *Height == 0 ||
			*Width > EditorHostMaximumViewportWidth || *Height > EditorHostMaximumViewportHeight ||
			static_cast<std::uint64_t>(*Width) * *Height > EditorHostMaximumViewportPixels ||
			(UsesCompatibilityCapture && (*Width > 1024 || *Height > 1024 ||
				static_cast<std::uint64_t>(*Width) * *Height > 1024ull * 1024ull)))
			return Command.Fail("ViewportTooLarge", "Viewport dimensions exceed protocol limits");
		const bool FirstConfiguration = Host.ViewportWidth == 0 || Host.ViewportHeight == 0;
		terrain::trace::Scope ResizeTrace("HostConfigureViewport", Host.ViewportGeneration, 0, *Width, *Height);
		if (Params.contains("EffectsQuality") && Params.contains("GraphicsQuality"))
			return Command.Fail("MalformedRequest", "EffectsQuality and GraphicsQuality are mutually exclusive");
		auto Effects = Host.ViewportEffectsSettings;
		auto Graphics = Host.ViewportGraphicsSettings;
		if (Params.contains("GraphicsQuality")) {
			const auto &Quality = Params["GraphicsQuality"];
			if (Quality.is_null()) Graphics.reset();
			else {
				auto Candidate = Graphics.value_or(Effects);
				if (const auto *Error = ReadQuality(Quality, QualityInput::Graphics, Candidate))
					return Command.Fail("MalformedRequest", Error);
				if (!IsValidRenderQuality(Candidate.RenderQuality) || !IsValidPlayerEffects(Candidate) ||
					!IsValidPlayerAntialiasing(Candidate.Antialiasing) || !IsValidPlayerShadowQuality(Candidate.ShadowQuality))
					return Command.Fail("InvalidGraphicsQuality", "Unsupported viewport graphics quality value");
				if (Host.ViewportRenderer && Candidate.Antialiasing != "Off" && !Host.ViewportRenderer->UsesHdrScene())
					return Command.Fail("UnsupportedAntialiasing", "Antialiasing requires the supported HDR scene resolve");
				Graphics = std::move(Candidate);
			}
		}
		if (Params.contains("EffectsQuality")) {
			const auto &Quality = Params["EffectsQuality"];
			if (const auto *Error = ReadQuality(Quality, QualityInput::Effects, Effects))
				return Command.Fail("MalformedRequest", Error);
			if (!IsValidRenderQuality(Effects.RenderQuality) || !IsValidPlayerEffects(Effects))
				return Command.Fail("InvalidEffectQuality", "Unsupported viewport effect quality value");
		}
		const bool EffectsChanged = Effects != Host.ViewportEffectsSettings;
		const bool GraphicsChanged = Graphics != Host.ViewportGraphicsSettings;
		const bool DimensionsChanged = Host.ViewportWidth != *Width || Host.ViewportHeight != *Height;
		Host.ViewportWidth = *Width;
		Host.ViewportHeight = *Height;
		if (FirstConfiguration)
			Camera = MakeLookAtRenderCameraInput(
				{10.0f, 10.0f, 10.0f},
				{0.0f, 0.0f, 0.0f},
				{0.0f, 1.0f, 0.0f},
				Camera.VerticalFieldOfView
			);
		if (DimensionsChanged || GraphicsChanged) Host.AdvanceViewportGeneration();
		if (DimensionsChanged) {
			++Host.PresentationState->ResizeCount;
		}
		if (DimensionsChanged && Host.ViewportRenderer) {
			try {
				Host.ViewportRenderer->Resize(*Width, *Height);
			} catch (const std::exception &error) {
				Host.ViewportRenderer.reset();
				return Command.Fail("ViewportUnavailable", error.what());
			}
		}
		if (DimensionsChanged && Host.ActivePlaySession) Host.ActivePlaySession->Resize(*Width, *Height);
		Host.ViewportEffectsSettings = Effects;
		Host.ViewportGraphicsSettings = Graphics;
		if (Host.ViewportRenderer) {
			Host.ViewportRenderer->SetEffectsQuality(GetPlayerEffectsQuality(Effects));
			Host.ViewportRenderer->SetGraphicsQuality(Graphics);
		}
		if (EffectsChanged) Host.RetirePresentedEditFrames();
		return Command.Reply({
			{"ViewportVersion", Host.ViewportLatestFrameMailbox ? 2 : 1},
			{"Generation", Host.ViewportGeneration}, {"Width", *Width}, {"Height", *Height},
			{"Format", Host.ViewportLatestFrameMailbox ? "BGRA8" : "RGB8"},
			{"GraphicsQuality", GraphicsQuality()},
		});
	}

	std::string EditorHost::ViewportCommands::SetCamera() const {
		auto &Camera = *Host.ViewportCamera;
		if (!HasOnlyFields(Params, {"Position", "Target", "FieldOfView", "CameraRevision"}) ||
			!Params.contains("Position") || !Params.contains("Target"))
			return Command.Fail("MalformedRequest", "Camera Position and Target are required");
		auto Position = DecodeVector3(Params["Position"]);
		auto Target = DecodeVector3(Params["Target"]);
		if (!Position || !Target || glm::length(*Target - *Position) < 1e-4f)
			return Command.Fail("InvalidCamera", "Camera vectors are invalid or coincident");
		float FieldOfView = Camera.VerticalFieldOfView;
		if (Params.contains("FieldOfView")) {
			if (!Params["FieldOfView"].is_number())
				return Command.Fail("InvalidCamera", "FieldOfView must be numeric");
			FieldOfView = Params["FieldOfView"].get<float>();
			if (!std::isfinite(FieldOfView) || FieldOfView < 1.0f || FieldOfView > 120.0f)
				return Command.Fail("InvalidCamera", "FieldOfView is out of range");
		}
		std::optional<std::uint64_t> RequestedCameraRevision;
		if (Params.contains("CameraRevision")) {
			if (!Params["CameraRevision"].is_number_unsigned() ||
				Params["CameraRevision"].get<std::uint64_t>() == 0)
				return Command.Fail("InvalidCamera", "CameraRevision must be a nonzero unsigned integer");
			RequestedCameraRevision = Params["CameraRevision"].get<std::uint64_t>();
			if (*RequestedCameraRevision < Host.ViewportCameraRevision)
				return Command.Fail("StaleCamera", "CameraRevision is older than the accepted editor camera state");
		}
		const auto NextCamera = MakeLookAtRenderCameraInput(*Position, *Target, {0.0f, 1.0f, 0.0f}, FieldOfView);
		if (Camera.Position != NextCamera.Position || Camera.LookDirection != NextCamera.LookDirection ||
			Camera.UpDirection != NextCamera.UpDirection || Camera.VerticalFieldOfView != NextCamera.VerticalFieldOfView) {
			// Display may lag the camera. Retire the old ray's pick receipt,
			// including reused revisions, without starving optional images.
			Host.RetirePresentedEditFrames(false);
		}
		Camera = NextCamera;
		if (RequestedCameraRevision) Host.ViewportCameraRevision = *RequestedCameraRevision;
		else if (Host.ViewportCameraRevision != std::numeric_limits<std::uint64_t>::max()) {
			++Host.ViewportCameraRevision;
		}
		if (!Host.ActivePlaySession || !Host.ActivePlaySession->IsRootDebugPaused())
			Host.LastViewportPublication.reset();
		Host.Schedule->RequestViewport(std::chrono::steady_clock::now());
		terrain::trace::Event("HostCameraAccepted", Host.ViewportCameraRevision, Host.ViewportGeneration);
		return Command.Reply({
			{"Position", {Position->x, Position->y, Position->z}},
			{"Target", {Target->x, Target->y, Target->z}},
			{"FieldOfView", FieldOfView}, {"CameraRevision", Host.ViewportCameraRevision},
		});
	}

	std::string EditorHost::ViewportCommands::Capture() const {
		if (!Params.empty())
			return Command.Fail("MalformedRequest", "CaptureViewport takes no parameters");
		if (Host.GuiPreview && Host.Schedule->Presenting() && Host.ViewportLatestFrameMailbox && !Host.ActivePlaySession)
			return Command.Fail("ViewportTransportActive", "Read the GUI preview from the active frame transport");
		if (Host.ViewportWidth == 0 || Host.ViewportHeight == 0)
			return Command.Fail("ViewportRequired", "ConfigureViewport must succeed first");
		const auto Surface = Host.ViewportMode();
		if (!Surface)
			return Command.Fail("PlaySessionExited", "Stop the exited Play session before capturing the Edit viewport");
		try {
			Host.EnsureViewportRenderer();
			Json PlayIdentity = nullptr;
			const char *Mode = "Edit";
			if (*Surface == LatestFrameMailboxLayout::Mode::Play) {
				Host.ConsumePlayRenderPublications(Host.ViewportRenderer.get());
				if (Host.ViewportRenderer->GetPresentationReadiness().RequiresFullResync)
					Host.ActivePlaySession->RequestRenderFullResync();
				Host.ActivePlaySession->Step();
				if (Host.ActivePlaySession->GetState() != PlaySessionState::Running) {
					Host.LastPlaySessionState = Host.ActivePlaySession->GetState();
					Host.AdvanceViewportGeneration();
					Host.ViewportRenderer.reset();
					return Command.Fail("PlaySessionExited", "Runtime exited while capturing the viewport");
				}
				Host.ConsumePlayRenderPublications(Host.ViewportRenderer.get());
				if (!Host.LastViewportPublication)
					return Command.Fail("PlaySessionFailed", "Runtime produced no render publication");
				PlayIdentity = std::to_string(Host.ActivePlaySession->GetId().Value);
				Mode = "Play";
			} else {
				if (Host.ViewportRenderer->GetPresentationReadiness().RequiresFullResync) Host.ViewportPublisher->RequestFullResync();
				Host.PublishEditViewport(*Space, *Host.ViewportCamera);
			}
			if (Host.ViewportProjection.GetLastPublicationId() != Host.LastViewportPublication->Id)
				(void)Host.ViewportProjection.Apply(*Host.LastViewportPublication);
			auto Frame = Host.ViewportRenderer->Capture(Host.LastViewportPublication);
			Host.PresentationState->NativeResyncRequested = false;
			Host.PresentationState->Last.RenderSubmission = Frame.RenderSubmission;
			Host.PresentationState->Last.GpuReadbackWait = Frame.GpuReadbackWait;
			Host.PresentationState->Last.CpuExtraction = Frame.CpuExtraction;
			if (Host.ActivePlaySession) Host.ActivePlaySession->PollSourcePreparation();
			if (Host.ActivePlaySession && PlayIdentity.is_string())
				Host.ActivePlaySession->AcknowledgePresentation(Host.LastViewportPublication->Id);
			if (Host.ViewportFrameRing) {
				const auto Timestamp = static_cast<std::uint64_t>(
					std::chrono::duration_cast<std::chrono::nanoseconds>(
						std::chrono::steady_clock::now().time_since_epoch()
					).count()
				);
				const auto Sequence = Host.ViewportFrameRing->Publish(
					Frame.Width, Frame.Height, Frame.RgbPixels, Timestamp
				);
				Host.ViewportFrameNumber = Sequence;
				Host.RecordGuiPreviewFrame(Sequence);
				return Command.Reply({
					{"ViewportVersion", 1}, {"FrameNumber", Sequence}, {"Generation", Host.ViewportGeneration},
					{"Width", Frame.Width}, {"Height", Frame.Height}, {"Format", "RGB8"},
					{"Transport", "SharedMemoryRing"}, {"TransportVersion", SharedFrameRingLayout::Version},
					{"CaptureGraphics", CaptureGraphics()},
					{"Mode", Mode}, {"PlaySessionId", PlayIdentity},
				});
			}
			++Host.ViewportFrameNumber;
			Host.RecordGuiPreviewFrame(Host.ViewportFrameNumber);
			// Move the large RGB payload directly into the ordered response.
			Json Reply{
				{"ViewportVersion", 1}, {"FrameNumber", Host.ViewportFrameNumber}, {"Generation", Host.ViewportGeneration},
				{"Width", Frame.Width}, {"Height", Frame.Height}, {"Format", "RGB8"},
				{"Transport", "Base64"}, {"Encoding", "Base64"},
			};
			Reply["Pixels"] = EncodeBase64(Frame.RgbPixels);
			Reply["CaptureGraphics"] = CaptureGraphics();
			Reply["Mode"] = Mode;
			Reply["PlaySessionId"] = std::move(PlayIdentity);
			return Command.Reply(std::move(Reply));
		} catch (const std::exception &error) {
			Host.ViewportRenderer.reset();
			Host.ViewportPublisher->RequestFullResync();
			Host.LastViewportPublication.reset();
			Host.ViewportProjection.Clear();
			if (Host.ActivePlaySession) {
				Host.ActivePlaySession->Stop();
				Host.LastPlaySessionState = PlaySessionState::Failed;
				return Command.Fail("PlaySessionExited", error.what());
			}
			return Command.Fail("ViewportUnavailable", error.what());
		}
	}

	std::string EditorHost::ViewportCommands::Pick() const {
		if (Host.ActivePlaySession)
			return Command.Fail("PlaySessionActive", "Runtime object selection is not available during Play");
		if (Host.GuiPreview)
			return Command.Fail("GuiPreviewActive", "Use PickGuiPreview while editing the GUI preview");
		const bool Presented = Command.Method == "PickPresentedViewportV1";
		const bool ValidFields = Presented
			? HasOnlyFields(Params, {"X", "Y", "Mailbox", "FrameNumber", "Generation", "CameraRevision"})
			: HasOnlyFields(Params, {"X", "Y"});
		if (!ValidFields || !Params.contains("X") ||
			!Params["X"].is_number() || !Params.contains("Y") || !Params["Y"].is_number())
			return Command.Fail("MalformedRequest", "PickViewport requires numeric X and Y");
		if (Host.ViewportWidth == 0 || Host.ViewportHeight == 0)
			return Command.Fail("ViewportRequired", "ConfigureViewport must succeed first");
		const auto SelectedDomain = Space->GetCurrentSpatialRegion();
		const WorldRoot &ViewWorld = SelectedDomain ? static_cast<const WorldRoot &>(**SelectedDomain) : *Space;
		if (Presented) {
			if (auto Rejected = CheckPresentedFrame(Params, ViewWorld)) return *Rejected;
		}
		if (!Host.LastViewportPublication || Host.LastEditViewportSource.Domain != ViewWorld.GetObjectId() ||
			Host.LastEditViewportSource.Activation != ViewWorld.GetSpatialActivation() || (!Presented && ViewWorld.HasBlockGrids())) {
			Host.PublishEditViewport(*Space, *Host.ViewportCamera);
			// This publication is consumed by the pick projection alone. The renderer's next
			// capture must start from a full publication instead of a base it never applied.
			Host.ViewportPublisher->RequestFullResync();
		}
		if (Host.ViewportProjection.GetLastPublicationId() != Host.LastViewportPublication->Id)
			(void)Host.ViewportProjection.Apply(*Host.LastViewportPublication);
		auto PickResult = PickEditorViewport(
			Host.ViewportProjection, Params["X"].get<float>(), Params["Y"].get<float>(), &ViewWorld
		);
		return Command.Reply({
			{"Object", PickResult ? Json(JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(PickResult->Object))) : Json(nullptr)},
			{"Distance", PickResult ? Json(PickResult->Distance) : Json(nullptr)},
			{"Cell", PickResult && PickResult->Cell ? Json::array({PickResult->Cell->x,PickResult->Cell->y,PickResult->Cell->z}) : Json(nullptr)},
			{"LocalNormal", PickResult && PickResult->LocalNormal ? Json::array({PickResult->LocalNormal->x,PickResult->LocalNormal->y,PickResult->LocalNormal->z}) : Json(nullptr)},
		});
	}
}
