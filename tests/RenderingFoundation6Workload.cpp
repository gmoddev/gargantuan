// Deterministic native workload. The authored landscape is qualified separately.
#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "gargantuan/render/PrimitiveMeshes.hpp"
#include "gargantuan/render/PlayerGraphicsOverlay.hpp"
#if __has_include("gargantuan/render/PlayerEffectsQuality.hpp")
#include "gargantuan/render/PlayerEffectsQuality.hpp"
#endif
#include <SDL3/SDL.h>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <psapi.h>
#endif

#if __has_include("gargantuan/render/RenderEffects.hpp")
#define FOUNDATION6 1
#else
#define FOUNDATION6 0
#endif

namespace {
	using namespace gargantuan;
	using Clock = std::chrono::steady_clock;
	constexpr RenderMeshIdentity Cube{700, 1};
	std::uint64_t PrivateBytes() {
#ifdef _WIN32
		PROCESS_MEMORY_COUNTERS_EX Memory{};
		Memory.cb = sizeof(Memory);
		if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&Memory), sizeof(Memory)))
			return Memory.PrivateUsage;
#endif
		return 0;
	}
	void Camera(RenderFrameState &Frame, unsigned Width, unsigned Height, float Motion = 0) {
		Frame.ViewportWidth = Width; Frame.ViewportHeight = Height;
		auto &View = Frame.Camera;
		View.Position = {13 + Motion, 8, 19};
		View.LookDirection = glm::normalize(glm::vec3(0, 2, -6) - View.Position);
		View.RightDirection = glm::normalize(glm::cross(View.LookDirection, glm::vec3(0, 1, 0)));
		View.UpDirection = glm::cross(View.RightDirection, View.LookDirection);
		View.VerticalFieldOfView = 58; View.NearPlane = .1f; View.FarPlane = 2000;
		View.ViewMatrix = glm::lookAtRH(View.Position, View.Position + View.LookDirection, View.UpDirection);
		View.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(58.f), float(Width) / Height, View.NearPlane, View.FarPlane);
		View.ViewProjectionMatrix = View.ProjectionMatrix * View.ViewMatrix;
	}

	std::shared_ptr<RenderPublication> Scene(unsigned Width, unsigned Height, const std::string &Workload) {
		auto Value = std::make_shared<RenderPublication>();
		Value->Id = 1; Value->FullResync = true; Value->EnvironmentChanged = true;
		Camera(Value->Frame, Width, Height);
		auto &Environment = Value->Frame.Environment;
		Environment.AmbientColor = {.08f, .12f, .2f};
		Environment.SunDirection = glm::normalize(glm::vec3(-.5f, .7f, .4f));
		Environment.SunColor = {1, .85f, .65f}; Environment.SunIntensity = 2;
		Environment.DirectionalShadows = {.CascadeCount = 3, .Resolution = 512, .Distance = 200};
		const auto Mesh = PrimitiveMeshes::Block();
		auto Vertices = std::make_shared<std::vector<RenderVertex>>();
		for (const auto &Vertex : Mesh.Vertices)
			Vertices->push_back({.Position = Vertex.Position, .Normal = Vertex.Normal,
				.Tangent = Vertex.Tangent, .TextureCoordinate = Vertex.UV});
		Value->MeshCreates.push_back({.Mesh = Cube, .TopologyRevision = 1, .VertexRevision = 1, .Vertices = Vertices,
			.Indices = std::make_shared<const std::vector<std::uint32_t>>(Mesh.Indices), .Bounds = {{-.5f, -.5f, -.5f}, {.5f, .5f, .5f}}});
		const auto Block = [&](glm::vec3 Position, glm::vec3 Size, glm::vec3 Color, float Roughness, bool Legacy = false, bool Emissive = false, bool Masked = false) {
			RenderObjectCreate Object;
			Object.Item.Object = {static_cast<std::uint32_t>(Value->Creates.size() + 1), 1};
			Object.Item.ModelMatrix = glm::translate(glm::mat4(1), Position) * glm::scale(glm::mat4(1), Size);
			Object.Item.InverseModelMatrix = glm::inverse(Object.Item.ModelMatrix);
			Object.Mesh = Cube;
			Object.Material.ShadingModel = Legacy ? RenderShadingModel::Legacy : RenderShadingModel::MetallicRoughness;
			Object.Material.BaseColorFactor = glm::vec4(Color, 1);
			Object.Item.Color = glm::vec4(Color, 1);
			Object.Material.Roughness = Roughness;
			Object.Material.Metallic = !Legacy && Roughness < .5f ? .8f : 0;
			if (Emissive) Object.Material.EmissiveFactor = Color;
			if (Masked) { Object.Material.OpacityMode = RenderOpacityMode::Masked; Object.Material.BaseColorTexture = {701, 1}; Object.Material.DoubleSided = true; }
			Value->Creates.push_back(Object);
		};
		Block({0, -1, -8}, {80, 1, 80}, {.32f, .4f, .3f}, .9f);
		for (int Index = 0; Index < 7; ++Index) {
			Block({float(Index * 3 - 9), .5f, -2}, {2, 2, 2}, {.6f, .33f + Index * .06f, .2f}, .12f + Index * .13f, Index == 6);
			Block({float(Index * 3 - 9), 1.8f, -2}, {.7f, .5f, .7f}, {.15f, .4f, 1}, .4f, false, true);
		}
		if (Workload == "interior") {
			Block({0, 4, -12}, {26, 10, 1}, {.4f, .4f, .45f}, .85f);
			Block({-12, 4, -4}, {1, 10, 16}, {.45f, .3f, .22f}, .8f);
			Block({0, 9, -7}, {25, 1, 12}, {.5f, .5f, .55f}, .8f);
			Environment.SunIntensity = .2f;
		}
		if (Workload == "foliage") {
			auto Pixels = std::make_shared<std::vector<std::uint8_t>>(16 * 16 * 4, 255);
			for (unsigned Y = 0; Y < 16; ++Y) for (unsigned X = 0; X < 16; ++X) (*Pixels)[(Y * 16 + X) * 4 + 3] = (X + Y) % 3 ? 255 : 0;
			Value->TextureCreates.push_back({{701, 1}, 1, 16, 16, RenderTextureFormat::Rgba8Unorm, Pixels});
			for (int Z = 0; Z < 12; ++Z) for (int X = 0; X < 15; ++X)
				Block({float(X * 3 - 21), 3, float(-Z * 3 - 8)}, {2.4f, 7, .2f}, {.15f, .55f, .2f}, .9f, false, false, true);
		}
		for (int Index = 0; Index < 10; ++Index)
			Block({float(Index * 35 - 160), float(10 + Index % 3 * 8), float(-100 - Index * 35)}, {26, 25, 30}, {.32f, .38f, .45f}, .85f);
		auto Lights = std::make_shared<std::vector<RenderLocalLightState>>();
		for (unsigned Index = 0; Index < 6; ++Index) {
			RenderLocalLightState Light;
			Light.Object = {1000 + Index, 1}; Light.Position = {float(Index * 4) - 10, 3, 0};
			Light.Color = Index % 2 ? glm::vec3(.3f, .5f, 1) : glm::vec3(1, .3f, .1f);
			Light.Intensity = 80; Light.Range = 15; Lights->push_back(Light);
		}
		Environment.LocalLights = Lights;
		return Value;
	}

	void Effects(RenderEnvironmentState &Environment, const std::string &Mode) {
#if FOUNDATION6
		const bool Combined = Mode == "combined" || Mode == "combined-fxaa" || Mode == "low" || Mode == "medium" || Mode == "ultra";
		Environment.PostProcessing.BloomEnabled = Combined || Mode == "bloom";
		Environment.PostProcessing.BloomIntensity = .18f;
		Environment.PostProcessing.AutoExposureEnabled = Combined || Mode == "exposure";
		if (Combined || Mode == "grading") { Environment.PostProcessing.Saturation = 1.12f; Environment.PostProcessing.Contrast = 1.05f; }
		Environment.Atmosphere.Enabled = Combined || Mode == "atmosphere" || Mode == "atmosphere-update";
		Environment.Atmosphere.HeightFogDensity = Combined || Mode == "height-fog" ? .006f : 0;
		Environment.Atmosphere.HeightFogFalloff = .08f;
		Environment.Occlusion.Enabled = Combined || Mode == "ao";
		Environment.Occlusion.ContactShadowsEnabled = Combined || Mode == "contacts";
#endif
	}

	void Capture(const std::filesystem::path &Path, const EditorViewportFrame &Frame) {
		std::ofstream Image(Path, std::ios::binary);
		Image << "P6\n" << Frame.Width << ' ' << Frame.Height << "\n255\n";
		Image.write(reinterpret_cast<const char *>(Frame.RgbPixels.data()), Frame.RgbPixels.size());
		if (!Image) throw std::runtime_error("[Renderer:Foundation6] Could not retain capture");
	}
}

int main(int Count, char **Arguments) {
	using namespace gargantuan;
#ifdef _WIN32
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
	try {
		if (Count < 2) throw std::runtime_error("Usage: workload output-directory [width height frames mode workload]");
		const std::filesystem::path Output(Arguments[1]);
		if (!std::filesystem::create_directories(Output)) throw std::runtime_error("Use a fresh evidence directory");
		const unsigned Width = Count > 2 ? std::stoul(Arguments[2]) : 1280;
		const unsigned Height = Count > 3 ? std::stoul(Arguments[3]) : 720;
		const unsigned Frames = Count > 4 ? std::stoul(Arguments[4]) : 120;
		const std::string Mode = Count > 5 ? Arguments[5] : "off";
		const std::string Workload = Count > 6 ? Arguments[6] : "outdoor";
		if (Width < 64 || Width > 3840 || Height < 64 || Height > 2160 || Frames < 1 || Frames > 1800)
			throw std::runtime_error("[Renderer:Foundation6] Workload bounds exceeded");
		if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
		struct Guard { ~Guard() { SDL_QuitSubSystem(SDL_INIT_VIDEO); } } Video;
		auto Initial = Scene(Width, Height, Workload);
		Effects(Initial->Frame.Environment, Mode);
		PlayerGraphicsSettings Quality;
		if (Mode == "fxaa" || Mode == "combined-fxaa") Quality.Antialiasing = "FXAA";
#if FOUNDATION6
		if (Mode == "low") Quality.RenderQuality = "Low";
		if (Mode == "medium") Quality.RenderQuality = "Medium";
		if (Mode == "ultra") Quality.RenderQuality = "Ultra";
#endif
		PlayerGraphicsOverlay Presentation;
		Presentation.Apply(Initial->Frame, Quality);
		SDLRenderer Renderer({float(Width), float(Height)}, {.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false});
		Renderer.SetPlayerGraphicsSettings(Quality);
		Renderer.Draw(Initial);
		RenderPublicationId Id = 1;
		const auto Next = [&](unsigned Index, bool Motion) {
			auto Value = std::make_shared<RenderPublication>(); Value->BaseId = Id; Value->Id = ++Id; Value->Frame = Initial->Frame;
			if (Motion) Camera(Value->Frame, Width, Height, std::sin(Index * .035f) * 3);
#if FOUNDATION6
			if (Mode == "atmosphere-update") {
				Value->EnvironmentChanged = true;
				Value->Frame.Environment.Atmosphere.Density = 1.f + .2f * std::sin(Index * .05f);
			}
#endif
			return Value;
		};
		for (unsigned Index = 0; Index < 30; ++Index) Renderer.Draw(Next(Index, false));
		const auto Before = Renderer.GetMetrics();
		auto PreviousDraws = Before.DrawCalls;
		auto PeakPrivateBytes = PrivateBytes();
		std::ofstream Csv(Output / "frames.csv");
		Csv << "Frame,WallMs,CpuProjectionNs,CpuRecordSubmitNs,FullFrameFenceWaitNs,CpuShadowRecordNs,CpuSkyRecordNs,CpuOpaqueRecordNs,CpuResolveRecordNs,Draws,ProcessPrivateBytes\n";
		for (unsigned Index = 0; Index < Frames; ++Index) {
			const auto Start = Clock::now(); Renderer.Draw(Next(Index, false));
			const auto Duration = std::chrono::duration<double, std::milli>(Clock::now() - Start).count();
			const auto Metrics = Renderer.GetMetrics();
			const auto Memory = PrivateBytes(); PeakPrivateBytes = std::max(PeakPrivateBytes, Memory);
			Csv << Index << ',' << Duration << ',' << Metrics.LastProjectionNanoseconds << ',' << Metrics.LastSubmissionNanoseconds << ','
				<< Metrics.LastGpuCompletionWaitNanoseconds << ',' << Metrics.LastShadowRecordingNanoseconds << ',' << Metrics.LastSkyRecordingNanoseconds << ','
				<< Metrics.LastOpaqueRecordingNanoseconds << ',' << Metrics.LastResolveRecordingNanoseconds << ',' << Metrics.DrawCalls - PreviousDraws << ',' << Memory << '\n';
			PreviousDraws = Metrics.DrawCalls;
		}
		const auto After = Renderer.GetMetrics();
		std::ofstream Manifest(Output / "metrics.txt");
		Manifest << "Foundation6=" << FOUNDATION6 << "\nBackend=" << Renderer.GetDriverName() << "\nMode=" << Mode << "\nWorkload=" << Workload
			<< "\nGpuTimestampsAvailable=false\nMeasurement=CPU recording and whole-frame fence completion; not isolated GPU pass times\n"
			<< "HdrBytes=" << After.HdrSceneBytes << "\nSampledPeakPrivateBytes=" << PeakPrivateBytes << "\n";
		Manifest << "TimedAntialiasing=" << Quality.Antialiasing << "\nAuxiliaryCaptureAntialiasing=Off\n"
			<< "AntialiasingPasses=" << After.WorldAntialiasingDraws - Before.WorldAntialiasingDraws << '\n';
#if FOUNDATION6
		Manifest << "PostBytes=" << After.PostProcessBytes << "\nAoBytes=" << After.OcclusionTargetBytes << "\nAtmosphereBytes=" << After.AtmosphereLutBytes
			<< "\nAtmosphereLutBuilds=" << After.AtmosphereLutBuilds - Before.AtmosphereLutBuilds
			<< "\nShadowPasses=" << After.ShadowMapPasses - Before.ShadowMapPasses
			<< "\nBloomPasses=" << After.BloomPasses - Before.BloomPasses << "\nExposurePasses=" << After.ExposurePasses - Before.ExposurePasses
			<< "\nOcclusionPasses=" << After.OcclusionPasses - Before.OcclusionPasses << "\nAoDepthDraws=" << After.OcclusionDepthDraws - Before.OcclusionDepthDraws
			<< "\nTargetAllocationsAfterWarmup=" << After.PostProcessAllocations + After.OcclusionTargetAllocations - Before.PostProcessAllocations - Before.OcclusionTargetAllocations << '\n';
		if (Mode == "off" && (After.PostProcessBytes || After.OcclusionTargetBytes || After.AtmosphereLutBytes))
			throw std::runtime_error("[Renderer:Foundation6] Disabled effects retained optional intermediate targets");
#endif
		EditorViewportRenderer View(Width, Height);
#if FOUNDATION6
		View.SetEffectsQuality(GetPlayerEffectsQuality(Quality));
#endif
		Capture(Output / "still.ppm", View.Capture(Initial));
		if (Mode == "combined") {
			for (unsigned Index = 0; Index < 24; ++Index) {
				auto Frame = std::make_shared<RenderPublication>(); Frame->BaseId = Index + 1; Frame->Id = Index + 2; Frame->Frame = Initial->Frame;
				Camera(Frame->Frame, Width, Height, std::sin(Index * .15f) * 3);
				Capture(Output / ("motion-" + std::to_string(Index) + ".ppm"), View.Capture(Frame));
			}
		}
		std::cout << "[Renderer:Foundation6] Retained " << Output.string() << '\n';
		return 0;
	} catch (const std::exception &Error) { std::cerr << "[Renderer:Foundation6] " << Error.what() << '\n'; return 1; }
}
