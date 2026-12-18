// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#include "gargantuan/water/Wake.hpp"
#include "gargantuan/water/Surface.hpp"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>

namespace gargantuan::water {
	namespace {
		struct Stroke {
			std::uint64_t Id = 0, LastStep = 0;
			glm::vec2 Start{}, End{};
			double StartTime = 0, EndTime = 0;
			float Width = 0, Strength = 0;
		};
	}

	struct WakeHistory {
		glm::vec3 Center, Current;
		glm::vec2 Size;
		std::array<Stroke, MaximumWakeSegments> Trails;
		std::array<ObjectId, MaximumHullContacts> Contacts;
		std::size_t ContactCount = 0;
		std::uint64_t ContactStep = 0;
		double PublishedAt = -1;
		std::shared_ptr<const WakeFrame> Published;
	};

	void AdvanceWakes(std::shared_ptr<WakeHistory> &History, const Surface &Body, double Time,
		std::uint64_t Step, std::span<const Emitter> Emitters, std::span<const ObjectId> Contacts) {
		if (!Body.Depth.WakeStrength || (History && (History->Center != Body.Center ||
			History->Current != Body.Current || History->Size != Body.Size))) History.reset();
		if (!Body.Depth.WakeStrength || (Emitters.empty() && Contacts.empty())) return;
		if (!History) {
			History = std::make_shared<WakeHistory>();
			History->Center = Body.Center;
			History->Current = Body.Current;
			History->Size = Body.Size;
		}
		History->PublishedAt = -1;
		History->ContactStep = Step + 1;
		History->ContactCount = std::min(Contacts.size(), MaximumHullContacts);
		std::copy_n(Contacts.begin(), History->ContactCount, History->Contacts.begin());
		auto &Trails = History->Trails;
		for (const auto &Ship : Emitters.first(std::min(Emitters.size(), MaximumWakeSegments))) {
			Stroke *Active = nullptr, *Oldest = nullptr;
			for (auto &Trail : Trails) {
				if (Trail.Id == Ship.Id && Trail.LastStep + 1 == Step) Active = &Trail;
				if (!Trail.Id || (!Oldest || (Oldest->Id && Trail.EndTime < Oldest->EndTime))) Oldest = &Trail;
			}
			const float Power = std::clamp((Ship.Speed - 0.5f) / 5.0f, 0.0f, 1.0f);
			// Gaps, recycled rigid IDs and teleports begin a new stroke.
			const bool Continue = Active && Time >= Active->EndTime &&
				glm::length(Ship.Position - Active->End) <= Ship.Width + (Ship.Speed +
					glm::length(Body.Current)) * static_cast<float>(Time - Active->EndTime) * 2;
			if (Continue && Time - Active->StartTime < 0.2) {
				Active->End = Ship.Position;
				Active->EndTime = Time;
				Active->LastStep = Step;
				Active->Strength = Power;
			} else {
				*Oldest = {.Id = Ship.Id, .LastStep = Step,
					.Start = Continue ? Active->End : Ship.Position, .End = Ship.Position,
					.StartTime = Continue ? Active->EndTime : Time, .EndTime = Time,
					.Width = Ship.Width, .Strength = Power};
			}
		}
	}

	std::shared_ptr<const WakeFrame> CaptureWakes(const std::shared_ptr<WakeHistory> &History,
		double Time, std::uint64_t Step, glm::vec3 Center, glm::vec2 Size, glm::vec3 Current) {
		if (!History || History->Center != Center || History->Current != Current || History->Size != Size) return {};
		if (Time == History->PublishedAt) return History->Published;
		std::shared_ptr<WakeFrame> Next;
		if (History->ContactCount && Step == History->ContactStep) {
			Next = std::make_shared<WakeFrame>();
			Next->ContactCount = History->ContactCount;
			std::copy_n(History->Contacts.begin(), Next->ContactCount, Next->Contacts.begin());
		}
		const glm::vec2 Flow(Current.x, Current.z);
		for (const auto &Trail : History->Trails) {
			if (!Trail.Id || Time < Trail.EndTime || Time - Trail.EndTime >= WakeLifetime) continue;
			const float A = static_cast<float>(Time - Trail.StartTime), B = static_cast<float>(Time - Trail.EndTime);
			const auto From = Trail.Start + Flow * A, To = Trail.End + Flow * B;
			if (glm::length(From - To) < 0.01f) continue;
			if (!Next) Next = std::make_shared<WakeFrame>();
			Next->Segments[Next->Count++] = {From, To, Trail.Width, Trail.Strength, A, B};
		}
		History->PublishedAt = Time;
		History->Published = std::move(Next);
		return History->Published;
	}
}
