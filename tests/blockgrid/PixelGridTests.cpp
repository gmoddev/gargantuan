// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "PixelGridFixture.hpp"
#include "../../src/network/BlockGridPeer.hpp"
#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/network/ReplicaApplier.hpp"
#include "gargantuan/network/ReplicationCoordinator.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/render/RenderProjection.hpp"
#include "gargantuan/render/Renderer.hpp"
#include "gargantuan/scripting/ExecutionBudget.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <SDL3/SDL.h>
#include <luacode.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>

namespace {
	using namespace gargantuan;
	using namespace gargantuan::network;

	using namespace gargantuan::gridtest;

	void TestTransactions() {
		auto World = std::make_shared<DataModel>();
		Run(World, ReadFixture(GARGANTUAN_PIXEL_TEST), "=PixelGrid");
		const auto Grid = std::dynamic_pointer_cast<BlockGrid>(World->GetService("Workspace")->FindFirstChild("Mural", false));
		Check(Grid != nullptr, "missing mural");
		const auto Revision = Grid->GetField().GetRevision();
		const auto Prior = blockgrid::Encode(Grid->GetField());
		int Denied = 0;
		Grid->SetAdmission([&](const blockgrid::Field::Candidate &, std::span<const blockgrid::Write>) {
			++Denied;
			return false;
		});
		Run(World, R"lua(
			local G = game.Workspace:FindFirstChild("Mural")
			local Layer = PixelGrid.new(G, Vector3.new(-9, -8, -1), Vector2.new(17, 13))
			local Batch = Layer:BeginEdit()
			Batch:DrawLine(Vector2.new(1, 1), Vector2.new(15, 12), "Stone")
			Batch:FillCircle(Vector2.new(8, 6), 4, "Brick")
			assert(not pcall(function() Batch:Commit() end))
			assert(not pcall(function() Batch:Commit() end))
			assert(not pcall(function() Layer:FloodFill(Vector2.new(5, 5), "Stone") end))
			local Job = Layer:BeginFloodFill(Vector2.new(5, 5), "Stone")
			repeat local Page = Job:Step(16) until Page.Status == "Ready"
			assert(not pcall(function() Job:Commit() end))
			assert(not pcall(function() Job:Commit() end))
			local Stamp = Layer:ReadPacked(Vector2.new(0, 0), Vector2.new(3, 1))
			assert(not pcall(function() Layer:WritePacked(Vector2.new(8, 8), Vector2.new(11, 9), Stamp) end))
		)lua", "=PixelAdmission");
		Grid->SetAdmission({});
		Check(Denied == 4 && Grid->GetField().GetRevision() == Revision && blockgrid::Encode(Grid->GetField()) == Prior,
			  "denied transaction escaped admission");
		Run(World, R"lua(
			local G = game.Workspace:FindFirstChild("Mural")
			local P = PixelGrid.new(G, Vector3.new(-9, -8, -1), Vector2.new(17, 13))
			local E = P:BeginEdit()
			E:DrawRect(Vector2.new(1, 1), Vector2.new(16, 12), "Stone")
			E:FloodFill(Vector2.new(8, 5), "Brick")
			E:Commit()
			assert(P:GetRevision() == P:DrawRect(Vector2.new(1, 1), Vector2.new(16, 12), "Stone"))
		)lua", "=PixelPublication");
		Check(Grid->GetField().GetRevision() == Revision + 1, "expected one publication including replay");
		const auto Restored = blockgrid::Decode(blockgrid::Encode(Grid->GetField()));
		Check(Restored.Get({-1, -3, -1}) == blockgrid::Block{blockgrid::Brick}, "pixel missing after field round trip");
	}

	void CheckPublication(const std::shared_ptr<DataModel> &World, const BlockGrid &Grid) {
		const auto Space = std::dynamic_pointer_cast<Workspace>(World->GetService("Workspace"));
		RenderPublisher Publisher;
		RenderProjection Projection;
		const auto Camera = MakeLookAtRenderCameraInput({0, 16, 28}, {0, 16, -12}, {0, 1, 0}, 70);
		const auto Packet = Publisher.Publish(*Space, Camera, 960, 600);
		Check(Packet && Packet->VisualAttachmentsComplete, "incomplete mural publication");
		(void)Projection.Apply(*Packet);
		// A tint-only board owns an ordinary visible mesh. Asset-backed
		// grids instead publish private pages in GetBlockGridDraws().
		const auto &Draw = Projection.GetObjects().at(Grid.GetObjectId());
		Check(Draw.Visible && Packet->MeshCreates.size() == 1 && Draw.Mesh == Packet->MeshCreates.front().Mesh,
			  "missing mural draw");

		// Integrated front area is independent of the choice of quads, merge
		// boundaries and page count. Use twice the area for exact triangle counts.
		using Tint = std::array<std::uint8_t, 4>;
		std::map<Tint, int> Expected, Actual;
		const auto &Field = Grid.GetField();
		for (int Y = 0; Y < 60; ++Y) for (int X = 0; X < 96; ++X) {
			const auto &Color = Field.GetDefinition(Field.Get({X, Y, 0}).Definition).Color;
			Tint Value{0, 0, 0, 255};
			for (int I = 0; I < 3; ++I) Value[I] = static_cast<std::uint8_t>(std::lround(Color[I] * 255.0f));
			Expected[Value] += 2;
		}
		for (const auto &Mesh : Packet->MeshCreates) {
			Check(Mesh.Indices && Mesh.Vertices && Mesh.Indices->size() % 3 == 0, "invalid mural mesh");
			for (std::size_t I = 0; I < Mesh.Indices->size(); I += 3) {
				const auto &A = Mesh.Vertices->at(Mesh.Indices->at(I));
				if (A.Normal.z != 1) continue;
				const auto &B = Mesh.Vertices->at(Mesh.Indices->at(I + 1));
				const auto &C = Mesh.Vertices->at(Mesh.Indices->at(I + 2));
				Check(A.Tint == B.Tint && A.Tint == C.Tint, "merged different colors across a face");
				const auto TwiceArea = glm::cross(B.Position - A.Position, C.Position - A.Position).z;
				Check(TwiceArea > 0, "reversed mural winding");
				Actual[A.Tint] += static_cast<int>(TwiceArea);
			}
		}
		Check(Expected.size() == 16 && Actual == Expected, "visible mesh area differs from the color palette");
	}

	void CheckStream(const std::shared_ptr<DataModel> &Server, const std::shared_ptr<BlockGrid> &Source) {
		ReplicationCoordinator Coordinator(Server);
		const auto Baseline = Coordinator.AddPeer({1, 1}, ReplicationEpoch(1));
		ReplicaApplier Replica;
		Check(Baseline.Succeeded() && Replica.ApplyFrame(*Baseline.Frame).Succeeded(), "mural baseline");
		auto Client = std::dynamic_pointer_cast<DataModel>(Replica.GetReplicaRoot());
		HeadlessRenderer View(Vector2(64, 64));
		Engine Runtime(Client, &View, nullptr, {.Mode = RuntimeMode::Offline, .AdmitSpatialContent = true});
		const auto Id = Source->GetObjectId();
		const auto Shell = std::dynamic_pointer_cast<BlockGrid>(Replica.Resolve(Id));
		Check(Shell && Shell->IsReplicaMaterialization(), "missing mural shell");
		BlockGridPeer Out(true, 37, {}), In(false, 37, {});
		const auto FindSource = [&](ObjectId Object) { return Object == Id ? Source : nullptr; };
		const auto FindShell = [&](ObjectId Object) { return Object == Id ? Shell : nullptr; };
		std::uint64_t Tick = 0;
		In.Track(Id);
		const auto Deliver = [&](const GridInterest &Interest) {
			bool Acknowledged = false;
			for (int I = 0; I < 120 && !Acknowledged; ++I) {
				++Tick;
				const auto Pass = [&](BlockGridPeer &To, const auto &Resolve, const GridStreamMessage &Message) {
					// Decoded fragments borrow the packet bytes through Receive.
					const auto Packet = EncodeGridStream(Message);
					const auto Decoded = DecodeGridStream(Packet);
					Check(Decoded.has_value(), "mural message decode");
					To.Receive(*Decoded, Resolve, Tick);
					if (Decoded->Kind == GridStreamKind::Installed) Acknowledged = true;
					return true;
				};
				In.Pump(FindShell, [&](const auto &M) { return Pass(Out, FindSource, M); }, Tick);
				Out.Pump(FindSource, [&](const auto &M) { return Pass(In, FindShell, M); }, Tick, Interest);
			}
			Check(Acknowledged && Out.IsInstalled(Id, *Source) && Shell->HasReplicaField(), "mural did not install");
		};
		// 96 occupied pages exceed the no-interest whole-grid limit. Exercise
		// an ordinary focus first, then ask for the exact world-space footprint.
		const auto Pose = Source->GetCFrame();
		const auto Minimum = Pose.PointToWorldSpace({0.25f, 0.25f, 0.25f});
		const auto Maximum = Pose.PointToWorldSpace({47.75f, 29.75f, 0.25f});
		Deliver(GridInterest{.Centers = {Minimum}, .Count = 1});
		Run(Client, R"lua(
			local P = PixelGrid.new(game.Workspace:FindFirstChild("Harbor"), Vector3.zero, Vector2.new(96, 60))
			assert(not P:IsRegionAvailable() and P:GetPixel(Vector2.new(0, 0)).Definition == "project:sea")
			assert(not pcall(function() P:GetPixel(Vector2.new(95, 59)) end))
		)lua", "=PixelFocus", RuntimeMode::NetworkClient);
		const auto DeliverAll = [&] {
			Deliver(GridInterest{.Destination = SpatialDestinationBounds{Minimum, Maximum}});
			Check(blockgrid::Encode(Source->GetField(), blockgrid::DataProfile::RelevantPeers) ==
					  blockgrid::Encode(Shell->GetField(), blockgrid::DataProfile::RelevantPeers), "mural data diverged");
		};
		DeliverAll();
		Run(Client, R"lua(
			local P = PixelGrid.new(game.Workspace:FindFirstChild("Harbor"), Vector3.zero, Vector2.new(96, 60))
			assert(P:IsRegionAvailable() and P:GetPixel(Vector2.new(0, 0)).Definition == "project:sea")
		)lua", "=PixelBaseline", RuntimeMode::NetworkClient);
		Run(Server, R"lua(
			local P = PixelGrid.new(game.Workspace:FindFirstChild("Harbor"), Vector3.zero, Vector2.new(96, 60))
			P:DrawLine(Vector2.new(0, 0), Vector2.new(15, 0), "project:cream")
		)lua", "=PixelStroke");
		Check(!Out.IsInstalled(Id, *Source), "stroke retained a stale acknowledgement");
		DeliverAll();
		Run(Client, R"lua(
			local P = PixelGrid.new(game.Workspace:FindFirstChild("Harbor"), Vector3.zero, Vector2.new(96, 60))
			for X = 0, 15 do assert(P:GetPixel(Vector2.new(X, 0)).Definition == "project:cream") end
			assert(P:GetPixel(Vector2.new(16, 0)).Definition == "project:sea")
		)lua", "=PixelReceived", RuntimeMode::NetworkClient);
	}

	void TestHarbor(bool Preview) {
		auto World = std::make_shared<DataModel>();
		Run(World, ReadFixture(GARGANTUAN_PIXEL_SAMPLE), "=Harbor");
		const auto Grid = std::dynamic_pointer_cast<BlockGrid>(World->GetService("Workspace")->FindFirstChild("Harbor", false));
		Check(Grid && !Grid->GetCanCollide(), "expected a noncolliding mural");
		const auto &Field = Grid->GetField();
		Check(Field.GetDefinitionCount() == 16 && Field.GetRevision() == 18, "expected 16 colors and one painting edit");
		Check(Field.GetOccupiedCount() == 96 * 60, "incorrect Harbor coverage");
		const auto Key = [&](int X, int Y) { return Field.GetDefinition(Field.Get({X, Y, 0}).Definition).Key; };
		Check(Key(0, 59) == "project:night" && Key(29, 35) == "project:cream" &&
				  Key(74, 28) == "project:red" && Key(87, 4) == "project:ink", "incorrect Harbor placement");
		CheckPublication(World, *Grid);
		if (Preview) std::cout << "P3\n96 60\n255\n";
		for (int Y = 59; Y >= 0; --Y) {
			for (int X = 0; X < 96; ++X) {
				const auto Id = Field.Get({X, Y, 0}).Definition;
				Check(Id > blockgrid::Brick, "unpainted sample cell");
				if (Preview) {
					for (float Component : Field.GetDefinition(Id).Color)
						std::cout << std::lround(Component * 255.0f) << ' ';
					std::cout << '\n';
				}
			}
		}
		if (!Preview) CheckStream(World, Grid);
	}

	void TestViewport(const char *Output) {
		constexpr std::uint32_t Width = 960, Height = 600;
		SDL_SetHintWithPriority(SDL_HINT_GPU_DRIVER, "vulkan", SDL_HINT_OVERRIDE);
		if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
		struct VideoLifetime {
			~VideoLifetime() { SDL_Quit(); }
		} Video;
		auto World = std::make_shared<DataModel>();
		Run(World, ReadFixture(GARGANTUAN_PIXEL_SAMPLE), "=Harbor");
		auto Space = std::dynamic_pointer_cast<Workspace>(World->GetService("Workspace"));
		RenderPublisher Publisher;
		EditorViewportRenderer View(Width, Height);
		const auto Camera = MakeLookAtRenderCameraInput({0, 16, 28}, {0, 16, -12}, {0, 1, 0}, 45);
		const auto Capture = [&] {
			auto Frame = View.Capture(Publisher.Publish(*Space, Camera, Width, Height));
			Check(Frame.Width == Width && Frame.Height == Height && Frame.RgbPixels.size() == Width * Height * 3,
				  "incomplete pixel board readback");
			return std::move(Frame.RgbPixels);
		};
		const auto Original = Capture();
		Run(World, R"lua(
			local Board = PixelGrid.new(game.Workspace:FindFirstChild("Harbor"), Vector3.zero, Vector2.new(96, 60))
			Board:RemovePixel(Vector2.new(29, 35))
		)lua", "=EraseSunPixel");
		const auto Cut = Capture();
		std::size_t Changed = 0;
		for (std::size_t I = 0; I < Original.size(); I += 3)
			if (!std::equal(Original.data() + I, Original.data() + I + 3, Cut.data() + I)) ++Changed;
		Check(Changed > 0, "erased pixel did not reach the viewport");
		Run(World, R"lua(
			local Board = PixelGrid.new(game.Workspace:FindFirstChild("Harbor"), Vector3.zero, Vector2.new(96, 60))
			Board:SetPixel(Vector2.new(29, 35), "project:cream")
		)lua", "=RestoreSunPixel");
		Check(Capture() == Original, "restoring a pixel left a different viewport");
		std::cout << "[PixelGrid:Viewport] EraseChangedPixels=" << Changed << " RestoreResidual=0\n";
		if (Output) {
			std::ofstream File(Output, std::ios::binary);
			File << "P6\n" << Width << ' ' << Height << "\n255\n";
			File.write(reinterpret_cast<const char *>(Original.data()), static_cast<std::streamsize>(Original.size()));
			File.close();
			Check(File.good(), "cannot write viewport capture");
		}
	}

	void TestReplicaReadiness() {
		auto Server = std::make_shared<DataModel>();
		auto Source = std::make_shared<BlockGrid>();
		Source->SetName("Canvas");
		Source->SetParent(Server->GetService("Workspace"));
		ReplicationCoordinator Coordinator(Server);
		const auto Baseline = Coordinator.AddPeer({1, 1}, ReplicationEpoch(1));
		ReplicaApplier Replica;
		Check(Baseline.Succeeded() && Replica.ApplyFrame(*Baseline.Frame).Succeeded(), "replica baseline");
		auto World = std::dynamic_pointer_cast<DataModel>(Replica.GetReplicaRoot());
		auto Shell = std::dynamic_pointer_cast<BlockGrid>(Replica.Resolve(Source->GetObjectId()));
		Check(World && Shell && Shell->IsReplicaMaterialization(), "missing replica");
		const auto Missing = R"lua(
			local P = PixelGrid.new(game.Workspace:FindFirstChild("Canvas"), Vector3.zero, Vector2.new(16, 8))
			assert(not P:IsRegionAvailable())
			local Large = PixelGrid.tiled(game.Workspace.Canvas, Vector3.zero, Vector2.new(512,256), Vector2.new(8,8))
			assert(not Large:IsPixelAvailable(Vector2.new(1,2)))
			assert(not Large:GetTile(Vector2.new(0,0)):IsRegionAvailable())
			assert(not pcall(function() Large:GetPixel(Vector2.new(1,2)) end))
			assert(not pcall(function() P:GetPixel(Vector2.new(0, 0)) end))
			assert(not pcall(function() P:BeginEdit() end))
		)lua";
		Run(World, Missing, "=PixelPending", RuntimeMode::NetworkClient);
		blockgrid::Field Field;
		const blockgrid::Write Writes[]{{blockgrid::SingleCell({1, 2, 0}), {blockgrid::Stone}}};
		Check(Field.Apply(Writes), "replica fixture placement");
		auto Coverage = std::make_shared<blockgrid::ReplicaCoverage>();
		Coverage->Origins = {{0, 0, 0}};
		Shell->InstallReplicaField(std::move(Field), Coverage);
		Run(World, R"lua(
			local V = Vector2.new
			local P = PixelGrid.new(game.Workspace:FindFirstChild("Canvas"), Vector3.zero, V(16, 8))
			assert(P:IsRegionAvailable(V(0, 0), V(8, 8)) and not P:IsRegionAvailable())
			local Large = PixelGrid.tiled(game.Workspace.Canvas, Vector3.new(-40000,0,0), V(80000,8), V(8,8))
			assert(Large:IsPixelAvailable(V(40001,2)) and not Large:IsPixelAvailable(V(40008,0)))
			assert(Large:GetPixel(V(40001,2)).Definition == "Stone" and Large:GetPixel(V(40002,2)) == nil)
			assert(Large:GetTile(V(5000,0)):IsRegionAvailable() and not Large:GetTile(V(5001,0)):IsRegionAvailable())
			assert(not pcall(function() Large:GetPixel(V(40008,0)) end))
			assert(not pcall(function() Large:SetPixel(V(40002,2), "Brick") end))
			assert(not pcall(function() Large:BreakPixel(V(40001,2), Large:GetRevision()) end))
			assert(P:GetPixel(V(1, 2)).Definition == "Stone" and P:GetPixel(V(7, 7)) == nil)
			assert(P:ReadPacked(V(0, 0), V(8, 8)).Size == Vector3.new(8, 8, 1))
			local Window = { Min = V(0, 0), MaxExclusive = V(8, 8) }
			local Found = P:FindConnected({ V(1, 2) }, { Bounds = Window }):Step(64)
			assert(Found.Status == "Complete" and #Found.Cells == 1 and Found.Cells[1] == V(1, 2))
			assert(not pcall(function() P:FindConnected({ V(1, 2) }) end))
			assert(not pcall(function() P:GetPixel(V(8, 0)) end))
			assert(not pcall(function() P:ReadRegion() end))
			assert(not pcall(function() P:ReadPacked() end))
			assert(not pcall(function() P:SetPixel(V(0, 0), "Brick") end))
			assert(not pcall(function() P:Fill(V(0, 0), V(8, 8), "Brick") end))
			assert(not pcall(function() P:RemovePixel(V(1, 2)) end))
			assert(not pcall(function() P:FloodFill(V(0, 0), "Brick") end))
			assert(not pcall(function() P:BeginFloodFill(V(0, 0), "Brick") end))
			assert(not pcall(function() P:BeginEdit() end))
		)lua", "=PixelPartial", RuntimeMode::NetworkClient);
		Check(Shell->GetField().GetOccupiedCount() == 1, "client changed replica");
		Shell->RetireReplicaContent();
		Run(World, Missing, "=PixelRetired", RuntimeMode::NetworkClient);
	}
}

int main(int ArgumentCount, char **Arguments) try {
	gargantuan::BootstrapNativeRuntimeSchema();
	if (ArgumentCount == 2 && std::string_view(Arguments[1]) == "--profile-flood") {
		const auto Source = ReadFixture(GARGANTUAN_PIXEL_COST);
		for (const auto *Shape : {"Solid", "Ring", "Checker", "One"})
			for (const auto *Mode : {"Immediate", "Sliced"})
				Run(std::make_shared<gargantuan::DataModel>(),
					Source + "\nFloodCost('" + Shape + "', '" + Mode + "')", "=PixelGridFloodCost");
		return 0;
	}
	if (ArgumentCount == 2 && std::string_view(Arguments[1]) == "--profile-small") {
		const auto Source = ReadFixture(GARGANTUAN_PIXEL_COST);
		for (const auto *Group : {"Direct", "Pixel", "Guard", "Batch", "Wear", "Stroke", "Brush"})
			Run(std::make_shared<gargantuan::DataModel>(), Source + "\nSmall('" + Group + "')", "=PixelGridSmallCost");
		return 0;
	}
	if (ArgumentCount == 2 && std::string_view(Arguments[1]) == "--profile-channels") {
		const auto Source = ReadFixture(GARGANTUAN_PIXEL_COST);
		for (const auto *Group : {"ChannelPoint", "ChannelFill", "ChannelPacked"})
			Run(std::make_shared<gargantuan::DataModel>(), Source + "\nProfile('" + Group + "')", "=PixelGridChannelCost");
		return 0;
	}
	if (ArgumentCount == 2 && std::string_view(Arguments[1]) == "--profile") {
		const auto Source = ReadFixture(GARGANTUAN_PIXEL_COST);
		for (const auto *Group : {"Point", "DrawLine", "FloodFill", "WritePacked"})
			Run(std::make_shared<gargantuan::DataModel>(), Source + "\nProfile('" + Group + "')", "=PixelGridCost");
		return 0;
	}
	if (ArgumentCount == 2 && std::string_view(Arguments[1]) == "--preview") {
		TestHarbor(true);
		return 0;
	}
	if ((ArgumentCount == 2 || ArgumentCount == 3) && std::string_view(Arguments[1]) == "--vulkan") {
		TestViewport(ArgumentCount == 3 ? Arguments[2] : nullptr);
		return 0;
	}
	Check(ArgumentCount == 1, "expected no arguments, --profile, --profile-small, --profile-flood, --profile-channels, --preview or --vulkan [output.ppm]");
	Run(std::make_shared<gargantuan::DataModel>(), ReadFixture(GARGANTUAN_PIXEL_FLOOD), "=PixelFlood");
	TestTransactions();
	TestReplicaReadiness();
	TestHarbor(false);
	std::cout << "[PixelGrid:Runtime] Drawing, transactions, persistence and replica coverage passed\n";
	return 0;
} catch (const std::exception &Error) {
	std::cerr << "[PixelGrid:Runtime] " << Error.what() << '\n';
	return 1;
}
