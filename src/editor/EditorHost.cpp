// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "gargantuan/editor/EditorHost.hpp"
#include "editor/EditorViewportCommands.hpp"
#include "editor/EditorPlayCommands.hpp"
#include "editor/EditorAnimationCommands.hpp"
#include "editor/EditorProjectCommands.hpp"

#include "gargantuan/InstanceProperty.hpp"
#include "gargantuan/Log.hpp"
#include "gargantuan/classes/LuaSourceContainer.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "editor/EditorTerrainAuthoring.hpp"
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
#include "gargantuan/services/Workspace.hpp"
#include "serialization/JsonCodec.hpp"
#include "editor/EditorHistoryCommands.hpp"
#include "editor/EditorMutationCommands.hpp"
#include "editor/EditorCommand.hpp"
#include "editor/EditorSchemaDiscovery.hpp"
#include "editor/EditorAuthoring.hpp"
#include "editor/EditorBlockGridCommands.hpp"
#include "editor/EditorHostSchedule.hpp"
#include "editor/EditorViewportPresentation.hpp"

#include <SDL3/SDL_stdinc.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <type_traits>
#include <unordered_set>
#include <vector>

namespace gargantuan {
	namespace {
		using Json = JsonCodec::Json;
		using editor_detail::ErrorResponse;
		using editor_detail::SerializeBoundedResponse;
		using editor_detail::SuccessResponse;
		using JsonCodec::HasOnlyFields;
		using editor_detail::EncodeProjectState;
		using editor_detail::ObjectEdit;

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
		ActivePlaySession.reset();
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

	bool EditorHost::HasPendingTerrainWork() const {
		return TerrainAuthoring && TerrainAuthoring->Pending && World;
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
			const auto Play = PlayCommands::GetRoute(method);
			// Batch failures and diagnostic operations cannot commit an unrelated
			// expired legacy group. These diagnostics do not edit document state.
			if (TeamAuthor == 0 && World && Edit != ObjectEdit::PropertyBatch &&
				!Play.PreserveTransaction && !AnimationCommand)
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
					"StandardReleaseV1", "CommercialCandidateV1", "PackagePolicyPaging",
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

			if (Play.Handle) return Play.Handle(*this, Command);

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
