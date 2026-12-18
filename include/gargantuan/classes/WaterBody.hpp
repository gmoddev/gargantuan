// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#pragma once

#include "gargantuan/classes/generated/WaterBody.hpp"

namespace gargantuan {
	G_ENUM(
		WaterDepthMode,

		Unbounded,
		Fixed,
		Terrain
	)

	class WaterBody final : public Instance {
		I_WaterBody;
	};
}
