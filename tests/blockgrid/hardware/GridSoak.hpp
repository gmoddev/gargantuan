// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <psapi.h>
#include <fstream>
#include <numbers>
#include <thread>

namespace gridbench {
	// One fixed histogram per phase. Report upper edges of 10 us buckets,
	// exact maxima and exact missed-frame counts. No growing frame history.
	struct Distribution {
		std::vector<std::uint32_t> Counts = std::vector<std::uint32_t>(50001);
		std::uint64_t N{};
		double Worst{};

		void Add(double Ms) {
			Check(Ms >= 0 && Ms < 500, "frame exceeded soak guard");
			++Counts[std::size_t(std::ceil(Ms * 100))];
			++N;
			Worst = std::max(Worst, Ms);
		}

		double Percentile(unsigned Rank) const {
			std::uint64_t Total = 0;
			for (std::size_t I = 0; I < Counts.size(); ++I) {
				Total += Counts[I];
				if (100 * Total >= Rank * N) return I * .01;
			}
			throw std::runtime_error("invalid histogram");
		}

		void Include(const Distribution &Other) {
			for (std::size_t I = 0; I < Counts.size(); ++I) Counts[I] += Other.Counts[I];
			N += Other.N;
			Worst = std::max(Worst, Other.Worst);
		}

		void Report(std::ostream &Out) const {
			Out << ',' << Percentile(95) << ',' << Percentile(99) << ',' << Worst;
		}

		void Write(std::ostream &Out) {
			Report(Out);
			std::fill(Counts.begin(), Counts.end(), 0);
			N = 0;
			Worst = 0;
		}
	};

	inline std::uint64_t PrivateBytes() {
		PROCESS_MEMORY_COUNTERS_EX Counts{};
		Check(K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&Counts),
			sizeof(Counts)), "process memory counters unavailable");
		return Counts.PrivateUsage;
	}

	// Separate from sustained timing. Keep the process, schema and SDL video
	// subsystem alive but repeatedly destroy the scene and entire GPU device.
	inline void Restart(int Width, int Height, int Cycles, const Guard &Safety) {
		std::ofstream Log("Restarts.csv");
		Log << "Cycle,Frames,Edits,Uploaded,LivePrivate,LiveLocal,LiveMeshes,LiveBuffers,LiveAllocations,"
			"EndPrivate,EndLocal,EndNonLocal,Wall95,Wall99,WallMax,Cpu95,Cpu99,CpuMax,Gpu95,Gpu99,GpuMax\n";
		Distribution Wall, Cpu, Gpu;
		for (int I = 1; I <= Cycles; ++I) {
			Safety.Poll();
			Adapter Device;
			{
				Scene World(64, "mixed", true, 1, 0);
				SDLRenderer Renderer({float(Width), float(Height)},
					{.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false});
				Check(Matches(Renderer.GetDeviceInfo().AdapterName, Safety.Desktop), "wrong restart device");
				Renderer.Draw(World.Publish(Width, Height, 0, 0, 1.1f));
				GridBegin();
				Renderer.Draw(World.Publish(Width, Height, 0, 0, 1.1f));
				GridSample Identity{};
				Check(GridRead(&Identity) == 1, "missing restart identity");
				Device.Identify(Identity, Safety.Desktop);
				const auto Before = Renderer.GetMetrics();
				unsigned Edits = 0;
				for (int Phase = 0; Phase < 128; ++Phase) {
					Safety.Poll();
					const auto Start = Clock::now();
					if (World.Burst(Phase, "burst")) ++Edits;
					const float Angle = 2.f * std::numbers::pi_v<float> * Phase / 128;
					GridBegin();
					Renderer.Draw(World.Publish(Width, Height, .45f * std::sin(Angle), .2f * std::sin(2 * Angle),
						2.30f - 1.20f * std::cos(Angle)));
					const double Ms = std::chrono::duration<double, std::milli>(Clock::now() - Start).count();
					GridSample Stamp{};
					Check(GridRead(&Stamp) == 1 && Stamp.Device == Identity.Device, "missing restart sample");
					Wall.Add(Ms);
					Cpu.Add(Ms - Renderer.GetMetrics().LastGpuCompletionWaitNanoseconds / 1e6);
					Gpu.Add(Stamp.Ticks * double(Stamp.Nanoseconds) / 1e6);
					if (Phase % 8 == 0) Device.Update();
				}
				const auto &After = Renderer.GetMetrics();
				GridResidency State{};
				Check(After.FramesSubmitted - Before.FramesSubmitted == 128 && Edits == 16 &&
					After.FullResyncs == Before.FullResyncs && After.UploadedBytes > Before.UploadedBytes &&
					After.GeometryVariantDrawCalls > Before.GeometryVariantDrawCalls && GridResources(&State),
					"restart workload incomplete");
				Device.Update();
				Log << I << ",128," << Edits << ',' << After.UploadedBytes - Before.UploadedBytes
					<< ',' << PrivateBytes() << ',' << Device.Local.CurrentUsage << ',' << Renderer.GetMeshInventory().LocalMeshes
					<< ',' << State.Buffers << ',' << State.Allocations;
				World.Game->Destroy();
			}
			GridResidency End{};
			Check(!GridResources(&End), "old GPU query owner survived restart");
			Check(SUCCEEDED(Device.Device->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &Device.Local)) &&
				SUCCEEDED(Device.Device->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &Device.Shared)),
				"missing restart process memory");
			Log << ',' << PrivateBytes() << ',' << Device.Local.CurrentUsage << ',' << Device.Shared.CurrentUsage;
			for (auto *Hist : {&Wall, &Cpu, &Gpu}) Hist->Write(Log);
			Log << std::endl;
			Check(Log.good(), "restart log write failed");
		}
		std::cout << "[Grid:Restarts] completed=" << Cycles << std::endl;
	}

	inline void Soak(int Width, int Height, int Minutes, bool Lod, const Guard &Safety, bool Endurance) {
		using namespace std::chrono_literals;
		using Seconds = std::chrono::duration<double>;
		using Ms = std::chrono::duration<double, std::milli>;
		const auto Origin = Clock::now();
		std::ofstream Samples("Residency.csv"), Output("Minutes.csv");
		Samples << "Minute,Seconds,Phase,Private,Local,NonLocal,Budget,Meshes,Vertex,Index,Staging,Buffers,Textures,"
			"Allocations,Used,Reserved,PendingBuffers,PendingTextures,Submitted\n";
		Output << "Minute,ActiveSeconds,Frames,Edits,EditsPerSecond,ChangedCells,Uploaded,CopyBytes,Copies,"
			"NewVertex,NewIndex,NewTransfer,Creates,Removes,Patches,Miss120,Miss60,Over33,Wall95,Wall99,WallMax,"
			"Cpu95,Cpu99,CpuMax,Gpu95,Gpu99,GpuMax,Copy95,Copy99,CopyMax,Publish95,Publish99,PublishMax,"
			"Junction95,Junction99,JunctionMax,Interior95,Interior99,InteriorMax,Variants,Resyncs\n";
		Check(Samples && Output, "cannot open soak files");
		Samples << std::fixed << std::setprecision(4);
		Output << std::fixed << std::setprecision(6);
		Distribution Wall, Cpu, Gpu, Copy, Publish, Junction, Interior;
		auto Histograms = {&Wall, &Cpu, &Gpu, &Copy, &Publish, &Junction, &Interior};
		std::vector<Distribution> Overall(Endurance ? Histograms.size() : 0);
		std::ofstream Cumulative;
		double TotalActive = 0;
		std::uint64_t Over50 = 0, Over100 = 0;
		if (Endurance) {
			Cumulative.open("Cumulative.csv");
			Cumulative << "Minute,ActiveSeconds,Frames,Over50,Over100,Wall95,Wall99,WallMax,Cpu95,Cpu99,CpuMax,"
				"Gpu95,Gpu99,GpuMax,Copy95,Copy99,CopyMax,Publish95,Publish99,PublishMax,"
				"Junction95,Junction99,JunctionMax,Interior95,Interior99,InteriorMax\n" << std::fixed << std::setprecision(6);
			Check(Cumulative.good(), "missing cumulative log");
		}
		std::cout << "[Grid:Soak] minutes=" << Minutes << " startPrivate=" << PrivateBytes() << std::endl;
		auto Renderer = std::make_unique<SDLRenderer>(Vector2(float(Width), float(Height)),
			SDLRendererOptions{.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false});
		auto World = std::make_unique<Scene>(64, "mixed", Lod, 1, 0);
		Adapter Device;
		Check(Matches(Renderer->GetDeviceInfo().AdapterName, Safety.Desktop), "wrong soak device");
		const auto Settle = [&](int Frames) {
			for (int I = 0; I < Frames; ++I) {
				Safety.Poll();
				Renderer->Draw(World->Publish(Width, Height, 0, 0, 1.1f));
			}
		};
		Settle(2);
		GridSample Identity{};
		GridBegin();
		Settle(1);
		Check(GridRead(&Identity) == 1, "missing soak identity");
		Device.Identify(Identity, Safety.Desktop);
		const auto Census = [&](int Minute, const char *Phase) {
			Device.Update();
			GridResidency State{};
			Check(GridResources(&State), "missing resource inventory");
			const auto M = Renderer->GetMeshInventory();
			Samples << Minute << ',' << Seconds(Clock::now() - Origin).count() << ',' << Phase << ',' << PrivateBytes()
				<< ',' << Device.Local.CurrentUsage << ',' << Device.Shared.CurrentUsage << ',' << Device.Local.Budget
				<< ',' << M.LocalMeshes << ',' << M.LogicalVertexBufferBytes << ',' << M.LogicalIndexBufferBytes
				<< ',' << M.LogicalStagingBytes << ',' << State.Buffers << ',' << State.Textures << ',' << State.Allocations
				<< ',' << State.UsedBytes << ',' << State.ReservedBytes << ',' << State.PendingBuffers
				<< ',' << State.PendingTextures << ',' << State.Submitted << std::endl;
			Check(Samples.good(), "soak inventory write failed");
		};
		std::uint64_t Frames{}, Edits{}, Creates{}, Removes{}, Patches{}, Miss120{}, Miss60{}, Slow{}, Bytes{}, Copies{}, Variants{};
		const auto Loop = [&](bool Measure) {
			for (int Phase = 0; Phase < 128; ++Phase) {
				Safety.Poll();
				const float Angle = 2.f * std::numbers::pi_v<float> * Phase / 128;
				const auto Start = Clock::now();
				const auto Delta = World->Burst(Phase, "burst");
				const auto Changed = Clock::now();
				auto Packet = World->Publish(Width, Height, .45f * std::sin(Angle), .2f * std::sin(2 * Angle),
					2.30f - 1.20f * std::cos(Angle));
				const auto Published = Clock::now();
				GridBegin();
				Renderer->Draw(Packet);
				const auto End = Clock::now();
				GridSample Stamp{};
				Check(GridRead(&Stamp) == 1 && Stamp.Device == Identity.Device, "lost graphics timestamp or device");
				if (Phase % 8 == 0) Device.Update();
				if (!Measure) continue;
				const auto &Metrics = Renderer->GetMetrics();
				const double Elapsed = Ms(End - Start).count();
				Wall.Add(Elapsed);
				Cpu.Add(Elapsed - Metrics.LastGpuCompletionWaitNanoseconds / 1e6);
				Gpu.Add(Stamp.Ticks * double(Stamp.Nanoseconds) / 1e6);
				Publish.Add(Ms(Published - Changed).count());
				if (Stamp.Copies) Copy.Add(Stamp.CopyTicks * double(Stamp.Nanoseconds) / 1e6);
				if (Delta) {
					Check(std::abs(Delta) == 128, "wrong brush coverage");
					(World->CrossesPages(Phase, "burst") ? Junction : Interior).Add(Elapsed);
					++Edits;
				}
				Copies += Stamp.Copies;
				Bytes += Stamp.CopyBytes;
				Creates += Packet->MeshCreates.size();
				Removes += Packet->MeshRemoves.size();
				Patches += Packet->MeshVertexUpdates.size();
				Miss120 += Elapsed * 120 > 1000;
				Miss60 += Elapsed * 60 > 1000;
				Slow += Elapsed * 30 > 1000;
				Over50 += Elapsed > 50;
				Over100 += Elapsed > 100;
				++Frames;
			}
		};
		for (int I = 0; I < 4; ++I) Loop(false);
		Settle(16);
		Census(0, "Warm");
		for (int Minute = 1; Minute <= Minutes; ++Minute) {
			Frames = Edits = Creates = Removes = Patches = Miss120 = Miss60 = Slow = Bytes = Copies = 0;
			const auto Before = Renderer->GetMetrics();
			const auto Start = Clock::now();
			auto Next = Start + 4s;
			do {
				Loop(true);
				if (Clock::now() >= Next) {
					Census(Minute, "Active");
					Next += 4s;
				}
			} while (Clock::now() < Start + (Endurance ? 60s : 54s));
			const auto Active = Seconds(Clock::now() - Start).count();
			const auto After = Renderer->GetMetrics();
			Variants = After.GeometryVariantDrawCalls - Before.GeometryVariantDrawCalls;
			Check(After.FramesSubmitted - Before.FramesSubmitted == Frames && Frames == Edits * 8 &&
				After.CameraIndexedTriangles > Before.CameraIndexedTriangles && (Variants > 0) == Lod &&
				After.FullResyncs == Before.FullResyncs && After.UploadedBytes > Before.UploadedBytes &&
				Junction.N == Interior.N && Junction.N * 2 == Edits && Copies, "incomplete soak interval");
			Output << Minute << ',' << Active << ',' << Frames << ',' << Edits << ',' << Edits / Active << ',' << Edits * 128
				<< ',' << After.UploadedBytes - Before.UploadedBytes << ',' << Bytes << ',' << Copies
				<< ',' << After.VertexBufferCreations - Before.VertexBufferCreations
				<< ',' << After.IndexBufferCreations - Before.IndexBufferCreations
				<< ',' << After.TransferBufferCreations - Before.TransferBufferCreations
				<< ',' << Creates << ',' << Removes << ',' << Patches << ',' << Miss120 << ',' << Miss60 << ',' << Slow;
			if (Endurance) {
				TotalActive += Active;
				std::size_t Index = 0;
				for (auto *Hist : Histograms) Overall[Index++].Include(*Hist);
				Cumulative << Minute << ',' << TotalActive << ',' << Overall.front().N << ',' << Over50 << ',' << Over100;
				for (const auto &Hist : Overall) Hist.Report(Cumulative);
				Cumulative << std::endl;
				Check(Cumulative.good(), "cumulative log failed");
			}
			for (auto *Hist : Histograms) Hist->Write(Output);
			Output << ',' << Variants << ',' << After.FullResyncs - Before.FullResyncs << std::endl;
			Check(Output.good(), "soak results write failed");
			Settle(16);
			Census(Minute, "Settled");
			for (int I = 0; I < 20; ++I) {
				Safety.Poll();
				std::this_thread::sleep_for(100ms);
			}
			Census(Minute, "Idle");
			Settle(8);
			Census(Minute, "Recovered");
			if (Minute % 3 == 0 || Minute == Minutes) {
				World->Board->Destroy();
				World->Quarry->Destroy();
				World->Board.reset();
				World->Quarry.reset();
				Settle(16);
				Census(Minute, "Drained");
				if (Minute < Minutes) {
					World->Board = World->Build(true, 0);
					World->Quarry = World->Build(false, 0);
					Settle(16);
					Census(Minute, "Recreated");
				}
			}
			std::cout << "[Grid:Minute] i=" << Minute << " frames=" << Frames << " edits=" << Edits
				<< " private=" << PrivateBytes() << " local=" << Device.Local.CurrentUsage << std::endl;
			while (Clock::now() < Start + 60s) {
				Safety.Poll();
				std::this_thread::sleep_for(50ms);
			}
		}
		World->Game->Destroy();
		World.reset();
		Renderer.reset();
		GridResidency End{};
		Check(!GridResources(&End), "query owner survived renderer destruction");
		Check(SUCCEEDED(Device.Device->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &Device.Local)),
			"missing final process memory");
		std::cout << "[Grid:SoakDone] minutes=" << Minutes << " endPrivate=" << PrivateBytes()
			<< " endLocal=" << Device.Local.CurrentUsage << std::endl;
	}
}
