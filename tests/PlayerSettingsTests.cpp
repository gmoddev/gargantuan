// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/runtime/PlayerSettings.hpp"
#include "gargantuan/runtime/SimulationTimeline.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
	void Require(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); }
	struct Display final : gargantuan::PlayerDisplayProvider {
		gargantuan::PlayerDisplaySettings Effective;
		unsigned Applies = 0;
		bool Antialiasing = false;
		bool RenderDistance = false;
		bool RenderingEffects = false;
		bool RenderQuality = false;
		std::string EffectiveAntialiasing = "Off";
		gargantuan::PlayerSettingsCapabilities GetPlayerSettingsCapabilities() const override { return {.Available = true, .VSync = true, .RenderDistance = RenderDistance, .RenderQuality = RenderQuality, .Antialiasing = Antialiasing, .RenderingEffects = RenderingEffects}; }
		std::string GetEffectivePlayerAntialiasing() const override { return EffectiveAntialiasing; }
		gargantuan::PlayerDisplaySettings GetPlayerDisplaySettings() const override { return Effective; }
		std::string ApplyPlayerDisplaySettings(const gargantuan::PlayerDisplaySettings &Value) override {
			++Applies;
			if (Value.PresentationMode == "Immediate") return "UnsupportedPresentationMode";
			Effective = Value;
			return {};
		}
	};
	unsigned Simulate(unsigned Opportunities) {
		using namespace gargantuan;
		const PlayerSimulationCadence::Clock::time_point Start{};
		PlayerSimulationCadence Cadence(Start);
		unsigned Ticks = 0;
		for (unsigned Index = 0; Index <= Opportunities; ++Index) {
			const auto Now = Start + std::chrono::nanoseconds(2'000'000'000ull * Index / Opportunities);
			for (unsigned Catchup = 0; Catchup < 4 && Cadence.Consume(Now); ++Catchup) ++Ticks;
		}
		return Ticks;
	}
}

int main() {
	using namespace gargantuan;
	try {
		Display Backend;
		PlayerSettingsRuntime Runtime(&Backend);
		auto Settings = Runtime.GetSettings();
		Settings.FrameRateLimit = 144;
		Settings.MasterVolume = 0.5;
		Require(Runtime.Apply(Settings).empty() && Backend.Applies == 0, "audio/cap edits must not recreate the swapchain");
		Settings.BloomQuality = "Off";
		Require(Runtime.Apply(Settings) == "UnsupportedSetting" && Backend.Applies == 0, "effect capability denial precedes display mutation");
		auto Surface = Runtime.GetSettings();
		Require(Surface.SurfaceVariation == "Off" && Surface.FoliageFiltering == "Authored",
			"new surface controls preserve the existing default appearance");
		Surface.SurfaceVariation = "High";
		Require(Runtime.Apply(Surface) == "UnsupportedSetting", "surface variation requires the existing rendering-effects capability");
		Surface.SurfaceVariation = "Off"; Surface.FoliageFiltering = "Off";
		Require(Runtime.Apply(Surface) == "UnsupportedSetting", "foliage override requires the existing rendering-effects capability");
		Backend.RenderingEffects = true;
		Require(Runtime.Apply(Settings).empty() && Runtime.GetSettings().BloomQuality == "Off", "independent local effect override retained");
		Settings.SurfaceVariation = "High"; Settings.FoliageFiltering = "Off";
		Require(Runtime.Apply(Settings).empty() && Runtime.GetSettings().SurfaceVariation == "High" &&
			Runtime.GetSettings().FoliageFiltering == "Off", "surface settings round-trip independently without a display transition");
		auto InvalidSurface = Settings; InvalidSurface.SurfaceVariation = "Medium";
		Require(Runtime.Apply(InvalidSurface) == "InvalidEffectQuality" &&
			static_cast<const PlayerGraphicsSettings &>(Runtime.GetSettings()) == static_cast<const PlayerGraphicsSettings &>(Settings),
			"unknown surface quality rejects atomically");
		InvalidSurface = Settings; InvalidSurface.FoliageFiltering = "High";
		Require(Runtime.Apply(InvalidSurface) == "InvalidEffectQuality" &&
			static_cast<const PlayerGraphicsSettings &>(Runtime.GetSettings()) == static_cast<const PlayerGraphicsSettings &>(Settings),
			"unknown foliage policy rejects atomically");
		Backend.RenderQuality = true;
		Settings.RenderQuality = "Low";
		Require(!Backend.GetPlayerSettingsCapabilities().ShadowQuality && Runtime.Apply(Settings).empty() &&
			Runtime.GetSettings().RenderQuality == "Low", "effect presets must remain usable without shadow-array support");
		Settings.AmbientOcclusionQuality = "Arbitrary";
		Require(Runtime.Apply(Settings) == "InvalidEffectQuality" && Runtime.GetSettings().AmbientOcclusionQuality == "Authored", "invalid effect quality rejects atomically");
		Settings = Runtime.GetSettings();
		Settings.PresentationMode = "Immediate";
		Require(Runtime.Apply(Settings) == "UnsupportedPresentationMode", "unsupported presentation must be explicit");
		Require(Runtime.GetSettings().PresentationMode == "VSync" && Runtime.GetSettings().FrameRateLimit == 144, "failed application preserves accepted configuration");
		const auto Applies = Backend.Applies;
		Settings.Width = 0;
		Require(Runtime.Apply(Settings) == "InvalidResolution" && Backend.Applies == Applies, "bad resolution must not mutate native state");
		Settings = Runtime.GetSettings();
		Settings.EffectsVolume = std::numeric_limits<double>::quiet_NaN();
		Require(Runtime.Apply(Settings) == "InvalidVolume" && Backend.Applies == Applies, "nonfinite audio must not mutate native state");
		Settings = Runtime.GetSettings(); Settings.FrameRateLimit = 1001;
		Require(Runtime.Apply(Settings) == "InvalidFrameRateLimit", "cap bound must reject");
		Settings.FrameRateLimit = 0;
		Require(Runtime.Apply(Settings).empty() && Runtime.GetSettings().FrameRateLimit == 0, "uncapped is independent of VSync");
		Settings.ShadowQuality = "Off";
		Require(Runtime.Apply(Settings) == "UnsupportedSetting", "native provider without quality support must reject a quality change");
		Settings.ShadowQuality = "Ultra";
		Require(Runtime.Apply(Settings) == "InvalidShadowQuality", "arbitrary shadow quality rejected");
		Settings = Runtime.GetSettings(); Settings.RenderDistance = 15;
		Require(Runtime.Apply(Settings) == "InvalidRenderDistance", "distance bound must reject before native changes");
		Settings = Runtime.GetSettings();
		PlayerSettingsRuntime Headless;
		Settings.Fog="Unknown";
		Require(Runtime.Apply(Settings)=="InvalidFog","unknown fog preference must reject");
		Settings.Fog="Off";
		Require(Runtime.Apply(Settings).empty() && Runtime.GetSettings().Fog=="Off","fog preference must survive native settings reads");
		Settings.Fog="Authored";
		Settings.Antialiasing = "Temporal";
		Require(Runtime.Apply(Settings) == "InvalidAntialiasing", "unknown AA must reject rather than silently select a mode");
		Require(IsValidPlayerAntialiasing("Off") && IsValidPlayerAntialiasing("FXAA") && !IsValidPlayerAntialiasing("Temporal") &&
			IsValidPlayerShadowQuality("Authored") && IsValidPlayerShadowQuality("Off") && IsValidPlayerShadowQuality("Low") &&
			IsValidPlayerShadowQuality("Medium") && IsValidPlayerShadowQuality("High") && !IsValidPlayerShadowQuality("Ultra"),
			"shared capture/player predicates preserve the existing exact closed value sets");
		Settings.Antialiasing = "FXAA"; Settings.Width += 1;
		Require(Runtime.Apply(Settings) == "UnsupportedSetting" && Backend.Applies == Applies,
			"unsupported AA must reject before changing display state");
		Settings = Runtime.GetSettings(); Settings.Antialiasing = "FXAA"; Backend.Antialiasing = true;
		Require(Runtime.Apply(Settings).empty() && Runtime.GetSettings().Antialiasing == "FXAA" &&
			Runtime.GetSettings().EffectiveAntialiasing == "Off", "accepted AA must not pretend renderer application already occurred");
		Backend.EffectiveAntialiasing = "FXAA";
		Require(Runtime.GetSettings().EffectiveAntialiasing == "FXAA", "effective AA comes from the existing renderer provider");
		Backend.Antialiasing = false; Backend.EffectiveAntialiasing = "Off";
		Require(Runtime.GetSettings().Antialiasing == "FXAA" && Runtime.GetSettings().EffectiveAntialiasing == "Off",
			"capability loss must expose effective Off without hiding the accepted request");
		Settings.Antialiasing = "Off";
		Require(Runtime.Apply(Settings).empty(), "disabled AA remains functional without an AA capability");
		Backend.RenderDistance=true; Settings=Runtime.GetSettings(); Settings.RenderDistance=640;
		Require(Runtime.Apply(Settings).empty(),"render distance request was rejected");
		gargantuan::PlayerVisualDistanceState Observed;
		Observed.VisualDistanceAvailable=true; Observed.VisualDistanceMode=gargantuan::PlayerVisualDistanceMode::NativeVisualDemand;
		Observed.EffectiveRenderDistance=512; Observed.RenderDistanceMaximum=512;
		Observed.VisualTerrainDiagnosticsAvailable=true; Observed.VisualTargets=12; Observed.VisualReadyTargets=7; Observed.VisualBytes=1200;
		Runtime.SetVisualDistanceState(Observed);
		Require(Runtime.GetSettings().RenderDistance==640 && Runtime.GetSettings().EffectiveRenderDistance==512 &&
			Runtime.GetSettings().VisualTargets==12 && Runtime.GetSettings().VisualReadyTargets==7,"requested setting and measured visual state were conflated");
		Settings=Runtime.GetSettings(); Settings.EffectiveRenderDistance=9999; Settings.VisualReadyTargets=999;
		Require(Runtime.Apply(Settings).empty() && Runtime.GetSettings().EffectiveRenderDistance==512 && Runtime.GetSettings().VisualReadyTargets==7,
			"applying settings forged native visual observations");
		Runtime.SetVisualDistanceState({});
		Require(Runtime.GetSettings().RenderDistance==640 && !Runtime.GetSettings().VisualDistanceAvailable &&
			Runtime.GetSettings().VisualDistanceMode==gargantuan::PlayerVisualDistanceMode::Unavailable && !Runtime.GetSettings().VisualTargets,
			"session retirement retained stale view observations or discarded requested preference");
		Require(!Headless.GetCapabilities().Available && Headless.Apply(Settings) == "Unavailable", "absent host is explicit");
		Require(Simulate(60) == 121 && Simulate(288) == 121 && Simulate(30) == 121,
			"equal elapsed time must produce equal simulation ticks at 15, 30 and 144 FPS");
		const PlayerSimulationCadence::Clock::time_point Start{};
		PlayerSimulationCadence Held(Start);
		Require(Held.Consume(Start) && !Held.Consume(Start), "held timeline cannot advance simulation");
		Require(Held.Consume(Start + PlayerSimulationCadence::Interval), "one elapsed step resumes simulation");
		SimulationTimeline Startup;
		Startup.SetHeld(SimulationTimeline::Hold::Gameplay, true, Start);
		PlayerSimulationCadence Delayed(Startup.Now(Start));
		const auto Ready = Start + std::chrono::seconds(5);
		Startup.SetHeld(SimulationTimeline::Hold::Gameplay, false, Ready);
		Require(Delayed.Consume(Startup.Now(Ready)) && !Delayed.Consume(Startup.Now(Ready)),
			"five seconds of startup must not become gameplay catch-up ticks");
		const auto FirstDeadline = NextPresentationDeadline(Start, Start + std::chrono::milliseconds(1), 60);
		Require(FirstDeadline == Start + PlayerSimulationCadence::Interval,
			"menu preparation time must not reduce the configured presentation rate");
		Require(NextPresentationDeadline(FirstDeadline, FirstDeadline + std::chrono::milliseconds(1), 60) ==
			FirstDeadline + PlayerSimulationCadence::Interval, "frame cap must retain its absolute cadence");
		Require(NextPresentationDeadline(Start, Start + std::chrono::seconds(1), 60) > Start + std::chrono::seconds(1),
			"missed presentations must skip forward without a catch-up burst");
		std::cout << "[Player:SettingsTest] settings validation, failure atomicity and independent cadence passed\n";
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Player:SettingsTest] " << Error.what() << '\n';
		return 1;
	}
}
