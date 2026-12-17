// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/ModuleScript.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/classes/TextButton.hpp"
#include "gargantuan/classes/BasePart.hpp"
#include "gargantuan/classes/Character.hpp"
#include "gargantuan/classes/KinematicCharacter.hpp"
#include "gargantuan/classes/TextBox.hpp"
#include "gargantuan/classes/ScrollingFrame.hpp"
#include "gargantuan/classes/Camera.hpp"
#include "gargantuan/services/ProcessService.hpp"
#include "gargantuan/editor/PlaySession.hpp"
#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/reactive/ReactiveRuntime.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "gargantuan/scripting/ExecutionBudget.hpp"
#include "gargantuan/scripting/NativeCallback.hpp"
#include <SDL3/SDL.h>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include <fstream>
#include <iterator>
#ifndef GARGANTUAN_REACTIVE_EXAMPLE_ROOT
#define GARGANTUAN_REACTIVE_EXAMPLE_ROOT "docs/examples"
#endif
namespace {
using namespace gargantuan;
void Check(bool Good, const char *Message) { if (!Good) throw std::runtime_error(Message); }
struct Host {
    std::shared_ptr<DataModel> World = std::make_shared<DataModel>();
    HeadlessRenderer Renderer{Vector2(800,600)};
    Engine Runtime{World,&Renderer};
    std::vector<std::string> Errors;
    Host() {
        Runtime.ProcessService->Alive=true;
        Runtime.Script->RuntimeDiagnostic = [this](std::string Kind,std::string Message) { if (Kind=="Error") Errors.push_back(Message); };
        auto Store=std::make_shared<ModuleScript>(); Store->SetName("Store"); Store->SetSource("return {}"); Store->SetParent(World);
    }
    ~Host() { Runtime.Script->RuntimeDiagnostic={}; }
    std::shared_ptr<Script> Run(const std::string &Source,Enums::RunContext Context=Enums::RunContext::Server) {
        auto ScriptValue=std::make_shared<Script>(); ScriptValue->SetName("RX2Exercise");
        ScriptValue->SetRunContext(Context); ScriptValue->SetSource(Source); ScriptValue->SetParent(World);
        Runtime.Script->RunBootstrapScript(ScriptValue);
        if (ScriptValue->Status!=ScriptStatus::Finished) throw std::runtime_error(ScriptValue->ErrorMessage);
        return ScriptValue;
    }
    void Flush() { Runtime.Script->Step(); }
    void Empty() {
        auto R=Runtime.Script->GetExistingReactiveRuntime();
        Check(R && !R->GetStatistics().LiveNodes && !R->GetStatistics().LiveScopes && !R->GetLuaReferenceCount(),
            "[Reactive:RX2] Native nodes/scopes/registry roots did not retire");
    }
};
void SourcesAndBindings() {
    Host H;
    auto Owner=H.Run(R"(
local S=require('@game/Store')
local Scope=Reactive.Scope()
local Part=Instance.new('Part'); Part.Name='BoundPart'; Part.Parent=game
local Position=Scope:FromProperty(Part,'Position')
local Calls=0
local X=Scope:Computed(function(Use) Calls+=1; return Use(Position).X end)
assert(Reactive.Peek(X)==0 and Calls==1)
Part.CFrame=CFrame.new(3,4,5)
assert(Calls==1,'setter must not invoke computation')
assert(Reactive.Peek(X)==3 and Calls==2,'alias source must invalidate immediately')
assert(not pcall(function() Position:Set(Vector3.new()) end),'property sources are read-only')
local State=Scope:Value(Vector3.new(6,7,8))
local Binding=Scope:Bind(Part,'Position',State)
assert(Part.Position==Vector3.new(6,7,8),'initial binding applies immediately')
assert(not pcall(function() Scope:Bind(Part,'Position',State) end))
assert(not pcall(function() Scope:Bind(Part,'CFrame',Scope:Value(CFrame.new())) end),'aliases share claims')
local Tween=game:GetService('TweenService'):Create(Part,TweenInfo.new(1),{Position=Vector3.new(20,0,0)})
assert(not pcall(function() Tween:Play() end),'Tween cannot supersede a live binding')
game:GetAttributeChangedSignal('CheckTweenClaim'):Once(function()
 local Ok,Message=pcall(function() Scope:Bind(Part,'Position',State) end)
 assert(not Ok and string.find(tostring(Message),'owned by an active Tween',1,true),'active Tween admission must reject in the owning execution')
 game:SetAttribute('TweenClaimPassed',true)
end)
State:Set(Vector3.new(9,10,11))
assert(Part.Position==Vector3.new(6,7,8),'later output is deferred')
S.Scope,S.Part,S.State,S.Position,S.Binding,S.Tween=Scope,Part,State,Position,Binding,Tween
)");
    H.Flush();
    H.Run(R"(
local S=require('@game/Store')
assert(S.Part.Position==Vector3.new(9,10,11))
assert(Reactive.Peek(S.Position)==S.Part.Position)
S.Part.Position=Vector3.new(50,0,0)
assert(Reactive.Peek(S.Position)==Vector3.new(50,0,0),'external writes remain ordinary')
S.State:Set(Vector3.new(12,0,0))
)");
    H.Flush();
    H.Run(R"(
local S=require('@game/Store')
assert(S.Part.Position==Vector3.new(12,0,0),'next changed output reasserts')
S.Binding:Disconnect(); S.Binding:Disconnect()
S.Tween:Play()
game:SetAttribute('CheckTweenClaim',true)
assert(game:GetAttribute('TweenClaimPassed')==true)
S.Tween:Cancel(); S.Tween:Destroy()
S.Part:Destroy()
assert(not pcall(Reactive.Peek,S.Position))
)");
    Owner->SetEnabled(false); H.Empty();
    Check(H.Errors.empty(),"[Reactive:RX2] Unexpected source/binding diagnostics");
}
// A connection belongs to the surviving signal/VM unless a separate owner
// (here Reactive.OnEvent) explicitly scopes it to a Script execution.
void SignalExecutionLifetime() {
    Host H;
    auto Button = std::make_shared<TextButton>();
    Button->SetName("Publisher");
    Button->SetParent(H.World);
    H.Run(R"(
local S = require('@game/Store')
S.Other = 0
S.Peer = game.Publisher.Activated:Connect(function() S.Other += 1 end)
)");
    auto Owner = H.Run(R"(
local S = require('@game/Store')
local Button = game.Publisher
S.Plain, S.Scoped, S.Manual, S.Once = 0, 0, 0, 0
S.Link = Button.Activated:Connect(function() S.Plain += 1 end)
S.Drop = Button.Activated:Connect(function() S.Manual += 1 end)
S.Lease = Reactive.Scope()
S.Lease:Apply(Button, {[Reactive.OnEvent('Activated')] = function() S.Scoped += 1 end})
)");
    auto Click = [&] { Button->Activated->Fire({}); H.Flush(); };
    Click();
    H.Run(R"(
local S = require('@game/Store')
assert(S.Plain == 1 and S.Manual == 1 and S.Scoped == 1 and S.Other == 1)
S.Drop:Disconnect()
S.Drop:Disconnect()
assert(not S.Drop.Connected)
)");
    const auto First = Owner->GetExecutionGeneration();
    Owner->SetEnabled(false);
    H.Empty();
    Click();
    H.Run(R"(
local S = require('@game/Store')
assert(S.Link.Connected and S.Plain == 2 and S.Manual == 1 and S.Scoped == 1 and S.Other == 2)
)");
    Owner->SetSource(R"(
local S = require('@game/Store')
S.New = 0
S.Next = game.Publisher.Activated:Once(function() S.Once += 1 end)
S.Lease = Reactive.Scope()
S.Lease:Apply(game.Publisher, {[Reactive.OnEvent('Activated')] = function() S.New += 1 end})
)");
    Owner->SetEnabled(true);
    H.Runtime.Script->RunBootstrapScript(Owner);
    Check(Owner->Status == ScriptStatus::Finished && Owner->GetExecutionGeneration() > First,
        "[Reactive:Signals] Replacement execution did not start");
    Owner->Destroy();
    H.Empty();
    Click();
    Click();
    H.Run(R"(
local S = require('@game/Store')
assert(S.Link.Connected and S.Plain == 4 and S.Manual == 1 and S.Other == 4)
assert(S.New == 0 and S.Scoped == 1 and S.Once == 1 and not S.Next.Connected)
)");
    Button->Destroy();
    Click();
    H.Run(R"(
local S = require('@game/Store')
assert(not S.Link.Connected and not S.Peer.Connected and S.Plain == 4 and S.Other == 4)
)");
    Check(H.Errors.empty(), "[Reactive:Signals] Unexpected callback error");
}

// Admission is distinct from Enabled. Keep the actual Engine descendant
// hooks and step the queue, without simulating a restart via bootstrap.
void ScriptActivationBoundary() {
    Host H;
    auto Make = [&](const char *Source, bool Enabled) {
        auto Value = std::make_shared<Script>();
        Value->SetRunContext(Enums::RunContext::Server);
        Value->SetSource(Source);
        Value->SetEnabled(Enabled);
        Value->SetParent(H.World);
        return Value;
    };
    auto Queued = [&](const auto &Value) { return H.Runtime.Script->ScriptQueue.contains(Value); };
    auto Early = Make("return", false);
    auto Late = Make("return", false);
    auto Self = Make(R"(
local S = require('@game/Store')
S.Entries = (S.Entries or 0) + 1
if S.Entries == 1 then
    script.Enabled = false
    script.Enabled = true
end
)", true);
    Check(Queued(Early) && Queued(Late) && Queued(Self), "[Script:Activation] Missing admission");
    Early->SetEnabled(true);
    H.Flush();
    Check(Early->Status == ScriptStatus::Finished && Early->GetExecutionGeneration() == 1 && !Queued(Early),
        "[Script:Activation] Enabling before admission did not start exactly once");
    Check(Late->Status == ScriptStatus::Disabled && Late->GetExecutionGeneration() == 0 && !Queued(Late),
        "[Script:Activation] Disabled admission must be consumed");
    Check(Self->Status == ScriptStatus::Idle && Self->GetExecutionGeneration() == 1 && Queued(Self),
        "[Script:Activation] In-flight restart must wait for a new scheduler snapshot");

    Late->SetEnabled(true);
    Early->SetEnabled(false);
    Early->SetEnabled(true);
    Early->SetEnabled(true);
    for (int Step = 0; Step < 32; ++Step) H.Flush();
    Check(Self->Status == ScriptStatus::Finished && Self->GetExecutionGeneration() == 2 && !Queued(Self),
        "[Script:Activation] In-flight restart count");
    H.Run("assert(require('@game/Store').Entries == 2)");
    Check(Early->GetEnabled() && Early->Status == ScriptStatus::Idle && Early->GetExecutionGeneration() == 1 &&
        !Early->IsCurrentExecution(1) && !Queued(Early), "[Script:Activation] Finished Script requeued on enable");
    Check(Late->GetEnabled() && Late->Status == ScriptStatus::Idle && Late->GetExecutionGeneration() == 0 &&
        !Queued(Late), "[Script:Activation] Late enable unexpectedly started a Script");

    // A new admission is still subject to removal, execution generation and destruction.
    Early->SetParent(std::nullopt);
    Early->SetParent(H.World);
    Late->SetParent(std::nullopt);
    Late->SetParent(H.World);
    Check(Queued(Early) && Queued(Late), "[Script:Activation] Re-entry did not admit idle Scripts");
    Late->Destroy();
    H.Flush();
    Check(Early->Status == ScriptStatus::Finished && Early->GetExecutionGeneration() == 2 &&
        !Early->IsCurrentExecution(1) && Early->IsCurrentExecution(2),
        "[Script:Activation] Re-entry did not establish a fresh execution");
    Check(!Queued(Late) && Late->GetExecutionGeneration() == 0 && H.Errors.empty(),
        "[Script:Activation] Destroyed admission or unexpected diagnostic");
}

void SignalWaitAndShutdown() {
    Host H;
    auto Button = std::make_shared<TextButton>();
    Button->SetName("Publisher");
    Button->SetParent(H.World);
    auto Waiter = std::make_shared<Script>();
    Waiter->SetRunContext(Enums::RunContext::Server);
    Waiter->SetSource(R"(
local S = require('@game/Store')
game.Publisher.Activated:Wait()
S.Resumed = true
)");
    Waiter->SetParent(H.World);
    H.Runtime.Script->RunBootstrapScript(Waiter);
    Check(Waiter->Status == ScriptStatus::Yielded, "[Reactive:Signals] Wait did not suspend");
    Waiter->Destroy();
    Button->Activated->Fire({});
    H.Run(R"(
local S = require('@game/Store')
assert(S.Resumed)
S.Link = game.Publisher.Activated:Connect(function() error('listener after shutdown') end)
)");
    auto Link = Button->Activated->Connections.back();
    Check(Link->Connected && Link->L, "[Reactive:Signals] Missing Lua listener");
    H.Runtime.Script->ShutdownRuntime();
    Check(!Link->Connected && !Link->L && Link->CallbackReference == LUA_NOREF,
        "[Reactive:Signals] Shutdown retained the Lua listener");
    Button->Activated->Fire({});
    Check(H.Errors.empty(), "[Reactive:Signals] Unexpected wait or shutdown error");
}

void CompositionAndEvents() {
    Host H;
    auto Owner=H.Run(R"(
local S=require('@game/Store')
local Scope=Reactive.Scope()
local Count=Scope:Value(0)
local Child=Scope:New('TextLabel',{Name='Caption',Text='child'})
local Button=Scope:New('TextButton',{
 Name='Counter',Text=Scope:Computed(function(Use) return 'Count: '..tostring(Use(Count)) end),
 [Reactive.OnEvent('Activated')]=function() Count:Set(Reactive.Peek(Count)+1) end,
 [Reactive.Children]={Child}, Parent=game,
})
assert(Button.Text=='Count: 0' and Child.Parent==Button)
local Borrowed=Instance.new('Folder'); Borrowed.Name='Borrowed'; Borrowed.Parent=game
Scope:Apply(Borrowed,{Name='Hydrated',[Reactive.OnEvent('ChildAdded')]=function(Added)
 assert(Added.Name=='EventArgument'); game:SetAttribute('RX2EventArgument',true)
end})
local Added=Instance.new('Folder'); Added.Name='EventArgument'; Added.Parent=Borrowed
assert(game:GetAttribute('RX2EventArgument')==true)
S.Scope,S.Button,S.Borrowed,S.Child=Scope,Button,Borrowed,Child
)");
    auto Button=std::dynamic_pointer_cast<TextButton>(H.World->FindFirstChild("Counter",false));
    Check(static_cast<bool>(Button),"[Reactive:RX2] Owned button missing");
    Button->Activated->Fire({}); H.Flush();
    Check(Button->GetText()=="Count: 1","[Reactive:RX2] Event-driven property binding did not update");
    H.Run(R"(
local S=require('@game/Store')
assert(S.Button.Text=='Count: 1')
)");
    Owner->SetEnabled(false); H.Empty();
    Check(Button->GetDestroyed(),"[Reactive:RX2] Creating Script retirement did not destroy owned Instance");
    H.Run(R"(
local S=require('@game/Store')
assert(S.Button.Destroyed and S.Child.Destroyed)
assert(not S.Borrowed.Destroyed and S.Borrowed.Name=='Hydrated','Apply must preserve borrowed target')
game:SetAttribute('RX2EventArgument',false)
local Added=Instance.new('Folder'); Added.Name='EventArgument'; Added.Parent=S.Borrowed
assert(game:GetAttribute('RX2EventArgument')==false,'retirement disconnects borrowed event')
)");
    Check(H.Errors.empty(),"[Reactive:RX2] Unexpected composition diagnostics");
}
void PreflightAndChildren() {
    Host H;
    auto Owner=H.Run(R"(
local S=require('@game/Store')
local Scope=Reactive.Scope()
local Borrowed=Instance.new('Folder'); Borrowed.Name='Before'; Borrowed.Parent=game
assert(not pcall(function() Scope:Apply(Borrowed,{Name='After',NotAProperty=3}) end))
assert(Borrowed.Name=='Before','invalid plan cannot partially apply valid fields')
assert(not pcall(function() Scope:New('Folder',{Name='Bad',Parent=game,Destroyed=false}) end))
assert(game:FindFirstChild('Bad')==nil)
assert(not pcall(function() Scope:Apply(Borrowed,{[Reactive.OnEvent('Name')]=function() end}) end))
local A=Scope:New('Folder',{Name='A'})
local B=Scope:New('Folder',{Name='B'})
local Children=Scope:Value({A})
Scope:Apply(Borrowed,{[Reactive.Children]=Children})
assert(A.Parent==Borrowed)
Children:Set({{B}})
S.Scope,S.Target,S.Children,S.A,S.B=Scope,Borrowed,Children,A,B
)");
    H.Flush();
    H.Run(R"(
local S=require('@game/Store')
assert(S.A.Parent==nil and S.B.Parent==S.Target)
S.Children:Set({S.B,S.B})
)");
    H.Flush();
    Check(!H.Errors.empty(),"[Reactive:RX2] Invalid later child output should diagnose and suspend");
    H.Run(R"(
local S=require('@game/Store')
assert(S.B.Parent==S.Target,'invalid output preserves preceding child relation')
)");
    Owner->SetEnabled(false); H.Empty();
}
int Restricted(lua_State *L) {
    return InvokeNativeCallback(L,[&] {
        auto Context=GetCurrentScriptSecurityContext();
        Context.Capabilities=lua_toboolean(L,2)?ScriptCapabilitySet{ScriptCapability::ReadDataModel}:ScriptCapabilitySet{};
        ScriptSecurityScope Authority(Context); lua_pushvalue(L,1);
        if (CallGameplay(L,0,0)!=LUA_OK) throw std::runtime_error(lua_tostring(L,-1));
        return 0;
    });
}
void AuthorityAndTargetRetirement() {
    Host H;
    lua_pushcfunction(H.Runtime.Script->L,Restricted,"RX2.Restricted"); lua_setglobal(H.Runtime.Script->L,"Restricted");
    auto Owner=H.Run(R"(
local S=require('@game/Store')
local Scope=Reactive.Scope()
local Target=Instance.new('Folder'); Target.Name='Original'; Target.Parent=game
local Source=Scope:FromProperty(Target,'Name')
assert(Reactive.Peek(Source)=='Original')
Restricted(function()
 assert(not pcall(Reactive.Peek,Source),'source cached reads preserve read authority')
end,false)
Restricted(function()
 assert(Reactive.Peek(Source)=='Original')
 assert(not pcall(function() Scope:Bind(Target,'Name',Scope:Value('Denied')) end))
 assert(not pcall(function() Scope:New('Folder',{}) end))
 Scope:Apply(Target,{[Reactive.OnEvent('ChildAdded')]=function(Child)
  S.ReadOnlyEventRan=true
  S.ReadOnlyWriteAllowed=pcall(function() Target.Name='Forbidden' end)
 end})
end,true)
local Added=Instance.new('Folder'); Added.Parent=Target
assert(S.ReadOnlyEventRan and not S.ReadOnlyWriteAllowed and Target.Name=='Original')
local Input=Scope:Value('Bound')
local Binding=Scope:Bind(Target,'Name',Input)
S.Scope,S.Target,S.Input,S.Source,S.Binding=Scope,Target,Input,Source,Binding
)");
    H.Run(R"(
local S=require('@game/Store')
S.Target:Destroy()
assert(not pcall(Reactive.Peek,S.Source))
S.Binding:Disconnect()
S.Input:Set('MustNotReachRetiredTarget')
)");
    H.Flush(); Owner->SetEnabled(false); H.Empty();
    Check(H.Errors.empty(),"[Reactive:RX2] Target retirement delivered a stale callback");
}
void NativePlayStop() {
    auto Authoring=std::make_shared<DataModel>(); auto ScriptValue=std::make_shared<Script>();
    ScriptValue->SetRunContext(Enums::RunContext::Server);
    ScriptValue->SetSource(R"(
local Scope=Reactive.Scope()
local Name=Scope:Value('RX2Start')
local Target=Scope:New('Folder',{Name=Name,Parent=game})
Scope:Observer(Name):OnChange(function()
 assert(Target.Name=='RX2Ready'); game:SetAttribute('RX2PlayPassed',true)
end)
Name:Set('RX2Ready')
)");
    ScriptValue->SetParent(Authoring); Authoring->MarkPersistenceSubtreeArchivable();
    std::shared_ptr<Instance> Root=Authoring;
    auto Bytes=InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json,Root);
    for (unsigned Cycle=0;Cycle<3;++Cycle) {
        PlaySession Session({9200+Cycle},Bytes,InstanceSerialization::InstanceFormat::Json,{},800,600,1);
        for (int Step=0;Step<3;++Step) Session.Step();
        Check(Session.GetWorld()->GetAttributeValue("RX2PlayPassed")==WireValue(true),"[Reactive:RX2] Native Play failed");
        Check(!Authoring->GetAttributeValue("RX2PlayPassed"),"[Reactive:RX2] Play wrote authoring state");
        auto Target=Session.GetWorld()->FindFirstChild("RX2Ready",false);
        Check(static_cast<bool>(Target),"[Reactive:RX2] Native runtime target missing");
        Session.Stop(); Check(Target->GetDestroyed(),"[Reactive:RX2] Stop did not retire scope-owned runtime Instance");
    }
}
void GeometryAndSparseSubscriptions() {
    Host H;
    auto Owner=H.Run(R"(
local S=require('@game/Store')
local Scope=Reactive.Scope()
local Gui=Scope:New('ScreenGui',{Name='RX2Geometry',Parent=game})
local Frame=Scope:New('Frame',{Name='MeasuredFrame',Size=UDim2.fromOffset(100,20),Parent=Gui})
local Size=Scope:FromProperty(Frame,'AbsoluteSize')
local Calls=0
local Derived=Scope:Computed(function(Use) Calls+=1; return Use(Size).X end)
assert(Reactive.Peek(Derived)==0 and Calls==1)
S.Scope,S.Frame,S.Size,S.Derived=Scope,Frame,Size,Derived
S.GeometryCalls=function() return Calls end
local Target=Instance.new('Folder'); Target.Parent=game
for _=1,128 do
 local Inner=Scope:Scope()
 local Source=Inner:FromProperty(Target,'Name')
 assert(Reactive.Peek(Source)==Target.Name)
 Inner:Destroy()
end
local Source=Scope:FromProperty(Target,'Name')
Target.Name='ReusedSubscription'
assert(Reactive.Peek(Source)=='ReusedSubscription')
)");
    auto Root=H.World->FindFirstChild("RX2Geometry",false);
    auto Frame=Root->FindFirstChild("MeasuredFrame",false);
    Check(!Frame->PropertyChangedSignals.contains("AbsoluteSize"),"[Reactive:RX2] Native source allocated a public per-property signal");
    H.Runtime.Step();
    H.Run(R"(
local S=require('@game/Store')
assert(S.GeometryCalls()==1,'layout commit must not run arbitrary computations')
assert(Reactive.Peek(S.Derived)==100 and S.GeometryCalls()==2,'layout X='..tostring(Reactive.Peek(S.Derived))..' calls='..S.GeometryCalls())
S.Frame.Size=UDim2.fromOffset(80,40)
)");
    H.Runtime.Step();
    H.Run(R"(
local S=require('@game/Store')
assert(Reactive.Peek(S.Derived)==80 and Reactive.Peek(S.Size)==Vector2.new(80,40),'resized='..tostring(Reactive.Peek(S.Size)))
)");
    Owner->SetEnabled(false); H.Empty();
    Check(H.Errors.empty(),"[Reactive:RX2] Geometry/subscription control failed");
}
void NativePoseAndParent() {
    Host H;
    auto Owner=H.Run(R"(
local S=require('@game/Store')
local Scope=Reactive.Scope()
local Character=Instance.new('Character'); Character.Name='RX2Character'; Character.Parent=game
local Part=Instance.new('Part'); Part.Name='RX2Pose'; Part.Parent=Character
Character.RootPart=Part
local Position=Scope:FromProperty(Part,'Position')
local ParentTarget=Instance.new('Folder')
local Parent=Scope:FromProperty(ParentTarget,'Parent')
local Folder=Instance.new('Folder'); Folder.Parent=game
Folder.ChildAdded:Connect(function(Child)
 assert(Child==ParentTarget and Reactive.Peek(Parent)==Folder,'Parent source is fresh inside hierarchy callbacks')
 game:SetAttribute('RX2ParentPassed',true)
end)
ParentTarget.Parent=Folder
S.Scope,S.Part,S.Position=Scope,Part,Position
)");
    auto CharacterValue=std::dynamic_pointer_cast<Character>(H.World->FindFirstChild("RX2Character",false));
    Check(CharacterValue!=nullptr,"[Reactive:RX2] Pose target missing");
    CharacterValue->ApplyRuntimeTransform(CFrame(17,2,3));
    H.Run(R"(
local S=require('@game/Store')
assert(Reactive.Peek(S.Position)==Vector3.new(17,2,3),'physics canonical pose invalidates alias sources')
assert(game:GetAttribute('RX2ParentPassed'))
)");
    Owner->SetEnabled(false); H.Empty();
    Check(H.Errors.empty(),"[Reactive:RX2] Native pose/parent diagnostics");
}
void CompositionRetirementAndFailure() {
    Host H;
    lua_pushcfunction(H.Runtime.Script->L,[](lua_State *L) {
        const auto Stats=ScriptEngine::Get(L)->GetExistingReactiveRuntime()->GetStatistics();
        lua_pushnumber(L,Stats.LiveNodes); lua_pushnumber(L,Stats.LiveScopes); return 2;
    },"RX2.Counts"); lua_setglobal(H.Runtime.Script->L,"RX2Counts");
    auto Owner=H.Run(R"(
local S=require('@game/Store')
local Scope=Reactive.Scope()
local Input=Scope:Value('Valid')
local Borrowed=Instance.new('Folder'); Borrowed.Parent=game
Scope:Apply(Borrowed,{Name=Input})
Input:Set(false)
S.Scope,S.Input,S.Borrowed=Scope,Input,Borrowed
game:GetAttributeChangedSignal('RX2Retirement'):Once(function()
assert(S.Borrowed.Name=='Valid','invalid output preserves last valid property')
S.Borrowed:Destroy()
local BeforeNodes,BeforeScopes=RX2Counts()
for _=1,32 do
 local Target=Instance.new('Folder'); Target.Parent=game
 local Child=Instance.new('Folder')
 S.Scope:Apply(Target,{[Reactive.Children]={Child}})
 Target:Destroy()
 assert(Child.Destroyed,'external target Destroy preserves ordinary descendant cascade')
end
local AfterNodes,AfterScopes=RX2Counts()
assert(AfterNodes==BeforeNodes and AfterScopes==BeforeScopes,'external destruction reclaims hidden scopes')
local Inner=S.Scope:Scope()
local Target=Instance.new('Folder'); Target.Parent=game
Target:GetPropertyChangedSignal('Name'):Once(function() Inner:Destroy() end)
assert(not pcall(function() Inner:Apply(Target,{Name=Inner:Value('Retired')}) end),'reentrant retirement cannot return a live composition')
assert(not Target.Destroyed,'borrowed target survives failed hydration')
local Owned=Inner -- retired scopes cannot create
assert(not pcall(function() Owned:New('Folder',{}) end))
S.Scope:Destroy()
game:SetAttribute('RX2RetirementPassed',true)
end)
)");
    H.Flush();
    Check(!H.Errors.empty(),"[Reactive:RX2] Invalid later binding must diagnose");
    H.Run("game:SetAttribute('RX2Retirement',true);assert(game:GetAttribute('RX2RetirementPassed'))");
    H.Empty(); Owner->SetEnabled(false);
}
void RuntimeFactsAndTypedBindings() {
    Host H;
    auto Owner=H.Run(R"(
local S=require('@game/Store')
local Scope=Reactive.Scope()
local Box=Scope:New('TextBox',{Name='RX2Box',Parent=game})
local Scroll=Scope:New('ScrollingFrame',{Name='RX2Scroll',Parent=game})
local Character=Scope:New('KinematicCharacter',{Name='RX2Facts',Parent=game})
local Camera=Scope:New('Camera',{Name='RX2Camera',Parent=game})
S.Active=Scope:FromProperty(Box,'Active');S.Caret=Scope:FromProperty(Box,'CaretPosition')
S.Composition=Scope:FromProperty(Box,'CompositionText');S.Extent=Scope:FromProperty(Scroll,'ContentExtent')
S.Velocity=Scope:FromProperty(Character,'Velocity');S.Grounded=Scope:FromProperty(Character,'Grounded')
S.Aspect=Scope:FromProperty(Camera,'AspectRatio');S.Fov=Scope:FromProperty(Camera,'HorizontalFieldOfView')
for _,Source in {S.Active,S.Caret,S.Composition,S.Extent,S.Velocity,S.Grounded,S.Aspect,S.Fov} do Reactive.Peek(Source) end
local Visible=Scope:Value(false);Scope:Bind(Box,'Visible',Visible)
local Color=Scope:Value(Color3.new(0.2,0.4,0.6));Scope:Bind(Box,'BackgroundColor3',Color)
local Size=Scope:Value(UDim2.fromOffset(77,33));Scope:Bind(Box,'Size',Size)
local Shape=Scope:Value(Enum.PartType.Ball)
local Part=Scope:New('Part',{Shape=Shape})
assert(Part.Shape==Enum.PartType.Ball and Box.Visible==false,'enum/bool initial output')
assert(math.abs(Box.BackgroundColor3.R-0.2)<1e-6 and math.abs(Box.BackgroundColor3.G-0.4)<1e-6 and math.abs(Box.BackgroundColor3.B-0.6)<1e-6,'color initial components')
assert(Box.Size.X.Offset==77 and Box.Size.Y.Offset==33,'dimension initial components')
assert(not pcall(function() Scope:Bind(Part,'Name',Scope:Value(false)) end),'wrong initial type')
local EnumTarget=Scope:New('Part',{})
assert(not pcall(function() Scope:Bind(EnumTarget,'Shape',Scope:Value(Enum.AutomaticSize.X)) end),'enum identities must match on an unclaimed sink')
assert(not pcall(function() Scope:Bind(Part,'Position',Scope:Value(Vector3.new(0/0,0,0))) end),'nonfinite initial output')
local Parent=Scope:Value(nil);Scope:Bind(Part,'Parent',Parent)
Parent:Set(Part)
S.Scope,S.Part,S.Box,S.Parent,S.Visible,S.Shape=Scope,Part,Box,Parent,Visible,Shape
local Sound=Scope:New('Sound',{})
local Playback=Scope:FromProperty(Sound,'PlaybackState');Reactive.Peek(Playback)
Sound:Play();assert(Reactive.Peek(Playback)==Enum.SoundPlaybackState.Playing,'runtime audio state');Sound:Stop()
)");
    auto Box=std::dynamic_pointer_cast<TextBox>(H.World->FindFirstChild("RX2Box",false));
    auto Scroll=std::dynamic_pointer_cast<ScrollingFrame>(H.World->FindFirstChild("RX2Scroll",false));
    auto Character=std::dynamic_pointer_cast<KinematicCharacter>(H.World->FindFirstChild("RX2Facts",false));
    auto CameraValue=std::dynamic_pointer_cast<Camera>(H.World->FindFirstChild("RX2Camera",false));
    Check(Box && Scroll && Character && CameraValue,"[Reactive:RX2] Runtime fact fixture missing");
    Box->CommitRuntimeInteraction(true,Enums::GuiState::Focus);
    Box->CommitRuntimeEditing(4,2,2,"rx");Scroll->CommitRuntimeContentExtent(Vector2(30,40));
    Character->ApplyRuntimeControllerFacts(glm::vec3(1,2,3),glm::vec3(0,1,0),true);
    CameraValue->SetViewportSize(Vector2(800,400));
    H.Run(R"(
local S=require('@game/Store')
assert(Reactive.Peek(S.Active)==true and Reactive.Peek(S.Caret)==4 and Reactive.Peek(S.Composition)=='rx','editing/interaction facts')
assert(Reactive.Peek(S.Extent)==Vector2.new(30,40),'content extent')
assert(Reactive.Peek(S.Velocity)==Vector3.new(1,2,3) and Reactive.Peek(S.Grounded),'controller facts')
assert(Reactive.Peek(S.Aspect)==2 and Reactive.Peek(S.Fov)>70,'camera viewport dependencies')
S.Visible:Set(true);S.Shape:Set(Enum.PartType.Block)
)");
    H.Flush();
    Check(!H.Errors.empty(),"[Reactive:RX2] Cyclic reactive Parent must diagnose");
    H.Run(R"(
local S=require('@game/Store')
assert(S.Part.Parent==nil and S.Part.Shape==Enum.PartType.Block and S.Box.Visible)
)");
    Owner->SetEnabled(false);H.Empty();
}
void SchemaRetirement() {
    Host H;
    auto Owner=H.Run(R"(
local S=require('@game/Store')
local Scope=Reactive.Scope()
local Target=Scope:New('Folder',{Name='BeforeSchema',Parent=game})
local Source=Scope:FromProperty(Target,'Name')
local Derived=Scope:Computed(function(Use) return Use(Source)..'!' end)
assert(Reactive.Peek(Derived)=='BeforeSchema!')
S.Scope,S.Source,S.Derived=Scope,Source,Derived
)");
    auto Target=H.World->FindFirstChild("BeforeSchema",false);
    BootstrapPackagedRuntimeSchema(std::nullopt);
    H.Run(R"(
local S=require('@game/Store')
assert(not pcall(Reactive.Peek,S.Source))
assert(not pcall(Reactive.Peek,S.Derived),'cached downstream results cannot outlive their schema')
)");
    H.Flush();H.Empty();
    Check(Target->GetDestroyed(),"[Reactive:RX2] Schema retirement retained owned target");
    Owner->SetEnabled(false);
}
void CreatorCounter() {
    Host H;
    std::ifstream Input(std::string(GARGANTUAN_REACTIVE_EXAMPLE_ROOT)+"/ReactiveBindings.client.luau");
    Check(static_cast<bool>(Input),"[Reactive:RX2] Creator example missing");
    auto Owner=H.Run(std::string(std::istreambuf_iterator<char>(Input),{}),Enums::RunContext::Client);
    auto Gui=H.World->FindFirstChild("ReactiveCounter",true);
    auto Button=std::dynamic_pointer_cast<TextButton>(Gui->FindFirstChild("Counter",false));
    Check(Button && Button->GetText()=="Count: 0","[Reactive:RX2] Creator initial text");
    Button->Activated->Fire({});H.Runtime.Step();H.Runtime.Step();
    Check(Button->GetText()=="Count: 1","[Reactive:RX2] Creator click binding");
    Owner->SetEnabled(false);H.Empty();
    Check(Gui->GetDestroyed() && Button->GetDestroyed(),"[Reactive:RX2] Creator lifetime");
    Check(H.Errors.empty(),"[Reactive:RX2] Creator diagnostics");
}
void UnusedLiveEngine() {
    Host H;
    Check(!H.Runtime.Script->GetExistingReactiveRuntime(),"[Reactive:RX2] Unused runtime allocated a graph");
    H.Runtime.Step();H.Runtime.Step();
    Check(!H.Runtime.Script->GetExistingReactiveRuntime(),"[Reactive:RX2] Live ordinary frames allocated a graph");
    Check(H.Errors.empty(),"[Reactive:RX2] Live ordinary frame diagnostic");
}
void ForeignRealmPreflight() {
    Host H;
    auto Foreign=std::make_shared<DataModel>();
    int Adoptions=0;
    Foreign->ChildAdded->Connect([&](auto){++Adoptions;});
    StackValue<std::shared_ptr<Instance>>::Push(H.Runtime.Script->L,Foreign);
    lua_setglobal(H.Runtime.Script->L,"RX2ForeignRealm");
    auto Owner=H.Run(R"(
local Scope=Reactive.Scope()
local Detached=Instance.new('Folder')
assert(not pcall(function() Scope:Bind(Detached,'Parent',Scope:Value(RX2ForeignRealm)) end))
assert(Detached.Parent==nil,'foreign Parent must reject before adoption')
assert(not pcall(function() Scope:New('Folder',{Name='Escaped',Parent=RX2ForeignRealm}) end))
assert(not pcall(function() Scope:Apply(RX2ForeignRealm,{[Reactive.OnEvent('ChildAdded')]=function() end}) end))
assert(not pcall(function() Scope:FromProperty(RX2ForeignRealm,'Name') end))
Scope:Destroy()
)");
    H.Empty();
    Check(Adoptions==0 && H.Errors.empty(),"[Reactive:RX2] Foreign realm changed during failed preflight");
    Owner->SetEnabled(false);
}
}
int main() {
    try {
        BootstrapNativeRuntimeSchema();
        const auto Run=[](const char *Name,void(*Test)()) {
            std::cout<<"[Reactive:RX2] BEGIN "<<Name<<std::endl; Test();
            std::cout<<"[Reactive:RX2] PASS "<<Name<<std::endl;
        };
        Run("UnusedLiveEngine",UnusedLiveEngine);
        Run("ForeignRealmPreflight",ForeignRealmPreflight);
        Run("SourcesAndBindings",SourcesAndBindings); Run("CompositionAndEvents",CompositionAndEvents);
        Run("PreflightAndChildren",PreflightAndChildren); Run("AuthorityAndTargetRetirement",AuthorityAndTargetRetirement);
        Run("NativePlayStop",NativePlayStop);
        Run("GeometryAndSparseSubscriptions",GeometryAndSparseSubscriptions);
        Run("NativePoseAndParent",NativePoseAndParent);
        Run("SignalExecutionLifetime", SignalExecutionLifetime);
        Run("ScriptActivationBoundary", ScriptActivationBoundary);
        Run("SignalWaitAndShutdown", SignalWaitAndShutdown);
        Run("CompositionRetirementAndFailure",CompositionRetirementAndFailure);
        Run("RuntimeFactsAndTypedBindings",RuntimeFactsAndTypedBindings);
        Run("CreatorCounter",CreatorCounter);
        Run("SchemaRetirement",SchemaRetirement);
        std::cout<<"[Reactive:RX2] PASS native sources/bindings/aliases/Tween/composition/events/children/retirement\n";
        SDL_Quit(); return 0;
    } catch (const std::exception &E) { std::cerr<<"[Reactive:RX2] "<<E.what()<<'\n'; SDL_Quit(); return 1; }
}
