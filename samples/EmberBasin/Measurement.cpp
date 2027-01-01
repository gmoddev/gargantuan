// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "Presentation.hpp"
#include "gargantuan/editor/EditorViewport.hpp"

#include <fstream>
#include <iomanip>
#include <psapi.h>
#include <thread>

namespace basin {
	namespace {
		using namespace std::chrono_literals;
		GridSample Read(int Tick) {
			GridSample Sample{};
			const auto Status = GridRead(&Sample);
			if (Status != 1) {
				std::cerr << "[Basin:Stamps] tick=" << Tick << " status=" << Status << " passes=" << Sample.Passes
						  << '\n';
				throw std::runtime_error("missing command timestamp");
			}
			return Sample;
		}

		void Replay(World &W, int Tick, int Steps = 1) {
			W.MessageSeconds -= float(Steps) / 120;
			if (!W.Replay(Tick)) throw std::runtime_error("missed action at " + std::to_string(Tick) + " " + W.Message);
		}
	}

	void Measure(const gridbench::Guard &Safety, int Width, bool Auto, bool Probe, bool Uncapped,
		std::optional<WorldOrigin> Reference) {
		const int Height = Width * 9 / 16;
		const int Warm = Probe ? 32 : 192, Frames = Probe ? 24 : Duration;
		const Clock::time_point Origin(1s);
		auto Simulation = Origin;
		Scene Game(Width, Height, {}, Reference);
		// The simulation takes one fixed input step even when throughput changes.
		// Rendering, admission, asynchronous workers and profiling keep wall time.
		Game.Host.SetDevelopmentClock([&] { return Simulation; });
		auto &W = Game.Map;
		Safety.Poll();
		SDLRenderer Renderer(
			{float(Width), float(Height)}, {.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false}
		);
		const auto Info = Renderer.GetDeviceInfo();
		std::cout << "[Basin:Adapter] " << Info.AdapterName << " " << Info.DriverName << " " << Info.DriverVersion
				  << " width=" << Width << " auto=" << Auto << " uncapped=" << Uncapped << " warm=" << Warm
				  << " measured=" << Frames << std::endl;
		Require(gridbench::Matches(Info.AdapterName, Safety.Desktop), "wrong SDL adapter");
		std::optional<calibration::GridSession> Session;
		if (Auto) {
			calibration::Controls Options;
			Options.Limits.Automatic = true;
			Session.emplace(Options, Renderer, Game.Host.RenderPublishing);
			Require(Session->Active(), "automatic controller unavailable");
		}
		gridbench::Adapter Gpu;
		const auto StartAt = Route(0);
		// Small start before admitting sectors. Keep initialization and query setup outside the timed trace.
		Renderer.Draw(Game.Step(StartAt));
		Require(Renderer.GetSubmittedFrames() == 1, "no cold submission");
		Simulation += 8333333ns;
		GridBegin();
		Renderer.Draw(Game.Step(StartAt));
		Gpu.Identify(Read(-Warm - 1), Safety.Desktop);
		Gpu.Update();

		std::ofstream Rows("Frames.csv");
		Rows << "Tick,Phase,X,Y,Z,StartMs,IntervalMs,ServiceMs,CpuMs,AutoMs,StreamMs,EditMs,StepMs,RecordMs,"
				"FenceMs,GpuMs,CopyMs,SubmitMs,TransferMs,Draws,Triangles,Variants,UploadBytes,CopyBytes,Creates,"
				"Updates,Removes,HudBytes,HudMs,MeshApplyMs,Cells,Submitted,Committed,Trees,Load,Retire,StreamBytes,"
				"Resident,Ring,Center,"
				"Attachments,TerrainPages,GridPages,Full,VisibleLights,DroppedLights,Decision,Page,Lod,Batch,"
				"MemorySampled,LocalBytes,BudgetBytes,NonLocalBytes,RssBytes,PrivateBytes\n"
			 << std::fixed << std::setprecision(6);
		PROCESS_MEMORY_COUNTERS_EX Memory{};
		auto Before = Renderer.GetMetrics();
		const Pacer FrameClock;
		auto Previous = Clock::now(), Epoch = Previous;
		std::uint64_t TotalBytes = 0, Changes = 0;
		for (int K = -Warm; K < Frames; ++K) {
			Safety.Poll();
			// No catch-up after a miss. Each frame is one step of the deterministic input path.
			Simulation = Origin + std::chrono::nanoseconds(1'000'000'000LL * (K + Warm + 2) / 120);
			if (!Uncapped) FrameClock.Wait(Previous + 8333334ns);
			const auto Start = Clock::now();
			const auto Interval = Start - Previous;
			Previous = Start;
			if (!K) Epoch = Start;
			auto Decision = Session ? int(Session->Advance(Renderer, Game.Host.RenderPublishing, Start, Interval)) : -1;
			const auto Budget = Session ? Session->Budget() : GridRenderBudget{};
			const auto StreamStart = Clock::now();
			W.Work = {};
			const auto Motion = Route(std::max(0, K));
			const bool Full = W.Stream(Motion.Eye, 1);
			const bool Center = W.Ready(Motion.Eye);
			const auto EditStart = Clock::now();
			if (K >= 0) Replay(W, K);
			const auto StepStart = Clock::now();
			auto Packet = Game.Step(Motion);
			const auto Draw = Clock::now();
			GridBegin();
			Renderer.Draw(Packet);
			const auto End = Clock::now();
			const auto Sample = Read(K);
			const auto After = Renderer.GetMetrics();
			const bool Sampled = K % 8 == 0 || K == Frames - 1;
			if (Sampled) {
				Gpu.Update();
				Require(
					GetProcessMemoryInfo(
						GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&Memory), sizeof(Memory)
					) != 0,
					"process memory counter"
				);
			}
			const auto Wall = Ms(End - Start), Fence = After.LastGpuCompletionWaitNanoseconds / 1e6;
			const auto Triangles = After.CameraIndexedTriangles - Before.CameraIndexedTriangles;
			const auto &Ops = W.Work;
			const auto &Ui = Packet->GetUi().Batches.at(0);
			const auto HudBytes = Ui.Vertices.size() * sizeof(RenderUiVertex) +
								  Ui.Indices.size() * sizeof(std::uint32_t);
			Require(After.UploadedBytes >= Before.UploadedBytes + HudBytes, "missing overlay upload");
			Rows << K << ',' << Motion.Phase << ',' << Motion.Eye.x << ',' << Motion.Eye.y << ',' << Motion.Eye.z << ','
				 << Ms(Start - Epoch) << ',' << Ms(Interval) << ',' << Wall << ',' << Wall - Fence << ','
				 << Ms(StreamStart - Start) << ',' << Ms(EditStart - StreamStart) << ',' << Ms(StepStart - EditStart)
				 << ',' << Ms(Draw - StepStart) << ',' << Ms(End - Draw) - Fence << ',' << Fence << ','
				 << Sample.Ticks * double(Sample.Nanoseconds) / 1e6 << ','
				 << Sample.CopyTicks * double(Sample.Nanoseconds) / 1e6 << ',' << After.LastGpuSubmitNanoseconds / 1e6
				 << ',' << After.LastMeshTransferNanoseconds / 1e6 << ',' << After.DrawCalls - Before.DrawCalls << ','
				 << Triangles << ',' << After.GeometryVariantDrawCalls - Before.GeometryVariantDrawCalls << ','
				 << After.UploadedBytes - Before.UploadedBytes << ',' << Sample.CopyBytes << ','
				 << Packet->MeshCreates.size() << ',' << Packet->MeshVertexUpdates.size() << ','
				 << Packet->MeshRemoves.size() << ',' << HudBytes << ',' << After.LastUiPreparationNanoseconds / 1e6
				 << ',' << After.LastMeshApplicationNanoseconds / 1e6 << ',' << Ops.Cells << ',' << Ops.Submitted << ','
				 << Ops.Committed << ',' << Ops.Trees << ',' << Ops.Installed << ',' << Ops.Retired << ',' << Ops.Bytes
				 << ',' << W.Active.size() << ',' << Full << ',' << Center << ',' << Packet->VisualAttachmentsComplete
				 << ',' << Game.TerrainPages << ',' << Game.GridPages << ',' << Packet->FullResync << ','
				 << After.VisibleLocalLights << ',' << After.DroppedLightTileIndices << ',' << Decision << ','
				 << Budget.PageCells << ',' << Budget.LodPreparations << ',' << Budget.SharedUploadBytes << ','
				 << Sampled << ',' << Gpu.Local.CurrentUsage << ',' << Gpu.Local.Budget << ','
				 << Gpu.Shared.CurrentUsage << ',' << Memory.WorkingSetSize << ',' << Memory.PrivateUsage << '\n';
			if (K % 64 == 0) Rows.flush();
			Require(
				After.FramesSubmitted == Before.FramesSubmitted + 1 && Wall < 2000 && Wall >= Fence,
				"draw failure or stall"
			);
			if (K >= 0) {
				Require(Center && Triangles && Packet->VisualAttachmentsComplete, "measured visibility gap");
				TotalBytes += Ops.Bytes;
				Changes += Ops.Cells;
			}
			Before = After;
		}
		if (Session) Session->Finish();
		Rows.close();
		Require(
			Rows.good() && Game.Host.GetSimulationTick() == std::uint64_t(Frames + Warm + 2),
			"incomplete frames or simulation steps"
		);
		Require(
			Probe || (!W.Carving && W.CommitMs.size() == 1 && W.State.Actor.Fires == 1 &&
					  W.Owners.at(Grove)->GetField().GetOccupiedCount() == 0),
			"incomplete action path"
		);
		std::cout << "[Basin:Complete] frames=" << Frames << " elapsedMs=" << Ms(Clock::now() - Epoch)
				  << " simulationSteps=" << Game.Host.GetSimulationTick() << " cells=" << Changes
				  << " streamBytes=" << TotalBytes
				  << " terrainReceiptMs=" << (W.CommitMs.empty() ? 0 : W.CommitMs.back()) << std::endl;
	}

	void Stills(const gridbench::Guard &Safety, int Width, std::optional<WorldOrigin> Reference) {
		const int Height = Width * 9 / 16;
		Scene Game(Width, Height, {}, Reference);
		auto &W = Game.Map;
		EditorViewportRenderer View(Width, Height);
		const auto Start = Route(0);
		(void)View.Capture(Game.Step(Start));
		Require(gridbench::Matches(View.GetGpuAdapter(), Safety.Desktop), "wrong readback adapter");
		GridBegin();
		(void)View.Capture(Game.Step(Start));
		gridbench::Adapter Device;
		Device.Identify(Read(-1), Safety.Desktop);
		Device.Update();
		constexpr int Shots[] = {0,	   244,	 404,  504,	 688,  720,	 840,  1208, 1248, 1280,
								 1376, 1404, 1472, 1516, 1580, 1664, 1824, 1952, 2112, 2396};
		for (int K = -128; K < Duration; K += 4) {
			Safety.Poll();
			const auto Motion = Route(std::max(K, 0));
			W.Stream(Motion.Eye, 1);
			if (K >= 0) Replay(W, K, 4);
			const bool Selected = std::binary_search(std::begin(Shots), std::end(Shots), K);
			if (Selected) Game.Host.RenderPublishing.RequestFullResync();
			auto Packet = Game.Step(Motion);
			if (Selected) {
				Require(Packet->FullResync && W.Ready(Motion.Eye), "partial readback");
				auto Image = View.Capture(Packet);
				Device.Update();
				Require(Image.RgbPixels.size() == std::size_t(Width) * Height * 3, "incomplete readback");
				std::ofstream Out(std::to_string(K) + ".rgb", std::ios::binary);
				Out.write(reinterpret_cast<const char *>(Image.RgbPixels.data()), Image.RgbPixels.size());
				Out.close();
				Require(Out.good(), "readback write");
				std::cout << "[Basin:Still] " << K << " " << Motion.Phase << " terrain=" << Game.TerrainPages
						  << " grid=" << Game.GridPages << std::endl;
			}
			std::this_thread::sleep_for(4ms);
		}
	}
}
