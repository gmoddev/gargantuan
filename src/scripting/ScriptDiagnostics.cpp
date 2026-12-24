// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/Log.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/scripting/UserdataTag.hpp"
#include "DiagnosticText.hpp"

#include <SDL3/SDL_log.h>
#include <magic_enum/magic_enum.hpp>
#include <stdexcept>

namespace gargantuan {
	void ScriptEngine::DumpStack(lua_State *L) {
		int stackSize = lua_gettop(L);

		SDL_Log("Dumping Lua stack of %d values", stackSize);

		for (int i = stackSize; i >= 1; --i) {
			int type = lua_type(L, i);

			switch (type) {
			case LUA_TNIL:
				SDL_Log("[%d] Nil", i);
				break;
			case LUA_TBOOLEAN:
				SDL_Log("[%d] Boolean: %s", i, lua_toboolean(L, i) ? "true" : "false");
				break;
			case LUA_TNUMBER:
				SDL_Log("[%d] Number: %g", i, lua_tonumber(L, i));
				break;
			case LUA_TSTRING:
				SDL_Log("[%d] String: %s", i, lua_tostring(L, i));
				break;
			case LUA_TTABLE:
				SDL_Log("[%d] Table", i);
				break;
			case LUA_TFUNCTION:
				SDL_Log("[%d] Function", i);
				break;
			case LUA_TUSERDATA: {
				auto tag = lua_userdatatag(L, i);
				if (tag != -1 || tag != (int)UserdataTag::Invalid) {
					auto tagName = magic_enum::enum_name((UserdataTag)tag);
					SDL_Log("[%d] Userdata (%d)%s", i, tag, tagName.data());
				} else {
					SDL_Log("[%d] Userdata (Not tagged)", i);
				}
				break;
			}
			case LUA_TTHREAD:
				SDL_Log("[%d] Thread", i);
				break;
			case LUA_TLIGHTUSERDATA:
				SDL_Log("[%d] Light Userdata", i);
				break;
			default:
				SDL_Log("[%d] Unknown", i);
				break;
			}
		}
	}

	void ScriptEngine::EmitRuntimeDiagnostic(std::string Severity, std::string Message) const noexcept {
		try {
			if (!RuntimeDiagnostic) return;
			if (Message.size() > 2'048 || !IsValidProtocolUtf8(Message))
				Message = BoundedDiagnosticText(Message, 2'048);
			RuntimeDiagnostic(std::move(Severity), std::move(Message));
		} catch (...) {
			LOG_ERROR(Lua, "[Runtime:Diagnostics] Host diagnostic callback failed");
		}
	}

	void ScriptEngine::SetScriptFailureObserver(std::function<void(const Script &, int, std::string)> Observer) {
		ObserveScriptFailure = std::move(Observer);
	}

	bool ScriptEngine::ArmRootScriptDebug(const std::shared_ptr<Script> &Target) {
		if (Stopping || RootDebug || Mode != RuntimeMode::Offline || !Target ||
			!Target->ShouldStep() || !ScriptQueue.contains(Target) || !CanRunScript(*Target) ||
			GameplayExecutionBudget <= std::chrono::milliseconds::zero()) return false;
		RootDebug.emplace(RootDebugState{Target,
			{EffectiveGameplayDeadline(GameplayExecutionBudget, Mode)}, {}});
		return true;
	}

	int ScriptEngine::GetPausedRootLine() const {
		return RootDebug ? RootDebug->Line : 0;
	}

	bool ScriptEngine::HasRootDebugBudget() const {
		return RootDebug && RootDebug->Budget.Remaining > std::chrono::steady_clock::duration::zero();
	}

	void ScriptEngine::ReportScriptFailure(Script &Failed, int FailureLine) {
		const auto DiagnosticName = Failed.GetScriptDiagnosticName();
		LOG_CRITICAL(Lua, "[Runtime:Luau] [%s] %s", DiagnosticName.c_str(), Failed.ErrorMessage.c_str());
		if (!RuntimeDiagnostic) return;
		auto Message = "[" + DiagnosticName + "] " + Failed.ErrorMessage;
		if (FailureLine > 0 && ObserveScriptFailure) {
			try {
				if (Message.size() > 2'048 || !IsValidProtocolUtf8(Message))
					Message = BoundedDiagnosticText(Message, 2'048);
				ObserveScriptFailure(Failed, FailureLine, Message);
				return;
			} catch (...) {
				LOG_ERROR(Lua, "[Runtime:Diagnostics] Script failure observer failed");
			}
		}
		EmitRuntimeDiagnostic("Error", std::move(Message));
	}

	void ScriptEngine::ResumeRootScriptDebug(bool Step) {
		[[maybe_unused]] auto KeepAlive = weak_from_this().lock();
		if (!GetPausedRootLine() || !HasRootDebugBudget()) throw std::logic_error("[Editor:PlayDebugger] No resumable debug budget");
		auto Owner = RootDebug->Target.lock();
		if (!Owner) throw std::logic_error("[Editor:PlayDebugger] Suspended Script retired");
		// Engine destruction during the Script can clear RootDebug. Keep this turn's
		// budget and permission values local through the VM unwind.
		auto Turn = std::move(*RootDebug);
		RootDebug.reset();
		int FailureLine = 0;
		const auto Status = Owner->ResumeDebug(L, Turn.Security, Turn.Budget, Step ? &Turn.Line : nullptr, &FailureLine);
		if (Stopping) return;
		if (Status == ScriptStatus::DebugPaused) RootDebug.emplace(std::move(Turn));
		else if (Status == ScriptStatus::Error) ReportScriptFailure(*Owner, FailureLine);
	}
} // namespace gargantuan
