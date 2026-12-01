#include "gargantuan/scripting/ComputeRuntime.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/scripting/RuntimeScriptCode.hpp"
#include "gargantuan/scripting/StackValue.hpp"
#include "gargantuan/classes/ModuleScript.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"
#include <Luau/Compiler.h>
#include <array>
#include <chrono>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <thread>

using namespace gargantuan;
namespace {
    using Clock=std::chrono::steady_clock;
    void Require(bool Value,const char*Message){if(!Value)throw std::runtime_error(Message);}
    ComputeProgram Program(std::map<std::string,std::string>Sources,std::string Entry="Main"){
        ComputeProgram P;P.Entry=std::move(Entry);P.Identity="native-test-snapshot:"+P.Entry;
        for(const auto&[Path,Source]:Sources)P.Modules.push_back({Path,Luau::compile(Source)});return P;
    }
    std::shared_ptr<ComputePool>Pool(ComputeRuntime&R,std::string Source,ComputeOptions O={}){
        auto P=R.CreatePool(O,[&]{return std::expected<ComputeProgram,ComputeStatus>(Program({{"Main",Source}}));});
        Require(P&&*P,"native compute pool admission");return *P;
    }
    ComputeResult Await(ComputeRuntime&R,const std::shared_ptr<ComputeJob>&J){
        const auto Until=Clock::now()+std::chrono::seconds(5);
        do{R.Pump();auto V=J->Poll();if(V.Status!=ComputeStatus::Pending)return V;std::this_thread::sleep_for(std::chrono::milliseconds(1));}while(Clock::now()<Until);
        throw std::runtime_error("native compute completion deadline");
    }
    void DrainTransfers(ComputeRuntime&R){
        const auto Until=Clock::now()+std::chrono::seconds(1);
        while(R.GetInfo().ReservedJobs&&Clock::now()<Until){R.Pump();std::this_thread::sleep_for(std::chrono::milliseconds(1));}
        Require(R.GetInfo().ReservedJobs==0,"consumed payload retains permits only through actual worker tail");
    }
    void Run(lua_State*L,std::string_view Source){
        const auto Bytes=Luau::compile(std::string(Source));
        Require(luau_load(L,"=ComputeTest",Bytes.data(),Bytes.size(),0)==LUA_OK,"main fixture compile/load");
        if(lua_pcall(L,0,0,0)!=LUA_OK){const auto*Error=lua_tostring(L,-1);throw std::runtime_error(Error?Error:"main fixture failed");}
    }
    void TestIsolationAndCopies(){
        ComputeRuntime R;
        auto P=Pool(R,R"(
            assert(game==nil and workspace==nil and script==nil and task==nil and os==nil and io==nil and debug==nil and package==nil)
            assert(Instance==nil and Compute==nil and newproxy==nil and coroutine==nil and loadstring==nil and collectgarbage==nil)
            assert(getfenv==nil and setfenv==nil and print==nil and gcinfo==nil)
            assert(string.find==nil and string.match==nil and string.gmatch==nil and string.gsub==nil and table.sort==nil)
            assert(math.random==nil and math.randomseed==nil)
            local Counter=0
            return function(B)
                Counter+=1 local Out=buffer.create(buffer.len(B)+1)
                buffer.copy(Out,0,B) buffer.writeu8(Out,buffer.len(B),Counter) return Out
            end
        )");
        std::vector<std::uint8_t>Input{7};auto J=P->Submit(Input);Require(J&&*J,"copied input accepted");Input[0]=99;
        {auto A=Await(R,*J);Require(A.Status==ComputeStatus::Ok&&A.Buffer&&*A.Buffer==std::vector<std::uint8_t>({7,1}),"worker does not alias caller input");
            Require(A.ProgramIdentity=="native-test-snapshot:Main"&&A.PeakVmBytes<=64u*1024u*1024u,"result identity and VM allocation accounting");(*J)->Consume();}
        Require((*J)->Poll().Status==ComputeStatus::Consumed,"result payload is single consumption");
        auto K=P->Submit({});Require(K&&*K,"empty buffer accepted");
        {auto A=Await(R,*K);Require(A.Status==ComputeStatus::Ok&&A.Buffer&&*A.Buffer==std::vector<std::uint8_t>({2}),"same isolated VM retains private module cache");(*K)->Consume();}
        P->Close();R.Pump();Require(R.GetInfo().GlobalVmSlots==0,"idle closed VM actually retires process permit");
    }
    void TestModuleClosure(){
        ComputeRuntime R;
        auto P=R.CreatePool({},[]{return std::expected<ComputeProgram,ComputeStatus>(Program({
            {"A/Entry","local D=require('./Dep');return function(B) return D(B) end"},
            {"A/Dep","return function(B) local V=require('./Sub/Value');local O=buffer.create(1);buffer.writeu8(O,0,V);return O end"},
            {"A/Sub/Value","return 42"}},"A/Entry"));});
        Require(P&&*P,"closed module snapshot accepted");auto J=(*P)->Submit({});
        {auto A=Await(R,*J);Require(A.Status==ComputeStatus::Ok&&A.Buffer->at(0)==42,"deferred require uses defining module path");(*J)->Consume();}
        (*P)->Close();
        for(const auto&Source:{"return require('../Escape')","return require('Missing')","return require('./Main')"}){
            auto Bad=Pool(R,Source);auto K=Bad->Submit({});auto A=Await(R,*K);
            Require(A.Status==ComputeStatus::ModuleError&&!A.Buffer,"missing/escaping/cyclic require fails without host access");(*K)->Consume();Bad->Close();
        }
    }
    void TestQuotasAndRetainedHandles(){
        ComputeRuntime R;std::vector<std::shared_ptr<ComputePool>>Owners;
        for(unsigned I=0;I<4;++I)Owners.push_back(Pool(R,"return function(B)return B end"));
        unsigned Captures{};const auto Extra=R.CreatePool({},[&]{++Captures;return std::expected<ComputeProgram,ComputeStatus>(Program({{"Main","return function(B)return B end"}}));});
        Require(!Extra&&Extra.error()==ComputeStatus::Unavailable&&Captures==0,"process permit denial precedes snapshot capture/copies");
        for(auto&P:Owners)P->Close();R.Pump();Require(R.GetInfo().TrackedPools==0&&R.GetInfo().GlobalVmSlots==0,"retained closed handles leave no per-frame pool tracking");
        for(unsigned I=0;I<128;++I){auto P=Pool(R,"return function(B)return B end");P->Close();Owners.push_back(std::move(P));R.Pump();
            Require(R.GetInfo().TrackedPools==0&&R.GetInfo().GlobalSnapshotReservation==0,"retained closed pool churn returns all snapshot/VM reservations");}
        auto P=Pool(R,"return function(B)return B end");std::vector<std::shared_ptr<ComputeJob>>Jobs;
        for(unsigned I=0;I<8;++I){auto J=P->Submit({});Require(J&&*J,"bounded queued/running/result job reservation");Jobs.push_back(*J);}
        const auto Busy=P->Submit({});Require(!Busy&&Busy.error()==ComputeStatus::Unavailable,"unconsumed results cannot escape eight-job bound");
        Require(R.GetInfo().ReservedTransferBytes==8*(2*ComputeRuntime::MaximumBufferBytes+4096),"transfer metadata has separate conservative charge");
        for(auto&J:Jobs){auto A=Await(R,J);Require(A.Status==ComputeStatus::Ok,"queued independent pure jobs finish");J->Consume();}
        DrainTransfers(R);
        const std::vector<std::uint8_t>Large(ComputeRuntime::MaximumBufferBytes+1);
        const auto Denied=P->Submit(Large);Require(!Denied&&Denied.error()==ComputeStatus::InvalidInput,"oversized input rejected before copy/dispatch");
    }
    void TestFailuresAndOwnerFence(){
        ComputeRuntime R;ComputeOptions O;O.Deadline=std::chrono::milliseconds(40);
        auto P=Pool(R,"return function(B)if buffer.len(B)>0 then while true do pcall(function()while true do end end) end end return buffer.create(0) end",O);
        const std::array<std::uint8_t,1>Input{1};auto J=P->Submit(Input);
        {auto A=Await(R,*J);Require(A.Status==ComputeStatus::DeadlineExceeded&&!A.Buffer,"deadline cannot be swallowed by pcall loop");(*J)->Consume();}
        auto K=P->Submit({});{auto A=Await(R,*K);Require(A.Status==ComputeStatus::Ok&&A.Buffer->empty(),"interrupted VM discarded before clean replacement");(*K)->Consume();}P->Close();
        auto X=Pool(R,"return function(B)while true do xpcall(function()while true do end end,function(E)return E end)end end",O);
        auto XJob=X->Submit({});{auto A=Await(R,*XJob);Require(A.Status==ComputeStatus::DeadlineExceeded&&!A.Buffer,"deadline cannot be swallowed by xpcall loop");(*XJob)->Consume();}X->Close();
        O.MemoryBytes=4u*1024u*1024u;O.Deadline=std::chrono::milliseconds(250);
        auto M=Pool(R,"return function(B)if buffer.len(B)>0 then pcall(function()buffer.create(8*1024*1024)end)end return buffer.create(0)end",O);
        auto N=M->Submit(Input);{auto A=Await(R,*N);Require(A.Status==ComputeStatus::MemoryLimitExceeded&&!A.Buffer,"caught quota failure remains latched");(*N)->Consume();}M->Close();
        auto C=Pool(R,"return function(B)while true do end end");auto Q=C->Submit({});Require((*Q)->Cancel(),"owned cancel request accepted");
        {auto A=Await(R,*Q);Require(A.Status==ComputeStatus::Canceled&&!A.Buffer,"queued/running cancellation exposes no output");(*Q)->Consume();}C->Close();
        for(const auto&Source:{"return function(B)return 'not a buffer'end","return function(B)return buffer.create(1024*1024+1)end"}){
            auto Bad=Pool(R,Source);auto T=Bad->Submit({});auto A=Await(R,*T);
            Require(A.Status==ComputeStatus::InvalidOutput&&!A.Buffer,"wrong-type/oversized worker output never crosses the result boundary");(*T)->Consume();Bad->Close();
        }
        {
            O.MemoryBytes=64u*1024u*1024u;O.Deadline=std::chrono::milliseconds(40);
            auto Queued=Pool(R,"return function(B)if buffer.len(B)>0 then while true do end end return B end",O);
            auto First=Queued->Submit(Input),Second=Queued->Submit({});
            std::this_thread::sleep_for(std::chrono::milliseconds(70));
            auto A=Await(R,*First),B=Await(R,*Second);
            Require(A.Status==ComputeStatus::DeadlineExceeded&&B.Status==ComputeStatus::DeadlineExceeded,
                "queue elapsed time is included before a later job can execute");(*First)->Consume();(*Second)->Consume();Queued->Close();
        }
        bool Current=true;
        auto Owned=R.CreatePool({},[]{return std::expected<ComputeProgram,ComputeStatus>(Program({{"Main","return function(B)return B end"}}));},[&]{return Current;});
        auto F=(*Owned)->Submit({});{auto A=Await(R,*F);Require(A.Status==ComputeStatus::Ok,"owner fence fixture completes");}
        Current=false;auto Stale=(*F)->Poll();Require(Stale.Status==ComputeStatus::Retired&&!Stale.Buffer,"Poll retires completed issuer before any subsequent Pump");
        O.MemoryBytes=64u*1024u*1024u;O.Deadline=std::chrono::milliseconds(2000);
        auto Outstanding=Pool(R,"return function(B)while true do end end",O);auto Work=Outstanding->Submit({});
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        Require((*Work)->Poll().Status==ComputeStatus::Pending,"shutdown fixture still has outstanding queued/running work");
        R.Shutdown();Require((*Work)->Poll().Status==ComputeStatus::Retired&&!(*Work)->Poll().Buffer&&
            R.GetInfo().GlobalVmSlots==0&&R.GetInfo().ReservedJobs==0,"shutdown revokes outstanding work and joins actual owners before returning reservations");
    }
    void TestPublicBindingAndSnapshot(){
        auto World=std::make_shared<DataModel>();auto Vm=std::make_shared<ScriptEngine>(World);
        auto A=std::make_shared<ModuleScript>();A->SetName("A");A->SetParent(World);A->SetSource("return function(B)local O=buffer.create(1);buffer.writeu8(O,0,buffer.readu8(B,0));return O end");
        auto B=std::make_shared<ModuleScript>();B->SetName("B");B->SetParent(World);B->SetSource("return function(B)return buffer.create(0)end");
        StackValue<std::shared_ptr<Instance>>::Push(Vm->L,A);lua_setglobal(Vm->L,"A");StackValue<std::shared_ptr<Instance>>::Push(Vm->L,B);lua_setglobal(Vm->L,"B");
        Run(Vm->L,R"(
            local Wrong,Why=Compute.CreatePool({A='return function()end'},'A');assert(Wrong==nil and Why=='InvalidInput')
            Pool1=assert(Compute.CreatePool({A=A,B=B},'A'));Pool2=assert(Compute.CreatePool({A=A,B=B},'B'))
            local X=buffer.create(1);buffer.writeu8(X,0,7)
            Job1=assert(Pool1:Submit(X));Job2=assert(Pool2:Submit(X));buffer.writeu8(X,0,99)
            Pool1=nil
        )");
        A->SetSource("return function(B)error('replacement source must not affect an admitted snapshot')end");
        lua_gc(Vm->L,LUA_GCCOLLECT,0);const auto Until=Clock::now()+std::chrono::seconds(3);
        do{
            Vm->GetComputeRuntime()->Pump();Run(Vm->L,"if not Result1 then local R=Job1:Poll();if R.Status~='Pending'then Result1=R end end;if not Result2 then local R=Job2:Poll();if R.Status~='Pending'then Result2=R end end");
            lua_getglobal(Vm->L,"Result1");lua_getglobal(Vm->L,"Result2");const bool Done=!lua_isnil(Vm->L,-1)&&!lua_isnil(Vm->L,-2);lua_pop(Vm->L,2);if(Done)break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }while(Clock::now()<Until);
        Run(Vm->L,R"(
            assert(Result1 and Result2 and Result1.Status=='Ok' and Result2.Status=='Ok')
            assert(buffer.readu8(Result1.Buffer,0)==7 and buffer.len(Result2.Buffer)==0)
            assert(Result1.ProgramIdentity~=Result2.ProgramIdentity,'selected entry missing from identity')
            assert(not pcall(function()Result1.Status='Fake'end))
            assert(Job1:Poll().Status=='Consumed');Pool2:Close()
        )");
        Vm->ShutdownRuntime();Require(Vm->GetComputeRuntime()==nullptr,"retired ScriptEngine cannot create a replacement compute owner");
        auto Compiled=CompileRuntimeScript("return function(B)return B end",RuntimeScriptDiagnostics::Stripped);
        Require(Compiled.Error.empty()&&!Compiled.Bytecode.empty(),"trusted packaged fixture compilation");
        auto Packaged=std::make_shared<ModuleScript>();Packaged->BindRuntimeScriptCode(AdmitTrustedRuntimeScriptCode(Compiled.Bytecode,GetRuntimeScriptCompilerIdentity(),"00112233445566778899aabbccddeeff"));
        const auto Snapshot=Packaged->CaptureCompiledBytecode(ComputeRuntime::MaximumSnapshotBytes);
        Require(Snapshot&&*Snapshot==Compiled.Bytecode&&!Packaged->HasSource(),"source-free admitted packaged bytecode snapshot remains available only natively");
    }
    std::uint32_t U32(const std::uint8_t*P){return std::uint32_t(P[0])|(std::uint32_t(P[1])<<8)|(std::uint32_t(P[2])<<16)|(std::uint32_t(P[3])<<24);}
    void TestGroundwork(const std::filesystem::path&Root,const std::filesystem::path&Output){
        ComputeRuntime R;ComputeOptions O;O.Deadline=std::chrono::milliseconds(1000);
        auto P=R.CreatePool(O,[&]()->std::expected<ComputeProgram,ComputeStatus>{
            std::map<std::string,std::string>Sources;
            for(const auto*Path:{"WorldV2/Noise","Infinite/Config","Infinite/Geography","Infinite/VisualColumnCache","Infinite/SourceSampler","Infinite/SourceComputeCodec","Infinite/SourceCompute"}){
                std::ifstream File(Root/"Game/Shared"/(std::string(Path)+".luau"),std::ios::binary);
                Require(bool(File),"numerical fixture source missing");std::string Text((std::istreambuf_iterator<char>(File)),{});
                Require(Text.size()<=MaximumScriptSourceBytes,"numerical fixture source exceeds public source bound");Sources.emplace(Path,std::move(Text));
            }
            return Program(std::move(Sources),"Infinite/SourceCompute");
        });
        Require(P&&*P,"actual numerical snapshot admitted to isolated VM");
        std::ifstream Inputs(Output/"Requests.bin",std::ios::binary),Expected(Output/"Baseline.bin",std::ios::binary);
        std::ofstream Native(Output/"Native.bin",std::ios::binary|std::ios::trunc);
        Require(Inputs&&Expected&&Native,"numerical fixture input/result streams unavailable");
        std::size_t Count{},Bytes{},Peak{};double Queue{},Execution{};
        std::array<std::uint8_t,4>Header{};
        while(Inputs.read(reinterpret_cast<char*>(Header.data()),Header.size())){
            const auto Size=U32(Header.data());Require(Size>=72&&Size<=200,"recorded compute input framing invalid");
            std::vector<std::uint8_t>Input(Size);Require(bool(Inputs.read(reinterpret_cast<char*>(Input.data()),Size)),"truncated recorded compute input");
            auto J=(*P)->Submit(Input);Require(J&&*J,"recorded numerical input accepted");auto A=Await(R,*J);
            Require(A.Status==ComputeStatus::Ok&&A.Buffer&&A.Buffer->size()>=16,"actual isolated numerical module execution failed");
            const auto*Data=A.Buffer->data();const auto N=U32(Data+4),Fields=U32(Data+8);
            Require(U32(Data)==1&&N<=ComputeRuntime::MaximumBufferBytes&&Fields==18&&A.Buffer->size()==16+N+Fields*8,"actual numerical result framing invalid");
            std::vector<std::uint8_t>Reference(N);Require(bool(Expected.read(reinterpret_cast<char*>(Reference.data()),N)),"truncated baseline sample stream");
            Require(std::equal(Reference.begin(),Reference.end(),Data+16),"actual isolated VM changed packed density/material bytes");
            Native.write(reinterpret_cast<const char*>(Data+16),N);Require(bool(Native),"native numerical output write failed");
            ++Count;Bytes+=N;Peak=std::max(Peak,A.PeakVmBytes);Queue+=A.QueueSeconds;Execution+=A.ExecutionSeconds;(*J)->Consume();
        }
        Require(Inputs.eof()&&Inputs.gcount()==0&&Expected.peek()==std::char_traits<char>::eof()&&Count==597,
            "recorded numerical corpus incomplete or contains extra bytes");
        (*P)->Close();R.Shutdown();
        std::cout<<"[Compute:Groundwork] PASS Requests="<<Count<<" PackedBytes="<<Bytes<<" QueueSeconds="<<Queue
            <<" ExecutionSeconds="<<Execution<<" PeakVmBytes="<<Peak<<" exact recorded numerical sandbox only; no native Terrain/foreground claim\n";
    }
}
int main(int Argc,char**Argv){try{
    if(Argc==4&&std::string_view(Argv[1])=="--groundwork"){TestGroundwork(Argv[2],Argv[3]);return 0;}
    BootstrapNativeRuntimeSchema();TestIsolationAndCopies();TestModuleClosure();TestQuotasAndRetainedHandles();TestFailuresAndOwnerFence();TestPublicBindingAndSnapshot();
    std::cout<<"[Compute:Tests] PASS isolated buffers/modules, snapshots, quotas, cancellation, retained handles and owner observation fences\n";return 0;
}catch(const std::exception&Error){std::cerr<<"[Compute:Tests] "<<Error.what()<<'\n';return 1;}}
