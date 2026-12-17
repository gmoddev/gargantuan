// TODO: This file was brought over from Spookes branch, please clean it up of
// AI claude slop

#include "gargantuan/datatypes/Signal.hpp"
#include "gargantuan/scripting/ExecutionBudget.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/scripting/StackGuard.hpp"
#include "gargantuan/scripting/Userdata.hpp"
#include "gargantuan/scripting/UserdataTag.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_log.h>
#include <algorithm>
#include <chrono>
#include <exception>
#include <lua.h>
#include <lualib.h>
#include <memory>
#include <utility>

namespace gargantuan {
	namespace {
		using SignalClock = std::chrono::steady_clock;
		thread_local std::size_t SignalDeferralDepth = 0;
		thread_local bool SignalDeferralCanceled = false;
		struct DeferredSignal {
			std::shared_ptr<BaseSignal> Signal;
			BaseSignal::CallbackArgument Value;
			std::function<bool()> CanDispatch;
		};
		thread_local std::vector<DeferredSignal> DeferredSignals;
		thread_local bool SignalDispatchProfilingEnabled = false;
		thread_local SignalDispatchProfile CurrentSignalDispatchProfile;

		std::uint64_t ElapsedNanoseconds(SignalClock::time_point Start) {
			return static_cast<std::uint64_t>(
				std::chrono::duration_cast<std::chrono::nanoseconds>(SignalClock::now() - Start).count());
		}
	}

	void BaseSignal::SetDispatchProfilingEnabled(bool Enabled) {
		SignalDispatchProfilingEnabled = Enabled;
	}

	void BaseSignal::ResetDispatchProfile() {
		CurrentSignalDispatchProfile = {};
	}

	SignalDispatchProfile BaseSignal::GetDispatchProfile() {
		return CurrentSignalDispatchProfile;
	}

	ScopedSignalDeferral::ScopedSignalDeferral() {
		++SignalDeferralDepth;
	}

	ScopedSignalDeferral::~ScopedSignalDeferral() {
		if (!Active) return;
		Active = false;
		SignalDeferralCanceled = true;
		if (--SignalDeferralDepth == 0) {
			DeferredSignals.clear();
			SignalDeferralCanceled = false;
		}
	}

	void ScopedSignalDeferral::Commit() {
		if (!Active) return;
		Active = false;
		if (--SignalDeferralDepth != 0) return;
		if (SignalDeferralCanceled) {
			DeferredSignals.clear();
			SignalDeferralCanceled = false;
			return;
		}
		auto Pending = std::move(DeferredSignals);
		DeferredSignals.clear();
		for (auto &[Signal, Value, CanDispatch] : Pending)
			if (Signal) Signal->Fire(std::move(Value), std::move(CanDispatch));
	}

	G_USERDATA_IMPL(
		SignalConnection,
		.Tag = UserdataTag::SignalConnection,
		.Type = "SignalConnection",
		.Properties = {{"Connected", Property::fromReadonlyMember<&SignalConnection::Connected>()}},
		.Methods = {
			{"Disconnect", Method{+[](lua_State *L, SignalConnection *Connection) -> int {
				if (IsReactiveComputation()) luaL_error(L, "[Reactive:Purity] Disconnect is unavailable during computation");
				Connection->Disconnect();
				return 0;
			}}},
			{"__gc", {&SignalConnection::LGarbageCollect}}
		}
	);

	SignalConnection::SignalConnection(CallbackType callback, lua_State *L, int callbackReference)
		: Callback(std::move(callback)), L(L ? lua_mainthread(L) : nullptr), CallbackReference(callbackReference),
		  Connected(true) {}

	void SignalConnection::Disconnect() {
		Connected = false;
		if (L && CallbackReference != LUA_NOREF && CallbackReference != LUA_REFNIL)
			lua_unref(L, CallbackReference);
		CallbackReference = LUA_NOREF;
		L = nullptr;
	}

	int SignalConnection::LGarbageCollect(lua_State *L, SignalConnection *self) {
		if (self) {
			self->Disconnect();
		}
		return 0;
	}

	G_USERDATA_IMPL(
		BaseSignal,
		.Tag = UserdataTag::Signal,
		.Type = "Signal",
		.Properties = {{"Type", Property::fromRead([](BaseSignal *self) { return self->GetSignalType(); })}},
		.Methods = {
			{"Connect", Method{BaseSignal::LConnect}},
			{"Once", Method{BaseSignal::LOnce}},
			{"Wait", Method{BaseSignal::LWait}},
			{"Fire", Method{BaseSignal::LFire}},
		}
	);

	SignalConnection::Pointer
	BaseSignal::Connect(std::function<void(std::any)> callback, lua_State *L, int callbackReference) {
		auto connection = std::make_shared<SignalConnection>(callback, L, callbackReference);
		Connections.push_back(connection);
		return connection;
	};

	SignalConnection::Pointer
	BaseSignal::Once(std::function<void(std::any)> callback, lua_State *L, int callbackReference) {
		auto connection = std::make_shared<SignalConnection>(nullptr, L, callbackReference);
		std::weak_ptr<SignalConnection> weakConnection = connection;
		connection->Callback = [weakConnection, callback](CallbackArgument value) {
			auto conn = weakConnection.lock();

			// Mark it spent before running so a re-entrant fire cannot call it
			// twice, but hold onto the Luau reference until the call is done --
			// Disconnect releases it, and the callback still needs it
			if (conn) {
				conn->Connected = false;
			}

			if (callback) {
				callback(value);
			}

			if (conn) {
				conn->Disconnect();
			}
		};
		Connections.push_back(connection);
		return connection;
	};

	void BaseSignal::Fire(CallbackArgument value, std::function<bool()> CanDispatch) {
		const bool Profile = SignalDispatchProfilingEnabled;
		const auto FireStart = Profile ? SignalClock::now() : SignalClock::time_point{};
		if (Profile) ++CurrentSignalDispatchProfile.Calls;
		if (SignalDeferralDepth != 0) {
			DeferredSignals.push_back({shared_from_this(), std::move(value), std::move(CanDispatch)});
			if (Profile) {
				++CurrentSignalDispatchProfile.DeferredCalls;
				CurrentSignalDispatchProfile.TotalNanoseconds += ElapsedNanoseconds(FireStart);
			}
			return;
		}
		// A handler may connect, disconnect or fire this signal again, so run
		// over a snapshot rather than the live list. The snapshot holds owning
		// pointers, so a handler that clears Connections outright -- which
		// Instance::Destroy does -- cannot pull entries out from under the loop.
		std::vector<SignalConnection::Pointer> NestedSnapshot;
		auto *ConnectionsToFire = &FiringSnapshot;
		const auto SnapshotStart = Profile ? SignalClock::now() : SignalClock::time_point{};
		if (FiringDepth == 0)
			FiringSnapshot.assign(Connections.begin(), Connections.end());
		else {
			NestedSnapshot = Connections;
			ConnectionsToFire = &NestedSnapshot;
		}
		if (Profile)
			CurrentSignalDispatchProfile.SnapshotNanoseconds += ElapsedNanoseconds(SnapshotStart);
		FiringDepth++;

		try {
			for (auto &connection : *ConnectionsToFire) {
				if (Profile) ++CurrentSignalDispatchProfile.ConnectionVisits;
				if (connection && connection->Connected && connection->Callback) {
					if (CanDispatch && !CanDispatch()) break;
					if (Profile) {
						if (connection->L) ++CurrentSignalDispatchProfile.ScriptCallbacks;
						else ++CurrentSignalDispatchProfile.NativeCallbacks;
					}
					if (Profile) {
						const auto CallbackStart = SignalClock::now();
						try {
							connection->Callback(value);
						} catch (...) {
							CurrentSignalDispatchProfile.CallbackNanoseconds += ElapsedNanoseconds(CallbackStart);
							throw;
						}
						CurrentSignalDispatchProfile.CallbackNanoseconds += ElapsedNanoseconds(CallbackStart);
					} else connection->Callback(value);
				}
			}
		} catch (...) {
			const auto CleanupStart = Profile ? SignalClock::now() : SignalClock::time_point{};
			FiringDepth--;
			if (FiringDepth == 0) FiringSnapshot.clear();
			if (FiringDepth == 0)
				std::erase_if(Connections, [](const SignalConnection::Pointer &connection) {
					return !connection || !connection->Connected;
				});
			if (Profile) {
				CurrentSignalDispatchProfile.CleanupNanoseconds += ElapsedNanoseconds(CleanupStart);
				CurrentSignalDispatchProfile.TotalNanoseconds += ElapsedNanoseconds(FireStart);
			}
			throw;
		}

		const auto CleanupStart = Profile ? SignalClock::now() : SignalClock::time_point{};
		FiringDepth--;
		if (FiringDepth == 0) FiringSnapshot.clear();
		if (FiringDepth == 0) {
			std::erase_if(Connections, [](const SignalConnection::Pointer &connection) {
				return !connection || !connection->Connected;
			});
		}
		if (Profile) {
			CurrentSignalDispatchProfile.CleanupNanoseconds += ElapsedNanoseconds(CleanupStart);
			CurrentSignalDispatchProfile.TotalNanoseconds += ElapsedNanoseconds(FireStart);
		}
	}

	void BaseSignal::DisconnectAll() {
		for (auto &Connection : Connections)
			if (Connection) Connection->Disconnect();
		Connections.clear();
	}

	int BaseSignal::LConnect(lua_State *L, BaseSignal *signal) {
		if (IsReactiveComputation()) luaL_error(L, "[Reactive:Purity] Connect is unavailable during computation");
		int callbackReference = LReferenceCallback(L, 2);
		lua_State *mainState = lua_mainthread(L);

		const auto SecurityContext = GetCurrentScriptSecurityContext();

		auto Connection = signal->Connect(
				[mainState, callbackReference, signal, SecurityContext](CallbackArgument value) {
					ScriptSecurityScope SecurityScope(SecurityContext);
					LRunCallback(mainState, signal, callbackReference, value);
				},
				mainState,
				callbackReference
			);
		ScriptEngine::Get(mainState)->TrackSignalConnection(Connection);
		return StackValue<SignalConnection::Pointer>::Push(L, std::move(Connection));
	}

	int BaseSignal::LOnce(lua_State *L, BaseSignal *signal) {
		if (IsReactiveComputation()) luaL_error(L, "[Reactive:Purity] Once is unavailable during computation");
		int callbackReference = LReferenceCallback(L, 2);
		lua_State *mainState = lua_mainthread(L);

		const auto SecurityContext = GetCurrentScriptSecurityContext();

		auto Connection = signal->Once(
				[mainState, callbackReference, signal, SecurityContext](CallbackArgument value) {
					ScriptSecurityScope SecurityScope(SecurityContext);
					LRunCallback(mainState, signal, callbackReference, value);
				},
				mainState,
				callbackReference
			);
		ScriptEngine::Get(mainState)->TrackSignalConnection(Connection);
		return StackValue<SignalConnection::Pointer>::Push(L, std::move(Connection));
	}

	int BaseSignal::LWait(lua_State *L, BaseSignal *signal) {
		if (IsReactiveComputation()) luaL_error(L, "[Reactive:Purity] Wait is unavailable during computation");
		lua_State *mainState = lua_mainthread(L);
		if (L == mainState) {
			luaL_error(L, "Cannot Wait outside of a thread");
			return 0;
		}

		lua_pushthread(L);
		int threadReference = lua_ref(L, -1);
		lua_pop(L, 1);

		const auto SecurityContext = GetCurrentScriptSecurityContext();
		auto Connection = signal->Once(
			[L, mainState, threadReference, signal, SecurityContext](CallbackArgument value) {
				[[maybe_unused]] auto KeepAlive = ScriptEngine::Get(mainState)->weak_from_this().lock();
				ScriptSecurityScope SecurityScope(SecurityContext);
				try {
					int argumentCount = signal->LPushArgument(L, value);
					const int PreResumeStatus = lua_costatus(mainState, L);
					int status = ResumeGameplay(L, mainState, argumentCount);
					ScriptEngine::Get(mainState)->CompleteManagedScriptThreadResume(L, status, PreResumeStatus);
					if (status != LUA_OK && status != LUA_YIELD) {
						SDL_Log("Failed to resume thread after signal: %s", lua_tostring(L, -1));
						lua_pop(L, 1);
					}
				} catch (const std::exception &Error) {
					SDL_Log("Failed to materialize signal arguments: %s", Error.what());
				}

			},
			L,
			threadReference
		);
		ScriptEngine::Get(mainState)->TrackSignalConnection(Connection);
		return lua_yield(L, 0);
	}

	int BaseSignal::LFire(lua_State *L, BaseSignal *signal) {
		if (IsReactiveComputation()) luaL_error(L, "[Reactive:Purity] Fire is unavailable during computation");
		// TODO: This should be on a per-signal basis, ie. you might wanna fire
		// RunService.PreRender on the server or smshit
		if (signal->GetSignalType() != Enums::SignalType::User) {
			luaL_error(L, "Cannot fire Signals created by the engine");
			return 0;
		}

		auto stackCount = lua_gettop(L);
		auto argumentCount = std::max(stackCount - 1, 0);
		EnsureStackSpace(L, 1);

		auto argumentVector = std::make_shared<std::vector<int>>();
		argumentVector->reserve(argumentCount);

		for (int i = 2; i <= stackCount; ++i) {
			argumentVector->push_back(lua_ref(L, i));
		}

		signal->Fire(argumentVector);

		for (int ref : *argumentVector) {
			lua_unref(L, ref);
		}

		return 0;
	}

	int UserSignal::LPushArgument(lua_State *L, std::any value) {
		if (!value.has_value()) {
			return 0;
		}

		auto argumentsPointer = std::any_cast<std::shared_ptr<std::vector<int>>>(&value);
		if (!argumentsPointer || !*argumentsPointer) {
			return 0;
		}

		auto &arguments = **argumentsPointer;
		int slots = (int)arguments.size();
		if (!TryEnsureStackSpace(L, slots + 1)) {
			SDL_Log("Dropping a signal firing with %d arguments: the Luau stack cannot grow that far", slots);
			return 0;
		}

		int pushedCount = 0;
		for (int ref : arguments) {
			lua_getref(L, ref);
			pushedCount++;
		}

		return pushedCount;
	}

	int BaseSignal::LReferenceCallback(lua_State *L, int idx) {
		if (!lua_isfunction(L, idx)) {
			luaL_typeerror(L, idx, "function");
		}

		return lua_ref(L, idx);
	}

	void BaseSignal::LRunCallback(lua_State *mainState, BaseSignal *signal, int callbackReference, std::any value) {
		[[maybe_unused]] auto KeepAlive = ScriptEngine::Get(mainState)->weak_from_this().lock();
		if (callbackReference == LUA_NOREF || callbackReference == LUA_REFNIL) {
			return;
		}

		int stackTop = lua_gettop(mainState);
		lua_State *thread = lua_newthread(mainState);

		int threadReference = lua_ref(mainState, -1);
		lua_pop(mainState, 1);

		lua_getref(mainState, callbackReference);
		if (!lua_isfunction(mainState, -1)) {
			lua_pop(mainState, 1);
			lua_unref(mainState, threadReference);
			return;
		}

		lua_xmove(mainState, thread, 1);

		// from spook
		// std::string label;
		// if (G_PROFILING) {
		// 	lua_Debug info;
		// 	if (lua_getinfo(thread, -1, "s", &info) && info.short_src) {
		// 		label = info.short_src;

		// 		// Luau reports a chunk loaded from a buffer as [string "Name"],
		// 		// which is three quarters punctuation in a chart row that is
		// 		// already short of width
		// 		constexpr std::string_view WRAPPER = "[string \"";
		// 		if (label.starts_with(WRAPPER) && label.ends_with("\"]")) {
		// 			label = label.substr(WRAPPER.size(), label.size() - WRAPPER.size() - 2);
		// 		}
		// 	} else {
		// 		label = "?";
		// 	}
		// }
		// G_PROFILE_NAMED("Script", label.data(), label.size());

		try {
			int arguments = signal->LPushArgument(thread, value);
			int status = ResumeGameplay(thread, mainState, arguments);

			if (status != LUA_OK && status != LUA_YIELD) SDL_Log("Signal error: %s", lua_tostring(thread, -1));
		} catch (const std::exception &Error) {
			SDL_Log("Signal argument error: %s", Error.what());
		}

		lua_unref(mainState, threadReference);
		lua_settop(mainState, stackTop);
	}
}
