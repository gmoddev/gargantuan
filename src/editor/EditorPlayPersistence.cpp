// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorPlayCommands.hpp"

#include "gargantuan/filesystem/Paths.hpp"
#include "gargantuan/persistence/LocalPersistenceProvider.hpp"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_stdinc.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <map>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <variant>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace gargantuan {
	using editor_detail::DecodeCanonicalDecimal;
	using editor_detail::EncodeBase64;
	using editor_detail::Json;
	using JsonCodec::HasOnlyFields;

	namespace {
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

	std::expected<std::shared_ptr<IPersistenceProvider>, std::string> EditorHost::PlayCommands::AdmitPersistence(
		const EditorHost &Host, const CommandType &Command, std::string_view Mode) {
		std::shared_ptr<IPersistenceProvider> Persistence;
		if (Mode == "NodeDevelopment") {
			if (!Host.MatchesNodeDevelopmentProject(Host.CurrentProject))
				return std::unexpected(Command.Fail("PlayNodeDevelopmentUnavailable",
					"The opened project has no approved private Node development binding"));
			try {
				Persistence = Host.NodeDevelopment->Admit();
			} catch (const std::exception &) {
				// Suppress native profile details and credentials at the Studio boundary.
			}
			if (!Persistence)
				return std::unexpected(Command.Fail("PlayNodeDevelopmentUnavailable",
					"Private Node development persistence admission failed"));
		} else if (Mode != "Disabled") {
			try {
				if (Mode == "Disposable")
					Persistence = MakeMemoryPersistenceProvider();
				else if (SupportsDurableLocalPersistence())
					Persistence = OpenPersistentPlayStorage(*Host.CurrentProject, true);
			} catch (const std::exception &) {
				return std::unexpected(Command.Fail("PlayPersistenceUnavailable", "Local Play data could not be opened"));
			}
			if (!Persistence)
				return std::unexpected(Command.Fail("PlayPersistenceUnavailable", "Requested local Play storage is unavailable"));
		}
		return Persistence;
	}

	PlaySession::WorldStorage EditorHost::PlayCommands::GetPlayWorldStorage(
		const Project &ProjectValue, std::string_view Mode) {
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

	std::string EditorHost::PlayCommands::StorageRecord(EditorHost &Host, const CommandType &Command) {
		const auto &Params = Command.Params;
		const bool Reset = Command.Method == "ResetPlayPersistenceRecord";
		if (!Command.Security.HasCapability(ScriptCapability::EditorCommands) ||
			!Command.Security.HasCapability(ScriptCapability::ReadDataModel))
			return Command.Fail("Unauthorized", "Play storage inspection requires owner access");
		if (!Host.World || !Host.CurrentProject)
			return Command.Fail("ProjectRequired", "OpenProject must succeed first");
		if (Host.ActivePlaySession || Host.ActiveAnimationPreview)
			return Command.Fail("PlayPersistenceBusy", "Stop Play and Preview before inspecting local data");
		if (!HasOnlyFields(Params, Reset ? std::initializer_list<std::string_view>{"Kind", "Store", "Key", "Revision"} :
			std::initializer_list<std::string_view>{"Kind", "Store", "Key"}) ||
			!Params.contains("Kind") || !Params["Kind"].is_string() ||
			!Params.contains("Store") || !Params["Store"].is_string() ||
			!Params.contains("Key") || !Params["Key"].is_string())
			return Command.Fail("MalformedRequest", "Play storage record fields are invalid");
		const auto &Kind = Params["Kind"].get_ref<const std::string &>();
		const auto &Store = Params["Store"].get_ref<const std::string &>();
		const auto &Key = Params["Key"].get_ref<const std::string &>();
		if ((Kind != "KeyValue" && Kind != "Document") || !IsPersistenceStoreName(Store) || !IsPersistenceKey(Key))
			return Command.Fail("MalformedRequest", "Play storage record identity is invalid");
		std::optional<std::uint64_t> Revision;
		if (Reset) {
			Revision = Params.contains("Revision") ? DecodeCanonicalDecimal(Params["Revision"]) : std::nullopt;
			if (!Revision)
				return Command.Fail("MalformedRequest", "Reset requires the inspected revision");
		}
		try {
			auto Provider = SupportsDurableLocalPersistence() ? OpenPersistentPlayStorage(*Host.CurrentProject, false) : nullptr;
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
			return Command.Reply(std::move(Reply));
		} catch (const std::exception &) {
			return Command.Fail("PlayPersistenceUnavailable", "Local Play data is unavailable");
		}
	}
}
