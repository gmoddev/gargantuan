// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/ModuleScript.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/classes/TextButton.hpp"
#include "gargantuan/services/ProcessService.hpp"
#include "gargantuan/services/TweenService.hpp"
#include "gargantuan/reactive/ReactiveRuntime.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/scripting/NativeCallback.hpp"
#include "gargantuan/scripting/ExecutionBudget.hpp"
#include "gargantuan/math/Spring.hpp"
#include <SDL3/SDL.h>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <vector>
#ifndef GARGANTUAN_REACTIVE_EXAMPLE_ROOT
#define GARGANTUAN_REACTIVE_EXAMPLE_ROOT "docs/examples"
#endif
namespace {
using namespace gargantuan;
void Check(bool Value,const char *Message){if(!Value)throw std::runtime_error(Message);}
struct Host {
    std::shared_ptr<DataModel> World=std::make_shared<DataModel>();
    HeadlessRenderer Renderer{Vector2(800,600)};
    Engine Runtime{World,&Renderer};
    std::vector<std::string> Errors;
    Host(){Runtime.ProcessService->Alive=true;Runtime.Script->RuntimeDiagnostic=[this](std::string Kind,std::string Text){if(Kind=="Error")Errors.push_back(Text);};auto Store=std::make_shared<ModuleScript>();Store->SetName("Store");Store->SetSource("return {}");Store->SetParent(World);}
    ~Host(){Runtime.Script->RuntimeDiagnostic={};}
    std::shared_ptr<Script> Run(const std::string &Code,Enums::RunContext Context=Enums::RunContext::Server){auto Owner=std::make_shared<Script>();Owner->SetName("RX4Exercise");Owner->SetRunContext(Context);Owner->SetSource(Code);Owner->SetParent(World);Runtime.Script->RunBootstrapScript(Owner);Check(Owner->Status==ScriptStatus::Finished,Owner->ErrorMessage.c_str());return Owner;}
    void Flush(){Runtime.Script->Step();}
    void Advance(float Delta){Runtime.Script->StepTweens(Delta);Flush();}
    void Command(const std::string &Code){Run("local S=require('@game/Store');S.Command:Set("+Code+")");Flush();}
    void Empty(){auto R=Runtime.Script->GetExistingReactiveRuntime();Check(R&&!R->GetStatistics().LiveNodes&&!R->GetStatistics().LiveScopes&&!R->GetLuaReferenceCount(),"[Reactive:RX4] Graph roots remain");Check(!Runtime.Script->GetTweenRuntime().GetValueAnimationCount(),"[Reactive:RX4] Active value tracks remain");}
    void Retire(const std::shared_ptr<Script> &Owner){Owner->SetEnabled(false);Flush();Empty();}
    void Clean(){Check(Errors.empty(),Errors.empty()?"":Errors.front().c_str());}
};
const char *Controls=R"(
S.Command=Scope:Value({Op='None'})
Scope:Observer(S.Command):OnChange(function()
 local C=Reactive.Peek(S.Command)
 if C.Op=='Destroy' then Scope:Destroy() else S.Anim[C.Op](S.Anim,C.Value) end
end)
)";
void Solver() {
    const double Pi=std::acos(-1.0);
    for(double Damping:{0.,0.2,0.9999999999,1.,1.0000000001,2.,100.}) {
        const auto One=Spring::Step(0.4,-0.3,1.,2.,Damping,0.7);
        auto Split=std::pair{0.4,-0.3};for(int I=0;I<70;++I)Split=Spring::Step(Split.first,Split.second,1.,2.,Damping,0.01);
        Check(std::abs(One.first-Split.first)<1e-9&&std::abs(One.second-Split.second)<1e-8,"[Reactive:RX4] Spring subdivision invariance");
        // Independent fourth-order integration of the defining differential
        // equation checks the closed form, rather than its own coefficients.
        double X=.4,V=-.3;const double H=.0001,W=4*Pi;
        const auto A=[&](double P,double Q){return -2*Damping*W*Q-W*W*(P-1);};
        for(int I=0;I<7000;++I){const double K1X=V,K1V=A(X,V),K2X=V+H*K1V/2,K2V=A(X+H*K1X/2,V+H*K1V/2),K3X=V+H*K2V/2,K3V=A(X+H*K2X/2,V+H*K2V/2),K4X=V+H*K3V,K4V=A(X+H*K3X,V+H*K3V);X+=H*(K1X+2*K2X+2*K3X+K4X)/6;V+=H*(K1V+2*K2V+2*K3V+K4V)/6;}
        Check(std::abs(X-One.first)<1e-7&&std::abs(V-One.second)<1e-6,"[Reactive:RX4] Closed form differs from ODE integration");
    }
    auto Critical=Spring::Step(0,0,1,1,1,.25);double W=2*Pi;
    Check(std::abs(Critical.first-(1-(1+W*.25)*std::exp(-W*.25)))<1e-12,"[Reactive:RX4] Critical analytic control");
    auto Long=Spring::Step(1e300,0,0,1000,1,1e30);Check(Long.first==0&&Long.second==0,"[Reactive:RX4] Long-gap decay");
    Check(Spring::Step(.4,.3,1,2,1,0)==std::pair{.4,.3},"[Reactive:RX4] Zero delta");
    for(double F:{0.,-1.,1001.,std::numeric_limits<double>::infinity()}){bool Rejected=false;try{Spring::Step(0,0,1,F,1,.1);}catch(const std::invalid_argument &){Rejected=true;}Check(Rejected,"[Reactive:RX4] Invalid frequency accepted");}
}
void TimelineAndRetarget() {
    Host H;
    auto Owner=H.Run(std::string(R"(
local S=require('@game/Store');local Scope=Reactive.Scope();S.Goal=Scope:Value(0)
S.Anim=Scope:Tween(S.Goal,TweenInfo.new(1,Enum.EasingStyle.Linear,Enum.EasingDirection.In,0,false,.25))
S.Button=Scope:New('TextButton',{Name='Animated',Rotation=S.Anim,Parent=game})
assert(Reactive.Peek(S.Anim)==0 and not S.Anim:IsAnimating())
assert(not pcall(function() S.Anim:Set(2) end),'animation is read-only')
S.Goal:Set(100)
)" )+Controls);
    H.Flush();H.Advance(-1);H.Advance(std::numeric_limits<float>::infinity());H.Advance(std::numeric_limits<float>::quiet_NaN());H.Advance(.125f);H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.Anim)==0)");
    const auto Before=H.Runtime.Script->GetExistingReactiveRuntime()->GetStatistics().Evaluations;
    H.Runtime.Script->StepTweens(.375f);
    Check(H.Runtime.Script->GetExistingReactiveRuntime()->GetStatistics().Evaluations==Before,"[Reactive:RX4] Animation phase executed graph processors");
    H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.Anim)==25 and S.Button.Rotation==0,'state sample precedes deferred sink')");H.Flush();
    H.Command("{Op='Pause'}");H.Advance(10);H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.Anim)==25 and S.Button.Rotation==25)");
    Check(!H.Runtime.Script->GetTweenRuntime().GetValueAnimationCount(),"[Reactive:RX4] Paused track sampled");
    H.Command("{Op='Resume'}");H.Run("require('@game/Store').Goal:Set(200)");H.Flush();
    H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.Anim)==25,'retarget jumped')");
    H.Advance(.75f);H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.Anim)==112.5)");H.Advance(.5f);
    H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.Anim)==200 and not S.Anim:IsAnimating())");
    H.Run("local S=require('@game/Store');assert(not pcall(function() S.Anim:Pause() end),'foreign execution controls denied');S.Goal:Set(0)");H.Flush();H.Advance(.5f);
    H.Command("{Op='Stop'}");H.Advance(5);H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.Anim)==150 and not S.Anim:IsAnimating())");
    H.Command("{Op='Resume'}");H.Advance(1.25f);H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.Anim)==0)");
    H.Retire(Owner);H.Clean();
}
void SpringDynamics() {
    Host H;
    auto Owner=H.Run(std::string(R"(
local S=require('@game/Store');local Scope=Reactive.Scope();S.Goal=Scope:Value(0);S.Frequency=Scope:Value(2);S.Damping=Scope:Value(1)
S.Anim=Scope:Spring(S.Goal,S.Frequency,S.Damping);S.Goal:Set(10)
)" )+Controls);H.Flush();H.Advance(.1f);
    H.Run("local S=require('@game/Store');S.Position=Reactive.Peek(S.Anim);S.Velocity=S.Anim:GetVelocity();assert(S.Position>0 and S.Position<10 and S.Velocity>0);S.Goal:Set(20)");H.Flush();
    H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.Anim)==S.Position and S.Anim:GetVelocity()==S.Velocity,'spring retarget continuity')");
    H.Command("{Op='Pause'}");H.Advance(9);H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.Anim)==S.Position and S.Anim:GetVelocity()==S.Velocity)");
    H.Command("{Op='Resume'}");for(int I=0;I<240;++I)H.Advance(1.f/120);
    H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.Anim)==20 and S.Anim:GetVelocity()==0 and not S.Anim:IsAnimating())");
    auto &T=H.Runtime.Script->GetTweenRuntime();const auto Samples=T.GetValueAnimationSamples();const auto Graph=H.Runtime.Script->GetExistingReactiveRuntime()->GetStatistics();
    for(int I=0;I<128;++I)H.Advance(1.f/60);
    Check(T.GetValueAnimationSamples()==Samples&&H.Runtime.Script->GetExistingReactiveRuntime()->GetStatistics().Reads==Graph.Reads,"[Reactive:RX4] Settled animation has frame work");
    H.Command("{Op='AddVelocity',Value=10}");H.Advance(.01f);H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.Anim)>20)");
    H.Command("{Op='SetVelocity',Value=0}");H.Command("{Op='SetPosition',Value=5}");H.Command("{Op='Stop'}");H.Advance(3);H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.Anim)==5 and S.Anim:GetVelocity()==0)");
    H.Retire(Owner);H.Clean();
}
void TypesAndRecovery() {
    Host H;
    auto Owner=H.Run(R"(
local S=require('@game/Store');local Scope=Reactive.Scope()
local Values={{0,10},{Vector2.new(),Vector2.new(10,20)},{Vector3.new(),Vector3.new(10,20,30)},
 {Color3.new(0,0,0),Color3.new(.5,.6,.7)},{UDim.new(0,0),UDim.new(1,100)},{UDim2.new(),UDim2.new(1,100,2,200)},{CFrame.new(),CFrame.new(10,20,30)*CFrame.Angles(0,math.pi/2,0)}}
S.Outputs={};S.Goals={};S.Expected={}
for Index,Pair in Values do
 local Goal=Scope:Value(Pair[1]);table.insert(S.Goals,Goal);table.insert(S.Expected,Pair[2])
 table.insert(S.Outputs,Scope:Tween(Goal,TweenInfo.new(1,Enum.EasingStyle.Linear)))
 if Index<7 then table.insert(S.Outputs,Scope:Spring(Goal,3,1)) end
 Goal:Set(Pair[2])
end
for _,Bad in {'bad',true,{},function()end,Instance.new('Folder'),0/0,math.huge} do
 assert(not pcall(function() Scope:Tween(Bad) end));assert(not pcall(function() Scope:Spring(Bad) end))
end
assert(not pcall(function() Scope:Spring(CFrame.new()) end))
for _,F in {0,-1,1001,math.huge} do assert(not pcall(function() Scope:Spring(0,F,1) end)) end
for _,D in {-1,101,0/0} do assert(not pcall(function() Scope:Spring(0,2,D) end)) end
S.G=Scope:Value(0);S.F=Scope:Value(3);S.A=Scope:Spring(S.G,S.F,1);S.G:Set(10)
)");H.Flush();for(int I=0;I<240;++I)H.Advance(1.f/120);
    H.Run(R"(
local S=require('@game/Store');local Offset=1
for Index,Goal in S.Expected do
 for Lane=1,if Index<7 then 2 else 1 do
 local Actual=Reactive.Peek(S.Outputs[Offset+Lane-1]);assert(typeof(Actual)==typeof(Goal))
 if typeof(Goal)=='CFrame' then assert((Actual.Position-Goal.Position).Magnitude<.0001 and (Actual.LookVector-Goal.LookVector).Magnitude<.0001)
 elseif typeof(Goal)=='Color3' then assert(Actual.R==Goal.R and Actual.G==Goal.G and Actual.B==Goal.B)
 elseif typeof(Goal)=='UDim2' then assert(Actual.X.Scale==Goal.X.Scale and Actual.X.Offset==Goal.X.Offset and Actual.Y.Scale==Goal.Y.Scale and Actual.Y.Offset==Goal.Y.Offset)
 else assert(Actual==Goal,'terminal value mismatch '..tostring(Index)..'/'..tostring(Lane)) end
 end
 Offset+=if Index<7 then 2 else 1
end
S.Before=Reactive.Peek(S.A);S.F:Set(-1)
)");H.Flush();H.Advance(1);H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.A)==S.Before and not S.A:IsAnimating());S.F:Set(3);S.G:Set(20)");H.Flush();H.Advance(3);
    H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.A)==20);S.G:Set('bad')");H.Flush();H.Advance(1);
    H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.A)==20);S.G:Set(30)");H.Flush();H.Advance(3);
    H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.A)==30)");Check(H.Errors.size()>=2,"[Reactive:RX4] Missing invalid-input diagnostics");H.Errors.clear();H.Retire(Owner);H.Clean();
}
void ReverseAndParameterStates() {
    Host H;
    auto Owner=H.Run(std::string(R"(
local S=require('@game/Store');local Scope=Reactive.Scope();S.Goal=Scope:Value(0)
S.Info=Scope:Value(TweenInfo.new(1,Enum.EasingStyle.Linear,Enum.EasingDirection.In,1,true))
S.Anim=Scope:Tween(S.Goal,S.Info);S.Goal:Set(10)
)" )+Controls);H.Flush();H.Advance(1);
    H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.Anim)==10 and S.Anim:IsAnimating())");H.Command("{Op='Pause'}");H.Command("{Op='Resume'}");H.Advance(1);
    H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.Anim)==0 and S.Anim:IsAnimating())");H.Advance(2);
    H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.Anim)==0 and not S.Anim:IsAnimating());S.Info:Set(TweenInfo.new(0));S.Goal:Set(5)");H.Flush();
    H.Advance(0);H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.Anim)==5,'zero-duration TweenService sampling boundary')");H.Advance(.01f);
    H.Run("local S=require('@game/Store');assert(Reactive.Peek(S.Anim)==5 and not S.Anim:IsAnimating())");H.Retire(Owner);H.Clean();
}
void EasingAndOwnership() {
    Host H;
    auto Owner=H.Run(R"(
local S=require('@game/Store');local Scope=Reactive.Scope();S.Goal=Scope:Value(0);S.Values={}
for _,Style in Enum.EasingStyle:GetEnumItems() do
 for _,Direction in Enum.EasingDirection:GetEnumItems() do
  table.insert(S.Values,{State=Scope:Tween(S.Goal,TweenInfo.new(1,Style,Direction)),Style=Style,Direction=Direction})
 end
end
assert(#S.Values==33)
local Pure=Scope:Computed(function() return Scope:Tween(1) end)
assert(not pcall(Reactive.Peek,Pure))
S.Goal:Set(1)
)");H.Errors.clear();H.Flush();H.Advance(.37f);
    H.Run(R"(
local S=require('@game/Store');for _,Entry in S.Values do
 local Expected=game:GetService('TweenService'):GetValue(.37,Entry.Style,Entry.Direction)
 assert(math.abs(Reactive.Peek(Entry.State)-Expected)<.000001)
end
)");H.Advance(.63f);
    H.Run("local S=require('@game/Store');for _,Entry in S.Values do assert(Reactive.Peek(Entry.State)==1 and not Entry.State:IsAnimating()) end");
    H.Retire(Owner);H.Clean();
}
int ReadOnly(lua_State *L){return InvokeNativeCallback(L,[&]{auto C=GetCurrentScriptSecurityContext();C.Capabilities={ScriptCapability::ReadDataModel};ScriptSecurityScope Authority(C);lua_pushvalue(L,1);if(CallGameplay(L,0,0)!=LUA_OK)throw std::runtime_error("read-only callback failed");return 0;});}
void SinkEligibilityAndAuthority() {
    Host H;lua_pushcfunction(H.Runtime.Script->L,ReadOnly,"RX4ReadOnly");lua_setglobal(H.Runtime.Script->L,"RX4ReadOnly");
    auto Owner=H.Run(R"(
local S=require('@game/Store');local Scope=Reactive.Scope();local Goal=Scope:Value(0)
local A=Scope:Tween(Goal,TweenInfo.new(1,Enum.EasingStyle.Linear))
local Button=Scope:New('TextButton',{Name='IntSink',Rotation=A,ZIndex=A,Parent=game})
assert(not pcall(function() Scope:Bind(Button,'LayoutOrder',A) end),'unmarked direct sink')
assert(not pcall(function() Scope:New('TextButton',{LayoutOrder=A}) end),'constructor preflight must enforce eligibility')
local Existing=game:GetService('TweenService'):Create(Button,TweenInfo.new(1),{Rotation=90})
assert(not pcall(function() Existing:Play() end),'ordinary Tween cannot replace reactive binding')
Existing:Destroy()
RX4ReadOnly(function()
 local Other=Scope:Tween(1)
 assert(not pcall(function() Scope:Bind(Button,'TextSize',Other) end),'native stepping must not grant write authority')
end)
S.Button=Button;Goal:Set(5)
)");H.Flush();H.Advance(.5f);H.Run("local S=require('@game/Store');assert(S.Button.Rotation==2.5 and S.Button.ZIndex==3,'native integer rounding')");H.Retire(Owner);H.Clean();
}
void AdmissionAndCleanup() {
    Host H;
    auto Owner=H.Run(R"(
local S=require('@game/Store');local Scope=Reactive.Scope();S.Goal=Scope:Value(0);S.Values={}
for I=1,1025 do S.Values[I]=Scope:Spring(S.Goal) end
S.Command=Scope:Value('None');Scope:Observer(S.Command):OnChange(function()
 if Reactive.Peek(S.Command)=='Destroy' then Scope:Destroy() end
end)
S.Goal:Set(1)
)");H.Flush();
    Check(H.Runtime.Script->GetTweenRuntime().GetValueAnimationCount()==1024,"[Reactive:RX4] Active bound not enforced");
    Check(!H.Errors.empty(),"[Reactive:RX4] Admission overflow did not diagnose");H.Errors.clear();
    H.Run("require('@game/Store').Command:Set('Destroy')");H.Flush();H.Empty();H.Retire(Owner);H.Clean();
    Host Vm;Vm.Run("local S=require('@game/Store');local Scope=Reactive.Scope();S.G=Scope:Value(0);S.A=Scope:Spring(S.G);S.G:Set(1)");Vm.Flush();
    auto R=Vm.Runtime.Script->GetExistingReactiveRuntime();Vm.Runtime.Script->ShutdownRuntime();
    Check(!R->GetStatistics().LiveNodes&&!R->GetLuaReferenceCount()&&!Vm.Runtime.Script->GetTweenRuntime().GetValueAnimationCount(),"[Reactive:RX4] Shutdown leaked active track");
}
void ClientMotion() {
    Host H;auto Now=std::chrono::steady_clock::now();H.Runtime.SetDevelopmentClock([&]{return Now;});
    std::ifstream File(std::string(GARGANTUAN_REACTIVE_EXAMPLE_ROOT)+"/ReactiveMotion.client.luau");Check(bool(File),"[Reactive:RX4] Client example missing");
    auto Owner=H.Run(std::string(std::istreambuf_iterator<char>(File),{}),Enums::RunContext::Client);
    auto Gui=H.World->FindFirstChild("ReactiveMotion",true);Check(bool(Gui),"[Reactive:RX4] Client GUI missing");
    auto Button=std::dynamic_pointer_cast<TextButton>(Gui->FindFirstChild("Expand",false));
    H.Runtime.Step();Button->Activated->Fire({});H.Flush();Now+=std::chrono::milliseconds(200);H.Runtime.Step();H.Runtime.Step();
    Check(Button->GetSize().X.Offset>200&&Button->GetSize().X.Offset<=260&&Button->GetRotation()>0&&Button->GetText()=="Expanded","[Reactive:RX4] Client native motion not delivered");
    Now+=std::chrono::seconds(3);H.Runtime.Step();H.Runtime.Step();
    Check(Button->GetSize().X.Offset==260&&Button->GetSize().Y.Offset==70&&Button->GetRotation()==10,"[Reactive:RX4] Client native motion did not settle exactly");
    H.Retire(Owner);Check(Gui->GetDestroyed(),"[Reactive:RX4] Client GUI not retired");H.Clean();
}
void ClockAndRetirement() {
    Host H;auto Now=std::chrono::steady_clock::now();H.Runtime.SetDevelopmentClock([&]{return Now;});
    auto Owner=H.Run(R"(
local S=require('@game/Store');local Scope=Reactive.Scope();S.G=Scope:Value(0);S.A=Scope:Tween(S.G,TweenInfo.new(1,Enum.EasingStyle.Linear));S.G:Set(100)
)");H.Flush();H.Runtime.Step();Now+=std::chrono::milliseconds(250);H.Runtime.Step();H.Runtime.Step();
    H.Run("local S=require('@game/Store');assert(math.abs(Reactive.Peek(S.A)-25)<.001,'simulation clock sampling')");
    H.Retire(Owner);H.Clean();
    Host Schema;auto O=Schema.Run("local S=require('@game/Store');local Q=Reactive.Scope();S.G=Q:Value(0);S.A=Q:Spring(S.G);S.G:Set(1)");Schema.Flush();
    BootstrapPackagedRuntimeSchema(std::nullopt);Schema.Advance(.1f);Schema.Empty();O->SetEnabled(false);Schema.Clean();
}
}
int main(){try{BootstrapNativeRuntimeSchema();for(auto [Name,Test]:{std::pair<const char *,void(*)()>{"Solver",Solver},{"TimelineAndRetarget",TimelineAndRetarget},{"SpringDynamics",SpringDynamics},{"TypesAndRecovery",TypesAndRecovery},{"ReverseAndParameterStates",ReverseAndParameterStates},{"EasingAndOwnership",EasingAndOwnership},{"SinkEligibilityAndAuthority",SinkEligibilityAndAuthority},{"AdmissionAndCleanup",AdmissionAndCleanup},{"ClientMotion",ClientMotion},{"ClockAndRetirement",ClockAndRetirement}}){std::cout<<"[Reactive:RX4] BEGIN "<<Name<<std::endl;Test();std::cout<<"[Reactive:RX4] PASS "<<Name<<std::endl;}SDL_Quit();return 0;}catch(const std::exception &Error){std::cerr<<"[Reactive:RX4] "<<Error.what()<<std::endl;SDL_Quit();return 1;}}
