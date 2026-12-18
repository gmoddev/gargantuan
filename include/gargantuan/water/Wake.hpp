// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#pragma once

#include "gargantuan/runtime/ObjectId.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <memory>
#include <span>

namespace gargantuan::water {
	inline constexpr std::size_t MaximumWakeSegments = 16;
	inline constexpr std::size_t MaximumHullContacts = 4;
	inline constexpr float WakeLifetime = 3.0f;
	struct WakeSegment {
		glm::vec2 Start, End;
		float Width, Strength, StartAge, EndAge;
	};

	struct WakeFrame {
		std::array<WakeSegment, MaximumWakeSegments> Segments;
		std::size_t Count = 0;
		// Resolve IDs only within the same immutable render projection.
		std::array<ObjectId, MaximumHullContacts> Contacts;
		std::size_t ContactCount = 0;
	};

	struct Emitter {
		std::uint64_t Id;
		glm::vec2 Position;
		float Width, Speed;
	};

	struct WakeHistory;
	struct Surface;
	void AdvanceWakes(std::shared_ptr<WakeHistory> &History, const Surface &Body, double Time,
		std::uint64_t Step, std::span<const Emitter> Emitters, std::span<const ObjectId> Contacts);
	[[nodiscard]] std::shared_ptr<const WakeFrame> CaptureWakes(const std::shared_ptr<WakeHistory> &History,
		double Time, std::uint64_t Step, glm::vec3 Center, glm::vec2 Size, glm::vec3 Current);
}
