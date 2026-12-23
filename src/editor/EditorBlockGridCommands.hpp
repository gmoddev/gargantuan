// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "editor/BlockGridClipboard.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace gargantuan::editor_detail {
	struct EditorAuthoring;

	struct GridClipboardState final {
		struct Preview {
			ObjectId Target;
			blockgrid::Cell Min;
			unsigned Turns;
			std::string Revision;
			std::uint64_t Configuration;
		};

		ObjectId Scope;
		std::uint64_t Serial{};
		std::optional<GridClipboard> Captured;
		std::optional<Preview> Shown;

		// Keep the host's serial so a later copy cannot resurrect an old handle.
		void Retire() noexcept {
			Scope = {};
			Captured.reset();
			Shown.reset();
		}
	};

	[[nodiscard]] std::string HandleBlockGridCommand(
		const EditorAuthoring &Authoring, std::unique_ptr<GridClipboardState> &Clipboard
	);
}
