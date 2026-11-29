// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/runtime/WorldCatalog.hpp"
#include "gargantuan/runtime/ApplicationSession.hpp"
#include "gargantuan/filesystem/ProjectIdentity.hpp"
#include "gargantuan/assets/AssetTypes.hpp"
#include "serialization/JsonCodec.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <unordered_set>

namespace gargantuan {
	namespace {
		using Json = JsonCodec::Json;
		constexpr std::size_t MaximumSlots = 128, PageSize = 10;
		PersistenceRequest RootRequest() {
			return {.Store = "ApplicationWorldCatalog", .Key = "Slots"};
		}
		PersistenceRequest PreferencesRequest() { return {.Store = "ApplicationPreferences", .Key = "Settings"}; }
		Json EncodeValues(const ApplicationValues &Values) {
			Json Result = Json::object();
			for (const auto &[Key, Value] : Values) std::visit([&](const auto &Item) { Result[Key] = Item; }, Value);
			return Result;
		}
		ApplicationValues DecodeValues(const Json &Object, std::size_t MaximumKeys, std::size_t MaximumBytes) {
			if (!Object.is_object() || Object.size() > MaximumKeys || Object.dump().size() > MaximumBytes)
				throw std::invalid_argument("Invalid application values");
			ApplicationValues Values;
			for (const auto &[Key, Value] : Object.items()) {
				if (Key.empty() || Key.size() > 64 || Key.find('\0') != std::string::npos || !IsPersistenceUtf8(Key))
					throw std::invalid_argument("Invalid application value key");
				if (Value.is_boolean()) Values.emplace(Key, Value.get<bool>());
				else if (Value.is_number() && std::isfinite(Value.get<double>())) Values.emplace(Key, Value.get<double>());
				else if (Value.is_string()) {
					auto Text = Value.get<std::string>();
					if (Text.size() > 1024 || Text.find('\0') != std::string::npos || !IsPersistenceUtf8(Text))
						throw std::invalid_argument("Invalid application value string");
					Values.emplace(Key, std::move(Text));
				} else throw std::invalid_argument("Invalid application value type");
			}
			return Values;
		}
		bool ValidPreview(const std::string &Preview) {
			return Preview.size() <= 256 && Preview.find('\0') == std::string::npos && IsPersistenceUtf8(Preview);
		}
		bool ValidName(const std::string &Text) {
			return !Text.empty() && Text.size() <= 96 && IsPersistenceUtf8(Text) &&
				std::ranges::none_of(Text, [](unsigned char Byte) { return Byte < 32 || Byte == 127; });
		}
		bool ValidSeed(const std::string &Text) {
			return Text.size() <= 128 && IsPersistenceUtf8(Text) && Text.find('\0') == std::string::npos;
		}
		std::vector<WorldSlot> Decode(const PersistenceRecord &Record, const std::string &Baseline, const std::vector<std::string> &CompatibleBaselines) {
			const auto &Bytes = std::get<PersistenceBytes>(Record.Payload);
			const auto Document = JsonCodec::Parse({reinterpret_cast<const char *>(Bytes.data()), Bytes.size()},
				PersistenceMaxValueBytes, "world catalog");
			if (!Document || (Document->at("Version") != 1 && Document->at("Version") != 2 && Document->at("Version") != 3) || !Document->at("Slots").is_array() ||
				Document->at("Slots").size() > MaximumSlots) throw std::invalid_argument("Unsupported catalog");
			std::vector<WorldSlot> Slots;
			std::unordered_set<std::string> SaveIds, WorldIds;
			for (const auto &Row : Document->at("Slots")) {
				WorldSlot Slot{Row.at("SaveId").get<std::string>(), Row.at("WorldId").get<std::string>(),
					Row.at("Name").get<std::string>(), Row.at("Seed").get<std::string>()};
				Slot.Initializing = Row.value("Initializing", false);
				Slot.Deleted = Row.value("Deleted", false);
				Slot.LastPlayed = Row.value("LastPlayed", std::uint64_t{});
				Slot.Metadata = DecodeValues(Row.value("Metadata", Json::object()), 16, 2048);
				Slot.Preview = Row.value("Preview", "");
				Slot.Baseline = Row.value("Baseline", "");
				Slot.PreviousBaseline = Row.value("PreviousBaseline", "");
				Slot.StorageId = Row.value("StorageId", "");
				Slot.PreviousStorageId = Row.value("PreviousStorageId", "");
				Slot.MigrationId = Row.value("MigrationId", "");
				Slot.MigrationPlanHash = Row.value("MigrationPlanHash", "");
				Slot.PendingMigrationId = Row.value("PendingMigrationId", "");
				Slot.PendingStorageId = Row.value("PendingStorageId", "");
				Slot.PendingBaseline = Row.value("PendingBaseline", "");
				Slot.PendingPlanHash = Row.value("PendingPlanHash", "");
				if (Document->at("Version") != 3 && (!Slot.StorageId.empty() || !Slot.PreviousStorageId.empty() ||
					!Slot.MigrationId.empty() || !Slot.MigrationPlanHash.empty() || !Slot.PendingMigrationId.empty() ||
					!Slot.PendingStorageId.empty() || !Slot.PendingBaseline.empty() || !Slot.PendingPlanHash.empty()))
					throw std::invalid_argument("Migration state requires catalog version 3");
				for (const auto *Id : {&Slot.StorageId, &Slot.PreviousStorageId, &Slot.MigrationId, &Slot.PendingMigrationId, &Slot.PendingStorageId})
					if (!Id->empty() && !ProjectId::Parse(*Id)) throw std::invalid_argument("Invalid migration identity");
				if ((!Slot.MigrationId.empty() && !AssetContentId::Parse(Slot.MigrationPlanHash)) ||
					(Slot.MigrationId.empty() && !Slot.MigrationPlanHash.empty()) ||
					(!Slot.PendingMigrationId.empty() && (!AssetContentId::Parse(Slot.PendingPlanHash) || Slot.PendingStorageId.empty() ||
					Slot.PendingBaseline.empty() || Slot.PendingBaseline.size() > 512 || Slot.PendingStorageId == GetWorldStorageId(Slot))) ||
					(Slot.PendingMigrationId.empty() && (!Slot.PendingStorageId.empty() || !Slot.PendingBaseline.empty() || !Slot.PendingPlanHash.empty())))
					throw std::invalid_argument("Invalid migration state");
				Slot.Compatible = !Baseline.empty() && (Slot.Baseline == Baseline || std::ranges::find(CompatibleBaselines, Slot.Baseline) != CompatibleBaselines.end());
				if (!ProjectId::Parse(Slot.SaveId) || !ProjectId::Parse(Slot.WorldId) || !SaveIds.insert(Slot.SaveId).second ||
					!WorldIds.insert(Slot.WorldId).second ||
					!ValidName(Slot.Name) || !ValidSeed(Slot.Seed) || !ValidPreview(Slot.Preview)) throw std::invalid_argument("Invalid world slot");
				Slots.push_back(std::move(Slot));
			}
			std::unordered_set<std::string> StorageIds;
			for (const auto &Slot : Slots) {
				const auto &Storage = GetWorldStorageId(Slot);
				if ((Storage != Slot.SaveId && SaveIds.contains(Storage)) || !StorageIds.insert(Storage).second)
					throw std::invalid_argument("World storage identity collision");
				if (!Slot.PendingStorageId.empty() && (SaveIds.contains(Slot.PendingStorageId) || !StorageIds.insert(Slot.PendingStorageId).second))
					throw std::invalid_argument("Migration storage identity collision");
			}
			return Slots;
		}
		PersistenceBytes Encode(const std::vector<WorldSlot> &Slots) {
			Json Rows = Json::array();
			bool MigrationFormat = false;
			for (const auto &Slot : Slots) {
				Json Row{{"SaveId", Slot.SaveId}, {"WorldId", Slot.WorldId},
				{"Name", Slot.Name}, {"Seed", Slot.Seed}, {"Baseline", Slot.Baseline}, {"Initializing", Slot.Initializing},
				{"Deleted", Slot.Deleted}, {"LastPlayed", Slot.LastPlayed}, {"Metadata", EncodeValues(Slot.Metadata)}, {"Preview", Slot.Preview},
				{"PreviousBaseline", Slot.PreviousBaseline}};
				if (!Slot.StorageId.empty() || !Slot.MigrationId.empty() || !Slot.PendingMigrationId.empty()) {
					MigrationFormat = true;
					Row.update(Json{{"StorageId", Slot.StorageId}, {"PreviousStorageId", Slot.PreviousStorageId},
						{"MigrationId", Slot.MigrationId}, {"MigrationPlanHash", Slot.MigrationPlanHash},
						{"PendingMigrationId", Slot.PendingMigrationId}, {"PendingStorageId", Slot.PendingStorageId},
						{"PendingBaseline", Slot.PendingBaseline}, {"PendingPlanHash", Slot.PendingPlanHash}});
				}
				Rows.push_back(std::move(Row));
			}
			const auto Text = Json{{"Version", MigrationFormat ? 3 : 2}, {"Slots", std::move(Rows)}}.dump();
			if (Text.size() > PersistenceMaxValueBytes) throw std::length_error("World catalog is full");
			const auto *Begin = reinterpret_cast<const std::byte *>(Text.data());
			return {Begin, Begin + Text.size()};
		}
		const char *Code(PersistenceStatus Status) {
			switch (Status) {
			case PersistenceStatus::Cancelled: return "Cancelled";
			case PersistenceStatus::StorageFull: return "StorageFull";
			case PersistenceStatus::Conflict: case PersistenceStatus::Busy: return "Busy";
			case PersistenceStatus::UnknownOutcome: return "UnknownOutcome";
			case PersistenceStatus::Deadline: return "TimedOut";
			default: return "Unavailable";
			}
		}
	}
	const std::string &GetWorldStorageId(const WorldSlot &Slot) { return Slot.StorageId.empty() ? Slot.SaveId : Slot.StorageId; }
	std::vector<WorldSlot> DecodeWorldCatalog(const PersistenceRecord &Record, const std::string &Baseline,
		const std::vector<std::string> &CompatibleBaselines) { return Decode(Record, Baseline, CompatibleBaselines); }
	PersistenceBytes EncodeWorldCatalog(const std::vector<WorldSlot> &Slots) { return Encode(Slots); }
	WorldCatalog::WorldCatalog(std::shared_ptr<IPersistenceProvider> Provider, std::shared_ptr<DataModel> Graph,
		std::string BaselineValue, SlotProvider OpenValue, std::vector<std::string> CompatibleBaselineValues, SlotGuard GuardValue)
		: Provider(Provider), Storage(std::move(Provider), Graph), Application(Graph), Baseline(std::move(BaselineValue)), CompatibleBaselines(std::move(CompatibleBaselineValues)),
		Open(std::move(OpenValue)), Guard(std::move(GuardValue)) {}
	std::unique_ptr<WorldCatalog> WorldCatalog::GetReader() const {
		return std::make_unique<WorldCatalog>(Provider, Application.lock(), Baseline, SlotProvider{}, CompatibleBaselines);
	}

	void WorldCatalog::Begin(WorldCatalogAction Requested, std::string Value, std::string Seed, ApplicationValues NewValues,
		std::string NewPreview, unsigned SchemaVersion) {
		if (Handle) throw std::logic_error("World catalog is busy");
		Action = Requested;
		Argument = std::move(Value);
		Writer.reset();
		NewSlot = {};
		Detail = Seed;
		Values = std::move(NewValues);
		Preview = std::move(NewPreview);
		Preferences = {SchemaVersion, Argument, Values};
		CurrentPhase = Phase::Reading;
		Writing = false;
		Cancelled = false;
		if (Action == WorldCatalogAction::Create) {
			if (!ValidName(Argument) || !ValidSeed(Seed)) throw std::invalid_argument("Invalid world name or seed");
			NewSlot = {ProjectId::New().ToString(), ProjectId::New().ToString(), Argument, std::move(Seed), Baseline};
		} else if (Action == WorldCatalogAction::WritePreferences) {
			NewSlot.SaveId = "Preferences";
			(void)DecodeValues(EncodeValues(Values), 64, 16384);
			std::uint64_t Revision{};
			const auto Parsed = std::from_chars(Argument.data(), Argument.data() + Argument.size(), Revision);
			if (!SchemaVersion || Parsed.ec != std::errc{} || Parsed.ptr != Argument.data() + Argument.size())
				throw std::invalid_argument("Invalid preferences revision or schema");
		} else if (Action != WorldCatalogAction::List && Action != WorldCatalogAction::ListDeleted && Action != WorldCatalogAction::ReadPreferences && !ProjectId::Parse(Argument))
			throw std::invalid_argument("Invalid save identity");
		if (Action == WorldCatalogAction::Rename && !ValidName(Detail)) throw std::invalid_argument("Invalid world name");
		if (Action == WorldCatalogAction::UpdateMetadata) {
			(void)DecodeValues(EncodeValues(Values), 16, 2048);
			if (!ValidPreview(Preview)) throw std::invalid_argument("Invalid preview reference");
		}
		if (Action == WorldCatalogAction::AdoptCompatibility && (Detail.empty() || Detail.size() > 512))
			throw std::invalid_argument("Invalid expected baseline");
		Handle = Storage.Submit(Action == WorldCatalogAction::ReadPreferences || Action == WorldCatalogAction::WritePreferences ? PreferencesRequest() : RootRequest());
	}
	void WorldCatalog::Cancel() {
		Cancelled = true;
		if (Handle && CanCancel()) (void)Handle->Cancel();
	}
	std::optional<WorldCatalogResult> WorldCatalog::Poll() {
		if (!Handle) return std::nullopt;
		if (SlotStorage) SlotStorage->Pump();
		else Storage.Pump();
		const auto &Current = Handle->Poll();
		if (Current.Status == PersistenceStatus::Pending) return std::nullopt;
		auto Terminal = std::move(Handle);
		const auto OpenReserved = [&] {
			CurrentPhase = Phase::Opening;
			SlotStorage = std::make_unique<PersistenceRuntime>(Open(NewSlot, true), Application);
			// The provider verifies its private profile identity on open. This read
			// merely forces that open on the worker. Its value belongs to gameplay.
			Handle = SlotStorage->Submit({.Store = "WorldAdmission", .Key = "Profile"});
		};
		if (CurrentPhase == Phase::Reserving) {
			if (Current.Status != PersistenceStatus::Ok) return WorldCatalogResult{.Code = Code(Current.Status),
				.RecoveryId = Current.Status == PersistenceStatus::UnknownOutcome ? NewSlot.SaveId : ""};
			OpenReserved();
			return std::nullopt;
		}
		if (CurrentPhase == Phase::Opening) {
			SlotStorage.reset();
			if (Current.Status != PersistenceStatus::Ok && Current.Status != PersistenceStatus::Missing)
				return WorldCatalogResult{.Code = Code(Current.Status), .RecoveryId = NewSlot.SaveId};
			CurrentPhase = Phase::ReadingReservation;
			Handle = Storage.Submit(RootRequest());
			return std::nullopt;
		}
		if (CurrentPhase == Phase::Publishing) {
			Writer.reset();
			if (Action == WorldCatalogAction::WritePreferences) {
				if (Current.Status != PersistenceStatus::Ok) return WorldCatalogResult{.Code = Code(Current.Status)};
				Preferences.Revision = std::to_string(Current.Revision);
				return WorldCatalogResult{.Preferences = Preferences};
			}
			if (Current.Status == PersistenceStatus::Ok) return WorldCatalogResult{.Items = {NewSlot}};
			return WorldCatalogResult{.Code = Code(Current.Status), .RecoveryId = NewSlot.SaveId};
		}
		if (Cancelled && !Writing) return WorldCatalogResult{.Code = "Cancelled"};
		if (Current.Status != PersistenceStatus::Ok && Current.Status != PersistenceStatus::Missing)
			return WorldCatalogResult{.Code = Code(Current.Status)};
		if (Action == WorldCatalogAction::Create && !Open) return WorldCatalogResult{.Code = "Unavailable"};
		const auto Revision = Current.Record ? Current.Record->Revision : 0;
		if (Action == WorldCatalogAction::ReadPreferences || Action == WorldCatalogAction::WritePreferences) {
			ApplicationPreferences Previous;
			try {
				if (Current.Record) {
					const auto &Bytes = std::get<PersistenceBytes>(Current.Record->Payload);
					const auto Document = JsonCodec::Parse({reinterpret_cast<const char *>(Bytes.data()), Bytes.size()}, 18000, "application preferences");
					if (!Document || Document->at("Version") != 1) throw std::invalid_argument("Invalid preferences format");
					Previous.SchemaVersion = Document->at("SchemaVersion").get<unsigned>();
					if (!Previous.SchemaVersion) throw std::invalid_argument("Invalid preferences schema");
					Previous.Values = DecodeValues(Document->at("Values"), 64, 16384);
				}
			} catch (const std::exception &) { return WorldCatalogResult{.Code = "RequiresRecovery"}; }
			Previous.Revision = std::to_string(Revision);
			if (Action == WorldCatalogAction::ReadPreferences) return WorldCatalogResult{.Preferences = Previous};
			if (Argument != Previous.Revision) return WorldCatalogResult{.Code = "Conflict"};
			if (Preferences.SchemaVersion < Previous.SchemaVersion) return WorldCatalogResult{.Code = "Incompatible"};
			auto Request = PreferencesRequest();
			Request.Operation = PersistenceOperation::Put;
			Request.ExpectedRevision = Revision;
			const auto Text = Json{{"Version", 1}, {"SchemaVersion", Preferences.SchemaVersion}, {"Values", EncodeValues(Values)}}.dump();
			const auto *Bytes = reinterpret_cast<const std::byte *>(Text.data());
			Request.Payload = PersistenceBytes(Bytes, Bytes + Text.size());
			Writing = true;
			CurrentPhase = Phase::Publishing;
			Handle = Storage.Submit(std::move(Request));
			return std::nullopt;
		}
		std::vector<WorldSlot> Slots;
		try { if (Current.Record) Slots = Decode(*Current.Record, Baseline, CompatibleBaselines); }
		catch (const std::exception &) { return WorldCatalogResult{.Code = "Incompatible"}; }
		const auto StoreSlots = [&](Phase Next) -> bool {
			auto Request = RootRequest();
			Request.Operation = PersistenceOperation::Put;
			Request.ExpectedRevision = Revision;
			try { Request.Payload = Encode(Slots); }
			catch (const std::length_error &) { Writer.reset(); return false; }
			Writing = true;
			CurrentPhase = Next;
			Handle = Storage.Submit(std::move(Request));
			return true;
		};
		if (Action == WorldCatalogAction::Rename || Action == WorldCatalogAction::Delete || Action == WorldCatalogAction::Restore ||
			Action == WorldCatalogAction::UpdateMetadata || Action == WorldCatalogAction::MarkPlayed || Action == WorldCatalogAction::AdoptCompatibility) {
			auto Found = std::ranges::find(Slots, Argument, &WorldSlot::SaveId);
			if (Found == Slots.end()) return WorldCatalogResult{.Code = "NotFound"};
			if (!Found->PendingMigrationId.empty()) return WorldCatalogResult{.Code = "RequiresRecovery", .RecoveryId = Found->PendingMigrationId};
			if (Found->Initializing) return WorldCatalogResult{.Code = "RequiresRecovery", .RecoveryId = Argument};
			if (Found->Deleted && Action != WorldCatalogAction::Restore && Action != WorldCatalogAction::Delete)
				return WorldCatalogResult{.Code = "Deleted", .RecoveryId = Argument};
			if (Action == WorldCatalogAction::Delete || Action == WorldCatalogAction::Restore || Action == WorldCatalogAction::AdoptCompatibility) {
				if (!Guard) return WorldCatalogResult{.Code = "Unavailable"};
				try { Writer = Guard(*Found); }
				catch (const WorldInUse &) { return WorldCatalogResult{.Code = "SaveInUse"}; }
				catch (const std::exception &) { return WorldCatalogResult{.Code = "Unavailable"}; }
				if (!Writer) return WorldCatalogResult{.Code = "Unavailable"};
				if (Action == WorldCatalogAction::AdoptCompatibility) {
					if (Found->Baseline == Baseline && Found->PreviousBaseline == Detail && !Detail.empty()) {
						Writer.reset(); return WorldCatalogResult{.Items = {*Found}};
					}
					if (Found->Baseline != Detail) { Writer.reset(); return WorldCatalogResult{.Code = "Conflict"}; }
					if (!Found->Compatible) { Writer.reset(); return WorldCatalogResult{.Code = "Incompatible"}; }
					if (Found->Baseline != Baseline) { Found->PreviousBaseline = Found->Baseline; Found->Baseline = Baseline; }
				} else Found->Deleted = Action == WorldCatalogAction::Delete;
			} else if (Action == WorldCatalogAction::Rename) Found->Name = Detail;
			else if (Action == WorldCatalogAction::UpdateMetadata) { Found->Metadata = Values; Found->Preview = Preview; }
			else Found->LastPlayed = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::seconds>(
				std::chrono::system_clock::now().time_since_epoch()).count());
			NewSlot = *Found;
			if (!StoreSlots(Phase::Publishing)) return WorldCatalogResult{.Code = "StorageFull"};
			return std::nullopt;
		}
		if (CurrentPhase == Phase::ReadingReservation) {
			auto Found = std::ranges::find(Slots, NewSlot.SaveId, &WorldSlot::SaveId);
			if (Found == Slots.end() || Found->WorldId != NewSlot.WorldId)
				return WorldCatalogResult{.Code = "Incompatible", .RecoveryId = NewSlot.SaveId};
			if (!Found->Initializing) return WorldCatalogResult{.Items = {*Found}};
			Found->Initializing = false;
			NewSlot = *Found;
			if (!StoreSlots(Phase::Publishing)) return WorldCatalogResult{.Code = "StorageFull", .RecoveryId = NewSlot.SaveId};
			return std::nullopt;
		}
		if (Action == WorldCatalogAction::Create) {
			if (Slots.size() == MaximumSlots) return WorldCatalogResult{.Code = "StorageFull"};
			NewSlot.Initializing = true;
			Slots.push_back(NewSlot);
			if (!StoreSlots(Phase::Reserving)) return WorldCatalogResult{.Code = "StorageFull"};
			return std::nullopt;
		}
		if (Action == WorldCatalogAction::Resolve) {
			auto Found = std::ranges::find(Slots, Argument, &WorldSlot::SaveId);
			if (Found == Slots.end()) return WorldCatalogResult{.Code = "NotFound"};
			if (Found->Initializing && Found->Compatible) {
				if (!Open) return WorldCatalogResult{.Code = "Unavailable", .RecoveryId = Found->SaveId};
				NewSlot = *Found;
				Writing = true;
				OpenReserved();
				return std::nullopt;
			}
			return WorldCatalogResult{.Items = {*Found}};
		}
		std::erase_if(Slots, [&](const WorldSlot &Slot) { return Slot.Deleted != (Action == WorldCatalogAction::ListDeleted); });
		// Interrupted creates remain discoverable by their original identity.
		// Selecting an Initializing slot reopens the reservation before publishing it.
		std::size_t Offset = 0;
		if (!Argument.empty()) {
			const auto Prefix = std::to_string(Revision) + "/";
			if (!Argument.starts_with(Prefix)) return WorldCatalogResult{.Code = "Incompatible"};
			const auto *End = Argument.data() + Argument.size();
			const auto Parsed = std::from_chars(Argument.data() + Prefix.size(), End, Offset);
			if (Parsed.ec != std::errc{} || Parsed.ptr != End || Offset >= Slots.size())
				return WorldCatalogResult{.Code = "InvalidOptions"};
		}
		const auto Next = std::min(Slots.size(), Offset + PageSize);
		return WorldCatalogResult{.NextCursor = Next < Slots.size() ? std::to_string(Revision) + "/" + std::to_string(Next) : "",
			.Items = {Slots.begin() + Offset, Slots.begin() + Next}};
	}
}
