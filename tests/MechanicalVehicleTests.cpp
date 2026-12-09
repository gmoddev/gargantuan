#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/JointConstraint.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "gargantuan/services/RunService.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <SDL3/SDL_log.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace gargantuan {
	struct WorldRootTestAccess {
		static std::size_t Bodies(const WorldRoot &World) {
			return World.PartBodies.size();
		}
		static std::vector<PhysicsConstraintId> Constraints(const WorldRoot &World) {
			std::vector<PhysicsConstraintId> Result;
			for (const auto &[Object, Id] : World.ConstraintJoints)
				Result.push_back(Id);
			std::sort(Result.begin(), Result.end());
			return Result;
		}
	};
}

namespace {
	using namespace gargantuan;
	int Failures = 0;
	int SignalErrors = 0;
	struct SignalLogCapture {
		SDL_LogOutputFunction Previous = nullptr;
		void *PreviousData = nullptr;
		SignalLogCapture() {
			SDL_GetLogOutputFunction(&Previous, &PreviousData);
			SDL_SetLogOutputFunction(
				[](void *Data, int Category, SDL_LogPriority Priority, const char *Message) {
					auto &Capture = *static_cast<SignalLogCapture *>(Data);
					const std::string_view Text = Message ? Message : "";
					if (Text.find("Signal error:") != std::string_view::npos ||
						Text.find("Signal argument error:") != std::string_view::npos)
						++SignalErrors;
					if (Capture.Previous) Capture.Previous(Capture.PreviousData, Category, Priority, Message);
				},
				this
			);
		}
		~SignalLogCapture() {
			SDL_SetLogOutputFunction(Previous, PreviousData);
		}
	};
	void Check(bool Condition, const char *Message) {
		if (!Condition) {
			++Failures;
			std::cerr << "FAIL: " << Message << '\n';
		}
	}
	bool Execute(ScriptEngine &Engine, const std::string &Source) {
		const auto Bytecode = Luau::compile(Source);
		const int Loaded = luau_load(Engine.L, "physical-vehicle", Bytecode.data(), Bytecode.size(), 0);
		ScriptSecurityScope Security(ScriptSecurityContext::ServerRuntime());
		const int Status = Loaded == LUA_OK ? lua_pcall(Engine.L, 0, 0, 0) : Loaded;
		if (Status != LUA_OK) std::cerr << "LUAU: " << lua_tostring(Engine.L, -1) << '\n';
		lua_settop(Engine.L, 0);
		return Status == LUA_OK;
	}
	bool Finite(const CFrame &Frame) {
		for (int Axis = 0; Axis < 3; ++Axis) {
			if (!std::isfinite(Frame.Position[Axis])) return false;
			for (int Row = 0; Row < 3; ++Row)
				if (!std::isfinite(Frame.Rotation[Axis][Row])) return false;
		}
		return true;
	}
}

int main(int Argc, char **Argv) {
	try {
		BootstrapNativeRuntimeSchema();
		if (Argc != 2) {
			std::cerr << "Expected path to assets/examples/physical-vehicle.luau\n";
			return 1;
		}
		std::ifstream Input(Argv[1], std::ios::binary);
		const std::string Source{std::istreambuf_iterator<char>(Input), {}};
		if (Source.empty()) {
			std::cerr << "Cannot read authored vehicle fixture\n";
			return 1;
		}
		SignalLogCapture SignalLog;
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto Run = std::dynamic_pointer_cast<RunService>(Game->GetService("RunService"));
		ScriptEngine Engine(Game);
		if (!World || !Run) return 1;
		auto ConnectedControllers = [&] {
			return std::count_if(
				Run->PreSimulation->Connections.begin(),
				Run->PreSimulation->Connections.end(),
				[](const auto &Connection) { return Connection && Connection->Connected; }
			);
		};
		const auto BaselineConnections = ConnectedControllers();
		const auto BaselineSignalSlots = Run->PreSimulation->Connections.size();
		Check(Execute(Engine, Source), "ordinary server Luau authors the full four-wheel vehicle and course");
		Check(
			ConnectedControllers() == BaselineConnections + 1,
			"authored vehicle installs exactly one PreSimulation controller connection"
		);
		auto Vehicle = World->FindFirstDescendant("PhysicsVehicle");
		auto Chassis = std::dynamic_pointer_cast<Part>(World->FindFirstDescendant("Chassis"));
		if (!Vehicle || !Chassis || !Run) return 1;
		std::array<std::shared_ptr<Part>, 4> Carriers;
		std::array<std::shared_ptr<Part>, 4> Tires;
		for (int Index = 0; Index < 4; ++Index) {
			Carriers[Index] = std::dynamic_pointer_cast<Part>(
				Vehicle->FindFirstDescendant("SuspensionCarrier" + std::to_string(Index + 1))
			);
			Tires[Index] = std::dynamic_pointer_cast<Part>(
				Vehicle->FindFirstDescendant("Tire" + std::to_string(Index + 1))
			);
			if (!Carriers[Index] || !Tires[Index]) return 1;
		}
		World->StepPhysics(0.0, std::nullopt);
		const auto JointIds = WorldRootTestAccess::Constraints(*World);
		Check(
			JointIds.size() == 10 && WorldRootTestAccess::Bodies(*World) == 15,
			"fixture owns four suspensions, two steering joints, four driven axles and bounded bodies"
		);
		float MinimumTravel = std::numeric_limits<float>::max();
		float MaximumTravel = std::numeric_limits<float>::lowest();
		float MaximumSpeed = 0.0f;
		std::vector<double> StepMilliseconds;
		auto Advance = [&](int Count) {
			for (int Step = 0; Step < Count; ++Step) {
				const auto Start = std::chrono::steady_clock::now();
				Run->PreSimulation->Fire(1.0f / 60.0f);
				World->StepPhysics(1.0 / 60.0, std::nullopt);
				StepMilliseconds.push_back(
					std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - Start).count()
				);
				Check(
					Finite(Chassis->GetCFrame()), "vehicle chassis state stays finite under contact and runtime control"
				);
				MaximumSpeed = std::max(MaximumSpeed, glm::length(Chassis->GetLinearVelocity()));
				for (const auto &Carrier : Carriers) {
					const auto Relative = Chassis->GetCFrame().PointToObjectSpace(Carrier->GetCFrame().Position);
					const float Travel = Relative.y + 0.8f;
					MinimumTravel = std::min(MinimumTravel, Travel);
					MaximumTravel = std::max(MaximumTravel, Travel);
				}
			}
			Check(
				WorldRootTestAccess::Constraints(*World) == JointIds,
				"continuous drive and steering targets retain all ten native constraint identities"
			);
		};
		Advance(180);
		const auto Settled = Chassis->GetCFrame();
		Check(
			Settled.Position.y > 1.1f && Settled.Position.y < 2.1f && std::abs(Settled.Position.x) < 0.3f,
			"four suspension contacts support the chassis at rest under gravity"
		);
		for (const auto &Tire : Tires)
			Check(
				Tire->GetCFrame().Position.y > 0.65f && Tire->GetCFrame().Position.y < 0.95f,
				"each native spherical tire rests on the ground at its physical radius"
			);
		Check(
			Execute(
				Engine, "game:GetService('Workspace'):FindFirstChild('PhysicsVehicle'):SetAttribute('Throttle', 1)"
			),
			"creator policy accepts a drive command"
		);
		Advance(180);
		const auto Driven = Chassis->GetCFrame();
		const float DrivenSpeed = glm::length(Chassis->GetLinearVelocity());
		Check(
			Driven.Position.x > Settled.Position.x + 8.0f && Driven.Position.y > 0.8f && DrivenSpeed > 2.0f,
			"powered physical wheels accelerate and transport the supported chassis"
		);
		Check(
			MaximumTravel - MinimumTravel > 0.06f,
			"suspension exhibits physical travel during settling and curb traversal"
		);
		Check(
			MinimumTravel > -0.55f && MaximumTravel < 0.55f,
			"all four suspension sliders remain inside their measured travel-error allowance"
		);
		Check(
			Execute(
				Engine, "game:GetService('Workspace'):FindFirstChild('PhysicsVehicle'):SetAttribute('Steering', 1)"
			),
			"creator policy accepts a steering command"
		);
		Advance(90);
		const auto Turned = Chassis->GetCFrame();
		const auto Forward = Turned.Rotation[0];
		const float Yaw = std::atan2(Forward.z, Forward.x);
		Check(
			std::abs(Yaw) > 0.08f && std::abs(Turned.Position.z - Driven.Position.z) > 0.3f,
			"native steering hinges change full-vehicle heading and travel direction"
		);
		Check(
			Execute(
				Engine,
				"local V=game:GetService('Workspace'):FindFirstChild('PhysicsVehicle'); V:SetAttribute('Throttle',0); "
				"V:SetAttribute('Steering',0)"
			),
			"creator policy applies torque-limited motor braking"
		);
		Advance(180);
		const float BrakedSpeed = glm::length(Chassis->GetLinearVelocity());
		Check(
			BrakedSpeed < DrivenSpeed * 0.4f && BrakedSpeed < 1.0f,
			"zero-speed wheel motors brake the complete vehicle through ground contact"
		);
		std::sort(StepMilliseconds.begin(), StepMilliseconds.end());
		std::cout << "[Physics:Vehicle] SettledY=" << Settled.Position.y << " DrivenX=" << Driven.Position.x
				  << " DrivenSpeed=" << DrivenSpeed << " Yaw=" << Yaw << " TurnZ=" << Turned.Position.z
				  << " BrakedSpeed=" << BrakedSpeed << " TravelMin=" << MinimumTravel << " TravelMax=" << MaximumTravel
				  << " MaxSpeed=" << MaximumSpeed << " Steps=" << StepMilliseconds.size()
				  << " StepP50Ms=" << StepMilliseconds[StepMilliseconds.size() / 2]
				  << " StepP99Ms=" << StepMilliseconds[StepMilliseconds.size() * 99 / 100] << '\n';
		Vehicle->Destroy();
		World->FindFirstDescendant("PhysicsVehicleCourse")->Destroy();
		Run->PreSimulation->Fire(1.0f / 60.0f);
		World->StepPhysics(0.0, std::nullopt);
		Check(
			WorldRootTestAccess::Bodies(*World) == 0 && WorldRootTestAccess::Constraints(*World).empty(),
			"vehicle and course teardown retire every body and joint"
		);
		Check(
			ConnectedControllers() == BaselineConnections &&
				Run->PreSimulation->Connections.size() == BaselineSignalSlots,
			"destroying the vehicle disconnects and retires its controller before another simulation signal"
		);
		for (int Cycle = 0; Cycle < 5; ++Cycle) {
			Check(Execute(Engine, Source), "creator rebuilds the authored vehicle after teardown");
			Check(
				ConnectedControllers() == BaselineConnections + 1,
				"reconstruction installs one new controller without retaining an earlier connection"
			);
			World->StepPhysics(0.0, std::nullopt);
			const auto RebuiltIds = WorldRootTestAccess::Constraints(*World);
			Check(
				RebuiltIds.size() == 10 && WorldRootTestAccess::Bodies(*World) == 15,
				"reconstruction retains the bounded mechanism resource census"
			);
			for (const auto Id : RebuiltIds)
				Check(
					!std::binary_search(JointIds.begin(), JointIds.end(), Id),
					"reconstruction does not resurrect stale joint generations"
				);
			World->FindFirstDescendant("PhysicsVehicle")->Destroy();
			World->FindFirstDescendant("PhysicsVehicleCourse")->Destroy();
			Run->PreSimulation->Fire(1.0f / 60.0f);
			World->StepPhysics(0.0, std::nullopt);
			Check(
				WorldRootTestAccess::Bodies(*World) == 0 && WorldRootTestAccess::Constraints(*World).empty(),
				"repeated mechanism reconstruction leaves no native bodies or constraints"
			);
			Check(
				ConnectedControllers() == BaselineConnections &&
					Run->PreSimulation->Connections.size() == BaselineSignalSlots,
				"repeated teardown restores the original simulation connection census"
			);
		}
	} catch (const std::exception &Error) {
		std::cerr << "Vehicle fixture exception: " << Error.what() << '\n';
		return 1;
	}
	Check(SignalErrors == 0, "vehicle callbacks and teardown emit no hidden script signal errors");
	std::cout << "[Physics:VehicleLifecycle] SignalErrors=" << SignalErrors << " ReconstructionCycles=5\n";
	if (Failures == 0) std::cout << "All mechanical vehicle tests passed\n";
	return Failures == 0 ? 0 : 1;
}
