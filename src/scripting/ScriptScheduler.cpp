// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/Log.hpp"
#include "gargantuan/blockgrid/RuntimeHandles.hpp"
#include "gargantuan/classes/PlayerGui.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/gui/PlayerGuiScope.hpp"
#include "gargantuan/persistence/PersistenceRuntime.hpp"
#include "gargantuan/reactive/ReactiveRuntime.hpp"
#include "gargantuan/runtime/ServicePolicy.hpp"
#include "gargantuan/scripting/ComputeRuntime.hpp"

#include <vector>

namespace gargantuan {
	namespace {
		struct TurnScope {
			bool &Active;
			explicit TurnScope(bool &Flag) : Active(Flag) { Active = true; }
			~TurnScope() { Active = false; }
		};
	}

	void ThreadEngine::Step() {
		if (Stopping || Stepping) return;
		auto *VM = ScriptEngine::Get(L);
		if (VM->GetPausedRootLine()) return;
		[[maybe_unused]] auto KeepAlive = VM->weak_from_this().lock();
		const TurnScope Turn(Stepping);
		DispatchReadyTasks();
	}

	void ScriptEngine::Step() {
		if (Stopping || Threads.Stepping) return;
		// Pin the VM across teardown. Neither scheduler entry point may open a
		// second allowance while completions, roots or effects are being served.
		[[maybe_unused]] auto KeepAlive = weak_from_this().lock();
		const TurnScope Turn(Threads.Stepping);
		if (BlockGridHandles) {
			BlockGridHandles->Prune();
			if (BlockGridHandles->Handles.empty()) BlockGridHandles.reset();
		}
		if (Stopping || GetPausedRootLine()) return;
		if (Persistence) Persistence->Pump();
		if (Stopping) return;
		if (Compute) Compute->Pump();
		if (Stopping) return;
		Threads.DispatchReadyTasks();
		if (Stopping) return;
		PruneExpiredManagedScripts();
		DispatchQueuedScripts();
		if (Reactivity && !Stopping && !GetPausedRootLine()) Reactivity->Flush();
	}

	void ScriptEngine::DispatchQueuedScripts() {
		// Script callbacks may add or remove queue entries, including the running
		// Script. Snapshot owners for this pass and admit new entries next Step.
		const std::vector<std::shared_ptr<Script>> Pending(ScriptQueue.begin(), ScriptQueue.end());
		for (const auto &script : Pending) {
			if (Stopping) return;
			if (!ScriptQueue.contains(script)) continue;
			if (!CanRunScript(*script)) {
				ScriptQueue.erase(script);
				continue;
			}
			TrackManagedScript(script);
			int FailureLine = 0;
			const auto Debug = RootDebug && RootDebug->Target.lock() == script;
			auto Turn = Debug ? std::move(RootDebug) : std::nullopt;
			if (Debug) RootDebug.reset();
			if (Turn) Turn->Security = script->GetRunContext() == Enums::RunContext::Client
				? ScriptSecurityContext::ClientRuntime() : ScriptSecurityContext::ServerRuntime();
			auto status = script->Step(L, ObserveScriptFailure && script->WasSourceIdLoaded() ? &FailureLine : nullptr,
				Turn ? &Turn->Budget : nullptr, Turn ? &Turn->Line : nullptr);
			if (Stopping) return;
			if (Turn && status == ScriptStatus::DebugPaused) {
				RootDebug = std::move(Turn);
				ScriptQueue.erase(script);
				return;
			}

			switch (status) {
			case ScriptStatus::Error:
				ReportScriptFailure(*script, FailureLine);
				[[fallthrough]];

			case ScriptStatus::Finished:
				if (status == ScriptStatus::Finished && RuntimeDiagnostic)
					EmitRuntimeDiagnostic("Information", "[" + script->GetScriptDiagnosticName() + "] completed");
			case ScriptStatus::Disabled:
			case ScriptStatus::Yielded:
			case ScriptStatus::Running:
				ScriptQueue.erase(script);
				break;

			default:
				break;
			}
		}
	}

	bool ScriptEngine::CanRunScript(const Script &ScriptValue) const {
		if (GetInstanceServicePolicy(ScriptValue) == SchemaServicePolicy::Replicated ||
			IsStarterGuiTemplate(ScriptValue)) return false;
		if (const auto Gui = FindPlayerGuiScope(ScriptValue))
			return Mode != RuntimeMode::NetworkServer && IsLocalPlayerGui(*Gui) &&
				IsClientPlayerGuiSource(ScriptValue) && ScriptValue.HasExecutableCode();
		if (Mode == RuntimeMode::Offline) return true;
		if (Mode == RuntimeMode::NetworkClient) return ScriptValue.GetRunContext() == Enums::RunContext::Client;
		return ScriptValue.GetRunContext() != Enums::RunContext::Client;
	}

	void ScriptEngine::RunBootstrapScript(const std::shared_ptr<Script> &ScriptValue) {
		[[maybe_unused]] auto KeepAlive = weak_from_this().lock();
		if (Stopping) return;
		if (!ScriptValue || ScriptValue->GetDestroyed() || ScriptValue->IsDestroying() || !CanRunScript(*ScriptValue))
			return;
		TrackManagedScript(ScriptValue);
		const auto Status = ScriptValue->Step(L);
		if (Stopping) return;
		if (Status == ScriptStatus::Error) {
			const auto DiagnosticName = ScriptValue->GetScriptDiagnosticName();
			LOG_CRITICAL(
				Lua, "[Runtime:Luau] [%s] %s", DiagnosticName.c_str(), ScriptValue->ErrorMessage.c_str()
			);
			if (RuntimeDiagnostic)
				EmitRuntimeDiagnostic("Error", "[" + DiagnosticName + "] " + ScriptValue->ErrorMessage);
		} else if (Status == ScriptStatus::Finished && RuntimeDiagnostic)
			EmitRuntimeDiagnostic("Information", "[" + ScriptValue->GetFullName() + "] completed");
		ScriptQueue.erase(ScriptValue);
	}
} // namespace gargantuan
