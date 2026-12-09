#include "gargantuan/editor/EditorViewport.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace gargantuan;

namespace {
	using Clock = std::chrono::steady_clock;

	RenderPublicationPtr MakePublication(std::uint32_t Width, std::uint32_t Height, RenderPublicationId Id) {
		auto Publication = std::make_shared<RenderPublication>();
		Publication->Id = Id;
		Publication->FullResync = true;
		Publication->Frame.ViewportWidth = Width;
		Publication->Frame.ViewportHeight = Height;
		return Publication;
	}

	double Percentile(std::vector<double> Values, double Fraction) {
		if (Values.empty()) return 0.0;
		std::sort(Values.begin(), Values.end());
		const auto Index = static_cast<std::size_t>(
			std::clamp(Fraction, 0.0, 1.0) * static_cast<double>(Values.size() - 1)
		);
		return Values[Index];
	}

	void Run(std::uint32_t Width, std::uint32_t Height, std::uint32_t TargetFps, double Seconds) {
		EditorViewportRenderer Renderer(Width, Height);
		RenderPublicationId PublicationId = 1;
		(void)Renderer.CaptureBgra(MakePublication(Width, Height, PublicationId++));
		const auto Start = Clock::now();
		const auto Finish = Start + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(Seconds));
		const auto Cadence = TargetFps == 0 ? Clock::duration::zero() :
			std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / TargetFps));
		auto Next = Start;
		std::vector<double> CaptureMilliseconds;
		std::uint64_t PayloadBytes = 0;
		while (Clock::now() < Finish) {
			const auto CaptureStart = Clock::now();
			auto Frame = Renderer.CaptureBgra(MakePublication(Width, Height, PublicationId++));
			const auto CaptureEnd = Clock::now();
			CaptureMilliseconds.push_back(std::chrono::duration<double, std::milli>(CaptureEnd - CaptureStart).count());
			PayloadBytes += Frame.BgraPixels.size();
			if (TargetFps != 0) {
				Next += Cadence;
				std::this_thread::sleep_until(Next);
			}
		}
		const auto Elapsed = std::chrono::duration<double>(Clock::now() - Start).count();
		const auto Frames = CaptureMilliseconds.size();
		const auto Mean = Frames == 0 ? 0.0 :
			std::accumulate(CaptureMilliseconds.begin(), CaptureMilliseconds.end(), 0.0) / Frames;
		std::cout
			<< "{\"Width\":" << Width
			<< ",\"Height\":" << Height
			<< ",\"TargetFps\":" << TargetFps
			<< ",\"Frames\":" << Frames
			<< ",\"AchievedFps\":" << (Frames / Elapsed)
			<< ",\"CaptureMeanMs\":" << Mean
			<< ",\"CaptureP50Ms\":" << Percentile(CaptureMilliseconds, 0.50)
			<< ",\"CaptureP95Ms\":" << Percentile(CaptureMilliseconds, 0.95)
			<< ",\"CaptureP99Ms\":" << Percentile(CaptureMilliseconds, 0.99)
			<< ",\"CpuPayloadMiBPerSecond\":" << (PayloadBytes / Elapsed / 1024.0 / 1024.0)
			<< "}\n";
	}

	void RunAsync(std::uint32_t Width, std::uint32_t Height, std::uint32_t TargetFps, double Seconds) {
		EditorViewportRenderer Renderer(Width, Height);
		RenderPublicationId PublicationId = 1;
		(void)Renderer.TrySubmitPresentation(MakePublication(Width, Height, PublicationId++));
		const auto WarmDeadline = Clock::now() + std::chrono::seconds(20);
		while (!Renderer.TakeLatestPresentation()) {
			if (Clock::now() >= WarmDeadline) throw std::runtime_error("Async readback warmup did not complete");
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		const auto Before = Renderer.GetReadbackMetrics();
		const auto Start = Clock::now();
		const auto Finish = Start + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(Seconds));
		const auto Cadence = TargetFps == 0 ? Clock::duration::zero() :
			std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / TargetFps));
		auto Next = Start;
		std::vector<double> SubmissionMs, PollMs, ImageAgeMs;
		while (Clock::now() < Finish) {
			const auto Now = Clock::now();
			if (Now >= Next) {
				const auto SubmissionStart = Clock::now();
				(void)Renderer.TrySubmitPresentation(MakePublication(Width, Height, PublicationId++));
				SubmissionMs.push_back(std::chrono::duration<double, std::milli>(Clock::now() - SubmissionStart).count());
				Next = TargetFps == 0 ? Clock::now() : Next + Cadence * ((Now - Next) / Cadence + 1);
			}
			const auto PollStart = Clock::now();
			if (const auto Frame = Renderer.TakeLatestPresentation())
				ImageAgeMs.push_back(Frame->Capture.Total.count() / 1000.0);
			PollMs.push_back(std::chrono::duration<double, std::milli>(Clock::now() - PollStart).count());
			if (TargetFps) std::this_thread::sleep_until(std::min(Next, Clock::now() + std::chrono::milliseconds(1)));
		}
		const auto Elapsed = std::chrono::duration<double>(Clock::now() - Start).count();
		const auto DrainDeadline = Clock::now() + std::chrono::seconds(20);
		while (Renderer.GetReadbackMetrics().Pending) {
			(void)Renderer.TakeLatestPresentation();
			if (Clock::now() >= DrainDeadline) throw std::runtime_error("Async readback did not drain");
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		const auto After = Renderer.GetReadbackMetrics();
		if (After.PeakPending > EditorViewportPresentationSlots || After.SynchronousWaits != Before.SynchronousWaits ||
			After.StagingBytes > 3ull * Width * Height * 4)
			throw std::runtime_error("Async presentation exceeded its slot/transfer bound or waited for a GPU fence");
		std::cout << "{\"Kind\":\"NativeAsyncReadbackOnly\",\"Width\":" << Width << ",\"Height\":" << Height
			<< ",\"TargetFps\":" << TargetFps << ",\"Seconds\":" << Elapsed << ",\"Attempts\":" << SubmissionMs.size()
			<< ",\"Submitted\":" << After.Submitted - Before.Submitted << ",\"Completed\":" << After.Completed - Before.Completed
			<< ",\"BusySkips\":" << After.SkippedBusy - Before.SkippedBusy << ",\"Dropped\":" << After.Dropped - Before.Dropped
			<< ",\"PeakPending\":" << After.PeakPending << ",\"PeakStagingBytes\":" << After.PeakStagingBytes
			<< ",\"FenceWaits\":" << After.SynchronousWaits - Before.SynchronousWaits
			<< ",\"SubmitP50Ms\":" << Percentile(SubmissionMs, .50) << ",\"SubmitP95Ms\":" << Percentile(SubmissionMs, .95)
			<< ",\"PollExtractP95Ms\":" << Percentile(PollMs, .95) << ",\"ImageAgeP50Ms\":" << Percentile(ImageAgeMs, .50)
			<< ",\"ImageAgeP95Ms\":" << Percentile(ImageAgeMs, .95) << ",\"ImageAgeP99Ms\":" << Percentile(ImageAgeMs, .99)
			<< "}\n";
	}
}

int main(int ArgumentCount, char **Arguments) try {
	if (ArgumentCount > 1 && (std::string(Arguments[1]) == "--async" || std::string(Arguments[1]) == "--sync")) {
		if (ArgumentCount != 6) throw std::invalid_argument("Expected --async|--sync Seconds Width Height TargetFps");
		const auto Seconds = std::stod(Arguments[2]);
		const auto Width = std::stoul(Arguments[3]), Height = std::stoul(Arguments[4]), Rate = std::stoul(Arguments[5]);
		if (!std::isfinite(Seconds) || Seconds <= 0 || Seconds > 60 || Width == 0 || Width > 3840 || Height == 0 || Height > 2160 || Rate > 1000)
			throw std::invalid_argument("Readback benchmark arguments exceed their bounds");
		if (std::string(Arguments[1]) == "--async") RunAsync(Width, Height, Rate, Seconds);
		else Run(Width, Height, Rate, Seconds);
		return 0;
	}
	const double Seconds = ArgumentCount > 1 ? std::stod(Arguments[1]) : 2.0;
	for (const auto [Width, Height] : std::vector<std::pair<std::uint32_t, std::uint32_t>>{
		{844, 565}, {1280, 720}, {1920, 1080},
	})
		for (const auto TargetFps : {20u, 30u, 60u, 120u, 144u, 0u}) Run(Width, Height, TargetFps, Seconds);
	return 0;
} catch (const std::exception &Error) {
	std::cerr << "[Renderer:ReadbackBenchmark] " << Error.what() << '\n';
	return 1;
}
