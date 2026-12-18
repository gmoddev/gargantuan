#include "gargantuan/physics/FluidForces.hpp"

#include <algorithm>
#include <cmath>

namespace gargantuan {
	namespace {
		bool Finite(glm::vec3 Value) {
			return std::isfinite(Value.x) && std::isfinite(Value.y) && std::isfinite(Value.z);
		}
		bool ValidVector(glm::vec3 Value) { return Finite(Value) && glm::dot(Value, Value) <= 1.0e12f; }
		bool ValidBox(const FluidBoxMotion &Box) {
			if (!ValidVector(Box.Transform.Position) || !ValidVector(Box.CenterOfMass) ||
				!ValidVector(Box.LinearVelocity) || !ValidVector(Box.AngularVelocity) ||
				!Finite(Box.Size) || glm::any(glm::lessThanEqual(Box.Size, glm::vec3(0.0f))) ||
				!std::isfinite(Box.Drag) || Box.Drag < 0.0f || Box.Drag > 100.0f) return false;
			const auto &R = Box.Transform.Rotation;
			for (int Axis = 0; Axis < 3; ++Axis)
				if (!Finite(R[Axis]) || std::abs(glm::dot(R[Axis], R[Axis]) - 1.0f) > 1.0e-5f) return false;
			return std::abs(glm::dot(R[0], R[1])) <= 1.0e-5f &&
				std::abs(glm::dot(R[0], R[2])) <= 1.0e-5f &&
				std::abs(glm::dot(R[1], R[2])) <= 1.0e-5f && glm::determinant(R) > 0.0f;
		}
		PhysicsOperationResult Invalid(const char *Message) {
			return {PhysicsOperationStatus::InvalidDescription, Message};
		}

		// Midpoints along the longer side avoid clustering samples at the
		// ends. Adjust the weights to integrate x² and use two Gauss points
		// across the beam. Both axes integrate cubics exactly on a flat box.
		static_assert(FluidSamplesPerBox == 8);
		glm::vec3 ColumnStation(glm::vec3 Size, std::size_t Index) {
			const float Length = (static_cast<float>(Index % 4) - 1.5f) * 0.25f;
			constexpr float Offset = 0.28867513459481287f; // 1 / (2 sqrt(3))
			const float Beam = Index < 4 ? -Offset : Offset;
			return Size.x >= Size.z ? glm::vec3(Length, 0, Beam) : glm::vec3(Beam, 0, Length);
		}

		double ColumnWeight(std::size_t Index) {
			return Index % 4 == 0 || Index % 4 == 3 ? 13.0 / 96.0 : 11.0 / 96.0;
		}
	}

	PhysicsOperationResult FlatFluidProvider::SampleBatch(
		std::span<const glm::vec3> Positions, double SimulationTime, std::span<FluidSample> Samples
	) const {
		if (Positions.size() != Samples.size() || Positions.size() > MaximumFluidSamples ||
			!std::isfinite(SimulationTime) || SimulationTime < 0.0 ||
			!std::isfinite(Description.SurfaceHeight) || std::abs(Description.SurfaceHeight) > 100'000.0f ||
			!std::isfinite(Description.Density) || Description.Density <= 0.0f || Description.Density > 1000.0f ||
			!ValidVector(Description.Velocity)) return Invalid("Invalid flat fluid batch or description");
		for (int Axis = 0; Axis < 2; ++Axis)
			if (!std::isfinite(Description.MinimumXZ[Axis]) || !std::isfinite(Description.MaximumXZ[Axis]) ||
				Description.MinimumXZ[Axis] > Description.MaximumXZ[Axis]) return Invalid("Invalid flat fluid influence bounds");
		for (const auto Position : Positions)
			if (!ValidVector(Position)) return Invalid("Invalid fluid sample position");
		for (std::size_t Index = 0; Index < Positions.size(); ++Index) {
			const auto Position = Positions[Index];
			Samples[Index] = {
				.InInfluence = Position.x >= Description.MinimumXZ.x && Position.x <= Description.MaximumXZ.x &&
					Position.z >= Description.MinimumXZ.y && Position.z <= Description.MaximumXZ.y,
				.SurfaceHeight = Description.SurfaceHeight,
				.SurfaceNormal = {0.0f, 1.0f, 0.0f},
				.Density = Description.Density,
				.Velocity = Description.Velocity,
				.SimulationTime = SimulationTime,
			};
		}
		return {};
	}

	PhysicsOperationResult BuildFluidBoxSamples(
		const FluidBoxMotion &Box, std::span<glm::vec3, FluidSamplesPerBox> Positions
	) {
		if (!ValidBox(Box)) return Invalid("Invalid buoyancy box motion");
		std::array<glm::vec3, FluidSamplesPerBox> Candidate;
		for (std::size_t Index = 0; Index < Candidate.size(); ++Index) {
			const auto Local = Box.UseBuoyancyColumns ? ColumnStation(Box.Size, Index) :
				glm::vec3((Index & 1) ? 0.25f : -0.25f, (Index & 2) ? 0.25f : -0.25f,
					(Index & 4) ? 0.25f : -0.25f);
			Candidate[Index] = Box.Transform.Position + Box.Transform.Rotation * (Box.Size * Local);
			if (!ValidVector(Candidate[Index])) return Invalid("Buoyancy sample is outside the supported coordinate bound");
		}
		std::copy(Candidate.begin(), Candidate.end(), Positions.begin());
		return {};
	}

	PhysicsOperationResult ComputeFluidBoxForces(
		const FluidBoxMotion &Box, std::span<const FluidSample, FluidSamplesPerBox> Samples,
		glm::vec3 Gravity, double SimulationTime, FluidBoxForces &Output
	) {
		std::array<glm::vec3, FluidSamplesPerBox> Positions;
		if (!ValidVector(Gravity) || !std::isfinite(SimulationTime) || SimulationTime < 0.0 ||
			!BuildFluidBoxSamples(Box, Positions).Succeeded()) return Invalid("Invalid buoyancy force request");
		const double CellVolume = static_cast<double>(Box.Size.x) * Box.Size.y * Box.Size.z / FluidSamplesPerBox;
		if (!std::isfinite(CellVolume) || CellVolume <= 0.0) return Invalid("Invalid buoyancy volume");
		FluidBoxForces Candidate;
		for (std::size_t Index = 0; Index < Samples.size(); ++Index) {
			const auto &Sample = Samples[Index];
			if (!std::isfinite(Sample.SimulationTime) || Sample.SimulationTime != SimulationTime)
				return Invalid("Malformed or stale fluid sample time");
			if (!Sample.InInfluence) continue;
			if (!std::isfinite(Sample.SurfaceHeight) || !Finite(Sample.SurfaceNormal) ||
				std::abs(glm::dot(Sample.SurfaceNormal, Sample.SurfaceNormal) - 1.0f) > 1.0e-4f ||
				Sample.SurfaceNormal.y <= 0.0001f || !std::isfinite(Sample.Density) ||
				Sample.Density <= 0.0f || Sample.Density > 1000.0f || !ValidVector(Sample.Velocity) ||
				Sample.SimulationTime != SimulationTime) return Invalid("Malformed or stale fluid sample");
			const auto &N = Sample.SurfaceNormal;
			const auto &R = Box.Transform.Rotation;
			const float SignedDepth = (Sample.SurfaceHeight - Positions[Index].y) * N.y;
			auto Arm = Positions[Index] - Box.CenterOfMass;
			double Fraction;
			double Volume = CellVolume;
			float WetLength = 0;
			if (Box.UseBuoyancyColumns) {
				// Clip the local-Y segment against this station's tangent
				// plane. With a vertical side and flat water this also moves
				// the roll lever to the actual submerged centroid.
				const float Projection = glm::dot(N, R[1]);
				const double Extent = std::abs(static_cast<double>(Projection)) * Box.Size.y;
				Fraction = Extent > 0 ? std::clamp(0.5 + SignedDepth / Extent, 0.0, 1.0) :
					(SignedDepth > 0 ? 1.0 : SignedDepth < 0 ? 0.0 : 0.5);
				WetLength = static_cast<float>(Box.Size.y * Fraction);
				if (Projection != 0)
					Arm -= R[1] * std::copysign(0.5f * (Box.Size.y - WetLength), Projection);
				Volume *= FluidSamplesPerBox * ColumnWeight(Index);
			} else {
				const float HalfDepth = 0.25f * (std::abs(glm::dot(N, R[0])) * Box.Size.x +
					std::abs(glm::dot(N, R[1])) * Box.Size.y + std::abs(glm::dot(N, R[2])) * Box.Size.z);
				Fraction = std::clamp(0.5 + static_cast<double>(SignedDepth) / (2.0 * HalfDepth), 0.0, 1.0);
			}
			const double DisplacedMass = Sample.Density * Volume * Fraction;
			const auto RelativeVelocity = Box.LinearVelocity + glm::cross(Box.AngularVelocity, Arm) - Sample.Velocity;
			const auto Force = static_cast<float>(DisplacedMass) * (-Gravity - Box.Drag * RelativeVelocity);
			Candidate.Force += Force;
			Candidate.Torque += glm::cross(Arm, Force);
			if (Box.UseBuoyancyColumns && WetLength > 0 && Box.Drag > 0) {
				// Integrate angular drag about the column centroid. A segment
				// has mean squared distance WetLength²/12 along its axis.
				const auto Spin = Box.AngularVelocity - R[1] * glm::dot(Box.AngularVelocity, R[1]);
				Candidate.Torque -= Spin * static_cast<float>(DisplacedMass * Box.Drag * WetLength * WetLength / 12.0);
			}
			Candidate.SubmergedVolume += static_cast<float>(Volume * Fraction);
		}
		if (!ValidVector(Candidate.Force) || !ValidVector(Candidate.Torque) ||
			!std::isfinite(Candidate.SubmergedVolume)) return Invalid("Fluid force exceeds rigid control bounds");
		Output = Candidate;
		return {};
	}
}
