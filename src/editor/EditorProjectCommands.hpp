// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "editor/EditorCommand.hpp"
#include "gargantuan/editor/EditorHost.hpp"

namespace gargantuan {
	namespace editor_detail {
		struct EditorAuthoring;

		[[nodiscard]] Json EncodeProjectState(
			const std::shared_ptr<DataModel> &World, std::uint64_t PersistedRevision,
			const std::optional<Project> &ProjectValue, std::uint64_t TeamAuthor = 0
		);
	}

	// A synchronous view of the owner. No project, cursor or schema is mirrored here.
	struct EditorHost::ProjectCommands final {
		EditorHost &Host;
		const editor_detail::EditorCommand &Command;
		std::uint64_t TeamAuthor;
		const JsonCodec::Json &Params = Command.Params;

		[[nodiscard]] std::optional<std::string> TryLifecycle() const;
		[[nodiscard]] std::string ExportGas() const;
		[[nodiscard]] std::string ImportGas(const editor_detail::EditorAuthoring &Authoring) const;
		[[nodiscard]] JsonCodec::Json CurrentState() const;

	  private:
		// Move Value into the session to adopt it. Otherwise explicitly retire
		// the candidate while its filesystem still exists.
		struct StagedWorld final {
			std::shared_ptr<DataModel> Value;
			StagedWorld() = default;
			StagedWorld(const StagedWorld &) = delete;
			StagedWorld &operator=(const StagedWorld &) = delete;
			~StagedWorld();
		};

		[[nodiscard]] JsonCodec::Json ActiveState(
			const std::shared_ptr<DataModel> &Document, std::uint64_t SavedRevision,
			const std::optional<Project> &ProjectValue
		) const;
		void RetireProject() const;
		[[nodiscard]] std::string Open() const;
		[[nodiscard]] std::string Create() const;
		[[nodiscard]] std::string Save() const;
		[[nodiscard]] std::string PreRun() const;
	};
}
