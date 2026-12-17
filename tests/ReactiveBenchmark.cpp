// SPDX-License-Identifier: MPL-2.0
#include "BenchmarkAllocationProbe.hpp"
#include "gargantuan/Engine.hpp"
#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/ModuleScript.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/reactive/ReactiveRuntime.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/services/ProcessService.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <thread>
#include <variant>
#include <lualib.h>
#include <nlohmann/json.hpp>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <Psapi.h>
#endif
#ifndef GARGANTUAN_REACTIVE_FIXTURE_ROOT
#define GARGANTUAN_REACTIVE_FIXTURE_ROOT "tests/fixtures/reactive"
#endif
namespace {
using namespace gargantuan;
using Json = nlohmann::ordered_json;
using Clock = std::chrono::steady_clock;
void Check(bool Condition, const char *Message) {
    if (!Condition) throw std::runtime_error(std::string("[Reactive:Benchmark] ") + Message);
}
std::string Read(const std::filesystem::path &Path) {
    std::ifstream Input(Path);
    Check(static_cast<bool>(Input), "fixture source missing");
    return {std::istreambuf_iterator<char>(Input), std::istreambuf_iterator<char>()};
}
std::uint64_t PrivateBytes() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX Counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&Counters), sizeof(Counters)))
        return Counters.PrivateUsage;
#endif
    return 0;
}
struct Host {
    std::shared_ptr<DataModel> World = std::make_shared<DataModel>();
    HeadlessRenderer Renderer{Vector2(800, 600)};
    Engine Runtime{World, &Renderer};
    std::vector<std::shared_ptr<Script>> Scripts;
    std::vector<std::string> Diagnostics;
    Host() {
        Runtime.ProcessService->Alive=true;
        Runtime.Script->RuntimeDiagnostic = [this](std::string Severity, std::string Message) {
            if (Severity == "Error") Diagnostics.push_back(Message);
        };
    }
    ~Host() { Runtime.Script->RuntimeDiagnostic = {}; }
    std::shared_ptr<Script> Run(std::string Source) {
        auto Value = std::make_shared<Script>();
        Value->SetName("ReactiveBenchmark");
        Value->SetRunContext(Enums::RunContext::Server);
        Value->SetSource(std::move(Source));
        Value->SetParent(World);
        Scripts.push_back(Value);
        Runtime.Script->RunBootstrapScript(Value);
        Check(Value->Status != ScriptStatus::Error, Value->ErrorMessage.c_str());
        return Value;
    }
    bool Flag(const char *Name) const { return World->GetAttributeValue(Name) == WireValue(true); }
    double Number(const std::string &Name) const {
        const auto Value = World->GetAttributeValue(Name);
        Check(Value.has_value(), "numeric metric missing");
        if (const auto Result = std::get_if<double>(&*Value)) return *Result;
        if (const auto Result = std::get_if<int>(&*Value)) return *Result;
        throw std::runtime_error("[Reactive:Benchmark] unexpected numeric metric representation");
    }
    void Wait(const char *Name) {
        const auto Deadline = Clock::now() + std::chrono::seconds(90);
        while (!Flag(Name) && Clock::now() < Deadline) {
            Runtime.Script->Step();
            for (const auto &Value : Scripts)
                Check(Value->Status != ScriptStatus::Error, Value->ErrorMessage.c_str());
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        Check(Flag(Name), "fixture phase timed out");
        Check(Diagnostics.empty(), "runtime diagnostic during benchmark");
    }
    void Collect() { lua_gc(Runtime.Script->L, LUA_GCCOLLECT, 0); lua_gc(Runtime.Script->L, LUA_GCCOLLECT, 0); }
    std::size_t LuaBytes() const { return lua_totalbytes(Runtime.Script->L, -1); }
    void Module(const std::shared_ptr<Instance> &Parent, std::string Name, std::string Source) {
        auto Value = std::make_shared<ModuleScript>();
        Value->SetName(std::move(Name)); Value->SetSource(std::move(Source)); Value->SetParent(Parent);
    }
    void InstallFusion() {
        auto Root = std::make_shared<Folder>(); Root->SetName("FusionReference"); Root->SetParent(World);
        const auto Directory = std::filesystem::path(GARGANTUAN_REACTIVE_FIXTURE_ROOT) / "FusionReference";
        for (const auto &Entry : std::filesystem::recursive_directory_iterator(Directory)) {
            if (Entry.path().extension() != ".luau") continue;
            const auto Relative = Entry.path().lexically_relative(Directory);
            std::shared_ptr<Instance> Parent = Root;
            for (const auto &Part : Relative.parent_path()) {
                auto Child = Parent->FindFirstChild(Part.string(), false);
                if (!Child) {
                    auto FolderValue = std::make_shared<Folder>();
                    FolderValue->SetName(Part.string()); FolderValue->SetParent(Parent); Child = FolderValue;
                }
                Parent = Child;
            }
            Module(Parent, Entry.path().stem().string(), Read(Entry.path()));
        }
    }
};
Json Stats(const std::shared_ptr<ReactiveRuntime> &Runtime) {
    if (!Runtime) return nullptr;
    const auto S = Runtime->GetStatistics();
    return { {"LiveNodes", S.LiveNodes}, {"LiveScopes", S.LiveScopes}, {"Edges", S.Edges},
        {"Pending", S.Pending}, {"EstimatedNativeBytes", S.EstimatedNativeBytes},
        {"NodeCapacity", S.NodeCapacity}, {"ScopeCapacity", S.ScopeCapacity},
        {"LuaReferences", Runtime->GetLuaReferenceCount()}, {"Reads", S.Reads}, {"Writes", S.Writes},
        {"Evaluations", S.Evaluations}, {"EdgeVisits", S.EdgeVisits}, {"Effects", S.Effects} };
}
void Run(const std::string &Lane, unsigned Population) {
    Check(Lane == "Native" || Lane == "Fusion", "lane must be Native or Fusion");
    Check(Population == 100 || Population == 1000 || Population == 10000 || Population == 100000,
          "population must be 100, 1000, 10000 or 100000");
    Host Test;
    Test.InstallFusion(); // Identical installed source tree in both otherwise fresh VMs.
    Test.Module(Test.World, "ReactiveBenchmarkStore", "return {Lane='" + Lane + "',Population=" + std::to_string(Population) + "}");
    // Warm module loading before memory/construction timing; both VM baselines
    // include the pinned Fusion modules, removing asymmetric module compilation.
    Test.Run("require('@game/FusionReference/Adapter')");
    Test.Collect();
    const auto BaseLua = Test.LuaBytes(), BasePrivate = PrivateBytes();
    BenchmarkAllocationProbe::Counts Construction;
    const auto Start = Clock::now();
    {
        BenchmarkAllocationProbe::Scope Allocations(Construction);
        Test.Run(Read(std::filesystem::path(GARGANTUAN_REACTIVE_FIXTURE_ROOT) / "Benchmark.luau"));
        Test.Wait("ReactiveReady");
    }
    const double ConstructionWall = std::chrono::duration<double>(Clock::now()-Start).count();
    Test.Collect();
    const auto RetainedLua = Test.LuaBytes(), RetainedPrivate = PrivateBytes();
    const auto Graph = Test.Runtime.Script->GetExistingReactiveRuntime();
    const auto BeforeIdle = Stats(Graph);
    BenchmarkAllocationProbe::Counts Idle;
    const auto IdleStart = Clock::now();
    {
        BenchmarkAllocationProbe::Scope Allocations(Idle);
        for (int Step = 0; Step < 128; ++Step) Test.Runtime.Script->Step();
    }
    const auto IdleSeconds = std::chrono::duration<double>(Clock::now()-IdleStart).count();
    const auto AfterIdle = Stats(Graph);
    if (Lane == "Native") {
        Check(BeforeIdle == AfterIdle, "inactive graph touched nodes, edges, effects or roots");
        Check(Idle.Calls == 0, "inactive safe-point delivery allocated C++ storage");
    }
    const auto BeforeEngineIdle = Stats(Graph);
    BenchmarkAllocationProbe::Counts EngineIdle;
    const auto EngineIdleStart = Clock::now();
    {
        BenchmarkAllocationProbe::Scope Allocations(EngineIdle);
        for (int Step = 0; Step < 16; ++Step) Test.Runtime.Step();
    }
    const auto EngineIdleSeconds = std::chrono::duration<double>(Clock::now()-EngineIdleStart).count();
    const auto AfterEngineIdle = Stats(Graph);
    if (Lane == "Native") Check(BeforeEngineIdle == AfterEngineIdle,
        "ordinary inactive Engine frames touched the reactive graph");
    Test.Run("game:SetAttribute('ReactiveAction','Measure')");
    Test.Wait("ReactiveMeasured");
    std::vector<double> Samples;
    for (int Trial = 1; Trial <= 7; ++Trial) Samples.push_back(Test.Number("ReactiveSample" + std::to_string(Trial)));
    auto Ordered = Samples; std::sort(Ordered.begin(), Ordered.end());
    const auto MeasuredStats = Stats(Graph);
    // Same compiled peer source and normal safe point in both lanes. This is
    // authored end-to-end delivery latency, including script compilation and
    // dispatch, not an isolated observer-kernel comparison.
    const auto ObserverStart = Clock::now();
    for (int Index = 1; Index <= 32; ++Index) {
        Test.Run("local S=require('@game/ReactiveBenchmarkStore');S.SetObserver(" + std::to_string(Index) + ")");
        Test.Runtime.Script->Step();
    }
    const auto ObserverSeconds = std::chrono::duration<double>(Clock::now()-ObserverStart).count();
    Test.Run("local S=require('@game/ReactiveBenchmarkStore');assert(S.ObserverCalls==32 and S.ObserverChecksum==528);game:SetAttribute('ReactiveObserversPassed',true)");
    Check(Test.Flag("ReactiveObserversPassed"), "fixed observer delivery count or values differ");
    double BatchSeconds = 0;
    if (Lane == "Native") {
        const auto BatchStart = Clock::now();
        Test.Run("local S=require('@game/ReactiveBenchmarkStore');Reactive.Batch(function() for I=33,132 do S.SetObserver(I) end end)");
        Test.Runtime.Script->Step();
        BatchSeconds = std::chrono::duration<double>(Clock::now()-BatchStart).count();
        Test.Run("local S=require('@game/ReactiveBenchmarkStore');assert(S.ObserverCalls==33 and S.ObserverChecksum==660)");
    }
    Test.Run("game:SetAttribute('ReactiveAction','Destroy')");
    Test.Wait("ReactiveDestroyed");
    Test.Collect();
    const auto DestroyedStats = Stats(Graph);
    if (Graph) Check(Graph->GetStatistics().LiveNodes == 0 && Graph->GetStatistics().LiveScopes == 0 &&
                     Graph->GetLuaReferenceCount() == 0, "explicit cleanup retained native graph or Lua roots");
    Json Result = {{"Lane", Lane}, {"Population", Population}, {"ActiveValues", 16}, {"Depth", 32}, {"Width", 32},
        {"CreationLuaSeconds", Test.Number("ReactiveCreationSeconds")}, {"ConstructionWallSeconds", ConstructionWall},
        {"ConstructionCppRequests", Construction.Calls}, {"ConstructionCppRequestedBytes", Construction.Bytes},
        {"BaseLuaBytes", BaseLua}, {"RetainedLuaBytes", RetainedLua},
        {"BaseProcessPrivateBytes", BasePrivate}, {"RetainedProcessPrivateBytes", RetainedPrivate},
        {"IdleSteps", 128}, {"IdleSeconds", IdleSeconds}, {"IdleCppRequests", Idle.Calls}, {"IdleCppRequestedBytes", Idle.Bytes},
        {"EngineIdleSteps", 16}, {"EngineIdleSeconds", EngineIdleSeconds},
        {"EngineIdleCppRequests", EngineIdle.Calls}, {"EngineIdleCppRequestedBytes", EngineIdle.Bytes},
        {"RetainedStats", BeforeIdle}, {"MeasuredStats", MeasuredStats}, {"DestroyedStats", DestroyedStats},
        {"Active500UpdateSeconds", Samples}, {"Active500UpdateMedianSeconds", Ordered[3]},
        {"Churn100ScopesSeconds", Test.Number("ReactiveChurnSeconds")}, {"DestroySeconds", Test.Number("ReactiveDestroySeconds")},
        {"Create256ComputedsSeconds", Test.Number("ReactiveComputedCreationSeconds")},
        {"Register512DependenciesSeconds", Test.Number("ReactiveDependencyRegistrationSeconds")},
        {"Dynamic500ReplacementsSeconds", Test.Number("ReactiveDynamicReplacementSeconds")},
        {"Observer32AuthoredDeliverySeconds", ObserverSeconds}, {"NativeBatch100WritesSeconds", BatchSeconds},
        {"Checksum", Test.Number("ReactiveChecksum")}, {"DestroyedLuaBytes", Test.LuaBytes()}};
    std::cout << "[Reactive:Benchmark] " << Result.dump() << std::endl;
}
}
int main(int Count, char **Arguments) {
    struct SdlCleanup { ~SdlCleanup() { SDL_Quit(); } } Cleanup;
    try {
        Check(Count == 3, "usage: gargantuan_reactive_benchmarks Native|Fusion 100|1000|10000|100000");
        BootstrapNativeRuntimeSchema();
        Run(Arguments[1], static_cast<unsigned>(std::stoul(Arguments[2])));
        return 0;
    } catch (const std::exception &Error) {
        std::cerr << Error.what() << '\n'; return 1;
    }
}
