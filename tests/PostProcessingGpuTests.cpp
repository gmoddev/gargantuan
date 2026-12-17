#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "gargantuan/render/PlayerEffectsQuality.hpp"

#include <SDL3/SDL.h>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace gargantuan {
	struct EditorViewportRendererTestAccess {
		static SDLRendererMetrics Metrics(const EditorViewportRenderer &Renderer) {
			return Renderer.GetMetricsForTesting();
		}
		static void AbortAfterResolve(EditorViewportRenderer &Renderer) {
			Renderer.InjectPostResolveFailureForTesting();
		}
	};
}

namespace {
	using namespace gargantuan;
	constexpr std::uint32_t Width = 127, Height = 73;
	void Require(bool Value, const char *Message) {
		if (!Value) throw std::runtime_error(Message);
	}

	struct Fixture {
		RenderPublicationId Sequence = 0;
		std::uint32_t W = Width, H = Height;

		std::shared_ptr<RenderPublication> Scene(glm::vec3 Radiance, bool Spot = false, bool Gui = false) {
			auto Result = std::make_shared<RenderPublication>();
			Result->Id = ++Sequence;
			Result->FullResync = true;
			Result->Frame.ViewportWidth = W;
			Result->Frame.ViewportHeight = H;
			auto &Camera = Result->Frame.Camera;
			Camera.ViewMatrix = glm::lookAtRH(
				Camera.Position, Camera.Position + Camera.LookDirection, Camera.UpDirection
			);
			Camera.ProjectionMatrix = glm::perspectiveRH_ZO(
				glm::radians(Camera.VerticalFieldOfView), static_cast<float>(W) / H, Camera.NearPlane, Camera.FarPlane
			);
			Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
			auto &Environment = Result->Frame.Environment;
			Environment.AmbientColor = glm::vec3(0);
			Environment.SunIntensity = 0;
			Environment.EnvironmentColor = glm::vec3(0);
			Environment.IblIntensity = 0;
			RenderItem Item;
			Item.Object = {1, 1};
			Item.CastShadow = false;
			Item.ModelMatrix = glm::scale(
				glm::translate(glm::mat4(1), glm::vec3(0, 0, -4)),
				Spot ? glm::vec3(1, 1, .25f) : glm::vec3(100, 100, .25f)
			);
			Item.InverseModelMatrix = glm::inverse(Item.ModelMatrix);
			RenderMaterialState Material;
			Material.ShadingModel = RenderShadingModel::MetallicRoughness;
			Material.BaseColorFactor = {0, 0, 0, 1};
			Material.EmissiveFactor = glm::vec3(1);
			Material.EmissiveTexture = RenderTextureIdentity{100, 1};
			const std::array<float, 4> Pixel{Radiance.r, Radiance.g, Radiance.b, 1};
			auto Bytes = std::make_shared<std::vector<std::uint8_t>>(sizeof(Pixel));
			std::memcpy(Bytes->data(), Pixel.data(), sizeof(Pixel));
			Result->TextureCreates.push_back({{100, 1}, 1, 1, 1, RenderTextureFormat::Rgba32Float, Bytes});
			Result->Creates.push_back({.Item = Item, .Material = Material});
			if (Gui) {
				RenderUiBatch Batch;
				const glm::vec4 Color(.2f, .8f, .35f, 1);
				Batch.Vertices = {
					{{8, 8}, {0, 0}, Color},
					{{28, 8}, {1, 0}, Color},
					{{28, 28}, {1, 1}, Color},
					{{8, 28}, {0, 1}, Color}
				};
				Batch.Indices = {0, 1, 2, 2, 3, 0};
				Result->UiChanged = true;
				Result->Ui = {W, H, 1, {std::move(Batch)}};
			}
			return Result;
		}
	};

	std::uint8_t Expected(float Radiance, float Exposure = 1) {
		const auto C = Radiance * Exposure;
		const auto Linear = std::clamp((C * (2.51f * C + .03f)) / (C * (2.43f * C + .59f) + .14f), 0.0f, 1.0f);
		const auto Encoded = Linear <= .0031308f ? 12.92f * Linear : 1.055f * std::pow(Linear, 1.0f / 2.4f) - .055f;
		return static_cast<std::uint8_t>(std::lround(Encoded * 255));
	}
	std::array<std::uint8_t, 3> Pixel(const EditorViewportFrame &Frame, std::uint32_t X, std::uint32_t Y) {
		const auto Offset = (static_cast<std::size_t>(Y) * Frame.Width + X) * 3;
		return {Frame.RgbPixels[Offset], Frame.RgbPixels[Offset + 1], Frame.RgbPixels[Offset + 2]};
	}
	void Near(std::uint8_t Actual, std::uint8_t Reference, int Tolerance, const char *Message) {
		Require(std::abs(static_cast<int>(Actual) - Reference) <= Tolerance, Message);
	}
	std::uint64_t BloomBytes(std::uint32_t W, std::uint32_t H, std::uint32_t Levels) {
		std::uint64_t Total = 0;
		for (std::uint32_t Level = 0; Level < Levels; ++Level) {
			W = std::max(1u, (W + 1) / 2);
			H = std::max(1u, (H + 1) / 2);
			Total += static_cast<std::uint64_t>(W) * H * 8 * (Level + 1 < Levels ? 2 : 1);
		}
		return Total;
	}
	std::pair<std::uint64_t, std::uint32_t> ExposureCost(std::uint32_t W, std::uint32_t H) {
		W = std::max(1u, (W + 3) / 4);
		H = std::max(1u, (H + 3) / 4);
		std::uint64_t Bytes = 16;
		std::uint32_t Levels = 0;
		do {
			Bytes += static_cast<std::uint64_t>(W) * H * 8;
			++Levels;
			if (W == 1 && H == 1) break;
			W = std::max(1u, (W + 1) / 2);
			H = std::max(1u, (H + 1) / 2);
		} while (true);
		return {Bytes, Levels + 1};
	}
	void Save(const std::filesystem::path &Directory, const char *Name, const EditorViewportFrame &Frame) {
		if (Directory.empty()) return;
		std::filesystem::create_directories(Directory);
		std::ofstream Stream(Directory / Name, std::ios::binary);
		Stream << "P6\n" << Frame.Width << ' ' << Frame.Height << "\n255\n";
		Stream.write(reinterpret_cast<const char *>(Frame.RgbPixels.data()), Frame.RgbPixels.size());
		Require(Stream.good(), "write actual post-processing capture");
	}

	void CheckBloomAndGrading(const std::filesystem::path &Output) {
		Fixture Input;
		EditorViewportRenderer Renderer(Width, Height);
		Require(Renderer.UsesHdrScene(), "post-processing fixture requires actual HDR support");
		const auto Off = Renderer.Capture(Input.Scene({16, 8, 2}, true, true));
		auto Metrics = EditorViewportRendererTestAccess::Metrics(Renderer);
		Require(
			Metrics.PostProcessPasses == 0 && Metrics.PostProcessAllocations == 0 && Metrics.PostProcessBytes == 0,
			"disabled effects execute no optional pass and allocate no intermediate texture"
		);
		const auto BaseShaders = Metrics.ShaderCreations, BasePipelines = Metrics.PipelineCreations;
		Require(
			Renderer.Capture(Input.Scene({16, 8, 2}, true, true)).RgbPixels == Off.RgbPixels,
			"repeated base resolve retains exact disabled pixels"
		);
		Metrics = EditorViewportRendererTestAccess::Metrics(Renderer);
		Require(
			Metrics.ShaderCreations == BaseShaders && Metrics.PipelineCreations == BasePipelines,
			"disabled resolve does not prepare optional shaders or pipelines"
		);
		auto FirstGrading = Input.Scene({16, 8, 2}, true, true);
		FirstGrading->Frame.Environment.PostProcessing.Saturation = .9f;
		(void)Renderer.Capture(FirstGrading);
		Metrics = EditorViewportRendererTestAccess::Metrics(Renderer);
		Require(
			Metrics.ShaderCreations == BaseShaders + 2 && Metrics.PipelineCreations == BasePipelines + 1 &&
				Metrics.PostProcessPasses == 0 && Metrics.PostProcessAllocations == 0,
			"first nonidentity grading lazily prepares only the effect resolve shader pair and pipeline"
		);
		Require(
			Renderer.Capture(Input.Scene({16, 8, 2}, true, true)).RgbPixels == Off.RgbPixels,
			"returning from effect resolve restores exact base pixels"
		);
		Require(
			EditorViewportRendererTestAccess::Metrics(Renderer).ShaderCreations == Metrics.ShaderCreations,
			"returning to base resolve reuses mandatory resources"
		);
		const auto BloomInput = [&] {
			auto Value = Input.Scene({16, 8, 2}, true, true);
			auto &Post = Value->Frame.Environment.PostProcessing;
			Post.BloomEnabled = true;
			Post.BloomThreshold = 1;
			Post.BloomIntensity = .5f;
			return Value;
		};
		const auto Bloom = Renderer.Capture(BloomInput());
		Metrics = EditorViewportRendererTestAccess::Metrics(Renderer);
		Require(
			Metrics.BloomPasses == 9 && Metrics.ExposurePasses == 0 &&
				Metrics.PostProcessBytes == BloomBytes(Width, Height, 5),
			"five bloom levels use only their bounded downsample and upsample targets"
		);
		std::size_t Halo = 0;
		for (std::uint32_t Y = 0; Y < Height; ++Y)
			for (std::uint32_t X = 0; X < Width; ++X) {
				const auto A = Pixel(Off, X, Y), B = Pixel(Bloom, X, Y);
				if (A == std::array<std::uint8_t, 3>{0, 0, 0} && B[0] > 2) ++Halo;
			}
		Require(Halo > 32, "HDR emissive object produces visible bloom beyond its rasterized silhouette");
		for (std::uint32_t Y = 10; Y < 26; ++Y)
			for (std::uint32_t X = 10; X < 26; ++X)
				Require(Pixel(Off, X, Y) == Pixel(Bloom, X, Y), "GUI color is composed after bloom");
		const auto Allocations = Metrics.PostProcessAllocations;
		Require(Renderer.Capture(BloomInput()).RgbPixels == Bloom.RgbPixels, "static bloom has exact stable pixels");
		Require(
			EditorViewportRendererTestAccess::Metrics(Renderer).PostProcessAllocations == Allocations,
			"steady-state bloom reuses all intermediate allocations"
		);
		const auto BeforeDisable = EditorViewportRendererTestAccess::Metrics(Renderer);
		Require(
			Renderer.Capture(Input.Scene({16, 8, 2}, true, true)).RgbPixels == Off.RgbPixels,
			"identity resolve after disabling bloom restores baseline exactly"
		);
		Metrics = EditorViewportRendererTestAccess::Metrics(Renderer);
		Require(
			Metrics.PostProcessBytes == 0 && Metrics.PostProcessPasses == BeforeDisable.PostProcessPasses,
			"disabling bloom releases targets and skips optional draws"
		);
		(void)Renderer.Capture(Input.Scene({16, 8, 2}, true, true));
		Require(
			EditorViewportRendererTestAccess::Metrics(Renderer).PostProcessAllocations == Allocations,
			"disabled steady-state does not recreate optional images"
		);

		// Constant radiance is an energy control, independent of the geometry-edge halo control above.
		RenderEffectsQuality Quality;
		Quality.BloomLevels = 1;
		Renderer.SetEffectsQuality(Quality);
		const auto Constant = [&] {
			auto Value = Input.Scene(glm::vec3(.5f));
			auto &Post = Value->Frame.Environment.PostProcessing;
			Post.BloomEnabled = true;
			Post.BloomThreshold = 0;
			Post.BloomIntensity = 1;
			Post.BloomSpread = 1;
			return Value;
		};
		const auto Narrow = Renderer.Capture(Constant());
		const auto BeforeWide = EditorViewportRendererTestAccess::Metrics(Renderer).BloomPasses;
		Quality.BloomLevels = 6;
		Renderer.SetEffectsQuality(Quality);
		const auto Wide = Renderer.Capture(Constant());
		Require(
			EditorViewportRendererTestAccess::Metrics(Renderer).BloomPasses == BeforeWide + 11,
			"Ultra bloom quality records eleven bounded passes instead of one"
		);
		for (std::size_t At = 0; At < Wide.RgbPixels.size(); ++At)
			Near(
				Wide.RgbPixels[At],
				Narrow.RgbPixels[At],
				1,
				"normalized bloom preserves constant-field energy across quality levels"
			);
		Near(
			Pixel(Wide, Width / 2, Height / 2)[0], Expected(1), 2, "bloom combines linear radiance before tone mapping"
		);
		Require(
			EditorViewportRendererTestAccess::Metrics(Renderer).PostProcessBytes == BloomBytes(Width, Height, 6),
			"runtime bloom quality changes resize the actual resource pyramid"
		);
		Renderer.Resize(131, 77);
		Input.W = 131;
		Input.H = 77;
		const auto Resized = Renderer.Capture(Constant());
		Require(
			Resized.Width == 131 && Resized.Height == 77 &&
				EditorViewportRendererTestAccess::Metrics(Renderer).PostProcessBytes == BloomBytes(131, 77, 6),
			"odd resize recreates only resolution-dependent bloom targets"
		);
		const auto Reenabled = EditorViewportRendererTestAccess::Metrics(Renderer).PostProcessAllocations;
		(void)Renderer.Capture(Input.Scene(glm::vec3(.5f)));
		(void)Renderer.Capture(Constant());
		Require(
			EditorViewportRendererTestAccess::Metrics(Renderer).PostProcessAllocations > Reenabled,
			"reenabling bloom recreates its previously retired targets"
		);
		Quality.Bloom = false;
		Renderer.SetEffectsQuality(Quality);
		const auto BeforeLocalOff = EditorViewportRendererTestAccess::Metrics(Renderer).PostProcessPasses;
		const auto LocalOff = Renderer.Capture(Constant());
		const auto AuthoredOff = Renderer.Capture(Input.Scene(glm::vec3(.5f)));
		Require(
			LocalOff.RgbPixels == AuthoredOff.RgbPixels &&
				EditorViewportRendererTestAccess::Metrics(Renderer).PostProcessBytes == 0 &&
				EditorViewportRendererTestAccess::Metrics(Renderer).PostProcessPasses == BeforeLocalOff,
			"local bloom override skips actual passes and resources without changing authored intent"
		);

		auto GradedInput = Input.Scene({.5f, .25f, .125f}, false, true);
		GradedInput->Frame.Environment.PostProcessing.Saturation = 0;
		const auto Graded = Renderer.Capture(GradedInput);
		const auto Gray = Pixel(Graded, Input.W / 2, Input.H / 2);
		Require(
			Gray[0] == Gray[1] && Gray[1] == Gray[2], "zero grading saturation produces actual luminance grayscale"
		);
		Require(
			EditorViewportRendererTestAccess::Metrics(Renderer).PostProcessBytes == 0,
			"grading alone uses the existing resolve without intermediate images"
		);
		auto BalanceInput = Input.Scene({.5f, .25f, .125f});
		BalanceInput->Frame.Environment.PostProcessing.ColorBalance = {0, 1, 1};
		const auto Balanced = Renderer.Capture(BalanceInput);
		const auto BalancedPixel = Pixel(Balanced, Input.W / 2, Input.H / 2);
		Require(
			BalancedPixel[0] == 0 && BalancedPixel[1] > 0 && BalancedPixel[2] > 0,
			"linear RGB balance changes the intended color channel before tone mapping"
		);
		auto ContrastInput = Input.Scene({.5f, .25f, .125f}, false, true);
		ContrastInput->Frame.Environment.PostProcessing.Contrast = 0;
		ContrastInput->Frame.Environment.PostProcessing.ColorBalance = {0, 1, 2};
		const auto Contrast = Renderer.Capture(ContrastInput);
		const auto ContrastGray = Pixel(Contrast, Input.W / 2, Input.H / 2);
		Require(
			ContrastGray[0] == ContrastGray[1] && ContrastGray[1] == ContrastGray[2],
			"zero contrast resolves around display-linear middle gray"
		);
		for (std::uint32_t Y = 10; Y < 26; ++Y)
			for (std::uint32_t X = 10; X < 26; ++X)
				Require(Pixel(Graded, X, Y) == Pixel(Contrast, X, Y), "GUI is unaffected by grading");
		Save(Output, "Post-Disabled.ppm", Off);
		Save(Output, "Post-Bloom.ppm", Bloom);
		Save(Output, "Post-Grading.ppm", Graded);
		std::cout << "[Renderer:PostTest] bloom haloPixels=" << Halo
				  << " normalizedEnergy=true gradingGui=true lifecycle=true\n";
	}

	void CheckDeviceInfo() {
		SDLRenderer Renderer({float(Width), float(Height)}, {.Offscreen = true, .DebugDevice = false});
		const auto Info = Renderer.GetDeviceInfo();
		Require(!Info.AdapterName.empty() && Info.AdapterName != "unknown" && Info.AdapterName != "destroyed",
			"native diagnostic identity names the actual selected adapter");
		Require(!Info.DriverName.empty() && !Info.DriverVersion.empty() && !Info.DriverInfo.empty(),
			"native diagnostics retain explicit values or unknown markers for optional driver properties");
		std::cout << "[Renderer:PostTest] adapter=" << Info.AdapterName << " driver=" << Info.DriverName
			<< " version=" << Info.DriverVersion << " info=" << Info.DriverInfo << '\n';
		Renderer.Destroy();
		const auto Destroyed = Renderer.GetDeviceInfo();
		Require(Destroyed.AdapterName == "destroyed" && Destroyed.DriverName == "destroyed" &&
			Destroyed.DriverVersion == "destroyed" && Destroyed.DriverInfo == "destroyed",
			"native diagnostic identity is safe after renderer destruction");
	}

	void CheckZeroSpreadBloom(const std::filesystem::path &Output, bool Legacy) {
		Fixture Input;
		EditorViewportRenderer Renderer(Width, Height);
		const auto Scene = [&](float Spread, bool Exposure = false) {
			auto Value = Input.Scene({16, 8, 2}, true, true);
			auto &Post = Value->Frame.Environment.PostProcessing;
			Post.BloomEnabled = true;
			Post.BloomThreshold = .7f;
			Post.BloomIntensity = .8f;
			Post.BloomSpread = Spread;
			Post.Saturation = .73f;
			Post.Contrast = .91f;
			Post.ColorBalance = {.9f, 1.1f, .8f};
			Post.AutoExposureEnabled = Exposure;
			Post.ExposureMinimum = Post.ExposureMaximum = 1;
			return Value;
		};
		for (unsigned Size = 0; Size < 2; ++Size) {
			if (Size) {
				Input.W = 131; Input.H = 77;
				Renderer.Resize(Input.W, Input.H);
			}
			RenderEffectsQuality Quality;
			Quality.BloomLevels = 1;
			Renderer.SetEffectsQuality(Quality);
			const auto Reference = Renderer.Capture(Scene(0));
			for (unsigned Levels = 1; Levels <= 6; ++Levels) {
				Quality.BloomLevels = Levels;
				Renderer.SetEffectsQuality(Quality);
				const auto Before = EditorViewportRendererTestAccess::Metrics(Renderer);
				const auto Zero = Renderer.Capture(Scene(0));
				const auto After = EditorViewportRendererTestAccess::Metrics(Renderer);
				Require(After.BloomPasses - Before.BloomPasses == (Legacy ? 2 * Levels - 1 : 1),
					"exact zero spread records only contributing bloom passes");
				Require(After.PostProcessBytes == BloomBytes(Input.W, Input.H, Legacy ? Levels : 1),
					"zero spread retains only contributing bloom storage");
				for (std::size_t At = 0; At < Zero.RgbPixels.size(); ++At)
					Near(Zero.RgbPixels[At], Reference.RgbPixels[At], 1,
						"nonconstant colored HDR zero-spread image agrees with single-level reference");
				if (Levels == 6) Save(Output, Size ? "ZeroSpread-131x77.ppm" : "ZeroSpread-127x73.ppm", Zero);
				const auto Tiny = Renderer.Capture(Scene(1e-7f));
				const auto Positive = EditorViewportRendererTestAccess::Metrics(Renderer);
				Require(Positive.BloomPasses - After.BloomPasses == 2 * Levels - 1 &&
					Positive.PostProcessBytes == BloomBytes(Input.W, Input.H, Levels),
					"tiny positive spread retains the complete requested pyramid");
				for (std::size_t At = 0; At < Tiny.RgbPixels.size(); ++At)
					Near(Tiny.RgbPixels[At], Zero.RgbPixels[At], 1, "zero spread is continuous with tiny positive spread");
				Require(Renderer.Capture(Scene(0)).RgbPixels == Zero.RgbPixels,
					"positive-to-zero transition restores exact held zero pixels");
			}
		}
		PlayerGraphicsSettings Graphics;
		Graphics.Antialiasing = "FXAA";
		Renderer.SetGraphicsQuality(Graphics);
		const auto WithExposure = Renderer.Capture(Scene(0, true));
		Save(Output, "ZeroSpread-FXAA-Exposure.ppm", WithExposure);
		Require(Renderer.Capture(Scene(0, true)).RgbPixels == WithExposure.RgbPixels,
			"zero bloom remains stable with FXAA grading GUI and automatic exposure");
		const auto Before = EditorViewportRendererTestAccess::Metrics(Renderer);
		(void)Renderer.Capture(Input.Scene({16, 8, 2}, true, true));
		const auto After = EditorViewportRendererTestAccess::Metrics(Renderer);
		Require(After.PostProcessBytes == 0 && After.BloomPasses == Before.BloomPasses,
			"disabling zero-spread bloom retires its optional targets");
		std::cout << "[Renderer:PostTest] zeroSpread levels1to6=true oddResize=true tinyPositive=true fxaaExposureGui=true legacy=" << Legacy << '\n';
	}

	void CheckExposure(const std::filesystem::path &Output) {
		Fixture Input;
		EditorViewportRenderer First(Width, Height), Second(Width, Height);
		const auto Auto = [&](float Radiance, bool Gui = false) {
			auto Value = Input.Scene(glm::vec3(Radiance), false, Gui);
			auto &Post = Value->Frame.Environment.PostProcessing;
			Post.AutoExposureEnabled = true;
			Post.ExposureMinimum = 1.0f / 256;
			Post.ExposureMaximum = 256;
			Post.ExposureAdaptation = 0;
			return Value;
		};
		const auto High = First.Capture(Auto(16, true));
		auto Metrics = EditorViewportRendererTestAccess::Metrics(First);
		const auto [Bytes, Passes] = ExposureCost(Width, Height);
		Require(
			Metrics.ExposurePasses == Passes && Metrics.BloomPasses == 0 && Metrics.PostProcessBytes == Bytes,
			"odd-resolution exposure executes bounded GPU reduction and adaptation only"
		);
		Near(
			Pixel(High, Width / 2, Height / 2)[0],
			Expected(.18f),
			2,
			"GPU geometric mean meters HDR radiance without discarding highlights"
		);
		const auto Allocations = Metrics.PostProcessAllocations;
		Require(
			First.Capture(Auto(16, true)).RgbPixels == High.RgbPixels, "initialized frozen exposure is pixel-stable"
		);
		Require(
			EditorViewportRendererTestAccess::Metrics(First).PostProcessAllocations == Allocations,
			"steady-state exposure reuses reduction and history targets"
		);
		const auto Retained = First.Capture(Auto(1));
		const auto Fresh = Second.Capture(Auto(1));
		Near(
			Pixel(Retained, Width / 2, Height / 2)[0],
			Expected(.18f / 16),
			2,
			"zero adaptation retains the view's initialized exposure multiplier"
		);
		Near(
			Pixel(Fresh, Width / 2, Height / 2)[0],
			Expected(.18f),
			2,
			"independent view initializes its own GPU exposure history"
		);
		Require(
			Pixel(Fresh, Width / 2, Height / 2)[0] > Pixel(Retained, Width / 2, Height / 2)[0] + 50,
			"exposure history cannot leak between view owners"
		);
		const auto BeforeOff = EditorViewportRendererTestAccess::Metrics(First);
		const auto Manual = First.Capture(Input.Scene(glm::vec3(1), false, true));
		Metrics = EditorViewportRendererTestAccess::Metrics(First);
		Require(
			Metrics.PostProcessBytes == 0 && Metrics.ExposurePasses == BeforeOff.ExposurePasses,
			"manual exposure retires automatic metering and history resources"
		);
		Near(Pixel(Manual, Width / 2, Height / 2)[0], Expected(1), 1, "manual photographic exposure stays first-class");
		for (std::uint32_t Y = 10; Y < 26; ++Y)
			for (std::uint32_t X = 10; X < 26; ++X)
				Require(
					Pixel(Manual, X, Y) == Pixel(High, X, Y),
					"GUI does not participate in exposure or its final multiplier"
				);
		const auto Reset = First.Capture(Auto(1));
		Near(
			Pixel(Reset, Width / 2, Height / 2)[0],
			Expected(.18f),
			2,
			"reenabling automatic exposure resets history coherently"
		);
		First.Resize(131, 77);
		Input.W = 131;
		Input.H = 77;
		const auto Resized = First.Capture(Auto(16));
		Near(
			Pixel(Resized, 65, 38)[0],
			Expected(.18f),
			2,
			"resize resets exposure and meters every odd-dimension input pixel"
		);
		Require(
			EditorViewportRendererTestAccess::Metrics(First).PostProcessBytes == ExposureCost(131, 77).first,
			"exposure resize replaces the bounded reduction chain"
		);
		(void)First.Capture(Input.Scene(glm::vec3(1)));
		auto Minimum = Auto(16);
		Minimum->Frame.Environment.PostProcessing.ExposureMinimum = .25f;
		const auto Clamped = First.Capture(Minimum);
		Near(
			Pixel(Clamped, 65, 38)[0], Expected(4), 2, "automatic exposure enforces its authored lower multiplier bound"
		);
		(void)First.Capture(Input.Scene(glm::vec3(1)));
		auto Maximum = Auto(.001f);
		Maximum->Frame.Environment.PostProcessing.ExposureMaximum = 1;
		const auto Dark = First.Capture(Maximum);
		Near(
			Pixel(Dark, 65, 38)[0],
			Expected(.001f),
			2,
			"automatic exposure enforces its authored upper multiplier bound"
		);

		// The bright slab reaches the odd right edge. Use actual raster coverage
		// to predict the geometric mean; this detects biased padded-edge reduction.
		const auto Pattern = [&] {
			auto Value = Input.Scene(glm::vec3(1));
			auto Slab = Value->Creates.front();
			Slab.Item.Object = {2, 1};
			Slab.Item.ModelMatrix = glm::scale(
				glm::translate(glm::mat4(1), glm::vec3(4, 0, -3.5f)), glm::vec3(5, 100, .25f)
			);
			Slab.Item.InverseModelMatrix = glm::inverse(Slab.Item.ModelMatrix);
			Slab.Material.EmissiveTexture = RenderTextureIdentity{101, 1};
			const std::array<float, 4> Bright{16, 16, 16, 1};
			auto Bytes = std::make_shared<std::vector<std::uint8_t>>(sizeof(Bright));
			std::memcpy(Bytes->data(), Bright.data(), sizeof(Bright));
			Value->TextureCreates.push_back({{101, 1}, 1, 1, 1, RenderTextureFormat::Rgba32Float, Bytes});
			Value->Creates.push_back(std::move(Slab));
			return Value;
		};
		const auto PatternManual = First.Capture(Pattern());
		std::size_t BrightCount = 0;
		for (std::size_t At = 0; At < PatternManual.RgbPixels.size(); At += 3)
			BrightCount += PatternManual.RgbPixels[At] > 250;
		Require(
			BrightCount > 0 && BrightCount < static_cast<std::size_t>(Input.W) * Input.H,
			"nonuniform metering control contains both radiance levels"
		);
		const auto Fraction = static_cast<float>(BrightCount) / (static_cast<float>(Input.W) * Input.H);
		const auto PredictedExposure = .18f / std::exp(Fraction * std::log(16.0f));
		auto PatternAuto = Pattern();
		PatternAuto->Frame.Environment.PostProcessing.AutoExposureEnabled = true;
		PatternAuto->Frame.Environment.PostProcessing.ExposureMinimum = 1.0f / 256;
		const auto MeteredPattern = First.Capture(PatternAuto);
		Near(
			Pixel(MeteredPattern, 1, Input.H / 2)[0],
			Expected(1, PredictedExposure),
			3,
			"GPU reduction weights actual odd-edge pixel coverage in the geometric mean"
		);
		RenderEffectsQuality LocalQuality;
		LocalQuality.AutoExposure = false;
		First.SetEffectsQuality(LocalQuality);
		const auto BeforeLocalOff = EditorViewportRendererTestAccess::Metrics(First).ExposurePasses;
		const auto LocalOff = First.Capture(Auto(16));
		Require(
			EditorViewportRendererTestAccess::Metrics(First).PostProcessBytes == 0 &&
				EditorViewportRendererTestAccess::Metrics(First).ExposurePasses == BeforeLocalOff,
			"local exposure override bypasses real reduction and history allocation"
		);
		Near(Pixel(LocalOff, 65, 38)[0], Expected(16), 1, "local exposure override falls back to manual exposure");
		Save(Output, "Post-Exposure-Pattern.ppm", MeteredPattern);
		Save(Output, "Post-AutoExposure.ppm", High);
		Save(Output, "Post-ManualExposure.ppm", Manual);
		std::cout
			<< "[Renderer:PostTest] exposure oddReduction=true independentHistory=true bounds=true resizeReset=true\n";
	}

	void CheckAbort() {
		Fixture Input;
		EditorViewportRenderer Renderer(Width, Height);
		const auto Auto = [&](float Radiance) {
			auto Value = Input.Scene(glm::vec3(Radiance));
			auto &Post = Value->Frame.Environment.PostProcessing;
			Post.AutoExposureEnabled = true;
			Post.ExposureMinimum = 1.0f / 256;
			Post.ExposureAdaptation = 0;
			return Value;
		};
		EditorViewportRendererTestAccess::AbortAfterResolve(Renderer);
		bool Aborted = false;
		try {
			(void)Renderer.Capture(Auto(16));
		} catch (const std::exception &) {
			Aborted = true;
		}
		Require(Aborted, "failure injection aborts after actual exposure recording and resolve");
		const auto Recovery = Renderer.Capture(Auto(1));
		Near(
			Pixel(Recovery, Width / 2, Height / 2)[0],
			Expected(.18f),
			2,
			"aborted first-frame exposure cannot publish uninitialized history"
		);
		const auto Stable = Renderer.Capture(Auto(1));
		EditorViewportRendererTestAccess::AbortAfterResolve(Renderer);
		Aborted = false;
		try {
			(void)Renderer.Capture(Auto(16));
		} catch (const std::exception &) {
			Aborted = true;
		}
		Require(
			Aborted && Renderer.Capture(Auto(1)).RgbPixels == Stable.RgbPixels,
			"aborted update retains the last successfully submitted exposure history"
		);
		std::cout << "[Renderer:PostTest] exposure submissionCommitAndAbortRecovery=true\n";
	}

	void CheckAntialiasingEdges(const std::filesystem::path &Output) {
		Fixture Input;
		EditorViewportRenderer Renderer(Width, Height);
		PlayerGraphicsSettings Quality;
		const auto SetAa = [&](bool Enabled) {
			Quality.Antialiasing = Enabled ? "FXAA" : "Off";
			Renderer.SetGraphicsQuality(Quality);
		};
		const auto Constant = Renderer.Capture(Input.Scene(glm::vec3(.18f)));
		SetAa(true);
		Require(Renderer.Capture(Input.Scene(glm::vec3(.18f))).RgbPixels == Constant.RgbPixels,
			"FXAA preserves a neutral constant field exactly");

		// An emissive, nearest-sampled screen quad supplies resolved one-pixel
		// needles, short line endpoints and a broad ridge. These are spatial
		// controls, not a substitute for moving-camera foliage qualification.
		const auto Pattern = [&](bool EffectAware = false) {
			auto Value = Input.Scene(glm::vec3(0));
			const auto HalfHeight = std::tan(glm::radians(Value->Frame.Camera.VerticalFieldOfView) * .5f) * 4;
			const auto HalfWidth = HalfHeight * Width / Height;
			auto Vertices = std::make_shared<std::vector<RenderVertex>>(4);
			(*Vertices)[0] = {.Position = {-HalfWidth, -HalfHeight, 0}, .Normal = {0, 0, 1}, .TextureCoordinate = {0, 1}};
			(*Vertices)[1] = {.Position = {HalfWidth, -HalfHeight, 0}, .Normal = {0, 0, 1}, .TextureCoordinate = {1, 1}};
			(*Vertices)[2] = {.Position = {HalfWidth, HalfHeight, 0}, .Normal = {0, 0, 1}, .TextureCoordinate = {1, 0}};
			(*Vertices)[3] = {.Position = {-HalfWidth, HalfHeight, 0}, .Normal = {0, 0, 1}, .TextureCoordinate = {0, 0}};
			const auto Indices = std::make_shared<const std::vector<std::uint32_t>>(
				std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3});
			const RenderMeshIdentity Mesh{501, 1};
			Value->MeshCreates.push_back({Mesh, 1, 1, Vertices, Indices,
				{{-HalfWidth, -HalfHeight, 0}, {HalfWidth, HalfHeight, 0}}});
			auto &Object = Value->Creates.front();
			Object.Mesh = Mesh;
			Object.Item.ModelMatrix = glm::translate(glm::mat4(1), glm::vec3(0, 0, -4));
			Object.Item.InverseModelMatrix = glm::inverse(Object.Item.ModelMatrix);
			Object.Material.TextureSamplers[3] = {RenderTextureMinFilter::Nearest, RenderTextureMagFilter::Nearest,
				RenderTextureWrap::ClampToEdge, RenderTextureWrap::ClampToEdge};
			auto Bytes = std::make_shared<std::vector<std::uint8_t>>(Width * Height * 4 * sizeof(float));
			for (unsigned Y = 0; Y < Height; ++Y) for (unsigned X = 0; X < Width; ++X) {
				bool Bright = X >= 16 && X <= 110 && Y >= 42 && Y <= 48;
				for (unsigned Needle = 0; Needle < 9; ++Needle) {
					const auto StartX = 7 + Needle * 12, StartY = 7 + (Needle % 3) * 7;
					Bright |= X >= StartX && X < StartX + 10 && Y == StartY + (X - StartX) / 3;
				}
				Bright |= Y == 33 && X >= 21 && X <= 35;
				Bright |= X == 108 && Y >= 25 && Y <= 35;
				// Isolate two one-pixel highlights against black. The dimmer one
				// resolves to about 12 display codes, below the old contrast cutoff.
				Bright |= X == 48 && Y == 33;
				const float L = X == 72 && Y == 33 ? .01f : Bright ? 4.f : Y >= 56 ? .18f : 0.f;
				const std::array<float, 4> Texel{L, L, L, 1};
				std::memcpy(Bytes->data() + (Y * Width + X) * sizeof(Texel), Texel.data(), sizeof(Texel));
			}
			Value->TextureCreates.front() = {{100, 1}, 1, Width, Height, RenderTextureFormat::Rgba32Float, Bytes};
			if (EffectAware) Value->Frame.Environment.PostProcessing.Saturation = .9f;
			return Value;
		};
		SetAa(false);
		const auto Baseline = Renderer.Capture(Pattern());
		SetAa(true);
		const auto Filtered = Renderer.Capture(Pattern());
		for (unsigned X : {48u, 72u}) {
			const auto Before = Pixel(Baseline, X, 33)[0], After = Pixel(Filtered, X, 33)[0];
			Require(X == 48 ? Before > 240 : Before >= 10 && Before <= 15,
				"FXAA isolated samples must exercise bright and low-contrast detail");
			Require(After * 100 >= Before * 35 && After * 100 <= Before * 55,
				"FXAA must soften isolated highlights without erasing them");
		}
		std::size_t Intermediate = 0, Flat = 0, Ridge = 0, Endpoints = 0;
		std::uint64_t EndpointBefore = 0, EndpointAfter = 0;
		for (unsigned Y = 1; Y + 1 < Height; ++Y) for (unsigned X = 1; X + 1 < Width; ++X) {
			const auto Before = Pixel(Baseline, X, Y)[0], After = Pixel(Filtered, X, Y)[0];
			Intermediate += (Before < 8 || Before > 240) && After > 20 && After < 230;
			bool Uniform = true;
			unsigned BrightNeighbors = 0;
			for (int Dy = -1; Dy <= 1; ++Dy) for (int Dx = -1; Dx <= 1; ++Dx) {
				const auto Neighbor = Pixel(Baseline, X + Dx, Y + Dy)[0];
				Uniform &= Neighbor == Before;
				if (std::abs(Dx) + std::abs(Dy) == 1) BrightNeighbors += Neighbor > 240;
			}
			if (Uniform) {
				++Flat;
				Ridge += Before > 240;
				Near(After, Before, 1, "FXAA changed a flat neighborhood or broad ridge interior");
			}
			if (Before > 240 && BrightNeighbors <= 1) {
				++Endpoints;
				EndpointBefore += Before;
				EndpointAfter += After;
			}
		}
		Require(Intermediate >= 20 && Flat > 1000 && Ridge > 100 && Endpoints >= 4,
			"FXAA edge fixture must exercise thin edges, endpoints and broad flat interiors");
		Require(EndpointAfter * 100 >= EndpointBefore * 35,
			"FXAA erased the high-contrast short-line endpoints");
		Require(Renderer.Capture(Pattern()).RgbPixels == Filtered.RgbPixels,
			"FXAA spatial resolve changed a held image without source changes");
		const auto EffectAware = Renderer.Capture(Pattern(true));
		for (std::size_t Index = 0; Index < EffectAware.RgbPixels.size(); ++Index)
			Near(EffectAware.RgbPixels[Index], Filtered.RgbPixels[Index], 1,
				"base and effect-aware FXAA disagree on neutral edge reconstruction");
		SetAa(false);
		Require(Renderer.Capture(Pattern()).RgbPixels == Baseline.RgbPixels,
			"disabling FXAA did not restore exact unfiltered edge pixels");
		Save(Output, "FxaaEdges-Off.ppm", Baseline);
		Save(Output, "FxaaEdges-On.ppm", Filtered);
		std::cout << "[Renderer:PostTest] fxaaEdges intermediate=" << Intermediate << " ridge=" << Ridge
			<< " endpoints=" << Endpoints << " constant=true held=true offExact=true\n";
	}

	void CheckCaptureGraphics() {
		Fixture Input;
		EditorViewportRenderer Renderer(Width, Height);
		const auto Edge = [&] {
			auto Value = Input.Scene({16, 16, 16}, true, true);
			auto &Item = Value->Creates.front().Item;
			Item.ModelMatrix = glm::translate(glm::mat4(1), glm::vec3(0, 0, -4)) *
				glm::rotate(glm::mat4(1), .31f, glm::vec3(0, 0, 1)) * glm::scale(glm::mat4(1), glm::vec3(2.2f, 1.4f, .25f));
			Item.InverseModelMatrix = glm::inverse(Item.ModelMatrix);
			return Value;
		};
		const auto Baseline = Renderer.Capture(Edge());
		Require(Renderer.GetEffectiveAntialiasing() == "Off" && Renderer.GetEffectiveShadowQuality() == "Authored" &&
			EditorViewportRendererTestAccess::Metrics(Renderer).WorldAntialiasingDraws == 0,
			"legacy viewport defaults retain authored shadows and disable AA");
		Renderer.SetGraphicsQuality(PlayerGraphicsSettings{});
		Require(Renderer.Capture(Edge()).RgbPixels == Baseline.RgbPixels,
			"explicit default graphics policy preserves legacy viewport pixels");
		PlayerGraphicsSettings Quality;
		Quality.Antialiasing = "FXAA";
		Renderer.SetGraphicsQuality(Quality);
		const auto Authored = Edge();
		const auto SourceFrame = Authored->Frame;
		const auto BeforeAa = EditorViewportRendererTestAccess::Metrics(Renderer).WorldAntialiasingDraws;
		const auto Antialiased = Renderer.Capture(Authored);
		Require(Renderer.GetEffectiveAntialiasing() == "FXAA" &&
			EditorViewportRendererTestAccess::Metrics(Renderer).WorldAntialiasingDraws == BeforeAa + 1 &&
			Antialiased.RgbPixels != Baseline.RgbPixels,
			"capture FXAA executes the actual resolve and changes diagonal geometry-edge pixels");
		for (unsigned Y = 10; Y < 26; ++Y) for (unsigned X = 10; X < 26; ++X)
			Require(Pixel(Antialiased, X, Y) == Pixel(Baseline, X, Y), "world FXAA does not filter the GUI overlay");
		Require(Authored->Frame.Camera == SourceFrame.Camera &&
			Authored->Frame.Environment.DirectionalShadows == SourceFrame.Environment.DirectionalShadows,
			"graphics capture preserves the caller's immutable frame");
		Renderer.SetGraphicsQuality(std::nullopt);
		Require(Renderer.Capture(Edge()).RgbPixels == Baseline.RgbPixels &&
			EditorViewportRendererTestAccess::Metrics(Renderer).WorldAntialiasingDraws == BeforeAa + 1,
			"clearing capture graphics restores exact legacy pixels and skips AA work");
		const auto ShadowScene = [&] {
			auto Value = std::make_shared<RenderPublication>();
			Value->Id = ++Input.Sequence; Value->FullResync = true;
			Value->Frame.ViewportWidth = Width; Value->Frame.ViewportHeight = Height;
			auto &Camera = Value->Frame.Camera;
			Camera.Position = {7, 5, 10};
			Camera.LookDirection = glm::normalize(glm::vec3(0, 0, -4) - Camera.Position);
			Camera.RightDirection = glm::normalize(glm::cross(Camera.LookDirection, glm::vec3(0, 1, 0)));
			Camera.UpDirection = glm::cross(Camera.RightDirection, Camera.LookDirection);
			Camera.ViewMatrix = glm::lookAtRH(Camera.Position, Camera.Position + Camera.LookDirection, Camera.UpDirection);
			Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(Camera.VerticalFieldOfView), float(Width) / Height, Camera.NearPlane, Camera.FarPlane);
			Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
			auto &Environment = Value->Frame.Environment;
			Environment.AmbientColor = glm::vec3(.06f); Environment.IblIntensity = 0;
			Environment.SunDirection = glm::normalize(glm::vec3(-.7f, 1, .3f)); Environment.SunIntensity = 3;
			Environment.DirectionalShadows = {.CascadeCount = 1, .Resolution = 512, .Distance = 60};
			for (unsigned Index = 0; Index < 2; ++Index) {
				RenderObjectCreate Object;
				Object.Item.Object = {Index + 2, 1};
				Object.Item.ModelMatrix = glm::translate(glm::mat4(1), Index ? glm::vec3(0, 1, -4) : glm::vec3(0, -.6f, -4)) *
					glm::scale(glm::mat4(1), Index ? glm::vec3(2) : glm::vec3(14, 1, 16));
				Object.Item.InverseModelMatrix = glm::inverse(Object.Item.ModelMatrix);
				Object.Item.Color = glm::vec4(.6f, .6f, .6f, 1);
				Object.Material.BaseColorFactor = Object.Item.Color;
				Value->Creates.push_back(Object);
			}
			return Value;
		};
		const auto ShadowBaseline = Renderer.Capture(ShadowScene());
		const auto BeforeOff = EditorViewportRendererTestAccess::Metrics(Renderer).ShadowMapPasses;
		Quality = {}; Quality.ShadowQuality = "Off";
		Renderer.SetGraphicsQuality(Quality);
		const auto Unshadowed = Renderer.Capture(ShadowScene());
		Require(Renderer.GetEffectiveShadowQuality() == "Off" &&
			EditorViewportRendererTestAccess::Metrics(Renderer).ShadowMapPasses == BeforeOff &&
			Unshadowed.RgbPixels != ShadowBaseline.RgbPixels,
			"capture shadow Off skips real caster passes and changes shadowed receiver pixels");
		Quality.ShadowQuality = "High";
		Renderer.SetGraphicsQuality(Quality);
		const auto HighSource = ShadowScene();
		const auto Shadowed = Renderer.Capture(HighSource);
		Require(Renderer.GetEffectiveShadowQuality() == "High" &&
			EditorViewportRendererTestAccess::Metrics(Renderer).ShadowMapPasses > BeforeOff &&
			Shadowed.RgbPixels != Unshadowed.RgbPixels && HighSource->Frame.Environment.DirectionalShadows.CascadeCount == 1 &&
			HighSource->Frame.Environment.DirectionalShadows.Resolution == 512,
			"capture High shadows use native passes without editing authored cascade settings");
		Renderer.SetGraphicsQuality(std::nullopt);
		Require(Renderer.Capture(ShadowScene()).RgbPixels == ShadowBaseline.RgbPixels,
			"clearing capture graphics restores authored shadow pixels");
		const auto BeforeLegacyOff = EditorViewportRendererTestAccess::Metrics(Renderer).ShadowMapPasses;
		Renderer.SetEffectsQuality(GetPlayerEffectsQuality({.RenderQuality = "Off"}));
		Require(Renderer.Capture(ShadowScene()).RgbPixels == ShadowBaseline.RgbPixels &&
			EditorViewportRendererTestAccess::Metrics(Renderer).ShadowMapPasses > BeforeLegacyOff &&
			Renderer.GetEffectiveShadowQuality() == "Authored",
			"legacy effects Off does not acquire the new graphics shadow override semantics");
		Renderer.SetEffectsQuality(RenderEffectsQuality{});
		for (unsigned Case = 0; Case < 6; ++Case) {
			auto Invalid = PlayerGraphicsSettings{};
			if (Case == 0) Invalid.Antialiasing = "Temporal";
			if (Case == 1) Invalid.ShadowQuality = "Ultra";
			if (Case == 2) Invalid.RenderQuality = "Extreme";
			if (Case == 3) Invalid.BloomQuality = "Unknown";
			if (Case == 4) Invalid.Fog = "Off";
			if (Case == 5) Invalid.RenderDistance = 256;
			bool Denied = false;
			try { Renderer.SetGraphicsQuality(Invalid); } catch (const std::invalid_argument &) { Denied = true; }
			Require(Denied && Renderer.GetEffectiveAntialiasing() == "Off" && Renderer.GetEffectiveShadowQuality() == "Authored",
				"invalid native capture settings preserve the accepted policy");
		}
		EditorViewportRenderer Sdr(Width, Height, false);
		Quality = {}; Quality.Antialiasing = "FXAA";
		bool Unsupported = false;
		try { Sdr.SetGraphicsQuality(Quality); } catch (const std::invalid_argument &) { Unsupported = true; }
		Require(Unsupported && Sdr.GetEffectiveAntialiasing() == "Off", "SDR viewport explicitly rejects unsupported FXAA");
		std::cout << "[Renderer:PostTest] graphicsCapture defaults=true fxaaPixelsAndPass=true shadowPixelsAndPasses=true clear=true denials=true\n";
	}
}

int main(int Argc, char **Argv) try {
#ifdef _WIN32
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
	Require(SDL_InitSubSystem(SDL_INIT_VIDEO), SDL_GetError());
	struct VideoGuard {
		~VideoGuard() {
			SDL_QuitSubSystem(SDL_INIT_VIDEO);
		}
	} Video;
	const auto Output = Argc > 1 ? std::filesystem::path(Argv[1]) : std::filesystem::path{};
	CheckBloomAndGrading(Output);
	CheckZeroSpreadBloom(Output, Argc > 2 && std::string_view(Argv[2]) == "--legacy-zero-spread");
	CheckExposure(Output);
	CheckAbort();
	CheckAntialiasingEdges(Output);
	CheckCaptureGraphics();
	CheckDeviceInfo();
	std::cout << "[Renderer:PostTest] All actual GPU post-processing controls passed\n";
	return 0;
} catch (const std::exception &Error) {
	std::cerr << "[Renderer:PostTest] " << Error.what() << '\n';
	return 1;
}
