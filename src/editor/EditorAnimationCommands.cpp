// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorAnimationCommands.hpp"

#include "editor/EditorCommand.hpp"
#include "gargantuan/animation/AnimationTrack.hpp"
#include "gargantuan/classes/Character.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/editor/AnimationPreview.hpp"
#include "gargantuan/editor/CharacterCompositionInspection.hpp"
#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/editor/SharedFrameRing.hpp"
#include "gargantuan/services/AssetService.hpp"

#include <algorithm>
#include <cmath>
#include <magic_enum/magic_enum.hpp>
#include <stdexcept>
#include <utility>

namespace gargantuan::editor_detail {
	AnimationPreviewJob::~AnimationPreviewJob() = default;

	bool IsAnimationCommand(std::string_view Method) {
		return Method == "GetCharacterComposition" || Method == "GetAnimationRig" ||
			Method == "OpenAnimationPreview" || Method == "ControlAnimationPreview" ||
			Method == "CaptureAnimationPreview" || Method == "CloseAnimationPreview";
	}

	namespace {
		Json DescribeAnimationRig(const std::shared_ptr<AssetService> &Assets, std::string Reference) {
			if (!Assets || !AssetReference::Parse(Reference))
				throw std::invalid_argument("A strict asset reference is required");
			if (auto Clip = Assets->ResolveAnimation(Reference); Clip && Clip->Value.SkeletonAsset)
				Reference = "asset://" + Clip->Value.SkeletonAsset->ToString();
			const auto Mesh = Assets->ResolveMeshResource(Reference);
			if (!Mesh || !Mesh->Value.Skeleton || !Mesh->Value.Skeleton->Joints)
				throw std::invalid_argument("Select an available skinned Mesh or Animation asset");
			const auto Record = Assets->GetAsset(Reference);
			const auto &Skeleton = *Mesh->Value.Skeleton;
			Json Joints = Json::array(), Clips = Json::array();
			for (const auto &Joint : *Skeleton.Joints) {
				const auto Separator = Joint.Path.find_last_of('/');
				Joints.push_back({{"Name", Joint.Path.substr(Separator == std::string::npos ? 0 : Separator + 1)},
					{"Path", Joint.Path}, {"Parent", Joint.Parent},
					{"Translation", {Joint.BindTranslation.x, Joint.BindTranslation.y, Joint.BindTranslation.z}},
					{"Rotation", {Joint.BindRotation.x, Joint.BindRotation.y, Joint.BindRotation.z, Joint.BindRotation.w}},
					{"Scale", {Joint.BindScale.x, Joint.BindScale.y, Joint.BindScale.z}}});
			}
			std::size_t ChannelCount = 0;
			for (const auto &Entry : Assets->GetCatalog(false)) {
				if (Entry.Kind != AssetKind::Animation || !Entry.Asset) continue;
				const auto &Clip = std::get<ImportedAnimation>(*Entry.Asset);
				if (Clip.SkeletonCompatibilityId != Skeleton.CompatibilityId) continue;
				ChannelCount += Clip.Tracks ? Clip.Tracks->size() : 0;
				if (Clips.size() >= 256 || ChannelCount > 4096)
					throw std::length_error("Rig inspection exceeds the 256 clip / 4096 channel response bound");
				Json Channels = Json::array();
				if (Clip.Tracks) for (const auto &Track : *Clip.Tracks)
					Channels.push_back({{"JointPath", Track.JointPath},
						{"TranslationInterpolation", Track.TranslationInterpolation == AssetAnimationInterpolation::Step ? "STEP" : "LINEAR"},
						{"RotationInterpolation", Track.RotationInterpolation == AssetAnimationInterpolation::Step ? "STEP" : "LINEAR"},
						{"ScaleInterpolation", Track.ScaleInterpolation == AssetAnimationInterpolation::Step ? "STEP" : "LINEAR"},
						{"TranslationKeys", Track.TranslationKeys ? Track.TranslationKeys->size() : 0},
						{"RotationKeys", Track.RotationKeys ? Track.RotationKeys->size() : 0},
						{"ScaleKeys", Track.ScaleKeys ? Track.ScaleKeys->size() : 0}});
				Clips.push_back({{"Reference", Entry.Reference.Value}, {"Name", Entry.Name},
					{"ContentRevision", Entry.ContentRevision}, {"Duration", Clip.Duration}, {"Channels", std::move(Channels)}});
			}
			return {{"RigVersion", 1}, {"MeshReference", Reference}, {"ContentRevision", Record->ContentRevision},
				{"Diagnostic", Record->Diagnostic ? Json{{"Code", Record->Diagnostic->Code}, {"Message", Record->Diagnostic->Message}} : Json(nullptr)},
				{"SkeletonCompatibilityId", Skeleton.CompatibilityId.ToString()}, {"Joints", std::move(Joints)},
				{"Clips", std::move(Clips)},
				{"BoundsMinimum", {Mesh->Value.Bounds.Minimum.x, Mesh->Value.Bounds.Minimum.y, Mesh->Value.Bounds.Minimum.z}},
				{"BoundsMaximum", {Mesh->Value.Bounds.Maximum.x, Mesh->Value.Bounds.Maximum.y, Mesh->Value.Bounds.Maximum.z}}};
		}

		Json EncodeCharacterComposition(const CharacterCompositionResult &Inspection) {
			auto EncodeId = [](ObjectId Value) -> Json {
				return Value.IsValid() ? JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Value)) : Json(nullptr);
			};
			auto EncodeAsset = [](const CharacterCompositionAsset &Value) {
				return Json{
					{"Reference", Value.Reference},
					{"AssetId", Value.Id ? Json(Value.Id->ToString()) : Json(nullptr)},
					{"ContentId", Value.ContentId.IsValid() ? Json(Value.ContentId.ToString()) : Json(nullptr)},
					{"ContentRevision", Value.ContentRevision}, {"State", GetAssetStateName(Value.State)},
					{"Available", Value.Available},
				};
			};
			Json Meshes = Json::array(), Attachments = Json::array(), Issues = Json::array();
			for (const auto &Value : Inspection.Meshes) {
				Meshes.push_back({
					{"Object", EncodeId(Value.Object)}, {"Mesh", EncodeAsset(Value.Mesh)},
					{"Material", Value.Material ? EncodeAsset(*Value.Material) : Json(nullptr)},
					{"SkeletonCompatibilityId", Value.SkeletonCompatibilityId.IsValid()
						? Json(Value.SkeletonCompatibilityId.ToString()) : Json(nullptr)},
					{"JointCount", Value.JointCount}, {"AnimatorCount", Value.AnimatorCount},
					{"IsRootPart", Value.IsRootPart}, {"Anchored", Value.Anchored},
					{"CanCollide", Value.CanCollide}, {"StaticMeshCollision", Value.StaticMeshCollision},
				});
			}
			for (const auto &Value : Inspection.Attachments) {
				Attachments.push_back({
					{"Object", EncodeId(Value.Object)}, {"OwnerMesh", EncodeId(Value.OwnerMesh)},
					{"JointPath", Value.JointPath}, {"JointPathExists", Value.JointPathExists},
				});
			}
			for (const auto &Value : Inspection.Issues) {
				Issues.push_back({
					{"Code", std::string(magic_enum::enum_name(Value.Code))},
					{"Severity", std::string(magic_enum::enum_name(Value.Severity))},
					{"Object", EncodeId(Value.Object)}, {"Reference", Value.Reference},
				});
			}
			return {
				{"Character", EncodeId(Inspection.Character)},
				{"RootPart", Inspection.RootPart ? EncodeId(*Inspection.RootPart) : Json(nullptr)},
				{"Complete", Inspection.Complete}, {"Valid", Inspection.Valid},
				{"ObjectsVisited", Inspection.ObjectsVisited}, {"Meshes", std::move(Meshes)},
				{"Attachments", std::move(Attachments)}, {"Issues", std::move(Issues)},
			};
		}

		void EncodePreviewBlendState(Json &Result, const AnimationPreview &Preview) {
			Result["BlendVersion"] = 1;
			Result["BlendWeight"] = Preview.GetBlendWeight();
			const auto Primary = Preview.GetTrack(AnimationPreviewClipSlot::Primary);
			const auto Secondary = Preview.GetTrack(AnimationPreviewClipSlot::Secondary);
			Result["PrimaryTimePosition"] = Primary ? Json(Primary->GetTimePosition()) : Json(nullptr);
			Result["PrimaryPlaybackState"] = Primary ? Json(magic_enum::enum_name(Primary->GetPlaybackState())) : Json(nullptr);
			Result["SecondaryTimePosition"] = Secondary ? Json(Secondary->GetTimePosition()) : Json(nullptr);
			Result["SecondaryPlaybackState"] = Secondary ? Json(magic_enum::enum_name(Secondary->GetPlaybackState())) : Json(nullptr);
		}

		std::string InspectCharacter(const EditorCommand &Command, DataModel *World, bool HasSnapshot) {
			const auto &Params = Command.Params;
			if (!Command.Security.HasCapability(ScriptCapability::ReadDataModel))
				return Command.Fail("Unauthorized", "Character inspection requires ReadDataModel");
			if (!World)
				return Command.Fail("NoProjectLoaded", "No project is loaded");
			if (!HasSnapshot)
				return Command.Fail("SnapshotRequired", "GetSnapshot must establish the project scope");
			if (!HasOnlyFields(Params, {"CharacterCompositionVersion", "Scope", "Object"}) ||
				!Params.contains("CharacterCompositionVersion") || !Params.contains("Scope") || !Params.contains("Object"))
				return Command.Fail("MalformedRequest", "Character inspection requires version, Scope and Object");
			const auto Version = JsonCodec::DecodeUnsigned32(Params["CharacterCompositionVersion"]);
			const auto Scope = JsonCodec::DecodeObjectId(Params["Scope"]);
			const auto Object = JsonCodec::DecodeObjectId(Params["Object"]);
			if (!Version || !Scope || !Object)
				return Command.Fail("MalformedRequest", "Character inspection identities/version are malformed");
			if (*Version != 1)
				return Command.Fail("UnsupportedCapabilityVersion", "Unsupported CharacterComposition version");
			if (Scope->ToObjectId() != World->GetObjectId())
				return Command.Fail("StaleProject", "Character inspection belongs to another project scope");
			const auto Target = ObjectRegistry::Get().Lookup(Object->ToObjectId());
			if (!Target || Target->GetDestroyed() || Target->IsDestroying() ||
				Target->GetReplicationScopeId() != World->GetObjectId())
				return Command.Fail("StaleObject", "Character inspection target is not live in this project");
			const auto CharacterValue = std::dynamic_pointer_cast<Character>(Target);
			if (!CharacterValue)
				return Command.Fail("InvalidCharacter", "Select a Character or KinematicCharacter");
			const auto ExistingAssets = World->FindService("AssetService");
			const auto Assets = ExistingAssets ? std::dynamic_pointer_cast<AssetService>(*ExistingAssets) : nullptr;
			auto Result = EncodeCharacterComposition(InspectCharacterComposition(CharacterValue, Assets));
			Result["CharacterCompositionVersion"] = 1;
			Result["Context"] = "Authoring";
			Result["Scope"] = JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(World->GetObjectId()));
			Result["AuthoritativeRevision"] = World->GetAuthoritativeRevision();
			return Command.Reply(std::move(Result));
		}

		std::string Control(const EditorCommand &Command, AnimationPreviewJob &Preview) {
			const auto &Params = Command.Params;
			if (!HasOnlyFields(Params, {"PreviewId", "Action", "Value", "Slot", "BlendVersion"}) ||
				!Params.contains("Action") || !Params["Action"].is_string())
				return Command.Fail("MalformedRequest", "Control requires Action and optional Value");
			const auto Action = Params["Action"].get<std::string>();
			const bool BlendAction = Params.contains("Slot") || Action == "BlendWeight" || Action == "ClearSecondaryClip";
			if (BlendAction || Params.contains("BlendVersion")) {
				if (!Params.contains("BlendVersion") || JsonCodec::DecodeUnsigned32(Params["BlendVersion"]) != 1)
					return Command.Fail("UnsupportedCapabilityVersion", "Blend controls require BlendVersion 1");
			}
			auto Slot = AnimationPreviewClipSlot::Primary;
			if (Params.contains("Slot")) {
				if (!Params["Slot"].is_string() ||
					(Params["Slot"] != "Primary" && Params["Slot"] != "Secondary"))
					return Command.Fail("MalformedRequest", "Slot must be Primary or Secondary");
				if (Params["Slot"] == "Secondary") Slot = AnimationPreviewClipSlot::Secondary;
			}
			auto Track = Preview.Scene->GetTrack(Slot);
			if (Action == "Clip" && Params.contains("Value") && Params["Value"].is_string())
				Preview.Scene->SelectClip(Slot, Params["Value"].get<std::string>());
			else if (Action == "ClearSecondaryClip" && !Params.contains("Value") && !Params.contains("Slot"))
				Preview.Scene->ClearSecondaryClip();
			else if (Action == "BlendWeight" && Params.contains("Value") &&
				Params["Value"].is_number() && !Params.contains("Slot")) {
				const auto Value = Params["Value"].get<float>();
				if (!std::isfinite(Value) || Value < 0.0f || Value > 1.0f)
					return Command.Fail("InvalidPlayback", "Blend weight must be finite and within 0..1");
				if (!Preview.Scene->GetTrack(AnimationPreviewClipSlot::Primary) ||
					!Preview.Scene->GetTrack(AnimationPreviewClipSlot::Secondary))
					return Command.Fail("ClipRequired", "Select both compatible clips before blending");
				Preview.Scene->SetBlendWeight(Value);
			}
			else if (!Track) return Command.Fail("ClipRequired", "Select a clip first");
			else if (Action == "Play" && !Params.contains("Value")) {
				if (Track->GetPlaybackState() == Enums::AnimationPlaybackState::Paused) Track->Resume();
				else Track->Play();
			}
			else if (Action == "Pause" && !Params.contains("Value")) Track->Pause();
			else if ((Action == "Stop" || Action == "Reset") && !Params.contains("Value")) Track->Stop();
			else if (Action == "Loop" && Params.contains("Value") && Params["Value"].is_boolean()) Track->SetLooped(Params["Value"].get<bool>());
			else if ((Action == "Seek" || Action == "Speed") && Params.contains("Value") && Params["Value"].is_number()) {
				const auto Value = Params["Value"].get<float>();
				if (!std::isfinite(Value) || Value < 0 || (Action == "Speed" && Value > AnimationTrack::MaximumSpeed))
					return Command.Fail("InvalidPlayback", "Playback value is out of bounds");
				if (Action == "Seek") {
					if (Track->GetPlaybackState() == Enums::AnimationPlaybackState::Stopped) { Track->Play(); Track->Pause(); }
					Track->SetTimePosition(Value);
				} else Track->SetSpeed(Value);
			} else return Command.Fail("MalformedRequest", "Invalid animation control action/value");
			Preview.Scene->Step(0.0f);
			Preview.LastStep = std::chrono::steady_clock::now();
			Json Result = {{"PreviewId", std::to_string(Preview.Id)}};
			if (Params.contains("BlendVersion")) EncodePreviewBlendState(Result, *Preview.Scene);
			return Command.Reply(std::move(Result));
		}

		std::string Capture(const EditorCommand &Command, AnimationPreviewJob &Preview) {
			const auto &Params = Command.Params;
			if (!HasOnlyFields(Params, {"PreviewId", "Width", "Height", "Position", "Target"}) ||
				!Params.contains("Width") || !Params.contains("Height") ||
				!Params["Width"].is_number_unsigned() || !Params["Height"].is_number_unsigned() ||
				!Params.contains("Position") || !Params.contains("Target"))
				return Command.Fail("MalformedRequest", "Capture requires bounded dimensions and camera Position/Target");
			const auto Width = JsonCodec::DecodeUnsigned32(Params["Width"]), Height = JsonCodec::DecodeUnsigned32(Params["Height"]);
			const auto Position = DecodeVector3(Params["Position"]), Target = DecodeVector3(Params["Target"]);
			if (!Width || !Height || *Width == 0 || *Height == 0 || *Width > 1024 || *Height > 1024 ||
				!Position || !Target || glm::length(*Position - *Target) < 0.001f)
				return Command.Fail("MalformedRequest", "Invalid preview camera or dimensions");
			if (glm::length(glm::cross(glm::normalize(*Target - *Position), glm::vec3(0, 1, 0))) < 0.001f)
				return Command.Fail("MalformedRequest", "Preview camera direction is parallel to its up axis");
			const auto Now = std::chrono::steady_clock::now();
			Preview.Scene->Step(std::min(60.0f, std::chrono::duration<float>(Now - Preview.LastStep).count()));
			Preview.LastStep = Now;
			if (!Preview.Renderer) Preview.Renderer = std::make_unique<EditorViewportRenderer>(*Width, *Height);
			else Preview.Renderer->Resize(*Width, *Height);
			auto Publication = Preview.Scene->Publish(MakeLookAtRenderCameraInput(*Position, *Target, {0, 1, 0}), *Width, *Height);
			auto Frame = Preview.Renderer->Capture(Publication);
			Json Result = {{"PreviewId", std::to_string(Preview.Id)}, {"Width", *Width}, {"Height", *Height}, {"Format", "RGB8"}};
			if (Preview.Ring) {
				Result["FrameNumber"] = Preview.Ring->Publish(*Width, *Height, Frame.RgbPixels,
					static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(Now.time_since_epoch()).count()));
			} else Result["Pixels"] = EncodeBase64(Frame.RgbPixels);
			if (auto Track = Preview.Scene->GetTrack()) {
				Result["TimePosition"] = Track->GetTimePosition();
				Result["PlaybackState"] = magic_enum::enum_name(Track->GetPlaybackState());
			}
			Json Positions = Json::array();
			if (auto Pose = Preview.Scene->GetPose(); Pose && Pose->JointModelTransforms)
				for (const auto &Transform : *Pose->JointModelTransforms) Positions.push_back({Transform[3].x, Transform[3].y, Transform[3].z});
			Result["JointPositions"] = std::move(Positions);
			EncodePreviewBlendState(Result, *Preview.Scene);
			return Command.Reply(std::move(Result));
		}
	}

	std::string HandleAnimationCommand(
		const EditorCommand &Command, DataModel *World, bool HasSnapshot,
		std::unique_ptr<AnimationPreviewJob> &Active, std::uint64_t &NextId
	) {
		const auto &Params = Command.Params;
		const auto Method = Command.Method;
		if (Method == "GetCharacterComposition") return InspectCharacter(Command, World, HasSnapshot);
		if (!Command.Security.HasCapability(ScriptCapability::ReadDataModel) ||
			(Method != "GetAnimationRig" && !Command.Security.HasCapability(ScriptCapability::ViewportControl)))
			return Command.Fail("Unauthorized", "Animation access requires ReadDataModel and preview requires ViewportControl");
		if (!World)
			return Command.Fail("NoProjectLoaded", "No project is loaded");
		if (Method == "GetAnimationRig" || Method == "OpenAnimationPreview") {
			if (!HasOnlyFields(Params, {"Reference"}) || !Params.contains("Reference") || !Params["Reference"].is_string())
				return Command.Fail("MalformedRequest", "A strict asset Reference is required");
			auto Assets = std::dynamic_pointer_cast<AssetService>(World->GetService("AssetService"));
			auto Rig = DescribeAnimationRig(Assets, Params["Reference"].get<std::string>());
			if (Method == "GetAnimationRig") return Command.Reply(std::move(Rig));
			if (Active)
				return Command.Fail("PreviewActive", "Close the current Animation Preview first");
			if (NextId == 0) throw std::overflow_error("Animation Preview identity exhausted");
			auto Candidate = std::make_unique<AnimationPreviewJob>();
			Candidate->Id = NextId++;
			Candidate->Scene = std::make_unique<AnimationPreview>(Assets->CaptureProjectAssets(), Rig["MeshReference"].get<std::string>());
			Json Transport = {{"Transport", "Base64"}};
			if (SharedFrameRing::IsSupported()) {
				Candidate->Ring = std::make_unique<SharedFrameRing>();
				Transport = {{"Transport", "SharedMemoryRing"}, {"Version", SharedFrameRingLayout::Version},
					{"Name", Candidate->Ring->GetName()}, {"MappingBytes", Candidate->Ring->GetMappingBytes()},
					{"HeaderBytes", SharedFrameRingLayout::HeaderBytes}, {"SlotCount", SharedFrameRingLayout::SlotCount},
					{"SlotHeaderBytes", SharedFrameRingLayout::SlotHeaderBytes}, {"SlotStride", SharedFrameRingLayout::SlotStride},
					{"MaximumPayloadBytes", SharedFrameRingLayout::MaximumPayloadBytes}, {"PixelFormat", "RGB8"}};
			}
			Json Result{{"PreviewId", std::to_string(Candidate->Id)}};
			Result["Rig"] = std::move(Rig);
			Result["FrameTransport"] = std::move(Transport);
			Active = std::move(Candidate);
			return Command.Reply(std::move(Result));
		}

		auto Id = Params.contains("PreviewId") ? DecodeCanonicalDecimal(Params["PreviewId"]) : std::nullopt;
		if (!Id || !Active || Active->Id != *Id)
			return Command.Fail("StalePreview", "PreviewId is not the active owned preview");
		if (Method == "CloseAnimationPreview") {
			if (!HasOnlyFields(Params, {"PreviewId"}))
				return Command.Fail("MalformedRequest", "Close accepts only PreviewId");
			Active.reset();
			return Command.Reply({{"Closed", true}});
		}
		if (Method == "ControlAnimationPreview") return Control(Command, *Active);
		return Capture(Command, *Active);
	}
}
