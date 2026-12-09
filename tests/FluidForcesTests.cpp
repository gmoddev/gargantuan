#include "gargantuan/physics/FluidForces.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"

#include <Luau/Compiler.h>
#include <lua.h>
#include <luacode.h>
#include <array>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>

using namespace gargantuan;
namespace {
	int Failures = 0;
	void Check(bool Passed, const char *Message) {
		if (!Passed) { ++Failures; std::cerr << "FAIL: " << Message << '\n'; }
	}
	bool Near(float A, float B, float Epsilon = 0.001f) { return std::abs(A - B) < Epsilon; }
	FluidBoxMotion BoxAt(float Y) {
		return {.Transform = CFrame(0.0f, Y, 0.0f), .Size = {2, 2, 2}, .CenterOfMass = {0, Y, 0}, .Drag = 0};
	}
	FluidBoxForces Evaluate(const FluidBoxMotion &Box, const FlatFluidDescription &Fluid = {}) {
		std::array<glm::vec3, FluidSamplesPerBox> Positions;
		std::array<FluidSample, FluidSamplesPerBox> Samples;
		Check(BuildFluidBoxSamples(Box, Positions).Succeeded(), "valid box builds eight sample positions");
		Check(FlatFluidProvider(Fluid).SampleBatch(Positions, 2.0, Samples).Succeeded(), "flat provider fills bounded sample batch");
		FluidBoxForces Force;
		Check(ComputeFluidBoxForces(Box, Samples, {0, -10, 0}, 2.0, Force).Succeeded(), "valid samples compute bounded forces");
		return Force;
	}
	void TestHydrostatics() {
		for (float Y : {-2.0f, -0.5f, 0.0f, 0.5f, 2.0f}) {
			const auto Force = Evaluate(BoxAt(Y));
			const float Volume = 8.0f * std::clamp((1.0f - Y) / 2.0f, 0.0f, 1.0f);
			Check(Near(Force.SubmergedVolume, Volume) && Near(Force.Force.y, Volume * 10.0f),
				"flat axis-aligned partial displacement follows Archimedes' force");
			Check(glm::length(Force.Torque) < 0.001f, "symmetric box has no spurious resting torque");
		}
		auto Box = BoxAt(0);
		Box.LinearVelocity = {3, 0, 0}; Box.Drag = 2;
		Check(Near(Evaluate(Box, {.Velocity = {3, 0, 0}}).Force.x, 0), "flow-relative drag vanishes when fluid and body velocities match");
		Check(Evaluate(Box).Force.x < 0, "drag resists positive fluid-relative motion");
		Box.LinearVelocity = {}; Box.AngularVelocity = {0, 2, 0};
		Check(Evaluate(Box).Torque.y < 0, "distributed fluid drag resists angular motion");
		Box = BoxAt(-2); Box.CenterOfMass.x = 0.25f;
		Check(Evaluate(Box).Torque.z < 0, "offset center of mass produces buoyancy torque");
		Box = BoxAt(-2); Box.Transform.Rotation = glm::mat3_cast(glm::angleAxis(0.4f, glm::vec3(0, 0, 1)));
		const auto Rotated = Evaluate(Box);
		Check(Near(Rotated.SubmergedVolume, 8) && Near(Rotated.Force.y, 80), "fully submerged rotated box preserves its volume");
		Box = BoxAt(0); Box.Size = {4,1,2}; Box.Transform.Rotation = glm::mat3_cast(glm::angleAxis(0.3f, glm::vec3(0, 0, 1)));
		Check(Evaluate(Box).Torque.z < 0, "tilted floating box receives a restoring moment in the tested envelope");
	}
	void TestInputAndProviderBounds() {
		std::array<glm::vec3, FluidSamplesPerBox> Positions;
		std::array<FluidSample, FluidSamplesPerBox> Samples;
		auto Box = BoxAt(0);
		Check(BuildFluidBoxSamples(Box, Positions).Succeeded(), "baseline input valid");
		Check(FlatFluidProvider({.MinimumXZ = {-0.1f,-0.1f}, .MaximumXZ = {0.1f,0.1f}}).SampleBatch(Positions, 1, Samples).Succeeded(),
			"finite provider has bounded spatial influence");
		FluidBoxForces Force;
		Check(ComputeFluidBoxForces(Box, Samples, {0,-10,0}, 1, Force).Succeeded() && Force.SubmergedVolume == 0,
			"samples outside provider influence apply no force");
		FlatFluidProvider Provider({});
		Check(!Provider.SampleBatch(Positions, -1, Samples).Succeeded(), "negative simulation time is rejected");
		Check(!Provider.SampleBatch(Positions, 1, std::span<FluidSample>(Samples.data(), 7)).Succeeded(), "mismatched output batch is rejected");
		std::array<glm::vec3, MaximumFluidSamples + 1> TooManyPositions;
		std::array<FluidSample, MaximumFluidSamples + 1> TooManySamples;
		Check(!Provider.SampleBatch(TooManyPositions, 1, TooManySamples).Succeeded(), "oversize provider query fails before work");
		Provider.SampleBatch(Positions, 1, Samples);
		const FluidBoxForces Sentinel{.Force = {12,34,56}, .SubmergedVolume = 7};
		Force = Sentinel;
		Samples[3].SimulationTime = 0;
		Check(!ComputeFluidBoxForces(Box, Samples, {0,-10,0}, 1, Force).Succeeded() && Force.Force == Sentinel.Force && Force.SubmergedVolume == 7,
			"stale sample rejects atomically without modifying force output");
		Provider.SampleBatch(Positions, 1, Samples);
		Samples[2].Density = std::numeric_limits<float>::quiet_NaN();
		Check(!ComputeFluidBoxForces(Box, Samples, {0,-10,0}, 1, Force).Succeeded(), "nonfinite provider samples are rejected");
		Provider.SampleBatch(Positions, 1, Samples); Samples[0].SurfaceNormal = {0,-1,0};
		Check(!ComputeFluidBoxForces(Box, Samples, {0,-10,0}, 1, Force).Succeeded(), "inverted surface normal is rejected");
		Box.Size.x = -1;
		Check(!BuildFluidBoxSamples(Box, Positions).Succeeded(), "negative box dimensions reject before sampling");
		Box = BoxAt(0); Box.Transform.Rotation[0].x = 2;
		Check(!BuildFluidBoxSamples(Box, Positions).Succeeded(), "nonrigid transform is rejected");
		Box = BoxAt(0); Box.Drag = 101;
		Check(!BuildFluidBoxSamples(Box, Positions).Succeeded(), "drag bounds are enforced natively");
	}
	struct TestProvider final : IFluidProvider {
		enum class Mode { Flat, Stale, Throw, Unwritten, Invalid } Behavior = Mode::Flat;
		mutable std::size_t Calls = 0, LastCount = 0;
		PhysicsOperationResult SampleBatch(std::span<const glm::vec3> Positions, double Time, std::span<FluidSample> Samples) const override {
			++Calls; LastCount = Positions.size();
			if (Behavior == Mode::Throw) throw std::runtime_error("Injected sample failure");
			if (Behavior == Mode::Unwritten) return {};
			auto Result = FlatFluidProvider({}).SampleBatch(Positions, Time, Samples);
			if (Behavior == Mode::Stale) Samples.back().SimulationTime = Time + 1;
			if (Behavior == Mode::Invalid) Samples.back().Density = -1;
			return Result;
		}
	};
	std::shared_ptr<Part> MakeFloater(const std::shared_ptr<Workspace> &World, float X = 0) {
		auto Part = std::make_shared<gargantuan::Part>();
		Part->SetCanCollide(false); Part->SetCanTouch(false);
		Part->SetSize({2,2,2}); Part->SetCFrame(CFrame(X, -0.4f, 0));
		Part->SetBuoyancyEnabled(true); Part->SetFluidDrag(3);
		Part->SetParent(World);
		return Part;
	}
	void Advance(const std::shared_ptr<Workspace> &World, int Steps = 1) {
		for (int Step = 0; Step < Steps; ++Step) World->StepPhysics(1.0/60.0, std::nullopt);
	}
	void TestWorldIntegrationAndLifetime() {
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		World->SetGravity(10); World->SetFluidEnabled(true);
		auto Part = MakeFloater(World); Part->SetCFrame(CFrame(0,0.4f,0));
		Advance(World, 900);
		Check(Near(Part->GetCFrame().Position.y, -0.4f, 0.06f) && glm::length(Part->GetLinearVelocity()) < 0.05f,
			"native dynamic box converges to 70 percent displacement with bounded residual motion");
		const auto &Profile = World->GetLastFluidProfile();
		Check(Profile.AppliedBodies == 1 && Profile.SampleCount == 8 && !Profile.ProviderFailed,
			"native fixed step reports actual applied body and batched sample counts");
		Part->SetCFrame(CFrame(0,-3,0)); Part->SetAwake(false); Advance(World);
		Check(Part->GetAwake() && Part->GetLinearVelocity().y > 0, "submerged sleeping body wakes under native fluid force");
		const auto BeforeDisable = Part->GetLinearVelocity().y;
		World->SetFluidEnabled(false); Advance(World);
		Check(World->GetLastFluidProfile().SampleCount == 0 && Part->GetLinearVelocity().y < BeforeDisable,
			"disabling provider response before a safe point stops fluid forces immediately");
		World->SetFluidEnabled(true); Part->SetBuoyancyEnabled(false); Advance(World);
		Check(World->GetLastFluidProfile().CandidateBodies == 0, "runtime body opt-out removes its fluid participation");
		Part->SetBuoyancyEnabled(true); Part->SetAnchored(true); Advance(World);
		Check(World->GetLastFluidProfile().CandidateBodies == 0, "anchoring excludes the body from fluid force application");
		Part->SetAnchored(false); Part->SetShape(Enums::PartType::Ball); Advance(World);
		Check(World->GetLastFluidProfile().UnsupportedBodies == 1, "unsupported displacement shapes are explicit");
		Part->Destroy(); Advance(World);
		Check(World->GetLastFluidProfile().CandidateBodies == 0, "destroyed body cannot retain fluid participation");
		auto Replacement = MakeFloater(World); Advance(World);
		Check(World->GetLastFluidProfile().AppliedBodies == 1, "born opted-in replacement body receives its own generation-safe fluid force");
		Replacement->Destroy();
	}
	void TestBatchesAndFailures() {
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		World->SetGravity(10); World->SetFluidEnabled(true);
		auto Provider = std::make_shared<TestProvider>(); World->SetFluidProvider(Provider);
		for (std::size_t Index = 0; Index < MaximumFluidBodies + 1; ++Index) MakeFloater(World, static_cast<float>(Index * 4));
		Advance(World);
		Check(Provider->Calls == 1 && Provider->LastCount == MaximumFluidSamples &&
			World->GetLastFluidProfile().DeferredBodies == 1 && World->GetLastFluidProfile().AppliedBodies == MaximumFluidBodies,
			"one fixed step batches 1024 samples across 128 bodies and explicitly reports over-cap body");
		for (const auto Mode : {TestProvider::Mode::Stale, TestProvider::Mode::Invalid, TestProvider::Mode::Throw, TestProvider::Mode::Unwritten}) {
			Provider->Behavior = Mode; Advance(World);
			Check(World->GetLastFluidProfile().ProviderFailed && World->GetLastFluidProfile().AppliedBodies == 0 &&
				World->GetLastFluidProfile().FailedBodies == MaximumFluidBodies,
				"failed, stale, malformed or unwritten provider batch applies no partial fluid forces");
		}
		World->SetFluidProvider(nullptr); Advance(World);
		Check(!World->GetLastFluidProfile().ProviderFailed && World->GetLastFluidProfile().AppliedBodies == MaximumFluidBodies,
			"clearing native provider restores the authored flat provider without losing body lifetime");
		World->SetFluidProvider(Provider);
		std::weak_ptr<TestProvider> ProviderLifetime = Provider;
		Provider.reset(); World->Destroy();
		Check(ProviderLifetime.expired(), "world shutdown retires its native fluid provider even while the semantic world is retained");
	}
	void TestPersistenceAndScriptBoundary() {
		auto RunSubsteps = [](int Substeps, float GravityScale) {
			auto Game = std::make_shared<DataModel>();
			auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
			World->SetGravity(10); World->SetRigidSubsteps(Substeps); World->SetFluidEnabled(true);
			auto Part = MakeFloater(World); Part->SetFluidDrag(0); Part->SetGravityScale(GravityScale);
			Part->SetCFrame(CFrame(0,-3,0)); Advance(World);
			return Part->GetLinearVelocity().y;
		};
		const auto One = RunSubsteps(1,1), Sixteen = RunSubsteps(16,1), ZeroGravityScale = RunSubsteps(4,0);
		Check(Near(One,Sixteen,0.0001f) && Near(One,(80.0f/5.6f-10.0f)/60.0f,0.0001f),
			"buoyancy force duration remains one full fixed step across one and sixteen rigid substeps");
		Check(Near(ZeroGravityScale,80.0f/5.6f/60.0f,0.0001f),
			"body gravity scale changes body weight while buoyancy continues to use world gravity");
		auto Part = std::make_shared<gargantuan::Part>();
		Part->SetBuoyancyEnabled(true); Part->SetFluidDrag(2.5f);
		std::shared_ptr<Instance> Root = Part;
		const auto Bytes = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, Root);
		std::istringstream Input(Bytes);
		const auto Decoded = InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json, Input);
		auto Restored = std::dynamic_pointer_cast<gargantuan::Part>(Decoded.Instance);
		Check(Restored && Restored->GetBuoyancyEnabled() && Near(Restored->GetFluidDrag(), 2.5f), "fluid response persists through ordinary class serialization");
		auto Game = std::make_shared<DataModel>();
		ScriptEngine Engine(Game);
		auto Run = [&](const std::string &Source, ScriptSecurityContext Security) {
			const auto Bytecode = Luau::compile(Source);
			const int Loaded = luau_load(Engine.L, "fluid-authoring", Bytecode.data(), Bytecode.size(), 0);
			ScriptSecurityScope Scope(Security);
			const int Result = Loaded == LUA_OK ? lua_pcall(Engine.L, 0, 0, 0) : Loaded;
			if (Result != LUA_OK) { std::cerr << lua_tostring(Engine.L,-1) << '\n'; lua_pop(Engine.L,1); }
			return Result == LUA_OK;
		};
		Check(Run(R"(
			local W = game:GetService("Workspace")
			W.FluidEnabled = true W.FluidSurfaceHeight = 4 W.FluidDensity = 1 W.FluidVelocity = Vector3.new(1,0,0)
			local P = Instance.new("Part") P.Name = "Floater" P.BuoyancyEnabled = true P.FluidDrag = 2 P.Parent = W
			assert(not pcall(function() P.FluidDrag = -1 end))
			assert(not pcall(function() W.FluidDensity = 0 end))
		)", ScriptSecurityContext::ServerRuntime()), "ordinary authorized Luau authors native fluid response and rejects invalid configuration");
		Check(Run(R"(
			local W = game:GetService("Workspace")
			assert(W.FluidEnabled and W.Floater.BuoyancyEnabled)
			local Info = W:GetFluidStepInfo() assert(Info.SampleCount == 0)
			assert(not pcall(function() Info.SampleCount = 999 end))
			assert(not pcall(function() W.FluidEnabled = false end))
		)", {ScriptExecutionDomain::Client, {ScriptCapability::ReadDataModel}}),
			"read-only fluid observations do not grant configuration mutation authority");
		Check(Run(R"(
			assert(not pcall(function() game:GetService("Workspace"):GetFluidStepInfo() end))
		)", {ScriptExecutionDomain::Client, {}}), "fluid inspection requires its own read capability");
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		std::shared_ptr<Instance> WorldValue = World;
		const auto WorldBytes = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, WorldValue);
		std::istringstream WorldInput(WorldBytes);
		const auto LoadedWorld = InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json, WorldInput);
		const auto RestoredWorld = std::dynamic_pointer_cast<Workspace>(LoadedWorld.Instance);
		Check(LoadedWorld.Ok && RestoredWorld && RestoredWorld->GetFluidEnabled() &&
			Near(RestoredWorld->GetFluidSurfaceHeight(), 4) && Near(RestoredWorld->GetFluidDensity(), 1) &&
			RestoredWorld->GetFluidVelocity() == glm::vec3(1,0,0), "authored fluid configuration persists through ordinary world serialization");
		bool ProviderDenied = false;
		{
			ScriptSecurityScope ReadOnly({ScriptExecutionDomain::Client, {ScriptCapability::ReadDataModel}});
			try { World->SetFluidProvider(std::make_shared<FlatFluidProvider>(FlatFluidDescription{})); }
			catch (const std::runtime_error &) { ProviderDenied = true; }
		}
		Check(ProviderDenied, "native fluid provider installation requires mutation capability");
	}
}

int main() {
	try {
		BootstrapNativeRuntimeSchema();
		TestHydrostatics(); TestInputAndProviderBounds(); TestWorldIntegrationAndLifetime();
		TestBatchesAndFailures(); TestPersistenceAndScriptBoundary();
	} catch (const std::exception &Exception) {
		std::cerr << "Unhandled fluid test exception: " << Exception.what() << '\n'; return 1;
	}
	if (!Failures) std::cout << "All fluid force tests passed\n";
	return Failures ? 1 : 0;
}
