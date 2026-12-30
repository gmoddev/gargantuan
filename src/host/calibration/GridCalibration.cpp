// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "host/calibration/GridCalibration.hpp"

#include <algorithm>

namespace gargantuan::calibration {
	namespace {
		constexpr Nanos Second = 1'000'000'000;
		constexpr Nanos Millisecond = Second / 1000;
		constexpr std::uint64_t MiB = 1'048'576;

		[[nodiscard]] bool Valid(Surface Size) noexcept {
			return Size.Width && Size.Height && Size.Width <= 32768 && Size.Height <= 32768;
		}

		[[nodiscard]] std::uint32_t Band(std::uint64_t Value, std::uint64_t Low, std::uint64_t High) noexcept {
			return Value < Low ? 0u : Value < High ? 1u : 2u;
		}
	}

	GridRenderBudget Settings::ApplyOverrides(GridRenderBudget Learned) const noexcept {
		Learned.PageCells = PageCells.value_or(Learned.PageCells);
		Learned.LodPreparations = LodPreparations.value_or(Learned.LodPreparations);
		Learned.SharedUploadBytes = SharedUploadBytes.value_or(Learned.SharedUploadBytes);
		return Learned;
	}

	bool Settings::Valid() const noexcept {
		return TargetHz >= 30 && TargetHz <= 240 && ApplyOverrides().Valid();
	}

	GridCalibration::GridCalibration(Settings Input) noexcept : Options(Input.Valid() ? Input : Settings{}) {
		Deadline = Second / Options.TargetHz;
		Current = Options.ApplyOverrides();
	}

	bool GridCalibration::HasMargin(const Frame &Last) const noexcept {
		// Check the cheap, mandatory counters before requesting any optional measurement.
		// Keep at least 25% of the deadline and one millisecond free. Treat large waits
		// and a slow submission as pressure even when the frame met its deadline.
		if (!Options.Automatic || !Last.QueueClear || !Last.Now || !Last.Interval || !Valid(Last.Size)) return false;
		if (LastFrame && (Last.Now <= LastFrame || Last.Now - LastFrame > Deadline)) return false;
		const auto Margin = std::max(Deadline / 4, Millisecond);
		return Last.Interval <= Deadline - Margin && Last.Submit && Last.Submit <= Deadline / 8 &&
			   Last.CompletionWait <= Deadline / 3 && Last.PresentWait <= Deadline / 3 &&
			   Last.CompletionWait + Last.PresentWait <= Deadline / 3 &&
			   Last.Submit + Last.CompletionWait + Last.PresentWait <= Last.Interval;
	}

	void GridCalibration::Suspend() noexcept {
		if (HealthyFrames || Since || Pending) {
			HealthyFrames = 0;
			Since = LastSample = LastFrame = Pending = 0;
			Totals = {};
			Candidate.reset();
			LastBands = {};
		}
	}

	void GridCalibration::Reset() noexcept {
		Suspend();
		ChangedAt = 0;
		Learned.reset();
		Size = {};
		Current = Options.ApplyOverrides();
	}

	bool GridCalibration::Restore(Surface Viewport, GridRenderBudget Saved) noexcept {
		if (!Options.Automatic || !Valid(Viewport) || !Saved.Valid() || Size != Surface{}) return false;
		Size = Viewport;
		Learned = Saved;
		Current = Options.ApplyOverrides(Saved);
		return true;
	}

	bool GridCalibration::Due(const Frame &Last, Pressure Host) noexcept {
		if (!Options.Automatic) return false;
		if (Last.Size != Size) {
			Reset();
			if (Valid(Last.Size)) Size = Last.Size;
		}
		if (!HasMargin(Last) || !Host.Fresh(Last.Now) || Pending) {
			Suspend();
			return false;
		}
		LastFrame = Last.Now;
		if (!Since) Since = Last.Now;
		// Start a fresh run. No saved partial window, timed retries, queue or catch-up.
		++HealthyFrames;
		if (HealthyFrames < 32 || Last.Now - Since < Second / 4 ||
			(ChangedAt && (Last.Now < ChangedAt || Last.Now - ChangedAt < 3 * Second)))
			return false;
		// The stride is coprime to common 2/4/8-frame edit rhythms.
		if (HealthyFrames % 5 || Last.Now - LastSample < 2 * Millisecond) return false;
		Pending = Last.Now;
		return true;
	}

	bool GridCalibration::NeedsNextFrame() const noexcept {
		// Arm for exactly the frame whose completion may be sampled. Even then
		// Due revalidates the frame and external capacity before reading it.
		if (HealthyFrames < 34 || HealthyFrames % 5 != 4) return false;
		if (LastFrame - Since < Second / 4 - Deadline) return false;
		return !ChangedAt || (LastFrame >= ChangedAt && LastFrame - ChangedAt >= 3 * Second - Deadline);
	}

	GridRenderBudget GridCalibration::Choose() const noexcept {
		const auto Pixels = std::uint64_t(Size.Width) * Size.Height;
		// A moving camera can straddle the density threshold over several
		// complete windows. Require a lower density before restoring two jobs.
		const bool Reduced = Learned && Learned->LodPreparations == 1;
		const bool Dense = Totals.Triangles * (Reduced ? 10 : 8) >= Pixels * Totals.Frames;
		// Small optional LOD transfers occur on *different* frames from a cut.
		// They must not dilute the cost of an expensive edit. Retain a compact
		// partition after it has reduced transfer cost, until demand subsides.
		const bool Compact = Learned && Learned->PageCells == 16;
		const bool LargeEdits = Totals.LargeUploads * (Compact ? 32 : 16) >= Totals.Frames;
		const bool CostlyEdits = LargeEdits &&
								 (Compact || Totals.LargeMesh * 32 >= std::uint64_t(Totals.LargeUploads) * Deadline);
		const bool CostlySubmit = LastBands.Submit == 2 || LastBands.Sync == 2;
		GridRenderBudget Next;
		// Smaller pages trade more draws for fewer recopied faces. A live page owner
		// never changes partition in response to a recommendation.
		if (CostlyEdits && !Dense && !CostlySubmit) Next.PageCells = 16;
		// The second job can finish optional geometry sooner and reduce later draws.
		// Limit it only when submission or geometry density warrants doing less.
		if (CostlySubmit || Dense) Next.LodPreparations = 1;
		// Only reserve space for small copies when the actual packet order
		// repeatedly saves dedicated transfers, including losses on other frames.
		const bool Narrow = Learned && Learned->SharedUploadBytes == 16 * 1024;
		if (Totals.BetterPackets * (Narrow ? 32 : 16) >= Totals.Frames && Totals.SavedTransfers >= (Narrow ? 2 : 4))
			Next.SharedUploadBytes = 16 * 1024;
		return Next;
	}

	bool GridCalibration::Observe(const Frame &Last, Work Sample) noexcept {
		if (!Pending || Pending != Last.Now || Sample.MeshTime > Last.Interval ||
			(Sample.MeshBytes && !Sample.MeshTime) || Sample.MeshBytes > 512 * MiB ||
			Sample.Triangles > 1'000'000'000 || !Sample.Triangles || Sample.NarrowBatchSaving < -32 ||
			Sample.NarrowBatchSaving > 32 || (Sample.NarrowBatchSaving && !Sample.MeshBytes)) {
			Suspend();
			return false;
		}
		LastSample = Pending;
		Pending = 0;
		Totals.Submit += Last.Submit;
		Totals.Sync += Last.CompletionWait + Last.PresentWait;
		Totals.Triangles += Sample.Triangles;
		if (Sample.MeshBytes) {
			++Totals.Uploads;
			Totals.Mesh += Sample.MeshTime;
			Totals.Bytes += Sample.MeshBytes;
			Totals.SavedTransfers += Sample.NarrowBatchSaving;
			if (Sample.NarrowBatchSaving > 0) ++Totals.BetterPackets;
			if (Sample.MeshBytes >= 64 * 1024) {
				++Totals.LargeUploads;
				Totals.LargeMesh += Sample.MeshTime;
			}
		}
		++Totals.Frames;
		if (Totals.Frames < 32) return false;
		if (Totals.Uploads < 4) {
			if (Totals.Frames >= 128) Suspend();
			return false;
		}
		// With at most 128 samples, 512 MiB per sample and 30 Hz minimum, all
		// products below fit in uint64_t. Compare ratios without lossy truncation.
		const auto Budget = Deadline * Totals.Frames;
		LastBands = {
			Band(Totals.Mesh * MiB, Millisecond * Totals.Bytes, 4 * Millisecond * Totals.Bytes),
			Band(Totals.Submit * 64, Budget, Budget * 4),
			Band(Totals.Sync * 8, Budget, Budget * 2)
		};
		const auto Next = Choose();
		Totals = {};
		if (!Candidate || *Candidate != Next) {
			Candidate = Next;
			return false;
		}
		Candidate.reset();
		if (!Learned || *Learned != Next) {
			ChangedAt = Last.Now;
			Learned = Next;
			Current = Options.ApplyOverrides(Next);
		}
		return true;
	}
}
