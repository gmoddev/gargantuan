#include "telemetry/FakeTelemetryState.hpp"
#include "telemetry/OptionalTelemetry.hpp"

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace {
	using namespace gargantuan::telemetry;

	using FakeState = gargantuan::telemetry::testing::TestState;

	void Check(bool Condition, std::string_view Message) {
		if (!Condition) throw std::runtime_error(std::string(Message));
	}

	void SetMode(const char *Mode) {
#if defined(_WIN32)
		_putenv_s("GARGANTUAN_TEST_TELEMETRY_MODE", Mode);
#else
		setenv("GARGANTUAN_TEST_TELEMETRY_MODE", Mode, 1);
#endif
	}

	class FakeInspector {
	  public:
		explicit FakeInspector(const std::filesystem::path &Path, bool RequireFake = true) {
#if defined(_WIN32)
			Handle = LoadLibraryExW(
				Path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32
			);
			if (!Handle) throw std::runtime_error("Could not inspect fake telemetry library");
			if (!RequireFake) return;
			auto ResetSymbol = GetProcAddress(Handle, "GargantuanTelemetry_TestReset");
			auto StateSymbol = GetProcAddress(Handle, "GargantuanTelemetry_TestState");
#else
			Handle = dlopen(Path.c_str(), RTLD_NOW | RTLD_LOCAL);
			if (!Handle) throw std::runtime_error("Could not inspect fake telemetry library");
			if (!RequireFake) return;
			auto ResetSymbol = dlsym(Handle, "GargantuanTelemetry_TestReset");
			auto StateSymbol = dlsym(Handle, "GargantuanTelemetry_TestState");
#endif
			if (!ResetSymbol || !StateSymbol) throw std::runtime_error("Fake telemetry inspection export is missing");
			std::memcpy(&Reset, &ResetSymbol, sizeof(Reset));
			std::memcpy(&GetState, &StateSymbol, sizeof(GetState));
		}

		~FakeInspector() {
#if defined(_WIN32)
			if (Handle) FreeLibrary(Handle);
#else
			if (Handle) dlclose(Handle);
#endif
		}

		using ReadFn = abi::Status(GARGANTUAN_TELEMETRY_CALL *)(std::uint8_t *, std::uint32_t);
		[[nodiscard]] ReadFn ReadCalibration() const {
#if defined(_WIN32)
			auto Symbol = GetProcAddress(Handle, "GargantuanTelemetry_TestReadCalibration");
#else
			auto Symbol = dlsym(Handle, "GargantuanTelemetry_TestReadCalibration");
#endif
			ReadFn Read = nullptr;
			if (Symbol) std::memcpy(&Read, &Symbol, sizeof(Read));
			return Read;
		}

		void Clear() const {
			Reset();
		}
		[[nodiscard]] const FakeState &State() const {
			return *static_cast<const FakeState *>(GetState());
		}

	  private:
#if defined(_WIN32)
		HMODULE Handle = nullptr;
#else
		void *Handle = nullptr;
#endif
		void (*Reset)() = nullptr;
		const void *(*GetState)() = nullptr;
	};

	// Optional cross-repository check. No V1 calls, collector or telemetry storage.
	void TestLibrary(const std::filesystem::path &Library, std::string_view Kind) {
		Check(Kind == "legacy" || Kind == "release" || Kind == "sink", "invalid library type");
		const FakeInspector Inspector(Library, false);
		const auto Read = Inspector.ReadCalibration();
		Check((Read != nullptr) == (Kind == "sink"), "test-only export boundary");
		CalibrationSharing Sharing;
		std::array<std::uint8_t, 4> Bytes{};
		if (Read) Check(Read(Bytes.data(), 4) == abi::Disabled, "data present without consent");
		Check(Sharing.Enable(Library) == (Kind != "legacy"), "availability mismatch");
		if (Kind == "legacy") {
			Check(!Sharing.CanOffer() && !Sharing.Offer(2, 0, 1), "V1-only library accepted a sample");
			return;
		}
		if (Read) Check(Read(Bytes.data(), 4) == abi::Disabled, "data present before offer");
		Check(Sharing.Offer(2, 0, 1) && !Sharing.Offer(2, 2, 2), "real calibration offer");
		if (Read) {
			Check(Read(Bytes.data(), 3) == abi::InvalidArgument, "short buffer");
			Check(
				Read(Bytes.data(), 4) == abi::Ok && Bytes == std::array<std::uint8_t, 4>{1, 2, 0, 1},
				"unexpected aggregate payload"
			);
		}
		Sharing.Revoke();
		if (Read) Check(Read(Bytes.data(), 4) == abi::Disabled, "data survived revocation");
	}

	void TestCalibration(
		const FakeInspector &Inspector,
		const std::filesystem::path &Valid,
		const std::filesystem::path &Missing,
		const std::filesystem::path &Storage
	) {
		Inspector.Clear();
		CalibrationSharing Off;
		Check(!Off.CanOffer() && !Off.Offer(0, 1, 2), "default sharing was active");
		Off.Revoke();
		Check(!Off.Enable(Valid), "revocation was not final");
		for (const auto &Path : {std::filesystem::path("relative"), Missing, Storage / "absent"}) {
			CalibrationSharing Session;
			Check(!Session.Enable(Path) && !Session.CanOffer(), "absent calibration export was usable");
		}
		for (auto Mode : {"unknown", "wrong_size", "wrong_abi", "no_consent", "no_submit"}) {
			SetMode(Mode);
			CalibrationSharing Session;
			Check(!Session.Enable(Valid) && !Session.Offer(0, 0, 0), "invalid calibration table was usable");
		}
		const auto &State = Inspector.State();
		Check(State.CalibrationConsent == 0 && State.CalibrationOffers == 0, "unrequested collection");
		SetMode("refused");
		{
			CalibrationSharing Session;
			Check(!Session.Enable(Valid) && !Session.CanOffer(), "refusal did not close the gate");
		}
		Check(State.CalibrationRevoked == 1, "failed enable did not attempt purge");
		SetMode("full");
		{
			CalibrationSharing Session;
			Check(Session.Enable(Valid) && !Session.Offer(0, 0, 1) && !Session.Offer(0, 0, 1), "retried a drop");
		}
		Check(State.CalibrationOffers == 1 && State.CalibrationRevoked == 2, "failed offer lifecycle");
		SetMode("valid");
		Inspector.Clear();
		{
			CalibrationSharing Session;
			Check(Session.Enable(Valid) && !Session.Enable(Valid), "duplicate enable");
			Check(
				!Session.Offer(3, 1, 2) && !Session.Offer(1, 3, 2) && !Session.Offer(1, 2, 3), "invalid band admitted"
			);
			Check(
				Session.CanOffer() && Session.Offer(2, 0, 1) && !Session.CanOffer() && !Session.Offer(1, 2, 0),
				"single aggregate budget"
			);
			const abi::CalibrationSampleV1 Expected{24, 1, 2, 0, 1, 0};
			Check(
				State.CalibrationOffers == 1 && std::memcmp(&State.LastCalibration, &Expected, sizeof(Expected)) == 0,
				"unexpected calibration bytes"
			);
			Session.Revoke();
			Session.Revoke();
			Check(
				!Session.Enable(Valid) && !Session.Offer(1, 1, 1) && State.LastCalibration.StructSize == 0,
				"purge did not clear the slot"
			);
		}
		Check(
			State.CalibrationRevoked == 1 && State.InitializeCount == 0 && State.ScheduleCount == 0 &&
				State.ForwardedText.empty() && !std::filesystem::exists(Storage),
			"calibration caused V1 activity, I/O or repeated revocation"
		);
	}

	Configuration
	Config(const std::filesystem::path &Library, const std::filesystem::path &Storage, Consent ConsentValue) {
		return {
			.HostComponent = Component::Engine,
			.CategoryConsent = ConsentValue,
			.LibraryPath = std::filesystem::absolute(Library),
			.StorageDirectory = std::filesystem::absolute(Storage),
			.ApplicationVersion = "1.2.3",
			.BuildId = "telemetry-test",
			.BuildConfiguration = "test",
		};
	}
}

int main(int ArgumentCount, char **Arguments) {
	try {
		if (ArgumentCount == 4 && std::string_view(Arguments[1]) == "--calibration") {
			TestLibrary(std::filesystem::absolute(Arguments[3]), Arguments[2]);
			std::cout << "[Telemetry:Calibration] Library contract passed\n";
			return 0;
		}
		Check(ArgumentCount == 3, "usage: OptionalTelemetryTests <valid-library> <missing-export-library>");
		const auto ValidLibrary = std::filesystem::absolute(Arguments[1]);
		const auto MissingExportLibrary = std::filesystem::absolute(Arguments[2]);
		const auto Storage = std::filesystem::temp_directory_path() / "gargantuan-optional-telemetry-tests";
		std::error_code Error;
		std::filesystem::remove_all(Storage, Error);
		struct Cleanup {
			std::filesystem::path Path;
			~Cleanup() {
				std::error_code Error;
				std::filesystem::remove_all(Path, Error);
			}
		} CleanupState{Storage};

		FakeInspector Inspector(ValidLibrary);
		TestCalibration(Inspector, ValidLibrary, MissingExportLibrary, Storage);
		SetMode("valid");
		Inspector.Clear();

		auto DisabledTelemetry = OptionalTelemetry::Load(Config(
			Storage / "not-a-library", Storage, {.CrashReportsEnabled = false, .PerformanceSnapshotsEnabled = false}
		));
		Check(
			DisabledTelemetry.GetAvailability() == Availability::Disabled,
			"all-disabled consent unexpectedly required or loaded a library"
		);

		auto MissingTelemetry = OptionalTelemetry::Load(Config(
			Storage / "absent-library", Storage, {.CrashReportsEnabled = true, .PerformanceSnapshotsEnabled = false}
		));
		Check(
			MissingTelemetry.GetAvailability() == Availability::Unavailable &&
				MissingTelemetry.GetDiagnosticCount() == 0,
			"an absent optional library was not a silent fail-open state"
		);

		SetMode("wrong_abi");
		auto WrongAbi = OptionalTelemetry::Load(
			Config(ValidLibrary, Storage, {.CrashReportsEnabled = true, .PerformanceSnapshotsEnabled = false})
		);
		Check(
			WrongAbi.GetAvailability() == Availability::Failed && WrongAbi.GetDiagnosticCount() == 1,
			"an incompatible ABI did not produce one bounded diagnostic and disable telemetry"
		);

		SetMode("wrong_size");
		auto WrongSize = OptionalTelemetry::Load(
			Config(ValidLibrary, Storage, {.CrashReportsEnabled = true, .PerformanceSnapshotsEnabled = false})
		);
		Check(WrongSize.GetAvailability() == Availability::Failed, "a short returned API table was accepted");

		auto MissingExport = OptionalTelemetry::Load(
			Config(MissingExportLibrary, Storage, {.CrashReportsEnabled = true, .PerformanceSnapshotsEnabled = false})
		);
		Check(
			MissingExport.GetAvailability() == Availability::Failed,
			"a library without GargantuanTelemetry_GetApi did not fail open"
		);

		SetMode("init_failure");
		auto InitializationFailure = OptionalTelemetry::Load(
			Config(ValidLibrary, Storage, {.CrashReportsEnabled = true, .PerformanceSnapshotsEnabled = false})
		);
		Check(
			InitializationFailure.GetAvailability() == Availability::Failed,
			"telemetry initialization failure escaped the adapter"
		);

		SetMode("valid");
		Inspector.Clear();
		{
			auto Active = OptionalTelemetry::Load(
				Config(ValidLibrary, Storage, {.CrashReportsEnabled = true, .PerformanceSnapshotsEnabled = true})
			);
			Check(
				Active.GetAvailability() == Availability::Active && Inspector.State().InitializeCount == 1,
				"valid telemetry did not negotiate and initialize exactly once"
			);
			Active.SetPhase(Phase::EngineLoop);
			Active.ReportControlledFatal(0x1234);
			Active.ObserveFrame(std::chrono::milliseconds(20));
			const auto &Observed = Inspector.State();
			Check(
				Observed.LastComponent == static_cast<std::uint32_t>(Component::Engine) && Observed.CrashCount == 1 &&
					Observed.LastCrash.CrashCode == 0x1234 && Observed.LastCrash.FrameCount == 0 &&
					Observed.PerformanceCount == 1 && Observed.LastPerformance.HasFrameMetrics == 1 &&
					Observed.LastPerformance.FrameCount == 1,
				"allowlisted crash/performance data did not cross the valid V1 table exactly"
			);
			for (const auto Forbidden :
				 {"project", "script", "username", "machine", "account", "instance", "environment"})
				Check(
					Observed.ForwardedText.find(Forbidden) == std::string::npos,
					"forbidden project/user data appeared in telemetry initialization"
				);
			Active.SetConsent({.CrashReportsEnabled = false, .PerformanceSnapshotsEnabled = false});
			const auto CrashesBeforeRevokedSubmit = Inspector.State().CrashCount;
			Active.ReportControlledFatal(0x9999);
			Check(
				Inspector.State().SetConsentCount == 1 && Inspector.State().LastCrashConsent == 0 &&
					Inspector.State().LastPerformanceConsent == 0 &&
					Inspector.State().CrashCount == CrashesBeforeRevokedSubmit,
				"consent revocation was not propagated or did not stop later collection"
			);
			for (int Index = 0; Index < 8; ++Index)
				Active.SetPhase(Phase::PlaySession);
			Check(
				Inspector.State().InitializeCount == 1,
				"repeated Play/Stop-style phase changes accumulated telemetry lifecycles"
			);
		}

		Inspector.Clear();
		{
			auto CrashOnly = OptionalTelemetry::Load(
				Config(ValidLibrary, Storage, {.CrashReportsEnabled = true, .PerformanceSnapshotsEnabled = false})
			);
			CrashOnly.ObserveFrame(std::chrono::milliseconds(17));
			Check(Inspector.State().PerformanceCount == 0, "crash-only consent submitted performance data");
		}

		Inspector.Clear();
		SetMode("future_schedule");
		{
			auto FutureSchedule = OptionalTelemetry::Load(
				Config(ValidLibrary, Storage, {.CrashReportsEnabled = false, .PerformanceSnapshotsEnabled = true})
			);
			for (int Index = 0; Index < 1'000; ++Index)
				FutureSchedule.ObserveFrame(std::chrono::milliseconds(16));
			Check(
				Inspector.State().ScheduleCount == 1 && Inspector.State().PerformanceCount == 0,
				"the per-frame hot path crossed the telemetry ABI before the cached schedule was due"
			);
		}

		Inspector.Clear();
		SetMode("valid");
		{
			auto PerformanceOnly = OptionalTelemetry::Load(
				Config(ValidLibrary, Storage, {.CrashReportsEnabled = false, .PerformanceSnapshotsEnabled = true})
			);
			PerformanceOnly.ReportControlledFatal(7);
			Check(Inspector.State().CrashCount == 0, "performance-only consent submitted a crash report");
		}

		SetMode("performance_failure");
		{
			auto RuntimeFailure = OptionalTelemetry::Load(
				Config(ValidLibrary, Storage, {.CrashReportsEnabled = false, .PerformanceSnapshotsEnabled = true})
			);
			RuntimeFailure.ObserveFrame(std::chrono::milliseconds(16));
			Check(
				RuntimeFailure.GetAvailability() == Availability::Failed,
				"runtime submit failure did not degrade telemetry alone to no-op"
			);
			RuntimeFailure.SetConsent({.CrashReportsEnabled = false, .PerformanceSnapshotsEnabled = false});
			Check(
				Inspector.State().SetConsentCount == 1 && Inspector.State().LastCrashConsent == 0 &&
					Inspector.State().LastPerformanceConsent == 0,
				"consent revocation was not forwarded after host-side telemetry degradation"
			);
			RuntimeFailure.SetConsent({.CrashReportsEnabled = false, .PerformanceSnapshotsEnabled = false});
			Check(
				Inspector.State().SetConsentCount == 2 && Inspector.State().LastCrashConsent == 0 &&
					Inspector.State().LastPerformanceConsent == 0,
				"repeated revocation was not forwarded for bounded cleanup retry after degradation"
			);
		}

		SetMode("shutdown_failure");
		{
			auto ShutdownFailure = OptionalTelemetry::Load(
				Config(ValidLibrary, Storage, {.CrashReportsEnabled = true, .PerformanceSnapshotsEnabled = false})
			);
			ShutdownFailure.Shutdown();
			Check(
				ShutdownFailure.GetAvailability() == Availability::Disabled,
				"shutdown failure prevented clean host-side shutdown"
			);
		}

		Check(
			OptionalTelemetry::ParseLaunchId("00112233-4455-6677-8899-aabbccddeeff").has_value() &&
				!OptionalTelemetry::ParseLaunchId("project-name").has_value(),
			"launch correlation ID parsing accepted non-random arbitrary text"
		);
		Check(Inspector.State().CalibrationConsent == 0, "existing consent opted in to calibration");
		std::cout << "Optional telemetry host tests passed\n";
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "Optional telemetry host tests failed: " << Error.what() << '\n';
		return 1;
	}
}
