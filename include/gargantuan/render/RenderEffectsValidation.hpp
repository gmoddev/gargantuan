#pragma once

#include "gargantuan/render/RenderEffects.hpp"
#include <cmath>

namespace gargantuan {
	inline bool AreValidRenderEffects(
		const RenderPostProcessingSettings &Post,
		const RenderAtmosphereSettings &Atmosphere,
		const RenderOcclusionSettings &Occlusion
	) {
		const auto Within = [](float Value, float Minimum, float Maximum) {
			return std::isfinite(Value) && Value >= Minimum && Value <= Maximum;
		};
		return Within(Post.BloomIntensity, 0, 8) && Within(Post.BloomThreshold, 0, 64) &&
			   Within(Post.BloomSpread, 0, 1) && Within(Post.Saturation, 0, 2) && Within(Post.Contrast, 0, 2) &&
			   Within(Post.ColorBalance.r, 0, 2) && Within(Post.ColorBalance.g, 0, 2) &&
			   Within(Post.ColorBalance.b, 0, 2) && Within(Post.ExposureKey, 0.01f, 1) &&
			   Within(Post.ExposureMinimum, 1.0f / 256, 1) && Within(Post.ExposureMaximum, 1, 256) &&
			   Within(Post.ExposureAdaptation, 0, 20) && Within(Atmosphere.Density, 0, 8) &&
			   Within(Atmosphere.Rayleigh, 0, 8) && Within(Atmosphere.Mie, 0, 8) &&
			   Within(Atmosphere.Anisotropy, 0, 0.95f) && Within(Atmosphere.HeightFogDensity, 0, 1) &&
			   Within(Atmosphere.HeightFogFalloff, 0, 10) && Within(Atmosphere.HeightFogBase, -100000, 100000) &&
			   Within(Occlusion.Radius, 0.01f, 32) && Within(Occlusion.Strength, 0, 4) &&
			   Within(Occlusion.Bias, 0, 1) && Within(Occlusion.ContactShadowDistance, 0.01f, 16) &&
			   Within(Occlusion.ContactShadowStrength, 0, 1);
	}
}
