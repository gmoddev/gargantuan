// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace gargantuan {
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
		bool ShadowQuality = false, RenderDistance = false, RenderQuality = false;
		std::vector<PlayerDisplayInfo> Displays;
	};
	// Native host interface. No platform handle, monitor serial, filesystem path,
	// renderer cache or device object crosses into the creator API.
	class PlayerDisplayProvider {
	  public:
		virtual ~PlayerDisplayProvider() = default;
		[[nodiscard]] virtual PlayerSettingsCapabilities GetPlayerSettingsCapabilities() const = 0;
		[[nodiscard]] virtual PlayerDisplaySettings GetPlayerDisplaySettings() const = 0;
		// An empty string means accepted. The caller must still query effective
		// settings because window-system transitions can be asynchronous.
		virtual std::string ApplyPlayerDisplaySettings(const PlayerDisplaySettings &Settings) = 0;
	};
	struct PlayerGraphicsSettings {
		std::string RenderQuality = "High", ShadowQuality = "Authored";
		double RenderDistance = 0; // zero preserves the authored camera far plane
		bool operator==(const PlayerGraphicsSettings &) const = default;
	};
	[[nodiscard]] inline std::string GetEffectivePlayerShadowQuality(const PlayerGraphicsSettings &Settings) {
		if (Settings.ShadowQuality == "Off") return "Off";
		if (Settings.RenderQuality == "Low") return "Low";
		if (Settings.RenderQuality == "Medium" && (Settings.ShadowQuality == "Authored" || Settings.ShadowQuality == "High")) return "Medium";
		return Settings.ShadowQuality;
	}
	struct PlayerSettings : PlayerDisplaySettings, PlayerGraphicsSettings {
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
			return Provider ? Provider->GetPlayerSettingsCapabilities() : PlayerSettingsCapabilities{};
		}
		[[nodiscard]] PlayerSettings GetSettings() const {
			auto Result = Settings;
			if (Provider) static_cast<PlayerDisplaySettings &>(Result) = Provider->GetPlayerDisplaySettings();
			return Result;
		}
		[[nodiscard]] std::string Apply(const PlayerSettings &Value) {
			if (Value.FrameRateLimit != 0 && (Value.FrameRateLimit < 15 || Value.FrameRateLimit > 1000)) return "InvalidFrameRateLimit";
			for (const auto Gain : {Value.MasterVolume, Value.MenuMusicVolume, Value.GameplayMusicVolume, Value.EffectsVolume})
				if (!std::isfinite(Gain) || Gain < 0 || Gain > 1) return "InvalidVolume";
			if (Value.Width < 320 || Value.Width > 16384 || Value.Height < 200 || Value.Height > 16384) return "InvalidResolution";
			if (Value.WindowMode != "Windowed" && Value.WindowMode != "Borderless" && Value.WindowMode != "Exclusive") return "InvalidWindowMode";
			if (Value.PresentationMode != "VSync" && Value.PresentationMode != "Immediate" && Value.PresentationMode != "Mailbox") return "InvalidPresentationMode";
			if (Value.RenderQuality != "Low" && Value.RenderQuality != "Medium" && Value.RenderQuality != "High") return "InvalidRenderQuality";
			if (Value.ShadowQuality != "Authored" && Value.ShadowQuality != "Off" && Value.ShadowQuality != "Low" && Value.ShadowQuality != "Medium" && Value.ShadowQuality != "High") return "InvalidShadowQuality";
			if (!std::isfinite(Value.RenderDistance) || (Value.RenderDistance != 0 && (Value.RenderDistance < 16 || Value.RenderDistance > 100000))) return "InvalidRenderDistance";
			if (!Provider) return "Unavailable";
			const auto Capabilities = Provider->GetPlayerSettingsCapabilities();
			if ((!Capabilities.RenderQuality && Value.RenderQuality != Settings.RenderQuality) ||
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
