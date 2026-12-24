// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/Engine.hpp"
#include "gargantuan/Profiler.hpp"
#include "gargantuan/classes/Character.hpp"
#include "gargantuan/classes/KinematicCharacter.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/population/PopulationBindings.hpp"
#include "../terrain/ThroughputTrace.hpp"
#include "PublicationLatencyDiagnostics.hpp"
#include "RuntimeWorkDiagnostics.hpp"

#include <chrono>
#include <glm/glm.hpp>
#include <optional>

namespace gargantuan {
	void Engine::StepSimulation(float DeltaTime, ScriptEngine &Runtime) {
		G_PROFILE("Simulation");
		Runtime.StepTweens(DeltaTime);
		if (Destroyed) return;
		StepPopulationBindings(Runtime, DeltaTime);
		if (Destroyed) return;
		if (CharacterControl) CharacterControl->SetPreSimulationActive(true);
		try {
			runtime_detail::MeasureWork(runtime_detail::WorkPhase::PreSimulation,
				[&] { terrain::trace::Scope PhaseTrace("PreSimulation"); RunService->PreSimulation->Fire(DeltaTime); });
		} catch (...) {
			if (CharacterControl) CharacterControl->SetPreSimulationActive(false);
			throw;
		}
		if (CharacterControl) CharacterControl->SetPreSimulationActive(false);
		if (Destroyed) return;
		runtime_detail::MeasureWork(runtime_detail::WorkPhase::Physics, [&] {
			terrain::trace::Scope PhaseTrace("PhysicsStep");
			WorldRoot->StepPhysics(DeltaTime, std::nullopt);
			if (Destroyed) return;
			for (const auto &Region : DataModel->GetSpatialRegions()) {
				if (SpatialRegion::FindAttachedWorld(*Region) == DataModel)
					Region->StepPhysics(DeltaTime, std::nullopt);
				if (Destroyed) break;
			}
		});
		if (Destroyed) return;
		Workspace->GetCurrentCamera()->Step(DeltaTime);
		if (Destroyed) return;
		RunService->PostSimulation->Fire(DeltaTime);
	}

	void Engine::StepAnimation(float DeltaTime, GuiRuntime *ActiveGui) {
		AnimationUpdateContext UpdateContext;
		const auto Capabilities = Renderer ? Renderer->GetCapabilities() : RendererCapabilities{false, false};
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
			[&] { Animation->Step(DeltaTime, UpdateContext); });
		if (Destroyed) return;
		AdmitRootMotion();
		if (Destroyed) return;
		RenderPublishing.SetAnimationPoseChanges(Animation->GetPoseUpdates(), Animation->GetPoseRemoves());
		Animation->ClearChanges();
	}

	void Engine::AdmitRootMotion() {
		for (const auto &Request : Animation->GetRootMotionRequests()) {
			runtime_detail::WorkScope Work(runtime_detail::WorkPhase::RootMotion);
			const auto AdmissionStarted = std::chrono::steady_clock::now();
			const auto RecordTime = [&] {
				RootMotionMetrics.AdmissionCpuNanoseconds += static_cast<std::uint64_t>(
					std::chrono::duration_cast<std::chrono::nanoseconds>(
						std::chrono::steady_clock::now() - AdmissionStarted).count());
			};
			runtime_detail::RecordPublicationLatency({.Stage = "RootRequest", .Object = Request.TargetCharacter,
				.Tick = SimulationTick, .Kind = 301});
			++RootMotionMetrics.Requests;
			auto CharacterValue = Request.Target.lock();
			if (!CharacterValue || CharacterValue->GetDestroyed() || CharacterValue->IsDestroying() ||
				CharacterValue->GetObjectId() != Request.TargetCharacter ||
				CharacterValue->GetDataModel() != DataModel) {
				++RootMotionMetrics.Rejected;
				RecordTime();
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
			RecordTime();
		}
	}
} // namespace gargantuan
