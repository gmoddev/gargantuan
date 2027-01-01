// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "Basin.hpp"
#include "gargantuan/classes/Camera.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "host/calibration/GridSession.hpp"

#include "GridScene.hpp"
#include "HardwareDevice.hpp"
#include <cstring>
#include <iostream>
#include <thread>

namespace basin {
	// Private timer for paced measurements. Coarse sleeps can add an entire
	// millisecond to the 8.33 ms control. Never change system timer resolution.
	class Pacer {
		HANDLE Timer = CreateWaitableTimerExW(
			nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_MODIFY_STATE | SYNCHRONIZE
		);

	  public:
		Pacer() {
			std::cout << "[Basin:Clock] highResolution=" << (Timer != nullptr) << std::endl;
		}
		Pacer(const Pacer &) = delete;
		Pacer &operator=(const Pacer &) = delete;
		~Pacer() {
			if (Timer) CloseHandle(Timer);
		}
		void Wait(Clock::time_point Deadline) const {
			const auto Left = std::chrono::duration_cast<std::chrono::nanoseconds>(Deadline - Clock::now()).count();
			if (Left <= 0) return;
			if (Timer) {
				LARGE_INTEGER Due{};
				Due.QuadPart = -(Left + 99) / 100;
				Require(
					SetWaitableTimer(Timer, &Due, 0, nullptr, nullptr, FALSE) &&
						WaitForSingleObject(Timer, 1000) == WAIT_OBJECT_0,
					"benchmark timer"
				);
			}
			if (Clock::now() < Deadline) std::this_thread::sleep_until(Deadline);
		}
	};
	// Engine produces one immutable frame. The GPU consumer below applies the
	// projection exactly once and the HUD never mutates the committed scene.
	struct View final : BaseRenderer {
		int Width, Height;
		RenderPublicationPtr Packet;
		View(int X, int Y) : Width(X), Height(Y) {}
		RendererCapabilities GetCapabilities() const override {
			return {true, true};
		}
		void Draw(RenderPublicationPtr Value) override {
			Packet = std::move(Value);
		}
		std::pair<std::uint32_t, std::uint32_t> GetViewportSize() const override {
			return {Width, Height};
		}
		void Resize(int X, int Y) override {
			if (X > 0 && Y > 0) {
				Width = X;
				Height = Y;
			}
		}
		void Destroy() override {
			Packet.reset();
		}
	};

	struct Scene {
		World Map;
		View Screen;
		Engine Host;
		std::shared_ptr<Camera> Lens;
		int TerrainPages{}, GridPages{};
		Scene(int Width, int Height, Save Initial = {}, std::optional<WorldOrigin> Reference = {});
		RenderPublicationPtr Step(const Keyframe &Frame);
		~Scene() {
			Host.Destroy();
		}
	};

	void Measure(const gridbench::Guard &Safety, int Width, bool Auto, bool Probe, bool Uncapped, std::optional<WorldOrigin> Reference = {});
	void Stills(const gridbench::Guard &Safety, int Width, std::optional<WorldOrigin> Reference = {});
}
