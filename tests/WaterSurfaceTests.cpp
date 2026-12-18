// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#include "WaterCapacity.hpp"
#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/WaterBody.hpp"
#include "gargantuan/physics/WaterFluidProvider.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/render/RenderProjection.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <Luau/Compiler.h>
#include <lua.h>
#include <luacode.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
	using namespace gargantuan;
	constexpr float Step = 1.0f / 60.0f;

	void Require(bool Value, const char *Message) {
		if (!Value) throw std::runtime_error(Message);
	}

	bool Near(double A, double B, double Epsilon = 0.0001) {
		return std::abs(A - B) <= Epsilon;
	}

	struct Scene {
		std::shared_ptr<DataModel> Game = std::make_shared<DataModel>();
		std::shared_ptr<Workspace> World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		std::shared_ptr<WaterBody> Body = std::make_shared<WaterBody>();

		Scene() {
			World->SetGravity(10);
			Body->SetParent(World);
		}

		void Advance(int Count = 1) {
			for (int I = 0; I < Count; ++I) World->StepPhysics(Step, std::nullopt);
		}
	};

	void TestField() {
		constexpr double K = 2.0 * std::numbers::pi / 32.0;
		constexpr double Gravity = 10;
		const double Sigma = std::sqrt(Gravity * K);
		const double Omega = Sigma + 2.0 * K;
		water::Description Lake{.Id = 7, .Center = {3, 10, -5}, .Size = {96, 96},
			.Density = 1.2f, .Current = {2, 0, -0.5f}};
		Lake.Waves[0] = {1, 32, 0, 0};
		const std::array Bodies{Lake};
		const auto Start = water::Prepare(Bodies, Gravity, 0, 0, 1);
		Require(water::ValidForRendering(Start), "traveling wave admitted");
		const auto Crest = water::Evaluate(Start, {3, 30, -5});
		Require(Crest.InInfluence && Near(Crest.Height, 11) && Near(Crest.VerticalRate, 0) &&
			Near(Crest.Velocity.x, 2 + Sigma) && Near(Crest.Velocity.z, -0.5), "crest coverage and orbital velocity");
		const auto Slope = water::Evaluate(Start, {11, 10, -5});
		Require(Near(Slope.Height, 10) && Near(Slope.VerticalRate, Omega) &&
			Near(Slope.Velocity.y, Sigma) && Near(Slope.Normal.x / Slope.Normal.y, K) &&
			Near(glm::length(Slope.Normal), 1), "advection, rate, orbital motion and unit normal are distinct");
		const auto Trough = water::Evaluate(Start, {19, 60, -5});
		Require(Near(Trough.Height, 9) && Near(Trough.Velocity.x, 2 - Sigma * std::exp(-K)) &&
			Trough.Velocity == water::Evaluate(Start, {19, Trough.Height, -5}).Velocity,
			"air velocity clamps to the local trough, not mean level");
		const auto Deep = water::Evaluate(Start, {11, 2, -5});
		Require(Near(Deep.Velocity.y, Sigma * std::exp(-8 * K)), "orbital velocity attenuates with depth");
		const auto Quarter = water::Prepare(Bodies, Gravity, std::numbers::pi / (2 * Omega), 1, 1);
		Require(Near(water::Evaluate(Quarter, {11, 0, -5}).Height, 11) &&
			Quarter.Revision == Start.Revision, "crest travels in the positive direction without changing revision");
		Require(water::Evaluate(Start, {51, 999, 43}).InInfluence &&
			!water::Evaluate(Start, {51.01f, -99, 43}).InInfluence, "coverage includes edges and excludes nearby dry space");

		water::Description Far{.Id = 9, .Center = {29997, 7, -29999}, .Size = {1.1f, 3.01f}};
		const auto Edges = water::Prepare(std::array{Far}, Gravity, 0, 0, 1);
		const auto Corner = Far.Center + glm::vec3(Far.Size.x * 0.5f, 0, -Far.Size.y * 0.5f);
		Require(water::Evaluate(Edges, Corner).InInfluence &&
			!water::Evaluate(Edges, {std::nextafter(Corner.x, 32000.0f), 0, Corner.z}).InInfluence,
			"outer vertex is covered and the next float outside it is dry");
		auto Adjacent = Far;
		Adjacent.Id = 10;
		Adjacent.Center.x = Corner.x + Adjacent.Size.x * 0.5f;
		Require(water::Prepare(std::array{Far, Adjacent}, Gravity, 0, 0, 1).Failure == water::Issue::Overlap,
			"rounded world-space contact must not have two owners");
		auto InvalidModes = Start;
		InvalidModes.Bodies[0].ModeCount = 0;
		Require(!water::ValidForRendering(InvalidModes), "an unreported mode must not affect only one consumer");
		auto Still = Lake;
		Still.Waves[0] = {0, 88, 20, 0};
		Still.Waves[1] = {0, 32, -49, 56};
		auto Calm = water::Prepare(std::array{Still}, Gravity, 5, 300, 1);
		Require(water::ValidForRendering(Calm) && Calm.Bodies[0].ModeCount == 0 &&
			Calm.Bodies[0].RippleDirection == 20, "flat water retains its authored ripple heading");
		Still.Waves[1].Amplitude = 0.2f;
		auto Chop = water::Prepare(std::array{Still}, Gravity, 5, 300, 1);
		Require(water::ValidForRendering(Chop) && Chop.Bodies[0].ModeCount == 1 &&
			Chop.Bodies[0].RippleDirection == 20, "chop must not redirect the ripple field");
		Calm.Bodies[0].RippleDirection = std::numeric_limits<float>::quiet_NaN();
		Require(!water::ValidForRendering(Calm), "invalid ripple heading admitted");

		WaterFluidProvider Provider(Start);
		const std::array<glm::vec3, 3> Points{{{3, 30, -5}, {110, 12, -5}, {3, 30, -5}}};
		std::array<FluidSample, 3> Samples;
		Samples[0].SimulationTime = -1;
		auto Invalid = Points;
		Invalid[2].x = std::numeric_limits<float>::infinity();
		Require(!Provider.SampleBatch(Invalid, 0, Samples).Succeeded() && Samples[0].SimulationTime == -1 &&
			!Provider.SampleBatch(Points, 0.1, Samples).Succeeded() && Samples[0].SimulationTime == -1,
			"invalid or stale batch leaves all slots untouched");
		Require(Provider.SampleBatch(Points, 0, Samples).Succeeded() && Samples[0].Velocity == Crest.Velocity &&
			Near(Samples[0].Density, 1.2) && !Samples[1].InInfluence && Samples[1].SimulationTime == 0 &&
			Samples[0].SurfaceHeight == Samples[2].SurfaceHeight, "provider preserves duplicates, dry stamps and sample parity");
		std::array<glm::vec3, MaximumFluidSamples + 1> Many{};
		std::array<FluidSample, MaximumFluidSamples + 1> Outputs;
		Require(!Provider.SampleBatch(Many, 0, Outputs).Succeeded(), "bounded native array");
	}

	// Independent double-precision evaluation using authored values only.
	// Include advected phases over long sessions and velocities on both
	// sides of the instantaneous surface.
	void TestReference() {
		water::Description Sea{.Id = 2, .Center = {-1024, 8, 640}, .Size = {256, 256},
			.Current = {2.1f, 0, -1.25f}};
		Sea.Waves[0] = {1.5f, 72.5f, 33, 5};
		Sea.Waves[1] = {0.26f, 23.5f, -67, 110};
		constexpr float Gravity = 196.2f;
		double HeightError = 0, AngleError = 0, SpeedError = 0, RateError = 0;
		std::size_t Count = 0;
		for (double Time : {0.0, 1.0, 3600.0, 21600.0, 86400.0, 604800.0, 31536000.0}) {
			const auto State = water::Prepare(std::array{Sea}, Gravity, Time, 1, 1);
			Require(State.Visible(), "reference sea admitted");
			for (int X = -12; X <= 12; ++X) for (int Z = -12; Z <= 12; ++Z) {
				for (float Y : {-17.0f, -0.5f, 0.25f, 12.0f}) {
					const glm::vec3 P = Sea.Center + glm::vec3(9.75f * X, Y, 8.125f * Z);
					const auto Actual = water::Evaluate(State, P);
					Require(Actual.InInfluence, "missed reference column");
					double Height = Sea.Center.y, Rate = 0;
					glm::dvec3 Normal(0, 1, 0), Velocity(Sea.Current);
					for (int Pass = 0; Pass < 2; ++Pass) for (const auto &Wave : Sea.Waves) {
						const double Angle = Wave.Direction * std::numbers::pi / 180;
						const glm::dvec3 Direction(std::cos(Angle), 0, std::sin(Angle));
						const double K = 2 * std::numbers::pi / Wave.Length;
						const double Sigma = std::sqrt(K * Gravity);
						const double Omega = Sigma + K * glm::dot(Direction, glm::dvec3(Sea.Current));
						const double Phase = K * glm::dot(Direction, glm::dvec3(P - Sea.Center)) -
							Omega * Time + Wave.Phase * std::numbers::pi / 180;
						const double C = Wave.Amplitude * std::cos(Phase), S = Wave.Amplitude * std::sin(Phase);
						if (Pass == 0) {
							Height += C;
							Rate += S * Omega;
							Normal += Direction * (K * S);
						} else {
							const double Depth = std::min({double(Y), Height - Sea.Center.y, 0.0});
							Velocity += (Direction * C + glm::dvec3(0, S, 0)) * (Sigma * std::exp(K * Depth));
						}
					}
					const double Dot = glm::dot(glm::normalize(Normal), glm::normalize(glm::dvec3(Actual.Normal)));
					HeightError = std::max(HeightError, std::abs(Height - Actual.Height));
					AngleError = std::max(AngleError, std::acos(std::clamp(Dot, -1.0, 1.0)) * 180 / std::numbers::pi);
					SpeedError = std::max(SpeedError, glm::length(Velocity - glm::dvec3(Actual.Velocity)));
					RateError = std::max(RateError, std::abs(Rate - Actual.VerticalRate));
					++Count;
				}
			}
		}
		std::cout << "[Water:Reference] " << Count << " points, peak height " << HeightError
			<< ", angle (deg) " << AngleError << ", velocity " << SpeedError << ", rate " << RateError << '\n';
		Require(HeightError <= 0.001 && AngleError <= 0.25 && SpeedError <= 0.01 && RateError <= 0.01,
			"analytical water queries exceed double-precision reference tolerance");
	}

	// Reconstruct the exact two-triangle topology emitted by water.vert and
	// interpolate actual vertex heights. The reference query is analytic.
	float GridHeight(const water::Surface &Body, std::uint32_t X, std::uint32_t Z) {
		if (Body.FlipDiagonal) X = Body.CellsX - X;
		const glm::vec2 Local = (glm::vec2(X, Z) / glm::vec2(Body.CellsX, Body.CellsZ) - 0.5f) * Body.Size;
		float Offset = 0;
		for (const auto &Mode : Body.Modes)
			Offset += Mode.Amplitude * std::cos(glm::dot(Mode.WaveVector, Local) + Mode.Phase);
		return Body.Center.y + Offset;
	}

	void TestGrid() {
		double Worst = 0;
		std::size_t Samples = 0;
		for (float Spread : {0.0f, 0.75f, 1.0f}) for (const float Heading : {0.f, 23.f, 45.f, 89.f, 135.f, 210.f, 315.f}) {
			for (const double Time : {0., 0.5, 86400., 31536000.}) {
				water::Description Sea{.Id = 1, .Center = {29999, 25000, -29999}, .Size = {640, 512}};
				Sea.Waves[0] = {1.5f, 96, Heading, 17};
				Sea.Waves[1] = {0.18f, 32, -67, 48};
				Sea.WaveSpread = Spread;
				const auto State = water::Prepare(std::array{Sea}, 196.2f, Time, 1, 2);
				Require(water::ValidForRendering(State), "ocean test dimensions fit the GPU budget");
				const auto &Body = State.Bodies[0];
				Require(Body.ModeCount == (Spread > 0 ? 6 : 2), "wave spread participates in the geometric field");
				const glm::vec2 Size(Body.CellsX, Body.CellsZ);
				for (int I = 0; I <= 63; ++I) for (int J = 0; J <= 63; ++J) {
					const glm::vec2 Local = (glm::vec2(I, J) / 63.0f - 0.5f) * Body.Size;
					auto Grid = (Local / Body.Size + 0.5f) * Size;
					if (Body.FlipDiagonal) Grid.x = Size.x - Grid.x;
					const auto X = std::min(static_cast<std::uint32_t>(Grid.x), Body.CellsX - 1);
					const auto Z = std::min(static_cast<std::uint32_t>(Grid.y), Body.CellsZ - 1);
					const float U = Grid.x - X, V = Grid.y - Z;
					const float B = GridHeight(Body, X + 1, Z), C = GridHeight(Body, X, Z + 1);
					const double Height = U + V <= 1.0f
						? (1.0 - U - V) * GridHeight(Body, X, Z) + double(U) * B + double(V) * C
						: (double(U) + V - 1.0) * GridHeight(Body, X + 1, Z + 1) + (1.0 - V) * B + (1.0 - U) * C;
					const auto Query = water::Evaluate(State, Body.Center + glm::vec3(Local.x, 0, Local.y));
					Require(Query.InInfluence, "triangle point maps to a queryable column");
					Worst = std::max(Worst, std::abs(Height - Query.Height));
					++Samples;
				}
			}
		}
		std::cout << "[Water:Grid] " << Samples << " triangle samples, peak error " << Worst << '\n';
		Require(Worst <= 0.02, "triangle error exceeds contact tolerance");
	}

	void TestAdmissionAndPublication() {
		Scene S;
		RenderPublisher Publisher;
		RenderProjection Projection;
		auto Publish = [&] {
			const auto Packet = Publisher.Publish(*S.World, RenderCameraInput{}, 320, 180);
			(void)Projection.Apply(*Packet);
			Require(Projection.GetFrame().Water == Packet->Frame.Water, "immutable water survives projection");
			return Packet;
		};
		S.Body->SetCenter({0, 5, 0});
		S.Body->SetWaveAmplitude(1);
		const auto First = Publish();
		const auto &A = First->Frame.Water;
		Require(First->FullResync && A && A->Step == 0 && A->SimulationTime == 0 &&
			Near(water::Evaluate(*A, {}).Height, 6), "full publication with wave, no buoyancy and no meshes");
		S.World->StepPhysics(0, std::nullopt);
		const auto Paused = Publish();
		Require(!Paused->FullResync && Paused->Frame.Water && Paused->Frame.Water->SimulationTime == 0 &&
			Paused->Frame.Water->Revision == A->Revision, "zero delta freezes wave time");
		S.World->StepPhysics(1.0, std::nullopt);
		const auto Moving = Publish();
		const auto Current = S.World->CaptureWaterFrame();
		const auto &B = Moving->Frame.Water;
		Require(B && B->Step > 0 && B->Step <= 4 && B->Step == Current.Step &&
			B->SimulationTime == Current.SimulationTime && B->SimulationTime == Step * double(B->Step) &&
			B->Revision == A->Revision && water::Evaluate(*B, {}).Height == water::Evaluate(Current, {}).Height &&
			water::Evaluate(*B, {}).Height != water::Evaluate(*A, {}).Height,
			"incremental publication samples the completed fixed clock even without object dirtiness");
		auto Invalid = *Moving;
		Invalid.BaseId = Invalid.Id++;
		auto Broken = std::make_shared<water::Frame>(*B);
		Broken->Bodies[0].CellsX = water::MaximumCells + 1;
		Invalid.Frame.Water = Broken;
		bool Rejected = false;
		try { (void)Projection.Apply(Invalid); }
		catch (const std::invalid_argument &) { Rejected = true; }
		Require(Rejected && Projection.GetFrame().Water == B, "invalid draw dimensions fail before projection mutation");

		RenderExtractor Extractor;
		const auto Snapshot = Extractor.Extract(*S.World, RenderCameraInput{}, 320, 180);
		Require(Snapshot->Water && Snapshot->Water->Step == B->Step && Snapshot->Water->Revision == B->Revision &&
			Projection.BuildCompatibilitySnapshot()->Water == B, "compatibility extraction preserves field and time");
		RenderProjection Standalone;
		(void)Standalone.Apply(*Snapshot);
		auto InvalidSnapshot = *Snapshot;
		InvalidSnapshot.Water = Broken;
		Rejected = false;
		try { (void)Standalone.Apply(InvalidSnapshot); }
		catch (const std::invalid_argument &) { Rejected = true; }
		Require(Rejected && Standalone.GetFrame().Water == Snapshot->Water, "invalid compatibility field rejected atomically");

		S.Body->SetWaveAmplitude(0);
		const auto Lake = Publish();
		Require(Lake->Frame.Water && Lake->Frame.Water->Revision != B->Revision &&
			Lake->Frame.Water->Bodies[0].CellsX == 1 && Lake->Frame.Water->Bodies[0].CellsZ == 1 &&
			Near(water::Evaluate(*Lake->Frame.Water, {}).Height, 5) && Near(water::Evaluate(*A, {}).Height, 6),
			"edits publish new geometry and preserve old packets");
		auto Other = std::make_shared<WaterBody>();
		Other->SetCenter({130, -8, 0});
		Other->SetParent(S.World);
		const auto Two = S.World->CaptureWaterFrame();
		Require(Two.Count == 2 && water::Evaluate(Two, {130, 0, 0}).Height == -8 &&
			!water::Evaluate(Two, {65, 0, 0}).InInfluence, "separate lakes have independent levels and a dry gap");
		Other->SetCenter({128, -8, 0});
		const auto Conflict = Publish();
		Require(!Conflict->Frame.Water && !Conflict->Diagnostics.empty() &&
			S.World->CaptureWaterFrame().Failure == water::Issue::Overlap, "touching inclusive boundaries fail closed");
		Other->Destroy();
		S.Body->SetWaveLength(8);
		S.Body->SetWaveAmplitude(2);
		Require(S.World->CaptureWaterFrame().Failure == water::Issue::Steepness, "oversteep waves rejected");
		S.Body->SetWaveAmplitude(0.5f);
		S.Body->SetWaveDirection(45);
		S.Body->SetWidth(4096);
		S.Body->SetLength(4096);
		Require(S.World->CaptureWaterFrame().Failure == water::Issue::GridLimit, "excess tessellation rejected coherently");
		S.Body->SetEnabled(false);
		S.World->SetFluidEnabled(true);
		Require(S.World->CaptureWaterFrame().Count == 0 && !Publish()->Frame.Water,
			"disabled explicit water never leaks infinite fallback");
		(void)Standalone.Apply(*Extractor.Extract(*S.World, RenderCameraInput{}, 320, 180));
		Require(!Standalone.GetFrame().Water, "compatibility snapshots clear obsolete water");
		S.Body->Destroy();
		const auto Legacy = S.World->CaptureWaterFrame();
		Require(Legacy.LegacyFlat && !Publish()->Frame.Water &&
			water::Evaluate(Legacy, {-100000, 999, 100000}).InInfluence &&
			!water::Evaluate(Legacy, {100001, 0, 0}).InInfluence, "legacy flat stays invisible and preserves inclusive bounds");
		for (std::size_t I = 0; I <= water::MaximumBodies; ++I) {
			auto Body = std::make_shared<WaterBody>();
			Body->SetEnabled(false);
			Body->SetParent(S.World);
		}
		Require(S.World->CaptureWaterFrame().Failure == water::Issue::TooManyBodies, "body membership is bounded");
	}

	void TestBoat() {
		Scene S;
		auto Hull = std::make_shared<Part>();
		Hull->SetCanCollide(false);
		Hull->SetCanTouch(false);
		Hull->SetBuoyancyEnabled(true);
		Hull->SetFluidDrag(3);
		Hull->SetSize({2, 2, 2});
		Hull->SetCFrame(CFrame(0, 0.4f, 0));
		Hull->SetParent(S.World);
		S.World->SetFluidEnabled(true);
		S.Advance(900);
		const float Draft = 1.0f - Hull->GetCFrame().Position.y;
		std::cout << "[Water:Buoyancy] measured draft " << Draft << " expected 1.4\n";
		Require(Near(Draft, 1.4, 0.014) && std::abs(Hull->GetLinearVelocity().y) < 0.05f, "box settles within one percent");

		S.Body->SetWaveAmplitude(0.55f);
		S.Body->SetWaveLength(40);
		S.Body->SetWavePhase(-90);
		S.Body->SetCurrentZ(1);
		Hull->SetCFrame(CFrame(0, -0.4f, 0));
		Hull->SetLinearVelocity({0, 0, 0});
		Hull->SetAngularVelocity({0, 0, 0});
		Hull->SetAwake(true);
		const auto Before = S.World->CaptureWaterFrame();
		const FluidBoxMotion Box{.Transform = Hull->GetCFrame(), .Size = {2, 2, 2},
			.CenterOfMass = Hull->GetCFrame().Position, .Drag = 3};
		std::array<glm::vec3, FluidSamplesPerBox> Points;
		std::array<FluidSample, FluidSamplesPerBox> Samples;
		FluidBoxForces Expected;
		Require(BuildFluidBoxSamples(Box, Points).Succeeded() &&
			WaterFluidProvider(Before).SampleBatch(Points, Before.SimulationTime, Samples).Succeeded() &&
			ComputeFluidBoxForces(Box, Samples, {0, -10, 0}, Before.SimulationTime, Expected).Succeeded(),
			"independent starting boundary force");
		S.Advance();
		Require(S.World->GetLastFluidProfile().AppliedBodies == 1 &&
			S.World->GetLastFluidProfile().SampleCount == 8 &&
			Near(Hull->GetLinearVelocity().y, Step * (Expected.Force.y / 5.6f - 10), 0.001) &&
			Hull->GetLinearVelocity().z > 0 && std::abs(Expected.Torque.z) > 0.001f &&
			Hull->GetAngularVelocity().z * Expected.Torque.z > 0, "wave gives expected lift, current drag and right-sign torque");
		float Low = 1000, High = -1000;
		for (int I = 0; I < 720; ++I) {
			S.Advance();
			const auto Y = Hull->GetCFrame().Position.y;
			Low = std::min(Low, Y);
			High = std::max(High, Y);
			Require(!S.World->GetLastFluidProfile().ProviderFailed && std::isfinite(Y) && std::abs(Y) < 2.5f,
				"short box remains afloat through moving waves");
		}
		std::cout << "[Water:Buoyancy] moving box Y range " << Low << " through " << High << '\n';
		Require(High - Low > 0.45f, "wave response is observable without rendering");
		auto Conflict = std::make_shared<WaterBody>();
		Conflict->SetParent(S.World);
		S.Advance();
		Require(S.World->GetLastFluidProfile().ProviderFailed && S.World->GetLastFluidProfile().AppliedBodies == 0,
			"conflicting water rejects all forces");
		S.World->SetFluidProvider(std::make_shared<FlatFluidProvider>(FlatFluidDescription{.SurfaceHeight = 10}));
		S.Advance();
		Require(S.World->GetLastFluidProfile().AppliedBodies == 1 &&
			S.World->CaptureWaterFrame().Failure == water::Issue::ExternalProvider,
			"trusted override still owns physics without a fictitious visual or script surface");
		S.World->SetFluidProvider(nullptr);
		Conflict->Destroy();
		Require(S.World->CaptureWaterFrame().Visible(), "clearing override restores authored water");
	}

	constexpr float TestGravity = 196.2f;
	FluidBoxForces Lift(const water::Frame &State, const FluidBoxMotion &Box) {
		std::array<glm::vec3, FluidSamplesPerBox> Positions;
		std::array<FluidSample, FluidSamplesPerBox> Samples;
		FluidBoxForces Result;
		Require(BuildFluidBoxSamples(Box, Positions).Succeeded() &&
			WaterFluidProvider(State).SampleBatch(Positions, State.SimulationTime, Samples).Succeeded() &&
			ComputeFluidBoxForces(Box, Samples, {0, -TestGravity, 0}, State.SimulationTime, Result).Succeeded(),
			"waterplane force measurement");
		return Result;
	}

	// Exercise the whole rigid step in addition to ProfileWater's force-only
	// measurement. The hulls do not collide, so contacts do not mask lost lift.
	void TestFleet(bool Extended) {
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto Seas = water::test::CapacityField(World);
		World->SetFluidEnabled(true);
		const auto Initial = World->CaptureWaterFrame();
		Require(Initial.Visible() && Initial.Count == water::MaximumBodies, "fleet admission");
		std::size_t Cells = 0;
		for (const auto &Sea : Initial.Bodies) {
			Cells += Sea.CellsX * Sea.CellsZ;
			Require(Sea.ModeCount == water::MaximumModes, "expected crossing seas for every hull");
		}
		Require(Cells == water::MaximumCells, "fleet must exercise the exact water grid limit");
		std::array<std::shared_ptr<Part>, MaximumFluidBodies> Hulls;
		for (std::size_t I = 0; I < Hulls.size(); ++I) {
			const auto &Sea = Initial.Bodies[I % Initial.Count];
			const auto Slot = I / Initial.Count;
			auto Point = Sea.Center + glm::vec3(25 * (float(Slot % 4) - 1.5f), 0, 20 * (float(Slot / 4) - 1.5f));
			Point.y = water::Evaluate(Initial, Point).Height - 0.32f;
			auto &Hull = Hulls[I];
			Hull = std::make_shared<Part>();
			Hull->SetCanTouch(false);
			Hull->SetCanCollide(false);
			Hull->SetSize({7, 1.6f, 3.4f});
			Hull->SetCFrame(CFrame(Point));
			Hull->SetFluidDrag(3);
			Hull->SetBuoyancyEnabled(true);
			Hull->SetUseBuoyancyColumns(true);
			Hull->SetParent(World);
		}
		const auto Advance = [&] { World->StepPhysics(Step, std::nullopt); };
		const auto Check = [&](std::size_t Extra) {
			const auto &Stats = World->GetLastFluidProfile();
			Require(Stats.CandidateBodies == Hulls.size() + Extra && Stats.DeferredBodies == Extra &&
				Stats.SampleCount == MaximumFluidSamples && Stats.AppliedBodies == Hulls.size() &&
				!Stats.ProviderFailed && Stats.FailedBodies == 0, "incomplete fleet response");
		};
		using Clock = std::chrono::steady_clock;
		std::vector<double> Times;
		const unsigned Warmup = Extended ? 120 : 0;
		const unsigned Count = Extended ? 10000 : 12;
		Times.reserve(Count);
		float MinBoard = 100, MaxBoard = -100, MinUp = 1;
		for (unsigned I = 0; I < Count + Warmup; ++I) {
			const auto Start = Clock::now();
			Advance();
			const auto End = Clock::now();
			if (I >= Warmup) Times.push_back(std::chrono::duration<double, std::micro>(End - Start).count());
			Check(0);
			const auto Frame = World->CaptureWaterFrame();
			Require(Frame.Step == Initial.Step + I + 1, "fleet skipped a fixed step");
			for (std::size_t J = 0; J < Hulls.size(); ++J) {
				const auto Pose = Hulls[J]->GetCFrame();
				const auto Top = Pose.PointToWorldSpace({0, 0.8f, 0});
				const auto Water = water::Evaluate(Frame, Top);
				const auto Board = Top.y - Water.Height;
				Require(Water.InInfluence && Frame.Bodies[Water.Index].Id == Initial.Bodies[J % Initial.Count].Id &&
					std::isfinite(Board) && std::abs(Board) < 2 && Pose.Rotation[1].y > 0.6f, "fleet lost stability or coverage");
				MinBoard = std::min(MinBoard, Board);
				MaxBoard = std::max(MaxBoard, Board);
				MinUp = std::min(MinUp, Pose.Rotation[1].y);
			}
		}
		std::sort(Times.begin(), Times.end());
		std::cout << "[Water:Fleet] " << Hulls.size() << " hulls, " << Cells << " cells, " << Count
			<< " steps (us) p50 " << Times[Count / 2] << " p95 " << Times[Count * 95 / 100]
			<< " p99 " << Times[Count * 99 / 100] << " max " << Times.back()
			<< ", center freeboard " << MinBoard << " to " << MaxBoard << ", minimum up " << MinUp << '\n';

		// Exercise both limits independently, and recover without a world reset.
		auto Extra = std::make_shared<Part>();
		Extra->SetCanCollide(false);
		Extra->SetBuoyancyEnabled(true);
		Extra->SetCFrame(Hulls.front()->GetCFrame());
		Extra->SetParent(World);
		Advance();
		Check(1);
		Extra->Destroy();
		Seas.front()->SetWidth(555);
		Advance();
		const auto &Rejected = World->GetLastFluidProfile();
		Require(World->CaptureWaterFrame().Failure == water::Issue::GridLimit &&
			Rejected.ProviderFailed && Rejected.AppliedBodies == 0 && Rejected.FailedBodies == Hulls.size(),
			"over-budget grid must reject all hull forces");
		Seas.front()->SetWidth(552);
		Advance();
		Check(0);
	}

	void TestWaterplane() {
		constexpr float Gravity = TestGravity;
		Scene S;
		S.World->SetGravity(Gravity);
		const auto Flat = S.World->CaptureWaterFrame();
		// Wall-sided rectangular prisms at constant displacement. The
		// integrated columns must also reproduce nearly neutral moments.
		for (const auto &[Beam, Draft, Degrees] : std::array<std::array<float, 3>, 4>{{
			{4, 1.4f, 1}, {4, 1.4f, 5}, {2.22f, 1.4f, 1}, {2.46f, 0.8f, 1}}}) {
			const double Angle = Degrees * std::numbers::pi / 180;
			const float C = static_cast<float>(std::cos(Angle)), T = static_cast<float>(std::sin(Angle));
			const glm::mat3 Roll({1, 0, 0}, {0, C, T}, {0, -T, C});
			const glm::vec3 Center(0, (1 - Draft) * C, 0);
			FluidBoxMotion Box{.Transform = CFrame(Center, Roll), .Size = {12, 2, Beam},
				.CenterOfMass = Center, .Drag = 0};
			const auto Result = Lift(Flat, Box);
			Box.UseBuoyancyColumns = true;
			const auto Columns = Lift(Flat, Box);
			const double Volume = 12.0 * Beam * Draft;
			const double BM = Beam * Beam / (12.0 * Draft);
			const double Slope = std::tan(Angle);
			const double Reference = (Draft / 2.0 - 1 + BM * (1 + 0.5 * Slope * Slope)) * std::sin(Angle) / Angle;
			const double Observed = -Result.Torque.x / (Volume * Gravity * Angle);
			const double Integrated = -Columns.Torque.x / (Volume * Gravity * Angle);
			std::cout << "[Water:Heel] beam " << Beam << " draft " << Draft << " degrees " << Degrees
				<< " arm/rad exact " << Reference << " cells " << Observed << " columns " << Integrated
				<< " relative volume errors " << Result.SubmergedVolume / Volume - 1
				<< " and " << Columns.SubmergedVolume / Volume - 1 << '\n';
			Require(Near(Columns.SubmergedVolume / Volume, 1, 2e-6) && Near(Integrated, Reference, 2e-5),
				"wet column moments agree with the wall-sided formula");
			Require(Near(Result.SubmergedVolume / Volume, 1, 0.02) && std::isfinite(Observed) &&
				(Beam != 4 || Observed > 0), "static heel and righting torque");
		}

		// The mean of two complete periods is zero. The center reads a
		// crest, while every quarter point reads the same trough.
		S.Body->SetWaveAmplitude(0.24f);
		S.Body->SetWaveLength(12);
		const auto Sea = S.World->CaptureWaterFrame();
		const glm::vec3 Center(0, -0.4f, 0);
		FluidBoxMotion Raft{.Transform = CFrame(Center), .Size = {24, 2, 4}, .CenterOfMass = Center, .Drag = 0};
		const auto Result = Lift(Sea, Raft);
		Raft.UseBuoyancyColumns = true;
		const auto Integrated = Lift(Sea, Raft);
		std::array<glm::vec3, 32> Positions;
		std::array<FluidSample, 32> Samples;
		for (unsigned I = 0; I < Positions.size(); ++I)
			Positions[I] = {3.0f * (I % 8) - 10.5f, 0, (I / 8) - 1.5f};
		Require(WaterFluidProvider(Sea).SampleBatch(Positions, Sea.SimulationTime, Samples).Succeeded(),
			"distributed station measurement");
		double Mean = 0;
		for (const auto &Sample : Samples) {
			Require(Sample.InInfluence, "dry station on fully covered waterplane");
			Mean += Sample.SurfaceHeight / Samples.size();
		}
		const auto Middle = water::Evaluate(Sea, Center).Height;
		const auto Quarter = water::Evaluate(Sea, {6, 0, 1}).Height;
		Require(Near(Middle, 0.24) && Near(Quarter, -0.24) && Near(Mean, 0, 1e-6),
			"two wavelengths under the hull and zero mean displacement");
		std::cout << "[Water:Stations] center " << Middle << " quarter " << Quarter << " mean32 " << Mean
			<< " exact draft 1.4 cells " << Result.Force.y / (24 * 4 * Gravity)
			<< " columns " << Integrated.Force.y / (24 * 4 * Gravity) << '\n';
		Require(Near(Integrated.Force.y / (24 * 4 * Gravity), 1.4, 2e-6), "two complete periods cancel");
		auto Hull = std::make_shared<Part>();
		Require(!Hull->GetUseBuoyancyColumns(), "existing buoyant boxes keep their default sampling rule");
		Hull->SetCanTouch(false);
		Hull->SetCanCollide(false);
		Hull->SetSize(Raft.Size);
		Hull->SetCFrame(Raft.Transform);
		Hull->SetBuoyancyEnabled(true);
		Hull->SetUseBuoyancyColumns(true);
		Hull->SetFluidDrag(0);
		Hull->SetParent(S.World);
		S.World->SetFluidEnabled(true);
		S.Advance();
		Require(S.World->GetLastFluidProfile().AppliedBodies == 1 && S.World->GetLastFluidProfile().SampleCount == 8 &&
			Near(Hull->GetLinearVelocity().y, 0, 0.001), "eight stations drive actual rigid lift without aliasing this wave");
	}

	void TestColumnDrag() {
		// A fully submerged box undergoing rigid rotation in still water
		// experiences -drag times its displaced-fluid inertia times spin.
		Scene S;
		const auto Flat = S.World->CaptureWaterFrame();
		const glm::vec3 Center(0, -12, 0);
		FluidBoxMotion Box{.Transform = CFrame(Center), .Size = {4, 2, 12}, .CenterOfMass = Center,
			.LinearVelocity = {1, 0, -2}, .AngularVelocity = {0.75f, -1, 0.5f}, .Drag = 2, .UseBuoyancyColumns = true};
		const auto Drag = Lift(Flat, Box);
		Require(Near(Drag.SubmergedVolume, 96) &&
			glm::distance(Drag.Force, glm::vec3(-192, 96 * TestGravity, 384)) < 0.01f &&
			glm::distance(Drag.Torque, glm::vec3(-1776, 2560, -160)) < 0.01f,
			"the long-Z rule integrates translation and spin including the local-Y second moment");
		Box.Drag = 0;
		Box.Transform.Rotation = glm::mat3({1, 0, 0}, {0, 0, 1}, {0, -1, 0});
		Require(Near(Lift(Flat, Box).SubmergedVolume, 96), "parallel columns below a flat surface");
		Box.Transform.Position = Box.CenterOfMass = {0, 0, 0};
		Require(Near(Lift(Flat, Box).SubmergedVolume, 48), "parallel columns straddling the surface");
		Box.Transform.Rotation = glm::mat3({1, 0, 0}, {0, -1, 0}, {0, 0, -1});
		Box.CenterOfMass.x = 0.5f;
		const auto Inverted = Lift(Flat, Box);
		Require(Near(Inverted.SubmergedVolume, 48) && Near(Inverted.Torque.z, -24 * TestGravity, 0.005),
			"inverted columns use the accepted offset mass center");
	}

	void TestWaveHeadings() {
		// For an upright box with neither deck nor keel clipping, the exact
		// lift integral is the product of two sinc functions. Differentiate
		// each factor to obtain the corresponding first moment.
		const auto Sinc = [](double X) { return std::abs(X) < 1e-7 ? 1.0 : std::sin(X) / X; };
		const auto Derivative = [&](double X) { return std::abs(X) < 1e-7 ? 0.0 : (std::cos(X) - Sinc(X)) / X; };
		const glm::vec3 Center(0, -0.4f, 0);
		FluidBoxMotion Raft{.Transform = CFrame(Center), .Size = {24, 2, 4}, .CenterOfMass = Center, .Drag = 0};
		std::array<water::Description, 1> Bodies{water::Description{.Id = 1}};
		for (float Length : {96.0f, 48.0f, 24.0f, 12.0f}) {
			glm::dvec3 Sum[2]{glm::dvec3(0), glm::dvec3(0)};
			for (int Heading = 0; Heading <= 24; ++Heading) {
				const double Angle = Heading * std::numbers::pi / 48;
				const double X = 24 * std::numbers::pi * std::cos(Angle) / Length;
				const double Z = 4 * std::numbers::pi * std::sin(Angle) / Length;
				for (int Phase = 0; Phase < 32; ++Phase) {
					const double P = Phase * std::numbers::pi / 16;
					const glm::dvec3 Reference(std::cos(P) * Sinc(X) * Sinc(Z),
						std::sin(P) * Derivative(X) * Sinc(Z), std::sin(P) * Derivative(Z) * Sinc(X));
					Bodies[0].Waves[0] = {0.24f, Length, 3.75f * Heading, 11.25f * Phase};
					const auto Field = water::Prepare(Bodies, TestGravity, 0, 0, 1);
					for (int I = 0; I < 2; ++I) {
						Raft.UseBuoyancyColumns = I == 1;
						const auto Result = Lift(Field, Raft);
						constexpr double Scale = 24 * 4 * TestGravity;
						const glm::dvec3 Actual(Result.Force.y / Scale - 1.4,
							Result.Torque.z / (12 * Scale), -Result.Torque.x / (2 * Scale));
						const auto Error = Actual / 0.24 - Reference;
						Sum[I] += Error * Error;
					}
				}
			}
			for (int I = 0; I < 2; ++I) {
				const auto Rms = glm::sqrt(Sum[I] / 800.0);
				std::cout << "[Water:Heading] wavelength " << Length << (I ? " columns" : " cells")
					<< " normalized RMS lift/pitch/roll " << Rms.x << " " << Rms.y << " " << Rms.z << '\n';
				if (I) Require(Rms.x < 0.045 && Rms.y < 0.055 && Rms.z < 0.012,
					"column integrals over 25 headings and 32 phases");
			}
		}
	}

	void TestCreatorBoundary() {
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		ScriptEngine Engine(Game);
		const auto Run = [&](const std::string &Source, ScriptSecurityContext Security) {
			const auto Code = Luau::compile(Source);
			const int Loaded = luau_load(Engine.L, "water", Code.data(), Code.size(), 0);
			ScriptSecurityScope Scope(Security);
			const int Result = Loaded == LUA_OK ? lua_pcall(Engine.L, 0, 0, 0) : Loaded;
			if (Result != LUA_OK) {
				const std::string Error = lua_tostring(Engine.L, -1);
				lua_pop(Engine.L, 1);
				throw std::runtime_error(Error);
			}
		};
		Run(R"(
			local World = game:GetService("Workspace")
			local P = Vector3.new(0, 6, 0)
			local Height, Status = World:GetWaterHeight(P)
			assert(Height == nil and Status == "Dry")
			World.FluidEnabled = true
			World.FluidSurfaceHeight = 7
			assert(World:SampleWater(P).BodyKind == "LegacyFlat")
			local Sea = Instance.new("WaterBody")
			Sea.Name = "Sea"
			Sea.Center = Vector3.new(0, 5, 0)
			Sea.Width = 80
			Sea.Length = 200
			local Hull = Instance.new("Part")
			Hull.Name = "TestHull"
			assert(not Hull.UseBuoyancyColumns)
			Hull.UseBuoyancyColumns = true
			Hull.Parent = World
			Sea.CurrentX = 2
			Sea.WaveAmplitude = 1
			Sea.WaveLength = 32
			Sea.Parent = World
			assert(not pcall(function() Sea.Width = 0 end))
			assert(not pcall(function() Sea.Density = 0/0 end))
			assert(not pcall(function() Sea.Center = Vector3.new(0, 30001, 0) end))
			World.FluidEnabled = false
		)", ScriptSecurityContext::ServerRuntime());

		Run(R"(
			local World = game:GetService("Workspace")
			local Point = Vector3.new(0, 6, 0)
			local Air = Vector3.new(0, 70, 0)
			local Dry = Vector3.new(41, 0, 0)
			local Height, Status = World:GetWaterHeight(Air)
			assert(Height == 6 and Status == "Ready")
			local Single = World:SampleWater(Point)
			assert(Single.SurfaceHeight == Height and Single.BaseHeight == 5)
			assert(Single.SignedImmersion == 0 and not Single.IsSubmerged and Single.BedStatus == "Unbounded")
			assert(Single.BodyKind == "Waves" and Single.CurrentVelocity.X == 2 and Single.FluidVelocity.X > 2)
			assert(Single.SurfaceNormal.Y == 1 and Single.TimeKind == "Simulation")
			local Batch = World:SampleWaterBatch({Air, Dry, Point, Air, Vector3.new(0,5,0)})
			assert(Batch.Status == "Ready" and #Batch.Samples == 5 and Batch.Step == 0)
			for Index, Sample in Batch.Samples do
				assert(Sample.SimulationTime == Batch.SimulationTime and Sample.WorldEpoch == Batch.WorldEpoch)
				assert(Sample.WaterRevision == Batch.WaterRevision and type(Sample.WaterRevision) == "string")
				assert(not pcall(function() Sample.Status = "Bad" end))
			end
			assert(Batch.Samples[1].SignedImmersion == -64 and Batch.Samples[1].Status == "Ready")
			assert(Batch.Samples[2].Status == "Dry" and Batch.Samples[2].SurfaceHeight == nil)
			assert(Batch.Samples[3].BodyId == Single.BodyId and Batch.Samples[4].SurfaceHeight == Height)
			assert(Batch.Samples[5].IsSubmerged and Batch.Samples[5].SignedImmersion == 1)
			assert(not pcall(function() Batch.Step = 3 end))
			assert(not pcall(function() Batch.Samples[1] = nil end))
			assert(not pcall(function() World.Sea.Enabled = false end))
			assert(#World:SampleWaterBatch(table.create(128, Air)).Samples == 128)
			for _, Bad in {{}, {[2]=Air}, {Air, [3]=Air}, {Air, Bad=Air}, {false}, {Air, 3},
				{Vector3.new(0/0,0,0)}, {Vector3.new(1e8,0,0)}, table.create(129, Air),
				setmetatable({Air}, {__index=function() error("metatable must not be called") end})} do
				assert(not pcall(function() World:SampleWaterBatch(Bad) end))
			end
		)", {ScriptExecutionDomain::Client, {ScriptCapability::ReadDataModel}});
		Run(R"(
			local function Denied(Method)
				assert(not pcall(function()
					local World = game:GetService("Workspace")
					World[Method](World, Vector3.new(0, 0, 0))
				end))
			end
			Denied("GetWaterHeight") Denied("SampleWater") Denied("SampleWaterBatch")
		)", {ScriptExecutionDomain::Client, {}});
		bool Denied = false;
		{
			ScriptSecurityScope Scope({ScriptExecutionDomain::Client, {}});
			try { (void)World->CaptureWaterFrame(); }
			catch (const std::runtime_error &) { Denied = true; }
		}
		Require(Denied, "native read capability enforced");
		Run(R"(
			local W = game:GetService("Workspace")
			local Sea = W.Sea
			local Below = Vector3.new(0, 0, 0)
			assert(Sea.DepthMode == Enum.WaterDepthMode.Unbounded)
			assert(W:SampleWater(Below).BedHeight == nil)
			assert(not pcall(function() Sea.FixedDepth = 0 end))
			Sea.DepthMode = Enum.WaterDepthMode.Fixed
			Sea.FixedDepth = 4
			local B = W:SampleWaterBatch({Below, Vector3.new(0,1,0), Vector3.new(0,1.1,0), Vector3.new(0,6,0)})
			assert(B.Status == "Ready")
			for I, S in B.Samples do
				assert(S.Status == "Ready" and S.BedStatus == "Known" and S.BedHeight == 1)
				assert(S.BaseDepth == 4 and S.ColumnDepth == 5 and S.IsSubmerged == (I == 3))
			end
			assert(B.Samples[1].SignedImmersion == 6 and W:GetWaterHeight(Below) == 6)
			Sea.DepthMode = Enum.WaterDepthMode.Terrain
			local H, Status = W:GetWaterHeight(Below)
			assert(H == nil and Status == "Unavailable")
			local Unknown = W:SampleWaterBatch({Below, Vector3.new(50, 0, 0)})
			assert(Unknown.Status == "Ready" and Unknown.Samples[1].Status == "Unavailable")
			assert(Unknown.Samples[1].Reason == "MissingBed" and Unknown.Samples[2].Status == "Dry")
			Sea.DepthMode = Enum.WaterDepthMode.Fixed
			Sea.ShoreFoam = 0.8
			Sea.WakeStrength = 0.7
			Sea.TerrainDepthLimit = 14
		)", ScriptSecurityContext::ServerRuntime());
		Game->MarkPersistenceSubtreeArchivable();
		std::shared_ptr<Instance> Root = Game;
		const auto Bytes = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, Root);
		std::istringstream Input(Bytes);
		const auto Decoded = InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json, Input);
		const auto Saved = std::dynamic_pointer_cast<DataModel>(Decoded.Instance);
		const auto Restored = Saved ? std::dynamic_pointer_cast<Workspace>(Saved->GetService("Workspace")) : nullptr;
		for (const auto &Error : Decoded.Errors) std::cerr << "[Water:Restore] " << Error << '\n';
		Require(Decoded.Ok && Restored && Restored->CaptureWaterFrame().Visible() &&
			Near(water::Evaluate(Restored->CaptureWaterFrame(), {}).Height, 6) &&
			Restored->CaptureWaterFrame().WorldEpoch != World->CaptureWaterFrame().WorldEpoch,
			"saved water restores through native schema with new world epoch");
		const auto SavedSea = std::dynamic_pointer_cast<WaterBody>(Restored->FindFirstChild("Sea", false));
		Require(SavedSea && SavedSea->GetDepthMode() == Enums::WaterDepthMode::Fixed &&
			SavedSea->GetFixedDepth() == 4 && SavedSea->GetTerrainDepthLimit() == 14 &&
			Near(SavedSea->GetWakeStrength(), 0.7) && Near(SavedSea->GetShoreFoam(), 0.8) &&
			water::Evaluate(Restored->CaptureWaterFrame(), {}).BedHeight == 1, "finite settings survive save and reopen");
		const auto RestoredHull = std::dynamic_pointer_cast<Part>(Restored->FindFirstChild("TestHull", false));
		Require(RestoredHull && RestoredHull->GetUseBuoyancyColumns(), "saved hull retains its sampling rule");
		World->SetFluidProvider(std::make_shared<FlatFluidProvider>(FlatFluidDescription{}));
		Run(R"(
			local W = game:GetService("Workspace")
			local P = Vector3.new(0,1,0)
			local Height, Status = W:GetWaterHeight(P)
			assert(Height == nil and Status == "Unavailable")
			local Batch = W:SampleWaterBatch({P})
			assert(Batch.Status == "Unavailable" and Batch.Reason == "ExternalProvider")
			assert(Batch.Samples[1].Status == "Unavailable" and Batch.Samples[1].SurfaceHeight == nil)
		)", ScriptSecurityContext::ServerRuntime());
	}

	// Optional script-side measurement. Each run holds one prebuilt set
	// of positions and advances the same harbor field outside the timer.
	void ProfileQueries() {
		using Clock = std::chrono::steady_clock;
		const auto Code = Luau::compile(R"(
			local Count, Mode = ...
			local World = game:GetService("Workspace")
			local Positions = table.create(Count)
			for I = 1, Count do
				Positions[I] = Vector3.new((I - 1) % 16 - 7.5, 0, math.floor((I - 1) / 16) - 3.5)
			end
			return function()
				local Sum = 0
				if Mode == "Batch" then
					local Results = World:SampleWaterBatch(Positions)
					for _, Water in Results.Samples do Sum += Water.SurfaceHeight end
				elseif Mode == "Detailed" then
					for _, P in Positions do Sum += World:SampleWater(P).SurfaceHeight end
				else
					for _, P in Positions do Sum += World:GetWaterHeight(P) end
				end
				return Sum
			end
		)");
		for (int Count : {1, 8, 32, 128}) {
			double Baseline = 0;
			for (const char *Mode : {"Height", "Detailed", "Batch"}) {
				Scene S;
				S.Body->SetWaveAmplitude(1.25f);
				S.Body->SetWaveLength(88);
				S.Body->SetWaveDirection(20);
				S.Body->SetChopAmplitude(0.2f);
				S.Body->SetChopLength(32);
				S.Body->SetChopDirection(-49);
				S.Body->SetChopPhase(56);
				S.Body->SetWaveSpread(0.85f);
				S.Body->SetCurrentX(0.25f);
				ScriptEngine Engine(S.Game);
				auto *L = Engine.L;
				ScriptSecurityScope Scope(ScriptSecurityContext::ServerRuntime());
				Require(luau_load(L, "WaterQueryProfile", Code.data(), Code.size(), 0) == LUA_OK,
					"load query measurement");
				lua_pushinteger(L, Count);
				lua_pushstring(L, Mode);
				if (lua_pcall(L, 2, 1, 0) != LUA_OK) throw std::runtime_error(lua_tostring(L, -1));
				Require(lua_isfunction(L, -1), "query measurement is callable");
				double Checksum = 0;
				std::vector<double> Times;
				Times.reserve(3600);
				for (int Frame = 0; Frame < 3856; ++Frame) {
					S.Advance();
					lua_pushvalue(L, -1);
					const auto Start = Clock::now();
					const int Result = lua_pcall(L, 0, 1, 0);
					const auto End = Clock::now();
					if (Result != LUA_OK) throw std::runtime_error(lua_tostring(L, -1));
					Require(lua_isnumber(L, -1), "query response missing");
					Checksum += lua_tonumber(L, -1);
					lua_pop(L, 1);
					if (Frame >= 256) Times.push_back(std::chrono::duration<double, std::micro>(End - Start).count());
				}
				lua_pop(L, 1);
				if (std::string_view(Mode) == "Height") Baseline = Checksum;
				Require(std::isfinite(Checksum) && Checksum != 0 && Near(Checksum, Baseline, 1e-7),
					"all public query paths must sum to the same height");
				std::sort(Times.begin(), Times.end());
				std::cout << "[Water:Luau] " << Mode << " " << Count << " positions (us) p50 " << Times[1799]
					<< " p95 " << Times[3419] << " p99 " << Times[3563] << " max " << Times.back()
					<< " checksum " << Checksum << '\n';
			}
		}
	}

	// Optional Release measurement. Includes field preparation, point
	// generation, provider evaluation and box force integration. It excludes
	// Instance access, Luau, backend submission and the rigid-body step.
	void ProfileWater(bool Columns) {
		using Clock = std::chrono::steady_clock;
		std::array<water::Description, water::MaximumBodies> Seas;
		for (std::size_t I = 0; I < Seas.size(); ++I) {
			auto &Sea = Seas[I];
			Sea.Id = I + 1;
			Sea.Center.x = 220.0f * (float(I) - 7);
			Sea.Size = {200, 200};
			Sea.Current = {0.25f, 0, -0.5f};
			Sea.Waves[0] = {1.25f, 88, 20, 0};
			Sea.Waves[1] = {0.2f, 32, -49, 56};
			Sea.WaveSpread = 0.85f;
		}
		std::array<FluidBoxMotion, MaximumFluidBodies> Hulls;
		std::array<glm::vec3, MaximumFluidSamples> Points;
		std::array<FluidSample, MaximumFluidSamples> Samples;
		for (std::size_t I = 0; I < Hulls.size(); ++I) {
			auto &Hull = Hulls[I];
			Hull.Transform = CFrame(10 * float(I % 16) - 75, -0.37f, 12 * float(I / 16) - 42);
			Hull.Size = {7, 1.6f, 3.4f};
			Hull.CenterOfMass = Hull.Transform.Position;
			Hull.LinearVelocity = {0.8f, 0, 0.2f};
			Hull.Drag = 3;
			Hull.UseBuoyancyColumns = Columns;
		}
		for (unsigned Count : {1u, 32u, 128u}) {
			std::vector<double> Times;
			Times.reserve(10000);
			double Checksum = 0;
			for (int Frame = 0; Frame < 10500; ++Frame) {
				const auto Start = Clock::now();
				const double Time = double(Frame) * Step;
				const WaterFluidProvider Provider(water::Prepare(Seas, 10, Time, Frame, 1));
				for (unsigned I = 0; I < Count; ++I) {
					std::span<glm::vec3, FluidSamplesPerBox> P(Points.data() + I * FluidSamplesPerBox, FluidSamplesPerBox);
					Require(BuildFluidBoxSamples(Hulls[I], P).Succeeded(), "profile hull samples");
				}
				const auto Size = Count * FluidSamplesPerBox;
				Require(Provider.SampleBatch(std::span(Points).first(Size), Time,
					std::span(Samples).first(Size)).Succeeded(), "profile batch");
				for (unsigned I = 0; I < Count; ++I) {
					FluidBoxForces Forces;
					std::span<FluidSample, FluidSamplesPerBox> Values(Samples.data() + I * FluidSamplesPerBox, FluidSamplesPerBox);
					Require(ComputeFluidBoxForces(Hulls[I], Values, {0, -10, 0}, Time, Forces).Succeeded(), "profile forces");
					Checksum += Forces.Force.y + Forces.Torque.z;
				}
				const auto End = Clock::now();
				if (Frame >= 500) Times.push_back(std::chrono::duration<double, std::micro>(End - Start).count());
			}
			std::sort(Times.begin(), Times.end());
			Require(Checksum > 0 && std::isfinite(Checksum), "empty force measurements");
			std::cout << "[Water:Profile] " << (Columns ? "columns" : "cells")
				<< ", 8 bodies, 6 modes, " << Count << " hulls, 10000 steps (us) p50 "
				<< Times[4999] << " p95 " << Times[9499] << " p99 " << Times[9899] << " max " << Times.back()
				<< " checksum " << Checksum << '\n';
		}
	}
}

int main(int Count, char **Arguments) {
	try {
		gargantuan::BootstrapNativeRuntimeSchema();
		TestField();
		TestReference();
		TestGrid();
		TestAdmissionAndPublication();
		TestBoat();
		TestFleet(Count == 2 && std::string_view(Arguments[1]) == "--fleet");
		TestWaterplane();
		TestColumnDrag();
		TestWaveHeadings();
		TestCreatorBoundary();
		if (Count == 2 && std::string_view(Arguments[1]) == "--queries") ProfileQueries();
		if (Count == 2 && std::string_view(Arguments[1]) == "--profile") {
			ProfileWater(false);
			ProfileWater(true);
		}
		std::cout << "[Water:Tests] All checks passed\n";
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Water:Tests] " << Error.what() << '\n';
		return 1;
	}
}
