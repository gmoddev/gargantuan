#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/classes/WaterBody.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/water/Bed.hpp"
#include "gargantuan/water/Wake.hpp"
#include "gargantuan/physics/WaterFluidProvider.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/network/SpatialTransferProtection.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace gargantuan {
	water::Frame WorldRoot::CaptureWaterFrame() const {
		if (GetCurrentExecutionDomain() != ExecutionDomain::Main ||
			!GetCurrentScriptSecurityContext().HasCapability(ScriptCapability::ReadDataModel))
			throw std::runtime_error("[Physics:Authority] Water queries require ReadDataModel on Main");
		return CopyWaterFrame();
	}

	water::Frame WorldRoot::CopyWaterFrame() const {
		const auto Unavailable = [&](water::Issue Failure) {
			return water::Frame{.WorldEpoch = WaterEpoch, .Step = FluidStep,
				.SimulationTime = FluidSimulationTime, .Failure = Failure};
		};
		if (ShuttingDownPhysics || GetDestroyed() || IsDestroying() || !IsSpatiallyAvailable())
			return Unavailable(water::Issue::InactiveWorld);
		// An arbitrary native override has no renderable description. Never
		// pretend it matches a different, authored field or invoke it from Luau.
		if (FluidProvider) return Unavailable(water::Issue::ExternalProvider);
		if (WaterBodies.size() > water::MaximumBodies)
			return Unavailable(water::Issue::TooManyBodies);
		std::array<water::Description, water::MaximumBodies> Bodies;
		std::size_t Count = 0;
		const bool Flat = WaterBodies.empty() && GetFluidEnabled();
		if (Flat) {
			auto &Input = Bodies[Count++];
			Input.Center.y = GetFluidSurfaceHeight();
			Input.Density = GetFluidDensity();
			Input.Current = GetFluidVelocity();
		}
		water::BedBudget Budget;
		for (const auto &[Id, Entry] : WaterBodies) {
			const auto Body = Entry.Body.lock();
			if (!Body || Body->GetDestroyed() || Body->IsDestroying() || !Body->GetEnabled()) {
				Entry.Bed.reset();
				continue;
			}
			auto &Input = Bodies[Count++];
			Input.Id = Entry.Id;
			Input.Center = Body->GetCenter();
			Input.Size = {Body->GetWidth(), Body->GetLength()};
			Input.Density = Body->GetDensity();
			Input.Current = {Body->GetCurrentX(), 0, Body->GetCurrentZ()};
			Input.Color = static_cast<glm::vec3>(Body->GetWaterColor());
			Input.Transparency = Body->GetTransparency();
			Input.RippleStrength = Body->GetRippleStrength();
			Input.WaveSpread = Body->GetWaveSpread();
			Input.Waves[0] = {Body->GetWaveAmplitude(), Body->GetWaveLength(),
				Body->GetWaveDirection(), Body->GetWavePhase()};
			Input.Waves[1] = {Body->GetChopAmplitude(), Body->GetChopLength(),
				Body->GetChopDirection(), Body->GetChopPhase()};
			auto &Depth = Input.Depth;
			switch (Body->GetDepthMode()) {
				case Enums::WaterDepthMode::Unbounded: Depth.Mode = water::DepthMode::Unbounded; break;
				case Enums::WaterDepthMode::Fixed: Depth.Mode = water::DepthMode::Fixed; break;
				case Enums::WaterDepthMode::Terrain: Depth.Mode = water::DepthMode::Terrain; break;
				default: return Unavailable(water::Issue::InvalidDescription);
			}
			Depth.WakeStrength = Body->GetWakeStrength();
			if (Depth.WakeStrength > 0 && GetFluidEnabled() && Entry.Wakes)
				Input.Wakes = water::CaptureWakes(Entry.Wakes, FluidSimulationTime, FluidStep, Input.Center, Input.Size, Input.Current);
			if (Depth.Mode == water::DepthMode::Unbounded) { Entry.Bed.reset(); continue; }
			Depth.FixedDepth = Body->GetFixedDepth();
			Depth.TerrainDepthLimit = Body->GetTerrainDepthLimit();
			Depth.WaveAttenuationDepth = Body->GetWaveAttenuationDepth();
			Depth.ShallowColor = static_cast<glm::vec3>(Body->GetShallowColor());
			Depth.ShallowDepth = Body->GetShallowDepth();
			Depth.ShoreFoam = Body->GetShoreFoam();
			if (Depth.Mode != water::DepthMode::Terrain) { Entry.Bed.reset(); continue; }
			const auto Owner = GetOwnedTerrain();
			if (!Owner || !Owner->Field) {
				Entry.Bed.reset();
				Depth.Failure = water::Issue::NoTerrain;
				continue;
			}
			water::Coverage Covered;
			if (Owner->Source || TerrainReplicaCoverageRequired || !TerrainMotionAdmission.expired())
				Covered = [this](glm::vec3 Center, glm::vec3 Extent) {
					return HasTerrainQueryCoverage(Center, Center, Extent);
				};
			water::CaptureBed(Input, Owner->GetField(), Covered, Entry.Bed, Budget);
		}
		return water::Prepare(std::span(Bodies).first(Count), GetGravity(),
			FluidSimulationTime, FluidStep, WaterEpoch, Flat);
	}

	void WorldRoot::SetFluidProvider(std::shared_ptr<const IFluidProvider> Provider) {
		AssertCanMutate();
		if (!GetCurrentScriptSecurityContext().HasCapability(ScriptCapability::MutateDataModel))
			throw std::runtime_error("[Physics:Authority] Fluid provider installation requires MutateDataModel");
		if (SteppingPhysics || ShuttingDownPhysics || GetDestroyed() || IsDestroying())
			throw std::logic_error("[Physics:Fluid] Provider installation requires a live non-stepping world");
		FluidProvider = std::move(Provider);
		for (auto &[Id, Entry] : WaterBodies) Entry.Wakes.reset();
	}

	void WorldRoot::ApplyFluidForces() {
		LastFluidProfile = {};
		if (WaterBodies.size() <= water::MaximumBodies) {
			for (auto &[Id, Entry] : WaterBodies) {
				if (!Entry.Wakes) continue;
				const auto Owner = Entry.Body.lock();
				if (!GetFluidEnabled() || !Owner || !Owner->GetEnabled() || !Owner->GetWakeStrength())
					Entry.Wakes.reset();
			}
		}
		if (!GetFluidEnabled()) return;
		struct BodyInput { PhysicsBodyId Body; ObjectId Object; FluidBoxMotion Motion; };
		std::array<BodyInput, MaximumFluidBodies> Bodies;
		std::array<glm::vec3, MaximumFluidSamples> Positions;
		std::array<FluidSample, MaximumFluidSamples> Samples;
		std::size_t Count = 0;
		const auto Realm = GetDataModel();
		const auto Protection = Realm ? Realm->GetSpatialTransferProtection() : nullptr;
		for (const auto &Part : Parts) {
			if (!Part || Part->GetDestroyed() || Part->IsDestroying() || !Part->GetBuoyancyEnabled()) continue;
			if (Protection && Protection->Reservations.HoldsMember(Part->GetObjectId())) continue;
			const auto Found = PartBodies.find(Part->GetObjectId());
			if (Found == PartBodies.end()) continue;
			const auto State = Physics.GetBodyState(Found->second);
			if (!State || State->Description.Anchored || State->Description.Kinematic) continue;
			++LastFluidProfile.CandidateBodies;
			if (State->Description.Shape.Kind != PhysicsShapeKind::Box) {
				++LastFluidProfile.UnsupportedBodies;
				continue;
			}
			if (Count == MaximumFluidBodies) { ++LastFluidProfile.DeferredBodies; continue; }
			const auto Mass = Physics.GetMassProperties(Found->second);
			if (!Mass) { ++LastFluidProfile.FailedBodies; continue; }
			auto &Input = Bodies[Count];
			Input = {.Body = Found->second, .Object = Part->GetObjectId(), .Motion = {
				.Transform = State->Transform,
				.Size = State->Description.Shape.Size,
				.CenterOfMass = State->Transform.Position + State->Transform.Rotation * Mass->LocalCenter,
				.LinearVelocity = State->LinearVelocity,
				.AngularVelocity = State->AngularVelocity,
				.Drag = Part->GetFluidDrag(),
				.UseBuoyancyColumns = Part->GetUseBuoyancyColumns(),
			}};
			if (!BuildFluidBoxSamples(Input.Motion,
				std::span<glm::vec3, FluidSamplesPerBox>(Positions.data() + Count * FluidSamplesPerBox, FluidSamplesPerBox)).Succeeded()) {
				++LastFluidProfile.FailedBodies;
				continue;
			}
			++Count;
		}
		if (Count == 0) return;
		LastFluidProfile.SampleCount = Count * FluidSamplesPerBox;
		const auto Provider = FluidProvider;
		const WaterFluidProvider Water(CopyWaterFrame());
		for (std::size_t Index = 0; Index < LastFluidProfile.SampleCount; ++Index)
			Samples[Index].SimulationTime = std::numeric_limits<double>::quiet_NaN();
		try {
			if (!(Provider ? Provider.get() : &Water)->SampleBatch(
				std::span<const glm::vec3>(Positions.data(), LastFluidProfile.SampleCount), FluidSimulationTime,
				std::span<FluidSample>(Samples.data(), LastFluidProfile.SampleCount)).Succeeded()) {
				LastFluidProfile.ProviderFailed = true;
				LastFluidProfile.FailedBodies += Count;
				return;
			}
		} catch (...) {
			LastFluidProfile.ProviderFailed = true;
			LastFluidProfile.FailedBodies += Count;
			return;
		}
		// Validate the complete batch before applying any provider-derived force.
		std::array<FluidBoxForces, MaximumFluidBodies> Forces;
		for (std::size_t Index = 0; Index < Count; ++Index) {
			const std::span<const FluidSample, FluidSamplesPerBox> Hull(
				Samples.data() + Index * FluidSamplesPerBox, FluidSamplesPerBox);
			if (!Provider && std::ranges::any_of(Hull, &FluidSample::Unavailable)) {
				// No partial support from a hull straddling unknown terrain.
				++LastFluidProfile.UnavailableBodies;
				continue;
			}
			if (!ComputeFluidBoxForces(Bodies[Index].Motion, Hull,
				{0.0f, -GetGravity(), 0.0f}, FluidSimulationTime, Forces[Index]).Succeeded()) {
				LastFluidProfile.ProviderFailed = true;
				LastFluidProfile.FailedBodies += Count;
				return;
			}
		}
		for (std::size_t Index = 0; Index < Count; ++Index) {
			const auto &Force = Forces[Index];
			if (Force.Force == glm::vec3(0.0f) && Force.Torque == glm::vec3(0.0f)) continue;
			const auto Body = Bodies[Index].Body;
			if (!Physics.IsBodyValid(Body)) {
				Forces[Index] = {};
				++LastFluidProfile.FailedBodies;
				continue;
			}
			const auto AppliedForce = Physics.ApplyForce(Body, Force.Force);
			const auto AppliedTorque = Physics.ApplyTorque(Body, Force.Torque);
			if (AppliedForce.Succeeded() && AppliedTorque.Succeeded()) ++LastFluidProfile.AppliedBodies;
			else {
				Forces[Index] = {};
				++LastFluidProfile.FailedBodies;
			}
		}

		// Emit from accepted moving surface contacts only. Reuse the eight
		// samples already taken for forces. No queries or graph references
		// enter the renderer. Slots include the rigid generation.
		if (Provider) return;
		const auto &State = Water.GetFrame();
		for (std::size_t I = 0; I < State.Count; ++I) {
			const auto &Surface = State.Bodies[I];
			if (!Surface.Depth.WakeStrength) continue;
			std::array<water::Emitter, water::MaximumWakeSegments> Emitters;
			std::array<ObjectId, water::MaximumHullContacts> Contacts;
			std::size_t ContactCount = 0, Used = 0;
			for (std::size_t J = 0; J < Count; ++J) {
				if (Forces[J].SubmergedVolume <= 0) continue;
				const auto &Motion = Bodies[J].Motion;
				const auto &R = Motion.Transform.Rotation;
				const auto Extent = [&](glm::vec3 Axis) {
					return glm::dot(glm::abs(glm::transpose(R) * Axis), Motion.Size) * 0.5f;
				};
				const auto &Center = Motion.Transform.Position;
				const float HalfHeight = Extent({0, 1, 0});
				const auto Hull = std::span(Samples).subspan(J * FluidSamplesPerBox, FluidSamplesPerBox);
				if (!std::ranges::any_of(Hull, [&](const FluidSample &S) {
					return S.InInfluence && S.WaterIndex == I && std::abs(Center.y - S.SurfaceHeight) <= HalfHeight;
				})) continue;
				if (ContactCount < Contacts.size()) Contacts[ContactCount++] = Bodies[J].Object;
				const auto Relative = Motion.LinearVelocity - Surface.Current;
				const glm::vec2 Travel(Relative.x, Relative.z);
				const float Speed = glm::length(Travel);
				if (!(Speed > 0.5f && Speed < 1000.0f)) continue;
				const auto Ahead = Travel / Speed;
				const float Width = std::clamp(Extent({-Ahead.y, 0, Ahead.x}), 0.15f, 16.0f);
				const auto Stern = glm::vec2(Center.x, Center.z) - Ahead * Extent({Ahead.x, 0, Ahead.y});
				const auto Id = Bodies[J].Body;
				Emitters[Used++] = {(static_cast<std::uint64_t>(Id.Generation) << 32) | Id.Slot, Stern, Width, Speed};
				if (Used == Emitters.size()) break;
			}
			for (auto &[Id, Entry] : WaterBodies) {
				if (Entry.Id != Surface.Id) continue;
				water::AdvanceWakes(Entry.Wakes, Surface, FluidSimulationTime, FluidStep,
					std::span(Emitters).first(Used), std::span(Contacts).first(ContactCount));
				break;
			}
		}
	}

	int WorldRoot::GetFluidStepInfo(lua_State *L, Instance *InstanceValue) {
		if (!GetCurrentScriptSecurityContext().HasCapability(ScriptCapability::ReadDataModel))
			throw std::runtime_error("[Physics:Authority] Fluid inspection requires ReadDataModel");
		auto *World = dynamic_cast<WorldRoot *>(InstanceValue);
		if (!World || World->GetDestroyed() || World->IsDestroying()) { lua_pushnil(L); return 1; }
		const auto &Profile = World->GetLastFluidProfile();
		lua_createtable(L, 0, 8);
		auto SetCount = [L](const char *Name, std::size_t Count) {
			lua_pushnumber(L, static_cast<lua_Number>(Count)); lua_setfield(L, -2, Name);
		};
		SetCount("CandidateBodies", Profile.CandidateBodies);
		SetCount("AppliedBodies", Profile.AppliedBodies);
		SetCount("UnsupportedBodies", Profile.UnsupportedBodies);
		SetCount("FailedBodies", Profile.FailedBodies);
		SetCount("UnavailableBodies", Profile.UnavailableBodies);
		SetCount("DeferredBodies", Profile.DeferredBodies);
		SetCount("SampleCount", Profile.SampleCount);
		lua_pushboolean(L, Profile.ProviderFailed); lua_setfield(L, -2, "ProviderFailed");
		lua_setreadonly(L, -1, true);
		return 1;
	}
}
