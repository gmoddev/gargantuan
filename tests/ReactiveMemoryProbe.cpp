// SPDX-License-Identifier: MPL-2.0
#include "BenchmarkAllocationProbe.hpp"
#include "gargantuan/reactive/Graph.hpp"
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <Psapi.h>
#endif
using namespace gargantuan::reactive;
namespace {
struct IdHash {
    std::size_t operator()(NodeId Id) const { return std::hash<std::uint64_t>{}((std::uint64_t(Id.Generation)<<32)|Id.Slot); }
};
struct EmptyAdjacency {
    std::unordered_map<NodeId,std::uint64_t,IdHash> Dependencies;
    std::unordered_set<NodeId,IdHash> Dependents, Candidate;
};
std::uint64_t PrivateBytes() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX C{};
    if (GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&C),sizeof(C))) return C.PrivateUsage;
#endif
    return 0;
}
}
int main(int Count,char **Args) {
    try {
        if (Count!=3) throw std::runtime_error("usage: ReactiveMemoryProbe Values|SharedPayload|Payloads|EmptyAdjacency|Scopes|ComputedCold COUNT");
        const std::string Mode=Args[1]; const auto Population=std::stoul(Args[2]);
        if (!Population || Population>100000) throw std::invalid_argument("probe population outside declared range");
        auto Owner=std::make_unique<Graph>([](const Value &A,const Value &B) { return A==B; });
        auto &G=*Owner;
        const auto Root=G.CreateScope();
        std::vector<Value> Payloads; std::vector<EmptyAdjacency> Containers;
        if (Mode=="Payloads") Payloads.reserve(Population);
        if (Mode=="EmptyAdjacency") Containers.reserve(Population);
        auto Shared=std::make_shared<const int>(1);
        const auto Before=PrivateBytes();
        BenchmarkAllocationProbe::Counts Creation;
        {
            BenchmarkAllocationProbe::Scope Measure(Creation);
            for (unsigned I=0;I<Population;++I) {
                if (Mode=="Values") G.CreateValue(Root,std::make_shared<const int>(I));
                else if (Mode=="SharedPayload") G.CreateValue(Root,Shared);
                else if (Mode=="Payloads") Payloads.push_back(std::make_shared<const int>(I));
                else if (Mode=="EmptyAdjacency") Containers.emplace_back();
                else if (Mode=="Scopes") G.CreateScope(Root);
                else if (Mode=="ComputedCold") G.CreateComputed(Root,[](Graph &,NodeId)->Value { return std::make_shared<const int>(1); });
                else throw std::invalid_argument("unknown probe mode");
            }
        }
        const auto Retained=PrivateBytes(); const auto Stats=G.Stats();
        BenchmarkAllocationProbe::Counts Retirement;
        {
            BenchmarkAllocationProbe::Scope Measure(Retirement);
            G.Destroy(Root); Payloads.clear(); Containers.clear();
        }
        if (G.Stats().LiveNodes || G.Stats().LiveScopes) throw std::runtime_error("native probe ownership did not retire");
        const auto AfterScope=PrivateBytes(); const auto RetiredStats=G.Stats();
        Owner.reset(); std::vector<Value>().swap(Payloads); std::vector<EmptyAdjacency>().swap(Containers);
        std::cout<<"[Reactive:MemoryProbe] {\"Mode\":\""<<Mode<<"\",\"Population\":"<<Population
            <<",\"CreationRequests\":"<<Creation.Calls<<",\"CreationRequestedBytes\":"<<Creation.Bytes
            <<",\"BeforePrivateBytes\":"<<Before<<",\"RetainedPrivateBytes\":"<<Retained
            <<",\"RetiredPrivateBytes\":"<<AfterScope<<",\"OwnerRetiredPrivateBytes\":"<<PrivateBytes()
            <<",\"EstimatedGraphBytes\":"<<Stats.EstimatedNativeBytes<<",\"EstimatedGraphBytesAfterScope\":"<<RetiredStats.EstimatedNativeBytes
            <<",\"NodeCapacityAfterScope\":"<<RetiredStats.NodeCapacity
            <<",\"LiveNodes\":"<<Stats.LiveNodes<<",\"LiveScopes\":"<<Stats.LiveScopes
            <<",\"EmptyAdjacencyObjectSize\":"<<sizeof(EmptyAdjacency)
            <<",\"RetirementRequests\":"<<Retirement.Calls<<",\"RetirementRequestedBytes\":"<<Retirement.Bytes
            <<",\"LiveNodesAfter\":0,\"LiveScopesAfter\":0,\"IncludesLuau\":false}"<<std::endl;
        return 0;
    } catch (const std::exception &E) { std::cerr<<"[Reactive:MemoryProbe] "<<E.what()<<'\n';return 1; }
}
