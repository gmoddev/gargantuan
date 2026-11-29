// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/platform/SteamCreatorPlatform.hpp"

#if defined(GARGANTUAN_WITH_STEAMWORKS)
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "platform/PlatformStructureFile.hpp"
#include <steam/steam_api.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>

namespace gargantuan {
	namespace {
		std::atomic<bool> SteamOwned{false};
		std::uint64_t NumericId(std::string_view Value) {
			std::uint64_t Id = 0;
			if (IsPlatformNumericId(Value)) (void)std::from_chars(Value.data(), Value.data() + Value.size(), Id);
			return Id;
		}
		bool ProjectIdValid(std::string_view Value) {
			return Value.size() == 32 && std::ranges::all_of(Value, [](unsigned char C) { return (C >= '0' && C <= '9') || (C >= 'a' && C <= 'f'); });
		}
		bool NameValid(std::string_view Value) {
			return !Value.empty() && Value.size() <= 100 && IsValidProtocolUtf8(Value) &&
				std::ranges::none_of(Value, [](unsigned char C) { return C < 32 || C == 127; });
		}
		class SteamPlatform final : public ICreatorPlatformProvider {
			using Clock = std::chrono::steady_clock;
			struct Request {
				PlatformAction Action;
				PlatformRequest Options;
				std::shared_ptr<PlatformOperation> Op;
				SteamAPICall_t Call = k_uAPICallInvalid;
				UGCQueryHandle_t Query = k_UGCQueryHandleInvalid;
				Clock::time_point Deadline = Clock::now() + std::chrono::seconds(30);
				bool WaitingDownload = false;
			};
		  public:
			explicit SteamPlatform(SteamCreatorPlatformConfiguration Configuration)
				: Configuration(std::move(Configuration)), DownloadCallback(this, &SteamPlatform::OnDownload) {}
			~SteamPlatform() override { Stop(); }
			CreatorPlatformCapabilities GetCapabilities() const override {
				CreatorPlatformCapabilities Value;
				Value.Provider = "Steam"; Value.ApplicationId = std::to_string(Configuration.ApplicationId);
				Value.Available = Running && SteamUser() && SteamUser()->BLoggedOn();
				Value.Lobbies = Value.Available && SteamMatchmaking() && !RecoveringLobby();
				Value.Content = Value.StructureData = Value.Available && SteamUGC();
				Value.TrustedSessionBroker = Value.Available && Configuration.TrustedSessionBroker;
				Value.Error = !Running ? "Stopped" : !Value.Available ? "Offline" : RecoveringLobby() ? "RecoveringLobby" : "";
				return Value;
			}
			std::shared_ptr<PlatformOperation> Submit(PlatformAction Action, const PlatformRequest &Options) override {
				auto Op = std::make_shared<PlatformOperation>();
				const auto Fail = [&](const char *Code) { Op->Result = PlatformResult{Code, "Steam request was not admitted."}; return Op; };
				if (!Running) return Fail("Retired");
				if (Action == PlatformAction::LeaveLobby) {
					// Teardown cannot compete with ordinary work or require login.
					// Pending membership must still be consumed and left if it arrives.
					for (auto &Item : Pending) if (Membership(Item.Action)) Item.Op->CancelRequested = true;
					Leave(); Op->Result = PlatformResult{}; return Op;
				}
				if (!GetCapabilities().Available) return Fail("Unavailable");
				if ((Action == PlatformAction::FindLobbies || Membership(Action)) && RecoveringLobby()) return Fail("RecoveringLobby");
				if (Pending.size() >= 16) return Fail("Busy");
				Request Value{Action, Options, Op};
				if (Action == PlatformAction::FindLobbies) {
					if (std::ranges::any_of(Pending, [](const auto &Item) { return Item.Action == PlatformAction::FindLobbies; })) return Fail("Busy");
					SteamMatchmaking()->AddRequestLobbyListStringFilter("GargantuanProject", Configuration.ProjectId.c_str(), k_ELobbyComparisonEqual);
					SteamMatchmaking()->AddRequestLobbyListStringFilter("GargantuanProtocol", "1", k_ELobbyComparisonEqual);
					SteamMatchmaking()->AddRequestLobbyListDistanceFilter(k_ELobbyDistanceFilterWorldwide);
					SteamMatchmaking()->AddRequestLobbyListResultCountFilter(32);
					Value.Call = SteamMatchmaking()->RequestLobbyList();
				} else if (Action == PlatformAction::CreateLobby || Action == PlatformAction::JoinLobby) {
					if (Lobby.IsValid() || std::ranges::any_of(Pending, [](const auto &Item) { return Item.Action == PlatformAction::CreateLobby || Item.Action == PlatformAction::JoinLobby; })) return Fail("Busy");
					if (Action == PlatformAction::CreateLobby) {
						if (!NameValid(Options.Name) || !ProjectIdValid(Options.SessionId) || Options.Capacity < 2 || Options.Capacity > 8) return Fail("InvalidOptions");
						Value.Call = SteamMatchmaking()->CreateLobby(k_ELobbyTypePublic, Options.Capacity);
					} else {
						if (!IsPlatformNumericId(Options.Id)) return Fail("InvalidOptions");
						const CSteamID Id(NumericId(Options.Id));
						if (!Id.IsLobby()) return Fail("InvalidOptions");
						Value.Call = SteamMatchmaking()->JoinLobby(Id);
					}
				} else {
					if (!SteamUGC()) return Fail("Unavailable");
					if (Action == PlatformAction::QueryContent) {
						if (Options.Page == 0 || Options.Page > 1000) return Fail("InvalidOptions");
						Value.Query = SteamUGC()->CreateQueryAllUGCRequest(k_EUGCQuery_RankedByPublicationDate, k_EUGCMatchingUGCType_Items,
							Configuration.ApplicationId, Configuration.ApplicationId, Options.Page);
					} else if (Action == PlatformAction::Subscriptions) {
						std::array<PublishedFileId_t, 64> Ids{};
						const auto Count = SteamUGC()->GetSubscribedItems(Ids.data(), static_cast<uint32>(Ids.size()));
						if (Count == 0) { Op->Result = PlatformResult{}; return Op; }
						Value.Query = SteamUGC()->CreateQueryUGCDetailsRequest(Ids.data(), std::min<uint32>(Count, static_cast<uint32>(Ids.size())));
					} else {
						if (!IsPlatformNumericId(Options.Id)) return Fail("InvalidOptions");
						auto Id = static_cast<PublishedFileId_t>(NumericId(Options.Id));
						if (Action == PlatformAction::DownloadContent && std::ranges::any_of(Pending, [&](const auto &Item) { return Item.Options.Id == Options.Id && Item.Action == Action; })) return Fail("Busy");
						Value.Query = SteamUGC()->CreateQueryUGCDetailsRequest(&Id, 1);
					}
					if (Value.Query == k_UGCQueryHandleInvalid) return Fail("Unavailable");
					Value.Call = SteamUGC()->SendQueryUGCRequest(Value.Query);
				}
				if (Value.Call == k_uAPICallInvalid) {
					if (Value.Query != k_UGCQueryHandleInvalid) SteamUGC()->ReleaseQueryUGCRequest(Value.Query);
					return Fail("Unavailable");
				}
				Pending.push_back(std::move(Value));
				return Op;
			}
			void Pump() override {
				if (!Running) return;
				SteamAPI_RunCallbacks();
				for (auto It = Pending.begin(); It != Pending.end();) {
					auto &Value = *It;
					if (!Value.Op->Result && (Value.Op->CancelRequested || Clock::now() >= Value.Deadline))
						Value.Op->Result = PlatformResult{Value.Op->CancelRequested ? "Cancelled" : "TimedOut", "Platform operation did not complete."};
					if (Value.Op->Result && !Membership(Value.Action)) {
						// Query results are polled, with no callback holding Request pointers.
						// Downloads remain Steam-owned; a retired waiter owns no handle or receipt.
						ReleaseQuery(Value);
						if (Value.WaitingDownload) Downloads.erase(NumericId(Value.Options.Id));
						It = Pending.erase(It);
						continue;
					}
					bool Finished = false;
					PlatformResult Result;
					if (Value.WaitingDownload) {
						const auto Found = Downloads.find(NumericId(Value.Options.Id));
						if (Found != Downloads.end()) {
							Finished = true;
							if (Found->second != k_EResultOK) Result = {"DownloadFailed", "Steam did not complete the content download."};
							else Result.Items.push_back(ContentState(NumericId(Value.Options.Id), ""));
							Downloads.erase(Found);
						}
					} else {
						bool Failed = false;
						if (SteamUtils()->IsAPICallCompleted(Value.Call, &Failed)) {
							Finished = true;
							if (Failed) Result = {"ProviderFailure", "Steam reported a failed API call."};
							else Result = Complete(Value);
							if (Value.WaitingDownload) { ReleaseQuery(Value); Finished = false; }
						}
					}
					if (Finished) {
						if (!Value.Op->Result) Value.Op->Result = std::move(Result);
						ReleaseQuery(Value);
						It = Pending.erase(It);
					} else ++It;
				}
			}
			void Stop() override {
				if (!Running) return;
				Leave();
				for (auto &Value : Pending) {
					if (!Value.Op->Result) Value.Op->Result = PlatformResult{"Retired", "The platform provider stopped."};
					ReleaseQuery(Value);
				}
				Pending.clear(); Downloads.clear();
				DownloadCallback.Unregister();
				SteamAPI_Shutdown(); Running = false; SteamOwned = false;
			}
		  private:
			static bool Membership(PlatformAction Action) {
				return Action == PlatformAction::CreateLobby || Action == PlatformAction::JoinLobby;
			}
			bool RecoveringLobby() const {
				return std::ranges::any_of(Pending, [](const auto &Item) {
					return Membership(Item.Action) && (Item.Op->CancelRequested || Item.Op->Result.has_value());
				});
			}
			static void ReleaseQuery(Request &Value) {
				if (Value.Query != k_UGCQueryHandleInvalid) {
					SteamUGC()->ReleaseQueryUGCRequest(Value.Query);
					Value.Query = k_UGCQueryHandleInvalid;
				}
			}
			void Leave() {
				if (Lobby.IsValid()) { SteamMatchmaking()->SetLobbyJoinable(Lobby, false); SteamMatchmaking()->LeaveLobby(Lobby); Lobby.Clear(); }
			}
			std::optional<PlatformLobby> ReadLobby(CSteamID Id) const {
				const auto Field = [&](const char *Name) { const auto *Text = SteamMatchmaking()->GetLobbyData(Id, Name); return Text ? std::string(Text) : std::string{}; };
				if (Field("GargantuanProject") != Configuration.ProjectId || Field("GargantuanProtocol") != "1") return {};
				PlatformLobby Value;
				Value.Id = std::to_string(Id.ConvertToUint64()); Value.Name = Field("Name"); Value.SessionId = Field("SessionId");
				if (!NameValid(Value.Name) || !ProjectIdValid(Value.SessionId)) return {};
				Value.OwnerId = std::to_string(SteamMatchmaking()->GetLobbyOwner(Id).ConvertToUint64());
				Value.Members = std::clamp(SteamMatchmaking()->GetNumLobbyMembers(Id), 0, 8);
				Value.Capacity = std::clamp(SteamMatchmaking()->GetLobbyMemberLimit(Id), 0, 8);
				return Value;
			}
			PlatformContent ContentState(PublishedFileId_t Id, std::string Name) const {
				const auto State = SteamUGC()->GetItemState(Id);
				PlatformContent Value;
				Value.Id = std::to_string(Id); Value.Name = std::move(Name);
				Value.Subscribed = (State & k_EItemStateSubscribed) != 0;
				Value.Installed = (State & k_EItemStateInstalled) != 0;
				Value.NeedsUpdate = (State & k_EItemStateNeedsUpdate) != 0;
				Value.Downloading = (State & (k_EItemStateDownloading | k_EItemStateDownloadPending)) != 0;
				uint64 Downloaded = 0, Total = 0;
				if (SteamUGC()->GetItemDownloadInfo(Id, &Downloaded, &Total)) { Value.DownloadedBytes = Downloaded; Value.TotalBytes = Total; }
				return Value;
			}
			PlatformResult ReadStructure(PublishedFileId_t Id) {
				const auto State = ContentState(Id, "");
				if (!State.Subscribed || !State.Installed || State.NeedsUpdate || State.Downloading) return {"ContentNotReady", "Subscribed content must be fully installed and current."};
				std::array<char, 32768> Folder{};
				uint64 Size = 0; uint32 Timestamp = 0;
				if (!SteamUGC()->GetItemInstallInfo(Id, &Size, Folder.data(), static_cast<uint32>(Folder.size()), &Timestamp)) return {"ContentUnavailable", "Steam did not return installed content."};
				const auto Bytes = platform_detail::ReadStructureFile(std::filesystem::u8path(Folder.data()));
				if (!Bytes) return {"InvalidContent", "A bounded regular data file in the Steam content root is required."};
				auto Structure = ParsePlatformStructure(*Bytes, Configuration.ProjectId, std::to_string(Id));
				if (!Structure) return {"IncompatibleContent", "The structure format, project, schema or cells were rejected."};
				PlatformResult Result; Result.Structure = std::move(Structure); return Result;
			}
			template <typename T> bool Result(Request &Value, T &Output) {
				bool Failed = false;
				return SteamUtils()->GetAPICallResult(Value.Call, &Output, sizeof(T), T::k_iCallback, &Failed) && !Failed;
			}
			PlatformResult Complete(Request &Value) {
				PlatformResult Output;
				if (Value.Action == PlatformAction::FindLobbies) {
					LobbyMatchList_t Reply{};
					if (!Result(Value, Reply)) return {"ProviderFailure", "Lobby discovery failed."};
					for (uint32 Index = 0; Index < Reply.m_nLobbiesMatching && Index < 32; ++Index)
						if (auto Lobby = ReadLobby(SteamMatchmaking()->GetLobbyByIndex(Index))) Output.Lobbies.push_back(std::move(*Lobby));
					return Output;
				}
				if (Value.Action == PlatformAction::CreateLobby || Value.Action == PlatformAction::JoinLobby) {
					CSteamID Id;
					if (Value.Action == PlatformAction::CreateLobby) {
						LobbyCreated_t Reply{};
						if (!Result(Value, Reply) || Reply.m_eResult != k_EResultOK) return {"CreateFailed", "Steam did not create a lobby."};
						Id = CSteamID(Reply.m_ulSteamIDLobby);
					} else {
						LobbyEnter_t Reply{};
						if (!Result(Value, Reply) || Reply.m_EChatRoomEnterResponse != k_EChatRoomEnterResponseSuccess) return {"JoinFailed", "Steam did not admit lobby membership."};
						Id = CSteamID(Reply.m_ulSteamIDLobby);
					}
					if (Value.Op->Result || Value.Op->CancelRequested) { SteamMatchmaking()->LeaveLobby(Id); return {"Cancelled", "Late lobby membership was retired."}; }
					Lobby = Id;
					if (Value.Action == PlatformAction::CreateLobby) {
						if (!SteamMatchmaking()->SetLobbyData(Id, "GargantuanProject", Configuration.ProjectId.c_str()) ||
							!SteamMatchmaking()->SetLobbyData(Id, "GargantuanProtocol", "1") || !SteamMatchmaking()->SetLobbyData(Id, "Name", Value.Options.Name.c_str()) ||
							!SteamMatchmaking()->SetLobbyData(Id, "SessionId", Value.Options.SessionId.c_str())) { Leave(); return {"PublishFailed", "Lobby metadata was rejected."}; }
					}
					const auto Info = ReadLobby(Id);
					if (!Info) { Leave(); return {"IncompatibleLobby", "Lobby identity metadata is incompatible."}; }
					Output.LobbyId = Info->Id; Output.Lobbies.push_back(*Info); return Output;
				}
				SteamUGCQueryCompleted_t Reply{};
				if (!Result(Value, Reply) || Reply.m_eResult != k_EResultOK || Reply.m_handle != Value.Query) return {"QueryFailed", "Steam content query failed."};
				for (uint32 Index = 0; Index < Reply.m_unNumResultsReturned && Index < 64; ++Index) {
					SteamUGCDetails_t Details{};
					if (!SteamUGC()->GetQueryUGCResult(Value.Query, Index, &Details) || Details.m_eResult != k_EResultOK ||
						Details.m_nConsumerAppID != Configuration.ApplicationId || Details.m_bBanned) continue;
					if (Value.Action == PlatformAction::DownloadContent || Value.Action == PlatformAction::ReadStructure) {
						if (Details.m_nPublishedFileId != NumericId(Value.Options.Id)) continue;
						if (Value.Op->Result || Value.Op->CancelRequested) return {"Cancelled", "Content request was cancelled."};
						if (Value.Action == PlatformAction::ReadStructure) return ReadStructure(Details.m_nPublishedFileId);
						if (!SteamUGC()->DownloadItem(Details.m_nPublishedFileId, false)) return {"DownloadFailed", "Steam rejected the download."};
						Value.WaitingDownload = true; Value.Deadline = Clock::now() + std::chrono::seconds(120); return {};
					}
					std::string Name(Details.m_rgchTitle, std::find(std::begin(Details.m_rgchTitle), std::end(Details.m_rgchTitle), '\0'));
					if (!NameValid(Name)) Name = "Content";
					Output.Items.push_back(ContentState(Details.m_nPublishedFileId, std::move(Name)));
				}
				if ((Value.Action == PlatformAction::DownloadContent || Value.Action == PlatformAction::ReadStructure) && Output.Items.empty()) return {"ContentUnavailable", "No compatible content identity was returned."};
				if (Value.Action == PlatformAction::QueryContent && Reply.m_unTotalMatchingResults > Value.Options.Page * 50 && Value.Options.Page < 1000) Output.NextPage = Value.Options.Page + 1;
				return Output;
			}
			void OnDownload(DownloadItemResult_t *Result) {
				if (Result->m_unAppID != Configuration.ApplicationId) return;
				if (Downloads.size() < 16 && std::ranges::any_of(Pending, [&](const auto &Value) {
					return Value.WaitingDownload && !Value.Op->Result && !Value.Op->CancelRequested && NumericId(Value.Options.Id) == Result->m_nPublishedFileId;
				}))
					Downloads[Result->m_nPublishedFileId] = Result->m_eResult;
			}
			SteamCreatorPlatformConfiguration Configuration;
			bool Running = true;
			CSteamID Lobby;
			std::vector<Request> Pending;
			std::map<PublishedFileId_t, EResult> Downloads;
			CCallback<SteamPlatform, DownloadItemResult_t> DownloadCallback;
		};
	}
	std::shared_ptr<ICreatorPlatformProvider> MakeSteamCreatorPlatform(const SteamCreatorPlatformConfiguration &Configuration) {
		if (!Configuration.ApplicationId || !ProjectIdValid(Configuration.ProjectId)) return MakeNoneCreatorPlatform("InvalidPlatformConfiguration");
		bool Expected = false;
		if (!SteamOwned.compare_exchange_strong(Expected, true)) return MakeNoneCreatorPlatform("ProviderAlreadyOwned");
		SteamErrMsg Error{};
		if (SteamAPI_InitEx(&Error) != k_ESteamAPIInitResult_OK) { SteamOwned = false; return MakeNoneCreatorPlatform("SteamInitializationFailed"); }
		if (!SteamUtils() || SteamUtils()->GetAppID() != Configuration.ApplicationId || !SteamUser() || !SteamMatchmaking() || !SteamUGC()) {
			SteamAPI_Shutdown(); SteamOwned = false; return MakeNoneCreatorPlatform("PlatformApplicationMismatch");
		}
		try { return std::make_shared<SteamPlatform>(Configuration); }
		catch (...) { SteamAPI_Shutdown(); SteamOwned = false; throw; }
	}
}
#endif
