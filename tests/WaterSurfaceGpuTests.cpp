// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#include "WaterCapacity.hpp"
#include "gargantuan/terrain/Field.hpp"
#include "gargantuan/water/Bed.hpp"
#include "gargantuan/water/Wake.hpp"
#include "gargantuan/classes/Camera.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/TextButton.hpp"
#include "gargantuan/classes/TextLabel.hpp"
#include "gargantuan/classes/WaterBody.hpp"
#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/physics/WaterFluidProvider.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "gargantuan/runtime/PlayerSettings.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/services/InputService.hpp"
#include "gargantuan/services/RunService.hpp"
#include "gargantuan/services/UserInputService.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <Luau/Compiler.h>
#include <SDL3/SDL.h>
#include <glm/ext/matrix_clip_space.hpp>
#include <lua.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace gargantuan {
	struct EditorViewportRendererTestAccess {
		static SDLRendererMetrics Metrics(const EditorViewportRenderer &Value) { return Value.GetMetricsForTesting(); }
	};
}

namespace {
	using namespace gargantuan;
	constexpr unsigned Width = 1280, Height = 720;

	void Require(bool Value, const char *Message) {
		if (!Value) throw std::runtime_error(Message);
	}

	void Save(const std::filesystem::path &Folder, const char *Name, EditorViewportFrame &Image) {
		if (Folder.empty()) return;
		auto *Surface = SDL_CreateSurfaceFrom(Image.Width, Image.Height, SDL_PIXELFORMAT_RGB24,
			Image.RgbPixels.data(), Image.Width * 3);
		if (!Surface) throw std::runtime_error(SDL_GetError());
		const bool Saved = SDL_SavePNG(Surface, (Folder / Name).string().c_str());
		SDL_DestroySurface(Surface);
		if (!Saved) throw std::runtime_error(SDL_GetError());
	}

	// Read the whole silhouette through the creator API at the captured
	// simulation boundary. The provider receives the same X/Z in native batches.
	std::array<float, Width> CreatorSamples(ScriptEngine &Engine, const water::Frame &State) {
		const auto Code = Luau::compile(R"(
			local W = game:GetService("Workspace")
			local Heights = {}
			for Start = 44, 1235, 128 do
				local Positions = {}
				for X = Start, math.min(1235, Start + 127) do
					table.insert(Positions, Vector3.new((X + 0.5 - 640) * 0.01, 0, 3))
				end
				local Batch = W:SampleWaterBatch(Positions)
				assert(Batch.Status == "Ready")
				for Index, Sample in Batch.Samples do
					assert(Sample.Status == "Ready" and Sample.Step == Batch.Step)
					Heights[Start + Index - 1] = Sample.SurfaceHeight
				end
			end
			return Heights, W:SampleWater(Vector3.new(0, 0, 3)).Step
		)");
		if (luau_load(Engine.L, "WaterSampleEdge", Code.data(), Code.size(), 0) != LUA_OK ||
			lua_pcall(Engine.L, 0, 2, 0) != LUA_OK) throw std::runtime_error(lua_tostring(Engine.L, -1));
		Require(lua_tonumber(Engine.L, -1) == double(State.Step), "Luau reports a stale water step");
		lua_pop(Engine.L, 1);
		std::array<float, Width> Heights{};
		const WaterFluidProvider Provider(State);
		constexpr unsigned BatchSize = 128;
		for (unsigned Start = 44; Start < Width - 44; Start += BatchSize) {
			const auto N = std::min(BatchSize, Width - 44 - Start);
			std::array<glm::vec3, BatchSize> P;
			std::array<FluidSample, BatchSize> Water;
			for (unsigned I = 0; I < N; ++I) P[I] = {float((Start + I + 0.5 - 640) * 0.01), 0, 3};
			Require(Provider.SampleBatch(std::span(P).first(N), State.SimulationTime, std::span(Water).first(N)).Succeeded(),
				"native water draw reference failed");
			for (unsigned I = 0; I < N; ++I) {
				lua_rawgeti(Engine.L, -1, int(Start + I));
				Require(lua_isnumber(Engine.L, -1), "missing Luau water sample");
				Heights[Start + I] = static_cast<float>(lua_tonumber(Engine.L, -1));
				lua_pop(Engine.L, 1);
				Require(Water[I].InInfluence && Heights[Start + I] == Water[I].SurfaceHeight,
					"gameplay and fluid heights differ");
			}
		}
		lua_pop(Engine.L, 1);
		return Heights;
	}

	// The test surfaces have a Z slope smaller than the orthographic camera's
	// rise/run (8/30), so the lower silhouette is always the Z=3 edge.
	void CheckEdge(const EditorViewportFrame &Dry, const EditorViewportFrame &Image, const water::Frame &State,
		const RenderCameraSnapshot &Camera, ScriptEngine &Engine) {
		const auto Heights = CreatorSamples(Engine, State);
		double Peak = 0;
		std::size_t Count = 0;
		for (unsigned X = 44; X < Width - 44; ++X) {
			int Last = -1;
			for (unsigned Y = 0; Y < Height; ++Y) {
				const auto At = (std::size_t(Y) * Width + X) * 3;
				for (int Channel = 0; Channel < 3; ++Channel) {
					if (std::abs(int(Dry.RgbPixels[At + Channel]) - int(Image.RgbPixels[At + Channel])) > 4)
						Last = static_cast<int>(Y);
				}
			}
			if (Last < 0) continue;
			const float ScreenY = (Height * 0.5f - (Last + 1)) * 0.01f;
			const float Observed = (ScreenY - 3 * Camera.UpDirection.z) / Camera.UpDirection.y;
			Peak = std::max(Peak, std::abs(double(Observed) - Heights[X]));
			++Count;
		}
		std::cout << "[Water:GPU] columns " << Count << " step " << State.Step << " modes " << State.Bodies[0].ModeCount << " peak error " << Peak << '\n';
		Require(Count == Width - 88, "missing visible water columns");
		Require(Peak <= 0.02, "rasterized silhouette differs from native waterline");
	}

	void CheckRaster(const std::filesystem::path &Folder) {
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		ScriptEngine Engine(Game);
		World->SetGravity(10);
		RenderPublisher Publisher;
		EditorViewportRenderer Renderer(Width, Height);
		const auto Publish = [&] {
			const auto View = MakeLookAtRenderCameraInput({0, 8, 30}, {0, 0, 0}, {0, 1, 0}, 45);
			auto Packet = std::make_shared<RenderPublication>(*Publisher.Publish(*World, View, Width, Height));
			auto &Camera = Packet->Frame.Camera;
			Camera.ProjectionMatrix = glm::orthoRH_ZO(-6.4f, 6.4f, -3.6f, 3.6f, Camera.NearPlane, Camera.FarPlane);
			Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
			return Packet;
		};
		const auto Dry = Renderer.Capture(Publish());
		const auto Empty = EditorViewportRendererTestAccess::Metrics(Renderer);
		Require(Empty.WaterDraws == 0, "empty scenes allocate no water draw");
		auto Body = std::make_shared<WaterBody>();
		Body->SetWidth(12); Body->SetLength(6);
		Body->SetWaveAmplitude(0.75f); Body->SetWaveLength(12);
		Body->SetTransparency(0);
		Body->SetWaterColor(Color3(0.01f, 0.62f, 0.46f));
		Body->SetParent(World);
		const auto First = Publish();
		auto Image = Renderer.Capture(First);
		Save(Folder, "Crest.png", Image);
		Require(First->Frame.Water != nullptr, "published frame contains water");
		CheckEdge(Dry, Image, World->CaptureWaterFrame(), First->Frame.Camera, Engine);
		const auto With = EditorViewportRendererTestAccess::Metrics(Renderer);
		const auto &Surface = First->Frame.Water->Bodies[0];
		Require(With.WaterDraws == Empty.WaterDraws + 1 &&
			With.WaterVertices == Empty.WaterVertices + 2 * Surface.CellsX + 4 &&
			With.WaterTriangles == Empty.WaterTriangles + 2 * Surface.CellsX * Surface.CellsZ,
			"bounded procedural grid submitted once");
		Require(Image.RgbPixels == Renderer.Capture(First).RgbPixels, "paused water changes with presentation time");
		for (int I = 0; I < 36; ++I) World->StepPhysics(1.0 / 60.0, std::nullopt);
		const auto Next = Publish();
		auto Later = Renderer.Capture(Next);
		Save(Folder, "Later.png", Later);
		Require(Later.RgbPixels != Image.RgbPixels && !Next->FullResync, "incremental packet moves GPU water");
		CheckEdge(Dry, Later, World->CaptureWaterFrame(), Next->Frame.Camera, Engine);
		const auto After = EditorViewportRendererTestAccess::Metrics(Renderer);
		Require(After.PipelineCreations == With.PipelineCreations, "water pipeline reused across wave steps");
		PlayerGraphicsSettings Quality;
		Quality.RenderQuality = "Low";
		Quality.ReflectionQuality = "Off";
		Renderer.SetGraphicsQuality(Quality);
		Publisher.RequestFullResync();
		const auto Low = Publish();
		const auto LowImage = Renderer.Capture(Low);
		Require(Low->Frame.Water->SimulationTime == Next->Frame.Water->SimulationTime &&
			Low->Frame.Water->Revision == Next->Frame.Water->Revision, "graphics settings changed simulation water");
		CheckEdge(Dry, LowImage, World->CaptureWaterFrame(), Low->Frame.Camera, Engine);
		Renderer.SetGraphicsQuality(std::nullopt);
		Publisher.RequestFullResync();
		Body->SetWaveDirection(-34);
		Body->SetWaveLength(15);
		Body->SetWaveAmplitude(0.35f);
		Body->SetChopAmplitude(0.08f);
		Body->SetChopDirection(-70);
		Body->SetChopLength(10);
		Body->SetChopPhase(74);
		Body->SetWaveSpread(0.95f);
		Body->SetCurrentX(2.5f);
		const auto Crossing = Publish();
		Require(Crossing->Frame.Water && Crossing->Frame.Water->Bodies[0].ModeCount == 6 &&
			Crossing->Frame.Water->Bodies[0].FlipDiagonal, "six modes with reversed diagonal");
		auto CrossedImage = Renderer.Capture(Crossing);
		Save(Folder, "Crossing.png", CrossedImage);
		CheckEdge(Dry, CrossedImage, World->CaptureWaterFrame(), Crossing->Frame.Camera, Engine);
		Body->SetWaveDirection(90);
		Body->SetWaveSpread(0);
		Body->SetChopAmplitude(0);
		const auto Transposed = Publish();
		Require(Transposed->Frame.Water && Transposed->Frame.Water->Bodies[0].CellsX == 1 &&
			Transposed->Frame.Water->Bodies[0].CellsZ > 1, "longitudinal axis transposition");
		const auto AlongZ = Renderer.Capture(Transposed);
		CheckEdge(Dry, AlongZ, World->CaptureWaterFrame(), Transposed->Frame.Camera, Engine);
		Body->SetWaveAmplitude(0);
		const auto Lake = Publish();
		const auto Flat = Renderer.Capture(Lake);
		CheckEdge(Dry, Flat, World->CaptureWaterFrame(), Lake->Frame.Camera, Engine);
		Body->Destroy();
		Require(Renderer.Capture(Publish()).RgbPixels == Dry.RgbPixels, "removal restores background");
	}

	void CheckHullLight(const std::filesystem::path &Folder) {
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		World->SetFluidEnabled(true);
		World->SetGravity(10);
		auto Sea = std::make_shared<WaterBody>();
		Sea->SetWakeStrength(1);
		Sea->SetRippleStrength(0.15f);
		Sea->SetParent(World);
		auto Ship = std::make_shared<Part>();
		Ship->SetCanCollide(false);
		Ship->SetBuoyancyEnabled(true);
		Ship->SetSize({3, 1.6f, 2});
		Ship->SetCFrame(CFrame(-2, -0.25f, 0));
		Ship->SetColor(Color3(0.025f, 0.075f, 0.13f));
		Ship->SetParent(World);
		World->StepPhysics(1.0 / 60.0, std::nullopt);
		EditorViewportRenderer Renderer(Width, Height);
		RenderPublisher Publisher;
		const auto View = MakeLookAtRenderCameraInput({0, 2.75f, 10}, {}, {0, 1, 0}, 42);
		const auto Capture = [&](bool Enabled) {
			auto Packet = std::make_shared<RenderPublication>(*Publisher.Publish(*World, View, Width, Height));
			auto State = std::make_shared<water::Frame>(*Packet->Frame.Water);
			auto &History = State->Bodies[0].Wakes;
			Require(History && History->Count == 0 && History->ContactCount == 1,
				"stationary hull has contact without a trailing wake");
			if (!Enabled) History.reset();
			Packet->Frame.Water = State;
			return Renderer.Capture(Packet);
		};
		const auto Center = [&](const char *Name) {
			auto Plain = Capture(false), Lit = Capture(true);
			Save(Folder, Name, Lit);
			std::size_t Count = 0, Total = 0;
			for (std::size_t I = 0; I < Lit.RgbPixels.size(); I += 3) {
				if (int(Plain.RgbPixels[I + 2]) - int(Lit.RgbPixels[I + 2]) <= 4) continue;
				++Count;
				Total += (I / 3) % Width;
			}
			Require(Count > 300, "hull has visible local contact");
			std::cout << "[Water:Contact] " << Count << " darkened pixels near x " << Total / Count << '\n';
			return Total / Count;
		};
		const auto Left = Center("ContactLeft.png");
		// Same water step, changed render pose. A retained starting physics
		// pose would leave the reflection behind on the other side.
		Ship->SetCFrame(CFrame(2, -0.25f, 0));
		const auto Right = Center("ContactRight.png");
		Require(Right > Left + 150, "contact uses the current render pose");
		Ship->Destroy();
		Require(Capture(true).RgbPixels == Capture(false).RgbPixels, "removed hull leaves no reflection");
	}

	void CheckDepthRaster(const std::filesystem::path &Folder) {
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		EditorViewportRenderer Renderer(Width, Height);
		RenderPublisher Publisher;
		const auto View = MakeLookAtRenderCameraInput({0, 15, 0}, {}, {0, 0, -1}, 45);
		const auto Draw = [&](const water::Frame *State) {
			auto Packet = std::make_shared<RenderPublication>(*Publisher.Publish(*World, View, Width, Height));
			auto &Camera = Packet->Frame.Camera;
			Camera.ProjectionMatrix = glm::orthoRH_ZO(-6.4f, 6.4f, -3.6f, 3.6f, Camera.NearPlane, Camera.FarPlane);
			Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
			if (State) Packet->Frame.Water = std::make_shared<water::Frame>(*State);
			return Renderer.Capture(Packet);
		};
		const auto Dry = Draw(nullptr);
		const auto CheckMask = [&](const water::Frame &State, const EditorViewportFrame &Image) {
			std::size_t Different = 0, Clear = 0, Wet = 0;
			// Inspect pixel centers on both sides of the shoreline. No
			// terrain mesh is present to hide an erroneous water fragment.
			for (unsigned Y = 63; Y < Height - 63; Y += 3) for (unsigned X = 43; X < Width - 43; X += 3) {
				const auto P = glm::vec3((X + 0.5f - 640) * 0.01f, 0, (Y + 0.5f - 360) * 0.01f);
				const auto Point = water::Evaluate(State, P);
				const auto At = (std::size_t(Y) * Width + X) * 3;
				bool Visible = false;
				for (int I = 0; I < 3; ++I)
					if (std::abs(int(Dry.RgbPixels[At + I]) - int(Image.RgbPixels[At + I])) > 4) Visible = true;
				if (Point.InInfluence) ++Wet; else ++Clear;
				if (Visible != Point.InInfluence) ++Different;
			}
			std::cout << "[Water:Mask] wet " << Wet << " clear " << Clear << " different " << Different << '\n';
			Require(Wet && Clear && Different <= 4, "terrain and finite-volume visibility differ from native water");
		};

		water::Description Lake{.Id = 11, .Size = {12, 6}, .Color = {0.01f, 0.62f, 0.46f}, .Transparency = 0};
		Lake.Depth.Mode = water::DepthMode::Fixed;
		Lake.Depth.FixedDepth = 0.25f;
		Lake.Waves[0] = {0.65f, 12, 0, 35};
		const auto Frame = [&] { return water::Prepare(std::array{Lake}, 10, 0, 1, 1); };
		const auto Fixed = Frame();
		auto Trough = Draw(&Fixed);
		Save(Folder, "PoolTrough.png", Trough);
		CheckMask(Fixed, Trough);

		terrain::Field Field;
		std::vector<terrain::SampleWrite> Writes;
		for (int X = -8; X <= 8; ++X) for (int Z = -5; Z <= 5; ++Z) {
			const float Floor = std::max(-2.5f, 1.24f - std::hypot(float(X - 1), float(Z)));
			for (int Y = -4; Y <= 3; ++Y) {
				const auto D = static_cast<std::int16_t>((Y - Floor) * 512);
				Writes.push_back({{X, Y, Z}, {D, D < 0 ? 1u : 0u}});
			}
		}
		std::vector<terrain::ChunkKey> Keys;
		for (int Z : {-1, 0}) for (int Y : {-1, 0}) for (int X : {-1, 0}) Keys.push_back({X, Y, Z});
		const auto Commit = [&] {
			auto Edit = terrain::Field::Prepare(Field.Capture(Keys).value(), Writes);
			Require(Edit && Field.Commit(std::move(*Edit)).has_value(), "raster fixture terrain edit");
		};
		Commit();
		Lake.Depth.Mode = water::DepthMode::Terrain;
		Lake.Depth.TerrainDepthLimit = 4;
		Lake.Depth.ShoreFoam = 0.93f;
		Lake.Waves = {};
		std::shared_ptr<water::BedCache> Cache;
		const auto Read = [&](const water::Coverage &Cover = {}) {
			water::BedBudget Budget;
			water::CaptureBed(Lake, Field, Cover, Cache, Budget);
			return Frame();
		};
		const auto Calm = Read();
		const auto Metrics = [&] { return EditorViewportRendererTestAccess::Metrics(Renderer); };
		const auto Initial = Metrics();
		auto Island = Draw(&Calm);
		Save(Folder, "Island.png", Island);
		CheckMask(Calm, Island);
		const auto Warm = Metrics();
		Require(Warm.WaterBedTileUploads == Initial.WaterBedTileUploads + 4 &&
			Warm.WaterTriangles == Initial.WaterTriangles + 2, "calm island does not consume wave tessellation");
		Require(Draw(&Calm).RgbPixels == Island.RgbPixels && Metrics().WaterBedTileUploads == Warm.WaterBedTileUploads,
			"retained bed uses no new transfers and paused frame is stable");

		Writes = {{{4, 0, 1}, {-100, 1}}};
		Commit();
		const auto Cave = Read();
		const auto Changed = Draw(&Cave);
		CheckMask(Cave, Changed);
		Require(Metrics().WaterBedTileUploads == Warm.WaterBedTileUploads + 1 &&
			Changed.RgbPixels != Island.RgbPixels, "only changed tile uploaded for overhang");
		const auto Gap = Read([](glm::vec3 P, glm::vec3) { return P.x <= 0; });
		const auto Missing = Draw(&Gap);
		CheckMask(Gap, Missing);
		Require(Draw(&Calm).RgbPixels == Island.RgbPixels, "retained pre-edit publication restores correct pixels");
		Lake.Waves[0] = {0.45f, 14, -27, 35};
		Lake.Waves[1] = {0.08f, 9, 12, 64};
		Lake.WaveSpread = 0.8f;
		Lake.Depth.WaveAttenuationDepth = 3;
		const auto Coast = Read();
		auto Waves = Draw(&Coast);
		CheckMask(Coast, Waves);
		Save(Folder, "CoastalWaves.png", Waves);
		// Put the trail across the island and the missing column. It should
		// appear on wet pixels without filling either kind of hole.
		const auto BeforeWake = Metrics();
		auto Wake = std::make_shared<water::WakeFrame>();
		Wake->Count = 1;
		Wake->Segments[0] = {{-5, 0}, {5, 0}, 0.9f, 1, 1.4f, 0.05f};
		auto Trail = Coast;
		Trail.Bodies[0].Depth.WakeStrength = 1;
		Trail.Bodies[0].Wakes = Wake;
		auto Foam = Draw(&Trail);
		CheckMask(Trail, Foam);
		Save(Folder, "Wake.png", Foam);
		std::size_t Lit = 0;
		for (std::size_t I = 0; I < Foam.RgbPixels.size(); I += 3)
			if (int(Foam.RgbPixels[I]) - int(Waves.RgbPixels[I]) > 8) ++Lit;
		std::cout << "[Water:Wake] pixels brighter by over 8 red levels " << Lit << '\n';
		Require(Lit > 2000 && Metrics().WaterWakeSegments == BeforeWake.WaterWakeSegments + 1 &&
			Metrics().WaterBedTileUploads == BeforeWake.WaterBedTileUploads &&
			Draw(&Coast).RgbPixels == Waves.RgbPixels, "foam draws, leaves the bed intact and disappears cleanly");
		Require(Draw(nullptr).RgbPixels == Dry.RgbPixels, "bed retirement restores empty frame");
	}

	// Optional worst-case transfer and shading profile. Use the same scene
	// and camera in every case. Capture waits include driver and readback.
	void ProfileDepthRaster(const std::filesystem::path &Folder) {
		constexpr unsigned W = 1920, H = 1080;
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		EditorViewportRenderer Renderer(W, H);
		RenderPublisher Publisher;
		const auto View = MakeLookAtRenderCameraInput({0, 10, 12}, {}, {0, 1, 0}, 52);
		const auto Metrics = [&] { return EditorViewportRendererTestAccess::Metrics(Renderer); };
		auto Bed = std::make_shared<water::Bed>();
		Bed->First = {-512, -512};
		Bed->TileCount = {32, 32};
		for (std::size_t I = 0; I < water::MaximumBedTiles; ++I) {
			auto Tile = std::make_shared<water::BedTile>();
			for (int Z = 0; Z < 32; ++Z) for (int X = 0; X < 32; ++X)
				Tile->Heights[Z * 32 + X] = -4.0f + 2.0f * std::sin(0.19634954f * (X + Z));
			Bed->Tiles.push_back(std::move(Tile));
		}
		auto History = std::make_shared<water::WakeFrame>();
		std::array<std::shared_ptr<Part>, water::MaximumHullContacts> Hulls;
		for (std::size_t I = 0; I < Hulls.size(); ++I) {
			auto &Hull = Hulls[I];
			Hull = std::make_shared<Part>();
			Hull->SetAnchored(true);
			Hull->SetSize({3, 1.6f, 2});
			Hull->SetCFrame(CFrame(5.0f * float(I) - 7.5f, -0.2f, 0));
			Hull->SetParent(World);
			History->Contacts[History->ContactCount++] = Hull->GetObjectId();
			for (int J = 0; J < 4; ++J) {
				const auto End = glm::vec2(5.0f * float(I) - 7.5f, -1.0f - 2.0f * J);
				History->Segments[History->Count++] = {End - glm::vec2(0, 2), End, 1.5f, 1, 0.2f * (J + 1), 0.2f * J};
			}
		}
		water::Description Sea{.Id = 1, .Center = {-0.5f, 0, -0.5f}, .Size = {1022, 1022}};
		Sea.Waves[0] = {0.6f, 102, 24, 0};
		Sea.Waves[1] = {0.09f, 40, -49, 55};
		Sea.WaveSpread = 0.85f;
		Sea.Depth.TerrainDepthLimit = 28;
		std::ofstream Times(Folder / "BedGpu.csv");
		Times << "Case,Frame,SubmitUs,WaitUs,ExtractUs,Vertices,Triangles,Uploads,Bytes,Segments\n";
		for (int Test = 0; Test < 6; ++Test) {
			Sea.Depth.Mode = Test == 0 ? water::DepthMode::Unbounded :
				Test == 1 ? water::DepthMode::Fixed : water::DepthMode::Terrain;
			Sea.Depth.WaveAttenuationDepth = Test >= 3 ? 6 : 0;
			Sea.Depth.WakeStrength = Test >= 4 ? 1 : 0;
			Sea.Wakes = Test >= 4 ? History : nullptr;
			for (int I = 0; I < 150; ++I) {
				if (Test == 5) {
					// Replace one central tile per frame and retain the old
					// version in the previously submitted render publication.
					Bed = std::make_shared<water::Bed>(*Bed);
					const int Index = 16 * 32 + 16;
					auto Tile = std::make_shared<water::BedTile>(*Bed->Tiles[Index]);
					Tile->Heights[0] = I % 2 ? -4.0f : -4.2f;
					Bed->Tiles[Index] = std::move(Tile);
					++Bed->Revision;
				}
				Sea.Depth.TerrainBed = Test >= 2 ? Bed : nullptr;
				const auto State = water::Prepare(std::array{Sea}, 10, I / 60.0, I, 1);
				Require(water::ValidForRendering(State), "depth stress field admission");
				auto Packet = std::make_shared<RenderPublication>(*Publisher.Publish(*World, View, W, H));
				Packet->Frame.Water = std::make_shared<water::Frame>(State);
				const auto Before = Metrics();
				const auto Image = Renderer.CaptureBgra(Packet);
				const auto After = Metrics();
				const auto Uploads = After.WaterBedTileUploads - Before.WaterBedTileUploads;
				const auto Bytes = After.WaterBedUploadBytes - Before.WaterBedUploadBytes;
				const auto Segments = After.WaterWakeSegments - Before.WaterWakeSegments;
				const auto Expected = Test == 2 && !I ? 1024 : Test == 5 ? 1 : 0;
				Require(After.WaterDraws == Before.WaterDraws + 1 && Uploads == Expected && Bytes == Uploads * 8192 &&
					Segments == (Test >= 4 ? water::MaximumWakeSegments : 0), "depth stress upload or draw count");
				Times << Test << ',' << I << ',' << Image.RenderSubmission.count() << ',' << Image.GpuReadbackWait.count()
					<< ',' << Image.CpuExtraction.count() << ',' << After.WaterVertices - Before.WaterVertices << ','
					<< After.WaterTriangles - Before.WaterTriangles << ',' << Uploads << ',' << Bytes << ',' << Segments << '\n';
			}
		}
		Times.close();
		Require(bool(Times), "writing depth profile");
		std::cout << "[Water:GpuCost] six cases, 900 frames, 1024 initial uploads and 150 single-tile edits passed\n";
	}

	void CheckCapacity(const std::filesystem::path &Folder, bool Profile) {
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto Seas = water::test::CapacityField(World);
		const unsigned W = Profile ? 2560 : Width, H = Profile ? 1440 : Height;
		EditorViewportRenderer Renderer(W, H);
		RenderPublisher Publisher;
		const auto Above = MakeLookAtRenderCameraInput({0, 750, 0}, {}, {0, 0, -1}, 92);
		std::ofstream Times;
		if (Profile) {
			Times.open(Folder / "Capacity.csv");
			Times << "Step,SubmitUs,WaitUs,ExtractUs,Draws,Vertices,Triangles\n";
		}
		const auto Draw = [&](bool Expected, int Index) {
			const auto Packet = Publisher.Publish(*World, Above, W, H);
			Require(bool(Packet->Frame.Water) == Expected, "partial publication at grid limit");
			const auto Before = EditorViewportRendererTestAccess::Metrics(Renderer);
			auto Image = Renderer.Capture(Packet);
			const auto After = EditorViewportRendererTestAccess::Metrics(Renderer);
			const auto Draws = After.WaterDraws - Before.WaterDraws;
			const auto Triangles = After.WaterTriangles - Before.WaterTriangles;
			const auto Vertices = After.WaterVertices - Before.WaterVertices;
			constexpr auto StripVertices = water::MaximumBodies * 128 * (256 * 2 + 4);
			Require(Draws == (Expected ? water::MaximumBodies : 0) && Vertices == (Expected ? StripVertices : 0) &&
				Triangles == (Expected ? 2 * water::MaximumCells : 0), "incorrect capacity draw");
			if (Index == 0) {
				Save(Folder, "EightBodies.png", Image);
				std::cout << "[Water:Capacity] " << Draws << " draws " << Vertices << " vertices "
					<< Triangles << " triangles at " << W << "x" << H << '\n';
			}
			if (Profile && Index >= 30)
				Times << Index << ',' << Image.RenderSubmission.count() << ',' << Image.GpuReadbackWait.count()
					<< ',' << Image.CpuExtraction.count() << ',' << Draws << ',' << Vertices << ',' << Triangles << '\n';
		};
		for (int I = 0; I < (Profile ? 330 : 1); ++I) {
			World->StepPhysics(1.0 / 60.0, std::nullopt);
			Draw(true, I);
		}
		Seas.front()->SetWidth(555);
		Require(World->CaptureWaterFrame().Failure == water::Issue::GridLimit, "fixture must exceed grid limit");
		Draw(false, -1);
		Seas.front()->SetWidth(552);
		Draw(true, -1);
		if (Profile) {
			Times.close();
			Require(bool(Times), "writing capacity timings");
		}
	}

	// Optional paired capture measurement. Changing only the publication's
	// water pointer holds camera, simulation, lighting and hull pose constant.
	// These are host submission and synchronous fence waits, not GPU timestamps.
	void ProfileCaptures(Workspace &World, RunService &Run, Part &Hull, const std::filesystem::path &Folder) {
		constexpr unsigned W = 1920, H = 1080;
		EditorViewportRenderer Renderer(W, H);
		RenderPublisher Publisher;
		std::ofstream Output(Folder / "WaterCapture.csv");
		Output << "Step,Wet,SubmitUs,WaitUs,ExtractUs,Vertices,Triangles\n";
		for (unsigned I = 0; I < 3700; ++I) {
			World.StepPhysics(1.0 / 60.0, std::nullopt);
			Run.PostSimulation->Fire(1.0f / 60.0f);
			const auto Target = Hull.GetCFrame().Position + glm::vec3(0, 2.4f, 0);
			const auto View = MakeLookAtRenderCameraInput(Target + glm::vec3(7, 2.5f, 13), Target, {0, 1, 0}, 43);
			for (unsigned Pass = 0; Pass < 2; ++Pass) {
				const bool Wet = (I + Pass) % 2 != 0;
				auto Packet = std::make_shared<RenderPublication>(*Publisher.Publish(World, View, W, H));
				Require(Packet->Frame.Water != nullptr, "missing measured water");
				if (!Wet) Packet->Frame.Water.reset();
				const auto Before = EditorViewportRendererTestAccess::Metrics(Renderer);
				const auto Image = Renderer.CaptureBgra(Packet);
				const auto After = EditorViewportRendererTestAccess::Metrics(Renderer);
				Require(After.WaterDraws - Before.WaterDraws == (Wet ? 1u : 0u), "invalid comparison draw count");
				if (I >= 100) Output << I - 99 << ',' << Wet << ',' << Image.RenderSubmission.count() << ','
					<< Image.GpuReadbackWait.count() << ',' << Image.CpuExtraction.count() << ','
					<< After.WaterVertices - Before.WaterVertices << ',' << After.WaterTriangles - Before.WaterTriangles << '\n';
			}
		}
		Output.close();
		Require(bool(Output), "writing capture profile");
	}

	void Press(DataModel &Game, LogicalKey Key) {
		const auto Physical = std::dynamic_pointer_cast<UserInputService>(Game.GetService("UserInputService"));
		const auto Input = std::dynamic_pointer_cast<InputService>(Game.GetService("InputService"));
		Require(Physical && Input, "missing input service");
		for (const auto State : {ButtonState::Pressed, ButtonState::Released}) {
			const HostEvent Event = KeyEvent{.Device = {1}, .Logical = Key, .State = State};
			(void)Physical->ProcessEvent(Event);
			(void)Input->ProcessEvent(Event);
		}
		Input->EndFrame();
	}

	// Drive the actual Luau input callbacks and follow camera. The optional
	// recording uses the same 1, 3, 2, P and V keys as the packaged scene.
	void CheckControls(DataModel &Game, Workspace &World, RunService &Run, Part &Hull, Part &Band,
		EditorViewportRenderer &Renderer, RenderPublisher &Publisher, const std::filesystem::path &Folder) {
		const auto Sea = std::dynamic_pointer_cast<WaterBody>(World.FindFirstChild("OuterBay", true));
		const auto Camera = World.GetCurrentCamera();
		Require(Sea && Camera, "missing sample controls");
		Press(Game, LogicalKey::P);
		std::array<std::shared_ptr<Part>, 4> Probes;
		for (std::size_t I = 0; I < Probes.size(); ++I) {
			Probes[I] = std::dynamic_pointer_cast<Part>(World.FindFirstChild("Probe" + std::to_string(I + 1), true));
			Require(Probes[I] && Probes[I]->GetAnchored(), "P should create four fixed gauges");
		}
		std::ofstream Movie;
		if (!Folder.empty()) {
			Movie.open(Folder / "Conditions.rgb", std::ios::binary);
			Require(bool(Movie), "opening controls recording");
		}
		constexpr std::array Keys{LogicalKey::One, LogicalKey::Three, LogicalKey::Two};
		constexpr std::array Amplitudes{0.0f, 2.75f, 1.25f};
		constexpr std::array Names{"Calm", "Swell", "HarborProbes"};
		for (std::size_t N = 0; N < Keys.size(); ++N) {
			const auto Start = Sea->GetWaveAmplitude();
			Press(Game, Keys[N]);
			if (N > 0) Press(Game, LogicalKey::V);
			float Minimum = 100, Peak = -100;
			for (int I = 1; I <= 600; ++I) {
				World.StepPhysics(1.0 / 60.0, std::nullopt);
				Run.PostSimulation->Fire(1.0f / 60.0f);
				const float T = std::min(1.0f, float(I) / 480);
				const float Expected = Start + (Amplitudes[N] - Start) * (T * T * (3 - 2 * T));
				Require(std::abs(Sea->GetWaveAmplitude() - Expected) < 0.0001f, "sea state missed simulation time");
				Require(Camera->GetFieldOfView() == (N == 1 ? 51 : 43), "V did not switch the live camera");
				const auto State = World.CaptureWaterFrame();
				const auto Pose = Hull.GetCFrame();
				const auto Center = water::Evaluate(State, Pose.Position);
				const auto Gauge = Band.GetCFrame().Position;
				Require(State.Visible() && State.Count == 1 && Center.InInfluence &&
					Gauge.y == water::Evaluate(State, Gauge).Height, "sea change desynchronized marker");
				const float Freeboard = Pose.Position.y + 0.8f - Center.Height;
				Require(Freeboard > 0 && Freeboard < 1.6f && Pose.Rotation[1].y > 0.6f, "unstable sea transition");
				Minimum = std::min(Minimum, Freeboard);
				Peak = std::max(Peak, Freeboard);
				for (std::size_t J = 0; J < Probes.size(); ++J) {
					const auto Location = Probes[J]->GetCFrame().Position;
					const auto Probe = water::Evaluate(State, Location);
					const auto Corner = Pose.PointToWorldSpace({J < 2 ? -3.0f : 3.0f, 0.37f, J % 2 ? 2.22f : -2.22f});
					Require(Probe.InInfluence && Probe.Height == Location.y && std::abs(Corner.x - Location.x) < 0.0001f &&
						std::abs(Corner.z - Location.z) < 0.0001f, "batch gauge mismatched pose or water");
				}
				if (Movie.is_open() && I % 2 == 0) {
					const auto Packet = Publisher.Publish(World, MakeRenderCameraInput(*Camera), Width, Height);
					Require(Packet->Frame.Water && Packet->Frame.Water->Revision == State.Revision &&
						Packet->Frame.Water->Step == State.Step, "published sea transition missed query boundary");
					auto Image = Renderer.Capture(Packet);
					if (I == 540) Save(Folder, (std::string(Names[N]) + ".png").c_str(), Image);
					Movie.write(reinterpret_cast<const char *>(Image.RgbPixels.data()), Image.RgbPixels.size());
					Require(Image.RgbPixels.size() == Width * Height * 3 && Movie, "writing controls recording");
				}
			}
			const auto Surface = World.CaptureWaterFrame().Bodies[0];
			Require(Surface.ModeCount == (N == 0 ? 0 : 6), "wrong sea state");
			std::cout << "[Water:Controls] " << Names[N] << " center freeboard " << Minimum << " to " << Peak
				<< ", cells " << Surface.CellsX << " by " << Surface.CellsZ << '\n';
		}
		Press(Game, LogicalKey::P);
		for (const auto &Probe : Probes) Require(Probe->GetDestroyed(), "P should retire all gauges");
	}

	double Luma(const EditorViewportFrame &Frame, unsigned X, unsigned Y) {
		const auto At = (Y * Frame.Width + X) * 3;
		const auto &RGB = Frame.RgbPixels;
		return (54 * RGB[At] + 183 * RGB[At + 1] + 19 * RGB[At + 2]) / 256.0;
	}

	// A fixed camera looking at unobstructed water. Screen-space luma changes
	// include real wave motion. These measurements alone cannot identify aliasing.
	void ReviewMotion(Workspace &World, RunService &Run, EditorViewportRenderer &Renderer,
		RenderPublisher &Publisher, const std::filesystem::path &Folder) {
		const auto Camera = MakeLookAtRenderCameraInput({120, 4.8f, 100}, {113, 1.6f, 86}, {0, 1, 0}, 43);
		std::ofstream Output(Folder / "Motion.csv");
		Output << "Step,Region,Samples,MeanLuma,MeanAbsChange,ChangedOver12,ChangedOver32,"
			"MeanAbsScaleDifference,MeanAbsChangeDifference,MeanAbsReferenceChange\n";
		// Compare the same state with the four corresponding display-space samples
		// at twice the width and height. The higher resolution also has its own
		// shader footprint, so this measures consistency across scales.
		EditorViewportRenderer LargeRenderer(Width * 2, Height * 2);
		RenderPublisher LargePublisher;
		EditorViewportFrame Previous, PreviousLarge;
		const auto Reference = [&](const EditorViewportFrame &Frame, unsigned X, unsigned Y) {
			return (Luma(Frame, X * 2, Y * 2) + Luma(Frame, X * 2 + 1, Y * 2) +
				Luma(Frame, X * 2, Y * 2 + 1) + Luma(Frame, X * 2 + 1, Y * 2 + 1)) * 0.25;
		};
		for (int I = 0; I <= 180; ++I) {
			World.StepPhysics(1.0 / 60.0, std::nullopt);
			Run.PostSimulation->Fire(1.0f / 60.0f);
			const auto Packet = Publisher.Publish(World, Camera, Width, Height);
			Require(Packet->Frame.Water && Packet->Frame.Water->Count == 1, "review lost the sea");
			auto Image = Renderer.Capture(Packet);
			const auto High = LargePublisher.Publish(World, Camera, Width * 2, Height * 2);
			Require(High->Frame.Water && High->Frame.Water->Step == Packet->Frame.Water->Step &&
				High->Frame.Water->Revision == Packet->Frame.Water->Revision, "resolution comparison lost sync");
			auto Detail = LargeRenderer.Capture(High);
			Require(Image.Width == Width && Image.Height == Height && Image.RgbPixels.size() == Width * Height * 3 &&
				Detail.Width == 2 * Width && Detail.Height == 2 * Height &&
				Detail.RgbPixels.size() == Width * Height * 12, "review capture size changed");
			if (!I) {
				Save(Folder, "OpenWater.png", Image);
				Save(Folder, "OpenWater2x.png", Detail);
				Previous = std::move(Image);
				PreviousLarge = std::move(Detail);
				continue;
			}
			for (unsigned Row : {240u, 512u}) {
				unsigned Count = 0, Changes = 0, Large = 0;
				double Sum = 0, Delta = 0, Scale = 0, Residual = 0, ReferenceChange = 0;
				for (unsigned Y = Row; Y < Row + 128; Y += 2) {
					for (unsigned X = 64; X < Width - 64; X += 2) {
						const auto Value = Luma(Image, X, Y);
						const auto Difference = Value - Luma(Previous, X, Y);
						const auto Change = std::abs(Difference);
						const auto Target = Reference(Detail, X, Y);
						const auto TargetDelta = Target - Reference(PreviousLarge, X, Y);
						Scale += std::abs(Value - Target);
						Residual += std::abs(Difference - TargetDelta);
						ReferenceChange += std::abs(TargetDelta);
						Sum += Value;
						Delta += Change;
						Changes += Change > 12;
						Large += Change > 32;
						++Count;
					}
				}
				Output << Packet->Frame.Water->Step << ',' << (Row == 240 ? "Far" : "Near") << ',' << Count
					<< ',' << Sum / Count << ',' << Delta / Count << ',' << Changes << ',' << Large << ','
					<< Scale / Count << ',' << Residual / Count << ',' << ReferenceChange / Count << '\n';
			}
			Previous = std::move(Image);
			PreviousLarge = std::move(Detail);
		}
		Output.close();
		Require(bool(Output), "writing water motion measurements");
	}

	// The boat takes a different pose in each preset. Compare another part of
	// the bay from the same overhead camera at the same 36 phases. Restore
	// Harbor before each physics step so the comparisons never move the boat.
	void ReviewConditions(Workspace &World, RunService &Run, WaterBody &Sea, EditorViewportRenderer &Renderer,
		RenderPublisher &Publisher, const std::filesystem::path &Folder) {
		const auto Camera = MakeLookAtRenderCameraInput({120, 28, 100}, {120, 0, 100}, {0, 0, -1}, 50);
		const auto SetSurface = [&](float Main, float Chop, float Ripples) {
			Sea.SetWaveAmplitude(Main);
			Sea.SetChopAmplitude(Chop);
			Sea.SetRippleStrength(Ripples);
		};
		const glm::vec3 Harbor(Sea.GetWaveAmplitude(), Sea.GetChopAmplitude(), Sea.GetRippleStrength());
		Require(Harbor == glm::vec3(1.25f, 0.2f, 0.87f), "expected harbor before comparison");
		std::ofstream Output(Folder / "Conditions.csv");
		Output << "Step,Sea,MeanLuma,BlockDeviation\n";
		for (int I = 0; I < 36; ++I) {
			if (I > 0) {
				for (int J = 0; J < 30; ++J) {
					World.StepPhysics(1.0 / 60.0, std::nullopt);
					Run.PostSimulation->Fire(1.0f / 60.0f);
				}
			}
			const auto Step = World.CaptureWaterFrame().Step;
			const auto Measure = [&](const char *Name) {
				const auto Packet = Publisher.Publish(World, Camera, Width, Height);
				Require(Packet->Frame.Water && Packet->Frame.Water->Step == Step, "preset comparison lost sync");
				auto Frame = Renderer.Capture(Packet);
				Require(Frame.Width == Width && Frame.Height == Height &&
					Frame.RgbPixels.size() == Width * Height * 3, "overhead capture size changed");
				if (!I) Save(Folder, (std::string(Name) + "Field.png").c_str(), Frame);
				// 10 x 8 tile means reduce the contribution of individual glints.
				double Sum = 0, Squares = 0;
				for (unsigned Y = 120; Y < 600; Y += 60) {
					for (unsigned X = 320; X < 960; X += 64) {
						double Tile = 0;
						for (unsigned V = Y; V < Y + 60; ++V) {
							for (unsigned U = X; U < X + 64; ++U) Tile += Luma(Frame, U, V);
						}
						Tile /= 64 * 60;
						Sum += Tile;
						Squares += Tile * Tile;
					}
				}
				const double Mean = Sum / 80;
				Output << Step << ',' << Name << ',' << Mean << ','
					<< std::sqrt(std::max(0.0, Squares / 80 - Mean * Mean)) << '\n';
			};
			SetSurface(0, 0, 0.08f);
			Measure("Calm");
			SetSurface(2.75f, 0.44f, 1);
			Measure("Swell");
			SetSurface(Harbor.x, Harbor.y, Harbor.z);
			Measure("Harbor");
		}
		Output.close();
		Require(bool(Output), "writing water conditions");
	}

	// Compare the actual first or last moving frame to flat water at that
	// exact simulation boundary. No camera motion, clock drift, or hull motion
	// can hide a texture rotation. Measure the bright water to the right of the boat.
	bool CheckRippleJoin(Workspace &World, WaterBody &Sea, const RenderCameraInput &View,
		EditorViewportRenderer &Renderer, RenderPublisher &Publisher,
		const std::filesystem::path &Folder, const char *Label) {
		const auto Capture = [&] {
			return Renderer.Capture(Publisher.Publish(World, View, Width, Height));
		};
		const auto Main = Sea.GetWaveAmplitude(), Chop = Sea.GetChopAmplitude();
		const auto Heading = Sea.GetWaveDirection(), Detail = Sea.GetRippleStrength();
		Require(Main > 0 && Main < 0.0001f && Chop > 0 && Chop < 0.0001f &&
			Heading == 20 && std::abs(Detail - 0.08f) < 0.0001f, "missing Calm and Harbor endpoint");
		auto Moving = Capture();
		Sea.SetWaveAmplitude(0);
		auto ChopOnly = Capture();
		Sea.SetChopAmplitude(0);
		Sea.SetRippleStrength(0.08f);
		auto Calm = Capture();
		const auto State = World.CaptureWaterFrame();
		Require(State.Count == 1 && State.Bodies[0].ModeCount == 0 &&
			State.Bodies[0].CellsX == 1 && State.Bodies[0].CellsZ == 1, "Calm must still be a flat plane");
		Sea.SetWaveDirection(0);
		auto Rotated = Capture();
		Sea.SetWaveDirection(Heading);
		Sea.SetRippleStrength(Detail);
		Sea.SetChopAmplitude(Chop);
		Sea.SetWaveAmplitude(Main);
		Require(Capture().RgbPixels == Moving.RgbPixels, "restoring the same sea changed the ripple pattern");
		const auto Difference = [&](const EditorViewportFrame &Other) {
			constexpr unsigned Left = Width * 13 / 20, Right = Width * 19 / 20;
			constexpr unsigned Top = Height * 9 / 25, Bottom = Height * 3 / 5;
			double Sum = 0;
			for (unsigned Y = Top; Y < Bottom; ++Y) {
				const auto End = (Y * Width + Right) * 3;
				for (unsigned I = (Y * Width + Left) * 3; I < End; ++I)
					Sum += std::abs(int(Calm.RgbPixels[I]) - int(Other.RgbPixels[I]));
			}
			return Sum / ((Right - Left) * (Bottom - Top) * 3);
		};
		const auto MainChange = Difference(Moving), ChopChange = Difference(ChopOnly), Rotation = Difference(Rotated);
		std::cout << "[Water:Blend] " << Label << " step " << State.Step << " moving " << MainChange
			<< " chop-only " << ChopChange << " rotated " << Rotation << '\n';
		if (!Folder.empty()) {
			Save(Folder, (std::string(Label) + "Moving.png").c_str(), Moving);
			Save(Folder, (std::string(Label) + "Calm.png").c_str(), Calm);
		}
		return MainChange < 0.10 && ChopChange < 0.10 && Rotation > 0.50;
	}

	void CheckPanel(DataModel &Game, Workspace &World, RunService &Run, Part &Hull,
		EditorViewportRenderer &Renderer, RenderPublisher &Publisher, const std::filesystem::path &Folder) {
		const auto Screen = Game.FindFirstChild("HarborControls", false);
		const auto Sea = std::dynamic_pointer_cast<WaterBody>(World.FindFirstChild("OuterBay", true));
		const auto Camera = World.GetCurrentCamera();
		Require(Screen && Sea && Camera, "missing water panel");
		const auto HeightText = std::dynamic_pointer_cast<TextLabel>(Screen->FindFirstChild("SurfaceY", true));
		const auto BoardText = std::dynamic_pointer_cast<TextLabel>(Screen->FindFirstChild("Freeboard", true));
		Require(HeightText && BoardText, "missing water telemetry");
		const auto Activate = [&](const char *Name) {
			auto Item = std::dynamic_pointer_cast<TextButton>(Screen->FindFirstChild(Name, true));
			Require(Item && !Item->Activated->Connections.empty(), "missing connected water button");
			Item->Activated->Fire({});
		};
		const auto Advance = [&](int Steps) {
			for (int I = 0; I < Steps; ++I) {
				World.StepPhysics(1.0 / 60.0, std::nullopt);
				Run.PostSimulation->Fire(1.0f / 60.0f);
			}
		};
		Activate("HarborCalm");
		Advance(120);
		const float Midpoint = Sea->GetWaveAmplitude();
		Require(Midpoint > 0 && Midpoint < 1.25f, "panel blend never started");
		Activate("HarborRipples");
		Activate("HarborSwell");
		Require(Sea->GetWaveAmplitude() == Midpoint, "panel retarget teleported the surface");
		Activate("HidePanel");
		Advance(240);
		Activate("OpenPanel");
		Require(std::abs(Sea->GetWaveAmplitude() - (Midpoint + 2.75f) * 0.5f) < 0.0001f &&
			Sea->GetRippleStrength() == 0, "hidden controls lost their transition or ripple override");
		Activate("HarborSwell");
		Advance(241);
		Require(Sea->GetWaveAmplitude() == 2.75f, "repeated selection restarted the blend");
		Activate("HarborRipples");
		Require(Sea->GetRippleStrength() == 1, "lost preset ripple strength");
		Activate("HarborProbes");
		Activate("HarborView");
		Advance(1);
		const auto Gauge = World.FindFirstChild("Probe4", true);
		Require(Gauge && Camera->GetFieldOfView() == 51, "pointer and keyboard actions diverged");
		Activate("HarborProbes");
		Activate("HarborView");
		Require(Gauge->GetDestroyed(), "gauges leaked after panel toggle");
		// Matched pairs have the same camera, pose and fixed water time.
		constexpr std::array Actions{"HarborSwell", "HarborCalm", "HarborWaves"};
		constexpr std::array Names{"Swell", "Calm", "Harbor"};
		constexpr std::array Heights{2.75f, 0.0f, 1.25f};
		std::ofstream Poses;
		if (!Folder.empty()) {
			Poses.open(Folder / "Poses.csv");
			Poses << "Sea,Step,Seconds,X,Y,Z,Xx,Xy,Xz,Yx,Yy,Yz,Zx,Zy,Zz,SizeX,SizeY,SizeZ,SurfaceY\n";
		}
		for (std::size_t I = 0; I < Actions.size(); ++I) {
			Activate(Actions[I]);
			Advance(540);
			Require(Sea->GetWaveAmplitude() == Heights[I], "button missed target preset");
			const auto Before = World.CaptureWaterFrame();
			const auto Position = Hull.GetCFrame().Position;
			const auto Reference = water::Evaluate(Before, Position);
			if (!Folder.empty()) {
				const auto Pose = Hull.GetCFrame();
				Poses << Names[I] << ',' << Before.Step << ',' << std::setprecision(17) << Before.SimulationTime;
				for (const auto V : {Position, Pose.Rotation[0], Pose.Rotation[1], Pose.Rotation[2], glm::vec3(Hull.GetSize())})
					Poses << ',' << V.x << ',' << V.y << ',' << V.z;
				Poses << ',' << Reference.Height << '\n';
			}
			const auto Original = Sea->GetRippleStrength();
			for (bool Fine : {true, false}) {
				if (!Fine) {
					Activate("HarborRipples"); // Also requests a fresh panel reading.
					const auto Top = Hull.GetCFrame().PointToWorldSpace({0, 0.8f, 0});
					const auto Y = water::Evaluate(Before, Top).Height;
					Require(std::abs(std::stof(HeightText->GetText()) - Y) <= 0.0051f &&
						std::abs(std::stof(BoardText->GetText()) - (Top.y - Y)) <= 0.0051f, "incorrect panel readings");
				}
				const auto Current = World.CaptureWaterFrame();
				const auto Point = water::Evaluate(Current, Position);
				Require(Current.Step == Before.Step && Point.InInfluence && Point.Height == Reference.Height &&
					Point.Normal == Reference.Normal && Point.Velocity == Reference.Velocity &&
					Sea->GetRippleStrength() == (Fine ? Original : 0), "shading toggle changed gameplay");
				if (Folder.empty()) continue;
				const auto Eye = Position + glm::vec3(-8, 0, 9);
				const auto Level = water::Evaluate(Before, Eye).Height;
				const auto Aim = glm::vec3(Position.x - 0.36f, 2.3f + 0.33f * Position.y, Position.z);
				const auto Capture = [&](const char *View, const RenderCameraInput &Input) {
					const std::string Name = std::string(Names[I]) + View + (Fine ? ".png" : "Smooth.png");
					auto Image = Renderer.Capture(Publisher.Publish(World, Input, Width, Height));
					Save(Folder, Name.c_str(), Image);
				};
				Capture("Follow", MakeRenderCameraInput(*Camera));
				Capture("Low", MakeLookAtRenderCameraInput({Eye.x, std::max(Aim.y, Level + 1.1f), Eye.z}, Aim, {0, 1, 0}, 51));
				Capture("Above", MakeLookAtRenderCameraInput(Position + glm::vec3(0, 28, 0), Position, {0, 0, -1}, 50));
			}
			Activate("HarborRipples");
		}
		if (!Folder.empty()) {
			Poses.close();
			Require(bool(Poses), "writing measured water poses");
			ReviewMotion(World, Run, Renderer, Publisher, Folder);
			ReviewConditions(World, Run, *Sea, Renderer, Publisher, Folder);
		}
		const auto Bed = std::dynamic_pointer_cast<TextLabel>(Screen->FindFirstChild("DepthValue1", true));
		const auto Detail = std::dynamic_pointer_cast<TextLabel>(Screen->FindFirstChild("DepthStatus", true));
		using Depth = Enums::WaterDepthMode;
		const auto Shallows = Sea->GetShallowDepth(), Foam = Sea->GetShoreFoam();
		Activate("DepthFixed");
		Advance(60);
		const float Half = Sea->GetWaveAmplitude();
		Require(Half > 0 && Half < 1.25f && Sea->GetDepthMode() == Depth::Unbounded,
			"depth selection must ease out before changing dispersion");
		Require(Sea->GetShallowDepth() > 0 && Sea->GetShallowDepth() < Shallows &&
			Sea->GetShoreFoam() > 0 && Sea->GetShoreFoam() < Foam, "depth switch left the old material at full strength");
		Activate("DepthUnbounded");
		Require(Sea->GetWaveAmplitude() == Half, "cancelled depth switch stepped the waves");
		Advance(70);
		Require(Sea->GetWaveAmplitude() == 1.25f && Sea->GetDepthMode() == Depth::Unbounded,
			"cancelling a depth change did not restore the original sea");
		Require(Sea->GetShallowDepth() == Shallows && Sea->GetShoreFoam() == Foam, "cancelled fade lost its material");
		Activate("HarborSwell");
		Advance(481);
		const auto Change = [&](const char *Button, Depth Target) {
			const auto Before = Sea->GetDepthMode();
			Activate(Button);
			Require(Sea->GetDepthMode() == Before && Sea->GetWaveAmplitude() == 2.75f,
				"starting a change moved the waterline");
			const glm::vec3 Probe(-3, 0, 2);
			float Height = water::Evaluate(World.CaptureWaterFrame(), Probe).Height;
			for (int Step = 1; Step <= 246; ++Step) {
				if (Step == 87) Activate(Button);
				const auto Old = Sea->GetDepthMode();
				Advance(1);
				if (Sea->GetDepthMode() != Old) {
					Require(Sea->GetWaveAmplitude() == 0 && Sea->GetChopAmplitude() == 0,
						"changed dispersion while waves were present");
					Require(Sea->GetShallowDepth() == 0 && Sea->GetShoreFoam() == 0,
						"changed bed with depth-dependent color, transmission or foam");
				}
				const auto Point = water::Evaluate(World.CaptureWaterFrame(), Probe);
				Require(Point.InInfluence && std::abs(Point.Height - Height) < 0.12f,
					"discontinuous swell when changing depth");
				Height = Point.Height;
			}
			Require(Sea->GetDepthMode() == Target && Sea->GetWaveAmplitude() == 2.75f,
				"repeat click restarted depth change or failed to restore swell");
			Require(Sea->GetShallowDepth() == Shallows && Sea->GetShoreFoam() == Foam,
				"depth change failed to restore the material");
		};
		Change("DepthFixed", Depth::Fixed);
		Require(Bed && Detail && Sea->GetDepthMode() == Depth::Fixed &&
			Sea->GetFixedDepth() == 4 && Bed->GetText() == "-4.00", "panel selects and measures the fixed floor");
		Activate("DepthTerrain");
		Require(Sea->GetDepthMode() == Enums::WaterDepthMode::Fixed && Sea->GetWidth() == 640 &&
			Detail->GetText().find("Terrain") != std::string::npos, "empty world retains the last usable mode");
		Change("DepthUnbounded", Depth::Unbounded);
		Require(Sea->GetDepthMode() == Depth::Unbounded && Bed->GetText() == "--",
			"panel clears fixed floor telemetry");
		Activate("HarborWakes");
		Require(Sea->GetWakeStrength() == 0, "panel disables foam trails");
		Activate("HarborWakes");
		Require(Sea->GetWakeStrength() > 0, "panel enables foam trails");
		Activate("HarborCalm");
		Advance(481);
		Require(Sea->GetWaveAmplitude() == 0, "failed to reach Calm");
		Activate("HarborWaves");
		Advance(1);
		const bool Depart = CheckRippleJoin(World, *Sea, MakeRenderCameraInput(*Camera),
			Renderer, Publisher, Folder, "DepartCalm");
		Advance(479);
		Require(Sea->GetWaveAmplitude() == 1.25f, "failed to reach Harbor");
		Activate("HarborCalm");
		Advance(479);
		const bool Return = CheckRippleJoin(World, *Sea, MakeRenderCameraInput(*Camera),
			Renderer, Publisher, Folder, "ReturnCalm");
		Advance(1);
		Require(Sea->GetWaveAmplitude() == 0 && Sea->GetChopAmplitude() == 0, "blend left residual waves");
		Require(Depart && Return, "ripple pattern must survive both sides of zero wave amplitude");
		Activate("HarborProbes");
		Sea->Destroy();
		Advance(1);
		Require(Screen->GetDestroyed() && !World.FindFirstChild("Probe1", true), "water panel or probe outlived sea");
		Press(Game, LogicalKey::P);
		Require(!World.FindFirstChild("Probe1", true), "input still active after sample teardown");
		std::cout << "[Water:Panel] all presets, retargeting, repeat, hide, gauges, view, smooth depth changes, cancellation, empty terrain, wakes, ripple isolation and teardown passed\n";
	}

	enum class HarborTrial { Normal, Swell, Cycling };

	void CheckExample(const std::filesystem::path &Folder, std::string_view Mode,
		HarborTrial Trial = HarborTrial::Normal) {
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		ScriptEngine Engine(Game);
		std::ifstream Source(GARGANTUAN_WATER_EXAMPLE);
		Require(bool(Source), "missing water harbor example");
		const auto Code = Luau::compile(std::string(std::istreambuf_iterator<char>(Source), {}));
		const int Loaded = luau_load(Engine.L, "WaterHarbor", Code.data(), Code.size(), 0);
		if (Loaded != LUA_OK || lua_pcall(Engine.L, 0, 0, 0) != LUA_OK)
			throw std::runtime_error(lua_tostring(Engine.L, -1));
		const auto Hull = std::dynamic_pointer_cast<Part>(World->FindFirstChild("Hull", true));
		const auto Marker = std::dynamic_pointer_cast<Part>(World->FindFirstChild("Waterline", true));
		const auto Run = std::dynamic_pointer_cast<RunService>(Game->GetService("RunService"));
		Require(Run && Marker && Marker->GetAnchored(), "missing Luau-driven marker");
		const auto Pennant = std::dynamic_pointer_cast<Part>(World->FindFirstChild("Pennant", true));
		Require(Pennant != nullptr, "missing mast marker");
		Require(Hull != nullptr && Hull->GetBuoyancyEnabled() && Hull->GetUseBuoyancyColumns(),
			"missing buoyant hull with integrated columns");
		if (Mode == "--profile") {
			ProfileCaptures(*World, *Run, *Hull, Folder);
			return;
		}
		std::ofstream Sequence;
		if (Mode == "--sequence") {
			Sequence.open(Folder / "Harbor.rgb", std::ios::binary);
			Require(bool(Sequence), "opening 1280x720 RGB24 sequence");
		}

		EditorViewportRenderer Renderer(Width, Height);
		RenderPublisher Publisher;
		float MinimumFreeboard = 100, MaximumFreeboard = -100;
		float DeckClearance = 100, MaximumDrift = 0;
		unsigned WetSteps = 0;
		const int Steps = Mode == "--endurance" ? 108000 : 900;
		if (Trial == HarborTrial::Swell) Press(*Game, LogicalKey::Three);
		constexpr std::array States{LogicalKey::One, LogicalKey::Three, LogicalKey::Two};
		for (int I = 1; I <= Steps; ++I) {
			if (Trial == HarborTrial::Cycling && (I - 1) % 1200 == 0)
				Press(*Game, States[((I - 1) / 1200) % States.size()]);
			World->StepPhysics(1.0 / 60.0, std::nullopt);
			Run->PostSimulation->Fire(1.0f / 60.0f);
			const auto &Profile = World->GetLastFluidProfile();
			Require(Profile.AppliedBodies == 1 && Profile.SampleCount == 8 && !Profile.ProviderFailed,
				"harbor setup has one native buoyant hull");
			const auto Pose = Hull->GetCFrame();
			const float Drift = std::hypot(Pose.Position.x, Pose.Position.z);
			Require(std::isfinite(Drift), "harbor position is nonfinite");
			MaximumDrift = std::max(MaximumDrift, Drift);
			if (I == 900 || I % 3600 == 0)
				std::cout << "[Water:Drift] seconds " << I / 60 << " center " << Pose.Position.x << " "
					<< Pose.Position.z << " peak radius " << MaximumDrift << '\n';
			const auto Top = Pose.Position + Pose.Rotation * glm::vec3(-0.1f, 6.92f, 0);
			Require(glm::distance(Top, Pennant->GetCFrame().Position) < 0.08f, "fittings drifted from hull pose");
			const auto State = World->CaptureWaterFrame();
			const auto Band = Marker->GetCFrame().Position;
			Require(Band.x == -8 && Band.z == -3 && Band.y == water::Evaluate(State, Band).Height,
				"Luau marker missed the completed waterline");
			const auto Point = water::Evaluate(State, Pose.Position);
			const float Freeboard = Pose.Position.y + 0.8f - Point.Height;
			Require(Point.InInfluence && std::isfinite(Freeboard) && std::abs(Freeboard) < 2 && Pose.Rotation[1].y > 0.6f,
				"harbor hull diverged or capsized");
			MinimumFreeboard = std::min(MinimumFreeboard, Freeboard);
			MaximumFreeboard = std::max(MaximumFreeboard, Freeboard);
			float Clearance = 100;
			for (const auto Local : {glm::vec3(-4.5f, 0.88f, 0), glm::vec3(-3.45f, 0.85f, 1.62f),
				glm::vec3(-3.45f, 0.85f, -1.62f), glm::vec3(3.45f, 0.85f, 1.62f), glm::vec3(3.45f, 0.85f, -1.62f)}) {
				const auto Deck = Pose.PointToWorldSpace(Local);
				const auto Surface = water::Evaluate(State, Deck);
				Require(Surface.InInfluence, "boat left the harbor");
				Clearance = std::min(Clearance, Deck.y - Surface.Height);
			}
			DeckClearance = std::min(DeckClearance, Clearance);
			if (Clearance < 0) ++WetSteps;
			const bool Proof = I == 60 || I == 300 || I == 900;
			if (Proof || (Sequence.is_open() && I % 2 == 0)) {
				const float T = float(I) / 900;
				const float Angle = 0.82f - 0.90f * T;
				const float Radius = 17.5f - 3.5f * std::sin(3.14159265f * T);
				const auto Target = glm::vec3(Pose.Position.x - 0.36f, 2.3f + 0.33f * Pose.Position.y, Pose.Position.z);
				const glm::vec3 Offset(Radius * std::sin(Angle), 5.5f - 5.4f * T, Radius * std::cos(Angle));
				const auto View = MakeLookAtRenderCameraInput(Target + Offset, Target, {0, 1, 0}, 43);
				const auto Packet = Publisher.Publish(*World, View, Width, Height);
				Require(Packet->Frame.Water && Packet->Frame.Water->Step == State.Step &&
					Packet->Frame.Water->Revision == State.Revision, "boat and ocean publication use the same clock");
				auto Image = Renderer.Capture(Packet);
				if (Proof) Save(Folder, I == 60 ? "Harbor.png" : I == 300 ? "Harbor5.png" : "Harbor15.png", Image);
				if (Sequence.is_open()) {
					Require(Image.RgbPixels.size() == Width * Height * 3, "unexpected RGB24 dimensions");
					Sequence.write(reinterpret_cast<const char *>(Image.RgbPixels.data()), Image.RgbPixels.size());
					Require(bool(Sequence), "writing water sequence");
				}
			}
		}
		const auto FinalSurface = World->CaptureWaterFrame().Bodies[0];
		Require(FinalSurface.ModeCount == 6 && std::abs(FinalSurface.Modes[0].Amplitude -
			(Trial == HarborTrial::Swell ? 2.75f : 1.25f) * (1 - 0.85f / 2)) < 0.0001f, "missing target swell");
		std::cout << "[Water:Example] " << Steps << " steps, center freeboard " << MinimumFreeboard << " to " << MaximumFreeboard
			<< ", deck minimum " << DeckClearance << ", wet steps " << WetSteps
			<< ", cells " << FinalSurface.CellsX << " by " << FinalSurface.CellsZ << '\n';
		Require(MinimumFreeboard > 0 && DeckClearance > -0.1f && WetSteps < 30, "harbor fixture takes excessive water");
		Require(MaximumDrift > 0.1f && MaximumDrift < 12, "mooring must permit motion and keep the boat in the bay");
		if (Mode.empty() || Mode == "--controls")
			CheckControls(*Game, *World, *Run, *Hull, *Marker, Renderer, Publisher,
				Mode == "--controls" ? Folder : std::filesystem::path{});
		if (Mode.empty() || Mode == "--review")
			CheckPanel(*Game, *World, *Run, *Hull, Renderer, Publisher,
				Mode == "--review" ? Folder : std::filesystem::path{});
	}
}

int main(int Count, char **Arguments) {
	try {
		std::filesystem::path Folder;
		const std::string_view Mode = Count == 3 ? Arguments[2] : "";
		Require(Count <= 3 && (Mode.empty() || Mode == "--profile" || Mode == "--sequence" ||
			Mode == "--endurance" || Mode == "--controls" || Mode == "--review" || Mode == "--depth" || Mode == "--depth-profile"),
			"expected [folder [--sequence|--profile|--endurance|--controls|--review|--depth|--depth-profile]]");
		if (Count >= 2) {
			Folder = Arguments[1];
			std::filesystem::create_directories(Folder);
		}
		gargantuan::BootstrapNativeRuntimeSchema();
		if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
		struct VideoGuard { ~VideoGuard() { SDL_QuitSubSystem(SDL_INIT_VIDEO); } } Guard;
		if (Mode == "--depth-profile") {
			ProfileDepthRaster(Folder);
			return 0;
		}
		CheckRaster(Folder);
		if (Mode.empty() || Mode == "--depth") {
			CheckDepthRaster(Folder);
			CheckHullLight(Folder);
		}
		if (Mode == "--depth") return 0;
		if (Mode.empty() || Mode == "--review") CheckCapacity(Folder, Mode == "--review");
		CheckExample(Folder, Mode);
		if (Mode == "--endurance") {
			std::filesystem::create_directories(Folder / "Swell");
			CheckExample(Folder / "Swell", Mode, HarborTrial::Swell);
			std::filesystem::create_directories(Folder / "Cycling");
			CheckExample(Folder / "Cycling", Mode, HarborTrial::Cycling);
		}
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Water:GPU] " << Error.what() << '\n';
		return 1;
	}
}
