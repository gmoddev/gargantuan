#include "PopulationEmbodimentHarness.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/packaging/PackageBuilder.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/services/Players.hpp"
#include "gargantuan/classes/KinematicCharacter.hpp"

namespace {
using namespace AI2ATest;
bool HasErrors(const std::vector<PackageDiagnostic> &Diagnostics) {
	for (const auto &Value:Diagnostics) if (Value.Severity==PackageDiagnosticSeverity::Error) return true;
	return false;
}
void RenameOwned(const std::filesystem::path &From, const std::filesystem::path &To,
	const std::filesystem::path &TaskRoot) {
	Require(std::filesystem::weakly_canonical(From).parent_path()==TaskRoot &&
		std::filesystem::weakly_canonical(To.parent_path())==TaskRoot && !std::filesystem::exists(To),
		"[AI:Package] Rename escaped the new task-owned directory");
	std::filesystem::rename(From,To);
}
void Run(const std::filesystem::path &Distribution) {
	const auto Root=std::filesystem::path(AI2A_SOURCE_ROOT)/".validation"/
		("AI2APackage-"+std::to_string(Clock::now().time_since_epoch().count()));
	std::filesystem::create_directories(Root);
	const auto TaskRoot=std::filesystem::weakly_canonical(Root);
	const auto Source=TaskRoot/"AuthoredProject", Original=TaskRoot/"BuiltPackage", Relocated=TaskRoot/"RelocatedPackage";
	std::filesystem::create_directories(Source/".gargantuan");
	for (const auto *Name:{"project.json","project.instance.json"})
		std::filesystem::copy_file(std::filesystem::path(AI2A_SOURCE_ROOT)/"samples"/"PopulationEmbodiment"/".gargantuan"/Name,
			Source/".gargantuan"/Name);
	DiskFilesystem Filesystem(Source); auto ProjectValue=Project::fromExisting(&Filesystem);
	auto Authored=ProjectValue.DeserializeGame(); Require(Authored!=nullptr,"[AI:Package] Authored load failed");
	Authored->InitializeLoadedProjectRevision();
	const auto Revision=Authored->GetAuthoritativeRevision();
	const auto Capture=PackageBuilder::Capture(ProjectValue,Authored,Revision,Revision,PackageAudience::Trusted,
		RuntimeDistributionRequest{.Target=RuntimeDistributionTarget::OfflinePlayer,.Preset=RuntimeDistributionPreset::Compiled});
	const auto Built=PackageBuilder::Build({.Payload=Capture,.RuntimeDistributionRoot=Distribution,.OutputDirectory=Original,
		.Configuration=PackageConfiguration::Development});
	for (const auto &Diagnostic:Built.Diagnostics)
		if (Diagnostic.Severity==PackageDiagnosticSeverity::Error)
			std::cerr << "[AI:Package] " << Diagnostic.Code << ':' << Diagnostic.Message << '\n';
	Require(Built.Ok && !Built.ManifestSha256.empty(),"[AI:Package] Real distribution package build failed");
	Authored->Destroy(); Authored.reset();
	RenameOwned(Original,Relocated,TaskRoot);
	RenameOwned(Source,TaskRoot/"UnavailableAuthoringProject",TaskRoot);
	const RuntimeDistributionAdmission Admission{.ExpectedManifestSha256=Built.ManifestSha256};
	Require(!HasErrors(PackageBuilder::Validate(Relocated,PackageAudience::Trusted,Admission)),"[AI:Package] Relocated package validation failed");
	std::vector<PackageDiagnostic> Diagnostics;
	const auto Loaded=PackageBuilder::Load(Relocated,Diagnostics,Admission);
	Require(Loaded && Loaded->RuntimeCode && !HasErrors(Diagnostics),"[AI:Package] Compiled package admission failed");
	auto World=PackageBuilder::LoadWorld(*Loaded,Relocated);
	Require(World && World->Filesystem==nullptr && World->Root==Relocated/"content", "[AI:Package] Authoring filesystem authority survived relocation");
	const auto Storage=World->GetService("ReplicatedStorage")->FindFirstChild("PopulationAssets",false);
	const auto Template=std::dynamic_pointer_cast<KinematicCharacter>(Storage?Storage->FindFirstChild("ResidentCharacter",false):nullptr);
	Require(Template && Template->GetRootPart().value_or(nullptr) && Template->GetRootPart().value()->ParentReference.lock()==Template,
		"[AI:Package] Packaged authored RootPart reference was lost");
	auto Content=PackageBuilder::GetLocalContentConfiguration(*Loaded,Relocated);
	Require(Content.has_value(),"[AI:Package] Package content provider unavailable");
	HeadlessRenderer Renderer(Vector2(32,32)); unsigned Errors=0;
	Engine Runtime(World,&Renderer,[&](std::string Code,std::string Message) {
		if (Code=="Error") { ++Errors; std::cerr << "[AI:Package] " << Message << '\n'; }
	}, {.Content=std::move(Content),.AudioEnabled=false,.Mode=RuntimeMode::NetworkServer});
	auto ScriptOwner=Runtime.Script;
	Runtime.ProcessService->Alive=true; auto SimulationClock=Clock::now(); Runtime.SetDevelopmentClock([&] { return SimulationClock; });
	std::uint64_t MaximumPhysical=0;
	for (unsigned Tick=0;Tick<720;++Tick) {
		SimulationClock+=std::chrono::nanoseconds(16666667); Runtime.Step();
		const auto Bodies=InspectPopulationEmbodiments(*ScriptOwner);
		if (!Bodies.empty()) MaximumPhysical=std::max(MaximumPhysical,Bodies[0].Physical);
	}
	const auto People=InspectPopulationBindings(*ScriptOwner);
	const auto Bodies=InspectPopulationEmbodiments(*ScriptOwner);
	Require(Errors==0 && People.size()==1 && Bodies.size()==1 && People[0].LiveRecords==1001 &&
		People[0].CompletedActivities>500 && Bodies[0].Promotions>=48 && Bodies[0].Demotions>=48 && MaximumPhysical>=20,
		"[AI:Package] Relocated compiled settlement did not execute causal physical/abstract cycles");
	const auto Completed=People[0].CompletedActivities, Promotions=Bodies[0].Promotions, Demotions=Bodies[0].Demotions;
	Runtime.Destroy(); World->Destroy(); Renderer.Destroy();
	Require(InspectPopulationBindings(*ScriptOwner).empty() && InspectPopulationEmbodiments(*ScriptOwner).empty(),
		"[AI:Package] Packaged population owner survived shutdown");
	std::cout << "[AI:EmbodimentPackage] " << Json({{"Passed",true},{"ManifestSHA256",Built.ManifestSha256},
		{"PlayerSHA256",Built.PlayerExecutableSha256},{"Relocated",true},{"CapturedAuthoringPathUnavailable",!std::filesystem::exists(Source)},
		{"CompiledCode",true},{"RootPartReferencePreserved",true},{"EngineSteps",720},{"Records",1001},
		{"CompletedActivities",Completed},{"Promotions",Promotions},{"Demotions",Demotions},{"MaximumPhysical",MaximumPhysical},
		{"OwnersAfterShutdown",0},{"Scope","Real compiled trusted PackageBuilder bytes loaded in actual headless Server-domain Engine; no graphical Player launch"}}).dump() << '\n';
}
}
int main(int Count,char **Arguments) {
	try {
		DisableErrorDialogs(); Require(Count==2,"Usage: population-embodiment-package-tests RuntimeDistributionRoot");
		gargantuan::BootstrapNativeRuntimeSchema(); Run(std::filesystem::absolute(Arguments[1]));
	} catch (const std::exception &Error) { std::cerr << "[AI:EmbodimentPackage] " << Error.what() << '\n'; return 1; }
	return 0;
}
