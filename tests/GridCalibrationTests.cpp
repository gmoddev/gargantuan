// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "host/calibration/GridCalibration.hpp"
#include "host/calibration/GridOptions.hpp"
#include "host/calibration/LocalGridProfile.hpp"
#include "host/calibration/PressureMonitor.hpp"

#include <array>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {
	using namespace gargantuan;
	using namespace gargantuan::calibration;

	void Check(bool Result, const char *Message) {
		if (!Result) throw std::runtime_error(Message);
	}

	constexpr Settings Automatic{.Automatic = true, .TargetHz = 100};
	constexpr Frame Healthy{1'000'000'000, 6'000'000, 156'250, 1'200'000, 50'000, {3840, 2160}, true};
	constexpr Work Mining{500'000, 65'536, 100'000};

	struct Trial {
		GridCalibration Controller{Automatic};
		Frame Last = Healthy;
		std::size_t Reads{}, Complete{};

		void Tick(Work Value = Mining, bool Available = true) {
			const bool Armed = Controller.NeedsNextFrame();
			Last.Now += Last.Interval;
			if (!Controller.Due(Last, {Available ? Last.Now : 0})) return;
			Check(Armed, "observer requested an unmeasured frame");
			++Reads;
			if (Controller.Observe(Last, Value)) ++Complete;
		}

		void Until(std::size_t Count, Work Value = Mining) {
			for (int I = 0; Reads < Count && I < 2000; ++I)
				Tick(Value);
			Check(Reads == Count, "admission failed to recover");
		}
	};

	void CheckControls() {
		const auto Default = Parse({});
		Check(Default && !Default->Requested() && !Default->Share && !Default->LocalProfile, "standalone defaults");
		const auto Local = Parse({"auto"});
		Check(Local && Local->Requested() && !Local->Share && !Local->LocalProfile, "offline opt-in");
		const auto Explicit = Parse({"auto", "120", "16", "0", "8", true, true});
		Check(
			Explicit && Explicit->Limits.TargetHz == 120 &&
				Explicit->Limits.ApplyOverrides() == GridRenderBudget{16, 0, 8192} && Explicit->LocalProfile &&
				Explicit->Share,
			"explicit controls"
		);
		const auto Manual = Parse({"off", "", "32", "1", "16"});
		Check(
			Manual && !Manual->Limits.Automatic && Manual->Requested() && !Manual->Share &&
				Manual->Limits.ApplyOverrides() == GridRenderBudget{32, 1, 16384},
			"manual controls"
		);
		const auto Reset = Parse({"reset"});
		Check(Reset && Reset->Reset && !Reset->Requested(), "standalone reset");
		for (Arguments Bad :
			 {Arguments{"AUTO"},
			  Arguments{"reset", "", "16"},
			  Arguments{"off", "120"},
			  Arguments{"auto", "241"},
			  Arguments{"auto", "1.5"},
			  Arguments{"auto", "60", "-1"},
			  Arguments{"auto", "", "16x"},
			  Arguments{"auto", "", "8"},
			  Arguments{"auto", "", "", "3"},
			  Arguments{"auto", "", "", "", "4294967296"},
			  Arguments{.Cache = true},
			  Arguments{.Share = true},
			  Arguments{.Mode = "reset", .Share = true}})
			Check(!Parse(Bad), "invalid or implicit consent");
	}

	void CheckLocalProfile() {
		using Cache = LocalGridProfile;
		const auto Key = Cache::DeviceKey("Adapter-test-only", "Vulkan", "example");
		Check(
			Key && !Cache::DeviceKey("unknown", "Vulkan", "example") && !Cache::DeviceKey("Adapter", "Backend", ""),
			"unknown device cache key"
		);
		const auto Folder = std::filesystem::temp_directory_path() /
							("gargantuan-grid-cache-test-" +
							 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
		Check(std::filesystem::create_directory(Folder), "isolated cache fixture");
		const Cache Store{Folder, Key, 100};
		const auto Size = Healthy.Size;
		const GridRenderBudget Budget{16, 1, 16384};
		Check(!Store.Read(Size) && !Store.Save({}, Budget) && !Store.Save(Size, {16, 1, 12}), "invalid profile");
		Check(Store.Save(Size, Budget) && Store.Read(Size) == Budget, "round-trip");
		Check(
			!Store.Read({1920, 1080}) && !Cache{Folder, Key, 60}.Read(Size) &&
				!Cache{Folder, Cache::DeviceKey("Adapter-test-only", "Vulkan", "updated"), 100}.Read(Size) &&
				!Cache{Folder, Cache::DeviceKey("replacement", "Vulkan", "example"), 100}.Read(Size),
			"stale compatibility accepted"
		);
		const auto File = std::filesystem::directory_iterator(Folder)->path();
		Check(std::filesystem::file_size(File) == 40, "unbounded profile");
		{
			std::fstream Data(File, std::ios::binary | std::ios::in | std::ios::out);
			Data.seekp(4);
			Data.put(0);
		}
		Check(!Store.Read(Size) && Store.Save(Size, Budget), "schema change");
		{
			std::fstream Data(File, std::ios::binary | std::ios::in | std::ios::out);
			Data.seekp(24);
			Data.put(32);
		}
		Check(!Store.Read(Size), "corrupt but plausible profile");
		for (auto Bytes : {0, 4, 39, 41, 4096}) {
			std::filesystem::resize_file(File, Bytes);
			Check(!Store.Read(Size), "wrong size");
		}
		Check(Store.Clear() && Store.Clear() && !Store.Read(Size) && std::filesystem::is_empty(Folder), "cache reset");
		Check(std::filesystem::remove(Folder), "cache test cleanup");
	}

	void CheckPressureSchedule() {
		using enum PressureState;
		for (auto Cause : {Unknown, Cpu, Gpu, Disk, Network, Memory, Video,
						   MissingBudget, MissingUsage, Slow, ProviderFailure}) {
			PressureSchedule Delay;
			for (unsigned I = 0; I < 5; ++I) Check(Delay.Skip(), "provider opened during startup");
			Check(!Delay.Skip(), "unexpected initial busy interval");
			Delay.Record(Cause);
			Check(!Delay.Skip(), "one denial delayed recovery");
			Delay.Record(Disk);
			for (unsigned I = 0; I < 3; ++I)
				Check(Delay.Skip(), "repeated denial allowed an early query");
			Check(!Delay.Skip(), "busy pause exceeded three ticks");
			Delay.Record(Cause);
			Check(!Delay.Skip(), "prior denial survived the pause");
		}
		for (auto Reset : {Clear, NoFrames, Recovering, Unsupported}) {
			PressureSchedule Delay;
			for (unsigned I = 0; I < 5; ++I) Check(Delay.Skip(), "provider opened during startup");
			for (unsigned I = 0; I < 64; ++I) {
				Check(!Delay.Skip(), "missed an eligible recheck");
				Delay.Record(Network);
				Check(!Delay.Skip(), "separate refusals pooled");
				Delay.Record(Reset);
			}
		}
	}

	void CheckCapacity() {
		const Capacity Idle{20, 0, 40, 2, .1, 3, 200, 0, .5, .5, .4, .3, 8ull << 30, 2ull << 30};
		Check(
			Idle.Evaluate() == PressureState::Clear && Capacity{}.Evaluate() != PressureState::Clear, "unknown capacity"
		);
		const auto CheckCounter = [&](double Capacity::*Member, double Unsafe, PressureState Cause) {
			for (auto Value :
				 {-1.0, Unsafe, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
				auto Current = Idle;
				Current.*Member = Value;
				Check(Current.Evaluate() == Cause, "pressure or missing signal accepted");
			}
		};
		Check(Idle.SystemPressure() == PressureState::Clear, "idle host denied");
		auto Host = Idle;
		Host.NetworkQueue = 1;
		Host.Gpu = -1;
		Check(
			Host.SystemPressure() == PressureState::Network && Host.Evaluate() == PressureState::Network,
			"GPU discovery before host admission"
		);
		CheckCounter(&Capacity::Cpu, 70, PressureState::Cpu);
		CheckCounter(&Capacity::Ready, 3, PressureState::Cpu);
		CheckCounter(&Capacity::Gpu, 80, PressureState::Gpu);
		CheckCounter(&Capacity::OtherGpu, 15, PressureState::Gpu);
		CheckCounter(&Capacity::DiskQueue, .75, PressureState::Disk);
		CheckCounter(&Capacity::DiskBusy, 40, PressureState::Disk);
		CheckCounter(&Capacity::NetworkBytesPerSecond, 1024 * 1024, PressureState::Network);
		CheckCounter(&Capacity::NetworkQueue, 1, PressureState::Network);
		CheckCounter(&Capacity::Memory, .8, PressureState::Memory);
		CheckCounter(&Capacity::Commit, .85, PressureState::Memory);
		CheckCounter(&Capacity::LocalVideo, .7, PressureState::Video);
		CheckCounter(&Capacity::SharedVideo, .6, PressureState::Video);
		auto Low = Idle;
		Low.FreeRam = (4ull << 30) - 1;
		Check(Low.Evaluate() == PressureState::Memory, "low physical reserve");
		Low = Idle;
		Low.FreeVideo = (512ull << 20) - 1;
		Check(Low.Evaluate() == PressureState::Video, "low video reserve");
		PressureMonitor Monitor;
		Check(!Monitor.Start("") && !Monitor.Check(Healthy.Now, true).HealthyAt, "unavailable monitor");
		Monitor.Stop();
		Monitor.Stop();
	}

	void CheckGate() {
		GridCalibration Off;
		Check(!Off.Enabled() && !Off.Due(Healthy, {Healthy.Now}) && !Off.Observe(Healthy, Mining), "disabled work");
		Check(!Off.Restore(Healthy.Size, {}) && !Off.Profile(), "disabled restore");
		for (auto Invalid :
			 {Settings{true, 29},
			  Settings{true, 241},
			  Settings{true, 60, 24},
			  Settings{true, 60, 16, 3},
			  Settings{true, 60, 16, 1, 8191}}) {
			GridCalibration Test(Invalid);
			Check(!Invalid.Valid() && !Test.Enabled() && Test.Budget() == GridRenderBudget{}, "invalid options");
		}
		GridCalibration Gate(Automatic);
		Check(Gate.HasMargin(Healthy), "expected margin");
		auto Edge = Healthy;
		Edge.Interval = 7'500'000;
		Check(Gate.HasMargin(Edge), "margin inclusive boundary");
		Edge.Interval++;
		Check(!Gate.HasMargin(Edge), "quarter-frame reserve");
		Check(
			Pressure{10}.Fresh(10 + Pressure::Lifetime) && !Pressure{10}.Fresh(11 + Pressure::Lifetime) &&
				!Pressure{10}.Fresh(9) && !Pressure{}.Fresh(1),
			"pressure freshness"
		);
		for (int Kind = 0; Kind < 13; ++Kind) {
			Trial T;
			T.Until(63);
			Check(!T.Controller.Profile() && !T.Complete, "early recommendation");
			auto Bad = T.Last;
			Bad.Now += Healthy.Interval;
			Pressure Host{Bad.Now};
			switch (Kind) {
			case 0:
				Bad.QueueClear = false;
				break;
			case 1:
				Bad.Interval = 0;
				break;
			case 2:
				Bad.Interval = 10'000'001;
				break;
			case 3:
				Bad.CompletionWait = 3'300'000;
				break;
			case 4:
				Bad.Submit = 1'250'001;
				break;
			case 5:
				Bad.Submit = 0;
				break;
			case 6:
				Bad.PresentWait = 4'000'000;
				break;
			case 7:
				Bad.Size.Width = 0;
				break;
			case 8:
				Host = {};
				break;
			case 9:
				Host.HealthyAt++;
				break;
			case 10:
				Host.HealthyAt -= Pressure::Lifetime + 1;
				break;
			case 11:
				Bad.Now += 15'000'000;
				break;
			case 12:
				Bad.Interval = 100;
				break;
			}
			Check(!T.Controller.Due(Bad, Host), "unsafe frame admitted");
			T.Last.Now = Bad.Now;
			for (int I = 0; I < 32; ++I)
				T.Tick();
			Check(T.Reads == 63 && !T.Complete, "no recovery delay");
			T.Until(126);
			Check(!T.Complete, "partial samples survived denial");
			T.Tick();
			T.Until(127);
			Check(T.Complete == 1, "clean recovery");
		}
	}

	void CheckCosts() {
		for (const auto &Pair :
			 std::array<std::pair<Nanos, std::uint32_t>, 4>{{{62'499, 0}, {62'500, 1}, {249'999, 1}, {250'000, 2}}}) {
			Trial T;
			T.Until(64, {Pair.first, 65536, 500});
			Check(T.Complete == 1 && T.Controller.Bands() == CostBands{Pair.second, 1, 1}, "upload boundary");
		}
		for (bool High : {false, true}) {
			Trial T;
			T.Last.Submit = High ? 625'000 : 156'249;
			T.Last.CompletionWait = High ? 2'450'000 : 1'199'999;
			T.Until(64);
			const auto Band = High ? 2u : 0u;
			Check(T.Controller.Bands() == CostBands{2, Band, Band}, "submit or sync boundary");
		}
		Trial NoUploads;
		for (int I = 0; I < 4000; ++I)
			NoUploads.Tick({0, 0, 1});
		Check(NoUploads.Reads > 128 && !NoUploads.Complete, "manufactured throughput from idle frames");
		for (Work Bad :
			 {Work{0, 1, 1},
			  Work{1, UINT64_MAX, 1},
			  Work{UINT64_MAX, 2, 1},
			  Work{1, 2, UINT64_MAX},
			  Work{1, 1, 0},
			  Work{1, 1, 1, -33},
			  Work{1, 1, 1, 33},
			  Work{1, 0, 1, 1}}) {
			Trial T;
			T.Until(63);
			T.Until(64, Bad);
			Check(!T.Complete && !T.Controller.Profile(), "invalid measurement was learned");
		}
		Trial Burst;
		for (int I = 0; I < 900 && !Burst.Complete; ++I)
			Burst.Tick(I % 8 ? Work{1000, 0, Mining.Triangles} : Mining);
		Check(
			Burst.Complete == 1 && Burst.Controller.Budget() == GridRenderBudget{16, 2, 32768},
			"eighth-frame mining was missed"
		);
	}

	void CheckUnevenTransfers() {
		Trial T;
		const auto Feed = [&](Work Cut, std::size_t Count) {
			for (std::size_t I = 0; I < Count; ++I) {
				// Heavy edits once per eight samples followed by much cheaper LOD uploads.
				const Work Value = I % 8 == 0 ? Cut : Work{20'000, 16'384, 40'000};
				T.Until(T.Reads + 1, Value);
			}
		};
		Feed({1'000'000, 1'000'000, 40'000}, 64);
		Check(T.Complete == 1 && T.Controller.Budget() == GridRenderBudget{16, 2, 32768}, "diluted edit cost");
		Feed({180'000, 512'000, 40'000}, 128);
		Check(T.Complete == 3 && T.Controller.Budget().PageCells == 16, "oscillation after cheaper uploads");
		Feed({20'000, 16'384, 40'000}, 64);
		Check(T.Controller.Budget() == GridRenderBudget{}, "small-only demand never released the compact partition");
	}

	void CheckPacking() {
		constexpr Work Skew{100'000, 100'000, 10'000, 4};
		constexpr Work Reverse{100'000, 100'000, 10'000, -4};
		Trial T;
		for (int I = 0; I < 64; ++I)
			T.Until(T.Reads + 1, I % 2 == 0 ? Skew : Reverse);
		Check(T.Controller.Budget().SharedUploadBytes == 32768, "losses omitted from packet accounting");
		T.Until(128, Skew);
		Check(T.Controller.Budget().SharedUploadBytes == 16384, "consistent small-copy packing gain ignored");
		T.Until(192, Reverse);
		Check(T.Controller.Budget().SharedUploadBytes == 32768, "smaller limit retained after demand changed");
		Trial Rare;
		for (int I = 0; I < 64; ++I)
			Rare.Until(Rare.Reads + 1, I % 32 == 0 ? Skew : Work{100'000, 8192, 400});
		Check(Rare.Controller.Budget().SharedUploadBytes == 32768, "rare lucky packet overfit");
	}

	void CheckMovingCamera() {
		constexpr auto Pixels = 1920u * 1080;
		const auto Window = [](Trial &Run, std::uint64_t Triangles) {
			Run.Last.Size = {1920, 1080};
			Run.Until(Run.Reads + 32, {50'000, 8192, Triangles});
		};
		// Rounded window means from a moving camera over sixteen paired grids.
		// The cadence and clock stay healthy while the mix of near and far views changes.
		Trial Sweep;
		for (int Cycle = 0; Cycle < 3; ++Cycle) {
			Window(Sweep, 315'500);
			Window(Sweep, 296'700);
			Check(Sweep.Controller.Budget().LodPreparations == 1, "dense sweep did not reduce preparation");
			Window(Sweep, 233'900);
			Window(Sweep, 216'000);
			Check(Sweep.Controller.Budget().LodPreparations == 1, "camera phase reversed the preparation cap");
		}

		Trial Boundary;
		for (const auto &[Density, Expected] : std::array<std::pair<unsigned, unsigned>, 4>{
				 {{Pixels / 8 - 1, 2}, {Pixels / 8, 1}, {Pixels / 10, 1}, {Pixels / 10 - 1, 2}}
			 }) {
			Window(Boundary, Density);
			Window(Boundary, Density);
			Check(Boundary.Controller.Budget().LodPreparations == Expected, "density threshold");
		}
		Trial Pinned{GridCalibration({true, 100, 32, 2, 32768})};
		Window(Pinned, Pixels / 8);
		Window(Pinned, Pixels / 8);
		Check(
			Pinned.Controller.Profile() && Pinned.Controller.Profile()->LodPreparations == 1 &&
				Pinned.Controller.Budget().LodPreparations == 2,
			"automatic preparation overrode a pinned cap"
		);
	}

	void CheckPolicy() {
		Trial T;
		T.Until(32);
		Check(!T.Complete && T.Controller.Budget() == GridRenderBudget{}, "single-window oscillation");
		T.Until(64);
		Check(T.Complete == 1 && T.Controller.Budget() == GridRenderBudget{16, 2, 32768}, "editing budget");
		const auto Saved = *T.Controller.Profile();
		for (int I = 0; I < 400; ++I)
			T.Tick();
		Check(T.Reads == 64, "cooldown ignored");
		T.Until(96, {50'000, 8192, 2'000'000});
		T.Until(128);
		Check(T.Controller.Budget() == Saved && T.Complete == 1, "alternating evidence oscillated");
		T.Until(192, {50'000, 8192, 2'000'000});
		Check(
			T.Controller.Budget() == GridRenderBudget{32, 1, 32768},
			"dense small uploads alone cannot justify narrowing a batch"
		);
		T.Last.Size.Width = 1920;
		T.Tick();
		Check(!T.Controller.Profile() && T.Controller.Budget() == GridRenderBudget{}, "stale surface retained");
		T.Controller.Reset();
		Check(
			!T.Controller.Restore({}, Saved) && !T.Controller.Restore(Healthy.Size, {15, 1, 8192}), "invalid restore"
		);
		Check(
			T.Controller.Restore(Healthy.Size, Saved) && !T.Controller.Restore(Healthy.Size, Saved),
			"stale profile overwrote live session"
		);
		T.Controller.Reset();
		Check(T.Controller.Budget() == GridRenderBudget{} && !T.Controller.Profile(), "reset");
		Trial Manual{GridCalibration({true, 100, 32, 0, 8192})};
		Manual.Until(64);
		Check(
			Manual.Controller.Profile() == Saved && Manual.Controller.Budget() == GridRenderBudget{32, 0, 8192},
			"manual override lost"
		);
		Manual.Controller.Reset();
		Check(Manual.Controller.Budget() == GridRenderBudget{32, 0, 8192}, "manual reset");
	}
}

int main() try {
	CheckControls();
	CheckLocalProfile();
	CheckCapacity();
	CheckPressureSchedule();
	CheckGate();
	CheckCosts();
	CheckUnevenTransfers();
	CheckPacking();
	CheckMovingCamera();
	CheckPolicy();
	std::puts("[Grid:Calibration] Frame gates, cost bands, recovery, budgets and reset passed");
	return 0;
} catch (const std::exception &Error) {
	std::fprintf(stderr, "[Grid:Calibration] %s\n", Error.what());
	return 1;
}
