// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "editor/EditorCommand.hpp"
#include "gargantuan/editor/EditorHost.hpp"

#include <expected>

namespace gargantuan {
	// Routes are immutable. Only the host owns a session across requests.
	struct EditorHost::PlayCommands final {
		using CommandType = editor_detail::EditorCommand;
		struct Route {
			using Handler = std::string (*)(EditorHost &, const CommandType &);
			Handler Handle = nullptr;
			bool PreserveTransaction = false;
		};

		[[nodiscard]] static Route GetRoute(std::string_view Method);
		[[nodiscard]] static bool Step(EditorHost &Host);
		static void AbortCapture(EditorHost &Host);

	  private:
		[[nodiscard]] static std::string Start(EditorHost &Host, const CommandType &Command);
		[[nodiscard]] static std::string Stop(EditorHost &Host, const CommandType &Command);
		[[nodiscard]] static std::string SessionState(EditorHost &Host, const CommandType &Command);
		[[nodiscard]] static std::string Debug(EditorHost &Host, const CommandType &Command);
		[[nodiscard]] static std::string PollDiagnostics(EditorHost &Host, const CommandType &Command);
		[[nodiscard]] static std::string Streaming(EditorHost &Host, const CommandType &Command);
		[[nodiscard]] static std::string StorageRecord(EditorHost &Host, const CommandType &Command);
		[[nodiscard]] static std::string SendInput(EditorHost &Host, const CommandType &Command);
		[[nodiscard]] static std::string InspectInput(EditorHost &Host, const CommandType &Command);

		[[nodiscard]] static PlaySession *GetSession(EditorHost &Host, std::optional<std::uint64_t> Id);
		[[nodiscard]] static JsonCodec::Json EncodePlayDiagnostics(std::vector<PlayDiagnostic> Entries);
		[[nodiscard]] static JsonCodec::Json EncodePlayRootDebugPause(const PlaySession &Session);
		[[nodiscard]] static std::expected<std::shared_ptr<IPersistenceProvider>, std::string> AdmitPersistence(
			const EditorHost &Host, const CommandType &Command, std::string_view Mode);
		[[nodiscard]] static PlaySession::WorldStorage GetPlayWorldStorage(
			const Project &ProjectValue, std::string_view Mode);
	};
}
