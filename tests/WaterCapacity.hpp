// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#pragma once

#include "gargantuan/classes/WaterBody.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "gargantuan/water/Surface.hpp"
#include <array>
#include <memory>

namespace gargantuan::water::test {
	// Each patch requires 256 x 128 cells with the current interpolation
	// tolerance. Leave dry channels so a wider first patch tests grid denial
	// independently of the closed-edge overlap check.
	inline auto CapacityField(const std::shared_ptr<Workspace> &World) {
		std::array<std::shared_ptr<WaterBody>, MaximumBodies> Seas;
		World->SetGravity(10);
		for (std::size_t I = 0; I < Seas.size(); ++I) {
			auto &Sea = Seas[I];
			Sea = std::make_shared<WaterBody>();
			Sea->SetCenter({570 * (float(I % 4) - 1.5f), 0, 360 * (float(I / 4) - 0.5f)});
			Sea->SetWidth(552);
			Sea->SetLength(338);
			Sea->SetWaveAmplitude(1.25f);
			Sea->SetWaveLength(88);
			Sea->SetWaveDirection(20);
			Sea->SetWavePhase(float(I) * 43);
			Sea->SetChopAmplitude(0.2f);
			Sea->SetChopLength(32);
			Sea->SetChopDirection(-49);
			Sea->SetChopPhase(56);
			Sea->SetWaveSpread(0.85f);
			Sea->SetCurrentX(I % 2 == 0 ? 0.25f : -0.25f);
			Sea->SetParent(World);
		}
		return Seas;
	}
}
