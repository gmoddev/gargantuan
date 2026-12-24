#include "gargantuan/scripting/ThreadEngine.hpp"
#include "gargantuan/scripting/ExecutionBudget.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/Log.hpp"
#include "DiagnosticText.hpp"

#include <SDL3/SDL_log.h>
#include <lua.h>
#include <stdexcept>
#include <utility>

namespace gargantuan {
	ThreadEngine::ThreadEngine(lua_State *mainState, TaskQueueLimits Profile) : L(mainState), Limits(Profile) {
		Limits.Validate();
	}

	int ThreadEngine::TakeThreadReference(lua_State *thread) {
		if (!lua_checkstack(thread, 1)) throw std::length_error("[Runtime:Task] Cannot retain thread reference");
		lua_pushthread(thread);
		try {
			const int Reference = lua_ref(thread, -1);
			lua_pop(thread, 1);
			return Reference;
		} catch (...) {
			lua_pop(thread, 1);
			throw;
		}
	}

	void ThreadEngine::ResumeThread(lua_State *thread, int threadReference, int argumentCount) {
		// Immediate task.spawn can run outside a scheduler turn.
		auto *VM = ScriptEngine::Get(L);
		[[maybe_unused]] auto KeepAlive = VM->weak_from_this().lock();
		ResumeThreadWithContext(*VM, thread, threadReference, argumentCount, GetCurrentScriptSecurityContext());
	}

	void ThreadEngine::ResumeThreadWithContext(
		ScriptEngine &VM,
		lua_State *thread,
		int threadReference,
		int argumentCount,
		ScriptSecurityContext securityContext
	) {
		if (Stopping) {
			lua_unref(L, threadReference);
			return;
		}
		ScriptSecurityScope SecurityScope(std::move(securityContext));
		const int PreResumeStatus = lua_costatus(L, thread);
		int status = ResumeGameplay(thread, L, argumentCount);
		VM.CompleteManagedScriptThreadResume(thread, status, PreResumeStatus);
		switch (status) {
		case LUA_OK:
		case LUA_YIELD:
			break;

		default: {
			size_t Length = 0;
			const char *Detail = lua_tolstring(thread, -1, &Length);
			std::string Message = "[Runtime:Task] ";
			Message += Detail ? BoundedDiagnosticText({Detail, Length}, 1024) : "Task failed";
			LOG_ERROR(Lua, "%s", Message.c_str());
			VM.EmitRuntimeDiagnostic("Error", std::move(Message));
			break;
		}
		}
		lua_unref(L, threadReference);
	}

	ThreadEngine::TaskEntry ThreadEngine::CaptureTask(lua_State *Thread, ArgumentRange Arguments) {
		if (!Thread || lua_mainthread(Thread) != L || Arguments.Count < 0 ||
			(Arguments.Count != 0 && (!Arguments.Source || lua_mainthread(Arguments.Source) != L ||
				Arguments.First < 1 || Arguments.Count > lua_gettop(Arguments.Source) - Arguments.First + 1)))
			throw std::invalid_argument("[Runtime:Task] Invalid scheduler thread or argument range");
		TaskEntry Task{
			.Thread = Thread,
			.ThreadReference = TakeThreadReference(Thread),
			.ArgumentCount = Arguments.Count,
			.SecurityContext = GetCurrentScriptSecurityContext(),
			.QueuedTurn = TurnNumber,
		};
		if (Arguments.Count == 0) return Task;
		auto *Source = Arguments.Source;
		const int OriginalTop = lua_gettop(Source);
		try {
			if (!lua_checkstack(Source, 2)) throw std::length_error("[Runtime:Task] Cannot retain queued arguments");
			// Keep arguments private to this queue entry until its own resume.
			lua_createtable(Source, Arguments.Count, 0);
			for (int Index = 0; Index < Arguments.Count; ++Index) {
				lua_pushvalue(Source, Arguments.First + Index);
				lua_rawseti(Source, -2, Index + 1);
			}
			Task.ArgumentReference = lua_ref(Source, -1);
			lua_pop(Source, 1);
		} catch (...) {
			lua_settop(Source, OriginalTop);
			ReleaseTask(Task);
			throw;
		}
		return Task;
	}

	void ThreadEngine::ReleaseTask(const TaskEntry &Task) {
		lua_unref(L, Task.ThreadReference);
		lua_unref(L, Task.ArgumentReference);
	}

	bool ThreadEngine::ResumeQueuedTask(ScriptEngine &VM, TaskEntry Task, std::optional<double> Elapsed) {
		if (Stopping || lua_costatus(L, Task.Thread) != LUA_COSUS) {
			ReleaseTask(Task);
			return false;
		}
		const int Count = Elapsed ? 1 : Task.ArgumentCount;
		const int StackSpace = Count + (Task.ArgumentReference != LUA_NOREF ? 1 : 0);
		bool HasStackSpace = false;
		try {
			HasStackSpace = StackSpace == 0 || lua_checkstack(Task.Thread, StackSpace);
		} catch (...) {
			ReleaseTask(Task);
			throw;
		}
		if (!HasStackSpace) {
			ReleaseTask(Task);
			LOG_ERROR(Lua, "[Runtime:Task] Too many arguments to resume scheduled thread");
			return false;
		}
		if (Elapsed) {
			lua_pushnumber(Task.Thread, *Elapsed);
		} else if (Task.ArgumentReference != LUA_NOREF) {
			lua_getref(Task.Thread, Task.ArgumentReference);
			const int Table = lua_absindex(Task.Thread, -1);
			for (int Index = 1; Index <= Count; ++Index) lua_rawgeti(Task.Thread, Table, Index);
			lua_remove(Task.Thread, Table);
		}
		lua_unref(L, Task.ArgumentReference);
		ResumeThreadWithContext(VM, Task.Thread, Task.ThreadReference, Count, std::move(Task.SecurityContext));
		return true;
	}
} // namespace gargantuan
