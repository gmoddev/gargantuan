#pragma once

#include "gargantuan/render/RenderEnvironment.hpp"
#include "gargantuan/services/Lighting.hpp"

namespace gargantuan {
	inline void ExtractRenderEffects(const Lighting &LightingValue, RenderEnvironmentState &Result) {
		Result.PostProcessing.BloomEnabled = LightingValue.GetBloomEnabled();
		Result.PostProcessing.BloomIntensity = LightingValue.GetBloomIntensity();
		Result.PostProcessing.BloomThreshold = LightingValue.GetBloomThreshold();
		Result.PostProcessing.BloomSpread = LightingValue.GetBloomSpread();
		Result.PostProcessing.Saturation = LightingValue.GetColorSaturation();
		Result.PostProcessing.Contrast = LightingValue.GetColorContrast();
		Result.PostProcessing.ColorBalance = static_cast<glm::vec3>(LightingValue.GetColorBalance());
		Result.PostProcessing.AutoExposureEnabled = LightingValue.GetAutoExposureEnabled();
		Result.PostProcessing.ExposureKey = LightingValue.GetAutoExposureKey();
		Result.PostProcessing.ExposureMinimum = LightingValue.GetAutoExposureMinimum();
		Result.PostProcessing.ExposureMaximum = LightingValue.GetAutoExposureMaximum();
		Result.PostProcessing.ExposureAdaptation = LightingValue.GetAutoExposureAdaptation();
		Result.Atmosphere.Enabled = LightingValue.GetAtmosphereEnabled();
		Result.Atmosphere.Density = LightingValue.GetAtmosphereDensity();
		Result.Atmosphere.Rayleigh = LightingValue.GetAtmosphereRayleigh();
		Result.Atmosphere.Mie = LightingValue.GetAtmosphereMie();
		Result.Atmosphere.Anisotropy = LightingValue.GetAtmosphereAnisotropy();
		Result.Atmosphere.HeightFogDensity = LightingValue.GetHeightFogDensity();
		Result.Atmosphere.HeightFogFalloff = LightingValue.GetHeightFogFalloff();
		Result.Atmosphere.HeightFogBase = LightingValue.GetHeightFogBase();
		Result.Occlusion.Enabled = LightingValue.GetAmbientOcclusionEnabled();
		Result.Occlusion.Radius = LightingValue.GetAmbientOcclusionRadius();
		Result.Occlusion.Strength = LightingValue.GetAmbientOcclusionStrength();
		Result.Occlusion.Bias = LightingValue.GetAmbientOcclusionBias();
		Result.Occlusion.ContactShadowsEnabled = LightingValue.GetContactShadowsEnabled();
		Result.Occlusion.ContactShadowDistance = LightingValue.GetContactShadowDistance();
		Result.Occlusion.ContactShadowStrength = LightingValue.GetContactShadowStrength();
	}
}
