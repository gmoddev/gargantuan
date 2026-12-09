#include "gargantuan/classes/Attachment.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/JointConstraint.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace gargantuan {
	struct WorldRootTestAccess {
		static std::size_t Bodies(const WorldRoot &World) { return World.PartBodies.size(); }
		static std::vector<PhysicsConstraintId> Joints(const WorldRoot &World) {
			std::vector<PhysicsConstraintId> Result;
			for (const auto &[Object, Id] : World.ConstraintJoints) Result.push_back(Id);
			std::sort(Result.begin(), Result.end());
			return Result;
		}
	};
}

namespace {
	using namespace gargantuan;
	void Require(bool Condition, const char *Message) {
		if (!Condition) throw std::runtime_error(Message);
	}
	void Execute(ScriptEngine &Engine, const std::string &Source) {
		const auto Bytecode = Luau::compile(Source);
		const int Loaded = luau_load(Engine.L, "articulated-cable", Bytecode.data(), Bytecode.size(), 0);
		ScriptSecurityScope Scope(ScriptSecurityContext::ServerRuntime());
		const int Status = Loaded == LUA_OK ? lua_pcall(Engine.L, 0, 0, 0) : Loaded;
		if (Status != LUA_OK) {
			const std::string Error = lua_tostring(Engine.L, -1);
			lua_settop(Engine.L, 0);
			throw std::runtime_error(Error);
		}
		lua_settop(Engine.L, 0);
	}
	void Finite(const CFrame &Frame) {
		for (int Axis = 0; Axis < 3; ++Axis) {
			Require(std::isfinite(Frame.Position[Axis]), "cable positions remain finite");
			for (int Row = 0; Row < 3; ++Row)
				Require(std::isfinite(Frame.Rotation[Axis][Row]), "cable rotations remain finite");
		}
	}
}

int main(int Argc, char **Argv) {
	try {
		BootstrapNativeRuntimeSchema();
		Require(Argc == 2, "expected the articulated-cable.luau example path");
		std::ifstream Input(Argv[1], std::ios::binary);
		const std::string Source{std::istreambuf_iterator<char>(Input), {}};
		Require(!Source.empty(), "authored cable example is readable");
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		ScriptEngine Engine(Game);
		Execute(Engine, Source);
		Require(World->GetGravity() == 30 && World->GetRigidSubsteps() == 4,
			"cable fixture uses gravity 30 and the ordinary four-substep policy");
		World->StepPhysics(0, std::nullopt);
		auto Cable = World->FindFirstDescendant("ArticulatedCable");
		auto Load = std::dynamic_pointer_cast<Part>(World->FindFirstDescendant("CableLoad"));
		auto Anchor = std::dynamic_pointer_cast<Part>(World->FindFirstDescendant("CableAnchor"));
		Require(Cable && Load && Anchor, "public Luau creates cable anchor, links and end load");
		const auto InitialJoints = WorldRootTestAccess::Joints(*World);
		Require(WorldRootTestAccess::Bodies(*World) == 14 && InitialJoints.size() == 13,
			"twelve-link cable consumes fourteen bodies and thirteen joints");
		float MaximumSeparation = 0;
		const auto AnchorPose = Anchor->GetCFrame();
		auto Advance = [&](int Frames) {
			for (int Frame = 0; Frame < Frames; ++Frame) {
				World->StepPhysics(1.0 / 60.0, std::nullopt);
				for (const auto &Node : Cable->GetDescendants()) {
					if (const auto Body = std::dynamic_pointer_cast<Part>(Node)) Finite(Body->GetCFrame());
					if (const auto Joint = std::dynamic_pointer_cast<JointConstraint>(Node)) {
						Require(Joint->GetAttachment0() && Joint->GetAttachment1(), "every cable joint retains authored endpoints");
						const float Separation = glm::length((*Joint->GetAttachment0())->GetWorldCFrame().Position -
							(*Joint->GetAttachment1())->GetWorldCFrame().Position);
						MaximumSeparation = std::max(MaximumSeparation, Separation);
						Require(Separation < 0.1f, "adjacent cable attachment error remains below 0.1 world units");
					}
				}
			}
		};
		Advance(360);
		const auto Hanging = Load->GetCFrame().Position;
		Require(Hanging.y > 2.8f && Hanging.y < 3.4f && std::abs(Hanging.x + 30) < 0.1f,
			"native articulated chain retains its hanging end weight below the anchor");
		Require(Anchor->GetCFrame().FuzzyEq(AnchorPose), "hanging load cannot move its anchored support");
		Load->ApplyImpulse({0.45f, 0, 0});
		Advance(60);
		const float Response = glm::length(Load->GetCFrame().Position - Hanging);
		Require(Response > 0.1f, "end-weight impulse produces native cable swing");
		Require(WorldRootTestAccess::Joints(*World) == InitialJoints,
			"loaded and swinging cable retains every native joint identity");
		std::cout << "[Physics:Cable] Bodies=14 Joints=13 Frames=420 MaximumAttachmentError=" << MaximumSeparation
			<< " HangingY=" << Hanging.y << " ImpulseDisplacement=" << Response << '\n';
		Cable->Destroy(); World->StepPhysics(0, std::nullopt);
		Require(WorldRootTestAccess::Bodies(*World) == 0 && WorldRootTestAccess::Joints(*World).empty(),
			"cable teardown retires every native body and joint");
		auto RetiredJoints = InitialJoints;
		for (int Cycle = 0; Cycle < 3; ++Cycle) {
			Execute(Engine, Source); World->StepPhysics(0, std::nullopt);
			const auto Rebuilt = WorldRootTestAccess::Joints(*World);
			Require(WorldRootTestAccess::Bodies(*World) == 14 && Rebuilt.size() == 13,
				"rebuilding the cable retains the bounded native resource census");
			for (const auto Id : Rebuilt)
				Require(!std::binary_search(RetiredJoints.begin(), RetiredJoints.end(), Id),
					"cable reconstruction cannot reuse an old joint generation");
			RetiredJoints.insert(RetiredJoints.end(), Rebuilt.begin(), Rebuilt.end());
			std::sort(RetiredJoints.begin(), RetiredJoints.end());
			World->FindFirstDescendant("ArticulatedCable")->Destroy(); World->StepPhysics(0, std::nullopt);
			Require(WorldRootTestAccess::Bodies(*World) == 0 && WorldRootTestAccess::Joints(*World).empty(),
				"repeated cable teardown leaves no native mechanism resources");
		}
		Game->Destroy();
		std::cout << "All articulated cable tests passed\n";
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Physics:Cable] FAIL " << Error.what() << '\n';
		return 1;
	}
}
