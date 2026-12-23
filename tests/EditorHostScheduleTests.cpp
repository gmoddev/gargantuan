// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorHostSchedule.hpp"

#include <array>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {
	using namespace std::chrono_literals;
	using Schedule = gargantuan::editor_detail::EditorHostSchedule;
	using Work = Schedule::Work;
	constexpr Schedule::Time Start{};
	constexpr Work Visible{.ViewportReady = true};

	void Check(bool Passed, const char *Message) {
		if (!Passed) throw std::runtime_error(Message);
	}

	void TestCadence() {
		using Mode = std::pair<std::string_view, Schedule::Interval>;
		constexpr std::array Cases{
			Mode{"Adaptive", 6944us}, Mode{"144", 6944us}, Mode{"120", 8333us},
			Mode{"60", 16667us}, Mode{"30", 33333us}, Mode{"Uncapped", 1000us}};
		Schedule Policy;
		Check(!Policy.Presenting() && !Policy.BeginViewport(Start), "inactive at clock origin");
		for (const auto &[Name, Period] : Cases) {
			Check(Policy.StartViewport(Name, Start) == Period && Policy.BeginViewport(Start), "immediate first frame");
			Check(!Policy.BeginViewport(Start), "no duplicate admission");
			for (const auto Invalid : {"", "0", "60 ", "240", "adaptive", "Uncapped "}) {
				Check(!Policy.StartViewport(Invalid, Start + 5us), "invalid frame rate accepted");
				Check(Policy.NextWake(Start, Visible) == Start + Period, "rejected start modified cadence");
			}
			Check(!Policy.BeginViewport(Start + Period - 1us), "early submission");
			Check(Policy.BeginViewport(Start + Period), "missed exact boundary");
			const auto Late = Start + Period * 1000000 + 23us;
			Check(Policy.BeginViewport(Late) && !Policy.BeginViewport(Late), "missed frames must coalesce");
			Check(Policy.NextWake(Late, Visible) == Start + Period * 1000001, "phase drift after stall");
			Check(Policy.StartViewport(Name, Late) && Policy.BeginViewport(Late), "repeat start refreshes immediately");
			Policy.StopViewport();
		}
	}

	void TestEditAndRetirement() {
		Schedule Policy;
		Check(Policy.StartViewport("30", Start) && Policy.BeginViewport(Start), "slow control");
		const auto Camera = Start + 500us;
		for (int Request = 0; Request < 150; ++Request) Policy.RequestViewport(Camera);
		Check(Policy.NextWake(Camera, Visible) == Camera, "camera waits for a periodic tick");
		Check(Policy.BeginViewport(Camera) && !Policy.BeginViewport(Camera), "camera burst produced a backlog");
		Policy.RetryEdit(Camera);
		Check(!Policy.BeginViewport(Camera + 999us), "busy image retry spun");
		Check(Policy.BeginViewport(Camera + 1ms), "busy image did not retry");
		Check(Policy.NextWake(Camera + 2ms, {.ViewportReady = true, .ReadbackPending = true}) == Camera + 3ms,
			"slow cadence blocked completion");
		Policy.StopViewport();
		Policy.RequestViewport(Camera + 3ms);
		Policy.RetryEdit(Camera + 3ms);
		Check(!Policy.Presenting() && !Policy.BeginViewport(Camera + 1s), "stop was undone by stale work");
		Check(Policy.NextWake(Camera, {.ReadbackPending = true}) == Camera + 1ms, "cancelled fence lost polling");
		Check(Policy.NextWake(Camera, Visible) == Camera + 100ms, "stopped viewport woke idle owner");
		Check(Policy.StartViewport("120", Camera).has_value(), "restart");
		Check(Policy.NextWake(Camera + 1s, {}) == Camera + 1100ms, "ineligible surface spun on past deadline");
		Check(Policy.BeginViewport(Camera + 1s), "eligible surface did not resume");
	}

	void TestCompetingWork() {
		Schedule Policy;
		Policy.RequestPlay(Start);
		Check(Policy.BeginPlay(Start), "first Play step");
		Check(Policy.StartViewport("30", Start) && Policy.BeginViewport(Start), "viewport setup");
		constexpr Work Busy{.ViewportReady = true, .PlayRunning = true, .TerrainPending = true};
		Check(Policy.NextWake(Start, Busy) == Start + 8333us, "Play deadline hidden");
		Check(!Policy.BeginPlay(Start + 8332us) && Policy.BeginPlay(Start + 8333us), "Play cadence");
		Check(Policy.BeginPlay(Start + 2s) && !Policy.BeginPlay(Start + 2s), "Play burst after stall");
		Check(Policy.NextWake(Start + 2s, Busy) == Start + 2s, "overdue viewport missed");
		Policy.StopViewport();
		Check(Policy.NextWake(Start + 2s, Busy) == Start + 2s + 8333us, "viewport stop paused Play");
		// A retained terminal Play object no longer has an executable Step.
		const auto Stopped = Start + 3s;
		Check(Policy.NextWake(Stopped, {}) == Stopped + 100ms, "terminal Play busy loop");
		Check(Policy.NextWake(Stopped, {.TerrainPending = true}) == Stopped + 16ms, "terrain deadline lost");
		Policy.RequestPlay(Stopped);
		Check(Policy.NextWake(Stopped, Busy) == Stopped && Policy.BeginPlay(Stopped), "Play restart");
	}
}

int main() {
	try {
		TestCadence();
		TestEditAndRetirement();
		TestCompetingWork();
		std::cout << "[EditorHost:Schedule] Cadence, coalescing, retirement and competing work passed\n";
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[EditorHost:Schedule] " << Error.what() << '\n';
		return 1;
	}
}
