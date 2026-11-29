#include "host/player/PlayerHost.hpp"

#include "host/common/PackagedHost.hpp"
#include "host/common/FarmPublicationEvidence.hpp"
#include "gargantuan/network/TerrainSession.hpp"
#include "host/common/FarmLifecycleEvidence.hpp"
#include "host/player/FarmRecoveryObservation.hpp"
#include "host/player/StandalonePlayer.hpp"
#include "host/player/PackagedClient.hpp"
#include "network/ReliableServiceFeedback.hpp"
#include "network/GameSessionTestAccess.hpp"
#include "SessionSmokeProbe.hpp"
#include "gargantuan/Engine.hpp"
#include "gargantuan/runtime/ApplicationPresentation.hpp"
#include "gargantuan/persistence/LocalPersistenceProvider.hpp"
#include "gargantuan/runtime/WorldMigration.hpp"
#include "packaging/ApplicationTemplate.hpp"
#include "packaging/PrivateServerSnapshot.hpp"
#include "packaging/RuntimeDistributionCode.hpp"
#include "gargantuan/Log.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/filesystem/Paths.hpp"
#include "gargantuan/network/GameSession.hpp"
#include "gargantuan/packaging/PackageBuilder.hpp"
#include "gargantuan/render/Renderer.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "gargantuan/services/AssetService.hpp"
#include "platform/sdl/SDLHost.hpp"
#include "runtime/RuntimeWorkTrace.hpp"
#include "runtime/WorldWriter.hpp"
#if defined(GARGANTUAN_WITH_STEAMWORKS)
#include "gargantuan/platform/SteamCreatorPlatform.hpp"
#endif

#include <SDL3/SDL.h>
#include <argparse/argparse.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

#if defined(GARGANTUAN_WITH_GNS)
#include "gargantuan/network/GameNetworkingSocketsTransport.hpp"
#include "host/common/TransportServiceSmoke.hpp"
#include "host/common/FarmClockCalibration.hpp"
#endif

using namespace gargantuan;

int gargantuan::host::RunPackagedPlayer(int argc, char *argv[]) {
	const auto HostStartupStarted = std::chrono::steady_clock::now();
	argparse::ArgumentParser Program("GargantuanPlayer");
	Program.add_description("Gargantuan standalone game runtime");
	Program.add_argument("--headless").flag().help("disable the graphical renderer");
	Program.add_argument("--startup-smoke").flag().help("exit after a bounded runtime startup smoke");
	Program.add_argument("--local-server-root").default_value(std::string()).help("installed private Server package directory");
	Program.add_argument("--local-server-manifest-sha256").default_value(std::string()).help("trusted digest for the paired private Server");
	Program.add_argument("--local-server-runtime-enrollment").default_value(std::string()).help("provisioned runtime enrollment for the paired Server");
	Program.add_argument("--local-host-bind").default_value(std::string()).help("operator-selected interface and port for independently hosted sessions");
	Program.add_argument("--local-host-invitations").default_value(std::string()).help("inherited private launcher channel for single-use guest invitations");
	Program.add_argument("--profile-root").default_value(std::string()).help("parent directory for project-isolated local game data");
	Program.add_argument("--steam-app-id").scan<'u', std::uint32_t>().default_value(std::uint32_t{0}).help("project-specific Steam application identity for an opted-in native platform provider");
	Program.add_argument("--migrate-world-plan").default_value(std::string()).help("trusted bounded world migration plan; requires --headless");
	Program.add_argument("--abort-world-migration").flag().help("abort the exact pending migration, retaining original and candidate files");
	Program.add_argument("--inspect-world-contract").flag().help("report the admitted package's world compatibility contract without starting scripts");
	Program.add_argument("--session-smoke").flag().help("require a bounded packaged game-session acceptance proof");
	Program.add_argument("--max-frames").scan<'i', int>().default_value(0).help("bounded test-only frame count");
	Program.add_argument("--connect").default_value(std::string()).help("host:port for a network game client");
	Program.add_argument("--expected-manifest-sha256").default_value(std::string())
		.help("out-of-band expected SHA-256 of the exact package manifest");
	Program.add_argument("--require-package-publisher").flag()
		.help("require a package signed by an independently enrolled publisher");
	Program.add_argument("--farm-run-id").default_value(std::string()).help("bounded test-only client farm run identity");
	Program.add_argument("--farm-slot").scan<'i', int>().default_value(-1).help("test-only client farm slot, 0 through 31");
	Program.add_argument("--farm-client-nonce").scan<'u', std::uint64_t>().default_value(std::uint64_t{0})
		.help("explicit nonzero test-only game-session client nonce");
	Program.add_argument("--farm-scale-workload").flag().help("exit after bounded qualified scale workload completion");
	Program.add_argument("--farm-recovery-workload").flag().help("observe bounded post-reload overload and recovery cases");
	Program.add_argument("--farm-publication-evidence").default_value(std::string())
		.help("fixed new role-local Character publication evidence file for the scale run");
	Program.add_argument("--join-listing-source").default_value(std::string()).help("native invitation source (Node or LAN)");
	Program.add_argument("--session-directory-source").default_value(std::string()).help("source of the native session directory (Node or LAN)");
	Program.add_argument("--session-directory-channel").default_value(std::string()).help("inherited launcher channel for session discovery and admission");
	Program.add_argument("--join-listing-id").default_value(std::string()).help("opaque native session identity");
	Program.add_argument("--join-refresh-channel").default_value(std::string()).help("inherited native channel for fresh grants to the same session");
	Program.add_argument("--join-expires-ms").scan<'i', std::int64_t>().default_value(std::int64_t{0}).help("invitation expiry in Unix milliseconds");
	Program.add_argument("--sample-presented-pixel").flag().help("report changes to the installed window qualification pixel");
	Program.add_argument("--join-proof-env").default_value(std::string()).help("environment variable containing the short-lived native join proof");
	Program.add_argument("--server-key-env").default_value(std::string()).help("environment variable containing the pinned GNS server key");
	Program.add_argument("--allow-insecure-development-network")
		.flag()
		.help("allow DevelopmentLocal networking beyond loopback; authentication is not provided");
	for (int Index = 1; Index < argc; ++Index)
		if (std::string_view(argv[Index]).starts_with("--server-bind")) {
			std::cerr << "GargantuanPlayer cannot host an authoritative server; use GargantuanServer --bind.\n";
			return 2;
		}
	try {
		Program.parse_args(argc, argv);
	} catch (const std::exception &) {
		std::cerr << "GargantuanPlayer arguments are invalid.\n";
		return 2;
	}

	const auto ClientText = Program.get<std::string>("--connect");
	const auto FarmRunId = Program.get<std::string>("--farm-run-id");
	const auto FarmSlot = Program.get<int>("--farm-slot");
	const auto FarmClientNonce = Program.get<std::uint64_t>("--farm-client-nonce");
	const bool FarmScaleWorkload = Program.is_used("--farm-scale-workload");
	const bool FarmRecoveryWorkload = Program.is_used("--farm-recovery-workload");
	const auto FarmPublicationEvidencePath = Program.get<std::string>("--farm-publication-evidence");
	const bool FarmEnabled = Program.is_used("--farm-run-id") || Program.is_used("--farm-slot") ||
		Program.is_used("--farm-client-nonce") || FarmScaleWorkload || FarmRecoveryWorkload ||
		!FarmPublicationEvidencePath.empty();
	bool FarmRunIdValid = !FarmRunId.empty() && FarmRunId.size() <= 64;
	for (const char Character : FarmRunId)
		FarmRunIdValid = FarmRunIdValid && ((Character >= '0' && Character <= '9') ||
			(Character >= 'A' && Character <= 'Z') || (Character >= 'a' && Character <= 'z') ||
			Character == '-' || Character == '_');
	if (FarmEnabled &&
		(!Program.is_used("--farm-run-id") || !Program.is_used("--farm-slot") ||
		 !Program.is_used("--farm-client-nonce") || !FarmRunIdValid || FarmSlot < 0 || FarmSlot >= 32 ||
		 FarmClientNonce == 0 || !Program.is_used("--headless") || ClientText.empty() ||
		 Program.get<int>("--max-frames") <= 0 || Program.get<int>("--max-frames") > 36'000 ||
		 (FarmScaleWorkload && Program.get<int>("--max-frames") < 9000) ||
		 (FarmScaleWorkload != !FarmPublicationEvidencePath.empty()) ||
		 (FarmRecoveryWorkload && (!FarmScaleWorkload || Program.get<int>("--max-frames") < 18000)) ||
		 Program.is_used("--session-smoke") || Program.is_used("--startup-smoke"))) {
		std::cerr << "GargantuanPlayer client farm arguments are invalid.\n";
		return 2;
	}
	std::optional<PrivateServerPackage> PrivateServer;
	if (Program.is_used("--local-server-root") || Program.is_used("--local-server-manifest-sha256") || Program.is_used("--local-server-runtime-enrollment")) {
		const auto Directory = std::filesystem::u8path(Program.get<std::string>("--local-server-root"));
		const auto Manifest = Program.get<std::string>("--local-server-manifest-sha256");
		const auto Enrollment = std::filesystem::u8path(Program.get<std::string>("--local-server-runtime-enrollment"));
		if (!Directory.is_absolute() || !AssetContentId::Parse(Manifest) || (!Enrollment.empty() && !Enrollment.is_absolute())) {
			std::cerr << "[Lifecycle:Player] Private server requires an absolute package root and manifest digest.\n";
			return 2;
		}
		PrivateServer = PrivateServerPackage{Directory.lexically_normal(), Manifest, Enrollment};
	}
	const bool AllowInsecureDevelopmentNetwork = Program.is_used("--allow-insecure-development-network");
	if (Program.is_used("--local-host-bind") || Program.is_used("--local-host-invitations")) {
		const auto Bind = host::ParseEndpoint(Program.get<std::string>("--local-host-bind"));
		const auto Channel = host::HostInvitationChannel::Open(Program.get<std::string>("--local-host-invitations"));
		const bool Concrete =
#if defined(GARGANTUAN_WITH_GNS)
			Bind && network::IsConcreteGnsEndpoint(*Bind);
#else
			false;
#endif
		if (!PrivateServer || !Concrete || !Channel) {
			std::cerr << "[Lifecycle:Hosting] A paired Server, concrete local endpoint and private invitation channel are required.\n";
			return 2;
		}
		PrivateServer->Listener = Bind;
		PrivateServer->Invitations = Channel;
	}
	const auto ClientEndpoint = ClientText.empty() ? std::nullopt : host::ParseEndpoint(ClientText);
	std::optional<host::PlayerAdmission> Admission;
	if (Program.is_used("--join-proof-env") || Program.is_used("--server-key-env")) {
		const auto Proof = host::detail::ReadPlayerJoinProof(Program.get<std::string>("--join-proof-env"));
		const auto ServerKey = host::detail::ReadPlayerServerPublicKey(Program.get<std::string>("--server-key-env"));
		if (!ClientEndpoint || !Proof || !ServerKey || AllowInsecureDevelopmentNetwork) {
			std::cerr << "[Network:Admission] A pinned endpoint and native join proof are required.\n";
			return 2;
		}
		Admission = host::PlayerAdmission{*ClientEndpoint, *Proof, ServerKey};
	}
	std::optional<SessionInvitation> Invitation;
	if (Program.is_used("--join-listing-id") || Program.is_used("--join-listing-source") || Program.is_used("--join-expires-ms")) {
		const auto Source = Program.get<std::string>("--join-listing-source");
		const auto Id = Program.get<std::string>("--join-listing-id");
		const auto Expiry = Program.get<std::int64_t>("--join-expires-ms");
		const auto Now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
		if (!Admission || !Admission->ServerKey || !ProjectId::Parse(Id) || (Source != "Node" && Source != "LAN") ||
			Expiry <= Now || Expiry > Now + 60'000) {
			std::cerr << "[Network:Admission] Invalid or expired native session invitation.\n";
			return 2;
		}
		Invitation = SessionInvitation{Source, Id, {}, ClientText, std::chrono::steady_clock::now() + std::chrono::milliseconds(Expiry - Now)};
	}
	if (Program.is_used("--join-refresh-channel")) {
		const auto Channel = host::HostInvitationChannel::Open(Program.get<std::string>("--join-refresh-channel"));
		if (!Invitation || !Admission || !Channel) {
			std::cerr << "[Network:Admission] Session refresh requires a pinned invitation and private channel.\n";
			return 2;
		}
		Admission->Refresh = Channel;
	}
	std::optional<host::LauncherDirectory> Directory;
	if (Program.is_used("--session-directory-channel") || Program.is_used("--session-directory-source")) {
		const auto Source = Program.get<std::string>("--session-directory-source");
		const auto Channel = host::HostInvitationChannel::Open(Program.get<std::string>("--session-directory-channel"));
		if (!ClientText.empty() || AllowInsecureDevelopmentNetwork || !Channel || (Source != "LAN" && Source != "Node" && Source != "Steam")) {
			std::cerr << "[Network:Discovery] Invalid native session directory configuration.\n";
			return 2;
		}
		Directory = host::LauncherDirectory{Source, *Channel};
	}
	if ((!ClientText.empty() && !ClientEndpoint) ||
		(ClientEndpoint && !network::IsLoopbackTransportEndpoint(*ClientEndpoint) &&
		 !AllowInsecureDevelopmentNetwork && !Admission) ||
		(Program.is_used("--session-smoke") && ClientText.empty())) {
		std::cerr << "GargantuanPlayer network endpoint arguments are invalid.\n";
		return 2;
	}
	if (AllowInsecureDevelopmentNetwork && ClientEndpoint)
		std::cerr << "[Network:Security] DevelopmentLocal networking is exposed without peer authentication.\n";
#if !defined(GARGANTUAN_WITH_GNS)
	if (!ClientText.empty() || Directory || (PrivateServer && PrivateServer->Invitations)) {
		std::cerr << "GargantuanPlayer was built without production game transport support.\n";
		return 2;
	}
#endif
	bool FarmReady = false;
	bool FarmPlayerReady = false;
	bool FarmCharacterReady = false;
	bool FarmScaleCompleted = false;
	std::array<bool, 3> FarmRecoveryNamesObserved{};
	constexpr std::array<std::string_view, 5> FarmScalePhases{"baseline", "load", "resident", "evict", "reload"};
	std::size_t FarmScaleObservedPhases = 0;
	std::string FarmScaleCurrentPhase;
	std::optional<std::chrono::steady_clock::time_point> FarmScalePhaseSeen;
	ObjectId FarmScaleFirstRoot;
	std::size_t FarmScaleProducerPhases = 0;
	int FarmLastCallbackBeat = 0;
	double FarmScalePreviousActionResolutions = 0;
	double FarmScalePreviousActionEndings = 0;
	double FarmScalePreviousActionRequests = 0;
	double FarmScalePreviousEventAcks = 0;
	double FarmScalePreviousEventOffers = 0;
	double FarmScalePreviousSubmissionFailures = 0;
	double FarmScalePreviousActionRejections = 0;
	double FarmScalePreviousUnexpectedEndings = 0;
	auto FarmTimestamp = [] {
		return std::chrono::duration_cast<std::chrono::nanoseconds>(
			std::chrono::steady_clock::now().time_since_epoch()).count();
	};
	auto ReportFarmResult = [&](int ExitCode, std::string_view Reason) {
		if (!FarmEnabled) return;
		std::cout << "[Qualification:Client] event=result run_id=" << FarmRunId << " slot=" << FarmSlot
				  << " nonce=" << FarmClientNonce << " status=" << (ExitCode == 0 ? "PASS" : "FAIL")
				  << " exit_code=" << ExitCode << " reason=" << Reason
				  << " session_ready=" << FarmReady << " local_player=" << FarmPlayerReady
				  << " character=" << FarmCharacterReady << " steady_ns=" << FarmTimestamp() << std::endl;
	};
	if (FarmEnabled)
		std::cout << "[Qualification:Client] event=start run_id=" << FarmRunId << " slot=" << FarmSlot
				  << " nonce=" << FarmClientNonce << " steady_ns=" << FarmTimestamp() << std::endl;

	const auto PackageRoot = Paths::GetExecutableDirectory().lexically_normal();
	const auto ExpectedManifest = Program.get<std::string>("--expected-manifest-sha256");
	if (!ExpectedManifest.empty() && !AssetContentId::Parse(ExpectedManifest)) {
		std::cerr << "[Package:Integrity] The expected manifest digest is invalid.\n";
		return 2;
	}
	int BootstrapExitCode = 0;
	const auto LoadMode = ClientEndpoint && network::IsLoopbackTransportEndpoint(*ClientEndpoint)
		? PackageRuntimeLoadMode::LoopbackDevelopmentClient : PackageRuntimeLoadMode::Complete;
	auto Payload = host::BootstrapPackagedRuntime(PackageRoot, PackageRoot, "GargantuanPlayer", BootstrapExitCode, {
		.ExpectedManifestSha256 = ExpectedManifest.empty() ? std::nullopt : std::optional(ExpectedManifest),
		.RequirePublisher = Program.is_used("--require-package-publisher"),
	}, LoadMode);
	if (!Payload) {
		const int ExitCode = FarmEnabled && BootstrapExitCode == 0 ? 7 : BootstrapExitCode;
		ReportFarmResult(ExitCode, "package_bootstrap");
		return ExitCode;
	}
	const bool Distributed = Payload->Inspection.Audience == PackageAudience::DistributedPlayer;
	if (Program.is_used("--inspect-world-contract")) {
		if (!Program.is_used("--headless") || Distributed || Program.is_used("--migrate-world-plan") || Program.is_used("--abort-world-migration")) return 2;
		try {
			std::cout << "[WorldSave:Compatibility] ProjectId=" << Payload->Inspection.Identity.ToString()
				<< " Baseline=" << application_template::WorldBaseline(*Payload) << '\n';
			return 0;
		} catch (const std::exception &) { std::cerr << "[WorldSave:Compatibility] Invalid target world contract.\n"; return 32; }
	}
	if (Program.is_used("--migrate-world-plan") || Program.is_used("--abort-world-migration")) {
		// Package admission has completed; this trusted maintenance path starts no
		// application/gameplay scripts, renderer, network session or SDL window.
		if (!Program.is_used("--headless") || !Program.is_used("--migrate-world-plan") || Distributed ||
			!Payload->ApplicationTemplate || ClientEndpoint || FarmEnabled || PrivateServer || Directory ||
			Program.is_used("--startup-smoke") || Program.is_used("--session-smoke") || Program.is_used("--max-frames")) return 2;
		try {
			const auto Baseline = application_template::DeclaredWorldBaseline(Payload->Inspection.Identity,
				Payload->ProjectJson, Payload->PreRunSource.value_or(""));
			if (!Baseline) throw std::invalid_argument("Migration target requires explicit world format declarations");
			const auto PlanPath = std::filesystem::u8path(Program.get<std::string>("--migrate-world-plan"));
			if (!PlanPath.is_absolute()) throw std::invalid_argument("Migration requires an absolute plan path");
			std::ifstream Input(Paths::GetNativePath(PlanPath), std::ios::binary | std::ios::ate);
			const auto Length = Input.tellg();
			if (!Input || Length <= 0 || Length > 1024 * 1024) throw std::invalid_argument("Migration plan exceeds bounds");
			std::string Text(static_cast<std::size_t>(Length), '\0'); Input.seekg(0);
			if (!Input.read(Text.data(), static_cast<std::streamsize>(Length))) throw std::invalid_argument("Migration plan read failed");
			const auto Plan = ReadWorldMigrationPlan(Text);
			if (Plan.TargetBaseline != *Baseline) throw std::invalid_argument("Migration target package differs");
			const auto Parent = std::filesystem::u8path(Program.get<std::string>("--profile-root"));
			if (!Parent.empty() && (!Parent.is_absolute() || !std::filesystem::is_directory(Paths::GetNativePath(Parent))))
				throw std::invalid_argument("Migration profile root is unavailable");
			const auto Profile = Parent.empty() ? GetPackageUserDataRoot(Payload->Inspection.Identity) : Parent / Payload->Inspection.Identity.ToString();
			const auto Result = RunWorldMigration({Profile, Payload->Inspection.Identity.ToString(), *Baseline}, Plan,
				Program.is_used("--abort-world-migration"));
			std::cout << "[WorldSave:Migration] Status=" << (Result.Code.empty() ? "Ok" : Result.Code)
				<< " MigrationId=" << Plan.MigrationId << " SaveId=" << Plan.SaveId;
			if (!Result.RecoveryId.empty()) std::cout << " RecoveryId=" << Result.RecoveryId;
			if (Result.Slot) std::cout << " StorageId=" << GetWorldStorageId(*Result.Slot) << " Baseline=" << Result.Slot->Baseline;
			std::cout << '\n';
			return Result.Code.empty() ? 0 : 32;
		} catch (const std::exception &) {
			std::cerr << "[WorldSave:Migration] Invalid or unavailable target, profile or migration plan.\n";
			return 32;
		}
	}
	if (Directory && (!Distributed || !Payload->ApplicationTemplate)) return 3;
	if (Distributed && ClientText.empty() && !Payload->ApplicationTemplate) {
		std::cerr << "[Package:Audience] A distributed Player package requires a multiplayer connection.\n";
		ReportFarmResult(3, "connection_required");
		return 3;
	}
	const bool NetworkTerrain = ClientEndpoint && (!Payload->TerrainArtifacts.empty() || !Payload->WorkspaceTerrainManifest.empty());
	const bool SpatialContent = Payload->SpatialContent;

	const bool Headless = Program.is_used("--headless");
	if (!SDL_Init(Headless ? SDL_INIT_EVENTS : SDL_INIT_VIDEO)) {
		std::cerr << "GargantuanPlayer could not initialize the platform runtime.\n";
		ReportFarmResult(6, "platform_startup");
		return 6;
	}
	struct SdlLifetime final {
		~SdlLifetime() {
			SDL_Quit();
		}
	} Sdl;

#if defined(GARGANTUAN_WITH_GNS)
	TransportServiceSmoke TransportTrace(Program.is_used("--session-smoke"), "player");
	std::shared_ptr<network::GameNetworkingSocketsTransport> FarmNativeTransport;
	std::optional<network::ConnectionId> FarmConnection;
#endif
	std::unique_ptr<BaseRenderer> Renderer;
	std::unique_ptr<Engine> Runtime;
	std::unique_ptr<network::GameSession> Session;
	std::unique_ptr<host::detail::FarmPublicationEvidence> PublicationEvidence;
	const bool SessionSmoke = Program.is_used("--session-smoke");
	if (SessionSmoke || FarmRecoveryWorkload) {
		SDL_SetLogOutputFunction([](void *, int, SDL_LogPriority, const char *Message) {
			std::cerr << Message << '\n';
		}, nullptr);
		SDL_SetLogPriority(LogCategory::App, SDL_LOG_PRIORITY_INFO);
		SDL_SetLogPriority(LogCategory::Lua, SDL_LOG_PRIORITY_INFO);
	}
	try {
		std::shared_ptr<DataModel> PackagedWorld;
		const auto UserData = [&] {
			const auto Parent = std::filesystem::u8path(Program.get<std::string>("--profile-root"));
			if (Parent.empty()) return GetPackageUserDataRoot(Payload->Inspection.Identity);
			if (!Parent.is_absolute() || !std::filesystem::is_directory(Paths::GetNativePath(Parent)))
				throw std::invalid_argument("[Lifecycle:Storage] Profile root requires an existing absolute directory");
			const auto Profile = Parent / Payload->Inspection.Identity.ToString();
			std::filesystem::create_directories(Paths::GetNativePath(Profile));
			return Profile;
		};
		const auto LoadPackageWorld = [&] {
			return Payload->LoadMode == PackageRuntimeLoadMode::LoopbackDevelopmentClient
				? PackageBuilder::LoadClientCodeWorld(*Payload, PackageRoot) : PackageBuilder::LoadWorld(*Payload, PackageRoot);
		};
		if (!Distributed && !Payload->ApplicationTemplate) PackagedWorld = LoadPackageWorld();
		const Vector2 ViewportSize(720, 540);
		if (Headless)
			Renderer = std::make_unique<HeadlessRenderer>(ViewportSize);
		else {
			SDLRendererOptions Options;
			if (Program.is_used("--sample-presented-pixel"))
				Options.PresentedPixel = [Last = std::optional<std::array<std::uint8_t, 3>>{}](auto Color) mutable {
					if (Last == Color) return;
					Last = Color;
					std::cout << "[Lifecycle:PresentedPixel] " << unsigned(Color[0]) << " " << unsigned(Color[1]) << " "
						<< unsigned(Color[2]) << std::endl;
				};
			Renderer = std::make_unique<SDLRenderer>(ViewportSize, std::move(Options));
		}
		if (Payload->ApplicationTemplate) {
			auto Graph = application_template::Load(*Payload->ApplicationTemplate);
			Graph.World->Root = PackageRoot / "content";
			Graph.World->Filesystem = nullptr;
			if (Payload->ApplicationCode) (void)runtime_distribution::BindCatalog(*Payload->ApplicationCode, Graph.World, false);
			auto Assets = std::dynamic_pointer_cast<AssetService>(Graph.World->GetService("AssetService"));
			Assets->LoadRuntimeAssetSnapshot(application_template::SelectAssets(*Payload->ApplicationTemplate, Payload->Assets));
			if (Invitation) Invitation->Name = Payload->Inspection.DisplayName;
			const auto CatalogServer = Distributed ? PrivateServer : std::nullopt;
			const auto ConfigureWorlds = [&](ApplicationSession &Sessions) {
				const auto Profile = UserData();
				const auto Identity = Payload->Inspection.Identity.ToString();
				WorldCatalog::SlotProvider OpenWorld;
				if (!Distributed || CatalogServer) OpenWorld = [Profile, Identity](const WorldSlot &Slot, bool Create) {
					return MakeDurableLocalPersistenceProvider({.Path = Profile / (GetWorldStorageId(Slot) + ".sqlite"),
						.ProfileId = Identity + "/" + Slot.WorldId, .CreateIfMissing = Create, .RecordWorldWrites = true});
				};
				Sessions.ConfigureCatalog(MakeDurableLocalPersistenceProvider({
					.Path = Profile / "world-catalog.sqlite", .ProfileId = Identity}), Graph.World,
					CatalogServer ? PrivateServerSnapshot::ReadWorldBaseline(CatalogServer->Root, CatalogServer->Manifest,
						Payload->Inspection) : Distributed ? std::string{} : application_template::WorldBaseline(*Payload),
					std::move(OpenWorld), CatalogServer ? PrivateServerSnapshot::ReadCompatibleWorldBaselines(
						CatalogServer->Root, CatalogServer->Manifest, Payload->Inspection) : Distributed ? std::vector<std::string>{} :
						application_template::CompatibleWorldBaselines(Payload->ProjectJson), [Profile](const WorldSlot &Slot) -> std::shared_ptr<void> {
						return std::make_shared<WorldWriter>(Profile, *ProjectId::Parse(Slot.SaveId));
					});
			};
			PlayerSettingsRuntime PlayerSettings(dynamic_cast<PlayerDisplayProvider *>(Renderer.get()));
			auto Platform = MakeNoneCreatorPlatform();
			if (const auto ApplicationId = Program.get<std::uint32_t>("--steam-app-id")) {
#if defined(GARGANTUAN_WITH_STEAMWORKS)
				Platform = MakeSteamCreatorPlatform({ApplicationId, Payload->Inspection.Identity.ToString(), Directory && Directory->Source == "Steam"});
#else
				Platform = MakeNoneCreatorPlatform("SteamNotBuilt");
#endif
			}
			ApplicationPresentation App(Graph.World, Graph.Entry, Paths::GetExecutableDirectory() / "runtime" / "GargantuanSans.ttf",
				[](std::string Level, std::string Message) {
					std::clog << "[Lifecycle:Application] " << Level << " " << Message << '\n';
				}, !Headless, ConfigureWorlds, std::move(Invitation),
				Distributed && PrivateServer && PrivateServer->Invitations && (SpatialContent ||
					(Payload->TerrainArtifacts.empty() && Payload->WorkspaceTerrainManifest.empty())), Directory ? Directory->Source : std::string{}, &PlayerSettings, std::move(Platform));
			if (App.HasMainMenu()) {
				const int Requested = Program.get<int>("--max-frames");
				const int Limit = Requested > 0 ? Requested : Program.is_used("--startup-smoke") ? 12 : 0;
				return RunStandalonePlayer(App, *Renderer, *Payload, PackageRoot, UserData, Limit, std::move(Admission), std::move(PrivateServer), Program.is_used("--sample-presented-pixel"), SessionSmoke, std::move(Directory));
			}
			if (Directory) return 3;
		}
		if (Payload->Inspection.Target && !Distributed && !ClientText.empty()) {
			std::cerr << "[Package:Audience] A managed offline Player cannot join a network session.\n";
			return 3;
		}
		const bool AuthenticatedSpatial = SpatialContent && Admission && Admission->ServerKey && !AllowInsecureDevelopmentNetwork;
		if (SpatialContent && (!Distributed || !ClientEndpoint || (!network::IsLoopbackTransportEndpoint(*ClientEndpoint) && !AuthenticatedSpatial))) {
			std::cerr << "[Spatial:Package] Spatial sessions require a distributed Player and either loopback or authenticated pinned-server admission.\n";
			return 7;
		}
		if (NetworkTerrain && !AuthenticatedSpatial && (Payload->Inspection.Configuration != PackageConfiguration::Development ||
			!network::IsLoopbackTransportEndpoint(*ClientEndpoint))) {
			std::cerr << "[Terrain:Network] Terrain delivery currently requires a loopback Development package.\n";
			ReportFarmResult(7, "terrain_policy");
			return 7;
		}
		if (Distributed && !ClientEndpoint) {
			std::cerr << "[Package:Audience] Direct startup needs a multiplayer connection.\n";
			return 3;
		}
		if (!Distributed && !PackagedWorld) PackagedWorld = LoadPackageWorld();
		std::shared_ptr<DataModel> World;
#if defined(GARGANTUAN_WITH_GNS)
		if (!ClientText.empty()) {
			auto ClientTransport = std::make_shared<network::GameNetworkingSocketsTransport>();
			if (FarmScaleWorkload) {
				if (!network::detail::ReliableServiceFeedbackAccess::Enable(*ClientTransport))
					throw std::runtime_error("farm client terminal feedback could not be enabled");
				FarmNativeTransport = ClientTransport;
			}
			Session = std::make_unique<network::GameSession>(
				ClientTransport,
				ConfigurePackagedClient(*Payload, PackagedWorld, *ClientEndpoint, NetworkTerrain,
					FarmEnabled ? FarmClientNonce : 0, AllowInsecureDevelopmentNetwork, Admission)
			);
			if (FarmScaleWorkload && !network::detail::GameSessionTestAccess::SetOrdinarySourceNormal(*Session, false))
				throw std::runtime_error("[Network:OrdinaryService] Client bootstrap source scope failed");
			if (!Session->Start().Succeeded()) throw std::runtime_error("client game-session endpoint failed to start");
			SDLHost BootstrapHost;
			for (std::uint64_t Tick = 1; Tick <= network::DefaultGameSessionHandshakeTimeoutTicks; ++Tick) {
				HostEvent Event;
				while (BootstrapHost.PollEvent(Event)) {
					if (std::holds_alternative<WindowCloseEvent>(Event))
						throw std::runtime_error("client startup was cancelled");
				}
				(void)Session->Poll();
				Session->Step(Tick);
				World = Session->GetClientDataModel();
				if (World) break;
				if (Session->GetStatus() == network::GameSessionStatus::Failed)
					throw std::runtime_error(Session->GetFailure());
				SDL_Delay(16);
			}
			if (!World) throw std::runtime_error("client game-session bootstrap timed out");
			auto Assets = std::dynamic_pointer_cast<AssetService>(World->GetService("AssetService"));
			if (!Assets) throw std::runtime_error("replicated AssetService is unavailable");
			Assets->LoadRuntimeAssetSnapshot(Payload->Assets);
			const auto HydratedCode = Distributed
				? PackageBuilder::HydrateDistributedClientCode(*Payload, World)
				: PackageBuilder::HydrateClientCode(PackagedWorld, World);
			LOG_INFO(App, "[Package:Runtime] Hydrated %zu trusted client code containers", HydratedCode);
			if (PackagedWorld) {
				PackagedWorld->Destroy();
				PackagedWorld.reset();
			}
		} else
#endif
		{
			World = std::move(PackagedWorld);
		}
		const auto Mode = !ClientText.empty() ? RuntimeMode::NetworkClient : RuntimeMode::Offline;
		auto ProviderConfiguration = EngineProviderConfiguration{
			.AudioEnabled = !Headless, .Mode = Mode, .AdmitNetworkTerrain = NetworkTerrain, .AdmitSpatialContent = SpatialContent};
		if (Mode == RuntimeMode::Offline)
			ProviderConfiguration.Content = PackageBuilder::GetLocalContentConfiguration(
				*Payload, PackageRoot, ContentResidencyMode::FullyResident
			);
		Runtime = std::make_unique<Engine>(
			World,
			Renderer.get(),
			host::ReportPackagedRuntimeDiagnostic,
			std::move(ProviderConfiguration)
		);
#if defined(GARGANTUAN_WITH_GNS)
		if (!ClientText.empty() && !Session->AttachClientRuntime(*Runtime)) {
			throw std::runtime_error("client game-session runtime bridge failed to attach");
		}
		std::unique_ptr<FarmClockCalibration> ClockCalibration;
		if (FarmScaleWorkload)
			ClockCalibration = std::make_unique<FarmClockCalibration>(FarmRunId, "client", FarmSlot);
		if (FarmEnabled) {
			const auto Connection = Session->GetPrimaryConnection();
			FarmReady = Session->GetStatus() == network::GameSessionStatus::Ready && Connection.has_value();
			if (!FarmReady) throw std::runtime_error("client farm game session did not reach Ready");
			if (FarmScaleWorkload) FarmConnection = Connection;
			if (FarmScaleWorkload) PublicationEvidence = std::make_unique<host::detail::FarmPublicationEvidence>(
				false, FarmRunId, FarmSlot, FarmClientNonce,
				std::filesystem::path(FarmPublicationEvidencePath), *Connection);
			if (PublicationEvidence) PublicationEvidence->WriteTrafficClock(std::cout);
			std::cout << "[Qualification:Client] event=ready run_id=" << FarmRunId << " slot=" << FarmSlot
					  << " nonce=" << FarmClientNonce << " connection_slot=" << Connection->Slot
					  << " connection_generation=" << Connection->Generation
					  << " steady_ns=" << FarmTimestamp() << std::endl;
		}
#endif
		Runtime->ProcessService->Alive = true;
		const auto UserDataRoot = UserData();
		LOG_INFO(
			App,
			"[Package:Runtime] Started %s (%s); user data is isolated by ProjectId",
			Payload->Inspection.DisplayName.c_str(),
			Payload->Inspection.Identity.ToString().c_str()
		);
		std::cout << "[Runtime:Player] StartupWallMilliseconds="
				  << std::chrono::duration_cast<std::chrono::milliseconds>(
						 std::chrono::steady_clock::now() - HostStartupStarted
					 ).count()
				  << '\n';
		(void)UserDataRoot;

		SDLHost Host;
		const auto RequestedFrames = Program.get<int>("--max-frames");
		const auto MaximumFrames = RequestedFrames > 0 ? RequestedFrames
													   : (Program.is_used("--startup-smoke") ? 12 : 0);
		if (SessionSmoke) Runtime->RenderPublishing.SetProfilingEnabled(true);
		SessionSmokeProbe SmokeProbe;
		int Frames = 0;
		auto NetworkFrameDeadline = std::chrono::steady_clock::now();
		auto PreviousFrameStarted = NetworkFrameDeadline;
		auto PreviousEventService = NetworkFrameDeadline;
		std::uint64_t ProfileFrames = 0;
		auto PreviousMetrics = Session ? Session->GetMetrics() : network::GameSessionMetrics{};
		auto Nanoseconds = [](auto Duration) {
			return std::chrono::duration_cast<std::chrono::nanoseconds>(Duration).count();
		};
		if (SessionSmoke)
			std::cout << "[Runtime:PlayerFrame] unix_us,frame,interval_ns,event_gap_ns,poll_ns,engine_ns,session_ns,"
				"bytes,frames,operations,copy_ns,semantic_ns,load_ns,load_validate_ns,construct_ns,parent_ns,properties_ns,"
				"live_apply_ns,apply_total_ns,decode_ns,render_extract_ns,render_publish_ns,published_objects,"
				"character_messages,remote_messages,character_max_gap_ns,remote_max_gap_ns\n";
#if defined(GARGANTUAN_WORK_TRACE)
		runtime_detail::HostWorkTrace WorkTrace;
#endif
		while (Runtime->ProcessService->Alive) {
			const auto FrameStarted = std::chrono::steady_clock::now();
#if defined(GARGANTUAN_WORK_TRACE)
			runtime_detail::HostWorkTrace::Frame TraceFrame(WorkTrace, FrameStarted, PreviousFrameStarted, Runtime->GetSimulationTick());
#endif
			if (Session) (void)Session->Poll();
			if (FarmScaleWorkload) {
				// The existing phase Remote updates this client-owned control state
				// before the independently replicated DataModel Attribute arrives.
				const auto Phase = Runtime->CharacterControl->GetAttributeValue("ScalePhase");
				const auto *Name = Phase ? std::get_if<std::string>(&*Phase) : nullptr;
				// Recovery deliberately retains ScalePhase=reload. Its existing
				// enable transition ends fixed demand before the next Luau step.
				const bool Overload = World->GetAttributeValue("ScaleOverloadEnabled") ==
					std::optional<WireValue>(WireValue(true));
				const auto PhaseName = Name ? std::string_view(*Name) : std::string_view{};
				const bool Normal = !Overload && (PhaseName == "baseline" || PhaseName == "load" ||
					PhaseName == "resident" || PhaseName == "evict" || PhaseName == "reload");
				if (!network::detail::GameSessionTestAccess::SetOrdinarySourceNormal(*Session, Normal))
					throw std::runtime_error("[Network:OrdinaryService] Client source scope failed");
				if (PublicationEvidence) PublicationEvidence->SetTrafficPhase(PhaseName, Overload);
				// Qualification-only handoff to the existing Luau producer. A phase
				// callback in this same frame must not enqueue normal ACKs before the
				// host has prospectively enrolled their source and trace boundary.
				// Also acknowledge closing/calibration labels, so those callbacks
				// cannot send under the preceding normal phase's membership.
				const bool KnownPhase = PhaseName == "baseline" || PhaseName == "load" || PhaseName == "resident" ||
					PhaseName == "evict" || PhaseName == "reload" || PhaseName == "calibrating" || PhaseName == "complete";
				const auto SourcePhase = KnownPhase ? std::optional<WireValue>(WireValue(std::string(PhaseName))) : std::nullopt;
				if (Runtime->CharacterControl->GetAttributeValue("ScaleOrdinarySourcePhase") != SourcePhase &&
					Runtime->CharacterControl->ApplyAttributeMutation("ScaleOrdinarySourcePhase", SourcePhase,
						ScriptSecurityContext::CoreTrusted()) != MutationStatus::Success)
					throw std::runtime_error("[Network:OrdinaryService] Client source enrollment handoff failed");
			}
#if defined(GARGANTUAN_WITH_GNS)
			if (ClockCalibration) {
				const bool ClockActive = World->GetAttributeValue("ScaleClockActive") ==
					std::optional<WireValue>(WireValue(true));
				if (ClockActive) {
					const auto EpochValue = World->GetAttributeValue("ScaleClockEpoch");
					const auto *Epoch = EpochValue ? std::get_if<int>(&*EpochValue) : nullptr;
					if (!Epoch || *Epoch < 1 || *Epoch > 5)
						throw std::runtime_error("farm clock epoch is invalid");
					ClockCalibration->SetEpoch(*Epoch);
					auto ClockRemote = World->FindFirstChild("ScaleFunction", false);
					if (!ClockRemote) throw std::runtime_error("farm clock RemoteFunction is not materialized");
					ClockCalibration->SetTarget(ClockRemote->GetObjectId());
				}
				ClockCalibration->SetActive(ClockActive);
			}
#endif
			const auto EventServiceStarted = std::chrono::steady_clock::now();
			HostEvent Event;
			while (Host.PollEvent(Event)) {
				auto Result = Runtime->ProcessEvent(Event);
				if (Result.Command) Host.Apply(*Result.Command);
				if (!Runtime->ProcessService->Alive) break;
			}
			if (!Runtime->ProcessService->Alive) break;
			if (SessionSmoke && !ClientText.empty()) SmokeProbe.SubmitMovement(*Runtime);
			const auto EngineStarted = std::chrono::steady_clock::now();
			Runtime->Step();
			const auto SessionStarted = std::chrono::steady_clock::now();
			if (Session) {
				Session->Step(Runtime->GetSimulationTick());
				if (Session->GetStatus() == network::GameSessionStatus::Failed) {
					if (!FarmScaleWorkload || !FarmScaleCompleted)
						throw std::runtime_error(Session->GetFailure());
					// The host closes the qualified session only after its final
					// admission, first-send, ACK, and retirement checks converge.
					std::cout << "[Qualification:Client] event=server_closed_after_scale_complete run_id="
						<< FarmRunId << " slot=" << FarmSlot << " nonce=" << FarmClientNonce
						<< " steady_ns=" << FarmTimestamp() << '\n';
					Runtime->ProcessService->MarkExit(0);
				}
				if (FarmEnabled) {
					if (FarmScaleWorkload) {
						const auto Beat = Runtime->CharacterControl->GetAttributeValue("ScaleCallbackBeat");
						if (Beat) {
							// Luau attribute numbers are represented as doubles on the native side.
							const auto *Count = std::get_if<double>(&*Beat);
							if (!Count || *Count <= 0.0 ||
								(*Count != static_cast<double>(FarmLastCallbackBeat) &&
								 *Count != static_cast<double>(FarmLastCallbackBeat + 60)))
								throw std::runtime_error("invalid farm callback beat sequence");
							if (*Count != FarmLastCallbackBeat) {
								const auto Phase = Runtime->CharacterControl->GetAttributeValue("ScaleCallbackPhase");
								const auto *PhaseName = Phase ? std::get_if<std::string>(&*Phase) : nullptr;
								if (!PhaseName ||
									std::find(FarmScalePhases.begin(), FarmScalePhases.end(), std::string_view(*PhaseName)) ==
										FarmScalePhases.end())
									throw std::runtime_error("invalid farm callback beat phase");
								FarmLastCallbackBeat = static_cast<int>(*Count);
								std::cout << "[Qualification:Callback] event=beat run_id=" << FarmRunId
									<< " slot=" << FarmSlot << " nonce=" << FarmClientNonce
									<< " phase=" << *PhaseName
									<< " callbacks=" << *Count << " simulation_tick=" << Runtime->GetSimulationTick()
									<< " steady_ns=" << FarmTimestamp() << '\n';
							}
						}
					}
					const auto LocalPlayer = Runtime->Players->GetLocalPlayer();
					if (LocalPlayer && !FarmPlayerReady) {
						FarmPlayerReady = true;
						std::cout << "[Qualification:Client] event=player_ready run_id=" << FarmRunId << " slot="
								  << FarmSlot << " nonce=" << FarmClientNonce << " steady_ns=" << FarmTimestamp() << std::endl;
					}
					if (LocalPlayer && (*LocalPlayer)->GetCharacter() && !FarmCharacterReady) {
						FarmCharacterReady = true;
						std::cout << "[Qualification:Client] event=character_ready run_id=" << FarmRunId << " slot="
								  << FarmSlot << " nonce=" << FarmClientNonce << " steady_ns=" << FarmTimestamp() << std::endl;
					}
					// Observe replicated recovery data before evaluating completion in
					// this same step; final data and the completion marker may arrive together.
					if (FarmRecoveryWorkload) {
						const auto CaseIndex = host::detail::FarmRecoveryCaseIndex(*Runtime->DataModel);
						{
							if (CaseIndex != 0 && !FarmRecoveryNamesObserved[CaseIndex]) {
								const auto Root = Runtime->Workspace->FindFirstChild("ScaleOverloadRegion", false);
								std::array<std::shared_ptr<Instance>, 32> Observed{};
								bool Complete = Root != nullptr;
								for (std::size_t Index = 0; Complete && Index < Observed.size(); ++Index) {
									const auto Holder = Root->FindFirstChild("part" + std::to_string(Index), false);
									const auto Children = Holder ? Holder->GetChildren() : std::vector<std::shared_ptr<Instance>>{};
									const auto Opportunity = Index < 16 ? 479 : 480;
									const auto Letter = static_cast<char>('a' + (CaseIndex * 7 + Opportunity + Index) % 26);
									Complete = Children.size() == 1 &&
										Children.front()->GetName() == std::string(24 * 1024, Letter);
									if (Complete) Observed[Index] = Children.front();
								}
								if (Complete) {
									if (!Session)
										throw std::runtime_error("[Qualification:Identity] Recovery observations lack an active client session");
									const auto Identities = network::detail::GameSessionTestAccess::ReadClientReplicaIdentities(
										*Session, Observed);
									if (!Identities || Identities->size() != Observed.size())
										throw std::runtime_error("[Qualification:Identity] Recovery observations lack exact live source-to-replica bindings");
									FarmRecoveryNamesObserved[CaseIndex] = true;
									for (std::size_t Index = 0; Index < Observed.size(); ++Index)
										std::cout << "[Qualification:Client] event=name_object run_id=" << FarmRunId
											<< " slot=" << FarmSlot << " nonce=" << FarmClientNonce
											<< " case=" << (CaseIndex == 1 ? "structural" : "mixed") << " index=" << Index
											<< " identity_contract=source_replica_v1"
											<< " object_slot=" << (*Identities)[Index].Source.Slot
											<< " object_generation=" << (*Identities)[Index].Source.Generation
											<< " local_object_slot=" << (*Identities)[Index].Local.Slot
											<< " local_object_generation=" << (*Identities)[Index].Local.Generation
											<< " replica_epoch=" << (*Identities)[Index].Epoch.Value()
											<< " name_bytes=24576 letter=" << static_cast<char>('a' +
												(CaseIndex * 7 + (Index < 16 ? 479 : 480) + Index) % 26) << '\n';
									std::cout << "[Qualification:Client] event=names_observed run_id=" << FarmRunId
										<< " slot=" << FarmSlot << " nonce=" << FarmClientNonce
										<< " case=" << (CaseIndex == 1 ? "structural" : "mixed") << " objects=32 steady_ns=" << FarmTimestamp() << '\n';
								}
							}
						}
					}
					if (FarmScaleWorkload && FarmReady && FarmPlayerReady) {
						const auto Phase = Runtime->CharacterControl->GetAttributeValue("ScalePhase");
						if (Phase) if (const auto *PhaseName = std::get_if<std::string>(&*Phase)) {
							if (*PhaseName != FarmScaleCurrentPhase) {
								FarmScaleCurrentPhase = *PhaseName;
								FarmScalePhaseSeen = std::chrono::steady_clock::now();
							}
							if (*PhaseName == "complete" && !FarmScaleCompleted) {
								FarmScaleCompleted = FarmScaleObservedPhases == FarmScalePhases.size() &&
									(FarmSlot != 0 || FarmScaleProducerPhases == FarmScalePhases.size()) &&
									(!FarmRecoveryWorkload || (FarmRecoveryNamesObserved[1] && FarmRecoveryNamesObserved[2]));
								std::cout << "[Qualification:Client] event=scale_complete run_id=" << FarmRunId
									<< " slot=" << FarmSlot << " nonce=" << FarmClientNonce
									<< " observed_phases=" << FarmScaleObservedPhases
									<< " producer_phases=" << FarmScaleProducerPhases
									<< " recovery_structural_observed=" << FarmRecoveryNamesObserved[1]
									<< " recovery_mixed_observed=" << FarmRecoveryNamesObserved[2]
									<< " completion_valid=" << FarmScaleCompleted
									<< " steady_ns=" << FarmTimestamp() << std::endl;
								if (!FarmScaleCompleted) Runtime->ProcessService->MarkExit(16);
							} else if (FarmScaleObservedPhases < FarmScalePhases.size() &&
								*PhaseName == FarmScalePhases[FarmScaleObservedPhases]) {
								const auto Root = Runtime->Workspace->FindFirstChild("ContentScaleRegion", false);
								const auto Objects = Root ? Root->GetDescendants().size() + 1 : std::size_t{0};
								const bool ExpectsResident = *PhaseName == "load" || *PhaseName == "resident" ||
									*PhaseName == "reload";
								if ((ExpectsResident && Objects == 512 &&
									(*PhaseName != "reload" || Root->GetObjectId() != FarmScaleFirstRoot)) ||
									(!ExpectsResident && Objects == 0)) {
									if (*PhaseName == "load") FarmScaleFirstRoot = Root->GetObjectId();
									const auto RootId = Root ? Root->GetObjectId() : ObjectId{};
									const auto Elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
										std::chrono::steady_clock::now() - *FarmScalePhaseSeen).count();
									std::cout << "[Qualification:Client] event=phase_observed run_id=" << FarmRunId
										<< " slot=" << FarmSlot << " nonce=" << FarmClientNonce
										<< " phase=" << *PhaseName << " objects=" << Objects
										<< " root_slot=" << RootId.Slot << " root_generation=" << RootId.Generation
										<< " receive_to_observed_us=" << Elapsed
										<< " steady_ns=" << FarmTimestamp() << std::endl;
									++FarmScaleObservedPhases;
								}
						} else if (*PhaseName != "calibrating" &&
								FarmScaleObservedPhases < FarmScalePhases.size() &&
								(FarmScaleObservedPhases == 0 || *PhaseName != FarmScalePhases[FarmScaleObservedPhases - 1])) {
								std::cout << "[Qualification:Client] event=phase_sequence_invalid run_id=" << FarmRunId
									<< " slot=" << FarmSlot << " nonce=" << FarmClientNonce
									<< " phase=" << *PhaseName << " observed_phases=" << FarmScaleObservedPhases << std::endl;
								Runtime->ProcessService->MarkExit(16);
							}
							if (FarmSlot == 0 && *PhaseName != "complete" &&
								FarmScaleProducerPhases < FarmScalePhases.size() &&
								*PhaseName == FarmScalePhases[FarmScaleProducerPhases] &&
								Runtime->CharacterControl->GetAttributeValue("ScaleRemoteDone") ==
									std::optional<WireValue>(WireValue(*PhaseName))) {
								auto Number = [&](std::string_view Name) {
									const auto Value = Runtime->CharacterControl->GetAttributeValue(Name);
									if (Value) {
										if (const auto *Integer = std::get_if<int>(&*Value)) return static_cast<double>(*Integer);
										if (const auto *Decimal = std::get_if<double>(&*Value)) return *Decimal;
									}
									return std::numeric_limits<double>::quiet_NaN();
								};
								const double RemoteSamples = Number("ScaleRemoteSamples");
								const double RemoteP95 = Number("ScaleRemoteP95Us");
								const double RemoteP99 = Number("ScaleRemoteP99Us");
								const double RemoteMax = Number("ScaleRemoteMaxUs");
								const double RemoteErrors = Number("ScaleRemoteErrors");
								const double RemoteTimeouts = Number("ScaleRemoteTimeouts");
								const double EventOffers = Number("ScaleEventOffers");
								const double EventAcks = Number("ScaleEventAcks");
								const double EventOutstanding = Number("ScaleEventOutstanding");
								const double EventMaxRtt = Number("ScaleEventMaxRttUs");
								const double EventMaxGap = Number("ScaleEventMaxGapUs");
								const double ActionRequests = Number("ScaleActionRequests");
								const double ActionResolutions = Number("ScaleActionResolutions");
								const double ActionEndings = Number("ScaleActionEndings");
								const double ActionMaxResult = Number("ScaleActionMaxResultUs");
								const double SubmissionFailures = Number("ScaleActionSubmissionFailures");
								const double ActionRejections = Number("ScaleActionRejections");
								const double UnexpectedEndings = Number("ScaleActionUnexpectedEndings");
								const bool MetricsMatchPhase = Runtime->CharacterControl->GetAttributeValue("ScaleMetricsPhase") ==
									std::optional<WireValue>(WireValue(*PhaseName));
								const bool ProducerHealthy = Runtime->CharacterControl->GetAttributeValue("ScaleProducerHealthy") ==
									std::optional<WireValue>(WireValue(true));
								const double PhaseEventOffers = EventOffers - FarmScalePreviousEventOffers;
								const double PhaseEventAcks = EventAcks - FarmScalePreviousEventAcks;
								const double PhaseActionRequests = ActionRequests - FarmScalePreviousActionRequests;
								const double PhaseActionResolutions = ActionResolutions - FarmScalePreviousActionResolutions;
								const double PhaseActionEndings = ActionEndings - FarmScalePreviousActionEndings;
								const bool Healthy = MetricsMatchPhase && ProducerHealthy && RemoteSamples == 100 && RemoteP95 <= 150'000 &&
									RemoteP99 <= 250'000 && RemoteMax <= 500'000 && RemoteErrors == 0 && RemoteTimeouts == 0 &&
									PhaseEventOffers > 0 && PhaseEventOffers == PhaseEventAcks && EventOutstanding == 0 &&
									EventMaxRtt <= 250'000 && EventMaxGap <= 250'000 &&
									PhaseActionRequests > 0 && PhaseActionRequests == PhaseActionResolutions &&
									PhaseActionRequests == PhaseActionEndings && ActionMaxResult <= 250'000 &&
									SubmissionFailures == FarmScalePreviousSubmissionFailures &&
									ActionRejections == FarmScalePreviousActionRejections &&
									UnexpectedEndings == FarmScalePreviousUnexpectedEndings;
								std::cout << "[Qualification:Producer] event=phase_metrics run_id=" << FarmRunId
									<< " slot=" << FarmSlot << " nonce=" << FarmClientNonce
									<< " phase=" << *PhaseName << " status=" << (Healthy ? "PASS" : "FAIL")
									<< " metrics_phase_valid=" << MetricsMatchPhase
									<< " producer_healthy=" << ProducerHealthy
									<< " remote_samples=" << RemoteSamples << " remote_p95_us=" << RemoteP95
									<< " remote_p99_us=" << RemoteP99 << " remote_max_us=" << RemoteMax
									<< " remote_errors=" << RemoteErrors << " remote_timeouts=" << RemoteTimeouts
									<< " event_offers=" << PhaseEventOffers << " event_acks=" << PhaseEventAcks
									<< " event_outstanding=" << EventOutstanding << " event_max_rtt_us=" << EventMaxRtt
									<< " event_max_gap_us=" << EventMaxGap
									<< " action_requests=" << PhaseActionRequests
									<< " action_resolutions=" << PhaseActionResolutions
									<< " action_endings=" << PhaseActionEndings
									<< " action_max_result_us=" << ActionMaxResult
									<< " submission_failures=" << SubmissionFailures - FarmScalePreviousSubmissionFailures
									<< " action_rejections=" << ActionRejections - FarmScalePreviousActionRejections
									<< " unexpected_endings=" << UnexpectedEndings - FarmScalePreviousUnexpectedEndings
									<< " steady_ns=" << FarmTimestamp() << std::endl;
								if (!Healthy) {
									const auto Native = Session->GetMetrics();
									std::cout << "[Qualification:Producer] event=action_submission_diagnostic run_id=" << FarmRunId
										<< " slot=" << FarmSlot << " phase=" << *PhaseName
										<< " attempts=" << Native.ClientActionSubmissionAttempts
										<< " no_control=" << Native.ClientActionSubmissionNoControl
										<< " suspended=" << Native.ClientActionSubmissionSuspended
										<< " invalid=" << Native.ClientActionSubmissionInvalid
										<< " pending_full=" << Native.ClientActionSubmissionPendingFull
										<< " scheduler_rejected=" << Native.ClientActionSubmissionSchedulerRejected
										<< " stale_states=" << Native.ClientCharacterStaleStatesDropped
										<< " epoch_mismatches=" << Native.ClientMaterializationEpochMismatches
										<< " expected_epoch=" << Native.ClientLastExpectedMaterializationEpoch
										<< " received_epoch=" << Native.ClientLastReceivedMaterializationEpoch
										<< " history_overflows=" << Native.ClientCharacterHistoryOverflows << std::endl;
								}
								FarmScalePreviousEventAcks = EventAcks;
								FarmScalePreviousEventOffers = EventOffers;
								FarmScalePreviousActionRequests = ActionRequests;
								FarmScalePreviousActionResolutions = ActionResolutions;
								FarmScalePreviousActionEndings = ActionEndings;
								FarmScalePreviousSubmissionFailures = SubmissionFailures;
								FarmScalePreviousActionRejections = ActionRejections;
								FarmScalePreviousUnexpectedEndings = UnexpectedEndings;
								++FarmScaleProducerPhases;
								if (!Healthy) Runtime->ProcessService->MarkExit(17);
							}
						}
					}
				}
				if (SessionSmoke && SmokeProbe.Completed(*Runtime, *Session, Headless))
					Runtime->ProcessService->MarkExit(0);
			}
			const auto FrameCompleted = std::chrono::steady_clock::now();
			// Bounded, test-only trace. No world/property/credential values are logged.
			if (SessionSmoke && ProfileFrames < 4096) {
				const auto Metrics = Session ? Session->GetMetrics() : network::GameSessionMetrics{};
				const auto &Current = Metrics.ClientReplica;
				const auto &Previous = PreviousMetrics.ClientReplica;
				const auto Render = Runtime->RenderPublishing.GetLastProfile();
				std::cout << "[Runtime:PlayerFrame] "
					<< std::chrono::duration_cast<std::chrono::microseconds>(
						std::chrono::system_clock::now().time_since_epoch()).count() << ',' << ++ProfileFrames << ','
					<< Nanoseconds(FrameStarted - PreviousFrameStarted) << ','
					<< Nanoseconds(EventServiceStarted - PreviousEventService) << ','
					<< Nanoseconds(EventServiceStarted - FrameStarted) << ','
					<< Nanoseconds(SessionStarted - EngineStarted) << ','
					<< Nanoseconds(FrameCompleted - SessionStarted) << ','
					<< Metrics.ClientStructuralBytesReceived - PreviousMetrics.ClientStructuralBytesReceived << ','
					<< Current.FramesApplied - Previous.FramesApplied << ','
					<< Current.OperationsApplied - Previous.OperationsApplied << ','
					<< Current.CandidateCopyNanoseconds - Previous.CandidateCopyNanoseconds << ','
					<< Current.SemanticValidationNanoseconds - Previous.SemanticValidationNanoseconds << ','
					<< Current.ValidationLoadNanoseconds - Previous.ValidationLoadNanoseconds << ','
					<< Current.ValidationLoad.ValidationNanoseconds - Previous.ValidationLoad.ValidationNanoseconds << ','
					<< Current.ValidationLoad.ConstructionNanoseconds - Previous.ValidationLoad.ConstructionNanoseconds << ','
					<< Current.ValidationLoad.ParentingNanoseconds - Previous.ValidationLoad.ParentingNanoseconds << ','
					<< Current.ValidationLoad.PropertiesNanoseconds - Previous.ValidationLoad.PropertiesNanoseconds << ','
					<< Current.LiveApplyNanoseconds - Previous.LiveApplyNanoseconds << ','
					<< Metrics.ClientStructuralApplyNanoseconds - PreviousMetrics.ClientStructuralApplyNanoseconds << ','
					<< Metrics.ClientStructuralDecodeNanoseconds - PreviousMetrics.ClientStructuralDecodeNanoseconds << ','
					<< Render.FinalStateExtractionNanoseconds << ',' << Render.PublicationConstructionNanoseconds << ','
					<< Runtime->RenderPublishing.GetPublishedObjectCount() << ','
					<< Metrics.ClientCharacterMessagesHandled - PreviousMetrics.ClientCharacterMessagesHandled << ','
					<< Metrics.ClientRemoteMessagesHandled - PreviousMetrics.ClientRemoteMessagesHandled << ','
					<< Metrics.ClientCharacterMaximumServiceGapNanoseconds << ','
					<< Metrics.ClientRemoteMaximumServiceGapNanoseconds << '\n';
				PreviousMetrics = Metrics;
			}
			PreviousFrameStarted = FrameStarted;
			PreviousEventService = EventServiceStarted;
			if (MaximumFrames > 0 && ++Frames >= MaximumFrames) {
				int ExitCode = SessionSmoke ? 8 : 0;
				if (FarmEnabled && !FarmReady) ExitCode = 14;
				if (FarmScaleWorkload && !FarmScaleCompleted) ExitCode = 15;
				if (SessionSmoke && !ClientText.empty()) {
					if (!Runtime->Players->GetLocalPlayer())
						ExitCode = 10;
					else if (!Runtime->Players->GetLocalPlayer().value()->GetCharacter())
						ExitCode = 11;
					else if (auto Value = Runtime->CharacterControl->GetAttributeValue("SessionSmokeStep"))
						if (const auto *Step = std::get_if<int>(&*Value))
							ExitCode = 20 + *Step;
						else if (const auto *Step = std::get_if<double>(&*Value))
							ExitCode = 20 + static_cast<int>(*Step);
						else
							ExitCode = 13;
					else
						ExitCode = 12;
					if (ExitCode != 0)
						if (const auto LocalPlayer = Runtime->Players->GetLocalPlayer();
							LocalPlayer && (*LocalPlayer)->GetCharacter()) {
							const auto Position = (*LocalPlayer)->GetCharacter().value()->GetPosition();
							std::cerr << "[Package:Session] client proof stopped at Character position " << Position.x
									  << ", " << Position.y << ", " << Position.z << " with CameraType "
									  << static_cast<int>(Runtime->Workspace->GetCurrentCamera()->GetCameraType())
									  << '\n';
						}
				}
				Runtime->ProcessService->MarkExit(ExitCode);
			}
			if (!ClientText.empty()) {
				NetworkFrameDeadline += std::chrono::microseconds(16'667);
				const auto Now = std::chrono::steady_clock::now();
#if defined(GARGANTUAN_WORK_TRACE)
				TraceFrame.SetDeadline(NetworkFrameDeadline, Now);
				runtime_detail::WorkScope Pacing(runtime_detail::WorkPhase::HostFramePacing);
#endif
				if (NetworkFrameDeadline > Now)
					std::this_thread::sleep_until(NetworkFrameDeadline);
				else if (Now - NetworkFrameDeadline > std::chrono::milliseconds(250))
					NetworkFrameDeadline = Now;
			}
		}
		if (PublicationEvidence) PublicationEvidence->Dump();
		int ExitCode = Runtime->ProcessService->ExitCode;
		if (PublicationEvidence && !PublicationEvidence->Valid()) ExitCode = 17;
		if (PublicationEvidence)
			std::cout << "[Qualification:Publication] event=evidence_result run_id=" << FarmRunId
				<< " slot=" << FarmSlot << " file=publication-service-" << FarmSlot << ".bin"
				<< " records=" << PublicationEvidence->Count()
				<< " bytes=" << PublicationEvidence->BytesWritten()
				<< " overflow=" << PublicationEvidence->Overflowed()
				<< " decode_failures=" << PublicationEvidence->Failures()
				<< " valid=" << PublicationEvidence->Valid() << '\n';
		if (SessionSmoke) {
			if (const auto Value = Runtime->CharacterControl->GetAttributeValue("RemoteFunctionMetrics"))
				if (const auto *MetricsText = std::get_if<std::string>(&*Value)) std::cout << *MetricsText << '\n';
			if (const auto Value = Runtime->CharacterControl->GetAttributeValue("OfficialHostTimeline"))
				if (const auto *TimelineText = std::get_if<std::string>(&*Value)) std::cout << *TimelineText << '\n';
		}
		host::detail::FarmLifecycleEvidence Lifecycle;
		if (Session) {
			const auto Metrics = Session->GetMetrics();
			LOG_INFO(
				App,
				"[Network:Session] role=%s accepted=%llu ready=%llu playersCreated=%llu playersRemoved=%llu "
				"controlBindings=%llu controlRevocations=%llu actionsPresented=%llu actionStops=%llu",
				"client",
				static_cast<unsigned long long>(Metrics.AcceptedPeers),
				static_cast<unsigned long long>(Metrics.ReadyPeers),
				static_cast<unsigned long long>(Metrics.PlayersCreated),
				static_cast<unsigned long long>(Metrics.PlayersRemoved),
				static_cast<unsigned long long>(Metrics.CharacterControlBindings),
				static_cast<unsigned long long>(Metrics.CharacterControlRevocations),
				static_cast<unsigned long long>(Metrics.ActionsPresented),
				static_cast<unsigned long long>(Metrics.ActionPresentationStops)
			);
			Session->Stop();
			if (FarmScaleWorkload) {
#if defined(GARGANTUAN_WITH_GNS)
				const auto Final = FarmNativeTransport && FarmConnection
					? network::detail::ReliableServiceFeedbackAccess::Observe(*FarmNativeTransport, *FarmConnection)
					: std::optional<network::detail::ReliableServiceFeedback>{};
				if (!Final || Final->State != network::ConnectionState::Closed || !Final->CountersValid) {
					ExitCode = 20;
				} else {
					std::cout << "[Qualification:OrdinaryFIFO] event=client contract=HYBRID_F1_V1 run=" << FarmRunId
						<< " slot=" << FarmSlot << " nonce=" << FarmClientNonce
						<< " connection=" << FarmConnection->Slot << ':' << FarmConnection->Generation
						<< " registered=" << Final->QualifiedOrdinaryRegisteredMessages
						<< " completed=" << Final->QualifiedOrdinaryCompletedMessages
						<< " pending=" << Final->QualifiedOrdinaryPendingMessages
						<< " max_latency_us=" << Final->QualifiedOrdinaryMaximumLatencyMicroseconds
						<< " ever_failed=" << Final->QualifiedOrdinaryEverFailed
						<< " last_failed=" << Final->QualifiedOrdinaryLastCompletedFailed
						<< " active_failed=" << Final->QualifiedOrdinaryActiveDeadlineFailed
						<< " invalid=" << Final->QualifiedOrdinaryEvidenceInvalid
						<< " queued_failed=" << (Session->GetMetrics().QualifiedOrdinaryQueueFailures != 0) << '\n';
					if (!network::detail::ReliableServiceFeedbackAccess::Release(*FarmNativeTransport, *FarmConnection))
						ExitCode = 20;
				}
#endif
			}
			if (FarmScaleWorkload) Lifecycle.ObserveSession(*Session);
		}
		Session.reset();
		Runtime->Destroy();
		if (FarmScaleWorkload) {
			Lifecycle.ObserveContent(Runtime->Content.get());
			Lifecycle.Write(std::cout, FarmRunId, "client", FarmSlot, FarmClientNonce);
			if (!Lifecycle.Valid()) ExitCode = 18;
		}
		Runtime.reset();
		Renderer.reset();
#if defined(GARGANTUAN_WORK_TRACE)
		WorkTrace.Write();
#endif
		ReportFarmResult(ExitCode, PublicationEvidence && !PublicationEvidence->Valid() ? "publication_evidence_invalid" :
			FarmScaleWorkload ? (FarmScaleCompleted ? "scale_complete" : "scale_incomplete") :
			(FarmReady ? "completed" : "not_ready"));
		return ExitCode;
	} catch (const std::exception &Error) {
		std::cerr << "GargantuanPlayer stopped because packaged runtime startup failed: " << Error.what() << "\n";
		if (Session) Session->Stop();
		Session.reset();
		if (Runtime) Runtime->Destroy();
		Runtime.reset();
		Renderer.reset();
		ReportFarmResult(7, FarmReady ? "runtime_failure" : "not_ready");
		return 7;
	}
}
