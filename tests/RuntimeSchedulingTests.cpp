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
} // namespace

int main() {
	try {
		BootstrapNativeRuntimeSchema();
		FileLinkActivation(false);
		FileLinkActivation(true);
		ReopenedProjectActivation();
		InterruptedActivation();
		LimitProfiles();
		SDL_Quit();
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Runtime:Scheduling] " << Error.what() << '\n';
		SDL_Quit();
		return 1;
	}
}
