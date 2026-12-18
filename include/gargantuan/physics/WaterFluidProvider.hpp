// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#pragma once

#include "gargantuan/physics/FluidForces.hpp"
#include "gargantuan/water/Surface.hpp"

namespace gargantuan {
	class WaterFluidProvider final : public IFluidProvider {
	  public:
		explicit WaterFluidProvider(const water::Frame &Value) : State(Value) {}
		[[nodiscard]] const water::Frame &GetFrame() const noexcept { return State; }
		[[nodiscard]] PhysicsOperationResult SampleBatch(std::span<const glm::vec3> Positions,
			double SimulationTime, std::span<FluidSample> Samples) const override;

	  private:
		water::Frame State;
	};
}
