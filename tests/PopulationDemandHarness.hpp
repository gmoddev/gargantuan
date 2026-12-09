#pragma once
#include "PopulationEmbodimentHarness.hpp"
#include <thread>

namespace AI2CTest {
using namespace AI2ATest;
inline void InstallDemand(const std::shared_ptr<DataModel> &World) {
    InstallModules(World);
    const auto Assets=World->GetService("ReplicatedStorage")->FindFirstChild("PopulationAssets",false);
    for(const auto *Name:{"PopulationNavigation","PopulationNavigationDemand"}) {
        auto Module=std::make_shared<ModuleScript>();Module->SetName(Name);
        Module->SetSource(ReadFile(std::filesystem::path(AI2A_SOURCE_ROOT)/"assets/runtime"/(std::string(Name)+".luau")));
        Module->SetParent(Assets);
    }
}
inline bool Evaluate(Host &Test,std::string_view Expression) {
    Execute(*Test.Runtime.Script,"Bench.Condition=("+std::string(Expression)+")");
    lua_getglobal(Test.Runtime.Script->L,"Bench");lua_getfield(Test.Runtime.Script->L,-1,"Condition");
    const bool Result=lua_toboolean(Test.Runtime.Script->L,-1)!=0;lua_pop(Test.Runtime.Script->L,2);return Result;
}
inline void Wait(Host &Test,std::string_view Expression,unsigned Maximum=2000) {
    for(unsigned I=0;I<Maximum;++I) {if(Evaluate(Test,Expression)) return;Test.Tick();std::this_thread::yield();}
    throw std::runtime_error("[AI:DemandTest] Timed out: "+std::string(Expression));
}
}
