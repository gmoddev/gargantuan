// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
// Test-owned behavioral stand-in, not Steamworks SDK source or an ABI substitute.
// It compiles the production adapter's queue/ownership code without a live SDK.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

using uint32 = std::uint32_t;
using uint64 = std::uint64_t;
using SteamAPICall_t = uint64;
using UGCQueryHandle_t = uint64;
using PublishedFileId_t = uint64;
inline constexpr SteamAPICall_t k_uAPICallInvalid = 0;
inline constexpr UGCQueryHandle_t k_UGCQueryHandleInvalid = 0;
enum EResult { k_EResultOK = 1, k_EResultFail = 2 };
enum ESteamAPIInitResult { k_ESteamAPIInitResult_OK };
inline constexpr int k_ELobbyComparisonEqual = 0, k_ELobbyDistanceFilterWorldwide = 0, k_ELobbyTypePublic = 0;
inline constexpr int k_EUGCQuery_RankedByPublicationDate = 0, k_EUGCMatchingUGCType_Items = 0;
inline constexpr uint32 k_EChatRoomEnterResponseSuccess = 1;
inline constexpr uint32 k_EItemStateSubscribed = 1, k_EItemStateInstalled = 2, k_EItemStateNeedsUpdate = 4;
inline constexpr uint32 k_EItemStateDownloading = 8, k_EItemStateDownloadPending = 16;
using SteamErrMsg = char[1024];
class CSteamID {
  public:
	CSteamID(uint64 Value = 0) : Value(Value) {}
	bool IsValid() const { return Value != 0; }
	bool IsLobby() const { return Value >= 100; }
	uint64 ConvertToUint64() const { return Value; }
	void Clear() { Value = 0; }
  private:
	uint64 Value;
};
struct LobbyMatchList_t { static constexpr int k_iCallback = 1; uint32 m_nLobbiesMatching = 0; };
struct LobbyCreated_t { static constexpr int k_iCallback = 2; EResult m_eResult = k_EResultOK; uint64 m_ulSteamIDLobby = 0; };
struct LobbyEnter_t { static constexpr int k_iCallback = 3; uint64 m_ulSteamIDLobby = 0; uint32 m_EChatRoomEnterResponse = k_EChatRoomEnterResponseSuccess; };
struct SteamUGCQueryCompleted_t {
	static constexpr int k_iCallback = 4;
	UGCQueryHandle_t m_handle = 0;
	EResult m_eResult = k_EResultOK;
	uint32 m_unNumResultsReturned = 0, m_unTotalMatchingResults = 0;
};
struct SteamUGCDetails_t {
	EResult m_eResult = k_EResultOK;
	uint32 m_nConsumerAppID = 10;
	bool m_bBanned = false;
	PublishedFileId_t m_nPublishedFileId = 0;
	char m_rgchTitle[128]{};
};
struct DownloadItemResult_t { uint32 m_unAppID = 10; PublishedFileId_t m_nPublishedFileId = 0; EResult m_eResult = k_EResultOK; };

namespace SteamStandIn {
	struct Call { bool Complete = false; int Callback = 0; std::vector<char> Bytes; };
	inline std::map<SteamAPICall_t, Call> Calls;
	inline std::set<UGCQueryHandle_t> Queries;
	inline std::map<UGCQueryHandle_t, std::vector<SteamUGCDetails_t>> Details;
	inline std::vector<UGCQueryHandle_t> Released;
	inline std::vector<uint64> Left, Downloads;
	inline std::map<uint64, std::map<std::string, std::string>> LobbyData;
	inline std::vector<DownloadItemResult_t> DownloadReplies;
	inline std::function<void(DownloadItemResult_t *)> DownloadCallback;
	inline uint64 LastCall = 0, LastQuery = 0;
	inline unsigned Shutdowns = 0, ConsumedCalls = 0;
	inline bool LoggedOn = true;
	inline SteamAPICall_t NewCall() { Calls.emplace(++LastCall, Call{}); return LastCall; }
	template <typename T> void Complete(SteamAPICall_t Id, const T &Value) {
		auto &Call = Calls.at(Id); Call.Complete = true; Call.Callback = T::k_iCallback;
		Call.Bytes.resize(sizeof(T)); std::memcpy(Call.Bytes.data(), &Value, sizeof(T));
	}
	inline void CompleteQuery(SteamAPICall_t Call, UGCQueryHandle_t Query, uint64 Item = 0) {
		if (Item) { SteamUGCDetails_t Value; Value.m_nPublishedFileId = Item; Details[Query] = {Value}; }
		Complete(Call, SteamUGCQueryCompleted_t{Query, k_EResultOK, Item ? 1u : 0u, Item ? 1u : 0u});
	}
}

class TestSteamUser { public: bool BLoggedOn() const { return SteamStandIn::LoggedOn; } };
class TestSteamUtils {
  public:
	uint32 GetAppID() const { return 10; }
	bool IsAPICallCompleted(SteamAPICall_t Id, bool *Failed) const { *Failed = false; return SteamStandIn::Calls.at(Id).Complete; }
	bool GetAPICallResult(SteamAPICall_t Id, void *Output, int Size, int Callback, bool *Failed) {
		*Failed = false; const auto &Value = SteamStandIn::Calls.at(Id);
		if (!Value.Complete || Value.Callback != Callback || Value.Bytes.size() != static_cast<unsigned>(Size)) return false;
		std::memcpy(Output, Value.Bytes.data(), Size); ++SteamStandIn::ConsumedCalls; return true;
	}
};
class TestSteamMatchmaking {
  public:
	void AddRequestLobbyListStringFilter(const char *, const char *, int) {}
	void AddRequestLobbyListDistanceFilter(int) {}
	void AddRequestLobbyListResultCountFilter(int) {}
	SteamAPICall_t RequestLobbyList() { return SteamStandIn::NewCall(); }
	SteamAPICall_t CreateLobby(int, int) { return SteamStandIn::NewCall(); }
	SteamAPICall_t JoinLobby(CSteamID) { return SteamStandIn::NewCall(); }
	void LeaveLobby(CSteamID Id) { SteamStandIn::Left.push_back(Id.ConvertToUint64()); }
	bool SetLobbyJoinable(CSteamID, bool) { return true; }
	bool SetLobbyData(CSteamID Id, const char *Key, const char *Value) { SteamStandIn::LobbyData[Id.ConvertToUint64()][Key] = Value; return true; }
	const char *GetLobbyData(CSteamID Id, const char *Key) { return SteamStandIn::LobbyData[Id.ConvertToUint64()][Key].c_str(); }
	CSteamID GetLobbyOwner(CSteamID) const { return CSteamID(20); }
	int GetNumLobbyMembers(CSteamID) const { return 1; }
	int GetLobbyMemberLimit(CSteamID) const { return 4; }
	CSteamID GetLobbyByIndex(uint32) const { return CSteamID(100); }
};
class TestSteamUGC {
  public:
	UGCQueryHandle_t NewQuery() { SteamStandIn::Queries.insert(++SteamStandIn::LastQuery); return SteamStandIn::LastQuery; }
	UGCQueryHandle_t CreateQueryAllUGCRequest(int, int, uint32, uint32, uint32) { return NewQuery(); }
	UGCQueryHandle_t CreateQueryUGCDetailsRequest(PublishedFileId_t *, uint32) { return NewQuery(); }
	uint32 GetSubscribedItems(PublishedFileId_t *, uint32) const { return 0; }
	SteamAPICall_t SendQueryUGCRequest(UGCQueryHandle_t) { return SteamStandIn::NewCall(); }
	bool ReleaseQueryUGCRequest(UGCQueryHandle_t Id) {
		SteamStandIn::Released.push_back(Id); return SteamStandIn::Queries.erase(Id) == 1;
	}
	bool GetQueryUGCResult(UGCQueryHandle_t Id, uint32 Index, SteamUGCDetails_t *Output) {
		const auto &Values = SteamStandIn::Details[Id]; if (Index >= Values.size()) return false; *Output = Values[Index]; return true;
	}
	uint32 GetItemState(PublishedFileId_t) const { return k_EItemStateSubscribed | k_EItemStateInstalled; }
	bool GetItemDownloadInfo(PublishedFileId_t, uint64 *Downloaded, uint64 *Total) const { *Downloaded = *Total = 5; return true; }
	bool GetItemInstallInfo(PublishedFileId_t, uint64 *, char *, uint32, uint32 *) const { return false; }
	bool DownloadItem(PublishedFileId_t Id, bool) { SteamStandIn::Downloads.push_back(Id); return true; }
};
inline TestSteamUser *SteamUser() { static TestSteamUser Value; return &Value; }
inline TestSteamUtils *SteamUtils() { static TestSteamUtils Value; return &Value; }
inline TestSteamMatchmaking *SteamMatchmaking() { static TestSteamMatchmaking Value; return &Value; }
inline TestSteamUGC *SteamUGC() { static TestSteamUGC Value; return &Value; }
inline ESteamAPIInitResult SteamAPI_InitEx(SteamErrMsg *) { return k_ESteamAPIInitResult_OK; }
inline void SteamAPI_Shutdown() { ++SteamStandIn::Shutdowns; }
inline void SteamAPI_RunCallbacks() {
	auto Replies = std::move(SteamStandIn::DownloadReplies); SteamStandIn::DownloadReplies.clear();
	for (auto &Reply : Replies) if (SteamStandIn::DownloadCallback) SteamStandIn::DownloadCallback(&Reply);
}
template <typename Owner, typename Result> class CCallback {
  public:
	CCallback(Owner *Value, void (Owner::*Method)(Result *)) { SteamStandIn::DownloadCallback = [Value, Method](Result *ResultValue) { (Value->*Method)(ResultValue); }; }
	void Unregister() { SteamStandIn::DownloadCallback = {}; }
};
