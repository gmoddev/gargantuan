// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorHistoryCommands.hpp"

#include "editor/EditorProjectCommands.hpp"
#include "gargantuan/classes/DataModel.hpp"

#include <utility>

namespace gargantuan {
	using editor_detail::EncodeProjectState;
	using editor_detail::Json;
	using JsonCodec::HasOnlyFields;

	std::optional<std::string> EditorHost::HistoryCommands::TryHandle() const {
		if (TeamAuthor != 0 && Command.Method == "GetTeamHistory") return TeamHistory();
		if (Command.Method == "Undo" || Command.Method == "Redo") return Execute();
		if (Command.Method != "BeginTransaction" && Command.Method != "CommitTransaction") return std::nullopt;
		if (!Command.Security.HasCapability(ScriptCapability::MutateDataModel))
			return Command.Fail("Unauthorized", "Transactions require MutateDataModel");
		if (!Host.World || !Host.CurrentProject)
			return Command.Fail("NoProjectLoaded", "No project is loaded");
		return Command.Method == "BeginTransaction" ? Begin() : Commit();
	}

	std::string EditorHost::HistoryCommands::TeamHistory() const {
		if (!Params.empty())
			return Command.Fail("MalformedRequest", "GetTeamHistory takes no parameters");
		if (!Command.Security.HasCapability(ScriptCapability::ReadDataModel))
			return Command.Fail("Unauthorized", "History access requires ReadDataModel");
		if (!Host.World)
			return Command.Fail("NoProjectLoaded", "No project is loaded");
		const auto &Transactions = Host.World->Transactions;
		Json Entries = Json::array();
		for (const auto &Action : Transactions.GetCommitted()) {
			Entries.push_back({
				{"TransactionId", std::to_string(Action->Id.Value)}, {"Author", Action->Author},
				{"Label", Action->Label}, {"StartingRevision", Action->StartingRevision},
				{"ResultingRevision", Action->ResultingRevision}, {"ChangeCount", Action->Changes.size()}
			});
		}
		const auto *Undo = Transactions.GetUndoTransaction();
		const auto *Redo = Transactions.GetRedoTransaction();
		return Command.Reply({
			{"Entries", std::move(Entries)}, {"CanUndo", Undo && Undo->Author == TeamAuthor},
			{"CanRedo", Redo && Redo->Author == TeamAuthor}
		});
	}

	std::string EditorHost::HistoryCommands::Begin() const {
		if (!HasOnlyFields(Params, {"Label"}) || !Params.contains("Label") ||
			!Params["Label"].is_string())
			return Command.Fail("MalformedRequest", "BeginTransaction requires a bounded Label");
		auto Result = Host.World->Transactions.Begin(
			*Host.World, TransactionOwner, Params["Label"].get<std::string>(), TransactionOrigin::Studio
		);
		if (!Result.Succeeded())
			return Command.Fail(Result.Status == TransactionStatus::LimitExceeded ? "TransactionLimit" : "TransactionRejected",
				Result.Message);
		return Command.Reply({
			{"TransactionId", std::to_string(Result.Id.Value)},
			{"Status", "Open"},
			{"StartingRevision", Result.StartingRevision},
		});
	}

	std::string EditorHost::HistoryCommands::Commit() const {
		if (!HasOnlyFields(Params, {"TransactionId"}) || !RequestTransaction)
			return Command.Fail("MalformedRequest", "CommitTransaction requires TransactionId");
		auto Result = Host.World->Transactions.Commit(*Host.World, *RequestTransaction, TransactionOwner);
		if (!Result.Succeeded()) {
			const char *Code = Result.Status == TransactionStatus::NotFound ? "TransactionNotFound" :
				Result.Status == TransactionStatus::WrongOwner ? "WrongTransactionOwner" :
				Result.Status == TransactionStatus::RevisionExhausted ? "RevisionExhausted" : "TransactionRejected";
			return Command.Fail(Code, std::move(Result.Message));
		}
		return Command.Reply({
			{"TransactionId", std::to_string(Result.Id.Value)},
			{"Status", Result.Status == TransactionStatus::NoChanges ? "NoChanges" : "Committed"},
			{"StartingRevision", Result.StartingRevision},
			{"ResultingRevision", Result.ResultingRevision},
			{"ChangeCount", Result.ChangeCount},
			{"ProjectState", EncodeProjectState(Host.World, Host.PersistedRevision, Host.CurrentProject)},
		});
	}

	std::string EditorHost::HistoryCommands::Execute() const {
		if (!HasOnlyFields(Params, {"ExpectedRevision"}))
			return Command.Fail("MalformedRequest", "Undo and Redo accept only ExpectedRevision");
		if (!Command.Security.HasCapability(ScriptCapability::MutateDataModel))
			return Command.Fail("Unauthorized", "History execution requires MutateDataModel");
		if (!Host.World || !Host.CurrentProject)
			return Command.Fail("NoProjectLoaded", "No project is loaded");
		if (!HasSnapshot)
			return Command.Fail("SnapshotRequired", "GetSnapshot must establish a journal cursor");
		if (Command.ConflictsWith(*Host.World))
			return Command.Fail("Conflict", "The authoritative project revision changed before history execution");
		if (TeamAuthor != 0) {
			const auto *Action = Command.Method == "Undo" ? Host.World->Transactions.GetUndoTransaction()
				: Host.World->Transactions.GetRedoTransaction();
			if (Action && Action->Author != TeamAuthor)
				return Command.Fail("HistoryConflict", "The next history action belongs to another author");
		}
		auto Result = Command.Method == "Undo" ? Host.Mutations.Undo(*Host.World, Command.Security)
			: Host.Mutations.Redo(*Host.World, Command.Security);
		if (!Result.Succeeded()) {
			const char *Code = Result.Status == TransactionStatus::NothingToUndo ? "NothingToUndo" :
				Result.Status == TransactionStatus::NothingToRedo ? "NothingToRedo" :
				Result.Status == TransactionStatus::RevisionExhausted ? "RevisionExhausted" :
				Result.Status == TransactionStatus::InvalidState ? "TransactionOpen" : "HistoryExecutionFailed";
			return Command.Fail(Code, std::move(Result.Message));
		}
		auto ProjectState = EncodeProjectState(Host.World, Host.PersistedRevision, Host.CurrentProject, TeamAuthor);
		const auto &History = ProjectState["History"];
		return Command.Reply({
			{"TransactionId", std::to_string(Result.Id.Value)},
			{"Action", Command.Method}, {"ResultingRevision", Result.ResultingRevision},
			{"CanUndo", History["CanUndo"]}, {"CanRedo", History["CanRedo"]},
			{"UndoLabel", History["UndoLabel"]}, {"RedoLabel", History["RedoLabel"]},
			{"ProjectState", ProjectState},
		});
	}
}
