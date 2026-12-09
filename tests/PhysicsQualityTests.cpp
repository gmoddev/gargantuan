#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/services/Workspace.hpp"
#include <Luau/Compiler.h>
#include <lua.h>
#include <luacode.h>

#include <cmath>
#include <iostream>
#include <sstream>
#include <stdexcept>

using namespace gargantuan;
namespace {
	class StepRecorder final : public IPhysicsBackend {
	  public:
		std::vector<PhysicsStepConfig> Steps;
		bool IsValid() const override { return true; }
		bool IsBodyValid(PhysicsBodyId) const override { return false; }
		bool IsConstraintValid(PhysicsConstraintId) const override { return false; }
		PhysicsBodyId CreateBody(const PhysicsBodyDesc &) override { return {}; }
		PhysicsOperationResult UpdateBody(PhysicsBodyId, const PhysicsBodyDesc &) override { return {}; }
		PhysicsOperationResult DestroyBody(PhysicsBodyId) override { return {}; }
		PhysicsConstraintId CreateConstraint(const PhysicsConstraintDesc &) override { return {}; }
		PhysicsOperationResult DestroyConstraint(PhysicsConstraintId) override { return {}; }
		PhysicsOperationResult ApplyLinearImpulse(PhysicsBodyId, glm::vec3) override { return {}; }
		PhysicsOperationResult SetGravity(glm::vec3) override { return {}; }
		std::optional<PhysicsBodyState> GetBodyState(PhysicsBodyId) const override { return {}; }
		PhysicsKinematicMotionResult MoveKinematicCapsule(const PhysicsKinematicMotionRequest &) const override { return {}; }
		PhysicsRaycastResult Raycast(const PhysicsRaycastRequest &) const override { return {}; }
		PhysicsStepResult Step(const PhysicsStepConfig &Config) override { Steps.push_back(Config); return {}; }
	};
	void Require(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); }
}

namespace gargantuan {
	struct WorldRootTestAccess {
		static void Install(WorldRoot &World, std::unique_ptr<IPhysicsBackend> Backend) {
			World.Physics = PhysicsWorld(std::move(Backend));
		}
	};
}

int main() {
	try {
		BootstrapNativeRuntimeSchema();
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		Require(World && World->GetRigidSubsteps() == 4, "default substeps must preserve the existing solver policy");
		auto Backend = std::make_unique<StepRecorder>();
		auto *Recorder = Backend.get();
		WorldRootTestAccess::Install(*World, std::move(Backend));
		for (const int Count : {1, 4, 8, 16}) {
			World->SetRigidSubsteps(Count);
			World->StepPhysics(0.017, std::nullopt);
			Require(!Recorder->Steps.empty() && Recorder->Steps.back().SubStepCount == Count,
				"runtime authoritative substep selection must reach the neutral solver step");
			Require(std::abs(Recorder->Steps.back().DeltaTime - 1.0f / 60.0f) < 1e-7f,
				"substep selection must not alter the fixed simulation clock");
		}
		for (const int Invalid : {0, -1, 17, 1000000}) {
			bool Rejected = false;
			try { World->SetRigidSubsteps(Invalid); } catch (const std::exception &) { Rejected = true; }
			Require(Rejected && World->GetRigidSubsteps() == 16, "out-of-range selection must leave committed state unchanged");
		}
		{
			ScriptEngine Engine(Game);
			const auto Bytecode = Luau::compile(R"(
				assert(not pcall(function() game:GetService("Workspace").RigidSubsteps = 1 end))
			)");
			Require(luau_load(Engine.L, "readonly-quality", Bytecode.data(), Bytecode.size(), 0) == LUA_OK,
				"quality authority fixture must compile and load");
			ScriptSecurityScope ReadOnly({ScriptExecutionDomain::Studio, {ScriptCapability::ReadDataModel}});
			Require(lua_pcall(Engine.L, 0, 0, 0) == LUA_OK && World->GetRigidSubsteps() == 16,
				"read-only Luau authoring cannot alter simulation quality");
		}
		const auto Before = Recorder->Steps.size();
		World->StepPhysics(1000.0, std::nullopt);
		Require(Recorder->Steps.size() - Before <= 4, "high substeps must retain the four-fixed-step catch-up bound");
		World->SetArchivable(true);
		std::shared_ptr<Instance> Root = World;
		const auto Encoded = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, Root);
		std::istringstream Input(Encoded);
		const auto Decoded = InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json, Input);
		const auto Loaded = std::dynamic_pointer_cast<Workspace>(Decoded.Instance);
		Require(Decoded.Ok && Loaded && Loaded->GetRigidSubsteps() == 16, "authored quality must survive save and reopen");
		Game->Destroy();
		std::cout << "Physics quality configuration tests passed\n";
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "FAIL: " << Error.what() << '\n';
		return 1;
	}
}
