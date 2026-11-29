// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gargantuan {
	struct CreatorPlatformCapabilities {
		std::string Provider = "None", ApplicationId, Error = "Unavailable";
		bool Available = false, Lobbies = false, Content = false, StructureData = false;
		bool TrustedSessionBroker = false;
	};
	struct PlatformLobby {
		std::string Id, Name, SessionId, OwnerId;
		unsigned Members = 0, Capacity = 0;
	};
	struct PlatformContent {
		std::string Id, Name;
		bool Subscribed = false, Installed = false, NeedsUpdate = false, Downloading = false;
		std::uint64_t DownloadedBytes = 0, TotalBytes = 0;
	};
	struct StructureCell {
		int X = 0, Y = 0, Z = 0;
		std::string Block;
		unsigned Rotation = 0;
	};
	struct PlatformStructure {
		std::string ContentId, ProjectId;
		unsigned Version = 1, SchemaVersion = 1;
		std::vector<StructureCell> Cells;
	};
	struct PlatformResult {
		std::string Code, Message, LobbyId;
		std::vector<PlatformLobby> Lobbies;
		std::vector<PlatformContent> Items;
		unsigned NextPage = 0;
		std::optional<PlatformStructure> Structure;
		[[nodiscard]] bool Succeeded() const { return Code.empty(); }
	};
	enum class PlatformAction { FindLobbies, CreateLobby, JoinLobby, LeaveLobby, QueryContent, Subscriptions, DownloadContent, ReadStructure };
	struct PlatformRequest {
		std::string Id, Name, SessionId;
		unsigned Capacity = 4, Page = 1;
	};
	struct PlatformOperation {
		std::optional<PlatformResult> Result;
		bool CancelRequested = false;
	};
	class ICreatorPlatformProvider {
	  public:
		virtual ~ICreatorPlatformProvider() = default;
		[[nodiscard]] virtual CreatorPlatformCapabilities GetCapabilities() const = 0;
		virtual std::shared_ptr<PlatformOperation> Submit(PlatformAction Action, const PlatformRequest &Request) = 0;
		virtual void Pump() = 0;
		virtual void Stop() = 0;
	};
	[[nodiscard]] std::shared_ptr<ICreatorPlatformProvider> MakeNoneCreatorPlatform(std::string Error = "Unavailable");
	[[nodiscard]] std::optional<PlatformStructure> ParsePlatformStructure(std::string_view Bytes, std::string_view ProjectId, std::string_view ContentId);
	[[nodiscard]] bool IsPlatformNumericId(std::string_view Value);
}
