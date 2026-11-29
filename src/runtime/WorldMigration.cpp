// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/runtime/WorldMigration.hpp"
#include "gargantuan/assets/AssetTypes.hpp"
#include "gargantuan/filesystem/ProjectIdentity.hpp"
#include "gargantuan/filesystem/Paths.hpp"
#include "WorldWriter.hpp"
#include "serialization/JsonCodec.hpp"
#include <algorithm>
#include <set>
#include <tuple>

namespace gargantuan {
	namespace {
		using Json = JsonCodec::Json;
		constexpr std::size_t MaximumPlanBytes = 1024 * 1024, MaximumOperations = 64;
		PersistenceDocumentValue DocumentValue(const Json &Value, unsigned Depth = 0) {
			if (Depth > PersistenceMaxDocumentDepth) throw std::invalid_argument("Migration document is too deep");
			PersistenceDocumentValue Result;
			if (Value.is_null()) Result.Data = std::monostate{};
			else if (Value.is_boolean()) Result.Data = Value.get<bool>();
			else if (Value.is_number()) Result.Data = Value.get<double>();
			else if (Value.is_string()) Result.Data = Value.get<std::string>();
			else if (Value.is_array()) {
				PersistenceDocumentValue::Array Items;
				for (const auto &Item : Value) Items.push_back(DocumentValue(Item, Depth + 1));
				Result.Data = std::move(Items);
			} else if (Value.is_object()) {
				PersistenceDocumentValue::Object Fields;
				for (const auto &[Name, Item] : Value.items()) Fields.push_back({Name, DocumentValue(Item, Depth + 1)});
				Result.Data = std::move(Fields);
			} else throw std::invalid_argument("Unsupported migration value");
			return Result;
		}
		std::string Hash(std::string_view Text) {
			return AssetContentId::Hash(std::span(reinterpret_cast<const std::uint8_t *>(Text.data()), Text.size())).ToString();
		}
		PersistenceRequest CatalogRequest() { return {.Store = "ApplicationWorldCatalog", .Key = "Slots"}; }
		PersistenceResult Execute(const std::shared_ptr<IPersistenceProvider> &Provider, PersistenceRequest Request,
			PersistenceClock::time_point Deadline, std::stop_token Stop) {
			Request.Deadline = std::min(Deadline, PersistenceClock::now() + std::chrono::seconds(2));
			if (!Provider || !IsPersistenceRequestValid(Request)) return {.Status = PersistenceStatus::Invalid};
			return Provider->Execute(Request, Stop);
		}
		WorldMigrationResult Failure(PersistenceStatus Status, const std::string &MigrationId) {
			return {GetPersistenceStatusName(Status), MigrationId};
		}
		void ClearPending(WorldSlot &Slot) {
			Slot.PendingMigrationId.clear(); Slot.PendingStorageId.clear(); Slot.PendingBaseline.clear(); Slot.PendingPlanHash.clear();
		}
		bool Matches(const PersistenceResult &Result, const PersistenceRequest &Operation) {
			if (Operation.Operation == PersistenceOperation::Delete) return Result.Status == PersistenceStatus::Missing;
			return Result.Status == PersistenceStatus::Ok && Result.Record && Result.Record->Payload == Operation.Payload;
		}
	}

	WorldMigrationPlan ReadWorldMigrationPlan(std::string_view Text) {
		const auto Parsed = JsonCodec::Parse(Text, MaximumPlanBytes, "world migration plan");
		if (!Parsed || !JsonCodec::HasOnlyFields(*Parsed, {"Version", "MigrationId", "SaveId", "ExpectedBaseline", "TargetBaseline", "Operations"}) ||
			Parsed->size() != 6 || Parsed->at("Version") != 1 || !Parsed->at("Operations").is_array() ||
			Parsed->at("Operations").empty() || Parsed->at("Operations").size() > MaximumOperations)
			throw std::invalid_argument("Invalid world migration plan");
		WorldMigrationPlan Plan{Parsed->at("MigrationId").get<std::string>(), Parsed->at("SaveId").get<std::string>(),
			Parsed->at("ExpectedBaseline").get<std::string>(), Parsed->at("TargetBaseline").get<std::string>()};
		if (!ProjectId::Parse(Plan.MigrationId) || !ProjectId::Parse(Plan.SaveId) || Plan.MigrationId == Plan.SaveId ||
			Plan.ExpectedBaseline.empty() || Plan.ExpectedBaseline.size() > 512 || Plan.TargetBaseline.empty() || Plan.TargetBaseline.size() > 512 ||
			Plan.ExpectedBaseline == Plan.TargetBaseline || !IsPersistenceUtf8(Plan.ExpectedBaseline) || !IsPersistenceUtf8(Plan.TargetBaseline))
			throw std::invalid_argument("Invalid migration identity or compatibility precondition");
		std::set<std::tuple<PersistenceStoreKind, std::string, std::string>> Addresses;
		for (const auto &Item : Parsed->at("Operations")) {
			if (!JsonCodec::HasOnlyFields(Item, {"Kind", "Operation", "Store", "Key", "ExpectedRevision", "Value"}) ||
				(Item.size() != 5 && Item.size() != 6) || !Item.at("ExpectedRevision").is_number_unsigned())
				throw std::invalid_argument("Invalid migration operation");
			PersistenceRequest Request;
			const auto Kind = Item.at("Kind").get<std::string>(), Operation = Item.at("Operation").get<std::string>();
			if (Kind != "KeyValue" && Kind != "Document") throw std::invalid_argument("Invalid migration store kind");
			if (Operation != "Put" && Operation != "Delete") throw std::invalid_argument("Invalid migration mutation");
			Request.Kind = Kind == "Document" ? PersistenceStoreKind::Document : PersistenceStoreKind::KeyValue;
			Request.Operation = Operation == "Put" ? PersistenceOperation::Put : PersistenceOperation::Delete;
			Request.Store = Item.at("Store").get<std::string>(); Request.Key = Item.at("Key").get<std::string>();
			Request.ExpectedRevision = Item.at("ExpectedRevision").get<std::uint64_t>();
			Request.RequestId = Plan.MigrationId + ":" + std::to_string(Plan.Operations.size());
			if (Request.Store == "WorldAdmission" || !Addresses.emplace(Request.Kind, Request.Store, Request.Key).second)
				throw std::invalid_argument("Reserved or repeated migration address");
			if (Request.Operation == PersistenceOperation::Put) {
				const auto &Value = Item.at("Value");
				if (Request.Kind == PersistenceStoreKind::Document) Request.Payload = DocumentValue(Value);
				else {
					if (!Value.is_array() || Value.size() > PersistenceMaxValueBytes) throw std::invalid_argument("Invalid migration bytes");
					PersistenceBytes Bytes;
					for (const auto &Byte : Value) {
						if (!Byte.is_number_unsigned() || Byte.get<std::uint64_t>() > 255) throw std::invalid_argument("Invalid migration byte");
						Bytes.push_back(static_cast<std::byte>(Byte.get<unsigned>()));
					}
					Request.Payload = std::move(Bytes);
				}
			} else if (Item.contains("Value")) throw std::invalid_argument("Delete cannot carry a value");
			if (!IsPersistenceRequestValid(Request)) throw std::invalid_argument("Migration operation exceeds persistence bounds");
			Plan.Operations.push_back(std::move(Request));
		}
		// Canonical encoding binds all operations, versions and both package contracts.
		Plan.Source = Parsed->dump();
		Plan.Digest = Hash(Plan.Source);
		return Plan;
	}

	WorldMigrationResult RunWorldMigration(const WorldMigrationConfiguration &Configuration, const WorldMigrationPlan &InputPlan,
		bool Abort, std::stop_token Stop) {
		try {
			// Re-admit even native callers' input so mutated DTOs cannot bypass the
			// operation bounds or bind a valid plan hash to different requests.
			const auto Plan = ReadWorldMigrationPlan(InputPlan.Source);
			if (!SupportsDurableLocalPersistence()) return {"Unsupported"};
			if (!ProjectId::Parse(Configuration.ProjectId) || Configuration.TargetBaseline != Plan.TargetBaseline ||
				!Configuration.TargetBaseline.starts_with("world-v2/") || !AssetContentId::Parse(std::string_view(Configuration.TargetBaseline).substr(9)) ||
				!ProjectId::Parse(Plan.MigrationId) || !ProjectId::Parse(Plan.SaveId) ||
				!AssetContentId::Parse(Plan.Digest) || Plan.Operations.empty() || Plan.Operations.size() > MaximumOperations ||
				!Configuration.Profile.is_absolute()) return {"Invalid", Plan.MigrationId};
			if (Stop.stop_requested()) return {"Cancelled", Plan.MigrationId};
			const auto Deadline = PersistenceClock::now() + std::chrono::seconds(60);
			host::WorldWriter Writer(Configuration.Profile, *ProjectId::Parse(Plan.SaveId));
			auto Catalog = MakeDurableLocalPersistenceProvider({.Path = Configuration.Profile / "world-catalog.sqlite",
				.ProfileId = Configuration.ProjectId, .CreateIfMissing = false});
			auto Current = Execute(Catalog, CatalogRequest(), Deadline, Stop);
			if (Current.Status != PersistenceStatus::Ok || !Current.Record) return Failure(Current.Status, Plan.MigrationId);
			auto Slots = DecodeWorldCatalog(*Current.Record, Configuration.TargetBaseline);
			auto Found = std::ranges::find(Slots, Plan.SaveId, &WorldSlot::SaveId);
			if (Found == Slots.end()) return {"NotFound", Plan.MigrationId};
			if (Found->Initializing || Found->Deleted) return {"RequiresRecovery", Plan.MigrationId};
			if (Found->MigrationId == Plan.MigrationId && Found->MigrationPlanHash == Plan.Digest &&
				Found->Baseline == Plan.TargetBaseline && Found->PendingMigrationId.empty())
				return Abort ? WorldMigrationResult{"AlreadyCommitted", Plan.MigrationId, *Found} : WorldMigrationResult{{}, {}, *Found};
			if (Found->Baseline != Plan.ExpectedBaseline) return {"Conflict", Plan.MigrationId};
			const auto Publish = [&]() -> PersistenceResult {
				auto Request = CatalogRequest(); Request.Operation = PersistenceOperation::Put;
				Request.ExpectedRevision = Current.Record->Revision; Request.Payload = EncodeWorldCatalog(Slots);
				return Execute(Catalog, std::move(Request), Deadline, Stop);
			};
			if (!Found->PendingMigrationId.empty()) {
				if (Found->PendingMigrationId != Plan.MigrationId || Found->PendingPlanHash != Plan.Digest ||
					Found->PendingBaseline != Plan.TargetBaseline) return {"Conflict", Found->PendingMigrationId};
				if (Abort) {
					ClearPending(*Found);
					const auto Aborted = Publish();
					if (Aborted.Status != PersistenceStatus::Ok) return Failure(Aborted.Status, Plan.MigrationId);
					return {{}, {}, *Found};
				}
			} else {
				if (Abort) return {"NotFound", Plan.MigrationId};
				for (const auto &Slot : Slots)
					if (Slot.SaveId == Plan.MigrationId || GetWorldStorageId(Slot) == Plan.MigrationId || Slot.PendingStorageId == Plan.MigrationId ||
						Slot.PreviousStorageId == Plan.MigrationId) return {"Conflict", Plan.MigrationId};
				// An explicitly aborted candidate remains on disk. Reusing its ID
				// after the original world was played again would lose those edits.
				for (const auto &Suffix : {std::string(".sqlite"), std::string(".sqlite.migration")}) {
					std::error_code Error;
					const auto State = std::filesystem::symlink_status(Paths::GetNativePath(Configuration.Profile / (Plan.MigrationId + Suffix)), Error);
					if (std::filesystem::exists(State)) return {"Conflict", Plan.MigrationId};
					if (Error && Error != std::errc::no_such_file_or_directory) return {"Unavailable", Plan.MigrationId};
				}
				Found->PendingMigrationId = Plan.MigrationId; Found->PendingStorageId = Plan.MigrationId;
				Found->PendingBaseline = Plan.TargetBaseline; Found->PendingPlanHash = Plan.Digest;
				const auto Reserved = Publish();
				if (Reserved.Status != PersistenceStatus::Ok) return Failure(Reserved.Status, Plan.MigrationId);
				Current.Record->Revision = Reserved.Revision;
			}
			const auto Destination = Configuration.Profile / (Found->PendingStorageId + ".sqlite");
			const auto Identity = Configuration.ProjectId + "/" + Found->WorldId;
			std::error_code Error;
			if (!std::filesystem::exists(Paths::GetNativePath(Destination), Error)) {
				if (Error) return {"Unavailable", Plan.MigrationId};
				const auto Copied = CopyDurableLocalPersistence({.Path = Configuration.Profile / (GetWorldStorageId(*Found) + ".sqlite"),
					.ProfileId = Identity, .Limits = Configuration.Limits, .CreateIfMissing = false}, Destination, Deadline, Stop);
				if (Copied != PersistenceStatus::Ok) return Failure(Copied, Plan.MigrationId);
			}
			auto Candidate = MakeDurableLocalPersistenceProvider({.Path = Destination, .ProfileId = Identity, .Limits = Configuration.Limits,
				.CreateIfMissing = false, .RecordWorldWrites = true});
			const auto Opened = Execute(Candidate, {.Store = "WorldAdmission", .Key = "Profile"}, Deadline, Stop);
			if (Opened.Status != PersistenceStatus::Ok && Opened.Status != PersistenceStatus::Missing) return Failure(Opened.Status, Plan.MigrationId);
			const auto Receipts = dynamic_cast<ILocalMutationReceipts *>(Candidate.get());
			if (!Receipts) return {"Unsupported", Plan.MigrationId};
			for (const auto &Operation : Plan.Operations) {
				if (!IsPersistenceRequestValid(Operation)) return {"Invalid", Plan.MigrationId};
				if (Receipts->ReadCommitReceipt(Operation.RequestId, std::min(Deadline, PersistenceClock::now() + std::chrono::seconds(2))) != PersistenceStatus::Ok) {
					const auto Applied = Execute(Candidate, Operation, Deadline, Stop);
					if (Applied.Status != PersistenceStatus::Ok && !(Applied.Status == PersistenceStatus::UnknownOutcome &&
						Receipts->ReadCommitReceipt(Operation.RequestId, std::min(Deadline, PersistenceClock::now() + std::chrono::seconds(2))) == PersistenceStatus::Ok))
						return Failure(Applied.Status, Plan.MigrationId);
				}
				PersistenceRequest Read{.Kind = Operation.Kind, .Store = Operation.Store, .Key = Operation.Key};
				if (!Matches(Execute(Candidate, std::move(Read), Deadline, Stop), Operation)) return {"InvalidOutput", Plan.MigrationId};
			}
			// Close and reopen through the checked provider before catalog publication.
			Candidate.reset();
			Candidate = MakeDurableLocalPersistenceProvider({.Path = Destination, .ProfileId = Identity, .Limits = Configuration.Limits,
				.CreateIfMissing = false, .RecordWorldWrites = true});
			const auto Validated = Execute(Candidate, {.Store = "WorldAdmission", .Key = "Profile"}, Deadline, Stop);
			if (Validated.Status != PersistenceStatus::Ok && Validated.Status != PersistenceStatus::Missing) return Failure(Validated.Status, Plan.MigrationId);
			Found->PreviousStorageId = GetWorldStorageId(*Found); Found->PreviousBaseline = Found->Baseline;
			Found->StorageId = Found->PendingStorageId; Found->Baseline = Found->PendingBaseline;
			Found->MigrationId = Plan.MigrationId; Found->MigrationPlanHash = Plan.Digest;
			ClearPending(*Found); Found->Compatible = true;
			const auto Promoted = Publish();
			if (Promoted.Status != PersistenceStatus::Ok) return Failure(Promoted.Status, Plan.MigrationId);
			return {{}, {}, *Found};
		} catch (const WorldInUse &) { return {"SaveInUse", InputPlan.MigrationId}; }
		catch (const std::length_error &) { return {"StorageFull", InputPlan.MigrationId}; }
		catch (const std::exception &) { return {"RequiresRecovery", InputPlan.MigrationId}; }
	}
}
