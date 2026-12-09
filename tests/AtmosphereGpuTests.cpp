#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "render/sdl/SDLAtmosphere.hpp"
#include "render/sdl/SDLDirectionalShadowCache.hpp"
#include "render/sdl/SDLMeshCache.hpp"
#include "render/sdl/SDLRenderPass.hpp"
#include "render/sdl/SDLSkinPaletteCache.hpp"

#include <SDL3/SDL.h>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace gargantuan {
	struct EditorViewportRendererTestAccess {
		static SDLRendererMetrics Metrics(const EditorViewportRenderer &Renderer) { return Renderer.GetMetricsForTesting(); }
		static void AbortAfterSky(EditorViewportRenderer &Renderer) { Renderer.InjectPostSkyFailureForTesting(); }
	};
}

namespace {
	using namespace gargantuan;
	constexpr std::uint32_t Width = 128, Height = 96;
	void Require(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); }

	std::shared_ptr<RenderPublication> Scene(RenderPublicationId Id, bool Enabled) {
		auto Result = std::make_shared<RenderPublication>();
		Result->Id = Id; Result->FullResync = true;
		Result->Frame.ViewportWidth = Width; Result->Frame.ViewportHeight = Height;
		auto &Camera = Result->Frame.Camera;
		Camera.Position = {0.0f, 2.0f, 0.0f};
		Camera.ViewMatrix = glm::lookAtRH(Camera.Position, Camera.Position + Camera.LookDirection, Camera.UpDirection);
		Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(Camera.VerticalFieldOfView),
			static_cast<float>(Width) / Height, Camera.NearPlane, Camera.FarPlane);
		Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
		auto &Environment = Result->Frame.Environment;
		Environment.EnvironmentColor = {0.08f, 0.12f, 0.2f};
		Environment.Atmosphere.Enabled = Enabled;
		Environment.SunDirection = glm::normalize(glm::vec3(0.0f, 0.5f, -1.0f));
		Environment.SunIntensity = Environment.SunDirection.y;
		return Result;
	}

	void AddSky(RenderPublication &Publication) {
		RenderSkyState Sky{.FaceDimension = 1};
		const auto Pixels = std::make_shared<const std::vector<std::uint8_t>>(
			std::initializer_list<std::uint8_t>{32, 80, 128, 255});
		for (std::uint64_t Index = 0; Index < 6; ++Index) {
			Sky.Faces[Index] = {{100u + Index, 1}, 1};
			Publication.TextureCreates.push_back({{100u + Index, 1}, 1, 1, 1, RenderTextureFormat::Rgba8Unorm, Pixels});
		}
		Publication.Frame.Environment.Sky = Sky;
	}

	double MeanDifference(const EditorViewportFrame &A, const EditorViewportFrame &B) {
		double Total = 0.0;
		Require(A.RgbPixels.size() == B.RgbPixels.size(), "matched capture dimensions");
		for (std::size_t Index = 0; Index < A.RgbPixels.size(); ++Index)
			Total += std::abs(static_cast<int>(A.RgbPixels[Index]) - static_cast<int>(B.RgbPixels[Index]));
		return Total / A.RgbPixels.size();
	}

	void Save(const std::filesystem::path &Directory, const char *Name, const EditorViewportFrame &Frame) {
		if (Directory.empty()) return;
		std::filesystem::create_directories(Directory);
		std::ofstream File(Directory / Name, std::ios::binary);
		File << "P6\n" << Frame.Width << ' ' << Frame.Height << "\n255\n";
		File.write(reinterpret_cast<const char *>(Frame.RgbPixels.data()), Frame.RgbPixels.size());
		Require(File.good(), "write actual Engine capture");
	}

	void CheckSky(const std::filesystem::path &Output) {
		EditorViewportRenderer Viewport(Width, Height);
		const auto Baseline = Viewport.Capture(Scene(1, false));
		auto Metrics = EditorViewportRendererTestAccess::Metrics(Viewport);
		Require(Metrics.AtmosphereLutBuilds == 0 && Metrics.AtmosphereLutBytes == 0,
			"disabled atmosphere allocates no lookup and records no atmosphere pass");
		const auto Day = Viewport.Capture(Scene(2, true));
		Metrics = EditorViewportRendererTestAccess::Metrics(Viewport);
		Require(Metrics.AtmosphereLutBuilds == 1 && Metrics.AtmosphereLutBytes == 128u * 64u * 8u,
			"one bounded HDR lookup is generated on first use");
		Require(MeanDifference(Baseline, Day) > 4.0, "scattering changes real Engine sky pixels");
		const auto Cache = Viewport.Capture(Scene(3, true));
		Metrics = EditorViewportRendererTestAccess::Metrics(Viewport);
		Require(Metrics.AtmosphereLutBuilds == 1 && Metrics.AtmosphereCacheHits > 0 && Day.RgbPixels == Cache.RgbPixels,
			"immutable atmosphere and camera reuse the lookup with exact stable pixels");

		auto SunsetInput = Scene(4, true);
		SunsetInput->Frame.Environment.SunDirection = glm::normalize(glm::vec3(0.0f, 0.025f, -1.0f));
		SunsetInput->Frame.Environment.SunIntensity = SunsetInput->Frame.Environment.SunDirection.y;
		const auto Sunset = Viewport.Capture(SunsetInput);
		Require(MeanDifference(Day, Sunset) > 2.0, "solar elevation changes atmospheric optical depth");
		auto SkyOn = Scene(5, true); AddSky(*SkyOn);
		const auto AuthoredOn = Viewport.Capture(SkyOn);
		Require(EditorViewportRendererTestAccess::Metrics(Viewport).AtmosphereLutBytes == 0,
			"authored sky takes visible priority and retires unused atmospheric lookup");
		auto SkyOff = Scene(6, false); AddSky(*SkyOff);
		const auto AuthoredOff = Viewport.Capture(SkyOff);
		Require(AuthoredOn.RgbPixels == AuthoredOff.RgbPixels, "atmosphere cannot silently replace authored skybox");
		const auto Disabled = Viewport.Capture(Scene(7, false));
		Require(Disabled.RgbPixels == Baseline.RgbPixels, "disabled atmosphere restores original image exactly");
		Require(EditorViewportRendererTestAccess::Metrics(Viewport).AtmosphereLutBytes == 0,
			"disabled atmosphere retains no intermediate target");

		EditorViewportRendererTestAccess::AbortAfterSky(Viewport);
		bool Aborted = false;
		try { (void)Viewport.Capture(Scene(8, true)); } catch (const std::exception &) { Aborted = true; }
		Require(Aborted, "failure injection occurs after lookup recording");
		const auto BeforeRetry = EditorViewportRendererTestAccess::Metrics(Viewport).AtmosphereLutBuilds;
		const auto Recovery = Viewport.Capture(Scene(9, true));
		Require(EditorViewportRendererTestAccess::Metrics(Viewport).AtmosphereLutBuilds == BeforeRetry + 1 &&
			Recovery.RgbPixels == Day.RgbPixels, "aborted preparation never commits cache identity");

		EditorViewportRenderer Independent(Width, Height);
		(void)Independent.Capture(Scene(1, false));
		Require(EditorViewportRendererTestAccess::Metrics(Independent).AtmosphereLutBuilds == 0 &&
			EditorViewportRendererTestAccess::Metrics(Independent).AtmosphereLutBytes == 0,
			"separate viewport does not inherit another renderer's resources or state");
		Save(Output, "Atmosphere-Off.ppm", Baseline);
		Save(Output, "Atmosphere-Day.ppm", Day);
		Save(Output, "Atmosphere-Sunset.ppm", Sunset);
		Save(Output, "Atmosphere-AuthoredSky.ppm", AuthoredOn);
		std::cout << "[Renderer:AtmosphereTest] " << Viewport.GetGpuBackend() << ' ' << Viewport.GetGpuAdapter()
			<< " matched day delta=" << MeanDifference(Baseline, Day) << " sunset delta=" << MeanDifference(Day, Sunset)
			<< " cache/disable/sky precedence/abort/ownership passed\n";
	}

	void CheckHeightFog(const std::filesystem::path &Output) {
		EditorViewportRenderer Viewport(Width, Height);
		const auto FogScene = [](RenderPublicationId Id, float Density, float Altitude) {
			auto Input = Scene(Id, false);
			auto &Camera = Input->Frame.Camera;
			Camera.Position.y = Altitude;
			Camera.ViewMatrix = glm::lookAtRH(Camera.Position, Camera.Position + Camera.LookDirection, Camera.UpDirection);
			Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
			auto &Environment = Input->Frame.Environment;
			Environment.AmbientColor = glm::vec3(1.0f); Environment.SunIntensity = 0.0f;
			Environment.Fog.Color = {0.0f, 0.0f, 1.0f};
			Environment.Atmosphere.HeightFogDensity = Density;
			Environment.Atmosphere.HeightFogFalloff = 0.1f;
			RenderItem Item;
			Item.Object = {1, 1}; Item.CastShadow = false; Item.Color = {1.0f, 0.0f, 0.0f, 1.0f};
			Item.ModelMatrix = glm::scale(glm::translate(glm::mat4(1.0f), {0.0f, Altitude, -50.0f}),
				glm::vec3(30.0f, 30.0f, 1.0f));
			Item.InverseModelMatrix = glm::inverse(Item.ModelMatrix);
			Input->Creates.push_back({.Item = Item, .Material = {.BaseColorFactor = Item.Color}});
			return Input;
		};
		const auto Clear = Viewport.Capture(FogScene(1, 0.0f, 2.0f));
		const auto Fog = Viewport.Capture(FogScene(2, 0.1f, 2.0f));
		const auto High = Viewport.Capture(FogScene(3, 0.1f, 150.0f));
		const auto Pixel = (Height / 2 * Width + Width / 2) * 3;
		std::cout << "[Renderer:AtmosphereTest] height fog center clear="
			<< unsigned(Clear.RgbPixels[Pixel]) << ',' << unsigned(Clear.RgbPixels[Pixel + 1]) << ',' << unsigned(Clear.RgbPixels[Pixel + 2])
			<< " fog=" << unsigned(Fog.RgbPixels[Pixel]) << ',' << unsigned(Fog.RgbPixels[Pixel + 1]) << ',' << unsigned(Fog.RgbPixels[Pixel + 2])
			<< " high=" << unsigned(High.RgbPixels[Pixel]) << ',' << unsigned(High.RgbPixels[Pixel + 1]) << ',' << unsigned(High.RgbPixels[Pixel + 2]) << std::endl;
		Save(Output, "HeightFog-Off.ppm", Clear); Save(Output, "HeightFog-Low.ppm", Fog);
		Save(Output, "HeightFog-High.ppm", High);
		Require(Clear.RgbPixels[Pixel] > 200 && Clear.RgbPixels[Pixel + 1] <= 1 && Clear.RgbPixels[Pixel + 2] <= 1,
			"height fog fixture must first render its authored red material");
		Require(Fog.RgbPixels[Pixel + 2] > Clear.RgbPixels[Pixel + 2] + 100 &&
			Fog.RgbPixels[Pixel] + 100 < Clear.RgbPixels[Pixel], "analytic height fog affects geometry without atmosphere or distance fog");
		Require(std::abs(static_cast<int>(High.RgbPixels[Pixel]) - Clear.RgbPixels[Pixel]) <= 1 &&
			High.RgbPixels[Pixel + 2] <= 1, "high-altitude geometry clears exponential height fog");
		std::cout << "[Renderer:AtmosphereTest] independent height fog and altitude separation passed\n";
	}

	void CheckPartialSubmissionRecovery() {
		constexpr auto Formats = SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_METALLIB;
		const std::unique_ptr<SDL_GPUDevice, decltype(&SDL_DestroyGPUDevice)> Gpu(
			SDL_CreateGPUDevice(Formats, false, nullptr), SDL_DestroyGPUDevice);
		Require(Gpu != nullptr, SDL_GetError());
		SDLRendererMetrics Metrics;
		RenderProjection Projection;
		SDLMeshCache Meshes(Gpu.get(), &Metrics);
		SDLSkinPaletteCache Palettes(Gpu.get(), &Metrics);
		SDLDirectionalShadowCache Shadows;
		std::unordered_map<ObjectId, std::uint64_t> Poses;
		SDLFrameContext Context(Projection, Meshes, Palettes, Shadows, Poses);
		Context.Metrics = &Metrics;
		SDLAtmosphere Atmosphere(Gpu.get());
		const auto Submit = [&](SDL_GPUCommandBuffer *Commands) {
			auto *Fence = SDL_SubmitGPUCommandBufferAndAcquireFence(Commands);
			Require(Fence != nullptr, SDL_GetError());
			const auto Complete = SDL_WaitForGPUFences(Gpu.get(), true, &Fence, 1);
			SDL_ReleaseGPUFence(Gpu.get(), Fence);
			Require(Complete, SDL_GetError());
		};
		const auto Record = [&](const RenderPublication &Input, bool Commit) {
			(void)Projection.Apply(Input);
			Context.Commands = SDL_AcquireGPUCommandBuffer(Gpu.get());
			Require(Context.Commands != nullptr, SDL_GetError());
			const auto Binding = Atmosphere.Prepare(Context);
			if (!Binding.texture) {
				SDL_CancelGPUCommandBuffer(std::exchange(Context.Commands, nullptr));
				throw std::runtime_error("partial-submission fixture requires atmospheric lookup support");
			}
			if (!Commit) Atmosphere.OnFrameAborted();
			Submit(std::exchange(Context.Commands, nullptr));
			if (Commit) Atmosphere.OnFrameSubmitted();
			return Binding.texture;
		};
		const auto Read = [&](SDL_GPUTexture *Texture) {
			constexpr unsigned Bytes = 128 * 64 * 8;
			const SDL_GPUTransferBufferCreateInfo Info{.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = Bytes};
			const auto Release = [&](SDL_GPUTransferBuffer *Buffer) { SDL_ReleaseGPUTransferBuffer(Gpu.get(), Buffer); };
			const std::unique_ptr<SDL_GPUTransferBuffer, decltype(Release)> Buffer(SDL_CreateGPUTransferBuffer(Gpu.get(), &Info), Release);
			Require(Buffer != nullptr, SDL_GetError());
			auto *Commands = SDL_AcquireGPUCommandBuffer(Gpu.get()); Require(Commands != nullptr, SDL_GetError());
			auto *Copy = SDL_BeginGPUCopyPass(Commands);
			if (!Copy) { SDL_CancelGPUCommandBuffer(Commands); throw std::runtime_error(SDL_GetError()); }
			const SDL_GPUTextureRegion Region{.texture = Texture, .w = 128, .h = 64, .d = 1};
			const SDL_GPUTextureTransferInfo Destination{.transfer_buffer = Buffer.get(), .pixels_per_row = 128, .rows_per_layer = 64};
			SDL_DownloadFromGPUTexture(Copy, &Region, &Destination); SDL_EndGPUCopyPass(Copy); Submit(Commands);
			const auto *Mapped = SDL_MapGPUTransferBuffer(Gpu.get(), Buffer.get(), false); Require(Mapped != nullptr, SDL_GetError());
			std::vector<std::uint8_t> Pixels(Bytes); std::memcpy(Pixels.data(), Mapped, Bytes);
			SDL_UnmapGPUTransferBuffer(Gpu.get(), Buffer.get());
			return Pixels;
		};
		const auto Original = Scene(1, true);
		const auto OriginalPixels = Read(Record(*Original, true));
		auto Changed = Scene(2, true); Changed->Frame.Environment.Atmosphere.Density = 3.0f;
		const auto ChangedPixels = Read(Record(*Changed, false));
		Require(ChangedPixels != OriginalPixels && Metrics.AtmosphereLutBuilds == 2,
			"partial submission really overwrites the lookup without committing its cache key");
		const auto Restored = Scene(3, true);
		const auto RestoredPixels = Read(Record(*Restored, true));
		Require(Metrics.AtmosphereLutBuilds == 3 && RestoredPixels == OriginalPixels,
			"returning to old settings after partial submission rebuilds exact original radiance");
		std::cout << "[Renderer:AtmosphereTest] changed-key partial submission and old-key recovery passed\n";
	}
}

int main(int Argc, char **Argv) try {
#ifdef _WIN32
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
	Require(SDL_InitSubSystem(SDL_INIT_VIDEO), SDL_GetError());
	try {
		const auto Output = Argc > 1 ? std::filesystem::path(Argv[1]) : std::filesystem::path{};
		CheckSky(Output); CheckHeightFog(Output); CheckPartialSubmissionRecovery();
	}
	catch (...) { SDL_QuitSubSystem(SDL_INIT_VIDEO); throw; }
	SDL_QuitSubSystem(SDL_INIT_VIDEO);
	return 0;
} catch (const std::exception &Error) {
	std::cerr << "[Renderer:AtmosphereTest] " << Error.what() << '\n';
	return 1;
}
