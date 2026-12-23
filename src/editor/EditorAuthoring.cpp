// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorAuthoring.hpp"

#include "gargantuan/classes/DataModel.hpp"

namespace gargantuan::editor_detail {
	MutationAuthorityContext EditorAuthoring::Authority() const {
		return MutationAuthorityContext::Studio(
			Command.Security, World->GetObjectId(), Transaction, TransactionOwner, TeamAuthor
		);
	}

	const char *MutationStatusName(MutationStatus Status) {
		switch (Status) {
			case MutationStatus::Success: return "Success";
			case MutationStatus::WrongExecutionDomain: return "WrongExecutionDomain";
			case MutationStatus::StaleObject: return "StaleObject";
			case MutationStatus::InvalidClass: return "InvalidClass";
			case MutationStatus::InvalidProperty: return "InvalidProperty";
			case MutationStatus::InvalidParent: return "InvalidParent";
			case MutationStatus::ProtectedObject: return "ProtectedObject";
			case MutationStatus::ResourceLimit: return "ResourceLimit";
			case MutationStatus::RevisionExhausted: return "RevisionExhausted";
			case MutationStatus::ReadOnly: return "ReadOnly";
			case MutationStatus::Unauthorized: return "Unauthorized";
			case MutationStatus::ValidationFailed: return "ValidationFailed";
			case MutationStatus::Conflict: return "SourceConflict";
			case MutationStatus::Rejected: return "Rejected";
			case MutationStatus::InternalError: return "InternalError";
			case MutationStatus::TransactionNotFound: return "TransactionNotFound";
			case MutationStatus::TransactionLimit: return "TransactionLimit";
		}
		return "InternalError";
	}
}
