// Test-only Actual107 numerical snapshot constructor. Call BEFORE CreatePool.
// No VM, worker, source token or new owner is created here. Verified snapshot input; the calling native fixture owns execution.
#pragma once
#include "gargantuan/assets/AssetTypes.hpp"
#include "gargantuan/scripting/ComputeRuntime.hpp"
#include "gargantuan/scripting/RuntimeScriptCode.hpp"
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace gargantuan::terrain::test {
    inline ComputeProgram BuildActualConvergenceProgram(const std::filesystem::path&SnapshotRoot,bool BaseReuse=false,bool Optimized=false){
        struct Pin {const char*Path;const char*SHA256;};
        // Lexicographic module order. Hashes are exact saved Actual107 bytes,
        // including Config Workers4/Depth4; no normalization is performed.
        constexpr std::array<Pin,10>Pins{{
            {"Infinite/Config","b967a5943ed9dd1fc218ff6f6c3a1bb41bb3e58d643efa72e41bcd073512e681"},
            {"Infinite/ExteriorHeightCodec","491bdd87398866d6e74ca68d734ec18e3afac4d1081e408757cb06b95dc95dcd"},
            {"Infinite/ExteriorHeightComputeCodec","55ae418ccb061870ce1fbca26da7d43a47d0c950d0c52b93b49a57ab106d6c92"},
            {"Infinite/ExteriorHeightSampler","70439fd18f79c1bafa082cdeedc6c07c2aaf4b2c6485f18310ab139c5d6270af"},
            {"Infinite/Geography","5924092912a9f8645e3b7535aaccae8676df9c0e0ceb1322d1a3fd01f13b6374"},
            {"Infinite/SourceCompute","c8d8ecd84158e16927fc11eb64cf65761aa8cf29caea4a18a8a57dbcd34b19ea"},
            {"Infinite/SourceComputeCodec","ca6f31591430670f7bed6b65587a30b481b8d56ad209b05bd098c834e17ca7f4"},
            {"Infinite/SourceSampler","965be9e1ede2edcb096d3a46458c2e1108a9051c85ab92e30973fa9068bc9c39"},
            {"Infinite/VisualColumnCache","cad4ffd3f98f577e6f4bd4de6b03f9b689ffd8cc3c945ed79ec9e499c9666e71"},
            {"WorldV2/Noise","baa42a47b93989f8500668397edd3adb74b0b851a501f1e932662c4d31a9584f"}
        }};
        // One separately measured, complete profile: exactly --!optimize 2 LF
        // plus each BaseReuse module. No arbitrary source alternatives.
        constexpr std::array<const char*,10>OptimizedPins{{
            "7ed4d7812254e6d5f14cfc1ca3ec23a69171885913b3747bfb46783560ceb173",
            "0ae30eab6c4bc0305074c0785d30155ba3d9b483a01fd177cd88709051b92232",
            "e46567c1930c1291716545b0f892fc7811c5719ae3da1ba5036d38dd33a2e220",
            "e5f24a823d66182428f4fbc6a66402ed202d5780451e581969db200fa4af7142",
            "f759479aa1e9c98fb0dc0445a51d627fc1c5378d0e2eefdccf8bafd128180ef1",
            "0d8b0cdb0e44c73b7d6f04f5cdd776a7b75238fe1f1586ee68ce466d11f6b394",
            "e161f6fd0dc0f20d888db7215127865416c862eca513757c83ad8a563dc667b7",
            "ccc22f415821c923f4b0bf2b121f8239a25b44caedb18d3115365359be84bb64",
            "0784ceeb5c415f6a0aefc99c7267553f172293af9fb076d557f5bf68b8a64455",
            "f430086cef4576befa38809ee417bb2a375cae7f8a05931504222be804c47e2f"
        }};
        const auto RequireActualSource=[](bool Good,const std::string&Message){
            if(!Good)throw std::runtime_error("[Terrain:ConvergenceSource] "+Message);
        };
        std::array<std::string,Pins.size()>Sources;
        // Bounded verification pass precedes ALL compilation and pool creation.
        // Retain the verified strings; do not reopen files after checking them.
        std::vector<std::uint8_t>IdentityBytes;
        IdentityBytes.reserve(Pins.size()*(MaximumScriptSourceBytes+128));
        const auto AppendSize=[&](std::uint64_t Value,unsigned Count){
            for(unsigned N=0;N<Count;++N)IdentityBytes.push_back(std::uint8_t(Value>>(8*N)));
        };
        for(std::size_t N=0;N<Pins.size();++N){
            const auto&Pin=Pins[N];const auto Path=SnapshotRoot/"Game/Shared"/(std::string(Pin.Path)+".luau");
            std::ifstream File(Path,std::ios::binary|std::ios::ate);
            RequireActualSource(bool(File),"missing frozen module "+std::string(Pin.Path));
            const auto Length=File.tellg();
            RequireActualSource(Length>0&&Length<=std::streamoff(MaximumScriptSourceBytes),"module source bound "+std::string(Pin.Path));
            auto&Text=Sources[N];Text.resize(std::size_t(Length));File.seekg(0);
            RequireActualSource(bool(File.read(Text.data(),std::streamsize(Text.size()))),"module read failed "+std::string(Pin.Path));
            // One explicitly selected complete source profile. Do not accept
            // arbitrary per-file alternatives or normalize unverified bytes.
            const auto Digest=Optimized?OptimizedPins[N]:BaseReuse&&std::string_view(Pin.Path)=="Infinite/Geography"?
                "e86eecef67d971b9f5709ef7a7fdc54682c2ff3b931dd929816c21b8deaac2d3":
                BaseReuse&&std::string_view(Pin.Path)=="Infinite/SourceCompute"?
                "c198dcbe216e95a437c03d55c7a1ebfbbfbf45fdb3b769736c57264c3b5ba286":Pin.SHA256;
            const auto Expected=AssetContentId::Parse(Digest);
            const auto Bytes=std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(Text.data()),Text.size());
            RequireActualSource(Expected&&AssetContentId::Hash(Bytes)==*Expected,"frozen module SHA256 mismatch "+std::string(Pin.Path));
            const std::string_view Name=Pin.Path;
            AppendSize(Name.size(),4);IdentityBytes.insert(IdentityBytes.end(),Name.begin(),Name.end());
            AppendSize(Text.size(),8);IdentityBytes.insert(IdentityBytes.end(),Bytes.begin(),Bytes.end());
        }
        ComputeProgram Program;Program.Entry="Infinite/SourceCompute";
        // Deliberately distinct from the canonical-JSON SourceModulesSHA256:
        // SHA256 of ordered [u32LE path length,path,u64LE source length,bytes].
        Program.Identity=(Optimized?"base-reuse-opt2:gwi1:":BaseReuse?"base-reuse1:gwi1:":"actual107:gwi1:")+AssetContentId::Hash(IdentityBytes).ToString();
        Program.Modules.reserve(Pins.size());std::size_t BytecodeBytes{};
        for(std::size_t N=0;N<Pins.size();++N){
            auto Compiled=CompileRuntimeScript(Sources[N],RuntimeScriptDiagnostics::Stripped);
            RequireActualSource(Compiled.Error.empty()&&!Compiled.Bytecode.empty(),"trusted compilation failed "+std::string(Pins[N].Path));
            RequireActualSource(Compiled.Bytecode.size()<=ComputeRuntime::MaximumSnapshotBytes-BytecodeBytes,"compiled snapshot exceeds existing bound");
            BytecodeBytes+=Compiled.Bytecode.size();Program.Modules.push_back({Pins[N].Path,std::move(Compiled.Bytecode)});
        }
        return Program;
    }
}
