#include "gargantuan/editor/EditorHost.hpp"
#include "gargantuan/filesystem/Paths.hpp"
#include "gargantuan/reflection/SchemaId.hpp"

#include <SDL3/SDL.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <ranges>
#include <string>
#include <thread>

namespace {
	using namespace gargantuan;
	using Json = nlohmann::ordered_json;

	class TestWorkspace final {
	  public:
		TestWorkspace() {
			const auto Suffix = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
			Root = std::filesystem::temp_directory_path() / ("gargantuan-package-host-" + Suffix);
			ProjectRoot = Root / "Project";
			OutputRoot = Root / "Package";
			std::filesystem::create_directory(Root);
			std::filesystem::copy(
				std::filesystem::path(GARGANTUAN_FIRST_COMPLETE_GAME_ROOT),
				ProjectRoot,
				std::filesystem::copy_options::recursive
			);
		}

		~TestWorkspace() {
			std::error_code Ignored;
			std::filesystem::remove_all(Root, Ignored);
		}

		std::filesystem::path Root;
		std::filesystem::path ProjectRoot;
		std::filesystem::path OutputRoot;
	};

	void Require(bool Condition, std::string_view Message) {
		if (!Condition) throw std::runtime_error(std::string(Message));
	}

	std::string ReadText(const std::filesystem::path &Path) {
		std::ifstream Input(Path, std::ios::binary);
		if (!Input) throw std::runtime_error("Could not read packaged EditorHost fixture");
		return {std::istreambuf_iterator<char>(Input), std::istreambuf_iterator<char>()};
	}

	bool HasNamedObject(const Json &Node, std::string_view Name) {
		if (!Node.is_object()) return false;
		if (Node.value("Name", "") == Name) return true;
		if (!Node.contains("Children") || !Node["Children"].is_array()) return false;
		return std::ranges::any_of(Node["Children"], [&](const Json &Child) { return HasNamedObject(Child, Name); });
	}
}

int main() {
	using namespace gargantuan;
	if (!SDL_Init(0)) {
		std::cerr << "[Package:EditorHostTest] SDL initialization failed\n";
		return 1;
	}
	struct SdlLifetime final {
		~SdlLifetime() {
			SDL_Quit();
		}
	} Sdl;
	try {
		TestWorkspace Workspace;
		EditorHost Host("package-host-test");
		std::size_t RequestNumber = 0;
		auto Call = [&](std::string Method, Json Parameters = Json::object()) {
			return Json::parse(Host.HandleRequest(
				Json{
					{"Version", EditorHostProtocolVersion},
					{"RequestId", std::to_string(++RequestNumber)},
					{"SessionToken", "package-host-test"},
					{"Method", std::move(Method)},
					{"Params", std::move(Parameters)},
				}
					.dump()
			));
		};

		const auto Poll = [&](const Json &Id) {
			auto Reply = Call("GetPackageBuildState", {{"JobId", Id}});
			Require(Reply.at("Ok"), "EditorHost package progress polling failed");
			const auto &State = Reply.at("Result");
			const bool Done = State.at("Complete").get<bool>();
			Require((State.at("Phase") == "Complete") == Done && State.contains("Ok") == Done &&
				State.contains("Cancelled") == Done && State.contains("Diagnostics") == Done,
				"Package phase, completion and final result must be one observation");
			return Reply;
		};

		auto Handshake = Call("Handshake");
		Require(
			Handshake["Ok"] && std::ranges::contains(Handshake["Result"]["Capabilities"], "PackageBuild") &&
				std::ranges::contains(Handshake["Result"]["Capabilities"], "PackageBuildProgress") &&
				std::ranges::contains(Handshake["Result"]["Capabilities"], "PackageBuildCancellation"),
			"EditorHost did not publish the complete package job capability contract"
		);
		const bool HasDistributedRuntime=std::filesystem::is_regular_file(
			Paths::GetExecutableDirectory()/"RuntimeDistribution/distributed-player-capability.json");
		Require(std::ranges::contains(Handshake["Result"]["Capabilities"],"DistributedPlayerPackages")==HasDistributedRuntime,
			"EditorHost distributed capability disagrees with its staged runtime");
		const bool HasDedicatedRuntime=std::filesystem::is_regular_file(
			Paths::GetExecutableDirectory()/"ServerRuntimeDistribution/runtime-distribution-capability.json");
		Require(std::ranges::contains(Handshake["Result"]["Capabilities"],"DedicatedServerPackages")==HasDedicatedRuntime,
			"EditorHost dedicated capability disagrees with its staged runtime");
		auto Opened = Call("OpenProject", {{"Root", Workspace.ProjectRoot.generic_string()}});
		Require(Opened["Ok"], "EditorHost package fixture did not open");
		auto Snapshot = Call("GetSnapshot");
		Require(Snapshot["Ok"], "EditorHost package fixture did not establish a snapshot cursor");
		const auto &Objects = Snapshot["Result"]["Snapshot"]["Objects"];
		auto WorkspaceObject = std::ranges::find_if(Objects, [](const Json &Object) {
			return Object.value("ClassName", "") == "Workspace";
		});
		Require(WorkspaceObject != Objects.end(), "EditorHost package fixture has no Workspace");

		auto State = Call("GetProjectState");
		const auto InitialRevision = State["Result"]["AuthoritativeRevision"].get<std::uint64_t>();
		auto UnsavedMutation = Call(
			"CreateInstance",
			{
				{"ClassSchemaId", SchemaId::FromNativeName("Engine", "Folder").ToString()},
				{"DefinitionVersion", 1},
				{"Parent", (*WorkspaceObject)["Id"]},
				{"Name", "Packaged Unsaved Folder"},
				{"ExpectedRevision", InitialRevision},
			}
		);
		Require(UnsavedMutation["Ok"], "unsaved authoritative mutation failed before package capture");
		const auto CapturedRevision = UnsavedMutation["Result"]["AuthoritativeRevision"].get<std::uint64_t>();

		const Json Distribution{{"Version", 1}, {"Target", "OfflinePlayer"}, {"Preset", "Compiled"}};
		const Json Inspect{{"ExpectedRevision", CapturedRevision}, {"Configuration", "Release"},
			{"RuntimeDistribution", Distribution}};
		const auto PolicyPreview = Call("InspectPackagePolicy", Inspect);
		Require(PolicyPreview.at("Ok"), "the existing offline policy must be inspectable");
		const auto &PolicyResult = PolicyPreview.at("Result");
		Require(PolicyResult.at("CapturedRevision") == CapturedRevision && PolicyResult.at("CapturedUnsavedChanges") &&
			PolicyResult.at("Rows").size() <= 128 && PolicyResult.at("PolicySha256").get<std::string>().size() == 64,
			"the policy preview must be bounded and tied to the unsaved revision");
		for (const auto &Row : PolicyResult.at("Rows"))
			Require(!Row.contains("Source") && !Row.contains("Code"), "policy previews must omit script content");
		Require(std::ranges::contains(Handshake["Result"]["Capabilities"], "StandardReleaseV1") &&
			PolicyResult.at("ReleaseMode") == "Standard" &&
			std::ranges::contains(Handshake["Result"]["Capabilities"], "CommercialCandidateV1") &&
			std::ranges::contains(Handshake["Result"]["Capabilities"], "PackagePolicyPaging") &&
			!PolicyResult.contains("NextScriptOffset"), "commercial capabilities and legacy preview shape");
		auto Page = Inspect;
		Page["ScriptOffset"] = PolicyResult.at("TotalScripts");
		const auto End = Call("InspectPackagePolicy", Page);
		Require(End.at("Ok") && End["Result"]["Rows"].empty() && End["Result"].at("NextScriptOffset").is_null(),
			"policy end cursor returns a terminal empty page");
		for (auto Offset : {Json(-1), Json(true), Json(4097), Json(0.5), Json("0")}) {
			Page["ScriptOffset"] = Offset;
			Require(Call("InspectPackagePolicy", Page).at("Error").at("Code") == "MalformedRequest",
				"invalid policy cursor");
		}
		auto Commercial = Inspect;
		Commercial["OutputDirectory"] = (Workspace.Root / "UnsavedReview").generic_string();
		Commercial["RuntimeDistribution"].update({
			{"Preset", "Compiled"}, {"Diagnostics", "Minimal"},
			{"CommercialCandidate", {{"Version", 1}, {"Channel", "InternalTest"}}},
		});
		Require(Call("StartPackageBuild", Commercial).at("Error").at("Code") == "CommercialPolicy" &&
			!std::filesystem::exists(Workspace.Root / "UnsavedReview"),
			"commercial review must refuse unsaved authoring state without affecting ordinary builds");
		auto Mismatch = Inspect;
		auto WrongPolicy = PolicyResult.at("PolicySha256").get<std::string>();
		WrongPolicy.front() = WrongPolicy.front() == '1' ? '2' : '1';
		Mismatch["ExpectedPolicySha256"] = WrongPolicy;
		Mismatch["OutputDirectory"] = (Workspace.Root / "WrongPolicy").generic_string();
		Require(Call("StartPackageBuild", Mismatch).at("Error").at("Code") == "PolicyChanged" &&
			!std::filesystem::exists(Workspace.Root / "WrongPolicy"),
			"a changed policy must fail before scheduling or publishing any output");

		auto Started = Call(
			"StartPackageBuild",
			{
				{"OutputDirectory", Workspace.OutputRoot.generic_string()},
				{"Configuration", "Release"},
				{"ExpectedRevision", CapturedRevision},
			}
		);
		Require(
			Started["Ok"] && Started["Result"]["CapturedRevision"] == CapturedRevision &&
				Started["Result"]["CapturedUnsavedChanges"],
			"EditorHost did not capture the exact unsaved authoritative revision"
		);
		const auto JobId = Started["Result"]["JobId"];

		auto ConcurrentMutation = Call(
			"CreateInstance",
			{
				{"ClassSchemaId", SchemaId::FromNativeName("Engine", "Folder").ToString()},
				{"DefinitionVersion", 1},
				{"Parent", (*WorkspaceObject)["Id"]},
				{"Name", "Later Authoring Folder"},
				{"ExpectedRevision", CapturedRevision},
			}
		);
		Require(ConcurrentMutation["Ok"], "authoring was incorrectly locked after immutable package capture");

		Json Completed;
		const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
		do {
			Completed = Poll(JobId);
			if (Completed["Result"]["Complete"].get<bool>()) break;
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		} while (std::chrono::steady_clock::now() < Deadline);
		Require(
			Completed["Result"].value("Complete", false) && Completed["Result"].value("Ok", false) &&
				Completed["Result"]["ReleaseMode"] == "Standard" &&
				Completed["Result"]["Target"] == "OfflinePlayer" &&
				!Completed["Result"].contains("CommercialCandidate") &&
				Completed["Result"]["CapturedRevision"] == CapturedRevision &&
				Completed["Result"]["CapturedUnsavedChanges"].get<bool>() &&
				Completed["Result"]["Size"]["TotalBytes"].get<std::uint64_t>() > 0,
			"EditorHost package job did not complete with bounded progress/result metadata"
		);
		const auto PackagedWorld = Json::parse(ReadText(Workspace.OutputRoot / "content/game.instance.json"));
		Require(
			HasNamedObject(PackagedWorld, "Packaged Unsaved Folder") &&
				!HasNamedObject(PackagedWorld, "Later Authoring Folder"),
			"package job did not preserve its immutable capture boundary"
		);
		const auto PackageManifest = Json::parse(ReadText(Workspace.OutputRoot / "game.package.json"));
		Require(
			PackageManifest["Revision"] == CapturedRevision && PackageManifest["UnsavedChanges"].get<bool>(),
			"package manifest did not disclose its captured unsaved revision"
		);

		auto Stale = Call(
			"StartPackageBuild",
			{
				{"OutputDirectory", (Workspace.Root / "Stale").generic_string()},
				{"Configuration", "Release"},
				{"ExpectedRevision", CapturedRevision},
			}
		);
		Require(
			!Stale["Ok"].get<bool>() && Stale["Error"]["Code"] == "Conflict",
			"stale Studio package capture silently overwrote a newer authoritative revision"
		);

		const auto DistributedOutput = Workspace.Root / "DistributedPlayer";
		const Json DistributedRequest{{"OutputDirectory", DistributedOutput.generic_string()},
			{"Configuration", "Release"}, {"Audience", "DistributedPlayer"}};
		const auto MissingPolicy = Call("StartPackageBuild", DistributedRequest);
		Require(!MissingPolicy["Ok"].get<bool>() && MissingPolicy["Error"]["Code"] == "ReleaseAsset" &&
			!std::filesystem::exists(DistributedOutput), "Missing audience policy should reject Release before staging: " +
				MissingPolicy.dump());
		auto DevelopmentRequest = DistributedRequest;
		DevelopmentRequest["Configuration"] = "Development";
		const auto MissingDevelopment = Call("StartPackageBuild", DevelopmentRequest);
		Require(!MissingDevelopment["Ok"].get<bool>() && MissingDevelopment["Error"]["Code"] == "PackageCaptureFailed" &&
			!std::filesystem::exists(DistributedOutput), "Development audience handling changed");
		{
			std::ofstream Policy(Workspace.ProjectRoot / ".gargantuan/package-audience.json", std::ios::binary);
			Policy << R"({"Version":1,"SharedAssets":[]})";
			Policy.close();
			Require(static_cast<bool>(Policy), "could not write Studio package audience fixture");
		}
		const auto DistributedStarted = Call("StartPackageBuild", DistributedRequest);
		Require(DistributedStarted["Ok"], "Studio did not start a distributed Player build");
		const auto DistributedDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
		do {
			Completed = Poll(DistributedStarted["Result"]["JobId"]);
			if (Completed["Result"].value("Complete", false)) break;
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		} while (std::chrono::steady_clock::now() < DistributedDeadline);
		Require(Completed["Result"].value("Complete", false), "Studio distributed Player packaging did not complete");
		if (HasDistributedRuntime) {
			Require(Completed["Result"].value("Ok", false), "Studio distributed Player packaging failed: " +
				Completed["Result"]["Diagnostics"].dump());
			const auto DistributedManifest = Json::parse(ReadText(DistributedOutput / "game.package.json"));
			const auto DistributedAssets = Json::parse(ReadText(DistributedOutput / "content/assets/catalog.json"));
			Require(std::ranges::any_of(DistributedManifest["Content"], [](const Json &Entry) {
				return Entry["Path"] == "notices/MC33.txt" && Entry["Category"] == "Notice";
			}) && std::filesystem::is_regular_file(DistributedOutput / "notices/MC33.txt"),
				"Studio distributed Player omitted the terrain algorithm notice");
			Require(Completed["Result"]["ReleaseMode"] == "Standard" &&
				Completed["Result"]["Target"] == "DistributedPlayer" &&
				DistributedManifest["PackageFormatVersion"] == 4 &&
				DistributedManifest["RuntimeDistribution"]["Target"] == "DistributedPlayer" &&
				DistributedManifest["Audience"] == "DistributedPlayer" && DistributedAssets["Assets"].empty() &&
				std::filesystem::exists(DistributedOutput / "content/client-code.json") &&
				!std::filesystem::exists(DistributedOutput / "content/game.instance.json"),
				"Studio distributed output retained trusted authoring state");
		} else {
			Require(!Completed["Result"].value("Ok", false) && !std::filesystem::exists(DistributedOutput),
				"Studio published a distributed package with an incompatible runtime");
		}

		auto PlayStarted = Call("StartPlaySession");
		Require(PlayStarted["Ok"], "package fixture could not enter Play");
		const auto PlaySessionId = PlayStarted["Result"]["PlaySessionId"];
		auto DuringPlay = Call(
			"StartPackageBuild",
			{
				{"OutputDirectory", (Workspace.Root / "DuringPlay").generic_string()},
				{"Configuration", "Release"},
			}
		);
		Require(
			!DuringPlay["Ok"].get<bool>() && DuringPlay["Error"]["Code"] == "PlaySessionActive",
			"packaging was allowed to capture the runtime Play world"
		);
		Require(
			Call("StopPlaySession", {{"PlaySessionId", PlaySessionId}})["Ok"], "package fixture could not leave Play"
		);

		// Jobs belong to the host. Changing the live document must neither retarget
		// the captured payload nor allow an old ID to cancel its successor.
		const auto Last = Call("StartPackageBuild", {
			{"OutputDirectory", (Workspace.Root / "OnSwitch").generic_string()}, {"Configuration", "Release"}
		});
		Require(Last.at("Ok"), "could not capture a job before switching projects");
		const auto LastId = Last.at("Result").at("JobId");
		Require(Call("CancelPackageBuild", {{"JobId", JobId}}).at("Error").at("Code") == "PackageJobNotFound",
			"a retired package ID must not cancel the new job");
		Require(Call("CreateProject", {
			{"Destination", (Workspace.Root / "Replacement").generic_string()}, {"Name", "Replacement"}
		}).at("Ok"), "the authoring document must be replaceable after immutable capture");
		const auto Replacement = Call("GetProjectState").at("Result");
		Require(Poll(LastId).at("Result").at("CapturedRevision") == Last.at("Result").at("CapturedRevision"),
			"switching projects must preserve the captured job identity");
		Require(Call("CancelPackageBuild", {{"JobId", LastId}}).at("Result").at("CancellationRequested"),
			"the retained job must accept explicit cancellation");
		const auto Until = std::chrono::steady_clock::now() + std::chrono::seconds(30);
		auto Terminal = Poll(LastId).at("Result");
		while (!Terminal.at("Complete").get<bool>() && std::chrono::steady_clock::now() < Until) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
			Terminal = Poll(LastId).at("Result");
		}
		Require(Terminal.at("Complete") && (Terminal.at("Cancelled") || Terminal.at("Ok")) &&
			Terminal == Poll(LastId).at("Result") && Replacement == Call("GetProjectState").at("Result"),
			"a cancellation or raced completion must publish one stable result and leave the new document unchanged");

		EditorHost Restricted("restricted-package-host", ScriptSecurityContext::ServerRuntime());
		auto RestrictedCall = [&](std::string Method, Json Parameters) {
			return Json::parse(Restricted.HandleRequest(
				Json{
					{"Version", EditorHostProtocolVersion},
					{"RequestId", "restricted"},
					{"SessionToken", "restricted-package-host"},
					{"Method", std::move(Method)},
					{"Params", std::move(Parameters)},
				}
					.dump()
			));
		};
		auto UnauthorizedStart = RestrictedCall(
			"StartPackageBuild",
			{
				{"OutputDirectory", (Workspace.Root / "Unauthorized").generic_string()},
				{"Configuration", "Release"},
			}
		);
		auto UnauthorizedPoll = RestrictedCall("GetPackageBuildState", {{"JobId", "1"}});
		Require(
			RestrictedCall("InspectPackagePolicy", Inspect).at("Error").at("Code") == "Unauthorized" &&
			!UnauthorizedStart["Ok"].get<bool>() && UnauthorizedStart["Error"]["Code"] == "Unauthorized" &&
				!UnauthorizedPoll["Ok"].get<bool>() && UnauthorizedPoll["Error"]["Code"] == "Unauthorized",
			"package job authority was available outside the Studio command capability boundary"
		);

		std::cout << "[Package:EditorHostTest] revision=" << CapturedRevision
				  << " totalBytes=" << Completed["Result"]["Size"]["TotalBytes"] << '\n';
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Package:EditorHostTest] FAIL: " << Error.what() << '\n';
		return 1;
	}
}
