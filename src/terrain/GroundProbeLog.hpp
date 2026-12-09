// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "terrain/ThroughputTrace.hpp"
#if defined(GARGANTUAN_WORK_TRACE)
#include <array>
namespace gargantuan::terrain {
    // Independent small diagnostic channel: full-route sparse samples must not
    // depend on the detailed trace's intentionally late capture window. Main
    // only, fixed capacity, no source/render pins, no background work or service
    // decisions. Owner is a process-local diagnostic ordinal, never world ID.
    class GroundProbeLog final {
        struct Record {trace::Entry Value;std::uint64_t Owner{};};
        std::array<Record,4096> Records{};
        std::size_t Count{},Dropped{};
        std::uint64_t Sequence{};
        const std::uint64_t Origin;
        const std::filesystem::path Path;
    public:
        GroundProbeLog(std::uint64_t Origin,std::filesystem::path Path):Origin(Origin),Path(std::move(Path)){}
        ~GroundProbeLog(){
            try{
                std::ofstream Out(Path,std::ios::out|std::ios::binary|std::ios::noreplace);if(!Out)return;
                Out<<"{\"schema\":\"TerrainGroundSupport1\",\"origin_ns\":"<<Origin<<",\"records\":"<<Count
                    <<",\"dropped\":"<<Dropped<<",\"buffer_bytes\":"<<sizeof(Records)<<"}\n";
                for(std::size_t N=0;N<Count;++N){const auto&R=Records[N];const auto&E=R.Value;
                    Out<<"{\"name\":\""<<E.Name<<"\",\"at_ns\":"<<E.Start-std::min(E.Start,Origin)
                        <<",\"elapsed_ns\":"<<E.Elapsed<<",\"cpu_ns\":"<<E.CpuTime<<",\"thread\":"<<E.Thread
                        <<",\"owner\":"<<R.Owner<<",\"id\":"<<E.Id<<",\"related\":"<<E.Related<<",\"units\":"<<E.Units
                        <<",\"x\":"<<E.X<<",\"y\":"<<E.Y<<",\"z\":"<<E.Z<<"}\n";
                }
            }catch(...){} // diagnostic failure cannot mutate gameplay or pop UI
        }
        std::uint64_t NewOwner()noexcept{return Sequence==UINT64_MAX?0:++Sequence;}
        void Append(std::uint64_t Owner,trace::Entry Value)noexcept{
            if(Count==Records.size()){++Dropped;return;}Records[Count++]={Value,Owner};
        }
        std::size_t GetCount()const noexcept{return Count;}
        std::size_t GetDropped()const noexcept{return Dropped;}
        static GroundProbeLog&Get(){
            const auto&Parent=trace::Owner();
            static GroundProbeLog Log(Parent.Origin,std::filesystem::path(Parent.Path.string()+".Ground.jsonl"));return Log;
        }
    };
}
#endif
