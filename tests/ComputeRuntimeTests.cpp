#include "gargantuan/scripting/ComputeRuntime.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/scripting/RuntimeScriptCode.hpp"
#include "gargantuan/scripting/StackValue.hpp"
#include "gargantuan/classes/ModuleScript.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "scripting/ComputeBuiltinPolicy.hpp"
#include <Luau/Compiler.h>
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <deque>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <optional>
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
            assert(math.random==nil and math.randomseed==nil and math.noise==nil)
            assert(not pcall(function()return math.noise(0,0,0)end),'builtin assumptions bypassed the worker whitelist')
            assert(not pcall(function()return math.ldexp(1,2)end))
            assert(not pcall(function()return rawget({},'X')end))
            assert(not pcall(function()return rawset({},'X',1)end))
            assert(not pcall(function()return getmetatable({})end))
            assert(not pcall(function()return setmetatable({},{})end))
            local Counter=0
            return function(B)
                Counter+=1 local Out=buffer.create(buffer.len(B)+1)
                buffer.copy(Out,0,B) buffer.writeu8(Out,buffer.len(B),Counter) return Out
            end
        )");
        std::vector<std::uint8_t>Input{7};auto J=P->Submit(Input);Require(J&&*J,"copied input accepted");Input[0]=99;
        {auto A=Await(R,*J);Require(A.Status==ComputeStatus::Ok&&A.Buffer&&*A.Buffer==std::vector<std::uint8_t>({7,1}),"worker does not alias caller input");
            Require(A.ProgramIdentity=="native-test-snapshot:Main"&&A.PeakVmBytes<=64u*1024u*1024u,"result identity and VM allocation accounting");(*J)->Consume();
            Require(R.GetInfo().ReservedJobs==1,"retained result copy keeps transfer capacity after Consume");}
        DrainTransfers(R);
        Require((*J)->Poll().Status==ComputeStatus::Consumed,"result payload is single consumption");
        auto K=P->Submit({});Require(K&&*K,"empty buffer accepted");
        {auto A=Await(R,*K);Require(A.Status==ComputeStatus::Ok&&A.Buffer&&*A.Buffer==std::vector<std::uint8_t>({2}),"same isolated VM retains private module cache");(*K)->Consume();}
        P->Close();R.Shutdown();Require(R.GetInfo().GlobalVmSlots==0,"closed VM releases process permit after actual shutdown drain");
    }
    void TestBuiltinPolicy(){
        using namespace ComputeDetail;
        for(unsigned Value=0;Value<256;++Value){
            if(Value==LBF_MATH_LDEXP||Value==LBF_RAWSET||Value==LBF_RAWGET||Value==LBF_RAWEQUAL||
                Value==LBF_RAWLEN||Value==LBF_GETMETATABLE||Value==LBF_SETMETATABLE||Value==LBF_VECTOR||Value==255)
                Require(!IsComputeBuiltin(Value),"omitted/unknown builtin must fail closed");
        }
        Instruction Words[]={Instruction(LOP_FASTCALL1)|(Instruction(LBF_MATH_ABS)<<8),Instruction(LOP_RETURN)};
        Proto Child{};Child.code=Words;Child.sizecode=2;
        Proto*Children[]={&Child};Proto Root{};Root.p=Children;Root.sizep=1;
        std::size_t Remaining=32;
        Require(HasComputeBuiltins(&Root,Remaining)&&Remaining==28,"all nested instructions are inspected and charged");
        Words[0]=Instruction(LOP_FASTCALL1)|(Instruction(LBF_RAWGET)<<8);Remaining=32;
        Require(!HasComputeBuiltins(&Root,Remaining),"nested omitted fastcall rejects entire module");
        Words[0]=Instruction(LOP_FASTCALL1)|(Instruction(255)<<8);Remaining=32;
        Require(!HasComputeBuiltins(&Root,Remaining),"future builtin cannot inherit permission");
        Words[0]=Instruction(LOP_GETIMPORT);Words[1]=Instruction(LOP_FASTCALL1)|(Instruction(LBF_RAWGET)<<8);Remaining=32;
        Require(HasComputeBuiltins(&Root,Remaining),"AUX words are data rather than opcodes");
        Child.sizecode=1;Remaining=32;
        Require(!HasComputeBuiltins(&Root,Remaining),"truncated AUX fails closed");
        Child.sizecode=2;Remaining=2;
        Require(!HasComputeBuiltins(&Root,Remaining),"scan budget exhaustion fails closed");
        Children[0]=&Root;Remaining=4096;
        Require(!HasComputeBuiltins(&Root,Remaining),"walk depth is bounded without heap allocation");

        auto*L=luaL_newstate();Require(L!=nullptr,"classifier fixture VM");
        const auto Check=[&](std::string Source,bool Expected,bool RequireShared=false){
            const auto Code=Luau::compile(Source);
            Require(luau_load(L,"=BuiltinPolicy",Code.data(),Code.size(),0)==LUA_OK,"classifier fixture compile/load");
            const auto*Closure=static_cast<const ::Closure*>(lua_topointer(L,-1));std::size_t Budget=1024*1024;
            if(RequireShared){bool Shared=false;const auto*Root=Closure->l.p;
                for(int Index=0;Index<Root->sizecode;){const auto Op=static_cast<LuauOpcode>(LUAU_INSN_OP(Root->code[Index]));
                    Shared|=Op==LOP_DUPCLOSURE;Index+=Luau::getOpLength(Op);}
                Require(Shared,"optimized constant-closure regression did not execute DUPCLOSURE representation");}
            const bool Allowed=Closure&&!Closure->isC&&HasComputeBuiltins(Closure->l.p,Budget);
            lua_pop(L,1);Require(Allowed==Expected,"loaded trusted closure builtin classification");
        };
        Check("return function(B)local V=buffer.readu8(B,0);buffer.writeu8(B,0,math.abs(V));return B end",true);
        Check("--!optimize 2\nreturn function(X)return rawget(X,'K')end",false,true);
        Check("--!optimize 2\nreturn function(X)return math.abs(X)end",true,true);
        for(const auto*Call:{"math.ldexp(X,2)","rawget(X,'K')","rawset(X,'K',2)","getmetatable(X)","setmetatable(X,{})","vector.create(X,0,0)"})
            Check(std::string("return function(X)return ")+Call+" end",false);
        lua_close(L);
    }
    void TestLongLivedHeap(){
        ComputeRuntime R;ComputeOptions O;O.MemoryBytes=4u*1024u*1024u;O.Deadline=std::chrono::milliseconds(1000);
        auto P=Pool(R,R"(
            local Cache={} local Counter=0
            return function(B)
                Counter+=1
                local Item=buffer.create(128*1024)
                buffer.writeu32(Item,0,Counter)
                Cache[(Counter-1)%16+1]=Item
                local Scratch=buffer.create(512*1024)
                buffer.writeu32(Scratch,0,Counter)
                local Tuples=table.create(256)
                for I=1,256 do Tuples[I]={I,I+1,I+2,I+3,I+4,I+5,I+6,I+7} end
                local Sum=0
                for I=1,16 do if Cache[I] then Sum+=buffer.readu32(Cache[I],0) end end
                local Out=buffer.create(8)
                buffer.writeu32(Out,0,Counter)
                buffer.writeu32(Out,4,Sum+buffer.readu32(Cache[(Counter-1)%16+1],0)+Tuples[256][8]+buffer.readu32(Scratch,0))
                return Out
            end
        )",O);
        std::size_t Peak{};
        for(std::uint32_t I=1;I<=256;++I){
            auto J=P->Submit({});Require(J&&*J,"long-lived numerical work admitted under fixed heap quota");
            {auto A=Await(R,*J);
                Require(A.Status==ComputeStatus::Ok&&A.Buffer&&A.Buffer->size()==8,"bounded live cache survives repeated transient allocation");
                const auto Read=[&](std::size_t At){const auto*B=A.Buffer->data()+At;return std::uint32_t(B[0])|(std::uint32_t(B[1])<<8)|(std::uint32_t(B[2])<<16)|(std::uint32_t(B[3])<<24);};
                const auto Entries=std::min(I,16u),Sum=Entries*(I*2-Entries+1)/2;
                Require(Read(0)==I&&Read(4)==Sum+I*2+263,"same VM and numerical cache survive maintenance without changing exact results");
                Peak=std::max(Peak,A.PeakVmBytes);(*J)->Consume();}
            DrainTransfers(R);
        }
        Require(Peak>2u*1024u*1024u&&Peak<=O.MemoryBytes,"live-cache and transient peaks remain charged to the unchanged allocator quota");
        P->Close();R.Shutdown();Require(R.GetInfo().GlobalVmSlots==0&&R.GetInfo().ReservedJobs==0,"long-lived heap fixture actually drains owners");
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
    void TestWorkerEnvelope(std::size_t Workers){
        constexpr std::size_t MiB=1024u*1024u;
        {
            ComputeRuntime R;ComputeOptions O;O.Workers=Workers;O.MemoryBytes=64*MiB;O.Deadline=std::chrono::milliseconds(2000);
            unsigned Captures{};
            for(const auto Invalid:{std::size_t(0),ComputeRuntime::MaximumWorkers+1,std::numeric_limits<std::size_t>::max()}){
                auto Bad=O;Bad.Workers=Invalid;
                const auto Denied=R.CreatePool(Bad,[&]{++Captures;return std::expected<ComputeProgram,ComputeStatus>(Program({{"Main","return function(B)return B end"}}));});
                Require(!Denied&&Denied.error()==ComputeStatus::InvalidInput&&Captures==0,"invalid worker count must precede snapshot capture");
            }
            auto P=Pool(R,R"(
                assert(game==nil and task==nil and Instance==nil and Compute==nil)
                local Counter=0
                return function(B)
                    Counter+=1 local Sum=0
                    for I=1,6000000 do Sum=(Sum+I)%65521 end
                    local Out=buffer.create(8)
                    buffer.writeu8(Out,0,buffer.readu8(B,0)) buffer.writeu8(Out,1,Counter)
                    buffer.writeu32(Out,4,Sum) return Out
                end
            )",O);
            const auto Full=R.GetInfo();
            Require(Full.GlobalVmSlots==Workers&&Full.GlobalHeapReservation==Workers*64*MiB&&Full.GlobalSnapshotReservation==ComputeRuntime::MaximumSnapshotBytes+256*1024,
                "selected worker profile must reserve its exact VM/heap and one immutable snapshot");
            ComputeRuntime Other;
            std::shared_ptr<ComputePool>Remainder;
            if(Workers<ComputeRuntime::MaximumWorkers){auto Tail=O;Tail.Workers=ComputeRuntime::MaximumWorkers-Workers;
                Remainder=Pool(Other,"return function(B)return B end",Tail);}
            const auto Denied=Other.CreatePool({},[&]{++Captures;return std::expected<ComputeProgram,ComputeStatus>(Program({{"Main","return function(B)return B end"}}));});
            Require(!Denied&&Denied.error()==ComputeStatus::Unavailable&&Captures==0,"a full process envelope must deny another VM before capture");
            std::vector<std::shared_ptr<ComputeJob>>Jobs(Workers);std::vector<ComputeResult>Results(Workers);
            std::vector<Clock::time_point>Before(Workers),After(Workers);
            const auto Origin=Clock::now();
            for(std::size_t I=0;I<Jobs.size();++I){
                std::array<std::uint8_t,1>Input{std::uint8_t(I+1)};
                Before[I]=Clock::now();const auto J=P->Submit(Input);After[I]=Clock::now();
                Require(J&&*J,"four independent immutable inputs must be admitted");Jobs[I]=*J;Input[0]=99;
            }
            double LatestStart=0,EarliestEnd=std::numeric_limits<double>::infinity();
            constexpr std::uint32_t ExpectedSum=std::uint64_t(6000000)*6000001/2%65521;
            for(std::size_t I=0;I<Jobs.size();++I){
                Results[I]=Await(R,Jobs[I]);const auto&A=Results[I];
                Require(A.Status==ComputeStatus::Ok&&A.Buffer&&A.Buffer->size()==8&&A.ProgramIdentity==P->GetIdentity()&&A.PeakVmBytes<=O.MemoryBytes,
                    "four-worker output identity, heap or framing failed");
                const auto&B=*A.Buffer;
                const auto Sum=std::uint32_t(B[4])|(std::uint32_t(B[5])<<8)|(std::uint32_t(B[6])<<16)|(std::uint32_t(B[7])<<24);
                Require(B[0]==I+1&&B[1]==1&&Sum==ExpectedSum,"four exclusive VMs must preserve copied inputs, exact arithmetic and independent module caches");
                LatestStart=std::max(LatestStart,std::chrono::duration<double>(After[I]-Origin).count()+A.QueueSeconds);
                EarliestEnd=std::min(EarliestEnd,std::chrono::duration<double>(Before[I]-Origin).count()+A.QueueSeconds+A.ExecutionSeconds);
                Jobs[I]->Consume();
            }
            Require(EarliestEnd-LatestStart>0.000001,"four workers did not establish actual four-way execution interval overlap");
            Require(R.GetInfo().ReservedJobs==Workers&&R.GetInfo().ReservedTransferBytes==Workers*(2*ComputeRuntime::MaximumBufferBytes+4096),
                "retained four-worker result copies must retain transfer reservations after Consume");
            Results.clear();DrainTransfers(R);P->Close();if(Remainder)Remainder->Close();R.Shutdown();Other.Shutdown();
            const auto Final=R.GetInfo();Require(Final.GlobalVmSlots==0&&Final.GlobalHeapReservation==0&&Final.GlobalSnapshotReservation==0,
                "four-worker success must actually drain process reservations");
        }
        {
            ComputeRuntime R;ComputeOptions O;O.Workers=Workers;O.Deadline=std::chrono::milliseconds(40);
            auto P=Pool(R,"return function(B)while true do pcall(function()while true do end end)end end",O);
            std::vector<std::shared_ptr<ComputeJob>>Jobs(Workers);
            for(auto&J:Jobs){const auto A=P->Submit({});Require(A&&*A,"four deadline jobs admitted");J=*A;}
            for(auto&J:Jobs){auto A=Await(R,J);Require(A.Status==ComputeStatus::DeadlineExceeded&&!A.Buffer,"all four VM deadlines remain fail-latched");J->Consume();}
            DrainTransfers(R);P->Close();R.Shutdown();
            Require(R.GetInfo().GlobalVmSlots==0&&R.GetInfo().ReservedJobs==0,"four deadline failures actually drain");
        }
        {
            ComputeRuntime R;ComputeOptions O;O.Workers=Workers;O.MemoryBytes=4*MiB;O.Deadline=std::chrono::milliseconds(1000);
            auto P=Pool(R,"return function(B)if buffer.len(B)>0 then pcall(function()buffer.create(8*1024*1024)end)end return buffer.create(0)end",O);
            std::vector<std::shared_ptr<ComputeJob>>Jobs(Workers);const std::array<std::uint8_t,1>Input{1};
            for(auto&J:Jobs){const auto A=P->Submit(Input);Require(A&&*A,"four quota-failure inputs admitted");J=*A;}
            for(auto&J:Jobs){auto A=Await(R,J);Require(A.Status==ComputeStatus::MemoryLimitExceeded&&!A.Buffer,"each four-worker allocator failure remains latched through pcall");J->Consume();}
            DrainTransfers(R);
            const auto Clean=P->Submit({});Require(Clean&&*Clean,"failed four-worker slot accepts clean replacement");
            {auto A=Await(R,*Clean);Require(A.Status==ComputeStatus::Ok&&A.Buffer&&A.Buffer->empty(),"failed four-worker VM must be discarded before slot reuse");(*Clean)->Consume();}
            DrainTransfers(R);P->Close();R.Shutdown();Require(!R.GetInfo().GlobalVmSlots&&!R.GetInfo().ReservedJobs,"four allocator failures actually drain");
        }
        {
            ComputeRuntime R;ComputeOptions O;O.Workers=Workers;O.Deadline=std::chrono::milliseconds(2000);bool Current=true;
            auto P=R.CreatePool(O,[]{return std::expected<ComputeProgram,ComputeStatus>(Program({{"Main","return function(B)while true do end end"}}));},[&]{return Current;});
            Require(P&&*P,"four-worker lifetime fixture admitted");std::vector<std::shared_ptr<ComputeJob>>Jobs;
            for(unsigned I=0;I<8;++I){const auto J=(*P)->Submit({});Require(J&&*J,"four running plus four queued jobs fit unchanged IO bound");Jobs.push_back(*J);}
            const auto Ninth=(*P)->Submit({});Require(!Ninth&&Ninth.error()==ComputeStatus::Unavailable&&R.GetInfo().ReservedJobs==8&&
                R.GetInfo().ReservedTransferBytes==8*(2*ComputeRuntime::MaximumBufferBytes+4096),"four workers cannot exceed eight retained-job IO permits");
            Require(Jobs[3]->Cancel(),"fourth running/queued slot accepts cancellation");
            Current=false;Require(Jobs.front()->Poll().Status==ComputeStatus::Retired,"observation-time issuer retirement must revoke the whole four-worker pool");
            R.Shutdown();
            for(auto&J:Jobs)Require(J->Poll().Status==ComputeStatus::Retired&&!J->Poll().Buffer,"retained four-worker handles cannot expose retired data");
            const auto Final=R.GetInfo();Require(!Final.ReservedJobs&&!Final.ReservedTransferBytes&&!Final.GlobalVmSlots&&!Final.GlobalHeapReservation&&!Final.GlobalSnapshotReservation,
                "four running/queued canceled owners must retain permits through actual shutdown drain only");
        }
        std::cout<<"[Compute:WorkerEnvelope] Workers="<<Workers<<" exact process/per-VM quotas, isolation, execution overlap, deadlines, allocator faults, cancellation and drain PASS\n";
    }
    void TestFourWorkers(){TestWorkerEnvelope(4);}
    void TestAdmittedQueueWithoutPump(){
        for(const auto Workers:{std::size_t(1),std::size_t(4)}){
            ComputeRuntime R;ComputeOptions O;O.Workers=Workers;O.Deadline=std::chrono::milliseconds(2000);
            auto P=Pool(R,R"(
                local Counter=0
                return function(B)
                    Counter+=1 local Sum=0
                    for I=1,1000000 do Sum=(Sum+I)%65521 end
                    local Out=buffer.create(8)
                    buffer.writeu8(Out,0,buffer.readu8(B,0)) buffer.writeu8(Out,1,Counter)
                    buffer.writeu32(Out,4,Sum) return Out
                end
            )",O);
            std::array<std::shared_ptr<ComputeJob>,8>Jobs;
            for(std::size_t I=0;I<Jobs.size();++I){
                const std::array<std::uint8_t,1>Input{std::uint8_t(I+1)};const auto J=P->Submit(Input);
                Require(J&&*J,"bounded admitted queue fixture submission");Jobs[I]=*J;
            }
            const auto Ninth=P->Submit({});Require(!Ninth&&Ninth.error()==ComputeStatus::Unavailable,
                "worker handoff must not add an uncharged queue permit");
            // Poll is observation only. There is deliberately no Runtime::Pump,
            // Submit, Lua callback or world access while the admitted queue runs.
            const auto Until=Clock::now()+std::chrono::seconds(3);
            bool Complete=false;
            do{
                Complete=std::ranges::all_of(Jobs,[](const auto&J){return J->Poll().Status!=ComputeStatus::Pending;});
                if(!Complete)std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }while(!Complete&&Clock::now()<Until);
            Require(Complete,"already admitted numerical queue waits for an unrelated Main Pump");
            constexpr std::uint32_t Sum=std::uint64_t(1000000)*1000001/2%65521;
            for(std::size_t I=0;I<Jobs.size();++I){
                const auto A=Jobs[I]->Poll();Require(A.Status==ComputeStatus::Ok&&A.Buffer&&A.Buffer->size()==8,
                    "admitted numerical queue must finish before its original deadline without Main service");
                const auto&B=*A.Buffer;const auto Value=std::uint32_t(B[4])|(std::uint32_t(B[5])<<8)|(std::uint32_t(B[6])<<16)|(std::uint32_t(B[7])<<24);
                Require(B[0]==I+1&&Value==Sum&&(Workers!=1||B[1]==I+1),
                    "worker handoff must preserve copied input, FIFO on one VM and exact output");
                Jobs[I]->Consume();
            }
            DrainTransfers(R);P->Close();R.Shutdown();const auto Final=R.GetInfo();
            Require(!Final.ReservedJobs&&!Final.ReservedTransferBytes&&!Final.GlobalVmSlots&&!Final.GlobalHeapReservation&&!Final.GlobalSnapshotReservation,
                "admitted queue must retain and actually drain the original owners");
        }
        std::cout<<"[Compute:AdmittedQueue] PASS Workers=1,4 Jobs=8 MainPump=0\n";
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
        {
            O.MemoryBytes=64u*1024u*1024u;O.Deadline=std::chrono::milliseconds(2000);
            auto Closing=Pool(R,"return function(B)while true do end end",O);auto Kept=Closing->Submit({});
            std::this_thread::sleep_for(std::chrono::milliseconds(10));Closing->Close();
            // Deliberately retain both handles without Poll or Consume while
            // actual retirement must restore the independent transfer permit.
            DrainTransfers(R);
            Require((*Kept)->Poll().Status==ComputeStatus::Retired&&!(*Kept)->Poll().Buffer,
                "closed active job retires its IO permit after drain even when caller retains unobserved handles");
        }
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
    void TestFourWorkerBinding(){
        auto World=std::make_shared<DataModel>();auto Vm=std::make_shared<ScriptEngine>(World);
        auto Module=std::make_shared<ModuleScript>();Module->SetParent(World);Module->SetSource("return function(B)return B end");
        StackValue<std::shared_ptr<Instance>>::Push(Vm->L,Module);lua_setglobal(Vm->L,"Kernel");
        Run(Vm->L,R"(
            local Bad,Why=Compute.CreatePool({Main=Kernel},'Main',{Workers=9})
            assert(Bad==nil and Why=='InvalidInput')
            Four=assert(Compute.CreatePool({Main=Kernel},'Main',{Workers=4,MemoryBytes=64*1024*1024,DeadlineMilliseconds=1000}))
            Jobs={} Results={}
            for I=1,4 do local B=buffer.create(1)buffer.writeu8(B,0,I)Jobs[I]=assert(Four:Submit(B))buffer.writeu8(B,0,99)end
        )");
        const auto Until=Clock::now()+std::chrono::seconds(5);
        bool Done=false;
        do{
            Vm->GetComputeRuntime()->Pump();Run(Vm->L,R"(
                Complete=true
                for I=1,4 do if not Results[I]then local R=Jobs[I]:Poll()if R.Status~='Pending'then Results[I]=R end end Complete=Complete and Results[I]~=nil end
            )");
            lua_getglobal(Vm->L,"Complete");Done=lua_toboolean(Vm->L,-1);lua_pop(Vm->L,1);
            if(!Done)std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }while(!Done&&Clock::now()<Until);
        Require(Done,"four-worker public results did not finish");
        Run(Vm->L,R"(
            for I=1,4 do assert(Results[I].Status=='Ok'and buffer.len(Results[I].Buffer)==1 and buffer.readu8(Results[I].Buffer,0)==I)assert(Jobs[I]:Poll().Status=='Consumed')end
            Four:Close()
        )");
        const auto Runtime=Vm->GetComputeRuntime();Vm->ShutdownRuntime();
        const auto Final=Runtime->GetInfo();Require(!Final.GlobalVmSlots&&!Final.GlobalHeapReservation&&!Final.GlobalSnapshotReservation&&!Final.ReservedJobs,
            "four-worker public handles must drain through ScriptEngine shutdown");
    }
    std::uint32_t U32(const std::uint8_t*P){return std::uint32_t(P[0])|(std::uint32_t(P[1])<<8)|(std::uint32_t(P[2])<<16)|(std::uint32_t(P[3])<<24);}
    ComputeProgram GroundworkProgram(const std::filesystem::path&Root){
        ComputeProgram P;P.Entry="Infinite/SourceCompute";P.Identity="native-groundwork-production-compiler";
        std::vector<std::string>Paths{"WorldV2/Noise","Infinite/Config","Infinite/Geography","Infinite/VisualColumnCache","Infinite/SourceSampler","Infinite/SourceComputeCodec","Infinite/SourceCompute"};
        const std::array ExteriorPaths{"Infinite/ExteriorHeightCodec","Infinite/ExteriorHeightComputeCodec","Infinite/ExteriorHeightSampler"};
        const auto Present=std::ranges::count_if(ExteriorPaths,[&](const auto*Path){return std::filesystem::exists(Root/"Game/Shared"/(std::string(Path)+".luau"));});
        Require(Present==0||std::size_t(Present)==ExteriorPaths.size(),"numerical fixture exterior module snapshot must be complete or absent");
        if(Present)for(const auto*Path:ExteriorPaths)Paths.emplace_back(Path);
        for(const auto&Path:Paths){
            std::ifstream File(Root/"Game/Shared"/(std::string(Path)+".luau"),std::ios::binary);
            Require(bool(File),"numerical fixture source missing");std::string Text((std::istreambuf_iterator<char>(File)),{});
            Require(Text.size()<=MaximumScriptSourceBytes,"numerical fixture source exceeds public source bound");
            auto Compiled=CompileRuntimeScript(Text,RuntimeScriptDiagnostics::Stripped);
            Require(Compiled.Error.empty()&&!Compiled.Bytecode.empty(),"numerical fixture production compilation failed");
            P.Modules.push_back({Path,std::move(Compiled.Bytecode)});
        }
        std::ranges::sort(P.Modules,{},&ComputeModule::Path);
        return P;
    }
    constexpr std::size_t ExteriorFrameBytes=15880;
    bool ExteriorInputFrame(std::span<const std::uint8_t>Input){
        if(Input.size()<160||Input.size()>288||U32(Input.data())!=0x31484547||U32(Input.data()+4)!=1||U32(Input.data()+8)>6)return false;
        if(Input.size()!=160+U32(Input.data()+156)||U32(Input.data()+156)>128||
            U32(Input.data()+148)!=1225||U32(Input.data()+152)!=1024)return false;
        if(!(U32(Input.data()+28)|U32(Input.data()+32))||!(U32(Input.data()+36)|U32(Input.data()+40)))return false;
        for(const auto At:{44u,76u,108u})if(std::ranges::all_of(Input.subspan(At,32),[](auto Byte){return Byte==0;}))return false;
        return std::ranges::all_of(Input.subspan(140,8),[](auto Byte){return Byte==0;});
    }
    bool ExteriorResultFrame(std::span<const std::uint8_t>Result,std::span<const std::uint8_t>Input){
        if(Result.size()!=ExteriorFrameBytes||!ExteriorInputFrame(Input))return false;
        // Error is numerical output; every other header byte, including high
        // epoch/generation words and all bindings, belongs to this exact input.
        if(!std::equal(Input.begin(),Input.begin()+140,Result.begin())||
            !std::equal(Input.begin()+148,Input.begin()+156,Result.begin()+148))return false;
        const auto Error=std::bit_cast<double>(std::uint64_t(U32(Result.data()+140))|(std::uint64_t(U32(Result.data()+144))<<32));
        return std::isfinite(Error)&&Error>=0&&Error<=std::min(44.,1.04*double(1u<<U32(Input.data()+8)));
    }
    void TestExteriorPerRequestFraming(){
        const auto Write=[](auto&Buffer,std::size_t At,std::uint32_t Value){for(unsigned I=0;I<4;++I)Buffer[At+I]=std::uint8_t(Value>>(8*I));};
        std::array<std::uint8_t,166>Input{};
        Write(Input,0,0x31484547);Write(Input,4,1);Write(Input,28,17);Write(Input,32,1);Write(Input,36,7);Write(Input,40,2);
        Write(Input,148,1225);Write(Input,152,1024);Write(Input,156,6);
        for(const auto At:{44u,76u,108u})Input[At]=1;
        std::vector<std::uint8_t>Result(ExteriorFrameBytes);std::copy_n(Input.begin(),156,Result.begin());
        Require(ExteriorResultFrame(Result,Input),"exterior framing positive control");
        Result.pop_back();Require(!ExteriorResultFrame(Result,Input),"short exterior result must fail before baseline read");
        Result.push_back(0);Result.push_back(0);Require(!ExteriorResultFrame(Result,Input),"long exterior result must fail before baseline read");Result.pop_back();
        Result[32]^=1;Require(!ExteriorResultFrame(Result,Input),"exterior epoch high word must match its request");Result[32]^=1;
        Result[40]^=1;Require(!ExteriorResultFrame(Result,Input),"exterior generation high word must match its request");Result[40]^=1;
        Result[76]^=1;Require(!ExteriorResultFrame(Result,Input),"exterior visual binding must match its request");Result[76]^=1;
        Write(Result,144,0x7ff80000);Require(!ExteriorResultFrame(Result,Input),"nonfinite exterior error must fail framing");Write(Result,144,0);
        Write(Input,156,5);Require(!ExteriorInputFrame(Input),"exterior input seed framing must be exact");
    }
    void TestGroundworkExterior(const std::filesystem::path&Root,const std::filesystem::path&Corpus,const std::filesystem::path&Output){
        TestExteriorPerRequestFraming();
        Require(!std::filesystem::exists(Output)||(std::filesystem::is_directory(Output)&&std::filesystem::is_empty(Output)),
            "exterior replay requires a fresh empty output directory; retained results must not be overwritten");
        std::filesystem::create_directories(Output);
        ComputeRuntime R;ComputeOptions O;O.Workers=1;O.MemoryBytes=64u*1024u*1024u;O.Deadline=std::chrono::milliseconds(1000);
        auto P=R.CreatePool(O,[&]()->std::expected<ComputeProgram,ComputeStatus>{return GroundworkProgram(Root);});
        Require(P&&*P&&R.GetInfo().GlobalVmSlots==1&&R.GetInfo().GlobalHeapReservation==O.MemoryBytes,"exterior numerical pool admission");
        std::ifstream Inputs(Corpus/"Requests.bin",std::ios::binary),Expected(Corpus/"Baseline.bin",std::ios::binary);
        std::ofstream Native(Output/"Native.bin",std::ios::binary|std::ios::trunc),Timings(Output/"Timings.csv",std::ios::binary|std::ios::trunc);
        Require(Inputs&&Expected&&Native&&Timings,"exterior numerical input/result streams unavailable");
        Timings<<std::setprecision(17)<<"Index,FrameBytes,QueueSeconds,ExecutionSeconds,PeakVmBytes\n";
        std::size_t Count{},Bytes{},Peak{};double Queue{},Execution{};
        std::array<std::uint8_t,4>Header{};
        while(Inputs.read(reinterpret_cast<char*>(Header.data()),Header.size())){
            const auto Size=U32(Header.data());Require(Size>=160&&Size<=288&&Count<7,"exterior recorded input framing/count invalid");
            std::vector<std::uint8_t>Input(Size);Require(bool(Inputs.read(reinterpret_cast<char*>(Input.data()),Size))&&ExteriorInputFrame(Input),"truncated or malformed exterior input");
            Require(U32(Input.data()+32)!=0&&U32(Input.data()+40)!=0,"exterior corpus must exercise nonzero high identity words");
            auto J=(*P)->Submit(Input);Require(J&&*J,"exterior numerical input admission");
            {
                auto A=Await(R,*J);
                if(A.Status!=ComputeStatus::Ok)throw std::runtime_error(std::string("exterior numerical job failed: ")+GetComputeStatusName(A.Status)+" "+A.Diagnostic);
                Require(A.Buffer&&A.ProgramIdentity==(*P)->GetIdentity()&&A.PeakVmBytes<=O.MemoryBytes,"exterior numerical result identity/heap invalid");
                Require(ExteriorResultFrame(*A.Buffer,Input),"exterior result must match exact fixed size and request header before baseline read");
                std::array<std::uint8_t,ExteriorFrameBytes>Reference{};
                Require(bool(Expected.read(reinterpret_cast<char*>(Reference.data()),Reference.size())),"truncated exterior baseline frame");
                Require(std::equal(Reference.begin(),Reference.end(),A.Buffer->begin()),"isolated VM changed exterior GEH1 numerical/identity bytes");
                Native.write(reinterpret_cast<const char*>(A.Buffer->data()),A.Buffer->size());
                Timings<<Count<<','<<A.Buffer->size()<<','<<A.QueueSeconds<<','<<A.ExecutionSeconds<<','<<A.PeakVmBytes<<'\n';
                Require(Native&&Timings,"exterior numerical output write failed");
                ++Count;Bytes+=A.Buffer->size();Peak=std::max(Peak,A.PeakVmBytes);Queue+=A.QueueSeconds;Execution+=A.ExecutionSeconds;(*J)->Consume();
            }
            // The result owner has gone out of scope before waiting for the
            // native worker tail; no second transfer reservation is required.
            DrainTransfers(R);
        }
        Require(Inputs.eof()&&Inputs.gcount()==0&&Expected.peek()==std::char_traits<char>::eof()&&Count==7&&Bytes==111160,
            "exterior numerical corpus incomplete or contains extra bytes");
        Native.flush();Timings.flush();Require(Native&&Timings,"exterior numerical output flush failed");
        (*P)->Close();R.Shutdown();const auto Final=R.GetInfo();
        Require(Final.ReservedJobs==0&&Final.ReservedTransferBytes==0&&Final.GlobalVmSlots==0&&Final.GlobalHeapReservation==0&&Final.GlobalSnapshotReservation==0,
            "exterior numerical owners did not actually drain");
        std::cout<<"[Compute:GroundworkExterior] PASS Requests="<<Count<<" FrameBytes="<<Bytes<<" Workers=1 MemoryBytes="<<O.MemoryBytes
            <<" QueueSeconds="<<Queue<<" ExecutionSeconds="<<Execution<<" PeakVmBytes="<<Peak
            <<" exact GEH1 numerical sandbox only; no native source admission, geometry or gameplay qualification\n";
    }
    void TestGroundwork(const std::filesystem::path&Root,const std::filesystem::path&Output){
        ComputeRuntime R;ComputeOptions O;O.Deadline=std::chrono::milliseconds(1000);
        auto P=R.CreatePool(O,[&]()->std::expected<ComputeProgram,ComputeStatus>{
            return GroundworkProgram(Root);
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
    std::optional<std::size_t> GroundworkExpectedBytes(std::span<const std::uint8_t>Input){
        if(Input.size()<72||U32(Input.data())!=1)return {};
        const auto SeedBytes=U32(Input.data()+4),Visual=U32(Input.data()+8),Level=U32(Input.data()+12),Stride=U32(Input.data()+16),Side=U32(Input.data()+20);
        if(SeedBytes>128||Input.size()!=72+SeedBytes||Visual>1||Level>6||Stride!=(1u<<Level)||Side!=(Visual?35u:32u))return {};
        return std::size_t(Side)*Side*Side*6;
    }
    bool GroundworkResultFrame(std::span<const std::uint8_t>Result,std::size_t ExpectedBytes){
        return Result.size()>=16&&U32(Result.data())==1&&U32(Result.data()+4)==ExpectedBytes&&
            U32(Result.data()+8)==18&&Result.size()==16+ExpectedBytes+18*8;
    }
    void TestGroundworkPerRequestFraming(){
        const auto Write=[](auto&Buffer,std::size_t At,std::uint32_t Value){for(unsigned I=0;I<4;++I)Buffer[At+I]=std::uint8_t(Value>>(8*I));};
        std::array<std::uint8_t,72>Physical{},Visual{};
        for(auto*Input:{&Physical,&Visual}){Write(*Input,0,1);Write(*Input,16,1);}
        Write(Physical,20,32);Write(Visual,8,1);Write(Visual,20,35);
        const auto PhysicalBytes=GroundworkExpectedBytes(Physical),VisualBytes=GroundworkExpectedBytes(Visual);
        Require(PhysicalBytes&&*PhysicalBytes==196608&&VisualBytes&&*VisualBytes==257250,"recorded per-request lattice byte expectations invalid");
        std::vector<std::uint8_t>PhysicalAir(16+*PhysicalBytes+18*8),VisualAir(16+*VisualBytes+18*8);
        for(auto*Result:{&PhysicalAir,&VisualAir}){Write(*Result,0,1);Write(*Result,8,18);}
        Write(PhysicalAir,4,std::uint32_t(*PhysicalBytes));Write(VisualAir,4,std::uint32_t(*VisualBytes));
        Require(GroundworkResultFrame(PhysicalAir,*PhysicalBytes)&&GroundworkResultFrame(VisualAir,*VisualBytes)&&
            !GroundworkResultFrame(PhysicalAir,*VisualBytes)&&!GroundworkResultFrame(VisualAir,*PhysicalBytes),
            "swapped uniform-air 32-cubed/35-cubed result lengths must fail before unframed baseline consumption");
        Write(Physical,20,35);Require(!GroundworkExpectedBytes(Physical),"recorded physical request cannot claim a visual lattice");
    }
    void TestGroundworkWorkers(const std::filesystem::path&Root,const std::filesystem::path&Corpus,const std::filesystem::path&Output,std::size_t Workers){
        TestGroundworkPerRequestFraming();
        Require(Workers==1||Workers==2||Workers==4||Workers==8,"numerical comparison worker arm invalid");
        Require(!std::filesystem::exists(Output)||(std::filesystem::is_directory(Output)&&std::filesystem::is_empty(Output)),
            "worker-count replay requires a fresh empty output directory; retained results must not be overwritten");
        std::filesystem::create_directories(Output);
        ComputeRuntime R;ComputeOptions O;O.Workers=Workers;O.MemoryBytes=64u*1024u*1024u;O.Deadline=std::chrono::milliseconds(1000);
        const auto Started=Clock::now();
        auto P=R.CreatePool(O,[&]()->std::expected<ComputeProgram,ComputeStatus>{return GroundworkProgram(Root);});
        Require(P&&*P&&R.GetInfo().GlobalVmSlots==Workers&&R.GetInfo().GlobalHeapReservation==Workers*O.MemoryBytes,
            "numerical pool must hold the selected independent heap permits");
        std::ifstream Inputs(Corpus/"Requests.bin",std::ios::binary),Expected(Corpus/"Baseline.bin",std::ios::binary);
        const auto Name=Workers==1?"OneVm":Workers==2?"TwoVm":Workers==4?"FourVm":"EightVm";
        std::ofstream Native(Output/(std::string("Native")+Name+".bin"),std::ios::binary|std::ios::trunc),Timings(Output/"Timings.csv",std::ios::binary|std::ios::trunc);
        Require(Inputs&&Expected&&Native&&Timings,"worker-count numerical input/result streams unavailable");
        Timings<<std::setprecision(17)<<"Index,PackedBytes,QueueSeconds,ExecutionSeconds,PeakVmBytes,SubmitBeforeSeconds,SubmitAfterSeconds,EarliestStartSeconds,LatestStartSeconds,EarliestEndSeconds,LatestEndSeconds,GuaranteedPreviousOverlapSeconds,GuaranteedAllWorkersOverlapSeconds\n";
        struct PendingRecord{std::size_t Index,ExpectedBytes;std::shared_ptr<ComputeJob>Job;Clock::time_point Before,After;std::optional<ComputeResult>Result;};
        struct Interval{double EarliestStart,LatestStart,EarliestEnd,LatestEnd;};
        std::deque<PendingRecord>Pending;std::optional<Interval>Previous;std::deque<Interval>Window;
        bool InputDone{};std::size_t Submitted{},Count{},Bytes{},Peak{},MaximumReserved{},MaximumPending{},BothPendingPolls{},OverlappingPairs{},AllPendingPolls{},AllWorkerOverlapGroups{};
        double Queue{},Execution{},Overlap{};
        const auto Seconds=[&](auto Time){return std::chrono::duration<double>(Time-Started).count();};
        const auto CheckBounds=[&]{const auto Info=R.GetInfo();MaximumReserved=std::max(MaximumReserved,Info.ReservedJobs);
            MaximumPending=std::max(MaximumPending,Pending.size());
            Require(Pending.size()<=Workers&&Info.ReservedJobs<=Workers&&Info.ReservedTransferBytes<=Workers*(2*ComputeRuntime::MaximumBufferBytes+4096),
                "numerical replay exceeded its selected fixed IO envelope");};
        while(!InputDone||!Pending.empty()){
            R.Pump();bool Progress=false;
            // Do not refill across an unconsumed output or a worker tail that
            // still owns its IO lease. At most Workers payload reservations exist.
            while(!InputDone&&Pending.size()<Workers&&R.GetInfo().ReservedJobs<Workers){
                std::array<std::uint8_t,4>Header{};Inputs.read(reinterpret_cast<char*>(Header.data()),Header.size());
                if(!Inputs){Require(Inputs.eof()&&Inputs.gcount()==0,"truncated worker-count recorded input header");InputDone=true;break;}
                const auto Size=U32(Header.data());Require(Size>=72&&Size<=200&&Submitted<597,"worker-count recorded input framing/count invalid");
                std::vector<std::uint8_t>Input(Size);Require(bool(Inputs.read(reinterpret_cast<char*>(Input.data()),Size)),"truncated worker-count recorded input");
                const auto ExpectedBytes=GroundworkExpectedBytes(Input);Require(ExpectedBytes.has_value(),"worker-count recorded per-request lattice invalid");
                const auto Before=Clock::now();auto J=(*P)->Submit(Input);const auto After=Clock::now();
                Require(J&&*J,"worker-count recorded numerical input admission failed");
                Pending.push_back({Submitted++,*ExpectedBytes,*J,Before,After,{}});CheckBounds();Progress=true;
            }
            unsigned StillPending{};
            for(auto&Record:Pending)if(!Record.Result){auto A=Record.Job->Poll();
                if(A.Status==ComputeStatus::Pending)++StillPending;
                else{Record.Result=std::move(A);Progress=true;}}
            if(StillPending==2)++BothPendingPolls;
            if(StillPending==Workers)++AllPendingPolls;
            if(!Pending.empty())Require(Clock::now()<Pending.front().Before+std::chrono::seconds(5),"worker-count numerical completion observation deadline");
            if(!Pending.empty()&&Pending.front().Result){
                // A later result may finish first, but baseline and native
                // streams remain in exactly the original request order.
                auto Record=std::move(Pending.front());Pending.pop_front();const auto&A=*Record.Result;
                if(A.Status!=ComputeStatus::Ok)throw std::runtime_error(std::string("worker-count recorded numerical job failed: ")+GetComputeStatusName(A.Status)+" "+A.Diagnostic);
                Require(A.Buffer&&A.Buffer->size()>=16&&A.ProgramIdentity==(*P)->GetIdentity()&&A.PeakVmBytes<=O.MemoryBytes,
                    "worker-count numerical result identity/heap/framing invalid");
                Require(GroundworkResultFrame(*A.Buffer,Record.ExpectedBytes),"worker-count numerical result does not match its original request lattice");
                const auto*Data=A.Buffer->data();const auto N=Record.ExpectedBytes;
                std::vector<std::uint8_t>Reference(N);Require(bool(Expected.read(reinterpret_cast<char*>(Reference.data()),N)),"truncated worker-count baseline sample stream");
                Require(std::equal(Reference.begin(),Reference.end(),Data+16),"isolated worker VMs changed recorded packed density/material bytes");
                Require(Record.Index==Count,"worker-count numerical output order changed");
                Native.write(reinterpret_cast<const char*>(Data+16),N);Require(bool(Native),"worker-count native numerical output write failed");
                const auto Before=Seconds(Record.Before),After=Seconds(Record.After);
                const Interval Current{Before+A.QueueSeconds,After+A.QueueSeconds,Before+A.QueueSeconds+A.ExecutionSeconds,After+A.QueueSeconds+A.ExecutionSeconds};
                const auto Shared=Previous?std::max(0.,std::min(Previous->EarliestEnd,Current.EarliestEnd)-std::max(Previous->LatestStart,Current.LatestStart)):0.;
                // Submit brackets native Created. This lower bound proves
                // overlapping execution intervals, rather than inferring them
                // from two queued/Pending handles. It does not prove CPU-core use.
                if(Shared>0.000001){++OverlappingPairs;Overlap+=Shared;}
                double AllShared=0;
                if(Workers>1&&Window.size()==Workers-1){
                    auto LatestStart=Current.LatestStart,EarliestEnd=Current.EarliestEnd;
                    for(const auto&Old:Window){LatestStart=std::max(LatestStart,Old.LatestStart);EarliestEnd=std::min(EarliestEnd,Old.EarliestEnd);}
                    AllShared=std::max(0.,EarliestEnd-LatestStart);if(AllShared>0.000001)++AllWorkerOverlapGroups;
                }
                Timings<<Count<<','<<N<<','<<A.QueueSeconds<<','<<A.ExecutionSeconds<<','<<A.PeakVmBytes<<','<<Before<<','<<After<<','
                    <<Current.EarliestStart<<','<<Current.LatestStart<<','<<Current.EarliestEnd<<','<<Current.LatestEnd<<','<<Shared<<','<<AllShared<<'\n';
                Require(bool(Timings),"worker-count numerical timing write failed");Previous=Current;
                Window.push_back(Current);while(Window.size()>=Workers)Window.pop_front();
                ++Count;Bytes+=N;Peak=std::max(Peak,A.PeakVmBytes);Queue+=A.QueueSeconds;Execution+=A.ExecutionSeconds;Record.Job->Consume();Progress=true;
            }
            CheckBounds();if(!Progress)std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        Require(Count==597&&Bytes==149030100&&Expected.peek()==std::char_traits<char>::eof(),"worker-count recorded numerical corpus incomplete or contains extra bytes");
        Require(MaximumPending==Workers&&MaximumReserved==Workers&&(Workers==1||AllWorkerOverlapGroups>0),
            "numerical replay did not establish the selected bound and actual all-worker execution overlap");
        Native.flush();Timings.flush();Require(Native&&Timings,"worker-count numerical output flush failed");
        DrainTransfers(R);(*P)->Close();R.Shutdown();const auto Final=R.GetInfo();
        Require(Final.ReservedJobs==0&&Final.ReservedTransferBytes==0&&Final.GlobalVmSlots==0&&Final.GlobalHeapReservation==0&&Final.GlobalSnapshotReservation==0,"worker-count numerical owners did not actually drain");
        std::cout<<"[Compute:Groundwork"<<Name<<"] PASS Requests="<<Count<<" PackedBytes="<<Bytes<<" Workers="<<Workers<<" MemoryBytesPerVm="<<O.MemoryBytes
            <<" MaximumOutstandingJobs="<<MaximumPending<<" MaximumReservedJobs="<<MaximumReserved<<" BothPendingPolls="<<BothPendingPolls
            <<" AllPendingPolls="<<AllPendingPolls<<" AllWorkerOverlapGroups="<<AllWorkerOverlapGroups
            <<" OverlappingAdjacentPairs="<<OverlappingPairs<<" GuaranteedOverlapSeconds="<<Overlap<<" WallSeconds="<<Seconds(Clock::now())
            <<" QueueSeconds="<<Queue<<" ExecutionSeconds="<<Execution<<" MaximumIndividualVmPeakBytes="<<Peak
            <<" exact recorded numerical bytes only; per-VM cache counters unconstrained; no Terrain/gameplay qualification\n";
    }
    void TestGroundworkWorkerComparison(const std::filesystem::path&Root,const std::filesystem::path&Corpus,const std::filesystem::path&Output){
        Require(!std::filesystem::exists(Output)||(std::filesystem::is_directory(Output)&&std::filesystem::is_empty(Output)),
            "worker comparison requires a fresh empty output directory");
        for(const auto Workers:{1u,2u,4u})TestGroundworkWorkers(Root,Corpus,Output/("Workers"+std::to_string(Workers)),Workers);
    }
}
int main(int Argc,char**Argv){try{
    if(Argc==5&&std::string_view(Argv[1])=="--groundwork-exterior"){TestGroundworkExterior(Argv[2],Argv[3],Argv[4]);return 0;}
    if(Argc==5&&std::string_view(Argv[1])=="--groundwork-two-vm"){TestGroundworkWorkers(Argv[2],Argv[3],Argv[4],2);return 0;}
    if(Argc==5&&std::string_view(Argv[1])=="--groundwork-four-vm"){TestGroundworkWorkers(Argv[2],Argv[3],Argv[4],4);return 0;}
    if(Argc==5&&std::string_view(Argv[1])=="--groundwork-eight-vm"){TestGroundworkWorkers(Argv[2],Argv[3],Argv[4],8);return 0;}
    if(Argc==5&&std::string_view(Argv[1])=="--groundwork-worker-comparison"){TestGroundworkWorkerComparison(Argv[2],Argv[3],Argv[4]);return 0;}
    if(Argc==4&&std::string_view(Argv[1])=="--groundwork"){TestGroundwork(Argv[2],Argv[3]);return 0;}
    BootstrapNativeRuntimeSchema();
    if(Argc==2&&std::string_view(Argv[1])=="--builtin-policy"){TestBuiltinPolicy();TestIsolationAndCopies();TestModuleClosure();return 0;}
    if(Argc==2&&std::string_view(Argv[1])=="--four-workers"){TestFourWorkers();TestFourWorkerBinding();return 0;}
    if(Argc==2&&std::string_view(Argv[1])=="--eight-workers"){TestWorkerEnvelope(8);return 0;}
    if(Argc==2&&std::string_view(Argv[1])=="--admitted-queue"){TestAdmittedQueueWithoutPump();return 0;}
    TestBuiltinPolicy();TestIsolationAndCopies();TestLongLivedHeap();TestModuleClosure();TestQuotasAndRetainedHandles();TestFourWorkers();TestAdmittedQueueWithoutPump();TestFailuresAndOwnerFence();TestPublicBindingAndSnapshot();TestFourWorkerBinding();
    std::cout<<"[Compute:Tests] PASS isolated buffers/modules, snapshots, quotas, cancellation, retained handles and owner observation fences\n";return 0;
}catch(const std::exception&Error){std::cerr<<"[Compute:Tests] "<<Error.what()<<'\n';return 1;}}
