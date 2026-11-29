// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/runtime/WorldMigration.hpp"
#include "gargantuan/filesystem/ProjectIdentity.hpp"
#include "../src/runtime/WorldWriter.hpp"
#include <nlohmann/json.hpp>
#include <fstream>
#include <iostream>

namespace {
	using namespace gargantuan;
	using Json = nlohmann::ordered_json;
	void Require(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); }
	PersistenceResult Run(const std::shared_ptr<IPersistenceProvider> &Provider, PersistenceRequest Request) {
		Request.Deadline = PersistenceClock::now() + std::chrono::seconds(2);
		return Provider->Execute(Request, {});
	}
	struct Fixture final {
		std::filesystem::path Profile = std::filesystem::temp_directory_path() / ("GargantuanMigration-" + ProjectId::New().ToString());
		WorldMigrationConfiguration Configuration;
		WorldSlot Slot;
		std::shared_ptr<IPersistenceProvider> Catalog, World;
		std::uint64_t ByteRevision = 0, DocumentRevision = 0, DeleteRevision = 0;
		Fixture() {
			std::filesystem::create_directory(Profile);
			Configuration = {Profile, ProjectId::New().ToString(), "world-v2/" + std::string(64, 'a'), {.MaximumPayloadBytes = 4096}};
			Slot = {ProjectId::New().ToString(), ProjectId::New().ToString(), "Original", "42", "world-v2/" + std::string(64, 'b')};
			Catalog = MakeDurableLocalPersistenceProvider({.Path = Profile / "world-catalog.sqlite", .ProfileId = Configuration.ProjectId});
			World = Provider(Slot.SaveId);
			auto Wrote = Run(Catalog, {.Operation = PersistenceOperation::Put, .Store = "ApplicationWorldCatalog", .Key = "Slots",
				.Payload = EncodeWorldCatalog({Slot}), .ExpectedRevision = 0});
			Require(Wrote.Status == PersistenceStatus::Ok, "fixture catalog write failed");
			ByteRevision = PutBytes("changed", {std::byte{1}});
			DocumentRevision = Run(World, {.Kind = PersistenceStoreKind::Document, .Operation = PersistenceOperation::Put,
				.Store = "game", .Key = "document", .Payload = PersistenceDocumentValue{PersistenceDocumentValue::Object{{"Count", PersistenceDocumentValue{1.0}}}},
				.ExpectedRevision = 0}).Revision;
			DeleteRevision = PutBytes("deleted", {std::byte{4}});
			(void)PutBytes("retained", {std::byte{8}, std::byte{9}});
		}
		~Fixture() {
			World.reset(); Catalog.reset();
			std::error_code Error;
			if (Profile.is_absolute() && Profile.filename().string().starts_with("GargantuanMigration-")) std::filesystem::remove_all(Profile, Error);
		}
		std::shared_ptr<IPersistenceProvider> Provider(const std::string &Storage) {
			return MakeDurableLocalPersistenceProvider({.Path = Profile / (Storage + ".sqlite"),
				.ProfileId = Configuration.ProjectId + "/" + Slot.WorldId, .Limits = Configuration.Limits, .RecordWorldWrites = true});
		}
		std::uint64_t PutBytes(const std::string &Key, PersistenceBytes Bytes) {
			const auto Result = Run(World, {.Operation = PersistenceOperation::Put, .Store = "game", .Key = Key, .Payload = std::move(Bytes), .ExpectedRevision = 0});
			Require(Result.Status == PersistenceStatus::Ok, "fixture world write failed"); return Result.Revision;
		}
		WorldSlot ReadSlot() {
			const auto Root = Run(Catalog, {.Store = "ApplicationWorldCatalog", .Key = "Slots"});
			Require(Root.Record.has_value(), "catalog record disappeared");
			return DecodeWorldCatalog(*Root.Record, Configuration.TargetBaseline).at(0);
		}
		void Reserve(const WorldMigrationPlan &Plan) {
			const auto Root = Run(Catalog, {.Store = "ApplicationWorldCatalog", .Key = "Slots"});
			auto Pending = Slot;
			Pending.PendingMigrationId = Pending.PendingStorageId = Plan.MigrationId;
			Pending.PendingBaseline = Plan.TargetBaseline; Pending.PendingPlanHash = Plan.Digest;
			Require(Run(Catalog, {.Operation = PersistenceOperation::Put, .Store = "ApplicationWorldCatalog", .Key = "Slots",
				.Payload = EncodeWorldCatalog({Pending}), .ExpectedRevision = Root.Record->Revision}).Status == PersistenceStatus::Ok,
				"interrupted migration fixture reservation failed");
		}
		Json PlanJson() {
			return Json{{"Version", 1}, {"MigrationId", ProjectId::New().ToString()}, {"SaveId", Slot.SaveId},
				{"ExpectedBaseline", Slot.Baseline}, {"TargetBaseline", Configuration.TargetBaseline}, {"Operations", Json::array({
					Json{{"Kind", "KeyValue"}, {"Operation", "Put"}, {"Store", "game"}, {"Key", "changed"}, {"ExpectedRevision", ByteRevision}, {"Value", Json::array({2, 3})}},
					Json{{"Kind", "Document"}, {"Operation", "Put"}, {"Store", "game"}, {"Key", "document"}, {"ExpectedRevision", DocumentRevision}, {"Value", Json{{"Count", 2}, {"Schema", 2}}}},
					Json{{"Kind", "KeyValue"}, {"Operation", "Delete"}, {"Store", "game"}, {"Key", "deleted"}, {"ExpectedRevision", DeleteRevision}}
				})}};
		}
	};
	void CheckSuccess() {
		Fixture F;
		const auto Plan = ReadWorldMigrationPlan(F.PlanJson().dump());
		const auto Result = RunWorldMigration(F.Configuration, Plan);
		Require(Result.Code.empty() && Result.Slot, "real migration failed");
		const auto Current = F.ReadSlot();
		Require(Current.SaveId == F.Slot.SaveId && Current.WorldId == F.Slot.WorldId && Current.Baseline == F.Configuration.TargetBaseline,
			"migration changed stable identities or failed to advance format");
		Require(Current.PreviousStorageId == F.Slot.SaveId && Current.PreviousBaseline == F.Slot.Baseline && Current.PendingMigrationId.empty(),
			"original recovery pointer was not retained");
		auto Migrated = F.Provider(Current.StorageId);
		Require(std::get<PersistenceBytes>(Run(Migrated, {.Store = "game", .Key = "changed"}).Record->Payload) == PersistenceBytes({std::byte{2}, std::byte{3}}),
			"migrated bytes were not installed");
		Require(Run(Migrated, {.Store = "game", .Key = "deleted"}).Status == PersistenceStatus::Missing, "migrated deletion was not installed");
		const auto Document = Run(Migrated, {.Kind = PersistenceStoreKind::Document, .Store = "game", .Key = "document"});
		Require(Document.Record->Payload == Plan.Operations[1].Payload, "typed document migration was not installed");
		Require(std::get<PersistenceBytes>(Run(Migrated, {.Store = "game", .Key = "retained"}).Record->Payload) == PersistenceBytes({std::byte{8}, std::byte{9}}),
			"migration lost an unrelated record");
		Require(std::get<PersistenceBytes>(Run(F.World, {.Store = "game", .Key = "changed"}).Record->Payload) == PersistenceBytes({std::byte{1}}) &&
			Run(F.World, {.Store = "game", .Key = "deleted"}).Status == PersistenceStatus::Ok, "original world was modified");
		Require(RunWorldMigration(F.Configuration, Plan).Code.empty(), "committed migration retry failed");
		Require(RunWorldMigration(F.Configuration, Plan, true).Code == "AlreadyCommitted", "abort silently claimed to undo a committed migration");
		auto Other = F.PlanJson(); Other["MigrationId"] = Plan.MigrationId; Other["Operations"][0]["Value"] = Json::array({7});
		Require(RunWorldMigration(F.Configuration, ReadWorldMigrationPlan(Other.dump())).Code == "Conflict", "same migration identity accepted another plan");
		Migrated.reset(); F.Catalog.reset();
		F.Catalog = MakeDurableLocalPersistenceProvider({.Path = F.Profile / "world-catalog.sqlite", .ProfileId = F.Configuration.ProjectId, .CreateIfMissing = false});
		Require(F.ReadSlot().StorageId == Plan.MigrationId, "reopened catalog lost migration pointer");
		Migrated = F.Provider(F.ReadSlot().StorageId);
		Require(Run(Migrated, {.Store = "game", .Key = "deleted"}).Status == PersistenceStatus::Missing, "reopened migration lost deletion");
	}
	void CheckFailureAndAbort() {
		Fixture F;
		auto Encoded = F.PlanJson(); Encoded["Operations"][1]["ExpectedRevision"] = 999;
		const auto Plan = ReadWorldMigrationPlan(Encoded.dump());
		Require(RunWorldMigration(F.Configuration, Plan).Code == "Conflict", "invalid record precondition was accepted");
		const auto Pending = F.ReadSlot();
		Require(Pending.PendingMigrationId == Plan.MigrationId && Pending.Baseline == F.Slot.Baseline && GetWorldStorageId(Pending) == F.Slot.SaveId,
			"failed migration changed the selected world");
		Require(RunWorldMigration(F.Configuration, Plan).Code == "Conflict", "failed migration retry lost its precondition");
		Require(RunWorldMigration(F.Configuration, Plan, true).Code.empty() && F.ReadSlot().PendingMigrationId.empty(), "explicit migration abort failed");
		Require(std::filesystem::is_regular_file(F.Profile / (Plan.MigrationId + ".sqlite")), "abort removed recoverable candidate");
		Require(RunWorldMigration(F.Configuration, Plan).Code == "Conflict", "abandoned storage identity was reused");
		Require(std::get<PersistenceBytes>(Run(F.World, {.Store = "game", .Key = "changed"}).Record->Payload) == PersistenceBytes({std::byte{1}}),
			"partial candidate changes escaped to original");
	}
	void CheckBoundsOwnershipAndFull() {
		Fixture F;
		const auto Text = F.PlanJson(); const auto Plan = ReadWorldMigrationPlan(Text.dump());
		{
			host::WorldWriter Writer(F.Profile, *ProjectId::Parse(F.Slot.SaveId));
			Require(RunWorldMigration(F.Configuration, Plan).Code == "SaveInUse", "migration bypassed active writer");
		}
		std::stop_source Cancel; Cancel.request_stop();
		Require(RunWorldMigration(F.Configuration, Plan, false, Cancel.get_token()).Code == "Cancelled", "cancelled migration wrote a reservation");
		auto Wrong = F.Configuration; Wrong.TargetBaseline = "world-v2/" + std::string(64, 'c');
		Require(RunWorldMigration(Wrong, Plan).Code == "Invalid" && F.ReadSlot().PendingMigrationId.empty(), "wrong target package reserved a migration");
		for (int Case = 0; Case < 4; ++Case) {
			auto Invalid = Text;
			if (Case == 0) Invalid["Operations"].push_back(Invalid["Operations"][0]);
			if (Case == 1) Invalid["Operations"][0]["Store"] = "WorldAdmission";
			if (Case == 2) Invalid["Operations"][0]["Value"] = Json::array({256});
			if (Case == 3) Invalid["Operations"][0]["Unexpected"] = true;
			bool Rejected = false; try { (void)ReadWorldMigrationPlan(Invalid.dump()); } catch (const std::exception &) { Rejected = true; }
			Require(Rejected, "malformed migration plan was accepted");
		}
		auto Full = Text; Full["Operations"][0]["Value"] = Json::array();
		for (unsigned Index = 0; Index < 4096; ++Index) Full["Operations"][0]["Value"].push_back(5);
		const auto FullPlan = ReadWorldMigrationPlan(Full.dump());
		// Logical record/payload quotas use the provider's Busy contract;
		// StorageFull is reserved for an actual SQLITE_FULL filesystem result.
		const auto FullResult = RunWorldMigration(F.Configuration, FullPlan);
		if (FullResult.Code != "Busy") throw std::runtime_error("candidate quota exhaustion returned " + FullResult.Code);
		Require(F.ReadSlot().Baseline == F.Slot.Baseline && F.ReadSlot().PendingMigrationId == FullPlan.MigrationId,
			"candidate quota failure changed original selection");
		Require(RunWorldMigration(F.Configuration, FullPlan, true).Code.empty(), "storage failure could not be explicitly aborted");
	}
	void CheckInterruptedCopyAndResume() {
		{
			Fixture F;
			const auto Plan = ReadWorldMigrationPlan(F.PlanJson().dump());
			F.Reserve(Plan);
			const auto Stage = F.Profile / (Plan.MigrationId + ".sqlite.migration");
			std::ofstream(Stage, std::ios::binary) << "interrupted";
			Require(RunWorldMigration(F.Configuration, Plan).Code == "UnknownOutcome", "interrupted backup stage was overwritten");
			Require(GetWorldStorageId(F.ReadSlot()) == F.Slot.SaveId && std::filesystem::file_size(Stage) == 11,
				"interrupted copy changed the original or its retained stage");
			Require(RunWorldMigration(F.Configuration, Plan, true).Code.empty() && std::filesystem::exists(Stage),
				"interrupted copy could not be aborted without removing its stage");
		}
		{
			Fixture F;
			auto Encoded = F.PlanJson(); Encoded["Operations"] = Json::array();
			for (unsigned Index = 0; Index < 64; ++Index) Encoded["Operations"].push_back(Json{{"Kind", "KeyValue"}, {"Operation", "Put"},
				{"Store", "game"}, {"Key", "new-" + std::to_string(Index)}, {"ExpectedRevision", 0}, {"Value", Json::array({Index})}});
			const auto Plan = ReadWorldMigrationPlan(Encoded.dump()); F.Reserve(Plan);
			{
				host::WorldWriter Writer(F.Profile, *ProjectId::Parse(F.Slot.SaveId));
				Require(CopyDurableLocalPersistence({.Path = F.Profile / (F.Slot.SaveId + ".sqlite"),
					.ProfileId = F.Configuration.ProjectId + "/" + F.Slot.WorldId, .Limits = F.Configuration.Limits, .CreateIfMissing = false},
					F.Profile / (Plan.MigrationId + ".sqlite"), PersistenceClock::now() + std::chrono::seconds(2)) == PersistenceStatus::Ok,
					"real interrupted-operation fixture backup failed");
				auto Candidate = F.Provider(Plan.MigrationId);
				for (unsigned Index = 0; Index < 32; ++Index) Require(Run(Candidate, Plan.Operations[Index]).Status == PersistenceStatus::Ok,
					"partial candidate transaction failed");
			}
			Require(RunWorldMigration(F.Configuration, Plan).Code.empty(), "receipt-backed partial migration did not resume");
			auto Candidate = F.Provider(F.ReadSlot().StorageId);
			for (unsigned Index = 0; Index < 64; ++Index) Require(Run(Candidate, {.Store = "game", .Key = "new-" + std::to_string(Index)}).Status == PersistenceStatus::Ok,
				"resumed candidate lost an admitted operation");
			Require(Run(F.World, {.Store = "game", .Key = "new-0"}).Status == PersistenceStatus::Missing, "partial migration mutated original");
		}
	}
}

int main() {
	if (!gargantuan::SupportsDurableLocalPersistence()) { std::cout << "[WorldSave:MigrationTests] SQLite unavailable; skipped\n"; return 0; }
	try { CheckSuccess(); CheckFailureAndAbort(); CheckBoundsOwnershipAndFull(); CheckInterruptedCopyAndResume(); std::cout << "[WorldSave:MigrationTests] PASS\n"; return 0; }
	catch (const std::exception &Error) { std::cerr << "[WorldSave:MigrationTests] " << Error.what() << '\n'; return 1; }
}
