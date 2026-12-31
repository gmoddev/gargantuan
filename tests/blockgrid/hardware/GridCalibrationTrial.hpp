// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "host/calibration/GridSession.hpp"
#include "telemetry/GargantuanTelemetryAbi.hpp"

#include <filesystem>
#include <fstream>
#include <optional>
#include <psapi.h>
#include <tuple>

namespace gridbench {
	// This provisioned directory belongs to one guarded child, never the
	// desktop user's real cache. All direct file operations are setup or teardown.
	struct ProfileTrial final {
		calibration::LocalGridProfile Store;
		calibration::Surface View;

		ProfileTrial(SDLRenderer &Renderer, Scene &World, calibration::Controls Input) {
			const auto Location = calibration::LocalGridProfile::DefaultFolder();
			const auto Expected = std::filesystem::current_path() / "ProfileFixture" / "Gargantuan" / "Renderer";
			Check(Location == Expected && !std::filesystem::exists(Location), "profile case requires private app data");
			const auto Info = Renderer.GetDeviceInfo();
			const auto Key = calibration::LocalGridProfile::DeviceKey(
				Info.AdapterName, Renderer.GetDriverName(), Info.DriverVersion
			);
			const auto Capacity = Renderer.GetFrameCapacity();
			View = {Capacity.Width, Capacity.Height};
			Store = {Location, Key, Input.Limits.TargetHz};
			const GridRenderBudget Seed{16, 1, 8192};
			Check(Store.Save(View, Seed), "unavailable offline compatibility key");
			const auto Expect = [&](calibration::Controls Options, bool Restore) {
				calibration::GridSession Test(Options, Renderer, World.Publisher);
				Check(Test.Active() && Test.Profile().has_value() == Restore, "unexpected cache restore");
				Check(
					Test.Budget() == Options.Limits.ApplyOverrides(Restore ? Seed : GridRenderBudget{}),
					"loaded budget ignored override"
				);
				Test.Finish();
				Check(Store.Read(View) == Seed, "inactive monitor overwrote the profile");
			};
			auto Cold = Input;
			Cold.LocalProfile = false;
			Expect(Cold, false);
			auto Stale = Input;
			Stale.Limits.TargetHz = 120;
			Expect(Stale, false);
			auto Manual = Input;
			Manual.Limits.PageCells = 32;
			Expect(Manual, true);
			Expect(Input, true);
			Check(Store.Clear() && !Store.Read(View), "profile did not reset");
		}

		void Verify(SDLRenderer &Renderer, Scene &World, const std::optional<GridRenderBudget> &Learned) const {
			const auto Data = Store.Read(View);
			if (Data) {
				Check(Data == Learned, "output differs from learned profile");
				calibration::Controls Options;
				Options.Limits.Automatic = Options.LocalProfile = true;
				calibration::GridSession Again(Options, Renderer, World.Publisher);
				Check(Again.Profile() == Data && Again.Budget() == *Data, "saved settings did not reload");
				Check(Store.Clear(), "private profile cleanup");
				const auto Denied = Again.Advance(
					Renderer, World.Publisher, Clock::now(), std::chrono::milliseconds(9), true
				);
				Check(Denied == calibration::Decision::Suspended, "unsafe frame accepted on restart");
				Again.Finish();
				Check(!Store.Read(View), "unsafe shutdown rewrote a cleared profile");
			}
			Check(std::filesystem::is_empty(Store.Folder), "residual calibration files");
			std::cout << "[Grid:Profile] initial=1 savedAndReloaded=" << bool(Data) << std::endl;
		}
	};

	// Qualification only. The absolute timer and memory checks are outside
	// service time. Every case uses the same deadline and cost instrumentation.
	struct CalibrationTrial final {
		using Session = calibration::GridSession;
		static constexpr int Hz = 120, HideAt = 2048;
		std::optional<Session> Observer;
		std::optional<ProfileTrial> Profile;
		std::ofstream Data;
		Clock::time_point First{}, Prior{}, Target{};
		HANDLE Timer = nullptr;
		calibration::Decision Result{};
		std::uint64_t Reads{}, Offers{}, Learned{};
		double ObserverUs{};
		SDLGridFrameCosts Accepted;
		bool Forced{}, Sharing{}, Pinned{}, Withdrawal{}, Revoked{}, SawGap{}, Recovered{};

		explicit CalibrationTrial(std::string_view Mode, SDLRenderer &Renderer, Scene &World) {
			Pinned = Mode == "pinned";
			Withdrawal = Mode == "revoke";
			Sharing = Mode == "share" || Mode == "tight" || Withdrawal || Pinned;
			if (Mode == "local" || Mode == "profile" || Sharing) {
				calibration::Controls Settings;
				Settings.Limits.Automatic = true;
				Settings.Limits.TargetHz = Mode == "tight" ? 120 : 60;
				if (Pinned) Settings.Limits = {true, 60, 32, 2, 32768};
				Settings.Share = Sharing;
				Settings.LocalProfile = Mode == "profile";
				if (Settings.LocalProfile) Profile.emplace(Renderer, World, Settings);
				Observer.emplace(Settings, Renderer, World.Publisher);
				Check(Observer->Active(), "automatic observer unavailable");
			} else if (Mode == "compact" || Mode == "pages" || Mode == "limited") {
				const auto Jobs = Mode == "pages" ? 2u : 1u;
				const auto Bytes = Mode == "compact" ? 16384u : 32768u;
				Observer.emplace(calibration::Controls{.Limits = {false, 60, 16, Jobs, Bytes}}, Renderer, World.Publisher);
			} else
				Check(Mode == "fixed", "unknown calibration mode");
			Data.open("Calibration.csv");
			Check(Data.good(), "missing calibration stream");
			Data << "Frame,Forced,Pressure,Decision,Page,Lod,Shared,ObserverUs,LateMs,EndMs,Rss,Private,Reload,SampleNs,SampleBytes,SampleTriangles,NarrowSaving\n"
				 << std::fixed << std::setprecision(6);
			Timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
			Check(Timer != nullptr, "no high resolution waitable timer");
		}

		~CalibrationTrial() { if (Timer) CloseHandle(Timer); }

		void Pace(int Frame, int Warm, Scene &World, SDLRenderer &Renderer, int Width, int Height) {
			Forced = (Frame >= 384 && Frame < 896) || (Withdrawal && Frame >= 2304 && Frame < 2816);
			if (Withdrawal && Frame == 2432) {
				Observer->RevokeSharing();
				Revoked = true;
			}
			if (Frame == HideAt) {
				// Remove the current visual owners for one extra, unmeasured frame.
				// Re-admission is a natural boundary for an already learned budget.
				const auto Witness = [](const BlockGrid &Grid) {
					const auto &Field = Grid.GetField();
					return std::tuple{Grid.GetConfigurationRevision(), Grid.GetBlockRevision(), Field.GetRevision(),
									  Field.GetGeometryRevision(), blockgrid::Encode(Field)};
				};
				const auto Board = Witness(*World.Board), Quarry = Witness(*World.Quarry);
				World.Board->SetVisible(false);
				World.Quarry->SetVisible(false);
				Renderer.Draw(World.Publish(Width, Height, 0, 0, 1.1f));
				Check(!Renderer.GetFrameCapacity().UploadCapacity, "missing grids left observer active");
				World.Board->SetVisible(true);
				World.Quarry->SetVisible(true);
				const auto Verify = [](const auto &Before, const auto &After) {
					// Both visibility transitions advance configuration and invalidate
					// composite edit tokens. Neither transition can edit field bytes.
					Check(std::get<0>(Before) + 2 == std::get<0>(After) && std::get<1>(Before) != std::get<1>(After) &&
						  std::get<2>(Before) == std::get<2>(After) && std::get<3>(Before) == std::get<3>(After) &&
						  std::get<4>(Before) == std::get<4>(After), "unexpected state across visibility transitions");
				};
				Verify(Board, Witness(*World.Board));
				Verify(Quarry, Witness(*World.Quarry));
				First = Clock::now();
			} else if (Frame == -Warm) First = Clock::now();
			const auto Slot = Frame >= HideAt ? Frame - HideAt : Frame + Warm;
			Target = First + std::chrono::nanoseconds(std::int64_t(Slot) * 1'000'000'000 / Hz);
			const auto Delay = std::chrono::duration_cast<std::chrono::nanoseconds>(Target - Clock::now()).count();
			if (Delay > 0) {
				LARGE_INTEGER Time;
				Time.QuadPart = -(Delay + 99) / 100;
				Check(SetWaitableTimer(Timer, &Time, 0, nullptr, nullptr, FALSE) &&
					  WaitForSingleObject(Timer, 250) == WAIT_OBJECT_0, "pacing failure");
			}
		}

		void Advance(Clock::time_point Start, SDLRenderer &Renderer, Scene &World) {
			// Test instrumentation mirrors the previous frame's latch before the
			// session clears it. Suppress data on every frame it rejects.
			const auto Costs = Renderer.GetGridFrameCosts();
			Result = Observer && Observer->Active()
				? Observer->Advance(Renderer, World.Publisher, Start, Start - Prior, Forced)
				: calibration::Decision::Suspended;
			const auto End = Clock::now();
			ObserverUs = std::chrono::duration<double, std::micro>(End - Start).count();
			Prior = Start;
			Accepted = Result >= calibration::Decision::Sampled ? Costs : SDLGridFrameCosts{};
		}

		void Record(int Frame, Clock::time_point Start, Clock::time_point End) {
			const bool Read = Result >= calibration::Decision::Sampled;
			if (Forced) {
				Check(Result == calibration::Decision::Suspended, "observer ran during forced pressure");
				SawGap = true;
			}
			if (Revoked) Check(Result != calibration::Decision::Offered && Result != calibration::Decision::Dropped,
								"offer attempted after revocation");
			if (Pinned) Check(Observer->Budget() == GridRenderBudget{}, "manual control changed");
			if (Read && SawGap) Recovered = true;
			Reads += Read;
			Offers += Result == calibration::Decision::Offered;
			Learned += Result >= calibration::Decision::Stable;
			PROCESS_MEMORY_COUNTERS_EX Memory{};
			if (Frame % 128 == 0)
				Check(GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&Memory),
										   sizeof(Memory)), "process accounting failed");
			const auto Limits = Observer ? Observer->Budget() : GridRenderBudget{};
			const auto Status = Observer ? Observer->Status() : calibration::PressureState::Unknown;
			Data << Frame << ',' << Forced << ',' << unsigned(Status) << ',' << unsigned(Result) << ','
				 << Limits.PageCells << ',' << Limits.LodPreparations << ',' << Limits.SharedUploadBytes << ','
				 << ObserverUs << ',' << std::chrono::duration<double, std::milli>(Start - Target).count() << ','
				 << std::chrono::duration<double, std::milli>(End - Target).count() << ',' << Memory.WorkingSetSize
				 << ',' << Memory.PrivateUsage << ',' << (Frame == HideAt) << ',' << Accepted.MeshApplication
				 << ',' << Accepted.MeshBytes << ',' << Accepted.CameraTriangles << ',' << Accepted.NarrowBatchSaving << '\n';
		}

		void Finish(SDLRenderer &Renderer, Scene &World) {
			Data.close();
			Check(Data.good() && Offers <= 1, "calibration trace or aggregate budget");
			auto Library = GetModuleHandleW(L"gargantuan_telemetry.dll");
			Check(Sharing || !Library, "unrequested telemetry discovery");
			using ReadFn = telemetry::abi::Status(GARGANTUAN_TELEMETRY_CALL *)(std::uint8_t *, std::uint32_t);
			const auto Symbol = Library ? GetProcAddress(Library, "GargantuanTelemetry_TestReadCalibration") : nullptr;
			ReadFn Read = nullptr;
			if (Symbol) std::memcpy(&Read, &Symbol, sizeof(Read));
			std::array<std::uint8_t, 4> Bytes{};
			if (Read) {
				const auto Code = Read(Bytes.data(), 4);
				if (Offers && !Revoked) Check(Code == telemetry::abi::Ok && Bytes[0] == 1 && Bytes[1] <= 2 && Bytes[2] <= 2 &&
								 Bytes[3] <= 2, "bad aggregate bytes");
				else Check(Code == telemetry::abi::Disabled, "unexpected payload");
			}
			if (Observer) {
				Observer->RevokeSharing();
				if (Read) Check(Read(Bytes.data(), 4) == telemetry::abi::Disabled, "aggregate survived opt-out");
				Observer->Finish();
				if (Profile) Profile->Verify(Renderer, World, Observer->Profile());
			}
			std::cout << "[Grid:Calibration] reads=" << Reads << " stable=" << Learned << " recovered=" << Recovered
					  << " offers=" << Offers << " revoked=" << Revoked << " sink=" << bool(Read) << " mapped=" << bool(Library) << std::endl;
		}
	};
}
