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
    { trace::Store Disabled; Check(Disabled.Records.empty(), "disabled diagnostics allocate no record buffer"); }
    Environment("GARGANTUAN_TERRAIN_TRACE_FILE", Path.string().c_str());
    Environment("GARGANTUAN_TERRAIN_TRACE_CAPACITY", "262145");
    { trace::Store Invalid; Check(Invalid.Records.empty(), "capacity above ceiling is denied"); }
    Environment("GARGANTUAN_TERRAIN_TRACE_CAPACITY", "128");
    {
        trace::Store Collector;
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
    Environment("GARGANTUAN_TERRAIN_TRACE_FILE", "");
    Environment("GARGANTUAN_TERRAIN_TRACE_CAPACITY", "");
    std::cout << "[Terrain:ThroughputTraceTests] Passed\n";
    return 0;
} catch (const std::exception &Error) {
    std::cerr << "[Terrain:ThroughputTraceTests] " << Error.what() << '\n';
    return 1;
}
