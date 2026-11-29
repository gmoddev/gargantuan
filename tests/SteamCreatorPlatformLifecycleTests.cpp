// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/platform/SteamCreatorPlatform.hpp"
#include <steam/steam_api.h>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
	using namespace gargantuan;
	void Require(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); }
	const std::string Project = "1234567890abcdef1234567890abcdef";
	PlatformRequest LobbyOptions() { return {.Name = "Test lobby", .SessionId = Project, .Capacity = 4}; }
	void CreateLobby(const std::shared_ptr<ICreatorPlatformProvider> &Provider, std::uint64_t Id) {
		auto Op = Provider->Submit(PlatformAction::CreateLobby, LobbyOptions());
		Require(!Op->Result, "lobby creation was not admitted");
		SteamStandIn::Complete(SteamStandIn::LastCall, LobbyCreated_t{k_EResultOK, Id}); Provider->Pump();
		Require(Op->Result && Op->Result->Succeeded(), "lobby creation did not complete");
	}
	void TestRetirement() {
		auto Provider = MakeSteamCreatorPlatform({10, Project, true});
		CreateLobby(Provider, 100);
		std::vector<std::shared_ptr<PlatformOperation>> Queries;
		for (unsigned I = 0; I < 16; ++I) {
			auto Op = Provider->Submit(PlatformAction::QueryContent, {});
			Require(!Op->Result, "bounded query capacity filled early"); Queries.push_back(Op);
		}
		Require(Provider->Submit(PlatformAction::QueryContent, {})->Result->Code == "Busy", "query limit was not enforced");
		Require(Provider->Submit(PlatformAction::LeaveLobby, {})->Result->Succeeded() && SteamStandIn::Left == std::vector<uint64>{100},
			"synchronous leave competed with full query capacity");
		const auto OldCall = SteamStandIn::LastCall, OldQuery = SteamStandIn::LastQuery;
		for (auto &Op : Queries) Op->CancelRequested = true;
		Provider->Pump();
		Require(SteamStandIn::Queries.empty() && SteamStandIn::Released.size() == 16, "cancelled query handles were retained");
		for (auto &Op : Queries) Require(Op->Result && Op->Result->Code == "Cancelled", "cancelled creator result missing");
		const auto Consumed = SteamStandIn::ConsumedCalls;
		SteamStandIn::CompleteQuery(OldCall, OldQuery); Provider->Pump();
		Require(SteamStandIn::ConsumedCalls == Consumed, "retired query result was consumed through stale ownership");
		auto NewQuery = Provider->Submit(PlatformAction::QueryContent, {});
		Require(!NewQuery->Result, "ordinary query capacity did not recover"); NewQuery->CancelRequested = true; Provider->Pump();

		CreateLobby(Provider, 101); SteamStandIn::LoggedOn = false;
		Require(Provider->Submit(PlatformAction::LeaveLobby, {})->Result->Succeeded() && SteamStandIn::Left.back() == 101,
			"offline cleanup refused to leave owned membership");
		SteamStandIn::LoggedOn = true;
		auto LateCreate = Provider->Submit(PlatformAction::CreateLobby, LobbyOptions());
		const auto CreateCall = SteamStandIn::LastCall;
		Require(Provider->Submit(PlatformAction::LeaveLobby, {})->Result->Succeeded(), "pending membership cleanup failed");
		Require(!Provider->GetCapabilities().Lobbies && Provider->GetCapabilities().Error == "RecoveringLobby", "cancelled membership did not expose recovery");
		Provider->Pump();
		Require(LateCreate->Result && LateCreate->Result->Code == "Cancelled", "pending create did not retire its waiter");
		Require(Provider->Submit(PlatformAction::CreateLobby, LobbyOptions())->Result->Code == "RecoveringLobby", "a second ownership request entered quarantine");
		Require(Provider->Submit(PlatformAction::FindLobbies, {})->Result->Code == "RecoveringLobby", "degraded lobby capability still admitted discovery");
		SteamStandIn::Complete(CreateCall, LobbyCreated_t{k_EResultOK, 102}); Provider->Pump();
		Require(SteamStandIn::Left.back() == 102 && Provider->GetCapabilities().Lobbies, "late auto-joined create was not consumed and left");
		Require(LateCreate->Result->Code == "Cancelled", "late membership completion overwrote terminal result");
		auto LateJoin = Provider->Submit(PlatformAction::JoinLobby, {.Id = "103"});
		const auto JoinCall = SteamStandIn::LastCall; LateJoin->CancelRequested = true; Provider->Pump();
		SteamStandIn::Complete(JoinCall, LobbyEnter_t{103, k_EChatRoomEnterResponseSuccess}); Provider->Pump();
		Require(SteamStandIn::Left.back() == 103 && Provider->GetCapabilities().Lobbies, "late auto-joined entry leaked membership");

		auto Download = Provider->Submit(PlatformAction::DownloadContent, {.Id = "77"});
		SteamStandIn::CompleteQuery(SteamStandIn::LastCall, SteamStandIn::LastQuery, 77); Provider->Pump();
		Require(!Download->Result && SteamStandIn::Queries.empty() && SteamStandIn::Downloads.back() == 77,
			"download retained a completed query handle");
		Download->CancelRequested = true; Provider->Pump();
		Require(Download->Result->Code == "Cancelled", "download waiter was not retired");
		SteamStandIn::DownloadReplies.push_back({10, 77, k_EResultOK}); Provider->Pump();
		Require(Download->Result->Code == "Cancelled", "late callback revived a cancelled download");
		auto FreshDownload = Provider->Submit(PlatformAction::DownloadContent, {.Id = "77"});
		SteamStandIn::CompleteQuery(SteamStandIn::LastCall, SteamStandIn::LastQuery, 77); Provider->Pump();
		Require(!FreshDownload->Result, "stale download receipt completed a fresh request");
		SteamStandIn::DownloadReplies.push_back({11, 77, k_EResultOK});
		SteamStandIn::DownloadReplies.push_back({10, 78, k_EResultOK}); Provider->Pump();
		Require(!FreshDownload->Result, "foreign app or item callback completed a download");
		SteamStandIn::DownloadReplies.push_back({10, 77, k_EResultOK}); Provider->Pump();
		Require(FreshDownload->Result && FreshDownload->Result->Succeeded(), "matching download callback was not consumed");
		CreateLobby(Provider, 104);
		auto Pending = Provider->Submit(PlatformAction::QueryContent, {});
		Provider->Stop(); Provider->Stop();
		Require(Pending->Result && Pending->Result->Code == "Retired" && SteamStandIn::Queries.empty(), "shutdown retained native query ownership");
		Require(SteamStandIn::Shutdowns == 1 && !SteamStandIn::DownloadCallback && SteamStandIn::Left.back() == 104, "shutdown did not release SDK/lobby exactly once");
		Require(Provider->Submit(PlatformAction::LeaveLobby, {})->Result->Code == "Retired", "stopped provider called the SDK for leave");
	}
	void TestDeadline() {
		auto Provider = MakeSteamCreatorPlatform({10, Project, true});
		auto Query = Provider->Submit(PlatformAction::QueryContent, {});
		auto Membership = Provider->Submit(PlatformAction::CreateLobby, LobbyOptions());
		const auto MembershipCall = SteamStandIn::LastCall;
		// Exercise the actual production steady-clock deadline without a test clock.
		std::this_thread::sleep_for(std::chrono::milliseconds(30'100)); Provider->Pump();
		Require(Query->Result && Query->Result->Code == "TimedOut" && SteamStandIn::Queries.empty(), "timed-out ordinary query did not release ownership");
		Require(Membership->Result && Membership->Result->Code == "TimedOut" && !Provider->GetCapabilities().Lobbies &&
			Provider->GetCapabilities().Error == "RecoveringLobby", "timed-out membership did not enter bounded recovery");
		auto NewQuery = Provider->Submit(PlatformAction::QueryContent, {});
		Require(!NewQuery->Result, "lobby quarantine blocked unrelated content recovery");
		NewQuery->CancelRequested = true; Provider->Pump();
		SteamStandIn::Complete(MembershipCall, LobbyCreated_t{k_EResultOK, 105}); Provider->Pump();
		Require(SteamStandIn::Left.back() == 105 && Provider->GetCapabilities().Lobbies && Membership->Result->Code == "TimedOut", "late timeout cleanup lost ownership or changed result");
		Provider->Stop();
	}
}
int main(int Count, char **Args) {
	try {
		if (Count == 2 && std::string_view(Args[1]) == "--deadline") TestDeadline(); else TestRetirement();
		std::cout << "[Platform:LifecycleTests] production adapter ownership passed against deterministic SDK stand-in\n";
		return 0;
	} catch (const std::exception &Error) { std::cerr << "[Platform:LifecycleTests] " << Error.what() << '\n'; return 1; }
}
