// Test-only framing seam. No generator, source authority, VM or new owner.
// The parent fixture retains the native request/token/issuer on Main, submits
// Input to the existing frozen SourceCompute program and uses Payload only
// while the corresponding ComputeResult remains alive. Framing only; the calling native fixture owns execution.
#pragma once
#include "terrain/SourceResidency.hpp"
#include "gargantuan/scripting/ComputeRuntime.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>
#include <string_view>

namespace gargantuan::terrain::test {
    struct ConvergenceSourceInput {
        std::vector<std::uint8_t> Bytes;
        bool Exterior{};
        std::size_t PayloadBytes{};
    };
    inline void RequireConvergenceSource(bool Good,const char*Message){
        if(!Good)throw std::runtime_error(Message);
    }
    inline void WriteConvergenceSource(std::vector<std::uint8_t>&Bytes,std::size_t At,std::uint64_t Value,unsigned Count){
        for(unsigned N=0;N<Count;++N)Bytes.at(At+N)=std::uint8_t(Value>>(8*N));
    }
    inline std::uint32_t ReadConvergenceSource(std::span<const std::uint8_t>Bytes,std::size_t At){
        RequireConvergenceSource(At<=Bytes.size()&&Bytes.size()-At>=4,"short convergence numerical frame");
        return std::uint32_t(Bytes[At])|(std::uint32_t(Bytes[At+1])<<8)|
            (std::uint32_t(Bytes[At+2])<<16)|(std::uint32_t(Bytes[At+3])<<24);
    }
    inline double ReadConvergenceDouble(std::span<const std::uint8_t>Bytes,std::size_t At){
        return std::bit_cast<double>(std::uint64_t(ReadConvergenceSource(Bytes,At))|
            (std::uint64_t(ReadConvergenceSource(Bytes,At+4))<<32));
    }
    inline ConvergenceSourceInput EncodeConvergenceSource(const SourceGenerationRequest&Request,std::string_view Seed){
        RequireConvergenceSource(Seed.size()<=128&&Request.Level<=6&&Request.Stride==(1u<<Request.Level),
            "unsupported convergence numerical seed/lattice");
        if(Request.Exterior){
            RequireConvergenceSource(Request.Visual&&Request.SamplesPerAxis==35&&Request.Exterior->Key.Level==Request.Level,
                "exterior native request does not match numerical lattice");
            // Reuse the PUBLIC native GEH1 encoder for the exact header. This
            // temporary body is discarded, never completed as source geometry.
            ExteriorHeightPayload HeaderOnly;
            for(auto&Node:HeaderOnly.Nodes)Node={2,1};
            auto Encoded=EncodeExteriorHeight(*Request.Exterior,HeaderOnly);
            RequireConvergenceSource(bool(Encoded),"native exterior header encoding denied");
            Encoded->resize(160+Seed.size());
            WriteConvergenceSource(*Encoded,156,Seed.size(),4);
            std::copy(Seed.begin(),Seed.end(),Encoded->begin()+160);
            return {std::move(*Encoded),true,ExteriorHeightFrameBytes};
        }
        RequireConvergenceSource(Request.SamplesPerAxis==(Request.Visual?35u:32u),"invalid native volume lattice");
        std::vector<std::uint8_t>Bytes(72+Seed.size());
        WriteConvergenceSource(Bytes,0,1,4);WriteConvergenceSource(Bytes,4,Seed.size(),4);
        WriteConvergenceSource(Bytes,8,unsigned(Request.Visual),4);WriteConvergenceSource(Bytes,12,Request.Level,4);
        WriteConvergenceSource(Bytes,16,Request.Stride,4);WriteConvergenceSource(Bytes,20,Request.SamplesPerAxis,4);
        const auto&A=Request.Bounds.Min;const auto&B=Request.Bounds.MaxExclusive;
        const std::array<std::int64_t,6>Coordinates{A.X,A.Y,A.Z,B.X,B.Y,B.Z};
        for(std::size_t N=0;N<Coordinates.size();++N){
            const auto Value=double(Coordinates[N]);
            RequireConvergenceSource(std::abs(Value)<9007199254740992.,"inexact numerical source coordinate");
            WriteConvergenceSource(Bytes,24+8*N,std::bit_cast<std::uint64_t>(Value),8);
        }
        std::copy(Seed.begin(),Seed.end(),Bytes.begin()+72);
        return {std::move(Bytes),false,std::size_t(Request.SamplesPerAxis)*Request.SamplesPerAxis*Request.SamplesPerAxis*6};
    }
    inline std::span<const std::uint8_t> ConvergenceSourcePayload(const ConvergenceSourceInput&Input,
        const ComputeResult&Result,std::string_view ProgramIdentity){
        RequireConvergenceSource(Result.Status==ComputeStatus::Ok&&Result.Buffer&&Result.ProgramIdentity==ProgramIdentity,
            "isolated source failed or snapshot identity changed");
        const auto Bytes=std::span<const std::uint8_t>(*Result.Buffer);
        if(Input.Exterior){
            RequireConvergenceSource(Bytes.size()==ExteriorHeightFrameBytes&&
                std::equal(Input.Bytes.begin(),Input.Bytes.begin()+140,Bytes.begin())&&
                std::equal(Input.Bytes.begin()+148,Input.Bytes.begin()+156,Bytes.begin()+148),
                "exterior result belongs to a different native request");
            const auto Error=ReadConvergenceDouble(Bytes,140);
            RequireConvergenceSource(std::isfinite(Error)&&Error>=0&&
                Error<=std::min(44.,1.04*double(1u<<ReadConvergenceSource(Input.Bytes,8))),"invalid numerical graph bound");
            return Bytes; // Native Complete independently validates all GEH1 nodes/cells/bindings.
        }
        RequireConvergenceSource(Bytes.size()==16+Input.PayloadBytes+18*8&&ReadConvergenceSource(Bytes,0)==1&&
            ReadConvergenceSource(Bytes,4)==Input.PayloadBytes&&ReadConvergenceSource(Bytes,8)==18,
            "volume numerical result framing changed");
        for(std::size_t N=0;N<18;++N){const auto Value=ReadConvergenceDouble(Bytes,16+Input.PayloadBytes+8*N);
            RequireConvergenceSource(std::isfinite(Value)&&Value>=0&&Value<9007199254740992.,"invalid numerical execution statistic");}
        // Stats/count are execution history, never immutable baseline payload.
        return Bytes.subspan(16,Input.PayloadBytes);
    }
}
