#pragma once

#include "telemetry/GargantuanTelemetryAbi.hpp"

#include <string>

namespace gargantuan::telemetry::testing {
	struct TestState {
		std::uint32_t InitializeCount = 0;
		std::uint32_t SetConsentCount = 0;
		std::uint32_t CrashCount = 0;
		std::uint32_t PerformanceCount = 0;
		std::uint32_t ScheduleCount = 0;
		std::uint32_t ShutdownCount = 0;
		std::uint32_t LastCrashConsent = 0;
		std::uint32_t LastPerformanceConsent = 0;
		std::uint32_t LastComponent = 0;
		std::uint32_t LastPhase = 0;
		abi::CrashReportV1 LastCrash{};
		abi::PerformanceSnapshotV1 LastPerformance{};
		std::string ForwardedText;

		std::uint32_t CalibrationConsent = 0;
		std::uint32_t CalibrationRevoked = 0;
		std::uint32_t CalibrationOffers = 0;
		abi::CalibrationSampleV1 LastCalibration{};
	};
}
