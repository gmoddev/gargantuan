#include "gargantuan/services/ApplicationService.hpp"
#include "gargantuan/runtime/ApplicationPresentation.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "../scripting/LuauTableStorage.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace gargantuan {
	int ApplicationService::GetPreferences(lua_State *L, Instance *Receiver) { return ApplicationSession::RequestCatalog(L, Receiver, WorldCatalogAction::ReadPreferences); }
	int ApplicationService::SetPreferences(lua_State *L, Instance *Receiver) { return ApplicationSession::RequestCatalog(L, Receiver, WorldCatalogAction::WritePreferences); }
	int ApplicationService::GetPlatformCapabilities(lua_State *L, Instance *Receiver) { return CreatorPlatformRuntime::GetCapabilities(L, Receiver); }
	int ApplicationService::FindPlatformLobbies(lua_State *L, Instance *Receiver) { return CreatorPlatformRuntime::Request(L, Receiver, PlatformAction::FindLobbies); }
	int ApplicationService::CreatePlatformLobby(lua_State *L, Instance *Receiver) { return CreatorPlatformRuntime::Request(L, Receiver, PlatformAction::CreateLobby); }
	int ApplicationService::JoinPlatformLobby(lua_State *L, Instance *Receiver) { return CreatorPlatformRuntime::Request(L, Receiver, PlatformAction::JoinLobby); }
	int ApplicationService::LeavePlatformLobby(lua_State *L, Instance *Receiver) { return CreatorPlatformRuntime::Request(L, Receiver, PlatformAction::LeaveLobby); }
	int ApplicationService::QueryPlatformContent(lua_State *L, Instance *Receiver) { return CreatorPlatformRuntime::Request(L, Receiver, PlatformAction::QueryContent); }
	int ApplicationService::GetSubscribedPlatformContent(lua_State *L, Instance *Receiver) { return CreatorPlatformRuntime::Request(L, Receiver, PlatformAction::Subscriptions); }
	int ApplicationService::DownloadPlatformContent(lua_State *L, Instance *Receiver) { return CreatorPlatformRuntime::Request(L, Receiver, PlatformAction::DownloadContent); }
	int ApplicationService::ReadPlatformStructure(lua_State *L, Instance *Receiver) { return CreatorPlatformRuntime::Request(L, Receiver, PlatformAction::ReadStructure); }
	namespace {
		void StringField(lua_State *L, const char *Name, const std::string &Value) {
			lua_pushlstring(L, Value.data(), Value.size()); lua_setfield(L, -2, Name);
		}
		void NumberField(lua_State *L, const char *Name, double Value) {
			lua_pushnumber(L, Value); lua_setfield(L, -2, Name);
		}
		void BoolField(lua_State *L, const char *Name, bool Value) {
			lua_pushboolean(L, Value); lua_setfield(L, -2, Name);
		}
		void PushSettings(lua_State *L, const PlayerSettings &Value) {
			lua_createtable(L, 0, 12);
			StringField(L, "WindowMode", Value.WindowMode); StringField(L, "PresentationMode", Value.PresentationMode);
			NumberField(L, "Width", Value.Width); NumberField(L, "Height", Value.Height); NumberField(L, "DisplayId", Value.DisplayId);
			BoolField(L, "Pending", Value.Pending); NumberField(L, "FrameRateLimit", Value.FrameRateLimit);
			NumberField(L, "MasterVolume", Value.MasterVolume); NumberField(L, "MenuMusicVolume", Value.MenuMusicVolume);
			NumberField(L, "GameplayMusicVolume", Value.GameplayMusicVolume); NumberField(L, "EffectsVolume", Value.EffectsVolume);
			StringField(L, "RenderQuality", Value.RenderQuality); StringField(L, "ShadowQuality", Value.ShadowQuality);
			StringField(L, "Antialiasing", Value.Antialiasing); StringField(L, "EffectiveAntialiasing", Value.EffectiveAntialiasing);
			StringField(L,"Fog",Value.Fog);
			StringField(L, "BloomQuality", Value.BloomQuality);
			StringField(L, "AmbientOcclusionQuality", Value.AmbientOcclusionQuality);
			StringField(L, "AtmosphereQuality", Value.AtmosphereQuality);
			StringField(L, "ContactShadowQuality", Value.ContactShadowQuality);
			StringField(L, "ReflectionQuality", Value.ReflectionQuality);
			StringField(L, "SurfaceVariation", Value.SurfaceVariation);
			StringField(L, "FoliageFiltering", Value.FoliageFiltering);
			StringField(L, "AutoExposure", Value.AutoExposure);
			StringField(L, "EffectiveShadowQuality", GetEffectivePlayerShadowQuality(Value)); NumberField(L, "RenderDistance", Value.RenderDistance);
			NumberField(L,"EffectiveRenderDistance",Value.EffectiveRenderDistance); NumberField(L,"RenderDistanceMaximum",Value.RenderDistanceMaximum);
			BoolField(L,"VisualDistanceAvailable",Value.VisualDistanceAvailable);
			StringField(L,"VisualDistanceMode",GetPlayerVisualDistanceModeName(Value.VisualDistanceMode));
			BoolField(L,"VisualTerrainDiagnosticsAvailable",Value.VisualTerrainDiagnosticsAvailable);
			BoolField(L,"VisualCapacityLimited",Value.VisualCapacityLimited); BoolField(L,"VisualPreparationUnsupported",Value.VisualPreparationUnsupported);
			NumberField(L,"VisualTargets",Value.VisualTargets); NumberField(L,"VisualReadyTargets",Value.VisualReadyTargets);
			NumberField(L,"VisualLeaves",Value.VisualLeaves); NumberField(L,"VisualJobs",Value.VisualJobs);
			NumberField(L,"VisualBytes",Value.VisualBytes); NumberField(L,"VisualFailures",Value.VisualFailures);
			lua_setreadonly(L, -1, true);
		}
		PlayerSettingsRuntime *GetSettingsRuntime(lua_State *L, Instance *Receiver) {
			auto *VM = ScriptEngine::Get(L);
			auto *App = VM->GetApplicationPresentation();
			return App && Receiver->GetDataModel() == VM->DataModel && App->IsCallerCurrent(*VM->DataModel) ? App->Settings : nullptr;
		}
		int SettingsFailure(lua_State *L, const std::string &Code, PlayerSettingsRuntime *Runtime = nullptr) {
			lua_createtable(L, 0, 4); BoolField(L, "Ok", false); StringField(L, "Code", Code);
			StringField(L, "Message", "The native player settings request was not applied: " + Code);
			if (Runtime) { PushSettings(L, Runtime->GetObservedSettings()); lua_setfield(L, -2, "Effective"); }
			lua_setreadonly(L, -1, true);
			return 1;
		}
	}

	int ApplicationService::GetPlayerSettingsCapabilities(lua_State *L, Instance *Receiver) {
		auto *Runtime = GetSettingsRuntime(L, Receiver);
		if (!Runtime) return SettingsFailure(L, "Unavailable");
		const auto Value = Runtime->GetCapabilities();
		lua_createtable(L, 0, 2); BoolField(L, "Ok", true);
		lua_createtable(L, 0, 11);
		BoolField(L, "Available", Value.Available); BoolField(L, "Windowed", Value.Windowed);
		BoolField(L, "Borderless", Value.Borderless); BoolField(L, "Exclusive", Value.Exclusive);
		BoolField(L, "VSync", Value.VSync); BoolField(L, "Immediate", Value.Immediate); BoolField(L, "Mailbox", Value.Mailbox);
		BoolField(L, "ShadowQuality", Value.ShadowQuality); BoolField(L, "RenderDistance", Value.RenderDistance);
		BoolField(L, "RenderQuality", Value.RenderQuality);
		BoolField(L, "Antialiasing", Value.Antialiasing);
		BoolField(L,"Fog",Value.Fog);
		BoolField(L, "RenderingEffects", Value.RenderingEffects);
		lua_createtable(L, static_cast<int>(Value.Displays.size()), 0);
		int Index = 0;
		for (const auto &Display : Value.Displays) {
			lua_createtable(L, 0, 5); NumberField(L, "Id", Display.Id); StringField(L, "Name", Display.Name);
			NumberField(L, "Width", Display.Width); NumberField(L, "Height", Display.Height); NumberField(L, "RefreshRate", Display.RefreshRate);
			lua_setreadonly(L, -1, true); lua_rawseti(L, -2, ++Index);
		}
		lua_setreadonly(L, -1, true); lua_setfield(L, -2, "Displays");
		lua_setreadonly(L, -1, true); lua_setfield(L, -2, "Value");
		lua_setreadonly(L, -1, true);
		return 1;
	}

	int ApplicationService::GetPlayerSettings(lua_State *L, Instance *Receiver) {
		auto *Runtime = GetSettingsRuntime(L, Receiver);
		if (!Runtime) return SettingsFailure(L, "Unavailable");
		lua_createtable(L, 0, 3); BoolField(L, "Ok", true);
		PushSettings(L, Runtime->GetObservedSettings()); lua_setfield(L, -2, "Value");
		const auto &Timing = Runtime->Timing;
		lua_createtable(L, 0, 7);
		NumberField(L, "FrameIntervalNanoseconds", static_cast<double>(Timing.FrameIntervalNanoseconds));
		NumberField(L, "CpuWorkNanoseconds", static_cast<double>(Timing.CpuWorkNanoseconds));
		NumberField(L, "SimulationNanoseconds", static_cast<double>(Timing.SimulationNanoseconds));
		NumberField(L, "PresentationWaitNanoseconds", static_cast<double>(Timing.PresentationWaitNanoseconds));
		NumberField(L, "PacingWaitNanoseconds", static_cast<double>(Timing.PacingWaitNanoseconds));
		NumberField(L, "SimulationSteps", Timing.SimulationSteps); BoolField(L, "GpuMeasurementAvailable", false);
		lua_setreadonly(L, -1, true); lua_setfield(L, -2, "Timing");
		lua_setreadonly(L, -1, true);
		return 1;
	}

	int ApplicationService::SetPlayerSettings(lua_State *L, Instance *Receiver) {
		auto *Runtime = GetSettingsRuntime(L, Receiver);
		if (!Runtime) return SettingsFailure(L, "Unavailable");
		if (ScriptEngine::Get(L)->GetApplicationPresentation()->IsClosing()) return SettingsFailure(L, "WrongState", Runtime);
		if (lua_type(L, 2) != LUA_TTABLE) return SettingsFailure(L, "InvalidOptions", Runtime);
		if (LuauTableStorageSlots(lua_topointer(L, 2)) > 64) return SettingsFailure(L, "InvalidOptions", Runtime);
		auto Value = Runtime->GetSettings();
		constexpr std::array<std::string_view, 23> Names{"WindowMode", "Width", "Height", "DisplayId", "PresentationMode", "FrameRateLimit", "MasterVolume", "MenuMusicVolume", "GameplayMusicVolume", "EffectsVolume", "ShadowQuality", "RenderQuality", "RenderDistance", "Antialiasing", "Fog", "BloomQuality", "AmbientOcclusionQuality", "AtmosphereQuality", "ContactShadowQuality", "ReflectionQuality", "AutoExposure", "SurfaceVariation", "FoliageFiltering"};
		lua_pushnil(L);
		while (lua_next(L, 2)) {
			if (lua_type(L, -2) != LUA_TSTRING) { lua_pop(L, 2); return SettingsFailure(L, "UnknownOption", Runtime); }
			std::size_t KeyLength = 0;
			const auto *KeyBytes = lua_tolstring(L, -2, &KeyLength);
			const std::string_view Key(KeyBytes, KeyLength);
			if (std::ranges::find(Names, Key) == Names.end()) { lua_pop(L, 2); return SettingsFailure(L, "UnknownOption", Runtime); }
			if (Key == "WindowMode" || Key == "PresentationMode" || Key == "ShadowQuality" || Key == "RenderQuality" || Key == "Antialiasing" || Key == "Fog" || Key == "BloomQuality" || Key == "AmbientOcclusionQuality" || Key == "AtmosphereQuality" || Key == "ContactShadowQuality" || Key == "ReflectionQuality" || Key == "AutoExposure" || Key == "SurfaceVariation" || Key == "FoliageFiltering") {
				if (lua_type(L, -1) != LUA_TSTRING || lua_objlen(L, -1) > 16) { lua_pop(L, 2); return SettingsFailure(L, "InvalidOptions", Runtime); }
				std::size_t Length = 0;
				const auto *Bytes = lua_tolstring(L, -1, &Length);
				auto &Target = Key == "WindowMode" ? Value.WindowMode : Key == "PresentationMode" ? Value.PresentationMode :
					Key == "ShadowQuality" ? Value.ShadowQuality : Key == "Antialiasing" ? Value.Antialiasing : Key == "Fog" ? Value.Fog :
					Key == "BloomQuality" ? Value.BloomQuality : Key == "AmbientOcclusionQuality" ? Value.AmbientOcclusionQuality :
					Key == "AtmosphereQuality" ? Value.AtmosphereQuality : Key == "ContactShadowQuality" ? Value.ContactShadowQuality :
					Key == "ReflectionQuality" ? Value.ReflectionQuality : Key == "AutoExposure" ? Value.AutoExposure :
					Key == "SurfaceVariation" ? Value.SurfaceVariation : Key == "FoliageFiltering" ? Value.FoliageFiltering : Value.RenderQuality;
				Target.assign(Bytes, Length);
			} else {
				if (lua_type(L, -1) != LUA_TNUMBER) { lua_pop(L, 2); return SettingsFailure(L, "InvalidOptions", Runtime); }
				const auto Number = lua_tonumber(L, -1);
				if (!std::isfinite(Number) || Number < 0) { lua_pop(L, 2); return SettingsFailure(L, "InvalidOptions", Runtime); }
				if (Key == "MasterVolume") Value.MasterVolume = Number;
				else if (Key == "MenuMusicVolume") Value.MenuMusicVolume = Number;
				else if (Key == "GameplayMusicVolume") Value.GameplayMusicVolume = Number;
				else if (Key == "EffectsVolume") Value.EffectsVolume = Number;
				else if (Key == "RenderDistance") Value.RenderDistance = Number;
				else {
					if (std::floor(Number) != Number || Number > std::numeric_limits<std::uint32_t>::max()) { lua_pop(L, 2); return SettingsFailure(L, "InvalidOptions", Runtime); }
					const auto Integer = static_cast<std::uint32_t>(Number);
					if (Key == "Width") Value.Width = Integer;
					else if (Key == "Height") Value.Height = Integer;
					else if (Key == "DisplayId") Value.DisplayId = Integer;
					else Value.FrameRateLimit = Integer;
				}
			}
			lua_pop(L, 1);
		}
		const auto Failure = Runtime->Apply(Value);
		if (!Failure.empty()) return SettingsFailure(L, Failure, Runtime);
		lua_createtable(L, 0, 2); BoolField(L, "Ok", true); PushSettings(L, Runtime->GetObservedSettings()); lua_setfield(L, -2, "Value");
		lua_setreadonly(L, -1, true);
		return 1;
	}
	int ApplicationService::GetState(lua_State *L, Instance *Receiver) {
		auto *VM = ScriptEngine::Get(L);
		const auto *App = VM->GetApplicationPresentation();
		if (App && Receiver->GetDataModel() == VM->DataModel && App->IsCallerCurrent(*VM->DataModel)) lua_pushstring(L, App->GetState());
		else lua_pushnil(L);
		return 1;
	}

	int ApplicationService::Quit(lua_State *L, Instance *Receiver) {
		auto *VM = ScriptEngine::Get(L);
		auto *App = VM->GetApplicationPresentation();
		const bool Authorized = App && Receiver->GetDataModel() == VM->DataModel && App->IsCallerCurrent(*VM->DataModel);
		lua_createtable(L, 0, 3);
		lua_pushboolean(L, Authorized);
		lua_setfield(L, -2, "Ok");
		if (Authorized) {
			App->QuitRequested = true;
			lua_pushboolean(L, true);
			lua_setfield(L, -2, "Value");
		} else {
			lua_pushliteral(L, "NotAuthorized"); lua_setfield(L, -2, "Code");
			lua_pushliteral(L, "The local application owns shutdown."); lua_setfield(L, -2, "Message");
		}
		lua_setreadonly(L, -1, true);
		return 1;
	}
}
