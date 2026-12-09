// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "terrain/ThroughputTrace.hpp"
#include <fstream>
#include <iterator>
#include <stdexcept>

using namespace gargantuan::terrain;
namespace {
    void Check(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); }
    void Environment(const char *Name, const char *Value) {
#if defined(_WIN32)
        Check(_putenv_s(Name, Value) == 0, "test environment update failed");
#else
        Check(setenv(Name, Value, 1) == 0, "test environment update failed");
#endif
    }
    std::string Read(const std::filesystem::path &Path) {
        std::ifstream Input(Path);
        return {std::istreambuf_iterator<char>(Input), {}};
    }
}
int main() try {
    const auto Path = std::filesystem::current_path() / ("TerrainTrace-" + std::to_string(trace::Now()) + ".jsonl");
    Environment("GARGANTUAN_TERRAIN_TRACE_FILE", "");
    { trace::Store Disabled; Check(Disabled.Records.empty()&&!Disabled.Recording(trace::Now()), "disabled diagnostics allocate no record buffer or permit producer scans"); }
    Environment("GARGANTUAN_TERRAIN_TRACE_FILE", Path.string().c_str());
    for (const auto *Value : {"-1", "3601", "1.5", "nan", "1x", "18446744073709551616"}) {
        Environment("GARGANTUAN_TERRAIN_TRACE_START_SECONDS", Value);
        trace::Store Invalid; Check(Invalid.Records.empty(), "invalid trace start delay must disable allocation");
    }
    Environment("GARGANTUAN_TERRAIN_TRACE_START_SECONDS", "0");
    for (const auto *Value : {"0", "-1", "2097153", "1.5", "nan", "1x", "18446744073709551616"}) {
        Environment("GARGANTUAN_TERRAIN_TRACE_CAPACITY", Value);
        trace::Store Invalid; Check(Invalid.Records.empty(), "invalid or above-ceiling trace capacity is denied");
    }
    Environment("GARGANTUAN_TERRAIN_TRACE_CAPACITY", "1048576");
    { trace::Store LegacyMaximum; Check(LegacyMaximum.Records.size()==1'048'576&&LegacyMaximum.Records.capacity()*sizeof(trace::Entry)<=88u*1024u*1024u,
        "legacy long-journey diagnostic buffer exceeds its explicit bound"); }
    std::filesystem::remove(Path);
    Environment("GARGANTUAN_TERRAIN_TRACE_CAPACITY", "2097152");
    { trace::Store Maximum; Check(Maximum.Records.size()==2'097'152&&Maximum.Records.capacity()*sizeof(trace::Entry)<=176u*1024u*1024u,
        "maximum long-journey diagnostic buffer exceeds its explicit bound"); }
    std::filesystem::remove(Path);
    Environment("GARGANTUAN_TERRAIN_TRACE_CAPACITY", "128");
    {
        trace::Store Collector;
        Check(Collector.StartDelayNs == 0 && Collector.CaptureStart == Collector.Origin,
            "zero/default start retains immediate capture");
        std::vector<std::jthread> Workers;
        for (unsigned I = 0; I < 8; ++I) Workers.emplace_back([&Collector, I] {
            for (unsigned J = 0; J < 1000; ++J)
                Collector.Append({"Worker", trace::Now(), 0, 0, trace::ThreadId(), I + 1, J});
        });
        Workers.clear(); // Join every producer before export or inspection.
        Check(Collector.Records.size() == 128 && Collector.Used == 8000, "parallel producers remain bounded and count drops");
        for (const auto &Record : Collector.Records)
            Check(Record.Name && Record.Thread && Record.Id > 0 && Record.Id <= 8 && Record.Related < 1000,
                "retained records are fully initialized after join");
    }
    const auto Output = Read(Path);
    Check(Output.contains("\"records\":128,\"dropped\":7872") && Output.contains("\"name\":\"Worker\""),
        "retirement exports bounded structured records and drop count");
    { trace::Store Existing; Existing.Append({"RefuseOverwrite", trace::Now()}); }
    Check(Read(Path) == Output, "an existing diagnostic file is never overwritten");
    std::filesystem::remove(Path);
    Environment("GARGANTUAN_TERRAIN_TRACE_START_SECONDS", "180");
    Environment("GARGANTUAN_TERRAIN_TRACE_CAPACITY", "2");
    std::uint64_t DelayedOrigin{}, DelayedStart{};
    {
        trace::Store Delayed; DelayedOrigin = Delayed.Origin; DelayedStart = Delayed.CaptureStart;
        Check(Delayed.StartDelayNs == 180'000'000'000 && DelayedStart - DelayedOrigin == Delayed.StartDelayNs,
            "start delay uses monotonic owner origin");
        Check(!Delayed.Recording(DelayedStart-1)&&Delayed.Recording(DelayedStart),
            "producer scans start only at the inclusive recording window");
        // Synthetic timestamps exercise the exact inclusive boundary without
        // sleeping or depending on native test scheduling.
        for (unsigned I = 0; I < 8000; ++I) Delayed.Append({"BeforeWindow", DelayedStart - 1});
        Check(Delayed.Used == 0, "pre-window traffic neither fills buffer nor counts as dropped");
        Delayed.Append({"AtWindow", DelayedStart});
        Delayed.Append({"AfterWindow", DelayedStart + 1});
        Check(!Delayed.Recording(DelayedStart+2),"full buffer stops optional producer scans without changing Append drop accounting");
        Delayed.Append({"WindowOverflow", DelayedStart + 2});
        Check(Delayed.Used == 3 && Delayed.Records[0].Start == DelayedStart &&
            Delayed.Records[1].Start == DelayedStart + 1, "window opens inclusively and retains original timestamp");
    }
    const auto DelayedOutput = Read(Path);
    Check(DelayedOutput.contains("\"records\":2,\"dropped\":1") &&
        DelayedOutput.contains("\"start_delay_ns\":180000000000") &&
        DelayedOutput.contains("\"origin_ns\":" + std::to_string(DelayedOrigin)) &&
        DelayedOutput.contains("\"capture_start_ns\":" + std::to_string(DelayedStart)) &&
        DelayedOutput.contains("\"capture_end_ns\":") && !DelayedOutput.contains("BeforeWindow"),
        "export identifies delayed window and excludes pre-window traffic from overflow count");
    std::filesystem::remove(Path);
    Environment("GARGANTUAN_TERRAIN_TRACE_START_SECONDS", "3600");
    { trace::Store MaximumDelay; Check(MaximumDelay.StartDelayNs == 3'600'000'000'000 &&
        MaximumDelay.Records.size() == 2, "maximum bounded delay preserves fixed buffer capacity"); }
    std::filesystem::remove(Path);
    Environment("GARGANTUAN_TERRAIN_TRACE_FILE", "");
    Environment("GARGANTUAN_TERRAIN_TRACE_CAPACITY", "");
    Environment("GARGANTUAN_TERRAIN_TRACE_START_SECONDS", "");
    std::cout << "[Terrain:ThroughputTraceTests] Passed\n";
    return 0;
} catch (const std::exception &Error) {
    std::cerr << "[Terrain:ThroughputTraceTests] " << Error.what() << '\n';
    return 1;
}
