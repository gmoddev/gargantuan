#define GLM_FORCE_DEPTH_ZERO_TO_ONE

#include "gargantuan/Log.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "render/CameraContribution.hpp"
#include "render/RenderGeometrySelection.hpp"
#include "render/sdl/SDLMaterialSamplers.hpp"
#include "render/sdl/SDLOcclusion.hpp"
#include "render/sdl/SDLLocalLightGrid.hpp"
#include "render/sdl/SDLInstanceGpuCache.hpp"
#include "render/sdl/SDLMeshCache.hpp"
#include "render/sdl/SDLPipelineBuilder.hpp"
#include "render/sdl/SDLRenderPass.hpp"
#include "render/sdl/SDLSceneColor.hpp"
#include "render/sdl/SDLSceneDepth.hpp"
#include "render/sdl/SDLSkinPaletteCache.hpp"
#include "render/sdl/SDLTextureCache.hpp"
#include "render/sdl/SDLWorldUniforms.hpp"
#include "render/sdl/SDLWaterSurface.hpp"
#include "render/sdl/SDLIblDeviceCapture.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <limits>
#include <memory>
#include <span>
#include <map>
#include <string>
#include <tuple>
#include <vector>
#include <unordered_map>

namespace gargantuan {
	namespace {
		using ClipPlanes = RenderClipPlanes;
		constexpr RenderBounds PrimitiveBounds{glm::vec3(-0.5f), glm::vec3(0.5f)};
		constexpr std::size_t MAX_OPAQUE_BATCH_OBJECTS = 512;
		constexpr std::int32_t CulledInstanceAction = -3;
		constexpr std::size_t MAX_OPAQUE_BATCH_RANGES = 8;
		constexpr unsigned COVERAGE_GRID_SIZE = 128;
		constexpr unsigned MAX_CELLS_PER_OBJECT = 16;
		constexpr unsigned MAX_PAIR_TESTS_PER_OBJECT = 96;
		constexpr double MAX_TRANSFORM_MAGNITUDE = 1e6;
		constexpr double CLIP_ROUNDOFF = 64.0 * std::numeric_limits<float>::epsilon();
		constexpr double DEPTH_PADDING = 1.0 / 4096.0;

		auto BindingLayout(const RenderPrimitiveMaterialState &Primitive) {
			const auto &Material = Primitive.Material;
			return std::tie(Material.OpacityMode, Material.DoubleSided, Material.ShadingModel, Material.BaseColorTexture,
				Material.NormalTexture, Material.MetallicRoughnessTexture, Material.EmissiveTexture,
				Material.OcclusionTexture, Material.TextureSamplers);
		}

		glm::dmat4 Absolute(const glm::dmat4 &Matrix) {
			return {glm::abs(Matrix[0]), glm::abs(Matrix[1]), glm::abs(Matrix[2]), glm::abs(Matrix[3])};
		}

		bool BoundedMatrix(const glm::dmat4 &Matrix) {
			const glm::dvec4 Limit(MAX_TRANSFORM_MAGNITUDE);
			return glm::all(glm::lessThanEqual(glm::abs(Matrix[0]), Limit)) &&
				glm::all(glm::lessThanEqual(glm::abs(Matrix[1]), Limit)) &&
				glm::all(glm::lessThanEqual(glm::abs(Matrix[2]), Limit)) &&
				glm::all(glm::lessThanEqual(glm::abs(Matrix[3]), Limit));
		}

		struct OpaqueCoverage {
			glm::dvec3 Minimum;
			glm::dvec3 Maximum;
			unsigned Left, Right, Bottom, Top;
			[[nodiscard]] unsigned CellCount() const { return (Right - Left + 1) * (Top - Bottom + 1); }
		};

		struct CoverageProjector {
			glm::dmat4 ViewProjection;
			glm::dmat4 Magnitude;
			glm::dvec2 ScreenPadding;

			[[nodiscard]] std::optional<OpaqueCoverage> Project(const glm::mat4 &Model, const RenderBounds &Bounds) const {
				const glm::dmat4 Local(Model);
				const glm::dvec3 Minimum(Bounds.Minimum), Maximum(Bounds.Maximum);
				const auto LocalMagnitude = glm::max(glm::abs(Minimum), glm::abs(Maximum));
				if (!BoundedMatrix(Local) || !glm::all(glm::lessThanEqual(LocalMagnitude,
					glm::dvec3(MAX_TRANSFORM_MAGNITUDE)))) return std::nullopt;
				const auto ToClip = ViewProjection * Local;
				const auto Extent = (Maximum - Minimum) * 0.5;
				const auto Center = ToClip * glm::dvec4((Maximum + Minimum) * 0.5, 1.0);
				// Bound float matrix/dot association and contraction using absolute products,
				// so cancellations do not shrink the error allowance.
				const auto Error = Magnitude * (Absolute(Local) * glm::dvec4(LocalMagnitude, 1.0)) * CLIP_ROUNDOFF;
				const auto MinimumW = Center.w - std::abs(ToClip[0].w) * Extent.x -
					std::abs(ToClip[1].w) * Extent.y - std::abs(ToClip[2].w) * Extent.z - Error.w - 1e-12;
				if (MinimumW <= 1e-6) return std::nullopt;
				const auto Ndc = glm::dvec3(Center) / Center.w;
				// Bound (clip.xyz - Ndc * clip.w) / clip.w. Subtracting the
				// center ratio before finding extrema retains z/w correlation.
				const auto Offset = [&](const glm::dvec4 &Column) { return glm::abs(glm::dvec3(Column) - Ndc * Column.w); };
				const auto Radius = (Offset(ToClip[0]) * Extent.x + Offset(ToClip[1]) * Extent.y +
					Offset(ToClip[2]) * Extent.z + glm::dvec3(Error) + glm::abs(Ndc) * Error.w +
					glm::dvec3(1e-12)) / MinimumW + glm::dvec3(ScreenPadding, 0.0);
				auto Low = Ndc - Radius;
				auto High = Ndc + Radius;
				// Preserve the original order for any clipping or out-of-range depth.
				if (!glm::all(glm::greaterThan(Low, glm::dvec3(-1.0, -1.0, 0.0))) ||
					!glm::all(glm::lessThan(High, glm::dvec3(1.0)))) return std::nullopt;
				Low.z -= DEPTH_PADDING;
				High.z += DEPTH_PADDING;
				const auto Cell = [](double Axis) {
					return std::min(static_cast<unsigned>((Axis + 1.0) * (COVERAGE_GRID_SIZE * 0.5)), COVERAGE_GRID_SIZE - 1);
				};
				return OpaqueCoverage{Low, High, Cell(Low.x), Cell(High.x), Cell(Low.y), Cell(High.y)};
			}
		};

		class OpaqueCoverageGrid {
		  public:
			enum class Admission { Safe, Conflict, Budget };

			[[nodiscard]] Admission Check(const OpaqueCoverage &Candidate, SDLRendererMetrics *Metrics) const {
				unsigned PairTests = 0;
				unsigned DepthProofs = 0;
				const auto Finish = [&](Admission Value) {
					if (Metrics) {
						Metrics->OpaqueGroupingPairTests += PairTests;
						Metrics->OpaqueGroupingDepthProofs += DepthProofs;
					}
					return Value;
				};
				for (unsigned Y = Candidate.Bottom; Y <= Candidate.Top; ++Y) {
					for (unsigned X = Candidate.Left; X <= Candidate.Right; ++X) {
						for (auto Link = Heads[Y * COVERAGE_GRID_SIZE + X]; Link; Link = Links[Link - 1].Previous) {
							if (PairTests == MAX_PAIR_TESTS_PER_OBJECT) return Finish(Admission::Budget);
							++PairTests;
							const auto &Other = Coverage[Links[Link - 1].Object];
							if (Candidate.Maximum.x < Other.Minimum.x || Other.Maximum.x < Candidate.Minimum.x ||
								Candidate.Maximum.y < Other.Minimum.y || Other.Maximum.y < Candidate.Minimum.y) continue;
							if (Candidate.Maximum.z < Other.Minimum.z || Other.Maximum.z < Candidate.Minimum.z) {
								++DepthProofs;
								continue;
							}
							return Finish(Admission::Conflict);
						}
					}
				}
				return Finish(Admission::Safe);
			}

			void Add(const OpaqueCoverage &Candidate, std::uint16_t Object) {
				Coverage[Object] = Candidate;
				for (unsigned Y = Candidate.Bottom; Y <= Candidate.Top; ++Y) {
					for (unsigned X = Candidate.Left; X <= Candidate.Right; ++X) {
						const auto Cell = static_cast<std::uint16_t>(Y * COVERAGE_GRID_SIZE + X);
						if (!Heads[Cell]) Touched[TouchedCount++] = Cell;
						Links[LinkCount] = {Object, Heads[Cell]};
						Heads[Cell] = ++LinkCount;
					}
				}
			}

			void Clear() noexcept {
				while (TouchedCount) Heads[Touched[--TouchedCount]] = 0;
				LinkCount = 0;
			}

		  private:
			struct Link { std::uint16_t Object, Previous; };
			static constexpr auto Capacity = MAX_OPAQUE_BATCH_OBJECTS * MAX_CELLS_PER_OBJECT;
			static_assert(Capacity < std::numeric_limits<std::uint16_t>::max());
			std::array<OpaqueCoverage, MAX_OPAQUE_BATCH_OBJECTS> Coverage;
			std::array<std::uint16_t, COVERAGE_GRID_SIZE * COVERAGE_GRID_SIZE> Heads{};
			std::array<std::uint16_t, Capacity> Touched;
			std::array<Link, Capacity> Links;
			std::uint16_t LinkCount = 0;
			std::uint16_t TouchedCount = 0;
		};

		ClipPlanes GetClipPlanes(const RenderCameraSnapshot &Camera) {
			return GetRenderClipPlanes(Camera);
		}

		bool OutsideView(const ClipPlanes &Planes, const glm::mat4 &Model, const RenderBounds &Bounds) {
			return OutsideRenderView(Planes,Model,Bounds);
		}

		bool OutsideSceneEnvelope(const ClipPlanes &Planes, const RenderSceneEnvelope &Envelope) {
			for (const auto &FloatPlane : Planes) {
				for (int Axis = 0; Axis < 4; ++Axis)
					if (!std::isfinite(FloatPlane[Axis]) || std::abs(FloatPlane[Axis]) > 1e7f) return false;
				const glm::dvec4 Plane(FloatPlane);
				glm::dvec3 Support;
				for (int Axis = 0; Axis < 3; ++Axis)
					Support[Axis] = Plane[Axis] >= 0.0 ? Envelope.Maximum[Axis] : Envelope.Minimum[Axis];
				const double Distance = glm::dot(glm::dvec3(Plane), Support) + Plane.w;
				const auto AbsoluteExtent = glm::max(glm::abs(Envelope.Minimum), glm::abs(Envelope.Maximum));
				const double Margin = 1e-4 * (1.0 + glm::dot(glm::abs(glm::dvec3(Plane)), AbsoluteExtent) + std::abs(Plane.w));
				if (std::isfinite(Distance) && std::isfinite(Margin) && Distance < -Margin) return true;
			}
			return false;
		}
	}

	static const glm::mat4 SHADOW_BIAS_MATRIX{
		//
		0.5f,
		0.0f,
		0.0f,
		0.0f,
		//
		0.0f,
		-0.5f,
		0.0f,
		0.0f,
		//
		0.0f,
		0.0f,
		1.0f,
		0.0f,
		//
		0.5f,
		0.5f,
		0.0f,
		1.0f
	};

	class OpaquePass final : public SDLRenderPass {
	  public:
		static constexpr std::string_view LABEL = "Opaque";
		static bool SurfaceSamplerEligible(const RenderMaterialState &Material) {
			if (Material.WorldTextureScale <= 0 || Material.OpacityMode != RenderOpacityMode::Opaque ||
				Material.ShadingModel != RenderShadingModel::MetallicRoughness) return false;
			const std::array References{Material.BaseColorTexture, Material.NormalTexture,
				Material.MetallicRoughnessTexture, Material.EmissiveTexture, Material.OcclusionTexture};
			for (std::size_t Slot = 0; Slot < References.size(); ++Slot) if (References[Slot]) {
				const auto &Sampler = Material.TextureSamplers[Slot];
				if (Sampler.WrapU != RenderTextureWrap::Repeat || Sampler.WrapV != RenderTextureWrap::Repeat ||
					Sampler.MinFilter == RenderTextureMinFilter::Nearest || Sampler.MinFilter == RenderTextureMinFilter::Linear)
					return false;
			}
			return true;
		}

		using WorldUniforms = SDLWorldUniforms;

		struct alignas(16) PartUniforms {
			glm::mat4 ModelMatrix;
			glm::mat4 NormalMatrix;
			glm::vec4 Color;
			glm::vec4 MaterialValues;
			glm::vec4 MaterialFlags;
			glm::vec4 EmissiveOcclusion;
			glm::vec4 MaterialControls;
			glm::vec4 ColorSamplerModes;
			glm::vec4 TextureProjection;
		};

		struct WorldDraw {
			const RenderProjectedObject *Object;
			const SDLGpuMesh *Mesh;
			const RenderAnimationPoseUpdate *Pose;
			float Depth;
			bool GeometryVariant = false;
		};
		struct alignas(16) TerrainLayerUniform {
			glm::vec4 Base, Factors, Emissive, Controls, Presence;
		};
		struct alignas(16) TerrainBlendUniform {
			glm::ivec4 Indices;
			glm::mat4 WorldToField;
			glm::vec4 FieldControls;
			glm::ivec4 FieldExtent;
			glm::ivec4 TransitionInfo;
			std::array<glm::vec4,2> TransitionWidths;
			std::array<glm::vec4,MaximumTerrainMaterialTransitionViews> TransitionOriginSpacing;
			std::array<glm::ivec4,MaximumTerrainMaterialTransitionViews> TransitionExtentMode;
			std::array<glm::ivec4,2> TransitionAtlasY;
			std::array<TerrainLayerUniform, 64> Layers;
		};
		static_assert(MaximumTerrainMaterialTransitionViews==8);
		static_assert(sizeof(TerrainBlendUniform) == 5568);
		static_assert(offsetof(TerrainBlendUniform,TransitionWidths)==128&&offsetof(TerrainBlendUniform,TransitionOriginSpacing)==160&&
			offsetof(TerrainBlendUniform,TransitionExtentMode)==288&&offsetof(TerrainBlendUniform,TransitionAtlasY)==416&&offsetof(TerrainBlendUniform,Layers)==448);
		struct InstanceBatch {
			const SDLGpuMesh *Mesh = nullptr;
			std::uint32_t FirstIndex = 0;
			std::uint32_t IndexCount = 0;
			std::uint32_t FirstInstance = 0;
			std::uint32_t Count = 0;
			bool DoubleSided = false;
			const RenderMaterialState *LogicalMaterial = nullptr;
			// Ordinary contiguous groups retain compatibility values, never object
			// pointers. Resource lifetime is guarded by the owner's structure revision.
			std::optional<RenderMeshIdentity> SourceMesh;
			RenderGeometry Geometry = RenderGeometry::Block;
			RenderShadingModel Shading = RenderShadingModel::Legacy;
		};
		struct alignas(16) InstanceBatchMaterial {
			glm::vec4 Color{},Values{},Flags{},Emissive{},Controls{},Samplers{},Projection{},Enabled{};
		};
		static_assert(sizeof(InstanceBatchMaterial)==128);

		OpaquePass(SDL_GPUDevice *gpu, SDL_GPUTextureFormat swapchainFormat, SDLRendererMetrics *Metrics)
			: LocalLights(gpu), VisibleInstances(gpu) {
			try {
				constexpr auto ProbeUsage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
				ProbeArrayShader = SDL_GPUTextureSupportsFormat(gpu, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
					SDL_GPU_TEXTURETYPE_CUBE_ARRAY, ProbeUsage);
				Shader.VertexFilepath = GetSDLShaderPath("opaque.vert");
				Shader.VertexUniformBufferCount = 2;
				Shader.VertexStorageBufferCount = 1;
				Shader.FragmentFilepath = GetSDLShaderPath(ProbeArrayShader ? "opaque.frag" : "opaque-portable.frag");
				Shader.FragmentUniformBufferCount = 1;
				Shader.FragmentSamplerCount = 14;
				Shader.FragmentStorageBufferCount = 3;
				OutputMode = swapchainFormat == SDLHdrSceneFormat ? 2.0f :
					SDLTargetEncodesSrgb(swapchainFormat) ? 0.0f : 1.0f;
				InstanceColorFormat = swapchainFormat;
				Shader.Init(gpu, Metrics);
				auto Builder = SDLPipelineBuilder()
					.SetVertexShader(Shader.VertexShader)
					.SetFragmentShader(Shader.FragmentShader)
					.SetVertexTintEnabled(true)
					.SetColorEnabled(true)
					.SetColorFormat(swapchainFormat)
					.SetBlendingEnabled(false)
					.SetDepthEnabled(true)
					.SetDepthFormat(SDLSceneDepthFormat);
				Pipeline = Builder.Build(gpu, Metrics);
				auto DoubleSidedInfo = Builder.BuildInfo();
				DoubleSidedInfo.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
				DoubleSidedPipeline = SDL_CreateGPUGraphicsPipeline(gpu, &DoubleSidedInfo);
				if (DoubleSidedPipeline && Metrics) ++Metrics->PipelineCreations;
				Builder.SetBlendingEnabled(true);
				auto BlendedInfo = Builder.BuildInfo();
				BlendedInfo.depth_stencil_state.enable_depth_write = false;
				BlendedPipeline = SDL_CreateGPUGraphicsPipeline(gpu, &BlendedInfo);
				if (BlendedPipeline && Metrics) ++Metrics->PipelineCreations;
				BlendedInfo.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
				BlendedDoubleSidedPipeline = SDL_CreateGPUGraphicsPipeline(gpu, &BlendedInfo);
				if (BlendedDoubleSidedPipeline && Metrics) ++Metrics->PipelineCreations;
				if (!Pipeline || !DoubleSidedPipeline || !BlendedPipeline || !BlendedDoubleSidedPipeline)
					throw std::runtime_error(std::format("Failed to create material rendering resources: {}", SDL_GetError()));
				const auto *Driver = SDL_GetGPUDeviceDriver(gpu);
				GroupingSupported = Driver && std::string_view(Driver) == "vulkan";
			} catch (...) {
				Destroy(gpu);
				throw;
			}
		};

		void Destroy(SDL_GPUDevice *Gpu) override {
			Water.Destroy(Gpu);
			for (auto &Variant : SurfacePipelines) {
				if (Variant.Single) SDL_ReleaseGPUGraphicsPipeline(Gpu, Variant.Single);
				if (Variant.Double) SDL_ReleaseGPUGraphicsPipeline(Gpu, Variant.Double);
				Variant.Single = nullptr; Variant.Double = nullptr;
				Variant.Shader.Destroy(Gpu);
			}
			ScreenOcclusion.Destroy(Gpu);
			for (auto **Resource : {&OcclusionDepthPipeline, &OcclusionDepthDoubleSidedPipeline,
				&OcclusionTerrainPipeline, &OcclusionTerrainDoubleSidedPipeline}) {
				if (*Resource) SDL_ReleaseGPUGraphicsPipeline(Gpu, *Resource);
				*Resource = nullptr;
			}
			OcclusionDepthShader.Destroy(Gpu);
			OcclusionTerrainShader.Destroy(Gpu);
			if (TerrainPipeline) SDL_ReleaseGPUGraphicsPipeline(Gpu, TerrainPipeline);
			if (TerrainDoubleSidedPipeline) SDL_ReleaseGPUGraphicsPipeline(Gpu, TerrainDoubleSidedPipeline);
			TerrainPipeline = nullptr;
			TerrainDoubleSidedPipeline = nullptr;
			TerrainShader.Destroy(Gpu);
			LocalLights.Destroy();
			VisibleInstances.Destroy();
			if (InstancedPipeline) SDL_ReleaseGPUGraphicsPipeline(Gpu, InstancedPipeline);
			if (InstancedDoubleSidedPipeline) SDL_ReleaseGPUGraphicsPipeline(Gpu, InstancedDoubleSidedPipeline);
			InstancedPipeline = nullptr;
			InstancedDoubleSidedPipeline = nullptr;
			InstancedShader.Destroy(Gpu);
			if (DoubleSidedPipeline) SDL_ReleaseGPUGraphicsPipeline(Gpu, DoubleSidedPipeline);
			if (BlendedPipeline) SDL_ReleaseGPUGraphicsPipeline(Gpu, BlendedPipeline);
			if (BlendedDoubleSidedPipeline) SDL_ReleaseGPUGraphicsPipeline(Gpu, BlendedDoubleSidedPipeline);
			DoubleSidedPipeline = nullptr;
			BlendedPipeline = nullptr;
			BlendedDoubleSidedPipeline = nullptr;
			SDLRenderPass::Destroy(Gpu);
		}

		void OnFrameSubmitted() override {
			VisibleInstances.OnFrameSubmitted();
			Water.OnFrameSubmitted();
		}
		void OnFrameAborted() override {
			VisibleInstances.OnFrameAborted();
			Water.OnFrameAborted();
			InstancePreparationValid = false;
		}

		SDL_GPURenderPass *Draw(SDL_GPUDevice *gpu, SDLFrameContext &context) override {
			Water.Prepare(gpu, InstanceColorFormat, context);
			if (context.Projection.GetFrame().BoundedVisualPreparation && context.TextureResources->GetTerrainBlendReadyCount())
				(void)EnsureTerrainPipeline(gpu, context.Metrics);
			RejectSceneEnvelope = false;
			if (context.EnableSceneEnvelope) {
				const auto Result = context.Projection.GetSceneEnvelope();
				if (context.Metrics && Result.Rebuilt) {
					context.Metrics->EnvelopeBuildNanoseconds += Result.BuildNanoseconds;
					++context.Metrics->EnvelopeRebuilds;
				}
				if (Result.Envelope && OutsideSceneEnvelope(GetClipPlanes(context.Projection.GetFrame().Camera), *Result.Envelope)) {
					RejectSceneEnvelope = true;
					if (context.Metrics) {
						++context.Metrics->EnvelopeRejections;
						context.Metrics->CameraCulledObjects += Result.Envelope->VisibleObjects;
					}
				}
			}
			VisibilityQuery.Candidates.clear(); VisibilityQuery.Statistics={};
			IndexedVisibility = !RejectSceneEnvelope && context.Projection.QueryVisibility(
				GetClipPlanes(context.Projection.GetFrame().Camera), VisibilityQuery, context.VisibilityMode);
			if (context.Metrics) context.Metrics->Visibility = VisibilityQuery.Statistics;
			SDL_GPUColorTargetInfo colorTarget = {
				.texture = context.GetSceneColorTexture(),
				.load_op = context.ClearPresentationColor ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD,
				.store_op = SDL_GPU_STOREOP_STORE,
			};

			SDL_GPUDepthStencilTargetInfo depthTarget = {
				.texture = context.DepthTexture,
				.clear_depth = 1.0f,
				.load_op = SDL_GPU_LOADOP_CLEAR,
				.store_op = context.PreserveSceneDepth ? SDL_GPU_STOREOP_STORE : SDL_GPU_STOREOP_DONT_CARE,
				.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE,
				.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE,
			};

			SDL_GPUTextureSamplerBinding shadowBinding{
				.texture = context.ShadowMapTexture,
				.sampler = context.ShadowSampler,
			};

			auto *White = context.TextureResources->GetWhiteTexture();
			LocalLights.Prepare(context.Projection.GetFrame(), context.Metrics, context.SpotShadowAtlas);
			if (!RejectSceneEnvelope && context.EnableInstancing && context.InstanceResources &&
				context.InstanceResources->GetBuffer() && EnsureInstancedPipeline(gpu, context.Metrics)) {
				try {
					const auto InstanceStart = std::chrono::steady_clock::now();
					PrepareInstanceBatches(context);
					if (context.Metrics) context.Metrics->LastInstancePreparationNanoseconds =
						std::chrono::duration_cast<std::chrono::nanoseconds>(
							std::chrono::steady_clock::now() - InstanceStart).count();
				}
				catch (const std::exception &Error) {
					LOG_WARN(App, "[Renderer:Instances] Disabled optional instancing: %s", Error.what());
					VisibleInstances.OnFrameAborted();
					InstancingDisabled = true;
					InstanceActions.clear();
					InstanceBatches.clear();
					LogicalInstanceActions.clear();
				}
			} else {
				InstancePreparationValid = false;
				InstanceActions.clear();
				InstanceBatches.clear();
				LogicalInstanceActions.clear();
			}
			const auto OcclusionStart = std::chrono::steady_clock::now();
			if (context.Metrics) context.Metrics->LastOcclusionRecordingNanoseconds = 0;
			if (ScreenOcclusion.Prepare(gpu, context) && EnsureOcclusionDepthPipelines(gpu, context.Metrics)) {
				const SDL_GPUColorTargetInfo DepthColor{.texture = ScreenOcclusion.Depth,
					.clear_color = {1, 0, 0, 1}, .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_STORE};
				const SDL_GPUDepthStencilTargetInfo DepthStencil{.texture = ScreenOcclusion.DepthStencil,
					.clear_depth = 1, .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_DONT_CARE,
					.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE, .stencil_store_op = SDL_GPU_STOREOP_DONT_CARE};
				auto *DepthPass = SDL_BeginGPURenderPass(context.Commands, &DepthColor, 1, &DepthStencil);
				if (DepthPass) {
					try { DrawWorld(gpu, DepthPass, context, shadowBinding, White, true); }
					catch (...) { SDL_EndGPURenderPass(DepthPass); throw; }
					SDL_EndGPURenderPass(DepthPass);
					ScreenOcclusion.Evaluate(context);
				}
				if (context.Metrics) context.Metrics->LastOcclusionRecordingNanoseconds =
					std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - OcclusionStart).count();
			}
			auto *Pass = SDL_BeginGPURenderPass(context.Commands, &colorTarget, 1, &depthTarget);
			if (!Pass) throw std::runtime_error("[Renderer:Material] Could not begin the world render pass");
			try {
				DrawWorld(gpu, Pass, context, shadowBinding, White);
			} catch (...) {
				OpaqueBatch.clear();
				CoverageGrid.Clear();
				TransparentDraws.clear();
				SDL_EndGPURenderPass(Pass);
				throw;
			}
			return Pass;
		}

	  private:
		std::array<std::uint8_t, sizeof(WorldUniforms)> DiagnosticWorldUniforms{};
		bool DiagnosticWorldUniformsValid = false;
		SDLImageBasedLightingBindings DiagnosticEnvironment;
		SDLReflectionProbeBindings DiagnosticProbes;
		SDL_GPUBuffer *DiagnosticEffectiveRecordBuffer = nullptr;
	  public:
		void CollectIblDeviceCapture(SDLIblDeviceCapture &Capture, SDL_GPUCommandBuffer *) const override {
			Capture.Metadata["OpaqueBindings"] = {{"ProbeArrayShader", ProbeArrayShader},
				{"WorldUniformsValid", DiagnosticWorldUniformsValid}, {"GlobalEnabled", DiagnosticEnvironment.Enabled},
				{"GlobalReflectionMaxLod", DiagnosticEnvironment.ReflectionMaxLod},
				{"Irradiance", SDLIblDeviceCapture::Binding(DiagnosticEnvironment.Irradiance)},
				{"Reflections", SDLIblDeviceCapture::Binding(DiagnosticEnvironment.Reflections)},
				{"EffectiveBrdf", SDLIblDeviceCapture::Binding(DiagnosticEnvironment.BrdfLut)},
				{"ProbeIrradiance", SDLIblDeviceCapture::Binding(ProbeArrayShader ? DiagnosticProbes.Irradiance : DiagnosticEnvironment.Irradiance)},
				{"ProbeReflections", SDLIblDeviceCapture::Binding(ProbeArrayShader ? DiagnosticProbes.Reflections : DiagnosticEnvironment.Reflections)},
				{"ProbeRecordBuffer", SDLIblDeviceCapture::Handle(DiagnosticEffectiveRecordBuffer)},
				{"ProbeCount", DiagnosticProbes.Count}};
			if (DiagnosticWorldUniformsValid) Capture.Cpu("OpaqueWorldUniformsCpu", DiagnosticWorldUniforms);
		}
	  private:
		bool EnsureOcclusionDepthPipelines(SDL_GPUDevice *Gpu, SDLRendererMetrics *Metrics) {
			if (OcclusionDepthPipeline && OcclusionDepthDoubleSidedPipeline && OcclusionTerrainPipeline && OcclusionTerrainDoubleSidedPipeline) return true;
			if (OcclusionDepthFailed) return false;
			try {
				for (unsigned Terrain = 0; Terrain < 2; ++Terrain) {
					auto &DepthShader = Terrain ? OcclusionTerrainShader : OcclusionDepthShader;
					DepthShader.VertexFilepath = GetSDLShaderPath("opaque.vert");
					DepthShader.VertexUniformBufferCount = 2;
					DepthShader.VertexStorageBufferCount = 1;
					DepthShader.FragmentFilepath = GetSDLShaderPath(Terrain ? "occlusion-depth-terrain.frag" : "occlusion-depth.frag");
					DepthShader.FragmentUniformBufferCount = Terrain ? 2 : 1;
					DepthShader.FragmentSamplerCount = Terrain ? 15 : 14;
					DepthShader.FragmentStorageBufferCount = 3;
					DepthShader.Init(Gpu, Metrics);
					auto Builder = SDLPipelineBuilder().SetVertexShader(DepthShader.VertexShader).SetFragmentShader(DepthShader.FragmentShader)
						.SetVertexTintEnabled(true).SetColorEnabled(true).SetColorFormat(SDL_GPU_TEXTUREFORMAT_R32_FLOAT)
						.SetDepthEnabled(true).SetDepthFormat(SDLSceneDepthFormat);
					auto *&Single = Terrain ? OcclusionTerrainPipeline : OcclusionDepthPipeline;
					auto *&Double = Terrain ? OcclusionTerrainDoubleSidedPipeline : OcclusionDepthDoubleSidedPipeline;
					Single = Builder.Build(Gpu, Metrics);
					auto Info = Builder.BuildInfo(); Info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
					Double = SDL_CreateGPUGraphicsPipeline(Gpu, &Info);
					if (Double && Metrics) ++Metrics->PipelineCreations;
					if (!Single || !Double) throw std::runtime_error(SDL_GetError());
				}
				return true;
			} catch (const std::exception &Error) {
				OcclusionDepthFailed = true;
				LOG_WARN(App, "[Renderer:Occlusion] Optional depth path unavailable: %s", Error.what());
				ScreenOcclusion.Disable(Gpu, Metrics);
				return false;
			}
		}
		// Optional color-only variants. Creation is demanded by an eligible draw,
		// never by construction, depth rendering or an Off/UV-only frame.
		bool EnsureSurfacePipeline(SDL_GPUDevice *Gpu, SDLRendererMetrics *Metrics, unsigned Index) {
			auto &Variant = SurfacePipelines[Index];
			if (Variant.Single && Variant.Double) return true;
			if (Variant.Failed) return false;
			try {
				const bool Terrain = Index == 1, Instanced = Index == 2;
				auto &Source = Variant.Shader;
				Source.VertexFilepath = GetSDLShaderPath(Instanced ? "opaque-instanced.vert" : "opaque.vert");
				Source.VertexUniformBufferCount = 2;
				Source.VertexStorageBufferCount = Instanced ? 3 : 1;
				Source.FragmentFilepath = GetSDLShaderPath(Terrain
					? (ProbeArrayShader ? "surface-terrain-blend.frag" : "surface-terrain-blend-portable.frag")
					: (ProbeArrayShader ? "surface-opaque.frag" : "surface-opaque-portable.frag"));
				Source.FragmentUniformBufferCount = Terrain ? 2 : 1;
				Source.FragmentSamplerCount = Terrain ? 15 : 14;
				Source.FragmentStorageBufferCount = 3;
				Source.Init(Gpu, Metrics);
				auto Builder = SDLPipelineBuilder().SetVertexShader(Source.VertexShader).SetFragmentShader(Source.FragmentShader)
					.SetVertexTintEnabled(true).SetColorEnabled(true).SetColorFormat(InstanceColorFormat)
					.SetBlendingEnabled(false).SetDepthEnabled(true).SetDepthFormat(SDLSceneDepthFormat);
				Variant.Single = Builder.Build(Gpu, Metrics);
				auto Double = Builder.BuildInfo();
				Double.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
				Variant.Double = SDL_CreateGPUGraphicsPipeline(Gpu, &Double);
				if (Variant.Double && Metrics) ++Metrics->PipelineCreations;
				if (!Variant.Single || !Variant.Double) throw std::runtime_error(SDL_GetError());
				return true;
			} catch (const std::exception &Error) {
				if (Variant.Single) SDL_ReleaseGPUGraphicsPipeline(Gpu, Variant.Single);
				if (Variant.Double) SDL_ReleaseGPUGraphicsPipeline(Gpu, Variant.Double);
				Variant.Single = nullptr; Variant.Double = nullptr;
				Variant.Shader.Destroy(Gpu);
				Variant.Failed = true;
				LOG_WARN(App, "[Renderer:SurfaceVariation] Optional variant %u unavailable; using original mapping: %s", Index, Error.what());
				return false;
			}
		}

		bool EnsureTerrainPipeline(SDL_GPUDevice *Gpu, SDLRendererMetrics *Metrics) {
			if (TerrainPipeline) return true;
			if (TerrainPipelineFailed) return false;
			try {
				TerrainShader.VertexFilepath = GetSDLShaderPath("opaque.vert");
				TerrainShader.VertexUniformBufferCount = 2;
				TerrainShader.VertexStorageBufferCount = 1;
				TerrainShader.FragmentFilepath = GetSDLShaderPath(ProbeArrayShader ? "terrain-blend.frag" : "terrain-blend-portable.frag");
				TerrainShader.FragmentUniformBufferCount = 2;
				TerrainShader.FragmentSamplerCount = 15;
				TerrainShader.FragmentStorageBufferCount = 3;
				TerrainShader.Init(Gpu, Metrics);
				auto Builder = SDLPipelineBuilder().SetVertexShader(TerrainShader.VertexShader)
					.SetFragmentShader(TerrainShader.FragmentShader).SetVertexTintEnabled(true).SetColorEnabled(true)
					.SetColorFormat(InstanceColorFormat).SetBlendingEnabled(false).SetDepthEnabled(true).SetDepthFormat(SDLSceneDepthFormat);
				TerrainPipeline = Builder.Build(Gpu, Metrics);
				auto DoubleSided = Builder.BuildInfo();
				DoubleSided.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
				TerrainDoubleSidedPipeline = SDL_CreateGPUGraphicsPipeline(Gpu, &DoubleSided);
				if (TerrainDoubleSidedPipeline && Metrics) ++Metrics->PipelineCreations;
				if (!TerrainPipeline || !TerrainDoubleSidedPipeline) throw std::runtime_error(SDL_GetError());
				return true;
			} catch (const std::exception &Error) {
				if (TerrainPipeline) SDL_ReleaseGPUGraphicsPipeline(Gpu, TerrainPipeline);
				if (TerrainDoubleSidedPipeline) SDL_ReleaseGPUGraphicsPipeline(Gpu, TerrainDoubleSidedPipeline);
				TerrainPipeline = nullptr; TerrainDoubleSidedPipeline = nullptr;
				TerrainShader.Destroy(Gpu);
				TerrainPipelineFailed = true;
				LOG_WARN(App, "[Render:TerrainBlend] Optional material pipeline unavailable; retaining supported fallback: %s", Error.what());
				return false;
			}
		}

		bool EnsureInstancedPipeline(SDL_GPUDevice *Gpu, SDLRendererMetrics *Metrics) {
			if (InstancingDisabled) return false;
			if (InstancedPipeline && InstancedDoubleSidedPipeline) return true;
			if (InstancedPipelineFailed) return false;
			try {
				InstancedShader.VertexFilepath = GetSDLShaderPath("opaque-instanced.vert");
				InstancedShader.VertexUniformBufferCount = 2;
				InstancedShader.VertexStorageBufferCount = 3;
				InstancedShader.FragmentFilepath = GetSDLShaderPath(
					ProbeArrayShader ? "opaque.frag" : "opaque-portable.frag");
				InstancedShader.FragmentUniformBufferCount = 1;
				InstancedShader.FragmentSamplerCount = 14;
				InstancedShader.FragmentStorageBufferCount = 3;
				InstancedShader.Init(Gpu, Metrics);
				auto Builder = SDLPipelineBuilder()
					.SetVertexShader(InstancedShader.VertexShader)
					.SetFragmentShader(InstancedShader.FragmentShader)
					.SetVertexTintEnabled(true)
					.SetColorEnabled(true)
					.SetColorFormat(InstanceColorFormat)
					.SetBlendingEnabled(false)
					.SetDepthEnabled(true)
					.SetDepthFormat(SDLSceneDepthFormat);
				InstancedPipeline = Builder.Build(Gpu, Metrics);
				auto DoubleSided = Builder.BuildInfo();
				DoubleSided.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
				InstancedDoubleSidedPipeline = SDL_CreateGPUGraphicsPipeline(Gpu, &DoubleSided);
				if (InstancedDoubleSidedPipeline && Metrics) ++Metrics->PipelineCreations;
				if (!InstancedPipeline || !InstancedDoubleSidedPipeline)
					throw std::runtime_error(std::format("Could not create instanced pipelines: {}", SDL_GetError()));
				return true;
			} catch (const std::exception &Error) {
				LOG_WARN(App, "[Renderer:Instances] Disabled optional instancing: %s", Error.what());
				if (InstancedPipeline) SDL_ReleaseGPUGraphicsPipeline(Gpu, InstancedPipeline);
				if (InstancedDoubleSidedPipeline) SDL_ReleaseGPUGraphicsPipeline(Gpu, InstancedDoubleSidedPipeline);
				InstancedPipeline = nullptr;
				InstancedDoubleSidedPipeline = nullptr;
				InstancedShader.Destroy(Gpu);
				InstancedPipelineFailed = true;
				return false;
			}
		}

		bool RevalidateInstanceBatches(SDLFrameContext &Context) {
			const auto Planes = GetClipPlanes(Context.Projection.GetFrame().Camera);
			const auto Check = [&](std::size_t Position, const RenderProjectedObject &Projected,
				const RenderAnimationPoseUpdate *Pose, const RenderBounds *MeshBounds) {
				if (Position >= InstanceActions.size()) return false;
				const auto Action = InstanceActions[Position];
				// An ordinary draw remains a barrier and resolves its current values
				// through DrawWorld. It need not join a retained optional group.
				if (Action == -1) return true;
				if (!Projected.Visible || !HasCameraContribution(Projected.Item)) return false;
				const auto *Bounds = Projected.Mesh ? MeshBounds : &PrimitiveBounds;
				const bool TestFrustum = Bounds && (!Pose || Pose->Mode != RenderAnimationSkinningMode::GpuPalette);
				const bool Culled = TestFrustum && OutsideView(Planes, Projected.Item.ModelMatrix, *Bounds);
				if (TestFrustum && Context.Metrics) ++Context.Metrics->Visibility.LocalFrustumTests;
				if (Action == CulledInstanceAction) return Culled;
				if (Culled || Pose || Projected.GeometryVariants ||
					(Projected.Primitives && Projected.Primitives->size() != 1)) return false;
				// Other members encode their batch index below -3. The first member
				// keeps its nonnegative draw action and original map ordinal.
				const auto Index = Action >= 0 ? Action : -Action - 4;
				if (Index < 0 || static_cast<std::size_t>(Index) >= InstanceBatches.size()) return false;
				const auto &Batch = InstanceBatches[static_cast<std::size_t>(Index)];
				if (Batch.LogicalMaterial || Projected.Mesh != Batch.SourceMesh ||
					(!Projected.Mesh && Projected.Item.Geometry != Batch.Geometry) ||
					!Batch.Mesh || !Batch.Mesh->VertexBuffer || !Batch.Mesh->IndexBuffer ||
					!Batch.Mesh->ImmutablePositionBounds) return false;
				const auto &Material = Projected.Primitives ? Projected.Primitives->front().Material : Projected.Material;
				const auto First = Projected.Primitives ? Projected.Primitives->front().FirstIndex : 0;
				const auto Count = Projected.Primitives ? Projected.Primitives->front().IndexCount : Batch.Mesh->IndexCount;
				return HasCameraContribution(Material) && Material.OpacityMode == RenderOpacityMode::Opaque &&
					!Material.BaseColorTexture && !Material.NormalTexture && !Material.MetallicRoughnessTexture &&
					!Material.EmissiveTexture && !Material.OcclusionTexture && Material.WorldTextureScale <= 0.f &&
					Material.DoubleSided == Batch.DoubleSided && Material.ShadingModel == Batch.Shading &&
					First == Batch.FirstIndex && Count == Batch.IndexCount;
			};
			if (IndexedVisibility) {
				if (VisibilityQuery.Candidates.size() != PreparedCandidateOrdinals.size()) return false;
				for (std::size_t Index = 0; Index < VisibilityQuery.Candidates.size(); ++Index) {
					const auto &Candidate = VisibilityQuery.Candidates[Index];
					const auto &Record = Candidate.Traversal;
					if (Candidate.Ordinal != PreparedCandidateOrdinals[Index] ||
						!Check(Candidate.Ordinal, *Record.Projected, Record.Pose, Record.MeshBounds)) return false;
				}
			} else if (Context.UseCompactTraversal) {
				std::size_t Position = 0;
				for (const auto &Record : Context.Projection.GetCompactTraversal())
					if (!Check(Position++, *Record.Projected, Record.Pose, Record.MeshBounds)) return false;
			} else {
				std::size_t Position = 0;
				for (const auto &[Object, Projected] : Context.Projection.GetObjects()) {
					// Ordinary barriers need no redundant pose or bounds hash lookup.
					if (Position >= InstanceActions.size()) return false;
					if (InstanceActions[Position] == -1) { ++Position; continue; }
					const auto *Pose = Context.Projection.GetAnimationPose(Object);
					const auto *Bounds = Projected.Mesh ? Context.Projection.GetMeshBounds(*Projected.Mesh) : nullptr;
					if (!Check(Position++, Projected, Pose, Bounds)) return false;
				}
			}
			// LocalFrustumTests includes attempted work even on a failed validation;
			// CameraCulledObjects is still counted once by the final draw actions.
			return true;
		}

		void PrepareInstanceBatches(SDLFrameContext &Context) {
			using Clock = std::chrono::steady_clock;
			const auto &Camera = Context.Projection.GetFrame().Camera;
			const auto Revision = Context.InstanceResources->GetPreparationRevision();
			// Reuse only this owner's exact static camera/group result. Shared-view
			// mesh owners can change independently and retain the ordinary path.
			const bool Cacheable = Context.ReuseInstancePreparation &&
				Context.InstanceResources->IsPreparationReusable() && !Context.MeshResources.HasSharedResources();
			const bool SameKey = Cacheable && InstancePreparationValid && PreparedInstanceOwner == Context.InstanceResources &&
				PreparedProjection == &Context.Projection &&
				PreparedView == Camera.ViewMatrix && PreparedProjectionMatrix == Camera.ProjectionMatrix &&
				PreparedWidth == Context.Width && PreparedHeight == Context.Height &&
				PreparedVisibilityMode == Context.VisibilityMode &&
				PreparedIndexed == IndexedVisibility && PreparedCompact == Context.UseCompactTraversal &&
				PreparedContiguous == Context.UseContiguousInstancing;
			if (SameKey && PreparedInstanceRevision == Revision) {
				if (Context.Metrics) {
					++Context.Metrics->InstancePreparationReuses;
					Context.Metrics->LastInstanceTraversalNanoseconds = 0;
					Context.Metrics->LastInstanceCandidateNanoseconds = 0;
					Context.Metrics->LastInstanceVisibleUploadNanoseconds = 0;
				}
				return;
			}
			std::uint64_t RevalidationNanoseconds = 0;
			if (SameKey && Context.UseContiguousInstancing && GroupingSupported && !InstanceBatches.empty() &&
				PreparedStructureRevision == Context.InstanceResources->GetPreparationStructureRevision()) {
				InstancePreparationValid = false;
				const auto Start = Clock::now();
				const bool Valid = RevalidateInstanceBatches(Context);
				RevalidationNanoseconds = static_cast<std::uint64_t>(
					std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - Start).count());
				if (Valid) {
					PreparedInstanceRevision = Revision;
					InstancePreparationValid = true;
					if (Context.Metrics) {
						++Context.Metrics->InstancePreparationReuses;
						++Context.Metrics->InstancePreparationRevalidations;
						Context.Metrics->LastInstanceTraversalNanoseconds = 0;
						Context.Metrics->LastInstanceCandidateNanoseconds = RevalidationNanoseconds;
						Context.Metrics->LastInstanceVisibleUploadNanoseconds = 0;
					}
					return;
				}
				if (Context.Metrics) ++Context.Metrics->InstancePreparationRevalidationMisses;
			}
			InstancePreparationValid = false;
			if (Context.Metrics) ++Context.Metrics->InstancePreparationBuilds;
			// Rotate the one-in-128 sample across publications so batch boundaries do not
			// systematically occupy the same sampled position. The clocks stay off
			// the ordinary benchmark path.
			const bool SampleDetailed = Context.ProfileDetailed && Context.Metrics;
			const auto SampleOffset = Context.Projection.GetLastPublicationId() & 127u;
			const auto SampleElapsed = [](Clock::time_point Start) {
				return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
					Clock::now() - Start).count());
			};
			const auto TraversalStart = Clock::now();
			// The ordinary camera pass walks GetObjects() in its current map order.
			// Only request the derived vector when that pass will also use it.
			const auto *Ordered = Context.UseCompactTraversal ? &Context.Projection.GetCompactTraversal() : nullptr;
			const auto CandidateStart = Clock::now();
			if (Context.Metrics) Context.Metrics->LastInstanceTraversalNanoseconds =
				std::chrono::duration_cast<std::chrono::nanoseconds>(CandidateStart - TraversalStart).count();
			InstanceActions.assign(Context.Projection.GetObjects().size(), -1);
			InstanceBatches.clear();
			InstanceCoverageGrid.Clear();
			VisibleInstances.BeginFrame();
			const auto &Frame = Context.Projection.GetFrame();
			const auto Planes = GetClipPlanes(Frame.Camera);
			// A single-range instance draw preserves draw-major primitive order only
			// on Vulkan's strict rasterization path. Proof mode remains the control.
			const bool ContiguousOrder = Context.UseContiguousInstancing && GroupingSupported;
			std::optional<CoverageProjector> Projector;
			if (!ContiguousOrder && GroupingSupported && Context.Width && Context.Height) {
				const glm::dmat4 Projection(Frame.Camera.ProjectionMatrix), View(Frame.Camera.ViewMatrix);
				if (BoundedMatrix(Projection) && BoundedMatrix(View))
					Projector = CoverageProjector{Projection * View, Absolute(Projection) * Absolute(View),
						{0.25 / Context.Width, 0.25 / Context.Height}};
			}
			std::vector<std::pair<std::size_t, std::uint32_t>> Pending;
			Pending.reserve(MAX_OPAQUE_BATCH_OBJECTS);
			const SDLGpuMesh *PendingMesh = nullptr;
			std::uint32_t PendingFirst = 0, PendingCount = 0;
			bool PendingDoubleSided = false;
			RenderShadingModel PendingShading = RenderShadingModel::Legacy;
			std::optional<RenderMeshIdentity> PendingSourceMesh;
			RenderGeometry PendingGeometry = RenderGeometry::Block;
			const auto Flush = [&] {
				if (Pending.size() > 1) {
					const auto BatchIndex = static_cast<std::int32_t>(InstanceBatches.size());
					const auto FirstInstance = static_cast<std::uint32_t>(VisibleInstances.Size());
					for (const auto &[Position, Slot] : Pending) {
						InstanceActions[Position] = -BatchIndex - 4;
						(void)VisibleInstances.Append(Slot);
					}
					InstanceActions[Pending.front().first] = BatchIndex;
					InstanceBatches.push_back({PendingMesh, PendingFirst, PendingCount, FirstInstance,
						static_cast<std::uint32_t>(Pending.size()), PendingDoubleSided, nullptr,
						PendingSourceMesh, PendingGeometry, PendingShading});
				}
				Pending.clear();
				InstanceCoverageGrid.Clear();
			};
			const auto VisitCandidate = [&](std::size_t Position, ObjectId Object,
				const RenderProjectedObject &Projected, const RenderAnimationPoseUpdate *Pose,
				const RenderBounds *MeshBounds, bool Sampled) {
				if (Sampled) ++Context.Metrics->InstanceSampleObjects;
				if (!Projected.Visible || !HasCameraContribution(Projected.Item)) { Flush(); return; }
				const auto &Item = Projected.Item;
				const auto *Bounds = Projected.Mesh ? MeshBounds : &PrimitiveBounds;
				const auto CullStart = Sampled ? Clock::now() : Clock::time_point{};
				const bool TestFrustum = Bounds && (!Pose || Pose->Mode != RenderAnimationSkinningMode::GpuPalette);
				const bool Culled = TestFrustum && OutsideView(Planes, Item.ModelMatrix, *Bounds);
				if (TestFrustum && Context.Metrics) ++Context.Metrics->Visibility.LocalFrustumTests;
				if (Sampled && TestFrustum) {
					++Context.Metrics->InstanceSampleCullTests;
					Context.Metrics->LastInstanceSampleCullNanoseconds += SampleElapsed(CullStart);
				}
				if (Culled) {
					InstanceActions[Position] = CulledInstanceAction;
					return;
				}
				const auto EligibilityStart = Sampled ? Clock::now() : Clock::time_point{};
				const auto *Mesh = Projected.Mesh
					? Context.MeshResources.Find(*Projected.Mesh) : Context.MeshResources.Find(Item.Geometry);
				if (!Mesh || !Mesh->VertexBuffer || !Mesh->IndexBuffer || Pose || Projected.GeometryVariants ||
					(Item.CastShadow && !ContiguousOrder) || !Mesh->ImmutablePositionBounds ||
					(!ContiguousOrder && !Projector) ||
					(Projected.Primitives && Projected.Primitives->size() != 1)) {
					Flush();
					if (Sampled) {
						++Context.Metrics->InstanceSampleEligibilityChecks;
						Context.Metrics->LastInstanceSampleEligibilityNanoseconds += SampleElapsed(EligibilityStart);
					}
					return;
				}
				// Pose-bearing objects are excluded above. Static casters use the
				// already-recorded shadow pass and have no GPU-skinned pose receipt.
				const auto &Material = Projected.Primitives ? Projected.Primitives->front().Material : Projected.Material;
				if (!HasCameraContribution(Material)) { Flush(); return; }
				if (Material.OpacityMode != RenderOpacityMode::Opaque || Material.BaseColorTexture ||
					Material.NormalTexture || Material.MetallicRoughnessTexture || Material.EmissiveTexture ||
					Material.OcclusionTexture || Material.WorldTextureScale > 0.f) {
					Flush();
					if (Sampled) {
						++Context.Metrics->InstanceSampleEligibilityChecks;
						Context.Metrics->LastInstanceSampleEligibilityNanoseconds += SampleElapsed(EligibilityStart);
					}
					return;
				}
				if (Sampled) {
					++Context.Metrics->InstanceSampleEligibilityChecks;
					Context.Metrics->LastInstanceSampleEligibilityNanoseconds += SampleElapsed(EligibilityStart);
				}
				const auto SlotStart = Sampled ? Clock::now() : Clock::time_point{};
				const auto Slot = Context.InstanceResources->Find(Object);
				if (Sampled) {
					++Context.Metrics->InstanceSampleSlotLookups;
					Context.Metrics->LastInstanceSampleSlotNanoseconds += SampleElapsed(SlotStart);
				}
				if (!Slot) { Flush(); return; }
				const auto BatchStart = Sampled ? Clock::now() : Clock::time_point{};
				const auto First = Projected.Primitives ? Projected.Primitives->front().FirstIndex : 0;
				const auto Count = Projected.Primitives ? Projected.Primitives->front().IndexCount : Mesh->IndexCount;
				std::optional<OpaqueCoverage> Coverage;
				if (!ContiguousOrder) {
					Coverage = Projector->Project(Item.ModelMatrix, *Mesh->ImmutablePositionBounds);
					if (!Coverage || Coverage->CellCount() > MAX_CELLS_PER_OBJECT) {
						Flush();
						if (Sampled) {
							++Context.Metrics->InstanceSampleBatchAdmissions;
							Context.Metrics->LastInstanceSampleBatchNanoseconds += SampleElapsed(BatchStart);
						}
						return;
					}
				}
				if (!Pending.empty() && (Mesh != PendingMesh || First != PendingFirst || Count != PendingCount ||
					Material.DoubleSided != PendingDoubleSided || Material.ShadingModel != PendingShading)) Flush();
				if (Pending.size() == MAX_OPAQUE_BATCH_OBJECTS) Flush();
				if (!ContiguousOrder && !Pending.empty() &&
					InstanceCoverageGrid.Check(*Coverage, nullptr) != OpaqueCoverageGrid::Admission::Safe)
					Flush();
				if (Pending.empty()) {
					PendingMesh = Mesh;
					PendingFirst = First;
					PendingCount = Count;
					PendingDoubleSided = Material.DoubleSided;
					PendingShading = Material.ShadingModel;
					PendingSourceMesh = Projected.Mesh;
					PendingGeometry = Item.Geometry;
				}
				if (!ContiguousOrder) InstanceCoverageGrid.Add(*Coverage, static_cast<std::uint16_t>(Pending.size()));
				Pending.emplace_back(Position, *Slot);
				if (Sampled) {
					++Context.Metrics->InstanceSampleBatchAdmissions;
					Context.Metrics->LastInstanceSampleBatchNanoseconds += SampleElapsed(BatchStart);
				}
			};
			if (IndexedVisibility) {
				for (const auto &Candidate : VisibilityQuery.Candidates) {
					const auto &Record=Candidate.Traversal;
					const bool Sampled=SampleDetailed && (Candidate.Ordinal & 127u)==SampleOffset;
					VisitCandidate(Candidate.Ordinal,Record.Object,*Record.Projected,Record.Pose,Record.MeshBounds,Sampled);
				}
			} else if (Ordered) {
				for (std::size_t Position = 0; Position < Ordered->size(); ++Position) {
					const auto &Record = (*Ordered)[Position];
					const bool Sampled = SampleDetailed && (Position & 127u) == SampleOffset;
					VisitCandidate(Position, Record.Object, *Record.Projected, Record.Pose, Record.MeshBounds, Sampled);
				}
			} else {
				std::size_t Position = 0;
				for (const auto &[Object, Projected] : Context.Projection.GetObjects()) {
					const bool Sampled = SampleDetailed && (Position & 127u) == SampleOffset;
					const auto SourceStart = Sampled ? Clock::now() : Clock::time_point{};
					const auto *Pose = Context.Projection.GetAnimationPose(Object);
					const auto *MeshBounds = Projected.Mesh
						? Context.Projection.GetMeshBounds(*Projected.Mesh) : nullptr;
					if (Sampled) Context.Metrics->LastInstanceSampleSourceNanoseconds += SampleElapsed(SourceStart);
					VisitCandidate(Position++, Object, Projected, Pose, MeshBounds, Sampled);
				}
			}
			Flush();
			// Logical source draws preserve their publication order. Only adjacent
			// identical descriptor/material ranges coalesce; no opaque reorder proof
			// or ObjectId alias is introduced for derived source instances.
			LogicalInstanceActions.clear();
			std::vector<std::pair<std::uint64_t,std::uint32_t>> LogicalPending;
			const SDLGpuMesh *LogicalMesh=nullptr;
			const RenderMaterialState *LogicalMaterial=nullptr;
			const auto FlushLogical=[&] {
				if(LogicalPending.size()>1 && VisibleInstances.Size()+LogicalPending.size()<=SDLInstanceRecordCache::MaximumRecords) {
					const auto BatchIndex=static_cast<std::int32_t>(InstanceBatches.size());
					const auto First=static_cast<std::uint32_t>(VisibleInstances.Size());
					for(const auto &[Id,Slot]:LogicalPending){LogicalInstanceActions[Id]=-2;(void)VisibleInstances.Append(Slot);}
					LogicalInstanceActions[LogicalPending.front().first]=BatchIndex;
					InstanceBatches.push_back({LogicalMesh,0,LogicalMesh->IndexCount,First,
						static_cast<std::uint32_t>(LogicalPending.size()),LogicalMaterial->DoubleSided,LogicalMaterial});
				}
				LogicalPending.clear();
				InstanceCoverageGrid.Clear();
			};
			for(const auto &Draw:Context.Projection.GetBlockGridDraws()) {
				if(!GroupingSupported || !Draw.LogicalInstance || !Draw.Visible || !Draw.Mesh ||
					Draw.GeometryVariants || !HasCameraContribution(Draw.Item)) {FlushLogical();continue;}
				const auto *Material=Draw.Primitives&&!Draw.Primitives->empty()?&Draw.Primitives->front().Material:&Draw.Material;
				const bool Uniform=!Draw.Primitives||(!Draw.Primitives->empty()&&std::ranges::all_of(*Draw.Primitives,[&](const auto &P){return P.Material==*Material;}));
				const auto *Mesh=Context.MeshResources.Find(*Draw.Mesh);
				const auto Slot=Context.InstanceResources->FindLogical(Draw.LogicalInstance);
				const auto *Bounds=Context.Projection.GetMeshBounds(*Draw.Mesh);
				if(!Uniform || !Mesh || !Mesh->VertexBuffer || !Mesh->IndexBuffer || !Slot || !Bounds ||
					Mesh->TerrainBlend || Material->OpacityMode==RenderOpacityMode::Transparent || !HasCameraContribution(*Material)) {FlushLogical();continue;}
				if(OutsideView(Planes,Draw.Item.ModelMatrix,*Bounds)) {FlushLogical();LogicalInstanceActions[Draw.LogicalInstance]=CulledInstanceAction;continue;}
				std::optional<OpaqueCoverage> Coverage;
				if (!ContiguousOrder) {
					if (!Projector || !Mesh->ImmutablePositionBounds) {FlushLogical();continue;}
					Coverage=Projector->Project(Draw.Item.ModelMatrix,*Mesh->ImmutablePositionBounds);
					if (!Coverage || Coverage->CellCount()>MAX_CELLS_PER_OBJECT) {FlushLogical();continue;}
					if (!LogicalPending.empty() && InstanceCoverageGrid.Check(*Coverage,nullptr)!=OpaqueCoverageGrid::Admission::Safe) FlushLogical();
				}
				if(!LogicalPending.empty()&&(Mesh!=LogicalMesh||*Material!=*LogicalMaterial||LogicalPending.size()==MAX_OPAQUE_BATCH_OBJECTS)) FlushLogical();
				if(LogicalPending.empty()){LogicalMesh=Mesh;LogicalMaterial=Material;}
				if (!ContiguousOrder) InstanceCoverageGrid.Add(*Coverage,static_cast<std::uint16_t>(LogicalPending.size()));
				LogicalPending.emplace_back(Draw.LogicalInstance,*Slot);
			}
			FlushLogical();
			const auto UploadStart = Clock::now();
			if (Context.Metrics) Context.Metrics->LastInstanceCandidateNanoseconds =
				std::chrono::duration_cast<std::chrono::nanoseconds>(UploadStart - CandidateStart).count() + RevalidationNanoseconds;
			if (!InstanceBatches.empty()) VisibleInstances.Upload(Context.Commands, Context.Metrics);
			if (Context.Metrics) Context.Metrics->LastInstanceVisibleUploadNanoseconds =
				std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - UploadStart).count();
			PreparedInstanceOwner = Context.InstanceResources;
			PreparedProjection = &Context.Projection;
			PreparedInstanceRevision = Revision;
			PreparedStructureRevision = Context.InstanceResources->GetPreparationStructureRevision();
			PreparedView = Camera.ViewMatrix;
			PreparedProjectionMatrix = Camera.ProjectionMatrix;
			PreparedWidth = Context.Width;
			PreparedHeight = Context.Height;
			PreparedVisibilityMode = Context.VisibilityMode;
			PreparedIndexed = IndexedVisibility;
			PreparedCandidateOrdinals.clear();
			if (Cacheable && IndexedVisibility) {
				PreparedCandidateOrdinals.reserve(VisibilityQuery.Candidates.size());
				for (const auto &Candidate : VisibilityQuery.Candidates) PreparedCandidateOrdinals.push_back(Candidate.Ordinal);
			}
			PreparedCompact = Context.UseCompactTraversal;
			PreparedContiguous = Context.UseContiguousInstancing;
			InstancePreparationValid = Cacheable;
			if (Context.Metrics) Context.Metrics->InstancePreparationCapacityBytes =
				InstanceActions.capacity() * sizeof(InstanceActions.front()) +
				InstanceBatches.capacity() * sizeof(InstanceBatch) +
				PreparedCandidateOrdinals.capacity() * sizeof(PreparedCandidateOrdinals.front());
		}

		void DrawWorld(SDL_GPUDevice *Gpu, SDL_GPURenderPass *Pass, SDLFrameContext &Context, SDL_GPUTextureSamplerBinding ShadowBinding,
			SDL_GPUTexture *White, bool DepthOnly = false) {
			using Clock = std::chrono::steady_clock;
			const bool Detailed = Context.ProfileDetailed && Context.Metrics;
			const auto ElapsedNanoseconds = [](Clock::time_point Start) {
				return static_cast<std::uint64_t>(
					std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - Start).count());
			};
			const auto &Frame = Context.Projection.GetFrame();
			const auto &Environment = Frame.Environment;
			const auto EnvironmentAngle = glm::radians(Environment.EnvironmentRotation);
			WorldUniforms Uniforms{
				.ViewMatrix = Frame.Camera.ViewMatrix,
				.ProjectionMatrix = Context.CameraProjection,
				.ShadowBiasMatrix = SHADOW_BIAS_MATRIX * Context.ShadowMatrix,
				.SunDirectionIntensity = glm::vec4(Environment.SunDirection, Environment.SunIntensity),
				.AmbientExposure = glm::vec4(Environment.AmbientColor, Environment.ExposureMultiplier),
				.SunColorFogEnabled = glm::vec4(Environment.SunColor, Environment.Fog.Enabled ? 1.0f : 0.0f),
				.FogColorStart = glm::vec4(Environment.Fog.Color, Environment.Fog.Start),
				.CameraPositionFogEnd = glm::vec4(Frame.Camera.Position, Environment.Fog.End),
				.EnvironmentLighting = glm::vec4(Context.EnvironmentLighting.Enabled ? 1.0f : 0.0f,
					Context.EnvironmentLighting.ReflectionMaxLod, Environment.IblIntensity,
					(Context.CascadedShadows ? Context.CascadeHasCasters : Context.LegacyHasCasters) ? 1.0f : 0.0f),
				.EnvironmentRotationTone = glm::vec4(std::sin(EnvironmentAngle), std::cos(EnvironmentAngle),
					Environment.ToneMapping == RenderToneMapping::Reinhard ? 1.0f : 0.0f, 0.0f),
				.LocalLighting = LocalLights.GetUniforms(),
			};
			PopulateSDLWorldShadows(Uniforms, Context);
			Uniforms.ProbeLighting = {static_cast<float>(Context.ReflectionProbes.Count), 6.0f, 0, 0};
			Uniforms.ScreenVisibility = {1.0f / Context.Width, 1.0f / Context.Height,
				ScreenOcclusion.Active && !DepthOnly ? 1.0f : 0.0f,
				Context.EffectsQuality.SurfaceVariation && !DepthOnly ? 1.0f : 0.0f};
			const auto &Atmosphere = Environment.Atmosphere;
			Uniforms.AtmosphereParameters = {Atmosphere.Enabled && Context.EffectsQuality.Atmosphere ? Atmosphere.Density : 0.0f,
				Atmosphere.Rayleigh, Atmosphere.Mie, Atmosphere.Anisotropy};
			Uniforms.HeightFogParameters = {Context.EffectsQuality.HeightFog ? Atmosphere.HeightFogDensity : 0.f, Atmosphere.HeightFogFalloff, Atmosphere.HeightFogBase, 0};
			if (!DepthOnly && SDLIblDeviceCapture::Enabled()) {
				std::memcpy(DiagnosticWorldUniforms.data(), &Uniforms, sizeof(Uniforms));
				DiagnosticWorldUniformsValid = true;
				DiagnosticEnvironment = Context.EnvironmentLighting;
				DiagnosticProbes = Context.ReflectionProbes;
				DiagnosticEffectiveRecordBuffer = ProbeArrayShader ? Context.ReflectionProbes.Records : LocalLights.GetBuffers()[0];
			}
			SDL_PushGPUVertexUniformData(Context.Commands, 0, &Uniforms, sizeof(Uniforms));
			SDL_PushGPUFragmentUniformData(Context.Commands, 0, &Uniforms, sizeof(Uniforms));

			const auto Planes = GetClipPlanes(Frame.Camera);
			SDL_GPUGraphicsPipeline *BoundPipeline = nullptr;
			const SDLGpuMesh *BoundMesh = nullptr;
			const RenderProjectedObject *BoundObject = nullptr;
			SDL_GPUBuffer *BoundPalette = nullptr;
			std::array<SDL_GPUTexture *, 5> BoundTextures{};
			std::array<SDL_GPUSampler *, 5> BoundSamplers{};
			const RenderMaterialState *ResolvedMaterial = nullptr;
			bool ResolvedTextured = false;
			bool ResolvedSurfaceEligible = false;
			std::array<bool, 5> ResolvedNativeSrgb{};
			auto *DefaultSampler = Context.MaterialSamplers->Get(Gpu, {}, false);
			const SDL_GPUTextureSamplerBinding VisibilityBinding{ScreenOcclusion.Active && !DepthOnly ? ScreenOcclusion.Visibility : White,
				ScreenOcclusion.Active && !DepthOnly ? ScreenOcclusion.Sampler : DefaultSampler};
			TransparentDraws.clear();

			const auto WrapMode = [](const RenderSamplerState &State) {
				return static_cast<float>(static_cast<unsigned>(State.WrapU) + 3u * static_cast<unsigned>(State.WrapV));
			};
			const auto FilterMode = [](const RenderSamplerState &State) {
				return static_cast<float>(SDLMaterialSamplers::UsesNearestMinFilter(State.MinFilter) +
					2u * (State.MagFilter == RenderTextureMagFilter::Nearest));
			};
			auto DrawPrimitive = [&](const WorldDraw &Draw, std::uint32_t FirstIndex, std::uint32_t IndexCount,
				const RenderMaterialState &Material, const RenderTerrainBlendRange *BlendRange = nullptr,
				const SDLTerrainBlendBinding *BlendBinding = nullptr) {
				if (!HasCameraContribution(Material)) return;
				const auto RecordingStart = Detailed ? Clock::now() : Clock::time_point{};
				const auto &Item = Draw.Object->Item;
				const bool Transparent = Material.OpacityMode == RenderOpacityMode::Transparent;
				if (DepthOnly && Transparent) return;
				auto *MaterialPipeline = Transparent
					? (Material.DoubleSided ? BlendedDoubleSidedPipeline : BlendedPipeline)
					: (Material.DoubleSided ? DoubleSidedPipeline : Pipeline);
				if (BlendRange) MaterialPipeline = Material.DoubleSided ? TerrainDoubleSidedPipeline : TerrainPipeline;
				if (!DepthOnly && Context.EffectsQuality.SurfaceVariation && !Transparent) {
					const bool Eligible = BlendRange
						? std::ranges::any_of(Draw.Mesh->TerrainBlend->Palette->Layers, [](const auto &Layer) { return SurfaceSamplerEligible(Layer.Material); })
						: SurfaceSamplerEligible(Material);
					const unsigned Variant = BlendRange ? 1u : 0u;
					if (Eligible && EnsureSurfacePipeline(Gpu, Context.Metrics, Variant)) {
						const auto &Selected = SurfacePipelines[Variant];
						MaterialPipeline = Material.DoubleSided ? Selected.Double : Selected.Single;
					}
				}
				if (DepthOnly) MaterialPipeline = BlendRange ? (Material.DoubleSided ? OcclusionTerrainDoubleSidedPipeline : OcclusionTerrainPipeline)
					: (Material.DoubleSided ? OcclusionDepthDoubleSidedPipeline : OcclusionDepthPipeline);
				if (MaterialPipeline != BoundPipeline) {
					SDL_BindGPUGraphicsPipeline(Pass, MaterialPipeline);
					const auto LightBuffers = LocalLights.GetBuffers();
					const std::array<SDL_GPUBuffer *, 3> FragmentBuffers{
						LightBuffers[0], LightBuffers[1],
						ProbeArrayShader ? Context.ReflectionProbes.Records : LightBuffers[0]};
					SDL_BindGPUFragmentStorageBuffers(Pass, 0, FragmentBuffers.data(), FragmentBuffers.size());
					BoundPipeline = MaterialPipeline;
					BoundMesh = nullptr;
					BoundObject = nullptr;
					BoundPalette = nullptr;
					BoundTextures = {};
					BoundSamplers = {};
					ResolvedMaterial = nullptr;
					if (Context.Metrics) ++Context.Metrics->PipelineSwitches;
				}
				if (Draw.Mesh != BoundMesh) {
					const SDL_GPUBufferBinding VertexBinding{.buffer = Draw.Mesh->VertexBuffer, .offset = 0};
					const SDL_GPUBufferBinding IndexBinding{.buffer = Draw.Mesh->IndexBuffer, .offset = 0};
					SDL_BindGPUVertexBuffers(Pass, 0, &VertexBinding, 1);
					SDL_BindGPUIndexBuffer(Pass, &IndexBinding, Draw.Mesh->IndexElementSize);
					BoundMesh = Draw.Mesh;
					ResolvedMaterial = nullptr; // Mask-view eligibility is mesh dependent.
					if (Context.Metrics) ++Context.Metrics->WorldGeometryBindings;
				}
				if (Draw.Object != BoundObject) {
					const auto Palette = Context.SkinPalettes.Find(Item.Object, Draw.Pose);
					if (Palette.Buffer != BoundPalette) {
						auto *PaletteBuffer = Palette.Buffer;
						SDL_BindGPUVertexStorageBuffers(Pass, 0, &PaletteBuffer, 1);
						BoundPalette = PaletteBuffer;
					}
					if (Palette.GpuSkinned) {
						const auto ShadowRevision = Context.ShadowPoseRevisions.find(Item.Object);
						if (ShadowRevision != Context.ShadowPoseRevisions.end()) {
							if (Context.Metrics) ++Context.Metrics->ShadowPoseChecks;
							if (ShadowRevision->second != Palette.PoseRevision) {
								if (Context.Metrics) ++Context.Metrics->MainShadowPoseMismatches;
								throw std::logic_error("[Renderer:Material] World and shadow passes resolved different animation poses");
							}
						}
					}
					BoundObject = Draw.Object;
				}
				// Grouped ranges often share the same immutable material. Its native
				// views and sampler state stay fixed for the duration of this pass.
				if (BlendRange && BlendBinding) {
					std::array<SDL_GPUSampler *, 5> Samplers;
					for (std::size_t Index = 0; Index < Samplers.size(); ++Index)
						Samplers[Index] = Context.MaterialSamplers->Get(Gpu, BlendBinding->Samplers[Index], true);
					const auto &Textures = BlendBinding->Textures;
					if (Textures != BoundTextures || Samplers != BoundSamplers) {
						const std::array<SDL_GPUTextureSamplerBinding, 13> Bindings{{
							ShadowBinding, {Textures[0], Samplers[0]}, {Textures[1], Samplers[1]}, {Textures[2], Samplers[2]},
							{Textures[3], Samplers[3]}, {Textures[4], Samplers[4]}, Context.EnvironmentLighting.Irradiance,
							Context.EnvironmentLighting.Reflections, Context.EnvironmentLighting.BrdfLut,
							{Context.CascadeShadowTexture, Context.ShadowSampler}, {Context.LocalShadowTexture, Context.ShadowSampler},
							ProbeArrayShader ? Context.ReflectionProbes.Irradiance : Context.EnvironmentLighting.Irradiance,
							ProbeArrayShader ? Context.ReflectionProbes.Reflections : Context.EnvironmentLighting.Reflections}};
						SDL_BindGPUFragmentSamplers(Pass, 0, Bindings.data(), Bindings.size());
						SDL_BindGPUFragmentSamplers(Pass, 14, &VisibilityBinding, 1);
						BoundTextures = Textures; BoundSamplers = Samplers;
						if (Context.Metrics) ++Context.Metrics->WorldMaterialBindings;
					}
					TerrainBlendUniform BlendUniform{};
					BlendUniform.Indices = {BlendRange->Layers[0], BlendRange->Layers[1], BlendRange->Layers[2], BlendRange->LayerCount};
					const auto &Blend=*Draw.Mesh->TerrainBlend;
					const SDL_GPUTextureSamplerBinding FieldBinding{Draw.Mesh->MaterialFieldTexture,Draw.Mesh->MaterialFieldSampler};
					SDL_BindGPUFragmentSamplers(Pass,13,&FieldBinding,1);
					const auto LayerCount=Blend.MaterialField ? Blend.Palette->Layers.size() : BlendRange->LayerCount;
					if(Blend.MaterialField) {
						BlendUniform.Indices.w=static_cast<int>(LayerCount);
						BlendUniform.WorldToField=Item.InverseModelMatrix;
						BlendUniform.FieldControls.x=Blend.MaterialSpacing;
						BlendUniform.FieldExtent=glm::ivec4(Blend.MaterialExtent,static_cast<int>(Blend.MaterialMode));
						if(Blend.MaterialMode==TerrainMaterialFieldMode::SurfaceLayersTransitionV1){
							BlendUniform.TransitionInfo.x=Blend.TransitionViewCount;
							for(unsigned I=0;I<MaximumTerrainMaterialTransitionViews;++I){BlendUniform.TransitionWidths[I/4][I%4]=static_cast<float>(Blend.TransitionLayout.Widths[I]);
								const auto&V=Blend.TransitionViews[I];BlendUniform.TransitionOriginSpacing[I]={static_cast<float>(V.Origin[0]),static_cast<float>(V.Origin[1]),static_cast<float>(V.Origin[2]),static_cast<float>(V.Spacing)};
								BlendUniform.TransitionExtentMode[I]={static_cast<int>(V.Extent[0]),static_cast<int>(V.Extent[1]),static_cast<int>(V.Extent[2]),static_cast<int>(V.Mode)};
								BlendUniform.TransitionAtlasY[I/4][I%4]=Blend.TransitionAtlasY[I];}
						}
					}
					for (unsigned Index = 0; Index < LayerCount; ++Index) {
						const auto &Layer = Blend.Palette->Layers[Blend.MaterialField ? Index : BlendRange->Layers[Index]].Material;
						BlendUniform.Layers[Index] = {Layer.BaseColorFactor,
							{Layer.Metallic, Layer.Roughness, Layer.OcclusionStrength, Layer.NormalScale},
							glm::vec4(Layer.EmissiveFactor, Layer.EmissiveTexture ? 1.f : 0.f),
							{Layer.WorldTextureScale, Layer.BaseColorTexture ? 1.f : 0.f, Layer.NormalTexture ? 1.f : 0.f,
								Layer.MetallicRoughnessTexture ? 1.f : 0.f}, {Layer.OcclusionTexture ? 1.f : 0.f,
								SurfaceSamplerEligible(Layer) ? 1.f : 0.f, 0.f, 0.f}};
					}
					SDL_PushGPUFragmentUniformData(Context.Commands, 1, &BlendUniform, sizeof(BlendUniform));
					ResolvedMaterial = nullptr;
				} else if (!ResolvedMaterial || (&Material != ResolvedMaterial && (ResolvedTextured ||
					Material.BaseColorTexture || Material.NormalTexture || Material.MetallicRoughnessTexture ||
					Material.EmissiveTexture || Material.OcclusionTexture))) {
					const std::array References{
						Material.BaseColorTexture, Material.NormalTexture, Material.MetallicRoughnessTexture,
						Material.EmissiveTexture, Material.OcclusionTexture,
					};
					std::array<SDL_GPUTexture *, 5> Textures{White, White, White, White, White};
					std::array<SDL_GPUSampler *, 5> Samplers{
						DefaultSampler, DefaultSampler, DefaultSampler, DefaultSampler, DefaultSampler,
					};
					ResolvedNativeSrgb = {};
					ResolvedTextured = false;
					const bool Physical = Material.ShadingModel == RenderShadingModel::MetallicRoughness;
					ResolvedSurfaceEligible = SurfaceSamplerEligible(Material);
					for (std::size_t Slot = 0; Slot < References.size(); ++Slot) {
						if (!References[Slot]) continue;
						ResolvedTextured = true;
						const bool Srgb = Physical && (Slot == 0 || Slot == 3);
						const bool Mask = Slot == 0 && Material.OpacityMode == RenderOpacityMode::Masked;
						const auto View = Mask
							? Context.TextureResources->FindMaskedMaterialTexture(*References[Slot], Srgb,
								Material.AlphaCutoff, Material.BaseColorFactor.a, Material.TextureSamplers[Slot],
								Draw.Mesh->NonOpaqueAlphaVertices == 0 && Context.EffectsQuality.MaskMipmaps)
							: Context.TextureResources->FindMaterialTexture(*References[Slot], Srgb);
						Textures[Slot] = View.Texture;
						ResolvedNativeSrgb[Slot] = View.NativeSrgb;
						ResolvedSurfaceEligible &= View.HasMipmaps && (!Srgb || View.NativeSrgb);
						Samplers[Slot] = Context.MaterialSamplers->Get(Gpu, Material.TextureSamplers[Slot],
							View.HasMipmaps);
					}
					if (std::ranges::find(Textures, nullptr) != Textures.end())
						throw std::logic_error("[Renderer:Material] A material texture has no SDL residency");
					if (Textures != BoundTextures || Samplers != BoundSamplers) {
						const std::array<SDL_GPUTextureSamplerBinding, 13> Bindings{{
							ShadowBinding, {Textures[0], Samplers[0]}, {Textures[1], Samplers[1]}, {Textures[2], Samplers[2]},
							{Textures[3], Samplers[3]}, {Textures[4], Samplers[4]}, Context.EnvironmentLighting.Irradiance,
							Context.EnvironmentLighting.Reflections, Context.EnvironmentLighting.BrdfLut,
							{Context.CascadeShadowTexture, Context.ShadowSampler}, {Context.LocalShadowTexture, Context.ShadowSampler},
							ProbeArrayShader ? Context.ReflectionProbes.Irradiance : Context.EnvironmentLighting.Irradiance,
							ProbeArrayShader ? Context.ReflectionProbes.Reflections : Context.EnvironmentLighting.Reflections,
						}};
						SDL_BindGPUFragmentSamplers(Pass, 0, Bindings.data(), Bindings.size());
						SDL_BindGPUFragmentSamplers(Pass, 13, &VisibilityBinding, 1);
						BoundTextures = Textures;
						BoundSamplers = Samplers;
						if (Context.Metrics) ++Context.Metrics->WorldMaterialBindings;
					}
					ResolvedMaterial = &Material;
				}
				const float Shading = Material.MetallicRoughnessTexture ? 2.0f :
					Material.ShadingModel == RenderShadingModel::MetallicRoughness ? 1.0f : 0.0f;
				const PartUniforms Part{
					.ModelMatrix = Item.ModelMatrix,
					.NormalMatrix = glm::transpose(Item.InverseModelMatrix),
					.Color = Material.BaseColorFactor,
					.MaterialValues = {Material.AlphaCutoff, static_cast<float>(Material.OpacityMode),
						Material.Metallic, Material.Roughness},
					.MaterialFlags = {Shading, Material.BaseColorTexture ? 1.0f : 0.0f,
						Material.NormalTexture ? 1.0f : 0.0f, OutputMode},
					.EmissiveOcclusion = glm::vec4(Material.EmissiveFactor, Material.OcclusionTexture ? Material.OcclusionStrength : 0.0f),
					.MaterialControls = {Material.NormalScale, Material.EmissiveTexture ? 1.0f : 0.0f,
						ResolvedNativeSrgb[0] ? 1.0f : 0.0f, ResolvedNativeSrgb[3] ? 1.0f : 0.0f},
					.ColorSamplerModes = {WrapMode(Material.TextureSamplers[0]), WrapMode(Material.TextureSamplers[3]),
						FilterMode(Material.TextureSamplers[0]), FilterMode(Material.TextureSamplers[3])},
					// Optional depth preserves all AO geometry, with a caster bit
					// in the otherwise unused projection lane for contact shadows.
					.TextureProjection = {Material.WorldTextureScale, ResolvedSurfaceEligible ? 1.f : 0.f,
						0.f, DepthOnly && !Item.CastShadow ? 1.f : 0.f},
				};
				SDL_PushGPUVertexUniformData(Context.Commands, 1, &Part, sizeof(PartUniforms));
				SDL_DrawGPUIndexedPrimitives(Pass, IndexCount, 1, FirstIndex, 0, 0);
				if (Context.Metrics) {
					++Context.Metrics->DrawCalls;
					if (DepthOnly) { ++Context.Metrics->OcclusionDepthDraws; Context.Metrics->DepthIndexedTriangles+=IndexCount/3; }
					else {
						Context.Metrics->CameraIndexedTriangles+=IndexCount/3;
						if (Draw.GeometryVariant) Context.Metrics->GeometryVariantIndexedTriangles+=IndexCount/3;
					}
					if (BlendRange) ++Context.Metrics->TerrainBlendDrawCalls;
					if (Draw.GeometryVariant) ++Context.Metrics->GeometryVariantDrawCalls;
					if (Detailed) {
						++Context.Metrics->WorldPrimitiveDraws;
						Context.Metrics->LastWorldDrawRecordingNanoseconds += ElapsedNanoseconds(RecordingStart);
					}
				}
			};
			const auto DrawInstanceBatch = [&](const InstanceBatch &Batch) {
				auto *Selected = Batch.DoubleSided ? InstancedDoubleSidedPipeline : InstancedPipeline;
				if (!DepthOnly && Context.EffectsQuality.SurfaceVariation && Batch.LogicalMaterial &&
					SurfaceSamplerEligible(*Batch.LogicalMaterial) && EnsureSurfacePipeline(Gpu, Context.Metrics, 2)) {
					Selected = Batch.DoubleSided ? SurfacePipelines[2].Double : SurfacePipelines[2].Single;
				}
				SDL_BindGPUGraphicsPipeline(Pass, Selected);
				const auto LightBuffers = LocalLights.GetBuffers();
				const std::array<SDL_GPUBuffer *, 3> FragmentBuffers{
					LightBuffers[0], LightBuffers[1],
					ProbeArrayShader ? Context.ReflectionProbes.Records : LightBuffers[0]};
				SDL_BindGPUFragmentStorageBuffers(Pass, 0, FragmentBuffers.data(), FragmentBuffers.size());
				BoundPipeline = Selected;
				BoundMesh = nullptr;
				BoundObject = nullptr;
				BoundPalette = nullptr;
				BoundTextures = {};
				BoundSamplers = {};
				ResolvedMaterial = nullptr;
				if (Context.Metrics) ++Context.Metrics->PipelineSwitches;
				const SDL_GPUBufferBinding VertexBinding{.buffer = Batch.Mesh->VertexBuffer};
				const SDL_GPUBufferBinding IndexBinding{.buffer = Batch.Mesh->IndexBuffer};
				SDL_BindGPUVertexBuffers(Pass, 0, &VertexBinding, 1);
				SDL_BindGPUIndexBuffer(Pass, &IndexBinding, Batch.Mesh->IndexElementSize);
				if (Context.Metrics) ++Context.Metrics->WorldGeometryBindings;
				const auto IdentityPalette = Context.SkinPalettes.Find({}, nullptr);
				const std::array<SDL_GPUBuffer *, 3> Storage{
					IdentityPalette.Buffer, Context.InstanceResources->GetBuffer(), VisibleInstances.GetBuffer()};
				SDL_BindGPUVertexStorageBuffers(Pass, 0, Storage.data(), Storage.size());
				std::array<SDL_GPUTexture *,5> Textures{White,White,White,White,White};
				std::array<SDL_GPUSampler *,5> Samplers{DefaultSampler,DefaultSampler,DefaultSampler,DefaultSampler,DefaultSampler};
				InstanceBatchMaterial Uniform{};
				if(const auto *M=Batch.LogicalMaterial) {
					std::array<bool,5> NativeSrgb{};
					const bool Physical=M->ShadingModel==RenderShadingModel::MetallicRoughness;
					bool SurfaceEligible=SurfaceSamplerEligible(*M);
					const std::array References{M->BaseColorTexture,M->NormalTexture,M->MetallicRoughnessTexture,M->EmissiveTexture,M->OcclusionTexture};
					for(unsigned Slot=0;Slot<5;++Slot) if(References[Slot]) {
						const bool Mask=Slot==0&&M->OpacityMode==RenderOpacityMode::Masked;
						const bool Srgb=Physical&&(Slot==0||Slot==3);
						const auto View=Mask ? Context.TextureResources->FindMaskedMaterialTexture(*References[Slot],Srgb,
							M->AlphaCutoff,M->BaseColorFactor.a,M->TextureSamplers[Slot],Batch.Mesh->NonOpaqueAlphaVertices==0 && Context.EffectsQuality.MaskMipmaps)
							: Context.TextureResources->FindMaterialTexture(*References[Slot],Srgb);
						if(!View.Texture) throw std::runtime_error("[Renderer:LogicalInstances] Required material texture unavailable");
						Textures[Slot]=View.Texture;NativeSrgb[Slot]=View.NativeSrgb;
						SurfaceEligible &= View.HasMipmaps && (!Srgb || View.NativeSrgb);
						Samplers[Slot]=Context.MaterialSamplers->Get(Gpu,M->TextureSamplers[Slot],View.HasMipmaps);
					}
					const float Shading=M->MetallicRoughnessTexture?2.f:M->ShadingModel==RenderShadingModel::MetallicRoughness?1.f:0.f;
					Uniform={M->BaseColorFactor,{M->AlphaCutoff,static_cast<float>(M->OpacityMode),M->Metallic,M->Roughness},
						{Shading,M->BaseColorTexture?1.f:0.f,M->NormalTexture?1.f:0.f,OutputMode},
						glm::vec4(M->EmissiveFactor,M->OcclusionTexture?M->OcclusionStrength:0.f),
						{M->NormalScale,M->EmissiveTexture?1.f:0.f,NativeSrgb[0]?1.f:0.f,NativeSrgb[3]?1.f:0.f},
						{WrapMode(M->TextureSamplers[0]),WrapMode(M->TextureSamplers[3]),FilterMode(M->TextureSamplers[0]),FilterMode(M->TextureSamplers[3])},
						{M->WorldTextureScale,SurfaceEligible?1.f:0.f,0,0},{1,0,0,0}};
				}
				SDL_PushGPUVertexUniformData(Context.Commands,1,&Uniform,sizeof(Uniform));
				const std::array<SDL_GPUTextureSamplerBinding, 13> Bindings{{
					ShadowBinding, {Textures[0],Samplers[0]}, {Textures[1],Samplers[1]}, {Textures[2],Samplers[2]},
					{Textures[3],Samplers[3]}, {Textures[4],Samplers[4]}, Context.EnvironmentLighting.Irradiance,
					Context.EnvironmentLighting.Reflections, Context.EnvironmentLighting.BrdfLut,
					{Context.CascadeShadowTexture, Context.ShadowSampler},
					{Context.LocalShadowTexture, Context.ShadowSampler},
					ProbeArrayShader ? Context.ReflectionProbes.Irradiance : Context.EnvironmentLighting.Irradiance,
					ProbeArrayShader ? Context.ReflectionProbes.Reflections : Context.EnvironmentLighting.Reflections,
				}};
				SDL_BindGPUFragmentSamplers(Pass, 0, Bindings.data(), Bindings.size());
				SDL_BindGPUFragmentSamplers(Pass, 13, &VisibilityBinding, 1);
				if (Context.Metrics) ++Context.Metrics->WorldMaterialBindings;
				SDL_DrawGPUIndexedPrimitives(Pass, Batch.IndexCount, Batch.Count, Batch.FirstIndex, 0,
					Batch.FirstInstance);
				if (Context.Metrics) {
					++Context.Metrics->DrawCalls;
					++Context.Metrics->InstancedDrawCalls;
					Context.Metrics->CameraIndexedTriangles+=std::uint64_t(Batch.IndexCount/3)*Batch.Count;
					if (Context.UseContiguousInstancing) ++Context.Metrics->ContiguousInstancedDrawCalls;
					Context.Metrics->MaximumInstancedBatchSize =
						std::max(Context.Metrics->MaximumInstancedBatchSize, static_cast<std::uint64_t>(Batch.Count));
					Context.Metrics->InstancedObjects += Batch.Count;
					if (Detailed) ++Context.Metrics->WorldPrimitiveDraws;
				}
			};
			auto ForPrimitives = [](const WorldDraw &Draw, auto &&Visit) {
				if (Draw.Object->Primitives) {
					for (const auto &Primitive : *Draw.Object->Primitives)
						Visit(Primitive.FirstIndex, Primitive.IndexCount, Primitive.Material);
				} else Visit(0, Draw.Mesh->IndexCount, Draw.Object->Material);
			};
			std::optional<CoverageProjector> Projector;
			const bool GroupingEnabled = !DepthOnly && GroupingSupported && Context.EnableOpaqueGrouping;
			if (GroupingEnabled && Context.Width && Context.Height) {
				const glm::dmat4 Projection(Frame.Camera.ProjectionMatrix), View(Frame.Camera.ViewMatrix);
				if (BoundedMatrix(Projection) && BoundedMatrix(View)) {
					Projector = CoverageProjector{Projection * View, Absolute(Projection) * Absolute(View),
						{0.25 / Context.Width, 0.25 / Context.Height}};
				}
			}
			const auto FlushOpaque = [&] {
				if (OpaqueBatch.empty()) return;
				if (Context.Metrics && OpaqueBatch.size() > 1)
					Context.Metrics->OpaqueGroupedObjects += OpaqueBatch.size();
				// A batch only contains pairwise independent objects. Keep the
				// original primitive order inside each object and its admission order
				// within each range, so an exact tie never gains a new priority.
				for (std::size_t Range = 0; Range < OpaqueBatch.front().Object->Primitives->size(); ++Range) {
					for (const auto &Draw : OpaqueBatch) {
						const auto &Primitive = (*Draw.Object->Primitives)[Range];
						DrawPrimitive(Draw, Primitive.FirstIndex, Primitive.IndexCount, Primitive.Material);
					}
				}
				OpaqueBatch.clear();
				CoverageGrid.Clear();
			};
			const auto TryBatchOpaque = [&](const WorldDraw &Draw) {
				const auto &Ranges = Draw.Object->Primitives;
				if (!GroupingEnabled || !Draw.Object->Mesh || Draw.Pose || !Ranges || Ranges->size() < 2 ||
					Ranges->size() > MAX_OPAQUE_BATCH_RANGES) return false;
				const auto MatchesPending = [&] {
					if (OpaqueBatch.empty() || OpaqueBatch.front().Mesh != Draw.Mesh) return false;
					const auto &Pending = OpaqueBatch.front().Object->Primitives;
					return Pending == Ranges || std::ranges::equal(*Pending, *Ranges, {}, BindingLayout, BindingLayout);
				};
				if (!MatchesPending()) {
					FlushOpaque();
					const auto FirstBinding = BindingLayout(Ranges->front());
					bool ChangesBinding = false;
					for (const auto &Primitive : *Ranges) {
						if (Primitive.Material.OpacityMode != RenderOpacityMode::Opaque) return false;
						ChangesBinding |= BindingLayout(Primitive) != FirstBinding;
					}
					if (!ChangesBinding) return false;
				}
				if (Context.Metrics) ++Context.Metrics->OpaqueGroupingCandidates;
				const auto &Bounds = Draw.Mesh->ImmutablePositionBounds;
				const auto Candidate = Projector && Bounds ? Projector->Project(Draw.Object->Item.ModelMatrix, *Bounds)
					: std::nullopt;
				if (!Candidate) {
					if (Context.Metrics) ++Context.Metrics->OpaqueGroupingUnprovenBounds;
					return false;
				}
				if (Candidate->CellCount() > MAX_CELLS_PER_OBJECT) {
					if (Context.Metrics) ++Context.Metrics->OpaqueGroupingBudgetBarriers;
					return false;
				}
				if (OpaqueBatch.size() == MAX_OPAQUE_BATCH_OBJECTS) FlushOpaque();
				if (!OpaqueBatch.empty()) {
					const auto Admission = CoverageGrid.Check(*Candidate, Context.Metrics);
					if (Admission != OpaqueCoverageGrid::Admission::Safe) {
						if (Context.Metrics) {
							if (Admission == OpaqueCoverageGrid::Admission::Conflict) ++Context.Metrics->OpaqueGroupingConflictBarriers;
							else ++Context.Metrics->OpaqueGroupingBudgetBarriers;
						}
						FlushOpaque();
					}
				}
				OpaqueBatch.reserve(MAX_OPAQUE_BATCH_OBJECTS);
				CoverageGrid.Add(*Candidate, static_cast<std::uint16_t>(OpaqueBatch.size()));
				OpaqueBatch.push_back(Draw);
				return true;
			};

			// Initialize the shared bounded storage before either ordinary or
			// BlockGrid traversal. Deferred draws must retain stable copied values.
			const auto PublicationId = Context.Projection.GetLastPublicationId();
			if (GeometryViewWidth != Context.Width || GeometryViewHeight != Context.Height || PublicationId < GeometryPublication) {
				GeometrySelections.clear();
				if (++GeometryViewLifetime == 0) GeometryViewLifetime = 1;
				GeometryViewWidth = Context.Width; GeometryViewHeight = Context.Height;
			}
			GeometryPublication = PublicationId;
			if (++GeometrySelectionEpoch == 0) { GeometrySelections.clear(); GeometrySelectionEpoch = 1; }
			SelectedGeometryDraws.clear();
			bool SelectGeometry = Frame.BoundedVisualPreparation;
			if (!SelectGeometry && !Frame.MeshLodEnabled) GeometrySelections.clear();
			const auto ReserveSelections = [&] {
				if (SelectedGeometryDraws.capacity() >= MaximumGeometrySelections) return true;
				try { SelectedGeometryDraws.reserve(MaximumGeometrySelections); return true; }
				catch (const std::bad_alloc &) { return false; }
			};
			const auto TraversalStart = Detailed ? Clock::now() : Clock::time_point{};
			bool CountingOrdinary = true;
			std::uint64_t SelectedOrdinary = 0;
			const auto VisitObject = [&](std::size_t Position, ObjectId Object, const RenderProjectedObject &Projected,
				const RenderAnimationPoseUpdate *CachedPose, const RenderBounds *CachedBounds, bool Cached, bool Variant = false) {
				if (Detailed) ++Context.Metrics->CameraVisitedObjects;
				if (!DepthOnly && Position < InstanceActions.size() && InstanceActions[Position] != -1) {
					if (InstanceActions[Position] == CulledInstanceAction) {
						if (Detailed) ++Context.Metrics->CameraFrustumTests;
						if (Context.Metrics) ++Context.Metrics->CameraCulledObjects;
						return;
					}
					if (InstanceActions[Position] >= 0) {
						FlushOpaque();
						DrawInstanceBatch(InstanceBatches[static_cast<std::size_t>(InstanceActions[Position])]);
					}
					if (CountingOrdinary && !DepthOnly) ++SelectedOrdinary;
					return;
				}
				if (!Projected.Visible || !HasCameraContribution(Projected.Item)) {
					if (Detailed) ++Context.Metrics->CameraHiddenObjects;
					return;
				}
				const auto CullStart = Detailed ? Clock::now() : Clock::time_point{};
				const auto &Item = Projected.Item;
				const auto *Pose = Cached ? CachedPose : Context.Projection.GetAnimationPose(Object);
				const auto *Bounds = Projected.Mesh
					? (Cached ? CachedBounds : Context.Projection.GetMeshBounds(*Projected.Mesh)) : &PrimitiveBounds;
				const bool TestFrustum = Bounds && (!Pose || Pose->Mode != RenderAnimationSkinningMode::GpuPalette);
				if (TestFrustum && Detailed) ++Context.Metrics->CameraFrustumTests;
				if (CountingOrdinary && TestFrustum && Context.Metrics) ++Context.Metrics->Visibility.LocalFrustumTests;
				const bool Culled = TestFrustum && OutsideView(Planes, Item.ModelMatrix, *Bounds);
				if (Detailed) Context.Metrics->LastCameraCullNanoseconds += ElapsedNanoseconds(CullStart);
				if (Culled) {
					if (Context.Metrics) ++Context.Metrics->CameraCulledObjects;
					return;
				}
				const auto ResidencyStart = Detailed ? Clock::now() : Clock::time_point{};
				if (CountingOrdinary && !DepthOnly) ++SelectedOrdinary;
				if (Detailed) ++Context.Metrics->CameraMeshLookups;
				const auto *Mesh = Projected.Mesh
					? Context.MeshResources.Find(*Projected.Mesh) : Context.MeshResources.Find(Item.Geometry);
				if (Detailed) Context.Metrics->LastCameraResidencyNanoseconds += ElapsedNanoseconds(ResidencyStart);
				if (!Mesh || !Mesh->VertexBuffer || !Mesh->IndexBuffer) {
					LOG_WARN(App, "[Renderer:Material] Publication %llu skipped ObjectId %u:%u with unavailable GPU geometry",
						static_cast<unsigned long long>(Context.Projection.GetLastPublicationId()), Object.Slot, Object.Generation);
					return;
				}

				const RenderProjectedObject *CameraObject=&Projected;
				if (CountingOrdinary && Frame.MeshLodEnabled && Projected.GeometryVariants && Projected.Mesh && Bounds && !Pose &&
					Item.ModelMatrix[0][3]==0 && Item.ModelMatrix[1][3]==0 && Item.ModelMatrix[2][3]==0 && Item.ModelMatrix[3][3]==1 &&
					Projected.Mesh->Domain==RenderMeshDomain::Scene && !Mesh->TerrainBlend &&
					Projected.Material.OpacityMode==RenderOpacityMode::Opaque &&
					(!Projected.Primitives || std::ranges::all_of(*Projected.Primitives,[](const auto &Range) {
						return Range.Material.OpacityMode==RenderOpacityMode::Opaque;
					})) && SelectedGeometryDraws.size()<MaximumGeometrySelections && ReserveSelections()) {
					const auto Key=std::pair{Object,*Projected.Mesh};
					auto Found=GeometrySelections.find(Key);
					if (Found==GeometrySelections.end() && GeometrySelections.size()<MaximumGeometrySelections) {
						try { Found=GeometrySelections.try_emplace(Key).first; }
						catch (const std::bad_alloc &) { /* Complete fine draw remains valid. */ }
					}
					if (Found!=GeometrySelections.end()) {
						Found->second.Epoch=GeometrySelectionEpoch;
						const auto Center=(Bounds->Minimum+Bounds->Maximum)*.5f,Extent=(Bounds->Maximum-Bounds->Minimum)*.5f;
						const auto WorldCenter=glm::vec3(Item.ModelMatrix*glm::vec4(Center,1));
						const auto WorldExtent=glm::abs(glm::vec3(Item.ModelMatrix[0]))*Extent.x+
							glm::abs(glm::vec3(Item.ModelMatrix[1]))*Extent.y+glm::abs(glm::vec3(Item.ModelMatrix[2]))*Extent.z;
						const auto Distance=glm::length(glm::max(glm::abs(Frame.Camera.Position-WorldCenter)-WorldExtent,glm::vec3(0)));
						const auto *Selected=SelectRenderGeometryVariant(Projected,GeometryViewLifetime,Distance,true,
							[&](const RenderGeometryVariant &Candidate) {
								const auto *Coarse=Context.MeshResources.Find(Candidate.Mesh);
								return (!Candidate.FineTopologyRevision || (Mesh->TopologyRevision==Candidate.FineTopologyRevision &&
									Mesh->VertexRevision==Candidate.FineVertexRevision)) && Coarse && Coarse->VertexBuffer && Coarse->IndexBuffer &&
									Coarse->TopologyRevision==Candidate.TopologyRevision && Coarse->VertexRevision==Candidate.VertexRevision &&
									!Coarse->TerrainBlend && (!Candidate.Primitives || std::ranges::all_of(*Candidate.Primitives,[](const auto &Range) {
										return Range.Material.OpacityMode==RenderOpacityMode::Opaque;
									}));
							},Found->second.Selection,[&](const RenderGeometryVariant &Candidate,bool Held) {
								if (!Candidate.UsesProjectedError) return true;
								const auto Error=EstimateRenderGeometryErrorPixels(*Bounds,
									Frame.Camera.ProjectionMatrix*Frame.Camera.ViewMatrix*Item.ModelMatrix,
									Context.Width,Context.Height,Candidate.EstimatedLocalError);
								return Error && *Error<=(Held?1.0:.75);
							});
						if (Selected) {
							auto &Copy=SelectedGeometryDraws.emplace_back(Projected);
							Copy.Mesh=Selected->Mesh; Copy.Primitives=Selected->Primitives;
							CameraObject=&Copy; Mesh=Context.MeshResources.Find(Selected->Mesh); Variant=true;
						}
					}
				}
				WorldDraw Draw{CameraObject, Mesh, Pose, 0.0f, Variant};
				if (Mesh->TerrainBlend && Context.Projection.GetFrame().BoundedVisualPreparation) {
					// Fallback draws are still live demand. Preparation must not be
					// canceled while waiting for all channels and the typed pipeline.
					const auto Binding = Context.TextureResources->FindTerrainBlendPalette(Mesh->TerrainBlend->Palette);
					if (TerrainPipeline && Binding) {
						FlushOpaque();
						for (const auto &Range : Mesh->TerrainBlend->Ranges)
							DrawPrimitive(Draw, Range.FirstIndex, Range.IndexCount, Projected.Material, &Range, &*Binding);
						return;
					}
				}
				const auto GroupingStart = Detailed ? Clock::now() : Clock::time_point{};
				const bool Batched = !Mesh->TerrainBlend && TryBatchOpaque(Draw);
				if (Detailed) Context.Metrics->LastOpaqueGroupingNanoseconds += ElapsedNanoseconds(GroupingStart);
				if (Batched) return;
				FlushOpaque();
				bool HasTransparent = false;
				ForPrimitives(Draw, [&](std::uint32_t First, std::uint32_t Count, const RenderMaterialState &Material) {
					if (Material.OpacityMode == RenderOpacityMode::Transparent) HasTransparent = true;
					else DrawPrimitive(Draw, First, Count, Material);
				});
				if (HasTransparent && !DepthOnly) {
					const auto Center = Bounds ? Bounds->Minimum * 0.5f + Bounds->Maximum * 0.5f : glm::vec3(0.0f);
					const auto Depth = -(Frame.Camera.ViewMatrix * Item.ModelMatrix * glm::vec4(Center, 1.0f)).z;
					Draw.Depth = std::isfinite(Depth) ? Depth : 0.0f;
					TransparentDraws.push_back(Draw);
					if (Context.Metrics) ++Context.Metrics->TransparentQueueObjects;
				}
			};
			if (RejectSceneEnvelope) {
				// No accepted camera draw can be present; preserve the ordinary traversal for all other frames.
			} else if (IndexedVisibility) {
				if (Context.Metrics) Context.Metrics->CameraCulledObjects += VisibilityQuery.Statistics.ActiveRejectedObjects;
				for (const auto &Candidate:VisibilityQuery.Candidates) {
					const auto &Record=Candidate.Traversal;
					VisitObject(Candidate.Ordinal,Record.Object,*Record.Projected,Record.Pose,Record.MeshBounds,true);
				}
			} else if (Context.UseCompactTraversal) {
				std::size_t Position = 0;
				for (const auto &Record : Context.Projection.GetCompactTraversal())
					VisitObject(Position++, Record.Object, *Record.Projected, Record.Pose, Record.MeshBounds, true);
			} else {
				std::size_t Position = 0;
				for (const auto &[Object, Projected] : Context.Projection.GetObjects())
					VisitObject(Position++, Object, Projected, nullptr, nullptr, false);
			}
			CountingOrdinary = false;
			if (!DepthOnly && Context.Metrics) Context.Metrics->Visibility.SelectedObjects=SelectedOrdinary;
			for (const auto &Projected : Context.Projection.GetTerrainDraws())
				VisitObject(InstanceActions.size(), Projected.Item.Object, Projected, nullptr,
					Context.Projection.GetMeshBounds(*Projected.Mesh), true);
			if (SelectGeometry && !Context.Projection.GetBlockGridDraws().empty() && !ReserveSelections()) SelectGeometry=false;
			for (const auto &Projected : Context.Projection.GetBlockGridDraws()) {
				if(!DepthOnly && Projected.LogicalInstance) {
					const auto At=LogicalInstanceActions.find(Projected.LogicalInstance);
					if(At!=LogicalInstanceActions.end()) {
						FlushOpaque();
						if(At->second>=0) DrawInstanceBatch(InstanceBatches[static_cast<std::size_t>(At->second)]);
						continue;
					}
				}
				const auto *FineBounds = Projected.Mesh ? Context.Projection.GetMeshBounds(*Projected.Mesh) : nullptr;
				const RenderGeometryVariant *Selected = nullptr;
				if (SelectGeometry && Projected.Mesh && FineBounds && Projected.GeometryVariants) {
					const auto Key = std::pair{Projected.Item.Object, *Projected.Mesh};
					auto Found = GeometrySelections.find(Key);
					if (Found == GeometrySelections.end() && GeometrySelections.size() < MaximumGeometrySelections) {
						try { Found = GeometrySelections.try_emplace(Key).first; }
						catch (const std::bad_alloc &) { /* Fine geometry remains the complete fallback. */ }
					}
					if (Found != GeometrySelections.end()) {
						Found->second.Epoch = GeometrySelectionEpoch;
						const auto Center = (FineBounds->Minimum + FineBounds->Maximum) * .5f;
						const auto Extent = (FineBounds->Maximum - FineBounds->Minimum) * .5f;
						const auto &Model = Projected.Item.ModelMatrix;
						const auto WorldCenter = glm::vec3(Model * glm::vec4(Center, 1));
						const auto WorldExtent = glm::abs(glm::vec3(Model[0])) * Extent.x +
							glm::abs(glm::vec3(Model[1])) * Extent.y + glm::abs(glm::vec3(Model[2])) * Extent.z;
						const auto Distance = glm::length(glm::max(glm::abs(Frame.Camera.Position - WorldCenter) - WorldExtent, glm::vec3(0)));
						Selected = SelectRenderGeometryVariant(Projected, GeometryViewLifetime, Distance, true,
							[&](const RenderGeometryVariant &Candidate) {
								const auto *Mesh = Context.MeshResources.Find(Candidate.Mesh);
								return Mesh && Mesh->VertexBuffer && Mesh->IndexBuffer &&
									Mesh->TopologyRevision == Candidate.TopologyRevision && Mesh->VertexRevision == Candidate.VertexRevision;
							}, Found->second.Selection);
					}
				}
				if (Selected && SelectedGeometryDraws.size() < MaximumGeometrySelections) {
					// Keep copies stable through deferred opaque/transparent recording.
					// The immutable projection, query geometry and shadow binding stay fine.
					auto &Draw = SelectedGeometryDraws.emplace_back(Projected);
					Draw.Mesh = Selected->Mesh; Draw.Primitives = Selected->Primitives;
					VisitObject(InstanceActions.size(), Draw.Item.Object, Draw, nullptr,
						Context.Projection.GetMeshBounds(*Draw.Mesh), true, true);
				} else VisitObject(InstanceActions.size(), Projected.Item.Object, Projected, nullptr, FineBounds, true);
			}
			std::erase_if(GeometrySelections, [&](const auto &Value) { return Value.second.Epoch != GeometrySelectionEpoch; });
			FlushOpaque();
			if (Detailed) Context.Metrics->LastCameraTraversalNanoseconds = ElapsedNanoseconds(TraversalStart);

			if (!DepthOnly) {
				const auto TransparentStart = Detailed ? Clock::now() : Clock::time_point{};
				std::ranges::sort(TransparentDraws, [](const WorldDraw &Left, const WorldDraw &Right) {
					if (Left.Depth != Right.Depth) return Left.Depth > Right.Depth;
					return Left.Object->Item.Object < Right.Object->Item.Object;
				});
				// Water is frame state, outside the scene mesh envelope. Cull the
				// full displacement bounds and merge by the same view-space depth
				// used for transparent objects, without fabricating mesh identities.
				struct WaterDraw { float Depth; const water::Surface *Body; };
				std::array<WaterDraw, water::MaximumBodies> Queue;
				std::size_t WaterCount = 0, Next = 0;
				if (Frame.Water) {
					for (std::size_t I = 0; I < Frame.Water->Count; ++I) {
						const auto &Body = Frame.Water->Bodies[I];
						const auto Extent = Body.Extent();
						if (OutsideView(Planes, glm::mat4(1), {Body.Center - Extent, Body.Center + Extent})) continue;
						const auto Depth = -(Frame.Camera.ViewMatrix * glm::vec4(Body.Center, 1.0f)).z;
						Queue[WaterCount++] = {std::isfinite(Depth) ? Depth : 0.0f, &Body};
					}
					std::ranges::sort(std::span(Queue).first(WaterCount), [](const WaterDraw &A, const WaterDraw &B) {
						return A.Depth != B.Depth ? A.Depth > B.Depth : A.Body->Id < B.Body->Id;
					});
				}
				const auto DrawThrough = [&](float Depth) {
					while (Next < WaterCount && Queue[Next].Depth >= Depth) {
						Water.Draw(Pass, Context, *Queue[Next++].Body, Frame.Water->SimulationTime, OutputMode);
						BoundPipeline = nullptr;
					}
				};
				for (const auto &Draw : TransparentDraws) {
					DrawThrough(Draw.Depth);
					ForPrimitives(Draw, [&](std::uint32_t First, std::uint32_t Count, const RenderMaterialState &Material) {
						if (Material.OpacityMode == RenderOpacityMode::Transparent) DrawPrimitive(Draw, First, Count, Material);
					});
				}
				DrawThrough(-std::numeric_limits<float>::infinity());
				TransparentDraws.clear();
				if (Detailed) Context.Metrics->LastTransparentNanoseconds = ElapsedNanoseconds(TransparentStart);
			}
		}

		struct SurfacePipelineVariant {
			SDLFileShader Shader;
			SDL_GPUGraphicsPipeline *Single = nullptr, *Double = nullptr;
			bool Failed = false;
		};
		std::array<SurfacePipelineVariant, 3> SurfacePipelines;
		SDLWaterSurface Water;
		SDL_GPUGraphicsPipeline *DoubleSidedPipeline = nullptr;
		SDLOcclusion ScreenOcclusion;
		SDLFileShader OcclusionDepthShader, OcclusionTerrainShader;
		SDL_GPUGraphicsPipeline *OcclusionDepthPipeline = nullptr, *OcclusionDepthDoubleSidedPipeline = nullptr;
		SDL_GPUGraphicsPipeline *OcclusionTerrainPipeline = nullptr, *OcclusionTerrainDoubleSidedPipeline = nullptr;
		bool OcclusionDepthFailed = false;
		SDLFileShader TerrainShader;
		SDL_GPUGraphicsPipeline *TerrainPipeline = nullptr;
		SDL_GPUGraphicsPipeline *TerrainDoubleSidedPipeline = nullptr;
		bool TerrainPipelineFailed = false;
		SDL_GPUGraphicsPipeline *BlendedPipeline = nullptr;
		SDL_GPUGraphicsPipeline *BlendedDoubleSidedPipeline = nullptr;
		SDLFileShader InstancedShader;
		SDL_GPUGraphicsPipeline *InstancedPipeline = nullptr;
		SDL_GPUGraphicsPipeline *InstancedDoubleSidedPipeline = nullptr;
		bool InstancedPipelineFailed = false;
		bool InstancingDisabled = false;
		bool RejectSceneEnvelope = false;
		std::vector<std::int32_t> InstanceActions;
		bool InstancePreparationValid = false;
		const SDLInstanceGpuCache *PreparedInstanceOwner = nullptr;
		const RenderProjection *PreparedProjection = nullptr;
		std::uint64_t PreparedInstanceRevision = 0;
		std::uint64_t PreparedStructureRevision = 0;
		glm::mat4 PreparedView{1.0f}, PreparedProjectionMatrix{1.0f};
		std::uint32_t PreparedWidth = 0, PreparedHeight = 0;
		bool PreparedCompact = false, PreparedContiguous = false, PreparedIndexed = false;
		std::vector<std::size_t> PreparedCandidateOrdinals;
		RenderVisibilityMode PreparedVisibilityMode = RenderVisibilityMode::Linear;
		std::vector<InstanceBatch> InstanceBatches;
		std::unordered_map<std::uint64_t,std::int32_t> LogicalInstanceActions;
		OpaqueCoverageGrid InstanceCoverageGrid;
		SDLVisibleInstanceBuffer VisibleInstances;
		std::vector<WorldDraw> OpaqueBatch;
		OpaqueCoverageGrid CoverageGrid;
		std::vector<WorldDraw> TransparentDraws;
		RenderVisibilityQuery VisibilityQuery;
		bool IndexedVisibility = false;
		float OutputMode = 1.0f;
		bool ProbeArrayShader = false;
		SDL_GPUTextureFormat InstanceColorFormat = SDL_GPU_TEXTUREFORMAT_INVALID;
		bool GroupingSupported = false;
		static constexpr std::size_t MaximumGeometrySelections = 4096;
		struct GeometrySelectionRecord { RenderGeometrySelectionState Selection; std::uint64_t Epoch = 0; };
		std::map<std::pair<ObjectId, RenderMeshIdentity>, GeometrySelectionRecord> GeometrySelections;
		std::vector<RenderProjectedObject> SelectedGeometryDraws;
		std::uint64_t GeometryViewLifetime = 1, GeometrySelectionEpoch = 0;
		RenderPublicationId GeometryPublication = 0;
		std::uint32_t GeometryViewWidth = 0, GeometryViewHeight = 0;
		SDLLocalLightGrid LocalLights;
	};

	std::unique_ptr<SDLRenderPass> CreateOpaquePass(
		SDL_GPUDevice *gpu, SDL_GPUTextureFormat swapchainFormat, SDLRendererMetrics *Metrics
	) {
		return std::make_unique<OpaquePass>(gpu, swapchainFormat, Metrics);
	}
} // namespace gargantuan
