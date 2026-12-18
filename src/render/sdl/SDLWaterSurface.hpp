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
		void Prepare(SDL_GPUDevice *Gpu, SDL_GPUTextureFormat Format, SDLRendererMetrics *Metrics);
		void Destroy(SDL_GPUDevice *Gpu);
		void Draw(SDL_GPURenderPass *Pass, SDLFrameContext &Context, const water::Surface &Body,
			double SimulationTime, float OutputMode) const;

	  private:
		SDLFileShader Shader;
		SDL_GPUGraphicsPipeline *Pipeline = nullptr;
	};
}
