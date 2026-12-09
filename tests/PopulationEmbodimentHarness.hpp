#pragma once
#if defined(_WIN32) && !defined(NOMINMAX)
#define NOMINMAX
#endif
#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/ModuleScript.hpp"
#include "gargantuan/population/PopulationBindings.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#if defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#undef CreateDirectory
#undef min
#undef max
#endif

namespace AI2ATest {
using namespace gargantuan;
using Clock = std::chrono::steady_clock;
using Json = nlohmann::json;
inline void Require(bool Condition, const char *Message) { if (!Condition) throw std::runtime_error(Message); }
inline void DisableErrorDialogs() {
#if defined(_WIN32)
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
}
inline std::string ReadFile(const std::filesystem::path &Path) {
	std::ifstream Input(Path, std::ios::binary); Require(Input.good(), "[AI:EmbodimentTest] Missing source fixture");
	return std::string(std::istreambuf_iterator<char>(Input), {});
}
inline void Execute(ScriptEngine &Runtime, std::string_view Source) {
	ScriptSecurityScope Scope(ScriptSecurityContext::ServerRuntime());
	auto Options=Runtime.CompileOptions; Options.debugLevel=1;
	std::size_t Size = 0; auto *Bytes = luau_compile(Source.data(), Source.size(), &Options, &Size);
	Require(Bytes != nullptr, "[AI:EmbodimentTest] Bytecode allocation failed");
	// Require's ordinary path resolver must identify an actual live requiring
	// context, even for this native-owned test chunk. Use the real DataModel path.
	const auto ChunkName = Runtime.DataModel->GetFullName();
	const auto Loaded = luau_load(Runtime.L, ChunkName.c_str(), Bytes, Size, 0); std::free(Bytes);
	const auto Result = Loaded == LUA_OK ? CallGameplay(Runtime.L, 0, 0) : Loaded;
	if (Result != LUA_OK) { const auto *Error = lua_tostring(Runtime.L, -1);
		throw std::runtime_error(std::string(Error ? Error : "[AI:EmbodimentTest] Lua failure")+"\n[AI:FailedFixtureChunk]\n"+std::string(Source)); }
}
inline void InstallModules(const std::shared_ptr<DataModel> &World) {
	auto Assets = std::make_shared<Folder>(); Assets->SetName("PopulationAssets"); Assets->SetParent(World->GetService("ReplicatedStorage"));
	for (const auto *Name : {"PopulationLocomotion", "PopulationEmbodimentPolicy"}) {
		auto Module = std::make_shared<ModuleScript>(); Module->SetName(Name);
		Module->SetSource(ReadFile(std::filesystem::path(AI2A_SOURCE_ROOT) / "assets" / "runtime" / (std::string(Name) + ".luau")));
		Module->SetParent(Assets);
	}
}
inline std::uint64_t PrivateBytes() {
#if defined(_WIN32)
	PROCESS_MEMORY_COUNTERS_EX Info{}; Info.cb = sizeof(Info);
	if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&Info), sizeof(Info))) return Info.PrivateUsage;
#endif
	return 0;
}
inline double Number(lua_State *L, const char *Field) {
	lua_getglobal(L, "Bench"); lua_getfield(L, -1, Field); const auto Value = lua_tonumber(L, -1); lua_pop(L, 2); return Value;
}
inline std::vector<double> Array(lua_State *L, const char *Field) {
	lua_getglobal(L, "Bench"); lua_getfield(L, -1, Field); std::vector<double> Result;
	const auto Count = lua_objlen(L, -1); Result.reserve(Count);
	for (int Index = 1; Index <= Count; ++Index) { lua_rawgeti(L, -1, Index); Result.push_back(lua_tonumber(L, -1)); lua_pop(L, 1); }
	lua_pop(L, 2); return Result;
}
inline Json Distribution(std::vector<double> Values) {
	if (Values.empty()) return {{"Count", 0}};
	std::sort(Values.begin(), Values.end()); const auto At = [&](double Fraction) { return Values[static_cast<std::size_t>(Fraction * (Values.size() - 1))]; };
	return {{"Count", Values.size()}, {"Min", Values.front()}, {"P50", At(.5)}, {"P95", At(.95)}, {"P99", At(.99)}, {"Max", Values.back()},
		{"Mean", std::accumulate(Values.begin(), Values.end(), 0.0) / Values.size()}};
}
struct Host {
	std::shared_ptr<DataModel> World;
	HeadlessRenderer Renderer;
	unsigned Errors = 0;
	Engine Runtime;
	Clock::time_point SimulationClock;
	explicit Host(std::shared_ptr<DataModel> Input = std::make_shared<DataModel>()) : World(std::move(Input)), Renderer(Vector2(32, 32)),
		Runtime(World, &Renderer, [&](std::string Code, std::string Message) {
			if (Code == "Error") { ++Errors; std::cerr << "[AI:EmbodimentTest] " << Message << '\n'; }
			else if (Code=="Information") std::cout<<Message<<'\n';
		}, {.AudioEnabled = false, .Mode = RuntimeMode::NetworkServer}), SimulationClock(Clock::now()) {
		Runtime.ProcessService->Alive = true; Runtime.SetDevelopmentClock([&] { return SimulationClock; });
		Runtime.Script->GameplayExecutionBudget = std::chrono::seconds(10);
	}
	void Tick(unsigned Count = 1) {
		for (unsigned Index = 0; Index < Count; ++Index) { SimulationClock += std::chrono::nanoseconds(16666667); Runtime.Step(); }
	}
	void Stop() { Runtime.Destroy(); World->Destroy(); Renderer.Destroy(); }
};
}
