// SPDX-License-Identifier: MPL-2.0
#include "Host.hpp"
#include "gargantuan/classes/ModuleScript.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace Edge {
	void Check(bool Condition, std::string Message) {
		if (!Condition) throw std::runtime_error(std::move(Message));
	}

	std::string Read(std::string_view File) {
		const std::string Path = "tests/edge400/" + std::string(File);
		std::ifstream Stream(Path);
		Check(bool(Stream), "cannot open " + Path);
		std::string Text(std::istreambuf_iterator<char>{Stream}, {});
		std::erase(Text, '\r');
		return Text;
	}

	// Only the selected body is compiled. A syntax error in a different probe
	// cannot prevent reproducing this one.
	std::string Section(std::string_view Source, std::string_view Label) {
		const std::string Header = "-- " + std::string(Label) + "\n";
		auto Begin = Source.find(Header);
		Check(Begin != Source.npos, "missing section " + std::string(Label));
		Begin += Header.size();
		Check(Source.find(Header, Begin) == Source.npos, "duplicate section " + std::string(Label));
		const auto End = Source.find(std::string("\n-- ") + Label.front(), Begin);
		return std::string(Source.substr(Begin, End - Begin)) + "\n";
	}

	void AddModule(const std::shared_ptr<DataModel> &World, std::string Name, std::string Source) {
		auto Module = std::make_shared<ModuleScript>();
		Module->SetName(Name);
		Module->SetSource(Source);
		Module->SetParent(World);
	}

	void ConfigureWorld(const std::shared_ptr<DataModel> &World) {
		// Optional shipped player policy could add characters, controller
		// bindings and camera motion to otherwise empty test scenes.
		const auto Service = std::dynamic_pointer_cast<Players>(World->GetService("Players"));
		Check(bool(Service), "Players service");
		Service->SetDefaultControllerEnabled(false);
		Service->SetDefaultCameraEnabled(false);
		Service->SetCharacterAutoLoads(false);
	}

	Probe::Probe(const std::string &Value) : Id(Value), Number(std::stoi(Value)) {
		Check(
			Id.size() == 3 && Id.find_first_not_of("0123456789") == Id.npos && Number >= 1 && Number <= 400,
			"use a three-digit edge ID in 001..400"
		);
		std::string Group;
		for (const auto &[Upper, Name] : std::initializer_list<std::pair<int, const char *>>{
				 {60, "Lifecycle"},
				 {120, "Multiplayer"},
				 {165, "Physics"},
				 {205, "Persistence"},
				 {245, "Scheduling"},
				 {280, "Terrain"},
				 {310, "GuiInput"},
				 {340, "Lifetime"},
				 {380, "Interaction"},
				 {400, "Extreme"}
			 })
			if (Number <= Upper) {
				Group = Name;
				break;
			}
		Source = Section(Read(Group + ".luau"), "@" + Id);
		Support = Read("Common.luau");
		std::cout << "[Edge:Begin] " << Id << ' ' << Group << '\n';
	}

	void Probe::Attach(Engine &Runtime, std::string Role) {
		Runtime.ProcessService->Alive = true;
		Runtime.SetDevelopmentClock([this] { return Now; });
		Runtime.Script->RuntimeDiagnostic = [this, Role = std::move(Role)](std::string Level, std::string Message) {
			Receive(Role, Level, Message);
		};
	}

	void Probe::Receive(const std::string &Role, const std::string &Level, const std::string &Message) {
		const auto RoleTag = Role.empty() ? std::string{} : " [" + Role + "]";
		if (Message.starts_with("[Edge:Input] ")) {
			Actions.push_back(Message.substr(13));
		} else if (Message.starts_with("[Edge:Done] ")) {
			++Finishes;
			Observations.push_back(Message.substr(12) + RoleTag);
		} else if (Message.starts_with("[Edge:Error] ") || Message.starts_with("[Edge:Fault] ")) {
			Problems.push_back(Message + RoleTag);
		} else if ((Number == 223 && Message.find("[Runtime:Task]") != Message.npos) ||
				   (Number == 224 && Message.starts_with("[Long]")) ||
				   (Number == 225 && Message.starts_with("[Many]"))) {
			Specials.push_back(Message);
		} else if (Level == "Error" || Message.starts_with("[Runtime:Task]")) {
			// Only the two intentionally invalid reactive updates may diagnose.
			if ((Number == 369 || Number == 371) && Message.find("Reactive") != Message.npos)
				Specials.push_back(Message);
			else
				Problems.push_back(Message + RoleTag);
		}
	}

	void Probe::Verify() const {
		if (!Problems.empty()) throw std::runtime_error(Problems.front());
	}

	void Probe::Tick() {
		Verify();
		Check(++Steps < 20000 && Clock::now() < Deadline, "fixture deadline exceeded");
		Now += 16666667ns;
	}

	std::shared_ptr<Script>
	Probe::Start(Engine &Runtime, const std::string &Text, Enums::RunContext Context, bool Wrap) {
		auto Driver = std::make_shared<Script>();
		Driver->SetName("Edge" + Id + "_" + std::to_string(Finishes));
		Driver->SetRunContext(Context);
		std::string Program = Text;
		if (Wrap) {
			Program = Support + "\nlocal function Exercise()\n" + Text + R"(
end
local Good, Problem = pcall(Exercise)
if Good then
	Finish()
else
	warn("[Edge:Error] " .. tostring(Problem))
end
)";
		}
		Driver->SetSource(Program);
		Driver->SetParent(Runtime.DataModel);
		Runtime.Script->RunBootstrapScript(Driver);
		Check(Driver->Status != ScriptStatus::Error, Driver->ErrorMessage);
		Verify();
		return Driver;
	}

	void Probe::Await(const std::function<void()> &Advance, int Count) {
		while (Finishes < Count)
			Advance();
		Check(Finishes == Count, "duplicate completion");
		Verify();
	}
} // namespace Edge

int main(int Argc, char **Argv) {
	using namespace Edge;
	std::cout << std::unitbuf;
	try {
		const bool Reduced = Argc == 3 && std::string_view(Argv[2]) == "--repro";
		Check(Argc == 2 || Reduced, "expected ID [--repro]");
		Check(SDL_Init(0), "SDL headless initialization failed");
		BootstrapNativeRuntimeSchema();
		Probe Case(Argv[1]);
		if (Reduced) {
			Case.Source = Edge::Section(Edge::Read("Repros.luau"), "@" + Case.Id);
			Case.Observations.push_back("reduced");
		}
		const auto Id = Case.Number;
		if ((Id >= 61 && Id <= 120) || (Id >= 393 && Id <= 395))
			Peers(Case);
		else
			Local(Case);
		Case.Verify();
		Check(Case.Finishes > 0 && Case.Actions.empty(), "missing completion or undelivered host action");
		std::string Evidence;
		for (const auto &Item : Case.Observations) {
			if (!Evidence.empty()) Evidence += " / ";
			Evidence += Item;
		}
		const auto Checked = std::ranges::any_of(Case.Observations, [](const std::string &Item) {
			return Item.starts_with("checks=") && Item.size() > 7 && Item[7] >= '1' && Item[7] <= '9';
		});
		Check(Checked, "case completed without an assertion");
		SDL_Quit();
		std::cout << "[Edge:Pass] " << Case.Id << " frames=" << Case.Steps << ' ' << Evidence << '\n';
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Edge:Fail] " << (Argc >= 2 ? Argv[1] : "???") << ' ' << Error.what() << '\n';
		SDL_Quit();
		return 1;
	}
}
