// SPDX-License-Identifier: MPL-2.0
#include "BenchmarkAllocationProbe.hpp"
#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/ModuleScript.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/classes/TextButton.hpp"
#include "gargantuan/services/ProcessService.hpp"
#include "gargantuan/gui/GuiResources.hpp"
#include "gargantuan/reactive/ReactiveRuntime.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include <SDL3/SDL.h>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <variant>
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
using Json=nlohmann::ordered_json;
using Clock=std::chrono::steady_clock;
void Check(bool Value,const char *Message) {if(!Value) throw std::runtime_error(Message);}
std::uint64_t PrivateBytes() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX C{};
    if(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&C),sizeof(C))) return C.PrivateUsage;
#endif
    return 0;
}
struct Host {
    std::shared_ptr<DataModel> World=std::make_shared<DataModel>();
    HeadlessRenderer Renderer{Vector2(800,600)};
    Engine Runtime{World,&Renderer};
    std::vector<std::shared_ptr<Script>> Scripts;
    std::vector<std::string> Errors;
    Host() {Runtime.ProcessService->Alive=true; Runtime.Script->RuntimeDiagnostic=[this](std::string Kind,std::string Message){if(Kind=="Error") Errors.push_back(Message);};}
    ~Host(){Runtime.Script->RuntimeDiagnostic={};}
    void Run(const std::string &Code) {
        auto Owner=std::make_shared<Script>(); Owner->SetSource(Code); Owner->SetParent(World); Scripts.push_back(Owner);
        Runtime.Script->RunBootstrapScript(Owner); Check(Owner->Status==ScriptStatus::Finished,Owner->ErrorMessage.c_str());
    }
    void Collect(){lua_gc(Runtime.Script->L,LUA_GCCOLLECT,0);lua_gc(Runtime.Script->L,LUA_GCCOLLECT,0);}
    double Number(const char *Name) {
        auto V=World->GetAttributeValue(Name);Check(V.has_value(),"counter missing");
        if(auto N=std::get_if<double>(&*V))return *N;
        if(auto N=std::get_if<int>(&*V))return *N;
        throw std::runtime_error("counter is not numeric");
    }
    Json Statistics() {
        auto R=Runtime.Script->GetExistingReactiveRuntime(); if(!R) return nullptr;
        auto S=R->GetStatistics();return {{"Nodes",S.LiveNodes},{"Scopes",S.LiveScopes},{"References",R->GetLuaReferenceCount()},
            {"Evaluations",S.Evaluations},{"Effects",S.Effects},{"EstimatedNativeBytes",S.EstimatedNativeBytes}};
    }
};
void Run(const std::string &Lane,unsigned Population) {
    Check(Lane=="Keyed"||Lane=="Rebuild","unknown lane"); Check(Population==500,"population must be 500");
    Host H; auto Store=std::make_shared<ModuleScript>();Store->SetName("CollectionStore");
    Store->SetSource("return {Lane='"+Lane+"',Population="+std::to_string(Population)+"}"); Store->SetParent(H.World);
    H.Runtime.Step();H.Collect();
    const auto BasePrivate=PrivateBytes(); const auto BaseLua=lua_totalbytes(H.Runtime.Script->L,-1);
    std::ifstream File(std::string(GARGANTUAN_REACTIVE_FIXTURE_ROOT)+"/Collections.luau");Check(bool(File),"fixture missing");
    const std::string Source{std::istreambuf_iterator<char>(File),std::istreambuf_iterator<char>()};
    Json Phases=Json::array();
    const auto Measure=[&](const std::string &Name,const std::string &Code) {
        BenchmarkAllocationProbe::Counts A;
        auto Start=Clock::now();
        {BenchmarkAllocationProbe::Scope Probe(A);H.Run(Code);H.Runtime.Step();H.Runtime.Step();}
        const auto Wall=std::chrono::duration<double,std::milli>(Clock::now()-Start).count();
        if(Name!="Destroy"&&!Name.starts_with("Close")) H.Run("local S=require('@game/CollectionStore');S.Check();S.CheckReuse()");
        H.Run("local S=require('@game/CollectionStore');game:SetAttribute('CollectionCreated',S.Created);game:SetAttribute('CollectionDead',S.Dead);game:SetAttribute('CollectionTextEvaluations',S.TextEvaluations)");
        Check(H.Errors.empty(),H.Errors.empty()?"":H.Errors.front().c_str());
        Phases.push_back({{"Name",Name},{"WallMs",Wall},{"CppRequests",A.Calls},{"CppRequestedBytes",A.Bytes},{"Stats",H.Statistics()},
            {"Created",H.Number("CollectionCreated")},{"Retired",H.Number("CollectionDead")},{"TextEvaluations",H.Number("CollectionTextEvaluations")}});
    };
    Measure("Create",Source);H.Collect();const auto RetainedPrivate=PrivateBytes();const auto RetainedLua=lua_totalbytes(H.Runtime.Script->L,-1);
    const auto IdleStats=H.Statistics();for(int I=0;I<16;++I)H.Runtime.Step();Check(IdleStats==H.Statistics(),"idle collection traversed graph");
    for(const auto *Action:{"Quantity","Insert","Remove","Reorder","Partial"})
        Measure(Action,"require('@game/CollectionStore').Action:Set('"+std::string(Action)+"')");
    auto Gui=H.World->FindFirstChild("CollectionGui",false);Check(bool(Gui),"GUI absent");
    auto Button=std::dynamic_pointer_cast<TextButton>(Gui->FindFirstChild("10001",false));Check(bool(Button),"native row absent");Button->Activated->Fire({});
    H.Run("local S=require('@game/CollectionStore');assert(S.Events==1);game:SetAttribute('CollectionCreated',S.Created);game:SetAttribute('CollectionDeadBefore',S.Dead);game:SetAttribute('CollectionTextEvaluations',S.TextEvaluations)");
    const auto Layout=H.Runtime.Gui->GetCommittedLayout();Check(Layout&&Layout->NodeByObject.contains(Button->GetObjectId()),"native layout row absent");
    const auto &Node=Layout->Nodes.at(Layout->NodeByObject.at(Button->GetObjectId()));
    Check(Node.Presentation.Text&&!Node.Presentation.Text->Glyphs.empty(),"shaped text absent");
    Measure("Destroy","require('@game/CollectionStore').Action:Set('Destroy')");Check(Gui->GetDestroyed(),"root did not retire");
    auto R=H.Runtime.Script->GetExistingReactiveRuntime();Check(R&&!R->GetStatistics().LiveNodes&&!R->GetStatistics().LiveScopes&&!R->GetLuaReferenceCount(),"graph roots survived cleanup");
    H.Run("local S=require('@game/CollectionStore');assert(S.Created==S.Dead);S.Clear()");H.Collect();
    for(int I=1;I<=4;++I) {
        // Each reopening starts with a fresh owned view and action state.
        Measure("Open"+std::to_string(I),Source);
        Measure("Close"+std::to_string(I),"require('@game/CollectionStore').Action:Set('Destroy')");
        Check(!R->GetStatistics().LiveNodes&&!R->GetStatistics().LiveScopes&&!R->GetLuaReferenceCount(),"reopen leaked graph roots");
        H.Run("local S=require('@game/CollectionStore');assert(S.Created==S.Dead);S.Clear()");H.Collect();
    }
    Json Result={{"Lane",Lane},{"Population",Population},{"FramesPerDelivery",2},{"Phases",Phases},
        {"BasePrivateBytes",BasePrivate},{"RetainedPrivateBytes",RetainedPrivate},{"BaseLuaBytes",BaseLua},{"RetainedLuaBytes",RetainedLua},
        {"CleanupPrivateBytes",PrivateBytes()},{"CleanupLuaBytes",lua_totalbytes(H.Runtime.Script->L,-1)},
        {"Idle16FramesGraphUnchanged",true},{"NativeEventChecked",true},{"ShapedTextChecked",true},{"PixelCapture",false}};
    std::cout<<"[Reactive:Collections] "<<Result.dump()<<std::endl;
}
}
int main(int Count,char **Args) {
    try {Check(Count==3,"usage: collections Keyed|Rebuild 500");BootstrapNativeRuntimeSchema();Run(Args[1],std::stoul(Args[2]));SDL_Quit();return 0;}
    catch(const std::exception &Error){std::cerr<<"[Reactive:Collections] "<<Error.what()<<std::endl;SDL_Quit();return 1;}
}
