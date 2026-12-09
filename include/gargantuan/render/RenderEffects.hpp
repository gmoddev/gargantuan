#pragma once

#include <cstdint>
#include <algorithm>
#include <glm/glm.hpp>

namespace gargantuan {
	// Authored scene intent. Defaults preserve the pre-Foundation 6 image.
	struct RenderPostProcessingSettings {
		bool BloomEnabled = false;
		float BloomIntensity = 0.1f;
		float BloomThreshold = 1.0f;
		float BloomSpread = 0.7f;
		float Saturation = 1.0f;
		float Contrast = 1.0f;
		glm::vec3 ColorBalance{1.0f};
		bool AutoExposureEnabled = false;
		float ExposureKey = 0.18f;
		float ExposureMinimum = 0.0625f;
		float ExposureMaximum = 16.0f;
		float ExposureAdaptation = 1.0f;
		bool operator==(const RenderPostProcessingSettings &) const = default;
	};

	struct RenderAtmosphereSettings {
		bool Enabled = false;
		float Density = 1.0f;
		float Rayleigh = 1.0f;
		float Mie = 1.0f;
		float Anisotropy = 0.8f;
		float HeightFogDensity = 0.0f;
		float HeightFogFalloff = 0.1f;
		float HeightFogBase = 0.0f;
		bool operator==(const RenderAtmosphereSettings &) const = default;
	};

	struct RenderOcclusionSettings {
		bool Enabled = false;
		float Radius = 2.0f;
		float Strength = 1.0f;
		float Bias = 0.03f;
		bool ContactShadowsEnabled = false;
		float ContactShadowDistance = 0.5f;
		float ContactShadowStrength = 1.0f;
		bool operator==(const RenderOcclusionSettings &) const = default;
	};

	// Local, disposable quality policy; never serialized into authoritative Lighting.
	struct RenderEffectsQuality {
		bool Bloom = true;
		bool Atmosphere = true;
		bool AmbientOcclusion = true;
		bool ContactShadows = true;
		bool AutoExposure = true;
		bool Reflections = true;
		bool HeightFog = true;
		bool SurfaceVariation = false;
		bool MaskMipmaps = true;
		std::uint32_t BloomLevels = 5;
		std::uint32_t OcclusionSamples = 8;
		std::uint32_t OcclusionResolutionDivisor = 2;
		std::uint32_t ContactShadowSamples = 8;
		std::uint32_t ContactShadowResolutionDivisor = 2;
		std::uint32_t AtmosphereSamples = 16;
		bool operator==(const RenderEffectsQuality &) const = default;
	};
	struct RenderOcclusionQuality {
		std::uint32_t Samples = 4;
		std::uint32_t ResolutionDivisor = 2;
	};
	[[nodiscard]] inline RenderOcclusionQuality GetRenderOcclusionQuality(const RenderOcclusionSettings &Settings,
		const RenderEffectsQuality &Quality, bool Sunlit) {
		const bool Ao = Settings.Enabled && Settings.Strength > 0 && Quality.AmbientOcclusion;
		const bool Contacts = Settings.ContactShadowsEnabled && Settings.ContactShadowStrength > 0 && Quality.ContactShadows && Sunlit;
		return {
			std::clamp(std::max(Ao ? Quality.OcclusionSamples : 0, Contacts ? Quality.ContactShadowSamples : 0), 4u, 16u),
			std::clamp(std::min(Ao ? Quality.OcclusionResolutionDivisor : 4, Contacts ? Quality.ContactShadowResolutionDivisor : 4), 1u, 4u)};
	}
}
