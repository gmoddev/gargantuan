// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#include "render/sdl/SDLIblDeviceCapture.hpp"
#include "gargantuan/assets/AssetTypes.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <atomic>
#include <bit>
#include <charconv>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace gargantuan {
	namespace {
		constexpr std::uint32_t PerCaptureLimit = 16u * 1024 * 1024;
		constexpr std::uint64_t ProcessLimit = 64ull * 1024 * 1024;
		std::atomic<std::uint64_t> StagingBytes{0};
		std::uint32_t Align(std::uint32_t Value, std::uint32_t Alignment) {
			return (Value + Alignment - 1) / Alignment * Alignment;
		}
		std::uint32_t TexelBytes(SDL_GPUTextureFormat Format) {
			if (Format == SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT) return 8;
			if (Format == SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT) return 16;
			if (Format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM) return 4;
			throw std::runtime_error("[Renderer:IblDevice] Unsupported diagnostic format");
		}
		void Save(const std::filesystem::path &Path, std::span<const std::uint8_t> Bytes) {
			std::ofstream Stream(Path, std::ios::binary);
			Stream.write(reinterpret_cast<const char *>(Bytes.data()), static_cast<std::streamsize>(Bytes.size()));
			if (!Stream) throw std::runtime_error("[Renderer:IblDevice] Could not write diagnostic bytes");
		}
	}

	bool SDLIblDeviceCapture::Enabled() {
		const auto *Value = SDL_getenv("GARGANTUAN_IBL_DEVICE_CAPTURE_DIR");
		return Value && *Value;
	}
	std::filesystem::path SDLIblDeviceCapture::Directory() {
		const auto *Value = SDL_getenv("GARGANTUAN_IBL_DEVICE_CAPTURE_DIR");
		if (!Value || !*Value) throw std::runtime_error("[Renderer:IblDevice] Explicit output directory required");
		auto Result = std::filesystem::path(Value);
		if (!Result.is_absolute()) throw std::runtime_error("[Renderer:IblDevice] Output directory must be absolute");
		return Result;
	}
	std::uint64_t SDLIblDeviceCapture::CaptureFrame() {
		const auto *Value = SDL_getenv("GARGANTUAN_IBL_DEVICE_CAPTURE_FRAME");
		if (!Value || !*Value) return 24;
		std::uint64_t Result{};
		const auto *End = Value + std::strlen(Value);
		const auto Parsed = std::from_chars(Value, End, Result);
		if (Parsed.ec != std::errc{} || Parsed.ptr != End || !Result || Result > 4096)
			throw std::runtime_error("[Renderer:IblDevice] Capture frame must be 1..4096");
		return Result;
	}
	std::string SDLIblDeviceCapture::Handle(const void *Value) {
		return std::to_string(reinterpret_cast<std::uintptr_t>(Value));
	}
	nlohmann::json SDLIblDeviceCapture::Source(const RenderSkyState &Value) {
		nlohmann::json Result{{"FaceDimension", Value.FaceDimension}, {"Faces", nlohmann::json::array()}};
		for (const auto &Face : Value.Faces) Result["Faces"].push_back({{"Slot", Face.Texture.Slot},
			{"Generation", Face.Texture.Generation}, {"ContentRevision", Face.ContentRevision}});
		return Result;
	}
	nlohmann::json SDLIblDeviceCapture::Binding(SDL_GPUTextureSamplerBinding Value) {
		return {{"TextureHandle", Handle(Value.texture)}, {"SamplerHandle", Handle(Value.sampler)}};
	}
	SDLIblDeviceCapture::~SDLIblDeviceCapture() {
		for (const auto &[Transfer, Bytes] : Transfers) {
			SDL_ReleaseGPUTransferBuffer(Gpu, Transfer);
			StagingBytes.fetch_sub(Bytes);
		}
	}
	SDL_GPUTransferBuffer *SDLIblDeviceCapture::Allocate(std::uint32_t Bytes) {
		if (!Bytes || Bytes > PerCaptureLimit - OwnedBytes)
			throw std::runtime_error("[Renderer:IblDevice] Per-owner staging limit exceeded");
		auto Current = StagingBytes.load();
		do {
			if (Bytes > ProcessLimit - Current) throw std::runtime_error("[Renderer:IblDevice] Process staging limit exceeded");
		} while (!StagingBytes.compare_exchange_weak(Current, Current + Bytes));
		const SDL_GPUTransferBufferCreateInfo Info{.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = Bytes};
		auto *Result = SDL_CreateGPUTransferBuffer(Gpu, &Info);
		if (!Result) { StagingBytes.fetch_sub(Bytes); throw std::runtime_error(SDL_GetError()); }
		try { Transfers.emplace_back(Result, Bytes); }
		catch (...) { SDL_ReleaseGPUTransferBuffer(Gpu, Result); StagingBytes.fetch_sub(Bytes); throw; }
		OwnedBytes += Bytes;
		return Result;
	}
	void SDLIblDeviceCapture::Texture(SDL_GPUCommandBuffer *Commands, std::string Name,
		SDL_GPUTexture *Image, SDL_GPUTextureFormat Format, std::uint32_t Size,
		std::uint32_t Levels, std::uint32_t Layers, std::uint32_t FirstLayer) {
		if (!Image) return;
		if (!Size || Size > 1024 || !Levels || Levels > std::bit_width(Size) ||
			!Layers || Layers > 72 || FirstLayer > 72 - Layers)
			throw std::runtime_error("[Renderer:IblDevice] Texture shape exceeds diagnostic bounds");
		const auto Bytes = TexelBytes(Format);
		std::vector<Part> Planned;
		std::uint32_t Total = 0;
		for (std::uint32_t Level = 0; Level < Levels; ++Level) for (std::uint32_t Layer = 0; Layer < Layers; ++Layer) {
			const auto Width = std::max(1u, Size >> Level), Pitch = Align(Width * Bytes, 256);
			Total = Align(Total, 512);
			if (Pitch * Width > PerCaptureLimit - Total) throw std::runtime_error("[Renderer:IblDevice] Texture readback limit exceeded");
			Part Value{.Name = Name + "-L" + std::to_string(FirstLayer + Layer) + "-M" + std::to_string(Level),
				.Offset = Total, .RowBytes = Width * Bytes, .Pitch = Pitch, .Rows = Width};
			Value.Description = {{"Kind", "DeviceTexture"}, {"Format", static_cast<int>(Format)},
				{"TextureHandle", Handle(Image)}, {"Layer", FirstLayer + Layer}, {"Mip", Level},
				{"Width", Width}, {"Height", Width}, {"TexelBytes", Bytes}};
			Planned.push_back(std::move(Value)); Total += Pitch * Width;
		}
		Parts.reserve(Parts.size() + Planned.size());
		auto *Transfer = Allocate(Total);
		auto *Pass = SDL_BeginGPUCopyPass(Commands);
		if (!Pass) throw std::runtime_error(SDL_GetError());
		for (auto &Value : Planned) {
			const SDL_GPUTextureRegion Source{.texture = Image,
				.mip_level = Value.Description["Mip"].get<std::uint32_t>(),
				.layer = Value.Description["Layer"].get<std::uint32_t>(), .w = Value.Rows, .h = Value.Rows, .d = 1};
			const SDL_GPUTextureTransferInfo Target{.transfer_buffer = Transfer, .offset = Value.Offset,
				.pixels_per_row = Value.Pitch / Bytes, .rows_per_layer = Value.Rows};
			SDL_DownloadFromGPUTexture(Pass, &Source, &Target);
			Value.Transfer = Transfer;
			Parts.push_back(std::move(Value));
		}
		SDL_EndGPUCopyPass(Pass);
	}
	void SDLIblDeviceCapture::Buffer(SDL_GPUCommandBuffer *Commands, std::string Name, SDL_GPUBuffer *Value,
		std::uint32_t Bytes) {
		if (!Value || !Bytes) return;
		Parts.reserve(Parts.size() + 1);
		auto *Transfer = Allocate(Bytes);
		auto *Pass = SDL_BeginGPUCopyPass(Commands);
		if (!Pass) throw std::runtime_error(SDL_GetError());
		const SDL_GPUBufferRegion Source{.buffer = Value, .size = Bytes};
		const SDL_GPUTransferBufferLocation Target{.transfer_buffer = Transfer};
		SDL_DownloadFromGPUBuffer(Pass, &Source, &Target);
		SDL_EndGPUCopyPass(Pass);
		Parts.push_back({.Name = std::move(Name), .Transfer = Transfer, .RowBytes = Bytes,
			.Pitch = Bytes, .Rows = 1, .Description = {{"Kind", "DeviceBuffer"}, {"BufferHandle", Handle(Value)}}});
	}
	void SDLIblDeviceCapture::Cpu(std::string Name, std::span<const std::uint8_t> Bytes) {
		if (Bytes.size() > 1024 * 1024) throw std::runtime_error("[Renderer:IblDevice] CPU attachment too large");
		Parts.push_back({.Name = std::move(Name), .CpuBytes = {Bytes.begin(), Bytes.end()},
			.RowBytes = static_cast<std::uint32_t>(Bytes.size()), .Rows = 1,
			.Description = {{"Kind", "SubmittedCpuBytes"}}});
	}
	void SDLIblDeviceCapture::Prepared(std::string Name, const SDLIblDeviceCapture *Value, SDL_GPUFence *Fence) {
		if (Value) Preparations.push_back({std::move(Name), Value, Fence});
	}
	void SDLIblDeviceCapture::Complete(SDL_GPUCommandBuffer *&Commands) {
		// The explicit query may block. No routine frame uses this method.
		// Allocate before ownership of Commands is consumed; no throwing allocation
		// can leak the acquired fence or leave the caller unsure who owns Commands.
		std::vector<SDL_GPUFence *> Fences;
		Fences.reserve(Preparations.size() + 1);
		Fences.push_back(nullptr);
		for (const auto &Prior : Preparations) {
			if (!Prior.Fence && !Prior.Value->Completed)
				throw std::runtime_error("[Renderer:IblDevice] Preparation completion is unproven");
			if (Prior.Fence) Fences.push_back(Prior.Fence);
		}
		auto *Fence = SDL_SubmitGPUCommandBufferAndAcquireFence(std::exchange(Commands, nullptr));
		if (!Fence) throw std::runtime_error(SDL_GetError());
		Submitted = true;
		Fences[0] = Fence;
		const bool Success = SDL_WaitForGPUFences(Gpu, true, Fences.data(), static_cast<Uint32>(Fences.size()));
		SDL_ReleaseGPUFence(Gpu, Fence);
		if (!Success) throw std::runtime_error(SDL_GetError());
		Completed = true;
		Metadata["Completion"] = {{"DownloadSubmissionFenceSignaled", true}, {"PreparationFencesWaited", Fences.size() - 1}};
	}
	void SDLIblDeviceCapture::Write(const std::filesystem::path &Output) const { WriteCompleted(Output, Completed); }
	void SDLIblDeviceCapture::WriteCompleted(const std::filesystem::path &Output, bool CompletionProven) const {
		if (!Submitted || !CompletionProven) throw std::runtime_error("[Renderer:IblDevice] Refusing uncompleted transfer mapping");
		if (!std::filesystem::create_directories(Output)) throw std::runtime_error("[Renderer:IblDevice] Fresh output directory required");
		auto Document = Metadata;
		Document["Complete"] = false;
		Document["StagingBytes"] = OwnedBytes;
		Document["Parts"] = nlohmann::json::array();
		for (const auto &Value : Parts) {
			std::vector<std::uint8_t> Bytes;
			if (Value.Transfer) {
				const auto *Mapped = static_cast<const std::uint8_t *>(SDL_MapGPUTransferBuffer(Gpu, Value.Transfer, false));
				if (!Mapped) throw std::runtime_error(SDL_GetError());
				try {
					Bytes.resize(std::size_t(Value.RowBytes) * Value.Rows);
					for (std::uint32_t Row = 0; Row < Value.Rows; ++Row)
						std::memcpy(Bytes.data() + std::size_t(Row) * Value.RowBytes,
							Mapped + Value.Offset + std::size_t(Row) * Value.Pitch, Value.RowBytes);
				} catch (...) { SDL_UnmapGPUTransferBuffer(Gpu, Value.Transfer); throw; }
				SDL_UnmapGPUTransferBuffer(Gpu, Value.Transfer);
			} else Bytes = Value.CpuBytes;
			const auto Filename = Value.Name + ".bin";
			Save(Output / Filename, Bytes);
			auto Entry = Value.Description;
			Entry["File"] = Filename; Entry["Bytes"] = Bytes.size(); Entry["Sha256"] = AssetContentId::Hash(Bytes).ToString();
			Document["Parts"].push_back(std::move(Entry));
		}
		for (const auto &Prior : Preparations) Prior.Value->WriteCompleted(Output / Prior.Name, CompletionProven);
		// Useful final-resource bytes cannot conceal a failed transient capture.
		Document["AllRequiredIblStagesCaptured"] = Metadata.value("AllRequiredIblStagesCaptured", true);
		Document["Complete"] = Document["AllRequiredIblStagesCaptured"];
		std::ofstream Stream(Output / "Manifest.json"); Stream << Document.dump(2) << '\n';
		if (!Stream) throw std::runtime_error("[Renderer:IblDevice] Could not write manifest");
	}
}
