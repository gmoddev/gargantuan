#include "gargantuan/classes/Character.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/Player.hpp"
#include "gargantuan/classes/RemoteEvent.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/network/RemoteSignal.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "gargantuan/services/Players.hpp"
#include "gargantuan/services/RunService.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <SDL3/SDL_log.h>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
	using namespace gargantuan;
	int Failures = 0;
	int SignalErrors = 0;
	void Check(bool Condition, const char *Message) {
		if (!Condition) {
			++Failures;
			std::cerr << "FAIL: " << Message << '\n';
		}
	}
	struct LogCapture {
		SDL_LogOutputFunction Previous = nullptr;
		void *PreviousData = nullptr;
		LogCapture() {
			SDL_GetLogOutputFunction(&Previous, &PreviousData);
			SDL_SetLogOutputFunction(
				[](void *Data, int Category, SDL_LogPriority Priority, const char *Message) {
					auto &Self = *static_cast<LogCapture *>(Data);
					const std::string_view Text = Message ? Message : "";
					if (Text.find("Signal error:") != std::string_view::npos ||
						Text.find("Signal argument error:") != std::string_view::npos)
						++SignalErrors;
					if (Self.Previous) Self.Previous(Self.PreviousData, Category, Priority, Message);
				},
				this
			);
		}
		~LogCapture() {
			SDL_SetLogOutputFunction(Previous, PreviousData);
		}
	};
	std::size_t Connections(const std::shared_ptr<BaseSignal> &Signal) {
		return std::count_if(Signal->Connections.begin(), Signal->Connections.end(), [](const auto &Connection) {
			return Connection && Connection->Connected;
		});
	}
	bool Execute(ScriptEngine &Engine, const std::string &Source, const std::shared_ptr<Script> &ScriptValue = {}) {
		const auto Bytecode = Luau::compile(ScriptValue ? "local script = ...\n" + Source : Source);
		const int Loaded = luau_load(Engine.L, "sample-control-lifecycle", Bytecode.data(), Bytecode.size(), 0);
		ScriptSecurityScope Security(ScriptSecurityContext::ServerRuntime());
		if (Loaded == LUA_OK && ScriptValue) StackValue<std::shared_ptr<Script>>::Push(Engine.L, ScriptValue);
		const int Status = Loaded == LUA_OK ? lua_pcall(Engine.L, ScriptValue ? 1 : 0, 0, 0) : Loaded;
		if (Status != LUA_OK) std::cerr << "LUAU: " << lua_tostring(Engine.L, -1) << '\n';
		lua_settop(Engine.L, 0);
		return Status == LUA_OK;
	}
}

int main(int Argc, char **Argv) {
	try {
		BootstrapNativeRuntimeSchema();
		if (Argc != 2) throw std::invalid_argument("Expected exact samples/PhysicsMechanicalSystems/Control.luau path");
		std::ifstream Input(Argv[1], std::ios::binary);
		const std::string Source{std::istreambuf_iterator<char>(Input), {}};
		if (Source.empty()) throw std::runtime_error("Cannot read sample control source");
		LogCapture Capture;
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto PlayersService = std::dynamic_pointer_cast<Players>(Game->GetService("Players"));
		auto Run = std::dynamic_pointer_cast<RunService>(Game->GetService("RunService"));
		auto Storage = Game->GetService("ReplicatedStorage");
		auto Remote = std::make_shared<RemoteEvent>();
		Remote->SetName("PhysicsDrive");
		Remote->SetParent(Storage);
		auto Vehicle = std::make_shared<Folder>();
		Vehicle->SetName("PhysicsVehicle");
		Vehicle->SetParent(World);
		auto Chassis = std::make_shared<Part>();
		Chassis->SetName("Chassis");
		Chassis->SetAnchored(true);
		Chassis->SetParent(Vehicle);
		auto ScriptValue = std::make_shared<Script>();
		ScriptValue->SetName("SampleControl");
		ScriptValue->SetParent(Game);
		ScriptEngine Engine(Game);
		const auto BeforeStep = Connections(Run->PreSimulation);
		const auto BeforeRemote = Connections(Remote->GetOnPlayerEvent());
		const auto BeforeRemoving = Connections(PlayersService->PlayerRemoving);
		Check(
			Execute(Engine, Source, ScriptValue),
			"exact sample control source executes against real native services and Script identity"
		);
		Check(
			Connections(Run->PreSimulation) == BeforeStep + 1 &&
				Connections(Remote->GetOnPlayerEvent()) == BeforeRemote + 1 &&
				Connections(PlayersService->PlayerRemoving) == BeforeRemoving + 1,
			"sample owns one input, one lifecycle and one simulation subscription"
		);
		auto Driver = [&](const char *Subject) {
			auto PlayerValue = PlayersService->CreateSessionPlayer({"fixture", Subject});
			auto Avatar = std::make_shared<Character>();
			Avatar->SetParent(World);
			auto Root = std::make_shared<Part>();
			Root->SetAnchored(true);
			Root->SetParent(Avatar);
			Avatar->SetRootPart(Root);
			PlayerValue->SetCharacter(Avatar);
			return PlayerValue;
		};
		auto Admit = [&](const std::shared_ptr<Player> &DriverValue) {
			network::RemoteSignalPayload Payload;
			Payload.Sender = DriverValue;
			Payload.Arguments = std::make_shared<const std::vector<network::RemoteValue>>(
				std::vector<network::RemoteValue>{1.0, 0.5}
			);
			Remote->GetOnPlayerEvent()->Fire(std::move(Payload));
			Run->PreSimulation->Fire(1.0f / 60.0f);
			Check(
				Execute(Engine, R"(
				local V = game:GetService("Workspace"):FindFirstChild("PhysicsVehicle")
				assert(V:GetAttribute("Throttle") == 1 and V:GetAttribute("Steering") == 0.5)
			)"),
				"real OnPlayerEvent admits finite nearby driver input before teardown"
			);
		};
		auto RequireStopped = [&] {
			Run->PreSimulation->Fire(1.0f / 60.0f);
			Check(
				Execute(Engine, R"(
				local V = game:GetService("Workspace"):FindFirstChild("PhysicsVehicle")
				assert(V:GetAttribute("Throttle") == 0 and V:GetAttribute("Steering") == 0)
			)"),
				"retired driver releases its control lease and clears throttle and steering"
			);
		};
		const auto Removed = Driver("removed-driver");
		Admit(Removed);
		Check(PlayersService->RemoveSessionPlayer(Removed), "native session-player removal completes");
		RequireStopped();
		const auto Destroyed = Driver("destroyed-driver");
		Admit(Destroyed);
		Destroyed->Destroy();
		RequireStopped();
		ScriptValue->Destroy();
		Run->PreSimulation->Fire(1.0f / 60.0f);
		Check(
			Connections(Run->PreSimulation) == BeforeStep && Connections(Remote->GetOnPlayerEvent()) == BeforeRemote &&
				Connections(PlayersService->PlayerRemoving) == BeforeRemoving,
			"script destruction retires all sample controller subscriptions"
		);
		Game->Destroy();
	} catch (const std::exception &Error) {
		std::cerr << "FAIL: " << Error.what() << '\n';
		return 1;
	}
	Check(SignalErrors == 0, "driver and sample-script teardown emit no hidden signal errors");
	std::cout << "[Physics:SampleControl] RemovalAndDestroy=2 SignalErrors=" << SignalErrors << '\n';
	return Failures == 0 ? 0 : 1;
}
