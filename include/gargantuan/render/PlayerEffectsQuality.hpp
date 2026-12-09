#pragma once

#include "gargantuan/render/RenderEffects.hpp"
#include "gargantuan/runtime/PlayerSettings.hpp"
#include <algorithm>

namespace gargantuan {
	[[nodiscard]] inline unsigned GetGraphicsQualityLevel(const std::string &Value) {
		if (Value == "Off") return 0;
		if (Value == "Low") return 1;
		if (Value == "Medium") return 2;
		if (Value == "Ultra") return 4;
		return 3;
	}
	[[nodiscard]] inline RenderEffectsQuality GetPlayerEffectsQuality(const PlayerGraphicsSettings &Settings) {
		const auto Preset = GetGraphicsQualityLevel(Settings.RenderQuality);
		const auto Level = [&](const std::string &Override) {
			const auto Requested = Override == "Authored" ? Preset : GetGraphicsQualityLevel(Override);
			return Settings.RenderQuality == "Custom" ? Requested : std::min(Preset, Requested);
		};
		const auto Bloom = Level(Settings.BloomQuality);
		const auto Ao = Level(Settings.AmbientOcclusionQuality);
		const auto Atmosphere = Level(Settings.AtmosphereQuality);
		const auto Contacts = Level(Settings.ContactShadowQuality);
		RenderEffectsQuality Result;
		Result.Bloom = Bloom != 0;
		Result.BloomLevels = Bloom ? Bloom + 2 : 0;
		Result.AmbientOcclusion = Ao >= 2;
		Result.OcclusionSamples = Ao == 4 ? 16 : Ao == 3 ? 8 : 4;
		Result.OcclusionResolutionDivisor = Ao == 4 ? 1 : 2;
		Result.ContactShadowSamples = Contacts == 4 ? 16 : Contacts == 3 ? 8 : 4;
		Result.ContactShadowResolutionDivisor = Contacts == 4 ? 1 : 2;
		Result.Atmosphere = Atmosphere != 0;
		Result.AtmosphereSamples = Atmosphere == 4 ? 24 : Atmosphere == 3 ? 16 : Atmosphere == 2 ? 12 : 8;
		Result.ContactShadows = Contacts >= 2;
		Result.AutoExposure = Preset != 0 && Settings.AutoExposure != "Off";
		Result.Reflections = Preset != 0 && Settings.ReflectionQuality != "Off";
		Result.HeightFog = Preset != 0 && Settings.Fog != "Off";
		// Two-phase variation is optional and has no cheaper intermediate mode.
		Result.SurfaceVariation = Preset >= 3 && Settings.SurfaceVariation == "High";
		// Authored preserves material sampler eligibility. Off only suppresses
		// mask-mip demand; it does not force mipmaps on nearest/linear opt-outs.
		Result.MaskMipmaps = Settings.FoliageFiltering != "Off";
		return Result;
	}
}
