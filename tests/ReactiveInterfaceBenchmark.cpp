// SPDX-License-Identifier: MPL-2.0
#include "BenchmarkAllocationProbe.hpp"
#include "gargantuan/Engine.hpp"
#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/TextButton.hpp"
#include "gargantuan/services/ProcessService.hpp"
#include "gargantuan/services/InputService.hpp"
#include "gargantuan/services/RunService.hpp"
#include "gargantuan/services/TweenService.hpp"
#include "gargantuan/classes/InputAction.hpp"
#include "gargantuan/classes/ProximityPrompt.hpp"
#include "gargantuan/gui/GuiResources.hpp"
#include "gargantuan/classes/ModuleScript.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/reactive/ReactiveRuntime.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <thread>
#include <variant>
#include <lualib.h>
#include <nlohmann/json.hpp>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <Psapi.h>
#endif
#ifndef GARGANTUAN_REACTIVE_FIXTURE_ROOT
#define GARGANTUAN_REACTIVE_FIXTURE_ROOT "tests/fixtures/reactive"
#endif
namespace {
using namespace gargantuan;
using Json = nlohmann::ordered_json;
using Clock = std::chrono::steady_clock;
void Check(bool Condition, const char *Message) {
    if (!Condition) throw std::runtime_error(std::string("[Reactive:Benchmark] ") + Message);
}
std::string Read(const std::filesystem::path &Path) {
    std::ifstream Input(Path);
    Check(static_cast<bool>(Input), "fixture source missing");
    return {std::istreambuf_iterator<char>(Input), std::istreambuf_iterator<char>()};
}
std::uint64_t PrivateBytes() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX Counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&Counters), sizeof(Counters)))
        return Counters.PrivateUsage;
#endif
    return 0;
}
struct Host {
    std::shared_ptr<DataModel> World = std::make_shared<DataModel>();
    HeadlessRenderer Renderer{Vector2(800, 600)};
    Engine Runtime{World, &Renderer};
    std::vector<std::shared_ptr<Script>> Scripts;
    std::vector<std::string> Diagnostics;
    Host() {
        Runtime.ProcessService->Alive=true;
        Runtime.Script->RuntimeDiagnostic = [this](std::string Severity, std::string Message) {
            if (Severity == "Error") Diagnostics.push_back(Message);
        };
    }
    ~Host() { Runtime.Script->RuntimeDiagnostic = {}; }
    std::shared_ptr<Script> Run(std::string Source) {
        auto Value = std::make_shared<Script>();
        Value->SetName("ReactiveBenchmark");
        Value->SetRunContext(Enums::RunContext::Server);
        Value->SetSource(std::move(Source));
        Value->SetParent(World);
        Scripts.push_back(Value);
        Runtime.Script->RunBootstrapScript(Value);
        Check(Value->Status != ScriptStatus::Error, Value->ErrorMessage.c_str());
        return Value;
    }
    bool Flag(const char *Name) const { return World->GetAttributeValue(Name) == WireValue(true); }
    double Number(const std::string &Name) const {
        const auto Value = World->GetAttributeValue(Name);
        Check(Value.has_value(), "numeric metric missing");
        if (const auto Result = std::get_if<double>(&*Value)) return *Result;
        if (const auto Result = std::get_if<int>(&*Value)) return *Result;
        throw std::runtime_error("[Reactive:Benchmark] unexpected numeric metric representation");
    }
    void Wait(const char *Name) {
        const auto Deadline = Clock::now() + std::chrono::seconds(90);
        while (!Flag(Name) && Clock::now() < Deadline) {
            Runtime.Script->Step();
            for (const auto &Value : Scripts)
                Check(Value->Status != ScriptStatus::Error, Value->ErrorMessage.c_str());
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        Check(Flag(Name), "fixture phase timed out");
        Check(Diagnostics.empty(), "runtime diagnostic during benchmark");
    }
    void Collect() { lua_gc(Runtime.Script->L, LUA_GCCOLLECT, 0); lua_gc(Runtime.Script->L, LUA_GCCOLLECT, 0); }
    std::size_t LuaBytes() const { return lua_totalbytes(Runtime.Script->L, -1); }
    void Module(const std::shared_ptr<Instance> &Parent, std::string Name, std::string Source) {
        auto Value = std::make_shared<ModuleScript>();
        Value->SetName(std::move(Name)); Value->SetSource(std::move(Source)); Value->SetParent(Parent);
    }
    void InstallFusion() {
        auto Root = std::make_shared<Folder>(); Root->SetName("FusionReference"); Root->SetParent(World);
        const auto Directory = std::filesystem::path(GARGANTUAN_REACTIVE_FIXTURE_ROOT) / "FusionReference";
        for (const auto &Entry : std::filesystem::recursive_directory_iterator(Directory)) {
            if (Entry.path().extension() != ".luau") continue;
            const auto Relative = Entry.path().lexically_relative(Directory);
            std::shared_ptr<Instance> Parent = Root;
            for (const auto &Part : Relative.parent_path()) {
                auto Child = Parent->FindFirstChild(Part.string(), false);
                if (!Child) {
                    auto FolderValue = std::make_shared<Folder>();
                    FolderValue->SetName(Part.string()); FolderValue->SetParent(Parent); Child = FolderValue;
                }
                Parent = Child;
            }
            Module(Parent, Entry.path().stem().string(), Read(Entry.path()));
        }
    }
};
Json Stats(const std::shared_ptr<ReactiveRuntime> &Runtime) {
    if (!Runtime) return nullptr;
    const auto S = Runtime->GetStatistics();
    return { {"LiveNodes", S.LiveNodes}, {"LiveScopes", S.LiveScopes}, {"Edges", S.Edges},
        {"Pending", S.Pending}, {"EstimatedNativeBytes", S.EstimatedNativeBytes},
        {"NodeCapacity", S.NodeCapacity}, {"ScopeCapacity", S.ScopeCapacity},
        {"LuaReferences", Runtime->GetLuaReferenceCount()}, {"Reads", S.Reads}, {"Writes", S.Writes},
        {"Evaluations", S.Evaluations}, {"EdgeVisits", S.EdgeVisits}, {"Effects", S.Effects} };
}

void Run(const std::string &Lane,unsigned Population) {
    Check(Lane=="Native" || Lane=="Fusion" || Lane=="Imperative","unknown interface lane");
    Check(Population==100 || Population==1000,"interface population must be 100 or 1000");
    Host Test; Test.InstallFusion();
    Test.Module(Test.World,"ReactiveInterfaceStore","return {Lane='"+Lane+"',Population="+std::to_string(Population)+"}");
    Test.Run("require('@game/FusionReference/Adapter')");
    Test.Runtime.Step(); Test.Collect();
    const auto BaseLua=Test.LuaBytes(),BasePrivate=PrivateBytes();
    BenchmarkAllocationProbe::Counts Creation;
    const auto Start=Clock::now();
    {
        BenchmarkAllocationProbe::Scope Allocations(Creation);
        Test.Run(Read(std::filesystem::path(GARGANTUAN_REACTIVE_FIXTURE_ROOT)/"Interface.luau"));
        Test.Wait("InterfaceReady");
        Test.Runtime.Step(); Test.Runtime.Step();
    }
    const auto CreateWall=std::chrono::duration<double>(Clock::now()-Start).count();
    Test.Collect();
    const auto RetainedLua=Test.LuaBytes(),RetainedPrivate=PrivateBytes();
    const auto Graph=Test.Runtime.Script->GetExistingReactiveRuntime();
    const auto Retained=Stats(Graph);
    Test.Run("local S=require('@game/ReactiveInterfaceStore');S.Check(0)");
    const auto BeforeIdle=Stats(Graph);
    BenchmarkAllocationProbe::Counts Idle;
    const auto IdleStart=Clock::now();
    {
        BenchmarkAllocationProbe::Scope Allocations(Idle);
        for(int I=0;I<16;++I) Test.Runtime.Step();
    }
    const auto IdleWall=std::chrono::duration<double>(Clock::now()-IdleStart).count();
    Check(BeforeIdle==Stats(Graph),"inactive interface traversed graph");
    BenchmarkAllocationProbe::Counts Active;
    const auto ActiveStart=Clock::now();
    {
        BenchmarkAllocationProbe::Scope Allocations(Active);
        for(int Round=1;Round<=32;++Round) {
            Test.Run("local S=require('@game/ReactiveInterfaceStore');S.Update("+std::to_string(Round)+")");
            Test.Runtime.Step(); Test.Runtime.Step();
            Test.Run("local S=require('@game/ReactiveInterfaceStore');S.Check("+std::to_string(Round)+")");
        }
    }
    const auto ActiveWall=std::chrono::duration<double>(Clock::now()-ActiveStart).count();
    auto Gui=Test.World->FindFirstChild("InterfaceGui",false);
    Check(static_cast<bool>(Gui),"interface GUI missing");
    const auto BeforeEvents=Test.Runtime.Gui->GetCommittedLayout();
    const auto EventStart=Clock::now();
    for(int Index=0;Index<16;++Index) {
        auto Button=std::dynamic_pointer_cast<TextButton>(Gui->Children.at(Index));
        Check(static_cast<bool>(Button),"actual event target missing");
        Button->Activated->Fire({});
    }
    Test.Run("local S=require('@game/ReactiveInterfaceStore');S.Flush()");
    Test.Runtime.Step(); Test.Runtime.Step();
    Test.Run("local S=require('@game/ReactiveInterfaceStore');S.Check(33);assert(S.Events==16)");
    const auto Layout=Test.Runtime.Gui->GetCommittedLayout();
    for(int Index=0;Index<16;++Index) {
        const auto Id=Gui->Children.at(Index)->GetObjectId();
        const auto Found=std::find_if(Layout->Nodes.begin(),Layout->Nodes.end(),[&](const auto &N){return N.Object==Id;});
        const auto Prior=BeforeEvents->Nodes.at(BeforeEvents->NodeByObject.at(Id)).Presentation.Text;
        Check(Found!=Layout->Nodes.end() && Found->Presentation.Text && Found->Presentation.Text!=Prior &&
            Found->Presentation.Text->InputBytes==9 && !Found->Presentation.Text->Glyphs.empty(),
            "native committed layout retained stale shaped text");
    }
    const auto EventWall=std::chrono::duration<double>(Clock::now()-EventStart).count();
    const auto Delivered=Stats(Graph);
    BenchmarkAllocationProbe::Counts Cleanup;
    const auto CleanupStart=Clock::now();
    {
        BenchmarkAllocationProbe::Scope Allocations(Cleanup);
        Test.Run("game:SetAttribute('InterfaceAction','Destroy')");
        Test.Wait("InterfaceDestroyed");
    }
    const auto CleanupWall=std::chrono::duration<double>(Clock::now()-CleanupStart).count();
    Check(Gui->GetDestroyed(),"scope interface root not destroyed");
    if(Graph) Check(!Graph->GetStatistics().LiveNodes && !Graph->GetStatistics().LiveScopes &&
        !Graph->GetLuaReferenceCount(),"interface cleanup retained graph/registry roots");
    Test.Collect();
    const auto CleanupLua=Test.LuaBytes(),CleanupPrivate=PrivateBytes();
    for(auto &Owner:Test.Scripts) Owner->SetEnabled(false);
    if(Graph) Check(!Graph->GetStatistics().LiveNodes && !Graph->GetLuaReferenceCount(),"owner retirement leaked roots");
    Check(Test.Diagnostics.empty(),"interface runtime diagnostics");
    Json Result={{"Lane",Lane},{"Population",Population},{"ActiveInterfaces",16},{"Rounds",32},
        {"Instances",2*Population+2},{"FramesPerDelivery",2},{"PixelCapture",false},{"ShapedTextChecked",true},
        {"CreateLuaSeconds",Test.Number("InterfaceCreateSeconds")},{"CreateWallSeconds",CreateWall},
        {"CreateCppRequests",Creation.Calls},{"CreateCppRequestedBytes",Creation.Bytes},
        {"BaseLuaBytes",BaseLua},{"RetainedLuaBytes",RetainedLua},
        {"BaseProcessPrivateBytes",BasePrivate},{"RetainedProcessPrivateBytes",RetainedPrivate},
        {"RetainedStats",Retained},{"DeliveredStats",Delivered},{"DestroyedStats",Stats(Graph)},
        {"Idle16FrameSeconds",IdleWall},{"IdleCppRequests",Idle.Calls},
        {"Active32DeliveryWallSeconds",ActiveWall},{"ActiveCppRequests",Active.Calls},
        {"Event16DeliveryWallSeconds",EventWall},{"CleanupWallSeconds",CleanupWall},
        {"CleanupCppRequests",Cleanup.Calls},{"CleanupLuaBytes",CleanupLua},
        {"CleanupProcessPrivateBytes",CleanupPrivate},{"EventCount",16},
        {"OutputChecks",34*Population},{"FinalActiveModelValue",33}};
    std::cout<<"[Reactive:Interface] "<<Result.dump()<<std::endl;
}

// Executes the delivered creator source, rather than a second approximation of
// its ownership. Native events drive its ordinary callbacks; graphical host
// input/proximity admission remains a separate qualification boundary.
void CreatorLifecycle() {
    Host Test;
    // Account for ordinary lazy Engine input/character initialization before
    // comparing the creator's owned definitions and frame connections.
    Test.Runtime.Step(); Test.Runtime.Step();
    const auto Input=Test.Runtime.Input;
    const auto RunService=Test.Runtime.RunService;
    const auto Actions=Input->GetCompiledActions().size();
    const auto Connections=[&] { return std::count_if(RunService->PreSimulation->Connections.begin(),
        RunService->PreSimulation->Connections.end(),[](const auto &C){return C->Connected;}); };
    const auto BeforeConnections=Connections();
    const auto Sample=std::filesystem::path(GARGANTUAN_REACTIVE_FIXTURE_ROOT)/"../../../samples/BeaconOutpost";
    const auto Source=Read(Sample/"Game/Outpost.server.luau");
    // Direct script startup bypasses the saved place's StarterGui provisioning.
    std::ifstream Project(Sample/".gargantuan/project.instance.json");
    Check(Project.is_open(),"Beacon Outpost project missing");
    const auto Place=InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json,Project);
    Check(Place.Ok&&Place.Instance,"Beacon Outpost project could not be loaded");
    const auto Starter=Place.Instance->FindFirstChild("StarterGui",false);
    const auto Terminal=Starter?Starter->FindFirstChild("FieldTerminal",false):nullptr;
    const auto PlayerGui=Test.World->FindFirstChild("PlayerGui",true);
    Check(Terminal&&PlayerGui,"creator terminal template or PlayerGui missing");
    Terminal->MarkPersistenceSubtreeArchivable();
    Terminal->Clone()->SetParent(PlayerGui);
    const auto Button=[&](const char *Name) {
        auto Value=std::dynamic_pointer_cast<TextButton>(Test.World->FindFirstChild(Name,true));
        Check(static_cast<bool>(Value),"creator button missing");
        Value->Activated->Fire({}); Test.Runtime.Step(); Test.Runtime.Step();
    };
    const auto Prompt=[&](const char *Name) {
        auto Value=std::dynamic_pointer_cast<ProximityPrompt>(Test.World->FindFirstChild(Name,true));
        Check(static_cast<bool>(Value),"creator prompt missing");
        Value->Triggered->Fire(std::shared_ptr<Player>{}); Test.Runtime.Step(); Test.Runtime.Step();
    };
    std::shared_ptr<Script> Owner;
    std::shared_ptr<InputAction> StaleAction;
    std::uint64_t PreviousGeneration=0;
    for(unsigned Lifetime=0;Lifetime<3;++Lifetime) {
        if(!Owner)Owner=Test.Run(Source);
        else {Owner->SetEnabled(true);Test.Runtime.Script->RunBootstrapScript(Owner);}
        Test.Runtime.Step(); Test.Runtime.Step();
        Check(Owner->Status==ScriptStatus::Finished,Owner->ErrorMessage.c_str());
        Check(Owner->GetExecutionGeneration()>PreviousGeneration,"creator restart reused its execution generation");
        PreviousGeneration=Owner->GetExecutionGeneration();
        if(StaleAction) {
            const auto Graph=Test.Runtime.Script->GetExistingReactiveRuntime();
            const auto Writes=Graph->GetStatistics().Writes;
            StaleAction->Pressed->Fire({}); Test.Runtime.Step();
            Check(Graph->GetStatistics().Writes==Writes,"retired input reached a restarted creator scope");
        }
        Check(Input->GetCompiledActions().size()==Actions+3,
            ("creator input definitions missing/duplicated: baseline="+std::to_string(Actions)+
             " current="+std::to_string(Input->GetCompiledActions().size())).c_str());
        Check(Connections()==BeforeConnections+1,"creator timing connection missing/duplicated");
        auto Controls=Input->FindFirstChild("OutpostControls",false);
        auto OldGui=Test.World->FindFirstChild("BeaconOutpostInterface",false);
        Check(Controls&&OldGui,"creator owned roots missing");
        Check(Controls->FindFirstChild("Terminal",false)&&Controls->FindFirstChild("Settings",false),
            "creator terminal or settings action missing");
        StaleAction=std::dynamic_pointer_cast<InputAction>(Controls->FindFirstChild("Backpack",false));
        Check(static_cast<bool>(StaleAction),"creator action missing");
        Button("BackpackToggle"); Button("UseTonic");
        Test.Run("assert(not game:FindFirstChild('UseTonic',true));assert(game:FindFirstChild('HealthCaption',true).Text=='Health   100 / 100')");
        Button("SettingsToggle"); Button("ReduceMotion");
        for(unsigned Recreate=0;Recreate<4;++Recreate) {
            auto Prior=Test.World->FindFirstChild("BeaconOutpostInterface",false);
            Button("RecreateInterface");
            Check(Prior->GetDestroyed(),"interface replacement retained prior GUI");
            Test.Run("assert(game:FindFirstChild('HealthCaption',true).Text=='Health   100 / 100');assert(not game:FindFirstChild('UseTonic',true))");
        }
        for(unsigned Cell=1;Cell<=3;++Cell) {
            auto Target=Test.World->FindFirstChild("AmberCell"+std::to_string(Cell),true);
            Check(static_cast<bool>(Target),"creator amber cell missing");
            auto Gather=std::dynamic_pointer_cast<ProximityPrompt>(Target->FindFirstChild("Gather",false));
            Check(static_cast<bool>(Gather),"creator gather prompt missing");
            Gather->Triggered->Fire(std::shared_ptr<Player>{}); Test.Runtime.Step(); Test.Runtime.Step();
        }
        Prompt("RepairRelay");
        auto Gate=Test.World->FindFirstChild("RelayGate",true);
        Check(static_cast<bool>(Gate),"creator gate missing");
        if(Lifetime<2) {
            for(unsigned Frame=0;Frame<140;++Frame) { Test.Runtime.Script->StepTweens(.01f);Test.Runtime.Step(); }
            Test.Run("assert(game:FindFirstChild('Objective',true).Text=='RELAY ONLINE  /  The outpost is safe.');assert(game:GetService('Workspace'):FindFirstChild('RelayGate').Position.Y==8)");
        } else {
            Button("ReduceMotion"); Prompt("Rest");
            Check(Test.Runtime.Script->GetTweenRuntime().GetValueAnimationCount()>0,"creator active reactive retirement was vacuous");
            Check(Test.Runtime.Script->GetTweenRuntime().HasPropertyClaim(Gate->GetObjectId(),"Transform"),"creator active world Tween retirement was vacuous");
        }
        auto FinalGui=Test.World->FindFirstChild("BeaconOutpostInterface",false);
        auto Display=PlayerGui->FindFirstChild("TerminalDisplay",false);
        Check(static_cast<bool>(Display),"creator terminal display missing");
        Owner->SetEnabled(false); Test.Runtime.Step();
        Check(Display->GetDestroyed()&&!PlayerGui->FindFirstChild("TerminalDisplay",false)&&
            PlayerGui->FindFirstChild("FieldTerminal",false),"creator terminal retirement failed");
        const auto Graph=Test.Runtime.Script->GetExistingReactiveRuntime();
        Check(Graph&&!Graph->GetStatistics().LiveNodes&&!Graph->GetStatistics().LiveScopes&&
            !Graph->GetLuaReferenceCount(),"creator retirement retained graph roots");
        Check(Controls->GetDestroyed()&&FinalGui->GetDestroyed(),"creator retirement retained owned Instances");
        Check(Input->GetCompiledActions().size()==Actions,"creator input definitions failed to drain");
        Check(Connections()==BeforeConnections,"creator frame connection failed to drain");
        Check(!Test.Runtime.Script->GetTweenRuntime().GetValueAnimationCount(),"creator animation tracks failed to drain");
        Check(!Test.Runtime.Script->GetTweenRuntime().HasPropertyClaim(Gate->GetObjectId(),"Transform"),"creator world Tween claim failed to drain");
        RunService->PreSimulation->Fire(.1f); Test.Runtime.Script->Step();
        Check(Test.Diagnostics.empty(),"creator diagnostic during lifecycle exercise");
        Test.Collect();
    }
    std::cout<<"[Reactive:CreatorLifecycle] "<<Json({{"ScriptLifetimes",3},{"ScriptInstances",1},{"Restarts",2},{"InterfaceReplacements",12},
        {"InitialInputActions",Actions},{"FinalInputActions",Input->GetCompiledActions().size()},
        {"FinalFrameConnections",Connections()},{"GraphRootsDrained",true},{"CompletedWorldObjectives",2},
        {"ActiveReactiveAndWorldTweenRetirement",true},{"NativeEventsOnly",true}}).dump()<<std::endl;
}
void CreatorEconomics(const std::string &Lane) {
    Check(Lane=="Native"||Lane=="Fusion"||Lane=="Imperative","unknown creator comparison lane");
    Host Test;Test.InstallFusion();
    Test.Module(Test.World,"ReactiveInterfaceStore","return {Lane='"+Lane+"'}");
    Test.Run("require('@game/FusionReference/Adapter')");Test.Runtime.Step();Test.Collect();
    const auto BaseLua=Test.LuaBytes(),BasePrivate=PrivateBytes();
    BenchmarkAllocationProbe::Counts Create,Active,Retire;
    const auto Start=Clock::now();
    {
        BenchmarkAllocationProbe::Scope Allocations(Create);
        Test.Run(Read(std::filesystem::path(GARGANTUAN_REACTIVE_FIXTURE_ROOT)/"CreatorInterface.luau"));
        Test.Runtime.Step();Test.Runtime.Step();
    }
    const auto CreateSeconds=std::chrono::duration<double>(Clock::now()-Start).count();
    Test.Run("require('@game/ReactiveInterfaceStore').Check()");Test.Collect();
    const auto RetainedLua=Test.LuaBytes(),RetainedPrivate=PrivateBytes();
    const auto Graph=Test.Runtime.Script->GetExistingReactiveRuntime();
    const auto Retained=Stats(Graph);
    const auto ActiveStart=Clock::now();
    {
        BenchmarkAllocationProbe::Scope Allocations(Active);
        for(unsigned Round=1;Round<=48;++Round) {
            auto Command=Test.Run("require('@game/ReactiveInterfaceStore').Update("+std::to_string(Round)+")");
            Test.Runtime.Step();Test.Runtime.Step();
            Test.Run("require('@game/ReactiveInterfaceStore').Check()")->Destroy();Command->Destroy();
        }
    }
    const auto ActiveSeconds=std::chrono::duration<double>(Clock::now()-ActiveStart).count();
    Test.Collect();const auto AfterUpdatesLua=Test.LuaBytes();
    const auto RetireStart=Clock::now();
    {
        BenchmarkAllocationProbe::Scope Allocations(Retire);
        Test.Run("require('@game/ReactiveInterfaceStore').Destroy()");Test.Runtime.Step();
    }
    const auto RetireSeconds=std::chrono::duration<double>(Clock::now()-RetireStart).count();
    Check(!Test.World->FindFirstChild("CreatorComparisonGui",false),"creator comparison retained GUI");
    if(Graph)Check(!Graph->GetStatistics().LiveScopes&&!Graph->GetStatistics().LiveNodes&&
        !Graph->GetLuaReferenceCount(),"creator comparison retained graph roots");
    Check(Test.Diagnostics.empty(),"creator comparison runtime diagnostic");Test.Collect();
    std::cout<<"[Reactive:CreatorEconomics] "<<Json({{"Lane",Lane},{"Rounds",48},{"Replacements",12},
        {"AnimationKernelCompared",false},{"FusionEngineInstanceAdapter",true},{"FramesPerDelivery",2},
        {"CreateWallSeconds",CreateSeconds},{"Active48WallSeconds",ActiveSeconds},{"RetireWallSeconds",RetireSeconds},
        {"CreateCppRequests",Create.Calls},{"CreateCppRequestedBytes",Create.Bytes},
        {"ActiveCppRequests",Active.Calls},{"ActiveCppRequestedBytes",Active.Bytes},
        {"RetireCppRequests",Retire.Calls},{"RetireCppRequestedBytes",Retire.Bytes},
        {"BaseLuaBytes",BaseLua},{"RetainedLuaBytes",RetainedLua},{"AfterUpdatesLuaBytes",AfterUpdatesLua},
        {"CleanupLuaBytes",Test.LuaBytes()},{"BasePrivateBytes",BasePrivate},{"RetainedPrivateBytes",RetainedPrivate},
        {"CleanupPrivateBytes",PrivateBytes()},{"RetainedStats",Retained},{"DestroyedStats",Stats(Graph)},
        {"FreshScriptControlCostIncluded",true},{"OutputChecks",49},{"GraphicalCapture",false}}).dump()<<std::endl;
}
}
int main(int Count,char **Arguments) {
    struct Cleanup {~Cleanup(){SDL_Quit();}} Sdl;
    try {
        BootstrapNativeRuntimeSchema();
        if(Count==2&&std::string(Arguments[1])=="--creator-lifecycle") {CreatorLifecycle();return 0;}
        if(Count==3&&std::string(Arguments[1])=="--creator-economics") {CreatorEconomics(Arguments[2]);return 0;}
        Check(Count==3,"usage: interface Native|Fusion|Imperative 100|1000 OR --creator-lifecycle");
        Run(Arguments[1],std::stoul(Arguments[2]));return 0;
    } catch(const std::exception &Error){std::cerr<<Error.what()<<'\n';return 1;}
}
