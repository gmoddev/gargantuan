// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "gargantuan/runtime/ObjectId.hpp"

namespace gargantuan {
	struct Engine;
	class WorldRoot;
	class Workspace;
	class ScriptEngine;
	class ProcessService;
	inline std::chrono::steady_clock::time_point NextPresentationDeadline(std::chrono::steady_clock::time_point Deadline,
		std::chrono::steady_clock::time_point Now, std::uint32_t FrameRateLimit) {
		if (!FrameRateLimit) return Now;
		const auto Period = std::chrono::nanoseconds(1'000'000'000 / FrameRateLimit);
		// Keep an absolute cadence without adding callback/layout CPU time to
		// each interval, and skip missed opportunities without catch-up bursts.
		return Deadline > Now ? Deadline : Deadline + Period * ((Now - Deadline) / Period + 1);
	}
	struct PlayerDisplaySettings {
		std::string WindowMode = "Windowed";
		std::uint32_t Width = 1280, Height = 720, DisplayId = 0;
		std::string PresentationMode = "VSync";
		bool Pending = false;
	};
	struct PlayerDisplayInfo {
		std::uint32_t Id = 0;
		std::string Name;
		std::uint32_t Width = 0, Height = 0;
		float RefreshRate = 0;
	};
	struct PlayerSettingsCapabilities {
		bool Available = false;
		bool Windowed = false, Borderless = false, Exclusive = false;
		bool VSync = false, Immediate = false, Mailbox = false;
		bool ShadowQuality = false, RenderDistance = false, RenderQuality = false, Antialiasing = false, Fog = false;
		bool RenderingEffects = false;
		std::vector<PlayerDisplayInfo> Displays;
	};
	// Native host interface. No platform handle, monitor serial, filesystem path,
	// renderer cache or device object crosses into the creator API.
	class PlayerDisplayProvider {
	  public:
		virtual ~PlayerDisplayProvider() = default;
		[[nodiscard]] virtual PlayerSettingsCapabilities GetPlayerSettingsCapabilities() const = 0;
		[[nodiscard]] virtual PlayerDisplaySettings GetPlayerDisplaySettings() const = 0;
		[[nodiscard]] virtual std::string GetEffectivePlayerAntialiasing() const { return "Off"; }
		// An empty string means accepted. The caller must still query effective
		// settings because window-system transitions can be asynchronous.
		virtual std::string ApplyPlayerDisplaySettings(const PlayerDisplaySettings &Settings) = 0;
	};
	struct PlayerGraphicsSettings {
		std::string RenderQuality = "High", ShadowQuality = "Authored";
		std::string Antialiasing = "Off";
		std::string Fog = "Authored";
		std::string BloomQuality = "Authored", AmbientOcclusionQuality = "Authored", AtmosphereQuality = "Authored";
		std::string ContactShadowQuality = "Authored", ReflectionQuality = "Authored", AutoExposure = "Authored";
		std::string SurfaceVariation = "Off", FoliageFiltering = "Authored";
		double RenderDistance = 0; // zero preserves the authored camera far plane
		bool operator==(const PlayerGraphicsSettings &) const = default;
	};
	[[nodiscard]] inline bool IsValidRenderQuality(const std::string &Value) {
		return Value == "Off" || Value == "Low" || Value == "Medium" || Value == "High" || Value == "Ultra" || Value == "Custom";
	}
	[[nodiscard]] inline bool IsValidEffectQuality(const std::string &Value) {
		return Value == "Authored" || (Value != "Custom" && IsValidRenderQuality(Value));
	}
	[[nodiscard]] inline bool IsValidPlayerEffects(const PlayerGraphicsSettings &Value) {
		return IsValidEffectQuality(Value.BloomQuality) && IsValidEffectQuality(Value.AmbientOcclusionQuality) &&
			IsValidEffectQuality(Value.AtmosphereQuality) && IsValidEffectQuality(Value.ContactShadowQuality) &&
			(Value.ReflectionQuality == "Authored" || Value.ReflectionQuality == "Off") &&
			(Value.AutoExposure == "Authored" || Value.AutoExposure == "Off") &&
			(Value.SurfaceVariation == "Off" || Value.SurfaceVariation == "High") &&
			(Value.FoliageFiltering == "Authored" || Value.FoliageFiltering == "Off");
	}
	[[nodiscard]] inline bool IsValidPlayerAntialiasing(const std::string &Value) {
		return Value == "Off" || Value == "FXAA" || Value == "TAA";
	}
	[[nodiscard]] inline bool IsValidPlayerShadowQuality(const std::string &Value) {
		return Value == "Authored" || Value == "Off" || Value == "Low" || Value == "Medium" || Value == "High";
	}
	[[nodiscard]] inline std::string GetEffectivePlayerShadowQuality(const PlayerGraphicsSettings &Settings) {
		if (Settings.RenderQuality == "Off" || Settings.ShadowQuality == "Off") return "Off";
		if (Settings.RenderQuality == "Low") return "Low";
		if (Settings.RenderQuality == "Medium" && (Settings.ShadowQuality == "Authored" || Settings.ShadowQuality == "High")) return "Medium";
		return Settings.ShadowQuality;
	}
	enum class PlayerVisualDistanceMode : std::uint8_t { Unavailable, CameraOnly, NativeVisualDemand };
	[[nodiscard]] inline const char *GetPlayerVisualDistanceModeName(PlayerVisualDistanceMode Mode) {
		switch (Mode) {
		case PlayerVisualDistanceMode::CameraOnly: return "CameraOnly";
		case PlayerVisualDistanceMode::NativeVisualDemand: return "NativeVisualDemand";
		default: return "Unavailable";
		}
	}
	// Last completed view observation, copied by the trusted host. The effective
	// ceiling is a demand bound, not a promise of ready geometry at every distance.
	struct PlayerVisualDistanceState {
		bool VisualDistanceAvailable{},VisualTerrainDiagnosticsAvailable{};
		bool VisualCapacityLimited{},VisualPreparationUnsupported{};
		PlayerVisualDistanceMode VisualDistanceMode{PlayerVisualDistanceMode::Unavailable};
		double EffectiveRenderDistance{},RenderDistanceMaximum{};
		std::uint64_t VisualTargets{},VisualReadyTargets{},VisualLeaves{},VisualJobs{},VisualBytes{},VisualFailures{};
	};
	// A completed view's cheap ceiling and weak native scope witnesses, never a
	// cached readiness result. Only an explicit observation assembles full facts.
	class PlayerVisualDistanceObservation final {
	  public:
		[[nodiscard]] PlayerVisualDistanceState GetDistanceState() const { return Distance; }
		[[nodiscard]] PlayerVisualDistanceState Observe() const;
	  private:
		friend struct Engine;
		PlayerVisualDistanceState Distance;
		std::weak_ptr<WorldRoot> World, DefaultWorld;
		std::weak_ptr<Workspace> View;
		std::weak_ptr<ScriptEngine> Runtime;
		std::weak_ptr<ProcessService> Process;
		ObjectId WorldId;
		std::uint64_t Activation{}, PolicyRevision{};
	};
	[[nodiscard]] inline bool IsValidPlayerVisualDistance(double Value) {
		return std::isfinite(Value) && (Value==0 || (Value>=16 && Value<=100000));
	}
	struct PlayerSettings : PlayerDisplaySettings, PlayerGraphicsSettings, PlayerVisualDistanceState {
		std::string EffectiveAntialiasing = "Off";
		std::uint32_t FrameRateLimit = 0; // zero = no explicit presentation cap
		double MasterVolume = 1, MenuMusicVolume = 1, GameplayMusicVolume = 1, EffectsVolume = 1;
	};
	struct PlayerFrameTiming {
		std::uint64_t FrameIntervalNanoseconds = 0;
		std::uint64_t CpuWorkNanoseconds = 0;
		std::uint64_t SimulationNanoseconds = 0;
		std::uint64_t PresentationWaitNanoseconds = 0;
		std::uint64_t PacingWaitNanoseconds = 0;
		std::uint32_t SimulationSteps = 0;
	};
	// Host lifetime state is shared with application presentation; it never
	// belongs to an authoritative saved world or a replicated Instance.
	class PlayerSettingsRuntime final {
	  public:
		explicit PlayerSettingsRuntime(PlayerDisplayProvider *Provider = nullptr) : Provider(Provider) {}
		[[nodiscard]] PlayerSettingsCapabilities GetCapabilities() const {
			auto Result=Provider ? Provider->GetPlayerSettingsCapabilities() : PlayerSettingsCapabilities{};
			Result.Fog=Result.Available;
			return Result;
		}
		[[nodiscard]] PlayerSettings GetSettings() const {
			auto Result = Settings;
			if (Provider) static_cast<PlayerDisplaySettings &>(Result) = Provider->GetPlayerDisplaySettings();
			Result.EffectiveAntialiasing = Provider ? Provider->GetEffectivePlayerAntialiasing() : "Off";
			static_cast<PlayerVisualDistanceState &>(Result)=VisualDistance;
			return Result;
		}
		// Used only by explicit native/public settings responses. Ordinary host
		// audio, pacing and preference reads must remain independent of GetInfo.
		[[nodiscard]] PlayerSettings GetObservedSettings() const {
			auto Result=GetSettings();
			if (VisualObservation) static_cast<PlayerVisualDistanceState &>(Result)=VisualObservation->Observe();
			return Result;
		}
		void SetVisualDistanceObservation(PlayerVisualDistanceObservation Value) {
			VisualDistance=Value.GetDistanceState(); VisualObservation=std::move(Value);
		}
		void SetVisualDistanceState(PlayerVisualDistanceState Value) { VisualObservation.reset(); VisualDistance=Value; }
		[[nodiscard]] std::string Apply(const PlayerSettings &Value) {
			if (Value.FrameRateLimit != 0 && (Value.FrameRateLimit < 15 || Value.FrameRateLimit > 1000)) return "InvalidFrameRateLimit";
			for (const auto Gain : {Value.MasterVolume, Value.MenuMusicVolume, Value.GameplayMusicVolume, Value.EffectsVolume})
				if (!std::isfinite(Gain) || Gain < 0 || Gain > 1) return "InvalidVolume";
			if (Value.Width < 320 || Value.Width > 16384 || Value.Height < 200 || Value.Height > 16384) return "InvalidResolution";
			if (Value.WindowMode != "Windowed" && Value.WindowMode != "Borderless" && Value.WindowMode != "Exclusive") return "InvalidWindowMode";
			if (Value.PresentationMode != "VSync" && Value.PresentationMode != "Immediate" && Value.PresentationMode != "Mailbox") return "InvalidPresentationMode";
			if (!IsValidRenderQuality(Value.RenderQuality)) return "InvalidRenderQuality";
			if (!IsValidPlayerEffects(Value)) return "InvalidEffectQuality";
			if (!IsValidPlayerAntialiasing(Value.Antialiasing)) return "InvalidAntialiasing";
			if (Value.Fog != "Authored" && Value.Fog != "Light" && Value.Fog != "Off") return "InvalidFog";
			if (!IsValidPlayerShadowQuality(Value.ShadowQuality)) return "InvalidShadowQuality";
			if (!IsValidPlayerVisualDistance(Value.RenderDistance)) return "InvalidRenderDistance";
			if (!Provider) return "Unavailable";
			const auto Capabilities = Provider->GetPlayerSettingsCapabilities();
			if (!Capabilities.RenderingEffects && (Value.BloomQuality != Settings.BloomQuality ||
				Value.AmbientOcclusionQuality != Settings.AmbientOcclusionQuality || Value.AtmosphereQuality != Settings.AtmosphereQuality ||
				Value.ContactShadowQuality != Settings.ContactShadowQuality || Value.ReflectionQuality != Settings.ReflectionQuality ||
				Value.AutoExposure != Settings.AutoExposure || Value.SurfaceVariation != Settings.SurfaceVariation ||
				Value.FoliageFiltering != Settings.FoliageFiltering)) return "UnsupportedSetting";
			if ((!Capabilities.Antialiasing && Value.Antialiasing != "Off") ||
				(!Capabilities.RenderQuality && Value.RenderQuality != Settings.RenderQuality) ||
				(!Capabilities.ShadowQuality && Value.ShadowQuality != Settings.ShadowQuality) ||
				(!Capabilities.RenderDistance && Value.RenderDistance != Settings.RenderDistance)) return "UnsupportedSetting";
			const auto Current = Provider->GetPlayerDisplaySettings();
			if (Current.WindowMode != Value.WindowMode || Current.Width != Value.Width || Current.Height != Value.Height ||
				Current.DisplayId != Value.DisplayId || Current.PresentationMode != Value.PresentationMode) {
				if (auto Failure = Provider->ApplyPlayerDisplaySettings(Value); !Failure.empty()) return Failure;
			}
			Settings = Value;
			return {};
		}
		PlayerFrameTiming Timing;
	  private:
		PlayerDisplayProvider *Provider;
		PlayerSettings Settings;
		PlayerVisualDistanceState VisualDistance;
		std::optional<PlayerVisualDistanceObservation> VisualObservation;
	};

	// Simulation cadence is independent from presentation requests. The host
	// consumes at most four due steps per opportunity and retains remaining
	// elapsed time; a slow frame cannot turn into an unbounded catch-up loop.
	class PlayerSimulationCadence final {
	  public:
		using Clock = std::chrono::steady_clock;
		static constexpr auto Interval = std::chrono::nanoseconds(1'000'000'000 / 60);
		explicit PlayerSimulationCadence(Clock::time_point Started) : Next(Started), Current(Started) {}
		[[nodiscard]] bool Consume(Clock::time_point Now) {
			if (Now < Next) return false;
			Current = Next;
			Next += Interval;
			return true;
		}
		[[nodiscard]] Clock::time_point Now() const { return Current; }
		[[nodiscard]] Clock::time_point Deadline() const { return Next; }
	  private:
		Clock::time_point Next, Current;
	};
}
