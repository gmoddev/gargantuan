// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/platform/CreatorPlatform.hpp"
#if defined(GARGANTUAN_WITH_STEAMWORKS)
#include "gargantuan/platform/SteamCreatorPlatform.hpp"
#endif
#include <algorithm>
#include <charconv>
#include <iostream>
#include <stdexcept>
#include <thread>

int main(int Count, char **Args) {
	using namespace gargantuan;
	if (Count < 3 || Count > 4) return 2;
	const bool CreateLobby = Count == 4;
	if (CreateLobby && std::string_view(Args[3]) != "--create-lobby") return 2;
	std::uint32_t ApplicationId = 0;
	const std::string_view AppText(Args[1]);
	const auto Parsed = std::from_chars(AppText.data(), AppText.data() + AppText.size(), ApplicationId);
	if (Parsed.ec != std::errc{} || Parsed.ptr != AppText.data() + AppText.size() || !ApplicationId) return 2;
#if defined(GARGANTUAN_WITH_STEAMWORKS)
	auto Provider = MakeSteamCreatorPlatform({ApplicationId, Args[2], false});
#else
	auto Provider = MakeNoneCreatorPlatform("SteamNotBuilt");
#endif
	try {
		const auto Capabilities = Provider->GetCapabilities();
		const bool ApplicationMatched = Capabilities.ApplicationId == std::to_string(ApplicationId);
		std::cout << "[Platform:Probe] Provider=" << Capabilities.Provider << " ApplicationMatched=" << ApplicationMatched << " Available=" << Capabilities.Available << " Error=" << Capabilities.Error << '\n';
		if (!Capabilities.Available || !ApplicationMatched) { Provider->Stop(); return 3; }
		const auto Await = [&](PlatformAction Action, const PlatformRequest &Request = {},
			std::chrono::milliseconds Budget = std::chrono::seconds(35)) {
			auto Operation = Provider->Submit(Action, Request);
			const auto Deadline = std::chrono::steady_clock::now() + Budget;
			while (!Operation->Result && std::chrono::steady_clock::now() < Deadline) { Provider->Pump(); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
			if (!Operation->Result) {
				Operation->CancelRequested = true;
				Provider->Pump();
				std::cout << "[Platform:Probe] Action=" << static_cast<unsigned>(Action) << " Ok=0 Code=ProbeDeadlineExceeded\n";
				return PlatformResult{"ProbeDeadlineExceeded", "Probe operation exceeded its qualification budget."};
			}
			const auto &Result = *Operation->Result;
			std::cout << "[Platform:Probe] Action=" << static_cast<unsigned>(Action) << " Ok=" << Result.Succeeded() << " Code=" << Result.Code
				<< " Lobbies=" << Result.Lobbies.size() << " Items=" << Result.Items.size() << '\n';
			return Result;
		};
		bool LobbyPassed = false;
		if (CreateLobby) {
			const std::string Name = "Gargantuan private application qualification";
			const auto Created = Await(PlatformAction::CreateLobby, {.Name = Name, .SessionId = Args[2], .Capacity = 4});
			if (!Created.Succeeded() || Created.LobbyId.empty()) throw std::runtime_error("Actual lobby creation failed");
			const bool CreatedMemberObserved = Created.Lobbies.size() == 1 && Created.Lobbies[0].Id == Created.LobbyId &&
				Created.Lobbies[0].Name == Name && Created.Lobbies[0].SessionId == Args[2] &&
				IsPlatformNumericId(Created.Lobbies[0].OwnerId) && Created.Lobbies[0].Members == 1 && Created.Lobbies[0].Capacity == 4;
			const auto Duplicate = Await(PlatformAction::JoinLobby, {.Id = Created.LobbyId});
			const bool DuplicateMembershipDenied = Duplicate.Code == "Busy";
			// SDK metadata is batched asynchronously. Keep one real search active at
			// a time; an empty successful response is never discovery evidence.
			const auto Started = std::chrono::steady_clock::now();
			const auto Deadline = Started + std::chrono::seconds(5);
			bool DiscoveredCreated = false;
			unsigned Attempts = 0;
			while (std::chrono::steady_clock::now() < Deadline) {
				++Attempts;
				const auto Lobbies = Await(PlatformAction::FindLobbies, {},
					std::chrono::duration_cast<std::chrono::milliseconds>(Deadline - std::chrono::steady_clock::now()));
				if (!Lobbies.Succeeded()) break;
				DiscoveredCreated = CreatedMemberObserved && std::ranges::any_of(Lobbies.Lobbies, [&](const auto &Lobby) {
					const auto &Expected = Created.Lobbies[0];
					return Lobby.Id == Created.LobbyId && Lobby.Name == Expected.Name && Lobby.SessionId == Expected.SessionId &&
						Lobby.OwnerId == Expected.OwnerId && Lobby.Members == 1 && Lobby.Capacity == 4;
				});
				if (DiscoveredCreated) break;
				const auto RetryAt = std::min(Deadline, std::chrono::steady_clock::now() + std::chrono::milliseconds(150));
				while (std::chrono::steady_clock::now() < RetryAt) { Provider->Pump(); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
			}
			const auto Milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - Started).count();
			std::cout << "[Platform:Probe] CreatedMemberObserved=" << CreatedMemberObserved << " DuplicateMembershipDenied=" << DuplicateMembershipDenied
				<< " DiscoveredCreated=" << DiscoveredCreated << " DiscoveryAttempts=" << Attempts << " DiscoveryMilliseconds=" << Milliseconds << '\n';
			const auto Left = Await(PlatformAction::LeaveLobby);
			const auto LeftAgain = Await(PlatformAction::LeaveLobby);
			// The sole member left after closing joinability. Require an actual SDK
			// denial, rather than accepting a local Busy/Unavailable/timeout result.
			const auto ClosedJoin = Await(PlatformAction::JoinLobby, {.Id = Created.LobbyId}, std::chrono::seconds(5));
			const bool ClosedLobbyJoinRejected = ClosedJoin.Code == "JoinFailed";
			if (ClosedJoin.Succeeded()) (void)Await(PlatformAction::LeaveLobby);
			std::cout << "[Platform:Probe] LeftLobby=" << Left.Succeeded() << " RepeatedLeave=" << LeftAgain.Succeeded()
				<< " ClosedLobbyJoinRejected=" << ClosedLobbyJoinRejected << '\n';
			LobbyPassed = CreatedMemberObserved && DuplicateMembershipDenied && DiscoveredCreated && Left.Succeeded() && LeftAgain.Succeeded() && ClosedLobbyJoinRejected;
		} else {
			LobbyPassed = Await(PlatformAction::FindLobbies).Succeeded();
			LobbyPassed = Await(PlatformAction::LeaveLobby).Succeeded() && LobbyPassed;
		}
		const auto Content = Await(PlatformAction::QueryContent);
		const auto Subscriptions = Await(PlatformAction::Subscriptions);
		Provider->Stop();
		return LobbyPassed && Content.Succeeded() && Subscriptions.Succeeded() ? 0 : 1;
	} catch (const std::exception &Error) {
		Provider->Stop(); std::cerr << "[Platform:Probe] " << Error.what() << '\n'; return 1;
	}
}
