// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "editor/EditorCommand.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"

#include <cstdint>
#include <memory>
#include <optional>

namespace gargantuan::editor_detail {
	// Only constructed after the project gate. Each handler validates its own
	// capability and input before requesting mutation authority.
	struct EditorAuthoring final {
		const EditorCommand &Command;
		const std::shared_ptr<DataModel> &World;
		MutationGateway &Gateway;
		std::optional<TransactionId> Transaction;
		std::uint64_t TransactionOwner;
		std::uint64_t TeamAuthor;

		[[nodiscard]] MutationAuthorityContext Authority() const;
	};

	[[nodiscard]] const char *MutationStatusName(MutationStatus Status);
}
