// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "gargantuan/editor/EditorHost.hpp"
#include "serialization/JsonCodec.hpp"
#include "terrain/EditCoordinator.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace gargantuan {
	namespace terrain { class TerrainMaterialPalette; }

	namespace editor_detail {
		struct EditorAuthoring;

		[[nodiscard]] std::shared_ptr<const terrain::TerrainMaterialPalette> GetEditorTerrainPalette(
			const std::shared_ptr<DataModel> &Document
		);
		[[nodiscard]] bool GetEditorTerrainMaterialBlending(const WorldRoot &Owner);
	}

	struct EditorHost::TerrainAuthoringState final {
		enum class Action { Brush, Undo, Redo };

		struct BrushHistory {
			ObjectId Terrain;
			terrain::Revision AtRevision{};
			bool Undone{};
			std::vector<terrain::SampleWrite> Before;
			std::vector<terrain::SampleWrite> After;
		};

		struct Work {
			std::weak_ptr<WorldRoot> Space;
			terrain::EditTicket Ticket{};
			terrain::Revision StartingRevision{};
			Action Operation{Action::Brush};
			std::optional<BrushHistory> Patch;
		};

		std::optional<Work> Pending;
		std::optional<BrushHistory> History;

		// Only the owner calls the private WorldRoot operations. None of these
		// synchronous views or callbacks are retained in a pending ticket.
		struct TerrainView {
			bool HasProject;
			bool HasSnapshot;
			bool Playing;
			bool Previewing;
			std::function<void()> Pump;
			std::function<JsonCodec::Json()> ReadProjectState;
			std::function<std::optional<std::string>(const JsonCodec::Json &, const WorldRoot &)> CheckPresentedFrame;
		};

		[[nodiscard]] static std::string Handle(
			const editor_detail::EditorAuthoring &Authoring, std::unique_ptr<TerrainAuthoringState> &TerrainAuthoring,
			const TerrainView &View
		);

	  private:
		struct TerrainTarget;
	};
}
