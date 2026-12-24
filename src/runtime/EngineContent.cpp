// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/Engine.hpp"
#include "gargantuan/Log.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "../terrain/SourceResidency.hpp"

#include <chrono>
#include <future>
#include <limits>
#include <stdexcept>

namespace gargantuan {
	void Engine::SetStreamingDiagnosticsEnabled(bool Enabled) {
		if (ResidencyPolicy) ResidencyPolicy->SetDiagnosticsEnabled(Enabled);
		StreamingDiagnosticsEnabled = Enabled;
		if (!Enabled) LastContentStepNanoseconds = 0;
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

	void Engine::PrepareResidencyPolicy() {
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

	void Engine::StepContent() {
		if (!Content) return;
		if (ResidencyPolicy && !Content->IsManifestAvailable()) {
			ResidencyPolicy->Stop(Content.get());
			ResidencyPolicy.reset();
			ResidencyPolicyEnabled = false;
		}
		if (ResidencyPolicyEnabled && !ResidencyPolicy) PrepareResidencyPolicy();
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
} // namespace gargantuan
