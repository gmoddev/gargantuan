// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#include "render/sdl/SDLWaterSurface.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "render/sdl/SDLPipelineBuilder.hpp"
#include "render/sdl/SDLRenderPass.hpp"
#include "render/sdl/SDLSceneDepth.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <glm/vec4.hpp>
#include <stdexcept>

namespace gargantuan {
	namespace {
		struct alignas(16) WaterParameters {
			glm::vec4 CenterOutput, SizeGrid;
			std::array<glm::vec4, water::MaximumModes> Modes;
			glm::vec4 TintTransmission, Drift, Controls, Sky;
		};
		static_assert(water::MaximumModes == 6 && sizeof(WaterParameters) == 192);

		glm::vec4 WaveData(const water::Mode &Mode) {
			return {Mode.WaveVector, Mode.Amplitude, Mode.Phase};
		}

		float Drift(double Time, double Speed) {
			// The slope noise lattice repeats every 256 cells.
			return static_cast<float>(std::remainder(-Time * Speed, 256.0));
		}
	}

	void SDLWaterSurface::Prepare(SDL_GPUDevice *Gpu, SDL_GPUTextureFormat Format, SDLRendererMetrics *Metrics) {
		if (Pipeline) return;
		try {
			Shader.VertexFilepath = GetSDLShaderPath("water.vert");
			Shader.VertexUniformBufferCount = 2;
			Shader.FragmentFilepath = GetSDLShaderPath("water.frag");
			Shader.FragmentUniformBufferCount = 1;
			Shader.FragmentSamplerCount = 4;
			Shader.Init(Gpu, Metrics);
			SDLPipelineBuilder Builder;
			Builder.SetVertexShader(Shader.VertexShader).SetFragmentShader(Shader.FragmentShader)
				.SetColorEnabled(true).SetColorFormat(Format).SetBlendingEnabled(true)
				.SetDepthEnabled(true).SetDepthFormat(SDLSceneDepthFormat);
			auto Info = Builder.BuildInfo();
			Info.vertex_input_state = {};
			Info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP;
			Info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
			Info.depth_stencil_state.enable_depth_write = false;
			Pipeline = SDL_CreateGPUGraphicsPipeline(Gpu, &Info);
			if (!Pipeline)
				throw std::runtime_error(std::format("[Renderer:Water] Pipeline creation failed ({})", SDL_GetError()));
			if (Metrics) ++Metrics->PipelineCreations;
		} catch (...) {
			Destroy(Gpu);
			throw;
		}
	}

	void SDLWaterSurface::Destroy(SDL_GPUDevice *Gpu) {
		if (Pipeline) SDL_ReleaseGPUGraphicsPipeline(Gpu, Pipeline);
		Pipeline = nullptr;
		Shader.Destroy(Gpu);
	}

	void SDLWaterSurface::Draw(SDL_GPURenderPass *Pass, SDLFrameContext &Context, const water::Surface &Body,
		double SimulationTime, float OutputMode) const {
		const auto &Environment = Context.Projection.GetFrame().Environment;
		WaterParameters Data{
			.CenterOutput = {Body.Center, OutputMode},
			.SizeGrid = {Body.Size, static_cast<float>(Body.CellsX), static_cast<float>(Body.CellsZ)},
			.Modes = {},
			.TintTransmission = {Body.Color, Body.Transparency},
			.Drift = {Drift(SimulationTime, 0.72), Drift(SimulationTime, 1.43),
				Drift(SimulationTime, 2.2), Drift(SimulationTime, 3.7)},
			.Controls = {static_cast<float>(Body.ModeCount), Body.FlipDiagonal ? 1.0f : 0.0f, Body.RippleStrength,
				Environment.Fog.Enabled && Environment.Fog.SkyEnabled ?
					std::sin(glm::radians(Environment.Fog.HorizonAngle)) : 0.0f},
			.Sky = {Environment.EnvironmentColor, Context.AtmosphereLookup.texture ? 1.0f : 0.0f},
		};
		for (std::size_t I = 0; I < Body.ModeCount; ++I) Data.Modes[I] = WaveData(Body.Modes[I]);
		const std::array<SDL_GPUTextureSamplerBinding, 4> Bindings{{
			{Context.ShadowMapTexture, Context.ShadowSampler},
			Context.EnvironmentLighting.Reflections,
			{Context.CascadeShadowTexture, Context.ShadowSampler},
			Context.AtmosphereLookup.texture ? Context.AtmosphereLookup : Context.EnvironmentLighting.BrdfLut,
		}};
		SDL_BindGPUGraphicsPipeline(Pass, Pipeline);
		SDL_BindGPUFragmentSamplers(Pass, 0, Bindings.data(), static_cast<Uint32>(Bindings.size()));
		SDL_PushGPUVertexUniformData(Context.Commands, 1, &Data, sizeof(Data));
		// Two vertices per column boundary plus two degenerate endpoints.
		// Run strips along the long axis even for nearly one-dimensional swells.
		const auto [Rows, Columns] = std::minmax(Body.CellsX, Body.CellsZ);
		const auto Vertices = Rows * (2u * Columns + 4u);
		SDL_DrawGPUPrimitives(Pass, Vertices, 1, 0, 0);
		if (Context.Metrics) {
			++Context.Metrics->PipelineSwitches;
			++Context.Metrics->DrawCalls;
			++Context.Metrics->WaterDraws;
			Context.Metrics->WaterTriangles += Body.CellsX * Body.CellsZ * 2u;
			Context.Metrics->WaterVertices += Vertices;
		}
	}
}
