// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/FileLink.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"

#include <SDL3/SDL.h>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

namespace {
	using namespace gargantuan;

	void Check(bool Good, const char *Message) {
		if (!Good) throw std::runtime_error(Message);
	}

	struct TemporaryProject {
		std::filesystem::path Root = std::filesystem::temp_directory_path() /
			("gargantuan-activation-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

		TemporaryProject() {
			Check(std::filesystem::create_directory(Root), "temporary project already exists");
		}

		~TemporaryProject() {
			std::error_code Error;
			std::filesystem::remove_all(Root, Error);
		}

		void Write(const char *Name, const char *Contents) {
			const auto File = Root / Name;
			std::filesystem::create_directories(File.parent_path());
			Check(bool(std::ofstream(File) << Contents), "cannot write project source");
		}
	};

	void FileLinkActivation(bool AtStartup) {
		TemporaryProject Project;
		Project.Write("Source/Join.server.luau", "script.Name ..= 'Ran'");
		Project.Write("Source/Nested/Child.server.luau", "script.Name ..= 'Ran'");
		DiskFilesystem Disk(Project.Root);
		auto World = std::make_shared<DataModel>();
		World->Filesystem = &Disk;
		auto Link = std::make_shared<FileLink>();
		Link->SetPath("Source");
		if (AtStartup) Link->SetParent(World);
		HeadlessRenderer Renderer{Vector2(800, 600)};
		Engine Runtime{World, &Renderer};
		Runtime.ProcessService->Alive = true;
		if (!AtStartup) Link->SetParent(World);
		const auto Find = [&](const char *Name) {
			return std::dynamic_pointer_cast<Script>(World->FindFirstChild(Name, true));
		};
		const auto Join = Find("Join");
		const auto Child = Find("Child");
		const auto &Queue = Runtime.Script->ScriptQueue;
		Check(Join && Child, "FileLink did not import both scripts");
		Check(Queue.contains(Join) && Queue.contains(Child), "FileLink scripts missed activation");
		Check(Join->Status == ScriptStatus::Idle && Child->Status == ScriptStatus::Idle,
			"FileLink ran a script during import");
		Runtime.Step();
		Runtime.Step();
		Check(Join->GetName() == "JoinRan" && Child->GetName() == "ChildRan" &&
			!Queue.contains(Join) && !Queue.contains(Child), "linked scripts must run exactly once");

		// Failed preflight must preserve the prior tree and its pending activation.
		Check(Link->Synchronize(*Runtime.ProjectSources).has_value(), "valid replacement failed");
		const auto Next = Find("Join");
		const auto Removed = Find("Child");
		Check(Join->GetDestroyed() && Child->GetDestroyed() && Next && Removed &&
			Queue.contains(Next) && Queue.contains(Removed), "replacement activation lost");
		Project.Write("Source/Bad.instance.json", "{");
		Check(!Link->Synchronize(*Runtime.ProjectSources) && Find("Join") == Next && Queue.contains(Next),
			"failed synchronization replaced a pending script");
		Removed->SetParent(nullptr);
		Check(!Queue.contains(Removed), "removed linked script stayed queued");
		Runtime.Step();
		Check(Next->GetName() == "JoinRan" && Removed->GetName() == "Child",
			"linked replacement or removal changed execution");
	}

	void ReopenedProjectActivation() {
		TemporaryProject ProjectFiles;
		ProjectFiles.Write("Source/Server.server.luau", "script.Name = 'ServerRan'");
		ProjectFiles.Write("Source/Client.client.luau", "script.Name = 'ClientRan'");
		ProjectFiles.Write("Source/Disabled.server.luau", "script.Name = 'DisabledRan'");
		ProjectFiles.Write("Source/Retired.server.luau", "script.Name = 'RetiredRan'");
		ProjectFiles.Write("Source/Detached.server.luau", "script.Name = 'DetachedRan'");
		DiskFilesystem Disk(ProjectFiles.Root);
		{
			auto Saved = std::make_shared<DataModel>();
			auto Link = std::make_shared<FileLink>();
			Link->SetPath("Source");
			Link->SetParent(Saved);
			Saved->MarkPersistenceSubtreeArchivable();
			Project::fromInit(&Disk, "Startup", Saved);
		}
		const auto World = Project::fromExisting(&Disk).DeserializeGame();
		const auto Link = std::dynamic_pointer_cast<FileLink>(World->FindFirstChildOfClass("FileLink", false));
		Check(Link && Link->GetPath() == "Source", "FileLink path did not survive project reload");
		HeadlessRenderer Renderer{Vector2(800, 600)};
		std::shared_ptr<Script> Detached;
		auto Listener = World->DescendantAdded->Connect([&](const std::shared_ptr<Instance> &Value) {
			if (Value->GetName() != "Detached") return;
			Detached = std::dynamic_pointer_cast<Script>(Value);
			Value->SetParent(std::nullopt);
		});
		Engine Runtime{World, &Renderer, {}, {.Mode = RuntimeMode::NetworkServer}};
		Listener->Disconnect();
		Check(Detached && !Runtime.Script->ScriptQueue.contains(Detached), "reentrant removal was undone by activation");
		Runtime.ProcessService->Alive = true;
		const auto Find = [&](const char *Name) {
			return std::dynamic_pointer_cast<Script>(World->FindFirstChild(Name, false));
		};
		const auto Server = Find("Server");
		const auto Client = Find("Client");
		const auto Disabled = Find("Disabled");
		const auto Retired = Find("Retired");
		Check(Server && Client && Disabled && Retired, "saved project lost linked sources");
		Disabled->SetEnabled(false);
		Retired->Destroy();
		Runtime.Step();
		Check(Server->GetName() == "ServerRan" && Client->GetName() == "Client" &&
			Disabled->Status == ScriptStatus::Disabled && Retired->GetExecutionGeneration() == 0 &&
			!Runtime.Script->ScriptQueue.contains(Retired), "linked activation bypassed eligibility or retirement");
	}

	void InterruptedActivation() {
		TemporaryProject Files;
		Files.Write("Source/Stop.server.luau", "error('unexpected execution')");
		DiskFilesystem Disk(Files.Root);
		auto World = std::make_shared<DataModel>();
		World->Filesystem = &Disk;
		auto Link = std::make_shared<FileLink>();
		Link->SetPath("Source");
		Link->SetParent(World);
		auto Listener = World->DescendantAdded->Connect([&](const std::shared_ptr<Instance> &Value) {
			if (Value->GetName() == "Stop") World->Destroy();
		});
		HeadlessRenderer Renderer{Vector2(800, 600)};
		bool Rejected = false;
		try {
			Engine Runtime{World, &Renderer};
		} catch (const std::runtime_error &) {
			Rejected = true;
		}
		Listener->Disconnect();
		Check(Rejected && World->GetDestroyed(), "destroyed world completed Engine startup");
	}

	void Run(ScriptEngine &VM, const std::string &Source) {
		std::size_t Size = 0;
		std::unique_ptr<char, decltype(&std::free)> Code(
			luau_compile(Source.data(), Source.size(), &VM.CompileOptions, &Size), std::free);
		Check(Code && luau_load(VM.L, "SchedulingFixture", Code.get(), Size, 0) == LUA_OK, "fixture load failed");
		if (CallGameplay(VM.L, 0, 0) != LUA_OK) {
			const auto *Detail = lua_tostring(VM.L, -1);
			throw std::runtime_error(Detail ? Detail : "fixture execution failed");
		}
	}

	void LimitProfiles() {
		using namespace std::chrono_literals;
		const auto Rejected = [](RuntimeLimits Limits, RuntimeMode Mode = RuntimeMode::Offline) {
			try {
				ScriptEngine Invalid(std::make_shared<DataModel>(), {}, Mode, Limits);
			} catch (const std::invalid_argument &) {
				return true;
			}
			return false;
		};
		Check(Rejected({.Tasks = {.PerTurn = 0}}) &&
			Rejected({.Tasks = {.PerTurn = MaximumScriptTasksPerTurn + 1}}), "invalid turn allowance accepted");
		Check(Rejected({.Tasks = {.Capacity = 0}}) &&
			Rejected({.Tasks = {.Capacity = MaximumQueuedScriptTasks + 1}}) &&
			Rejected({.Tasks = {.Capacity = 2, .WarningAt = 3}}), "invalid task capacity or warning accepted");
		Check(Rejected({.GameplayDeadline = -1ms}) && Rejected({.GameplayDeadline = MaximumGameplayDeadline + 1ms}) &&
			Rejected({.GameplayDeadline = 0ms}, RuntimeMode::NetworkServer) &&
			Rejected({.GameplayDeadline = 0ms}, RuntimeMode::NetworkClient), "invalid execution deadline accepted");

		RuntimeLimits Profile{.Tasks = {.Capacity = 2, .WarningAt = 1}, .GameplayDeadline = 0ms};
		auto World = std::make_shared<DataModel>();
		HeadlessRenderer Renderer{Vector2(800, 600)};
		Engine Runtime{World, &Renderer, {}, {.Limits = Profile}};
		auto &VM = *Runtime.Script;
		Profile.Tasks.Capacity = 8;
		const auto Catalog = VM.GetRuntimeLimits().Describe(VM.Mode);
		Check(VM.GameplayExecutionBudget == 0ms && Catalog[0].Action == RuntimeLimitAction::Reject &&
			Catalog[0].Effective == 2 && Catalog[0].Maximum == MaximumQueuedScriptTasks &&
			Catalog[1].Action == RuntimeLimitAction::Advise && Catalog[1].Effective == 1 &&
			Catalog[1].Maximum == 2 && Catalog[2].Action == RuntimeLimitAction::Interrupt &&
			Catalog[2].Effective == 0, "host policy and reported limits disagree");
		ScriptEngine Other(std::make_shared<DataModel>());
		Check(Other.GetRuntimeLimits().Tasks.Capacity == MaximumQueuedScriptTasks &&
			Other.GameplayExecutionBudget == 250ms, "one VM changed another VM's defaults");

		Run(VM, "Later = task.delay(100, function() error('cancelled') end)");
		const auto Advisory = VM.Threads.GetQueueMetrics();
		Check(Advisory.Scheduled == 1 && Advisory.AtWarning && !Advisory.RejectedFull,
			"advisory threshold rejected work or was invisible");
		Run(VM, R"(
			Next = task.defer(function() error("cancelled") end)
			assert(not pcall(task.defer, function() end))
			assert(not pcall(task.delay, 0, function() end))
		)");
		const auto Full = VM.Threads.GetQueueMetrics();
		Check(Full.Scheduled == 1 && Full.Deferred == 1 && Full.PeakPending == 2 &&
			Full.RejectedFull == 2, "queue capacity must be shared across delay and defer");
		Run(VM, "assert(task.cancel(Later) and task.cancel(Next))");
		Check(!VM.Threads.GetQueueMetrics().AtWarning && VM.Threads.GetQueueMetrics().PeakPending == 2 &&
			!Other.Threads.GetQueueMetrics().PeakPending, "cancellation or per-VM accounting changed");
		Run(VM, "task.defer(function() Recovered = true end)");
		VM.Step();
		Run(VM, "assert(Recovered)");

		VM.GameplayExecutionBudget = std::chrono::milliseconds::max();
		Check(VM.GetRuntimeLimits().GameplayDeadline == MaximumGameplayDeadline &&
			EffectiveGameplayDeadline(0ms, RuntimeMode::NetworkServer) == 250ms,
			"native deadline override escaped its protection");
	}

	void SharedAllowance() {
		ScriptEngine VM(std::make_shared<DataModel>(), {}, RuntimeMode::Offline,
			{.Tasks = {.PerTurn = 4}});
		Check(VM.GetRuntimeLimits().Describe(VM.Mode).back().Effective == 4, "incorrect effective turn limit");
		using Clock = std::chrono::steady_clock;
		auto Time = Clock::time_point(std::chrono::seconds(10));
		VM.Threads.SetDevelopmentClock([&] { return Time; });
		Run(VM, R"(
			Trace = ""
			function Write(S) Trace ..= S end
			task.defer(Write, "c")
			task.delay(0, Write, "a")
			task.delay(0, Write, "b")
			task.defer(Write, "d")
		)");
		VM.Step();
		Run(VM, "assert(Trace == 'abcd')");
		auto Stats = VM.Threads.GetQueueMetrics();
		Check(!Stats.LastTurn.Limited && Stats.LastTurn.Resumed == 4 && Stats.LimitedTurns == 0,
			"exact allowance reported a backlog");

		Run(VM, R"(
			Trace = ""
			for I = 1, 5 do task.delay(0, Write, tostring(I)) end
			for _, S in {"A","B","C","D","E"} do task.defer(Write, S) end
		)");
		VM.Step();
		Run(VM, "assert(Trace == '12AB')");
		Stats = VM.Threads.GetQueueMetrics();
		Check(Stats.LastTurn.ScheduledExamined == 2 && Stats.LastTurn.DeferredExamined == 2 &&
			Stats.LastTurn.Resumed == 4 && Stats.LastTurn.Limited && Stats.Scheduled == 3 &&
			Stats.Deferred == 3 && Stats.OldestPendingTurns == 1, "mixed queues did not share one allowance");
		VM.Step();
		Check(VM.Threads.GetQueueMetrics().OldestPendingTurns == 2, "carried work lost its queue age");
		VM.Step();
		Run(VM, "assert(Trace == '12AB34CD5E')");
		Stats = VM.Threads.GetQueueMetrics();
		Check(Stats.LimitedTurns == 2 && Stats.OldestPendingTurns == 0 && !Stats.LastTurn.Limited,
			"draining carried work did not clear pressure");

		Run(VM, R"(
			Trace = ""
			task.spawn(function() Write("s") local Dt = task.wait(2) assert(Dt == 3) Write("w") end)
			task.defer(function() Write("d") task.delay(0, Write, "t") end)
			assert(Trace == "s")
		)");
		VM.Step();
		Run(VM, "assert(Trace == 'sd')");
		Check(!VM.Threads.GetQueueMetrics().LastTurn.Limited, "future timer counted as budget exhaustion");
		Time += std::chrono::seconds(3);
		VM.Step();
		Run(VM, "assert(Trace == 'sdtw')");
	}

	void CarriedTasks() {
		ScriptEngine VM(std::make_shared<DataModel>(), {}, RuntimeMode::Offline, {.Tasks = {.PerTurn = 1}});
		VM.Threads.SetDevelopmentClock([] { return std::chrono::steady_clock::time_point{}; });
		Run(VM, R"(
			Trace = ""
			local function Timer()
				Trace ..= "t"
				if #Trace < 5 then task.delay(0, Timer) end
			end
			task.delay(0, Timer)
			local Thread = coroutine.create(function(A)
				Trace ..= A
				local B, Nil, C = coroutine.yield()
				assert(Nil == nil and C == 7)
				Trace ..= B
			end)
			task.defer(Thread, "a")
			Victim = task.defer(function() Trace ..= "!" end)
			task.defer(Thread, "b", nil, 7)
		)");
		VM.Step();
		Run(VM, "assert(Trace == 't' and task.cancel(Victim) and not task.cancel(Victim))");
		for (int Index = 0; Index < 4; ++Index) VM.Step();
		Run(VM, "assert(Trace == 'tatbt')");
		Check(VM.Threads.GetQueueMetrics().LimitedTurns == 4, "single-slot contention lost progress");

		Run(VM, R"(
			local Closed = coroutine.create(function() end)
			task.defer(Closed)
			assert(coroutine.resume(Closed))
			task.defer(function() Trace ..= "x" end)
		)");
		VM.Step();
		auto Stats = VM.Threads.GetQueueMetrics();
		Check(Stats.LastTurn.DeferredExamined == 1 && Stats.LastTurn.Resumed == 0 &&
			Stats.LastTurn.Limited && Stats.Deferred == 1, "stale task bypassed work accounting");
		VM.Step();
		Run(VM, "assert(Trace == 'tatbtx')");
	}

	void ReentryAndRetirement() {
		auto World = std::make_shared<DataModel>();
		ScriptEngine VM(World, {}, RuntimeMode::Offline, {.Tasks = {.PerTurn = 1}});
		lua_pushcfunction(VM.L, [](lua_State *State) {
			auto *Owner = ScriptEngine::Get(State);
			Owner->Threads.Step();
			Owner->Step();
			return 0;
		}, "NestedTurn");
		lua_setglobal(VM.L, "NestedTurn");
		Run(VM, R"(
			Result = 0
			task.defer(function() NestedTurn() Result += 1 end)
			task.defer(function() Result += 10 end)
		)");
		VM.Step();
		Run(VM, "assert(Result == 1)");
		VM.Threads.Step();
		Run(VM, "assert(Result == 11)");

		const auto Owner = std::make_shared<Script>();
		Owner->SetParent(World);
		Owner->SetSource(R"(
			task.defer(function() script.Name = "First" end)
			task.defer(function() script.Name = "Unexpected" end)
			task.delay(100, function() script.Name = "Unexpected" end)
		)");
		VM.RunBootstrapScript(Owner);
		VM.Step();
		const auto Generation = Owner->GetExecutionGeneration();
		VM.Threads.RetireOwner(Owner->GetObjectId(), Generation + 1);
		Check(Owner->GetName() == "First" && VM.Threads.GetQueueMetrics().Deferred == 1,
			"another generation retired surviving work");
		VM.Threads.RetireOwner(Owner->GetObjectId(), Generation);
		VM.Step();
		const auto Stats = VM.Threads.GetQueueMetrics();
		Check(Owner->GetName() == "First" && !Stats.Scheduled && !Stats.Deferred,
			"owner retirement missed a carried entry");
	}

	void RootsAndEffectsProgress() {
		auto World = std::make_shared<DataModel>();
		ScriptEngine VM(World, {}, RuntimeMode::Offline, {.Tasks = {.Capacity = 1, .PerTurn = 3}});
		Run(VM, R"(
			Count = 0
			local function Visit()
				Count += 1
				if Count < 10 then task.defer(Visit) end
			end
			task.defer(Visit)
		)");
		auto Root = std::make_shared<Script>();
		Root->SetRunContext(Enums::RunContext::Server);
		Root->SetParent(World);
		Root->SetSource(R"(
			local Scope = Reactive.Scope()
			local State = Scope:Value(0)
			Scope:Observer(State):OnChange(function() script.Name = "Effect" end)
			State:Set(1)
			script.Name = "Root"
		)");
		VM.ScriptQueue.insert(Root);
		VM.Step();
		Check(Root->GetName() == "Effect" && Root->Status == ScriptStatus::Finished,
			"replenishing deferrals starved a root or its reactive flush");
		Run(VM, "assert(Count == 3)");
		VM.Step();
		VM.Step();
		Run(VM, "assert(Count == 9)");
		VM.Step();
		Run(VM, "assert(Count == 10)");
		const auto Stats = VM.Threads.GetQueueMetrics();
		Check(Stats.LimitedTurns == 3 && Stats.PeakPending == 1 && Stats.LastTurn.Resumed == 1 &&
			!Stats.Deferred && !Stats.RejectedFull, "pending capacity changed aggregate service");
	}

	void PausedAndStoppedTurns() {
		auto World = std::make_shared<DataModel>();
		ScriptEngine VM(World, {}, RuntimeMode::Offline, {.Tasks = {.PerTurn = 1}});
		auto Root = std::make_shared<Script>();
		Root->SetParent(World);
		Root->SetSource("script.Name = 'Continued'");
		VM.ScriptQueue.insert(Root);
		VM.GameplayExecutionBudget = std::chrono::milliseconds::zero();
		Check(!VM.ArmRootScriptDebug(Root), "unbounded debug turn accepted");
		VM.GameplayExecutionBudget = std::chrono::milliseconds::max();
		Check(VM.ArmRootScriptDebug(Root), "debug root rejected");
		Run(VM, R"(
			Count = 0
			task.defer(function() Count += 1 end)
			task.defer(function() Count += 1 end)
		)");
		VM.Step();
		Check(VM.GetPausedRootLine() && VM.HasRootDebugBudget(), "root did not pause within its deadline");
		VM.Step();
		VM.Threads.Step();
		Run(VM, "assert(Count == 1)");
		VM.ResumeRootScriptDebug(false);
		VM.Step();
		Run(VM, "assert(Count == 2)");
		Check(Root->GetName() == "Continued", "debug resume lost its owner");

		lua_pushcfunction(VM.L, [](lua_State *State) {
			ScriptEngine::Get(State)->ShutdownRuntime();
			return 0;
		}, "StopRuntime");
		lua_setglobal(VM.L, "StopRuntime");
		Run(VM, R"(
			task.defer(StopRuntime)
			task.defer(function() Count = -1 end)
			task.delay(10, function() Count = -1 end)
		)");
		VM.Step();
		const auto Stats = VM.Threads.GetQueueMetrics();
		Check(VM.IsStopping() && !Stats.Scheduled && !Stats.Deferred && !VM.Threads.IsStepping(),
			"shutdown left carried tasks or a stuck turn");
	}

	void RootAddedByTask() {
		auto World = std::make_shared<DataModel>();
		HeadlessRenderer Renderer{Vector2(800, 600)};
		Engine Runtime{World, &Renderer};
		auto Root = std::make_shared<Script>();
		Root->SetSource("script.Name = 'Activated'");
		auto &VM = *Runtime.Script;
		StackValue<std::shared_ptr<Instance>>::Push(VM.L, Root);
		lua_setglobal(VM.L, "NewRoot");
		Run(VM, "task.defer(function() NewRoot.Parent = game end)");
		VM.Step();
		Check(Root->GetName() == "Activated", "script snapshot moved ahead of ready callbacks");
	}
} // namespace

int main() {
	try {
		BootstrapNativeRuntimeSchema();
		FileLinkActivation(false);
		FileLinkActivation(true);
		ReopenedProjectActivation();
		InterruptedActivation();
		LimitProfiles();
		SharedAllowance();
		CarriedTasks();
		ReentryAndRetirement();
		RootsAndEffectsProgress();
		PausedAndStoppedTurns();
		RootAddedByTask();
		SDL_Quit();
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Runtime:Scheduling] " << Error.what() << '\n';
		SDL_Quit();
		return 1;
	}
}
