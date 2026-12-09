#include "PopulationEmbodimentHarness.hpp"
#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/classes/KinematicCharacter.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/packaging/PackageBuilder.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include <thread>

namespace {
using namespace AI2ATest;
bool Errors(const std::vector<PackageDiagnostic> &Values) {
    for(const auto &V:Values) if(V.Severity==PackageDiagnosticSeverity::Error) return true;
    return false;
}
void CheckReference(const std::shared_ptr<DataModel> &World) {
    const auto A=World->GetService("ReplicatedStorage")->FindFirstChild("PopulationAssets",false);
    const auto C=std::dynamic_pointer_cast<KinematicCharacter>(A?A->FindFirstChild("ResidentCharacter",false):nullptr);
    Require(C&&C->GetRootPart().value_or(nullptr)&&C->GetRootPart().value()->ParentReference.lock()==C,"[AI:DemandAuthored] RootPart reference lost");
    Require(World->GetService("Workspace")->FindFirstChild("NavigationRegion",false)!=nullptr,"[AI:DemandAuthored] Authored region missing");
}
void ExecuteWorld(std::shared_ptr<DataModel> World,std::optional<ContentAvailabilityConfiguration> Content,const char *Kind) {
    CheckReference(World);HeadlessRenderer Renderer(Vector2(32,32));unsigned RuntimeErrors=0;
    Engine Runtime(World,&Renderer,[&](std::string Code,std::string Message) {
        if(Code=="Error") {++RuntimeErrors;std::cerr<<"[AI:DemandAuthored] "<<Message<<'\n';}
    },{.Content=std::move(Content),.AudioEnabled=false,.Mode=RuntimeMode::NetworkServer});
    auto Owner=Runtime.Script;Runtime.ProcessService->Alive=true;auto Time=Clock::now();Runtime.SetDevelopmentClock([&]{return Time;});
    std::uint64_t MaximumPhysical=0;
    for(unsigned I=0;I<1800;++I) {
        Time+=std::chrono::nanoseconds(16666667);Runtime.Step();std::this_thread::yield();
        const auto Bodies=InspectPopulationEmbodiments(*Owner);if(!Bodies.empty()) MaximumPhysical=std::max(MaximumPhysical,Bodies[0].Physical);
    }
    Execute(*Owner,"Bench={Arrivals=game.Workspace.PopulationDemand:GetAttribute('RouteArrivals') or 0,Failures=game.Workspace.PopulationDemand:GetAttribute('CallbackFailures') or 0,Failure=game.Workspace.PopulationDemand:GetAttribute('RouteFailure') or '',DemandAttempts=game.Workspace.PopulationDemand:GetAttribute('DemandNativeAttempts') or 0,DemandCoalesced=game.Workspace.PopulationDemand:GetAttribute('DemandCoalesced') or 0,DemandPlanning=game.Workspace.PopulationDemand:GetAttribute('DemandMaximumPlanning') or 0,DemandExpired=game.Workspace.PopulationDemand:GetAttribute('DemandExpired') or 0}");
    const auto Population=InspectPopulationBindings(*Owner);const auto Bodies=InspectPopulationEmbodiments(*Owner);const auto Routes=InspectPopulationNavigation(*Owner);
    std::cout<<"[AI:DemandAuthoredObservation] "<<Json({{"Control",Kind},{"Arrivals",Number(Owner->L,"Arrivals")},{"CallbackFailures",Number(Owner->L,"Failures")},
        {"CompletedActivities",Population.empty()?0:Population[0].CompletedActivities},{"Promotions",Bodies.empty()?0:Bodies[0].Promotions},
        {"Demotions",Bodies.empty()?0:Bodies[0].Demotions},{"MaximumPhysical",MaximumPhysical}}).dump()<<'\n';
    Require(RuntimeErrors==0&&Number(Owner->L,"Failures")==0&&Population.size()==1&&Bodies.size()==1&&Routes.size()==1&&
        Population[0].LiveRecords==1001&&Population[0].CompletedActivities>1000&&Bodies[0].Promotions>=12&&Bodies[0].Demotions>=6&&
        MaximumPhysical==6&&Number(Owner->L,"Arrivals")>=6&&Number(Owner->L,"DemandCoalesced")>40&&Number(Owner->L,"DemandPlanning")<=4&&Number(Owner->L,"DemandExpired")==0,"[AI:DemandAuthored] Saved settlement did not complete causal route/retire/rebody cycles");
    Json Result={{"Control",Kind},{"Passed",true},{"EngineSteps",1800},{"Records",1001},{"CompletedActivities",Population[0].CompletedActivities},
        {"Promotions",Bodies[0].Promotions},{"Demotions",Bodies[0].Demotions},{"MaximumPhysical",MaximumPhysical},{"Arrivals",Number(Owner->L,"Arrivals")},
        {"RouteCompletions",Routes[0].Completed},{"DemandNativeAttempts",Number(Owner->L,"DemandAttempts")},{"DemandCoalesced",Number(Owner->L,"DemandCoalesced")},{"MaximumPlanning",Number(Owner->L,"DemandPlanning")},{"Expired",Number(Owner->L,"DemandExpired")},{"CallbackFailures",0},{"RootPartReferencePreserved",true}};
    Runtime.Destroy();World->Destroy();Renderer.Destroy();
    Require(InspectPopulationBindings(*Owner).empty()&&InspectPopulationEmbodiments(*Owner).empty()&&InspectPopulationNavigation(*Owner).empty(),"[AI:DemandAuthored] Owner survived shutdown");
    Result["OwnersAfterShutdown"]=0;std::cout<<"[AI:DemandAuthored] "<<Result.dump()<<'\n';
}
void Run(const std::optional<std::filesystem::path> &Distribution) {
    const auto Work=std::filesystem::path(AI2A_SOURCE_ROOT)/".validation"/("AI2CAuthored-"+std::to_string(Clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(Work);const auto Root=std::filesystem::weakly_canonical(Work);
    const auto Authored=Root/"AuthoredProject";std::filesystem::create_directories(Authored);
    DiskFilesystem SourceFS(std::filesystem::path(AI2A_SOURCE_ROOT)/"samples/PopulationDemand");auto SourceProject=Project::fromExisting(&SourceFS);
    auto Source=SourceProject.DeserializeGame();Require(Source!=nullptr,"[AI:DemandAuthored] Source load failed");Source->InitializeLoadedProjectRevision();CheckReference(Source);
    DiskFilesystem SavedFS(Authored);auto Saved=Project::forDestination(&SavedFS,InstanceSerialization::InstanceFormat::Json);
    Saved.PersistGameAtomically(Saved.CaptureGame(Source,Source->GetAuthoritativeRevision()));Source->Destroy();Source.reset();
    auto ProjectValue=Project::fromExisting(&SavedFS);auto Reopened=ProjectValue.DeserializeGame();Require(Reopened!=nullptr,"[AI:DemandAuthored] Reopen failed");
    Reopened->InitializeLoadedProjectRevision();CheckReference(Reopened);
    if(!Distribution) {ExecuteWorld(std::move(Reopened),std::nullopt,"SavedReopenedDemandSettlement");return;}
    const auto Rev=Reopened->GetAuthoritativeRevision();
    const auto Capture=PackageBuilder::Capture(ProjectValue,Reopened,Rev,Rev,PackageAudience::Trusted,
        RuntimeDistributionRequest{.Target=RuntimeDistributionTarget::OfflinePlayer,.Preset=RuntimeDistributionPreset::Compiled});
    const auto Built=PackageBuilder::Build({.Payload=Capture,.RuntimeDistributionRoot=*Distribution,.OutputDirectory=Root/"Package",.Configuration=PackageConfiguration::Development});
    for(const auto &V:Built.Diagnostics) if(V.Severity==PackageDiagnosticSeverity::Error) std::cerr<<"[AI:DemandAuthored] "<<V.Code<<':'<<V.Message<<'\n';
    Require(Built.Ok,"[AI:DemandAuthored] Real package build failed");Reopened->Destroy();Reopened.reset();
    const auto Relocated=Root/"RelocatedPackage",Retired=Root/"UnavailableAuthoringProject";
    Require(std::filesystem::weakly_canonical(Built.OutputDirectory).parent_path()==Root&&Authored.parent_path()==Root&&
        !std::filesystem::exists(Relocated)&&!std::filesystem::exists(Retired),"[AI:DemandAuthored] Move escaped new task-owned root");
    std::filesystem::rename(Built.OutputDirectory,Relocated);std::filesystem::rename(Authored,Retired);
    RuntimeDistributionAdmission Admission{.ExpectedManifestSha256=Built.ManifestSha256};
    Require(!Errors(PackageBuilder::Validate(Relocated,PackageAudience::Trusted,Admission)),"[AI:DemandAuthored] Relocated validation failed");
    std::vector<PackageDiagnostic> Diagnostics;auto Payload=PackageBuilder::Load(Relocated,Diagnostics,Admission);
    Require(Payload&&Payload->RuntimeCode&&!Errors(Diagnostics),"[AI:DemandAuthored] Compiled admission failed");
    auto World=PackageBuilder::LoadWorld(*Payload,Relocated);auto Content=PackageBuilder::GetLocalContentConfiguration(*Payload,Relocated);
    Require(World&&World->Filesystem==nullptr&&World->Root==Relocated/"content"&&Content.has_value()&&!std::filesystem::exists(Authored),"[AI:DemandAuthored] Package retained authoring authority");
    ExecuteWorld(std::move(World),std::move(Content),"RelocatedCompiledDemandSettlement");
    std::cout<<"[AI:DemandPackage] "<<Json({{"ManifestSHA256",Built.ManifestSha256},{"PlayerSHA256",Built.PlayerExecutableSha256},
        {"CapturedAuthoringPathUnavailable",true},{"Scope","Real trusted compiled package loaded in headless Server-domain Engine; no graphical Player launch"}}).dump()<<'\n';
}
}
int main(int Count,char **Arguments) {
    try {DisableErrorDialogs();gargantuan::BootstrapNativeRuntimeSchema();Require(Count<=2,"Expected optional RuntimeDistribution path");
        Run(Count==2?std::optional(std::filesystem::absolute(Arguments[1])):std::nullopt);}
    catch(const std::exception &Error){std::cerr<<"[AI:DemandAuthored] "<<Error.what()<<'\n';return 1;}return 0;
}
