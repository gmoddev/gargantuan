// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "GridScene.hpp"
#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/SDLRenderer.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cstring>
#include <iomanip>
#include <numbers>

#include "HardwareDevice.hpp"
#include "GridSoak.hpp"
#include "GridVisual.hpp"

namespace gridbench {
	struct Run {
		std::string_view SceneKind, Mode;
		int Width, Side, Cycles, Columns, Lights;
		bool Desktop, Lod, Timed;

		explicit Run(char **Args)
			: SceneKind(Args[2]), Mode(Args[3]), Width(std::stoi(Args[4])), Side(std::stoi(Args[5])),
			  Cycles(std::stoi(Args[7])), Columns(std::stoi(Args[9])), Lights(std::stoi(Args[10])),
			  Desktop(std::string_view(Args[1]) == "Amd"),
			  Lod(std::string_view(Args[6]) == "1"), Timed(std::string_view(Args[8]) == "stamps") {
			Check(Desktop || std::string_view(Args[1]) == "Nvidia", "explicit physical adapter required");
			Check(SceneKind == "mixed" || SceneKind == "flat" || SceneKind == "volume", "invalid scene");
			Check(Mode == "motion" || Mode == "burst" || Mode == "still" || Mode == "far" || Mode == "view"
				|| Mode == "inside" || Mode == "seam" || Mode == "pan" || Mode == "probe" || Mode == "soak" || Mode == "restart"
				|| Mode == "point" || Mode == "endurance", "invalid trace");
			Check(Width == 1920 || Width == 2560 || Width == 3840 || (Mode == "probe" && Width == 640), "bad width");
			Check(Side >= 16 && Side % 16 == 0 && Side <= 320, "bad density");
			if (Mode == "endurance") {
				Check((Cycles == 1 || Cycles == 240) && Width == 3840 && Lod, "unsupported endurance profile");
			} else Check(Cycles >= 1 && Cycles <= (Mode == "soak" ? 36 : 32), "bad cycles");
			Check(Columns >= 1 && Columns <= 24 && (Columns == 1 || Side == 64)
				&& Lights >= 0 && Lights <= 24, "bad panel or light count");
			Check(Mode != "seam" || Side >= 48, "seam requires multiple pages");
			if (Mode == "point") Check(SceneKind == "mixed" && Side == 64 && Columns == 1, "invalid point trace");
			Check(Lod || std::string_view(Args[6]) == "0", "explicit LOD setting required");
			Check(Timed || std::string_view(Args[8]) == "control", "invalid GPU timing mode");
			if (Mode == "restart") Check(SceneKind == "mixed" && Columns == 1 && Side == 64 && Lod && !Lights &&
				Timed && Cycles <= 16, "unsupported renderer restart");
			if (Mode == "soak" || Mode == "endurance")
				Check(SceneKind == "mixed" && Columns == 1 && Side == 64 && !Lights && Timed, "unsupported soak");
			if (Mode == "view") Check(((Side == 32 && Lod) || Side == 64) && SceneKind == "mixed" && Columns == 1,
				"invalid image control");
		}
	};

	using Milliseconds = std::chrono::duration<double, std::milli>;
	constexpr int Cycle = 128;

	void Record(const Run &Test, const Guard &Safety) {
		const int Width = Test.Width, Height = Width * 9 / 16;
		if (Test.Mode == "restart") return Restart(Width, Height, Test.Cycles, Safety);
		if (Test.Mode == "soak" || Test.Mode == "endurance")
			return Soak(Width, Height, Test.Cycles, Test.Lod, Safety, Test.Mode == "endurance");
		Scene World(Test.Side, Test.SceneKind, Test.Lod, Test.Columns, Test.Lights);
		Safety.Poll();
		if (Test.Mode == "view") {
			Visual(World, Width, Height, Safety, Test.Lod);
			return;
		}
		SDLRenderer Renderer({float(Width), float(Height)},
			{.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false});
		const auto Info = Renderer.GetDeviceInfo();
		std::cout << "[Grid:Adapter] " << Info.AdapterName << " " << Info.DriverName << " " << Info.DriverVersion << std::endl;
		Check(Matches(Info.AdapterName, Test.Desktop), "wrong device selected by SDL");
		const bool Probe = Test.Mode == "probe";
		const bool Mining = Test.Mode == "burst" || Test.Mode == "inside" || Test.Mode == "seam";
		const bool Motion = Test.Mode == "motion" || Test.Mode == "point" || Mining;
		const bool Pan = Test.Mode == "pan";
		const int Warm = Probe ? 2 : Cycle;
		const int Count = Probe ? 4 : Test.Cycles * Cycle;
		std::cout << "[Grid:Trace] " << Test.SceneKind << " " << Test.Mode << " " << Width << "x" << Height
			<< " side=" << Test.Side << " cells=" << World.Occupied() << " lod=" << Test.Lod
			<< " across=" << Test.Columns << " lights=" << Test.Lights
			<< " warm=" << Warm << " count=" << Count << " stamps=" << Test.Timed << std::endl;
		Adapter Gpu;
		// Lazy initialization can submit additional lighting command buffers on
		// the first draw. Retain its wall time, then require one render command
		// and an available timestamp pair for every instrumented frame.
		const auto Cold = Clock::now();
		Renderer.Draw(World.Publish(Width, Height, 0, 0, 1.1f));
		Check(Renderer.GetSubmittedFrames() == 1, "cold frame was not submitted");
		std::cout << "[Grid:Cold] wallMs=" << Milliseconds(Clock::now() - Cold).count() << std::endl;
		GridSample Identity{};
		GridBegin();
		Renderer.Draw(World.Publish(Width, Height, 0, 0, 1.1f));
		Check(GridRead(&Identity) == 1, "cannot identify Vulkan render command");
		Gpu.Identify(Identity, Test.Desktop);
		Gpu.Update();
		// Admit one real pair at a time. No resource duplication inside a
		// publication, changes to graphics budgets, or extra draws per frame.
		for (int Panel = 0; Panel < Test.Columns * Test.Columns; ++Panel) {
			if (Panel == World.CenterPanel) continue;
			Safety.Poll();
			if (World.Board) World.Build(true, Panel);
			if (World.Quarry) World.Build(false, Panel);
			const auto Frames = Renderer.GetSubmittedFrames();
			Renderer.Draw(World.Publish(Width, Height, 0, 0, 1.1f));
			Check(Renderer.GetSubmittedFrames() == Frames + 1, "panel staging failed");
			Gpu.Update();
		}
		const auto Inventory = Renderer.GetMeshInventory();
		std::cout << "[Grid:Panels] count=" << Test.Columns * Test.Columns << " meshes=" << Inventory.LocalMeshes
			<< " logicalBytes=" << Inventory.LogicalVertexBufferBytes + Inventory.LogicalIndexBufferBytes
			<< " processBytes=" << Gpu.Local.CurrentUsage << std::endl;
		std::ofstream Data("Frames.csv");
		Data << "Frame,Distance,CellsChanged,WallMs,CpuMs,EditMs,PublishMs,RecordMs,FenceMs,GpuMs,Passes,Ticks,"
			"ProjectMs,TransferMs,SubmitMs,Draws,Triangles,DepthTriangles,VariantDraws,VariantTriangles,"
			"UploadBytes,Resync,LocalBytes,BudgetBytes,NonLocalBytes,MemorySampled,Seam,VisibleLights,LightGridMs,"
			"CopyTicks,CopyMs,CopyBytes,Copies,MeshCreates,MeshRemoves,VertexUpdates,NewVertex,NewIndex,NewTransfer\n"
			 << std::fixed << std::setprecision(6);
		auto Before = Renderer.GetMetrics();
		std::uint64_t Variants = 0;
		for (int Frame = -Warm; Frame < Count; ++Frame) {
			Safety.Poll();
			const int Phase = (Frame + Warm) % Cycle;
			const float Angle = Motion || Pan ? (2.f * std::numbers::pi_v<float> * Phase / Cycle) : 0;
			const float Distance = Pan ? .765f : Test.Mode == "far" ? 3.5f : 2.30f - 1.20f * std::cos(Angle);
			const bool Capture = Test.Timed;
			const auto Start = Clock::now();
			const int Edited = Test.Mode == "point" ? World.Point(Phase) : Mining ? World.Burst(Phase, Test.Mode) : 0;
			const auto AfterEdit = Clock::now();
			auto Packet = World.Publish(Width, Height, (Pan ? .14f : .45f) * std::sin(Angle),
				(Pan ? .06f : .2f) * std::sin(2 * Angle), Distance);
			const auto Published = Clock::now();
			if (Capture) GridBegin();
			Renderer.Draw(Packet);
			const auto Finish = Clock::now();
			GridSample Sample{};
			if (Capture) {
				const auto Status = GridRead(&Sample);
				if (Status != 1) {
					std::cerr << "[Grid:Query] status=" << Status << " passes=" << Sample.Passes
						<< " frame=" << Frame << " submitted=" << Renderer.GetSubmittedFrames() << '\n';
					throw std::runtime_error("missing Vulkan timestamp or multiple render commands");
				}
			}
			const bool Refresh = Frame == -Warm || Frame == Count - 1 || Frame % 8 == 0;
			if (Refresh) Gpu.Update();
			const auto After = Renderer.GetMetrics();
			const auto Triangles = After.CameraIndexedTriangles - Before.CameraIndexedTriangles;
			const auto Selected = After.GeometryVariantDrawCalls - Before.GeometryVariantDrawCalls;
			Check(After.FramesSubmitted == Before.FramesSubmitted + 1 && Triangles, "missing submitted grid frame");
			Check(Test.Lod || Selected == 0, "unexpected LOD while disabled");
			Check(After.VisibleLocalLights == Test.Lights && !After.DroppedLightTileIndices,
				"light visibility or tile budget mismatch");
			if (Frame >= 0) Variants += Selected;
			const double Wait = After.LastGpuCompletionWaitNanoseconds / 1e6;
			const double Wall = Milliseconds(Finish - Start).count();
			const double Draw = Milliseconds(Finish - Published).count();
			Check(Draw >= Wait && Wall < 2000, "unbounded or inconsistent draw time");
			Data << Frame << ',' << Distance << ',' << Edited << ',' << Wall << ',' << Wall - Wait << ','
				<< Milliseconds(AfterEdit - Start).count() << ',' << Milliseconds(Published - AfterEdit).count() << ','
				<< Draw - Wait << ',' << Wait << ',' << Sample.Ticks * double(Sample.Nanoseconds) / 1e6 << ','
				<< Sample.Passes << ',' << Sample.Ticks << ',' << After.LastProjectionNanoseconds / 1e6 << ','
				<< After.LastMeshTransferNanoseconds / 1e6 << ',' << After.LastGpuSubmitNanoseconds / 1e6 << ','
				<< After.DrawCalls - Before.DrawCalls << ',' << Triangles << ','
				<< After.DepthIndexedTriangles - Before.DepthIndexedTriangles << ',' << Selected << ','
				<< After.GeometryVariantIndexedTriangles - Before.GeometryVariantIndexedTriangles << ','
				<< After.UploadedBytes - Before.UploadedBytes << ',' << Packet->FullResync << ','
				<< Gpu.Local.CurrentUsage << ',' << Gpu.Local.Budget << ',' << Gpu.Shared.CurrentUsage << ',' << Refresh << ','
				<< (Edited && World.CrossesPages(Phase, Test.Mode)) << ',' << After.VisibleLocalLights << ','
				<< After.LastLocalLightGridNanoseconds / 1e6 << ',' << Sample.CopyTicks << ','
				<< Sample.CopyTicks * double(Sample.Nanoseconds) / 1e6 << ',' << Sample.CopyBytes << ',' << Sample.Copies << ','
				<< Packet->MeshCreates.size() << ',' << Packet->MeshRemoves.size() << ',' << Packet->MeshVertexUpdates.size() << ','
				<< After.VertexBufferCreations - Before.VertexBufferCreations << ','
				<< After.IndexBufferCreations - Before.IndexBufferCreations << ','
				<< After.TransferBufferCreations - Before.TransferBufferCreations << '\n';
			if (Frame % 32 == 0) Data.flush();
			Before = After;
		}
		Data.close();
		Check(Data.good(), "frame log incomplete");
		if (Test.Lod && (Motion || Test.Mode == "far")) Check(Variants > 0, "no selected LOD in the measurement");
		std::cout << "[Grid:Completed] frames=" << Count << " variantDraws=" << Variants << std::endl;
	}
}

int main(int Count, char **Args) try {
	using namespace gridbench;
	const bool Attended = Count == 12 && std::string_view(Args[11]) == "--attended";
	Check(Count == 11 || Attended, "use RunHardware.py to run a monitored qualification");
	const Run Test(Args);
	const Guard Safety(Test.Desktop, Attended);
	BootstrapNativeRuntimeSchema();
	Check(SDL_SetHintWithPriority(SDL_HINT_GPU_DRIVER, "vulkan", SDL_HINT_OVERRIDE), "cannot select Vulkan");
	if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
	struct Lifetime {
		~Lifetime() { SDL_Quit(); }
	} Video;
	Record(Test, Safety);
	return 0;
} catch (const gridbench::Stop &) {
	std::cerr << "[Grid:Stop] Input or resource guard\n";
	return 77;
} catch (const std::exception &Error) {
	std::cerr << "[Grid:Failure] " << Error.what() << '\n';
	return 1;
}
