// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#pragma once

#include <SDL3/SDL_gpu.h>
#include "gargantuan/render/RenderEnvironment.hpp"
#include <nlohmann/json.hpp>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace gargantuan {
	// Diagnostic-only transfer ownership. No ordinary frame calls Complete/Write.
	// Every byte mapped by Write must be covered by a completed submission fence.
	class SDLIblDeviceCapture final {
	  public:
		explicit SDLIblDeviceCapture(SDL_GPUDevice *Device) : Gpu(Device) {}
		~SDLIblDeviceCapture();
		SDLIblDeviceCapture(const SDLIblDeviceCapture &) = delete;
		SDLIblDeviceCapture &operator=(const SDLIblDeviceCapture &) = delete;
		[[nodiscard]] static bool Enabled();
		[[nodiscard]] static std::filesystem::path Directory();
		[[nodiscard]] static std::uint64_t CaptureFrame();
		[[nodiscard]] static std::string Handle(const void *Value);
		[[nodiscard]] static nlohmann::json Source(const RenderSkyState &Value);
		[[nodiscard]] static nlohmann::json Binding(SDL_GPUTextureSamplerBinding Value);
		void Texture(SDL_GPUCommandBuffer *Commands, std::string Name, SDL_GPUTexture *Image,
			SDL_GPUTextureFormat Format, std::uint32_t Size, std::uint32_t Levels,
			std::uint32_t Layers, std::uint32_t FirstLayer = 0);
		void Buffer(SDL_GPUCommandBuffer *Commands, std::string Name, SDL_GPUBuffer *Value,
			std::uint32_t Bytes);
		void Cpu(std::string Name, std::span<const std::uint8_t> Bytes);
		void Prepared(std::string Name, const SDLIblDeviceCapture *Value, SDL_GPUFence *Fence);
		void MarkSubmitted() { Submitted = true; }
		void MarkCompleted() { Completed = true; }
		// Only an explicit diagnostic query calls this blocking operation.
		void Complete(SDL_GPUCommandBuffer *&Commands);
		void Write(const std::filesystem::path &Output) const;
		nlohmann::json Metadata = nlohmann::json::object();
	  private:
		struct Part {
			std::string Name;
			SDL_GPUTransferBuffer *Transfer = nullptr;
			std::vector<std::uint8_t> CpuBytes;
			std::uint32_t Offset = 0, RowBytes = 0, Pitch = 0, Rows = 0;
			nlohmann::json Description;
		};
		struct Prior { std::string Name; const SDLIblDeviceCapture *Value; SDL_GPUFence *Fence; };
		[[nodiscard]] SDL_GPUTransferBuffer *Allocate(std::uint32_t Bytes);
		void WriteCompleted(const std::filesystem::path &Output, bool CompletionProven) const;
		SDL_GPUDevice *Gpu;
		std::vector<std::pair<SDL_GPUTransferBuffer *, std::uint32_t>> Transfers;
		std::vector<Part> Parts;
		std::vector<Prior> Preparations;
		std::uint32_t OwnedBytes = 0;
		bool Submitted = false, Completed = false;
	};
}
