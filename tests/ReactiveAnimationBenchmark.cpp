// SPDX-License-Identifier: MPL-2.0
#include "BenchmarkAllocationProbe.hpp"
#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/ModuleScript.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/services/ProcessService.hpp"
#include "gargantuan/services/TweenService.hpp"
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
using namespace gargantuan;using Clock=std::chrono::steady_clock;using Json=nlohmann::ordered_json;
void Check(bool V,const char *M){if(!V)throw std::runtime_error(M);}
std::uint64_t PrivateBytes(){
#ifdef _WIN32
 PROCESS_MEMORY_COUNTERS_EX C{};if(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&C),sizeof(C)))return C.PrivateUsage;
#endif
 return 0;
}
struct Host {
 std::shared_ptr<DataModel> World=std::make_shared<DataModel>();HeadlessRenderer Renderer{Vector2(800,600)};Engine Runtime{World,&Renderer};
 std::vector<std::shared_ptr<Script>> Scripts;std::vector<std::string> Errors;Clock::time_point Now=Clock::now();
 Host(){Runtime.ProcessService->Alive=true;Runtime.SetDevelopmentClock([this]{return Now;});Runtime.Script->GetTweenRuntime();Runtime.Script->RuntimeDiagnostic=[this](std::string K,std::string M){if(K=="Error")Errors.push_back(M);};}
 ~Host(){Runtime.Script->RuntimeDiagnostic={};}
 void Run(const std::string &Code){auto O=std::make_shared<Script>();O->SetSource(Code);O->SetParent(World);Scripts.push_back(O);Runtime.Script->RunBootstrapScript(O);Check(O->Status!=ScriptStatus::Error,O->ErrorMessage.c_str());}
 void Frame(){Now+=std::chrono::milliseconds(10);Runtime.Step();}
 void Collect(){lua_gc(Runtime.Script->L,LUA_GCCOLLECT,0);lua_gc(Runtime.Script->L,LUA_GCCOLLECT,0);}
 bool Flag(const char *Name){return World->GetAttributeValue(Name)==WireValue(true);}
 Json Stats(){auto R=Runtime.Script->GetExistingReactiveRuntime();if(!R)return nullptr;auto S=R->GetStatistics();return {{"Nodes",S.LiveNodes},{"Scopes",S.LiveScopes},{"References",R->GetLuaReferenceCount()},{"Reads",S.Reads},{"Evaluations",S.Evaluations},{"Effects",S.Effects},{"NativeEstimateBytes",S.EstimatedNativeBytes}};}
};
void Run(const std::string &Lane,const std::string &Kind,unsigned N){
 Check((Lane=="Native"||Lane=="Luau")&&(Kind=="Tween"||Kind=="Spring")&&(N==100||N==10000),"usage: animation Native|Luau Tween|Spring 100|10000");
 Host H;auto Store=std::make_shared<ModuleScript>();Store->SetName("AnimationStore");Store->SetSource("return {Lane='"+Lane+"',Kind='"+Kind+"',Population="+std::to_string(N)+"}");Store->SetParent(H.World);
 H.Frame();H.Collect();auto BasePrivate=PrivateBytes(),BaseLua=lua_totalbytes(H.Runtime.Script->L,-1);
 std::ifstream F(std::string(GARGANTUAN_REACTIVE_FIXTURE_ROOT)+"/Animation.luau");Check(bool(F),"fixture missing");const std::string Code{std::istreambuf_iterator<char>(F),std::istreambuf_iterator<char>()};
 BenchmarkAllocationProbe::Counts Create;auto Start=Clock::now();
 {BenchmarkAllocationProbe::Scope A(Create);H.Run(Code);for(int I=0;I<500&&!H.Flag("AnimationReady");++I)H.Frame();H.Frame();H.Frame();}
 Check(H.Flag("AnimationReady"),"creation timeout");double CreateMs=std::chrono::duration<double,std::milli>(Clock::now()-Start).count();H.Collect();auto RetainedPrivate=PrivateBytes(),RetainedLua=lua_totalbytes(H.Runtime.Script->L,-1);auto RetainedStats=H.Stats();
 const auto SamplesBefore=H.Runtime.Script->GetTweenRuntime().GetValueAnimationSamples();const auto IdleStats=H.Stats();Start=Clock::now();for(int I=0;I<64;++I)H.Frame();double IdleMs=std::chrono::duration<double,std::milli>(Clock::now()-Start).count();
 Check(H.Stats()==IdleStats&&H.Runtime.Script->GetTweenRuntime().GetValueAnimationSamples()==SamplesBefore,"settled animation sampled or traversed graph");
 BenchmarkAllocationProbe::Counts Active;Start=Clock::now();
 {BenchmarkAllocationProbe::Scope A(Active);for(int Frame=0;Frame<120;++Frame){if(Frame%30==0){H.Run("require('@game/AnimationStore').Goal:Set("+std::to_string((Frame/30+1)*10)+")");H.Runtime.Script->Step();}H.Frame();}}
 double ActiveMs=std::chrono::duration<double,std::milli>(Clock::now()-Start).count();auto ActiveStats=H.Stats();
 for(int I=0;I<300;++I)H.Frame();H.Frame();H.Run("require('@game/AnimationStore').Check(true)");
 Check(!H.Runtime.Script->GetTweenRuntime().GetValueAnimationCount(),"animation did not settle");
 auto SamplesAfter=H.Runtime.Script->GetTweenRuntime().GetValueAnimationSamples();auto SettledStats=H.Stats();for(int I=0;I<64;++I)H.Frame();Check(H.Stats()==SettledStats&&H.Runtime.Script->GetTweenRuntime().GetValueAnimationSamples()==SamplesAfter,"post-animation idle work");
 BenchmarkAllocationProbe::Counts Cleanup;Start=Clock::now();{BenchmarkAllocationProbe::Scope A(Cleanup);H.Run("require('@game/AnimationStore').Command:Set('Destroy')");H.Runtime.Script->Step();}
 double CleanupMs=std::chrono::duration<double,std::milli>(Clock::now()-Start).count();auto R=H.Runtime.Script->GetExistingReactiveRuntime();Check(!R->GetStatistics().LiveNodes&&!R->GetStatistics().LiveScopes&&!R->GetLuaReferenceCount(),"cleanup roots remain");H.Run("require('@game/AnimationStore').Clear()");H.Collect();Check(H.Errors.empty(),H.Errors.empty()?"":H.Errors.front().c_str());
 Json Result={{"Lane",Lane},{"Kind",Kind},{"Population",N},{"Active",16},{"Frames",120},{"SimulationDeltaSeconds",.01},{"CreateWallMs",CreateMs},{"CreateCppRequests",Create.Calls},{"CreateCppBytes",Create.Bytes},{"BasePrivateBytes",BasePrivate},{"RetainedPrivateBytes",RetainedPrivate},{"BaseLuaBytes",BaseLua},{"RetainedLuaBytes",RetainedLua},{"RetainedStats",RetainedStats},{"ActiveStats",ActiveStats},{"Active120FramesMs",ActiveMs},{"ActiveCppRequests",Active.Calls},{"Idle64FramesMs",IdleMs},{"ValueTrackSamples",SamplesAfter-SamplesBefore},{"CleanupMs",CleanupMs},{"CleanupCppRequests",Cleanup.Calls},{"DestroyedStats",H.Stats()},{"FinalGoal",40},{"IdleGraphUnchanged",true},{"PixelCapture",false}};
 std::cout<<"[Reactive:Animation] "<<Result.dump()<<std::endl;
}
}
int main(int C,char **A){try{Check(C==4,"usage: animation Lane Kind Population");BootstrapNativeRuntimeSchema();Run(A[1],A[2],std::stoul(A[3]));SDL_Quit();return 0;}catch(const std::exception &E){std::cerr<<"[Reactive:Animation] "<<E.what()<<std::endl;SDL_Quit();return 1;}}
