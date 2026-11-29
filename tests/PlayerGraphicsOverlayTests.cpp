// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/render/ApplicationDisplay.hpp"
#include <glm/ext/matrix_clip_space.hpp>
#include <iostream>
#include <stdexcept>

namespace { void Require(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); } }
int main() {
	using namespace gargantuan;
	try {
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
		auto Farther = World->Frame; Overlay.Apply(Farther, {.RenderDistance = 5000});
		Require(Farther.Camera == AuthoredCamera, "player distance extended authored disclosure");
		auto Medium = World->Frame; Overlay.Apply(Medium, {.RenderQuality = "Medium"});
		Require(Medium.Environment.LocalLights->size() == 128 && Medium.Environment.DirectionalShadows.CascadeCount == 2 && Medium.Environment.DirectionalShadows.Resolution == 1024, "medium preset did not select its closed budgets");
		std::cout << "[Player:QualityTest] immutable quality, restoration, light budgets and camera mapping passed\n"; return 0;
	} catch (const std::exception &Error) { std::cerr << "[Player:QualityTest] " << Error.what() << '\n'; return 1; }
}
