// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorProjectCommands.hpp"

#include "editor/EditorAnimationCommands.hpp"
#include "editor/EditorAuthoring.hpp"
#include "editor/EditorPackaging.hpp"
#include "editor/EditorTerrainAuthoring.hpp"
#include "gargantuan/assets/GasDependencies.hpp"
#include "gargantuan/assets/GasInstanceSerialization.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/filesystem/Paths.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/reflection/PreRunCollection.hpp"
#include "gargantuan/reflection/PreRunRegistration.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "gargantuan/services/AssetService.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "terrain/RenderStage.hpp"
#include "terrain/ScenePersistence.hpp"

#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace gargantuan {
	using editor_detail::EncodeBase64;
	using editor_detail::EncodeProjectState;
	using editor_detail::GetEditorTerrainMaterialBlending;
	using editor_detail::GetEditorTerrainPalette;
	using editor_detail::Json;
	using editor_detail::MutationStatusName;
	using JsonCodec::HasOnlyFields;

	namespace {
		constexpr std::size_t MaximumGasTransferBytes = 512 * 1024;

		std::string PreRunRevision(const std::optional<std::string> &Source) {
			if (!Source) return "missing";
			return AssetContentId::Hash(std::span(reinterpret_cast<const std::uint8_t *>(Source->data()), Source->size())).ToString();
		}

		Json EncodeBase64Chunks(const std::vector<std::uint8_t> &Bytes) {
			const auto Encoded = EncodeBase64(Bytes);
			Json Chunks = Json::array();
			for (std::size_t Offset = 0; Offset < Encoded.size(); Offset += MaximumProtocolStringBytes)
				Chunks.push_back(Encoded.substr(Offset, MaximumProtocolStringBytes));
			if (Chunks.empty()) Chunks.push_back("");
			return Chunks;
		}

		std::vector<std::uint8_t> DecodeBase64Chunks(const Json &Chunks, std::size_t MaximumBytes) {
			const auto MaximumEncoded = ((MaximumBytes + 2) / 3) * 4;
			const auto MaximumChunks = (MaximumEncoded + MaximumProtocolStringBytes - 1) / MaximumProtocolStringBytes;
			if (!Chunks.is_array() || Chunks.empty() || Chunks.size() > MaximumChunks)
				throw std::invalid_argument("Base64 chunk count exceeds its limit");
			std::string Encoded;
			for (const auto &Chunk : Chunks) {
				if (!Chunk.is_string()) throw std::invalid_argument("Base64 chunk must be a string");
				const auto &Text = Chunk.get_ref<const std::string &>();
				if (Text.size() > MaximumProtocolStringBytes || Text.size() > MaximumEncoded - Encoded.size())
					throw std::invalid_argument("Base64 data exceeds its byte limit");
				Encoded += Text;
			}
			if (Encoded.size() % 4 != 0) throw std::invalid_argument("Base64 length is invalid");
			constexpr std::string_view Alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
			std::vector<std::uint8_t> Bytes;
			Bytes.reserve(Encoded.size() / 4 * 3);
			for (std::size_t Offset = 0; Offset < Encoded.size(); Offset += 4) {
				std::uint32_t Value = 0;
				for (std::size_t Index = 0; Index < 4; ++Index) {
					const char Character = Encoded[Offset + Index];
					const auto Digit = Alphabet.find(Character);
					if (Digit == std::string_view::npos && !(Character == '=' && Index >= 2 && Offset + 4 == Encoded.size()))
						throw std::invalid_argument("Base64 is invalid");
					Value = (Value << 6) | (Character == '=' ? 0 : static_cast<std::uint32_t>(Digit));
				}
				Bytes.push_back(static_cast<std::uint8_t>(Value >> 16));
				if (Encoded[Offset + 2] != '=') Bytes.push_back(static_cast<std::uint8_t>(Value >> 8));
				if (Encoded[Offset + 3] != '=') Bytes.push_back(static_cast<std::uint8_t>(Value));
			}
			if (Bytes.size() > MaximumBytes || EncodeBase64(Bytes) != Encoded)
				throw std::invalid_argument("Base64 data is oversized or noncanonical");
			return Bytes;
		}

		Json EncodePreRunSource(std::string_view Source) {
			ValidateProtocolString(Source, MaximumPreRunSourceBytes, "PreRun source");
			return EncodeBase64Chunks(std::vector<std::uint8_t>(Source.begin(), Source.end()));
		}

		std::string DecodePreRunSource(const Json &Chunks) {
			const auto Bytes = DecodeBase64Chunks(Chunks, MaximumPreRunSourceBytes);
			std::string Source(Bytes.begin(), Bytes.end());
			ValidateProtocolString(Source, MaximumPreRunSourceBytes, "PreRun source");
			return Source;
		}
	}

	std::string EditorHost::ProjectCommands::PreRun() const {
		const bool Write = Command.Method == "SetPreRunSource", Read = Command.Method == "GetPreRunSource";
		if (!Command.Security.HasCapability(ScriptCapability::EditorCommands) ||
			!Command.Security.HasCapability(Write ? ScriptCapability::MutateDataModel : ScriptCapability::ReadDataModel))
			return Command.Fail("Unauthorized", "PreRun authoring requires explicit EditorCommands and read/write authority");
		if (!Host.World || !Host.CurrentProject) return Command.Fail("ProjectRequired", "Open a project first");
		if (!HasOnlyFields(Params, Read ? std::initializer_list<std::string_view>{"CollectionVersion"} :
			std::initializer_list<std::string_view>{"ProjectRoot", "ExpectedSourceRevision", "SourceBase64", "CollectionVersion"}) ||
			(Params.contains("CollectionVersion") && (!Params["CollectionVersion"].is_number_integer() || Params["CollectionVersion"] != 1)) ||
			(!Read && (!Params.contains("ProjectRoot") || !Params.contains("ExpectedSourceRevision") ||
				!Params["ExpectedSourceRevision"].is_string() || !Params.contains("SourceBase64"))))
			return Command.Fail("MalformedRequest", "Invalid PreRun authoring fields");
		if (Host.ActivePreRunSchemaGeneration != GetRuntimeSchemaLifecycle().GetActiveGeneration())
			return Command.Fail("StaleSchema", "Reopen the project after schema replacement");
		const auto Saved = ReadProjectPreRunSource(Host.CurrentProject->Root);
		const bool CollectionClient = Params.contains("CollectionVersion");
		if (Saved && Saved->starts_with(PreRunCollectionPrefix) && !CollectionClient)
			return Command.Fail("UnsupportedPreRunCollection", "This project requires a collection-aware PreRun editor");
		const auto Location = Paths::ToGenericUtf8(Host.CurrentProject->Root);
		const auto LocationRevision = AssetContentId::Hash(std::span(reinterpret_cast<const std::uint8_t *>(Location.data()), Location.size())).ToString();
		const auto Revision = PreRunRevision(Saved) + "@" + LocationRevision;
		auto State = [&] {
			return Json{{"ProjectRoot", JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Host.World->GetObjectId()))},
				{"Path", ".gargantuan/prerun.luau"}, {"Exists", Saved.has_value()}, {"SourceRevision", Revision},
				{"ActiveSourceRevision", PreRunRevision(Host.ActivePreRunSource)}, {"SchemaGeneration", Host.ActivePreRunSchemaGeneration},
				{"ReloadRequired", Saved != Host.ActivePreRunSource}, {"MaximumSourceBytes", MaximumPreRunSourceBytes}};
		};
		if (Read) {
			auto Result = State(); Result["SourceBase64"] = EncodePreRunSource(Saved.value_or(""));
			return Command.Reply(std::move(Result));
		}
		const auto Root = JsonCodec::DecodeObjectId(Params["ProjectRoot"]);
		if (!Root || Root->ToObjectId() != Host.World->GetObjectId())
			return Command.Fail("StaleProject", "PreRun buffer belongs to another project generation");
		if (Params["ExpectedSourceRevision"] != Revision)
			return Command.Fail("Conflict", "PreRun source changed; reload or preserve the local buffer");
		if (Host.World->Transactions.GetOpenCount() != 0 || (Host.ActivePackageJob && !Host.ActivePackageJob->Complete()))
			return Command.Fail("LifecycleConflict", "Finish the active transaction or package job first");
		std::string Source;
		try {
			Source = DecodePreRunSource(Params["SourceBase64"]);
			if (Source.starts_with(PreRunCollectionPrefix)) {
				if (!CollectionClient) throw std::invalid_argument("PreRun collection support is required");
				(void)ReadPreRunChunks(Source);
			}
		}
		catch (const std::invalid_argument &Error) { return Command.Fail("InvalidSource", Error.what()); }
		if (Write) {
			try {
				if (!Host.CurrentProject->ReplacePreRunSource(Saved, Source, Host.PersistenceCheckpointForTesting))
					throw PreRunSourceConflict("PreRun source changed before commit");
			} catch (const PreRunSourceConflict &Error) {
				return Command.Fail("Conflict", Error.what());
			}
			auto Result = State(); Result["Exists"] = true; Result["SourceRevision"] = PreRunRevision(Source) + "@" + LocationRevision;
			Result["ReloadRequired"] = std::optional<std::string>(Source) != Host.ActivePreRunSource;
			return Command.Reply(std::move(Result));
		}
		auto Result = State();
		const auto Diagnostic = ValidatePreRunSource(Source);
		Result["Validated"] = !Diagnostic; Result["ActiveSchemaChanged"] = false;
		Result["ValidatedSourceRevision"] = PreRunRevision(Source);
		Result["Diagnostics"] = Json::array();
		if (Diagnostic) {
			auto Message = Diagnostic->Message;
			if (Diagnostic->Source.starts_with("PreRun/")) Message = Diagnostic->Source + ": " + Message;
			Message = Message.substr(0, 4096);
			while (!Message.empty() && !IsValidProtocolUtf8(Message)) Message.pop_back();
			Result["Diagnostics"].push_back({{"Code", GetPreRunDiagnosticCodeName(Diagnostic->Code)},
				{"Source", ".gargantuan/prerun.luau"}, {"Definition", Diagnostic->Definition.substr(0, 256)}, {"Message", Message}});
		}
		return Command.Reply(std::move(Result));
	}

	std::string EditorHost::ProjectCommands::ExportGas() const {
		if (!Host.CurrentProject || !Command.Security.HasCapability(ScriptCapability::ReadDataModel) ||
			!Command.Security.HasCapability(ScriptCapability::EditorCommands))
			return Command.Fail("Unauthorized", "GAS export requires project authoring access");
		const bool IsModel = Command.Method == "ExportGasModel";
		SerializationResult<Gas::Document> Document;
		std::optional<terrain::TerrainCapture> CapturedTerrain;
		terrain::DomainTerrainCaptures CapturedDomains;
		if (IsModel) {
			if (!HasOnlyFields(Params, {"Roots", "AssetIds"}) || !Params.contains("Roots") ||
				!Params["Roots"].is_array() || Params["Roots"].empty() || Params["Roots"].size() > 256)
				return Command.Fail("MalformedRequest", "GASM export requires up to 256 root identities");
			std::vector<Gas::Dependency> RequestedDependencies;
			if (Params.contains("AssetIds")) {
				const auto &Ids = Params["AssetIds"];
				if (!Ids.is_array() || Ids.size() > Gas::MaximumDependencies)
					return Command.Fail("MalformedRequest", "GASM asset identity list is invalid");
				RequestedDependencies.reserve(Ids.size());
				for (const auto &EncodedId : Ids) {
					const auto Id = EncodedId.is_string() ? AssetId::Parse(EncodedId.get_ref<const std::string &>()) : std::nullopt;
					if (!Id)
						return Command.Fail("MalformedRequest", "GASM asset identity is invalid");
					RequestedDependencies.push_back({*Id, {}});
				}
			}
			std::vector<std::shared_ptr<Instance>> Roots;
			Roots.reserve(Params["Roots"].size());
			for (const auto &EncodedRoot : Params["Roots"]) {
				const auto Id = JsonCodec::DecodeObjectId(EncodedRoot);
				const auto Root = Id ? ObjectRegistry::Get().Lookup(Id->ToObjectId()) : nullptr;
				if (!Root || Root->GetDataModel() != Host.World)
					return Command.Fail("StaleObject", "GASM root is outside the current project");
				Roots.push_back(Root);
			}
			Document = InstanceSerialization::CaptureGasDocument(Roots, Gas::DocumentKind::Model);
			if (Document) {
				Document->Dependencies = std::move(RequestedDependencies);
				for (const auto &Node : Document->Nodes) {
					const auto *Class = InstanceClassRegistry::GetDefinitionBySchemaId(Node.Class);
					if (!Class || !Class->EditorVisible || Host.World->IsProtectedServiceClass(Node.Class) ||
						Node.Class == SchemaId::FromNativeName("Engine", "FileLink"))
						return Command.Fail("GasExportFailed",
							"GASM selection includes a class that cannot be inserted");
				}
				const auto Assets = std::dynamic_pointer_cast<AssetService>(
					Host.World->FindFirstChildOfClass("AssetService", false));
				auto Pins = Gas::ResolveDependencies(*Document, Assets.get(), false);
				if (!Pins)
					return Command.Fail("GasExportFailed", Pins.error().Message);
				Document->Dependencies = std::move(*Pins);
			}
		} else {
			if (!Params.empty())
				return Command.Fail("MalformedRequest", "GASP export takes no parameters");
			Document = Host.CurrentProject->CaptureGasPlace(Host.World, &CapturedTerrain, &CapturedDomains);
			if (Document && (Document->Place->PreRunSource != Host.ActivePreRunSource ||
				GetRuntimeSchemaLifecycle().GetActiveGeneration() != Host.ActivePreRunSchemaGeneration))
				return Command.Fail("GasExportFailed",
					"Reopen the project to apply PreRun changes before exporting");
		}
		if (!Document)
			return Command.Fail("GasExportFailed", Document.error().Message);
		const auto Encoded = Gas::Encode(*Document);
		if (!Encoded)
			return Command.Fail("GasExportFailed", Encoded.error().Message);
		if (Encoded->size() > MaximumGasTransferBytes)
			return Command.Fail("ResourceLimit", "GAS exceeds the EditorHost transfer limit");
		if (CapturedTerrain || !CapturedDomains.empty()) {
			try {
				if (CapturedTerrain) Host.CurrentProject->PersistTerrainArtifacts(*CapturedTerrain);
				for (const auto &[Node, Capture] : CapturedDomains) Host.CurrentProject->PersistTerrainArtifacts(Capture, Node);
			} catch (const std::exception &Error) {
				return Command.Fail("GasExportFailed", Error.what());
			}
		}
		return Command.Reply({
			{"DataBase64", EncodeBase64Chunks(*Encoded)},
			{"DocumentKind", IsModel ? "Model" : "Place"}, {"FormatVersion", Gas::GetFormatVersion(*Document)},
		});
	}

	std::string EditorHost::ProjectCommands::ImportGas(const editor_detail::EditorAuthoring &Authoring) const {
		const bool IsModel = Command.Method == "ImportGasModel";
		if (!Host.CurrentProject || !Command.Security.HasCapability(ScriptCapability::MutateDataModel) ||
			!Command.Security.HasCapability(ScriptCapability::EditorCommands))
			return Command.Fail("Unauthorized", "GAS import requires project authoring access");
		if (!Host.Cursor)
			return Command.Fail("SnapshotRequired", "GetSnapshot must establish a cursor");
		if (!HasOnlyFields(Params, IsModel
			? std::initializer_list<std::string_view>{"DataBase64", "ExpectedRevision", "Parent"}
			: std::initializer_list<std::string_view>{"DataBase64", "ExpectedRevision"}) ||
			!Params.contains("DataBase64") || !Command.ExpectedRevision || (IsModel && !Params.contains("Parent")))
			return Command.Fail("MalformedRequest", "GAS import fields are invalid");
		if (Command.ConflictsWith(*Host.World) || Host.World->Transactions.GetOpenCount() != 0)
			return Command.Fail("Conflict", "GAS import requires a current revision and closed transaction");
		Gas::Binary Data;
		try {
			Data = DecodeBase64Chunks(Params["DataBase64"], MaximumGasTransferBytes);
		} catch (const std::invalid_argument &) {
			return Command.Fail("InvalidGasDocument", "GAS transfer data is invalid");
		}
		auto Document = Gas::Decode(Data);
		if (!Document || Document->Kind != (IsModel ? Gas::DocumentKind::Model : Gas::DocumentKind::Place))
			return Command.Fail("InvalidGasDocument", "GAS document is invalid or has the wrong kind");
		if (IsModel) {
			const auto Parent = JsonCodec::DecodeObjectId(Params["Parent"]);
			if (!Parent)
				return Command.Fail("MalformedRequest", "GASM import requires a parent identity");
			const auto Result = Authoring.Gateway.Apply(ImportGasModelCommand{
				std::make_shared<const Gas::Document>(std::move(*Document)), Parent->ToObjectId(), *Command.ExpectedRevision,
			}, Authoring.Authority());
			if (!Result.Succeeded() || !Result.Object)
				return Command.Fail(MutationStatusName(Result.Status), Result.Message);
			return Command.Reply({
				{"Root", JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(*Result.Object))},
				{"ProjectState", EncodeProjectState(Host.World, Host.PersistedRevision, Host.CurrentProject)},
			});
		}
		if (Document->Place->PreRunSource != Host.ActivePreRunSource ||
			GetRuntimeSchemaLifecycle().GetActiveGeneration() != Host.ActivePreRunSchemaGeneration)
			return Command.Fail("GasImportFailed",
				"GASP PreRun requires the schema already active in the current project");
		StagedWorld Staged;
		auto &Candidate = Staged.Value;
		std::string Response;
		std::shared_ptr<const terrain::RenderState> TerrainRender;
		try {
			ScopedChangeJournalSuppression Suppression;
			Candidate = Host.CurrentProject->LoadGasPlace(*Document);
			const auto Space = std::dynamic_pointer_cast<Workspace>(Candidate->GetService("Workspace"));
			if (!Space || !Space->GetTerrain())
				return Command.Fail("InvalidProject", "GASP place has no valid Workspace");
			const auto Terrain = Space->GetTerrain();
			auto Preview = terrain::TerrainRenderPreview::Prepare(Terrain->GetField(), GetEditorTerrainPalette(Candidate),
				GetEditorTerrainMaterialBlending(*Space));
			if (!Preview && Preview.error() == terrain::EditStatus::ReopenCapacityExceeded)
				return Command.Fail("TerrainReopenCapacityExceeded",
					"Editable terrain supports up to 512 stored pages and 1024 contour candidates.");
			if (!Preview)
				return Command.Fail("TerrainPreviewUnavailable",
					"The GASP place exceeds the edit viewport terrain budget or could not be prepared.");
			TerrainRender = std::move(*Preview).Bind(Terrain->GetObjectId());
			Candidate->InitializeLoadedProjectRevision();
			Response = Command.Reply({
				{"Root", JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Candidate->GetObjectId()))},
				{"ProjectState", ActiveState(Candidate, 0, Host.CurrentProject)},
			});
		} catch (const std::exception &) {
			return Command.Fail("GasImportFailed", "GASP place could not be opened with the current project inputs");
		}
		Host.ResetEditorViewportDocument();
		Host.World->Destroy();
		Host.World = std::move(Candidate);
		Host.DefaultViewportTerrain = std::move(TerrainRender);
		Host.ViewportPublisher->SetTerrainRenderState(Host.DefaultViewportTerrain);
		Host.ActiveAnimationPreview.reset();
		Host.PersistedRevision = 0;
		Host.ResetAuthoringCursors();
		Host.ViewportCamera = RenderCameraInput{};
		Host.AdvanceViewportGeneration();
		return Response;
	}
}
