#include "gargantuan/scripting/ComputeRuntime.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/scripting/ModuleResolution.hpp"
#include "gargantuan/scripting/NativeCallback.hpp"
#include "gargantuan/scripting/Userdata.hpp"
#include "gargantuan/classes/ModuleScript.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/assets/AssetTypes.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>

namespace gargantuan {
    G_USERDATA_DECL(ComputePoolHandle,
        std::weak_ptr<ComputeRuntime> Runtime;
        std::shared_ptr<ComputePool> Pool;
    );
    G_USERDATA_DECL(ComputeJobHandle,
        std::weak_ptr<ComputeRuntime> Runtime;
        std::shared_ptr<ComputeJob> Job;
        std::shared_ptr<ComputePool> Pool;
    );
    namespace {
        int Denied(lua_State*L,ComputeStatus Status){lua_pushnil(L);lua_pushstring(L,GetComputeStatusName(Status));return 2;}
        std::shared_ptr<ComputeRuntime> Runtime(lua_State*L,const std::weak_ptr<ComputeRuntime>&Bound){
            auto R=Bound.lock();auto*Vm=ScriptEngine::Get(L);
            if(!R||R->IsStopped()||Vm->IsStopping()||R!=Vm->GetComputeRuntime())
                throw std::runtime_error("[Compute:Access] Handle belongs to a retired or different runtime");
            return R;
        }
        std::optional<std::string> String(lua_State*L,int Index,std::size_t Maximum){
            if(lua_type(L,Index)!=LUA_TSTRING)return {};
            std::size_t N{};const auto*S=lua_tolstring(L,Index,&N);if(!N||N>Maximum)return {};return std::string(S,N);
        }
        std::string Hash(std::string_view Text){
            return AssetContentId::Hash(std::span(reinterpret_cast<const std::uint8_t*>(Text.data()),Text.size())).ToString();
        }
        void Frame(std::string&Target,std::string_view Value){Target+=std::to_string(Value.size());Target+=':';Target.append(Value);}
        int Submit(lua_State*L,ComputePoolHandle*H){
            auto R=Runtime(L,H->Runtime);if(lua_gettop(L)!=2||lua_type(L,2)!=LUA_TBUFFER)return Denied(L,ComputeStatus::InvalidInput);
            std::size_t N{};const auto*P=static_cast<const std::uint8_t*>(lua_tobuffer(L,2,&N));
            if(N>ComputeRuntime::MaximumBufferBytes)return Denied(L,ComputeStatus::InvalidInput);
            // Root the receiver before accepting work or copying input bytes.
            StackValue<ComputeJobHandle>::Push(L,{{},R,{},H->Pool});
            auto*OnStack=static_cast<ComputeJobHandle*>(lua_touserdatatagged(L,-1,static_cast<int>(UserdataTag::ComputeJob)));
            auto Job=H->Pool->Submit({P,N});if(!Job){lua_pop(L,1);return Denied(L,Job.error());}
            OnStack->Job=std::move(*Job);return 1;
        }
        int Close(lua_State*L,ComputePoolHandle*H){(void)Runtime(L,H->Runtime);H->Pool->Close();return 0;}
        int Poll(lua_State*L,ComputeJobHandle*H){
            (void)Runtime(L,H->Runtime);const auto R=H->Job->Poll();lua_createtable(L,0,8);
            lua_pushstring(L,GetComputeStatusName(R.Status));lua_setfield(L,-2,"Status");
            lua_pushlstring(L,R.ProgramIdentity.data(),R.ProgramIdentity.size());lua_setfield(L,-2,"ProgramIdentity");
            lua_pushnumber(L,R.QueueSeconds);lua_setfield(L,-2,"QueueSeconds");
            lua_pushnumber(L,R.ExecutionSeconds);lua_setfield(L,-2,"ExecutionSeconds");
            lua_pushnumber(L,static_cast<double>(R.PeakVmBytes));lua_setfield(L,-2,"PeakVmBytes");
            if(!R.Diagnostic.empty()){lua_pushlstring(L,R.Diagnostic.data(),R.Diagnostic.size());lua_setfield(L,-2,"Diagnostic");}
            if(R.Status==ComputeStatus::Ok&&R.Buffer){auto*P=lua_newbuffer(L,R.Buffer->size());if(!R.Buffer->empty())std::memcpy(P,R.Buffer->data(),R.Buffer->size());lua_setfield(L,-2,"Buffer");}
            lua_setreadonly(L,-1,true);if(R.Status!=ComputeStatus::Pending&&R.Status!=ComputeStatus::Consumed){H->Job->Consume();H->Pool.reset();}return 1;
        }
        int Cancel(lua_State*L,ComputeJobHandle*H){(void)Runtime(L,H->Runtime);lua_pushboolean(L,H->Job->Cancel());return 1;}
        int CreatePool(lua_State*L){
            auto*Vm=ScriptEngine::Get(L);const auto Security=GetCurrentScriptSecurityContext();
            if(Vm->IsStopping())return Denied(L,ComputeStatus::Retired);
            if(!Security.HasCapability(ScriptCapability::ReadDataModel)||lua_gettop(L)<2||lua_gettop(L)>3||!lua_istable(L,1))
                return Denied(L,ComputeStatus::InvalidInput);
            auto Entry=String(L,2,128);if(!Entry||!IsComputeModulePath(*Entry))return Denied(L,ComputeStatus::InvalidInput);
            ComputeOptions Options;
            if(lua_gettop(L)==3&&!lua_isnil(L,3)){
                if(!lua_istable(L,3))return Denied(L,ComputeStatus::InvalidInput);
                lua_pushnil(L);
                while(lua_next(L,3)){
                    auto Key=String(L,-2,32);if(!Key||lua_type(L,-1)!=LUA_TNUMBER)return Denied(L,ComputeStatus::InvalidInput);
                    const auto Number=lua_tonumber(L,-1);
                    if(!std::isfinite(Number)||Number<1||Number>64*1024*1024||std::floor(Number)!=Number)return Denied(L,ComputeStatus::InvalidInput);
                    if(*Key=="Workers")Options.Workers=static_cast<std::size_t>(Number);
                    else if(*Key=="MemoryBytes")Options.MemoryBytes=static_cast<std::size_t>(Number);
                    else if(*Key=="DeadlineMilliseconds")Options.Deadline=std::chrono::milliseconds(static_cast<int>(Number));
                    else return Denied(L,ComputeStatus::InvalidInput);
                    lua_pop(L,1);
                }
            }
            std::map<std::string,std::shared_ptr<ModuleScript>> Modules;
            lua_pushnil(L);
            while(lua_next(L,1)){
                auto Path=String(L,-2,128);
                if(!Path||!IsComputeModulePath(*Path)||Modules.size()>=ComputeRuntime::MaximumModules||!StackValue<std::shared_ptr<Instance>>::Is(L,-1))
                    return Denied(L,ComputeStatus::InvalidInput);
                auto Object=StackValue<std::shared_ptr<Instance>>::From(L,-1);
                if(!Object||Object->GetDestroyed()||Object->IsDestroying()||Object->GetDataModel()!=Vm->DataModel)return Denied(L,ComputeStatus::InvalidInput);
                auto Module=ResolveRequiredModule(Object);if(!Module->HasExecutableCode())return Denied(L,ComputeStatus::ModuleError);
                Modules.emplace(std::move(*Path),std::move(Module));lua_pop(L,1);
            }
            if(Modules.empty()||!Modules.contains(*Entry))return Denied(L,ComputeStatus::InvalidInput);
            std::weak_ptr<Script>Owner=Vm->FindManagedScriptThread(L);
            if(Owner.expired()&&Security.IssuingScript.IsValid())Owner=std::dynamic_pointer_cast<Script>(ObjectRegistry::Get().Lookup(Security.IssuingScript));
            std::function<bool()>Current;
            if(Security.IssuingScript.IsValid()||!Owner.expired())Current=[Owner,Generation=Security.ExecutionGeneration]{auto S=Owner.lock();return S&&S->IsCurrentExecution(Generation);};
            auto R=Vm->GetComputeRuntime();if(!R)return Denied(L,ComputeStatus::Retired);
            StackValue<ComputePoolHandle>::Push(L,{{},R,{}});
            auto*OnStack=static_cast<ComputePoolHandle*>(lua_touserdatatagged(L,-1,static_cast<int>(UserdataTag::ComputePool)));
            auto Pool=R->CreatePool(Options,[&]()->std::expected<ComputeProgram,ComputeStatus>{
                ComputeProgram P;P.Entry=*Entry;P.Modules.reserve(Modules.size());std::size_t Bytes{};
                std::string Identity="ComputeSnapshot1:";Frame(Identity,GetRuntimeScriptCompilerIdentity());Frame(Identity,*Entry);Frame(Identity,std::to_string(Modules.size()));
                for(const auto&[Path,Module]:Modules){
                    Module->CompileBytecode(&Vm->CompileOptions);
                    auto Code=Module->CaptureCompiledBytecode(ComputeRuntime::MaximumSnapshotBytes-Bytes);
                    if(!Code)return std::unexpected(ComputeStatus::ModuleError);
                    Bytes+=Code->size();Frame(Identity,Path);Frame(Identity,std::to_string(Module->GetSourceVersion()));
                    Frame(Identity,std::to_string(Code->size()));Frame(Identity,Hash(*Code));
                    P.Modules.push_back({Path,std::move(*Code)});
                }
                P.Identity=Hash(Identity);return P;
            },std::move(Current));
            if(!Pool){lua_pop(L,1);return Denied(L,Pool.error());}
            OnStack->Pool=std::move(*Pool);return 1;
        }
        int ProtectedCreatePool(lua_State*L){return InvokeNativeCallback(L,[&]{
            try{return CreatePool(L);}catch(const std::bad_alloc&){return Denied(L,ComputeStatus::MemoryLimitExceeded);}
            catch(const std::exception&){return Denied(L,ComputeStatus::InvalidInput);}
        });}
    }
    G_USERDATA_IMPL(ComputePoolHandle,.Tag=UserdataTag::ComputePool,.Type="ComputePool",
        .Methods={{"Submit",{.Call=&Submit}},{"Close",{.Call=&Close}}});
    G_USERDATA_IMPL(ComputeJobHandle,.Tag=UserdataTag::ComputeJob,.Type="ComputeJob",
        .Methods={{"Poll",{.Call=&Poll}},{"Cancel",{.Call=&Cancel}}});
    int OpenLibCompute(lua_State*L){
        ComputePoolHandle::CreateUserdataMetatable(L);ComputeJobHandle::CreateUserdataMetatable(L);
        lua_newtable(L);lua_pushcfunction(L,ProtectedCreatePool,"Compute.CreatePool");lua_setfield(L,-2,"CreatePool");
        lua_setreadonly(L,-1,true);lua_setglobal(L,"Compute");return 0;
    }
}
