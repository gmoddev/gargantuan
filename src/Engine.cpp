#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "runtime/RuntimeWorkDiagnostics.hpp"
#include "terrain/TerrainMaterialPalette.hpp"
#include "terrain/ThroughputTrace.hpp"
#include "gargantuan/Log.hpp"
#include "gargantuan/Profiler.hpp"
#include "gargantuan/classes/Animator.hpp"
#include "gargantuan/classes/Attachment.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/FileLink.hpp"
#include "gargantuan/classes/Instance.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/classes/Sound.hpp"
#include "gargantuan/filesystem/Paths.hpp"
#include "gargantuan/filesystem/SourceMount.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/render/Renderer.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "gargantuan/services/AudioMixService.hpp"
#include "gargantuan/services/UserInputService.hpp"
#include "gargantuan/services/InputService.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <chrono>
#include <filesystem>
#include <limits>
#include <lua.h>
#include <memory>
#include <thread>
#include <vector>

namespace gargantuan {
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
		if (WorldRoot && !WorldRoot->GetDestroyed()) {
			// A native stop may be called by a property listener inside Luau.
			// The VM is stopped. Only Engine may retire its protected Workspace.
			ScriptSecurityScope NativeTeardown(ScriptSecurityContext::CoreTrusted());
			WorldRoot->Destroy();
		}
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

	void Engine::Step() {
		terrain::trace::Scope FrameTrace("EngineStep");
		runtime_detail::WorkScope Work(runtime_detail::WorkPhase::EngineStep);
		if (Destroyed || !ProcessService->Alive) return;
		// Pin the VM before reserving its one turn. Earlier callbacks must not
		// dispatch tasks before draw, even through the standalone Step methods.
		const auto ScriptRuntime = Script;
		const auto Frame = ScriptRuntime->EnterTurn();
		if (!Frame) return;
		const auto ActiveGui = Gui;
		Mutations.Drain();
		if (Destroyed) return;
		StepContent();
		if (Destroyed) return;

		CurrentTick = DevelopmentClock ? DevelopmentClock() : std::chrono::steady_clock::now();
		if (LastTick.time_since_epoch().count() == 0) LastTick = CurrentTick;
		const float DeltaTime = GetDeltaTime();
		if (SimulationTick != std::numeric_limits<std::uint64_t>::max()) ++SimulationTick;
		if (SimulationTick == 0) SimulationTick = 1;
		if (CharacterControl) CharacterControl->BeginSimulationFrame(SimulationTick, DeltaTime);

		{
			G_PROFILE("Main Thread");

			StepSimulation(DeltaTime, *ScriptRuntime);
			if (Destroyed) return;
			PreparePresentation(DeltaTime, ActiveGui.get());
			if (Destroyed) return;

			Input->EndFrame();
			if (Destroyed) return;
			UserInputService->EndFrame();
			if (Destroyed) return;

			DrawFrame();
			if (Destroyed) return;

			{
				G_PROFILE("Scripts");
				if (Entitlements) (void)Entitlements->PumpAsyncCompletions();
				if (Destroyed) return;
				{
					terrain::trace::Scope ScriptTrace("EngineScriptStep");
					ScriptRuntime->DispatchTurn();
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
} // namespace gargantuan
