#include "gargantuan/Engine.hpp"
#include "gargantuan/population/PopulationBindings.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "runtime/PublicationLatencyDiagnostics.hpp"
#include "runtime/RuntimeWorkDiagnostics.hpp"
#include "terrain/TerrainMaterialPalette.hpp"
#include "terrain/SourceResidency.hpp"
#include "terrain/ThroughputTrace.hpp"
#include "gargantuan/Log.hpp"
#include "gargantuan/Profiler.hpp"
#include "gargantuan/classes/Animator.hpp"
#include "gargantuan/classes/Attachment.hpp"
#include "gargantuan/classes/Character.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/FileLink.hpp"
#include "gargantuan/classes/Instance.hpp"
#include "gargantuan/classes/KinematicCharacter.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/classes/Sound.hpp"
#include "gargantuan/filesystem/Paths.hpp"
#include "gargantuan/filesystem/SourceMount.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/PlayerVisualDistance.hpp"
#include "gargantuan/render/Renderer.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/services/AudioMixService.hpp"
#include "gargantuan/services/UserInputService.hpp"
#include "gargantuan/services/InputService.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <chrono>
#include <filesystem>
#include <glm/glm.hpp>
#include <limits>
#include <lua.h>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

namespace gargantuan {
	PlayerVisualDistanceState PlayerVisualDistanceObservation::Observe() const {
		if (GetCurrentExecutionDomain()!=ExecutionDomain::Main) return {};
		const auto VM=Runtime.lock(); const auto HostProcess=Process.lock();
		const auto Space=View.lock(); const auto Target=World.lock(); const auto Default=DefaultWorld.lock();
		if (!Distance.VisualDistanceAvailable || !VM || VM->IsStopping() || !HostProcess || !HostProcess->Alive ||
			HostProcess->GetDestroyed() || HostProcess->IsDestroying() || HostProcess->GetDataModel()!=VM->DataModel ||
			!Space || !Target || !Default || Space->GetDestroyed() || Space->IsDestroying() ||
			Target->GetDestroyed() || Target->IsDestroying() || !VM->DataModel || VM->DataModel->GetDestroyed() || VM->DataModel->IsDestroying() ||
			Space->GetDataModel()!=VM->DataModel || ObjectRegistry::Get().Lookup(WorldId)!=Target ||
			Target->GetSpatialActivation()!=Activation || Target->GetVisualPolicyRevision()!=PolicyRevision) return {};
		const auto Selected=Space->GetCurrentSpatialRegion();
		const std::shared_ptr<WorldRoot> Current=Selected?*Selected:Default;
		if (Current!=Target || (Target!=Default && SpatialRegion::FindAttachedWorld(*Target)!=VM->DataModel)) return {};
		terrain::trace::Scope ObservationTrace("PlayerVisualDiagnostics");
		const auto Info=Target->GetTerrainVisualInfo();
		auto Result=Distance;
		Result.VisualTerrainDiagnosticsAvailable=Info.Available;
		Result.VisualCapacityLimited=Info.CapacityLimited; Result.VisualPreparationUnsupported=Info.PreparationUnsupported;
		Result.VisualTargets=Info.Targets; Result.VisualReadyTargets=Info.Ready;
		Result.VisualLeaves=Info.Leaves; Result.VisualJobs=Info.Jobs;
		Result.VisualBytes=Info.Bytes; Result.VisualFailures=Info.Failures;
		return Result;
	}

	Engine::Engine(
		std::shared_ptr<gargantuan::DataModel> game,
		BaseRenderer *renderer,
		std::function<void(std::string, std::string)> RuntimeDiagnostic,
		EngineProviderConfiguration ProviderConfiguration
	)
		: DataModel(game), Renderer(renderer),
		  Script(std::make_shared<class ScriptEngine>(
			  game, std::move(RuntimeDiagnostic), ProviderConfiguration.Mode, ProviderConfiguration.Limits
		  )),
		  Workspace(GetService<gargantuan::Workspace>()),
		  WorldRoot(std::static_pointer_cast<gargantuan::WorldRoot>(Workspace)),
		  RunService(GetService<gargantuan::RunService>()), ProcessService(GetService<gargantuan::ProcessService>()),
		  UserInputService(GetService<gargantuan::UserInputService>()), ActionMap(GetService<gargantuan::ActionMap>()),
		  Input(GetService<gargantuan::InputService>()),
		  Assets(GetService<gargantuan::AssetService>()),
		  CharacterControl(GetService<gargantuan::CharacterControlService>()),
		  Animation(
			  std::make_unique<AnimationRuntime>(
				  Assets,
				  [](std::string Code, std::string Message) {
					  LOG_WARN(App, "[Animation:Runtime] %s: %s", Code.c_str(), Message.c_str());
				  },
				  AnimationRuntimeOptions{
					  .CpuSkinningFallback = Renderer && Renderer->GetCapabilities().Graphical &&
											 !Renderer->GetCapabilities().GpuSkinning,
				  }
			  )
		  ),
		  Spatial(
			  std::make_shared<SemanticSpatialResolver>(
				  Assets,
				  Animation.get(),
				  [](std::string Code, std::string Message) {
					  LOG_WARN(App, "[Spatial:Semantic] %s: %s", Code.c_str(), Message.c_str());
				  }
			  )
		  ),
		  Audio(
			  std::make_unique<AudioRuntime>(
				  Assets,
				  ProviderConfiguration.AudioEnabled && ProviderConfiguration.Mode != RuntimeMode::NetworkServer
					  ? (ProviderConfiguration.AudioOutput ? ProviderConfiguration.AudioOutput->OpenStream() : CreateSdlAudioBackend()) : nullptr,
				  [](std::string Code, std::string Message) {
					  LOG_WARN(App, "[Audio:Runtime] %s: %s", Code.c_str(), Message.c_str());
				  },
				  Spatial
			  )
		  ),
		  Entitlements(GetService<gargantuan::EntitlementService>()),
		  Interaction(GetService<gargantuan::InteractionService>()), Lighting(GetService<gargantuan::Lighting>()),
		  Players(GetService<gargantuan::Players>()) {
		// All members exist here, but ~Engine does not run if this body throws.
		// Unwind runtime bindings while their Engine/VM/renderer are still alive,
		// before automatic member destruction can leave callbacks in the world.
		struct ConstructionLifetime final {
			Engine &Runtime;
			bool Complete = false;
			~ConstructionLifetime() { if (!Complete) Runtime.Destroy(); }
		} Construction{*this};
		// An embedded VM may open before this live world's default services are materialized.
		StackValue<std::shared_ptr<Instance>>::Push(Script->L, Workspace);
		lua_setglobal(Script->L, "workspace");
		if (ProviderConfiguration.Mode != RuntimeMode::Offline)
			NetworkSpatialProfile = DataModel->AcquireDefaultNetworkSpatialProfile(ProviderConfiguration.AdmitSpatialContent);
		WorldRoot->RequiresSpatialMotionProof = NetworkSpatialProfile && NetworkSpatialProfile->SpatialContent;
		std::shared_ptr<const terrain::TerrainMaterialPalette> TerrainPalette;
		bool TerrainVisualDensity = ProviderConfiguration.ExperimentalTerrainVisualDensity;
		if (ProviderConfiguration.Mode != RuntimeMode::NetworkServer) {
			if (const auto Setting = Workspace->GetAttributeValue("TerrainVisualDensity"))
				if (const auto Enabled = std::get_if<bool>(&*Setting)) TerrainVisualDensity |= *Enabled;
			auto ProjectPalette = terrain::ResolveTerrainMaterialBindings(*Workspace, *Assets);
			if (ProjectPalette) {
				TerrainPalette = std::move(*ProjectPalette);
				if (TerrainPalette) LOG_INFO(App, "[Terrain:Material] Loaded project terrain tint bindings");
			} else {
				LOG_WARN(App, "[Terrain:Material] Using built-in tint because the project palette could not be resolved");
			}
		}
		WorldRoot->InitializeTerrainRuntime(ProviderConfiguration.Mode, ProviderConfiguration.AdmitNetworkTerrain,
			TerrainVisualDensity, TerrainPalette);
		if (ProviderConfiguration.Mode != RuntimeMode::NetworkServer) {
			auto Mixer = std::dynamic_pointer_cast<AudioMixService>(DataModel->FindFirstChildOfClass("AudioMixService", false));
			if (!Mixer) {
				Mixer = std::make_shared<AudioMixService>();
				Mixer->SetName("AudioMixService");
				Mixer->SetParent(DataModel);
			}
			Mixer->SetArchivable(false);
			Audio->AttachMixService(Mixer, ProviderConfiguration.Mode);
		}
		RenderPublishing.SetSpatialResolver(Spatial);
		if (ProviderConfiguration.Mode != RuntimeMode::NetworkClient)
			Script->ConfigurePersistence(std::move(ProviderConfiguration.Persistence));
		WorldRoot->BindTerrainSource(Script->GetPersistenceRuntime());
		if (ProviderConfiguration.Entitlements &&
			!Entitlements->ConfigureProvider(std::move(ProviderConfiguration.Entitlements)))
			LOG_WARN(
				App, "[Backend:Entitlements] configured provider did not become ready; offline semantics remain active"
			);
		CharacterControl->ConfigureRuntime(ProviderConfiguration.Mode);
		const auto DefaultGuiFont = Paths::GetExecutableDirectory() / "runtime" / "GargantuanSans.ttf";
		ActionMap->AttachInputService(UserInputService);
		if (ProviderConfiguration.Mode == RuntimeMode::Offline)
			Players->InitializeLocalPlayer();
		else if (ProviderConfiguration.Mode == RuntimeMode::NetworkClient && !Players->GetLocalPlayer())
			throw std::runtime_error(
				"[Player:Session] Network client runtime requires a trusted LocalPlayer association"
			);
		Interaction->AttachRuntime(
			DataModel, Players, ActionMap, Spatial,
			Renderer && Renderer->GetCapabilities().Graphical &&
				(dynamic_cast<HeadlessRenderer *>(Renderer) == nullptr || ProviderConfiguration.EnableDefaultInteractionPresentation)
		);
		Assets->ConfigureBuiltInFont(DefaultGuiFont);
		Gui = std::make_shared<GuiRuntime>(DataModel, DefaultGuiFont);
		if (Renderer) {
			const auto [Width, Height] = Renderer->GetViewportSize();
			Gui->SetViewport({Width, Height, 1.0f, {}});
		}
		if (DataModel->Filesystem) ProjectSources = std::make_unique<SourceMount>(*DataModel->Filesystem);

		const auto Activate = [this, Mode = ProviderConfiguration.Mode, TerrainVisualDensity,
			TerrainPalette = std::move(TerrainPalette)](
			const std::shared_ptr<Instance> &inst, std::vector<std::shared_ptr<FileLink>> *PendingLinks = nullptr
		) {
			if (Destroyed || !Script || Script->IsStopping() || inst->GetDestroyed() || inst->IsDestroying()) return;
			runtime_detail::WorkScope Work(runtime_detail::WorkPhase::EngineActivation);
			if (const auto Region = std::dynamic_pointer_cast<SpatialRegion>(inst);
				Region && SpatialRegion::FindAttachedWorld(*Region) == DataModel) {
				if (Mode != RuntimeMode::Offline && !DataModel->SupportsNetworkSpatialContent())
					throw std::runtime_error("[Spatial:Terrain] This network session cannot admit a spatial domain");
				Region->RequiresSpatialMotionProof = WorldRoot->RequiresSpatialMotionProof;
				Region->SpatialMotionAdmission = WorldRoot->SpatialMotionAdmission;
				(void)Region->GetTerrain();
				Region->InitializeTerrainRuntime(Mode, Mode != RuntimeMode::Offline && DataModel->SupportsNetworkSpatialContent(),
					TerrainVisualDensity, TerrainPalette);
				Region->BindTerrainSource(Script->GetPersistenceRuntime());
			}
			if (auto script = std::dynamic_pointer_cast<gargantuan::Script>(inst)) {
				// A prior synchronous listener can already have detached this script.
				if (script->IsDescendantOf(DataModel)) Script->ScriptQueue.insert(script);
			}
			if (auto SoundValue = std::dynamic_pointer_cast<gargantuan::Sound>(inst)) Audio->RegisterSound(SoundValue);
			if (auto AnimatorValue = std::dynamic_pointer_cast<gargantuan::Animator>(inst))
				Animation->RegisterAnimator(AnimatorValue);
			if (auto AttachmentValue = std::dynamic_pointer_cast<gargantuan::Attachment>(inst))
				Spatial->RegisterAttachment(AttachmentValue);

			if (auto link = std::dynamic_pointer_cast<gargantuan::FileLink>(inst)) {
				if (PendingLinks) {
					PendingLinks->push_back(std::move(link));
					return;
				}
				if (!link->IsDescendantOf(DataModel)) return;
				if (!ProjectSources) {
					LOG_WARN(
						App,
						"[Project:SourceMount] FileLink '%s' has no project filesystem mount",
						inst->GetFullName().c_str()
					);
					return;
				}
				auto Result = link->Synchronize(*ProjectSources);
				if (!Result)
					LOG_WARN(
						App,
						"[Project:SourceMount] FileLink '%s' failed: %s",
						inst->GetFullName().c_str(),
						Result.error().Format().c_str()
					);
			}
		};

		// Own both subscriptions before activation can publish or retire descendants.
		// ConstructionLifetime disconnects them even if activation throws.
		DescendantAddedConnection = DataModel->DescendantAdded->Connect(Activate);
		DescendantRemovedConnection = DataModel->DescendantRemoved->Connect([this](std::shared_ptr<Instance> inst) {
			if (!Script || Script->IsStopping()) return;
			if (auto script = std::dynamic_pointer_cast<gargantuan::Script>(inst)) Script->ScriptQueue.erase(script);
		});
		DataModelDestroyingConnection = DataModel->Destroying->Once([this](std::monostate) { Destroy(); });
		// FileLink imports siblings synchronously. Finish the initial walk first so
		// replacements leave the queue through removal and imports enter only via add.
		std::vector<std::shared_ptr<FileLink>> StartupLinks;
		for (const auto &Child : DataModel->GetDescendants()) Activate(Child, &StartupLinks);
		for (const auto &Link : StartupLinks) Activate(Link);
		if (Destroyed) throw std::runtime_error("[Runtime:Activation] DataModel destroyed during startup");
		PreloadContent = ProviderConfiguration.Content &&
			ProviderConfiguration.Content->Mode == ContentResidencyMode::FullyResident;
		StreamingDiagnosticsEnabled = ProviderConfiguration.EnableStreamingDiagnostics;
		ResidencyPolicyEnabled = ProviderConfiguration.Mode == RuntimeMode::NetworkServer &&
			ProviderConfiguration.EnableResidencyDemandPolicy && ProviderConfiguration.Content &&
			ProviderConfiguration.Content->Mode == ContentResidencyMode::OnDemand;
		StartupDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
		if (ProviderConfiguration.Content) {
			Content = std::make_unique<ContentAvailabilityService>(
				DataModel,
				Workspace,
				std::move(*ProviderConfiguration.Content),
				[](std::string Code, std::string Message) {
					LOG_WARN(App, "[Content:Availability] %s: %s", Code.c_str(), Message.c_str());
				}
			);
		}
		StartupMode = ProviderConfiguration.Mode;
		if (!ProviderConfiguration.DeferStartup)
			while (!AdvanceStartup()) std::this_thread::yield();
		Construction.Complete = true;
	}

	bool Engine::AdvanceStartup() {
		if (!StartupMode || Destroyed) return true;
		if (PreloadContent && !Content->IsFullyResident()) {
			Content->Step();
			if (std::chrono::steady_clock::now() >= StartupDeadline || Content->GetMetrics().Failures)
				throw std::runtime_error("[Content:Availability] fully resident package bootstrap failed");
			if (!Content->IsFullyResident()) return false;
		}
		const auto Mode = *StartupMode;
		StartupMode.reset();
		Script->RunBootstrapScript(Players->StartDefaultRuntime(Mode));
		if (!Destroyed) Interaction->StartDefaultRuntime();
		LOG_INFO(App, "Constructed engine");
		return true;
	}

	Engine::~Engine() {
		Destroy();
	}

	void Engine::Destroy() {
		if (Destroyed) return;
		Destroyed = true;
		PlayerVisualObservation={};
		NetworkSpatialProfile.reset();
		LOG_INFO(App, "Destroying engine");
		if (DataModelDestroyingConnection) {
			DataModelDestroyingConnection->Disconnect();
			DataModelDestroyingConnection.reset();
		}
		if (DescendantAddedConnection) {
			DescendantAddedConnection->Disconnect();
			DescendantAddedConnection.reset();
		}
		if (DescendantRemovedConnection) {
			DescendantRemovedConnection->Disconnect();
			DescendantRemovedConnection.reset();
		}
		if (Script) Script->ShutdownRuntime();
		if (ResidencyPolicy) ResidencyPolicy->Stop(Content.get());
		ResidencyPolicy.reset();
		// Preparation owns immutable metadata only. Join before Engine teardown;
		// stopped work never publishes even if native code stopped Content first.
		if (ResidencyPolicyPreparation.valid()) {
			ResidencyPolicyPreparation.wait();
			ResidencyPolicyPreparation = {};
		}
		ResidencyPolicyManifest.reset();
		if (Content) Content->Stop();
		if (Interaction && !Interaction->GetDestroyed()) Interaction->ShutdownRuntime();
		if (Players && !Players->GetDestroyed()) Players->ShutdownRuntime();
		if (CharacterControl && !CharacterControl->GetDestroyed()) CharacterControl->DetachRuntime();
		if (ActionMap && !ActionMap->GetDestroyed()) ActionMap->Reset();
		if (Audio) Audio->Shutdown();
		if (Spatial) Spatial->Shutdown();
		if (Animation) Animation->Shutdown();
		if (Gui) Gui->ClearTransientState();
		Gui.reset();
		if (Renderer) Renderer->Destroy();
		if (WorldRoot && !WorldRoot->GetDestroyed()) WorldRoot->Destroy();
		if (Entitlements && !Entitlements->GetDestroyed()) {
			Entitlements->DetachAsyncRuntime();
			Entitlements->ShutdownProviderRuntime();
		}
		Script.reset();
	}

	float Engine::GetDeltaTime() {
		return std::chrono::duration<float>(CurrentTick - LastTick).count();
	}

	void Engine::SetDevelopmentClock(std::function<std::chrono::steady_clock::time_point()> Clock) {
		Script->Threads.SetDevelopmentClock(Clock);
		DevelopmentClock = std::move(Clock);
	}

	HostEventResult Engine::ProcessEvent(const HostEvent &Event) {
		HostEventResult Result;
		if (Destroyed) return Result;
		// GUI callbacks can destroy the Engine from inside ProcessEvent.
		auto ActiveGui = Gui;
		if (const auto *Resize = std::get_if<WindowResizeEvent>(&Event)) {
			Renderer->Resize(static_cast<int>(Resize->Width), static_cast<int>(Resize->Height));
			if (Destroyed) return Result;
			RenderPublishing.RequestFullResync();
			if (ActiveGui) ActiveGui->SetViewport({Resize->Width, Resize->Height, 1.0f, {}});
			if (Destroyed) return Result;
			Workspace->GetCurrentCamera()->SetViewportSize(Vector2(Resize->Width, Resize->Height));
			return Result;
		}
		if (std::holds_alternative<WindowCloseEvent>(Event)) {
			LOG_INFO(App, "Stopping engine");
			ProcessService->MarkExit(0);
			return Result;
		}
		if (const auto *Focus = std::get_if<FocusEvent>(&Event); Focus && !Focus->Focused && Interaction)
			Interaction->CancelInput();
		if (Destroyed) return Result;

		Result.Consumed = UserInputService->ProcessEvent(Event);
		if (Destroyed) return Result;
		const bool GuiConsumed = ActiveGui && ActiveGui->ProcessEvent(Event);
		Result.Consumed = GuiConsumed || Result.Consumed;
		if (Destroyed) return Result;
		Result.Consumed = Input->ProcessEvent(Event, GuiConsumed) || Result.Consumed;
		if (Destroyed) return Result;
		if (!Result.Consumed) Result.Command = Workspace->GetCurrentCamera()->ProcessEvent(Event);
		if (Destroyed) { Result.Command.reset(); return Result; }
		if (auto InputCommand = UserInputService->SynchronizeMouseBehavior()) Result.Command = InputCommand;
		if (Destroyed) { Result.Command.reset(); return Result; }
		if (ActiveGui)
			if (auto TextInputCommand = ActiveGui->SynchronizeTextInput()) Result.Command = TextInputCommand;
		if (Destroyed) Result.Command.reset();
		return Result;
	}

	bool Engine::ReplaceEntitlementProvider(std::shared_ptr<IEntitlementProvider> Provider) {
		return Entitlements && !Entitlements->GetDestroyed() && Entitlements->ConfigureProvider(std::move(Provider));
	}

	void Engine::SetStreamingDiagnosticsEnabled(bool Enabled) {
		if (ResidencyPolicy) ResidencyPolicy->SetDiagnosticsEnabled(Enabled);
		StreamingDiagnosticsEnabled = Enabled;
		if (!Enabled) LastContentStepNanoseconds = 0;
	}

	bool Engine::SetPlayerVisualDistance(double Requested) noexcept {
		if (GetCurrentExecutionDomain()!=ExecutionDomain::Main || Destroyed || !IsValidPlayerVisualDistance(Requested)) return false;
		RequestedPlayerVisualDistance=Requested;
		return true;
	}
	PlayerVisualDistanceObservation Engine::GetPlayerVisualDistanceObservation() const {
		if(GetCurrentExecutionDomain()!=ExecutionDomain::Main || Destroyed) return {};
		return PlayerVisualObservation;
	}

	StreamingDiagnostics Engine::GetStreamingDiagnostics(ResidencyDiagnosticQuery Query) const {
		if (Query.MaximumUnits > MaximumResidencyDiagnosticUnits ||
			Query.MaximumTimingSamples > MaximumResidencyDiagnosticSamples || Query.StartIndex > MaximumPackageContentUnits)
			throw std::invalid_argument("[Content:StreamingDiagnostics] query exceeds native limits");
		StreamingDiagnostics Result;
		Result.Enabled = StreamingDiagnosticsEnabled;
		if (!StreamingDiagnosticsEnabled) return Result;
		Result.SimulationTick = SimulationTick;
		Result.ContentConfigured = Content != nullptr;
		Result.ManifestAvailable = Content && Content->IsManifestAvailable();
		Result.LastContentStepNanoseconds = LastContentStepNanoseconds;
		if (Content) Result.Content = Content->GetDiagnosticCounters();
		if (Destroyed || Result.Content.Stopped) Result.Status = StreamingDiagnosticStatus::Stopped;
		else if (ResidencyPreparationFailed) Result.Status = StreamingDiagnosticStatus::PreparationFailed;
		else if (ResidencyPolicy) Result.Status = StreamingDiagnosticStatus::Active;
		else if (!ResidencyPolicyEnabled) Result.Status = StreamingDiagnosticStatus::NotConfigured;
		else if (ResidencyPolicyPreparation.valid()) Result.Status = StreamingDiagnosticStatus::Preparing;
		else Result.Status = StreamingDiagnosticStatus::AwaitingManifest;
		if (ResidencyPolicy && Result.Status == StreamingDiagnosticStatus::Active) {
			Result.Policy = ResidencyPolicy->GetDiagnostics(Query);
			if (Content) for (auto &Unit : Result.Policy.Units) Unit.AvailabilityState = Content->GetState(Unit.Demand.Key);
		}
		return Result;
	}

	void Engine::Step() {
		terrain::trace::Scope FrameTrace("EngineStep");
		runtime_detail::WorkScope Work(runtime_detail::WorkPhase::EngineStep);
		if (Destroyed || !ProcessService->Alive) return;
		// A server callback can destroy game during any Luau resume in this
		// frame. Keep the VM alive until every active callback has unwound.
		auto ScriptRuntime = Script;
		auto ActiveGui = Gui;
		Mutations.Drain();
		if (Destroyed) return;
		if (Content) {
			if (ResidencyPolicy && !Content->IsManifestAvailable()) {
				ResidencyPolicy->Stop(Content.get());
				ResidencyPolicy.reset();
				ResidencyPolicyEnabled = false;
			}
			if (ResidencyPolicyEnabled && !ResidencyPolicy) {
				try {
					if (!ResidencyPolicyPreparation.valid() && Content->GetManifest()) {
						ResidencyPolicyManifest = Content->GetManifestSnapshot();
						ResidencyPolicyPreparation = std::async(std::launch::async, [Manifest = ResidencyPolicyManifest] {
							ExecutionDomainScope Domain(ExecutionDomain::Worker);
						return std::make_unique<ResidencyDemandPolicy>(std::move(Manifest));
						});
					}
					if (ResidencyPolicyPreparation.valid() &&
						ResidencyPolicyPreparation.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
						auto PreparedPolicy = ResidencyPolicyPreparation.get();
						const auto CurrentManifest = Content->GetManifestSnapshot();
						if (CurrentManifest && ResidencyPolicyManifest &&
							CurrentManifest.get() == ResidencyPolicyManifest.get() &&
							!CurrentManifest.owner_before(ResidencyPolicyManifest) &&
							!ResidencyPolicyManifest.owner_before(CurrentManifest))
							ResidencyPolicy = std::move(PreparedPolicy);
						else ResidencyPolicyEnabled = false;
						ResidencyPolicyManifest.reset();
						if (ResidencyPolicy && StreamingDiagnosticsEnabled) {
							try { ResidencyPolicy->SetDiagnosticsEnabled(true); }
							catch (const std::exception &) {
								StreamingDiagnosticsEnabled = false;
								LOG_WARN(App, "[Content:StreamingDiagnostics] collection unavailable");
							}
						}
					}
				} catch (const std::exception &Error) {
					ResidencyPolicyEnabled = false;
					ResidencyPreparationFailed = true;
					// get() consumes a failed preparation; a launch failure has no future.
					// Keep any still-running future for Destroy to join off this path.
					ResidencyPolicyManifest.reset();
					LOG_WARN(App, "[Content:ResidencyPolicy] preparation failed: %s", Error.what());
				}
			}
			if (ResidencyPolicy)
				ResidencyPolicy->Step(Content.get(), SimulationTick == std::numeric_limits<std::uint64_t>::max()
					? SimulationTick : SimulationTick + 1);
			if (StreamingDiagnosticsEnabled) {
				const auto ContentStarted = std::chrono::steady_clock::now();
				Content->Step();
				LastContentStepNanoseconds = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
					std::chrono::steady_clock::now() - ContentStarted).count());
			} else Content->Step();
		}

		if (Destroyed) return;
		CurrentTick = DevelopmentClock ? DevelopmentClock() : std::chrono::steady_clock::now();
		if (LastTick.time_since_epoch().count() == 0) LastTick = CurrentTick;
		float deltaTime = GetDeltaTime();
		if (SimulationTick != std::numeric_limits<std::uint64_t>::max()) ++SimulationTick;
		if (SimulationTick == 0) SimulationTick = 1;
		if (CharacterControl) CharacterControl->BeginSimulationFrame(SimulationTick, deltaTime);

		{
			G_PROFILE("Main Thread");

			{
				G_PROFILE("Simulation");
				ScriptRuntime->StepTweens(deltaTime);
				StepPopulationBindings(*ScriptRuntime, deltaTime);
				if (Destroyed) return;
				if (CharacterControl) CharacterControl->SetPreSimulationActive(true);
				try {
					runtime_detail::MeasureWork(runtime_detail::WorkPhase::PreSimulation,
						[&] { terrain::trace::Scope PhaseTrace("PreSimulation"); RunService->PreSimulation->Fire(deltaTime); });
				} catch (...) {
					if (CharacterControl) CharacterControl->SetPreSimulationActive(false);
					throw;
				}
				if (CharacterControl) CharacterControl->SetPreSimulationActive(false);
				if (Destroyed) return;
				runtime_detail::MeasureWork(runtime_detail::WorkPhase::Physics, [&] {
					terrain::trace::Scope PhaseTrace("PhysicsStep");
					WorldRoot->StepPhysics(deltaTime, std::nullopt);
					if (Destroyed) return;
					for (const auto &Region : DataModel->GetSpatialRegions()) {
						if (SpatialRegion::FindAttachedWorld(*Region) == DataModel)
							Region->StepPhysics(deltaTime, std::nullopt);
						if (Destroyed) break;
					}
				});
				if (Destroyed) return;
				Workspace->GetCurrentCamera()->Step(deltaTime);
				if (Destroyed) return;
				RunService->PostSimulation->Fire(deltaTime);
				if (Destroyed) return;
			}

			{
				G_PROFILE("PreRender");
				RunService->PreRender->Fire(deltaTime);
				if (Destroyed) return;
				if (Spatial) Spatial->PrepareAnimationRequirements();
				if (Animation) {
					AnimationUpdateContext UpdateContext;
					const auto Capabilities = Renderer ? Renderer->GetCapabilities()
													   : RendererCapabilities{false, false};
					UpdateContext.Environment = Capabilities.Graphical ? AnimationRuntimeEnvironment::Graphical
																	   : AnimationRuntimeEnvironment::Headless;
					if (Capabilities.Graphical) {
						const auto CameraValue = Workspace->GetCurrentCamera();
						UpdateContext.ViewOrigin = CameraValue->GetCFrame().Position;
						UpdateContext.HasViewOrigin = true;
						const auto Visibility = Renderer->GetAnimationVisibilityFeedback();
						UpdateContext.VisibilityGeneration = Visibility.Generation;
						UpdateContext.VisibilityPublication = Visibility.Publication;
						UpdateContext.VisibilityComplete = Visibility.Complete;
						UpdateContext.VisibleObjects = Visibility.VisibleObjects;
						if (ActiveGui) UpdateContext.VisiblePresentationObjects =
							ActiveGui->GetVisibleViewportAnimationObjects();
					}
					if (Spatial) {
						UpdateContext.SemanticRequirementsComplete = Spatial->AreAnimationRequirementsComplete();
						UpdateContext.SemanticRequiredObjects = Spatial->GetAnimationRequiredRigs();
					}
					runtime_detail::MeasureWork(runtime_detail::WorkPhase::Animation,
						[&] { Animation->Step(deltaTime, UpdateContext); });
					if (Destroyed) return;
					for (const auto &Request : Animation->GetRootMotionRequests()) {
						runtime_detail::WorkScope Work(runtime_detail::WorkPhase::RootMotion);
						const auto AdmissionStarted = std::chrono::steady_clock::now();
						runtime_detail::RecordPublicationLatency({.Stage = "RootRequest", .Object = Request.TargetCharacter,
							.Tick = SimulationTick, .Kind = 301});
						++RootMotionMetrics.Requests;
						auto CharacterValue = Request.Target.lock();
						if (!CharacterValue || CharacterValue->GetDestroyed() || CharacterValue->IsDestroying() ||
							CharacterValue->GetObjectId() != Request.TargetCharacter ||
							CharacterValue->GetDataModel() != DataModel) {
							++RootMotionMetrics.Rejected;
							RootMotionMetrics.AdmissionCpuNanoseconds += static_cast<std::uint64_t>(
								std::chrono::duration_cast<std::chrono::nanoseconds>(
									std::chrono::steady_clock::now() - AdmissionStarted
								)
									.count()
							);
							continue;
						}
						const auto Kinematic = std::dynamic_pointer_cast<KinematicCharacter>(CharacterValue);
						const auto RequestedWorld = CharacterValue->GetCFrame().Rotation * Request.Delta.Translation;
						auto Result = CharacterValue->AdmitMotion(
							*WorldRoot,
							{
								.Translation = Request.Delta.Translation,
								.Velocity = Kinematic ? Kinematic->GetVelocity() : glm::vec3(0.0f),
								.YawRadians = Request.Delta.YawRadians,
								.Source = CharacterMotionSource::Animation,
								.LocalSpace = true,
							}
						);
						if (Destroyed) return;
						RootMotionMetrics.PhysicsCpuNanoseconds += Result.PhysicsCpuNanoseconds;
						if (!Result.Succeeded())
							++RootMotionMetrics.Rejected;
						else {
							++RootMotionMetrics.Accepted;
							runtime_detail::RecordPublicationLatency({.Stage = "RootCommit", .Object = Request.TargetCharacter,
								.Tick = SimulationTick, .Kind = 301});
							if (glm::length(Result.AppliedTranslation - RequestedWorld) > 1.0e-4f)
								++RootMotionMetrics.Clipped;
						}
						RootMotionMetrics.AdmissionCpuNanoseconds += static_cast<std::uint64_t>(
							std::chrono::duration_cast<std::chrono::nanoseconds>(
								std::chrono::steady_clock::now() - AdmissionStarted
							)
								.count()
						);
					}
					if (Destroyed) return;
					RenderPublishing.SetAnimationPoseChanges(Animation->GetPoseUpdates(), Animation->GetPoseRemoves());
					Animation->ClearChanges();
				}
				if (Spatial) Spatial->Step();
				Interaction->Step(CurrentTick);
				if (Destroyed) return;
				if (ActiveGui) {
					auto MeshChanges = Assets->DrainMeshChanges();
					if (!MeshChanges.Creates.empty() || !MeshChanges.Removes.empty())
						RenderPublishing.SetAssetMeshChanges(
							std::move(MeshChanges.Creates), std::move(MeshChanges.Removes)
						);
					(void)ActiveGui->Reconcile(Animation.get());
					if (Destroyed) return;
					ActiveGui->Publish(RenderPublishing);
				}
				if (Destroyed) return;
			}

			Input->EndFrame();
			if (Destroyed) return;
			UserInputService->EndFrame();
			if (Destroyed) return;

			{
				G_PROFILE("Draw");
				const auto [viewportWidth, viewportHeight] = Renderer->GetViewportSize();
				auto camera = Workspace->GetCurrentCamera();
				const auto CameraInput = MakeRenderCameraInput(*camera);
				const auto Selected = Workspace->GetCurrentSpatialRegion();
				const std::shared_ptr<gargantuan::WorldRoot> ViewWorld = Selected ? *Selected : WorldRoot;
				const auto ViewActivation=ViewWorld->GetSpatialActivation(), ViewPolicyRevision=ViewWorld->GetVisualPolicyRevision();
				const auto Distance=ResolvePlayerVisualDistance(RequestedPlayerVisualDistance,CameraInput.FarPlane,ViewWorld->GetVisualPolicy());
				const auto DemandCamera=MakePlayerVisualDemandCamera(CameraInput,Distance);
				ViewWorld->UpdateTerrainVisualDensity(DemandCamera, viewportWidth, viewportHeight);
				RenderPublishing.SetTerrainRenderState(ViewWorld->GetTerrainRenderState(),ViewWorld->GetPhysicalTerrainRenderState());
				auto Publication = runtime_detail::MeasureWork(runtime_detail::WorkPhase::RenderPublication,
					[&] { return RenderPublishing.Publish(
						*ViewWorld, CameraInput, viewportWidth, viewportHeight); });
				try {
					terrain::trace::Scope DrawTrace("EngineRendererDraw");
#if defined(GARGANTUAN_WORK_TRACE)
					runtime_detail::WorkScope DrawWork(runtime_detail::WorkPhase::RenderDraw);
#endif
					Renderer->Draw(std::move(Publication));
				} catch (...) {
					RenderPublishing.RequestFullResync();
					throw;
				}
				if (Destroyed) return;
				PlayerVisualObservation.Distance=Distance;
				PlayerVisualObservation.World=ViewWorld; PlayerVisualObservation.DefaultWorld=WorldRoot;
				PlayerVisualObservation.View=Workspace; PlayerVisualObservation.Runtime=Script; PlayerVisualObservation.Process=ProcessService;
				PlayerVisualObservation.WorldId=ViewWorld->GetObjectId();
				PlayerVisualObservation.Activation=ViewActivation;
				PlayerVisualObservation.PolicyRevision=ViewPolicyRevision;
			}

			{
				G_PROFILE("Scripts");
				if (Entitlements) (void)Entitlements->PumpAsyncCompletions();
				if (Destroyed) return;
				{
					terrain::trace::Scope ScriptTrace("EngineScriptStep");
					ScriptRuntime->Step();
				}
				if (Destroyed) return;
				if (Audio) {
					terrain::trace::Scope AudioTrace("EngineAudioStep");
					Audio->Step(Workspace->GetCurrentCamera()->GetCFrame());
				}
			}
		}

		G_PROFILE_FRAME();

		LastTick = CurrentTick;
	}

	void Engine::SuspendSourceGeneration() {
		AssertAuthoritativeMutation("[Terrain:SourcePause]");
		if (Destroyed || !ProcessService->Alive) return;
		if (WorldRoot->TerrainSourceValue) WorldRoot->TerrainSourceValue->SuspendSourceGeneration();
		for (const auto &Region : DataModel->GetSpatialRegions())
			if (SpatialRegion::FindAttachedWorld(*Region) == DataModel && Region->TerrainSourceValue)
				Region->TerrainSourceValue->SuspendSourceGeneration();
	}

	void Engine::PollSourcePreparation() {
		AssertAuthoritativeMutation("[Terrain:SourcePublication]");
		if (Destroyed || !ProcessService->Alive) return;
		// Hosted renderers present outside Engine::Step. Finished work can be
		// consumed after that interval without waiting for another simulation
		// tick. Never wait for a worker or rediscover/reset producer demand here.
		if (WorldRoot->TerrainSourceValue) WorldRoot->PollTerrainWork(false);
		for (const auto &Region : DataModel->GetSpatialRegions())
			if (SpatialRegion::FindAttachedWorld(*Region) == DataModel && Region->TerrainSourceValue)
				Region->PollTerrainWork(false);
	}
}
