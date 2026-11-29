// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/persistence/LocalPersistenceProvider.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/ApplicationSession.hpp"
#include "gargantuan/runtime/WorldCatalog.hpp"
#include "../src/runtime/WorldWriter.hpp"
#include <atomic>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
	using namespace gargantuan;
	using namespace std::chrono_literals;
	void Require(bool Condition, const char *Detail) { if (!Condition) throw std::runtime_error(Detail); }
	WorldCatalogResult Finish(WorldCatalog &Catalog) {
		const auto Deadline = PersistenceClock::now() + 5s;
		while (PersistenceClock::now() < Deadline) {
			if (auto Result = Catalog.Poll()) return std::move(*Result);
			std::this_thread::sleep_for(1ms);
		}
		throw std::runtime_error("World catalog operation did not finish");
	}
	WorldCatalogResult Run(WorldCatalog &Catalog, WorldCatalogAction Action, std::string Argument = {},
		std::string Detail = {}, ApplicationValues Values = {}, unsigned Schema = 0) {
		Catalog.Begin(Action, std::move(Argument), std::move(Detail), std::move(Values), {}, Schema);
		return Finish(Catalog);
	}
	class FaultProvider final : public IPersistenceProvider {
	public:
		std::shared_ptr<IPersistenceProvider> Inner = MakeMemoryPersistenceProvider();
		std::atomic<PersistenceStatus> Next = PersistenceStatus::Ok;
		PersistenceCapabilities Capabilities() const noexcept override { return Inner->Capabilities(); }
		PersistenceResult Execute(const PersistenceRequest &Request, std::stop_token Stop) override {
			if (!IsPersistenceMutation(Request.Operation)) return Inner->Execute(Request, Stop);
			const auto Fault = Next.exchange(PersistenceStatus::Ok);
			if (Fault != PersistenceStatus::Ok && Fault != PersistenceStatus::UnknownOutcome) return {.Status = Fault};
			auto Result = Inner->Execute(Request, Stop);
			return Fault == PersistenceStatus::UnknownOutcome && Result.Status == PersistenceStatus::Ok ?
				PersistenceResult{.Status = Fault} : Result;
		}
	};
	void Check() {
		auto Graph = std::make_shared<DataModel>();
		auto Provider = std::make_shared<FaultProvider>();
		auto World = MakeMemoryPersistenceProvider();
		const auto Open = [World](const WorldSlot &, bool) { return World; };
		bool Owned = false;
		const auto Guard = [&Owned](const WorldSlot &) -> std::shared_ptr<void> {
			if (Owned) throw WorldInUse{};
			return std::make_shared<int>(0);
		};
		const std::string Legacy = std::string(64, 'a') + "/" + std::string(64, 'b') + "/" + std::string(64, 'c') + "/" + std::string(64, 'd');
		WorldCatalog LegacyCatalog(Provider, Graph, Legacy, Open, {}, Guard);
		const auto LegacyId = Run(LegacyCatalog, WorldCatalogAction::Create, "Legacy").Items.at(0).SaveId;
		WorldCatalog LegacyUpdate(Provider, Graph, "OldBaseline", Open, {Legacy}, Guard);
		Require(Run(LegacyUpdate, WorldCatalogAction::AdoptCompatibility, LegacyId, Legacy).Code.empty(), "259-byte legacy predecessor could not be adopted");
		Require(Run(LegacyUpdate, WorldCatalogAction::Delete, LegacyId).Code.empty(), "legacy test cleanup failed");
		WorldCatalog Catalog(Provider, Graph, "OldBaseline", Open, {}, Guard);
		auto Created = Run(Catalog, WorldCatalogAction::Create, "Original", "17");
		Require(Created.Code.empty() && Created.Items.size() == 1, "create failed");
		const auto Id = Created.Items.at(0).SaveId, WorldId = Created.Items.at(0).WorldId;
		Require(Run(Catalog, WorldCatalogAction::Rename, Id, "Renamed").Items.at(0).Name == "Renamed", "rename failed");
		auto Metadata = Run(Catalog, WorldCatalogAction::UpdateMetadata, Id, {}, {{"Difficulty", std::string("Hard")}, {"Hours", 1.5}, {"Favorite", true}});
		Require(Metadata.Code.empty() && Metadata.Items.at(0).Metadata.size() == 3, "metadata failed");
		Require(Run(Catalog, WorldCatalogAction::MarkPlayed, Id).Items.at(0).LastPlayed > 0, "last played failed");
		Owned = true;
		Require(Run(Catalog, WorldCatalogAction::Delete, Id).Code == "SaveInUse", "owned world deleted");
		Owned = false;
		Provider->Next = PersistenceStatus::StorageFull;
		Require(Run(Catalog, WorldCatalogAction::Delete, Id).Code == "StorageFull", "full storage not reported");
		Require(!Run(Catalog, WorldCatalogAction::Resolve, Id).Items.at(0).Deleted, "failed delete changed world");
		Provider->Next = PersistenceStatus::UnknownOutcome;
		auto Uncertain = Run(Catalog, WorldCatalogAction::Delete, Id);
		Require(Uncertain.Code == "UnknownOutcome" && Uncertain.RecoveryId == Id, "uncertain delete recovery identity lost");
		Require(Run(Catalog, WorldCatalogAction::List).Items.empty(), "deleted world listed");
		Require(Run(Catalog, WorldCatalogAction::ListDeleted).Items.size() == 2, "deleted world recovery listing lost identity");
		Require(Run(Catalog, WorldCatalogAction::Resolve, Id).Items.at(0).Deleted, "uncertain delete read-back failed");
		bool StaleSelectionRejected = false;
		try {
			host::WorldSelectionReader Selection(Catalog.GetReader(), Created.Items.at(0));
			const auto Deadline = PersistenceClock::now() + 5s;
			while (!Selection.Poll() && PersistenceClock::now() < Deadline) std::this_thread::sleep_for(1ms);
		} catch (SessionAdmissionFailure) { StaleSelectionRejected = true; }
		Require(StaleSelectionRejected, "selection captured before deletion reopened a tombstoned world");
		Require(Run(Catalog, WorldCatalogAction::Rename, Id, "Unsafe").Code == "Deleted", "deleted world renamed");
		Require(Run(Catalog, WorldCatalogAction::Restore, Id).Items.at(0).WorldId == WorldId, "restore changed identity");
		Require(Run(Catalog, WorldCatalogAction::Delete, "10000000000000000000000000000000").Code == "NotFound", "unrelated identity admitted");

		WorldCatalog Updated(Provider, Graph, "NewBaseline", Open, {"OldBaseline"}, Guard);
		Require(Run(Updated, WorldCatalogAction::Resolve, Id).Items.at(0).Compatible, "declared compatible predecessor rejected");
		Require(Run(Updated, WorldCatalogAction::AdoptCompatibility, Id, "WrongBaseline").Code == "Conflict", "wrong expected baseline adopted");
		Owned = true;
		Require(Run(Updated, WorldCatalogAction::AdoptCompatibility, Id, "OldBaseline").Code == "SaveInUse", "owned world adopted");
		Owned = false;
		Provider->Next = PersistenceStatus::UnknownOutcome;
		Require(Run(Updated, WorldCatalogAction::AdoptCompatibility, Id, "OldBaseline").Code == "UnknownOutcome", "uncertain adoption hidden");
		auto Adopted = Run(Updated, WorldCatalogAction::AdoptCompatibility, Id, "OldBaseline");
		Require(Adopted.Code.empty() && Adopted.Items.at(0).Baseline == "NewBaseline" && Adopted.Items.at(0).PreviousBaseline == "OldBaseline", "adoption recovery is not idempotent");
		WorldCatalog Downgrade(Provider, Graph, "OldBaseline", Open, {}, Guard);
		Require(!Run(Downgrade, WorldCatalogAction::Resolve, Id).Items.at(0).Compatible, "undeclared downgrade accepted");
		Require(Run(Downgrade, WorldCatalogAction::AdoptCompatibility, Id, "NewBaseline").Code == "Incompatible", "unsupported migration silently adopted");

		auto Empty = Run(Catalog, WorldCatalogAction::ReadPreferences);
		Require(Empty.Preferences && Empty.Preferences->Revision == "0" && Empty.Preferences->SchemaVersion == 0, "missing preference defaults wrong");
		auto Saved = Run(Catalog, WorldCatalogAction::WritePreferences, "0", {}, {{"Volume", 0.5}, {"Caption", true}}, 1);
		Require(Saved.Code.empty() && Saved.Preferences->Revision != "0", "preferences not saved");
		Require(Run(Catalog, WorldCatalogAction::WritePreferences, "0", {}, {}, 1).Code == "Conflict", "stale preferences overwrote values");
		const auto Revision = Saved.Preferences->Revision;
		Provider->Next = PersistenceStatus::UnknownOutcome;
		Require(Run(Catalog, WorldCatalogAction::WritePreferences, Revision, {}, {{"Volume", 0.75}}, 2).Code == "UnknownOutcome", "preference uncertainty hidden");
		WorldCatalog Restarted(Provider, Graph, "NewBaseline", Open, {}, Guard);
		auto Recovered = Run(Restarted, WorldCatalogAction::ReadPreferences);
		Require(Recovered.Preferences->SchemaVersion == 2 && std::get<double>(Recovered.Preferences->Values.at("Volume")) == 0.75, "preferences failed read-back recovery");
		Require(Run(Restarted, WorldCatalogAction::WritePreferences, Recovered.Preferences->Revision, {}, {}, 1).Code == "Incompatible", "preference schema downgrade accepted");
		ApplicationValues TooMany;
		for (unsigned Index = 0; Index < 65; ++Index) TooMany.emplace(std::to_string(Index), true);
		bool Rejected = false;
		try { (void)Run(Restarted, WorldCatalogAction::WritePreferences, Recovered.Preferences->Revision, {}, TooMany, 2); }
		catch (const std::invalid_argument &) { Rejected = true; }
		Require(Rejected, "oversized preferences admitted");
		Rejected = false;
		try { (void)Run(Restarted, WorldCatalogAction::UpdateMetadata, Id, {}, TooMany); }
		catch (const std::invalid_argument &) { Rejected = true; }
		Require(Rejected, "oversized metadata admitted");
		WorldCatalog OtherProfile(MakeMemoryPersistenceProvider(), Graph, "NewBaseline", Open, {}, Guard);
		Require(Run(OtherProfile, WorldCatalogAction::ReadPreferences).Preferences->Values.empty(), "preferences leaked to another profile");
		Require(Run(Updated, WorldCatalogAction::Delete, Id).Code.empty(), "adopted slot could not be deleted");
		Require(Run(Updated, WorldCatalogAction::AdoptCompatibility, Id, "OldBaseline").Code == "Deleted", "deleted slot adopted");
		Provider->Next = PersistenceStatus::UnknownOutcome;
		const auto Interrupted = Run(Updated, WorldCatalogAction::Create, "Interrupted");
		Require(Interrupted.Code == "UnknownOutcome" && !Interrupted.RecoveryId.empty(), "initialization interruption not retained");
		Require(Run(Updated, WorldCatalogAction::AdoptCompatibility, Interrupted.RecoveryId, "NewBaseline").Code == "RequiresRecovery", "initializing slot adopted");
		Require(Run(Updated, WorldCatalogAction::Resolve, Interrupted.RecoveryId).Code.empty(), "interrupted create could not recover");

		PersistenceRequest Corrupt{.Operation = PersistenceOperation::Put, .Store = "ApplicationPreferences", .Key = "Settings"};
		Corrupt.Payload = PersistenceBytes{std::byte{'!'}};
		Corrupt.Deadline = PersistenceClock::now() + 1s;
		Require(Provider->Inner->Execute(Corrupt, {}).Status == PersistenceStatus::Ok, "failed to construct corrupt recovery fixture");
		Require(Run(Restarted, WorldCatalogAction::ReadPreferences).Code == "RequiresRecovery", "corrupt preferences silently reset");
		Require(Run(Restarted, WorldCatalogAction::WritePreferences, "0", {}, {}, 3).Code == "RequiresRecovery", "corrupt preferences overwritten");
		Corrupt.Operation = PersistenceOperation::Get;
		Corrupt.Payload = PersistenceBytes{};
		const auto Retained = Provider->Inner->Execute(Corrupt, {});
		Require(Retained.Status == PersistenceStatus::Ok && Retained.Record &&
			std::get<PersistenceBytes>(Retained.Record->Payload) == PersistenceBytes{std::byte{'!'}}, "recovery lost original corrupt bytes");
	}
}
int main() {
	try {
		gargantuan::BootstrapNativeRuntimeSchema();
		Check();
		std::cout << "[Application:WorldCatalogTests] passed\n";
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Application:WorldCatalogTests] " << Error.what() << '\n';
		return 1;
	}
}
