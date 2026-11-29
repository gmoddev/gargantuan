#include "host/server/ServerHost.hpp"
#include "gargantuan/runtime/SimulationTimeline.hpp"
#include "runtime/WorldWriter.hpp"
#include "packaging/ApplicationTemplate.hpp"
#include "gargantuan/services/WorldSaveService.hpp"
#include "gargantuan/persistence/PersistenceRuntime.hpp"
#include "host/server/PhysicalScaleQualification.hpp"
#include "host/server/FarmAdmissionEvidence.hpp"
#include "host/common/FarmPublicationEvidence.hpp"
#include "gargantuan/network/TerrainSession.hpp"
#include "host/server/FarmF1Evidence.hpp"
#include "host/server/FarmD03FirstFault.hpp"
#include "host/common/FarmServerTickEvidence.hpp"
#include "host/common/FarmLifecycleEvidence.hpp"

#include "host/common/PackagedHost.hpp"
#include "gargantuan/Engine.hpp"
#include "gargantuan/Log.hpp"
#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/filesystem/Paths.hpp"
#include "gargantuan/network/GameSession.hpp"
#include "gargantuan/packaging/PackageBuilder.hpp"
#include "gargantuan/render/Renderer.hpp"
#include "runtime/RuntimeWorkTrace.hpp"

#include <argparse/argparse.hpp>
#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_set>
#include <variant>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#endif

#if defined(GARGANTUAN_WITH_GNS)
#include "gargantuan/network/GameNetworkingSocketsTransport.hpp"
#include "network/FarmCaptureEndpointAccess.hpp"
#include "host/common/TransportServiceSmoke.hpp"
#include "host/common/FarmClockCalibration.hpp"
#include "host/server/FarmServiceTimingEvidence.hpp"
#endif
#if defined(GARGANTUAN_WITH_NODE_CONTENT)
#include "host/server/NodeContentProvider.hpp"
#endif
#if defined(GARGANTUAN_WITH_NODE_PERSISTENCE)
#include "host/server/NodePersistenceProvider.hpp"
#endif
#include "gargantuan/persistence/LocalPersistenceProvider.hpp"

namespace gargantuan::host {
	std::uint32_t GetManagedHostLifecycleContractVersion() noexcept {
		return ManagedHostLifecycleContractVersion;
	}
	namespace {
		struct FarmExecutionFaultContext {
			detail::FarmD03FirstFault *Evidence = nullptr;
#if defined(GARGANTUAN_WITH_GNS)
			detail::FarmServiceTimingEvidence *Timing = nullptr;
#endif
			static bool Persist(void *Context, const network::detail::PooledServiceRecord &Value) noexcept {
				auto &Self = *static_cast<FarmExecutionFaultContext *>(Context);
#if defined(GARGANTUAN_WITH_GNS)
				if (Self.Timing) Self.Timing->Freeze(Value.NowMicroseconds);
				const auto Clock = detail::FarmServiceTimingEvidence::Clock::Capture();
				Self.Evidence->SetClock({Clock.Process, Clock.Thread, Clock.SteadyNs,
					Clock.QpcBefore, Clock.QpcAfter, Clock.Frequency, Clock.Valid});
#endif
				return Self.Evidence->Persist(Value);
			}
		};
#if defined(GARGANTUAN_WITH_GNS)
		// Only constructed by the trusted bounded session-smoke mode. This observes
		// ordinary sends unchanged; it has no queue, scheduling or authority policy.
		class SessionSmokeTransport final : public network::IGameTransport {
			std::shared_ptr<network::IGameTransport> Delegate;
			std::uint32_t ApplicationTraces = 0;
			std::uint32_t StructuralTraces = 0;
			bool EnableReliableServiceFeedback() override { return network::detail::ReliableServiceFeedbackAccess::Enable(*Delegate); }
			bool ReleaseReliableServiceFeedback(network::ConnectionId Id) override { return network::detail::ReliableServiceFeedbackAccess::Release(*Delegate, Id); }
			std::optional<network::detail::ReliableServiceFeedback> ReadReliableServiceFeedback(network::ConnectionId Id) const override {
				return network::detail::ReliableServiceFeedbackAccess::Observe(*Delegate, Id);
			}
			bool SetOrdinaryServicePolicy(network::ConnectionId Id, std::shared_ptr<network::detail::OrdinaryServicePolicy> Policy) override {
				return network::detail::ReliableServiceFeedbackAccess::DeclareOrdinaryPolicy(*Delegate, Id, std::move(Policy));
			}
		  public:
			explicit SessionSmokeTransport(std::shared_ptr<network::IGameTransport> Value) : Delegate(std::move(Value)) {}
			network::TransportOperationResult Start(const network::TransportStartConfiguration &Value) override { return Delegate->Start(Value); }
			network::TransportOperationResult Stop(network::DisconnectInfo Value) override { return Delegate->Stop(std::move(Value)); }
			network::TransportOperationResult Disconnect(network::ConnectionId Connection, network::DisconnectInfo Value) override { return Delegate->Disconnect(Connection, std::move(Value)); }
			std::size_t PollEvents(std::span<network::TransportEvent> Output) override { return Delegate->PollEvents(Output); }
			std::optional<std::size_t> GetAvailableDatagramBytes(network::ConnectionId Connection) const override { return Delegate->GetAvailableDatagramBytes(Connection); }
			std::optional<network::NetworkStatistics> GetStatistics(network::ConnectionId Connection) const override { return Delegate->GetStatistics(Connection); }
			std::optional<network::TransportServerPublicKey> LocalServerPublicKey() const override { return Delegate->LocalServerPublicKey(); }
			std::optional<network::TransportServerPublicKey> AuthenticatedServerPublicKey(network::ConnectionId Connection) const override {
				return Delegate->AuthenticatedServerPublicKey(Connection);
			}
			network::TransportOperationResult Send(const network::NetworkMessageIntent &Message) override {
				const bool Structural = Message.Traffic() == network::TrafficClass::StructuralReplication;
				const bool Application = Message.Traffic() == network::TrafficClass::ReliableApplication;
				auto &Count = Structural ? StructuralTraces : ApplicationTraces;
				if ((!Structural && !Application) || Count >= 256) return Delegate->Send(Message);
				++Count;
				const auto Before = Delegate->GetStatistics(Message.Destination());
				const auto Result = Delegate->Send(Message);
				std::cout << "[Content:TransportSend] monotonic_us="
					<< std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()
					<< " structural=" << Structural << " bytes=" << Message.Payload().size()
					<< " queued_reliable_before=" << (Before && Before->QueuedReliableBytes ? *Before->QueuedReliableBytes : 0)
					<< " accepted=" << Result.Succeeded() << '\n';
				return Result;
			}
		};
#endif
		volatile std::sig_atomic_t StopRequested = 0;

		void RequestStop(int) {
			StopRequested = 1;
		}

		class SignalLifetime final {
		  public:
			SignalLifetime() {
				StopRequested = 0;
				PreviousInterrupt = std::signal(SIGINT, RequestStop);
				PreviousTerminate = std::signal(SIGTERM, RequestStop);
			}

			~SignalLifetime() {
				std::signal(SIGINT, PreviousInterrupt);
				std::signal(SIGTERM, PreviousTerminate);
			}

		  private:
			using Handler = void (*)(int);
			Handler PreviousInterrupt = SIG_DFL;
			Handler PreviousTerminate = SIG_DFL;
		};

		// The farm runner signals this only after its result has already failed.
		// Checking the event does not touch disk or alter transport state.
		class FarmDiagnosticStop final {
		  public:
			explicit FarmDiagnosticStop(std::string_view Name) {
				if (Name.empty()) return;
#if defined(_WIN32)
				const std::wstring WideName(Name.begin(), Name.end());
				Event = OpenEventW(SYNCHRONIZE, FALSE, WideName.c_str());
				if (!Event) throw std::runtime_error("farm diagnostic stop event is unavailable");
#else
				throw std::runtime_error("farm diagnostic stop event requires Windows");
#endif
			}
			~FarmDiagnosticStop() {
#if defined(_WIN32)
				if (Event) CloseHandle(Event);
#endif
			}
			FarmDiagnosticStop(const FarmDiagnosticStop &) = delete;
			FarmDiagnosticStop &operator=(const FarmDiagnosticStop &) = delete;
			bool Requested() const noexcept {
#if defined(_WIN32)
				return Event && WaitForSingleObject(Event, 0) == WAIT_OBJECT_0;
#else
				return false;
#endif
			}
		  private:
#if defined(_WIN32)
			HANDLE Event = nullptr;
#endif
		};

		bool IsPlayerOnlyArgument(std::string_view Argument) {
			return Argument.starts_with("--connect") || Argument.starts_with("--window") ||
				Argument.starts_with("--renderer") || Argument == "--headless";
		}

		bool IsContentArgument(std::string_view Argument) { return Argument.starts_with("--content-"); }

		std::optional<ContentResidencyMode> ParseContentResidencyMode(std::string_view Value) {
			if (Value == "fully-resident") return ContentResidencyMode::FullyResident;
			if (Value == "on-demand") return ContentResidencyMode::OnDemand;
			return std::nullopt;
		}

		std::string_view ContentResidencyName(ContentResidencyMode Mode) {
			return Mode == ContentResidencyMode::FullyResident ? "fully-resident" : "on-demand";
		}

		std::string GetSemanticDigest(std::shared_ptr<Instance> Root) {
			auto Encoded = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, Root);
			if (Encoded.empty()) throw std::runtime_error("streamed content could not be serialized for semantic validation");
			return AssetContentId::Hash(std::span(
				reinterpret_cast<const std::uint8_t *>(Encoded.data()), Encoded.size()
			)).ToString();
		}
	}

	int RunDedicatedServer(
		int ArgumentCount,
		char *Arguments[],
		ServerHostConfiguration HostConfiguration
	) {
		const auto ManagedStarted = std::chrono::steady_clock::now();
		const bool Managed = static_cast<bool>(HostConfiguration.ManagedLifecycle);
		const auto ManagedDeadline = ManagedStarted + HostConfiguration.ManagedStartupTimeout;
		if (Managed != static_cast<bool>(HostConfiguration.AdmissionProvider) ||
			(Managed && (HostConfiguration.ManagedStartupTimeout <= std::chrono::milliseconds::zero() ||
				HostConfiguration.ManagedStartupTimeout > std::chrono::milliseconds{6'000}))) {
			std::cerr << "[Runtime:ManagedServer] Invalid trusted lifecycle configuration.\n";
			return 2;
		}
		argparse::ArgumentParser Program("GargantuanServer");
		Program.add_description("Gargantuan authoritative headless packaged server");
		Program.add_argument("--bind").default_value(std::string()).help("host:port for the authoritative game server");
		Program.add_argument("--expected-manifest-sha256").default_value(std::string())
			.help("out-of-band expected SHA-256 of the exact package manifest");
		Program.add_argument("--require-package-publisher").flag()
			.help("require a package signed by an independently enrolled publisher");
		Program.add_argument("--startup-smoke").flag().help("exit after a bounded authoritative startup smoke");
		Program.add_argument("--session-smoke").flag().help("require a bounded packaged game-session acceptance proof");
		Program.add_argument("--max-ticks").scan<'i', int>().default_value(0).help("bounded test-only server tick count");
		Program.add_argument("--farm-run-id").default_value(std::string()).help("bounded qualification run identity");
		Program.add_argument("--farm-diagnostic-stop-event").default_value(std::string())
			.help("run-owned Windows event for sealing failed farm diagnostics");
		Program.add_argument("--farm-peers").scan<'i', int>().default_value(0).help("expected actual GameSession clients (1-32)");
		Program.add_argument("--farm-scale-workload").flag().help("run the bounded 32-client qualified scale matrix");
		Program.add_argument("--farm-recovery-workload").flag().help("run bounded post-reload overload and recovery cases");
		Program.add_argument("--farm-admission-evidence").default_value(std::string())
			.help("fixed new role-local fairness evidence file for the 32-client scale run");
		Program.add_argument("--farm-publication-evidence").default_value(std::string())
			.help("fixed new role-local Character publication evidence file for the scale run");
		Program.add_argument("--reliable-rate").scan<'u', std::uint64_t>().default_value(std::uint64_t{0})
			.help("trusted per-connection application byte reservation per second; requires aggregate rate and peers");
		Program.add_argument("--reliable-mode").default_value(std::string("FULL_RESERVATION"))
			.help("trusted service mode: FULL_RESERVATION, non-real-time POOLED_SERVICE, or POOLED_SERVICE_LEGACY_V1");
		Program.add_argument("--reliable-aggregate-rate").scan<'u', std::uint64_t>().default_value(std::uint64_t{0})
			.help("trusted application egress reservation for this Server process, bytes/second");
		Program.add_argument("--reliable-peers").scan<'u', std::uint32_t>().default_value(std::uint32_t{0})
			.help("maximum connections funded by the reliable deployment profile");
		Program.add_argument("--reliable-require-latency-compatible").flag()
			.help("reject numerically unqualified profiles; actual path qualification is still required");
		Program.add_argument("--content-provider")
			.default_value(std::string("local"))
			.help("trusted content origin: local (default) or node");
		Program.add_argument("--content-residency")
			.default_value(std::string("fully-resident"))
			.help("content residency policy: fully-resident or on-demand");
		Program.add_argument("--streaming-diagnostics").flag()
			.help("enable bounded native streaming timing/inspection; no content-demand authority");
		Program.add_argument("--content-node-endpoint")
			.default_value(std::string())
			.help("TLS ContentStreaming endpoint used only in Node mode");
		Program.add_argument("--content-node-root-ca")
			.default_value(std::string())
			.help("trusted root certificate file used only in Node mode");
		Program.add_argument("--content-node-token-env")
			.default_value(std::string())
			.help("environment-variable name containing the Node workload token");
		Program.add_argument("--persistence-provider").default_value(std::string("disabled"))
			.help("server persistence: disabled (default), memory, sqlite (development), or node");
		Program.add_argument("--persistence-local-db").default_value(std::string())
			.help("trusted local development database path used in sqlite mode");
		Program.add_argument("--persistence-node-endpoint").default_value(std::string())
			.help("TLS DataStore endpoint used in node mode");
		Program.add_argument("--persistence-node-root-ca").default_value(std::string())
			.help("trusted root certificate file for Node DataStore");
		Program.add_argument("--persistence-node-token-file").default_value(std::string())
			.help("trusted file holding the tenant-bound Node DataStore workload credential");
		Program.add_argument("--content-lifecycle-smoke")
			.default_value(std::string())
			.help("test-only trusted content key for official load/evict/reload validation");
		Program.add_argument("--content-churn-cycles").scan<'i', int>().default_value(0)
			.help("test-only bounded repeated lifecycle smoke cycles (1-10000)");
		Program.add_argument("--content-stop-in-flight-smoke")
			.default_value(std::string())
			.help("test-only trusted content key for official shutdown cancellation validation");
		Program.add_argument("--allow-insecure-development-network")
			.flag()
			.help("allow DevelopmentLocal networking beyond loopback; authentication is not provided");

		for (int Index = 1; Index < ArgumentCount; ++Index)
			if (IsPlayerOnlyArgument(Arguments[Index])) {
				std::cerr << "GargantuanServer does not accept graphical or client options; use GargantuanPlayer.\n";
				return 2;
			}
		try {
			Program.parse_args(ArgumentCount, Arguments);
		} catch (const std::exception &) {
			std::cerr << "GargantuanServer arguments are invalid.\n";
			return 2;
		}

		const bool HasReliableArgument = Program.is_used("--reliable-rate") || Program.is_used("--reliable-aggregate-rate") ||
			Program.is_used("--reliable-peers") || Program.is_used("--reliable-require-latency-compatible") || Program.is_used("--reliable-mode");
		if (HasReliableArgument) {
			const auto Mode = Program.get<std::string>("--reliable-mode");
			if (Mode == "POOLED_SERVICE" || Mode == "POOLED_SERVICE_LEGACY_V1") {
				if (HostConfiguration.ReliableService || Program.is_used("--reliable-rate") ||
					Program.is_used("--reliable-aggregate-rate") || Program.is_used("--reliable-peers")) {
					std::cerr << "[Network:ServiceProfile] POOLED_SERVICE selects the fixed Option C candidate; full-reservation overrides are invalid.\n";
					return 2;
				}
				HostConfiguration.ReliableService = Mode == "POOLED_SERVICE" ? network::ReliableServiceProfile::PooledServiceNonRealtime() :
					network::ReliableServiceProfile::PooledService(false);
			} else {
			if (Mode != "FULL_RESERVATION") {
				std::cerr << "[Network:ServiceProfile] Unknown reliable service mode.\n"; return 2;
			}
			if (HostConfiguration.ReliableService || !Program.is_used("--reliable-rate") ||
				!Program.is_used("--reliable-aggregate-rate") || !Program.is_used("--reliable-peers")) {
				std::cerr << "[Network:ServiceProfile] Supply rate, aggregate rate and peers together; do not override an injected profile.\n";
				return 2;
			}
			network::ReliableServiceProfile Profile;
			Profile.ConnectionRate = Program.get<std::uint64_t>("--reliable-rate");
			Profile.AggregateRate = Program.get<std::uint64_t>("--reliable-aggregate-rate");
			Profile.MaximumConnections = Program.get<std::uint32_t>("--reliable-peers");
			if (Profile.ConnectionRate > static_cast<std::uint64_t>(std::numeric_limits<int>::max()) / 2 ||
				Profile.MaximumConnections > network::MaximumGameSessionPeers) {
				std::cerr << "[Network:ServiceProfile] Rate plus backend headroom or peer count exceeds the native envelope.\n";
				return 2;
			}
			Profile.BackendRate = 2 * Profile.ConnectionRate;
			Profile.GlobalBacklog = Profile.GlobalBurst + 2 * Profile.GameplayBurst * Profile.MaximumConnections;
			Profile.RequireLatencyCompatibility = Program.is_used("--reliable-require-latency-compatible");
			HostConfiguration.ReliableService = Profile;
			}
		}
		if (HostConfiguration.ReliableService) {
			const auto &Profile = *HostConfiguration.ReliableService;
			if (!Profile.IsValid() || Profile.MaximumConnections > network::MaximumGameSessionPeers) {
				std::cerr << "[Network:ServiceProfile] Invalid: " << Profile.ValidationError() << " (session peer maximum 512).\n";
				return 2;
			}
			if (Profile.IsPooled()) {
				std::cout << "[Network:ServiceProfile] Mode=POOLED_SERVICE N=" << Profile.MaximumConnections
					<< " BackendCap=" << Profile.Pooled.BackendCap << " StructuralPool=" << Profile.Pooled.StructuralPool
					<< " PeerDrainFloor=" << Profile.Pooled.PeerDrainFloor << " Grants=" << Profile.Pooled.MaximumDrainGrants
					<< " Class=" << (Profile.HasDiagnosticPerformance() ? "non-real-time-correctness" : "capacity-compatible-path-unqualified") << '\n';
			} else std::cout << "[Network:ServiceProfile] Mode=FULL_RESERVATION R=" << Profile.ConnectionRate << " A=" << Profile.AggregateRate
				<< " N=" << Profile.MaximumConnections << " BackendRate=" << Profile.BackendRate
				<< " StructuralPermille=" << Profile.StructuralPermille << " PeerBurst=" << Profile.PeerBurst
				<< " GlobalBurst=" << Profile.GlobalBurst << " GameplayBurst=" << Profile.GameplayBurst
				<< " PeerBacklog=" << Profile.PeerBacklog << " GlobalBacklog=" << Profile.GlobalBacklog
				<< " Class=" << (Profile.IsLatencyCompatible() ? "capacity-compatible-path-unqualified" : "unqualified-low-capacity") << '\n';
		} else {
			std::cout << "[Network:ServiceProfile] Class=unqualified-legacy No byte-admission profile supplied\n";
		}
		bool HasContentArgument = false;
		for (int Index = 1; Index < ArgumentCount; ++Index)
			HasContentArgument = HasContentArgument || IsContentArgument(Arguments[Index]);
		if (HasContentArgument && !std::holds_alternative<LocalServerContentConfiguration>(HostConfiguration.Content)) {
			std::cerr << "GargantuanServer content arguments conflict with injected trusted host configuration.\n";
			return 2;
		}
		const auto Residency = ParseContentResidencyMode(Program.get<std::string>("--content-residency"));
		const auto ProviderName = Program.get<std::string>("--content-provider");
		const auto NodeEndpoint = Program.get<std::string>("--content-node-endpoint");
		const auto NodeRootCertificate = Program.get<std::string>("--content-node-root-ca");
		const auto NodeTokenEnvironment = Program.get<std::string>("--content-node-token-env");
		const auto ContentLifecycleKey = Program.get<std::string>("--content-lifecycle-smoke");
		const auto ContentChurnCycles = Program.get<int>("--content-churn-cycles");
		const auto StopInFlightKey = Program.get<std::string>("--content-stop-in-flight-smoke");
		const bool HasNodeOption = !NodeEndpoint.empty() || !NodeRootCertificate.empty() || !NodeTokenEnvironment.empty();
		if (ProviderName == "node" && NodeEndpoint.empty()) {
			std::cerr << "GargantuanServer Node content provider requires --content-node-endpoint.\n";
			return 2;
		}
		if (ProviderName == "node" && NodeRootCertificate.empty()) {
			std::cerr << "GargantuanServer Node content provider requires --content-node-root-ca.\n";
			return 2;
		}
		if (ProviderName == "node" && NodeTokenEnvironment.empty()) {
			std::cerr << "GargantuanServer Node content provider requires --content-node-token-env.\n";
			return 2;
		}
		if (ProviderName == "node" && !ParseEndpoint(NodeEndpoint)) {
			std::cerr << "GargantuanServer Node content endpoint is invalid.\n";
			return 2;
		}
		if (ProviderName == "local" && HasNodeOption) {
			std::cerr << "GargantuanServer Node content options require --content-provider node.\n";
			return 2;
		}
		if (!Residency || (ProviderName != "local" && ProviderName != "node") ||
			ContentChurnCycles < 0 || ContentChurnCycles > 10000 ||
			(ContentChurnCycles != 0 && (ContentLifecycleKey.empty() || *Residency != ContentResidencyMode::OnDemand)) ||
			(!ContentLifecycleKey.empty() && !StopInFlightKey.empty()) ||
			(!ContentLifecycleKey.empty() && !IsValidPackageContentKey(ContentLifecycleKey)) ||
			(!StopInFlightKey.empty() && !IsValidPackageContentKey(StopInFlightKey))) {
			std::cerr << "GargantuanServer content provider arguments are invalid.\n";
			return 2;
		}
		if (HasContentArgument) {
			if (ProviderName == "local") {
				HostConfiguration.Content = LocalServerContentConfiguration{.Mode = *Residency};
			} else {
#if defined(GARGANTUAN_WITH_NODE_CONTENT)
				HostConfiguration.Content = NodeServerContentConfiguration{
					.Endpoint = NodeEndpoint,
					.RootCertificateFile = NodeRootCertificate,
					.WorkloadTokenEnvironment = NodeTokenEnvironment,
					.Mode = *Residency,
				};
#else
				std::cerr << "GargantuanServer was built without Node content provider support.\n";
				return 2;
#endif
			}
		}

		const auto PersistenceMode = Program.get<std::string>("--persistence-provider");
		const auto PersistenceLocal = Program.get<std::string>("--persistence-local-db");
		const auto PersistenceEndpoint = Program.get<std::string>("--persistence-node-endpoint");
		const auto PersistenceCertificate = Program.get<std::string>("--persistence-node-root-ca");
		const auto PersistenceToken = Program.get<std::string>("--persistence-node-token-file");
		const bool HasPersistenceNodeOptions =
			!PersistenceEndpoint.empty() || !PersistenceCertificate.empty() || !PersistenceToken.empty();
		if ((PersistenceMode != "disabled" && PersistenceMode != "memory" && PersistenceMode != "sqlite" &&
			PersistenceMode != "node") || (PersistenceMode == "sqlite") != (!PersistenceLocal.empty()) ||
			(PersistenceMode == "node" ? !ParseEndpoint(PersistenceEndpoint) || PersistenceCertificate.empty() ||
				PersistenceToken.empty() : HasPersistenceNodeOptions) ||
			(HostConfiguration.Persistence && Program.is_used("--persistence-provider"))) {
			std::cerr << "GargantuanServer persistence provider arguments are invalid.\n";
			return 2;
		}
		if (PersistenceMode == "sqlite" && !SupportsDurableLocalPersistence()) {
			std::cerr << "GargantuanServer was built without durable local persistence support.\n";
			return 2;
		}
#if !defined(GARGANTUAN_WITH_NODE_PERSISTENCE)
		if (PersistenceMode == "node") {
			std::cerr << "GargantuanServer was built without Node persistence support.\n";
			return 2;
		}
#endif

		const auto BindText = Program.get<std::string>("--bind");
		const auto BindEndpoint = BindText.empty() ? std::nullopt : ParseEndpoint(BindText);
		const bool StartupSmoke = Program.is_used("--startup-smoke");
		const bool SessionSmoke = Program.is_used("--session-smoke");
		const auto FarmRunId = Program.get<std::string>("--farm-run-id");
		const auto FarmDiagnosticStopEvent = Program.get<std::string>("--farm-diagnostic-stop-event");
		const auto FarmPeers = Program.get<int>("--farm-peers");
		const bool FarmScaleWorkload = Program.is_used("--farm-scale-workload");
		const bool FarmRecoveryWorkload = Program.is_used("--farm-recovery-workload");
		const auto FarmAdmissionEvidencePath = Program.get<std::string>("--farm-admission-evidence");
		const auto FarmPublicationEvidencePath = Program.get<std::string>("--farm-publication-evidence");
		const bool FarmMode = !FarmRunId.empty() || !FarmDiagnosticStopEvent.empty() || FarmPeers != 0 ||
			FarmScaleWorkload || FarmRecoveryWorkload ||
			!FarmAdmissionEvidencePath.empty() || !FarmPublicationEvidencePath.empty();
#if defined(GARGANTUAN_WITH_GNS)
		const char *NativeEgressSetting = std::getenv("GARGANTUAN_NATIVE_EGRESS_EXPERIMENT");
		const std::string_view NativeEgressValue = NativeEgressSetting ? NativeEgressSetting : "0";
		const bool NonRealtimeService = HostConfiguration.ReliableService && HostConfiguration.ReliableService->HasDiagnosticPerformance();
		const bool EnableNativeEgressWorker = NonRealtimeService || NativeEgressValue == "1";
		if ((NativeEgressValue != "0" && NativeEgressValue != "1") ||
			(!NonRealtimeService && EnableNativeEgressWorker && (!FarmScaleWorkload || !HostConfiguration.ReliableService ||
				!HostConfiguration.ReliableService->IsPooled()))) {
			std::cerr << "[Network:NativeEgress] Experimental worker requires a bounded pooled farm run and setting 1.\n";
			return 2;
		}
#endif
		const auto ValidFarmRunId = std::all_of(FarmRunId.begin(), FarmRunId.end(), [](char Value) {
			return (Value >= 'A' && Value <= 'Z') || (Value >= 'a' && Value <= 'z') ||
				(Value >= '0' && Value <= '9') || Value == '-';
		});
		if (FarmMode && (FarmRunId.empty() || FarmRunId.size() > 64 || !ValidFarmRunId ||
			FarmPeers < 1 || FarmPeers > 32 || Program.get<int>("--max-ticks") <= 0 ||
			!BindEndpoint || SessionSmoke || StartupSmoke ||
			(FarmScaleWorkload != !FarmAdmissionEvidencePath.empty()) ||
			(FarmScaleWorkload != !FarmPublicationEvidencePath.empty()) ||
			(!FarmDiagnosticStopEvent.empty() &&
				(!FarmScaleWorkload || FarmDiagnosticStopEvent != "Local\\GargantuanFarmStop-" + FarmRunId)) ||
			(FarmRecoveryWorkload && (!FarmScaleWorkload || Program.get<int>("--max-ticks") < 19000)) ||
			(FarmScaleWorkload && (FarmPeers != 32 || Program.get<int>("--max-ticks") < 7200 ||
				Residency != ContentResidencyMode::OnDemand)))) {
			std::cerr << "[Qualification:Server] Invalid bounded farm arguments.\n";
			return 2;
		}
#if defined(GARGANTUAN_WITH_GNS)
		if (FarmMode && NonRealtimeService) {
			std::cerr << "[Qualification:Server] Physical provider readers retain their historical contract; use POOLED_SERVICE_LEGACY_V1 for those historical campaigns. Core correctness is separately qualified.\n";
			return 2;
		}
#endif
#if defined(GARGANTUAN_WITH_GNS)
		TransportServiceSmoke TransportTrace(SessionSmoke, "server");
#endif
		// Keep bounded acceptance diagnostics available even if the harness must
		// terminate a failed long-running smoke process.
		if (SessionSmoke || FarmMode || ContentChurnCycles != 0) {
			std::cout << std::unitbuf;
			SDL_SetLogOutputFunction([](void *, int, SDL_LogPriority, const char *Message) {
				std::cerr << Message << '\n';
			}, nullptr);
			SDL_SetLogPriority(LogCategory::App, SDL_LOG_PRIORITY_INFO);
			SDL_SetLogPriority(LogCategory::Lua, SDL_LOG_PRIORITY_INFO);
		}
		const bool AllowInsecureDevelopmentNetwork = Program.is_used("--allow-insecure-development-network");
		if ((!BindText.empty() && !BindEndpoint) ||
			(!BindEndpoint && !StartupSmoke && StopInFlightKey.empty()) || (SessionSmoke && !BindEndpoint) ||
			(BindEndpoint && !network::IsLoopbackTransportEndpoint(*BindEndpoint) &&
			 !AllowInsecureDevelopmentNetwork && !Managed) ||
			(Managed && (!BindEndpoint || AllowInsecureDevelopmentNetwork || StartupSmoke || SessionSmoke || FarmMode))) {
			std::cerr << "GargantuanServer bind arguments are invalid.\n";
			return 2;
		}
		if (AllowInsecureDevelopmentNetwork && BindEndpoint)
			std::cerr << "[Network:Security] DevelopmentLocal networking is exposed without peer authentication.\n";
#if !defined(GARGANTUAN_WITH_GNS)
		if (BindEndpoint) {
			std::cerr << "GargantuanServer was built without production game transport support.\n";
			return 2;
		}
#endif

		const auto RuntimeRoot = Paths::GetExecutableDirectory().lexically_normal();
		const auto PackageRoot = RuntimeRoot;
		const auto ExpectedManifest = Program.get<std::string>("--expected-manifest-sha256");
		if (!ExpectedManifest.empty() && !AssetContentId::Parse(ExpectedManifest)) {
			std::cerr << "[Package:Integrity] The expected manifest digest is invalid.\n";
			return 2;
		}
		int BootstrapExitCode = 0;
		auto Payload = BootstrapPackagedRuntime(PackageRoot, RuntimeRoot, "GargantuanServer", BootstrapExitCode, {
			.ExpectedManifestSha256 = ExpectedManifest.empty() ? std::nullopt : std::optional(ExpectedManifest),
			.RequirePublisher = Program.is_used("--require-package-publisher"),
		});
		if (!Payload) return BootstrapExitCode;
		if (Payload->ApplicationTemplate) {
			std::cerr << "[Package:Audience] This standalone package requires the offline Player.\n";
			return 3;
		}
		const bool SpatialContent = Payload->SpatialContent;
		const bool NetworkTerrain = SpatialContent ? !Payload->WorkspaceTerrainManifest.empty() : !Payload->TerrainArtifacts.empty();
		const bool AuthenticatedSpatial = SpatialContent && Managed && HostConfiguration.AdmissionProvider;
		if (SpatialContent && (Payload->Inspection.Target != RuntimeDistributionTarget::DedicatedServer || !BindEndpoint ||
			(!network::IsLoopbackTransportEndpoint(*BindEndpoint) && !AuthenticatedSpatial) || HostConfiguration.ReliableService)) {
			std::cerr << "[Spatial:Package] Spatial sessions require a dedicated Server and either loopback or authenticated native-server identity.\n";
			return 7;
		}
		if (NetworkTerrain && (HostConfiguration.ReliableService || (!AuthenticatedSpatial &&
			(Payload->Inspection.Configuration != PackageConfiguration::Development || !BindEndpoint || !network::IsLoopbackTransportEndpoint(*BindEndpoint))))) {
			std::cerr << "[Terrain:Network] Terrain delivery currently requires a loopback Development package and standard reliable service.\n";
			return 7;
		}

		// These owners also outlive the catch handler. Engine::Destroy borrows
		// Renderer, and GameSession::Stop borrows Engine during exception cleanup.
		std::unique_ptr<WorldWriter> Writer;
		std::unique_ptr<HeadlessRenderer> Renderer;
		std::unique_ptr<Engine> Runtime;
		const auto *ExecutionCaptureValue = std::getenv("GARGANTUAN_FARM_EXECUTION_CAPTURE");
		const bool CaptureExecution = FarmScaleWorkload && ExecutionCaptureValue &&
			std::string_view(ExecutionCaptureValue) == "1";
		std::unique_ptr<detail::FarmD03FirstFault> ExecutionFault;
		FarmExecutionFaultContext ExecutionContext;
		std::ofstream ExecutionTimingOutput;
#if defined(GARGANTUAN_WITH_GNS)
		// Installed before native initialization; released after transport joins.
		std::unique_ptr<detail::FarmServiceTimingEvidence> ServiceTimingEvidence;
#endif
		// Retain native grant certificates through exception handlers. Inner
		// observer scopes unwind before this sink is exported and unregistered;
		// its optional timing observer also outlives it.
		std::unique_ptr<detail::FarmF1Evidence> F1Evidence;
		bool F1EvidenceWritten = false;
		std::unique_ptr<network::GameSession> Session;
		bool ManagedListening = false;
		bool SessionEvidencePublished = false;
		auto StopSession = [&]() {
			if (!Session) return;
			Session->Stop();
			if (ManagedListening && !SessionEvidencePublished) {
				const auto Metrics = Session->GetLifecycleCounts();
				SessionEvidencePublished = true;
				HostConfiguration.ManagedLifecycle->OnSessionStopped({
					.AcceptedPeers = Metrics.AcceptedPeers,
					.PlayersCreated = Metrics.PlayersCreated,
					.PlayersRemoved = Metrics.PlayersRemoved,
				});
			}
		};
		bool ManagedDraining = false;
		bool ManagedAuthorityLost = false;
		auto RequestManagedDrain = [&]() noexcept {
			if (ManagedListening && !ManagedDraining) {
				ManagedDraining = true;
				HostConfiguration.ManagedLifecycle->OnDraining();
			}
		};
#if defined(GARGANTUAN_WITH_GNS)
		std::shared_ptr<network::GameNetworkingSocketsTransport> FarmTransport;
#endif
		try {
#if defined(GARGANTUAN_WITH_GNS)
			if (FarmScaleWorkload && (CaptureExecution || detail::FarmServiceTimingEvidence::Requested()))
				ServiceTimingEvidence = std::make_unique<detail::FarmServiceTimingEvidence>(true,
					!CaptureExecution && detail::FarmServiceTimingEvidence::InitialRequested(), CaptureExecution);
#endif
			if (CaptureExecution) {
				const auto EvidenceRoot = std::filesystem::path(FarmPublicationEvidencePath).parent_path();
				ExecutionFault = std::make_unique<detail::FarmD03FirstFault>(
					EvidenceRoot / "first-execution-fault.bin", FarmRunId);
				const auto TimingPath = EvidenceRoot / "execution-native-timing.log";
				if (std::filesystem::exists(TimingPath))
					throw std::runtime_error("[Qualification:D03] native timing sidecar already exists");
				ExecutionTimingOutput.open(TimingPath, std::ios::binary | std::ios::out);
				if (!ExecutionTimingOutput)
					throw std::runtime_error("[Qualification:D03] native timing sidecar could not be opened");
				ExecutionContext.Evidence = ExecutionFault.get();
#if defined(GARGANTUAN_WITH_GNS)
				ExecutionContext.Timing = ServiceTimingEvidence.get();
#endif
			}
			const auto HostStartupStarted = std::chrono::steady_clock::now();
			const auto HostStartupUnixMilliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
				std::chrono::system_clock::now().time_since_epoch()).count();
			auto World = PackageBuilder::LoadWorld(*Payload, PackageRoot);
			const auto PrivateControl = dynamic_cast<IPrivateGameplayControl *>(HostConfiguration.ManagedLifecycle.get());
			if (PrivateControl && PrivateControl->GetWorldSlot()) {
				const auto &Slot = *PrivateControl->GetWorldSlot();
				const auto &Profile = PrivateControl->GetProfile();
				if (!application_template::MatchesWorldBaseline(*Payload, Slot.Baseline)) return 28;
				Writer = std::make_unique<WorldWriter>(Profile, *ProjectId::Parse(Slot.SaveId));
				auto CatalogStorage = MakeDurableLocalPersistenceProvider({.Path = Profile / "world-catalog.sqlite",
					.ProfileId = Payload->Inspection.Identity.ToString(), .CreateIfMissing = false});
				WorldSelectionReader Selection(std::make_unique<WorldCatalog>(CatalogStorage, World,
					application_template::WorldBaseline(*Payload), WorldCatalog::SlotProvider{},
					application_template::CompatibleWorldBaselines(Payload->ProjectJson)), Slot);
				const auto SelectionDeadline = PersistenceClock::now() + PersistenceRuntime::MaximumDeadline;
				while (!Selection.Poll()) {
					if (PersistenceClock::now() >= SelectionDeadline) return 28;
					std::this_thread::sleep_for(std::chrono::milliseconds(1));
				}
				auto Storage = MakeDurableLocalPersistenceProvider({.Path = Profile / (GetWorldStorageId(Slot) + ".sqlite"),
					.ProfileId = Payload->Inspection.Identity.ToString() + "/" + Slot.WorldId, .CreateIfMissing = false, .RecordWorldWrites = true});
				if (!Storage) throw std::runtime_error("[Lifecycle:Storage] Private writer is unavailable");
				const auto Open = Storage->Execute({.Store = "WorldAdmission", .Key = "Profile",
					.Deadline = PersistenceClock::now() + PersistenceRuntime::MaximumDeadline}, {});
				if (Open.Status != PersistenceStatus::Ok && Open.Status != PersistenceStatus::Missing)
					throw std::runtime_error("[Lifecycle:Storage] Private world profile was rejected");
				HostConfiguration.Persistence = std::move(Storage);
				std::dynamic_pointer_cast<WorldSaveService>(World->GetService("WorldSaveService"))->BindSlot(Slot);
			}
			Renderer = std::make_unique<HeadlessRenderer>(Vector2(320, 180));
			std::optional<ContentAvailabilityConfiguration> Content;
			const bool IsNodeProvider = std::holds_alternative<NodeServerContentConfiguration>(HostConfiguration.Content);
#if defined(GARGANTUAN_WITH_NODE_CONTENT)
			std::shared_ptr<NodeContentProvider> NodeProvider;
#endif
			ContentResidencyMode ContentMode = ContentResidencyMode::FullyResident;
			std::string_view EffectiveProviderName = "local";
			std::string NodeEndpointDiagnostic;
			std::chrono::milliseconds NodeBootstrapDeadline{30'000};
			if (const auto *Injected = std::get_if<InjectedServerContentConfiguration>(&HostConfiguration.Content)) {
				if (!Injected->Provider)
					throw std::runtime_error("trusted content provider configuration is empty");
				if (!Payload->ContentManifestReference || !Payload->ContentManifestDigest.IsValid())
					throw std::runtime_error("trusted provider requires a package content manifest");
				Content = ContentAvailabilityConfiguration{
					.Provider = Injected->Provider,
					.Package = {Payload->Inspection.Identity, Payload->Inspection.Revision},
					.ManifestDigest = Payload->ContentManifestDigest,
					.Mode = Injected->Mode,
				};
				ContentMode = Injected->Mode;
				EffectiveProviderName = Injected->Provider->Name();
			} else if (const auto *Local = std::get_if<LocalServerContentConfiguration>(&HostConfiguration.Content)) {
				Content = PackageBuilder::GetLocalContentConfiguration(
					*Payload, PackageRoot, Local->Mode
				);
				ContentMode = Local->Mode;
			} else if (const auto *Node = std::get_if<NodeServerContentConfiguration>(&HostConfiguration.Content)) {
#if defined(GARGANTUAN_WITH_NODE_CONTENT)
				if (!Payload->ContentManifestReference || !Payload->ContentManifestDigest.IsValid())
					throw std::runtime_error("Node content provider requires a package content manifest");
				auto Provider = std::make_shared<NodeContentProvider>(NodeContentProviderConfiguration{
					.Endpoint = Node->Endpoint,
					.RootCertificateFile = Node->RootCertificateFile,
					.WorkloadTokenEnvironment = Node->WorkloadTokenEnvironment,
				});
				NodeProvider = Provider;
				Content = ContentAvailabilityConfiguration{
					.Provider = std::move(Provider),
					.Package = {Payload->Inspection.Identity, Payload->Inspection.Revision},
					.ManifestDigest = Payload->ContentManifestDigest,
					.Mode = Node->Mode,
				};
				ContentMode = Node->Mode;
				EffectiveProviderName = "node";
				NodeEndpointDiagnostic = Node->Endpoint;
				NodeBootstrapDeadline = Node->BootstrapDeadline;
#else
				(void)Node;
				throw std::runtime_error("Node content provider support is unavailable");
#endif
			}
			LOG_INFO(
				App,
				"[Content:Server] Provider=%s Residency=%s Project=%s PackageVersion=%llu TLS=%s Endpoint=%s",
				std::string(EffectiveProviderName).c_str(),
				std::string(ContentResidencyName(ContentMode)).c_str(),
				Payload->Inspection.Identity.ToString().c_str(),
				static_cast<unsigned long long>(Payload->Inspection.Revision),
				IsNodeProvider ? "enabled" : "not-applicable",
				IsNodeProvider ? NodeEndpointDiagnostic.c_str() : "not-applicable"
			);
			std::cout << "[Content:Server] Provider=" << EffectiveProviderName
					  << " Residency=" << ContentResidencyName(ContentMode)
					  << " Project=" << Payload->Inspection.Identity.ToString()
					  << " PackageVersion=" << Payload->Inspection.Revision
					  << " TLS=" << (IsNodeProvider ? "enabled" : "not-applicable")
					  << " Endpoint=" << (IsNodeProvider ? NodeEndpointDiagnostic : "not-applicable") << '\n';
			const auto ContentBootstrapStarted = std::chrono::steady_clock::now();
			auto Persistence = std::move(HostConfiguration.Persistence);
			if (PersistenceMode == "memory") Persistence = MakeMemoryPersistenceProvider();
			if (PersistenceMode == "sqlite")
				Persistence = MakeDurableLocalPersistenceProvider({
					.Path = PersistenceLocal, .ProfileId = Payload->Inspection.Identity.ToString(),
				});
#if defined(GARGANTUAN_WITH_NODE_PERSISTENCE)
			if (PersistenceMode == "node")
				Persistence = std::make_shared<NodePersistenceProvider>(NodePersistenceProviderConfiguration{
					PersistenceEndpoint, PersistenceCertificate, PersistenceToken,
				});
#endif
			if (PersistenceMode != "disabled" && !Persistence)
				throw std::runtime_error("[Persistence:Server] Provider could not be configured");
			Runtime = std::make_unique<Engine>(
				World,
				Renderer.get(),
				[](std::string Code, std::string Message) {
					if (Code == "Information") return;
					std::cerr << "[Runtime:Server] [" << Code << "] " << Message << '\n';
				},
				EngineProviderConfiguration{
					.Content = std::move(Content),
					.AudioEnabled = false,
					.Mode = RuntimeMode::NetworkServer,
					.EnableResidencyDemandPolicy = !FarmMode && ContentLifecycleKey.empty() && StopInFlightKey.empty(),
					.EnableStreamingDiagnostics = Program.get<bool>("--streaming-diagnostics"),
					.Persistence = std::move(Persistence),
					.AdmitNetworkTerrain = NetworkTerrain,
					.AdmitSpatialContent = SpatialContent,
				}
			);
			if (dynamic_cast<IPrivateGameplayControl *>(HostConfiguration.ManagedLifecycle.get())) {
				if (auto Storage = Runtime->Script->GetPersistenceRuntime()) Storage->TrackSessionWrites();
			}
#if defined(GARGANTUAN_WITH_GNS)
			std::unique_ptr<FarmClockCalibration> ClockCalibration;
			if (FarmScaleWorkload) {
				auto ClockRemote = World->FindFirstChild("ScaleFunction", false);
				if (!ClockRemote) throw std::runtime_error("farm clock RemoteFunction is absent from the package");
				ClockCalibration = std::make_unique<FarmClockCalibration>(FarmRunId, "server", -1);
				ClockCalibration->SetTarget(ClockRemote->GetObjectId());
			}
#endif
			if (IsNodeProvider) {
				auto *Availability = Runtime->GetContentAvailability();
				const auto Deadline = ContentBootstrapStarted + NodeBootstrapDeadline;
				while (!Availability || !Availability->IsBootstrapComplete()) {
					if (!Availability || std::chrono::steady_clock::now() >= Deadline ||
						(Managed && std::chrono::steady_clock::now() >= ManagedDeadline) ||
						(Availability->GetActiveRequestCount() == 0 && !Availability->IsBootstrapComplete()))
						throw std::runtime_error("Node content bootstrap failed");
					Availability->Step();
					std::this_thread::yield();
				}
				const auto BootstrapMilliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
					std::chrono::steady_clock::now() - ContentBootstrapStarted
				).count();
				LOG_INFO(
					App,
					"[Content:Server] Node bootstrap ready ManifestBytes=%llu WallMilliseconds=%lld",
					static_cast<unsigned long long>(Availability->GetMetrics().ManifestBytes),
					static_cast<long long>(BootstrapMilliseconds)
				);
				std::cout << "[Content:Server] Node bootstrap ready ManifestBytes="
						  << Availability->GetMetrics().ManifestBytes
						  << " WallMilliseconds=" << BootstrapMilliseconds << '\n';
				if (FarmScaleWorkload) {
#if defined(GARGANTUAN_WITH_NODE_CONTENT)
					const auto Evidence = NodeProvider ? NodeProvider->GetAuthenticatedManifestEvidence() : std::nullopt;
					if (!Evidence || !Evidence->TlsChannelConnected || Evidence->SuccessfulRequests == 0 ||
						Evidence->RequestId.empty() || Evidence->RequestId.size() > 128 ||
						Evidence->Package != PackageContentNamespace{Payload->Inspection.Identity, Payload->Inspection.Revision} ||
						Evidence->ManifestDigest != Payload->ContentManifestDigest ||
						Evidence->ManifestBytes != Availability->GetMetrics().ManifestBytes ||
						!Evidence->RootCertificateDigest.IsValid())
						throw std::runtime_error("Node authenticated manifest evidence differs from validated package bootstrap");
					std::cout << "[Qualification:NodeProvider] event=authenticated_manifest run=" << FarmRunId
						<< " request_id=" << Evidence->RequestId
						<< " project=" << Evidence->Package.Project.ToString()
						<< " revision=" << Evidence->Package.PackageVersion
						<< " endpoint=" << NodeEndpointDiagnostic
						<< " root_sha256=" << Evidence->RootCertificateDigest.ToString()
						<< " manifest_sha256=" << Evidence->ManifestDigest.ToString()
						<< " manifest_bytes=" << Evidence->ManifestBytes
						<< " rpc_count=" << Evidence->SuccessfulRequests
						<< " channel=grpc_ssl_credentials authenticated_rpc=1"
						<< " tls_session_details=not_measured\n";
#endif
				}
			}
#if defined(GARGANTUAN_WITH_GNS)
			if (BindEndpoint) {
				if (Managed && std::chrono::steady_clock::now() >= ManagedDeadline)
					throw std::runtime_error("managed server startup deadline expired");
				network::GameNetworkingSocketsTransportConfiguration TransportConfiguration;
				if (HostConfiguration.ReliableService) {
					TransportConfiguration.MaximumConnections = HostConfiguration.ReliableService->MaximumConnections;
					TransportConfiguration.SendRate = static_cast<std::uint32_t>(HostConfiguration.ReliableService->BackendSendRate());
					TransportConfiguration.RequireExclusivePooledDomain = HostConfiguration.ReliableService->IsPooled();
				}
				TransportConfiguration.RetryPrivateListenPort = PrivateControl != nullptr;
				TransportConfiguration.EnableNativeEgressWorker = EnableNativeEgressWorker;
				TransportConfiguration.EnableNativeDataArbitration = NonRealtimeService;
				if (NonRealtimeService) std::cout << "[Network:ServiceProfile] contract=POOLED_CORRECTNESS_V1 native_capacity=separate native_arbitration=1 latency_guarantee=0\n";
				auto NativeTransport = std::make_shared<network::GameNetworkingSocketsTransport>(TransportConfiguration);
				if (FarmMode) FarmTransport = NativeTransport;
				std::shared_ptr<network::IGameTransport> Transport = NativeTransport;
				if (SessionSmoke) Transport = std::make_shared<SessionSmokeTransport>(std::move(Transport));
				Session = std::make_unique<network::GameSession>(
					std::move(Transport),
					network::GameSessionConfiguration{
						.Role = network::GameSessionRole::Server,
						.Endpoint = *BindEndpoint,
						.Limits = network::GameSessionConfiguration::DefaultLimits(),
						.AllowInsecureDevelopmentNetwork = AllowInsecureDevelopmentNetwork,
						.AdmissionMode = Managed ? network::GameSessionAdmissionMode::Authenticated :
							network::GameSessionAdmissionMode::DevelopmentLocal,
						.AdmissionProvider = HostConfiguration.AdmissionProvider,
						.RequireServerIdentity = Managed,
						.ReliableService = HostConfiguration.ReliableService,
						.TerrainBootstrap = SpatialContent && NetworkTerrain ? network::MakeWorkspaceTerrainSender(
							Payload->Inspection.Identity, Payload->Inspection.Revision, Payload->TerrainArtifacts,
							*AssetContentId::Parse(Payload->WorkspaceTerrainManifest)) :
							(NetworkTerrain ? network::MakeTerrainSessionData(Payload->Inspection.Identity,
							Payload->Inspection.Revision, Payload->TerrainArtifacts, true) : nullptr),
						.RuntimeDistributionIdentity = Payload->ClientCodeIdentity,
						.SpatialContent = SpatialContent,
						.SharedGridAssets = SpatialContent ? std::make_shared<const blockgrid::SharedAssetPins>(Payload->SharedGridAssets) : nullptr,
					},
					Runtime.get()
				);
				if (!Session->Start().Succeeded())
					throw std::runtime_error("server game-session endpoint failed to start");
				if (Managed) {
					ManagedListening = true;
					if (std::chrono::steady_clock::now() >= ManagedDeadline)
						throw std::runtime_error("managed server startup deadline expired");
					if (Session->GetStatus() != network::GameSessionStatus::Listening ||
						!Payload->ContentManifestDigest.IsValid())
						throw std::runtime_error("managed server listener or package content is unavailable");
					const auto ServerPublicKey = NativeTransport->LocalServerPublicKey();
					const auto Listener = NativeTransport->GetListeningEndpoint();
					if (!Listener || !ServerPublicKey)
						throw std::runtime_error("managed server identity is unavailable");
					const auto Before = HostConfiguration.ManagedLifecycle->Snapshot();
					if (!Before.AuthorityCurrent || Before.ReadyAcknowledged || Before.DrainRequested)
						throw std::runtime_error("managed server authority was invalid before listening");
					HostConfiguration.ManagedLifecycle->OnListening({
						.Package = {Payload->Inspection.Identity, Payload->Inspection.Revision},
						.ContentManifestDigest = Payload->ContentManifestDigest,
						.Endpoint = *Listener,
						.ServerPublicKey = *ServerPublicKey,
					});
				}
			}
#endif
			Runtime->ProcessService->Alive = true;
			LOG_INFO(
				App,
				"[Runtime:Server] Started %s (%s) in explicit NetworkServer mode",
				Payload->Inspection.DisplayName.c_str(),
				Payload->Inspection.Identity.ToString().c_str()
			);
			const auto StartupWallMilliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
				std::chrono::steady_clock::now() - HostStartupStarted
			).count();
			LOG_INFO(
				App,
				"[Runtime:Server] StartupWallMilliseconds=%lld",
				static_cast<long long>(StartupWallMilliseconds)
			);
			std::cout << "[Runtime:Server] StartupWallMilliseconds=" << StartupWallMilliseconds << '\n';
			if (ContentChurnCycles != 0)
				std::cout << "[Content:Churn] ClockAnchorUnixMilliseconds=" << HostStartupUnixMilliseconds << '\n';

			SignalLifetime Signals;
			auto HostElapsedMilliseconds = [&] {
				return std::chrono::duration_cast<std::chrono::milliseconds>(
					std::chrono::steady_clock::now() - HostStartupStarted
				).count();
			};
			const auto RequestedTicks = Program.get<int>("--max-ticks");
			const auto MaximumTicks = RequestedTicks > 0 ? RequestedTicks
				: (StartupSmoke ? 12 : (!StopInFlightKey.empty() ? 180 : 0));
			std::uint64_t Ticks = 0;
			enum class ContentSmokeStage : std::uint8_t {
				WaitingForPeer,
				WaitingForFirstResident,
				HoldingFirstResident,
				WaitingForEviction,
				HoldingEviction,
				WaitingForReload,
				WaitingForFinalEviction,
				HoldingFinalDrain,
				Complete,
			};
			auto ContentStage = ContentSmokeStage::WaitingForPeer;
			std::unordered_set<ObjectId> BootstrapWorkspaceObjects;
			const bool ContentStartsResident = Runtime->Content && !ContentLifecycleKey.empty() &&
				Runtime->Content->GetState(ContentLifecycleKey) == ContentResidencyState::Resident;
			if (!ContentStartsResident)
				for (const auto &Child : Runtime->Workspace->GetChildren())
					BootstrapWorkspaceObjects.insert(Child->GetObjectId());
			std::shared_ptr<Instance> FirstContentRoot;
			ObjectId FirstContentObjectId;
			std::uint64_t ContentStageTick = 0;
			int CompletedContentCycles = 0;
			bool StopRequestSubmitted = false;
			std::optional<std::chrono::steady_clock::time_point> StopRequestObserved;
			auto FindStreamedRoot = [&]() -> std::shared_ptr<Instance> {
				for (const auto &Child : Runtime->Workspace->GetChildren())
					if (!BootstrapWorkspaceObjects.contains(Child->GetObjectId())) return Child;
				return {};
			};
			if ((!ContentLifecycleKey.empty() || !StopInFlightKey.empty()) && !Runtime->Content)
				throw std::runtime_error("trusted content smoke requires package content availability");
			auto TickDeadline = std::chrono::steady_clock::now();
			auto PreviousTickStarted = TickDeadline;
			auto PreviousSessionMetrics = network::GameSessionMetrics{};
			std::uint32_t ProfileTicks = 0;
			std::map<std::uint64_t, network::ConnectionId> FarmIdentities;
			std::size_t FarmReadyHighWater = 0;
			bool FarmIdentityConflict = false;
			std::unique_ptr<detail::FarmServerTickEvidence> ServerTickEvidence;
			if (FarmScaleWorkload) ServerTickEvidence = std::make_unique<detail::FarmServerTickEvidence>(
				FarmRunId, std::filesystem::path(FarmPublicationEvidencePath).parent_path() / "server-work-ticks.bin");
			std::unique_ptr<detail::FarmAdmissionEvidence> AdmissionEvidence;
			if (FarmScaleWorkload) AdmissionEvidence = std::make_unique<detail::FarmAdmissionEvidence>(
				FarmRunId, std::filesystem::path(FarmAdmissionEvidencePath), true);
			// The writer outlives recovery buffers, including exception unwinding.
			std::unique_ptr<PhysicalScaleQualification> ScaleQualification;
			if (FarmScaleWorkload) ScaleQualification = std::make_unique<PhysicalScaleQualification>(
				*Runtime, *Session, FarmRunId, FarmRecoveryWorkload, ServerTickEvidence.get());
			if (ScaleQualification && AdmissionEvidence)
				ScaleQualification->AttachAdmissionEvidence(*AdmissionEvidence);
			std::unique_ptr<detail::FarmPublicationEvidence> PublicationEvidence;
			if (FarmScaleWorkload) F1Evidence = std::make_unique<detail::FarmF1Evidence>(
				detail::FarmF1Evidence::Contract::HybridF1V1);
			if (F1Evidence && ExecutionFault)
				F1Evidence->SetExecutionFaultObserver(&ExecutionContext, FarmExecutionFaultContext::Persist);
#if defined(GARGANTUAN_WITH_GNS)
			if (F1Evidence && ServiceTimingEvidence && !ExecutionFault)
				F1Evidence->SetFailureObserver(ServiceTimingEvidence.get(), detail::FarmServiceTimingEvidence::Failed,
					ServiceTimingEvidence->InitialOnly());
#endif
			if (FarmScaleWorkload) PublicationEvidence = std::make_unique<detail::FarmPublicationEvidence>(
				true, FarmRunId, -1, 0, std::filesystem::path(FarmPublicationEvidencePath));
			if (PublicationEvidence) PublicationEvidence->WriteTrafficClock(std::cout);
			FarmDiagnosticStop DiagnosticStop(FarmDiagnosticStopEvent);
			if (FarmMode)
				std::cout << "[Qualification:Server] event=start run=" << FarmRunId
					<< " provider=" << ProviderName << " expected=" << FarmPeers << '\n';
			if (SessionSmoke)
				std::cout << "[Runtime:ServerFrame] unix_us,tick,interval_ns,poll_ns,engine_ns,session_ns,encode_ns,relevance_ns,materialize_ns,selected,committed,pending,wire_bytes\n";
#if defined(GARGANTUAN_WORK_TRACE)
			runtime_detail::HostWorkTrace WorkTrace;
#endif
			if (Managed) {
				for (;;) {
					const auto Current = HostConfiguration.ManagedLifecycle->Snapshot();
					if (!Current.AuthorityCurrent || Current.DrainRequested || StopRequested != 0 ||
						std::chrono::steady_clock::now() >= ManagedDeadline)
						throw std::runtime_error("managed server authority or readiness expired");
					if (Current.ReadyAcknowledged) break;
					std::this_thread::sleep_for(std::chrono::milliseconds{1});
				}
			}
			if (PrivateControl && Runtime->Script->GetPersistenceRuntime()) Runtime->Script->GetPersistenceRuntime()->TrackSessionWrites();
			bool LeavePrepared = false;
			std::uint64_t LastRequest = 0;
			auto ManagedClock = PrivateControl ? std::make_shared<SimulationTimeline>() : nullptr;
			if (ManagedClock) Runtime->SetDevelopmentClock([ManagedClock] { return ManagedClock->Now(); });
			while (Runtime->ProcessService->Alive && StopRequested == 0) {
				if (Managed) {
					const auto Current = HostConfiguration.ManagedLifecycle->Snapshot();
					if (!Current.AuthorityCurrent || !Current.ReadyAcknowledged || Current.DrainRequested) {
						ManagedAuthorityLost = !Current.AuthorityCurrent || !Current.ReadyAcknowledged;
						RequestManagedDrain();
						break;
					}
					auto Request = PrivateControl ? PrivateControl->GetHoldRequest() : 0;
					if (PrivateControl) PrivateControl->ServiceGuestInvitations();
					if (PrivateControl && PrivateControl->AwaitingOwnerReady() && Session) {
						const auto Peers = Session->GetPeerIdentities();
						if (std::ranges::any_of(Peers, &network::GameSessionPeerIdentity::Ready))
							PrivateControl->ConfirmOwnerReady();
					}
					if (Request != LastRequest && (Request & 1) && Session) {
						// The client queues READY during runtime attachment. Keep servicing its
						// authenticated handshake before acknowledging the first simulation hold.
						const auto Peers = Session->GetPeerIdentities();
						if (std::ranges::none_of(Peers, &network::GameSessionPeerIdentity::Ready))
							Request = LastRequest;
					}
					const bool PreparingLeave = PrivateControl && PrivateControl->IsPreparingLeave();
					const bool Held = (Request & 1) != 0 || PreparingLeave;
					if (ManagedClock) ManagedClock->SetHeld(SimulationTimeline::Hold::Gameplay, Held);
					if (PreparingLeave && !LeavePrepared) {
						const auto Storage = Runtime->Script->GetPersistenceRuntime();
						const auto Status = Storage ? Storage->PollWriteDrain(Writer != nullptr) : PersistenceStatus::Ok;
						if (Status != PersistenceStatus::Pending) {
							LeavePrepared = Status == PersistenceStatus::Ok;
							PrivateControl->ReportLeave(LeavePrepared ? 'S' : Status == PersistenceStatus::UnknownOutcome ? 'U' : 'F');
						}
					}
					if (LastRequest != Request) {
						LastRequest = Request;
						PrivateControl->AcknowledgeHold(Request);
					}
					if (Held) {
						if (Session) (void)Session->PollPrivateHold();
						if (Runtime->Content) Runtime->Content->Step(false);
						if (const auto Storage = Runtime->Script->GetPersistenceRuntime()) Storage->Pump();
						std::this_thread::sleep_for(std::chrono::milliseconds(2));
						continue;
					}
				}
				if (DiagnosticStop.Requested()) {
					std::cout << "[Qualification:Server] event=diagnostic_stop run=" << FarmRunId << '\n';
					break;
				}
				const auto TickStarted = std::chrono::steady_clock::now();
#if defined(GARGANTUAN_WORK_TRACE)
				runtime_detail::HostWorkTrace::Frame TraceFrame(WorkTrace, TickStarted, PreviousTickStarted, Runtime->GetSimulationTick());
#endif
				auto MarkExecutionStage = [&](detail::FarmD03FirstFault::Stage Stage,
					std::chrono::steady_clock::time_point At) {
					if (ExecutionFault) ExecutionFault->MarkStage(Stage, Runtime->GetSimulationTick() +
						(Stage == detail::FarmD03FirstFault::Stage::Poll || Stage == detail::FarmD03FirstFault::Stage::Engine ? 1 : 0),
						static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(At.time_since_epoch()).count()));
				};
				MarkExecutionStage(detail::FarmD03FirstFault::Stage::Poll, TickStarted);
				if (ServerTickEvidence) ServerTickEvidence->BeginTick(Runtime->GetSimulationTick() + 1);
				if (PublicationEvidence) PublicationEvidence->MarkFrameBegin(Runtime->GetSimulationTick() + 1);
				if (Session) (void)Session->Poll();
				const auto EngineStarted = std::chrono::steady_clock::now();
				MarkExecutionStage(detail::FarmD03FirstFault::Stage::Engine, EngineStarted);
				Runtime->Step();
			const auto SessionStarted = std::chrono::steady_clock::now();
			MarkExecutionStage(detail::FarmD03FirstFault::Stage::Session, SessionStarted);
			if (Session) {
				runtime_detail::WorkSample SessionWork;
				if (FarmRecoveryWorkload) {
					runtime_detail::WorkCapture Capture(&SessionWork);
					Session->Step(Runtime->GetSimulationTick());
				} else {
					Session->Step(Runtime->GetSimulationTick());
				}
				const auto SessionEnded = std::chrono::steady_clock::now();
					// The initiating scalar record is already persisted before rejection.
					// Unwind this diagnostic farm promptly so native joins can export its
					// frozen history before a remote supervisor reacts to disconnects.
					if (ExecutionFault && ExecutionFault->HasFault())
						throw std::runtime_error("[Qualification:D03] first execution fault captured before peer rejection");
					MarkExecutionStage(detail::FarmD03FirstFault::Stage::Qualifier, SessionEnded);
					if (Session->GetStatus() == network::GameSessionStatus::Failed)
						throw std::runtime_error(Session->GetFailure());
					if (FarmMode) {
						const auto Current = Session->GetMetrics();
						FarmReadyHighWater = std::max(FarmReadyHighWater, static_cast<std::size_t>(Current.ReadyPeers));
						for (const auto &Peer : Session->GetPeerIdentities()) {
							if (!Peer.Ready) continue;
							const auto [Iterator, Inserted] = FarmIdentities.emplace(Peer.Nonce, Peer.Connection);
							if (!Inserted && Iterator->second != Peer.Connection) FarmIdentityConflict = true;
							if (Inserted) {
#if defined(GARGANTUAN_WITH_GNS)
								const auto Remote = FarmTransport
									? network::detail::FarmCaptureEndpointAccess::GetDirectRemoteEndpoint(
										*FarmTransport, Peer.Connection) : std::nullopt;
								if (!Remote || (BindEndpoint->Host == "10.253.3.2" && Remote->Host != "10.253.3.1") ||
									(network::IsLoopbackTransportEndpoint(*BindEndpoint) && Remote->Host != "127.0.0.1"))
									throw std::runtime_error("farm ready peer lacks a matching direct UDP endpoint");
#endif
								std::cout << "[Qualification:Server] event=ready run=" << FarmRunId
									<< " nonce=" << Peer.Nonce << " connection_slot=" << Peer.Connection.Slot
									<< " connection_generation=" << Peer.Connection.Generation
									<< " session_epoch=" << Peer.SessionEpoch << " player_id=" << Peer.PlayerId
									<< " monotonic_us=" << std::chrono::duration_cast<std::chrono::microseconds>(
										std::chrono::steady_clock::now().time_since_epoch()).count();
#if defined(GARGANTUAN_WITH_GNS)
								std::cout << " client_port=" << Remote->Port;
#endif
								std::cout << '\n';
							}
						}
						if (ScaleQualification) {
							const auto QualificationStarted = std::chrono::steady_clock::now();
							auto Microseconds = [](auto Duration) {
								return static_cast<std::uint64_t>(std::chrono::duration_cast<
									std::chrono::microseconds>(Duration).count());
							};
							ScaleQualification->Step(Runtime->GetSimulationTick(), {
								.PollMicroseconds = Microseconds(EngineStarted - TickStarted),
								.EngineMicroseconds = Microseconds(SessionStarted - EngineStarted),
								.SessionMicroseconds = Microseconds(SessionEnded - SessionStarted),
								.SessionIncrementalMicroseconds = SessionWork[static_cast<std::size_t>(
									runtime_detail::WorkPhase::IncrementalPreparation)].ExclusiveNanoseconds / 1'000,
								.SessionBuildMicroseconds = SessionWork[static_cast<std::size_t>(
									runtime_detail::WorkPhase::StructuralFrameBuild)].ExclusiveNanoseconds / 1'000,
								.SessionEncodeMicroseconds = SessionWork[static_cast<std::size_t>(
									// Include the nested StructuralEncode scope that performs
									// validation/serialization, not just its wrapper overhead.
									runtime_detail::WorkPhase::StructuralValidationEncode)].Nanoseconds / 1'000,
								.SessionEncodeRetries = SessionWork.Counters[static_cast<std::size_t>(
									runtime_detail::WorkCounter::EncodeRetries)],
								.SessionNamePreflightRetries = SessionWork.Counters[static_cast<std::size_t>(
									runtime_detail::WorkCounter::NamePreflightRetries)],
								.SessionNameValidationBytes = SessionWork.Counters[static_cast<std::size_t>(
									runtime_detail::WorkCounter::NamePreflightValidationBytes)],
								.SessionNameValidationCacheHits = SessionWork.Counters[static_cast<std::size_t>(
									runtime_detail::WorkCounter::NamePreflightCacheHits)],
								.SessionNameProofCalls = SessionWork.Counters[static_cast<std::size_t>(
									runtime_detail::WorkCounter::NamePreflightProofCalls)],
								.SessionNameNonPropertyFallback = SessionWork.Counters[static_cast<std::size_t>(
									runtime_detail::WorkCounter::NamePreflightNonPropertyFallback)],
								.SessionNameNonNameFallback = SessionWork.Counters[static_cast<std::size_t>(
									runtime_detail::WorkCounter::NamePreflightNonNameFallback)],
								.SessionNameNonReplicatedFallback = SessionWork.Counters[static_cast<std::size_t>(
									runtime_detail::WorkCounter::NamePreflightNonReplicatedFallback)],
								.SessionNameStateFallback = SessionWork.Counters[static_cast<std::size_t>(
									runtime_detail::WorkCounter::NamePreflightNameStateFallback)],
								.SessionNameInvalidFallback = SessionWork.Counters[static_cast<std::size_t>(
									runtime_detail::WorkCounter::NamePreflightNameInvalidFallback)],
								.SessionNameAttributeFallback = SessionWork.Counters[static_cast<std::size_t>(
									runtime_detail::WorkCounter::NamePreflightAttributeFallback)],
								.SessionNameFilteredFallback = SessionWork.Counters[static_cast<std::size_t>(
									runtime_detail::WorkCounter::NamePreflightFilteredFallback)],
								.PreQualificationMicroseconds = Microseconds(QualificationStarted - SessionEnded),
							});
#if defined(GARGANTUAN_WITH_GNS)
							if (ClockCalibration)
								ClockCalibration->SetActive(World->GetAttributeValue(
									"ScaleClockActive", ScriptSecurityContext::CoreTrusted()) ==
									std::optional<WireValue>(WireValue(true)));
#endif
							if (ScaleQualification->IsComplete()) Runtime->ProcessService->MarkExit(0);
						}
					}
					if (SessionSmoke) {
						const auto Metrics = Session->GetMetrics();
						const bool ContentProofComplete = ContentLifecycleKey.empty() ||
							(ContentStage == ContentSmokeStage::Complete &&
							 Runtime->CharacterControl->GetAttributeValue("BeforeContentEventObserved").has_value() &&
							 Runtime->CharacterControl->GetAttributeValue("ContentResidentObserved").has_value() &&
							 Runtime->CharacterControl->GetAttributeValue("ContentEvictedObserved").has_value() &&
							 Runtime->CharacterControl->GetAttributeValue("ContentReloadedObserved").has_value() &&
							 Runtime->CharacterControl->GetAttributeValue("RemoteFunctionObserved").has_value());
						if (Metrics.PlayersRemoved >= 1 && Runtime->Players->GetPlayers().empty() && ContentProofComplete)
							Runtime->ProcessService->MarkExit(0);
					}
				}
				if (SessionSmoke && Session && ProfileTicks < 4096) {
					const auto Now = std::chrono::steady_clock::now();
					const auto Metrics = Session->GetMetrics();
					auto Ns = [](auto Duration) { return std::chrono::duration_cast<std::chrono::nanoseconds>(Duration).count(); };
					std::cout << "[Runtime:ServerFrame] "
						<< std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count()
						<< ',' << ++ProfileTicks << ',' << Ns(TickStarted - PreviousTickStarted) << ',' << Ns(EngineStarted - TickStarted)
						<< ',' << Ns(SessionStarted - EngineStarted) << ',' << Ns(Now - SessionStarted)
						<< ',' << Metrics.BaselineEncodeCpuNanoseconds - PreviousSessionMetrics.BaselineEncodeCpuNanoseconds
						<< ',' << Metrics.RelevanceCpuNanoseconds - PreviousSessionMetrics.RelevanceCpuNanoseconds
						<< ',' << Metrics.MaterializationCpuNanoseconds - PreviousSessionMetrics.MaterializationCpuNanoseconds
						<< ',' << Metrics.StructuralTransitionsSelected - PreviousSessionMetrics.StructuralTransitionsSelected
						<< ',' << Metrics.StructuralTransitionsCommitted - PreviousSessionMetrics.StructuralTransitionsCommitted
						<< ',' << Metrics.StructuralPendingEnters + Metrics.StructuralPendingLeaves
						<< ',' << Metrics.StructuralBytesEncoded - PreviousSessionMetrics.StructuralBytesEncoded << '\n';
					PreviousSessionMetrics = Metrics;
				}
				PreviousTickStarted = TickStarted;
				if (!ContentLifecycleKey.empty()) {
					const std::uint64_t ContentHoldTicks = ContentChurnCycles == 0 || CompletedContentCycles <= 1 ? 45 : 6;
					switch (ContentStage) {
					case ContentSmokeStage::WaitingForPeer:
						if (!Session || Session->GetMetrics().ReadyPeers >= 1) {
							const auto State = Runtime->Content->GetState(ContentLifecycleKey);
							if (!State) {
								if (Runtime->Content->IsManifestAvailable())
									throw std::runtime_error(
										"trusted content smoke key is absent from the active package manifest"
									);
								break;
							}
							if (*State == ContentResidencyState::Resident) {
								FirstContentRoot = FindStreamedRoot();
								if (!FirstContentRoot) throw std::runtime_error("Resident content has no authoritative root");
								FirstContentObjectId = FirstContentRoot->GetObjectId();
								const auto SemanticDigest = GetSemanticDigest(FirstContentRoot);
								LOG_INFO(
									App, "[Content:Server] CONTENT_LIFECYCLE_FIRST_RESIDENT Key=%s SemanticDigest=%s",
									ContentLifecycleKey.c_str(), SemanticDigest.c_str()
								);
								std::cout << "[Content:Server] CONTENT_LIFECYCLE_FIRST_RESIDENT Key="
										  << ContentLifecycleKey << " SemanticDigest=" << SemanticDigest
										  << " ElapsedMilliseconds=" << HostElapsedMilliseconds() << '\n';
								if (ContentMode == ContentResidencyMode::FullyResident) {
									std::cout << "[Content:Server] CONTENT_FULLY_RESIDENT_OK Key="
											  << ContentLifecycleKey << " SemanticDigest=" << SemanticDigest << '\n';
									ContentStage = ContentSmokeStage::Complete;
								} else
									ContentStage = ContentSmokeStage::HoldingFirstResident;
								ContentStageTick = Ticks;
							} else {
								// A connected peer can add its Character beneath Workspace before the
								// trusted demand. Reset the comparison set at the demand boundary; the
								// non-Resident state above is the authoritative pre-demand proof.
								BootstrapWorkspaceObjects.clear();
								for (const auto &Child : Runtime->Workspace->GetChildren())
									BootstrapWorkspaceObjects.insert(Child->GetObjectId());
								if (!Runtime->Content->RequestContent(ContentLifecycleKey))
									throw std::runtime_error("trusted content demand was rejected");
								std::cout << "[Content:Server] CONTENT_DEMAND_ISSUED Key=" << ContentLifecycleKey
										  << " ElapsedMilliseconds=" << HostElapsedMilliseconds() << '\n';
								ContentStage = ContentSmokeStage::WaitingForFirstResident;
							}
						}
						break;
					case ContentSmokeStage::WaitingForFirstResident:
						if (Runtime->Content->GetState(ContentLifecycleKey) == ContentResidencyState::Resident) {
							FirstContentRoot = FindStreamedRoot();
							if (!FirstContentRoot) throw std::runtime_error("Resident content has no authoritative root");
							FirstContentObjectId = FirstContentRoot->GetObjectId();
							const auto SemanticDigest = GetSemanticDigest(FirstContentRoot);
							LOG_INFO(
								App, "[Content:Server] CONTENT_LIFECYCLE_FIRST_RESIDENT Key=%s SemanticDigest=%s",
								ContentLifecycleKey.c_str(), SemanticDigest.c_str()
							);
							std::cout << "[Content:Server] CONTENT_LIFECYCLE_FIRST_RESIDENT Key="
									  << ContentLifecycleKey << " SemanticDigest=" << SemanticDigest
									  << " ElapsedMilliseconds=" << HostElapsedMilliseconds() << '\n';
							if (ContentMode == ContentResidencyMode::FullyResident) {
								std::cout << "[Content:Server] CONTENT_FULLY_RESIDENT_OK Key="
										  << ContentLifecycleKey << " SemanticDigest=" << SemanticDigest << '\n';
								ContentStage = ContentSmokeStage::Complete;
							} else
								ContentStage = ContentSmokeStage::HoldingFirstResident;
							ContentStageTick = Ticks;
						}
						break;
					case ContentSmokeStage::HoldingFirstResident:
						// The RSS soak proves one complete network lifecycle first, then
						// churns the authoritative world after that Player disconnects.
						// Continuous peer pressure is measured separately by the scale test.
						if (ContentChurnCycles != 0 && CompletedContentCycles == 1 && Session &&
							Session->GetMetrics().PlayersRemoved == 0) break;
						if (Ticks - ContentStageTick >= ContentHoldTicks) {
							if (!Runtime->Content->ReleaseContent(ContentLifecycleKey))
								throw std::runtime_error("trusted content eviction demand was rejected");
							std::cout << "[Content:Server] CONTENT_EVICTION_ISSUED Key=" << ContentLifecycleKey
									  << " ElapsedMilliseconds=" << HostElapsedMilliseconds() << '\n';
							ContentStage = ContentSmokeStage::WaitingForEviction;
						}
						break;
					case ContentSmokeStage::WaitingForEviction:
						if (const auto State = Runtime->Content->GetState(ContentLifecycleKey);
							State == ContentResidencyState::Available || State == ContentResidencyState::Unavailable) {
							if (!FirstContentRoot->GetDestroyed() || FindStreamedRoot())
								throw std::runtime_error("evicted authoritative content remained attached");
							LOG_INFO(App, "[Content:Server] CONTENT_LIFECYCLE_EVICTED Key=%s", ContentLifecycleKey.c_str());
							std::cout << "[Content:Server] CONTENT_LIFECYCLE_EVICTED Key=" << ContentLifecycleKey << '\n';
							std::cout << "[Content:Server] CONTENT_AUTHORITATIVE_REMOVAL Key=" << ContentLifecycleKey
									  << " ElapsedMilliseconds=" << HostElapsedMilliseconds() << '\n';
							ContentStage = ContentSmokeStage::HoldingEviction;
							ContentStageTick = Ticks;
						}
						break;
					case ContentSmokeStage::HoldingEviction:
						if (Ticks - ContentStageTick >= ContentHoldTicks) {
							if (!Runtime->Content->RequestContent(ContentLifecycleKey))
								throw std::runtime_error("trusted content reload demand was rejected");
							std::cout << "[Content:Server] CONTENT_RELOAD_ISSUED Key=" << ContentLifecycleKey
									  << " ElapsedMilliseconds=" << HostElapsedMilliseconds() << '\n';
							ContentStage = ContentSmokeStage::WaitingForReload;
						}
						break;
					case ContentSmokeStage::WaitingForReload:
						if (Runtime->Content->GetState(ContentLifecycleKey) == ContentResidencyState::Resident) {
							auto ReloadedRoot = FindStreamedRoot();
							if (!ReloadedRoot || ReloadedRoot->GetObjectId() == FirstContentObjectId)
								throw std::runtime_error("content reload reused a stale authoritative lifetime");
							const auto SemanticDigest = GetSemanticDigest(ReloadedRoot);
							LOG_INFO(
								App, "[Content:Server] CONTENT_LIFECYCLE_RELOAD_OK Key=%s SemanticDigest=%s",
								ContentLifecycleKey.c_str(), SemanticDigest.c_str()
							);
							std::cout << "[Content:Server] CONTENT_LIFECYCLE_RELOAD_OK Key="
									  << ContentLifecycleKey << " SemanticDigest=" << SemanticDigest
									  << " ElapsedMilliseconds=" << HostElapsedMilliseconds() << '\n';
							++CompletedContentCycles;
							if (ContentChurnCycles != 0 && CompletedContentCycles < ContentChurnCycles) {
								FirstContentRoot = std::move(ReloadedRoot);
								FirstContentObjectId = FirstContentRoot->GetObjectId();
								ContentStage = ContentSmokeStage::HoldingFirstResident;
								ContentStageTick = Ticks;
							} else if (ContentChurnCycles != 0) {
								if (!Runtime->Content->ReleaseContent(ContentLifecycleKey))
									throw std::runtime_error("trusted final drain was rejected");
								ContentStage = ContentSmokeStage::WaitingForFinalEviction;
							} else ContentStage = ContentSmokeStage::Complete;
							if (ContentChurnCycles != 0) {
								const auto Memory = Runtime->Content->GetMetrics();
								std::cout << "[Content:Churn] cycle=" << CompletedContentCycles
									<< " elapsed_ms=" << HostElapsedMilliseconds() << " cache_bytes=" << Memory.CachedPayloadBytes
									<< " decoded_bytes=" << Memory.DecodedDocumentBytes << " decoded_high_water=" << Memory.DecodedDocumentBytesHighWater
									<< " completion_high_water=" << Memory.CompletedPayloadBytesHighWater
									<< " detached_objects_high_water=" << Memory.DetachedObjectsHighWater
									<< " resident_objects=" << Memory.ResidentPackageObjects << '\n';
							}
						}
						break;
					case ContentSmokeStage::WaitingForFinalEviction:
						if (Runtime->Content->GetState(ContentLifecycleKey) == ContentResidencyState::Unavailable) {
							if (FindStreamedRoot()) throw std::runtime_error("final content drain retained a runtime root");
							ContentStageTick = Ticks;
							ContentStage = ContentSmokeStage::HoldingFinalDrain;
							std::cout << "[Content:Churn] FINAL_DRAIN elapsed_ms=" << HostElapsedMilliseconds() << '\n';
						}
						break;
					case ContentSmokeStage::HoldingFinalDrain:
						if (Ticks - ContentStageTick >= 120) {
							const auto Memory = Runtime->Content->GetMetrics();
							if (Memory.ResidentUnits != 0 || Memory.DecodedDocumentBytes != 0 ||
								Memory.CompletedPayloadBytes != 0 || Runtime->Content->GetActiveRequestCount() != 0)
								throw std::runtime_error("final content drain retained live work");
							std::cout << "[Content:Churn] CONTENT_CHURN_OK cycles=" << CompletedContentCycles << '\n';
							ContentStage = ContentSmokeStage::Complete;
						}
						break;
					case ContentSmokeStage::Complete:
						if (ContentChurnCycles != 0 && !Session) Runtime->ProcessService->MarkExit(0);
						break;
					}
				}
				if (!StopInFlightKey.empty()) {
					if (!StopRequestSubmitted) {
						if (!Runtime->Content->GetState(StopInFlightKey)) {
							if (Runtime->Content->IsManifestAvailable())
								throw std::runtime_error(
									"trusted content smoke key is absent from the active package manifest"
								);
						} else {
							if (!Runtime->Content->RequestContent(StopInFlightKey))
								throw std::runtime_error("trusted in-flight shutdown demand was rejected");
							StopRequestSubmitted = true;
						}
					}
					if (!StopRequestObserved && Runtime->Content->GetActiveRequestCount() > 0) {
					StopRequestObserved = std::chrono::steady_clock::now();
					LOG_INFO(App, "[Content:Server] CONTENT_REQUEST_IN_FLIGHT Key=%s", StopInFlightKey.c_str());
					std::cout << "[Content:Server] CONTENT_REQUEST_IN_FLIGHT Key=" << StopInFlightKey << '\n';
					}
					if (StopRequestObserved &&
						std::chrono::steady_clock::now() - *StopRequestObserved >= std::chrono::milliseconds(250))
						Runtime->ProcessService->MarkExit(0);
				}
				// Lifecycle deadlines advance even when this host has no tick limit.
				++Ticks;
				if (MaximumTicks > 0 && Ticks >= static_cast<std::uint64_t>(MaximumTicks)) {
					const bool ContentIncomplete = !ContentLifecycleKey.empty() && ContentStage != ContentSmokeStage::Complete;
					const bool FarmIncomplete = FarmMode && (FarmReadyHighWater != static_cast<std::size_t>(FarmPeers) ||
						FarmIdentities.size() != static_cast<std::size_t>(FarmPeers) || FarmIdentityConflict ||
						(ScaleQualification && !ScaleQualification->IsComplete()));
					Runtime->ProcessService->MarkExit(SessionSmoke ? 8 : (FarmIncomplete ? 10 : (ContentIncomplete ? 9 : 0)));
				}
				if (ServerTickEvidence) ServerTickEvidence->EndTick(Runtime->GetSimulationTick());
				if (BindEndpoint) {
					TickDeadline += std::chrono::microseconds(16'667);
					const auto Now = std::chrono::steady_clock::now();
#if defined(GARGANTUAN_WORK_TRACE)
					TraceFrame.SetDeadline(TickDeadline, Now);
					runtime_detail::WorkScope Pacing(runtime_detail::WorkPhase::HostFramePacing);
#endif
					MarkExecutionStage(detail::FarmD03FirstFault::Stage::Sleep, Now);
					if (TickDeadline > Now)
						std::this_thread::sleep_until(TickDeadline);
					else if (Now - TickDeadline > std::chrono::milliseconds(250))
						TickDeadline = Now;
				} else if (!ContentLifecycleKey.empty() || !StopInFlightKey.empty())
					std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}

			// A managed exit closes the native listener before any post-loop
			// accounting, and before Engine or content-provider teardown.
			if (Managed) {
				RequestManagedDrain();
				StopSession();
			}
			if (ScaleQualification) ScaleQualification->DumpRecoveryEvidence();
			if (AdmissionEvidence) AdmissionEvidence->Dump();
			if (PublicationEvidence) PublicationEvidence->Dump();
			if (ServerTickEvidence) ServerTickEvidence->Dump();
			int ExitCode = Runtime->ProcessService->ExitCode;
			if (AdmissionEvidence && !AdmissionEvidence->Valid()) ExitCode = 10;
			if (PublicationEvidence && !PublicationEvidence->Valid()) ExitCode = 10;
			if (ServerTickEvidence && !ServerTickEvidence->Valid()) ExitCode = 10;
			if (ExecutionFault && ExecutionFault->Failed()) ExitCode = 10;
			if (F1Evidence && !F1Evidence->Valid()) ExitCode = 10;
			if (F1Evidence) {
				F1Evidence->Write(std::cout, FarmRunId);
				F1EvidenceWritten = true;
			}
			if (FarmMode && (FarmReadyHighWater != static_cast<std::size_t>(FarmPeers) ||
				FarmIdentities.size() != static_cast<std::size_t>(FarmPeers) || FarmIdentityConflict ||
				(ScaleQualification && !ScaleQualification->IsComplete())))
				ExitCode = 10;
			if (FarmMode)
				std::cout << "[Qualification:Server] event=result run=" << FarmRunId
					<< " provider=" << ProviderName << " expected=" << FarmPeers
					<< " ready_high_water=" << FarmReadyHighWater
					<< " unique_ready=" << FarmIdentities.size()
					<< " identity_conflict=" << FarmIdentityConflict
					<< " exit=" << ExitCode << '\n';
			if (AdmissionEvidence)
				std::cout << "[Qualification:Admission] event=evidence_result run=" << FarmRunId
					<< " file=admission-fairness.tsv events=" << AdmissionEvidence->Count()
					<< " bytes=" << AdmissionEvidence->BytesWritten()
					<< " overflow=" << AdmissionEvidence->Overflowed()
					<< " write_failed=" << AdmissionEvidence->Failed() << '\n';
			if (PublicationEvidence)
				std::cout << "[Qualification:Publication] event=evidence_result run=" << FarmRunId
					<< " file=publication-service.bin records=" << PublicationEvidence->Count()
					<< " bytes=" << PublicationEvidence->BytesWritten()
					<< " overflow=" << PublicationEvidence->Overflowed()
					<< " decode_failures=" << PublicationEvidence->Failures()
					<< " valid=" << PublicationEvidence->Valid() << '\n';
			if (Session && HostConfiguration.ReliableService) {
				const auto Metrics = Session->GetMetrics();
				const auto &M = Metrics.ReliableAdmission;
				if (FarmMode)
					std::cout << "[Qualification:Admission] event=result run=" << FarmRunId
						<< " accepted=" << M.AcceptedBytes
						<< " retired=" << M.VerifiedAttributedRetirement
						<< " terminal_release=" << M.TerminalReleasedBytes
						<< " outstanding=" << M.OutstandingBytes
						<< " outstanding_high=" << M.OutstandingHighWater
						<< " active_grants=" << M.ActiveDrainGrants
						<< " grants_high=" << M.DrainGrantsHighWater
						<< " grant_deferrals=" << M.GrantDeferrals
						<< " funded_deferrals=" << M.FundedDeferrals
						<< " credit_deferrals=" << M.CreditDeferrals
						<< " fairness_deferrals=" << M.FairnessDeferrals
						<< " max_wait_us=" << M.MaximumAdmissionWaitMicroseconds
						<< " peer_backlog_high=" << M.PeerBacklogHighWater
						<< " global_backlog_high=" << M.GlobalBacklogHighWater
						<< " peer_credit_high=" << M.PeerCreditHighWater
						<< " global_credit_high=" << M.GlobalCreditHighWater
						<< " fairness_rotations=" << Metrics.StructuralPeerFairnessRotations
						<< " pending_enters=" << Metrics.StructuralPendingEnters
						<< " pending_leaves=" << Metrics.StructuralPendingLeaves
						<< " materialization_backlog=" << Metrics.MaterializationBacklog
						<< " journal_backlog=" << Metrics.JournalBacklogRecords
						<< " structural_active_peers=" << Metrics.StructuralActivePeers
						<< " oldest_pending_ticks=" << Metrics.StructuralOldestPendingAgeTicks
						<< " backlog_failures=" << Metrics.StructuralBacklogLimitFailures
						<< " journal_failures=" << Metrics.StructuralJournalLagFailures << '\n';
				std::cout << "[Network:Admission] accepted=" << M.AcceptedBytes << " reserved=" << M.ReservedBytes
					<< " rolledBack=" << M.RolledBackBytes << " creditDeferrals=" << M.CreditDeferrals
					<< " sizeDeferrals=" << M.SizeDeferrals << " deferredByteAttempts=" << M.DeferredBytes
					<< " backlogDeferrals=" << M.BacklogDeferrals << " feedbackDeferrals=" << M.FeedbackDeferrals
					<< " fairnessDeferrals=" << M.FairnessDeferrals << " waitMaxUs=" << M.MaximumAdmissionWaitMicroseconds
					<< " peerBacklogHigh=" << M.PeerBacklogHighWater << " globalBacklogHigh=" << M.GlobalBacklogHighWater
					<< " peerCreditHigh=" << M.PeerCreditHighWater << " globalCreditHigh=" << M.GlobalCreditHighWater
					<< " peerStates=" << Metrics.ReliableAdmissionPeerStates << " logicalBytes=" << Metrics.ReliableAdmissionLogicalBytes << '\n';
			}
			if (Runtime->Content) {
				const auto Metrics = Runtime->Content->GetMetrics();
				LOG_INFO(
					App,
					"[Content:Server] requests=%llu acquisitions=%llu admissions=%llu evictions=%llu failures=%llu "
					"cancellations=%llu stale=%llu provider_us=%llu verification_us=%llu preparation_us=%llu commit_us=%llu",
					static_cast<unsigned long long>(Metrics.Requests),
					static_cast<unsigned long long>(Metrics.Acquisitions),
					static_cast<unsigned long long>(Metrics.Admissions),
					static_cast<unsigned long long>(Metrics.Evictions),
					static_cast<unsigned long long>(Metrics.Failures),
					static_cast<unsigned long long>(Metrics.Cancellations),
					static_cast<unsigned long long>(Metrics.StaleCompletionsRejected),
					static_cast<unsigned long long>(Metrics.Timing.Provider.TotalMicroseconds),
					static_cast<unsigned long long>(Metrics.Timing.Verification.TotalMicroseconds),
					static_cast<unsigned long long>(Metrics.Timing.Preparation.TotalMicroseconds),
					static_cast<unsigned long long>(Metrics.Timing.Commit.TotalMicroseconds)
				);
				std::cout << "[Content:Server] requests=" << Metrics.Requests
						  << " acquisitions=" << Metrics.Acquisitions
						  << " admissions=" << Metrics.Admissions
						  << " evictions=" << Metrics.Evictions
						  << " failures=" << Metrics.Failures
						  << " cancellations=" << Metrics.Cancellations
						  << " stale=" << Metrics.StaleCompletionsRejected
						  << " provider_us=" << Metrics.Timing.Provider.TotalMicroseconds
						  << " verification_us=" << Metrics.Timing.Verification.TotalMicroseconds
						  << " preparation_us=" << Metrics.Timing.Preparation.TotalMicroseconds
						  << " commit_us=" << Metrics.Timing.Commit.TotalMicroseconds
						  << " accepted_to_queued_us=" << Metrics.Timing.AcceptedToQueued.TotalMicroseconds
						  << " queued_to_provider_us=" << Metrics.Timing.QueuedToProviderStart.TotalMicroseconds
						  << " verification_to_preparation_us="
						  << Metrics.Timing.VerificationToPreparation.TotalMicroseconds
						  << " preparation_to_commit_us=" << Metrics.Timing.PreparationToCommit.TotalMicroseconds
						  << " end_to_end_us=" << Metrics.Timing.EndToEnd.TotalMicroseconds
						  << " step_us=" << Metrics.Timing.Step.TotalMicroseconds << '\n';
			}
			const auto ShutdownStarted = std::chrono::steady_clock::now();
			detail::FarmLifecycleEvidence Lifecycle;
			LOG_INFO(App, "[Runtime:Server] Stopping peer acceptance and game session");
			RequestManagedDrain();
			StopSession();
			if (FarmScaleWorkload && Session) Lifecycle.ObserveSession(*Session);
			Session.reset();
			LOG_INFO(App, "[Runtime:Server] Stopping authoritative runtime and content provider");
			if (PrivateControl) {
				if (const auto Storage = Runtime->Script->GetPersistenceRuntime()) {
					auto Status = Storage->PollWriteDrain(Writer != nullptr);
					const auto Deadline = std::chrono::steady_clock::now() + PersistenceRuntime::MaximumDeadline + std::chrono::seconds(1);
					while (Status == PersistenceStatus::Pending && std::chrono::steady_clock::now() < Deadline) {
						std::this_thread::sleep_for(std::chrono::milliseconds(2));
						Status = Storage->PollWriteDrain(Writer != nullptr);
					}
					if (Status != PersistenceStatus::Ok) {
						std::cerr << "[Lifecycle:Storage] Private server drain " << GetPersistenceStatusName(Status) << '\n';
						ExitCode = Status == PersistenceStatus::Pending || Status == PersistenceStatus::UnknownOutcome ? 30 : 29;
					}
				}
			}
			Runtime->Destroy();
			if (FarmScaleWorkload) {
				Lifecycle.ObserveContent(Runtime->Content.get());
				Lifecycle.Write(std::cout, FarmRunId, "server", -1, 0);
				if (!Lifecycle.Valid() || !Lifecycle.ContentPresent) ExitCode = 18;
			}
			Runtime.reset();
			if (ManagedListening) {
				HostConfiguration.ManagedLifecycle->OnStopped();
				ManagedListening = false;
			}
			if (ManagedAuthorityLost && ExitCode == 0) {
				std::cerr << "[Runtime:ManagedServer] reason=authority-lost\n";
				ExitCode = 7;
			}
#if defined(GARGANTUAN_WITH_GNS)
			if (ServiceTimingEvidence) {
				FarmTransport.reset(); // Last transport owner: native shutdown/join.
				const bool Stopped = ServiceTimingEvidence->Stop();
				if (ExecutionTimingOutput.is_open()) {
					ServiceTimingEvidence->Write(ExecutionTimingOutput, FarmRunId, Stopped);
					ExecutionTimingOutput.flush();
					if (!ExecutionTimingOutput) ExitCode = 10;
				}
				ServiceTimingEvidence->Write(std::cout, FarmRunId, Stopped);
			}
#endif
			std::cout << "[Runtime:Server] ShutdownMicroseconds="
					  << std::chrono::duration_cast<std::chrono::microseconds>(
							 std::chrono::steady_clock::now() - ShutdownStarted
						 ).count()
					  << '\n';
#if defined(GARGANTUAN_WORK_TRACE)
			WorkTrace.Write();
#endif
			return ExitCode;
		} catch (const std::exception &Error) {
			const bool CapturedExecutionFault = ExecutionFault && ExecutionFault->HasFault();
			if (!CapturedExecutionFault)
				std::cerr << "GargantuanServer stopped because packaged runtime startup failed: " << Error.what() << '\n';
			if (F1Evidence && !F1EvidenceWritten) {
				if (CapturedExecutionFault && ExecutionTimingOutput.is_open()) {
					F1Evidence->Write(ExecutionTimingOutput, FarmRunId);
					ExecutionTimingOutput.flush();
				} else {
					F1Evidence->Write(std::cout, FarmRunId);
					std::cout.flush();
				}
			}
			F1Evidence.reset(); // Restore the borrowed previous sink before teardown.
			RequestManagedDrain();
			StopSession();
			Session.reset();
			if (Runtime) Runtime->Destroy();
			Runtime.reset();
			if (ManagedListening) {
				HostConfiguration.ManagedLifecycle->OnStopped();
				ManagedListening = false;
			}
#if defined(GARGANTUAN_WITH_GNS)
			if (ServiceTimingEvidence) {
				FarmTransport.reset();
				const bool Stopped = ServiceTimingEvidence->Stop();
				if (ExecutionTimingOutput.is_open()) {
					ServiceTimingEvidence->Write(ExecutionTimingOutput, FarmRunId, Stopped);
					ExecutionTimingOutput.flush();
				}
				ServiceTimingEvidence->Write(std::cout, FarmRunId, Stopped);
			}
#endif
			if (CapturedExecutionFault)
				std::cerr << "GargantuanServer stopped because packaged runtime startup failed: " << Error.what() << '\n';
			return dynamic_cast<const WorldInUse *>(&Error) ? 27 : 7;
		}
	}
}
