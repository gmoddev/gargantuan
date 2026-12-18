// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#pragma once

#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/render/RenderSnapshot.hpp"
#include "gargantuan/water/Surface.hpp"

namespace gargantuan {
	// A compatibility snapshot and a dirty publication use the same value.
	// The renderer never attempts to call a custom native force provider.
	inline std::shared_ptr<const water::Frame> ExtractWater(const WorldRoot &World,
		std::vector<RenderExtractionDiagnostic> &Diagnostics) {
		const auto State = World.CaptureWaterFrame();
		if (State.Visible()) return std::make_shared<const water::Frame>(State);
		if (State.Failure != water::Issue::None && State.Failure != water::Issue::ExternalProvider &&
			State.Failure != water::Issue::InactiveWorld)
			Diagnostics.push_back({RenderExtractionIssue::InvalidEnvironment, {},
				std::string("[Render:Water] ") + water::Describe(State.Failure)});
		return {};
	}
}
