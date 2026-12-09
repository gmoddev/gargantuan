// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

// Bounded opt-in diagnostics. No timing value participates in admission,
// authority, ordering or cancellation. The process exports after owners join
// their workers. GPU submission spans measure CPU work, never device execution.
#if defined(GARGANTUAN_WORK_TRACE)
#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#include <string_view>
#include <system_error>
#include <vector>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#ifdef GetClassName
#undef GetClassName
#endif
#elif defined(__linux__)
#include <sys/syscall.h>
#include <unistd.h>
#include <time.h>
#endif

namespace gargantuan::terrain::trace {
inline std::uint64_t Now() noexcept {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
inline std::uint64_t ThreadId() noexcept {
#if defined(_WIN32)
    return GetCurrentThreadId();
#elif defined(__linux__)
    return static_cast<std::uint64_t>(syscall(SYS_gettid));
#else
    return std::hash<std::thread::id>{}(std::this_thread::get_id());
#endif
}
inline std::uint64_t Cpu() noexcept {
#if defined(_WIN32)
    FILETIME Created{}, Exited{}, Kernel{}, User{};
    if (!GetThreadTimes(GetCurrentThread(), &Created, &Exited, &Kernel, &User)) return 0;
    return ((static_cast<std::uint64_t>(Kernel.dwHighDateTime) << 32) + Kernel.dwLowDateTime +
        (static_cast<std::uint64_t>(User.dwHighDateTime) << 32) + User.dwLowDateTime) * 100;
#elif defined(__linux__)
    timespec Time{}; if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &Time)) return 0;
    return static_cast<std::uint64_t>(Time.tv_sec) * 1'000'000'000 + Time.tv_nsec;
#else
    return 0;
#endif
}
struct Entry {
    const char *Name{};
    std::uint64_t Start{}, Elapsed{}, CpuTime{}, Thread{}, Id{}, Related{}, Units{};
    std::int64_t X{}, Y{}, Z{};
};
class Store final {
public:
    std::filesystem::path Path;
    std::vector<Entry> Records;
    std::atomic<std::size_t> Used{};
    const std::uint64_t Origin = Now();
    std::uint64_t StartDelayNs{}, CaptureStart = Origin;
    Store() {
        const char *File = std::getenv("GARGANTUAN_TERRAIN_TRACE_FILE");
        if (!File || !*File) return;
        if (const char *Text = std::getenv("GARGANTUAN_TERRAIN_TRACE_START_SECONDS"); Text && *Text) {
            const std::string_view Value(Text); std::uint64_t Seconds{};
            const auto [End, Error] = std::from_chars(Value.data(), Value.data() + Value.size(), Seconds);
            if (Error != std::errc{} || End != Value.data() + Value.size() || Seconds > 3600) {
                std::cerr << "[Terrain:Trace] Invalid bounded trace start delay\n"; return;
            }
            StartDelayNs = Seconds * 1'000'000'000; CaptureStart = Origin + StartDelayNs;
        }
        std::size_t Capacity = 131'072;
        if (const char *Text = std::getenv("GARGANTUAN_TERRAIN_TRACE_CAPACITY")) {
            const std::string_view Value(Text);
            const auto [End, Error] = std::from_chars(Value.data(), Value.data() + Value.size(), Capacity);
            // Trusted opt-in native diagnostics can retain a complete four-case
            // convergence witness. Default131072 is unchanged; the explicit
            // ceiling remains finite (2Mi entries,176MiB with88byte Entry).
            if (Error != std::errc{} || End != Value.data() + Value.size() || !Capacity || Capacity > 2'097'152) {
                std::cerr << "[Terrain:Trace] Invalid bounded trace capacity\n"; return;
            }
        }
        try { Path = File; Records.resize(Capacity); }
        catch (...) { Records.clear(); std::cerr << "[Terrain:Trace] Diagnostic allocation unavailable\n"; }
    }
    ~Store() {
        if (Records.empty()) return;
        try {
            std::ofstream Out(Path, std::ios::out | std::ios::binary | std::ios::noreplace);
            if (!Out) { std::cerr << "[Terrain:Trace] Diagnostic output unavailable\n"; return; }
            const auto Total = Used.load(std::memory_order_acquire), Count = std::min(Total, Records.size());
            Out << "{\"schema\":\"TerrainThroughput1\",\"origin_ns\":" << Origin
                << ",\"records\":" << Count << ",\"dropped\":" << Total - Count
                << ",\"start_delay_ns\":" << StartDelayNs << ",\"capture_start_ns\":" << CaptureStart
                << ",\"capture_end_ns\":" << Now()
                << ",\"buffer_bytes\":" << Records.capacity() * sizeof(Entry) << "}\n";
            for (std::size_t I = 0; I < Count; ++I) {
                const auto &E = Records[I];
                Out << "{\"name\":\"" << E.Name << "\",\"at_ns\":" << E.Start - std::min(E.Start, Origin)
                    << ",\"elapsed_ns\":" << E.Elapsed << ",\"cpu_ns\":" << E.CpuTime
                    << ",\"thread\":" << E.Thread << ",\"id\":" << E.Id << ",\"related\":" << E.Related
                    << ",\"units\":" << E.Units << ",\"x\":" << E.X << ",\"y\":" << E.Y << ",\"z\":" << E.Z << "}\n";
            }
        } catch (...) { std::cerr << "[Terrain:Trace] Diagnostic export failed\n"; }
    }
    void Append(Entry Value) noexcept {
        // Selection uses the span's start: a pre-window span is omitted in
        // full, even when it completes after the window opens. No drop charge.
        if (Value.Start < CaptureStart) return;
        const auto At = Used.fetch_add(1, std::memory_order_relaxed);
        if (At < Records.size()) Records[At] = Value;
    }
    [[nodiscard]] bool Recording(std::uint64_t At) const noexcept {
        return !Records.empty() && At >= CaptureStart && Used.load(std::memory_order_relaxed) < Records.size();
    }
};
inline Store &Owner() { static Store Value; return Value; }
[[nodiscard]] inline bool Recording() { auto &Collector = Owner(); return !Collector.Records.empty() && Collector.Recording(Now()); }
inline thread_local std::uint64_t WorkId{};
class Scope final {
    Store *Sink{};
    Entry Value;
    std::uint64_t StartedCpu{};
    std::uint64_t PreviousId{};
public:
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;
    Scope(const char *Name, std::uint64_t Id = 0, std::uint64_t Related = 0,
        std::int64_t X = 0, std::int64_t Y = 0, std::int64_t Z = 0, std::uint64_t Units = 0) {
        auto &Collector = Owner(); if (Collector.Records.empty()) return;
        const auto Started = Now(); if (Started < Collector.CaptureStart) return;
        Sink = &Collector; PreviousId = WorkId; if (Id) WorkId = Id;
        Value = {Name, Started, 0, 0, ThreadId(), WorkId, Related, Units, X, Y, Z}; StartedCpu = Cpu();
    }
    ~Scope() {
        if (!Sink) return;
        Value.Elapsed = Now() - Value.Start; const auto End = Cpu();
        Value.CpuTime = End >= StartedCpu ? End - StartedCpu : 0; Sink->Append(Value); WorkId = PreviousId;
    }
};
inline void Event(const char *Name, std::uint64_t Id, std::uint64_t Related = 0,
    std::int64_t X = 0, std::int64_t Y = 0, std::int64_t Z = 0, std::uint64_t Units = 0) {
    auto &Collector = Owner(); if (Collector.Records.empty()) return;
    const auto Started = Now(); if (Started < Collector.CaptureStart) return;
    Collector.Append({Name, Started, 0, 0, ThreadId(), Id, Related, Units, X, Y, Z});
}
}
#else
namespace gargantuan::terrain::trace {
[[nodiscard]] inline bool Recording() noexcept { return false; }
struct Scope { template<class... T> explicit Scope(T&&...) noexcept {} };
template<class... T> inline void Event(T&&...) noexcept {}
}
#endif
