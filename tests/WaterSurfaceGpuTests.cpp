// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#include "gargantuan/classes/Camera.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Part.hpp"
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
	}
}

int main(int Count, char **Arguments) {
	try {
		std::filesystem::path Folder;
		const std::string_view Mode = Count == 3 ? Arguments[2] : "";
		Require(Count <= 3 && (Mode.empty() || Mode == "--profile" || Mode == "--sequence" ||
			Mode == "--endurance" || Mode == "--controls"),
			"expected [folder [--sequence|--profile|--endurance|--controls]]");
		if (Count >= 2) {
			Folder = Arguments[1];
			std::filesystem::create_directories(Folder);
		}
		gargantuan::BootstrapNativeRuntimeSchema();
		if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
		struct VideoGuard { ~VideoGuard() { SDL_QuitSubSystem(SDL_INIT_VIDEO); } } Guard;
		CheckRaster(Folder);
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
