// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/render/ApplicationDisplay.hpp"
#include "gargantuan/render/PlayerEffectsQuality.hpp"
#include <glm/ext/matrix_clip_space.hpp>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace { void Require(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); } }
int main() {
	using namespace gargantuan;
	try {
		const auto DefaultEffects = GetPlayerEffectsQuality({});
		Require(!DefaultEffects.SurfaceVariation && DefaultEffects.MaskMipmaps,
			"surface variation defaults Off and foliage preserves authored sampler policy");
		PlayerGraphicsSettings SurfaceSettings;
		SurfaceSettings.SurfaceVariation = "High";
		for (const auto &Preset : {"Off", "Low", "Medium", "High", "Ultra", "Custom"}) {
			SurfaceSettings.RenderQuality = Preset;
			Require(GetPlayerEffectsQuality(SurfaceSettings).SurfaceVariation ==
				(std::string_view(Preset) == "High" || std::string_view(Preset) == "Ultra" || std::string_view(Preset) == "Custom"),
				"two-phase surface work obeys the overall quality ceiling");
		}
		SurfaceSettings.SurfaceVariation = "Off"; SurfaceSettings.FoliageFiltering = "Off";
		const auto SurfaceOff = GetPlayerEffectsQuality(SurfaceSettings);
		Require(!SurfaceOff.SurfaceVariation && !SurfaceOff.MaskMipmaps && SurfaceOff.Reflections,
			"independent surface opt-outs do not disable unrelated effects");
		const auto LowEffects = GetPlayerEffectsQuality({.RenderQuality = "Low"});
		const auto UltraEffects = GetPlayerEffectsQuality({.RenderQuality = "Ultra"});
		Require(DefaultEffects.Bloom && DefaultEffects.BloomLevels == 5 && DefaultEffects.OcclusionSamples == 8,
			"default quality must preserve authored effects with bounded high budgets");
		Require(LowEffects.BloomLevels < DefaultEffects.BloomLevels && !LowEffects.AmbientOcclusion && !LowEffects.ContactShadows &&
			LowEffects.AtmosphereSamples < DefaultEffects.AtmosphereSamples, "low preset must reduce computational work");
		Require(UltraEffects.OcclusionSamples > DefaultEffects.OcclusionSamples && UltraEffects.OcclusionResolutionDivisor == 1,
			"ultra must select actual sampling and resolution costs");
		const auto OffEffects = GetPlayerEffectsQuality({.RenderQuality = "Off"});
		Require(!OffEffects.Bloom && !OffEffects.AmbientOcclusion && !OffEffects.Atmosphere && !OffEffects.ContactShadows &&
			!OffEffects.Reflections && !OffEffects.AutoExposure, "off must bypass all optional effects");
		PlayerGraphicsSettings CustomEffects;
		CustomEffects.RenderQuality = "Custom"; CustomEffects.BloomQuality = "Off";
		CustomEffects.AmbientOcclusionQuality = "Ultra"; CustomEffects.ReflectionQuality = "Off";
		const auto Custom = GetPlayerEffectsQuality(CustomEffects);
		Require(!Custom.Bloom && Custom.AmbientOcclusion && Custom.OcclusionSamples == 16 && !Custom.Reflections,
			"custom independent overrides must compose");
		CustomEffects.AmbientOcclusionQuality = "Off"; CustomEffects.ContactShadowQuality = "Ultra";
		const auto Contacts = GetPlayerEffectsQuality(CustomEffects);
		Require(!Contacts.AmbientOcclusion && Contacts.ContactShadows && Contacts.ContactShadowSamples == 16 && Contacts.ContactShadowResolutionDivisor == 1,
			"contact-only quality must change actual shared sample/resolution work");
		PlayerGraphicsSettings ContactMedium;
		ContactMedium.ContactShadowQuality = "Medium";
		RenderOcclusionSettings ContactOnly;
		ContactOnly.ContactShadowsEnabled = true;
		const auto ContactBudget = GetRenderOcclusionQuality(ContactOnly, GetPlayerEffectsQuality(ContactMedium), true);
		Require(ContactBudget.Samples == 4 && ContactBudget.ResolutionDivisor == 2,
			"inactive authored AO must not raise contact-only sampling cost");
		ContactOnly.Enabled = true;
		Require(GetRenderOcclusionQuality(ContactOnly, GetPlayerEffectsQuality(ContactMedium), true).Samples == 8,
			"active AO and contacts must share the higher executing budget");
		Require(!GetPlayerEffectsQuality({.Fog = "Off"}).HeightFog, "local fog off must suppress height fog too");
		auto World = std::make_shared<RenderPublication>(); World->Id = 1; World->FullResync = true;
		World->Frame.ViewportWidth = 800; World->Frame.ViewportHeight = 600;
		auto &Camera = World->Frame.Camera;
		Camera.NearPlane = 0.25f; Camera.FarPlane = 1000;
		Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(70.0f), 4.0f / 3.0f, Camera.NearPlane, Camera.FarPlane);
		Camera.ProjectionMatrix[2][0] = 0.125f; // an authored off-axis lens term
		Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
		auto &Shadows = World->Frame.Environment.DirectionalShadows;
		Shadows.CascadeCount = 4; Shadows.Resolution = 2048; Shadows.Distance = 1000;
		auto Lights = std::make_shared<std::vector<RenderLocalLightState>>(200);
		for (unsigned Index = 0; Index < Lights->size(); ++Index) { (*Lights)[Index].Object = {Index + 1, 1}; (*Lights)[Index].ShadowEnabled = true; }
		World->Frame.Environment.LocalLights = Lights;
		const auto AuthoredCamera = Camera;
		RenderPublication App; App.Frame.ViewportWidth = 800; App.Frame.ViewportHeight = 600;
		ApplicationDisplay Display;
		PlayerGraphicsSettings Low{.RenderQuality = "Low", .ShadowQuality = "High", .RenderDistance = 100};
		const auto Reduced = Display.Compose(World, App, true, Low);
		Require(Reduced->Frame.Camera.FarPlane == 100 && Reduced->Frame.Environment.LocalLights->size() == 32, "low preset/distance did not affect displayed publication");
		Require(Reduced->Frame.Environment.DirectionalShadows.CascadeCount == 1 && Reduced->Frame.Environment.DirectionalShadows.Resolution == 512, "preset ceiling did not clamp explicit high shadows");
		Require(!Reduced->Frame.Environment.LocalLights->front().ShadowEnabled, "low quality retained optional spot shadows");
		Require(Reduced->Frame.Camera.ProjectionMatrix[2][0] == AuthoredCamera.ProjectionMatrix[2][0] && Reduced->Frame.Camera.ProjectionMatrix[0][0] == AuthoredCamera.ProjectionMatrix[0][0], "distance override changed the authored lens");
		const auto NearClip = Reduced->Frame.Camera.ProjectionMatrix * glm::vec4(0, 0, -Camera.NearPlane, 1);
		const auto FarClip = Reduced->Frame.Camera.ProjectionMatrix * glm::vec4(0, 0, -100, 1);
		Require(std::abs(NearClip.z / NearClip.w) < 1e-6f && std::abs(FarClip.z / FarClip.w - 1) < 1e-6f, "camera depth mapping disagrees with effective near/far");
		const auto Repeated = Display.Compose(nullptr, App, true, Low);
		Require(Repeated->Frame.Environment.LocalLights == Reduced->Frame.Environment.LocalLights, "unchanged quality allocated another light list");
		const auto Restored = Display.Compose(nullptr, App, true);
		Require(Restored->Frame.Camera == AuthoredCamera && Restored->Frame.Environment.LocalLights == Lights && Restored->Frame.Environment.DirectionalShadows == Shadows, "authored presentation did not restore after native override");
		Require(World->Frame.Camera == AuthoredCamera && World->Frame.Environment.LocalLights->size() == 200 && Lights->front().ShadowEnabled, "native quality mutated the authored publication");
		PlayerGraphicsOverlay Overlay;
		World->Frame.Environment.Fog={.Enabled=true,.Start=60,.End=100,.SkyEnabled=true};
		const auto AuthoredFog=World->Frame.Environment.Fog;
		auto LightFog=World->Frame; Overlay.Apply(LightFog,{.Fog="Light"});
		Require(LightFog.Environment.Fog.Start==120 && LightFog.Environment.Fog.End==200,"light fog did not scale the authored range");
		auto OffFog=World->Frame; Overlay.Apply(OffFog,{.Fog="Off"});
		Require(!OffFog.Environment.Fog.Enabled && !OffFog.Environment.Fog.SkyEnabled,"fog off left a presentation path active");
		auto DefaultFog=World->Frame; Overlay.Apply(DefaultFog,{});
		Require(DefaultFog.Environment.Fog==AuthoredFog && World->Frame.Environment.Fog==AuthoredFog,"fog preference mutated authored state or failed restoration");
		auto WideFog=World->Frame; WideFog.VisualDistanceLimit=1024; WideFog.Environment.Fog={.Enabled=true,.Start=600,.End=950,.SkyEnabled=true};
		const auto WideAuthored=WideFog;
		Overlay.Apply(WideFog,{.RenderDistance=256});
		Require(WideFog.Environment.Fog.Start==150 && WideFog.Environment.Fog.End==237.5f,"fog did not follow effective native visual distance");
		auto WideLight=WideAuthored; Overlay.Apply(WideLight,{.Fog="Light",.RenderDistance=256});
		Require(WideLight.Environment.Fog.Start>WideFog.Environment.Fog.Start && WideLight.Environment.Fog.End<=256*.95f,"light fog did not retain a bounded horizon band");
		auto WideOff=WideAuthored; Overlay.Apply(WideOff,{.Fog="Off",.RenderDistance=256});
		Require(!WideOff.Environment.Fog.Enabled && WideAuthored.Environment.Fog.Start==600,"native distance fog changed source state or ignored Off");
		auto Farther = World->Frame; Overlay.Apply(Farther, {.RenderDistance = 5000});
		Require(Farther.Camera == AuthoredCamera, "player distance extended authored disclosure");
		auto Medium = World->Frame; Overlay.Apply(Medium, {.RenderQuality = "Medium"});
		Require(Medium.Environment.LocalLights->size() == 128 && Medium.Environment.DirectionalShadows.CascadeCount == 2 && Medium.Environment.DirectionalShadows.Resolution == 1024, "medium preset did not select its closed budgets");
		std::cout << "[Player:QualityTest] immutable quality, restoration, light budgets and camera mapping passed\n"; return 0;
	} catch (const std::exception &Error) { std::cerr << "[Player:QualityTest] " << Error.what() << '\n'; return 1; }
}
