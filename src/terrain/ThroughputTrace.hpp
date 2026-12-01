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
    Store() {
        const char *File = std::getenv("GARGANTUAN_TERRAIN_TRACE_FILE");
        if (!File || !*File) return;
        std::size_t Capacity = 131'072;
        if (const char *Text = std::getenv("GARGANTUAN_TERRAIN_TRACE_CAPACITY")) {
            const std::string_view Value(Text);
            const auto [End, Error] = std::from_chars(Value.data(), Value.data() + Value.size(), Capacity);
            if (Error != std::errc{} || End != Value.data() + Value.size() || !Capacity || Capacity > 262'144) {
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
        const auto At = Used.fetch_add(1, std::memory_order_relaxed);
        if (At < Records.size()) Records[At] = Value;
    }
};
inline Store &Owner() { static Store Value; return Value; }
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
        Sink = &Collector; PreviousId = WorkId; if (Id) WorkId = Id;
        Value = {Name, Now(), 0, 0, ThreadId(), WorkId, Related, Units, X, Y, Z}; StartedCpu = Cpu();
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
    Collector.Append({Name, Now(), 0, 0, ThreadId(), Id, Related, Units, X, Y, Z});
}
}
#else
namespace gargantuan::terrain::trace {
struct Scope { template<class... T> explicit Scope(T&&...) noexcept {} };
template<class... T> inline void Event(T&&...) noexcept {}
}
#endif
