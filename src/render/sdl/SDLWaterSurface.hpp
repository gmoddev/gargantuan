// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#pragma once

#include "gargantuan/water/Surface.hpp"
#include "render/sdl/SDLShader.hpp"

namespace gargantuan {
	struct SDLFrameContext;

	// Owned by the world pass. The grid is synthesized from vertex indices.
	class SDLWaterSurface final {
	  public:
		void Prepare(SDL_GPUDevice *Gpu, SDL_GPUTextureFormat Format, SDLFrameContext &Context);
		void OnFrameAborted();
		void OnFrameSubmitted();
		void Destroy(SDL_GPUDevice *Gpu);
		void Draw(SDL_GPURenderPass *Pass, SDLFrameContext &Context, const water::Surface &Body,
			double SimulationTime, float OutputMode) const;

	  private:
		struct Atlas {
			SDL_GPUTexture *Texture = nullptr;
			std::uint32_t Width = 0, Height = 0;
			std::shared_ptr<const water::Bed> Uploaded;
			bool Staged = false;
		};
		std::array<Atlas, water::MaximumBodies> Beds;
		SDL_GPUSampler *Nearest = nullptr;
		void Upload(SDL_GPUDevice *Gpu, SDLFrameContext &Context, Atlas &Target,
			const std::shared_ptr<const water::Bed> &Bed);
		SDLFileShader Shader;
		SDL_GPUGraphicsPipeline *Pipeline = nullptr;
	};
}
