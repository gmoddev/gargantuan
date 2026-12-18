#pragma once

#include "gargantuan/physics/PhysicsTypes.hpp"

#include <array>
#include <span>

namespace gargantuan {
	inline constexpr std::size_t MaximumFluidBodies = 128;
	inline constexpr std::size_t FluidSamplesPerBox = 8;
	inline constexpr std::size_t MaximumFluidSamples = MaximumFluidBodies * FluidSamplesPerBox;

	// All fields are copied values in the caller's physical world space. SurfaceHeight
	// is the surface's Y at the queried X/Z. Normal points out of the fluid.
	struct FluidSample {
		bool InInfluence = false;
		float SurfaceHeight = 0.0f;
		glm::vec3 SurfaceNormal{0.0f, 1.0f, 0.0f};
		float Density = 1.0f;
		glm::vec3 Velocity{0.0f};
		double SimulationTime = 0.0;
		bool HasBed = false;
		bool Unavailable = false;
		std::uint8_t WaterIndex = 0;
		float BedHeight = 0.0f;
		glm::vec3 BedNormal{0.0f, 1.0f, 0.0f};
	};

	class IFluidProvider {
	  public:
		virtual ~IFluidProvider() = default;
		// Main-only, synchronous, bounded and read-only: no Instance access, callbacks,
		// renderer state, retained spans, or authoritative mutation. Fill every output.
		[[nodiscard]] virtual PhysicsOperationResult SampleBatch(
			std::span<const glm::vec3> Positions, double SimulationTime, std::span<FluidSample> Samples
		) const = 0;
	};

	struct FlatFluidDescription {
		float SurfaceHeight = 0.0f;
		float Density = 1.0f;
		glm::vec3 Velocity{0.0f};
		glm::vec2 MinimumXZ{-100'000.0f};
		glm::vec2 MaximumXZ{100'000.0f};
	};

	class FlatFluidProvider final : public IFluidProvider {
	  public:
		explicit FlatFluidProvider(FlatFluidDescription Description) : Description(Description) {}
		[[nodiscard]] PhysicsOperationResult SampleBatch(
			std::span<const glm::vec3> Positions, double SimulationTime, std::span<FluidSample> Samples
		) const override;
	  private:
		FlatFluidDescription Description;
	};

	struct FluidBoxMotion {
		CFrame Transform;
		glm::vec3 Size{1.0f};
		glm::vec3 CenterOfMass{0.0f};
		glm::vec3 LinearVelocity{0.0f};
		glm::vec3 AngularVelocity{0.0f};
		float Drag = 1.0f;
		bool UseBuoyancyColumns = false;
	};

	struct FluidBoxForces {
		glm::vec3 Force{0.0f};
		glm::vec3 Torque{0.0f};
		float SubmergedVolume = 0.0f;
	};

	[[nodiscard]] PhysicsOperationResult BuildFluidBoxSamples(
		const FluidBoxMotion &Box, std::span<glm::vec3, FluidSamplesPerBox> Positions);
	// The default samples eight equal-volume cells. The optional hull rule samples
	// eight area-weighted local-Y columns, integrating depth and first moments.
	// Both approximate a curved surface and partial coverage at the shore.
	// Invalid input leaves Output untouched. Force and torque each use the existing
	// rigid-control magnitude ceiling (1e6), with explicit failure rather than clamping.
	[[nodiscard]] PhysicsOperationResult ComputeFluidBoxForces(
		const FluidBoxMotion &Box, std::span<const FluidSample, FluidSamplesPerBox> Samples,
		glm::vec3 Gravity, double SimulationTime, FluidBoxForces &Output);

	struct FluidStepProfile {
		std::size_t CandidateBodies = 0;
		std::size_t AppliedBodies = 0;
		std::size_t UnsupportedBodies = 0;
		std::size_t FailedBodies = 0;
		std::size_t DeferredBodies = 0;
		std::size_t SampleCount = 0;
		bool ProviderFailed = false;
		std::size_t UnavailableBodies = 0;
	};
}
