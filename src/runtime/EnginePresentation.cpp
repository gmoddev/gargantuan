// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/Engine.hpp"
#include "gargantuan/Profiler.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/PlayerVisualDistance.hpp"
#include "../terrain/SourceResidency.hpp"
#include "../terrain/ThroughputTrace.hpp"
#include "RuntimeWorkDiagnostics.hpp"

namespace gargantuan {
	PlayerVisualDistanceState PlayerVisualDistanceObservation::Observe() const {
		if (GetCurrentExecutionDomain() != ExecutionDomain::Main) return {};
		const auto VM = Runtime.lock();
		const auto HostProcess = Process.lock();
		const auto Space = View.lock();
		const auto Target = World.lock();
		const auto Default = DefaultWorld.lock();
		if (!Distance.VisualDistanceAvailable || !VM || VM->IsStopping() || !HostProcess || !HostProcess->Alive ||
			HostProcess->GetDestroyed() || HostProcess->IsDestroying() || HostProcess->GetDataModel() != VM->DataModel ||
			!Space || !Target || !Default || Space->GetDestroyed() || Space->IsDestroying() ||
			Target->GetDestroyed() || Target->IsDestroying() ||
			!VM->DataModel || VM->DataModel->GetDestroyed() || VM->DataModel->IsDestroying() ||
			Space->GetDataModel() != VM->DataModel || ObjectRegistry::Get().Lookup(WorldId) != Target ||
			Target->GetSpatialActivation() != Activation || Target->GetVisualPolicyRevision() != PolicyRevision) return {};
		const auto Selected = Space->GetCurrentSpatialRegion();
		const std::shared_ptr<WorldRoot> Current = Selected ? *Selected : Default;
		if (Current != Target || (Target != Default && SpatialRegion::FindAttachedWorld(*Target) != VM->DataModel)) return {};
		terrain::trace::Scope ObservationTrace("PlayerVisualDiagnostics");
		const auto Info = Target->GetTerrainVisualInfo();
		auto Result = Distance;
		Result.VisualTerrainDiagnosticsAvailable = Info.Available;
		Result.VisualCapacityLimited = Info.CapacityLimited;
		Result.VisualPreparationUnsupported = Info.PreparationUnsupported;
		Result.VisualTargets = Info.Targets;
		Result.VisualReadyTargets = Info.Ready;
		Result.VisualLeaves = Info.Leaves;
		Result.VisualJobs = Info.Jobs;
		Result.VisualBytes = Info.Bytes;
		Result.VisualFailures = Info.Failures;
		return Result;
	}

	bool Engine::SetPlayerVisualDistance(double Requested) noexcept {
		if (GetCurrentExecutionDomain() != ExecutionDomain::Main || Destroyed ||
			!IsValidPlayerVisualDistance(Requested)) return false;
		RequestedPlayerVisualDistance = Requested;
		return true;
	}

	PlayerVisualDistanceObservation Engine::GetPlayerVisualDistanceObservation() const {
		if (GetCurrentExecutionDomain() != ExecutionDomain::Main || Destroyed) return {};
		return PlayerVisualObservation;
	}

	void Engine::PreparePresentation(float DeltaTime, GuiRuntime *ActiveGui) {
		G_PROFILE("PreRender");
		RunService->PreRender->Fire(DeltaTime);
		if (Destroyed) return;
		if (Spatial) Spatial->PrepareAnimationRequirements();
		if (Destroyed) return;
		if (Animation) StepAnimation(DeltaTime, ActiveGui);
		if (Destroyed) return;
		if (Spatial) Spatial->Step();
		if (Destroyed) return;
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
	}

	void Engine::DrawFrame() {
		G_PROFILE("Draw");
		const auto [Width, Height] = Renderer->GetViewportSize();
		const auto Camera = Workspace->GetCurrentCamera();
		const auto CameraInput = MakeRenderCameraInput(*Camera);
		const auto Selected = Workspace->GetCurrentSpatialRegion();
		const std::shared_ptr<gargantuan::WorldRoot> ViewWorld = Selected ? *Selected : WorldRoot;
		const auto ViewActivation = ViewWorld->GetSpatialActivation();
		const auto ViewPolicyRevision = ViewWorld->GetVisualPolicyRevision();
		const auto Distance = ResolvePlayerVisualDistance(
			RequestedPlayerVisualDistance, CameraInput.FarPlane, ViewWorld->GetVisualPolicy());
		const auto DemandCamera = MakePlayerVisualDemandCamera(CameraInput, Distance);
		ViewWorld->UpdateTerrainVisualDensity(DemandCamera, Width, Height);
		RenderPublishing.SetTerrainRenderState(
			ViewWorld->GetTerrainRenderState(), ViewWorld->GetPhysicalTerrainRenderState());
		auto Publication = runtime_detail::MeasureWork(runtime_detail::WorkPhase::RenderPublication,
			[&] { return RenderPublishing.Publish(*ViewWorld, CameraInput, Width, Height); });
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
		PlayerVisualObservation.Distance = Distance;
		PlayerVisualObservation.World = ViewWorld;
		PlayerVisualObservation.DefaultWorld = WorldRoot;
		PlayerVisualObservation.View = Workspace;
		PlayerVisualObservation.Runtime = Script;
		PlayerVisualObservation.Process = ProcessService;
		PlayerVisualObservation.WorldId = ViewWorld->GetObjectId();
		PlayerVisualObservation.Activation = ViewActivation;
		PlayerVisualObservation.PolicyRevision = ViewPolicyRevision;
	}
} // namespace gargantuan
