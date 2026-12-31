// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "Presentation.hpp"

#include <fstream>
#include <psapi.h>

namespace basin {
	// For the combined workload, render one client's real incremental
	// publications. Do not substitute the server's complete terrain or grids.
	struct PeerView {
		const gridbench::Guard &Safety;
		SDLRenderer Device;
		gridbench::Adapter Gpu;
		std::ofstream Frames{"PeerFrames.csv"};
		int Width, Seen{}, Measured{};
		Clock::time_point Previous{};
		PROCESS_MEMORY_COUNTERS_EX Memory{};
		bool Warm{};

		PeerView(const gridbench::Guard &Guard, int W)
			: Safety(Guard),
			  Device(
				  {float(W), float(W * 9 / 16)}, {.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false}
			  ),
			  Width(W) {
			Require(gridbench::Matches(Device.GetDeviceInfo().AdapterName, Safety.Desktop), "unexpected peer GPU");
			Frames << "Tick,Round,IntervalMs,ServiceMs,CpuMs,HostAndPeersMs,RecordMs,FenceMs,GpuMs,CopyMs,"
					  "UploadBytes,CopyBytes,Draws,Triangles,Variants,LocalBytes,BudgetBytes,RssBytes,PrivateBytes\n";
		}

		void Draw(RenderPublicationPtr Packet, std::uint64_t Tick, int Round, Clock::time_point Start) {
			Safety.Poll();
			if (!Packet) return;
			const auto Before = Device.GetMetrics();
			if (!Seen++) {
				Device.Draw(Packet);
				Require(Device.GetSubmittedFrames() == 1, "no initial client submission");
				Previous = Clock::now();
				return;
			}
			const auto Ready = Clock::now();
			GridBegin();
			Device.Draw(Packet);
			const auto Finish = Clock::now();
			GridSample G{};
			Require(GridRead(&G) == 1, "peer GPU timestamp");
			if (Seen == 2) Gpu.Identify(G, Safety.Desktop);
			if (Seen == 2 || Seen % 8 == 0 || !Warm) {
				Gpu.Update();
				Require(
					GetProcessMemoryInfo(
						GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&Memory), sizeof(Memory)
					) != 0,
					"client memory counter"
				);
			}
			const auto After = Device.GetMetrics();
			const auto Wait = After.LastGpuCompletionWaitNanoseconds / 1e6;
			const auto Wall = Ms(Finish - Start);
			Require(
				After.FramesSubmitted == Before.FramesSubmitted + 1 && Wall >= Wait && Wall < 2000, "peer render stall"
			);
			if (Round > 0) {
				Require(Warm, "no warmed client");
				++Measured;
				Frames << Tick << ',' << Round << ',' << Ms(Finish - Previous) << ',' << Wall << ',' << Wall - Wait
					   << ',' << Ms(Ready - Start) << ',' << Ms(Finish - Ready) - Wait << ',' << Wait << ','
					   << G.Ticks * double(G.Nanoseconds) / 1e6 << ',' << G.CopyTicks * double(G.Nanoseconds) / 1e6
					   << ',' << After.UploadedBytes - Before.UploadedBytes << ',' << G.CopyBytes << ','
					   << After.DrawCalls - Before.DrawCalls << ','
					   << After.CameraIndexedTriangles - Before.CameraIndexedTriangles << ','
					   << After.GeometryVariantDrawCalls - Before.GeometryVariantDrawCalls << ','
					   << Gpu.Local.CurrentUsage << ',' << Gpu.Local.Budget << ',' << Memory.WorkingSetSize << ','
					   << Memory.PrivateUsage << '\n';
			}
			Previous = Finish;
		}

		void Finish() {
			Frames.close();
			Require(Measured && Frames.good(), "missing peer frames");
			std::cout << "[Basin:PeerView] view=0 frames=" << Measured << " width=" << Width << std::endl;
		}
	};
}
