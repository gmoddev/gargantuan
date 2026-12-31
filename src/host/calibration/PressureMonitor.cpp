// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "host/calibration/PressureMonitor.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cwchar>
#include <string>
#include <thread>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

// Windows types must be declared before the DXGI and PDH headers.
#include <dxgi1_4.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <wrl/client.h>
#endif

namespace gargantuan::calibration {
	namespace {
		constexpr bool Below(double Value, double Limit) noexcept {
			return Value >= 0 && Value < Limit;
		}
		constexpr bool MemoryRoom(const Capacity &Host) noexcept {
			return Below(Host.Memory, 0.80) && Below(Host.Commit, 0.85) && Host.FreeRam >= (4ull << 30);
		}

		// Opening a provider can itself consume the entire poll budget. Recheck
		// before collecting counters and again before accepting the result.
		constexpr bool CurrentPoll(Nanos Start, Nanos Pulse, Nanos Time) noexcept {
			return Pulse && Time >= Pulse && Time - Pulse <= 250'000'000 && Time >= Start &&
				   Time - Start <= 100'000'000;
		}
		static_assert(CurrentPoll(200'000'000, 50'000'000, 300'000'000));
		static_assert(!CurrentPoll(200'000'000, 49'999'999, 300'000'000));
		static_assert(!CurrentPoll(200'000'000, 150'000'000, 300'000'001));
		static_assert(!CurrentPoll(1, 0, 2) && !CurrentPoll(1, 3, 2) && !CurrentPoll(2, 1, 1));

		constexpr bool GpuRoom(double Utilization, double Foreign) noexcept {
			return Below(Utilization, 80) && Below(Foreign, 15);
		}
	}

	PressureState Capacity::SystemPressure() const noexcept {
		if (!Below(Cpu, 70) || !Below(Ready, 3)) return PressureState::Cpu;
		if (!Below(DiskQueue, 0.75) || !Below(DiskBusy, 40)) return PressureState::Disk;
		if (!Below(NetworkBytesPerSecond, 1024 * 1024) || !Below(NetworkQueue, 1)) return PressureState::Network;
		if (!MemoryRoom(*this)) return PressureState::Memory;
		return PressureState::Clear;
	}

	PressureState Capacity::Evaluate() const noexcept {
		if (const auto Busy = SystemPressure(); Busy != PressureState::Clear) return Busy;
		if (!GpuRoom(Gpu, OtherGpu)) return PressureState::Gpu;
		if (!Below(LocalVideo, 0.70) || !Below(SharedVideo, 0.60) || FreeVideo < (512ull << 20))
			return PressureState::Video;
		return PressureState::Clear;
	}

#if defined(_WIN32)
	namespace {
		using Microsoft::WRL::ComPtr;
		using Clock = std::chrono::steady_clock;
		[[nodiscard]] Nanos Now() noexcept {
			return static_cast<Nanos>(
				std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count()
			);
		}

		// WDDM may enumerate different adapters with identical names. Accept only
		// a single node-zero LUID doing actual work for this process. Treat an
		// unknown counter spelling as unavailable. Never retain the process name.
		constexpr std::optional<std::uint64_t> EngineLuid(std::wstring_view Suffix) noexcept {
			if (!Suffix.starts_with(L"_luid_0x") || Suffix.size() < 35 || Suffix.substr(16, 3) != L"_0x" ||
				!Suffix.substr(27).starts_with(L"_phys_0_"))
				return {};
			std::uint64_t Value = 0;
			for (const auto Word : {Suffix.substr(8, 8), Suffix.substr(19, 8)}) {
				for (const auto C : Word) {
					Value <<= 4;
					if (C >= L'0' && C <= L'9')
						Value += C - L'0';
					else if (C >= L'a' && C <= L'f')
						Value += C - L'a' + 10;
					else if (C >= L'A' && C <= L'F')
						Value += C - L'A' + 10;
					else
						return {};
				}
			}
			return Value;
		}
		static_assert(EngineLuid(L"_luid_0x12345678_0x9AbCDef0_phys_0_eng_1") == 0x123456789abcdef0ull);
		static_assert(!EngineLuid(L"_luid_0x12345678_0x9AbCDef0_phys_1_eng_1"));
		static_assert(!EngineLuid(L"_luid_0x12345678_0x9AbCDefG_phys_0_eng_1"));

		[[nodiscard]] bool MatchAdapter(
			std::string_view Name, std::uint64_t Value, ComPtr<IDXGIAdapter3> &Result, SIZE_T &Physical
		) noexcept {
			const LUID Id{static_cast<DWORD>(Value), static_cast<LONG>(Value >> 32)};
			ComPtr<IDXGIFactory4> Factory;
			ComPtr<IDXGIAdapter3> Adapter;
			DXGI_ADAPTER_DESC1 Description{};
			if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&Factory))) ||
				FAILED(Factory->EnumAdapterByLuid(Id, IID_PPV_ARGS(&Adapter))) ||
				FAILED(Adapter->GetDesc1(&Description)) || (Description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) ||
				Description.AdapterLuid.LowPart != Id.LowPart || Description.AdapterLuid.HighPart != Id.HighPart ||
				!Description.DedicatedVideoMemory)
				return false;
			char Text[512]{};
			if (!WideCharToMultiByte(
					CP_UTF8, WC_ERR_INVALID_CHARS, Description.Description, -1, Text, sizeof(Text), nullptr, nullptr
				) ||
				Name != Text)
				return false;
			Physical = Description.DedicatedVideoMemory;
			Result = std::move(Adapter);
			return true;
		}

		[[nodiscard]] bool Known(DWORD Status) noexcept {
			return Status == PDH_CSTATUS_VALID_DATA || Status == PDH_CSTATUS_NEW_DATA;
		}

		[[nodiscard]] PressureState ReadMemory(Capacity &Result) noexcept {
			MEMORYSTATUSEX Memory{sizeof(Memory)};
			if (!GlobalMemoryStatusEx(&Memory) || !Memory.ullTotalPhys || !Memory.ullTotalPageFile)
				return PressureState::Unknown;
			Result.FreeRam = Memory.ullAvailPhys;
			Result.Memory = 1.0 - double(Memory.ullAvailPhys) / double(Memory.ullTotalPhys);
			Result.Commit = 1.0 - double(Memory.ullAvailPageFile) / double(Memory.ullTotalPageFile);
			return MemoryRoom(Result) ? PressureState::Clear : PressureState::Memory;
		}

		// The opt-in worker owns one PDH query and a fixed scratch buffer. Missing,
		// changing, over-capacity or unrecognized counters fail closed for the interval.
		class HostCounters final {
		  public:
			HostCounters() = default;
			HostCounters(const HostCounters &) = delete;
			HostCounters &operator=(const HostCounters &) = delete;
			~HostCounters() {
				if (Query) PdhCloseQuery(Query);
			}

			[[nodiscard]] bool Open(std::string_view Name) {
				Expected = Name;
				if (Name.empty() || Name == "unknown" || PdhOpenQueryW(nullptr, 0, &Query) != ERROR_SUCCESS)
					return false;
				const auto Add = [&](LPCWSTR Path, PDH_HCOUNTER &Counter) {
					return PdhAddEnglishCounterW(Query, Path, 0, &Counter) == ERROR_SUCCESS;
				};
				return Add(L"\\Processor(_Total)\\% Processor Time", Cpu) &&
					   Add(L"\\System\\Processor Queue Length", Ready) &&
					   Add(L"\\PhysicalDisk(_Total)\\Avg. Disk Queue Length", DiskQueue) &&
					   Add(L"\\PhysicalDisk(_Total)\\% Disk Time", DiskBusy) &&
					   Add(L"\\Network Interface(*)\\Bytes Total/sec", Network) &&
					   Add(L"\\Network Interface(*)\\Output Queue Length", NetworkQueue) &&
					   Add(L"\\GPU Engine(*)\\Utilization Percentage", Engines) &&
					   Add(L"\\GPU Adapter Memory(*)\\Dedicated Usage", Dedicated);
			}

			[[nodiscard]] PressureState Read(bool Primed, Capacity &Result) noexcept {
				if (PdhCollectQueryData(Query) != ERROR_SUCCESS) return PressureState::ProviderFailure;
				if (!Primed) return PressureState::Recovering;
				Result.Cpu = Scalar(Cpu);
				Result.Ready = Scalar(Ready);
				Result.DiskQueue = Scalar(DiskQueue);
				Result.DiskBusy = Scalar(DiskBusy);
				Result.NetworkBytesPerSecond = Sum(Network);
				Result.NetworkQueue = Sum(NetworkQueue);
				if (const auto Busy = Result.SystemPressure(); Busy != PressureState::Clear) return Busy;
				Result.Gpu = Sum(Engines, &Result.OtherGpu);
				if (!GpuRoom(Result.Gpu, Result.OtherGpu) || !Adapter) return PressureState::Gpu;
				DXGI_QUERY_VIDEO_MEMORY_INFO Local{}, Shared{};
				if (FAILED(Adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &Local)) ||
					FAILED(Adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &Shared)) ||
					!Local.Budget || !Local.CurrentUsage || !Shared.Budget)
					return PressureState::MissingBudget;
				const auto Limit = std::min<UINT64>(Physical, Local.Budget);
				if (Local.CurrentUsage >= Limit) return PressureState::Video;
				Result.FreeVideo = Limit - Local.CurrentUsage;
				Result.LocalVideo = double(Local.CurrentUsage) / double(Limit);
				Result.SharedVideo = double(Shared.CurrentUsage) / double(Shared.Budget);
				if (Result.LocalVideo >= 0.70 || Result.SharedVideo >= 0.60 || Result.FreeVideo < (512ull << 20))
					return PressureState::Video;
				// Summing all adapters and engines can decline usable capacity but never
				// hides another process behind this process's utilization.
				const auto Used = Sum(Dedicated);
				if (!(Used > 0)) return PressureState::MissingUsage;
				Result.LocalVideo = std::max(Result.LocalVideo, Used / double(Physical));
				Result.FreeVideo = std::min<std::uint64_t>(
					Result.FreeVideo, Used >= double(Physical) ? 0 : static_cast<std::uint64_t>(double(Physical) - Used)
				);
				return Result.Evaluate();
			}

		  private:
			ComPtr<IDXGIAdapter3> Adapter;
			SIZE_T Physical = 0;
			std::string Expected;
			std::optional<std::uint64_t> Bound;
			PDH_HQUERY Query{};
			PDH_HCOUNTER Cpu{}, Ready{}, DiskQueue{}, DiskBusy{}, Network{}, NetworkQueue{}, Engines{}, Dedicated{};
			alignas(PDH_FMT_COUNTERVALUE_ITEM_W) std::array<std::byte, 512 * 1024> Scratch;
			static constexpr DWORD Format = PDH_FMT_DOUBLE | PDH_FMT_NOCAP100;

			[[nodiscard]] static double Scalar(PDH_HCOUNTER Counter) noexcept {
				PDH_FMT_COUNTERVALUE Value{};
				if (PdhGetFormattedCounterValue(Counter, Format, nullptr, &Value) != ERROR_SUCCESS ||
					!Known(Value.CStatus))
					return -1;
				return Value.doubleValue;
			}

			[[nodiscard]] double Sum(PDH_HCOUNTER Counter, double *Other = nullptr) noexcept {
				DWORD Bytes = static_cast<DWORD>(Scratch.size()), Count = 0;
				auto *Items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W *>(Scratch.data());
				if (PdhGetFormattedCounterArrayW(Counter, Format, &Bytes, &Count, Items) != ERROR_SUCCESS || !Count ||
					Count > Scratch.size() / sizeof(*Items))
					return -1;
				double Total = 0, Foreign = 0;
				const auto Self = GetCurrentProcessId();
				std::optional<std::uint64_t> Active;
				for (DWORD I = 0; I < Count; ++I) {
					const auto &Value = Items[I].FmtValue;
					if (!Known(Value.CStatus) || !(Value.doubleValue >= 0)) return -1;
					Total += Value.doubleValue;
					if (!Other) continue;
					const auto *Name = Items[I].szName;
					if (!Name || std::wcsncmp(Name, L"pid_", 4)) return -1;
					wchar_t *End = nullptr;
					const auto Process = std::wcstoul(Name + 4, &End, 10);
					if (End == Name + 4 || *End != L'_') return -1;
					if (Process != Self)
						Foreign += Value.doubleValue;
					else if (Value.doubleValue > 0) {
						const auto Current = EngineLuid(End);
						if (!Current || (Active && Active != Current)) return -1;
						Active = Current;
					}
				}
				if (Other) {
					if (!GpuRoom(Total, Foreign) || !Active || (Bound && Active != Bound)) return -1;
					if (!Bound && !MatchAdapter(Expected, *Active, Adapter, Physical)) return -1;
					Bound = Active;
					*Other = Foreign;
				}
				return Total;
			}
		};
	}
#endif

	struct PressureMonitor::Implementation {
#if defined(_WIN32)
		static_assert(std::atomic<Nanos>::is_always_lock_free && std::atomic<PressureState>::is_always_lock_free);
		std::atomic<Nanos> Heartbeat{}, HealthyAt{};
		std::atomic<PressureState> Last{PressureState::Unknown};
		HANDLE Stopping = nullptr;
		std::thread Worker;
		Nanos LastPulse{};

		~Implementation() {
			Heartbeat.store(0, std::memory_order_release);
			if (Stopping) SetEvent(Stopping);
			if (Worker.joinable()) Worker.join();
			if (Stopping) CloseHandle(Stopping);
		}

		[[nodiscard]] PressureState
		Poll(std::unique_ptr<HostCounters> &Counters, std::string_view Name, bool Primed, Nanos Start) {
			if (!CurrentPoll(Start, Heartbeat.load(std::memory_order_acquire), Start)) return PressureState::NoFrames;
			Capacity Signals;
			if (const auto Status = ReadMemory(Signals); Status != PressureState::Clear) return Status;
			if (!Counters) {
				Counters = std::make_unique<HostCounters>();
				if (!Counters->Open(Name)) return PressureState::Unsupported;
			}
			const auto Current = [&] {
				const auto Witness = Heartbeat.load(std::memory_order_acquire);
				return CurrentPoll(Start, Witness, Now());
			};
			if (!Current()) return PressureState::Slow;
			const auto Status = Counters->Read(Primed, Signals);
			return Current() ? Status : PressureState::Slow;
		}

		void Run(const std::string &Name) noexcept {
			try {
				// Only the disposable sampling worker changes its relative priority.
				if (!SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL)) {
					Last.store(PressureState::Unsupported, std::memory_order_release);
					return;
				}
				std::unique_ptr<HostCounters> Counters;
				bool Primed = false, PreviousSafe = false;
				PressureSchedule Delay;
				while (WaitForSingleObject(Stopping, 1000) == WAIT_TIMEOUT) {
					if (Delay.Skip()) {
						Primed = false;
						continue;
					}
					const auto Start = Now();
					auto Next = Poll(Counters, Name, Primed, Start);
					if (Next == PressureState::Unsupported) break;
					Delay.Record(Next);
					Primed = Next == PressureState::Recovering || Next == PressureState::Clear ||
							 Next == PressureState::Cpu || Next == PressureState::Gpu || Next == PressureState::Disk ||
							 Next == PressureState::Network;
					const bool Safe = Next == PressureState::Clear;
					if (Safe && !PreviousSafe) Next = PressureState::Recovering;
					PreviousSafe = Safe;
					HealthyAt.store(Next == PressureState::Clear ? Start : 0, std::memory_order_release);
					Last.store(Next, std::memory_order_release);
				}
			} catch (...) {
				// An unavailable provider leaves automatic calibration inactive.
			}
			HealthyAt.store(0, std::memory_order_release);
			Last.store(PressureState::Unsupported, std::memory_order_release);
		}
#endif
	};

	PressureMonitor::PressureMonitor() = default;
	PressureMonitor::~PressureMonitor() = default;

	bool PressureMonitor::Start(std::string_view Adapter) noexcept {
#if defined(_WIN32)
		if (State || Adapter.empty() || Adapter.size() > 512) return false;
		try {
			auto Next = std::make_unique<Implementation>();
			Next->Stopping = CreateEventW(nullptr, TRUE, FALSE, nullptr);
			if (!Next->Stopping) return false;
			Next->Worker = std::thread(&Implementation::Run, Next.get(), std::string(Adapter));
			State = std::move(Next);
			return true;
		} catch (...) {
			return false;
		}
#else
		(void)Adapter;
		return false;
#endif
	}

	Pressure PressureMonitor::Check(Nanos Time, bool FrameSafe) noexcept {
#if defined(_WIN32)
		if (!State) return {};
		if (!FrameSafe) {
			if (State->LastPulse) State->Heartbeat.store(0, std::memory_order_release);
			State->LastPulse = 0;
			return {};
		}
		if (!State->LastPulse || Time - State->LastPulse >= 50'000'000) {
			State->Heartbeat.store(Time, std::memory_order_release);
			State->LastPulse = Time;
		}
		return {State->HealthyAt.load(std::memory_order_acquire)};
#else
		(void)Time;
		(void)FrameSafe;
		return {};
#endif
	}

	PressureState PressureMonitor::Status() const noexcept {
#if defined(_WIN32)
		if (State) return State->Last.load(std::memory_order_acquire);
#endif
		return PressureState::Unknown;
	}

	void PressureMonitor::Stop() noexcept {
		State.reset();
	}
}
