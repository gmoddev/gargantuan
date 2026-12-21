// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/ModuleScript.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/classes/TextButton.hpp"
#include "gargantuan/services/ProcessService.hpp"
#include "gargantuan/reactive/ReactiveRuntime.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include <SDL3/SDL.h>
#include <iostream>
#include <stdexcept>
#include <vector>
#include <fstream>
#include <iterator>
#ifndef GARGANTUAN_REACTIVE_EXAMPLE_ROOT
#define GARGANTUAN_REACTIVE_EXAMPLE_ROOT "docs/examples"
#endif
namespace {
using namespace gargantuan;
struct Host {
    std::shared_ptr<DataModel> World = std::make_shared<DataModel>();
    HeadlessRenderer Renderer{Vector2(800,600)};
    Engine Runtime{World,&Renderer};
    std::vector<std::string> Errors;
    Host() {
        Runtime.ProcessService->Alive=true;
        Runtime.Script->RuntimeDiagnostic=[this](std::string Kind,std::string Message) { if(Kind=="Error") Errors.push_back(Message); };
        auto Store=std::make_shared<ModuleScript>(); Store->SetName("Store"); Store->SetSource("return {}"); Store->SetParent(World);
    }
    ~Host() { Runtime.Script->RuntimeDiagnostic={}; }
    std::shared_ptr<Script> Run(const std::string &Source, Enums::RunContext Context=Enums::RunContext::Server) {
        auto Owner=std::make_shared<Script>(); Owner->SetName("RX3Exercise"); Owner->SetSource(Source); Owner->SetParent(World);
        Owner->SetRunContext(Context); Runtime.Script->RunBootstrapScript(Owner);
        if(Owner->Status!=ScriptStatus::Finished) throw std::runtime_error(Owner->ErrorMessage);
        return Owner;
    }
    void Flush() { Runtime.Script->Step(); }
    void Retire(const std::shared_ptr<Script> &Owner) {
        Owner->SetEnabled(false); Runtime.Script->Step();
        auto R=Runtime.Script->GetExistingReactiveRuntime(); auto Stats=R->GetStatistics();
        if(Stats.LiveNodes || Stats.LiveScopes || R->GetLuaReferenceCount()) throw std::runtime_error("[Reactive:RX3] Leaked graph/registry roots");
    }
    void Clean() { if(!Errors.empty()) throw std::runtime_error(Errors.front()); }
};
void MappingFamilies() {
    Host H;
    auto Owner=H.Run(R"(
local S=require('@game/Store'); local Scope=Reactive.Scope(); S.Scope=Scope
local V=Scope:Value({a='same',b='same',c='other'}); S.V=V; local Created=0; S.Dead=0
S.Values=Scope:ForValues(V,function(Item,Value,Key,Index)
 Created+=1; local Id=Created; Item:OnCleanup(function() S.Dead+=1 end)
 return table.freeze({Id=Id,Value=Value,Key=Key,Index=Index})
end)
local First=Reactive.Peek(S.Values); S.First=First
assert(First.a.Id~=First.b.Id and Reactive.Peek(First.c.Value)=='other')
local K=Scope:Value({a=1,b=2}); S.K=K; S.KeyCalls=0
S.Keys=Scope:ForKeys(K,function(Item,Key) S.KeyCalls+=1; return string.upper(Key) end)
S.Pairs=Scope:ForPairs(K,function(Item,Key,Value)
 return Key..'!',Item:Computed(function(Use) return Use(Value)*10 end)
end)
assert(Reactive.Peek(S.Keys).A==1 and Reactive.Peek(S.Pairs)['b!']==20)
)");
    H.Run("local S=require('@game/Store'); S.V:Set({z='same',b='same',c='other'}); S.K:Set({a=3,c=4})"); H.Flush();
    H.Run(R"(
local S=require('@game/Store'); local V=Reactive.Peek(S.Values)
assert(V.b==S.First.b and V.z==S.First.a and V.c==S.First.c,'duplicate reservation/roaming')
assert(Reactive.Peek(V.z.Key)=='z' and S.Dead==0)
assert(Reactive.Peek(S.Keys).A==3 and Reactive.Peek(S.Keys).B==nil and S.KeyCalls==3)
assert(Reactive.Peek(S.Pairs)['a!']==30 and Reactive.Peek(S.Pairs)['c!']==40)
S.V:Set({c='other'})
)"); H.Flush();
    H.Run("local S=require('@game/Store'); assert(S.Dead==2 and Reactive.Peek(S.Values).c==S.First.c)");
    H.Retire(Owner); H.Clean();
}
void KeyedComponents() {
    Host H;
    auto Owner=H.Run(R"(
local S=require('@game/Store'); local Scope=Reactive.Scope(); S.Scope=Scope
local function Record(Id,Quantity) return table.freeze({Id=Id,Quantity=Quantity}) end
S.A,S.B,S.C=Record('A',1),Record('B',2),Record('C',3)
S.Data=Scope:Value({S.A,S.B,S.C}); S.Created,S.Dead,S.Changes=0,0,0
local function Row(Item,Props)
 S.Created+=1; Item:OnCleanup(function() S.Dead+=1 end)
 return Item:New('TextButton',{Name=Props.Id,LayoutOrder=Props.Index,
 Text=Item:Computed(function(Use) S.Changes+=1; return tostring(Use(Props.Value).Quantity) end),
 [Reactive.OnEvent('Activated')]=function() game:SetAttribute('Clicked',Props.Id) end})
end
S.Rows=Scope:Keyed(S.Data,function(Value) return Value.Id end,function(Item,Id,Value,Index)
 return Row(Item,{Id=Id,Value=Value,Index=Index})
end)
S.Root=Scope:New('Folder',{Name='Inventory',[Reactive.Children]=S.Rows,Parent=game})
S.Before=Reactive.Peek(S.Rows); assert(S.Before[2].Text=='2' and S.Created==3)
S.Added,S.Removed=0,0
S.Root.ChildAdded:Connect(function() S.Added+=1 end); S.Root.ChildRemoved:Connect(function() S.Removed+=1 end)
)");
    H.Run("local S=require('@game/Store'); S.Data:Set({S.C,table.freeze({Id='B',Quantity=9}),S.A})"); H.Flush();
    H.Run(R"(
local S=require('@game/Store'); local Now=Reactive.Peek(S.Rows)
assert(Now[1]==S.Before[3] and Now[2]==S.Before[2] and Now[3]==S.Before[1])
assert(Now[2].Text=='9' and Now[1].LayoutOrder==1 and Now[3].LayoutOrder==3)
assert(S.Created==3 and S.Dead==0 and S.Changes==4,'only changed record invalidates text')
assert(S.Added==0 and S.Removed==0,'reorder must not reparent')
S.Data:Set({S.C,table.freeze({Id='D',Quantity=4}),S.A})
)"); H.Flush();
    H.Run(R"(
local S=require('@game/Store'); local Now=Reactive.Peek(S.Rows)
assert(Now[1]==S.Before[3] and Now[3]==S.Before[1] and Now[2].Name=='D')
assert(S.Before[2].Destroyed and S.Created==4 and S.Dead==1 and S.Added==1 and S.Removed==1)
)");
    H.Retire(Owner); H.Run("local S=require('@game/Store'); assert(S.Root.Destroyed and S.Dead==1,'implicit owner retirement suppresses user cleanup')"); H.Clean();
}
void RecoveryAndBounds() {
    Host H;
    auto Owner=H.Run(R"(
local S=require('@game/Store'); local Scope=Reactive.Scope(); S.Scope=Scope
local function Invalid(Input) assert(not pcall(function() Scope:Keyed(Input,function(V) return V end,function() return true end) end)) end
Invalid({[2]='hole'}); Invalid({'a','a'}); Invalid(setmetatable({},{}))
Invalid(table.create(32768)); Invalid({string.rep('x',257)})
local Many={}; for I=1,4097 do Many[I]=I end; Invalid(Many)
assert(not pcall(function() Scope:ForPairs({a=1,b=2},function() return 'collision',1 end) end))
local Repeated={}; for I=1,20 do Repeated={Repeated,Repeated} end
assert(not pcall(function() Scope:New('Folder',{[Reactive.Children]=Repeated}) end),'shared empty-table DAG must have bounded traversal')
local Data=Scope:Value({'a'}); S.Data=Data; S.Created=0
S.Out=Scope:Keyed(Data,function(V) return V end,function(Item,Id)
 S.Created+=1; local Child=Item:New('Folder',{Name=Id}); if Id=='fail' then error('expected factory failure') end; return Child
end)
S.First=Reactive.Peek(S.Out)[1]
S.Root=Scope:New('Folder',{[Reactive.Children]=S.Out,Parent=game})
)");
    H.Errors.clear();
    H.Run("local S=require('@game/Store'); S.Data:Set({'a','fail'})"); H.Flush();
    H.Run("local S=require('@game/Store'); assert(#Reactive.Peek(S.Out)==1); assert(not S.First.Destroyed and S.First.Parent==S.Root); S.Data:Set({'a','b'})"); H.Flush();
    H.Run("local S=require('@game/Store'); local O=Reactive.Peek(S.Out); assert(O[1]==S.First and O[2].Name=='b' and S.Created==3 and O[2].Parent==S.Root)");
    if(H.Errors.empty()) throw std::runtime_error("[Reactive:RX3] Missing failure diagnostic"); H.Errors.clear();
    H.Retire(Owner); H.Clean();
}
void ConditionalAndAuthority() {
    Host H;
    auto Owner=H.Run(R"(
local S=require('@game/Store'); local Scope=Reactive.Scope(); S.Scope=Scope; S.Show=Scope:Value(false); S.Made,S.Dead=0,0
S.Out=Scope:When(S.Show,function(Item) S.Made+=1; Item:OnCleanup(function() S.Dead+=1 end); return Item:New('Folder',{}) end)
assert(#Reactive.Peek(S.Out)==0)
local Pure=Scope:Computed(function() return Scope:ForValues({},function() return 1 end) end)
assert(not pcall(Reactive.Peek,Pure),'pure computation cannot register collection')
S.Retire=Scope:Value(false); Scope:Observer(S.Retire):OnChange(function() Scope:Destroy() end)
)");
    H.Errors.clear();
    for(int I=0; I<20; ++I) {
        H.Run("local S=require('@game/Store'); S.Show:Set(true)"); H.Flush();
        H.Run("local S=require('@game/Store'); assert(#Reactive.Peek(S.Out)==1); S.Previous=Reactive.Peek(S.Out)[1]; S.Show:Set(false)"); H.Flush();
        H.Run("local S=require('@game/Store'); assert(#Reactive.Peek(S.Out)==0 and S.Previous.Destroyed)");
    }
    H.Run("local S=require('@game/Store'); assert(S.Made==20 and S.Dead==20); assert(not pcall(function() S.Scope:ForValues({},function() return 1 end) end),'foreign execution cannot register'); S.Retire:Set(true)"); H.Flush();
    H.Retire(Owner); H.Clean();
}
void ClientWindowedInventory() {
    Host H;
    std::ifstream File(std::string(GARGANTUAN_REACTIVE_EXAMPLE_ROOT)+"/ReactiveInventory.client.luau");
    if(!File) throw std::runtime_error("[Reactive:RX3] Inventory example missing");
    auto Owner=H.Run(std::string(std::istreambuf_iterator<char>(File),{}),Enums::RunContext::Client);
    auto Gui=H.World->FindFirstChild("ReactiveInventory",true);
    if(!Gui||Gui->Children.size()!=51) throw std::runtime_error("[Reactive:RX3] Window count");
    auto Retained=Gui->FindFirstChild("Item26",false); auto Removed=Gui->FindFirstChild("Item1",false);
    auto Button=std::dynamic_pointer_cast<TextButton>(Retained);
    Button->Activated->Fire({});H.Runtime.Step();H.Runtime.Step();
    if(Button->GetText()!="Item 26: 2") throw std::runtime_error("[Reactive:RX3] Row event/quantity");
    auto Next=std::dynamic_pointer_cast<TextButton>(Gui->FindFirstChild("NextPage",false));
    Next->Activated->Fire({});H.Runtime.Step();H.Runtime.Step();
    if(Gui->Children.size()!=51||Gui->FindFirstChild("Item26",false)!=Retained||!Removed->GetDestroyed()||Button->GetLayoutOrder()!=1)
        throw std::runtime_error("[Reactive:RX3] Window did not preserve overlapping identity");
    H.Retire(Owner);if(!Gui->GetDestroyed())throw std::runtime_error("[Reactive:RX3] Client retirement");H.Clean();
}
void MappingEdges() {
    Host H;
    auto Owner=H.Run(R"(
local S=require('@game/Store'); local Scope=Reactive.Scope()
local N=0/0; S.Input=Scope:Value({N,N}); local Count=0
S.Out=Scope:ForValues(S.Input,function(Item,Value) Count+=1; return Count end)
assert(Reactive.Peek(S.Out)[1]==1 and Reactive.Peek(S.Out)[2]==2)
S.Prefix=Scope:Value('x')
S.Pairs=Scope:ForPairs({a=2,b=4},function(Item,Key,Value)
 return Item:Computed(function(Use) return Use(S.Prefix)..Key end),Item:Computed(function(Use) return Use(Value)*2 end)
end)
assert(Reactive.Peek(S.Pairs).xa==4)
assert(not pcall(function() Scope:Keyed({1},function() Scope:Value(0); return 1 end,function() return true end) end),'selector is pure')
assert(not pcall(function() Scope:ForValues({1},function() task.wait(0); return 1 end) end),'factory must not yield')
assert(not pcall(function() Scope:ForValues({1},function(Item) Item:Destroy(); return true end) end),'retired factory scope')
S.Mutable={Quantity=1};S.MutableInput=Scope:Value({S.Mutable});S.Evaluations=0
S.MutableOut=Scope:ForPairs(S.MutableInput,function(Item,Key,Value)
 return Key,Item:Computed(function(Use) S.Evaluations+=1; return Use(Value).Quantity end)
end)
assert(Reactive.Peek(S.MutableOut)[1]==1 and S.Evaluations==1)
)");
    H.Errors.clear();
    H.Run("local S=require('@game/Store'); S.Input:Set({[2]=0/0}); S.Prefix:Set('y'); S.Mutable.Quantity=2; S.MutableInput:Set({S.Mutable})");H.Flush();
    H.Run("local S=require('@game/Store'); assert(Reactive.Peek(S.Out)[2]==2 and Reactive.Peek(S.Out)[1]==nil); assert(Reactive.Peek(S.Pairs).ya==4 and Reactive.Peek(S.Pairs).yb==8); assert(Reactive.Peek(S.MutableOut)[1]==2 and S.Evaluations==2)");
    H.Retire(Owner);H.Clean();
}
void SchemaRetirement() {
    Host H;
    auto Owner=H.Run(R"(
local S=require('@game/Store');local Scope=Reactive.Scope()
S.Input=Scope:Value({1,2,3})
S.Rows=Scope:Keyed(S.Input,function(V) return V end,function(Item,Id) return Item:New('Folder',{Name=tostring(Id)}) end)
S.Root=Scope:New('Folder',{Name='SchemaCollection',Parent=game,[Reactive.Children]=S.Rows})
)");
    auto Root=H.World->FindFirstChild("SchemaCollection",false);
    BootstrapPackagedRuntimeSchema(std::nullopt);
    H.Run("local S=require('@game/Store');assert(not pcall(Reactive.Peek,S.Rows));assert(not pcall(function() S.Input:Set({4}) end))");
    H.Retire(Owner);if(!Root->GetDestroyed()) throw std::runtime_error("[Reactive:RX3] Schema retirement retained collection Instances");H.Clean();
}
}
int main() {
    try {
        BootstrapNativeRuntimeSchema();
        for(auto [Name,Test]: {std::pair<const char *,void(*)()>{"MappingFamilies",MappingFamilies}, {"KeyedComponents",KeyedComponents},
            {"RecoveryAndBounds",RecoveryAndBounds}, {"ConditionalAndAuthority",ConditionalAndAuthority},
            {"ClientWindowedInventory",ClientWindowedInventory},{"MappingEdges",MappingEdges},{"SchemaRetirement",SchemaRetirement}}) {
            std::cout<<"[Reactive:RX3] BEGIN "<<Name<<std::endl; Test(); std::cout<<"[Reactive:RX3] PASS "<<Name<<std::endl;
        }
        SDL_Quit(); return 0;
    } catch(const std::exception &Error) { std::cerr<<"[Reactive:RX3] "<<Error.what()<<std::endl; SDL_Quit(); return 1; }
}
