// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/runtime/CreatorPlatformRuntime.hpp"
#include "gargantuan/runtime/ApplicationPresentation.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/filesystem/ProjectIdentity.hpp"
#include "../scripting/LuauTableStorage.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace gargantuan {
	namespace {
		void Text(lua_State *L, const char *Name, std::string_view Value) { lua_pushlstring(L, Value.data(), Value.size()); lua_setfield(L, -2, Name); }
		void Number(lua_State *L, const char *Name, double Value) { lua_pushnumber(L, Value); lua_setfield(L, -2, Name); }
		void Boolean(lua_State *L, const char *Name, bool Value) { lua_pushboolean(L, Value); lua_setfield(L, -2, Name); }
		int PushResult(lua_State *L, const PlatformResult &Result, bool SessionPage) {
			lua_createtable(L, 0, 3); Boolean(L, "Ok", Result.Succeeded());
			if (!Result.Succeeded()) { Text(L, "Code", Result.Code); Text(L, "Message", Result.Message); }
			else {
				lua_createtable(L, 0, 4);
				if (!Result.LobbyId.empty()) Text(L, "LobbyId", Result.LobbyId);
				lua_createtable(L, static_cast<int>(Result.Lobbies.size()), 0);
				int Index = 0;
				for (const auto &Lobby : Result.Lobbies) {
					lua_createtable(L, 0, 6); Text(L, "Id", Lobby.Id); Text(L, "Name", Lobby.Name);
					if (!SessionPage) {
						Text(L, "SessionId", Lobby.SessionId); Text(L, "OwnerId", Lobby.OwnerId);
						Number(L, "Members", Lobby.Members); Number(L, "Capacity", Lobby.Capacity);
					}
					lua_setreadonly(L, -1, true); lua_rawseti(L, -2, ++Index);
				}
				lua_setreadonly(L, -1, true); lua_setfield(L, -2, SessionPage ? "Items" : "Lobbies");
				if (!SessionPage) {
					lua_createtable(L, static_cast<int>(Result.Items.size()), 0); Index = 0;
					for (const auto &Item : Result.Items) {
						lua_createtable(L, 0, 8); Text(L, "Id", Item.Id); Text(L, "Name", Item.Name);
						Boolean(L, "Subscribed", Item.Subscribed); Boolean(L, "Installed", Item.Installed);
						Boolean(L, "NeedsUpdate", Item.NeedsUpdate); Boolean(L, "Downloading", Item.Downloading);
						Number(L, "DownloadedBytes", static_cast<double>(Item.DownloadedBytes)); Number(L, "TotalBytes", static_cast<double>(Item.TotalBytes));
						lua_setreadonly(L, -1, true); lua_rawseti(L, -2, ++Index);
					}
					lua_setreadonly(L, -1, true); lua_setfield(L, -2, "Items");
					if (Result.NextPage) Number(L, "NextPage", Result.NextPage);
					if (Result.Structure) {
						const auto &Structure = *Result.Structure;
						lua_createtable(L, 0, 5); Text(L, "ContentId", Structure.ContentId); Text(L, "ProjectId", Structure.ProjectId);
						Number(L, "Version", Structure.Version); Number(L, "SchemaVersion", Structure.SchemaVersion);
						lua_createtable(L, static_cast<int>(Structure.Cells.size()), 0); Index = 0;
						for (const auto &Cell : Structure.Cells) {
							lua_createtable(L, 0, 5); Number(L, "X", Cell.X); Number(L, "Y", Cell.Y); Number(L, "Z", Cell.Z);
							Number(L, "Rotation", Cell.Rotation); Text(L, "Block", Cell.Block);
							lua_setreadonly(L, -1, true); lua_rawseti(L, -2, ++Index);
						}
						lua_setreadonly(L, -1, true); lua_setfield(L, -2, "Cells");
						lua_setreadonly(L, -1, true); lua_setfield(L, -2, "Structure");
					}
				}
				lua_setreadonly(L, -1, true); lua_setfield(L, -2, "Value");
			}
			lua_setreadonly(L, -1, true); return 1;
		}
		class Completion final : public BaseSignal {
		  public:
			bool SessionPage = false;
			Enums::SignalType GetSignalType() override { return Enums::SignalType::Engine; }
			int LPushArgument(lua_State *L, std::any Value) override { return PushResult(L, std::any_cast<const PlatformResult &>(Value), SessionPage); }
		};
		class Progress final : public BaseSignal {
		  public:
			Enums::SignalType GetSignalType() override { return Enums::SignalType::Engine; }
			int LPushArgument(lua_State *L, std::any) override { lua_createtable(L, 0, 1); Text(L, "Phase", "Ready"); lua_setreadonly(L, -1, true); return 1; }
		};
		struct Operation {
			std::shared_ptr<PlatformOperation> Native;
			std::shared_ptr<Completion> Completed = std::make_shared<Completion>();
			std::shared_ptr<Progress> ProgressChanged = std::make_shared<Progress>();
			ObjectId Owner; std::uint64_t Generation = 0;
			PlatformAction Action = PlatformAction::FindLobbies;
			bool SessionPage = false;
			using Reference = std::shared_ptr<Operation>;
			static Operation &Bound(lua_State *L) { return **static_cast<Reference *>(lua_touserdata(L, lua_upvalueindex(1))); }
			static int Push(lua_State *L, Reference Value) {
				lua_createtable(L, 0, 5);
				StackValue<std::shared_ptr<Completion>>::Push(L, Value->Completed); lua_setfield(L, -2, "Completed");
				StackValue<std::shared_ptr<Progress>>::Push(L, Value->ProgressChanged); lua_setfield(L, -2, "ProgressChanged");
				new (lua_newuserdatadtor(L, sizeof(Reference), [](void *Data) { std::destroy_at(static_cast<Reference *>(Data)); })) Reference(std::move(Value));
				const auto Method = [&](const char *Name, lua_CFunction Callback) { lua_pushvalue(L, -1); lua_pushcclosure(L, Callback, Name, 1); lua_setfield(L, -3, Name); };
				Method("Await", [](lua_State *L) { auto &Op = Bound(L); return Op.Native->Result ? PushResult(L, *Op.Native->Result, Op.SessionPage) : BaseSignal::LWait(L, Op.Completed.get()); });
				Method("GetResult", [](lua_State *L) { auto &Op = Bound(L); if (Op.Native->Result) return PushResult(L, *Op.Native->Result, Op.SessionPage); lua_pushnil(L); return 1; });
				Method("GetState", [](lua_State *L) { const auto &Op = Bound(L); lua_pushstring(L, !Op.Native->Result ? "Pending" : Op.Native->Result->Succeeded() ? "Succeeded" : Op.Native->Result->Code == "Cancelled" ? "Cancelled" : "Failed"); return 1; });
				Method("GetProgress", [](lua_State *L) { const auto &Op = Bound(L); if (Op.Native->Result && !Op.Native->Result->Succeeded()) lua_pushnil(L); else { lua_createtable(L, 0, 1); Text(L, "Phase", Op.Native->Result ? "Ready" : "Discovering"); lua_setreadonly(L, -1, true); } return 1; });
				Method("Cancel", [](lua_State *L) { auto &Op = Bound(L); const bool Allowed = !Op.Native->Result && !Op.Native->CancelRequested; if (Allowed) Op.Native->CancelRequested = true; lua_pushboolean(L, Allowed); return 1; });
				lua_pop(L, 1); lua_setreadonly(L, -1, true); return 1;
			}
		};
		ApplicationPresentation *Caller(lua_State *L, Instance *Receiver) {
			auto *VM = ScriptEngine::Get(L); auto *App = VM->GetApplicationPresentation();
			return App && Receiver->GetDataModel() == VM->DataModel && App->IsCallerCurrent(*VM->DataModel) ? App : nullptr;
		}
	}
	struct CreatorPlatformRuntime::State {
		std::shared_ptr<ICreatorPlatformProvider> Provider;
		std::vector<std::shared_ptr<Operation>> Pending;
		bool Stopped = false;
	};
	CreatorPlatformRuntime::CreatorPlatformRuntime(std::shared_ptr<ICreatorPlatformProvider> Provider) : Runtime(std::make_unique<State>()) {
		Runtime->Provider = Provider ? std::move(Provider) : MakeNoneCreatorPlatform();
	}
	CreatorPlatformRuntime::~CreatorPlatformRuntime() { Stop(); }
	CreatorPlatformCapabilities CreatorPlatformRuntime::GetCapabilities() const { return Runtime->Provider->GetCapabilities(); }
	std::shared_ptr<PlatformOperation> CreatorPlatformRuntime::Submit(PlatformAction Action, const PlatformRequest &Options) {
		if (Runtime->Stopped) {
			auto Op = std::make_shared<PlatformOperation>();
			Op->Result = PlatformResult{"Retired", "The platform runtime stopped."};
			return Op;
		}
		return Runtime->Provider->Submit(Action, Options);
	}
	void CreatorPlatformRuntime::Pump(ApplicationPresentation &App) {
		if (Runtime->Stopped) return;
		Runtime->Provider->Pump();
		auto Work = std::exchange(Runtime->Pending, {});
		for (const auto &Op : Work) {
			if (!App.IsOwnerCurrent(Op->Owner, Op->Generation)) {
				if (Op->Native->Result && Op->Native->Result->Succeeded() &&
					(Op->Action == PlatformAction::CreateLobby || Op->Action == PlatformAction::JoinLobby))
					(void)Runtime->Provider->Submit(PlatformAction::LeaveLobby, {});
				Op->Native->CancelRequested = true;
				Op->Native->Result = PlatformResult{"Retired", "The application controller retired."};
			}
			if (!Op->Native->Result) { Runtime->Pending.push_back(Op); continue; }
			if (Op->SessionPage && Op->Native->Result->Succeeded()) {
				auto &Rows = Op->Native->Result->Lobbies;
				std::vector<PlatformLobby> Admitted;
				for (const auto &Lobby : Rows) {
					if (const auto *Listing = App.Sessions.GetListing(Lobby.SessionId))
						if (std::ranges::none_of(Admitted, [&](const auto &Item) { return Item.Id == Listing->Id; }))
							Admitted.push_back({Listing->Id, Listing->Name});
				}
				Rows = std::move(Admitted);
			}
			if (Op->Native->Result->Succeeded()) Op->ProgressChanged->Fire(std::monostate{});
			Op->ProgressChanged->DisconnectAll(); Op->Completed->Fire(*Op->Native->Result); Op->Completed->DisconnectAll();
		}
	}
	void CreatorPlatformRuntime::Stop() {
		if (Runtime->Stopped) return;
		Runtime->Stopped = true; Runtime->Provider->Stop();
		for (const auto &Op : std::exchange(Runtime->Pending, {})) {
			Op->Native->CancelRequested = true; Op->Native->Result = PlatformResult{"Retired", "The platform runtime stopped."};
			Op->ProgressChanged->DisconnectAll();
			Op->Completed->Fire(*Op->Native->Result); Op->Completed->DisconnectAll();
		}
	}
	int CreatorPlatformRuntime::GetCapabilities(lua_State *L, Instance *Receiver) {
		const auto *App = Caller(L, Receiver);
		const auto Value = App ? App->Platform.GetCapabilities() : CreatorPlatformCapabilities{};
		lua_createtable(L, 0, 12); Text(L, "Provider", Value.Provider); Text(L, "ApplicationId", Value.ApplicationId);
		Boolean(L, "Available", Value.Available); Text(L, "Error", App ? Value.Error : "NotAuthorized");
		Boolean(L, "Lobbies", Value.Lobbies); Boolean(L, "Content", Value.Content); Boolean(L, "StructureData", Value.StructureData);
		Boolean(L, "TrustedSessionBroker", Value.TrustedSessionBroker);
		for (const auto *Name : {"IdentityTickets", "Entitlements", "Achievements", "Statistics", "CloudSaves", "WorkshopPublishing", "Invitations", "Overlay"}) Boolean(L, Name, false);
		lua_setreadonly(L, -1, true); return 1;
	}
	int CreatorPlatformRuntime::Request(lua_State *L, Instance *Receiver, PlatformAction Action, bool SessionPage) {
		auto Op = std::make_shared<Operation>(); Op->Native = std::make_shared<PlatformOperation>(); Op->Action = Action; Op->SessionPage = SessionPage; Op->Completed->SessionPage = SessionPage;
		auto *App = Caller(L, Receiver);
		const auto Fail = [&](const char *Code) { Op->Native->Result = PlatformResult{Code, "The application platform request was not admitted."}; return Operation::Push(L, Op); };
		if (!App) return Fail("NotAuthorized");
		if (App->IsClosing() || App->Platform.Runtime->Stopped) return Fail("WrongState");
		if (Action != PlatformAction::LeaveLobby && App->Platform.Runtime->Pending.size() >= 16) return Fail("Busy");
		PlatformRequest Options;
		const auto ReadText = [&](int Index, std::string &Output, std::size_t Limit) {
			if (lua_type(L, Index) != LUA_TSTRING || lua_objlen(L, Index) > Limit) return false;
			std::size_t Size = 0; const auto *Bytes = lua_tolstring(L, Index, &Size); Output.assign(Bytes, Size); return true;
		};
		if (SessionPage) {
			if (lua_gettop(L) > 3 || !lua_isnoneornil(L, 3)) return Fail("InvalidOptions"); // one bounded SDK page
			if (!App->Platform.GetCapabilities().TrustedSessionBroker) return Fail("BrokerUnavailable");
		} else if (Action == PlatformAction::JoinLobby || Action == PlatformAction::DownloadContent || Action == PlatformAction::ReadStructure) {
			if (lua_gettop(L) != 2 || !ReadText(2, Options.Id, 20) || !IsPlatformNumericId(Options.Id)) return Fail("InvalidOptions");
		} else if (Action == PlatformAction::CreateLobby) {
			if (lua_gettop(L) != 2 || !lua_istable(L, 2)) return Fail("InvalidOptions");
			if (LuauTableStorageSlots(lua_topointer(L, 2)) > 64) return Fail("InvalidOptions");
			lua_pushnil(L);
			while (lua_next(L, 2)) {
				std::string Key; if (!ReadText(-2, Key, 16)) { lua_pop(L, 2); return Fail("InvalidOptions"); }
				bool Valid = false;
				if (Key == "Name") Valid = ReadText(-1, Options.Name, 100);
				else if (Key == "SessionId") Valid = ReadText(-1, Options.SessionId, 32) && ProjectId::Parse(Options.SessionId).has_value();
				else if (Key == "Capacity" && lua_type(L, -1) == LUA_TNUMBER) { const auto Value = lua_tonumber(L, -1); Valid = Value >= 2 && Value <= 8 && Value == static_cast<unsigned>(Value); if (Valid) Options.Capacity = static_cast<unsigned>(Value); }
				lua_pop(L, 1); if (!Valid) { lua_pop(L, 1); return Fail("InvalidOptions"); }
			}
			if (Options.Name.empty() || Options.SessionId.empty()) return Fail("InvalidOptions");
		} else if (Action == PlatformAction::QueryContent) {
			if (lua_gettop(L) > 2) return Fail("InvalidOptions");
			if (!lua_isnoneornil(L, 2)) { if (lua_type(L, 2) != LUA_TNUMBER) return Fail("InvalidOptions"); const auto Value = lua_tonumber(L, 2); if (!std::isfinite(Value) || Value < 1 || Value > 1000 || Value != static_cast<unsigned>(Value)) return Fail("InvalidOptions"); Options.Page = static_cast<unsigned>(Value); }
		} else if (lua_gettop(L) != 1) return Fail("InvalidOptions");
		const auto &Owner = GetCurrentScriptSecurityContext(); Op->Owner = Owner.IssuingScript; Op->Generation = Owner.ExecutionGeneration;
		Op->Native = App->Platform.Submit(Action, Options);
		if (!Op->Native->Result) {
			if (App->Platform.Runtime->Pending.size() >= 16) {
				// Only leave may bypass admission to attempt synchronous cleanup.
				// A different provider returning asynchronous work still cannot grow
				// the creator waiter queue. Cancellation does not imply rollback.
				Op->Native->CancelRequested = true;
				Op->Native->Result = PlatformResult{"Busy", "Asynchronous platform cleanup has no waiter capacity; native cleanup may continue."};
			} else App->Platform.Runtime->Pending.push_back(Op);
		}
		return Operation::Push(L, Op);
	}
}
