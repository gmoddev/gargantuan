#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/scripting/ComputeRuntime.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/ApplicationPresentation.hpp"
#include "gargantuan/runtime/SpatialResidency.hpp"
#include "gargantuan/blockgrid/RuntimeHandles.hpp"
#include "DiagnosticText.hpp"
#include "gargantuan/runtime/ServicePolicy.hpp"
#include "gargantuan/Log.hpp"
#include "gargantuan/animation/AnimationTrack.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Instance.hpp"
#include "gargantuan/classes/PlayerGui.hpp"
#include "gargantuan/classes/RemoteFunction.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/classes/Tween.hpp"
#include "gargantuan/datatypes/Axes.hpp"
#include "gargantuan/datatypes/CFrame.hpp"
#include "gargantuan/datatypes/Color3.hpp"
#include "gargantuan/datatypes/Enum.hpp"
#include "gargantuan/datatypes/Random.hpp"
#include "gargantuan/datatypes/RaycastParams.hpp"
#include "gargantuan/datatypes/Rect.hpp"
#include "gargantuan/datatypes/Signal.hpp"
#include "gargantuan/datatypes/TweenInfo.hpp"
#include "gargantuan/datatypes/UDim.hpp"
#include "gargantuan/datatypes/UDim2.hpp"
#include "gargantuan/datatypes/Vector2.hpp"
#include "gargantuan/gui/PlayerGuiScope.hpp"
#include "gargantuan/persistence/PersistenceRuntime.hpp"
#include "gargantuan/population/PopulationBindings.hpp"
#include "gargantuan/reactive/ReactiveRuntime.hpp"
#include "gargantuan/scripting/ThreadEngine.hpp"
#include "gargantuan/scripting/UserdataTag.hpp"
#include "gargantuan/services/DataStoreService.hpp"
#include "gargantuan/services/TweenService.hpp"

#include <Luau/Common.h>
#include <Luau/Compiler.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_log.h>
#include <algorithm>
#include <cstring>
#include <lua.h>
#include <luacode.h>
#include <lualib.h>
#include <magic_enum/magic_enum.hpp>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace gargantuan {
	static_assert(LUA_VECTOR_DOUBLE == 0, "Gargantuan requires Luau float vectors");
	static_assert(LUA_VECTOR_SIZE == 3, "Gargantuan requires three-component Luau vectors");
	static_assert(std::is_same_v<LUA_VECTOR_TYPE, float>, "Luau VM and native Vector3 precision must match");

	struct Lib {
		std::string Label;
		std::function<void(lua_State *L)> Open = nullptr;
		std::function<void(lua_State *L)> CreateUserdataMetatable = nullptr;
	};

	static const Lib SCRIPT_LIBS[] = {
		{"AnimationTrack", nullptr, AnimationTrack::CreateUserdataMetatable},
		{"Axes", OpenLibAxes, Axes::CreateUserdataMetatable},
		{"CFrame", OpenLibCFrame, CFrame::CreateUserdataMetatable},
		{"Color3", OpenLibColor3, Color3::CreateUserdataMetatable},
		// {"ColorSequence", OpenLibColorSequence, ColorSequence::CreateUserdataMetatable},
		// {"ColorSequenceKeypoint", OpenLibColorSequenceKeypoint, ColorSequenceKeypoint::CreateUserdataMetatable},
		{"Enum", OpenLibEnum, Enum::CreateUserdataMetatable},
		{"EnumItem", nullptr, EnumItem::CreateUserdataMetatable},
		// {"Faces", OpenLibFaces, Faces::CreateUserdataMetatable},
		// {"Font", OpenLibFont, Font::CreateUserdataMetatable},
		{"Instance", OpenLibInstance, Instance::CreateUserdataMetatable},
		// {"NumberRange", OpenLibNumberRange, NumberRange::CreateUserdataMetatable},
		// {"NumberSequence", OpenLibNumberSequence, NumberSequence::CreateUserdataMetatable},
		// {"NumberSequenceKeypoint", OpenLibNumberSequenceKeypoint, NumberSequenceKeypoint::CreateUserdataMetatable},
		{"Random", OpenLibRandom, Random::CreateUserdataMetatable},
		{"RaycastParams", OpenLibRaycastParams, RaycastParams::CreateUserdataMetatable},
		{"Rect", nullptr, Rect::CreateUserdataMetatable},
		// {"Region3", OpenLibRegion3, Region3::CreateUserdataMetatable},
		{"UDim", OpenLibUDim, UDim::CreateUserdataMetatable},
		{"UDim2", OpenLibUDim2, UDim2::CreateUserdataMetatable},
		{"Signal", OpenLibSignal, BaseSignal::CreateUserdataMetatable},
		{"SignalConnection", nullptr, SignalConnection::CreateUserdataMetatable},
		{"Tween", nullptr, Tween::CreateUserdataMetatable},
		{"TweenInfo", OpenLibTweenInfo, TweenInfo::CreateUserdataMetatable},
		{"DataStore", nullptr, RegisterDataStoreUserdata},
		{"SpatialCollisionLease", nullptr, RegisterSpatialCollisionUserdata},
		{"Vector2", OpenLibVector2, Vector2::CreateUserdataMetatable},
		{"Vector3", OpenLibVector3},

		{"Base", OpenLibBase},
		{"Require", OpenLibRequire},
		{"Task", OpenLibTask},
		{"Compute", OpenLibCompute},
		{"Population", OpenLibPopulation},
		{"Reactive", OpenLibReactive},
	};

	static lua_State *CreateGameplayState(const RuntimeLimits &Limits, RuntimeMode Mode) {
		Limits.Validate(Mode);
		return luaL_newstate();
	}

	ScriptEngine::ScriptEngine(
		std::shared_ptr<gargantuan::DataModel> game,
		std::function<void(std::string, std::string)> RuntimeDiagnosticValue,
		RuntimeMode ModeValue,
		RuntimeLimits Limits
	)
		: L(CreateGameplayState(Limits, ModeValue)), Threads(L, Limits.Tasks),
		  GameplayExecutionBudget(Limits.GameplayDeadline), DataModel(game),
		  RuntimeDiagnostic(std::move(RuntimeDiagnosticValue)), Mode(ModeValue) {
		if (L == nullptr) {
			throw std::runtime_error("Failed to instantiate Luau VM");
		}

		static const auto InstallAssertionHandler = Luau::assertHandler() = [](const char *expression, const char *file, int line, const char *function) -> int {
			LOG_CRITICAL(Lua, "Internal assertion failed: %s", expression);
			LOG_CRITICAL(Lua, "In: %s:%d in %s", file, line, function);
			if (auto *Active = GetActiveGameplayState()) ScriptEngine::DumpStack(Active);
			assert(false);
			return 1;
		};
		(void)InstallAssertionHandler;

		lua_pushstring(L, "gargantuan::ScriptEngine");
		lua_pushlightuserdata(L, this);
		lua_settable(L, LUA_REGISTRYINDEX);

		luaL_openlibs(L);
		LOG_INFO(App, "ScriptEngine started opening libraries");
		for (const auto &[name, open, metatable] : SCRIPT_LIBS) {
			LOG_DEBUG(App, "Opening library %s", name.c_str());
			if (metatable) metatable(L);
			if (open) open(L);
		}
		LOG_INFO(App, "ScriptEngine finished opening libraries");

		CompileOptions = lua_CompileOptions{
			.vectorLib = "Vector3",
			.vectorCtor = "new",
			.vectorType = "Vector3",
			.vectorPrecision = 0,
		};
	}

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

	ScriptEngine::~ScriptEngine() {
		if (L) {
			ShutdownRuntime();
			lua_close(L);
			L = nullptr;
		}
	}

	void ScriptEngine::ShutdownRuntime() {
		if (Stopping) return;
		Stopping = true;
		if (Reactivity) Reactivity->Shutdown();
		StopPopulationBindings(*this);
		if(Compute)Compute->Shutdown();
		Compute.reset();
		BlockGridHandles.reset();
		RootDebug.reset();
		if (Persistence) Persistence->Shutdown();
		Persistence.reset();
		if (Tweens) Tweens->Shutdown();
		ScriptQueue.clear();
		Threads.ShutdownRuntime();
		for (auto &WeakFunction : RemoteFunctions)
			if (auto Function = WeakFunction.lock()) Function->ClearHandlers();
		RemoteFunctions.clear();
		for (auto &WeakConnection : SignalConnections)
			if (auto Connection = WeakConnection.lock()) Connection->Disconnect();
		SignalConnections.clear();
		for (auto &[Id, WeakScript] : ManagedScripts)
			if (auto ScriptValue = WeakScript.lock()) {ScriptValue->RetireExecution(); ScriptValue->Cleanup();}
		ManagedScripts.clear();
		ManagedScriptIds.clear();
		DetachedManagedScripts.clear();
		ManagedScriptThreads.clear();
		ManagedScriptPruneCursor = ManagedScripts.end();
	}

	void ScriptEngine::ConfigurePersistence(std::shared_ptr<IPersistenceProvider> Provider) {
		if (Stopping || Persistence || Mode == RuntimeMode::NetworkClient)
			throw std::logic_error("[Persistence:Runtime] Invalid provider composition state");
		Persistence = std::make_shared<PersistenceRuntime>(std::move(Provider), DataModel);
	}
	std::shared_ptr<ComputeRuntime> ScriptEngine::GetComputeRuntime() {
		AssertAuthoritativeMutation("[Compute:Runtime]");
		if(Stopping)return {};
		if(!Compute)Compute=std::make_shared<ComputeRuntime>();
		return Compute;
	}

	void ScriptEngine::TrackManagedScriptThread(lua_State *Thread, const std::shared_ptr<Script> &ScriptValue) {
		ManagedScriptThreads.insert_or_assign(Thread, ScriptValue);
	}

	std::weak_ptr<Script> ScriptEngine::FindManagedScriptThread(lua_State *Thread) const {
		auto Found = ManagedScriptThreads.find(Thread);
		return Found == ManagedScriptThreads.end() ? std::weak_ptr<Script>{} : Found->second;
	}

	TweenRuntime &ScriptEngine::GetTweenRuntime() {
		if (!Tweens) Tweens = std::make_shared<TweenRuntime>(*this);
		return *Tweens;
	}

	std::shared_ptr<ReactiveRuntime> ScriptEngine::GetReactiveRuntime() {
		if (Stopping) throw std::runtime_error("[Reactive:Runtime] VM is stopping");
		if (!Reactivity) Reactivity = std::make_shared<ReactiveRuntime>(*this);
		return Reactivity;
	}

	void ScriptEngine::StepTweens(float DeltaTime) {
		if (Tweens) Tweens->Step(DeltaTime);
	}

	void ScriptEngine::UntrackManagedScriptThread(lua_State *Thread) {
		ManagedScriptThreads.erase(Thread);
	}

	void ScriptEngine::CompleteManagedScriptThreadResume(lua_State *Thread, int Status, int PreResumeStatus) {
		if (Status == LUA_YIELD || Status == LUA_BREAK) return;
		auto Found = ManagedScriptThreads.find(Thread);
		if (Found == ManagedScriptThreads.end()) return;
		auto ScriptValue = Found->second.lock();
		if (!ScriptValue || ScriptValue->Thread != Thread) {
			ManagedScriptThreads.erase(Found);
			return;
		}
		// A task.spawn of coroutine.running() can attempt a nested resume of the
		// active original thread. Its error is not the Script's terminal state.
		// During the initial Script::Step, the outer resume still owns status.
		if (ScriptValue->Status == ScriptStatus::Running) return;
		if (ScriptValue->Status != ScriptStatus::Yielded) {
			ManagedScriptThreads.erase(Found);
			return;
		}
		// Luau reports a completed coroutine with return values as COSUS until
		// those values are removed from its stack. Check the state before resume
		// instead: an active self-resume reports CORUN/CONOR and is not terminal.
		if (PreResumeStatus != LUA_COSUS) return;
		// A failed resume_start can return an error without changing a suspended
		// thread's status. Only a runtime error stored on the thread is terminal.
		if (Status != LUA_OK && lua_status(Thread) != Status) return;
		if (Status == LUA_OK) ScriptValue->Status = ScriptStatus::Finished;
		else {
			const auto *Message = lua_tostring(Thread, -1);
			ScriptValue->ErrorMessage = Message ? Message : "Luau execution failed";
			ScriptValue->Status = ScriptStatus::Error;
		}
		ScriptValue->Cleanup();
	}

	void ScriptEngine::PruneExpiredManagedScripts() {
		constexpr std::size_t PruneBudget = 8;
		const auto Count = std::min(PruneBudget, ManagedScripts.size());
		for (std::size_t Index = 0; Index < Count; ++Index) {
			if (ManagedScriptPruneCursor == ManagedScripts.end()) ManagedScriptPruneCursor = ManagedScripts.begin();
			auto Current = ManagedScriptPruneCursor++;
			if (auto ScriptValue = Current->second.lock(); ScriptValue && ScriptValue->Thread &&
				ScriptValue->Status == ScriptStatus::Yielded) {
				// Luau's coroutine.resume/close can terminate the original thread
				// without passing through a native resume completion boundary.
				const int CoroutineStatus = lua_costatus(L, ScriptValue->Thread);
				if (CoroutineStatus == LUA_COFIN || CoroutineStatus == LUA_COERR)
					CompleteManagedScriptThreadResume(
						ScriptValue->Thread, CoroutineStatus == LUA_COFIN ? LUA_OK : lua_status(ScriptValue->Thread),
						LUA_COSUS
					);
			}
			if (!Current->second.expired()) continue;
			if (Current->first.IsValid()) ManagedScriptIds.erase(Current->first);
			else DetachedManagedScripts.erase(Current->second);
			ManagedScripts.erase(Current);
		}
		if (ManagedScripts.empty()) ManagedScriptPruneCursor = ManagedScripts.end();
	}

	void ScriptEngine::TrackManagedScript(const std::shared_ptr<Script> &ScriptValue) {
		ObjectId Id;
		{
			// GetObjectId would publish identity and an ObjectCreated record for a
			// detached bootstrap Script. Read only an identity already published.
			std::scoped_lock Lock(ScriptValue->IdentityMutex);
			Id = ScriptValue->Id;
		}
		const std::weak_ptr<Script> WeakScript = ScriptValue;
		if (auto Detached = DetachedManagedScripts.find(WeakScript); Detached != DetachedManagedScripts.end()) {
			if (Id.IsValid()) {
				if (ManagedScriptIds.emplace(Id, Detached->second).second) {
					Detached->second->first = Id;
					DetachedManagedScripts.erase(Detached);
				}
			}
			PruneExpiredManagedScripts();
			return;
		}
		if (Id.IsValid() && ManagedScriptIds.contains(Id)) {
			PruneExpiredManagedScripts();
			return;
		}

		auto Added = ManagedScripts.emplace(ManagedScripts.end(), Id, WeakScript);
		bool Indexed = false;
		try {
			if (Id.IsValid()) Indexed = ManagedScriptIds.emplace(Id, Added).second;
			else Indexed = DetachedManagedScripts.emplace(WeakScript, Added).second;
		} catch (...) {
			ManagedScripts.erase(Added);
			throw;
		}
		if (!Indexed) {
			ManagedScripts.erase(Added);
			PruneExpiredManagedScripts();
			return;
		}
		if (ManagedScriptPruneCursor == ManagedScripts.end()) ManagedScriptPruneCursor = Added;
		PruneExpiredManagedScripts();
	}

	void ScriptEngine::TrackSignalConnection(const std::shared_ptr<SignalConnection> &Connection) {
		if (!Connection) return;
		if (Stopping) {
			Connection->Disconnect();
			return;
		}
		if (SignalConnections.size() >= 256 && SignalConnections.size() % 256 == 0)
			std::erase_if(SignalConnections, [](const auto &WeakConnection) {
				auto Existing = WeakConnection.lock();
				return !Existing || !Existing->Connected;
			});
		SignalConnections.emplace_back(Connection);
		if (Application) Application->TrackConnection(Connection);
	}

	void ScriptEngine::TrackRemoteFunction(const std::shared_ptr<RemoteFunction> &Function) {
		if (!Function) return;
		if (Stopping) {
			Function->ClearHandlers();
			return;
		}
		std::erase_if(RemoteFunctions, [](const auto &WeakFunction) { return WeakFunction.expired(); });
		if (std::ranges::any_of(RemoteFunctions, [&](const auto &WeakFunction) {
				return WeakFunction.lock() == Function;
			}))
			return;
		RemoteFunctions.emplace_back(Function);
	}

	ScriptEngine *ScriptEngine::Get(lua_State *L) {
		lua_pushstring(L, "gargantuan::ScriptEngine");
		lua_gettable(L, LUA_REGISTRYINDEX);

		auto *engine = static_cast<ScriptEngine *>(lua_tolightuserdata(L, -1));
		lua_pop(L, 1);

		if (!engine) luaL_error(L, "Missing gargantuan::ScriptEngine (Internal error)");
		return engine;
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

	std::shared_ptr<Instance> ScriptEngine::FindRequiredInstanceByPath(const char *rawPath) {
		LOG_INFO(App, "Attempting to find required instance %s", rawPath);

		if (!rawPath || !*rawPath || !DataModel) return nullptr;
		const std::string Path(rawPath);
		if (auto Cached = RequirePathCache.find(Path); Cached != RequirePathCache.end()) {
			const auto &Value = Cached->second;
			if (Value && !Value->GetDestroyed() && !Value->IsDestroying() && Value->GetFullName() == Path) return Value;
			RequirePathCache.erase(Cached);
		}

		if (DataModel->GetFullName() == Path) return DataModel;
		for (const auto &Candidate : DataModel->GetDescendants()) {
			if (Candidate->GetFullName() != Path) continue;
			RequirePathCache.insert_or_assign(Path, Candidate);
			return Candidate;
		}
		return nullptr;
	}

	void ScriptEngine::Step() {
		// Engine::Destroy may release its owner from a Lua callback. Keep the
		// VM and this queue alive through the current step.
		[[maybe_unused]] auto KeepAlive = weak_from_this().lock();
		if (BlockGridHandles) {
			BlockGridHandles->Prune();
			if (BlockGridHandles->Handles.empty()) BlockGridHandles.reset();
		}
		if (Stopping || GetPausedRootLine()) return;
		if (Persistence) Persistence->Pump();
		if (Compute) Compute->Pump();
		Threads.Step();
		if (Stopping) return;
		PruneExpiredManagedScripts();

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
		// Coalesce writes from this scheduler turn before delivering effects. An
		// unused VM pays only this pointer test and allocates no reactive runtime.
		if (Reactivity && !Stopping && !GetPausedRootLine()) Reactivity->Flush();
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
