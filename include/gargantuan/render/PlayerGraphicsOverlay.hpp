// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/render/RenderPublication.hpp"
#include "gargantuan/runtime/PlayerSettings.hpp"
#include <cmath>
#include <limits>

namespace gargantuan {
	// A presentation projection only. The caller supplies a copied frame; no
	// authored Lighting, camera, mesh, material or spatial state is mutated.
	class PlayerGraphicsOverlay final {
	  public:
		bool Apply(RenderFrameState &Frame, const PlayerGraphicsSettings &Settings) {
			auto &Fog=Frame.Environment.Fog;
			if(Settings.Fog=="Off") { Fog.Enabled=false; Fog.SkyEnabled=false; }
			else if(Settings.Fog=="Light" && Fog.Enabled) { Fog.Start*=2; Fog.End*=2; }
			auto &Camera = Frame.Camera;
			if (Settings.RenderDistance > 0 && Settings.RenderDistance < Camera.FarPlane) {
				const auto Far = std::max(std::nextafter(Camera.NearPlane, std::numeric_limits<float>::infinity()), static_cast<float>(Settings.RenderDistance));
				const double Scale = static_cast<double>(Far) / (static_cast<double>(Camera.NearPlane) - Far);
				const auto Depth = static_cast<float>(Scale * Camera.NearPlane);
				if (Far < Camera.FarPlane && std::isfinite(Scale) && std::isfinite(Depth)) {
					Camera.FarPlane = Far;
					// Preserve the authored lens/off-axis terms; change only the
					// conventional right-handed zero-to-one depth mapping.
					Camera.ProjectionMatrix[2][2] = static_cast<float>(Scale);
					Camera.ProjectionMatrix[3][2] = Depth;
					Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
				}
			}
			if (Fog.Enabled && std::isfinite(Frame.VisualDistanceLimit) && Frame.VisualDistanceLimit > 0 && std::isfinite(Camera.FarPlane)) {
				const auto Distance = std::min(Frame.VisualDistanceLimit, double(Camera.FarPlane));
				const auto Scale = float(Distance / Frame.VisualDistanceLimit);
				Fog.Start *= Scale; Fog.End *= Scale;
				Fog.End = std::min(Fog.End, float(Distance * .95));
				Fog.Start = std::min(Fog.Start, Fog.End * (Settings.Fog == "Light" ? .9f : .7f));
			}
			const bool FogChanged=!LastFog || *LastFog!=Fog;
			LastFog=Fog;
			const auto Quality = GetEffectivePlayerShadowQuality(Settings);
			auto &Shadows = Frame.Environment.DirectionalShadows;
			if (Quality == "Low" || Quality == "Medium" || Quality == "High") {
				const auto Level = Quality == "Low" ? 0u : Quality == "Medium" ? 1u : 2u;
				Shadows.CascadeCount = 1u << Level;
				Shadows.Resolution = 512u << Level;
				Shadows.Distance = std::min(Shadows.Distance, static_cast<float>(128u << Level));
			}
			const auto Budget = Settings.RenderQuality == "Low" ? 32u : Settings.RenderQuality == "Medium" ? 128u : 512u;
			const auto &Source = Frame.Environment.LocalLights;
			const bool AllowLocalShadows = Quality != "Off" && Quality != "Low";
			if (Source != LastLights || Budget != LastBudget || AllowLocalShadows != LastLocalShadows) {
				LastLights = Source; LastBudget = Budget; LastLocalShadows = AllowLocalShadows;
				EffectiveLights = Source;
				if (Source && (Source->size() > Budget || (!AllowLocalShadows && std::ranges::any_of(*Source, [](const auto &Light) { return Light.ShadowEnabled; })))) {
					auto Copy = std::make_shared<std::vector<RenderLocalLightState>>(Source->begin(), Source->begin() + std::min<std::size_t>(Source->size(), Budget));
					if (!AllowLocalShadows) for (auto &Light : *Copy) Light.ShadowEnabled = false;
					EffectiveLights = std::move(Copy);
				}
			}
			Frame.Environment.LocalLights = EffectiveLights;
			const bool Changed = FogChanged || !LastShadows || *LastShadows != Shadows || PreviousEffectiveLights != EffectiveLights;
			LastShadows = Shadows; PreviousEffectiveLights = EffectiveLights;
			return Changed;
		}
	  private:
		std::shared_ptr<const std::vector<RenderLocalLightState>> LastLights, EffectiveLights, PreviousEffectiveLights;
		std::optional<RenderDirectionalShadowSettings> LastShadows;
		std::optional<RenderFogState> LastFog;
		unsigned LastBudget = 0;
		bool LastLocalShadows = true;
	};
}
