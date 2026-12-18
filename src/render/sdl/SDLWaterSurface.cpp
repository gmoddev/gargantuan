// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#include "render/sdl/SDLWaterSurface.hpp"
#include "gargantuan/water/Bed.hpp"
#include "gargantuan/water/Wake.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "render/sdl/SDLPipelineBuilder.hpp"
#include "render/sdl/SDLRenderPass.hpp"
#include "render/sdl/SDLSceneDepth.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <glm/geometric.hpp>
#include <glm/vec4.hpp>
#include <stdexcept>

namespace gargantuan {
	namespace {
		struct alignas(16) WaterParameters {
			glm::vec4 CenterOutput, SizeGrid;
			std::array<glm::vec4, water::MaximumModes> Modes;
			glm::vec4 TintTransmission, Drift, Controls, Sky;
			glm::vec4 BedGrid, Depth, Shallow, Effects;
		};
		static_assert(water::MaximumModes == 6 && sizeof(WaterParameters) == 256);
		struct Hull {
			glm::vec4 CenterRadius, Tint;
			std::array<glm::vec4, 3> Axes;
		};

		struct alignas(16) WaterDetailParameters {
			std::array<glm::vec4, water::MaximumWakeSegments> Paths, Profiles;
			glm::vec2 Counts, RippleAxis;
			std::array<Hull, water::MaximumHullContacts> Hulls;
		};
		static_assert(sizeof(WaterDetailParameters) == 848);

		void ResolveContacts(const SDLFrameContext &Context, const water::WakeFrame &Frame, WaterDetailParameters &Detail) {
			const auto &Objects = Context.Projection.GetObjects();
			std::size_t Count = 0;
			for (const auto Id : std::span(Frame.Contacts).first(Frame.ContactCount)) {
				const auto It = Objects.find(Id);
				if (It == Objects.end()) continue;
				const auto &Projected = It->second;
				const auto &Item = Projected.Item;
				if (!Projected.Visible || Projected.Mesh || Item.Geometry != RenderGeometry::Block || Item.Color.w < 1) continue;
				// Use the projected pose of the actual unit block, including
				// presentation interpolation. Never retain a physics transform.
				Hull Box{};
				float RadiusSquared = 0;
				for (int I = 0; I < 3; ++I) {
					const auto Axis = glm::vec3(Item.ModelMatrix[I]);
					const float Size = glm::length(Axis);
					if (!(Size > 0.0001f && Size <= 2048)) { RadiusSquared = 0; break; }
					Box.Axes[I] = {Axis / Size, Size * 0.5f};
					RadiusSquared += Size * Size * 0.25f;
				}
				if (RadiusSquared == 0) continue;
				Box.CenterRadius = {glm::vec3(Item.ModelMatrix[3]), std::sqrt(RadiusSquared)};
				Box.Tint = Item.Color;
				Detail.Hulls[Count++] = Box;
			}
			Detail.Counts.x = static_cast<float>(Count);
		}

		glm::vec4 WaveData(const water::Mode &Mode) {
			return {Mode.WaveVector, Mode.Amplitude, Mode.Phase};
		}

		float Drift(double Time, double Speed) {
			// The slope noise lattice repeats every 256 cells.
			return static_cast<float>(std::remainder(-Time * Speed, 256.0));
		}
	}

	void SDLWaterSurface::OnFrameAborted() {
		for (auto &Target : Beds) {
			if (Target.Staged) Target.Uploaded.reset();
			Target.Staged = false;
		}
	}

	void SDLWaterSurface::OnFrameSubmitted() {
		for (auto &Target : Beds) Target.Staged = false;
	}

	void SDLWaterSurface::Upload(SDL_GPUDevice *Gpu, SDLFrameContext &Context, Atlas &Target,
		const std::shared_ptr<const water::Bed> &Bed) {
		if (!Bed) {
			if (Target.Texture) SDL_ReleaseGPUTexture(Gpu, Target.Texture);
			Target = {};
			return;
		}
		if (Target.Uploaded == Bed) return;
		if (!Nearest) {
			const SDL_GPUSamplerCreateInfo Sampler{.min_filter = SDL_GPU_FILTER_NEAREST, .mag_filter = SDL_GPU_FILTER_NEAREST,
				.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST, .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
				.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE, .address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE};
			Nearest = SDL_CreateGPUSampler(Gpu, &Sampler);
			if (!Nearest) throw std::runtime_error("[Renderer:Water] Cannot create terrain sampler");
		}
		static_assert(water::TileSide == 32);
		constexpr Uint32 Side = water::TileSide, Across = 32;
		const auto Count = static_cast<Uint32>(Bed->Tiles.size());
		const auto Width = std::min(Count, Across) * Side;
		const auto Height = ((Count + Across - 1) / Across) * Side;
		if (Width != Target.Width || Height != Target.Height) {
			if (Target.Texture) SDL_ReleaseGPUTexture(Gpu, Target.Texture);
			Target = {};
			const SDL_GPUTextureCreateInfo Info{.type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R32_FLOAT,
				.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER, .width = Width, .height = Height, .layer_count_or_depth = 1,
				.num_levels = 1};
			Target.Texture = SDL_CreateGPUTexture(Gpu, &Info);
			if (!Target.Texture) throw std::runtime_error("[Renderer:Water] Cannot allocate terrain texture");
			Target.Width = Width;
			Target.Height = Height;
			if (Context.Metrics) ++Context.Metrics->TextureCreations;
		}
		std::array<Uint32, water::MaximumBedTiles> Changed;
		Uint32 Dirty = 0;
		for (Uint32 I = 0; I < Count; ++I) {
			if (Target.Uploaded && I < Target.Uploaded->Tiles.size() &&
				Target.Uploaded->Tiles[I] == Bed->Tiles[I]) continue;
			Changed[Dirty++] = I;
		}
		if (!Dirty) { Target.Uploaded = Bed; return; }

		// Align each row to 256 bytes on all backends. Unchanged tiles retain
		// their previous contents. The copy goes into the frame's command
		// buffer, so an aborted submission must invalidate the upload witness.
		constexpr Uint32 Pitch = 256 / sizeof(float);
		constexpr Uint32 Bytes = Pitch * Side * sizeof(float);
		const SDL_GPUTransferBufferCreateInfo Info{.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = Dirty * Bytes};
		auto *Transfer = SDL_CreateGPUTransferBuffer(Gpu, &Info);
		if (!Transfer) throw std::runtime_error("[Renderer:Water] Cannot allocate bed transfer");
		auto *Pixels = static_cast<float *>(SDL_MapGPUTransferBuffer(Gpu, Transfer, false));
		if (!Pixels) {
			SDL_ReleaseGPUTransferBuffer(Gpu, Transfer);
			throw std::runtime_error("[Renderer:Water] Cannot map bed transfer");
		}
		for (Uint32 I = 0; I < Dirty; ++I) {
			const auto &Tile = Bed->Tiles[Changed[I]];
			for (Uint32 Row = 0; Row < Side; ++Row) {
				auto *Out = Pixels + (I * Side + Row) * Pitch;
				if (Tile) std::copy_n(Tile->Heights.data() + Row * Side, Side, Out);
				else std::fill_n(Out, Side, water::NotResident);
			}
		}
		SDL_UnmapGPUTransferBuffer(Gpu, Transfer);
		auto *Copy = SDL_BeginGPUCopyPass(Context.Commands);
		if (!Copy) {
			SDL_ReleaseGPUTransferBuffer(Gpu, Transfer);
			throw std::runtime_error("[Renderer:Water] Cannot start bed upload");
		}
		for (Uint32 I = 0; I < Dirty; ++I) {
			const auto Index = Changed[I];
			const SDL_GPUTextureTransferInfo Source{.transfer_buffer = Transfer, .offset = I * Bytes,
				.pixels_per_row = Pitch, .rows_per_layer = Side};
			const SDL_GPUTextureRegion To{.texture = Target.Texture, .x = (Index % Across) * Side,
				.y = (Index / Across) * Side, .w = Side, .h = Side, .d = 1};
			SDL_UploadToGPUTexture(Copy, &Source, &To, false);
		}
		SDL_EndGPUCopyPass(Copy);
		SDL_ReleaseGPUTransferBuffer(Gpu, Transfer);
		Target.Uploaded = Bed;
		Target.Staged = true;
		if (Context.Metrics) {
			++Context.Metrics->TransferBufferCreations;
			Context.Metrics->WaterBedTileUploads += Dirty;
			Context.Metrics->WaterBedUploadBytes += Dirty * Bytes;
		}
	}

	void SDLWaterSurface::Prepare(SDL_GPUDevice *Gpu, SDL_GPUTextureFormat Format, SDLFrameContext &Context) {
		const auto &Water = Context.Projection.GetFrame().Water;
		for (std::size_t I = 0; I < Beds.size(); ++I) {
			if (Water && I < Water->Count && Water->Bodies[I].Depth.Mode == water::DepthMode::Terrain)
				Upload(Gpu, Context, Beds[I], Water->Bodies[I].Depth.TerrainBed);
			else if (Beds[I].Texture) Upload(Gpu, Context, Beds[I], {});
		}
		if (!Water || Pipeline) return;
		auto *Metrics = Context.Metrics;
		try {
			Shader.VertexFilepath = GetSDLShaderPath("water.vert");
			Shader.VertexUniformBufferCount = 2;
			Shader.VertexSamplerCount = 1;
			Shader.FragmentFilepath = GetSDLShaderPath("water.frag");
			Shader.FragmentUniformBufferCount = 3;
			Shader.FragmentSamplerCount = 5;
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
		for (auto &Target : Beds) {
			if (Target.Texture) SDL_ReleaseGPUTexture(Gpu, Target.Texture);
			Target = {};
		}
		if (Nearest) SDL_ReleaseGPUSampler(Gpu, Nearest);
		Nearest = nullptr;
		if (Pipeline) SDL_ReleaseGPUGraphicsPipeline(Gpu, Pipeline);
		Pipeline = nullptr;
		Shader.Destroy(Gpu);
	}

	void SDLWaterSurface::Draw(SDL_GPURenderPass *Pass, SDLFrameContext &Context, const water::Surface &Body,
		double SimulationTime, float OutputMode) const {
		const auto &Environment = Context.Projection.GetFrame().Environment;
		const auto &Depth = Body.Depth;
		auto BedBinding = Context.EnvironmentLighting.BrdfLut;
		glm::vec4 Grid(0);
		if (Depth.Mode == water::DepthMode::Terrain) {
			const auto &Bed = Depth.TerrainBed;
			if (!Bed || Depth.Failure != water::Issue::None) return;
			const auto It = std::ranges::find(Beds, Bed, &Atlas::Uploaded);
			if (It == Beds.end()) throw std::logic_error("[Renderer:Water] Unprepared terrain bed");
			BedBinding = {It->Texture, Nearest};
			Grid = {glm::vec2(Bed->First), 1.0f / Bed->Spacing, static_cast<float>(Bed->TileCount.x)};
		}
		const auto Wakes = Body.Wakes ? Body.Wakes->Count : 0;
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
			.BedGrid = Grid,
			.Depth = {static_cast<float>(Depth.Mode), Body.Center.y - Depth.FixedDepth,
				Body.Center.y - Depth.TerrainDepthLimit, Depth.WaveAttenuationDepth},
			.Shallow = {Depth.ShallowColor, Depth.ShallowDepth},
			.Effects = {Depth.ShoreFoam, Depth.WakeStrength, static_cast<float>(Wakes),
				Depth.TerrainBed ? static_cast<float>(Depth.TerrainBed->TileCount.y) : 0.0f},
		};
		for (std::size_t I = 0; I < Body.ModeCount; ++I) Data.Modes[I] = WaveData(Body.Modes[I]);
		WaterDetailParameters Detail{};
		// A zero-amplitude train drops out of Modes. Its texture basis must
		// survive both flat water and a chop train becoming the first mode.
		const float Heading = glm::radians(Body.RippleDirection);
		Detail.RippleAxis = {std::cos(Heading), std::sin(Heading)};
		if (Body.Wakes && Body.Wakes->ContactCount) ResolveContacts(Context, *Body.Wakes, Detail);
		for (std::size_t I = 0; I < Wakes; ++I) {
			const auto &Segment = Body.Wakes->Segments[I];
			Detail.Paths[I] = {Segment.Start, Segment.End};
			Detail.Profiles[I] = {Segment.Width, Segment.Strength, Segment.StartAge, Segment.EndAge};
		}
		const std::array<SDL_GPUTextureSamplerBinding, 5> Bindings{{
			{Context.ShadowMapTexture, Context.ShadowSampler},
			Context.EnvironmentLighting.Reflections,
			{Context.CascadeShadowTexture, Context.ShadowSampler},
			Context.AtmosphereLookup.texture ? Context.AtmosphereLookup : Context.EnvironmentLighting.BrdfLut,
			BedBinding,
		}};
		SDL_BindGPUGraphicsPipeline(Pass, Pipeline);
		SDL_BindGPUVertexSamplers(Pass, 0, &BedBinding, 1);
		SDL_BindGPUFragmentSamplers(Pass, 0, Bindings.data(), static_cast<Uint32>(Bindings.size()));
		SDL_PushGPUVertexUniformData(Context.Commands, 1, &Data, sizeof(Data));
		SDL_PushGPUFragmentUniformData(Context.Commands, 1, &Data, sizeof(Data));
		SDL_PushGPUFragmentUniformData(Context.Commands, 2, &Detail, sizeof(Detail));
		// Two vertices per column boundary plus two degenerate endpoints.
		// Run strips along the long axis even for nearly one-dimensional swells.
		const auto [Rows, Columns] = std::minmax(Body.CellsX, Body.CellsZ);
		const auto Vertices = Rows * (2u * Columns + 4u);
		SDL_DrawGPUPrimitives(Pass, Vertices, 1, 0, 0);
		if (Context.Metrics) {
			++Context.Metrics->PipelineSwitches;
			++Context.Metrics->DrawCalls;
			++Context.Metrics->WaterDraws;
			Context.Metrics->WaterWakeSegments += Wakes;
			Context.Metrics->WaterTriangles += Body.CellsX * Body.CellsZ * 2u;
			Context.Metrics->WaterVertices += Vertices;
		}
	}
}
