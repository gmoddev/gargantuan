// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, you can obtain one at http://mozilla.org/MPL/2.0/.

#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "render/sdl/SDLImageBasedLighting.hpp"
#include "render/sdl/SDLIblDeviceCapture.hpp"
#include "render/sdl/SDLReflectionProbes.hpp"
#include "render/sdl/SDLRenderPass.hpp"
#include "render/sdl/SDLDirectionalShadowCache.hpp"
#include "render/sdl/SDLMeshCache.hpp"
#include "render/sdl/SDLSkinPaletteCache.hpp"
#include "render/sdl/SDLTextureCache.hpp"
#include "gargantuan/assets/AssetTypes.hpp"

#include <SDL3/SDL.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/packing.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace gargantuan {
	struct EditorViewportRendererTestAccess {
		static void InjectRadianceFailure(EditorViewportRenderer &Renderer, std::uint32_t Stage) {
			Renderer.InjectRadianceFailureForTesting(Stage);
		}
	};
}

namespace {
	using namespace gargantuan;
	constexpr std::uint32_t FACE_SIZE = 8;
	constexpr std::uint32_t VIEWPORT_SIZE = 128;
	constexpr auto SHADER_FORMATS = SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_METALLIB;

	void Require(bool Condition, const char *Message) {
		if (!Condition) throw std::runtime_error(Message);
	}

	class VideoGuard final {
	  public:
		VideoGuard() { Require(SDL_InitSubSystem(SDL_INIT_VIDEO), SDL_GetError()); }
		~VideoGuard() { SDL_QuitSubSystem(SDL_INIT_VIDEO); }
	};

	struct CacheFixture {
		SDLRendererMetrics Metrics;
		SDLTextureCache Cache;
		SDLImageBasedLighting Lighting;
		explicit CacheFixture(SDL_GPUDevice *Gpu, std::uint64_t MaterialBudget = 128ull * 1024 * 1024,
			std::uint64_t SourceBudget = 128ull * 1024 * 1024)
			: Cache(Gpu, &Metrics, MaterialBudget, SourceBudget), Lighting(Gpu) {}
		~CacheFixture() {
			Lighting.Destroy();
			Cache.Destroy();
		}
	};

	std::shared_ptr<const std::vector<std::uint8_t>> FacePixels(std::size_t Face, std::size_t HighlightComponent) {
		auto Pixels = std::make_shared<std::vector<std::uint8_t>>(FACE_SIZE * FACE_SIZE * 4);
		for (std::uint32_t Y = 0; Y < FACE_SIZE; ++Y) {
			for (std::uint32_t X = 0; X < FACE_SIZE; ++X) {
				const auto Offset = (Y * FACE_SIZE + X) * 4;
				(*Pixels)[Offset + 3] = 255;
				if (Face == 4 && X >= 1 && X <= 6 && Y >= 1 && Y <= 4) (*Pixels)[Offset + HighlightComponent] = 255;
				if (Face == 5) (*Pixels)[Offset + 2] = 128;
			}
		}
		return Pixels;
	}

	std::shared_ptr<const std::vector<std::uint8_t>> HdrFacePixels(float Radiance) {
		auto Pixels = std::make_shared<std::vector<std::uint8_t>>();
		Pixels->reserve(FACE_SIZE * FACE_SIZE * 16);
		for (std::size_t Pixel = 0; Pixel < FACE_SIZE * FACE_SIZE; ++Pixel)
			for (const float Channel : {Radiance, Radiance * 0.5f, Radiance * 0.25f, 1.0f}) {
				const auto Bits = std::bit_cast<std::uint32_t>(Channel);
				for (unsigned Byte = 0; Byte < 4; ++Byte)
					Pixels->push_back(static_cast<std::uint8_t>(Bits >> (Byte * 8)));
			}
		return Pixels;
	}

	RenderSkyState PublishSky(RenderPublication &Publication, std::size_t HighlightComponent, std::uint64_t Revision = 1) {
		RenderSkyState Sky{.FaceDimension = FACE_SIZE};
		for (std::size_t Face = 0; Face < Sky.Faces.size(); ++Face) {
			const RenderTextureIdentity Identity{Face + 100, 1};
			const auto FaceRevision = Face == 4 ? Revision : 1u;
			Publication.TextureCreates.push_back({
				Identity, FaceRevision, FACE_SIZE, FACE_SIZE, RenderTextureFormat::Rgba8Unorm,
				FacePixels(Face, HighlightComponent),
			});
			Sky.Faces[Face] = {Identity, FaceRevision};
		}
		return Sky;
	}

	glm::vec3 ReadTexel(SDL_GPUDevice *Gpu, SDL_GPUTexture *Texture, std::uint32_t Layer,
		std::uint32_t Mip, std::uint32_t X, std::uint32_t Y) {
		const SDL_GPUTransferBufferCreateInfo BufferInfo{.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = 8};
		const auto ReleaseBuffer = [Gpu](SDL_GPUTransferBuffer *Buffer) { SDL_ReleaseGPUTransferBuffer(Gpu, Buffer); };
		std::unique_ptr<SDL_GPUTransferBuffer, decltype(ReleaseBuffer)> Buffer(SDL_CreateGPUTransferBuffer(Gpu, &BufferInfo), ReleaseBuffer);
		Require(Buffer != nullptr, SDL_GetError());
		auto *Commands = SDL_AcquireGPUCommandBuffer(Gpu);
		Require(Commands != nullptr, SDL_GetError());
		auto *Copy = SDL_BeginGPUCopyPass(Commands);
		if (!Copy) {
			SDL_CancelGPUCommandBuffer(Commands);
			throw std::runtime_error("Could not begin environment test readback");
		}
		const SDL_GPUTextureRegion Source{
			.texture = Texture, .mip_level = Mip, .layer = Layer, .x = X, .y = Y, .w = 1, .h = 1, .d = 1,
		};
		const SDL_GPUTextureTransferInfo Destination{.transfer_buffer = Buffer.get(), .pixels_per_row = 1, .rows_per_layer = 1};
		SDL_DownloadFromGPUTexture(Copy, &Source, &Destination);
		SDL_EndGPUCopyPass(Copy);
		auto *Fence = SDL_SubmitGPUCommandBufferAndAcquireFence(Commands);
		Require(Fence != nullptr, SDL_GetError());
		const bool Completed = SDL_WaitForGPUFences(Gpu, true, &Fence, 1);
		SDL_ReleaseGPUFence(Gpu, Fence);
		Require(Completed, SDL_GetError());
		const auto *Mapped = SDL_MapGPUTransferBuffer(Gpu, Buffer.get(), false);
		Require(Mapped != nullptr, SDL_GetError());
		std::array<std::uint16_t, 4> Pixel;
		std::memcpy(Pixel.data(), Mapped, sizeof(Pixel));
		SDL_UnmapGPUTransferBuffer(Gpu, Buffer.get());
		return {glm::unpackHalf1x16(Pixel[0]), glm::unpackHalf1x16(Pixel[1]), glm::unpackHalf1x16(Pixel[2])};
	}

	void CheckLargestSource(SDL_GPUDevice *Gpu, CacheFixture &Fixture, SDLImageBasedLighting &Lighting) {
		constexpr std::uint32_t Dimension = 1024;
		constexpr RenderTextureIdentity Image{400, 1};
		auto Pixels = std::make_shared<std::vector<std::uint8_t>>(Dimension * Dimension * 4);
		for (std::uint32_t Y = 0; Y < Dimension; ++Y) {
			for (std::uint32_t X = 0; X < Dimension; ++X) {
				const auto Offset = (Y * Dimension + X) * 4;
				(*Pixels)[Offset] = (X ^ Y) & 1u ? 255 : 0;
				(*Pixels)[Offset + 3] = 255;
			}
		}
		RenderPublication Publication{.FullResync = true};
		Publication.TextureCreates.push_back({Image, 1, Dimension, Dimension, RenderTextureFormat::Rgba8Unorm, Pixels});
		RenderSkyState Sky{.FaceDimension = Dimension};
		Sky.Faces.fill({Image, 1});
		Fixture.Cache.ApplyPublication(Publication);
		Require(SDL_WaitForGPUIdle(Gpu), SDL_GetError());
		const auto Start = std::chrono::steady_clock::now();
		const auto Prepared = Lighting.Prepare(Sky, Fixture.Cache, &Fixture.Metrics);
		Require(Prepared.Enabled && SDL_WaitForGPUIdle(Gpu), "largest supported Sky prepares and drains");
		const auto Wall = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - Start).count();
		const auto Cpu = static_cast<double>(Fixture.Metrics.IblLastPrepareNanoseconds) / 1'000'000.0;
		const auto Mirror = ReadTexel(Gpu, Prepared.Reflections.texture, 4, 0, 32, 32);
		const auto Diffuse = ReadTexel(Gpu, Prepared.Irradiance.texture, 5, 0, 8, 8);
		Require(std::abs(Mirror.r - 0.5f) < 0.005f && std::abs(Diffuse.r - 0.5f) < 0.005f,
			"maximum-resolution black/white checkerboard preserves half linear energy after downsampling");
		constexpr int WarmFrames = 4096;
		const auto WarmStart = std::chrono::steady_clock::now();
		const auto Builds = Fixture.Metrics.IblBuilds;
		const auto CacheHits = Fixture.Metrics.IblCacheHits;
		for (int Frame = 0; Frame < WarmFrames; ++Frame) {
			const auto Warm = Lighting.Prepare(Sky, Fixture.Cache, &Fixture.Metrics);
			Require(Warm.Reflections.texture == Prepared.Reflections.texture, "warm Sky preserves its reflection texture");
		}
		const auto Warm = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - WarmStart).count() / WarmFrames;
		Require(Fixture.Metrics.IblBuilds == Builds && Fixture.Metrics.IblCacheHits == CacheHits + WarmFrames,
			"warm cache never resubmits environment preprocessing");
		std::cout << "[Render:IBLGpu] 1024px preprocess CPU ms=" << Cpu << " completion wall ms=" << Wall
			<< " warm cache CPU ns/frame=" << Warm << " mirror red=" << Mirror.r << " diffuse red=" << Diffuse.r << '\n';
	}

	void CheckStalePalettePressure(SDL_GPUDevice *Gpu) {
		Require(SDL_GPUTextureSupportsFormat(Gpu, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB,
			SDL_GPU_TEXTURETYPE_2D_ARRAY, SDL_GPU_TEXTUREUSAGE_SAMPLER) &&
			SDL_GPUTextureSupportsFormat(Gpu, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
				SDL_GPU_TEXTURETYPE_2D_ARRAY, SDL_GPU_TEXTUREUSAGE_SAMPLER), "palette pressure fixture requires native color/data arrays");
		CacheFixture Pressure(Gpu, 84);
		constexpr RenderTextureIdentity PaletteColor{1200, 1}, OrdinaryColor{1201, 1};
		RenderPublication Sources{.FullResync = true};
		Sources.TextureCreates.push_back({PaletteColor, 1, 1, 1, RenderTextureFormat::Rgba8Unorm,
			std::make_shared<const std::vector<std::uint8_t>>(4, 255)});
		Sources.TextureCreates.push_back({OrdinaryColor, 1, 4, 4, RenderTextureFormat::Rgba8Unorm,
			std::make_shared<const std::vector<std::uint8_t>>(64, 128)});
		Pressure.Cache.ApplyPublication(Sources);
		auto Palette = std::make_shared<RenderTerrainBlendPalette>();
		RenderMaterialState Material;
		Material.ShadingModel = RenderShadingModel::MetallicRoughness;
		Material.WorldTextureScale = 1;
		Material.BaseColorTexture = PaletteColor;
		Palette->Layers.push_back({1, Material});
		SDLVisualUploadBudget Budget;
		for (unsigned Attempt = 0; Attempt < 16 && !Pressure.Cache.GetTerrainBlendReadyCount(); ++Attempt) {
			(void)Pressure.Cache.FindTerrainBlendPalette(Palette);
			Budget.Reset(true);
			Pressure.Cache.ApplyPublication(RenderPublication{}, &Budget);
		}
		Require(Pressure.Cache.FindTerrainBlendPalette(Palette).has_value() &&
			Pressure.Cache.GetTerrainBlendBytes() == 20 && Pressure.Cache.GetMaterialViewBytes() == 20,
			"a five-channel one-layer palette occupies exactly twenty charged GPU bytes");
		const auto Evictions = Pressure.Cache.GetMaterialViewEvictions();
		(void)Pressure.Cache.FindMaterialTexture(OrdinaryColor, true);
		Pressure.Cache.ApplyPublication(RenderPublication{});
		Require(Pressure.Cache.GetTerrainBlendReadyCount() == 1 &&
			Pressure.Cache.FindMaterialTexture(OrdinaryColor, true).Texture == Pressure.Cache.Find(OrdinaryColor),
			"previous-frame palette demand stays protected when the shared budget cannot fit both representations");
		Pressure.Cache.ApplyPublication(RenderPublication{});
		const auto Ordinary = Pressure.Cache.FindMaterialTexture(OrdinaryColor, true);
		Require(Pressure.Cache.GetTerrainBlendReadyCount() == 0 && Pressure.Cache.GetTerrainBlendBytes() == 0 &&
			Ordinary.Texture && Ordinary.Texture != Pressure.Cache.Find(OrdinaryColor) && Ordinary.NativeSrgb && Ordinary.HasMipmaps &&
			Pressure.Cache.GetMaterialViewBytes() == 84 && Pressure.Cache.GetMaterialViewEvictions() > Evictions,
			"stale ready palettes must yield the shared small budget to later ordinary material mips without a new palette request");
		std::cout << "[Render:PalettePressure] previous-frame protection and stale shared-budget reclamation passed\n";
	}

	void CheckDeviceCapture() {
		Require(SDLIblDeviceCapture::Enabled(), "device capture qualification requires its explicit absolute output directory");
		const auto Output = SDLIblDeviceCapture::Directory() / "Qualification";
		Require(!std::filesystem::exists(Output), "device capture qualification requires fresh output");
		const std::unique_ptr<SDL_GPUDevice, decltype(&SDL_DestroyGPUDevice)> Gpu(
			SDL_CreateGPUDevice(SHADER_FORMATS, false, nullptr), SDL_DestroyGPUDevice);
		Require(Gpu != nullptr, SDL_GetError());
		CacheFixture Fixture(Gpu.get());
		RenderPublication Initial{.FullResync = true};
		const auto Sky = PublishSky(Initial, 0);
		Fixture.Cache.ApplyPublication(Initial);
		const auto Lighting = Fixture.Lighting.Prepare(Sky, Fixture.Cache, &Fixture.Metrics);
		Require(Lighting.Enabled, "diagnostic qualification has a complete lighting preparation");
		const auto Before = ReadTexel(Gpu.get(), Lighting.Reflections.texture, 4, 0, 20, 20);
		SDLIblDeviceCapture Capture(Gpu.get());
		bool Refused = false;
		try { Capture.Write(Output); } catch (const std::runtime_error &) { Refused = true; }
		Require(Refused && !std::filesystem::exists(Output), "uncompleted capture must never map or create output");
		auto *Commands = SDL_AcquireGPUCommandBuffer(Gpu.get());
		Require(Commands != nullptr, SDL_GetError());
		const SDL_GPUBufferCreateInfo RecordInfo{.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, .size = 112};
		const auto ReleaseRecord = [&](SDL_GPUBuffer *Value) { if (Value) SDL_ReleaseGPUBuffer(Gpu.get(), Value); };
		const std::unique_ptr<SDL_GPUBuffer, decltype(ReleaseRecord)> Record(SDL_CreateGPUBuffer(Gpu.get(), &RecordInfo), ReleaseRecord);
		const SDL_GPUTransferBufferCreateInfo UploadInfo{.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = 112};
		const auto ReleaseUpload = [&](SDL_GPUTransferBuffer *Value) { if (Value) SDL_ReleaseGPUTransferBuffer(Gpu.get(), Value); };
		const std::unique_ptr<SDL_GPUTransferBuffer, decltype(ReleaseUpload)> Upload(SDL_CreateGPUTransferBuffer(Gpu.get(), &UploadInfo), ReleaseUpload);
		try {
			// Invalid diagnostic shapes are rejected before recording GPU commands.
			Refused = false;
			try { Capture.Texture(Commands, "InvalidShape", Lighting.Reflections.texture,
				SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, 1025, 1, 6); }
			catch (const std::runtime_error &) { Refused = true; }
			Require(Refused, "oversize diagnostic requests must fail before command recording");
			Require(Record && Upload, SDL_GetError());
			std::array<std::uint8_t, 112> ExpectedRecord;
			for (std::size_t Index = 0; Index < ExpectedRecord.size(); ++Index) ExpectedRecord[Index] = static_cast<std::uint8_t>(Index ^ 0xa5);
			auto *Mapped = SDL_MapGPUTransferBuffer(Gpu.get(), Upload.get(), false);
			Require(Mapped != nullptr, SDL_GetError());
			std::memcpy(Mapped, ExpectedRecord.data(), ExpectedRecord.size());
			SDL_UnmapGPUTransferBuffer(Gpu.get(), Upload.get());
			auto *Copy = SDL_BeginGPUCopyPass(Commands);
			Require(Copy != nullptr, SDL_GetError());
			const SDL_GPUTransferBufferLocation Source{.transfer_buffer = Upload.get()};
			const SDL_GPUBufferRegion Target{.buffer = Record.get(), .size = 112};
			SDL_UploadToGPUBuffer(Copy, &Source, &Target, false);
			SDL_EndGPUCopyPass(Copy);
			Capture.Buffer(Commands, "KnownRecordDevice", Record.get(), 112);
			Capture.Cpu("KnownRecordCpu", ExpectedRecord);
			Fixture.Lighting.CollectIblDeviceCapture(Capture, Commands, "Test");
			Capture.Complete(Commands);
			Capture.Write(Output);
		} catch (...) { if (Commands) SDL_CancelGPUCommandBuffer(Commands); throw; }
		const auto After = ReadTexel(Gpu.get(), Lighting.Reflections.texture, 4, 0, 20, 20);
		Require(Before == After, "diagnostic downloads must preserve the sampled reflection texel exactly");
		const auto Read = [](const std::filesystem::path &Path) {
			std::ifstream Stream(Path, std::ios::binary);
			Require(Stream.good(), "diagnostic file must exist");
			return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(Stream), {});
		};
		const auto Verify = [&](const std::filesystem::path &Directory) {
			std::ifstream Stream(Directory / "Manifest.json");
			nlohmann::json Manifest; Stream >> Manifest;
			Require(Manifest.at("Complete").get<bool>(), "device manifest must prove completed downloads");
			for (const auto &Part : Manifest.at("Parts")) {
				const auto Bytes = Read(Directory / Part.at("File").get<std::string>());
				Require(Bytes.size() == Part.at("Bytes").get<std::size_t>() &&
					AssetContentId::Hash(Bytes).ToString() == Part.at("Sha256").get<std::string>(),
					"every exported byte count and SHA256 must match the raw artifact");
				if (Part.at("Kind") == "DeviceTexture") Require(Bytes.size() ==
					Part.at("Width").get<std::size_t>() * Part.at("Height").get<std::size_t>() * Part.at("TexelBytes").get<std::size_t>(),
					"hashes and files must exclude transfer row padding");
			}
			return Manifest;
		};
		const auto Current = Verify(Output);
		const auto Prepared = Verify(Output / "Test-Preparation");
		Require(Current.at("Parts").size() == 57 && Prepared.at("Parts").size() == 73,
			"capture must cover six live faces, every reflection/source mip, BRDF and initialized fallback faces");
		Require(Read(Output / "KnownRecordDevice.bin") == Read(Output / "KnownRecordCpu.bin"),
			"downloaded GPU record bytes must match their known upload exactly");
		const auto Source = Read(Output / "Test-Preparation" / "SourceRadiance-L5-M0.bin");
		for (std::size_t Offset = 0; Offset < Source.size(); Offset += 8) {
			std::array<std::uint16_t, 4> Texel;
			std::memcpy(Texel.data(), Source.data() + Offset, sizeof(Texel));
			Require(glm::unpackHalf1x16(Texel[0]) == 0 && glm::unpackHalf1x16(Texel[1]) == 0 &&
				std::abs(glm::unpackHalf1x16(Texel[2]) - 0.21586f) < 0.001f && glm::unpackHalf1x16(Texel[3]) == 1,
				"raw transient source readback preserves known linear radiance, channel order and rows");
		}
		Refused = false;
		try { Capture.Write(Output); } catch (const std::runtime_error &) { Refused = true; }
		Require(Refused, "completed output cannot be overwritten by a repeated diagnostic request");
		std::cout << "[Renderer:IblDevice] known radiance, all faces/mips, SHA256, padding, completion and no-overwrite controls passed\n";
	}

	class ProbeArrayCopyFixture final {
	  public:
		ProbeArrayCopyFixture(SDL_GPUDevice *Device, std::filesystem::path Directory)
			: Gpu(Device), Output(std::move(Directory)), Textures(Device), Meshes(Device), Skin(Device), Probes(Device) {}
		~ProbeArrayCopyFixture() { Probes.Destroy(); Skin.Destroy(); Meshes.Destroy(); Textures.Destroy(); }
		static std::shared_ptr<const std::vector<std::uint8_t>> Pixels(unsigned Source, unsigned Face, unsigned Revision) {
			constexpr unsigned Size = 256;
			auto Data = std::make_shared<std::vector<std::uint8_t>>(Size * Size * 16);
			for (unsigned Y = 0; Y < Size; ++Y) for (unsigned X = 0; X < Size; ++X) {
				const std::array<float, 4> Value{.2f + Source * .3f + Face * .02f + X * .001f + Revision * .1f,
					.1f + Source * .1f + Y * .001f, .05f + Face * .07f, 1.f};
				std::memcpy(Data->data() + (Y * Size + X) * 16, Value.data(), 16);
			}
			return Data;
		}
		static RenderSkyState Source(unsigned Index, unsigned Revision = 1) {
			RenderSkyState Result{.FaceDimension = 256};
			for (unsigned Face = 0; Face < 6; ++Face) Result.Faces[Face] = {{1000u + Index * 6u + Face, 1}, Revision};
			return Result;
		}
		static RenderReflectionProbeState Probe(unsigned Index, unsigned SourceIndex, unsigned Revision = 1) {
			RenderReflectionProbeState Result;
			Result.Object = {10u + Index, 1}; Result.HalfSize = glm::vec3(10); Result.Source = Source(SourceIndex, Revision);
			return Result;
		}
		using Hashes = std::map<std::string, std::string>;
		Hashes Step(std::string Name, std::vector<RenderReflectionProbeState> Wanted, unsigned Expected,
			RenderPublication Publication = {}, bool Reflections = true) {
			Publication.Id = NextId++; Publication.BaseId = Publication.FullResync ? 0 : PreviousId;
			Publication.Frame.ViewportWidth = Publication.Frame.ViewportHeight = 64;
			Publication.Frame.Environment.ReflectionProbes = std::make_shared<const std::vector<RenderReflectionProbeState>>(std::move(Wanted));
			(void)Projection.Apply(Publication); Textures.ApplyPublication(Publication);
			auto *Commands = SDL_AcquireGPUCommandBuffer(Gpu);
			Require(Commands != nullptr, SDL_GetError());
			try {
				SDLFrameContext Frame(Projection, Meshes, Skin, Shadows, ShadowRevisions);
				Frame.Commands = Commands; Frame.TextureResources = &Textures; Frame.Metrics = &Metrics;
				Frame.Width = Frame.Height = 64; Frame.EffectsQuality.Reflections = Reflections;
				const auto Binding = Probes.Prepare(Frame, true);
				Require(Binding.Count == Expected, "probe copy fixture did not admit the expected source count");
				if (!SDL_SubmitGPUCommandBuffer(std::exchange(Commands, nullptr))) throw std::runtime_error(SDL_GetError());
				Probes.OnFrameSubmitted(); PreviousId = Publication.Id;
			} catch (...) { if (Commands) SDL_CancelGPUCommandBuffer(Commands); Probes.OnFrameAborted(); throw; }
			SDLIblDeviceCapture Capture(Gpu);
			Commands = SDL_AcquireGPUCommandBuffer(Gpu);
			Require(Commands != nullptr, SDL_GetError());
			try { Probes.CollectIblDeviceCapture(Capture, Commands); Capture.Complete(Commands); Capture.Write(Output / Name); }
			catch (...) { if (Commands) SDL_CancelGPUCommandBuffer(Commands); throw; }
			std::ifstream Stream(Output / Name / "Manifest.json"); nlohmann::json Document; Stream >> Document;
			Require(Document.at("Complete").get<bool>(), "probe byte qualification requires every diagnostic stage");
			std::map<std::string, std::vector<std::uint8_t>> Data;
			Hashes Result;
			for (const auto &Part : Document.at("Parts")) {
				const auto File = Part.at("File").get<std::string>();
				std::ifstream Input(Output / Name / File, std::ios::binary);
				Require(Input.good(), "probe raw part missing");
				auto &Bytes = Data[File]; Bytes.assign(std::istreambuf_iterator<char>(Input), {});
				Require(Bytes.size() == Part.at("Bytes").get<std::size_t>() && AssetContentId::Hash(Bytes).ToString() == Part.at("Sha256").get<std::string>(),
					"probe raw file differs from its recorded byte/hash identity");
				if (File.find("-Array") != std::string::npos) Result[File] = Part.at("Sha256").get<std::string>();
			}
			Require(Data.at("ProbeRecordsDevice.bin") == Data.at("ProbeRecordsCommittedCpu.bin"), "device probe records differ from committed CPU data");
			Require(Document.at("ProbeArrays").at("CurrentCount").get<unsigned>() == Expected &&
				Document.at("ProbeArrays").at("CommittedCount").get<unsigned>() == Expected,
				"captured probe records do not match the expected admitted count");
			unsigned CopiedSlots = 0;
			for (const auto &Slot : Document.at("ProbeArrays").at("Slots")) {
				if (Slot.at("CopiedSource").is_null()) continue;
				++CopiedSlots;
				const auto Index = Slot.at("Index").get<unsigned>(); const auto Prefix = "Probe" + std::to_string(Index);
				for (unsigned Kind = 0; Kind < 2; ++Kind) for (unsigned Mip = 0; Mip < (Kind ? 7u : 1u); ++Mip)
					for (unsigned Face = 0; Face < 6; ++Face) {
						const std::string Type = Kind ? "Reflections" : "Irradiance";
						const auto Live = Prefix + "-" + Type + "-L" + std::to_string(Face) + "-M" + std::to_string(Mip) + ".bin";
						const auto Array = Prefix + "-Array" + Type + "-L" + std::to_string(Index * 6 + Face) + "-M" + std::to_string(Mip) + ".bin";
						Require(Data.at(Live) == Data.at(Array), "live source differs from actual copied array face/mip");
						bool NonzeroRgb = false;
						for (std::size_t Pixel = 0; Pixel < Data.at(Live).size(); Pixel += 8)
							for (unsigned Channel = 0; Channel < 3; ++Channel) {
								std::uint16_t Bits; std::memcpy(&Bits, Data.at(Live).data() + Pixel + Channel * 2, 2);
								NonzeroRgb |= (Bits & 0x7fff) != 0;
							}
						Require(NonzeroRgb, "probe source RGB unexpectedly all zero");
					}
			}
			Require(CopiedSlots == Expected && Result.size() == std::size_t(Expected) * 48,
				"probe copy qualification did not enumerate every expected array face/mip");
			return Result;
		}
		void RetireSubmitted(std::vector<RenderReflectionProbeState> Wanted) {
			RenderPublication Publication; Publication.Id = NextId++; Publication.BaseId = PreviousId;
			Publication.Frame.ViewportWidth = Publication.Frame.ViewportHeight = 64;
			Publication.Frame.Environment.ReflectionProbes = std::make_shared<const std::vector<RenderReflectionProbeState>>(std::move(Wanted));
			(void)Projection.Apply(Publication);
			auto *Commands = SDL_AcquireGPUCommandBuffer(Gpu); Require(Commands != nullptr, SDL_GetError());
			SDL_GPUFence *Fence = nullptr;
			try {
				SDLFrameContext Frame(Projection, Meshes, Skin, Shadows, ShadowRevisions);
				Frame.Commands = Commands; Frame.TextureResources = &Textures; Frame.Metrics = &Metrics;
				Frame.Width = Frame.Height = 64; Frame.EffectsQuality.Reflections = true;
				(void)Probes.Prepare(Frame, true);
				Fence = SDL_SubmitGPUCommandBufferAndAcquireFence(std::exchange(Commands, nullptr));
				Require(Fence != nullptr, SDL_GetError()); Probes.OnFrameSubmitted();
				Probes.Destroy(); // release owned cubes/arrays/diagnostic buffers while submitted work may still be pending
				const bool Done = SDL_WaitForGPUFences(Gpu, true, &Fence, 1);
				SDL_ReleaseGPUFence(Gpu, std::exchange(Fence, nullptr)); Require(Done, SDL_GetError());
			} catch (...) { if (Commands) SDL_CancelGPUCommandBuffer(Commands); if (Fence) SDL_ReleaseGPUFence(Gpu, Fence); Probes.OnFrameAborted(); throw; }
		}
	  private:
		SDL_GPUDevice *Gpu;
		std::filesystem::path Output;
		SDLRendererMetrics Metrics;
		SDLTextureCache Textures;
		SDLMeshCache Meshes;
		SDLSkinPaletteCache Skin;
		SDLDirectionalShadowCache Shadows;
		std::unordered_map<ObjectId, std::uint64_t> ShadowRevisions;
		RenderProjection Projection;
		SDLReflectionProbes Probes;
		RenderPublicationId NextId = 1, PreviousId = 0;
	};

	void CheckProbeArrayCopies() {
		Require(SDLIblDeviceCapture::Enabled(), "probe-array qualification requires an explicit fresh device capture directory");
		const auto Root = SDLIblDeviceCapture::Directory() / "ProbeArrayCopy";
		Require(!std::filesystem::exists(Root), "probe-array qualification refuses existing output");
		for (unsigned Cold = 0; Cold < 4; ++Cold) {
			const std::unique_ptr<SDL_GPUDevice, decltype(&SDL_DestroyGPUDevice)> Gpu(
				SDL_CreateGPUDevice(SHADER_FORMATS, false, nullptr), SDL_DestroyGPUDevice);
			Require(Gpu != nullptr, SDL_GetError());
			ProbeArrayCopyFixture Fixture(Gpu.get(), Root / ("Cold" + std::to_string(Cold)));
			RenderPublication Initial{.FullResync = true};
			for (unsigned Source = 0; Source < 3; ++Source) for (unsigned Face = 0; Face < 6; ++Face)
				Initial.TextureCreates.push_back({{1000u + Source * 6u + Face, 1}, 1, 256, 256,
					RenderTextureFormat::Rgba32Float, ProbeArrayCopyFixture::Pixels(Source, Face, 1)});
			const auto P0 = ProbeArrayCopyFixture::Probe(0, 0), P1 = ProbeArrayCopyFixture::Probe(1, 1), P2 = ProbeArrayCopyFixture::Probe(2, 2);
			const auto Preserve = [](const auto &Before, const auto &After, const std::string &Excluded = "") {
				for (const auto &[Role, Hash] : Before) if (Excluded.empty() || !Role.starts_with(Excluded))
					Require(After.contains(Role) && After.at(Role) == Hash, "new probe copy changed a prior unaffected array slot");
			};
			const auto One = Fixture.Step("One", {P0}, 1, std::move(Initial));
			const auto Two = Fixture.Step("Two", {P0, P1}, 2); Preserve(One, Two);
			const auto Three = Fixture.Step("Three", {P0, P1, P2}, 3); Preserve(Two, Three);
			const auto Warm = Fixture.Step("Warm", {P0, P1, P2}, 3); Require(Warm == Three, "warm probe arrays changed");
			auto NewP0 = ProbeArrayCopyFixture::Probe(0, 0, 2);
			RenderPublication Changed;
			for (unsigned Face = 0; Face < 6; ++Face) Changed.TextureUpdates.push_back({{1000u + Face, 1}, 2, 0, 0, 256, 256,
				ProbeArrayCopyFixture::Pixels(0, Face, 2)});
			const auto Replaced = Fixture.Step("Replaced", {NewP0, P1, P2}, 3, std::move(Changed));
			Preserve(Warm, Replaced, "Probe0-"); Require(Replaced != Warm, "source replacement did not change array contents");
			const auto P3 = ProbeArrayCopyFixture::Probe(3, 1);
			const auto Four = Fixture.Step("Four", {NewP0, P1, P2, P3}, 4); Preserve(Replaced, Four);
			const auto Removed = Fixture.Step("Removed", {NewP0, P2, P3}, 3); Preserve(Four, Removed, "Probe1-");
			const auto P4 = ProbeArrayCopyFixture::Probe(4, 2);
			const auto Reused = Fixture.Step("Reused", {NewP0, P2, P3, P4}, 4); Preserve(Removed, Reused);
			Require(Fixture.Step("Off", {NewP0, P2, P3, P4}, 0, {}, false).empty(), "reflection Off retained sampled array slots");
			(void)Fixture.Step("RestoreOne", {NewP0}, 1);
			(void)Fixture.Step("RestoreTwo", {NewP0, P1}, 2);
			(void)Fixture.Step("RestoreThree", {NewP0, P1, P2}, 3);
			Fixture.RetireSubmitted({NewP0, P1, P2, P3});
		}
		std::cout << "[Renderer:ProbeArrayCopy] four cold owners, source/array equality, prior slots, warm, replacement, reuse, Off and submitted retirement passed\n";
	}

	void CheckGpuResources() {
		const std::unique_ptr<SDL_GPUDevice, decltype(&SDL_DestroyGPUDevice)> Gpu(
			SDL_CreateGPUDevice(SHADER_FORMATS, false, nullptr), SDL_DestroyGPUDevice);
		Require(Gpu != nullptr, SDL_GetError());
		CacheFixture Fixture(Gpu.get());
		RenderPublication Initial{.FullResync = true};
		auto Sky = PublishSky(Initial, 0);
		Fixture.Cache.ApplyPublication(Initial);
		const auto First = Fixture.Lighting.Prepare(Sky, Fixture.Cache, &Fixture.Metrics);
		Require(First.Enabled && First.ReflectionMaxLod == 6.0f && Fixture.Metrics.IblBuilds == 1,
			"first valid Sky builds a complete IBL set");
		const auto CheckSharp = [&](const SDLImageBasedLightingBindings &Bindings, std::size_t Channel) {
			const auto Pixel = ReadTexel(Gpu.get(), Bindings.Reflections.texture, 4, 0, 20, 20);
			Require(Pixel[static_cast<glm::length_t>(Channel)] > 0.85f, "sharp +Z reflection keeps the expected highlight orientation");
		};
		CheckSharp(First, 0);
		const auto Flipped = ReadTexel(Gpu.get(), First.Reflections.texture, 4, 0, 20, 44);
		Require(Flipped.r < 0.05f, "cubemap source and output keep top-left texture rows");
		const auto Gray = ReadTexel(Gpu.get(), First.Reflections.texture, 5, 0, 32, 32);
		Require(std::abs(Gray.b - 0.21586f) < 0.01f && Gray.r < 0.01f, "mirror reflection samples decoded linear radiance");
		const auto Rough = ReadTexel(Gpu.get(), First.Reflections.texture, 4, 6, 0, 0);
		Require(Rough.r > 0.03f && Rough.r < 0.75f, "roughness prefilter broadens the bright spot");
		const auto Positive = ReadTexel(Gpu.get(), First.Irradiance.texture, 4, 0, 8, 8);
		const auto Negative = ReadTexel(Gpu.get(), First.Irradiance.texture, 5, 0, 8, 8);
		Require(Positive.r > Negative.r + 0.12f, "diffuse irradiance responds to hemisphere orientation");
		const auto Brdf = ReadTexel(Gpu.get(), First.BrdfLut.texture, 0, 0, 63, 63);
		Require(std::abs((Brdf.r + Brdf.g) - (1.0f - std::log(2.0f))) < 0.08f,
			"GPU split sum agrees with rough normal-view white-furnace reference");
		const auto Again = Fixture.Lighting.Prepare(Sky, Fixture.Cache, &Fixture.Metrics);
		Require(Again.Reflections.texture == First.Reflections.texture && Fixture.Metrics.IblCacheHits == 1 &&
			Fixture.Metrics.IblBuilds == 1 && Fixture.Metrics.IblLastPrepareNanoseconds == 0,
			"unchanged Sky reuses GPU resources without preprocessing");
		RenderPublication Reimport;
		++Sky.Faces[4].ContentRevision;
		Reimport.TextureUpdates.push_back({Sky.Faces[4].Texture, 2, 0, 0, FACE_SIZE, FACE_SIZE, FacePixels(4, 1)});
		Fixture.Cache.ApplyPublication(Reimport);
		const auto Updated = Fixture.Lighting.Prepare(Sky, Fixture.Cache, &Fixture.Metrics);
		Require(Updated.Enabled && Updated.BrdfLut.texture == First.BrdfLut.texture && Fixture.Metrics.IblBuilds == 2 &&
			Fixture.Metrics.IblPreprocessPasses == 109, "new Sky texels rebuild lighting but reuse the device BRDF lookup");
		CheckSharp(Updated, 1);
		RenderPublication Reconstruction{.FullResync = true};
		const auto ReusedIds = PublishSky(Reconstruction, 2, 2);
		Fixture.Cache.ApplyPublication(Reconstruction);
		const auto Rebuilt = Fixture.Lighting.Prepare(ReusedIds, Fixture.Cache, &Fixture.Metrics);
		Require(Rebuilt.Enabled && Fixture.Metrics.IblBuilds == 3, "full residency resync invalidates even an identical logical key");
		CheckSharp(Rebuilt, 2);
		const auto Fallback = Fixture.Lighting.Prepare(std::nullopt, Fixture.Cache, &Fixture.Metrics);
		Require(!Fallback.Enabled && Fallback.Irradiance.texture && Fallback.Reflections.texture && Fallback.BrdfLut.texture,
			"absent Sky disables IBL and supplies valid fallback bindings");
		Fixture.Lighting.Destroy();
		SDLImageBasedLighting Recreated(Gpu.get());
		const auto AfterRestart = Recreated.Prepare(ReusedIds, Fixture.Cache, &Fixture.Metrics);
		Require(AfterRestart.Enabled && Fixture.Metrics.IblBuilds == 4, "renderer-owned IBL resources can be recreated from residency");
		CheckSharp(AfterRestart, 2);
		CheckLargestSource(Gpu.get(), Fixture, Recreated);
		if (SDL_GPUTextureSupportsFormat(Gpu.get(), SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT,
			SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
			RenderPublication HdrPublication{.FullResync = true};
			RenderSkyState HdrSky{.FaceDimension = FACE_SIZE};
			for (std::size_t Face = 0; Face < 6; ++Face) {
				const RenderTextureIdentity Identity{Face + 500, 1};
				HdrPublication.TextureCreates.push_back({Identity, 1, FACE_SIZE, FACE_SIZE,
					RenderTextureFormat::Rgba32Float, HdrFacePixels(10000.0f)});
				HdrSky.Faces[Face] = {Identity, 1};
			}
			Fixture.Cache.ApplyPublication(HdrPublication);
			const auto HdrLighting = Recreated.Prepare(HdrSky, Fixture.Cache, &Fixture.Metrics);
			Require(HdrLighting.Enabled, "HDR faces prepare image-based lighting");
			for (std::uint32_t Level = 0; Level <= 6; ++Level) {
				const auto Texel = ReadTexel(Gpu.get(), HdrLighting.Reflections.texture, 4, Level,
					std::max(0u, (64u >> Level) / 2), std::max(0u, (64u >> Level) / 2));
				Require(std::isfinite(Texel.r) && std::isfinite(Texel.g) && std::isfinite(Texel.b) &&
					std::abs(Texel.r - 10000.0f) < 25.0f && std::abs(Texel.g - 5000.0f) < 15.0f,
					"HDR reflection mip retains finite linear radiance above SDR white");
			}
			const auto HdrDiffuse = ReadTexel(Gpu.get(), HdrLighting.Irradiance.texture, 4, 0, 8, 8);
			Require(std::isfinite(HdrDiffuse.r) && std::abs(HdrDiffuse.r - 10000.0f) < 25.0f,
				"HDR diffuse irradiance remains finite at high radiance");
			RenderPublication ExtremePublication{.FullResync = true};
			RenderSkyState ExtremeSky{.FaceDimension = FACE_SIZE};
			for (std::size_t Face = 0; Face < 6; ++Face) {
				const RenderTextureIdentity Identity{Face + 550, 1};
				ExtremePublication.TextureCreates.push_back({Identity, 1, FACE_SIZE, FACE_SIZE,
					RenderTextureFormat::Rgba32Float, HdrFacePixels(1.0e20f)});
				ExtremeSky.Faces[Face] = {Identity, 1};
			}
			Fixture.Cache.ApplyPublication(ExtremePublication);
			const auto ExtremeLighting = Recreated.Prepare(ExtremeSky, Fixture.Cache, &Fixture.Metrics);
			Require(ExtremeLighting.Enabled, "finite float32 radiance above half-float range prepares IBL");
			for (std::uint32_t Level = 0; Level <= 6; ++Level) {
				const auto Texel = ReadTexel(Gpu.get(), ExtremeLighting.Reflections.texture, 4, Level,
					std::max(0u, (64u >> Level) / 2), std::max(0u, (64u >> Level) / 2));
				Require(std::isfinite(Texel.r) && std::isfinite(Texel.g) && std::isfinite(Texel.b) &&
					std::abs(Texel.r - 65504.0f) < 64.0f && std::abs(Texel.g - 65504.0f) < 64.0f,
					"extreme canonical radiance clamps before every half-float reflection level");
			}
			const auto ExtremeDiffuse = ReadTexel(Gpu.get(), ExtremeLighting.Irradiance.texture, 4, 0, 8, 8);
			Require(std::isfinite(ExtremeDiffuse.r) && std::abs(ExtremeDiffuse.r - 65504.0f) < 64.0f,
				"extreme canonical radiance clamps before half-float diffuse convolution");
		}
		{
			constexpr std::uint32_t Dimension = 1024;
			auto Pixels = std::make_shared<const std::vector<std::uint8_t>>(
				static_cast<std::size_t>(Dimension) * Dimension * 4, 128);
			RenderPublication LargeTextures{.FullResync = true};
			for (std::uint64_t Index = 0; Index < 5; ++Index)
				LargeTextures.TextureCreates.push_back({{600 + Index, 1}, 1, Dimension, Dimension,
					RenderTextureFormat::Rgba8Unorm, Pixels});
			Fixture.Cache.ApplyPublication(LargeTextures);
			Require(Fixture.Cache.GetBaseUploadStagingBytes() <= 16ull * 1024 * 1024 &&
				Fixture.Cache.GetBaseUploadStagingEvictions() > 0,
				"completed bulk upload trims long-lived base staging to the residency budget");
			auto *Resident = Fixture.Cache.Find({600, 1});
			RenderPublication ReimportTexture;
			ReimportTexture.TextureUpdates.push_back({{600, 1}, 2, 0, 0, Dimension, Dimension, Pixels});
			Fixture.Cache.ApplyPublication(ReimportTexture);
			Require(Resident && Fixture.Cache.Find({600, 1}) == Resident &&
				Fixture.Cache.GetBaseUploadStagingBytes() <= 16ull * 1024 * 1024,
				"evicted upload staging is rebuilt without evicting the resident GPU texture");
		}
		if (SDL_GPUTextureSupportsFormat(Gpu.get(), SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB,
			SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
			{
				CacheFixture Generated(Gpu.get());
				constexpr RenderTextureIdentity TerrainColor{950, 1}, GridColor{951, 1}, HiddenColor{952, 1};
				RenderPublication GeneratedPublication{.FullResync = true};
				const auto Pixels = std::make_shared<const std::vector<std::uint8_t>>(4 * 4 * 4, 128);
				for (const auto Texture : {TerrainColor, GridColor, HiddenColor})
					GeneratedPublication.TextureCreates.push_back({Texture, 1, 4, 4,
						RenderTextureFormat::Rgba8Unorm, Pixels});
				RenderMaterialState TerrainMaterial;
				TerrainMaterial.ShadingModel = RenderShadingModel::MetallicRoughness;
				TerrainMaterial.BaseColorTexture = TerrainColor;
				auto TerrainDraws = std::make_shared<RenderTerrainDraws>();
				TerrainDraws->push_back({.Material = TerrainMaterial});
				GeneratedPublication.TerrainDraws = TerrainDraws;
				auto GridDraws = std::make_shared<RenderTerrainDraws>();
				auto GridMaterial = TerrainMaterial;
				GridMaterial.BaseColorTexture = GridColor;
				auto Ranges = std::make_shared<std::vector<RenderPrimitiveMaterialState>>();
				Ranges->push_back({0, 3, GridMaterial});
				GridDraws->push_back({.Primitives = Ranges});
				auto HiddenMaterial = TerrainMaterial;
				HiddenMaterial.BaseColorTexture = HiddenColor;
				GridDraws->push_back({.Material = HiddenMaterial, .Visible = false});
				GeneratedPublication.BlockGridDraws = GridDraws;
				Generated.Cache.ApplyPublication(GeneratedPublication);
				Require(Generated.Cache.FindMaterialTexture(TerrainColor, true).NativeSrgb &&
					Generated.Cache.FindMaterialTexture(GridColor, true).NativeSrgb &&
					!Generated.Cache.FindMaterialTexture(HiddenColor, true).NativeSrgb,
					"generated visible draw materials receive native color views in their first publication");
			}
			constexpr std::uint32_t SourceDimension = 256;
			constexpr std::uint64_t SourceBytes = SourceDimension * SourceDimension * 4ull;
			constexpr RenderTextureIdentity FirstSource{900, 1}, LateSource{932, 1};
			CacheFixture SourcePressure(Gpu.get(), 128ull * 1024 * 1024, 32 * SourceBytes);
			RenderPublication BulkSources{.FullResync = true};
			for (std::uint64_t Index = 0; Index < 33; ++Index)
				BulkSources.TextureCreates.push_back({{900 + Index, 1}, 1, SourceDimension, SourceDimension,
					RenderTextureFormat::Rgba8Unorm,
					std::make_shared<const std::vector<std::uint8_t>>(SourceBytes, static_cast<std::uint8_t>(Index))});
			SourcePressure.Cache.ApplyPublication(BulkSources);
			Require(SourcePressure.Cache.GetMaterialSourceBytes() == SourcePressure.Cache.GetMaterialSourceBudget() &&
				SourcePressure.Cache.GetMaterialSourceRehydrates() == 0,
				"thirty-three full images initially retain exactly thirty-two sources under the scaled source budget");
			auto *LateBase = SourcePressure.Cache.Find(LateSource);
			Require(SourcePressure.Cache.FindMaterialTexture(LateSource, true).Texture == LateBase,
				"late material demand samples its resident base until source promotion and mip upload");
			SourcePressure.Cache.ApplyPublication(RenderPublication{});
			const auto LateView = SourcePressure.Cache.FindMaterialTexture(LateSource, true);
			Require(LateView.Texture != LateBase && LateView.NativeSrgb && LateView.HasMipmaps &&
				SourcePressure.Cache.GetMaterialSourceEvictions() == 1 &&
				SourcePressure.Cache.GetMaterialSourceRehydrates() == 1 &&
				SourcePressure.Cache.GetMaterialSourceBytes() == SourcePressure.Cache.GetMaterialSourceBudget(),
				"late visible image displaces an undemanded source and gains a bounded native mip view");
			BulkSources.TextureCreates.clear(); // The evicted first backing now expires.
			const auto RehydratesBeforePartial = SourcePressure.Cache.GetMaterialSourceRehydrates();
			RenderPublication PartialSource;
			PartialSource.TextureUpdates.push_back({FirstSource, 2, 0, 0, 1, 1,
				std::make_shared<const std::vector<std::uint8_t>>(
					std::initializer_list<std::uint8_t>{0, 0, 255, 255})});
			SourcePressure.Cache.ApplyPublication(PartialSource);
			Require(SourcePressure.Cache.FindMaterialTexture(FirstSource, true).Texture ==
				SourcePressure.Cache.Find(FirstSource) &&
				SourcePressure.Cache.GetMaterialSourceRehydrates() == RehydratesBeforePartial,
				"partial update never reconstructs a new revision from expired old source bytes");
			RenderPublication FullSource;
			FullSource.TextureUpdates.push_back({FirstSource, 3, 0, 0, SourceDimension, SourceDimension,
				std::make_shared<const std::vector<std::uint8_t>>(SourceBytes, 192)});
			SourcePressure.Cache.ApplyPublication(FullSource);
			(void)SourcePressure.Cache.FindMaterialTexture(FirstSource, true);
			SourcePressure.Cache.ApplyPublication(RenderPublication{});
			Require(SourcePressure.Cache.FindMaterialTexture(FirstSource, true).Texture !=
				SourcePressure.Cache.Find(FirstSource) &&
				SourcePressure.Cache.GetMaterialSourceBytes() <= SourcePressure.Cache.GetMaterialSourceBudget(),
				"complete source replacement restores mips after an unrehydratable partial update");
			CacheFixture PartialPressure(Gpu.get(), 128ull * 1024 * 1024, SourceBytes);
			constexpr RenderTextureIdentity PartialA{940, 1}, PartialB{941, 1};
			RenderPublication RetainedBacking{.FullResync = true};
			RetainedBacking.TextureCreates.push_back({PartialA, 1, SourceDimension, SourceDimension,
				RenderTextureFormat::Rgba8Unorm,
				std::make_shared<const std::vector<std::uint8_t>>(SourceBytes, 64)});
			RetainedBacking.TextureCreates.push_back({PartialB, 1, SourceDimension, SourceDimension,
				RenderTextureFormat::Rgba8Unorm,
				std::make_shared<const std::vector<std::uint8_t>>(SourceBytes, 128)});
			PartialPressure.Cache.ApplyPublication(RetainedBacking);
			(void)PartialPressure.Cache.FindMaterialTexture(PartialB, true);
			PartialPressure.Cache.ApplyPublication(RenderPublication{});
			PartialPressure.Cache.ApplyPublication(RenderPublication{});
			RenderPublication PatchRetained;
			PatchRetained.TextureUpdates.push_back({PartialA, 2, 0, 0, 1, 1,
				std::make_shared<const std::vector<std::uint8_t>>(
					std::initializer_list<std::uint8_t>{255, 0, 0, 255})});
			PartialPressure.Cache.ApplyPublication(PatchRetained);
			(void)PartialPressure.Cache.FindMaterialTexture(PartialA, true);
			PartialPressure.Cache.ApplyPublication(RenderPublication{});
			Require(PartialPressure.Cache.FindMaterialTexture(PartialA, true).Texture !=
				PartialPressure.Cache.Find(PartialA) &&
				PartialPressure.Cache.GetMaterialSourceRehydrates() >= 2 &&
				PartialPressure.Cache.GetMaterialSourceBytes() <= PartialPressure.Cache.GetMaterialSourceBudget(),
				"partial update rebuilds from a live exact-revision backing without crossing the source budget");
			RenderPublication SourceResync{.FullResync = true};
			SourceResync.TextureCreates.push_back({{942, 1}, 1, SourceDimension, SourceDimension,
				RenderTextureFormat::Rgba8Unorm,
				std::make_shared<const std::vector<std::uint8_t>>(SourceBytes, 192)});
			PartialPressure.Cache.ApplyPublication(SourceResync);
			Require(!PartialPressure.Cache.Find(PartialA) && !PartialPressure.Cache.Find(PartialB) &&
				PartialPressure.Cache.GetMaterialSourceBytes() == SourceBytes,
				"full resync releases old source handles and resets exact source byte accounting");
			constexpr std::uint32_t Dimension = 256;
			constexpr RenderTextureIdentity A{700, 1}, B{701, 1};
			CacheFixture Pressure(Gpu.get(), 400000);
			auto Pixels = std::make_shared<const std::vector<std::uint8_t>>(
				static_cast<std::size_t>(Dimension) * Dimension * 4, 255);
			RenderPublication Sources{.FullResync = true};
			Sources.TextureCreates.push_back({A, 1, Dimension, Dimension, RenderTextureFormat::Rgba8Unorm, Pixels});
			Sources.TextureCreates.push_back({B, 1, Dimension, Dimension, RenderTextureFormat::Rgba8Unorm, Pixels});
			Pressure.Cache.ApplyPublication(Sources);
			auto *BaseA = Pressure.Cache.Find(A);
			Require(Pressure.Cache.FindMaterialTexture(A, true).Texture == BaseA,
				"first material demand uses the resident base texture until upload admission");
			(void)Pressure.Cache.FindMaterialTexture(B, true);
			Pressure.Cache.ApplyPublication(RenderPublication{});
			const auto FirstView = Pressure.Cache.FindMaterialTexture(A, true);
			Require(FirstView.Texture != BaseA && FirstView.NativeSrgb && FirstView.HasMipmaps,
				"first demanded color view gains native sRGB mips");
			(void)Pressure.Cache.FindMaterialTexture(B, true);
			Pressure.Cache.ApplyPublication(RenderPublication{});
			(void)Pressure.Cache.FindMaterialTexture(B, true);
			Pressure.Cache.ApplyPublication(RenderPublication{});
			const auto Evicted = Pressure.Cache.FindMaterialTexture(A, true);
			const auto SecondView = Pressure.Cache.FindMaterialTexture(B, true);
			Require(Evicted.Texture == BaseA && !Evicted.NativeSrgb && SecondView.Texture != Pressure.Cache.Find(B) &&
				SecondView.NativeSrgb && Pressure.Cache.GetMaterialViewEvictions() >= 1 &&
				Pressure.Cache.GetMaterialViewBytes() <= Pressure.Cache.GetMaterialViewBudget(),
				"cold view eviction preserves a defined base fallback and admits recent demand");
			CacheFixture Scheduled(Gpu.get());
			RenderPublication QueueSources{.FullResync = true};
			auto SmallPixels = std::make_shared<const std::vector<std::uint8_t>>(4 * 4 * 4, 192);
			for (std::uint64_t Index = 0; Index < 34; ++Index)
				QueueSources.TextureCreates.push_back({{800 + Index, 1}, 1, 4, 4,
					RenderTextureFormat::Rgba8Unorm, SmallPixels});
			Scheduled.Cache.ApplyPublication(QueueSources);
			for (std::uint64_t Index = 0; Index < 34; ++Index)
				(void)Scheduled.Cache.FindMaterialTexture({800 + Index, 1}, true);
			Scheduled.Cache.ApplyPublication(RenderPublication{});
			Require(Scheduled.Cache.GetDeferredMaterialViewUploads() == 2,
				"one publication admits at most 32 material mip views");
			Scheduled.Cache.ApplyPublication(RenderPublication{});
			for (std::uint64_t Index = 0; Index < 34; ++Index)
				Require(Scheduled.Cache.FindMaterialTexture({800 + Index, 1}, true).NativeSrgb,
					"deferred material views finish on a later publication without losing their base images");
		}
		std::cout << "[Render:IBLGpu] " << SDL_GetGPUDeviceDriver(Gpu.get()) << " rough red=" << Rough.r
			<< " diffuse red=" << Positive.r << '/' << Negative.r << " BRDF=" << Brdf.r + Brdf.g << '\n';
	}

	std::shared_ptr<RenderPublication> WorldChart(RenderPublicationId Id, bool WithSky) {
		auto Publication = std::make_shared<RenderPublication>();
		Publication->Id = Id;
		Publication->FullResync = true;
		Publication->Frame.ViewportWidth = VIEWPORT_SIZE;
		Publication->Frame.ViewportHeight = VIEWPORT_SIZE;
		auto &Camera = Publication->Frame.Camera;
		Camera.VerticalFieldOfView = 45.0f;
		Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(45.0f), 1.0f, Camera.NearPlane, Camera.FarPlane);
		Camera.ViewProjectionMatrix = Camera.ProjectionMatrix;
		auto &Environment = Publication->Frame.Environment;
		Environment.EnvironmentColor = glm::vec3(0.0f);
		Environment.AmbientColor = glm::vec3(0.0f);
		Environment.SunIntensity = 0.0f;
		if (WithSky) Environment.Sky = PublishSky(*Publication, 0);
		for (std::uint32_t Index = 0; Index < 3; ++Index) {
			RenderItem Item;
			Item.Object = {Index + 1u, 1};
			Item.CastShadow = false;
			Item.ModelMatrix = glm::translate(glm::mat4(1.0f), {0.95f * (static_cast<float>(Index) - 1.0f), 0.0f, -4.0f});
			Item.ModelMatrix = glm::scale(Item.ModelMatrix, {0.65f, 1.2f, 0.15f});
			Item.InverseModelMatrix = glm::inverse(Item.ModelMatrix);
			RenderMaterialState Material;
			Material.ShadingModel = RenderShadingModel::MetallicRoughness;
			Material.Metallic = Index < 2 ? 1.0f : 0.0f;
			Material.Roughness = Index == 0 ? 0.05f : 1.0f;
			Publication->Creates.push_back({.Item = Item, .Material = Material});
		}
		return Publication;
	}

	void CheckRadianceFailureRetry() {
		const auto Publication = WorldChart(1, false);
		Publication->Frame.Environment.AmbientColor = {.2f, .3f, .4f};
		EditorViewportRenderer Reference(VIEWPORT_SIZE, VIEWPORT_SIZE);
		const auto ExpectedHdr = Reference.CaptureRadiance(Publication);
		const auto BgraView = Reference.CaptureBgra(Publication);
		const std::vector<std::uint8_t> ExpectedBgra(BgraView.BgraPixels.begin(), BgraView.BgraPixels.end());
		Require(std::ranges::all_of(ExpectedHdr.RgbaPixels, [](float Value) { return std::isfinite(Value); }) &&
			std::ranges::any_of(ExpectedHdr.RgbaPixels, [](float Value) { return Value > 0.f; }) &&
			std::ranges::any_of(ExpectedHdr.DepthPixels, [](float Value) { return Value < 1.f; }),
			"radiance retry reference requires finite color and actual visible geometry depth");
		EditorViewportRenderer Viewport(VIEWPORT_SIZE, VIEWPORT_SIZE);
		for (std::uint32_t Stage = 1; Stage <= 5; ++Stage) {
			const auto Before = Viewport.GetReadbackMetrics();
			EditorViewportRendererTestAccess::InjectRadianceFailure(Viewport, Stage);
			bool Failed = false;
			try { (void)Viewport.CaptureRadiance(Publication); }
			catch (const std::runtime_error &Error) {
				Failed = std::string_view(Error.what()).find("[Renderer:Radiance] injected setup failure") != std::string_view::npos;
			}
			Require(Failed, "radiance failure injection was not observed at the requested stage");
			const auto AfterFailure = Viewport.GetReadbackMetrics();
			Require(AfterFailure.SynchronousWaits == Before.SynchronousWaits + 1 &&
				AfterFailure.ColorDownloadBytes == Before.ColorDownloadBytes,
				"failed explicit HDR capture must retire its own scene once without an SDR download");
			const auto Retry = Viewport.CaptureRadiance(Publication);
			Require(Retry.RgbaPixels == ExpectedHdr.RgbaPixels && Retry.DepthPixels == ExpectedHdr.DepthPixels,
				"HDR/depth retry after a transient failure differs from a fresh renderer");
			const auto AfterRetry = Viewport.GetReadbackMetrics();
			Require(AfterRetry.SynchronousWaits == Before.SynchronousWaits + 2 &&
				AfterRetry.ColorDownloadBytes == Before.ColorDownloadBytes,
				"successful HDR retry must use one explicit wait and no SDR download");
			const auto Bgra = Viewport.CaptureBgra(Publication);
			Require(std::ranges::equal(Bgra.BgraPixels, ExpectedBgra),
				"BGRA capture after failed HDR capture must recover without renderer recreation");
			Require(Viewport.GetReadbackMetrics().SynchronousWaits == Before.SynchronousWaits + 3 &&
				!Viewport.GetPresentationReadiness().RequiresFullResync,
				"explicit failure cleanup must preserve publication currentness and honest wait counters");
		}
		std::cout << "[Renderer:Radiance] allocation/acquire/copy/submit/map failure, fenced retirement, HDR/depth and BGRA retries passed\n";
	}

	void CheckWorldChart() {
		EditorViewportRenderer Viewport(VIEWPORT_SIZE, VIEWPORT_SIZE);
		const auto Dark = Viewport.Capture(WorldChart(1, false));
		const auto Lit = Viewport.Capture(WorldChart(2, true));
		const auto RedAt = [](const EditorViewportFrame &Image, std::size_t X) {
			return Image.RgbPixels.at((VIEWPORT_SIZE / 2 * VIEWPORT_SIZE + X) * 3);
		};
		const auto Smooth = RedAt(Lit, 27);
		const auto Rough = RedAt(Lit, 64);
		const auto Dielectric = RedAt(Lit, 101);
		Require(RedAt(Dark, 27) <= 1 && RedAt(Dark, 64) <= 1 && RedAt(Dark, 101) <= 1,
			"metallic and dielectric probes stay dark without any light source");
		Require(Smooth > Rough + 20 && Rough > 8 && Dielectric > 12,
			"world shading distinguishes smooth metal, rough metal and diffuse dielectric without a sun or authored ambient");
		std::cout << "[Render:IBLGpu] World chart red channels smooth=" << static_cast<int>(Smooth)
			<< " rough=" << static_cast<int>(Rough) << " dielectric=" << static_cast<int>(Dielectric) << '\n';
	}
}

int main(int Argc, char **Argv) try {
#ifdef _WIN32
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
	VideoGuard Video;
	if (Argc == 2 && std::string_view(Argv[1]) == "--radiance-failure-only") {
		CheckRadianceFailureRetry();
		return 0;
	}
	if (Argc == 2 && std::string_view(Argv[1]) == "--probe-array-copy-only") {
		CheckProbeArrayCopies();
		return 0;
	}
	if (Argc == 2 && std::string_view(Argv[1]) == "--device-capture-only") {
		CheckDeviceCapture();
		return 0;
	}
	if (Argc == 2 && std::string_view(Argv[1]) == "--palette-pressure-only") {
		const std::unique_ptr<SDL_GPUDevice, decltype(&SDL_DestroyGPUDevice)> Gpu(
			SDL_CreateGPUDevice(SHADER_FORMATS, false, nullptr), SDL_DestroyGPUDevice);
		Require(Gpu != nullptr, SDL_GetError());
		CheckStalePalettePressure(Gpu.get());
		return 0;
	}
	CheckGpuResources();
	CheckWorldChart();
	return 0;
} catch (const std::exception &Error) {
	std::cerr << "[Render:IBLGpu] " << Error.what() << '\n';
	return 1;
}
