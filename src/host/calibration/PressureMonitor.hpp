// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "host/calibration/GridCalibration.hpp"

#include <memory>
#include <string_view>

namespace gargantuan::calibration {
	enum class PressureState : unsigned {
		Unknown,
		Cpu,
		Gpu,
		Disk,
		Network,
		Memory,
		Video,
		Recovering,
		Clear,
		NoFrames,
		Unsupported,
		MissingBudget,
		MissingUsage,
		Slow,
		ProviderFailure
	};

	// Every number is a host-local safety signal. Negative means unavailable.
	struct Capacity {
		double Cpu = -1, Ready = -1, Gpu = -1, OtherGpu = -1, DiskQueue = -1, DiskBusy = -1;
		double NetworkBytesPerSecond = -1, NetworkQueue = -1;
		double Memory = -1, Commit = -1, LocalVideo = -1, SharedVideo = -1;
		std::uint64_t FreeRam{}, FreeVideo{};

		[[nodiscard]] PressureState SystemPressure() const noexcept;
		[[nodiscard]] PressureState Evaluate() const noexcept;
	};

	// Startup and teardown belong to the host. No worker exists in the default configuration.
	class PressureMonitor final {
	  public:
		PressureMonitor();
		~PressureMonitor();
		PressureMonitor(const PressureMonitor &) = delete;
		PressureMonitor &operator=(const PressureMonitor &) = delete;
		[[nodiscard]] bool Start(std::string_view Adapter) noexcept;
		// Frame calls touch only bounded, lock-free state. No PDH, loader or renderer calls.
		[[nodiscard]] Pressure Check(Nanos Now, bool FrameSafe) noexcept;
		[[nodiscard]] PressureState Status() const noexcept;
		void Stop() noexcept;

	  private:
		struct Implementation;
		std::unique_ptr<Implementation> State;
	};
}
