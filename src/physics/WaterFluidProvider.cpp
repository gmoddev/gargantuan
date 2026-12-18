// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#include "gargantuan/physics/WaterFluidProvider.hpp"

#include <cmath>

namespace gargantuan {
	PhysicsOperationResult WaterFluidProvider::SampleBatch(std::span<const glm::vec3> Positions,
		double SimulationTime, std::span<FluidSample> Samples) const {
		if (Samples.size() != Positions.size() || Positions.size() > MaximumFluidSamples ||
			!std::isfinite(SimulationTime) || SimulationTime < 0 || SimulationTime != State.SimulationTime ||
			State.Failure != water::Issue::None || State.Count > water::MaximumBodies)
			return {PhysicsOperationStatus::InvalidDescription, "[Physics:Water] Invalid or stale sample batch"};
		for (const auto Point : Positions)
			if (!water::ValidPoint(Point))
				return {PhysicsOperationStatus::InvalidDescription, "[Physics:Water] Invalid position"};

		for (std::size_t I = 0; I < Positions.size(); ++I) {
			const auto Point = water::Evaluate(State, Positions[I]);
			Samples[I] = {
				.InInfluence = Point.InInfluence,
				.SurfaceHeight = Point.Height,
				.SurfaceNormal = Point.Normal,
				.Density = Point.InInfluence ? State.Bodies[Point.Index].Density : 1.0f,
				.Velocity = Point.Velocity,
				.SimulationTime = SimulationTime,
				.HasBed = Point.HasBed,
				.Unavailable = Point.Failure != water::Issue::None,
				.WaterIndex = Point.Index,
				.BedHeight = Point.BedHeight,
				.BedNormal = Point.BedNormal,
			};
		}
		return {};
	}
}
