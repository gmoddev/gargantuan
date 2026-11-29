// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/persistence/PersistenceRuntime.hpp"
#include <filesystem>
#include <functional>
#include <map>

struct lua_State;
namespace gargantuan {
	using ApplicationValue = std::variant<bool, double, std::string>;
	using ApplicationValues = std::map<std::string, ApplicationValue>;
	struct ApplicationPreferences {
		unsigned SchemaVersion = 0;
		std::string Revision = "0";
		ApplicationValues Values;
	};
	struct WorldSlot {
		std::string SaveId, WorldId, Name, Seed;
		std::string Baseline;
		bool Compatible = true;
		bool Initializing = false;
		bool Deleted = false;
		std::uint64_t LastPlayed = 0;
		ApplicationValues Metadata;
		std::string Preview;
		std::string PreviousBaseline;
		// Native storage indirection. An empty StorageId retains the original SaveId leaf.
		std::string StorageId, PreviousStorageId, MigrationId, MigrationPlanHash;
		std::string PendingMigrationId, PendingStorageId, PendingBaseline, PendingPlanHash;
	};
	[[nodiscard]] const std::string &GetWorldStorageId(const WorldSlot &Slot);
	// Trusted host serialization shared by the catalog broker and migration tool.
	[[nodiscard]] std::vector<WorldSlot> DecodeWorldCatalog(const PersistenceRecord &Record,
		const std::string &Baseline, const std::vector<std::string> &CompatibleBaselines = {});
	[[nodiscard]] PersistenceBytes EncodeWorldCatalog(const std::vector<WorldSlot> &Slots);
	enum class WorldCatalogAction { List, ListDeleted, Create, Resolve, Rename, Delete, Restore, UpdateMetadata, MarkPlayed,
		ReadPreferences, WritePreferences, AdoptCompatibility };
	void PushWorldSlot(lua_State *L, const WorldSlot &Slot);
	struct WorldCatalogResult {
		std::string Code, RecoveryId, NextCursor;
		std::vector<WorldSlot> Items;
		std::optional<ApplicationPreferences> Preferences;
	};
	// One bounded catalog root is committed using the local provider's revision CAS.
	// Each selected session uses its own provider database and writer ownership.
	class WorldCatalog final {
	  public:
		using SlotProvider = std::function<std::shared_ptr<IPersistenceProvider>(const WorldSlot &, bool Create)>;
		using SlotGuard = std::function<std::shared_ptr<void>(const WorldSlot &)>;
		WorldCatalog(std::shared_ptr<IPersistenceProvider> Provider, std::shared_ptr<DataModel> Application,
			std::string Baseline, SlotProvider Open, std::vector<std::string> CompatibleBaselines = {}, SlotGuard Guard = {});
		[[nodiscard]] bool CanCancel() const { return !Writing; }
		// Independent read cursor for validation while the host holds a slot writer.
		[[nodiscard]] std::unique_ptr<WorldCatalog> GetReader() const;
		void Begin(WorldCatalogAction Action, std::string Argument, std::string Seed = {}, ApplicationValues Values = {},
			std::string Preview = {}, unsigned SchemaVersion = 0);
		[[nodiscard]] std::string GetRecoveryId() const { return Writing ? NewSlot.SaveId : std::string{}; }
		void Cancel();
		std::optional<WorldCatalogResult> Poll();
	  private:
		std::shared_ptr<IPersistenceProvider> Provider;
		PersistenceRuntime Storage;
		std::weak_ptr<DataModel> Application;
		std::string Baseline;
		std::vector<std::string> CompatibleBaselines;
		SlotProvider Open;
		SlotGuard Guard;
		std::shared_ptr<void> Writer;
		std::unique_ptr<PersistenceRuntime> SlotStorage;
		enum class Phase { Reading, Reserving, Opening, ReadingReservation, Publishing };
		Phase CurrentPhase = Phase::Reading;
		std::shared_ptr<PersistenceHandle> Handle;
		WorldCatalogAction Action{};
		WorldSlot NewSlot;
		std::string Argument;
		ApplicationValues Values;
		ApplicationPreferences Preferences;
		std::string Detail, Preview;
		bool Writing = false, Cancelled = false;
	};
}
