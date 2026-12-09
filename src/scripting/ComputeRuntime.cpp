#include "gargantuan/scripting/ComputeRuntime.hpp"
#include "terrain/ThroughputTrace.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/JobSystem.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "DiagnosticText.hpp"
#include "ComputeBuiltinPolicy.hpp"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <lua.h>
#include <lualib.h>
#include <map>
#include <mutex>
#include <stop_token>

namespace gargantuan {
    namespace ComputeDetail {
        using Clock=std::chrono::steady_clock;
        constexpr std::size_t MiB=1024u*1024u,SnapshotReservation=ComputeRuntime::MaximumSnapshotBytes+256u*1024u;
        constexpr std::size_t IoReservation=2*ComputeRuntime::MaximumBufferBytes+4096;
        struct ProcessLedger { std::mutex Mutex; std::size_t Slots{},Heap{},Snapshots{}; };
        std::shared_ptr<ProcessLedger> GlobalLedger(){static const auto Value=std::make_shared<ProcessLedger>();return Value;}
        struct ProcessLease {
            std::shared_ptr<ProcessLedger> Ledger;std::size_t Slots{},Heap{};bool Held{};
            ~ProcessLease(){if(Held){std::scoped_lock Lock(Ledger->Mutex);Ledger->Slots-=Slots;Ledger->Heap-=Heap;Ledger->Snapshots-=SnapshotReservation;}}
        };
        struct IoLedger { std::mutex Mutex; std::size_t Jobs{},Bytes{}; };
        struct IoLease {
            std::shared_ptr<IoLedger> Ledger;
            ~IoLease(){if(Ledger){std::scoped_lock Lock(Ledger->Mutex);--Ledger->Jobs;Ledger->Bytes-=IoReservation;}}
        };
        // Reservations precede payload members so reverse destruction releases
        // snapshots and transfers before returning their ledger capacity.
        struct Program { std::shared_ptr<ProcessLease> Lease;ComputeProgram Value;bool CheckedBuiltins{}; };
        struct Job {
            mutable std::mutex Mutex;std::shared_ptr<std::atomic<bool>> RuntimeStop,PoolStop;
            std::shared_ptr<IoLease> Lease;
            std::stop_source Stop;Clock::time_point Created,Deadline;ComputeResult Result;
            std::shared_ptr<const std::vector<std::uint8_t>> Input;
            bool Running{},Done{},Consumed{};
        };
        // Like the existing disposable PreRun VM, this tag must escape script
        // pcall/xpcall. No catch-all native callback wrapper is used in this VM.
        struct Interrupted {};
        bool Stopped(const Job&J){return J.Stop.stop_requested()||J.RuntimeStop->load()||J.PoolStop->load();}
        ComputeStatus StoppedStatus(const Job&J){return J.RuntimeStop->load()||J.PoolStop->load()?ComputeStatus::Retired:ComputeStatus::Canceled;}
        std::string Diagnostic(lua_State*L){std::size_t N{};const auto*S=lua_tolstring(L,-1,&N);return S?BoundedDiagnosticText({S,N},1024):"[Compute:Execution] Worker failed";}
        bool PathValid(std::string_view P){
            if(P.empty()||P.size()>128||P.front()=='/'||P.back()=='/')return false;
            std::size_t Start{};
            while(Start<P.size()){
                auto End=P.find('/',Start);if(End==std::string_view::npos)End=P.size();
                const auto Part=P.substr(Start,End-Start);if(Part.empty()||Part=="."||Part=="..")return false;
                for(auto C:Part)if(!((C>='a'&&C<='z')||(C>='A'&&C<='Z')||(C>='0'&&C<='9')||C=='_'||C=='-'||C=='.'))return false;
                Start=End+1;
            }return true;
        }
        std::string Resolve(std::string_view Current,std::string_view Request){
            if(Request.empty()||Request.size()>128||Request.front()=='/'||Request.front()=='@'||Request.find('\\')!=Request.npos)return {};
            std::string Joined;
            if(Request.starts_with("./")||Request.starts_with("../")){
                const auto Slash=Current.rfind('/');if(Slash!=Current.npos)Joined=std::string(Current.substr(0,Slash+1));
            }
            Joined+=Request;std::vector<std::string_view> Parts;std::size_t Start{};
            while(Start<=Joined.size()){
                auto End=Joined.find('/',Start);if(End==Joined.npos)End=Joined.size();
                const auto Part=std::string_view(Joined).substr(Start,End-Start);
                if(Part==".."){if(Parts.empty())return {};Parts.pop_back();}
                else if(Part!="."){if(Part.empty())return {};Parts.push_back(Part);}
                if(End==Joined.size())break;Start=End+1;
            }
            std::string Value;for(auto Part:Parts){if(!Value.empty())Value+='/';Value+=Part;}
            return PathValid(Value)?Value:std::string{};
        }
        struct Vm {
            std::shared_ptr<const Program> Source;std::shared_ptr<Job> Active;
            lua_State*L{};std::size_t Allocated{},Peak{},Limit{};ComputeStatus Failure{ComputeStatus::Ok};
            unsigned UntilCheck{1};int EntryReference{LUA_NOREF};bool Initializing{};
            std::map<std::string,int> Modules;std::vector<std::string> Loading;
            std::shared_ptr<const std::vector<std::uint8_t>> Output;
            explicit Vm(std::shared_ptr<const Program>P,std::size_t Bytes):Source(std::move(P)),Limit(Bytes){}
            ~Vm(){if(L){lua_callbacks(L)->interrupt=nullptr;lua_close(L);}}
            static void*Allocate(void*Context,void*Pointer,std::size_t Old,std::size_t New){
                auto&V=*static_cast<Vm*>(Context);
                const auto Retained=Pointer?V.Allocated-std::min(Old,V.Allocated):V.Allocated;
                if(!New){std::free(Pointer);V.Allocated=Retained;return nullptr;}
                if(New>V.Limit-std::min(V.Limit,Retained)){V.Failure=ComputeStatus::MemoryLimitExceeded;return nullptr;}
                auto*Next=std::realloc(Pointer,New);
                if(!Next){V.Failure=ComputeStatus::MemoryLimitExceeded;return nullptr;}
                V.Allocated=Retained+New;V.Peak=std::max(V.Peak,V.Allocated);return Next;
            }
            static Vm&Get(lua_State*State){return *static_cast<Vm*>(lua_callbacks(State)->userdata);}
            static void Interrupt(lua_State*State,int Gc){
                if(Gc>=0)return;auto&V=Get(State);if(--V.UntilCheck)return;V.UntilCheck=512;
                if(V.Failure!=ComputeStatus::Ok||Stopped(*V.Active)||Clock::now()>=V.Active->Deadline){
                    if(V.Failure==ComputeStatus::Ok)V.Failure=Stopped(*V.Active)?StoppedStatus(*V.Active):ComputeStatus::DeadlineExceeded;
                    lua_callbacks(State)->interrupt=nullptr;throw Interrupted{};
                }
            }
            int Import(std::string Name){
                if(const auto At=Modules.find(Name);At!=Modules.end()){lua_getref(L,At->second);return 1;}
                if(std::ranges::find(Loading,Name)!=Loading.end()||Loading.size()>=ComputeRuntime::MaximumModules)
                    luaL_error(L,"[Compute:Require] Cyclic module dependency");
                const auto At=std::ranges::find(Source->Value.Modules,Name,&ComputeModule::Path);
                if(At==Source->Value.Modules.end())luaL_error(L,"[Compute:Require] Module is outside the immutable snapshot");
                Loading.push_back(Name);
                // Each module owns its require path even when a returned
                // closure imports another module after initial loading.
                lua_newtable(L);const auto Environment=lua_gettop(L);
                lua_newtable(L);lua_pushvalue(L,LUA_GLOBALSINDEX);lua_setfield(L,-2,"__index");lua_setreadonly(L,-1,true);lua_setmetatable(L,Environment);
                lua_pushlstring(L,Name.data(),Name.size());lua_pushcclosure(L,Require,"Compute.require",1);lua_setfield(L,Environment,"require");
                lua_setreadonly(L,Environment,true);
                // The allowed library surface differs from stock Luau. Keep
                // builtin fastcall assumptions disabled so a captured program
                // cannot bypass an intentionally omitted operation.
                lua_setsafeenv(L,Environment,false);
                const auto Loaded=luau_load(L,("=Compute/"+Name).c_str(),At->Bytecode.data(),At->Bytecode.size(),Environment);
                if(Loaded==LUA_OK){
                    if(Source->CheckedBuiltins){
                        const auto*Closure=static_cast<const ::Closure*>(lua_topointer(L,-1));
                        std::size_t Remaining=ComputeRuntime::MaximumSnapshotBytes/sizeof(Instruction);
                        const bool Allowed=Closure&&!Closure->isC&&HasComputeBuiltins(Closure->l.p,Remaining);
                        if(Allowed)lua_setsafeenv(L,Environment,true);
                        terrain::trace::Event("ComputeBuiltinPolicy",Allowed,0,0,0,0,Remaining);
                    }
                }
                lua_remove(L,Environment);
                if(Loaded!=LUA_OK){Loading.pop_back();lua_error(L);}
                const auto Status=lua_pcall(L,0,1,0);Loading.pop_back();
                if(Status!=LUA_OK)lua_error(L);
                if(lua_isnil(L,-1))luaL_error(L,"[Compute:Require] Module returned nil");
                Modules.emplace(std::move(Name),lua_ref(L,-1));return 1;
            }
            static int Require(lua_State*State){
                auto&V=Get(State);std::size_t N{};
                if(lua_type(State,1)!=LUA_TSTRING)luaL_error(State,"[Compute:Require] Expected snapshot module path");
                const auto*P=lua_tolstring(State,1,&N);
                const auto*Caller=lua_tostring(State,lua_upvalueindex(1));
                auto Name=Resolve(Caller?std::string_view(Caller):std::string_view(V.Source->Value.Entry),{P,N});
                if(Name.empty())luaL_error(State,"[Compute:Require] Invalid snapshot module path");
                return V.Import(std::move(Name));
            }
            static int Initialize(lua_State*State){
                // Persistent numerical caches share a hard allocator quota.
                // Keep automatic GC headroom below the stock 200% heap goal.
                lua_gc(State,LUA_GCSETGOAL,125);
                lua_pop(State,luaopen_base(State));lua_pop(State,luaopen_math(State));lua_pop(State,luaopen_string(State));
                lua_pop(State,luaopen_table(State));lua_pop(State,luaopen_utf8(State));lua_pop(State,luaopen_bit32(State));lua_pop(State,luaopen_buffer(State));
                const auto Whitelist=[&](int Index,std::initializer_list<std::string_view> Allowed){
                    std::vector<std::string> Remove;lua_pushnil(State);
                    while(lua_next(State,Index)){const auto*Name=lua_tostring(State,-2);
                        if(Name&&std::ranges::find(Allowed,std::string_view(Name))==Allowed.end())Remove.emplace_back(Name);lua_pop(State,1);}
                    for(const auto&Name:Remove){lua_pushnil(State);lua_setfield(State,Index,Name.c_str());}
                };
                Whitelist(LUA_GLOBALSINDEX,{"assert","error","pcall","xpcall","type","typeof","tonumber","tostring","select","pairs","ipairs","next","unpack",
                    "math","string","table","utf8","bit32","buffer"});
                lua_getglobal(State,"string");Whitelist(lua_gettop(State),{"byte","char","len","sub","format"});lua_pop(State,1);
                lua_getglobal(State,"table");Whitelist(lua_gettop(State),{"create","clone","freeze","isfrozen","clear","insert","remove","concat","move","unpack","find","pack"});lua_pop(State,1);
                lua_getglobal(State,"math");Whitelist(lua_gettop(State),{"abs","acos","asin","atan2","atan","ceil","cosh","cos","deg","exp","floor","fmod","frexp",
                    "log10","log","max","min","modf","pow","rad","sinh","sin","sqrt","tanh","tan","clamp","sign","round","lerp","isnan","isinf","isfinite","pi","huge"});lua_pop(State,1);
                lua_pushcfunction(State,Require,"Compute.require");lua_setglobal(State,"require");luaL_sandbox(State);return 0;
            }
            static int Execute(lua_State*State){
                auto&V=Get(State);
                if(V.EntryReference==LUA_NOREF){
                    V.Initializing=true;V.Import(V.Source->Value.Entry);
                    if(!lua_isfunction(State,-1))luaL_error(State,"[Compute:Entry] Entry module must return a function");
                    V.EntryReference=lua_ref(State,-1);lua_pop(State,1);V.Initializing=false;
                }
                lua_getref(State,V.EntryReference);
                const auto&Input=*V.Active->Input;auto*Bytes=lua_newbuffer(State,Input.size());
                if(!Input.empty())std::memcpy(Bytes,Input.data(),Input.size());
                lua_call(State,1,1);
                if(lua_type(State,-1)!=LUA_TBUFFER){V.Failure=ComputeStatus::InvalidOutput;luaL_error(State,"[Compute:Output] Expected one buffer");}
                std::size_t Size{};const auto*Value=static_cast<const std::uint8_t*>(lua_tobuffer(State,-1,&Size));
                if(Size>ComputeRuntime::MaximumBufferBytes){V.Failure=ComputeStatus::InvalidOutput;luaL_error(State,"[Compute:Output] Buffer exceeds the result limit");}
                V.Output=Size?std::make_shared<const std::vector<std::uint8_t>>(Value,Value+Size):std::make_shared<const std::vector<std::uint8_t>>();
                lua_pop(State,1);return 0;
            }
            static int Maintain(lua_State*State){lua_gc(State,LUA_GCSTEP,64);return 0;}
            ComputeStatus Run(const std::shared_ptr<Job>&J){
                Active=J;Output.reset();Failure=ComputeStatus::Ok;UntilCheck=1;Peak=Allocated;
                if(!L){
                    L=lua_newstate(Allocate,this);if(!L){Failure=ComputeStatus::MemoryLimitExceeded;return Failure;}
                    lua_callbacks(L)->userdata=this;lua_callbacks(L)->interrupt=Interrupt;
                    if(lua_cpcall(L,Initialize,nullptr)!=LUA_OK){if(Failure==ComputeStatus::Ok)Failure=ComputeStatus::ModuleError;return Failure;}
                }
                lua_callbacks(L)->interrupt=Interrupt;
                const auto Status=lua_cpcall(L,Execute,nullptr);
                if(Failure!=ComputeStatus::Ok)return Failure;
                if(Status!=LUA_OK)return Initializing?ComputeStatus::ModuleError:ComputeStatus::RuntimeError;
                if(Stopped(*J))return StoppedStatus(*J);
                if(Clock::now()>=J->Deadline)return ComputeStatus::DeadlineExceeded;
                // Output is already copied into its separate native IO lease.
                // Release per-call Lua roots before same-owner maintenance;
                // never collect/retry from the quota allocator or clear its latch.
                lua_settop(L,0);
                const auto Maintained=lua_cpcall(L,Maintain,nullptr);
                if(Failure!=ComputeStatus::Ok)return Failure;
                if(Maintained!=LUA_OK)return ComputeStatus::RuntimeError;
                if(Stopped(*J))return StoppedStatus(*J);
                if(Clock::now()>=J->Deadline)return ComputeStatus::DeadlineExceeded;
                return ComputeStatus::Ok;
            }
        };
        struct Slot {std::atomic<bool>Busy{};std::unique_ptr<Vm>Machine;std::shared_ptr<const Program>Source;std::size_t Heap{};};
        struct Pool {
            std::weak_ptr<Runtime>Owner;std::shared_ptr<std::atomic<bool>>Stop=std::make_shared<std::atomic<bool>>(false);
            std::shared_ptr<const Program>Source;std::string Identity;ComputeOptions Options;std::function<bool()>OwnerCurrent;
            // Main alone admits jobs and evaluates OwnerCurrent. Workers may
            // only take already admitted immutable jobs from this bounded FIFO.
            std::mutex QueueMutex;
            std::vector<std::shared_ptr<Slot>>Slots;std::deque<std::shared_ptr<Job>>Pending;
        };
        struct Runtime {
            JobSystem Jobs{ComputeRuntime::MaximumWorkers,JobSystem::StartPolicy::OnFirstSubmission};
            std::shared_ptr<std::atomic<bool>>Stop=std::make_shared<std::atomic<bool>>(false);
            std::shared_ptr<IoLedger>Io=std::make_shared<IoLedger>();std::vector<std::weak_ptr<Pool>>Pools;
            std::vector<std::weak_ptr<Job>>Tracked;
        };
        void Retire(const std::shared_ptr<Job>&J){
            J->Stop.request_stop();std::scoped_lock Lock(J->Mutex);
            if(J->Running&&!J->Done)return;
            J->Result.Status=J->Consumed?ComputeStatus::Consumed:ComputeStatus::Retired;J->Result.Buffer.reset();J->Input.reset();J->Lease.reset();J->Done=true;
        }
        void Close(const std::shared_ptr<Pool>&P){
            if(P->Stop->exchange(true))return;
            {std::scoped_lock Lock(P->QueueMutex);
                for(auto&J:P->Pending)Retire(J);P->Pending.clear();P->Slots.clear();P->Source.reset();}
            P->OwnerCurrent={};
            if(auto R=P->Owner.lock())for(auto&W:R->Tracked)if(auto J=W.lock();J&&J->PoolStop==P->Stop)Retire(J);
        }
        // Caller holds QueueMutex. Inspect at most the unchanged eight admitted
        // jobs; canceled/expired inputs never enter a VM. No owner callback,
        // runtime tracking container or authoritative world crosses this seam.
        std::shared_ptr<Job> TakePending(const std::shared_ptr<Runtime>&R,const std::shared_ptr<Pool>&P){
            if(R->Stop->load()||P->Stop->load())return {};
            while(!P->Pending.empty()){
                auto J=std::move(P->Pending.front());P->Pending.pop_front();
                std::scoped_lock Lock(J->Mutex);
                if(Stopped(*J)||Clock::now()>=J->Deadline){
                    J->Result.Status=Stopped(*J)?StoppedStatus(*J):ComputeStatus::DeadlineExceeded;
                    J->Result.QueueSeconds=std::chrono::duration<double>(Clock::now()-J->Created).count();J->Input.reset();J->Done=true;continue;
                }
                J->Running=true;return J;
            }
            return {};
        }
        void Dispatch(const std::shared_ptr<Runtime>&R,const std::shared_ptr<Pool>&P){
            std::scoped_lock Lock(P->QueueMutex);
            if(R->Stop->load()||P->Stop->load())return;
            for(auto&S:P->Slots){
                if(P->Pending.empty())break;if(S->Busy.load(std::memory_order_acquire))continue;
                auto J=TakePending(R,P);if(!J)break;
                S->Busy.store(true,std::memory_order_release);
                // One existing executor task retains exclusive ownership of its
                // slot across a handoff. All per-call result/lease state is
                // destroyed before taking another job; results still await Main.
                try{R->Jobs.Submit([R,P,S,J]()mutable{for(;;){
                  {
                    terrain::trace::Scope Trace("ComputeExecution");
                    const auto Lease=J->Lease;const auto Started=Clock::now();ComputeStatus Status=ComputeStatus::Ok;
                    std::string Error;std::shared_ptr<const std::vector<std::uint8_t>>Output;std::size_t Peak{};
                    ScriptSecurityContext Security;Security.Domain=ScriptExecutionDomain::Server;Security.AllowsTaskSchedulerYield=false;
                    ScriptSecurityScope Scope(Security);
                    try{
                        if(Stopped(*J))Status=StoppedStatus(*J);
                        else if(Started>=J->Deadline)Status=ComputeStatus::DeadlineExceeded;
                        else{
                            if(!S->Machine)S->Machine=std::make_unique<Vm>(S->Source,S->Heap);
                            Status=S->Machine->Run(J);Peak=S->Machine->Peak;
                            if(Status==ComputeStatus::Ok)Output=std::move(S->Machine->Output);
                            else if(S->Machine->L)Error=Diagnostic(S->Machine->L);
                        }
                    }catch(const Interrupted&){Status=S->Machine->Failure;Peak=S->Machine->Peak;}
                    catch(const std::bad_alloc&){Status=ComputeStatus::MemoryLimitExceeded;}
                    catch(const std::exception&){Status=ComputeStatus::RuntimeError;Error="[Compute:Execution] Native worker failure";}
                    catch(...){Status=ComputeStatus::RuntimeError;Error="[Compute:Execution] Unknown worker failure";}
                    if(Status!=ComputeStatus::Ok)S->Machine.reset();
                    else{S->Machine->Active.reset();S->Machine->Output.reset();}
                    {std::scoped_lock Lock(J->Mutex);
                        if(Stopped(*J)){Status=StoppedStatus(*J);Output.reset();}
                        J->Result.Status=Status;J->Result.Buffer=std::move(Output);J->Result.Diagnostic=std::move(Error);
                        J->Result.QueueSeconds=std::chrono::duration<double>(Started-J->Created).count();
                        J->Result.ExecutionSeconds=std::chrono::duration<double>(Clock::now()-Started).count();J->Result.PeakVmBytes=Peak;
                        // No native input owner survives Done. Poll may now
                        // allocate one Main Lua output copy: native result +
                        // that copy fit the separately reserved2MiB payload.
                        J->Input.reset();
                        if(J->RuntimeStop->load()||J->PoolStop->load())J->Lease.reset();
                        // The worker-local Lease still pins the reservation
                        // through this actual tail; retained closed handles do
                        // not keep an already retired IO permit afterward.
                        J->Done=true;
                    }
                  }
                  J.reset();
                  {std::scoped_lock QueueLock(P->QueueMutex);
                    J=TakePending(R,P);
                    if(!J){
                        // No VM access follows release. Main's dispatcher uses
                        // this same lock, so a concurrent admission cannot lose
                        // its wakeup or acquire a still-accessed VM.
                        S->Busy.store(false,std::memory_order_release);return;
                    }
                    terrain::trace::Event("ComputeQueueHandoff",P->Pending.size(),0,0,0,0,
                        std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-J->Created).count());
                  }
                }});}catch(...){S->Busy.store(false);{std::scoped_lock JobLock(J->Mutex);J->Running=false;}Retire(J);}
            }
        }
    }
    const char*GetComputeStatusName(ComputeStatus S)noexcept{
        switch(S){
#define CASE(Name) case ComputeStatus::Name:return #Name
            CASE(Pending);CASE(Ok);CASE(Consumed);CASE(Unavailable);CASE(InvalidInput);CASE(Canceled);CASE(Retired);
            CASE(DeadlineExceeded);CASE(MemoryLimitExceeded);CASE(ModuleError);CASE(RuntimeError);CASE(InvalidOutput);
#undef CASE
        }return "InvalidInput";
    }
    bool IsComputeModulePath(std::string_view Path)noexcept{return ComputeDetail::PathValid(Path);}
    ComputeJob::ComputeJob(std::shared_ptr<ComputeDetail::Job>S,std::weak_ptr<ComputeDetail::Pool>P):State(std::move(S)),Issuer(std::move(P)){}
    ComputeResult ComputeJob::Poll()const{
        AssertAuthoritativeMutation("[Compute:Poll]");
        if(auto P=Issuer.lock();P&&P->OwnerCurrent&&!P->OwnerCurrent())ComputeDetail::Close(P);
        std::scoped_lock Lock(State->Mutex);auto R=State->Result;
        if(!State->Consumed&&(State->RuntimeStop->load()||State->PoolStop->load())){R.Status=ComputeStatus::Retired;R.Buffer.reset();}
        R.Retention=State->Lease;return R;
    }
    bool ComputeJob::Cancel()noexcept{std::scoped_lock Lock(State->Mutex);return !State->Done&&State->Stop.request_stop();}
    void ComputeJob::Consume(){AssertAuthoritativeMutation("[Compute:Consume]");std::scoped_lock Lock(State->Mutex);
        if(!State->Done)return;State->Result.Buffer.reset();State->Result.Diagnostic.clear();State->Result.Status=ComputeStatus::Consumed;State->Lease.reset();State->Consumed=true;}
    ComputePool::ComputePool(std::shared_ptr<ComputeDetail::Pool>S):State(std::move(S)){}
    ComputePool::~ComputePool(){Close();}
    void ComputePool::Close()noexcept{ComputeDetail::Close(State);}
    const std::string&ComputePool::GetIdentity()const noexcept{return State->Identity;}
    std::expected<std::shared_ptr<ComputeJob>,ComputeStatus>ComputePool::Submit(std::span<const std::uint8_t>Input){
        AssertAuthoritativeMutation("[Compute:Submit]");auto R=State->Owner.lock();
        if(!R||R->Stop->load()||State->Stop->load())return std::unexpected(ComputeStatus::Retired);
        if(State->OwnerCurrent&&!State->OwnerCurrent()){Close();return std::unexpected(ComputeStatus::Retired);}
        if(Input.size()>ComputeRuntime::MaximumBufferBytes)return std::unexpected(ComputeStatus::InvalidInput);
        std::shared_ptr<ComputeDetail::IoLease>Lease;
        {std::scoped_lock Lock(R->Io->Mutex);if(R->Io->Jobs>=ComputeRuntime::MaximumJobs)return std::unexpected(ComputeStatus::Unavailable);
            Lease=std::make_shared<ComputeDetail::IoLease>();Lease->Ledger=R->Io;++R->Io->Jobs;R->Io->Bytes+=ComputeDetail::IoReservation;}
        try{
            auto J=std::make_shared<ComputeDetail::Job>();J->Lease=std::move(Lease);J->RuntimeStop=R->Stop;J->PoolStop=State->Stop;
            J->Created=ComputeDetail::Clock::now();J->Deadline=J->Created+State->Options.Deadline;J->Result.ProgramIdentity=State->Identity;
            J->Input=Input.empty()?std::make_shared<const std::vector<std::uint8_t>>():std::make_shared<const std::vector<std::uint8_t>>(Input.begin(),Input.end());
            auto Handle=std::shared_ptr<ComputeJob>(new ComputeJob(J,State));
            std::erase_if(R->Tracked,[](const auto&W){auto V=W.lock();if(!V)return true;std::scoped_lock Lock(V->Mutex);return !V->Lease;});
            R->Tracked.push_back(J);
            {std::scoped_lock Lock(State->QueueMutex);State->Pending.push_back(J);}
            ComputeDetail::Dispatch(R,State);
            return Handle;
        }catch(const std::bad_alloc&){return std::unexpected(ComputeStatus::MemoryLimitExceeded);}
    }
    ComputeRuntime::ComputeRuntime():State(std::make_shared<ComputeDetail::Runtime>()){}
    ComputeRuntime::~ComputeRuntime(){Shutdown();}
    bool ComputeRuntime::IsStopped()const noexcept{return State->Stop->load();}
    std::expected<std::shared_ptr<ComputePool>,ComputeStatus>ComputeRuntime::CreatePool(ComputeOptions O,Capture CaptureProgram,std::function<bool()>OwnerCurrent){
        AssertAuthoritativeMutation("[Compute:CreatePool]");using namespace ComputeDetail;
        if(State->Stop->load())return std::unexpected(ComputeStatus::Retired);
        if(!CaptureProgram||O.Workers<1||O.Workers>MaximumWorkers||O.MemoryBytes<4*MiB||O.MemoryBytes>64*MiB||O.Deadline.count()<1||O.Deadline.count()>2000)
            return std::unexpected(ComputeStatus::InvalidInput);
        auto Lease=std::make_shared<ProcessLease>();Lease->Ledger=GlobalLedger();Lease->Slots=O.Workers;Lease->Heap=O.MemoryBytes*O.Workers;
        {std::scoped_lock Lock(Lease->Ledger->Mutex);
            if(O.Workers>MaximumWorkers-Lease->Ledger->Slots||Lease->Heap>MaximumProcessHeapBytes-Lease->Ledger->Heap||SnapshotReservation>4*SnapshotReservation-Lease->Ledger->Snapshots)
                return std::unexpected(ComputeStatus::Unavailable);
            Lease->Ledger->Slots+=O.Workers;Lease->Ledger->Heap+=Lease->Heap;Lease->Ledger->Snapshots+=SnapshotReservation;Lease->Held=true;}
        try{
            auto Captured=CaptureProgram();if(!Captured)return std::unexpected(Captured.error());
            if(Captured->Modules.empty()||Captured->Modules.size()>MaximumModules||!PathValid(Captured->Entry)||Captured->Identity.empty()||Captured->Identity.size()>128)
                return std::unexpected(ComputeStatus::InvalidInput);
            std::size_t Bytes{};std::string Previous;
            for(const auto&M:Captured->Modules){if(!PathValid(M.Path)||(!Previous.empty()&&Previous>=M.Path)||M.Bytecode.empty()||
                M.Bytecode.size()>MaximumSnapshotBytes-Bytes)return std::unexpected(ComputeStatus::InvalidInput);Bytes+=M.Bytecode.size();Previous=M.Path;}
            if(std::ranges::find(Captured->Modules,Captured->Entry,&ComputeModule::Path)==Captured->Modules.end())return std::unexpected(ComputeStatus::InvalidInput);
            auto Source=std::make_shared<Program>();Source->Value=std::move(*Captured);Source->Lease=std::move(Lease);
            const auto*BuiltinPolicy=std::getenv("GARGANTUAN_COMPUTE_CHECKED_BUILTINS");
            Source->CheckedBuiltins=BuiltinPolicy&&std::string_view(BuiltinPolicy)=="Enabled";
            auto P=std::make_shared<Pool>();P->Source=Source;P->Identity=Source->Value.Identity;P->Owner=State;P->Options=O;P->OwnerCurrent=std::move(OwnerCurrent);
            for(std::size_t I=0;I<O.Workers;++I){auto S=std::make_shared<Slot>();S->Source=Source;S->Heap=O.MemoryBytes;P->Slots.push_back(std::move(S));}
            std::erase_if(State->Pools,[](const auto&W){auto V=W.lock();return !V||V->Stop->load();});State->Pools.push_back(P);
            return std::shared_ptr<ComputePool>(new ComputePool(std::move(P)));
        }catch(const std::bad_alloc&){return std::unexpected(ComputeStatus::MemoryLimitExceeded);}
        catch(const std::exception&){return std::unexpected(ComputeStatus::ModuleError);}
    }
    void ComputeRuntime::Pump(){AssertAuthoritativeMutation("[Compute:Pump]");if(IsStopped())return;
        std::erase_if(State->Pools,[](const auto&W){auto V=W.lock();return !V||V->Stop->load();});
        for(auto&W:State->Pools)if(auto P=W.lock()){if(P->OwnerCurrent&&!P->OwnerCurrent())ComputeDetail::Close(P);else ComputeDetail::Dispatch(State,P);}}
    void ComputeRuntime::Shutdown(){
        if(State->Stop->exchange(true))return;for(auto&W:State->Pools)if(auto P=W.lock())ComputeDetail::Close(P);
        for(auto&W:State->Tracked)if(auto J=W.lock())ComputeDetail::Retire(J);
        State->Jobs.Shutdown(true);
        for(auto&W:State->Tracked)if(auto J=W.lock())ComputeDetail::Retire(J);
        State->Tracked.clear();State->Pools.clear();
    }
    ComputeRuntimeInfo ComputeRuntime::GetInfo()const{
        AssertAuthoritativeMutation("[Compute:Info]");ComputeRuntimeInfo I;I.TrackedPools=State->Pools.size();I.TrackedJobs=State->Tracked.size();
        {std::scoped_lock Lock(State->Io->Mutex);I.ReservedJobs=State->Io->Jobs;I.ReservedTransferBytes=State->Io->Bytes;}
        const auto Global=ComputeDetail::GlobalLedger();
        {std::scoped_lock Lock(Global->Mutex);I.GlobalVmSlots=Global->Slots;I.GlobalHeapReservation=Global->Heap;I.GlobalSnapshotReservation=Global->Snapshots;}
        return I;
    }
}
