// SPDX-License-Identifier: MPL-2.0
// Fusion-inspired value similarity and scope/dependency semantics. See cmake/notices/Fusion.txt.
#include "gargantuan/reactive/ReactiveRuntime.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/classes/Camera.hpp"
#include "gargantuan/services/TweenService.hpp"
#include "gargantuan/math/Spring.hpp"
#include "gargantuan/datatypes/Enum.hpp"
#include "gargantuan/datatypes/Vector3.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/runtime/ApplicationPresentation.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/ObjectId.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "gargantuan/runtime/WireCodec.hpp"
#include "gargantuan/scripting/ExecutionBudget.hpp"
#include "gargantuan/scripting/NativeCallback.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "gargantuan/scripting/UserdataTag.hpp"
#include "gargantuan/filesystem/Paths.hpp"
#include "gargantuan/scripting/RuntimeScriptCode.hpp"
#include "../scripting/LuauTableStorage.hpp"
#include <fstream>
#include <iterator>
#include <unordered_set>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <tuple>
#include <lualib.h>

namespace gargantuan {
namespace {
using reactive::NodeId;
using reactive::ScopeId;
using ComponentArray = std::array<double, 12>;
struct AnimationValue {
    InstanceProperty::DataType Type;
    std::any Data;
    ComponentArray Components{};
    std::size_t Count = 0;
};
AnimationValue NativeAnimationValue(InstanceProperty::DataType Type, std::any Data) {
    TweenRuntime::ValidateInterpolatedValue(Data);
    AnimationValue V{Type, std::move(Data)};
    using T = InstanceProperty::DataType;
    const auto Add = [&](double N) { V.Components[V.Count++] = N; };
    switch (Type) {
    case T::Number: Add(std::any_cast<double>(V.Data)); break;
    case T::Vector2: { const auto &X=std::any_cast<const Vector2 &>(V.Data);Add(X.Value.x);Add(X.Value.y);break; }
    case T::Vector3: { const auto &X=std::any_cast<const glm::vec3 &>(V.Data);Add(X.x);Add(X.y);Add(X.z);break; }
    case T::Color3: { const auto &X=std::any_cast<const Color3 &>(V.Data);Add(X.R);Add(X.G);Add(X.B);break; }
    case T::UDim: { const auto &X=std::any_cast<const UDim &>(V.Data);Add(X.Scale);Add(X.Offset);break; }
    case T::UDim2: { const auto &X=std::any_cast<const UDim2 &>(V.Data);Add(X.X.Scale);Add(X.X.Offset);Add(X.Y.Scale);Add(X.Y.Offset);break; }
    case T::CFrame: { const auto &X=std::any_cast<const CFrame &>(V.Data);Add(X.Position.x);Add(X.Position.y);Add(X.Position.z);for(int C=0;C<3;++C)for(int R=0;R<3;++R)Add(X.Rotation[C][R]);break; }
    default: throw std::invalid_argument("[Reactive:Animation] Unsupported value type");
    }
    return V;
}
AnimationValue ReadAnimationValue(lua_State *L, int Index) {
    using T=InstanceProperty::DataType;
    if(lua_type(L,Index)==LUA_TNUMBER) return NativeAnimationValue(T::Number,lua_tonumber(L,Index));
    if(StackValue<Vector2>::Is(L,Index))return NativeAnimationValue(T::Vector2,StackValue<Vector2>::From(L,Index));
    if(StackValue<glm::vec3>::Is(L,Index))return NativeAnimationValue(T::Vector3,StackValue<glm::vec3>::From(L,Index));
    if(StackValue<Color3>::Is(L,Index))return NativeAnimationValue(T::Color3,StackValue<Color3>::From(L,Index));
    if(StackValue<UDim>::Is(L,Index))return NativeAnimationValue(T::UDim,StackValue<UDim>::From(L,Index));
    if(StackValue<UDim2>::Is(L,Index))return NativeAnimationValue(T::UDim2,StackValue<UDim2>::From(L,Index));
    if(StackValue<CFrame>::Is(L,Index))return NativeAnimationValue(T::CFrame,StackValue<CFrame>::From(L,Index));
    throw std::invalid_argument("[Reactive:Animation] Expected a supported numeric value");
}
void PushAnimationValue(lua_State *L,const AnimationValue &V) {
    using T=InstanceProperty::DataType;
    switch(V.Type) {
    case T::Number: lua_pushnumber(L,std::any_cast<double>(V.Data));break;
    case T::Vector2: StackValue<Vector2>::Push(L,std::any_cast<const Vector2 &>(V.Data));break;
    case T::Vector3: StackValue<glm::vec3>::Push(L,std::any_cast<const glm::vec3 &>(V.Data));break;
    case T::Color3: StackValue<Color3>::Push(L,std::any_cast<const Color3 &>(V.Data));break;
    case T::UDim: StackValue<UDim>::Push(L,std::any_cast<const UDim &>(V.Data));break;
    case T::UDim2: StackValue<UDim2>::Push(L,std::any_cast<const UDim2 &>(V.Data));break;
    case T::CFrame: StackValue<CFrame>::Push(L,std::any_cast<const CFrame &>(V.Data));break;
    default: throw std::invalid_argument("[Reactive:Animation] Unsupported value type");
    }
}
AnimationValue PackSpring(InstanceProperty::DataType Type,const ComponentArray &P) {
    using T=InstanceProperty::DataType;
    const auto Float=[](double N) {if(!std::isfinite(N)||std::abs(N)>std::numeric_limits<float>::max())throw std::invalid_argument("[Reactive:Spring] Component exceeds float range");return static_cast<float>(N);};
    const auto Offset=[](double N) {N=std::round(N);if(!std::isfinite(N)||N<std::numeric_limits<int>::min()||N>std::numeric_limits<int>::max())throw std::invalid_argument("[Reactive:Spring] Offset exceeds integer range");return static_cast<int>(N);};
    switch(Type) {
    case T::Number: return NativeAnimationValue(Type,P[0]);
    case T::Vector2:return NativeAnimationValue(Type,Vector2(Float(P[0]),Float(P[1])));
    case T::Vector3:return NativeAnimationValue(Type,glm::vec3(Float(P[0]),Float(P[1]),Float(P[2])));
    case T::Color3:return NativeAnimationValue(Type,Color3(Float(P[0]),Float(P[1]),Float(P[2])));
    case T::UDim:return NativeAnimationValue(Type,UDim(Float(P[0]),Offset(P[1])));
    case T::UDim2:return NativeAnimationValue(Type,UDim2(Float(P[0]),Offset(P[1]),Float(P[2]),Offset(P[3])));
    default:throw std::invalid_argument("[Reactive:Spring] CFrame dynamics require a separate manifold contract");
    }
}
bool SameAnimationValue(const AnimationValue &A,const AnimationValue &B) { return A.Type==B.Type && A.Components==B.Components; }
char ChildrenKey;
char CollectionMethodsKey;
// Validate allocated storage before iteration; sparse hostile tables cannot
// turn a bounded item count into unbounded native work.
int CollectionKeys(lua_State *L) {
    return InvokeNativeCallback(L, [&] {
        if (!lua_istable(L, 1) || LuauTableStorageSlots(lua_topointer(L, 1)) > 16384)
            throw std::invalid_argument("[Reactive:Collection] Expected bounded table storage");
        if (lua_getmetatable(L, 1)) throw std::invalid_argument("[Reactive:Collection] Metatables are not supported");
        std::vector<double> Numbers;
        std::vector<std::string> Strings;
        lua_pushnil(L);
        while (lua_next(L, 1)) {
            if (Numbers.size() + Strings.size() >= 4096) throw std::invalid_argument("[Reactive:Collection] Too many entries");
            if (lua_type(L, -2) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -2))) Numbers.push_back(lua_tonumber(L, -2));
            else if (lua_type(L, -2) == LUA_TSTRING) {
                size_t Length = 0; const auto *Text = lua_tolstring(L, -2, &Length);
                if (Length > 256) throw std::invalid_argument("[Reactive:Collection] Key exceeds string allowance");
                Strings.emplace_back(Text, Length);
            } else throw std::invalid_argument("[Reactive:Collection] Keys must be finite numbers or bounded strings");
            lua_pop(L, 1);
        }
        if (lua_toboolean(L, 2)) {
            if (!Strings.empty()) throw std::invalid_argument("[Reactive:Collection] Keyed requires a dense array");
            for (auto Number : Numbers)
                if (Number < 1 || Number > double(Numbers.size()) || std::floor(Number) != Number)
                    throw std::invalid_argument("[Reactive:Collection] Keyed requires a dense array");
            for (size_t I = 0; I < Numbers.size(); ++I) Numbers[I] = double(I + 1);
        } else { std::sort(Numbers.begin(), Numbers.end()); std::sort(Strings.begin(), Strings.end()); }
        lua_createtable(L, int(Numbers.size() + Strings.size()), 0); int Index = 0;
        for (auto Number : Numbers) { lua_pushnumber(L, Number); lua_rawseti(L, -2, ++Index); }
        for (const auto &Text : Strings) { lua_pushlstring(L, Text.data(), Text.size()); lua_rawseti(L, -2, ++Index); }
        return 1;
    });
}
struct EventKey { std::string Name; };
struct RefStore {
    lua_State *L;
    bool Live = true;
    std::set<int> Refs;
    explicit RefStore(lua_State *State) : L(lua_mainthread(State)) {}
    void Release(int Ref) { if (Live && Refs.erase(Ref)) lua_unref(L, Ref); }
    void Clear() { for (int Ref : Refs) lua_unref(L, Ref); Refs.clear(); Live = false; }
};
struct LuaValue {
    std::shared_ptr<RefStore> Store;
    int Ref;
    ScriptSecurityContext Context;
    LuaValue(std::shared_ptr<RefStore> ValueStore, lua_State *L, int Index)
        : Store(std::move(ValueStore)), Ref(lua_ref(L, Index)), Context(GetCurrentScriptSecurityContext()) {
        try { Store->Refs.insert(Ref); }
        catch (...) { lua_unref(L, Ref); throw; }
    }
    ~LuaValue() { Store->Release(Ref); }
    void Push(lua_State *L) const {
        if (!Store->Live || lua_mainthread(L) != Store->L) throw std::runtime_error("[Reactive:Value] VM retired or differs");
        lua_getref(L, Ref);
    }
};
using LuaRef = std::shared_ptr<const LuaValue>;
struct ScopeLease {
    std::weak_ptr<ReactiveRuntime> Runtime;
    ScopeId Id;
    std::shared_ptr<ScopeLease> Parent;
    bool ParentOwned = false;
    ~ScopeLease() {
        if (!ParentOwned) if (auto Owner = Runtime.lock()) Owner->RetireScope(Id);
        // Deep nested scope handles must not recurse through shared_ptr
        // destruction after their last retained descendant is collected.
        auto Ancestor = std::move(Parent);
        while (Ancestor && Ancestor.use_count() == 1) {
            auto Next = std::move(Ancestor->Parent);
            Ancestor.reset();
            Ancestor = std::move(Next);
        }
    }
};
struct ScopeRecord {
    ScopeId Id;
    ScriptSecurityContext Context;
    std::weak_ptr<Script> Owner;
    bool HasOwner = false;
    std::uint64_t OwnerHook = 0;
    std::weak_ptr<ScopeLease> Lease;
    std::string Origin;
    // Intrusive deferred-GC list: enqueueing never allocates from a userdata
    // destructor and safe-point draining visits only scopes actually retired.
    std::shared_ptr<ScopeRecord> RetireNext;
    bool RetirementQueued = false;
};
struct Handle {
    std::weak_ptr<ReactiveRuntime> Runtime;
    std::shared_ptr<ScopeLease> Lease;
    NodeId Node;
};
struct StackRestore {
    lua_State *L;
    int Top;
    explicit StackRestore(lua_State *State) : L(State), Top(lua_gettop(State)) {}
    ~StackRestore() { lua_settop(L, Top); }
};
struct TokenRestore {
    std::vector<std::uint64_t> &Tokens;
    std::size_t Size;
    explicit TokenRestore(std::vector<std::uint64_t> &Value) : Tokens(Value), Size(Value.size()) {}
    ~TokenRestore() { Tokens.resize(Size); }
};
void RequireEffects() {
    if (IsReactiveComputation()) throw std::runtime_error("[Reactive:Pure] Computation/equality cannot mutate or register effects");
}
ScriptSecurityContext ReadContext(ScriptSecurityContext Context) {
    ScriptCapabilitySet Read;
    if (Context.HasCapability(ScriptCapability::ReadDataModel)) Read.Add(ScriptCapability::ReadDataModel);
    if (Context.HasCapability(ScriptCapability::FilesystemRead)) Read.Add(ScriptCapability::FilesystemRead);
    Context.Capabilities = Read;
    Context.AllowsTaskSchedulerYield = false;
    return Context;
}
std::string Origin(lua_State *L) {
    lua_Debug Debug{};
    if (lua_getinfo(L, 1, "sl", &Debug) && Debug.short_src)
        return std::string(Debug.short_src).substr(0, 160) + ":" + std::to_string(Debug.currentline);
    return "native";
}
Handle &GetHandle(lua_State *L, int Index, UserdataTag Tag) {
    auto *Value = static_cast<Handle *>(lua_touserdatatagged(L, Index, static_cast<int>(Tag)));
    if (!Value) throw std::invalid_argument("[Reactive:Type] Expected reactive scope, state or observer");
    return *Value;
}
std::shared_ptr<ReactiveRuntime> Runtime(lua_State *L) {
    auto *Engine = ScriptEngine::Get(L);
    if (Engine->IsStopping() || GetCurrentExecutionDomain() != ExecutionDomain::Main)
        throw std::runtime_error("[Reactive:Runtime] Expected a live Main VM");
    return Engine->GetReactiveRuntime();
}
int PushHandle(lua_State *L, UserdataTag Tag, const std::shared_ptr<ReactiveRuntime> &Owner,
    std::shared_ptr<ScopeLease> Lease, NodeId Node = {}) {
    auto *Data = static_cast<Handle *>(lua_newuserdatataggedwithmetatable(L, sizeof(Handle), static_cast<int>(Tag)));
    new (Data) Handle{Owner, std::move(Lease), Node};
    return 1;
}
int EqualProtected(lua_State *L) {
    return InvokeNativeCallback(L, [&] { lua_pushboolean(L, lua_equal(L, 1, 2)); return 1; });
}
template<int (*Function)(lua_State *)> int Protected(lua_State *L) {
    return InvokeNativeCallback(L, [&] {
        struct Drain {
            ScriptEngine *Engine;
            ~Drain() { if (auto Runtime = Engine->GetExistingReactiveRuntime()) Runtime->DrainRetiredScopes(); }
        } Retired{ScriptEngine::Get(L)};
        return Function(L);
    });
}
}

struct ReactiveRuntime::Impl {
    struct AnimationResource {
        std::shared_ptr<ScopeRecord> Scope;
        ScriptSecurityContext Context;
        std::vector<LuaRef> Inputs;
        std::vector<NodeId> Watches;
        std::vector<NodeId> Sources;
        NodeId Node;
        AnimationValue Current, Goal;
        std::any Start;
        ComponentArray Position{}, Velocity{};
        TweenInfo Info;
        Interpolation::Function Interpolate = nullptr;
        LuaRef Published;
        double Frequency=10, Damping=1, Elapsed=0;
        std::uint64_t Ticket=0;
        bool Spring=false, Paused=false, Stopped=false, Pending=false;
    };
    struct PropertyResource {
        std::weak_ptr<ReactiveRuntime> Runtime;
        std::weak_ptr<Instance> Target;
        ObjectId Object;
        const InstanceProperty *Descriptor = nullptr;
        std::uint64_t Generation = 0;
        ScriptSecurityContext Context;
        std::shared_ptr<ScopeRecord> Scope;
        std::string Name, Group;
        bool Animated = false;
        NodeId Node, Input;
        LuaRef InputHandle;
        LuaRef Callback;
        BaseSignal::Pointer EventSignal;
        std::vector<std::shared_ptr<Instance>> Children;
        std::function<void()> Unlink;
        std::vector<std::pair<BaseSignal::Pointer, SignalConnection::Pointer>> Connections;
        std::vector<std::function<void()>> NativeDisconnects;
        ~PropertyResource() {
            if (Unlink) { try { Unlink(); } catch (...) {} }
            for (auto &Disconnect : NativeDisconnects) { try { Disconnect(); } catch (...) {} }
            for (auto &[Signal, Connection] : Connections) {
                Connection->Disconnect();
                if (!Signal->FiringDepth)
                    std::erase_if(Signal->Connections, [](const auto &C) { return !C->Connected; });
            }
            ScriptSecurityScope Authority(Context);
            auto Parent = Target.lock();
            for (auto &Child : Children) {
                try { if (Parent && !Parent->GetDestroyed() && !Parent->IsDestroying() && !Child->GetDestroyed() && Child->ParentReference.lock() == Parent) Child->SetParent(std::nullopt); }
                catch (...) {}
            }
        }
    };
    using PropertyKey = std::pair<ObjectId, std::string>;
    using SourceKey = std::tuple<ScopeId, ObjectId, std::string, std::uint64_t>;
    ReactiveRuntime &Self;
    ScriptEngine &Engine;
    const RuntimeSchemaGeneration SchemaGeneration = GetRuntimeSchemaLifecycle().GetActiveGeneration();
    std::shared_ptr<RefStore> Refs;
    reactive::Graph Graph;
    std::map<ScopeId, std::shared_ptr<ScopeRecord>> Scopes;
    std::vector<std::uint64_t> EvaluationTokens;
    std::uint64_t LastToken = 0;
    std::shared_ptr<ScopeRecord> CallbackOwner;
    std::shared_ptr<ScopeRecord> RetiredScopes;
    std::map<PropertyKey, std::weak_ptr<PropertyResource>> Bindings;
    std::map<SourceKey, std::weak_ptr<PropertyResource>> Sources;
    std::map<NodeId, std::weak_ptr<PropertyResource>> PropertyNodes;
    bool Stopped = false;
    std::map<NodeId,std::weak_ptr<AnimationResource>> Animations;
    std::size_t SuppressCleanup = 0;
    explicit Impl(ReactiveRuntime &Owner, ScriptEngine &VM) : Self(Owner), Engine(VM), Refs(std::make_shared<RefStore>(VM.L)),
        Graph([this](const auto &A, const auto &B) { return Similar(A, B); },
            [this](NodeId Id, std::string_view Message) { Report("[Reactive:Graph] node=" + std::to_string(Id.Slot) + " " + std::string(Message)); }) {}
    void Report(std::string Message) const noexcept {
        if (Message.size() > 1800) Message.resize(1800);
        Engine.EmitRuntimeDiagnostic("Error", std::move(Message));
    }
    LuaRef Capture(lua_State *L, int Index) { return std::make_shared<LuaValue>(Refs, L, Index); }
    void PushAnimationInput(const LuaRef &Input) {
        auto *L=Refs->L;Input->Push(L);
        if(lua_userdatatag(L,-1)==static_cast<int>(UserdataTag::ReactiveState)) {
            auto &Handle=GetHandle(L,-1,UserdataTag::ReactiveState);Check(Handle);
            const auto Value=std::static_pointer_cast<const LuaValue>(Graph.Read(Handle.Node,false));
            lua_pop(L,1);Value->Push(L);
        }
    }
    LuaRef CaptureAnimationValue(const AnimationValue &Value) {
        auto *L=Refs->L;StackRestore Stack(L);PushAnimationValue(L,Value);return Capture(L,-1);
    }
    void PublishAnimation(const std::shared_ptr<AnimationResource> &A,AnimationValue Value) {
        if(SameAnimationValue(A->Current,Value))return;
        auto Published=CaptureAnimationValue(Value);
        if(!Graph.IsLive(A->Node)||!OwnerLive(*A->Scope))return;
        A->Current=std::move(Value);A->Published=std::move(Published);Graph.Invalidate(A->Node);
    }
    void UnscheduleAnimation(const std::shared_ptr<AnimationResource> &A) {
        if(A->Ticket)Engine.GetTweenRuntime().CancelValueAnimation(std::exchange(A->Ticket,0));
    }
    bool AnimationNeeded(const AnimationResource &A) const {
        if(!A.Spring)return A.Pending;
        for(size_t I=0;I<A.Current.Count;++I)if(A.Position[I]!=A.Goal.Components[I]||A.Velocity[I]!=0)return true;
        return false;
    }
    bool StepAnimation(const std::shared_ptr<AnimationResource> &A,float Delta) {
        if(Stopped||!Graph.IsLive(A->Node)||!OwnerLive(*A->Scope)||A->Paused||A->Stopped){A->Ticket=0;return false;}
        ScriptSecurityScope Authority(A->Context);
        try {
            for(auto Source:A->Sources)if(!Graph.IsLive(Source))throw std::runtime_error("[Reactive:Animation] Input retired");
            if(Delta==0&&(A->Spring||A->Info.Time>0))return true;
            AnimationValue Value=A->Current;bool Complete=false;
            if(A->Spring) {
                auto Next=A->Position,Velocity=A->Velocity;Complete=true;
                const double Omega=2*std::numbers::pi*A->Frequency;
                for(size_t I=0;I<A->Goal.Count;++I) {
                    const auto Sample=Spring::Step(A->Position[I],A->Velocity[I],A->Goal.Components[I],A->Frequency,A->Damping,Delta);
                    Next[I]=Sample.first;Velocity[I]=Sample.second;
                    const double Tolerance=1e-5*std::max(1.0,std::abs(A->Goal.Components[I]));
                    if(std::abs(Next[I]-A->Goal.Components[I])>Tolerance||std::abs(Velocity[I])>Tolerance*Omega)Complete=false;
                }
                Value=Complete?A->Goal:PackSpring(A->Goal.Type,Next);
                A->Position=Complete?A->Goal.Components:Next;A->Velocity=Complete?ComponentArray{}:Velocity;
            } else {
                A->Elapsed+=Delta;
                const auto Sample=TweenRuntime::SampleValueTween(A->Info,A->Elapsed);Complete=Sample.second;
                Value=NativeAnimationValue(A->Goal.Type,A->Interpolate(A->Start,A->Goal.Data,Sample.first));
            }
            PublishAnimation(A,std::move(Value));
            if(Complete){A->Ticket=0;A->Pending=false;return false;}return true;
        } catch(const std::exception &Error) {
            A->Ticket=0;A->Stopped=true;A->Velocity={};A->Position=A->Current.Components;
            Report(std::string("[Reactive:Animation] Sample stopped: ")+Error.what());return false;
        }
    }
    void ScheduleAnimation(const std::shared_ptr<AnimationResource> &A) {
        if(A->Paused||A->Stopped||!AnimationNeeded(*A)){UnscheduleAnimation(A);return;}
        if(A->Ticket)return;
        const auto Weak=Self.weak_from_this();const auto Track=std::weak_ptr<AnimationResource>(A);
        A->Ticket=Engine.GetTweenRuntime().ScheduleValueAnimation([Weak,Track](float Delta) {
            auto R=Weak.lock();auto Value=Track.lock();return R&&Value&&R->State->StepAnimation(Value,Delta);
        });
    }
    void RetargetAnimation(const std::shared_ptr<AnimationResource> &A,bool Initial=false) {
        if(!OwnerLive(*A->Scope)||!Graph.IsLive(A->Node))throw std::runtime_error("[Reactive:Animation] Owner retired");
        ScriptSecurityScope Authority(A->Context);auto *L=Refs->L;StackRestore Stack(L);
        PushAnimationInput(A->Inputs[0]);auto Goal=ReadAnimationValue(L,-1);lua_pop(L,1);
        if(Goal.Type!=A->Current.Type)throw std::invalid_argument("[Reactive:Animation] Goal type cannot change");
        TweenInfo Info=A->Info;double Frequency=A->Frequency,Damping=A->Damping;
        PushAnimationInput(A->Inputs[1]);
        if(A->Spring) {
            Frequency=lua_isnil(L,-1)?10:lua_type(L,-1)==LUA_TNUMBER?lua_tonumber(L,-1):std::numeric_limits<double>::quiet_NaN();lua_pop(L,1);
            PushAnimationInput(A->Inputs[2]);Damping=lua_isnil(L,-1)?1:lua_type(L,-1)==LUA_TNUMBER?lua_tonumber(L,-1):std::numeric_limits<double>::quiet_NaN();lua_pop(L,1);
            Spring::Step(0,0,0,Frequency,Damping,0); // one common parameter contract
        } else {Info=lua_isnil(L,-1)?TweenInfo{}:CheckStackValue<TweenInfo>(L,-1);lua_pop(L,1);Info.Validate();}
        const bool SameInfo=Info.Time==A->Info.Time&&Info.DelayTime==A->Info.DelayTime&&Info.RepeatCount==A->Info.RepeatCount&&Info.Reverses==A->Info.Reverses&&Info.EasingStyle==A->Info.EasingStyle&&Info.EasingDirection==A->Info.EasingDirection;
        if(!Initial&&!A->Stopped&&SameAnimationValue(Goal,A->Goal)&&SameInfo&&Frequency==A->Frequency&&Damping==A->Damping)return;
        A->Goal=std::move(Goal);A->Info=Info;A->Frequency=Frequency;A->Damping=Damping;
        A->Start=A->Current.Data;A->Elapsed=0;A->Stopped=false;
        A->Pending=!SameAnimationValue(A->Current,A->Goal);
        ScheduleAnimation(A);
    }
    int CreateAnimation(lua_State *L,bool IsSpring) {
        auto &Scope=GetHandle(L,1,UserdataTag::ReactiveScope);auto Record=Check(Scope,true);
        auto A=std::make_shared<AnimationResource>();A->Scope=Record;A->Context=GetCurrentScriptSecurityContext();A->Context.AllowsTaskSchedulerYield=false;A->Spring=IsSpring;
        const int Arguments=lua_gettop(L);
        if(Arguments<2)throw std::invalid_argument("[Reactive:Animation] Expected goal");
        for(int I=2;I<=(IsSpring?4:3);++I) {
            if(I<=Arguments)A->Inputs.push_back(Capture(L,I));else{lua_pushnil(L);A->Inputs.push_back(Capture(L,-1));lua_pop(L,1);}
        }
        {
            ScriptSecurityScope Authority(A->Context);auto *Main=Refs->L;StackRestore Stack(Main);
            PushAnimationInput(A->Inputs[0]);A->Current=ReadAnimationValue(Main,-1);A->Goal=A->Current;
            if(IsSpring&&A->Current.Type==InstanceProperty::DataType::CFrame)throw std::invalid_argument("[Reactive:Spring] CFrame is not a component spring");
            A->Interpolate=Interpolation::Find(A->Current.Type,A->Current.Data);
            A->Position=A->Current.Components;A->Start=A->Current.Data;A->Published=CaptureAnimationValue(A->Current);
        }
        const auto Weak=Self.weak_from_this();
        A->Node=Graph.CreateComputed(Scope.Lease->Id,[Weak,A](reactive::Graph &,NodeId)->reactive::Value {
            auto R=Weak.lock();if(!R||!R->State->OwnerLive(*A->Scope))throw std::runtime_error("[Reactive:Animation] Owner retired");return A->Published;
        });
        try {
            RetargetAnimation(A,true);
            for(const auto &Input:A->Inputs) {
                auto *Main=Refs->L;StackRestore Stack(Main);Input->Push(Main);
                if(lua_userdatatag(Main,-1)!=static_cast<int>(UserdataTag::ReactiveState))continue;
                auto &Source=GetHandle(Main,-1,UserdataTag::ReactiveState);Check(Source);
                A->Sources.push_back(Source.Node);
                A->Watches.push_back(Graph.Observe(Scope.Lease->Id,Source.Node,[Weak,A] {
                    if(auto R=Weak.lock())try{R->State->RetargetAnimation(A);}catch(const std::exception &Error){R->State->UnscheduleAnimation(A);A->Stopped=true;A->Velocity={};A->Position=A->Current.Components;A->Pending=false;R->State->Report(std::string("[Reactive:Animation] Retarget rejected: ")+Error.what());}
                }));
            }
            Animations.emplace(A->Node,A);
            Graph.OnCleanup(Scope.Lease->Id,[Weak,A] {if(auto R=Weak.lock()){R->State->UnscheduleAnimation(A);R->State->Animations.erase(A->Node);}A->Inputs.clear();});
        } catch(...) {UnscheduleAnimation(A);for(auto Watch:A->Watches)Graph.Destroy(Watch);Graph.Destroy(A->Node);Animations.erase(A->Node);throw;}
        return PushHandle(L,UserdataTag::ReactiveState,Self.shared_from_this(),Scope.Lease,A->Node);
    }
    int ControlAnimation(lua_State *L,const char *Operation) {
        auto &Handle=GetHandle(L,1,UserdataTag::ReactiveState);
        const std::string_view Op(Operation);const bool Read=Op=="GetVelocity"||Op=="IsAnimating";
        Check(Handle,!Read);auto Found=Animations.find(Handle.Node);
        auto A=Found==Animations.end()?nullptr:Found->second.lock();
        if(!A)throw std::invalid_argument("[Reactive:Animation] Expected an animation state");
        if(Op=="IsAnimating"){lua_pushboolean(L,A->Ticket!=0);return 1;}
        if(Op=="GetVelocity"){if(!A->Spring)throw std::invalid_argument("[Reactive:Spring] Expected spring state");PushAnimationValue(L,PackSpring(A->Current.Type,A->Velocity));return 1;}
        if(Op=="Pause"){A->Paused=true;UnscheduleAnimation(A);return 0;}
        if(Op=="Stop"){A->Paused=false;A->Stopped=true;A->Pending=false;A->Velocity={};A->Start=A->Current.Data;A->Position=A->Current.Components;A->Elapsed=0;UnscheduleAnimation(A);return 0;}
        if(Op=="Resume"){RetargetAnimation(A);A->Paused=false;A->Stopped=false;ScheduleAnimation(A);return 0;}
        auto Value=ReadAnimationValue(L,2);
        if(Value.Type!=A->Current.Type)throw std::invalid_argument("[Reactive:Animation] Control value type differs");
        if(Op=="SetPosition") {
            A->Start=Value.Data;A->Position=Value.Components;A->Elapsed=0;PublishAnimation(A,std::move(Value));
            A->Pending=!SameAnimationValue(A->Current,A->Goal);
        } else {
            if(!A->Spring)throw std::invalid_argument("[Reactive:Spring] Expected spring state");
            auto Velocity=Value.Components;
            if(Op=="AddVelocity")for(size_t I=0;I<Value.Count;++I){Velocity[I]+=A->Velocity[I];if(!std::isfinite(Velocity[I]))throw std::invalid_argument("[Reactive:Spring] Velocity overflow");}
            A->Velocity=Velocity;
        }
        ScheduleAnimation(A);return 0;
    }
    bool OwnerLive(const ScopeRecord &Scope) const {
        if (Stopped || Engine.IsStopping() || SchemaGeneration != GetRuntimeSchemaLifecycle().GetActiveGeneration()) return false;
        if (Scope.HasOwner) {
            const auto Owner = Scope.Owner.lock();
            if (!Owner || !Owner->IsCurrentExecution(Scope.Context.ExecutionGeneration)) return false;
        }
        if (const auto *App = Engine.GetApplicationPresentation())
            return App->IsOwnerCurrent(Scope.Context.IssuingScript, Scope.Context.ExecutionGeneration);
        return true;
    }
    std::shared_ptr<ScopeRecord> Check(const Handle &Value, bool Registration = false) {
        const auto Owner = Value.Runtime.lock();
        if (Owner.get() != &Self || !Value.Lease) throw std::runtime_error("[Reactive:Lifetime] Different or retired runtime");
        const auto Found = Scopes.find(Value.Lease->Id);
        if (Found == Scopes.end() || !Graph.IsLive(Found->first) || !OwnerLive(*Found->second))
            throw std::runtime_error("[Reactive:Lifetime] Scope or creating Script retired");
        auto Record = Found->second;
        const auto &Caller = GetCurrentScriptSecurityContext();
        if (Record->Context.Domain != Caller.Domain) throw std::runtime_error("[Reactive:Authority] Cross-domain graph access denied");
        if (auto Source = PropertyNodes.find(Value.Node); Source != PropertyNodes.end()) {
            auto Resource = Source->second.lock();
            if (!Resource) throw std::runtime_error("[Reactive:Source] Property source retired");
            ResolveProperty(*Resource, false, Caller);
        }
        if (Registration) {
            RequireEffects();
            auto CurrentOwner = CallbackOwner && CallbackOwner->HasOwner
                ? CallbackOwner->Owner.lock() : Engine.FindManagedScriptThread(GetActiveGameplayState()).lock();
            if (Caller.IssuingScript != Record->Context.IssuingScript || Caller.ExecutionGeneration != Record->Context.ExecutionGeneration ||
                (!Caller.IssuingScript.IsValid() && Record->HasOwner && CurrentOwner != Record->Owner.lock()))
                throw std::runtime_error("[Reactive:Ownership] Scope registration belongs to its creating Script execution");
        }
        return Record;
    }
    std::shared_ptr<Instance> ResolveProperty(const PropertyResource &Resource, bool Write,
        const ScriptSecurityContext &Context) const {
        if (Stopped || !Graph.IsLive(Resource.Scope->Id) || !OwnerLive(*Resource.Scope) ||
            Resource.Generation != GetRuntimeSchemaLifecycle().GetActiveGeneration())
            throw std::runtime_error("[Reactive:Property] Scope/schema retired");
        auto Target = Resource.Target.lock();
        if (!Target || Target->GetDestroyed() || Target->IsDestroying() ||
            ObjectRegistry::Get().Lookup(Resource.Object) != Target ||
            (Target->GetDataModel() && Target->GetDataModel() != Engine.DataModel))
            throw std::runtime_error("[Reactive:Property] Target retired or outside this runtime");
        if (Write ? !Resource.Descriptor->CanWrite(Context) : !Resource.Descriptor->CanRead(Context))
            throw std::runtime_error("[Reactive:Authority] Property access denied");
        return Target;
    }
    std::shared_ptr<PropertyResource> Property(lua_State *L, const Handle &Scope, int TargetIndex, int NameIndex, bool Write) {
        auto Record = Check(Scope, true);
        if (!StackValue<std::shared_ptr<Instance>>::Is(L, TargetIndex))
            throw std::invalid_argument("[Reactive:Property] Expected Instance target");
        auto Target = StackValue<std::shared_ptr<Instance>>::From(L, TargetIndex);
        size_t NameSize = 0; const char *Name = luaL_checklstring(L, NameIndex, &NameSize);
        if (!NameSize || NameSize > 256 || std::string_view(Name, NameSize).find('\0') != std::string_view::npos)
            throw std::invalid_argument("[Reactive:Property] Invalid property name");
        const auto *Descriptor = Target->FindProperty(Name);
        if (!Descriptor || Descriptor->Signal || !Descriptor->Read || !Descriptor->PushStack ||
            Descriptor->ReadPermission != Enums::Permission::None ||
            (Write && (!Descriptor->Write || Descriptor->WritePermission != Enums::Permission::None)))
            throw std::invalid_argument("[Reactive:Property] Expected eligible reflected property");
        auto Resource = std::make_shared<PropertyResource>();
        Resource->Runtime = Self.weak_from_this(); Resource->Target = Target;
        Resource->Object = Target->GetObjectId(); Resource->Descriptor = Descriptor;
        Resource->Generation = GetRuntimeSchemaLifecycle().GetActiveGeneration();
        Resource->Context = GetCurrentScriptSecurityContext(); Resource->Scope = Record;
        Resource->Name = Name;
        Resource->Group = Descriptor->TweenGroup.empty() ? Name : Descriptor->TweenGroup;
        ResolveProperty(*Resource, Write, Resource->Context);
        return Resource;
    }
    LuaRef ReadProperty(const std::shared_ptr<PropertyResource> &Resource) {
        auto Target = ResolveProperty(*Resource, false, Resource->Context);
        ScriptSecurityScope Authority(ReadContext(Resource->Context));
        auto *L = Refs->L; StackRestore Stack(L);
        Resource->Descriptor->PushStack(L, Resource->Descriptor->Read(Target.get()));
        return Capture(L, -1);
    }
    std::any PropertyValue(const std::shared_ptr<PropertyResource> &Resource, const LuaRef &Value) {
        auto Target = ResolveProperty(*Resource, true, Resource->Context);
        ScriptSecurityScope Authority(Resource->Context);
        Target->AssertCanMutate();
        auto *L = Refs->L; StackRestore Stack(L); Value->Push(L);
        const auto &P = *Resource->Descriptor;
        if(Resource->Animated && P.SemanticType==InstanceProperty::DataType::Integer && lua_type(L,-1)==LUA_TNUMBER) {
            const double Rounded=std::round(lua_tonumber(L,-1));
            if(!std::isfinite(Rounded)||Rounded<std::numeric_limits<int>::min()||Rounded>std::numeric_limits<int>::max())
                throw std::invalid_argument("[Reactive:Animation] Rounded sink exceeds integer range");
            lua_pop(L,1);lua_pushnumber(L,Rounded);
        }
        if (!P.IsStack || !P.FromStack || !P.IsStack(L, -1))
            throw std::invalid_argument("[Reactive:Binding] Output type does not match property");
        if (P.NativeEnumType) {
            auto Item = StackValue<EnumItem>::From(L, -1);
            if (!Item.EnumType || Item.EnumType->Name != *P.NativeEnumType || !Item.EnumType->FromValue(Item.Value))
                throw std::invalid_argument("[Reactive:Binding] Wrong enum identity");
        }
        auto Native = P.FromStack(L, -1);
        if (!P.IsValueValid(Native)) throw std::invalid_argument("[Reactive:Binding] Invalid output value");
        // Use the existing Engine value validator for representable native
        // types; graph storage and propagation still retain the original value.
        if (const auto Encoded = EncodeNativeWireValue(Native)) ValidateProtocolWireValue(*Encoded);
        if (P.WriteObjectReference && P.DecodeObjectReference) {
            auto Referenced = P.DecodeObjectReference(Native);
            if (Referenced) {
                if (Referenced->GetDestroyed() || Referenced->IsDestroying()) throw std::invalid_argument("[Reactive:Binding] Referenced Instance retired");
                if (auto Realm = Referenced->GetDataModel(); Realm && Realm != Engine.DataModel)
                    throw std::invalid_argument("[Reactive:Binding] Referenced Instance is outside this runtime");
                if (Resource->Name == "Parent") {
                    for (auto Ancestor = Referenced; Ancestor; Ancestor = Ancestor->ParentReference.lock())
                        if (Ancestor == Target) throw std::invalid_argument("[Reactive:Binding] Parenting would create a cycle");
                    if (Target->GetDataModel() && Referenced->GetDataModel() != Target->GetDataModel())
                        throw std::invalid_argument("[Reactive:Binding] Parent is outside the owning DataModel");
                } else if (Referenced->GetReplicationScopeId() != Target->GetReplicationScopeId())
                    throw std::invalid_argument("[Reactive:Binding] Reference is outside target scope");
            }
        }
        Target->ValidatePropertyMutation(Resource->Name, Native);
        return Native;
    }
    void WriteProperty(const std::shared_ptr<PropertyResource> &Resource, const LuaRef &Value) {
        auto Target = ResolveProperty(*Resource, true, Resource->Context);
        ScriptSecurityScope Authority(Resource->Context);
        auto Native = PropertyValue(Resource, Value);
        const auto Status = Target->ApplyPropertyMutation(Resource->Name, Native, Enums::Permission::None, Resource->Context);
        if (Status != MutationStatus::Success)
            throw std::runtime_error(std::string("[Reactive:Binding] ") + GetMutationStatusDescription(Status));
    }
    void WatchTarget(const std::shared_ptr<PropertyResource> &Resource) {
        auto Target = Resource->Target.lock();
        auto Signal = Target->Destroying;
        auto Connection = Signal->Connect([Weak = std::weak_ptr<PropertyResource>(Resource)](auto) {
            if (auto P = Weak.lock()) if (auto R = P->Runtime.lock(); R && !R->IsStopped()) R->State->Graph.Destroy(P->Node);
        });
        Resource->Connections.emplace_back(Signal, Connection);
    }
    int FromProperty(lua_State *L) {
        auto &Scope = GetHandle(L, 1, UserdataTag::ReactiveScope);
        auto Resource = Property(L, Scope, 2, 3, false);
        std::uint64_t Capabilities = 0;
        for (unsigned Bit = 0; Bit < 64; ++Bit)
            if (Resource->Context.HasCapability(static_cast<ScriptCapability>(std::uint64_t{1} << Bit))) Capabilities |= std::uint64_t{1} << Bit;
        const SourceKey Key{Scope.Lease->Id, Resource->Object, Resource->Name, Capabilities};
        if (auto Found = Sources.find(Key); Found != Sources.end())
            if (auto Existing = Found->second.lock(); Existing && Graph.IsLive(Existing->Node))
                return PushHandle(L, UserdataTag::ReactiveState, Self.shared_from_this(), Scope.Lease, Existing->Node);
        ReadProperty(Resource); // Admission checks the initial read before registration.
        const auto Weak = Self.weak_from_this();
        Resource->Node = Graph.CreateComputed(Scope.Lease->Id, [Weak, Resource](reactive::Graph &, NodeId) -> reactive::Value {
            auto R = Weak.lock(); if (!R) throw std::runtime_error("[Reactive:Source] Runtime retired");
            return R->State->ReadProperty(Resource);
        });
        try {
            auto Target = Resource->Target.lock();
            std::set<std::string> Notifications{Resource->Name};
            if (dynamic_cast<Camera *>(Target.get()) && (Resource->Name == "AspectRatio" ||
                Resource->Name == "HorizontalFieldOfView" || Resource->Name == "DiagonalFieldOfView"))
                Notifications.insert("ViewportSize");
            // Semantic claim names need not name a real property (Transform).
            // Subscribe only at admission to the group's actual descriptors;
            // this catches canonical commits without inventing name mappings.
            if (!Resource->Descriptor->TweenGroup.empty()) {
                const auto *Class = InstanceClassRegistry::GetDefinition(Target.get());
                for (const auto &[Name, Descriptor] : Class->AllProperties)
                    if (Descriptor->TweenGroup == Resource->Group) Notifications.insert(Name);
            }
            for (const auto &Name : Notifications) {
                auto Disconnect = Target->ObservePropertyCommitted(Name, [WeakResource = std::weak_ptr<PropertyResource>(Resource)] {
                    if (auto P = WeakResource.lock()) if (auto R = P->Runtime.lock(); R && !R->IsStopped() && R->State->Graph.IsLive(P->Node))
                        R->State->Graph.Invalidate(P->Node);
                });
                Resource->NativeDisconnects.push_back(std::move(Disconnect));
            }
            WatchTarget(Resource);
            Sources[Key] = Resource; PropertyNodes[Resource->Node] = Resource;
            const auto Id = Resource->Node;
            Resource->Unlink = [Weak, Key, Id] {
                if (auto R = Weak.lock()) { R->State->Sources.erase(Key); R->State->PropertyNodes.erase(Id); }
            };
        } catch (...) { Graph.Destroy(Resource->Node); throw; }
        return PushHandle(L, UserdataTag::ReactiveState, Self.shared_from_this(), Scope.Lease, Resource->Node);
    }
    int BindProperty(lua_State *L) {
        auto &Scope = GetHandle(L, 1, UserdataTag::ReactiveScope);
        auto Resource = Property(L, Scope, 2, 3, true);
        auto &Input = GetHandle(L, 4, UserdataTag::ReactiveState); Check(Input);
        ValidateAnimationSink(Resource,Input.Node);
        Resource->Input = Input.Node; Resource->InputHandle = Capture(L, 4);
        const PropertyKey Key{Resource->Object, Resource->Group};
        if (auto Found = Bindings.find(Key); Found != Bindings.end())
            if (auto Existing = Found->second.lock(); Existing && Graph.IsLive(Existing->Node))
                throw std::runtime_error("[Reactive:Binding] Property already bound; disconnect before replacing");
        if (auto Tweens = Engine.GetExistingTweenRuntime(); Tweens && Tweens->HasPropertyClaim(Resource->Object, Resource->Group))
            throw std::runtime_error("[Reactive:Binding] Property is owned by an active Tween");
        auto Initial = std::static_pointer_cast<const LuaValue>(Graph.Read(Input.Node, false));
        PropertyValue(Resource, Initial);
        const auto Weak = Self.weak_from_this();
        Resource->Node = Graph.Observe(Scope.Lease->Id, Input.Node, [Weak, Resource] {
            if (auto R = Weak.lock()) {
                auto Value = std::static_pointer_cast<const LuaValue>(R->State->Graph.Read(Resource->Input, false));
                R->State->WriteProperty(Resource, Value);
            }
        });
        try {
            Bindings[Key] = Resource; // Reserve before synchronous notifications may reenter.
            Resource->Unlink = [Weak, Key] {
                if (auto R = Weak.lock()) {
                    const auto Found = R->State->Bindings.find(Key);
                    if (Found != R->State->Bindings.end() && Found->second.expired()) R->State->Bindings.erase(Found);
                }
            };
            WatchTarget(Resource);
            WriteProperty(Resource, Initial);
            ResolveProperty(*Resource, true, Resource->Context);
            if (!Graph.IsLive(Resource->Node)) throw std::runtime_error("[Reactive:Binding] Binding retired during initial application");
        } catch (...) { Graph.Destroy(Resource->Node); throw; }
        PushHandle(L, UserdataTag::ReactiveObserver, Self.shared_from_this(), Scope.Lease, Resource->Node);
        lua_pushnumber(L, Resource->Node.Slot); lua_pushnumber(L, Resource->Node.Generation);
        lua_pushcclosure(L, Protected<ReactiveRuntime::Disconnect>, "Reactive.Binding.Disconnect", 3);
        lua_newtable(L); lua_pushvalue(L, -2); lua_setfield(L, -2, "Disconnect");
        lua_remove(L, -2); lua_setreadonly(L, -1, true);
        return 1;
    }
    void ValidateAnimationSink(const std::shared_ptr<PropertyResource> &Resource,NodeId Input) {
        const auto Found=Animations.find(Input);
        Resource->Animated=Found!=Animations.end()&&!Found->second.expired();
        if(Resource->Animated&&!Resource->Descriptor->Tweenable)
            throw std::invalid_argument("[Reactive:Animation] Direct animation sink must opt in to native Tweenable policy");
    }
    struct OwnedInstance {
        std::weak_ptr<Instance> Target;
        std::shared_ptr<Instance> OwnedTarget;
        ScriptSecurityContext Context;
        std::weak_ptr<ReactiveRuntime> Runtime;
        NodeId Node;
        ScopeId Scope;
        SignalConnection::Pointer Destroying;
        ~OwnedInstance() {
            if (Destroying) Destroying->Disconnect();
            try { ScriptSecurityScope Authority(Context); if (OwnedTarget && !OwnedTarget->GetDestroyed()) OwnedTarget->Destroy(); }
            catch (...) {}
        }
    };
    static void ValidateChildren(const std::shared_ptr<Instance> &Target,
        const std::vector<std::shared_ptr<Instance>> &Children) {
        Target->AssertCanMutate();
        for (const auto &Child : Children) {
            Child->AssertCanMutate();
            if (Child->GetDestroyed() || Child->IsDestroying()) throw std::runtime_error("[Reactive:Children] Child retired");
            if (Child->GetDataModel() && Child->GetDataModel() != Target->GetDataModel())
                throw std::runtime_error("[Reactive:Children] Adopted children require an existing target in the same DataModel");
            for (auto Ancestor = Target; Ancestor; Ancestor = Ancestor->ParentReference.lock())
                if (Ancestor == Child) throw std::invalid_argument("[Reactive:Children] Hierarchy cycle");
        }
    }
    void CollectChildren(lua_State *L, int Index, std::vector<std::shared_ptr<Instance>> &Output,
        std::set<const void *> &Tables, std::set<Instance *> &Seen, std::size_t &VisitedSlots, unsigned Depth = 0) {
        if (Depth > 64 || Output.size() > 4096) throw std::invalid_argument("[Reactive:Children] Composition input exceeds depth/count allowance");
        if (lua_isnil(L, Index)) return;
        if (StackValue<std::shared_ptr<Instance>>::Is(L, Index)) {
            if (Output.size() >= 4096) throw std::invalid_argument("[Reactive:Children] Too many children");
            auto Child = StackValue<std::shared_ptr<Instance>>::From(L, Index);
            if (!Seen.insert(Child.get()).second) throw std::invalid_argument("[Reactive:Children] Duplicate child");
            Output.push_back(std::move(Child)); return;
        }
        if (!lua_istable(L, Index)) throw std::invalid_argument("[Reactive:Children] Expected Instance, nested table or nil");
        const auto Identity = lua_topointer(L, Index);
        const auto Slots = LuauTableStorageSlots(Identity);
        if (Slots > 16384 - VisitedSlots) throw std::invalid_argument("[Reactive:Children] Traversed table storage exceeds allowance");
        VisitedSlots += Slots;
        if (!Tables.insert(Identity).second) throw std::invalid_argument("[Reactive:Children] Cyclic child table");
        const int Table = lua_absindex(L, Index);
        // Dense outputs have explicit insertion order. Nonarray map entries
        // retain RX2's compatibility; GUI order comes from LayoutOrder.
        const int ArrayLength = lua_objlen(L, Table);
        for (int I = 1; I <= ArrayLength; ++I) {
            lua_rawgeti(L, Table, I); CollectChildren(L, -1, Output, Tables, Seen, VisitedSlots, Depth + 1); lua_pop(L, 1);
        }
        lua_pushnil(L);
        while (lua_next(L, Table)) {
            const auto Number = lua_type(L, -2) == LUA_TNUMBER ? lua_tonumber(L, -2) : 0;
            if (!(Number >= 1 && Number <= ArrayLength && std::floor(Number) == Number))
                CollectChildren(L, -1, Output, Tables, Seen, VisitedSlots, Depth + 1);
            lua_pop(L, 1);
        }
        Tables.erase(Identity);
    }
    std::vector<std::shared_ptr<Instance>> ChildValue(const LuaRef &Value) {
        auto *L = Refs->L; StackRestore Stack(L); Value->Push(L);
        std::vector<std::shared_ptr<Instance>> Children;
        std::set<const void *> Tables; std::set<Instance *> Seen;
        std::size_t VisitedSlots = 0;
        CollectChildren(L, -1, Children, Tables, Seen, VisitedSlots);
        return Children;
    }
    void SetChildren(const std::shared_ptr<PropertyResource> &Resource, const LuaRef &Value) {
        auto Target = ResolveProperty(*Resource, false, Resource->Context);
        ScriptSecurityScope Authority(Resource->Context);
        auto Desired = ChildValue(Value); ValidateChildren(Target, Desired);
        auto Old = Resource->Children;
        std::unordered_set<Instance *> DesiredSet, Tracked;
        for (const auto &Child : Desired) DesiredSet.insert(Child.get());
        for (const auto &Child : Old) Tracked.insert(Child.get());
        for (const auto &Child : Desired) {
            if (!Graph.IsLive(Resource->Node) || Target->GetDestroyed()) throw std::runtime_error("[Reactive:Children] Composition retired during application");
            if (Child->ParentReference.lock() != Target) Child->SetParent(Target);
            if (Tracked.insert(Child.get()).second)
                Resource->Children.push_back(Child);
        }
        for (const auto &Child : Old)
            if (!DesiredSet.contains(Child.get()) &&
                !Child->GetDestroyed() && Child->ParentReference.lock() == Target) Child->SetParent(std::nullopt);
        Resource->Children = std::move(Desired);
    }
    int Compose(lua_State *L, bool Owned) {
        RequireEffects();
        auto &Outer = GetHandle(L, 1, UserdataTag::ReactiveScope); auto OuterRecord = Check(Outer, true);
        if (!lua_istable(L, 3)) throw std::invalid_argument("[Reactive:Instance] Expected property table");
        if (lua_getmetatable(L, 3)) { lua_pop(L, 1); throw std::invalid_argument("[Reactive:Instance] Property table must have no metatable"); }
        int TargetIndex = 2;
        std::shared_ptr<Instance> Target;
        if (Owned) {
            if (!GetCurrentScriptSecurityContext().HasCapability(ScriptCapability::MutateDataModel))
                throw std::runtime_error("[Reactive:Authority] New requires mutation capability");
            lua_getglobal(L, "Instance"); lua_getfield(L, -1, "new"); lua_remove(L, -2); lua_pushvalue(L, 2);
            if (CallGameplay(L, 1, 1) != LUA_OK) throw std::runtime_error("[Reactive:Instance] Class construction failed");
            TargetIndex = lua_gettop(L);
        }
        if (!StackValue<std::shared_ptr<Instance>>::Is(L, TargetIndex)) throw std::invalid_argument("[Reactive:Instance] Expected Instance");
        Target = StackValue<std::shared_ptr<Instance>>::From(L, TargetIndex);
        if (Target->GetDestroyed() || Target->IsDestroying() ||
            (Target->GetDataModel() && Target->GetDataModel() != Engine.DataModel))
            throw std::invalid_argument("[Reactive:Instance] Target retired or outside this runtime");
        struct PropertyPlan { std::shared_ptr<PropertyResource> Resource; LuaRef Value; LuaRef State; };
        struct EventPlan { std::shared_ptr<PropertyResource> Resource; };
        std::vector<PropertyPlan> Properties;
        std::vector<EventPlan> Events;
        std::set<std::string> Groups, EventNames;
        LuaRef ChildrenValue, ChildrenState;
        ScopeId InnerId;
        try {
            lua_pushnil(L);
            while (lua_next(L, 3)) {
                if (Properties.size() + Events.size() > 256) throw std::invalid_argument("[Reactive:Instance] Too many composition entries");
                if (lua_type(L, -2) == LUA_TSTRING) {
                    const int ValueIndex = lua_gettop(L), KeyIndex = ValueIndex - 1;
                    auto Resource = Property(L, Outer, TargetIndex, KeyIndex, true);
                    if (!Groups.insert(Resource->Group).second) throw std::invalid_argument("[Reactive:Instance] Duplicate semantic property group");
                    LuaRef StateValue, Initial;
                    if (lua_userdatatag(L, ValueIndex) == static_cast<int>(UserdataTag::ReactiveState)) {
                        auto &Input = GetHandle(L, ValueIndex, UserdataTag::ReactiveState); Check(Input);
                        ValidateAnimationSink(Resource,Input.Node);
                        Initial = std::static_pointer_cast<const LuaValue>(Graph.Read(Input.Node, false)); StateValue = Capture(L, ValueIndex);
                        const auto Found = Bindings.find({Resource->Object, Resource->Group});
                        if (Found != Bindings.end() && !Found->second.expired()) throw std::runtime_error("[Reactive:Binding] Property already bound");
                        if (auto T = Engine.GetExistingTweenRuntime(); T && T->HasPropertyClaim(Resource->Object, Resource->Group))
                            throw std::runtime_error("[Reactive:Binding] Property owned by Tween");
                    } else Initial = Capture(L, ValueIndex);
                    Target->AssertCanMutate(); PropertyValue(Resource, Initial);
                    Properties.push_back({Resource, Initial, StateValue});
                } else if (lua_type(L, -2) == LUA_TLIGHTUSERDATA && lua_touserdata(L, -2) == &ChildrenKey) {
                    if (lua_userdatatag(L, -1) == static_cast<int>(UserdataTag::ReactiveState)) {
                        auto &Input = GetHandle(L, -1, UserdataTag::ReactiveState); Check(Input);
                        ChildrenState = Capture(L, -1); ChildrenValue = std::static_pointer_cast<const LuaValue>(Graph.Read(Input.Node, false));
                    } else ChildrenValue = Capture(L, -1);
                    ValidateChildren(Target, ChildValue(ChildrenValue));
                } else if (auto Key = static_cast<EventKey *>(lua_touserdatatagged(L, -2, static_cast<int>(UserdataTag::ReactiveEventKey)))) {
                    if (!lua_isfunction(L, -1) || !EventNames.insert(Key->Name).second)
                        throw std::invalid_argument("[Reactive:Event] Expected one function per event");
                    const auto *P = Target->FindProperty(Key->Name);
                    if (!P || !P->Signal || !P->ReadSignal || P->ReadPermission != Enums::Permission::None ||
                        !P->CanRead(GetCurrentScriptSecurityContext()))
                        throw std::invalid_argument("[Reactive:Event] Event unavailable or denied");
                    auto Resource = std::make_shared<PropertyResource>();
                    Resource->Runtime = Self.weak_from_this(); Resource->Target = Target; Resource->Object = Target->GetObjectId();
                    Resource->Descriptor = P; Resource->Generation = GetRuntimeSchemaLifecycle().GetActiveGeneration();
                    Resource->Context = GetCurrentScriptSecurityContext(); Resource->Scope = OuterRecord;
                    Resource->Callback = Capture(L, -1); Resource->EventSignal = P->ReadSignal(Target.get());
                    if (!Resource->EventSignal) throw std::invalid_argument("[Reactive:Event] Event is unavailable");
                    Events.push_back({Resource});
                } else throw std::invalid_argument("[Reactive:Instance] Unknown composition key");
                lua_pop(L, 1);
            }
            // An internal parent-owned scope provides failure cleanup without
            // exposing a second creator API or relying on a hidden Lua handle.
            NewScope(L, &Outer);
            const int InnerIndex = lua_gettop(L);
            auto &Inner = GetHandle(L, InnerIndex, UserdataTag::ReactiveScope);
            Inner.Lease->ParentOwned = true; Inner.Lease->Parent.reset(); InnerId = Inner.Lease->Id;
            {
                auto Ownership = std::make_shared<OwnedInstance>(); Ownership->Target = Target;
                if (Owned) Ownership->OwnedTarget = Target;
                Ownership->Context = GetCurrentScriptSecurityContext(); Ownership->Runtime = Self.weak_from_this();
                Ownership->Scope = InnerId;
                Ownership->Node = Graph.CreateValue(InnerId, Ownership);
                Ownership->Destroying = Target->Destroying->Connect([Weak = std::weak_ptr<OwnedInstance>(Ownership)](auto) {
                    if (auto O = Weak.lock()) if (auto R = O->Runtime.lock(); R && !R->IsStopped()) R->RetireScope(O->Scope);
                });
            }
            // Deterministic property application, with Parent published last.
            std::sort(Properties.begin(), Properties.end(), [](const auto &A, const auto &B) { return A.Resource->Name < B.Resource->Name; });
            for (auto &P : Properties) P.Resource->Scope = Scopes.at(InnerId);
            auto ApplyProperty = [&](const PropertyPlan &P) {
                if (!Graph.IsLive(InnerId)) throw std::runtime_error("[Reactive:Instance] Composition retired during application");
                if (P.State) {
                    lua_pushcfunction(L, Protected<ReactiveRuntime::ScopeBind>, "Reactive.ComposeBinding");
                    lua_pushvalue(L, InnerIndex); lua_pushvalue(L, TargetIndex); lua_pushstring(L, P.Resource->Name.c_str()); P.State->Push(L);
                    if (CallGameplay(L, 4, 1) != LUA_OK) throw std::runtime_error("[Reactive:Instance] Binding application failed");
                    lua_pop(L, 1);
                } else WriteProperty(P.Resource, P.Value);
            };
            for (const auto &P : Properties) if (P.Resource->Name != "Parent") ApplyProperty(P);
            for (auto &E : Events) {
                auto Resource = E.Resource; Resource->Scope = Scopes.at(InnerId);
                Resource->Node = Graph.CreateValue(InnerId, Resource);
                auto Connection = Resource->EventSignal->Connect([Weak = std::weak_ptr<PropertyResource>(Resource)](std::any Argument) {
                    if (auto P = Weak.lock()) if (auto R = P->Runtime.lock(); R && !R->IsStopped()) {
                        try { R->State->ResolveProperty(*P, false, P->Context); R->State->Call(P->Callback, P->Scope, false, false, P->EventSignal, &Argument); }
                        catch (const std::exception &Error) { R->State->Report(Error.what()); R->State->Graph.Destroy(P->Node); }
                    }
                });
                Resource->Connections.emplace_back(Resource->EventSignal, Connection); WatchTarget(Resource);
            }
            if (ChildrenValue) {
                auto Resource = std::make_shared<PropertyResource>(); Resource->Runtime = Self.weak_from_this();
                Resource->Target = Target; Resource->Object = Target->GetObjectId(); Resource->Descriptor = Target->FindProperty("Parent");
                Resource->Generation = GetRuntimeSchemaLifecycle().GetActiveGeneration(); Resource->Context = GetCurrentScriptSecurityContext();
                Resource->Scope = Scopes.at(InnerId); Resource->InputHandle = ChildrenState;
                if (ChildrenState) {
                    StackRestore Stack(L); ChildrenState->Push(L); auto &Input = GetHandle(L, -1, UserdataTag::ReactiveState); Resource->Input = Input.Node;
                    const auto Weak = Self.weak_from_this();
                    Resource->Node = Graph.Observe(InnerId, Input.Node, [Weak, Resource] {
                        if (auto R = Weak.lock()) R->State->SetChildren(Resource, std::static_pointer_cast<const LuaValue>(R->State->Graph.Read(Resource->Input, false)));
                    });
                } else Resource->Node = Graph.CreateValue(InnerId, Resource);
                WatchTarget(Resource); SetChildren(Resource, ChildrenValue);
            }
            for (const auto &P : Properties) if (P.Resource->Name == "Parent") ApplyProperty(P);
            if (!Graph.IsLive(InnerId) || Target->GetDestroyed()) throw std::runtime_error("[Reactive:Instance] Composition retired during application");
            lua_pushvalue(L, TargetIndex); return 1;
        } catch (...) {
            if (InnerId.IsValid()) Self.RetireScope(InnerId);
            if (Owned && !Target->GetDestroyed()) { try { Target->Destroy(); } catch (...) {} }
            throw;
        }
    }
    LuaRef Call(const LuaRef &Function, const std::shared_ptr<ScopeRecord> &Scope, bool Pure, bool Reader = false,
        const BaseSignal::Pointer &Event = {}, const std::any *Argument = nullptr) {
        auto KeepAlive = Engine.weak_from_this().lock();
        if (!OwnerLive(*Scope)) throw std::runtime_error("[Reactive:Lifetime] Callback owner retired");
        // The scope owns lifetime; each callback retains the authority held at
        // its own registration, including any narrower capability set.
        auto Context = Pure ? ReadContext(Function->Context) : Function->Context;
        Context.AllowsTaskSchedulerYield = false;
        ScriptSecurityScope Authority(Context);
        auto *L = Refs->L;
        StackRestore Stack(L);
        TokenRestore Tokens(EvaluationTokens);
        const auto PreviousOwner = std::exchange(CallbackOwner, Scope);
        struct OwnerRestore {
            std::shared_ptr<ScopeRecord> &Target;
            std::shared_ptr<ScopeRecord> Previous;
            ~OwnerRestore() { Target = std::move(Previous); }
        } RestoreOwner{CallbackOwner, PreviousOwner};
        if (!lua_checkstack(L, 8)) throw std::runtime_error("[Reactive:Stack] Cannot grow callback stack");
        Function->Push(L);
        int Arguments = 0;
        if (Event && Argument) Arguments = Event->LPushArgument(L, *Argument);
        std::uint64_t Token = 0;
        if (Reader) {
            if (LastToken == 9007199254740991ull) throw std::overflow_error("[Reactive:Read] Evaluation token exhausted");
            Token = ++LastToken;
            EvaluationTokens.push_back(Token);
            lua_pushnumber(L, static_cast<double>(Token));
            lua_pushcclosure(L, Protected<ReactiveRuntime::Use>, "Reactive.Use", 1);
        }
        int Status;
        if (Pure) { ReactiveComputationScope Computation; Status = CallGameplay(L, Reader ? 1 : 0, Reader ? 1 : 0); }
        else Status = CallGameplay(L, Arguments, 0);
        if (Status != LUA_OK) {
            size_t Length = 0; const char *Detail = lua_tolstring(L, -1, &Length);
            throw std::runtime_error("[Reactive:Callback] " + Scope->Origin + " " +
                (Detail ? std::string(Detail, std::min<std::size_t>(Length, 1200)) : "callback failed/yielded"));
        }
        if (Stopped || !OwnerLive(*Scope)) throw std::runtime_error("[Reactive:Lifetime] Runtime retired during callback");
        return Reader ? Capture(L, -1) : LuaRef{};
    }
    bool Similar(const reactive::Value &Left, const reactive::Value &Right) {
        const auto A = std::static_pointer_cast<const LuaValue>(Left), B = std::static_pointer_cast<const LuaValue>(Right);
        auto *L = Refs->L; StackRestore Stack(L);
        A->Push(L); B->Push(L);
        const int Type = lua_type(L, -2);
        if (Type != lua_type(L, -1)) return false;
        if (Type == LUA_TNUMBER && std::isnan(lua_tonumber(L, -2)) && std::isnan(lua_tonumber(L, -1))) return true;
        bool Meta = false;
        if (Type == LUA_TTABLE) {
            Meta = lua_getmetatable(L, -1) != 0; if (Meta) lua_pop(L, 1);
            if (!Meta && !lua_getreadonly(L, -1)) return false;
        }
        if (Type != LUA_TUSERDATA && !(Type == LUA_TTABLE && Meta)) return lua_rawequal(L, -2, -1) != 0;
        ScriptSecurityScope Authority(ReadContext(B->Context)); ReactiveComputationScope Computation;
        // Equality is not the processor's tracking context. Peek remains
        // available, but neither the outer supplied Use nor global Use may
        // accidentally attach __eq reads to an active computed. A nested
        // computed pulled by Peek establishes its own fresh token normally.
        struct SuspendTracking {
            std::vector<std::uint64_t> &Tokens;
            std::vector<std::uint64_t> Previous;
            explicit SuspendTracking(std::vector<std::uint64_t> &Value) : Tokens(Value) { Tokens.swap(Previous); }
            ~SuspendTracking() { Tokens.swap(Previous); }
        } Tracking(EvaluationTokens);
        lua_pushcfunction(L, EqualProtected, "Reactive.Equality");
        lua_pushvalue(L, -3); lua_pushvalue(L, -3);
        const int Status = CallGameplay(L, 2, 1);
        if (Status != LUA_OK) throw std::runtime_error("[Reactive:Equality] Equality callback failed or yielded");
        return lua_toboolean(L, -1) != 0;
    }
    int NewScope(lua_State *L, const Handle *Parent) {
        RequireEffects();
        std::shared_ptr<ScopeRecord> Record;
        if (Parent) Record = Check(*Parent, true);
        auto New = std::make_shared<ScopeRecord>();
        New->Context = Record ? Record->Context : GetCurrentScriptSecurityContext();
        New->Owner = Record ? Record->Owner : Engine.FindManagedScriptThread(L);
        if (!Record && New->Owner.expired() && CallbackOwner && CallbackOwner->HasOwner &&
            CallbackOwner->Context.IssuingScript == New->Context.IssuingScript &&
            CallbackOwner->Context.ExecutionGeneration == New->Context.ExecutionGeneration)
            New->Owner = CallbackOwner->Owner;
        if (!Record && New->Context.IssuingScript.IsValid())
            New->Owner = std::dynamic_pointer_cast<Script>(ObjectRegistry::Get().Lookup(New->Context.IssuingScript));
        New->HasOwner = Record ? Record->HasOwner : !New->Owner.expired();
        if (!New->HasOwner && (New->Context.IssuingScript.IsValid() || New->Context.ExecutionGeneration))
            throw std::runtime_error("[Reactive:Ownership] Cannot resolve creating Script execution; create scopes from the managed Script root before detached callbacks");
        if (!OwnerLive(*New)) throw std::runtime_error("[Reactive:Scope] Creating execution retired");
        New->Origin = Origin(L);
        New->Id = Graph.CreateScope(Parent ? Parent->Lease->Id : ScopeId{});
        auto Lease = std::make_shared<ScopeLease>(); Lease->Runtime = Self.weak_from_this(); Lease->Id = New->Id;
        if (Parent) Lease->Parent = Parent->Lease;
        New->Lease = Lease;
        Scopes.emplace(New->Id, New);
        const auto Weak = Self.weak_from_this(); const auto Id = New->Id;
        try {
            Graph.OnCleanup(Id, [Weak, Id] {
                if (auto R = Weak.lock()) {
                    auto Found = R->State->Scopes.find(Id);
                    if (Found != R->State->Scopes.end()) {
                        auto Scope = Found->second;
                        if (Scope->OwnerHook) if (auto S = Scope->Owner.lock()) S->UntrackReactiveScope(Scope->OwnerHook);
                        R->State->Scopes.erase(Found);
                    }
                }
            });
            if (!Parent) if (auto Owner = New->Owner.lock())
                New->OwnerHook = Owner->TrackReactiveScope([Weak, Id] { if (auto R = Weak.lock()) R->RetireScope(Id); });
        } catch (...) {
            Graph.Destroy(Id);
            Scopes.erase(Id);
            throw;
        }
        return PushHandle(L, UserdataTag::ReactiveScope, Self.shared_from_this(), std::move(Lease));
    }
    int Observe(lua_State *L, bool Bind) {
        auto &HandleValue = GetHandle(L, 1, UserdataTag::ReactiveObserver); auto Record = Check(HandleValue, true);
        if (!lua_isfunction(L, 2)) throw std::invalid_argument("[Reactive:Observer] Expected callback function");
        const auto Callback = Capture(L, 2); const auto Weak = Self.weak_from_this();
        const auto Node = Graph.Observe(HandleValue.Lease->Id, HandleValue.Node, [Weak, Callback, Record] {
            if (auto R = Weak.lock()) R->State->Call(Callback, Record, false);
        });
        if (Bind) Graph.Deliver(Node);
        lua_pushvalue(L, 1); lua_pushnumber(L, Node.Slot); lua_pushnumber(L, Node.Generation);
        lua_pushcclosure(L, Protected<ReactiveRuntime::Disconnect>, "Reactive.Disconnect", 3);
        return 1;
    }
};

ReactiveRuntime::ReactiveRuntime(ScriptEngine &Engine) : State(std::make_unique<Impl>(*this, Engine)) {}
ReactiveRuntime::~ReactiveRuntime() { Shutdown(); }
void ReactiveRuntime::Flush() {
    if (State->SchemaGeneration != GetRuntimeSchemaLifecycle().GetActiveGeneration()) { Shutdown(); return; }
    DrainRetiredScopes();
    if (!State->Stopped && !State->Engine.IsStopping() && !State->Engine.GetPausedRootLine()) State->Graph.Flush();
    DrainRetiredScopes();
}
void ReactiveRuntime::Shutdown() noexcept {
    if (State->Stopped) return;
    State->Stopped = true; ++State->SuppressCleanup;
    try { State->Graph.Shutdown(); } catch (...) {}
    for (const auto &[Id, Scope] : State->Scopes)
        if (Scope->OwnerHook) if (auto Owner = Scope->Owner.lock()) Owner->UntrackReactiveScope(Scope->OwnerHook);
    while (State->RetiredScopes) {
        auto Scope = std::move(State->RetiredScopes);
        State->RetiredScopes = std::move(Scope->RetireNext);
    }
    State->Scopes.clear(); State->Refs->Clear();
}
void ReactiveRuntime::RetireScope(ScopeId Id, bool UserCleanup) noexcept {
    if (State->Stopped) return;
    if (!UserCleanup && State->Graph.IsComputing()) {
        const auto Found = State->Scopes.find(Id);
        if (Found != State->Scopes.end() && !Found->second->RetirementQueued) {
            Found->second->RetirementQueued = true;
            Found->second->RetireNext = std::move(State->RetiredScopes);
            State->RetiredScopes = Found->second;
        }
        return;
    }
    if (!UserCleanup) ++State->SuppressCleanup;
    try { State->Graph.Destroy(Id); } catch (const std::exception &Error) { State->Report(Error.what()); }
    catch (...) { State->Report("[Reactive:Cleanup] Native retirement failed"); }
    if (!UserCleanup) --State->SuppressCleanup;
}
void ReactiveRuntime::DrainRetiredScopes() noexcept {
    if (State->Stopped || State->Graph.IsComputing()) return;
    while (State->RetiredScopes) {
        auto Scope = std::move(State->RetiredScopes);
        State->RetiredScopes = std::move(Scope->RetireNext);
        Scope->RetirementQueued = false;
        RetireScope(Scope->Id);
    }
}
reactive::Graph::Statistics ReactiveRuntime::GetStatistics() const { return State->Graph.Stats(); }
std::size_t ReactiveRuntime::GetLuaReferenceCount() const { return State->Refs->Refs.size(); }
bool ReactiveRuntime::IsStopped() const { return State->Stopped; }
bool ReactiveRuntime::HasPropertyBinding(ObjectId Target, std::string_view Group) const {
    const auto Found = State->Bindings.find({Target, std::string(Group)});
    if (Found == State->Bindings.end()) return false;
    auto Resource = Found->second.lock();
    return Resource && State->Graph.IsLive(Resource->Node);
}
int ReactiveRuntime::ScopeFromProperty(lua_State *L) { return Runtime(L)->State->FromProperty(L); }
int ReactiveRuntime::ScopeBind(lua_State *L) { return Runtime(L)->State->BindProperty(L); }
int ReactiveRuntime::ScopeNew(lua_State *L) { return Runtime(L)->State->Compose(L, true); }
int ReactiveRuntime::ScopeApply(lua_State *L) { return Runtime(L)->State->Compose(L, false); }
int ReactiveRuntime::ScopeAnimation(lua_State *L,bool Spring) {return Runtime(L)->State->CreateAnimation(L,Spring);}
int ReactiveRuntime::AnimationControl(lua_State *L,const char *Operation) {return Runtime(L)->State->ControlAnimation(L,Operation);}
int ReactiveRuntime::OnEvent(lua_State *L) {
    RequireEffects();
    size_t Size = 0; const char *Name = luaL_checklstring(L, 1, &Size);
    if (!Size || Size > 256 || std::string_view(Name, Size).find('\0') != std::string_view::npos)
        throw std::invalid_argument("[Reactive:Event] Invalid event name");
    auto *Key = static_cast<EventKey *>(lua_newuserdatataggedwithmetatable(L, sizeof(EventKey), static_cast<int>(UserdataTag::ReactiveEventKey)));
    new (Key) EventKey{std::string(Name, Size)}; return 1;
}
int ReactiveRuntime::Scope(lua_State *L) { return Runtime(L)->State->NewScope(L, nullptr); }
int ReactiveRuntime::Peek(lua_State *L) {
    if (lua_userdatatag(L, 1) != static_cast<int>(UserdataTag::ReactiveState)) { lua_pushvalue(L, 1); return 1; }
    auto R = Runtime(L); auto &Value = GetHandle(L, 1, UserdataTag::ReactiveState); R->State->Check(Value);
    std::static_pointer_cast<const LuaValue>(R->State->Graph.Read(Value.Node, false))->Push(L); return 1;
}
int ReactiveRuntime::Use(lua_State *L) {
    auto R = Runtime(L);
    if (R->State->EvaluationTokens.empty() || (lua_isnumber(L, lua_upvalueindex(1)) &&
        R->State->EvaluationTokens.back() != static_cast<std::uint64_t>(lua_tonumber(L, lua_upvalueindex(1)))))
        throw std::runtime_error("[Reactive:Read] Use is only valid during its originating computation");
    if (lua_userdatatag(L, 1) != static_cast<int>(UserdataTag::ReactiveState)) { lua_pushvalue(L, 1); return 1; }
    auto &Value = GetHandle(L, 1, UserdataTag::ReactiveState); R->State->Check(Value);
    std::static_pointer_cast<const LuaValue>(R->State->Graph.Read(Value.Node, true))->Push(L); return 1;
}
int ReactiveRuntime::Batch(lua_State *L) {
    RequireEffects(); if (!lua_isfunction(L, 1)) throw std::invalid_argument("[Reactive:Batch] Expected callback");
    auto R = Runtime(L); R->State->Graph.BeginBatch();
    const auto Context = GetCurrentScriptSecurityContext();
    auto NonYielding = Context; NonYielding.AllowsTaskSchedulerYield = false; ScriptSecurityScope Security(NonYielding);
    lua_pushvalue(L, 1); const int Status = CallGameplay(L, 0, 0);
    R->State->Graph.EndBatch();
    if (Status != LUA_OK) throw std::runtime_error("[Reactive:Batch] Batch callback failed or yielded; prior writes remain committed");
    return 0;
}
int ReactiveRuntime::ScopeValue(lua_State *L) {
    auto R = Runtime(L); auto &Scope = GetHandle(L, 1, UserdataTag::ReactiveScope); R->State->Check(Scope, true);
    if (lua_gettop(L) < 2) lua_pushnil(L);
    const auto Node = R->State->Graph.CreateValue(Scope.Lease->Id, R->State->Capture(L, 2));
    return PushHandle(L, UserdataTag::ReactiveState, R, Scope.Lease, Node);
}
int ReactiveRuntime::ScopeComputed(lua_State *L) {
    auto R = Runtime(L); auto &Scope = GetHandle(L, 1, UserdataTag::ReactiveScope); const auto Record = R->State->Check(Scope, true);
    if (!lua_isfunction(L, 2)) throw std::invalid_argument("[Reactive:Computed] Expected function(Use)");
    const auto Function = R->State->Capture(L, 2); const auto Weak = R->weak_from_this();
    const auto Node = R->State->Graph.CreateComputed(Scope.Lease->Id, [Weak, Function, Record](reactive::Graph &, NodeId) -> reactive::Value {
        auto Owner = Weak.lock(); if (!Owner) throw std::runtime_error("[Reactive:Lifetime] Runtime retired");
        return Owner->State->Call(Function, Record, true, true);
    });
    return PushHandle(L, UserdataTag::ReactiveState, R, Scope.Lease, Node);
}
int ReactiveRuntime::ScopeObserver(lua_State *L) {
    auto R = Runtime(L); auto &Scope = GetHandle(L, 1, UserdataTag::ReactiveScope); R->State->Check(Scope, true);
    auto &Source = GetHandle(L, 2, UserdataTag::ReactiveState); R->State->Check(Source);
    R->State->Graph.Read(Source.Node, false);
    return PushHandle(L, UserdataTag::ReactiveObserver, R, Scope.Lease, Source.Node);
}
int ReactiveRuntime::ScopeChild(lua_State *L) { auto R = Runtime(L); return R->State->NewScope(L, &GetHandle(L, 1, UserdataTag::ReactiveScope)); }
int ReactiveRuntime::ScopeCollection(lua_State *L, const char *Name) {
    auto R = Runtime(L); R->State->Check(GetHandle(L, 1, UserdataTag::ReactiveScope), true);
    auto Context = GetCurrentScriptSecurityContext(); Context.AllowsTaskSchedulerYield = false;
    ScriptSecurityScope Authority(Context);
    lua_rawgetp(L, LUA_REGISTRYINDEX, &CollectionMethodsKey);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        // Compile once in the main VM environment, never a particular Script's
        // sandbox. The module carries no owner or elevated capability context.
        auto *Main = lua_mainthread(L); StackRestore Stack(Main);
        const auto Path = Paths::GetExecutableDirectory() / "runtime/ReactiveCollections.luau";
        std::ifstream File(Path, std::ios::binary);
        if (!File) throw std::runtime_error("[Reactive:Collection] Runtime module is missing");
        std::string Source(MaximumScriptSourceBytes + 1, '\0');
        File.read(Source.data(), static_cast<std::streamsize>(Source.size()));
        if (File.bad() || File.gcount() > static_cast<std::streamsize>(MaximumScriptSourceBytes))
            throw std::runtime_error("[Reactive:Collection] Runtime module read failed or exceeds source allowance");
        Source.resize(static_cast<std::size_t>(File.gcount()));
        const auto Compiled = CompileRuntimeScript(Source, RuntimeScriptDiagnostics::LineInfo);
        if (!Compiled.Error.empty() || luau_load(Main, "=GScript/ReactiveCollections", Compiled.Bytecode.data(), Compiled.Bytecode.size(), 0) != LUA_OK)
            throw std::runtime_error("[Reactive:Collection] Runtime module compilation failed: " + Compiled.Error);
        if (CallGameplay(Main, 0, 1) != LUA_OK) throw std::runtime_error("[Reactive:Collection] Runtime module loading failed");
        lua_getglobal(Main, "Reactive"); lua_newtable(Main);
        lua_pushcfunction(Main, CollectionKeys, "Reactive.CollectionKeys"); lua_setfield(Main, -2, "Keys");
        lua_pushcfunction(Main, [](lua_State *State) {
            return InvokeNativeCallback(State, [&] {
                bool Live = false;
                try { Runtime(State)->State->Check(GetHandle(State, 1, UserdataTag::ReactiveScope)); Live = true; } catch (const std::exception &) {}
                lua_pushboolean(State, Live); return 1;
            });
        }, "Reactive.CollectionAlive"); lua_setfield(Main, -2, "Alive");
        lua_pushcfunction(Main, [](lua_State *State) {
            return InvokeNativeCallback(State, [&] {
                RequireEffects(); size_t Length = 0; const char *Text = luaL_checklstring(State, 1, &Length);
                Runtime(State)->State->Report("[Reactive:Collection] " + std::string(Text, std::min<size_t>(Length, 1200))); return 0;
            });
        }, "Reactive.CollectionDiagnostic"); lua_setfield(Main, -2, "Diagnose");
        lua_setreadonly(Main, -1, true);
        if (CallGameplay(Main, 2, 1) != LUA_OK || !lua_istable(Main, -1))
            throw std::runtime_error("[Reactive:Collection] Runtime module initialization failed");
        lua_rawsetp(Main, LUA_REGISTRYINDEX, &CollectionMethodsKey);
    } else lua_pop(L, 1);
    const int Arguments = lua_gettop(L);
    lua_rawgetp(L, LUA_REGISTRYINDEX, &CollectionMethodsKey); lua_getfield(L, -1, Name); lua_remove(L, -2);
    lua_insert(L, 1);
    if (CallGameplay(L, Arguments, 1) != LUA_OK) {
        size_t Length = 0; const auto *Text = lua_tolstring(L, -1, &Length);
        throw std::runtime_error("[Reactive:Collection] " + (Text ? std::string(Text, std::min<size_t>(Length, 1200)) : "call failed/yielded"));
    }
    return 1;
}
int ReactiveRuntime::ScopeCleanup(lua_State *L) {
    auto R = Runtime(L); auto &Scope = GetHandle(L, 1, UserdataTag::ReactiveScope); const auto Record = R->State->Check(Scope, true);
    if (!lua_isfunction(L, 2)) throw std::invalid_argument("[Reactive:Cleanup] Expected cleanup function");
    const auto Function = R->State->Capture(L, 2); const auto Weak = R->weak_from_this();
    R->State->Graph.OnCleanup(Scope.Lease->Id, [Weak, Function, Record] {
        if (auto Owner = Weak.lock(); Owner && !Owner->State->SuppressCleanup) {
            try { Owner->State->Call(Function, Record, false); }
            catch (const std::exception &Error) { Owner->State->Report(Error.what()); }
        }
    }); return 0;
}
int ReactiveRuntime::ScopeDestroy(lua_State *L) {
    RequireEffects(); auto &Scope = GetHandle(L, 1, UserdataTag::ReactiveScope); const auto R = Scope.Runtime.lock();
    if (!R || R->IsStopped()) return 0;
    if (R->State->Graph.IsLive(Scope.Lease->Id)) { R->State->Check(Scope, true); R->RetireScope(Scope.Lease->Id, true); }
    return 0;
}
int ReactiveRuntime::ValueSet(lua_State *L) {
    RequireEffects(); auto R = Runtime(L); auto &Value = GetHandle(L, 1, UserdataTag::ReactiveState); R->State->Check(Value);
    if (lua_gettop(L) < 2) lua_pushnil(L);
    R->State->Graph.Set(Value.Node, R->State->Capture(L, 2)); return 0;
}
int ReactiveRuntime::ObserverChange(lua_State *L) { return Runtime(L)->State->Observe(L, false); }
int ReactiveRuntime::ObserverBind(lua_State *L) { return Runtime(L)->State->Observe(L, true); }
int ReactiveRuntime::Disconnect(lua_State *L) {
    RequireEffects(); auto &Value = GetHandle(L, lua_upvalueindex(1), UserdataTag::ReactiveObserver);
    if (auto R = Value.Runtime.lock(); R && !R->IsStopped()) {
        const NodeId Node{static_cast<std::uint32_t>(lua_tonumber(L, lua_upvalueindex(2))), static_cast<std::uint32_t>(lua_tonumber(L, lua_upvalueindex(3)))};
        if (R->State->Graph.IsLive(Node)) { R->State->Check(Value); R->State->Graph.Destroy(Node); }
    }
    return 0;
}
namespace {
int ScopeTween(lua_State *L) {return ReactiveRuntime::ScopeAnimation(L,false);}
int ScopeSpring(lua_State *L) {return ReactiveRuntime::ScopeAnimation(L,true);}
int PauseAnimation(lua_State *L) {return ReactiveRuntime::AnimationControl(L,"Pause");}
int ResumeAnimation(lua_State *L) {return ReactiveRuntime::AnimationControl(L,"Resume");}
int StopAnimation(lua_State *L) {return ReactiveRuntime::AnimationControl(L,"Stop");}
int SetAnimationPosition(lua_State *L) {return ReactiveRuntime::AnimationControl(L,"SetPosition");}
int GetAnimationVelocity(lua_State *L) {return ReactiveRuntime::AnimationControl(L,"GetVelocity");}
int SetAnimationVelocity(lua_State *L) {return ReactiveRuntime::AnimationControl(L,"SetVelocity");}
int AddAnimationVelocity(lua_State *L) {return ReactiveRuntime::AnimationControl(L,"AddVelocity");}
int IsAnimating(lua_State *L) {return ReactiveRuntime::AnimationControl(L,"IsAnimating");}
int ForValues(lua_State *L) { return ReactiveRuntime::ScopeCollection(L, "ForValues"); }
int ForKeys(lua_State *L) { return ReactiveRuntime::ScopeCollection(L, "ForKeys"); }
int ForPairs(lua_State *L) { return ReactiveRuntime::ScopeCollection(L, "ForPairs"); }
int Keyed(lua_State *L) { return ReactiveRuntime::ScopeCollection(L, "Keyed"); }
int When(lua_State *L) { return ReactiveRuntime::ScopeCollection(L, "When"); }
const luaL_Reg ScopeMethods[] = { {"Value", Protected<ReactiveRuntime::ScopeValue>}, {"Computed", Protected<ReactiveRuntime::ScopeComputed>},
    {"Tween",Protected<ScopeTween>},{"Spring",Protected<ScopeSpring>},
    {"ForValues", Protected<ForValues>}, {"ForKeys", Protected<ForKeys>}, {"ForPairs", Protected<ForPairs>},
    {"Keyed", Protected<Keyed>}, {"When", Protected<When>},
    {"FromProperty", Protected<ReactiveRuntime::ScopeFromProperty>}, {"Bind", Protected<ReactiveRuntime::ScopeBind>},
    {"New", Protected<ReactiveRuntime::ScopeNew>}, {"Apply", Protected<ReactiveRuntime::ScopeApply>},
    {"Observer", Protected<ReactiveRuntime::ScopeObserver>}, {"Scope", Protected<ReactiveRuntime::ScopeChild>},
    {"OnCleanup", Protected<ReactiveRuntime::ScopeCleanup>}, {"Destroy", Protected<ReactiveRuntime::ScopeDestroy>}, {nullptr,nullptr} };
const luaL_Reg StateMethods[] = { {"Set", Protected<ReactiveRuntime::ValueSet>},
    {"Pause",Protected<PauseAnimation>},{"Resume",Protected<ResumeAnimation>},{"Stop",Protected<StopAnimation>},
    {"SetPosition",Protected<SetAnimationPosition>},{"GetVelocity",Protected<GetAnimationVelocity>},
    {"SetVelocity",Protected<SetAnimationVelocity>},{"AddVelocity",Protected<AddAnimationVelocity>},{"IsAnimating",Protected<IsAnimating>},{nullptr,nullptr} };
const luaL_Reg ObserverMethods[] = { {"OnChange", Protected<ReactiveRuntime::ObserverChange>}, {"OnBind", Protected<ReactiveRuntime::ObserverBind>}, {nullptr,nullptr} };
int Index(lua_State *L) {
    return InvokeNativeCallback(L, [&] {
        const char *Name = luaL_checkstring(L, 2); const int Tag = lua_userdatatag(L, 1);
        const auto *Methods = Tag == static_cast<int>(UserdataTag::ReactiveScope) ? ScopeMethods :
            Tag == static_cast<int>(UserdataTag::ReactiveState) ? StateMethods : ObserverMethods;
        for (auto *Method = Methods; Method->name; ++Method) if (std::string_view(Name) == Method->name) { lua_pushcfunction(L, Method->func, Method->name); return 1; }
        lua_pushnil(L); return 1;
    });
}
int Namecall(lua_State *L) {
    return InvokeNativeCallback(L, [&] {
        int Atom = 0; const char *Name = lua_namecallatom(L, &Atom); if (!Name) throw std::invalid_argument("[Reactive:Method] Missing method name");
        const int Tag = lua_userdatatag(L, 1);
        const auto *Methods = Tag == static_cast<int>(UserdataTag::ReactiveScope) ? ScopeMethods :
            Tag == static_cast<int>(UserdataTag::ReactiveState) ? StateMethods : ObserverMethods;
        for (auto *Method = Methods; Method->name; ++Method) if (std::string_view(Name) == Method->name) return Method->func(L);
        throw std::invalid_argument("[Reactive:Method] Unknown reactive method");
    });
}
void Metatable(lua_State *L, UserdataTag Tag, const char *Name) {
    lua_newtable(L); lua_pushstring(L, Name); lua_setfield(L, -2, "__type");
    lua_pushcfunction(L, Index, "Reactive.__index"); lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, Namecall, "Reactive.__namecall"); lua_setfield(L, -2, "__namecall");
    lua_setreadonly(L, -1, true); lua_ref(L, -1); lua_setuserdatametatable(L, static_cast<int>(Tag));
    lua_setuserdatadtor(L, static_cast<int>(Tag), [](lua_State *, void *Data) { static_cast<Handle *>(Data)->~Handle(); });
}
}
int OpenLibReactive(lua_State *L) {
    lua_newtable(L); lua_pushliteral(L, "ReactiveEventKey"); lua_setfield(L, -2, "__type");
    lua_setreadonly(L, -1, true); lua_ref(L, -1); lua_setuserdatametatable(L, static_cast<int>(UserdataTag::ReactiveEventKey));
    lua_setuserdatadtor(L, static_cast<int>(UserdataTag::ReactiveEventKey), [](lua_State *, void *Data) { static_cast<EventKey *>(Data)->~EventKey(); });
    Metatable(L, UserdataTag::ReactiveScope, "ReactiveScope"); Metatable(L, UserdataTag::ReactiveState, "ReactiveState"); Metatable(L, UserdataTag::ReactiveObserver, "ReactiveObserver");
    const luaL_Reg Functions[] = {{"Scope",Protected<ReactiveRuntime::Scope>},{"Peek",Protected<ReactiveRuntime::Peek>},
        {"Use",Protected<ReactiveRuntime::Use>},{"Batch",Protected<ReactiveRuntime::Batch>},{"OnEvent",Protected<ReactiveRuntime::OnEvent>},{nullptr,nullptr}};
    luaL_register(L, "Reactive", Functions);
    lua_pushlightuserdata(L, &ChildrenKey); lua_setfield(L, -2, "Children");
    lua_setreadonly(L, -1, true); lua_pop(L, 1); return 0;
}
}
