// SPDX-License-Identifier: MPL-2.0
#include "Host.hpp"
#include "gargantuan/classes/Player.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/gui/GuiRuntime.hpp"
#include "gargantuan/persistence/LocalPersistenceProvider.hpp"
#include "gargantuan/services/Players.hpp"

#include <filesystem>
#include <sstream>
#include <thread>
#include <utility>

namespace Edge {
	namespace {
		void Input(Engine &Runtime, const std::string &Line) {
			std::istringstream Fields(Line);
			std::string Command;
			Fields >> Command;
			if (Command == "Click" || Command == "Down" || Command == "Up" || Command == "Move") {
				int Id;
				float X, Y;
				Check(bool(Fields >> Id >> X >> Y), "bad pointer input");
				auto Route = [&](GuiPointerAction Action) {
					(void)Runtime.Gui->ProcessPointer(
						{Id,
						 Id == 0 ? Enums::GuiPointerType::Mouse : Enums::GuiPointerType::Touch,
						 Enums::GuiPointerButton::Primary,
						 Action,
						 Vector2(X, Y)}
					);
				};
				if (Command == "Click" || Command == "Down") Route(GuiPointerAction::Down);
				if (Command == "Click" || Command == "Up") Route(GuiPointerAction::Up);
				if (Command == "Move") Route(GuiPointerAction::Move);
			} else if (Command == "FocusLost") {
				(void)Runtime.ProcessEvent(FocusEvent{false});
			} else if (Command == "Resize") {
				(void)Runtime.ProcessEvent(WindowResizeEvent{480, 720});
			} else if (Command == "Delta") {
				(void)Runtime.ProcessEvent(PointerMoveEvent{{1}, {12, 14}, {2, 4}});
				(void)Runtime.ProcessEvent(PointerMoveEvent{{1}, {19, 11}, {7, -3}});
			} else if (Command == "Mouse") {
				for (const auto Edge : {ButtonState::Pressed, ButtonState::Released})
					(void)Runtime.ProcessEvent(PointerButtonEvent{{1}, PointerButton::Left, Edge, {2, 2}});
			} else if (Command == "Key") {
				std::string Key, Action;
				Check(bool(Fields >> Key >> Action), "bad key input");
				const auto Code = Key == "A"		? LogicalKey::A
								  : Key == "B"		? LogicalKey::B
								  : Key == "Space"	? LogicalKey::Space
								  : Key == "Return" ? LogicalKey::Return
													: LogicalKey::Unknown;
				Check(Code != LogicalKey::Unknown, "unknown key");
				auto Send = [&](ButtonState State, bool Repeat = false) {
					(void)Runtime.ProcessEvent(
						KeyEvent{.Device = {1}, .Logical = Code, .State = State, .Repeat = Repeat}
					);
				};
				if (Action != "Up") Send(ButtonState::Pressed);
				if (Action == "Repeat") Send(ButtonState::Pressed, true);
				if (Action != "Down") Send(ButtonState::Released);
			} else if (Command == "Players") {
				Check(
					Runtime.Players->CreateSessionPlayer({"edge", "one"}) &&
						Runtime.Players->CreateSessionPlayer({"edge", "two"}),
					"create players"
				);
			} else
				Check(false, "unrecognized input " + Line);
		}

		void Step(Probe &Case, Engine &Runtime) {
			Case.Tick();
			for (const auto &Line : std::exchange(Case.Actions, {}))
				Input(Runtime, Line);
			Runtime.Step();
			Case.Verify();
			// Let actual asynchronous providers and compute workers return. Simulation
			// and task clocks still move by exactly one fixed interval per host step.
			if (Case.Steps > 4) std::this_thread::sleep_for(1ms);
		}

		void Execute(Probe &Case, Engine &Runtime, const std::string &Code, bool Client = false) {
			const int Goal = Case.Finishes + 1;
			const auto Script = Case.Start(
				Runtime, Code, Client ? Enums::RunContext::Client : Enums::RunContext::Server
			);
			if (Case.Number == 222) {
				const auto Snapshot = Runtime.Script->Threads.GetQueueMetrics();
				Check(Snapshot.AtWarning && Snapshot.Deferred == 3, "advisory threshold was never crossed");
			}
			Case.Await([&] { Step(Case, Runtime); }, Goal);
		}

		struct Origin {
			std::filesystem::path Directory = std::filesystem::temp_directory_path() /
											  ("engine-edge-" +
											   std::to_string(Clock::now().time_since_epoch().count()));
			Origin() {
				Check(std::filesystem::create_directory(Directory), "could not create isolated project");
			}
			~Origin() {
				std::error_code Ignored;
				std::filesystem::remove_all(Directory, Ignored);
			}
		};

		void SaveAndReopen(Probe &Case) {
			Origin Root;
			DiskFilesystem Disk(Root.Directory);
			HeadlessRenderer Renderer(Vector2(800, 600));
			{
				auto ProjectFile = Project::fromInit(&Disk, "Temporary");
				auto World = ProjectFile.DeserializeGame();
				World->InitializeLoadedProjectRevision();
				ConfigureWorld(World);
				Engine Runtime(World, &Renderer);
				Case.Attach(Runtime, "Author");
				const auto Author = Case.Start(Runtime, Section(Case.Source, ":Author"));
				Case.Await([&] { Step(Case, Runtime); }, 1);
				Author->Destroy();
				const auto Snapshot = ProjectFile.CaptureGame(World, World->GetAuthoritativeRevision());
				ProjectFile.PersistGameAtomically(Snapshot);
				if (Case.Number == 199)
					Check(World->FindFirstDescendant("HiddenLeaf") != nullptr, "save changed live hierarchy");
			}
			auto Reopened = Project::fromExisting(&Disk).DeserializeGame();
			Reopened->InitializeLoadedProjectRevision();
			ConfigureWorld(Reopened);
			Engine Runtime(Reopened, &Renderer);
			Case.Attach(Runtime, "Reopen");
			Execute(Case, Runtime, Section(Case.Source, ":Reopen"));
		}

		std::shared_ptr<Script> Queue(Engine &Runtime, std::string Name, std::string Code, bool Enabled = true) {
			auto Value = std::make_shared<Script>();
			Value->SetSource(Code);
			Value->SetName(Name);
			Value->SetEnabled(Enabled);
			Value->SetParent(Runtime.DataModel);
			return Value;
		}

		void Scripts(Probe &Case, Engine &Runtime) {
			const auto Id = Case.Number;
			const auto Owner = Section(Case.Source, ":Owner");
			const auto Test = Section(Case.Source, ":Test");
			if (Id == 232) {
				Queue(Runtime, "Left", Owner);
				Queue(Runtime, "Right", Owner);
			} else if (Id == 233) {
				// The template stays outside the running graph until the root clones it.
				auto Template = std::make_shared<Script>();
				Template->SetName("Template");
				Template->SetArchivable(true);
				Template->SetSource("game:SetAttribute('StartFrame', game:GetAttribute('Frame'))");
				Template->SetParent(Runtime.DataModel->GetService("ReplicatedStorage"));
				Queue(Runtime, "Launcher", Owner);
			} else if (Id == 234) {
				// Symmetric actors avoid relying on an unordered queue's iteration order.
				auto Template = std::make_shared<Script>();
				Template->SetName("Template");
				Template->SetArchivable(true);
				Template->SetSource("game:SetAttribute('Survived', true)");
				Template->SetParent(Runtime.DataModel->GetService("ReplicatedStorage"));
				Queue(Runtime, "Left", Owner);
				Queue(Runtime, "Right", Owner);
			} else if (Id == 235) {
				auto Disabled = Queue(Runtime, "Owner", Owner, false);
				Disabled->SetEnabled(true);
			} else if (Id == 236) {
				Queue(Runtime, "Owner", Owner);
			} else {
				const auto Issuer = Case.Start(
					Runtime, "script.Name = 'Owner'\n" + Case.Support + "\n" + Owner, Enums::RunContext::Server, false
				);
				if (Id == 337) {
					auto Holders = [&] {
						return Runtime.Workspace->PumpSpatialCollision(SpatialResidencyClock::now(), 8).Holders;
					};
					Check(Holders() == 8, "issuer did not hold eight observations");
					Issuer->Destroy();
					Check(Holders() == 0, "retired issuer retained demand");
					Case.Observations.push_back("holders=8->0");
				}
			}
			Execute(Case, Runtime, Test);
		}

		void Diagnostic(Probe &Case, Engine &Runtime) {
			const auto Id = Case.Number;
			if (Id == 222) {
				auto Queue = Runtime.Script->Threads.GetQueueMetrics();
				Check(
					Queue.PeakPending == 3 && !Queue.RejectedFull && !Queue.AtWarning && Queue.Deferred == 0,
					"advisory threshold changed admission or drain"
				);
				Case.Observations.push_back("pending=3->0 warning=on->off");
			}
			if (Id >= 223 && Id <= 225) {
				Check(Case.Specials.size() == 1, "diagnostic count");
				const auto &Text = Case.Specials.front();
				if (Id == 223)
					Check(
						Text.starts_with("[Runtime:Task] ") && Text.size() <= 1024 + 15 && Text.size() >= 1000 &&
							Text.find("TaskTail") == Text.npos,
						"task diagnostic boundary"
					);
				if (Id == 224)
					Check(
						Text.starts_with("[Long]\t<table>\t") && Text.size() <= 512 + 15 && Text.size() >= 500 &&
							Text.find("LongTail") == Text.npos,
						"single-argument limit"
					);
				if (Id == 225)
					Check(
						Text.size() <= 2048 && Text.size() >= 2000 && Text.find("ManyTail") == Text.npos, "record limit"
					);
				Case.Observations.push_back("diagnosticBytes=" + std::to_string(Text.size()));
			}
		}
	} // namespace

	void Local(Probe &Case) {
		const auto Id = Case.Number;
		if (Id >= 198 && Id <= 205) return SaveAndReopen(Case);
		if ((Id >= 166 && Id <= 197) || Id == 392) Case.Support += "\n" + Read("Storage.luau");
		if ((Id >= 246 && Id <= 275) || Id == 280 || (Id >= 356 && Id <= 359))
			Case.Support += "\n" + Read("Samples.luau");
		if (Id >= 281 && Id <= 310) Case.Support += "\n" + Read("Controls.luau");
		if (Id >= 341 && Id <= 380) Case.Support += "\n" + Read("Integration.luau");
		EngineProviderConfiguration Options;
		Options.Persistence = MakeMemoryPersistenceProvider();
		// Create real session players with no pre-existing offline LocalPlayer.
		if (Id == 374 || Id == 375) Options.Mode = RuntimeMode::NetworkServer;
		if (Id == 210) Options.Limits.Tasks.PerTurn = 1;
		if (Id == 211) Options.Limits.Tasks.PerTurn = 4;
		if (Id == 221) Options.Limits.Tasks.Capacity = 2;
		if (Id == 222) Options.Limits.Tasks = {.Capacity = 4, .WarningAt = 2};
		if (Id == 243) Options.Limits.Tasks.PerTurn = 5;
		auto World = std::make_shared<DataModel>();
		ConfigureWorld(World);
		HeadlessRenderer Renderer(Vector2(800, 600));
		Engine Runtime(World, &Renderer, {}, Options);
		Case.Attach(Runtime);
		if (Id == 281) Runtime.Gui->SetViewport({800, 600, 2.f, {10, 20, 30, 40}});
		if (Id == 286) {
			const std::vector<std::uint8_t> Pixels(8 * 2 * 4, 255);
			const auto Image = Runtime.Gui->RegisterImage("edge/strip", 8, 2, Pixels);
			Check(!Image.empty() && Image.find('"') == Image.npos, "in-memory image registration");
			Case.Support += "\nlocal Strip = \"" + Image + "\"\n";
		}
		Step(Case, Runtime); // Zero-delta warmup. No test scripts have run yet.
		if (Id >= 237 && Id <= 239) {
			AddModule(World, "Good", "game:SetAttribute('ModuleRan', true) return {Number = 91}");
			AddModule(World, "Syntax", "local = ?");
			AddModule(World, "Failure", "error('module stopped')");
		}
		if (Id == 241 || Id == 242 || Id == 338 || Id == 339 || Id == 391)
			AddModule(
				World,
				"Kernel",
				Id == 242 ? R"(
				return function(Input)
					local Output = buffer.create(3)
					buffer.writeu8(Output, 0, game == nil and 1 or 0)
					buffer.writeu8(Output, 1, Instance == nil and 1 or 0)
					buffer.writeu8(Output, 2, task == nil and 1 or 0)
					return Output
				end
			)"
						  : "return function(Input) return Input end"
			);
		if (Case.Source.find("-- :Owner\n") != std::string::npos)
			Scripts(Case, Runtime);
		else
			Execute(Case, Runtime, Case.Source, (Id >= 281 && Id <= 310) || Id == 397);
		Diagnostic(Case, Runtime);
	}
} // namespace Edge
