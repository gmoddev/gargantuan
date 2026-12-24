#pragma once

#include "gargantuan/animation/AnimationRuntime.hpp"
#include "gargantuan/audio/AudioRuntime.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/content/ContentAvailability.hpp"
#include "gargantuan/content/ResidencyDemandPolicy.hpp"
#include "gargantuan/content/StreamingDiagnostics.hpp"
#include "gargantuan/datatypes/Signal.hpp"
#include "gargantuan/filesystem/SourceMount.hpp"
#include "gargantuan/gui/GuiRuntime.hpp"
#include "gargantuan/platform/HostEvent.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/render/Renderer.hpp"
#include "gargantuan/runtime/EngineProviderConfiguration.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"
#include "gargantuan/runtime/PlayerSettings.hpp"
#include "gargantuan/runtime/SemanticSpatialResolver.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/services/ActionMap.hpp"
#include "gargantuan/services/AssetService.hpp"
#include "gargantuan/services/CharacterControlService.hpp"
#include "gargantuan/services/EntitlementService.hpp"
#include "gargantuan/services/InteractionService.hpp"
#include "gargantuan/services/Lighting.hpp"
#include "gargantuan/services/Players.hpp"
#include "gargantuan/services/ProcessService.hpp"
#include "gargantuan/services/RunService.hpp"
#include "gargantuan/services/UserInputService.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <chrono>
#include <functional>
#include <future>
#include <glm/gtc/matrix_transform.hpp>
#include <lua.h>
#include <memory>
#include <type_traits>

namespace gargantuan {
	class InputService;
	struct CharacterRootMotionMetrics {
		std::uint64_t Requests = 0;
		std::uint64_t Accepted = 0;
		std::uint64_t Clipped = 0;
		std::uint64_t Rejected = 0;
		std::uint64_t AdmissionCpuNanoseconds = 0;
		std::uint64_t PhysicsCpuNanoseconds = 0;
	};

	// TODO: Move much of this into DataModel
	struct Engine {
	  public:
		std::shared_ptr<DataModel> DataModel;
		BaseRenderer *Renderer;
		std::shared_ptr<ScriptEngine> Script;
		MutationGateway Mutations;
		RenderPublisher RenderPublishing;
		// A GUI signal can destroy the Engine while GUI dispatch is on the stack.
		std::shared_ptr<GuiRuntime> Gui;
		std::unique_ptr<SourceMount> ProjectSources;

		std::shared_ptr<Workspace> Workspace;
		std::shared_ptr<WorldRoot> WorldRoot;
		std::shared_ptr<RunService> RunService;
		std::shared_ptr<ProcessService> ProcessService;
		std::shared_ptr<UserInputService> UserInputService;
		std::shared_ptr<ActionMap> ActionMap;
		std::shared_ptr<InputService> Input;
		std::shared_ptr<AssetService> Assets;
		std::shared_ptr<CharacterControlService> CharacterControl;
		std::unique_ptr<AnimationRuntime> Animation;
		std::shared_ptr<SemanticSpatialResolver> Spatial;
		std::unique_ptr<AudioRuntime> Audio;
		std::shared_ptr<EntitlementService> Entitlements;
		std::unique_ptr<ContentAvailabilityService> Content;
		std::shared_ptr<InteractionService> Interaction;
		std::shared_ptr<Lighting> Lighting;
		std::shared_ptr<Players> Players;

		bool IsRunning = true;

		Engine(
			std::shared_ptr<gargantuan::DataModel> game,
			BaseRenderer *renderer,
			std::function<void(std::string, std::string)> RuntimeDiagnostic = {},
			EngineProviderConfiguration ProviderConfiguration = {}
		);
		~Engine();

		void Step();
		// Trusted host Main safe point after presentation; no simulation or Luau.
		void PollSourcePreparation();
		// Trusted host pause edge: revoke external source claims, not accepted work.
		void SuspendSourceGeneration();
		// The enclosing host can pump application events between startup steps.
		[[nodiscard]] bool AdvanceStartup();
		void SetDevelopmentClock(std::function<std::chrono::steady_clock::time_point()> Clock);
		float GetDeltaTime();
		[[nodiscard]] HostEventResult ProcessEvent(const HostEvent &Event);
		[[nodiscard]] bool ReplaceEntitlementProvider(std::shared_ptr<IEntitlementProvider> Provider);
		[[nodiscard]] ContentAvailabilityService *GetContentAvailability() const { return Content.get(); }
		// Trusted native composition only; never reflected or exposed to Luau.
		[[nodiscard]] ResidencyDemandPolicy *GetResidencyDemandPolicy() const { return ResidencyPolicy.get(); }
		void SetStreamingDiagnosticsEnabled(bool Enabled);
		// Trusted host Main only. No reflected API or source/collision authority.
		[[nodiscard]] bool SetPlayerVisualDistance(double Requested) noexcept;
		[[nodiscard]] PlayerVisualDistanceState GetPlayerVisualDistanceState() const { return PlayerVisualObservation.Observe(); }
		// Cheap host copy; full diagnostics are pulled only by an explicit observer.
		[[nodiscard]] PlayerVisualDistanceObservation GetPlayerVisualDistanceObservation() const;
		[[nodiscard]] StreamingDiagnostics GetStreamingDiagnostics(ResidencyDiagnosticQuery Query = {}) const;
		[[nodiscard]] CharacterRootMotionMetrics GetCharacterRootMotionMetrics() const {
			return RootMotionMetrics;
		}
		[[nodiscard]] std::uint64_t GetSimulationTick() const {
			return SimulationTick;
		}
		void Destroy();

	  private:
		std::chrono::steady_clock::time_point CurrentTick{};
		std::chrono::steady_clock::time_point LastTick{};
		std::function<std::chrono::steady_clock::time_point()> DevelopmentClock;
		bool Destroyed = false;
		double RequestedPlayerVisualDistance{};
		PlayerVisualDistanceObservation PlayerVisualObservation;
		std::optional<RuntimeMode> StartupMode;
		bool PreloadContent = false;
		std::chrono::steady_clock::time_point StartupDeadline;
		std::shared_ptr<const gargantuan::DataModel::DefaultNetworkSpatialProfile> NetworkSpatialProfile;
		bool ResidencyPolicyEnabled = false;
		bool StreamingDiagnosticsEnabled = false;
		bool ResidencyPreparationFailed = false;
		std::uint64_t LastContentStepNanoseconds = 0;
		std::unique_ptr<ResidencyDemandPolicy> ResidencyPolicy;
		std::future<std::unique_ptr<ResidencyDemandPolicy>> ResidencyPolicyPreparation;
		std::shared_ptr<const PackageContentManifest> ResidencyPolicyManifest;
		std::uint64_t SimulationTick = 0;
		CharacterRootMotionMetrics RootMotionMetrics;
		SignalConnection::Pointer DescendantAddedConnection;
		SignalConnection::Pointer DescendantRemovedConnection;
		SignalConnection::Pointer DataModelDestroyingConnection;

		void PrepareResidencyPolicy();
		void StepContent();
		void StepSimulation(float DeltaTime, ScriptEngine &Runtime);
		void StepAnimation(float DeltaTime, GuiRuntime *ActiveGui);
		void AdmitRootMotion();
		void PreparePresentation(float DeltaTime, GuiRuntime *ActiveGui);
		void DrawFrame();

		template <typename T>
			requires std::is_base_of_v<Instance, T>
		std::shared_ptr<T> GetService() {
			return std::dynamic_pointer_cast<T>(this->DataModel->GetService(T::CLASS_DEFINITION.ClassName));
		}
	};

} // namespace gargantuan
