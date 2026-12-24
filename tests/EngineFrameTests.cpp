// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"

#include <SDL3/SDL.h>
#include <chrono>
#include <cmath>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
	using namespace gargantuan;
	using namespace std::chrono_literals;

	void Check(bool Good, const char *Message) {
		if (!Good) throw std::runtime_error(Message);
	}

	struct RecordingRenderer final : BaseRenderer {
		std::function<void()> OnDraw;
		bool LastFull = false;
		bool Destroyed = false;

		void Draw(RenderPublicationPtr Publication) override {
			Check(Publication && !Destroyed, "invalid draw");
			LastFull = Publication->FullResync;
			OnDraw();
		}
		void Resize(int, int) override {}
		void Destroy() override { Destroyed = true; }
		RendererCapabilities GetCapabilities() const override { return {false, false}; }
		std::pair<std::uint32_t, std::uint32_t> GetViewportSize() const override { return {800, 600}; }
	};

	// M = queued mutation, P/O = pre/post simulation, R = pre-render,
	// D = drawing the immutable publication, S = root Script.
	struct Frame {
		std::string Trace;
		std::chrono::steady_clock::time_point Time{10s};
		float Delta = -1.0f;
		char StopAt = 0;
		char ThrowAt = 0;
		bool ContextRestored = false;
		std::shared_ptr<DataModel> World = std::make_shared<DataModel>();
		RecordingRenderer Renderer;
		Engine Runtime;

		explicit Frame(Enums::RunContext Context = Enums::RunContext::Server, RuntimeLimits Limits = {})
			: Runtime(World, &Renderer, {}, {.Limits = Limits}) {
			Runtime.ProcessService->Alive = true;
			Runtime.SetDevelopmentClock([this] { return Time; });
			Runtime.RunService->PreSimulation->Connect([this](float Elapsed) {
				Delta = Elapsed;
				Visit('P');
			});
			Runtime.RunService->PostSimulation->Connect([this](float) { Visit('O'); });
			Runtime.RunService->PreRender->Connect([this](float) { Visit('R'); });
			Renderer.OnDraw = [this] { Visit('D'); };
			auto Root = std::make_shared<Script>();
			Root->SetRunContext(Context);
			Root->SetSource(R"(
				assert(not pcall(function() workspace:Destroy() end))
				script.Name = "AfterDraw"
			)");
			Root->GetPropertyChangedSignal("Name")->Connect([this](std::monostate) { Visit('S'); });
			Root->SetParent(World);
		}

		void Visit(char Phase) {
			Trace += Phase;
			if (Phase == ThrowAt) throw std::runtime_error("frame probe");
			if (Phase == StopAt) {
				const auto Before = GetCurrentScriptSecurityContext();
				Runtime.Destroy();
				const auto &After = GetCurrentScriptSecurityContext();
				ContextRestored = Before.Domain == After.Domain && Before.IssuingScript == After.IssuingScript &&
					Before.ExecutionGeneration == After.ExecutionGeneration &&
					(Phase != 'S' || (After.Domain != ScriptExecutionDomain::Core &&
						!After.HasCapability(ScriptCapability::ProcessControl)));
			}
		}

		void ExpectFailure(char Phase) {
			ThrowAt = Phase;
			Trace.clear();
			bool Caught = false;
			try {
				Runtime.Step();
			} catch (const std::runtime_error &Error) {
				Caught = std::string_view(Error.what()) == "frame probe";
			}
			Check(Caught, "frame swallowed a callback exception");
			ThrowAt = 0;
		}
	};

	void OrderedFrameAndRecovery() {
		Frame Test;
		auto Subject = std::make_shared<Folder>();
		Subject->SetParent(Test.World);
		Subject->GetPropertyChangedSignal("Name")->Connect([&](std::monostate) { Test.Visit('M'); });
		const auto Completion = Test.Runtime.Mutations.Submit(
			UpdatePropertyCommand{Subject->GetObjectId(), "Name", std::string("Ready")});
		Test.Runtime.ProcessService->Alive = false;
		Test.Runtime.Step();
		Check(!Completion->IsReady() && Test.Trace.empty() && Test.Runtime.GetSimulationTick() == 0,
			"stopped process advanced frame work");
		Test.Runtime.ProcessService->Alive = true;
		Test.Runtime.Step();
		Check(Completion->IsReady() && Completion->Wait().Succeeded(), "mutation did not complete");
		Check(Test.Trace == "MPORDS" && Test.Delta == 0 && Test.Runtime.GetSimulationTick() == 1 &&
			Test.Renderer.LastFull, "first frame order or initial clock changed");

		Test.Time += 16ms;
		Test.ExpectFailure('D');
		Check(Test.Trace == "PORD" && std::abs(Test.Delta - 0.016f) < 1.0e-6f, "failed draw changed phase order");
		Test.Time += 16ms;
		Test.Trace.clear();
		Test.Runtime.Step();
		Check(Test.Renderer.LastFull && Test.Trace == "PORD" && Test.Runtime.GetSimulationTick() == 3 &&
			std::abs(Test.Delta - 0.032f) < 1.0e-6f, "draw failure lost full resync or advanced the completed clock");

		Test.ExpectFailure('P');
		Check(Test.Trace == "P", "pre-simulation exception allowed later phases");
		Test.Trace.clear();
		Test.Runtime.Step();
		Check(Test.Trace == "PORD" && Test.Delta == 0, "frame did not recover from pre-simulation failure");
	}

	void DestructionStopsFrame() {
		const std::string Expected = "PORDS";
		for (const auto Phase : Expected) {
			Frame Test;
			Test.StopAt = Phase;
			std::weak_ptr<ScriptEngine> VM = Test.Runtime.Script;
			Test.Runtime.Step();
			Test.Runtime.Step();
			const auto Prefix = Expected.substr(0, Expected.find(Phase) + 1);
			if (!Test.Renderer.Destroyed || !VM.expired() || !Test.ContextRestored ||
				!Test.Runtime.WorldRoot->GetDestroyed() || Test.Trace != Prefix) {
				std::cerr << "[Runtime:Frame] stop=" << Phase << " trace=" << Test.Trace
					<< " rendererDestroyed=" << Test.Renderer.Destroyed << " engineOwner=" << bool(Test.Runtime.Script)
					<< " owners=" << VM.use_count() << '\n';
				throw std::runtime_error("later work ran or a VM pin survived frame destruction");
			}
		}
		Frame Client(Enums::RunContext::Client);
		Client.StopAt = 'S';
		Client.Runtime.Step();
		Check(Client.ContextRestored && !Client.Runtime.Script && Client.Runtime.WorldRoot->GetDestroyed(),
			"client callback did not complete native teardown under the correct authority");
	}

	void CarriedTimerCanStopEngine() {
		enum class Entry { Frame, Scripts, Tasks };
		for (const auto Via : {Entry::Frame, Entry::Scripts, Entry::Tasks}) {
			Frame Test(Enums::RunContext::Server, {.Tasks = {.PerTurn = 1}});
			auto Probe = std::make_shared<Script>();
			Probe->SetRunContext(Enums::RunContext::Server);
			Probe->SetSource(R"(
				task.delay(0, function() script.Name = "First" end)
				task.delay(0, function()
					assert(not pcall(function() workspace:Destroy() end))
					script.Name = "Stop"
				end)
				task.delay(0, function() script.Name = "Unexpected" end)
			)");
			Probe->GetPropertyChangedSignal("Name")->Connect([&](std::monostate) {
				if (Probe->GetName() == "Stop") Test.Visit('S');
			});
			Probe->SetParent(Test.World);
			Test.Runtime.Script->RunBootstrapScript(Probe);
			Test.Runtime.Step();
			Check(Probe->GetName() == "First" && Test.Runtime.Script->Threads.GetQueueMetrics().Scheduled == 2,
				"timer fixture did not carry work");
			Test.StopAt = 'S';
			std::weak_ptr<ScriptEngine> VM = Test.Runtime.Script;
			switch (Via) {
			case Entry::Frame: Test.Runtime.Step(); break;
			case Entry::Scripts: Test.Runtime.Script->Step(); break;
			case Entry::Tasks: Test.Runtime.Script->Threads.Step(); break;
			}
			Check(Test.ContextRestored && Probe->GetName() == "Stop" && VM.expired() &&
				Test.Runtime.WorldRoot->GetDestroyed(), "timer shutdown leaked the VM or resumed a later task");
		}
	}

	void FrameOwnsSchedulerTurn() {
		Frame Test(Enums::RunContext::Server, {.Tasks = {.PerTurn = 1}});
		auto Probe = std::make_shared<Script>();
		Probe->SetRunContext(Enums::RunContext::Server);
		Probe->SetSource(R"(
			task.defer(function() script.Name = "A" end)
			task.defer(function() script.Name = "B" end)
		)");
		Probe->GetPropertyChangedSignal("Name")->Connect([&](std::monostate) {
			Test.Trace += Probe->GetName();
		});
		Probe->SetParent(Test.World);
		Test.Runtime.Script->RunBootstrapScript(Probe);
		Check(Test.Runtime.Script->Threads.GetQueueMetrics().Deferred == 2, "missing initial deferrals");
		Test.Runtime.RunService->PreSimulation->Connect([&](float) {
			Test.Runtime.Script->Threads.Step();
			Test.Runtime.Script->Step();
		});
		Test.Runtime.Step();
		const auto First = Test.Runtime.Script->Threads.GetQueueMetrics();
		if (Test.Trace != "PORDAS" || First.Deferred != 1 || First.LimitedTurns != 1)
			throw std::runtime_error("frame admitted extra or early scheduler work, trace=" + Test.Trace);
		Test.Trace.clear();
		Test.Runtime.Step();
		Check(Test.Trace == "PORDB" && !Test.Runtime.Script->Threads.GetQueueMetrics().Deferred,
			"carried task missed the next frame");
	}

	void SchedulerCannotAdvanceFrame() {
		Frame Test;
		int Attempts = 0;
		auto Probe = std::make_shared<Script>();
		Probe->SetRunContext(Enums::RunContext::Server);
		Probe->SetSource(R"(
			script.Name = "Root"
			task.defer(function() script.Name = "Deferred" end)
		)");
		Probe->GetPropertyChangedSignal("Name")->Connect([&](std::monostate) {
			++Attempts;
			Test.Runtime.Step();
		});
		Probe->SetParent(Test.World);
		Test.Runtime.Script->Step();
		Check(Attempts == 1 && Test.Runtime.GetSimulationTick() == 0 && Test.Trace == "S",
			"standalone Script turn opened a frame");
		Test.Runtime.Script->Threads.Step();
		Check(Attempts == 2 && Test.Runtime.GetSimulationTick() == 0 && Test.Trace == "S",
			"standalone task turn opened a frame");
		Test.Runtime.Step();
		Check(Test.Runtime.GetSimulationTick() == 1 && Test.Trace == "SPORD",
			"standalone scheduler left frame entry blocked");
	}

	void NestedFrame() {
		Frame Test;
		Frame Other;
		bool Attempted = false;
		Test.Runtime.RunService->PreSimulation->Connect([&](float) {
			if (Attempted) return;
			Attempted = true;
			Test.Runtime.Step();
			Other.Runtime.Step();
		});
		Test.Runtime.Step();
		Check(Attempted && Test.Runtime.GetSimulationTick() == 1 && Test.Trace == "PORDS",
			"reentrant Step started another frame");
		Check(Other.Runtime.GetSimulationTick() == 1 && Other.Trace == "PORDS",
			"per-VM guard blocked an independent Engine");
	}
} // namespace

int main() {
	try {
		BootstrapNativeRuntimeSchema();
		OrderedFrameAndRecovery();
		DestructionStopsFrame();
		NestedFrame();
		SchedulerCannotAdvanceFrame();
		FrameOwnsSchedulerTurn();
		CarriedTimerCanStopEngine();
		SDL_Quit();
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Runtime:Frame] " << Error.what() << '\n';
		SDL_Quit();
		return 1;
	}
}
