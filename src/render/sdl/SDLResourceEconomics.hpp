#pragma once

#include <SDL3/SDL.h>
#include <stdexcept>
#include <string_view>

namespace gargantuan {
	// Process-local qualification controls, captured before device allocation.
	// No creator setting, saved policy, schema or default promotion.
	inline void ApplySDLResourceEconomicsControls(bool &ReleaseStaging, bool &BoundedUploads) {
		if (const auto *Value = SDL_getenv("GARGANTUAN_RENDER_MESH_STAGING")) {
			const std::string_view Mode(Value);
			if (Mode == "Release") ReleaseStaging = true;
			else if (Mode == "Retain") ReleaseStaging = false;
			else if (!Mode.empty()) throw std::invalid_argument("[Renderer:Experiment] Invalid mesh staging mode");
		}
		if (const auto *Value = SDL_getenv("GARGANTUAN_RENDER_INSTANCE_UPLOADS")) {
			const std::string_view Mode(Value);
			if (Mode == "Bounded") BoundedUploads = true;
			else if (Mode == "Current") BoundedUploads = false;
			else if (!Mode.empty()) throw std::invalid_argument("[Renderer:Experiment] Invalid instance upload mode");
		}
	}
}
