// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <span>

namespace gargantuan::water {
	inline constexpr std::size_t MaximumBodies = 8;
	inline constexpr std::size_t MaximumQueryPoints = 128;
	inline constexpr std::uint32_t MaximumCells = 262144;
	inline constexpr float GridError = 0.009f;
	inline constexpr std::size_t MaximumModes = 6;

	enum class Issue : std::uint8_t {
		None, InactiveWorld, ExternalProvider, TooManyBodies, InvalidDescription, Overlap, Steepness, GridLimit,
	};
	[[nodiscard]] const char *Describe(Issue Value);

	struct Wave {
		float Amplitude = 0.0f;
		float Length = 80.0f;
		float Direction = 0.0f;
		float Phase = 0.0f;
	};

	struct Description {
		std::uint64_t Id = 0;
		glm::vec3 Center{0};
		glm::vec2 Size{128};
		float Density = 1.0f;
		glm::vec3 Current{0};
		glm::vec3 Color{0.018f, 0.19f, 0.245f};
		float Transparency = 0.18f;
		float RippleStrength = 0.25f, WaveSpread = 0.0f;
		std::array<Wave, 2> Waves{};
	};

	// Phase is reduced at the center in double precision for this simulation
	// boundary. Both the CPU and the GPU add only a small local spatial phase.
	struct Mode {
		glm::vec2 WaveVector{0};
		float Amplitude = 0.0f;
		float Phase = 0.0f;
		float IntrinsicFrequency = 0.0f;
		float AngularFrequency = 0.0f;
		float WaveNumber = 0.0f;
	};

	struct Surface {
		std::uint64_t Id = 0, Revision = 0;
		glm::vec3 Center{0};
		glm::vec2 Size{0};
		float Density = 1.0f;
		glm::vec3 Current{0}, Color{0};
		float Transparency = 0.0f;
		float RippleStrength = 0.25f;
		std::array<Mode, MaximumModes> Modes{};
		std::uint32_t ModeCount = 0;
		bool FlipDiagonal = false;
		std::uint32_t CellsX = 1, CellsZ = 1;
		[[nodiscard]] glm::vec3 Extent() const {
			float Height = 0.004f;
			for (const auto &Mode : Modes) Height += Mode.Amplitude;
			return {Size.x * 0.5f, Height, Size.y * 0.5f};
		}
	};

	// Fixed storage. No graph references, renderer clocks or callbacks.
	struct Frame {
		std::uint64_t WorldEpoch = 0, Step = 0, Revision = 0;
		double SimulationTime = 0;
		Issue Failure = Issue::None;
		bool LegacyFlat = false;
		std::size_t Count = 0;
		std::array<Surface, MaximumBodies> Bodies{};
		[[nodiscard]] bool Visible() const {
			return Failure == Issue::None && !LegacyFlat && Count > 0 && Count <= MaximumBodies;
		}
	};

	struct Sample {
		bool InInfluence = false;
		std::size_t Index = 0;
		float Height = 0.0f, VerticalRate = 0.0f;
		glm::vec3 Normal{0, 1, 0}, Velocity{0};
	};

	// Initialize a complete, non-overlapping field or publish no partial field.
	[[nodiscard]] Frame Prepare(std::span<const Description> Bodies, float Gravity, double Time,
		std::uint64_t Step, std::uint64_t WorldEpoch, bool LegacyFlat = false);
	[[nodiscard]] bool ValidPoint(glm::vec3 Position);
	[[nodiscard]] Sample Evaluate(const Frame &State, glm::vec3 Position);
	[[nodiscard]] bool ValidForRendering(const Frame &State);
}
