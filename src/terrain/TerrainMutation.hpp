// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "terrain/EditCoordinator.hpp"
#include "gargantuan/terrain/RegionSource.hpp"

namespace gargantuan::terrain {
	struct SourceConfiguration {
		RegionSourceKind Kind{RegionSourceKind::Procedural};
		std::string Slot, Version, Seed, Configuration;
		bool AutomaticDemand{true};
	};
	struct SourceResult {
		// The public transport admits the largest supported immutable visual
		// halo. The owning live token still validates its exact dimensions.
		static constexpr std::size_t MaximumPackedBytes = 35 * 35 * 35 * 6;
		std::string Token;
		std::vector<std::uint8_t> Samples;
		bool Failed{};
	};
	struct TerrainMutation {
		EditRequest Request;
		std::optional<Revision> ExpectedRevision;
	};

	[[nodiscard]] constexpr std::string_view GetEditStatusName(EditStatus Status) noexcept {
		switch (Status) {
		case EditStatus::Committed:
			return "Committed";
		case EditStatus::Canceled:
			return "Canceled";
		case EditStatus::InvalidInput:
			return "InvalidInput";
		case EditStatus::LimitExceeded:
		case EditStatus::OutstandingEditsExceeded:
		case EditStatus::AffectedChunksExceeded:
		case EditStatus::ActiveChunksExceeded:
		case EditStatus::CohortGeometryBytesExceeded:
		case EditStatus::ResidentGeometryBytesExceeded:
		case EditStatus::RenderBytesExceeded:
		case EditStatus::RenderChunksExceeded:
		case EditStatus::FieldBytesExceeded:
		case EditStatus::FieldEntriesExceeded:
		case EditStatus::PreparedFieldBytesExceeded:
		case EditStatus::CollisionFootprintExceeded:
		case EditStatus::CollisionPreparedBytesExceeded:
		case EditStatus::CollisionChunksExceeded:
		case EditStatus::SourceOverridesExceeded:
			return "LimitExceeded";
		case EditStatus::ReopenCapacityExceeded:
			return "ReopenCapacityExceeded";
		case EditStatus::Stale:
			return "Stale";
		case EditStatus::PreparationFailed:
			return "PreparationFailed";
		case EditStatus::PublicationDenied:
			return "PublicationDenied";
		case EditStatus::Unavailable:
			return "Unavailable";
		}
		return "Unavailable";
	}

	[[nodiscard]] constexpr std::string_view GetEditStatusDiagnostic(EditStatus Status) noexcept {
		switch (Status) {
		case EditStatus::InvalidInput:
			return "Check finite brush dimensions, supported coordinate bounds and the packed sample and material format.";
		case EditStatus::LimitExceeded:
			return "The edit exceeded terrain work or memory capacity. Wait for pending edits and use a smaller brush or region.";
		case EditStatus::OutstandingEditsExceeded:
			return "The terrain outstanding edit limit is full. Wait for an earlier edit to finish.";
		case EditStatus::AffectedChunksExceeded:
			return "The edit affects too many terrain chunks in one cohort. Split the brush or sample region.";
		case EditStatus::ActiveChunksExceeded:
			return "Terrain active chunk capacity is exhausted. A smaller packet will not reduce existing residency.";
		case EditStatus::CohortGeometryBytesExceeded:
			return "The terrain edit's prepared geometry exceeds the per-cohort byte budget.";
		case EditStatus::ResidentGeometryBytesExceeded:
			return "Terrain resident surface geometry exceeds the world byte budget.";
		case EditStatus::RenderBytesExceeded:
			return "Terrain render resources exceed the render-state byte budget.";
		case EditStatus::RenderChunksExceeded:
			return "Terrain drawable chunks exceed the render binding count budget.";
		case EditStatus::FieldBytesExceeded:
			return "Terrain committed density/material storage exceeds the field byte budget.";
		case EditStatus::FieldEntriesExceeded:
			return "Terrain committed sample pages exceed the field directory entry budget.";
		case EditStatus::PreparedFieldBytesExceeded:
			return "The terrain edit's prepared sample pages exceed the preparation byte budget.";
		case EditStatus::CollisionFootprintExceeded:
			return "The terrain collision cohort contains too many chunk candidates for one preparation.";
		case EditStatus::CollisionPreparedBytesExceeded:
			return "The terrain collision cohort's candidate meshes exceed the prepared collision byte budget.";
		case EditStatus::CollisionChunksExceeded:
			return "Terrain resident collision chunks exceed the collision chunk count budget.";
		case EditStatus::ReopenCapacityExceeded:
			return "The edit would exceed the offline terrain startup profile. Clear materialized areas or consolidate disconnected terrain.";
		case EditStatus::SourceOverridesExceeded:
			return "The source override count, encoded bytes or durable root exceeds its bounded source storage budget.";
		case EditStatus::Stale:
			return "Terrain changed after this edit was prepared. Read the latest revision before retrying.";
		case EditStatus::PreparationFailed:
			return "The terrain surface or collision mesh could not be prepared. Try a smaller region or simplify the edited feature.";
		case EditStatus::PublicationDenied:
			return "Terrain render or collision resources could not be admitted. Reduce active detail or retry after terrain resources retire.";
		case EditStatus::Unavailable:
			return "The terrain runtime or its installed resources are unavailable.";
		default:
			return {};
		}
	}

	// Stable creator categories; implementation counters and private capacities remain internal.
	[[nodiscard]] constexpr std::string_view GetEditResourceName(EditStatus Status) noexcept {
		switch (Status) {
		case EditStatus::OutstandingEditsExceeded: return "OutstandingEdits";
		case EditStatus::AffectedChunksExceeded: return "EditFootprint";
		case EditStatus::ActiveChunksExceeded: return "ActiveChunks";
		case EditStatus::CohortGeometryBytesExceeded: return "PreparedGeometry";
		case EditStatus::ResidentGeometryBytesExceeded: return "ResidentGeometry";
		case EditStatus::RenderBytesExceeded: return "RenderBytes";
		case EditStatus::RenderChunksExceeded: return "RenderChunks";
		case EditStatus::FieldBytesExceeded: return "FieldBytes";
		case EditStatus::FieldEntriesExceeded: return "FieldPages";
		case EditStatus::PreparedFieldBytesExceeded: return "PreparedField";
		case EditStatus::SourceOverridesExceeded: return "SourceOverrides";
		case EditStatus::CollisionFootprintExceeded: return "CollisionFootprint";
		case EditStatus::CollisionPreparedBytesExceeded: return "PreparedCollision";
		case EditStatus::CollisionChunksExceeded: return "CollisionChunks";
		default: return {};
		}
	}
}
