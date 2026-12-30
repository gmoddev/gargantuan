// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "host/calibration/GridSession.hpp"

#include "gargantuan/render/RenderExtractor.hpp"

namespace gargantuan::calibration {
	namespace {
		void Apply(
			SDLRenderer &Renderer, RenderPublisher &Publisher, GridRenderBudget Value, bool AutomaticPages
		) noexcept {
			if (Renderer.SetGridRenderBudget(Value)) (void)Publisher.SetGridRenderBudget(Value, AutomaticPages);
		}
		Nanos Duration(GridSession::Clock::duration Time) noexcept {
			const auto Count = std::chrono::duration_cast<std::chrono::nanoseconds>(Time).count();
			return Count > 0 ? static_cast<Nanos>(Count) : 0;
		}
	}

	GridSession::GridSession(const Controls &Input, SDLRenderer &Renderer, RenderPublisher &Publisher) noexcept
		: Controller(Input.Limits), AutomaticPages(Input.Limits.Automatic && !Input.Limits.PageCells) {
		if (Controller.Enabled() && !Input.Reset) {
			try {
				const auto Device = Renderer.GetDeviceInfo();
				Previous = Renderer.GetFrameCapacity();
				Running = Monitor.Start(Device.AdapterName);
				if (Running && Input.LocalProfile) {
					const auto Key = LocalGridProfile::DeviceKey(
						Device.AdapterName, Renderer.GetDriverName(), Device.DriverVersion
					);
					Cache.emplace(LocalGridProfile{LocalGridProfile::DefaultFolder(), Key, Input.Limits.TargetHz});
					const Surface View{Previous.Width, Previous.Height};
					if (const auto Saved = Cache->Read(View)) (void)Controller.Restore(View, *Saved);
				}
				if (Running && Input.Share) {
					auto &Channel = Sharing.emplace();
					if (!Channel.Enable(telemetry::OptionalTelemetry::DefaultLibraryPath())) Sharing.reset();
				}
			} catch (...) {
				// Optional facilities cannot prevent local manual settings or engine startup.
			}
		}
		Apply(Renderer, Publisher, Controller.Budget(), AutomaticPages);
	}

	Decision GridSession::Advance(
		SDLRenderer &Renderer,
		RenderPublisher &Publisher,
		Clock::time_point Now,
		Clock::duration Interval,
		bool ExtraPressure
	) noexcept {
		if (!Running) return Decision::Suspended;
		const auto Capacity = Renderer.GetFrameCapacity();
		const bool QueueClear = !ExtraPressure && Capacity.UploadCapacity && Capacity.Frames == Previous.Frames + 1 &&
								Capacity.Resyncs == Previous.Resyncs && Capacity.StagingBusy == Previous.StagingBusy &&
								Capacity.DeferredUploads == Previous.DeferredUploads;
		Previous = Capacity;
		const Frame Last{
			Duration(Now.time_since_epoch()),
			Duration(Interval),
			Capacity.Submit,
			Capacity.CompletionWait,
			Capacity.PresentationWait,
			{Capacity.Width, Capacity.Height},
			QueueClear
		};
		const bool Margin = Controller.HasMargin(Last);
		const auto Host = Monitor.Check(Last.Now, Margin);
		const bool Safe = Margin && Host.Fresh(Last.Now);
		const auto Before = Controller.Budget();
		const auto Due = Controller.Due(Last, Host);
		const auto Costs = Due && Tracking ? Renderer.GetGridFrameCosts() : SDLGridFrameCosts{};
		const bool Arm = Safe && Controller.NeedsNextFrame();
		if (Tracking != Arm) {
			Renderer.TrackGridFrameCosts(Arm);
			Tracking = Arm;
		}
		if (Before != Controller.Budget()) Apply(Renderer, Publisher, Controller.Budget(), AutomaticPages);
		SaveAllowed = Safe;
		if (!Safe) return Decision::Suspended;
		if (!Due) return Decision::Waiting;
		if (!Controller.Observe(
				Last, {Costs.MeshApplication, Costs.MeshBytes, Costs.CameraTriangles, Costs.NarrowBatchSaving}
			))
			return Decision::Sampled;
		if (Before != Controller.Budget()) Apply(Renderer, Publisher, Controller.Budget(), AutomaticPages);
		if (!Sharing || !Sharing->CanOffer()) return Decision::Stable;
		// Recheck the capacity witness in case the worker withdrew it during analysis.
		if (!Monitor.Check(Last.Now, Margin).Fresh(Last.Now)) {
			SaveAllowed = false;
			Controller.Suspend();
			return Decision::Suspended;
		}
		const auto &Bands = Controller.Bands();
		return Sharing->Offer(Bands.Upload, Bands.Submit, Bands.Sync) ? Decision::Offered : Decision::Dropped;
	}

	void GridSession::RevokeSharing() noexcept {
		if (Sharing) Sharing->Revoke();
	}

	void GridSession::Finish() noexcept {
		RevokeSharing();
		if (!Running) return;
		Running = false;
		// Only after gameplay ends. An error exit uses ordinary RAII with no cache write.
		const auto Time = Duration(Clock::now().time_since_epoch());
		const bool Save = Cache && SaveAllowed && Controller.Profile() && Monitor.Check(Time, true).Fresh(Time);
		Monitor.Stop();
		if (Save) (void)Cache->Save(Controller.View(), *Controller.Profile());
	}
}
