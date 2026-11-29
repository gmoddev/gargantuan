// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/runtime/WorldCatalog.hpp"
#include "gargantuan/persistence/LocalPersistenceProvider.hpp"
#include <string_view>

namespace gargantuan {
	struct WorldMigrationPlan final {
		std::string MigrationId, SaveId, ExpectedBaseline, TargetBaseline, Digest;
		std::vector<PersistenceRequest> Operations;
		std::string Source;
	};
	struct WorldMigrationConfiguration final {
		std::filesystem::path Profile;
		std::string ProjectId, TargetBaseline;
		LocalPersistenceLimits Limits;
	};
	struct WorldMigrationResult final {
		std::string Code, RecoveryId;
		std::optional<WorldSlot> Slot;
	};
	// Trusted host only. No reflected service, script hook or filesystem grant.
	// The host admits the target package before supplying its identity/baseline.
	[[nodiscard]] WorldMigrationPlan ReadWorldMigrationPlan(std::string_view Text);
	[[nodiscard]] WorldMigrationResult RunWorldMigration(const WorldMigrationConfiguration &Configuration,
		const WorldMigrationPlan &Plan, bool Abort = false, std::stop_token Stop = {});
}
