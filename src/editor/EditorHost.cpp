#include "packaging/ApplicationTemplate.hpp"
#include "gargantuan/runtime/ApplicationPresentation.hpp"
// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "gargantuan/editor/EditorHost.hpp"
#include "editor/EditorViewportCommands.hpp"
#include "editor/EditorAnimationCommands.hpp"
#include "editor/EditorProjectCommands.hpp"

#include "gargantuan/InstanceProperty.hpp"
#include "gargantuan/Log.hpp"
#include "gargantuan/classes/LuaSourceContainer.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "editor/EditorTerrainAuthoring.hpp"
#include "terrain/ScenePersistence.hpp"
#include "gargantuan/filesystem/Paths.hpp"
#include "gargantuan/filesystem/SourceMount.hpp"
#include "editor/EditorPackaging.hpp"
#include "gargantuan/persistence/LocalPersistenceProvider.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/reflection/PreRunRegistration.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "gargantuan/runtime/Snapshot.hpp"
#include "gargantuan/runtime/WireCodec.hpp"
#include "gargantuan/runtime/WireJournal.hpp"
#include "gargantuan/services/AssetService.hpp"
#include "gargantuan/services/InputService.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "serialization/JsonCodec.hpp"
#include "editor/EditorHistoryCommands.hpp"
#include "editor/EditorMutationCommands.hpp"
#include "editor/EditorCommand.hpp"
#include "editor/EditorSchemaDiscovery.hpp"
#include "editor/StreamingDiagnosticsEncoding.hpp"
#include "editor/EditorAuthoring.hpp"
#include "editor/EditorBlockGridCommands.hpp"
#include "editor/EditorHostSchedule.hpp"
#include "editor/EditorViewportPresentation.hpp"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_stdinc.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <magic_enum/magic_enum.hpp>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <unordered_set>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace gargantuan {
	namespace {
		using Json = JsonCodec::Json;
		using editor_detail::ErrorResponse;
		using editor_detail::SerializeBoundedResponse;
		using editor_detail::SuccessResponse;
		using JsonCodec::HasOnlyFields;
		using editor_detail::DecodeCanonicalDecimal;
		using editor_detail::EncodeBase64;
		using editor_detail::EncodeProjectState;
		using editor_detail::ObjectEdit;
		[[nodiscard]] constexpr bool IsPlayPhysicalKey(std::uint32_t Value) {
			return Value == static_cast<std::uint32_t>(PhysicalKey::Unknown) ||
				(Value >= static_cast<std::uint32_t>(PhysicalKey::A) && Value <= static_cast<std::uint32_t>(PhysicalKey::Space)) ||
				(Value >= static_cast<std::uint32_t>(PhysicalKey::Right) && Value <= static_cast<std::uint32_t>(PhysicalKey::Up)) ||
				(Value >= static_cast<std::uint32_t>(PhysicalKey::LeftControl) && Value <= static_cast<std::uint32_t>(PhysicalKey::RightMeta));
		}

		[[nodiscard]] constexpr bool IsPlayLogicalKey(std::uint32_t Value) {
			return Value == static_cast<std::uint32_t>(LogicalKey::Backspace) ||
				Value == static_cast<std::uint32_t>(LogicalKey::Tab) ||
				(Value >= static_cast<std::uint32_t>(LogicalKey::Clear) && Value <= static_cast<std::uint32_t>(LogicalKey::Return)) ||
				Value == static_cast<std::uint32_t>(LogicalKey::Pause) ||
				Value == static_cast<std::uint32_t>(LogicalKey::Escape) ||
				Value == static_cast<std::uint32_t>(LogicalKey::Space) ||
				(Value >= static_cast<std::uint32_t>(LogicalKey::QuotedDouble) && Value <= static_cast<std::uint32_t>(LogicalKey::At)) ||
				(Value >= static_cast<std::uint32_t>(LogicalKey::LeftBracket) && Value <= static_cast<std::uint32_t>(LogicalKey::Delete)) ||
				(Value >= static_cast<std::uint32_t>(LogicalKey::KeypadZero) && Value <= static_cast<std::uint32_t>(LogicalKey::F15)) ||
				(Value >= static_cast<std::uint32_t>(LogicalKey::NumLock) && Value <= static_cast<std::uint32_t>(LogicalKey::Undo)) ||
				Value == static_cast<std::uint32_t>(LogicalKey::Unknown);
		}

		Json ParseGeneratedJson(std::string_view Encoded, std::string_view Name) {
			auto Parsed = JsonCodec::Parse(Encoded, EditorHostMaximumResponseBytes, Name);
			if (!Parsed) throw std::runtime_error(Parsed.error().Format());
			return std::move(*Parsed);
		}

		Json EncodeCursor(ChangeCursor cursor) {
			return Json{
				{"Scope", JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(cursor.Scope))},
				{"NextSequence", cursor.NextSequence},
			};
		}

		void AddEditorPropertyValues(
			Json &Snapshot,
			const ScriptSecurityContext &Security,
			ObjectId Scope
		) {
			if (!Snapshot.contains("Objects") || !Snapshot["Objects"].is_array())
				throw std::runtime_error("Editor snapshot object collection is malformed");
			std::unordered_set<WireObjectId> Visible;
			for (const auto &Encoded : Snapshot["Objects"]) {
				auto Id = JsonCodec::DecodeObjectId(Encoded["Id"]);
				if (!Id) throw std::runtime_error("Editor snapshot object identity is malformed");
				Visible.insert(*Id);
			}
			for (auto &Encoded : Snapshot["Objects"]) {
				auto Id = JsonCodec::DecodeObjectId(Encoded["Id"]);
				auto InstanceValue = Id ? ObjectRegistry::Get().Lookup(Id->ToObjectId()) : nullptr;
				auto *Definition = InstanceValue ? InstanceClassRegistry::GetDefinition(InstanceValue.get()) : nullptr;
				if (!InstanceValue || !Definition || InstanceValue->GetReplicationScopeId() != Scope)
					throw std::runtime_error("Editor snapshot object is not live in the requested scope");
				Json Values = Json::object();
				std::vector<std::string> Names;
				Names.reserve(Definition->AllProperties.size());
				for (const auto &[Name, Property] : Definition->AllProperties) {
					if (!Property->Signal && !Property->CustomSchemaPropertyType &&
						Property->SemanticType != InstanceProperty::DataType::Unsupported)
						Names.push_back(Name);
				}
				std::ranges::sort(Names);
				for (const auto &Name : Names) {
					const auto *Property = Definition->AllProperties.at(Name);
					if (!Property->Read || !Property->CanRead(Security) ||
						static_cast<int>(Enums::Permission::None) < static_cast<int>(Property->ReadPermission)) continue;
					auto Value = InstanceValue->ReadPropertyWireValue(Name);
					if (!Value) continue;
					if (const auto *Reference = std::get_if<WireObjectReference>(&*Value);
						Reference && !Visible.contains(Reference->Object)) continue;
					Values[Name] = JsonCodec::EncodeWireValue(*Value);
				}
				Encoded["EditorProperties"] = std::move(Values);
			}
			Snapshot["EditorPropertyValuesVersion"] = 1;
		}

		Json EncodeCapabilities(const ScriptCapabilitySet &capabilities) {
			Json result = Json::array();
			for (const auto capability : {
				ScriptCapability::ReadDataModel,
				ScriptCapability::MutateDataModel,
				ScriptCapability::EditorCommands,
				ScriptCapability::SelectionAccess,
				ScriptCapability::ViewportControl,
				ScriptCapability::FilesystemRead,
				ScriptCapability::FilesystemWrite,
				ScriptCapability::ProcessControl,
				ScriptCapability::NetworkSend,
				ScriptCapability::NetworkReceive,
				ScriptCapability::DefineSchema,
			}) {
				if (capabilities.Contains(capability)) result.push_back(GetScriptCapabilityName(capability));
			}
			return result;
		}

		bool IsAuthoringMethod(std::string_view Method, ObjectEdit Edit) {
			if (Edit != ObjectEdit::None) return true;
			return Method == "OpenProject" || Method == "CreateProject" || Method == "SaveProject" ||
				Method == "SaveProjectAs" || Method == "BeginTransaction" || Method == "CommitTransaction" ||
				Method == "Undo" || Method == "Redo" ||
				Method == "SetPreRunSource" || Method == "ValidatePreRun" ||
				Method == "ImportGasModel" || Method == "OpenGasPlace" ||
				Method == "ImportAsset" || Method == "ReimportAsset" || Method == "DeleteAsset" ||
				Method == "StartPackageBuild" || Method == "SubmitTerrainBrush" || Method == "EditBlockGridRegion" ||
				Method == "DefineBlockGridBlock" || Method == "PasteBlockGridRegion" ||
				Method == "UndoTerrainEdit" || Method == "RedoTerrainEdit" || Method == "CancelTerrainEdit";
		}

		std::optional<PlaySessionId> DecodePlaySessionId(const Json &Value) {
			const auto Parsed = DecodeCanonicalDecimal(Value);
			return Parsed ? std::optional(PlaySessionId{*Parsed}) : std::nullopt;
		}

		struct ScriptResourceLookup {
			std::shared_ptr<LuaSourceContainer> Script;
			const char *Error = nullptr;
		};

		ScriptResourceLookup FindScriptResource(const std::shared_ptr<DataModel> &World, std::string_view SourceId) {
			// Disposable bounded traversal of the canonical graph, never a second
			// durable registry. Only a fully persistent ancestor chain can reopen.
			std::vector<std::pair<std::shared_ptr<Instance>, bool>> Pending{{World, true}};
			std::shared_ptr<LuaSourceContainer> Match;
			std::size_t Visited = 0;
			while (!Pending.empty()) {
				auto [Object, Persistent] = std::move(Pending.back());
				Pending.pop_back();
				if (++Visited > MaximumPersistenceObjects ||
					Object->Children.size() > MaximumPersistenceObjects - Visited - Pending.size())
					return {{}, "ResourceLimit"};
				if (Object->GetDestroyed() || Object->GetReplicationScopeId() != World->GetObjectId()) continue;
				Persistent = Persistent && Object->GetArchivable();
				if (Persistent) if (auto Script = std::dynamic_pointer_cast<LuaSourceContainer>(Object);
					Script && Script->GetSourceId() == SourceId) {
					if (Match) return {{}, "AmbiguousResource"};
					Match = std::move(Script);
				}
				for (const auto &Child : Object->Children) Pending.emplace_back(Child, Persistent);
			}
			return {std::move(Match), nullptr};
		}

		Json EncodeScriptBinding(const Project &ProjectValue, const std::shared_ptr<LuaSourceContainer> &Script) {
			const auto *Definition = InstanceClassRegistry::GetDefinition(Script.get());
			return {{"Version", 1}, {"ProjectId", ProjectValue.Identity.ToString()}, {"SourceId", Script->GetSourceId()},
				{"ClassSchemaId", Definition->Id.ToString()}, {"ClassDefinitionVersion", Definition->DefinitionVersion}};
		}

		Json EncodeScriptBindingResult(const Project &ProjectValue, const std::shared_ptr<DataModel> &World,
			std::uint64_t PersistedRevision, const std::shared_ptr<LuaSourceContainer> &Script) {
			return {{"Binding", EncodeScriptBinding(ProjectValue, Script)},
				{"Object", JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Script->GetObjectId()))},
				{"Scope", JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(World->GetObjectId()))},
				{"ProjectId", ProjectValue.Identity.ToString()}, {"AuthoritativeRevision", World->GetAuthoritativeRevision()},
				{"PersistedRevision", PersistedRevision}, {"IdentityOrigin", Script->WasSourceIdLoaded() ? "Loaded" : "Generated"}};
		}

		PlayScriptSources CapturePlayScriptSources(const Project &ProjectValue, const std::shared_ptr<DataModel> &World) {
			PlayScriptSources Sources{.Project = ProjectValue.Identity, .Scope = World->GetObjectId()};
			std::vector<std::shared_ptr<Instance>> Pending{World};
			std::size_t Visited = 0;
			while (!Pending.empty()) {
				auto Object = std::move(Pending.back());
				Pending.pop_back();
				if (++Visited > MaximumPersistenceObjects) return {};
				if (Object->GetDestroyed() || !Object->GetArchivable() || Object->GetReplicationScopeId() != Sources.Scope)
					continue;
				if (auto ScriptValue = std::dynamic_pointer_cast<Script>(Object)) {
					const auto *Definition = InstanceClassRegistry::GetDefinition(ScriptValue.get());
					if (Sources.Bindings.size() == PlayScriptSources::MaximumBindings ||
						!Sources.Bindings.emplace(ScriptValue->GetSourceId(), PlayScriptBinding{
							Definition->Id, Definition->DefinitionVersion, ScriptValue->GetSourceVersion(), ScriptValue->GetObjectId()}).second)
						return {};
				}
				if (Object->Children.size() > MaximumPersistenceObjects - Visited - Pending.size()) return {};
				Pending.insert(Pending.end(), Object->Children.begin(), Object->Children.end());
			}
			return Sources;
		}

		Json EncodePlayInputSnapshot(const std::shared_ptr<DataModel> &RuntimeWorld, InputService &Input) {
			const auto Snapshot = Input.Inspect();
			const auto EncodeId = [](ObjectId Id) -> Json {
				return Id.IsValid() ? Json(JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Id))) : Json(nullptr);
			};
			const auto Label = [&](ObjectId Id) -> std::string {
				const auto Object = ObjectRegistry::Get().Lookup(Id);
				if (!Object || Object->GetReplicationScopeId() != RuntimeWorld->GetObjectId()) return {};
				const auto &Name = Object->GetName();
				// Labels are presentation only. Never truncate a UTF-8 sequence or use a label as identity.
				return Name.size() <= 256 ? Name : "[name exceeds inspection limit]";
			};
			Json Result = {
				{"Version", 1}, {"Scope", EncodeId(RuntimeWorld->GetObjectId())},
				{"Revision", Snapshot.Stats.Revision}, {"MemoryBytes", Snapshot.Stats.MemoryBytes},
				{"Modifiers", Snapshot.Modifiers}, {"PressedKeys", Snapshot.PressedKeys},
				{"Contexts", Json::array()}, {"Actions", Json::array()}, {"Bindings", Json::array()},
				{"ValidationErrors", Input.GetValidationErrors()},
			};
			for (const auto &Context : Snapshot.Contexts) Result["Contexts"].push_back({
				{"Id", EncodeId(Context.Id)}, {"Name", Label(Context.Id)},
				{"Enabled", Context.Enabled}, {"Priority", Context.Priority}, {"Consume", Context.Consume},
			});
			for (const auto &Action : Snapshot.Actions) Result["Actions"].push_back({
				{"Id", EncodeId(Action.Definition.Id)}, {"Context", EncodeId(Action.Definition.Context)},
				{"Name", Label(Action.Definition.Id)},
				{"Enabled", Action.Definition.Enabled}, {"Type", magic_enum::enum_name(Action.Definition.ValueType)},
				{"Down", Action.State.Down}, {"Value", Action.State.Value},
				{"Vector", {{"X", Action.State.X}, {"Y", Action.State.Y}}},
				{"LastTransition", Action.State.LastTransition},
				{"LastReason", magic_enum::enum_name(Action.State.LastReason)},
			});
			for (const auto &Binding : Snapshot.Bindings) Result["Bindings"].push_back({
				{"Id", EncodeId(Binding.Definition.Id)}, {"Action", EncodeId(Binding.Definition.Action)},
				{"Name", Label(Binding.Definition.Id)},
				{"Enabled", Binding.Definition.Enabled}, {"Type", magic_enum::enum_name(Binding.Definition.InputKind)},
				{"Code", Binding.Definition.Code}, {"Modifiers", Binding.Definition.Modifiers},
				{"ExactModifiers", Binding.Definition.ExactModifiers},
				{"Priority", Binding.Definition.Priority}, {"Consume", Binding.Definition.Consume},
				{"Matched", Binding.Matched}, {"Active", Binding.Active},
				{"Suppressed", Binding.Suppressed}, {"Eligible", Binding.Eligible},
				{"WinningContext", EncodeId(Binding.WinningContext)},
			});
			return Result;
		}

		Json EncodePlayScriptLocation(const PlayScriptFailureLocation &Source) {
			return {
				{"Binding", {{"Version", 1}, {"ProjectId", Source.Project.ToString()}, {"SourceId", Source.SourceId},
					{"ClassSchemaId", Source.Binding.ClassSchemaId.ToString()},
					{"ClassDefinitionVersion", Source.Binding.ClassDefinitionVersion}}},
				{"Scope", JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Source.Scope))},
				{"Object", JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Source.Binding.AuthoringObject))},
				{"LaunchAuthoritativeRevision", Source.LaunchRevision},
				{"SourceVersion", Source.Binding.SourceVersion}, {"Line", Source.Line},
			};
		}

		Json EncodePlayRootDebugPause(const PlaySession &Session) {
			const auto Pause = Session.GetRootDebugPause();
			return Pause ? Json({{"Serial", Pause->Serial}, {"CanResume", Pause->CanResume},
				{"Source", EncodePlayScriptLocation(Pause->Source)}}) : Json(nullptr);
		}

		Json EncodePlayDiagnostics(std::vector<PlayDiagnostic> Diagnostics) {
			Json Result = Json::array();
			for (auto &Diagnostic : Diagnostics) {
				Json Entry = {
					{"Sequence", Diagnostic.Sequence}, {"TimestampMilliseconds", Diagnostic.TimestampMilliseconds},
					{"Severity", std::move(Diagnostic.Severity)}, {"Category", std::move(Diagnostic.Category)},
					{"Message", std::move(Diagnostic.Message)},
				};
				if (const auto &Source = Diagnostic.Source) Entry["Source"] = EncodePlayScriptLocation(*Source);
				Result.push_back(std::move(Entry));
			}
			return Result;
		}

		Json EncodeAssetRecord(const AssetRecord &Record, bool IncludeAdvancedMaterials = false) {
			Json Diagnostic = nullptr;
			if (Record.Diagnostic)
				Diagnostic = {{"Code", Record.Diagnostic->Code}, {"Message", Record.Diagnostic->Message}};
			Json Dependencies = Json::array();
			for (const auto &Dependency : Record.Dependencies) Dependencies.push_back(Dependency.ToString());
			Json Metadata = Json::object();
			// Report stored asset declarations; package geometry coverage is validated separately.
			const auto EncodeLocalBounds = [](const RenderBounds &Bounds, const char *Coverage) {
				return Json{
					{"Space", "AssetLocal"}, {"Coverage", Coverage},
					{"Minimum", {Bounds.Minimum.x, Bounds.Minimum.y, Bounds.Minimum.z}},
					{"Maximum", {Bounds.Maximum.x, Bounds.Maximum.y, Bounds.Maximum.z}},
				};
			};
			if (Record.Asset) std::visit([&](const auto &Asset) {
				using T = std::decay_t<decltype(Asset)>;
				if constexpr (std::is_same_v<T, ImportedImage>) {
					Metadata["Width"] = Asset.Width;
					Metadata["Height"] = Asset.Height;
				} else if constexpr (std::is_same_v<T, ImportedMesh>) {
					Metadata["GeometryInspectionVersion"] = 1;
					Metadata["LocalBounds"] = EncodeLocalBounds(Asset.Bounds,
						Asset.Skeleton || Asset.SkinInfluences ? "DeclaredBindPose" : "DeclaredMesh");
					Metadata["CollisionAssetId"] = Asset.CollisionAsset
						? Json(Asset.CollisionAsset->ToString()) : Json(nullptr);
					Metadata["VertexCount"] = Asset.Vertices ? Asset.Vertices->size() : 0;
					Metadata["IndexCount"] = Asset.Indices ? Asset.Indices->size() : 0;
					Metadata["SubmeshCount"] = Asset.SubmeshCount;
					Json Primitives = Json::array();
					if (Asset.Primitives) for (const auto &Primitive : *Asset.Primitives) Primitives.push_back({
							{"FirstIndex", Primitive.FirstIndex}, {"IndexCount", Primitive.IndexCount},
							{"Material", Primitive.Material ? Json(Primitive.Material->ToString()) : Json(nullptr)},
						});
					Metadata["Primitives"] = std::move(Primitives);
					if (Asset.Skeleton && Asset.Skeleton->Joints) {
						Metadata["JointCount"] = Asset.Skeleton->Joints->size();
						Metadata["SkeletonCompatibilityId"] = Asset.Skeleton->CompatibilityId.ToString();
					}
				} else if constexpr (std::is_same_v<T, ImportedCollision>) {
					Metadata["GeometryInspectionVersion"] = 1;
					Metadata["LocalBounds"] = EncodeLocalBounds(Asset.Bounds, "DeclaredCollision");
					Metadata["Representation"] = "StaticTriangles";
					Metadata["VertexCount"] = Asset.Positions ? Asset.Positions->size() : 0;
					Metadata["IndexCount"] = Asset.Indices ? Asset.Indices->size() : 0;
				} else if constexpr (std::is_same_v<T, ImportedAnimation>) {
					Metadata["Duration"] = Asset.Duration;
					Metadata["ChannelCount"] = Asset.Tracks ? Asset.Tracks->size() : 0;
					Metadata["SkeletonCompatibilityId"] = Asset.SkeletonCompatibilityId.ToString();
				} else if constexpr (std::is_same_v<T, ImportedFont>) {
					Metadata["FaceCount"] = Asset.FaceCount;
				} else if constexpr (std::is_same_v<T, ImportedMaterial>) {
					Metadata["BaseColorFactor"] = {
						Asset.BaseColorFactor[0], Asset.BaseColorFactor[1],
						Asset.BaseColorFactor[2], Asset.BaseColorFactor[3]
					};
					Metadata["BaseColorTexture"] = Asset.BaseColorTexture ?
						Json(Asset.BaseColorTexture->ToString()) : Json(nullptr);
					Metadata["MetallicFactor"] = Asset.MetallicFactor;
					Metadata["RoughnessFactor"] = Asset.RoughnessFactor;
					Metadata["NormalTexture"] = Asset.NormalTexture ?
						Json(Asset.NormalTexture->ToString()) : Json(nullptr);
					Metadata["MetallicRoughnessTexture"] = Asset.MetallicRoughnessTexture ?
						Json(Asset.MetallicRoughnessTexture->ToString()) : Json(nullptr);
					Metadata["AlphaMode"] = Asset.AlphaMode == AssetMaterialAlphaMode::Opaque ? "Opaque" :
						Asset.AlphaMode == AssetMaterialAlphaMode::Mask ? "Mask" : "Blend";
					Metadata["AlphaCutoff"] = Asset.AlphaCutoff;
					Metadata["DoubleSided"] = Asset.DoubleSided;
					if (IncludeAdvancedMaterials && Asset.HasAdvancedInputs()) {
						constexpr std::array Slots{"BaseColor", "Normal", "MetallicRoughness", "Emissive", "Occlusion"};
						constexpr std::array MinFilters{"Default", "Nearest", "Linear", "NearestMipmapNearest",
							"LinearMipmapNearest", "NearestMipmapLinear", "LinearMipmapLinear"};
						constexpr std::array MagFilters{"Default", "Nearest", "Linear"};
						constexpr std::array WrapModes{"Repeat", "MirroredRepeat", "ClampToEdge"};
						Json Samplers = Json::object();
						for (std::size_t Index = 0; Index < Slots.size(); ++Index) {
							const auto &Sampler = Asset.TextureSamplers[Index];
							if (Sampler == RenderSamplerState{}) continue;
							Samplers[Slots[Index]] = {
								{"MinFilter", MinFilters[static_cast<std::size_t>(Sampler.MinFilter)]},
								{"MagFilter", MagFilters[static_cast<std::size_t>(Sampler.MagFilter)]},
								{"WrapU", WrapModes[static_cast<std::size_t>(Sampler.WrapU)]},
								{"WrapV", WrapModes[static_cast<std::size_t>(Sampler.WrapV)]},
							};
						}
						Metadata["AdvancedMaterial"] = {
							{"EmissiveFactor", {Asset.EmissiveFactor.x, Asset.EmissiveFactor.y, Asset.EmissiveFactor.z}},
							{"EmissiveTexture", Asset.EmissiveTexture ? Json(Asset.EmissiveTexture->ToString()) : Json(nullptr)},
							{"OcclusionTexture", Asset.OcclusionTexture ? Json(Asset.OcclusionTexture->ToString()) : Json(nullptr)},
							{"OcclusionStrength", Asset.OcclusionStrength}, {"NormalScale", Asset.NormalScale},
							{"TextureSamplers", std::move(Samplers)},
						};
					}
				}
			}, *Record.Asset);
			return {
				{"AssetId", Record.Id.ToString()}, {"Reference", Record.Reference.Value},
				{"Kind", GetAssetKindName(Record.Kind)}, {"Name", Record.Name}, {"Source", Record.Source},
				{"SourceGroupId", Record.SourceGroupId.ToString()}, {"LogicalKey", Record.LogicalKey},
				{"PrimarySourceAsset", Record.PrimarySourceAsset},
				{"ContentId", Record.ContentId.IsValid() ? Json(Record.ContentId.ToString()) : Json(nullptr)},
				{"ContentRevision", Record.ContentRevision}, {"State", GetAssetStateName(Record.State)},
				{"Available", static_cast<bool>(Record.Asset) &&
					(Record.State == AssetState::Ready || Record.State == AssetState::Stale)},
				{"BuiltIn", Record.BuiltIn}, {"Diagnostic", std::move(Diagnostic)},
				{"Dependencies", std::move(Dependencies)}, {"Metadata", std::move(Metadata)},
			};
		}

		void RequirePlainPlayStorageDirectory(const std::filesystem::path &Path) {
			if (!Path.is_absolute() || !std::filesystem::is_directory(std::filesystem::symlink_status(Path)))
				throw std::runtime_error("Invalid Play storage directory");
#if defined(_WIN32)
			const auto Attributes = GetFileAttributesW(Path.c_str());
			if (Attributes == INVALID_FILE_ATTRIBUTES || (Attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
				throw std::runtime_error("Invalid Play storage directory");
#endif
		}

		std::filesystem::path GetPlayStorageRoot() {
			// This optional override is a trusted launch environment input, never a wire parameter.
			if (const auto *Override = SDL_getenv("GARGANTUAN_STUDIO_PLAY_DATA_ROOT"); Override && *Override)
				return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(Override)));
			const std::unique_ptr<char, decltype(&SDL_free)> Root(SDL_GetPrefPath("Gargantuan", "Studio"), SDL_free);
			if (!Root) throw std::runtime_error("No Studio user-data directory");
			return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(Root.get())));
		}

		DurableLocalPersistenceConfiguration GetPlayStorageConfiguration(const Project &ProjectValue, bool Create) {
			const auto CanonicalProjectRoot = std::filesystem::canonical(ProjectValue.Root);
			const auto ProjectRoot = Paths::ToUtf8(CanonicalProjectRoot);
			const auto Identity = ProjectValue.Identity.ToString();
			const auto Digest = AssetContentId::Hash(
				std::span(reinterpret_cast<const std::uint8_t *>(ProjectRoot.data()), ProjectRoot.size())).ToString();
			auto Root = GetPlayStorageRoot();
			while (!Root.has_filename() && Root.has_relative_path()) Root = Root.parent_path();
			RequirePlainPlayStorageDirectory(Root);
			const auto Directory = std::filesystem::canonical(Root) / "PlayPersistence-v1";
			const auto Common = std::mismatch(CanonicalProjectRoot.begin(), CanonicalProjectRoot.end(),
				Directory.begin(), Directory.end());
			if (Common.first == CanonicalProjectRoot.end() || Common.second == Directory.end())
				throw std::runtime_error("Play storage and authored project roots overlap");
			if (Create) std::filesystem::create_directory(Directory);
			else if (!std::filesystem::exists(std::filesystem::symlink_status(Directory))) return {};
			RequirePlainPlayStorageDirectory(Directory);
			return {
				.Path = Directory / (Identity + "-" + Digest + ".sqlite3"),
				.ProfileId = Identity + ":" + ProjectRoot,
				.Limits = {},
				.CreateIfMissing = Create,
			};
		}

		std::shared_ptr<IPersistenceProvider> OpenPersistentPlayStorage(const Project &ProjectValue, bool Create) {
			return MakeDurableLocalPersistenceProvider(GetPlayStorageConfiguration(ProjectValue, Create));
		}

		PlaySession::WorldStorage GetPlayWorldStorage(const Project &ProjectValue, const std::string &Mode) {
			PlaySession::WorldStorage Storage;
			if (Mode == "Disposable") {
				using Providers = std::map<std::string, std::shared_ptr<IPersistenceProvider>>;
				Storage.Catalog = MakeMemoryPersistenceProvider();
				Storage.Open = [Slots = std::make_shared<Providers>()](const WorldSlot &Slot, bool Create) {
					auto Found = Slots->find(Slot.WorldId);
					if (Found != Slots->end()) return Found->second;
					if (!Create) return std::shared_ptr<IPersistenceProvider>{};
					return Slots->emplace(Slot.WorldId, MakeMemoryPersistenceProvider()).first->second;
				};
			} else if (Mode == "Persistent") {
				auto Config = GetPlayStorageConfiguration(ProjectValue, true);
				auto Directory = Config.Path;
				Directory.replace_extension(".worlds");
				std::filesystem::create_directory(Directory);
				RequirePlainPlayStorageDirectory(Directory);
				Storage.Directory = Directory;
				Config.Path = Directory / "catalog.sqlite";
				Storage.Catalog = MakeDurableLocalPersistenceProvider(Config);
				Storage.Open = [Directory, Identity = ProjectValue.Identity.ToString()](const WorldSlot &Slot, bool Create) {
					return MakeDurableLocalPersistenceProvider({.Path = Directory / (GetWorldStorageId(Slot) + ".sqlite"),
						.ProfileId = Identity + "/" + Slot.WorldId, .CreateIfMissing = Create, .RecordWorldWrites = true});
				};
			}
			return Storage;
		}

		Json EncodePlayStorageDocument(const PersistenceDocumentValue &Value) {
			return std::visit([](const auto &Entry) -> Json {
				using EntryType = std::decay_t<decltype(Entry)>;
				if constexpr (std::is_same_v<EntryType, std::monostate>) {
					return nullptr;
				} else if constexpr (std::is_same_v<EntryType, PersistenceDocumentValue::Array>) {
					Json Array = Json::array();
					for (const auto &Item : Entry) Array.push_back(EncodePlayStorageDocument(Item));
					return Array;
				} else if constexpr (std::is_same_v<EntryType, PersistenceDocumentValue::Object>) {
					Json Object = Json::object();
					for (const auto &Field : Entry) Object[Field.Name] = EncodePlayStorageDocument(Field.Value);
					return Object;
				} else {
					return Entry;
				}
			}, Value.Data);
		}

		Json EncodePlayStorageRecord(const PersistenceRecord &Record) {
			Json Result = {{"Revision", std::to_string(Record.Revision)}};
			if (const auto *Bytes = std::get_if<PersistenceBytes>(&Record.Payload)) {
				std::vector<std::uint8_t> BytesForWire;
				BytesForWire.reserve(Bytes->size());
				for (const auto Byte : *Bytes) BytesForWire.push_back(std::to_integer<std::uint8_t>(Byte));
				Result["ByteCount"] = Bytes->size();
				Result["BytesBase64"] = EncodeBase64(BytesForWire);
			} else {
				Result["Document"] = EncodePlayStorageDocument(std::get<PersistenceDocumentValue>(Record.Payload));
			}
			return Result;
		}

	}

	EditorHost::EditorHost(std::string sessionToken) :
		EditorHost(std::move(sessionToken), ScriptSecurityContext::StudioCoreUi()) {}

	EditorHost::EditorHost(std::string sessionToken, bool AudioEnabledValue,
		std::optional<EditorNodeDevelopmentPersistence> NodeDevelopmentValue) :
		EditorHost(std::move(sessionToken), ScriptSecurityContext::StudioCoreUi()) {
		AudioEnabled = AudioEnabledValue;
		NodeDevelopment = std::move(NodeDevelopmentValue);
	}

	EditorHost::EditorHost(std::string sessionToken, ScriptSecurityContext studioSecurity) :
		SessionToken(std::move(sessionToken)), StudioSecurity(std::move(studioSecurity)),
		PresentationState(std::make_unique<ViewportPresentation>()),
		Schedule(std::make_unique<editor_detail::EditorHostSchedule>()) {
		if (SessionToken.empty() || SessionToken.size() > 256)
			throw std::invalid_argument("EditorHost requires a nonempty bounded session token");
		// Private matched-qualification control; fixed storage remains three slots.
		if (const auto *Value = SDL_getenv("GARGANTUAN_RENDER_EDITOR_IMAGES");
			Value && Value[0] >= '1' && Value[0] <= '3' && Value[1] == '\0')
			PresentationState->EditImageLimit = static_cast<std::uint32_t>(Value[0] - '0');
	}

	EditorHost::~EditorHost() {
		ActiveAnimationPreview.reset();
		GuiPreview.reset();
		ResetViewportSpatial();
		Schedule->StopViewport();
		ViewportLatestFrameMailbox.reset();
		ActivePackageJob.reset();
		if (ActivePlaySession) {
			ActivePlaySession->Stop();
			ActivePlaySession.reset();
		}
		if (!World) return;
		try {
			(void)World->Transactions.TerminateOwner(*World, TransactionOwner);
		} catch (...) {
			World->Transactions.Reset();
		}
		try {
			// Retire authored subtrees explicitly so Instance reference cycles break.
			ScopedChangeJournalSuppression Suppression;
			World->Destroy();
		} catch (...) {
			// Host teardown must remain nonthrowing.
		}
	}

	void EditorHost::ResetEditorViewportDocument() {
		auto NewPublisher = std::make_unique<RenderPublisher>();
		if (GridClipboard) GridClipboard->Retire();
		TerrainAuthoring.reset();
		ResetViewportSpatial();
		GuiPreview.reset();
		RetiredGuiPreviewTextures.clear();
		GuiPreviewFramePublished = false;
		ViewportRenderer.reset();
		ViewportPublisher = std::move(NewPublisher);
		DefaultViewportTerrain.reset();
	}

	void EditorHost::PumpPlaySession() {
		if (!ActivePlaySession || ActivePlaySession->GetState() != PlaySessionState::Running) return;
		if (!Schedule->BeginPlay(std::chrono::steady_clock::now())) return;
		ActivePlaySession->Step();
		if (ActivePlaySession->GetState() != PlaySessionState::Running) {
			LastPlaySessionState = ActivePlaySession->GetState();
			AdvanceViewportGeneration();
			ViewportRenderer.reset();
		}
	}

	void EditorHost::PumpPlaySessionForTesting() {
		Schedule->RequestPlay(std::chrono::steady_clock::now());
		PumpPlaySession();
	}

	bool EditorHost::HasPendingTerrainWork() const {
		return TerrainAuthoring && TerrainAuthoring->Pending && World;
	}

	bool EditorHost::HasNodeDevelopmentPersistence() const {
		return NodeDevelopment && NodeDevelopment->Admit &&
			StudioSecurity.HasCapability(ScriptCapability::EditorCommands) &&
			StudioSecurity.HasCapability(ScriptCapability::ReadDataModel);
	}

	bool EditorHost::MatchesNodeDevelopmentProject(const std::optional<Project> &Candidate) const {
		if (!HasNodeDevelopmentPersistence() || !Candidate || NodeDevelopment->Project != Candidate->Identity)
			return false;
		std::error_code Error;
		return std::filesystem::equivalent(Candidate->Root, NodeDevelopment->ProjectRoot, Error) && !Error;
	}

	void EditorHost::ResetAuthoringCursors() {
		Cursor.reset();
		TeamCursors.fill(std::nullopt);
	}

	std::string EditorHost::HandleRequest(std::string_view request) {
		Json requestId = nullptr;
		try {
			if (request.empty() || request.size() > EditorHostMaximumRequestBytes)
				return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Request byte length is invalid"));
			try {
				ValidateProtocolJsonDocument(request, EditorHostMaximumRequestBytes);
			} catch (const std::invalid_argument &Error) {
				return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", Error.what()));
			}

			auto ParsedMessage = JsonCodec::Parse(request, EditorHostMaximumRequestBytes, "EditorHost request");
			if (!ParsedMessage)
				return SerializeBoundedResponse(ErrorResponse(
					requestId, "MalformedRequest", ParsedMessage.error().Format()
				));
			auto message = std::move(*ParsedMessage);
			if (!HasOnlyFields(message, {"Version", "RequestId", "SessionToken", "Method", "Params", "Team"}) ||
				!message.contains("Version") || JsonCodec::DecodeUnsigned32(message["Version"]) != EditorHostProtocolVersion ||
				!message.contains("RequestId") || !message["RequestId"].is_string() ||
				message["RequestId"].get_ref<const std::string &>().size() > 128 ||
				!message.contains("SessionToken") || !message["SessionToken"].is_string() ||
				!message.contains("Method") || !message["Method"].is_string() ||
				message["Method"].get_ref<const std::string &>().size() > 64 ||
				!message.contains("Params") || !message["Params"].is_object())
				return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Invalid request envelope"));

			requestId = message["RequestId"];
			if (message["SessionToken"].get<std::string>() != SessionToken)
				return SerializeBoundedResponse(ErrorResponse(requestId, "Unauthorized", "Session token was rejected"));
			const auto method = message["Method"].get<std::string>();
			const auto &parameters = message["Params"];
			std::uint64_t TeamAuthor = 0;
			if (message.contains("Team")) {
				// Only the owning broker can add author identity over the private authenticated stdio channel.
				const auto &Team = message["Team"];
				if (!HasOnlyFields(Team, {"Author"}) || !Team.contains("Author") ||
					!Team["Author"].is_number_unsigned())
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Invalid Team author context"));
				TeamAuthor = Team["Author"].get<std::uint64_t>();
				if (TeamAuthor == 0 || TeamAuthor > TeamCursors.size())
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Team author is out of range"));
				if (method != "Handshake" && method != "GetProjectState" && method != "GetSchema" &&
					method != "GetSnapshot" && method != "PollChanges" && method != "GetTeamHistory" &&
					method != "GetScriptSource" && method != "GetScriptBinding" && method != "ResolveScriptBinding" &&
					method != "SetProperty" && method != "SetPropertyBatch" && method != "SetTransform" &&
					method != "SetAttribute" && method != "SetExtensionProperty" && method != "SetCustomProperty" &&
					method != "AddTag" && method != "RemoveTag" && method != "SetScriptSource" &&
					method != "CreateInstance" && method != "DestroyInstance" && method != "DuplicateInstance" &&
					method != "ReparentInstance" && method != "Undo" && method != "Redo" && method != "SaveProject")
					return SerializeBoundedResponse(ErrorResponse(requestId, "Unauthorized", "Method is unavailable in Team Create"));
				if (parameters.contains("TransactionId"))
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Team requests cannot join open transactions"));
				if (World && World->Transactions.GetOpenCount() != 0)
					return SerializeBoundedResponse(ErrorResponse(requestId, "TransactionOpen", "A local authoring transaction is open"));
			}
			auto &RequestCursor = TeamAuthor == 0 ? Cursor : TeamCursors[TeamAuthor - 1];
			const bool AnimationCommand = editor_detail::IsAnimationCommand(method);
			const auto Edit = editor_detail::GetObjectEdit(method);
			// Batch failures and diagnostic operations cannot commit an unrelated
			// expired legacy group. These diagnostics do not edit document state.
			if (TeamAuthor == 0 && World && Edit != ObjectEdit::PropertyBatch && method != "GetStreamingDiagnostics" &&
				method != "ConfigureStreamingDiagnostics" && method != "GetPlayInputSnapshot" &&
				method != "InspectPlayPersistenceRecord" && method != "ResetPlayPersistenceRecord" &&
				!AnimationCommand)
				(void)World->Transactions.ExpireOwner(*World, TransactionOwner);
			if (ActivePlaySession && IsAuthoringMethod(method, Edit))
				return SerializeBoundedResponse(ErrorResponse(
					requestId, "PlaySessionActive", "Stop Play before changing the authoritative project"
				));
			if (TerrainAuthoring && TerrainAuthoring->Pending && method != "CancelTerrainEdit" &&
				(IsAuthoringMethod(method, Edit) || method == "StartPlaySession" || method == "ExportGasPlace"))
				return SerializeBoundedResponse(ErrorResponse(requestId, "TerrainEditPending",
					"Wait for the terrain edit to finish or cancel it first"));
			std::optional<TransactionId> RequestTransaction;
			if (parameters.contains("TransactionId")) {
				if (!parameters["TransactionId"].is_string())
					return SerializeBoundedResponse(
						ErrorResponse(requestId, "MalformedRequest", "TransactionId must be a canonical decimal string")
					);
				const auto &Encoded = parameters["TransactionId"].get_ref<const std::string &>();
				std::uint64_t Value = 0;
				const auto [End, Error] = std::from_chars(Encoded.data(), Encoded.data() + Encoded.size(), Value);
				if (Encoded.empty() || Encoded.front() == '0' || Error != std::errc{} ||
					End != Encoded.data() + Encoded.size() || Value == 0)
					return SerializeBoundedResponse(ErrorResponse(
						requestId, "MalformedRequest", "TransactionId must be a canonical nonzero decimal string"
					));
				RequestTransaction = TransactionId{Value};
			}
			std::optional<std::uint64_t> ExpectedRevision;
			if (parameters.contains("ExpectedRevision")) {
				if (!parameters["ExpectedRevision"].is_number_unsigned())
					return SerializeBoundedResponse(ErrorResponse(
						requestId, "MalformedRequest", "ExpectedRevision must be a positive unsigned integer"
					));
				const auto Value = parameters["ExpectedRevision"].get<std::uint64_t>();
				if (Value == 0)
					return SerializeBoundedResponse(ErrorResponse(
						requestId, "MalformedRequest", "ExpectedRevision must be a positive unsigned integer"
					));
				ExpectedRevision = Value;
			}
			if (TeamAuthor != 0 && World && IsAuthoringMethod(method, Edit)) {
				if (!RequestCursor)
					return SerializeBoundedResponse(ErrorResponse(requestId, "SnapshotRequired", "GetSnapshot must establish a journal cursor"));
				if (RequestCursor->NextSequence < ChangeJournal::Get().GetRetentionWindow(RequestCursor->Scope).OldestSequence) {
					RequestCursor.reset();
					return SerializeBoundedResponse(ErrorResponse(requestId, "ResnapshotRequired", "Journal cursor was evicted"));
				}
				if (!ExpectedRevision && (Edit == ObjectEdit::Transform || Edit == ObjectEdit::Structure ||
					method == "Undo" || method == "Redo"))
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Team operation requires ExpectedRevision"));
			}
			const editor_detail::EditorCommand Command{requestId, method, parameters, StudioSecurity, ExpectedRevision};
			const auto HasRevisionConflict = [&] { return World && Command.ConflictsWith(*World); };
			ViewportCommands Viewport{*this, Command};
			if (auto Response = Viewport.TryHandle()) return std::move(*Response);
			if (method == "Handshake") {
				if (!parameters.empty())
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Handshake takes no parameters"));
				constexpr std::uint32_t ScriptSecurityVersion = 1;
				const auto StudioExecutionDomain = GetScriptExecutionDomainName(StudioSecurity.Domain);
				if (TeamAuthor != 0)
					return SerializeBoundedResponse(SuccessResponse(requestId, {
						{"Engine", "Gargantuan"}, {"ProtocolVersion", EditorHostProtocolVersion},
						{"PropertyBatchVersion", EditorHostPropertyBatchVersion}, {"TeamAuthoringVersion", 1},
						{"ScriptSecurityVersion", ScriptSecurityVersion}, {"StudioExecutionDomain", StudioExecutionDomain},
						{"Capabilities", {"Schema", "Snapshot", "Journal", "AuthoritativeRevision", "SetProperty",
							"SetPropertyBatch", "SetTransform", "SetAttribute", "SetExtensionProperty", "SetCustomProperty",
							"AddTag", "RemoveTag", "CreateInstance", "DestroyInstance", "DuplicateInstance", "ReparentInstance",
							"ReadScriptSource", "WriteScriptSource", "ScriptDocumentBinding", "GetTeamHistory", "Undo", "Redo",
							"SaveProject", "CreateInstanceInitialProperties", "CreateScriptWithSource"}}
					}));
				Json capabilities = {
					"OpenProject", "CreateProject", "Schema", "Snapshot", "Journal", "SetProperty", "SetPropertyBatch", "SetTransform", "SetAttribute", "SetExtensionProperty", "SetCustomProperty",
					"AddTag", "RemoveTag", "SaveProject", "SaveProjectAs", "AuthoritativeRevision",
					"CreateInstance", "DestroyInstance", "DuplicateInstance", "ReparentInstance",
					"ExportGasModel", "ImportGasModel", "ExportGasPlace", "OpenGasPlace",
					"TerrainGasPlaceV2", "TerrainMaterialBindingsV1", "TerrainProjectGridV1", "TerrainMaterialPreviewsV1",
					"GetSpatialDomainState", "SetEditorSpatialView", "TerrainAuthoringV1", "TerrainSampleBrushV1", "TerrainRegionReadV1", "GetTerrainAuthoringState", "SubmitTerrainBrush",
					"GetTerrainEditStatus", "CancelTerrainEdit", "UndoTerrainEdit", "RedoTerrainEdit", "RaycastTerrainSurface",
					"ReadBlockGridCell", "EditBlockGridRegion", "ReadBlockGridPalette", "DefineBlockGridBlock",
					"CopyBlockGridRegion", "PreviewBlockGridPaste", "PasteBlockGridRegion", "BlockGridDefinitionAssets",
					"BeginTransaction",
					"CommitTransaction",
					"AuthoritativeTransactions",
					"Undo", "Redo", "AuthoritativeHistoryStatus",
					"OptimisticProjectRevision", "CreateInstanceInitialProperties", "CreateScriptWithSource",
					"ReadScriptSource", "WriteScriptSource", "ScriptDocumentBinding", "PreRunSource", "PreRunCollectionV1", "ValidatePreRun",
					"CustomServiceDeclarations", "ReplicatedStorage",
					"PlaySession", "ApplicationPlay", "DiagnosticStream", "PlayScriptFailureLocation", "PlayRootDebug", "SendPlayInput", "StreamingDiagnostics", "PlayInputInspection", "PlayPersistence",
					"AssetCatalog", "ImportAsset", "ReimportAsset", "DeleteAsset", "StrictAssetReferences",
					"AdvancedMaterialMetadata",
					"AnimationRig", "AnimationPreview", "AnimationPreviewBlend", "CharacterComposition",
					"PackageBuild", "PackageBuildProgress", "PackageBuildCancellation", "RuntimeDistributionPolicy",
					"ConfigureViewport", "ViewportEffectsQualityV1", "ViewportGraphicsQualityV1", "SetViewportCamera", "CaptureViewport", "PickViewport",
					"ViewportLatestFrame", "ViewportPresentationDiagnostics", "GuiPreview", "GuiPreviewLayout"
				};
				const bool PrivateNode = HasNodeDevelopmentPersistence();
				if (PrivateNode) capabilities.push_back("PlayNodeDevelopmentPersistence");
				const auto ExecutableDirectory = Paths::GetExecutableDirectory();
				if (std::filesystem::is_regular_file(ExecutableDirectory / "RuntimeDistribution" /
					"distributed-player-capability.json")) capabilities.push_back("DistributedPlayerPackages");
				if (std::filesystem::is_regular_file(ExecutableDirectory / "ServerRuntimeDistribution" /
					"runtime-distribution-capability.json")) capabilities.push_back("DedicatedServerPackages");
				Json viewportTransports = Json::array({{
					{"Name", "Base64"}, {"Version", 1}, {"PixelFormats", {"RGB8"}}
				}});
				if (SharedFrameRing::IsSupported()) {
					capabilities.push_back("SharedMemoryViewport");
					viewportTransports.push_back({
						{"Name", "SharedMemoryRing"},
						{"Version", SharedFrameRingLayout::Version},
						{"PixelFormats", {"RGB8"}},
						{"SlotCount", SharedFrameRingLayout::SlotCount},
					});
				}
				if (LatestFrameMailbox::IsSupported()) {
					capabilities.push_back("SharedMemoryViewportV2");
					capabilities.push_back("PickPresentedViewportV1");
					capabilities.push_back("RaycastPresentedTerrainV1");
					viewportTransports.push_back({
						{"Name", "LatestFrameMailbox"},
						{"Version", LatestFrameMailboxLayout::Version},
						{"PixelFormats", {"BGRA8"}},
						{"SlotCount", LatestFrameMailboxLayout::SlotCount},
					});
				}
				Json Handshake = {
					{"Engine", "Gargantuan"},
					{"ProtocolVersion", EditorHostProtocolVersion},
					{"PropertyBatchVersion", EditorHostPropertyBatchVersion},
					{"StreamingDiagnosticsVersion", 1},
					{"AnimationPreviewBlendVersion", 1},
					{"CharacterCompositionVersion", 1},
					{"PlayPersistenceVersion", 1},
					{"PlayScriptFailureLocationVersion", 1},
					{"ApplicationPlayVersion", 1},
					{"PlayRootDebugVersion", 1},
					{"PlayPersistentStorage", SupportsDurableLocalPersistence()},
					{"Capabilities", std::move(capabilities)},
					{"ViewportWireVersion", 2},
					{"ViewportTransports", std::move(viewportTransports)},
					{"ScriptSecurityVersion", ScriptSecurityVersion},
					{"StudioExecutionDomain", StudioExecutionDomain},
					{"StudioCapabilities", EncodeCapabilities(StudioSecurity.Capabilities)},
				};
				if (PrivateNode) {
					Handshake["PlayNodeDevelopmentPersistenceVersion"] = 1;
					Handshake["PlayNodeDevelopmentProjectId"] = NodeDevelopment->Project.ToString();
				}
				return SerializeBoundedResponse(SuccessResponse(requestId, std::move(Handshake)));
			}

			const ProjectCommands Projects{*this, Command, TeamAuthor};
			if (auto Response = Projects.TryLifecycle()) return std::move(*Response);

			if (method == "InspectPackagePolicy")
				return editor_detail::InspectPackagePolicy(Command, {CurrentProject, World, PersistedRevision});
			if (method == "StartPackageBuild")
				return editor_detail::PackageJob::Start(
					Command, {CurrentProject, World, PersistedRevision}, ActivePreRunSource, ActivePackageJob, NextPackageJobId
				);
			if (method == "GetPackageBuildState" || method == "CancelPackageBuild")
				return editor_detail::PackageJob::PollOrCancel(Command, ActivePackageJob.get());

			if (method == "StartPlaySession") {
				if (!HasOnlyFields(parameters, {"PersistenceMode", "IncludeScriptFailureLocations", "DebugRoot", "LaunchMode"}) ||
					(parameters.contains("PersistenceMode") && !parameters["PersistenceMode"].is_string()) ||
					(parameters.contains("IncludeScriptFailureLocations") && !parameters["IncludeScriptFailureLocations"].is_boolean()))
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Invalid Play launch parameters"));
				if (parameters.contains("LaunchMode") && (!parameters["LaunchMode"].is_string() ||
					(parameters["LaunchMode"] != "Application" && parameters["LaunchMode"] != "Gameplay")))
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Invalid Play launch mode"));
				const bool LaunchApplication = parameters.value("LaunchMode", std::string("Gameplay")) == "Application";
				const auto PersistenceMode = parameters.value("PersistenceMode", std::string("Disabled"));
				const bool NodeMode = PersistenceMode == "NodeDevelopment";
				if (PersistenceMode != "Disabled" && PersistenceMode != "Disposable" && PersistenceMode != "Persistent" && !NodeMode)
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Unknown Play persistence mode"));
				if (!StudioSecurity.HasCapability(ScriptCapability::EditorCommands) ||
					!StudioSecurity.HasCapability(ScriptCapability::ReadDataModel))
					return SerializeBoundedResponse(ErrorResponse(requestId, "Unauthorized", "Play requires EditorCommands and ReadDataModel"));
				if (!World || !CurrentProject)
					return SerializeBoundedResponse(ErrorResponse(requestId, "ProjectRequired", "OpenProject must succeed first"));
				if (World->Transactions.GetOpenCount() != 0)
					return SerializeBoundedResponse(ErrorResponse(requestId, "TransactionOpen", "Commit the open authoring transaction before Play"));
				if (ReadProjectPreRunSource(CurrentProject->Root) != ActivePreRunSource)
					return SerializeBoundedResponse(ErrorResponse(requestId, "PreRunReloadRequired", "Reopen the project to activate saved PreRun before Play"));
				if (ActivePlaySession)
					return SerializeBoundedResponse(ErrorResponse(requestId, "PlaySessionActive", "One local Play session is already active"));
				if (NextPlaySessionId == 0)
					return SerializeBoundedResponse(ErrorResponse(requestId, "PlaySessionExhausted", "Play session identity is exhausted"));
				std::optional<std::string> DebugSourceId;
				if (parameters.contains("DebugRoot")) {
					const auto &Root = parameters["DebugRoot"];
					if (!Root.is_object() || !HasOnlyFields(Root, {"Object", "SourceVersion"}) ||
						!Root.contains("Object") || !Root.contains("SourceVersion") || PersistenceMode != "Disabled")
						return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Root debugging requires a Script and disabled persistence"));
					const auto Object = JsonCodec::DecodeObjectId(Root["Object"]);
					const auto Version = JsonCodec::DecodeUnsigned32(Root["SourceVersion"]);
					if (!Object || !Version || *Version == 0)
						return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Debug source identity is invalid"));
					const auto Target = std::dynamic_pointer_cast<Script>(ObjectRegistry::Get().Lookup(Object->ToObjectId()));
					if (!Target || Target->GetReplicationScopeId() != World->GetObjectId() ||
						static_cast<std::uint32_t>(Target->GetSourceVersion()) != *Version || !Target->GetEnabled())
						return SerializeBoundedResponse(ErrorResponse(requestId, "DebugSourceUnavailable", "The enabled authored Script or its source version changed"));
					DebugSourceId = Target->GetSourceId();
				}
				std::shared_ptr<IPersistenceProvider> Persistence;
				if (NodeMode) {
					if (!MatchesNodeDevelopmentProject(CurrentProject))
						return SerializeBoundedResponse(ErrorResponse(requestId, "PlayNodeDevelopmentUnavailable",
							"The opened project has no approved private Node development binding"));
					try {
						Persistence = NodeDevelopment->Admit();
					} catch (const std::exception &) {
						// Suppress native profile details and credentials at the Studio boundary.
					}
					if (!Persistence)
						return SerializeBoundedResponse(ErrorResponse(requestId, "PlayNodeDevelopmentUnavailable",
							"Private Node development persistence admission failed"));
				} else if (PersistenceMode != "Disabled") {
					try {
						if (PersistenceMode == "Disposable")
							Persistence = MakeMemoryPersistenceProvider();
						else if (SupportsDurableLocalPersistence())
							Persistence = OpenPersistentPlayStorage(*CurrentProject, true);
					} catch (const std::exception &) {
						return SerializeBoundedResponse(ErrorResponse(requestId, "PlayPersistenceUnavailable", "Local Play data could not be opened"));
					}
					if (!Persistence)
						return SerializeBoundedResponse(ErrorResponse(requestId, "PlayPersistenceUnavailable", "Requested local Play storage is unavailable"));
				}
				const auto Id = PlaySessionId{NextPlaySessionId++};
				try {
					auto Snapshot = std::make_shared<Project::PersistenceSnapshot>(
						CurrentProject->CaptureGame(World, World->GetAuthoritativeRevision()));
					const auto Entry = LaunchApplication ? World->GetApplicationEntry() : std::string{};
					auto ScriptSources = (DebugSourceId || parameters.value("IncludeScriptFailureLocations", false))
						? CapturePlayScriptSources(*CurrentProject, World) : PlayScriptSources{};
					ScriptSources.DebugSourceId = DebugSourceId;
					const auto Open = [Snapshot, Id, Format = CurrentProject->InstanceFileFormat, Root = CurrentProject->Root,
						ProjectIdentity = CurrentProject->Identity, EnableAudio = AudioEnabled && !DebugSourceId,
						ScriptSources = std::move(ScriptSources), Persistence, Lifecycle = !Entry.empty()]
						(std::uint32_t Width, std::uint32_t Height, std::shared_ptr<IAudioOutput> Output, const WorldSlot *Slot,
						 std::shared_ptr<IPersistenceProvider> Selected) {
						const auto Reader = terrain::BudgetDocumentTerrainReads(
							[Snapshot](const terrain::TerrainArtifactId &Artifact, std::size_t Maximum) {
								const auto Artifacts = Snapshot->Terrain ? std::span<const terrain::TerrainArtifact>(Snapshot->Terrain->Artifacts)
									: std::span<const terrain::TerrainArtifact>{};
								if (terrain::FindTerrainArtifact(Artifacts, Artifact))
									return terrain::ReadCapturedTerrainArtifact(Artifacts, Artifact, Maximum);
								for (const auto &[Node, Capture] : Snapshot->Domains)
									if (terrain::FindTerrainArtifact(Capture.Artifacts, Artifact))
										return terrain::ReadCapturedTerrainArtifact(Capture.Artifacts, Artifact, Maximum);
								return std::expected<std::vector<std::uint8_t>, terrain::TerrainPersistenceError>(
									std::unexpected(terrain::TerrainPersistenceError::MissingArtifact));
							});
						const auto AdmitTerrain = terrain::GetSceneTerrainAdmission(ProjectIdentity, Reader);
						const auto AdmitDomains = terrain::GetDomainTerrainAdmission(ProjectIdentity, Reader);
						return std::make_unique<PlaySession>(
							Id, Lifecycle ? Snapshot->Contents : std::move(Snapshot->Contents), Format,
							Root, Width,
							Height, Snapshot->Revision, Lifecycle ? Snapshot->Assets : std::move(Snapshot->Assets),
							EnableAudio, Slot ? Selected : Persistence, AdmitTerrain, ScriptSources, AdmitDomains,&Snapshot->GridSegments, std::move(Output), Lifecycle, Slot
						);
					};
					const auto Width = ViewportWidth ? ViewportWidth : 720;
					const auto Height = ViewportHeight ? ViewportHeight : 540;
					std::unique_ptr<PlaySession> NewPlaySession;
					if (Entry.empty()) NewPlaySession = Open(Width, Height, {}, nullptr, {});
					else {
						auto Template = application_template::Extract(Snapshot->Contents, Entry);
						auto Storage = GetPlayWorldStorage(*CurrentProject, PersistenceMode);
						const auto Hash = [](const std::string &Bytes) {
							return AssetContentId::Hash(std::span(reinterpret_cast<const std::uint8_t *>(Bytes.data()), Bytes.size())).ToString();
						};
						Storage.Baseline = application_template::DeclaredWorldBaseline(CurrentProject->Identity, Snapshot->Contents,
							ActivePreRunSource.value_or("")).value_or(Hash(Snapshot->Contents) + "/" + Hash(Snapshot->Assets.CatalogJson) +
							"/" + Hash(ActivePreRunSource.value_or("")));
						Storage.CompatibleBaselines = application_template::CompatibleWorldBaselines(Snapshot->Contents);
						auto Assets = std::dynamic_pointer_cast<AssetService>(World->GetService("AssetService"));
						NewPlaySession = std::make_unique<PlaySession>(Id, Snapshot->Revision, Width, Height,
							std::move(Template), Assets->CaptureRuntimeAssets(), AudioEnabled, Open, std::move(Storage));
					}
					AdvanceViewportGeneration();
					ActivePlaySession = std::move(NewPlaySession);
					LastPlaySessionId = Id;
					LastPlaySessionState = ActivePlaySession->GetState();
					Schedule->RequestPlay(std::chrono::steady_clock::now());
					ViewportRenderer.reset();
					Json Result = {
						{"PlaySessionId", std::to_string(Id.Value)},
						{"State", GetPlaySessionStateName(LastPlaySessionState)},
						{"PersistenceMode", PersistenceMode},
						{"LaunchAuthoritativeRevision", Snapshot->Revision},
						{"ViewportGeneration", ViewportGeneration},
						{"Diagnostics", EncodePlayDiagnostics(ActivePlaySession->DrainDiagnostics())},
					};
					if (DebugSourceId) Result["DebugPause"] = EncodePlayRootDebugPause(*ActivePlaySession);
					return SerializeBoundedResponse(SuccessResponse(requestId, std::move(Result)));
				} catch (const std::exception &Error) {
					ActivePlaySession.reset();
					LastPlaySessionId = Id;
					LastPlaySessionState = PlaySessionState::Failed;
					return SerializeBoundedResponse(ErrorResponse(requestId, "PlayStartFailed", Error.what()));
				}
			}

			if (method == "GetPlayRootDebugState" || method == "ResumePlayRootDebug") {
				if (!StudioSecurity.HasCapability(ScriptCapability::EditorCommands) ||
					!StudioSecurity.HasCapability(ScriptCapability::ReadDataModel))
					return SerializeBoundedResponse(ErrorResponse(requestId, "Unauthorized", "Debugger requires local owner access"));
				const bool Resume = method == "ResumePlayRootDebug";
				if (!(Resume ? HasOnlyFields(parameters, {"PlaySessionId", "PauseSerial", "Action"}) :
					HasOnlyFields(parameters, {"PlaySessionId"})) || !parameters.contains("PlaySessionId"))
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Invalid debugger request"));
				const auto Id = DecodePlaySessionId(parameters["PlaySessionId"]);
				if (!Id || !ActivePlaySession || ActivePlaySession->GetId().Value != Id->Value)
					return SerializeBoundedResponse(ErrorResponse(requestId, "StalePlaySession", "Debugger requires the owned Play session"));
				if (Resume) {
					const auto Serial = parameters.contains("PauseSerial") ? JsonCodec::DecodeUnsigned32(parameters["PauseSerial"]) : std::nullopt;
					const auto Action = parameters.contains("Action") && parameters["Action"].is_string()
						? parameters["Action"].get<std::string>() : std::string{};
					if (!Serial || *Serial == 0 || (Action != "NextLine" && Action != "Continue"))
						return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Debugger requires an exact pause and NextLine or Continue"));
					if (!ActivePlaySession->ResumeRootDebug(*Serial, Action == "NextLine"))
						return SerializeBoundedResponse(ErrorResponse(requestId, "DebugPauseUnavailable", "Debugger pause is stale or its execution budget is spent"));
				}
				return SerializeBoundedResponse(SuccessResponse(requestId, {
					{"PlaySessionId", std::to_string(Id->Value)}, {"DebugPause", EncodePlayRootDebugPause(*ActivePlaySession)},
				}));
			}

			if (method == "InspectPlayPersistenceRecord" || method == "ResetPlayPersistenceRecord") {
				const bool Reset = method == "ResetPlayPersistenceRecord";
				if (!StudioSecurity.HasCapability(ScriptCapability::EditorCommands) ||
					!StudioSecurity.HasCapability(ScriptCapability::ReadDataModel))
					return SerializeBoundedResponse(ErrorResponse(requestId, "Unauthorized", "Play storage inspection requires owner access"));
				if (!World || !CurrentProject)
					return SerializeBoundedResponse(ErrorResponse(requestId, "ProjectRequired", "OpenProject must succeed first"));
				if (ActivePlaySession || ActiveAnimationPreview)
					return SerializeBoundedResponse(ErrorResponse(requestId, "PlayPersistenceBusy", "Stop Play and Preview before inspecting local data"));
				if (!HasOnlyFields(parameters, Reset ? std::initializer_list<std::string_view>{"Kind", "Store", "Key", "Revision"} :
					std::initializer_list<std::string_view>{"Kind", "Store", "Key"}) ||
					!parameters.contains("Kind") || !parameters["Kind"].is_string() ||
					!parameters.contains("Store") || !parameters["Store"].is_string() ||
					!parameters.contains("Key") || !parameters["Key"].is_string())
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Play storage record fields are invalid"));
				const auto &Kind = parameters["Kind"].get_ref<const std::string &>();
				const auto &Store = parameters["Store"].get_ref<const std::string &>();
				const auto &Key = parameters["Key"].get_ref<const std::string &>();
				if ((Kind != "KeyValue" && Kind != "Document") || !IsPersistenceStoreName(Store) || !IsPersistenceKey(Key))
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Play storage record identity is invalid"));
				std::optional<std::uint64_t> Revision;
				if (Reset) {
					Revision = parameters.contains("Revision") ? DecodeCanonicalDecimal(parameters["Revision"]) : std::nullopt;
					if (!Revision)
						return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Reset requires the inspected revision"));
				}
				try {
					auto Provider = SupportsDurableLocalPersistence() ? OpenPersistentPlayStorage(*CurrentProject, false) : nullptr;
					const PersistenceRequest Request{
						.Kind = Kind == "KeyValue" ? PersistenceStoreKind::KeyValue : PersistenceStoreKind::Document,
						.Operation = Reset ? PersistenceOperation::Delete : PersistenceOperation::Get,
						.Store = Store,
						.Key = Key,
						.ExpectedRevision = Revision,
						.Deadline = PersistenceClock::now() + std::chrono::milliseconds(150),
					};
					PersistenceResult Result;
					if (Provider) {
						try {
							Result = Provider->Execute(Request, {});
						} catch (...) {
							Result = {.Status = Reset ? PersistenceStatus::UnknownOutcome : PersistenceStatus::Unavailable};
						}
						if (!IsPersistenceResultValid(Request, Result))
							Result = {.Status = Reset ? PersistenceStatus::UnknownOutcome : PersistenceStatus::Unavailable};
					}
					Json Reply = {{"Status", GetPersistenceStatusName(Result.Status)}};
					if (Result.Record) Reply["Record"] = EncodePlayStorageRecord(*Result.Record);
					return SerializeBoundedResponse(SuccessResponse(requestId, std::move(Reply)));
				} catch (const std::exception &) {
					return SerializeBoundedResponse(ErrorResponse(requestId, "PlayPersistenceUnavailable", "Local Play data is unavailable"));
				}
			}

			if (method == "StopPlaySession") {
				if (!HasOnlyFields(parameters, {"PlaySessionId"}) || !parameters.contains("PlaySessionId"))
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "StopPlaySession requires PlaySessionId"));
				auto Id = DecodePlaySessionId(parameters["PlaySessionId"]);
				if (!Id)
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "PlaySessionId is invalid"));
				if (!ActivePlaySession || ActivePlaySession->GetId().Value != Id->Value)
					return SerializeBoundedResponse(ErrorResponse(requestId, "StalePlaySession", "PlaySessionId is not the active owned session"));
				// The caller already waits for Stop asynchronously. Bound this final
				// local commit and keep the sandbox/writer alive on an uncertain result.
				const auto Deadline = PersistenceClock::now() + PersistenceRuntime::MaximumDeadline;
				auto Save = ActivePlaySession->PrepareStop();
				while (Save == PersistenceStatus::Pending && PersistenceClock::now() < Deadline) {
					std::this_thread::sleep_for(std::chrono::milliseconds(1));
					Save = ActivePlaySession->PrepareStop();
				}
				if (Save != PersistenceStatus::Ok)
					return SerializeBoundedResponse(ErrorResponse(requestId, "PlaySaveIncomplete", GetPersistenceStatusName(Save)));
				ActivePlaySession->Stop();
				auto Diagnostics = ActivePlaySession->DrainDiagnostics();
				LastPlaySessionId = *Id;
				LastPlaySessionState = PlaySessionState::Stopped;
				ActivePlaySession.reset();
				AdvanceViewportGeneration();
				ViewportRenderer.reset();
				return SerializeBoundedResponse(SuccessResponse(requestId, {
					{"PlaySessionId", std::to_string(Id->Value)}, {"State", "Stopped"},
					{"ViewportGeneration", ViewportGeneration},
					{"Diagnostics", EncodePlayDiagnostics(std::move(Diagnostics))},
				}));
			}

			if (method == "GetPlaySessionState") {
				if (!parameters.empty())
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "GetPlaySessionState takes no parameters"));
				auto State = ActivePlaySession ? ActivePlaySession->GetState() : LastPlaySessionState;
				auto Id = ActivePlaySession ? ActivePlaySession->GetId() : LastPlaySessionId;
				Json Result = {
					{"PlaySessionId", Id.Value == 0 ? Json(nullptr) : Json(std::to_string(Id.Value))},
					{"State", GetPlaySessionStateName(State)}, {"Active", ActivePlaySession != nullptr},
				};
				if (const auto *App = ActivePlaySession ? ActivePlaySession->GetApplication() : nullptr) {
					Result["Application"] = {{"MenuVisible", App->IsMainMenuVisible()},
						{"WorldActive", App->Sessions.IsActive()}, {"GameplayPaused", App->Sessions.IsPaused()}};
				}
				return SerializeBoundedResponse(SuccessResponse(requestId, std::move(Result)));
			}

			if (method == "ConfigureStreamingDiagnostics" || method == "GetStreamingDiagnostics") {
				const bool Configure = method == "ConfigureStreamingDiagnostics";
				if (!StudioSecurity.HasCapability(ScriptCapability::ReadDataModel) ||
					(Configure && !StudioSecurity.HasCapability(ScriptCapability::EditorCommands)))
					return SerializeBoundedResponse(ErrorResponse(requestId, "Unauthorized", "Streaming diagnostics require owner read access"));
				if (!(Configure ? HasOnlyFields(parameters, {"PlaySessionId", "Enabled"}) :
					HasOnlyFields(parameters, {"PlaySessionId", "StartIndex", "MaximumUnits", "MaximumTimingSamples"})) ||
					!parameters.contains("PlaySessionId"))
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Streaming diagnostic fields are malformed"));
				const auto Id = DecodePlaySessionId(parameters["PlaySessionId"]);
				if (!Id || !ActivePlaySession || ActivePlaySession->GetId().Value != Id->Value)
					return SerializeBoundedResponse(ErrorResponse(requestId, "StalePlaySession", "Streaming diagnostics require the active owned Play session"));
				if (Configure) {
					if (!parameters.contains("Enabled") || !parameters["Enabled"].is_boolean())
						return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Enabled must be boolean"));
					ActivePlaySession->SetStreamingDiagnosticsEnabled(parameters["Enabled"].get<bool>());
				}
				const auto Size = [&](const char *Name, std::size_t Default, std::size_t Maximum) -> std::optional<std::size_t> {
					if (!parameters.contains(Name)) return Default;
					if (!parameters[Name].is_number_unsigned()) return std::nullopt;
					const auto Value = parameters[Name].get<std::uint64_t>();
					return Value <= Maximum ? std::optional<std::size_t>(static_cast<std::size_t>(Value)) : std::nullopt;
				};
				const auto Start = Size("StartIndex", 0, MaximumPackageContentUnits);
				const auto Units = Size("MaximumUnits", 64, MaximumResidencyDiagnosticUnits);
				const auto Samples = Size("MaximumTimingSamples", 32, MaximumResidencyDiagnosticSamples);
				if (!Start || !Units || !Samples)
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Streaming diagnostic query exceeds bounds"));
				return SerializeBoundedResponse(SuccessResponse(requestId, {
					{"PlaySessionId", std::to_string(Id->Value)},
					{"Diagnostics", EncodeStreamingDiagnosticsSnapshot(ActivePlaySession->GetStreamingDiagnostics({*Start, *Units, *Samples}))}}));
			}

			if (method == "GetPlayInputSnapshot") {
				if (!StudioSecurity.HasCapability(ScriptCapability::ReadDataModel))
					return SerializeBoundedResponse(ErrorResponse(requestId, "Unauthorized", "Input inspection requires ReadDataModel"));
				if (!HasOnlyFields(parameters, {"PlaySessionId"}) || !parameters.contains("PlaySessionId"))
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "GetPlayInputSnapshot requires PlaySessionId"));
				const auto Id = DecodePlaySessionId(parameters["PlaySessionId"]);
				if (!Id)
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "PlaySessionId is invalid"));
				if (!ActivePlaySession || ActivePlaySession->GetId().Value != Id->Value)
					return SerializeBoundedResponse(ErrorResponse(requestId, "StalePlaySession", "PlaySessionId is not active"));
				if (ActivePlaySession->GetState() != PlaySessionState::Running)
					return SerializeBoundedResponse(ErrorResponse(requestId, "PlaySessionNotRunning", "Input inspection requires a running session"));
				const auto RuntimeWorld = ActivePlaySession->GetWorld();
				const auto Input = ActivePlaySession->GetInputForInspection();
				if (!Input)
					return SerializeBoundedResponse(ErrorResponse(requestId, "InputInspectionUnavailable", "Runtime input service is unavailable"));
				return SerializeBoundedResponse(SuccessResponse(requestId, {
					{"PlaySessionId", std::to_string(Id->Value)},
					{"Snapshot", EncodePlayInputSnapshot(RuntimeWorld, *Input)},
				}));
			}

			if (method == "PollPlayDiagnostics") {
				if (!HasOnlyFields(parameters, {"PlaySessionId"}) || !parameters.contains("PlaySessionId"))
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "PollPlayDiagnostics requires PlaySessionId"));
				auto Id = DecodePlaySessionId(parameters["PlaySessionId"]);
				if (!Id || !ActivePlaySession || ActivePlaySession->GetId().Value != Id->Value)
					return SerializeBoundedResponse(ErrorResponse(requestId, "StalePlaySession", "PlaySessionId is not active"));
				return SerializeBoundedResponse(SuccessResponse(requestId, {
					{"PlaySessionId", std::to_string(Id->Value)},
					{"State", GetPlaySessionStateName(ActivePlaySession->GetState())},
					{"Diagnostics", EncodePlayDiagnostics(ActivePlaySession->DrainDiagnostics())},
				}));
			}

			if (method == "SendPlayInput") {
				if (!StudioSecurity.HasCapability(ScriptCapability::ViewportControl))
					return SerializeBoundedResponse(ErrorResponse(requestId, "Unauthorized", "Play input requires ViewportControl"));
				if (!HasOnlyFields(parameters, {"PlaySessionId", "Type", "Focused", "Physical", "Logical", "State", "Repeat", "Modifiers", "Button", "X", "Y", "DeltaX", "DeltaY", "PointerId", "Action", "Text", "SelectionStart", "SelectionLength"}) ||
					!parameters.contains("PlaySessionId") || !parameters.contains("Type") || !parameters["Type"].is_string())
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "SendPlayInput fields are malformed"));
				auto Id = DecodePlaySessionId(parameters["PlaySessionId"]);
				if (!Id || !ActivePlaySession || ActivePlaySession->GetId().Value != Id->Value)
					return SerializeBoundedResponse(ErrorResponse(requestId, "StalePlaySession", "PlaySessionId is not active"));
				const auto Type = parameters["Type"].get<std::string>();
				HostEventResult InputResult;
				if (Type == "Focus") {
					if (!parameters.contains("Focused") || !parameters["Focused"].is_boolean())
						return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Focus input requires Focused"));
					InputResult = ActivePlaySession->ProcessEvent(FocusEvent{parameters["Focused"].get<bool>()});
				} else if (Type == "Key") {
					if (!parameters.contains("Physical") || !parameters["Physical"].is_number_unsigned() ||
						!parameters.contains("Logical") || !parameters["Logical"].is_number_unsigned() ||
						!parameters.contains("State") || !parameters["State"].is_string())
						return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Key input fields are malformed"));
					auto PhysicalValue = JsonCodec::DecodeUnsigned32(parameters["Physical"]);
					auto LogicalValue = JsonCodec::DecodeUnsigned32(parameters["Logical"]);
					auto ModifierValue = parameters.contains("Modifiers") ? JsonCodec::DecodeUnsigned32(parameters["Modifiers"]) : std::optional<std::uint32_t>{0};
					const auto StateName = parameters["State"].get<std::string>();
					if (!PhysicalValue || !LogicalValue || !ModifierValue || *ModifierValue > 63 ||
						!IsPlayPhysicalKey(*PhysicalValue) || !IsPlayLogicalKey(*LogicalValue) ||
						(StateName != "Pressed" && StateName != "Released"))
						return SerializeBoundedResponse(ErrorResponse(requestId, "InvalidPlayInput", "Key input is outside the closed HostEvent vocabulary"));
					InputResult = ActivePlaySession->ProcessEvent(KeyEvent{
						{1}, static_cast<PhysicalKey>(*PhysicalValue), static_cast<LogicalKey>(*LogicalValue),
						static_cast<KeyModifier>(*ModifierValue),
						StateName == "Pressed" ? ButtonState::Pressed : ButtonState::Released,
						parameters.value("Repeat", false),
					});
				} else if (Type == "PointerMove") {
					for (const auto Field : {"X", "Y", "DeltaX", "DeltaY"})
						if (!parameters.contains(Field) || !parameters[Field].is_number() || !std::isfinite(parameters[Field].get<float>()))
							return SerializeBoundedResponse(ErrorResponse(requestId, "InvalidPlayInput", "Pointer input must be finite"));
					InputResult = ActivePlaySession->ProcessEvent(PointerMoveEvent{
						{1}, {parameters["X"].get<float>(), parameters["Y"].get<float>()},
						{parameters["DeltaX"].get<float>(), parameters["DeltaY"].get<float>()},
					});
				} else if (Type == "PointerButton") {
					if (!parameters.contains("Button") || !parameters["Button"].is_string() ||
						!parameters.contains("State") || !parameters["State"].is_string() ||
						!parameters.contains("X") || !parameters["X"].is_number() ||
						!parameters.contains("Y") || !parameters["Y"].is_number())
						return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Pointer-button input fields are malformed"));
					const auto Button = magic_enum::enum_cast<PointerButton>(parameters["Button"].get<std::string>());
					const auto StateName = parameters["State"].get<std::string>();
					const auto X = parameters["X"].get<float>();
					const auto Y = parameters["Y"].get<float>();
					if (!Button || (StateName != "Pressed" && StateName != "Released") || !std::isfinite(X) || !std::isfinite(Y))
						return SerializeBoundedResponse(ErrorResponse(requestId, "InvalidPlayInput", "Pointer-button input is outside the closed HostEvent vocabulary"));
					InputResult = ActivePlaySession->ProcessEvent(PointerButtonEvent{
						{1}, *Button,
						StateName == "Pressed" ? ButtonState::Pressed : ButtonState::Released,
						{X, Y},
					});
				} else if (Type == "Wheel") {
					for (const auto Field : {"X", "Y", "DeltaX", "DeltaY"})
						if (!parameters.contains(Field) || !parameters[Field].is_number() || !std::isfinite(parameters[Field].get<float>()))
							return SerializeBoundedResponse(ErrorResponse(requestId, "InvalidPlayInput", "Wheel input must be finite"));
					InputResult = ActivePlaySession->ProcessEvent(WheelEvent{
						{1}, {parameters["X"].get<float>(), parameters["Y"].get<float>()},
						{parameters["DeltaX"].get<float>(), parameters["DeltaY"].get<float>()},
					});
				} else if (Type == "Touch") {
					if (!parameters.contains("PointerId") || !parameters["PointerId"].is_number_unsigned() ||
						!parameters.contains("Action") || !parameters["Action"].is_string())
						return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Touch input fields are malformed"));
					for (const auto Field : {"X", "Y", "DeltaX", "DeltaY"})
						if (!parameters.contains(Field) || !parameters[Field].is_number() || !std::isfinite(parameters[Field].get<float>()))
							return SerializeBoundedResponse(ErrorResponse(requestId, "InvalidPlayInput", "Touch input must be finite"));
					const auto Pointer = JsonCodec::DecodeUnsigned32(parameters["PointerId"]);
					const auto Action = magic_enum::enum_cast<TouchPointerAction>(parameters["Action"].get<std::string>());
					if (!Pointer || *Pointer == 0 || !Action)
						return SerializeBoundedResponse(ErrorResponse(requestId, "InvalidPlayInput", "Touch identity or action is invalid"));
					InputResult = ActivePlaySession->ProcessEvent(TouchPointerEvent{
						{*Pointer}, {parameters["X"].get<float>(), parameters["Y"].get<float>()},
						{parameters["DeltaX"].get<float>(), parameters["DeltaY"].get<float>()}, *Action,
					});
				} else if (Type == "TextInput") {
					if (!parameters.contains("Text") || !parameters["Text"].is_string())
						return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "TextInput requires Text"));
					auto Text = BoundedUtf8::From(parameters["Text"].get<std::string>());
					if (!Text)
						return SerializeBoundedResponse(ErrorResponse(requestId, "InvalidPlayInput", "TextInput is invalid UTF-8 or exceeds its bound"));
					InputResult = ActivePlaySession->ProcessEvent(TextInputEvent{{1}, *Text});
				} else if (Type == "TextEditing") {
					if (!parameters.contains("Text") || !parameters["Text"].is_string() ||
						!parameters.contains("SelectionStart") || !parameters["SelectionStart"].is_number_integer() ||
						!parameters.contains("SelectionLength") || !parameters["SelectionLength"].is_number_integer())
						return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "TextEditing fields are malformed"));
					auto Text = BoundedCompositionUtf8::From(parameters["Text"].get<std::string>());
					const auto SelectionStart = parameters["SelectionStart"].get<std::int64_t>();
					const auto SelectionLength = parameters["SelectionLength"].get<std::int64_t>();
					if (!Text || SelectionStart < 0 || SelectionStart > std::numeric_limits<std::int32_t>::max() ||
						SelectionLength < 0 || SelectionLength > std::numeric_limits<std::int32_t>::max())
						return SerializeBoundedResponse(ErrorResponse(requestId, "InvalidPlayInput", "TextEditing is outside the bounded composition vocabulary"));
					InputResult = ActivePlaySession->ProcessEvent(TextEditingEvent{
						{1}, *Text, static_cast<std::int32_t>(SelectionStart), static_cast<std::int32_t>(SelectionLength),
					});
				} else {
					return SerializeBoundedResponse(ErrorResponse(requestId, "InvalidPlayInput", "Input Type is unsupported"));
				}
				Json RelativePointerMode = nullptr;
				Json TextInputState = nullptr;
				if (InputResult.Command) {
					if (const auto *Relative = std::get_if<SetRelativePointerMode>(&*InputResult.Command))
						RelativePointerMode = Relative->Enabled;
					if (const auto *TextInput = std::get_if<SetTextInputState>(&*InputResult.Command))
						TextInputState = {
							{"Active", TextInput->Active}, {"Secure", TextInput->Secure},
							{"Multiline", TextInput->Multiline}, {"AutocorrectEnabled", TextInput->AutocorrectEnabled},
							{"X", TextInput->X}, {"Y", TextInput->Y},
							{"Width", TextInput->Width}, {"Height", TextInput->Height}, {"Cursor", TextInput->Cursor},
						};
				}
				return SerializeBoundedResponse(SuccessResponse(requestId, {
					{"PlaySessionId", std::to_string(Id->Value)}, {"Accepted", true},
					{"RelativePointerMode", std::move(RelativePointerMode)}, {"TextInputState", std::move(TextInputState)},
				}));
			}

			const HistoryCommands History{*this, Command, RequestTransaction, TeamAuthor, RequestCursor.has_value()};
			if (auto Response = History.TryHandle()) return std::move(*Response);

			if (AnimationCommand)
				return editor_detail::HandleAnimationCommand(
					Command, CurrentProject ? World.get() : nullptr, Cursor.has_value(),
					ActiveAnimationPreview, NextAnimationPreviewId
				);

			if (method == "GetAssetCatalog") {
				if (!HasOnlyFields(parameters, {"IncludeBuiltIns", "IncludeAdvancedMaterials"}) ||
					(parameters.contains("IncludeBuiltIns") && !parameters["IncludeBuiltIns"].is_boolean()) ||
					(parameters.contains("IncludeAdvancedMaterials") && !parameters["IncludeAdvancedMaterials"].is_boolean()))
					return SerializeBoundedResponse(ErrorResponse(
						requestId, "MalformedRequest", "GetAssetCatalog accepts optional IncludeBuiltIns and IncludeAdvancedMaterials booleans"
					));
				if (!StudioSecurity.HasCapability(ScriptCapability::ReadDataModel))
					return SerializeBoundedResponse(ErrorResponse(
						requestId, "Unauthorized", "Asset catalog access requires ReadDataModel"
					));
				if (!World || !CurrentProject)
					return SerializeBoundedResponse(ErrorResponse(requestId, "NoProjectLoaded", "No project is loaded"));
				auto Assets = std::dynamic_pointer_cast<AssetService>(World->GetService("AssetService"));
				if (!Assets)
					return SerializeBoundedResponse(ErrorResponse(requestId, "AssetServiceFailure", "AssetService is unavailable"));
				Json Records = Json::array();
				const bool IncludeAdvancedMaterials = parameters.value("IncludeAdvancedMaterials", false);
				for (const auto &Record : Assets->GetCatalog(parameters.value("IncludeBuiltIns", true)))
					Records.push_back(EncodeAssetRecord(Record, IncludeAdvancedMaterials));
				return SerializeBoundedResponse(SuccessResponse(requestId, {
					{"CatalogVersion", 2}, {"Assets", std::move(Records)},
					{"ProjectState", EncodeProjectState(World, PersistedRevision, CurrentProject)},
				}));
			}

			if (method == "ImportAsset" || method == "ReimportAsset" || method == "DeleteAsset") {
				if (!StudioSecurity.HasCapability(ScriptCapability::EditorCommands))
					return SerializeBoundedResponse(ErrorResponse(
						requestId, "Unauthorized", "Asset authoring requires EditorCommands"
					));
				if (!World || !CurrentProject || !Filesystem)
					return SerializeBoundedResponse(ErrorResponse(requestId, "NoProjectLoaded", "No project is loaded"));
				if (World->Transactions.GetOpenCount() != 0)
					return SerializeBoundedResponse(ErrorResponse(
						requestId, "TransactionOpen", "Commit the open transaction before changing the asset catalog"
					));
				if (HasRevisionConflict())
					return SerializeBoundedResponse(ErrorResponse(
						requestId, "Conflict", "The authoritative project revision changed before asset authoring"
					));

				auto Assets = std::dynamic_pointer_cast<AssetService>(World->GetService("AssetService"));
				if (!Assets)
					return SerializeBoundedResponse(ErrorResponse(requestId, "AssetServiceFailure", "AssetService is unavailable"));
				AssetOperationResult Result;
				if (method == "ImportAsset") {
					if (!HasOnlyFields(parameters, {"Source", "Kind", "Name", "ExpectedRevision"}) ||
						!parameters.contains("Source") || !parameters["Source"].is_string() ||
						(parameters.contains("Kind") && !parameters["Kind"].is_string()) ||
						(parameters.contains("Name") && !parameters["Name"].is_string()))
						return SerializeBoundedResponse(ErrorResponse(
							requestId, "MalformedRequest", "ImportAsset requires Source and accepts Kind, Name, and ExpectedRevision"
						));
					std::optional<AssetKind> Kind;
					if (parameters.contains("Kind")) {
						Kind = ParseAssetKind(parameters["Kind"].get_ref<const std::string &>());
						if (!Kind)
							return SerializeBoundedResponse(ErrorResponse(requestId, "InvalidAssetKind", "Asset kind is unsupported"));
					}
					SourceMount Mount(*Filesystem);
					Result = Assets->ImportProjectAsset(
						Mount, parameters["Source"].get<std::string>(), Kind, parameters.value("Name", std::string{})
					);
				} else {
					if (!HasOnlyFields(parameters, {"Reference", "ExpectedRevision"}) ||
						!parameters.contains("Reference") || !parameters["Reference"].is_string())
						return SerializeBoundedResponse(ErrorResponse(
							requestId, "MalformedRequest", "Asset mutation requires Reference and accepts ExpectedRevision"
						));
					const auto &Reference = parameters["Reference"].get_ref<const std::string &>();
					if (!AssetReference::Parse(Reference))
						return SerializeBoundedResponse(ErrorResponse(requestId, "InvalidAssetReference", "Asset reference is not canonical"));
					if (method == "ReimportAsset") {
						SourceMount Mount(*Filesystem);
						Result = Assets->ReimportProjectAsset(Mount, Reference);
					} else Result = Assets->DeleteProjectAsset(Reference);
				}
				Json Diagnostic = nullptr;
				if (!Result.Ok) Diagnostic = {
					{"Code", Result.Diagnostic.Code.empty() ? "AssetOperationFailed" : Result.Diagnostic.Code},
					{"Message", Result.Diagnostic.Message.empty() ? "Asset operation failed" : Result.Diagnostic.Message},
				};
				Json Records = Json::array();
				for (const auto &Record : Result.Records) Records.push_back(EncodeAssetRecord(Record));
				if (Records.empty() && Result.Record) Records.push_back(EncodeAssetRecord(*Result.Record));
				return SerializeBoundedResponse(SuccessResponse(requestId, {
					{"OperationSucceeded", Result.Ok},
					{"Asset", Result.Record ? Json(EncodeAssetRecord(*Result.Record)) : Json(nullptr)},
					{"Assets", std::move(Records)},
					{"Diagnostic", std::move(Diagnostic)},
					{"ProjectState", EncodeProjectState(World, PersistedRevision, CurrentProject)},
				}));
			}

			if (method == "GetSchema") return editor_detail::GetEditorSchema(Command, World.get());

			if ((method == "GetScriptSource" || method == "GetScriptBinding" || method == "ResolveScriptBinding") &&
				(!StudioSecurity.HasCapability(ScriptCapability::ReadDataModel) ||
					!StudioSecurity.HasCapability(ScriptCapability::EditorCommands)))
				return SerializeBoundedResponse(ErrorResponse(
					requestId, "Unauthorized", "Script source access requires EditorCommands and ReadDataModel"
				));
			if (Edit == ObjectEdit::ScriptSource &&
				(!StudioSecurity.HasCapability(ScriptCapability::MutateDataModel) ||
					!StudioSecurity.HasCapability(ScriptCapability::EditorCommands)))
				return Command.Fail("Unauthorized", "Script source mutation requires EditorCommands and MutateDataModel");
			if (Edit == ObjectEdit::PropertyBatch)
				return editor_detail::HandlePropertyBatch(
					Command, CurrentProject ? World.get() : nullptr, RequestCursor.has_value(), TeamAuthor, message
				);

			if (!World)
				return SerializeBoundedResponse(ErrorResponse(requestId, "ProjectRequired", "OpenProject must succeed first"));
			const editor_detail::EditorAuthoring Authoring{
				Command, World, Mutations, RequestTransaction, TransactionOwner, TeamAuthor
			};
			if (Edit != ObjectEdit::None)
				return editor_detail::HandleObjectEdit(Edit, Authoring, RequestCursor.has_value());

			if (method == "ReadBlockGridCell" || method == "EditBlockGridRegion" ||
				method == "ReadBlockGridPalette" || method == "DefineBlockGridBlock" || method == "CopyBlockGridRegion" ||
				method == "PreviewBlockGridPaste" || method == "PasteBlockGridRegion")
				return editor_detail::HandleBlockGridCommand(Authoring, GridClipboard);

			if (method == "GetTerrainAuthoringState" || method == "SubmitTerrainBrush" ||
				method == "GetTerrainEditStatus" || method == "CancelTerrainEdit" ||
				method == "UndoTerrainEdit" || method == "RedoTerrainEdit" || method == "RaycastTerrainSurface")
				return TerrainAuthoringState::Handle(Authoring, TerrainAuthoring, {
					.HasProject = CurrentProject.has_value(),
					.HasSnapshot = Cursor.has_value(),
					.Playing = static_cast<bool>(ActivePlaySession),
					.Previewing = ActiveAnimationPreview || GuiPreview,
					.Pump = [this] { PumpTerrainAuthoring(); },
					.ReadProjectState = [this] { return EncodeProjectState(World, PersistedRevision, CurrentProject); },
					.CheckPresentedFrame = [&Viewport](const Json &Frame, const WorldRoot &Space) {
						return Viewport.CheckPresentedFrame(Frame, Space);
					},
				});

			if (method == "ExportGasModel" || method == "ExportGasPlace")
				return Projects.ExportGas();
			if (method == "ImportGasModel" || method == "OpenGasPlace")
				return Projects.ImportGas(Authoring);

			if (method == "GetSnapshot") {
				if (!parameters.empty())
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "GetSnapshot takes no parameters"));
				if (!StudioSecurity.HasCapability(ScriptCapability::ReadDataModel))
					return SerializeBoundedResponse(ErrorResponse(requestId, "Unauthorized", "Snapshot access requires ReadDataModel"));
				if (!World) return SerializeBoundedResponse(ErrorResponse(requestId, "NoProjectLoaded", "No project is loaded"));
				if (TeamAuthor != 0) RequestCursor.reset();
				auto snapshot = CaptureSnapshot(World, SnapshotAudience::Editor);
				if (TeamAuthor == 0) RequestCursor = snapshot.Cursor;
				auto EncodedSnapshot = ParseGeneratedJson(SerializeSnapshot(snapshot), "Snapshot response");
				AddEditorPropertyValues(EncodedSnapshot, StudioSecurity, World->GetObjectId());
				bool Encoded = false;
				auto Response = SerializeBoundedResponse(SuccessResponse(
					requestId,
					{
						{"Snapshot", std::move(EncodedSnapshot)},
						{"ProjectState", Projects.CurrentState()},
					}
				), &Encoded);
				if (TeamAuthor != 0 && Encoded) RequestCursor = snapshot.Cursor;
				return Response;
			}

			if (method == "PollChanges") {
				if (!StudioSecurity.HasCapability(ScriptCapability::ReadDataModel))
					return SerializeBoundedResponse(ErrorResponse(requestId, "Unauthorized", "Journal access requires ReadDataModel"));
				if (!RequestCursor)
					return SerializeBoundedResponse(ErrorResponse(requestId, "SnapshotRequired", "GetSnapshot must establish a cursor"));
				if (!HasOnlyFields(parameters, {"MaximumRecords"}))
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "PollChanges has unknown parameters"));
				std::size_t maximumRecords = 256;
				if (parameters.contains("MaximumRecords")) {
					if (!parameters["MaximumRecords"].is_number_unsigned())
						return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "MaximumRecords must be unsigned"));
					maximumRecords = parameters["MaximumRecords"].get<std::size_t>();
					if (maximumRecords == 0 || maximumRecords > 256)
						return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "MaximumRecords is out of range"));
				}
				auto &Journal = ChangeJournal::Get();
				auto changes = Journal.ReadPinned(*RequestCursor, maximumRecords, TeamAuthor != 0);
				auto ResnapshotRequired = [&] {
					if (TeamAuthor != 0) RequestCursor.reset();
					return SerializeBoundedResponse(ErrorResponse(requestId, "ResnapshotRequired",
						TeamAuthor == 0 ? "Journal cursor was evicted" : "Journal page cannot be delivered as complete commits"));
				};
				if (changes.Status == ChangeReadStatus::ResnapshotRequired) return ResnapshotRequired();
				std::vector<WireJournalRecord> records;
				records.reserve(changes.Records.size());
				for (const auto &record : changes.Records) records.push_back(EncodeChangeRecord(*record));
				if (TeamAuthor == 0) RequestCursor = changes.Cursor;
				auto EncodedWire = SerializeWireJournalRecords(records);
				if (TeamAuthor != 0 && EncodedWire.size() > EditorHostMaximumResponseBytes) return ResnapshotRequired();
				auto wire = ParseGeneratedJson(EncodedWire, "Journal response");
				Json Result = {
					{"Records", std::move(wire["Records"])},
					{"Cursor", EncodeCursor(changes.Cursor)},
					{"ProjectState", EncodeProjectState(World, PersistedRevision, CurrentProject, TeamAuthor)},
				};
				if (TeamAuthor != 0)
					Result["HasMore"] = changes.Cursor.NextSequence < Journal.GetRetentionWindow(changes.Cursor.Scope).NextSequence;
				bool Encoded = false;
				auto Response = SerializeBoundedResponse(SuccessResponse(requestId, std::move(Result)), &Encoded);
				if (TeamAuthor != 0) {
					if (!Encoded) return ResnapshotRequired();
					RequestCursor = changes.Cursor;
				}
				return Response;
			}

			if (method == "GetScriptBinding" || method == "ResolveScriptBinding") {
				if (!StudioSecurity.HasCapability(ScriptCapability::ReadDataModel) ||
					!StudioSecurity.HasCapability(ScriptCapability::EditorCommands))
					return SerializeBoundedResponse(ErrorResponse(requestId, "Unauthorized", "Script binding requires EditorCommands and ReadDataModel"));
				if (!World || !CurrentProject)
					return SerializeBoundedResponse(ErrorResponse(requestId, "ProjectRequired", "Open a project first"));
				std::shared_ptr<LuaSourceContainer> Script;
				if (method == "GetScriptBinding") {
					if (!HasOnlyFields(parameters, {"Object"}) || !parameters.contains("Object"))
						return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "GetScriptBinding requires Object"));
					const auto Id = JsonCodec::DecodeObjectId(parameters["Object"]);
					if (!Id) return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "ObjectId is invalid"));
					const auto Target = ObjectRegistry::Get().Lookup(Id->ToObjectId());
					if (!Target || Target->GetReplicationScopeId() != World->GetObjectId())
						return SerializeBoundedResponse(ErrorResponse(requestId, "StaleObject", "Object is not live in the authoring project"));
					Script = std::dynamic_pointer_cast<LuaSourceContainer>(Target);
					if (!Script) return SerializeBoundedResponse(ErrorResponse(requestId, "NotScript", "Object is not a supported script"));
					const auto Found = FindScriptResource(World, Script->GetSourceId());
					if (Found.Error) return SerializeBoundedResponse(ErrorResponse(requestId, Found.Error, "Script resource lookup rejected"));
					if (Found.Script != Script)
						return SerializeBoundedResponse(ErrorResponse(requestId, "ResourceNotPersistent", "Script is not in the persistent project hierarchy"));
				} else {
				if (!HasOnlyFields(parameters, {"Binding", "ExpectedScope", "ExpectedObject", "ExpectedSourceVersion"}) ||
					!parameters.contains("Binding") ||
					parameters.contains("ExpectedScope") != parameters.contains("ExpectedObject") ||
					parameters.contains("ExpectedScope") != parameters.contains("ExpectedSourceVersion"))
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "ResolveScriptBinding requires Binding and complete source location fields"));
				std::optional<WireObjectId> ExpectedObject;
				std::optional<std::uint32_t> ExpectedSourceVersion;
				if (parameters.contains("ExpectedScope")) {
					const auto Scope = JsonCodec::DecodeObjectId(parameters["ExpectedScope"]);
					ExpectedObject = JsonCodec::DecodeObjectId(parameters["ExpectedObject"]);
					ExpectedSourceVersion = JsonCodec::DecodeUnsigned32(parameters["ExpectedSourceVersion"]);
					if (!Scope || !ExpectedObject || !ExpectedSourceVersion || *ExpectedSourceVersion == 0)
						return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Source location fence is invalid"));
					if (Scope->ToObjectId() != World->GetObjectId())
						return SerializeBoundedResponse(ErrorResponse(requestId, "StaleProject", "Source location belongs to a retired authoring scope"));
				}
					const auto &Binding = parameters["Binding"];
					if (!Binding.is_object() || Binding.size() != 5 ||
						!HasOnlyFields(Binding, {"Version", "ProjectId", "SourceId", "ClassSchemaId", "ClassDefinitionVersion"}) ||
						!Binding.contains("Version") || !Binding["Version"].is_number_unsigned() || Binding["Version"] != 1 ||
						!Binding.contains("ProjectId") || !Binding["ProjectId"].is_string() ||
						!Binding.contains("SourceId") || !Binding["SourceId"].is_string() ||
						!Binding.contains("ClassSchemaId") || !Binding["ClassSchemaId"].is_string() ||
						!Binding.contains("ClassDefinitionVersion"))
						return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Script binding fields are invalid"));
					const auto ProjectIdentity = ProjectId::Parse(Binding["ProjectId"].get_ref<const std::string &>());
					const auto SourceIdentity = ProjectId::Parse(Binding["SourceId"].get_ref<const std::string &>());
					const auto ClassId = SchemaId::Parse(Binding["ClassSchemaId"].get_ref<const std::string &>());
					const auto Version = JsonCodec::DecodeUnsigned32(Binding["ClassDefinitionVersion"]);
					if (!ProjectIdentity || !SourceIdentity || !ClassId ||
						ClassId->ToString() != Binding["ClassSchemaId"].get_ref<const std::string &>() || !Version || *Version == 0)
						return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "Script binding identities are invalid"));
					if (*ProjectIdentity != CurrentProject->Identity)
						return SerializeBoundedResponse(ErrorResponse(requestId, "StaleProject", "Binding belongs to another project"));
					const auto Found = FindScriptResource(World, Binding["SourceId"].get_ref<const std::string &>());
					if (Found.Error) return SerializeBoundedResponse(ErrorResponse(requestId, Found.Error, "Script resource lookup rejected"));
					Script = Found.Script;
					if (!Script) return SerializeBoundedResponse(ErrorResponse(requestId, "ResourceNotFound", "Script resource no longer exists"));
					const auto *Definition = InstanceClassRegistry::GetDefinition(Script.get());
				if (Definition->Id != *ClassId || Definition->DefinitionVersion != *Version)
					return SerializeBoundedResponse(ErrorResponse(requestId, "IncompatibleBinding", "Script resource schema changed"));
				if (ExpectedObject && ExpectedObject->ToObjectId() != Script->GetObjectId())
					return SerializeBoundedResponse(ErrorResponse(requestId, "StaleObject", "Source location belongs to a retired Script object"));
				if (ExpectedSourceVersion && *ExpectedSourceVersion != static_cast<std::uint32_t>(Script->GetSourceVersion()))
					return SerializeBoundedResponse(ErrorResponse(requestId, "SourceVersionConflict", "Source changed since the Play failure"));
				}
				return SerializeBoundedResponse(SuccessResponse(requestId, EncodeScriptBindingResult(*CurrentProject, World, PersistedRevision, Script)));
			}

			if (method == "GetScriptSource") {
				if (!StudioSecurity.HasCapability(ScriptCapability::ReadDataModel) ||
					!StudioSecurity.HasCapability(ScriptCapability::EditorCommands))
					return SerializeBoundedResponse(ErrorResponse(
						requestId, "Unauthorized", "Script source access requires EditorCommands and ReadDataModel"
					));
				if (!HasOnlyFields(parameters, {"Object"}) || !parameters.contains("Object"))
					return SerializeBoundedResponse(ErrorResponse(
						requestId, "MalformedRequest", "GetScriptSource requires an Object"
					));
				auto Object = JsonCodec::DecodeObjectId(parameters["Object"]);
				if (!Object)
					return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "ObjectId is invalid"));
				auto Target = ObjectRegistry::Get().Lookup(Object->ToObjectId());
				if (!Target || Target->GetReplicationScopeId() != World->GetObjectId())
					return SerializeBoundedResponse(ErrorResponse(
						requestId, "StaleObject", "Script identity is not live in the open project"
					));
				auto ScriptValue = std::dynamic_pointer_cast<LuaSourceContainer>(Target);
				if (!ScriptValue)
					return SerializeBoundedResponse(ErrorResponse(requestId, "NotScript", "Object is not a supported script"));
				return SerializeBoundedResponse(SuccessResponse(requestId, {
					{"Object", JsonCodec::EncodeObjectId(*Object)},
					{"Source", ScriptValue->GetSource()},
					{"SourceVersion", ScriptValue->GetSourceVersion()},
					{"AuthoritativeRevision", World->GetAuthoritativeRevision()},
				}));
			}

			return SerializeBoundedResponse(ErrorResponse(requestId, "UnknownMethod", "EditorHost method is not supported"));
		} catch (const nlohmann::json::exception &error) {
			(void)error;
			return SerializeBoundedResponse(ErrorResponse(requestId, "MalformedRequest", "EditorHost JSON fields are malformed"));
		} catch (const std::exception &error) {
			return SerializeBoundedResponse(ErrorResponse(requestId, "RequestRejected", error.what()));
		} catch (...) {
			return SerializeBoundedResponse(ErrorResponse(requestId, "InternalError", "Unknown EditorHost failure"));
		}
	}

	std::string EditorHost::OversizedRequestResponse() {
		return SerializeBoundedResponse(ErrorResponse(nullptr, "RequestTooLarge", "Request exceeded its byte limit"));
	}
}
