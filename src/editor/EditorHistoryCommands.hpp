// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "editor/EditorCommand.hpp"
#include "gargantuan/editor/EditorHost.hpp"

namespace gargantuan {
	struct EditorHost::HistoryCommands final {
		EditorHost &Host;
		const editor_detail::EditorCommand &Command;
		std::optional<TransactionId> RequestTransaction;
		std::uint64_t TeamAuthor;
		bool HasSnapshot;
		const JsonCodec::Json &Params = Command.Params;

		[[nodiscard]] std::optional<std::string> TryHandle() const;

	  private:
		[[nodiscard]] std::string TeamHistory() const;
		[[nodiscard]] std::string Begin() const;
		[[nodiscard]] std::string Commit() const;
		[[nodiscard]] std::string Execute() const;
	};
}
