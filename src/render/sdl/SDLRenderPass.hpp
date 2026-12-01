#pragma once

#include "gargantuan/render/RenderProjection.hpp"
#include "render/sdl/SDLImageBasedLighting.hpp"
#include "render/sdl/SDLDirectionalCascadePlan.hpp"
#include "render/sdl/SDLReflectionProbes.hpp"
#include "render/sdl/SDLShader.hpp"

#include <SDL3/SDL_gpu.h>

#include <functional>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gargantuan {
	class SDLDirectionalShadowCache;
	class SDLMeshCache;
	class SDLSkinPaletteCache;
	class SDLTextureCache;
	class SDLMaterialSamplers;
	class SDLSpotShadowAtlas;
	class SDLInstanceGpuCache;
	class SDLViewportRenderer;
	struct SDLRendererMetrics;
	struct SDLVisualUploadBudget;

	struct SDLFrameContext {
		bool EnableOpaqueGrouping = true;
		bool ProfileDetailed = false;
		bool UseCompactTraversal = false;
		bool EnableInstancing = false;
		bool EnableSceneEnvelope = false;
		bool UseContiguousInstancing = false;
		bool UseSolidShadowDepth = true;
		bool PlayerShadowsEnabled = true;
		bool PlayerAntialiasing = false;
		bool SolidShadowDepthAttempted = false;
		bool SolidShadowDepthActive = false;
		bool ClearPresentationColor = false;
		SDLFrameContext(
			const RenderProjection &RenderState,
			SDLMeshCache &MeshResourcesValue,
			SDLSkinPaletteCache &SkinPalettesValue,
			SDLDirectionalShadowCache &ShadowCacheValue,
			std::unordered_map<ObjectId, std::uint64_t> &ShadowPoseRevisionsValue
		) : Projection(RenderState), MeshResources(MeshResourcesValue), SkinPalettes(SkinPalettesValue),
			ShadowCache(ShadowCacheValue), ShadowPoseRevisions(ShadowPoseRevisionsValue) {}

		const RenderProjection &Projection;
		SDLMeshCache &MeshResources;
		SDLSkinPaletteCache &SkinPalettes;
		SDLTextureCache *TextureResources = nullptr;
		SDLVisualUploadBudget *VisualUploadBudget = nullptr;
		SDLInstanceGpuCache *InstanceResources = nullptr;
		SDLMaterialSamplers *MaterialSamplers = nullptr;
		const SDLViewportRenderer *Viewports = nullptr;
		SDLImageBasedLightingBindings EnvironmentLighting;
		SDLReflectionProbeBindings ReflectionProbes;
		SDLRendererMetrics *Metrics = nullptr;
		SDL_GPUCommandBuffer *Commands = nullptr;
		SDL_GPUTexture *SwapchainTexture = nullptr;
		SDL_GPUTexture *HdrSceneTexture = nullptr;
		SDL_GPUTexture *DepthTexture = nullptr;
		SDL_GPUTexture *ShadowMapTexture = nullptr;
		bool CascadedShadows = false;
		bool CascadeHasCasters = false;
		bool LegacyHasCasters = false;
		SDL_GPUTexture *CascadeShadowTexture = nullptr;
		SDLDirectionalCascadePlan CascadePlan;
		SDL_GPUTexture *LocalShadowTexture = nullptr;
		SDLSpotShadowAtlas *SpotShadowAtlas = nullptr;
		SDL_GPUSampler *ShadowSampler = nullptr;
		glm::mat4 ShadowMatrix{1.0f};
		SDLDirectionalShadowCache &ShadowCache;
		std::unordered_map<ObjectId, std::uint64_t> &ShadowPoseRevisions;
		std::uint32_t Width = 0;
		std::uint32_t Height = 0;

		[[nodiscard]] SDL_GPUTexture *GetSceneColorTexture() const {
			return HdrSceneTexture ? HdrSceneTexture : SwapchainTexture;
		}
	};

	class SDLRenderPass {
	  public:
		static constexpr std::string_view LABEL = "SDLRenderPass";
		SDLFileShader Shader;
		SDL_GPUGraphicsPipeline *Pipeline = nullptr;

		virtual ~SDLRenderPass() = default;
		virtual SDL_GPURenderPass *Draw(SDL_GPUDevice *Gpu, SDLFrameContext &Context) = 0;
		virtual void OnFrameSubmitted() {}
		virtual void OnFrameAborted() {}
		virtual void Resize(SDL_GPUDevice *, std::uint32_t, std::uint32_t) {}
		virtual void Destroy(SDL_GPUDevice *Gpu);
	};

	std::unique_ptr<SDLRenderPass> CreateOpaquePass(
		SDL_GPUDevice *Gpu, SDL_GPUTextureFormat SwapchainFormat, SDLRendererMetrics *Metrics);
	std::unique_ptr<SDLRenderPass> CreateShadowPass(
		SDL_GPUDevice *Gpu, SDL_GPUTextureFormat SwapchainFormat, SDLRendererMetrics *Metrics);
	std::unique_ptr<SDLRenderPass> CreateSkyPass(
		SDL_GPUDevice *Gpu, SDL_GPUTextureFormat SwapchainFormat, SDLRendererMetrics *Metrics);
	std::unique_ptr<SDLRenderPass> CreateGuiPass(
		SDL_GPUDevice *Gpu, SDL_GPUTextureFormat SwapchainFormat, SDLRendererMetrics *Metrics);
	std::unique_ptr<SDLRenderPass> CreateSceneResolvePass(
		SDL_GPUDevice *Gpu, SDL_GPUTextureFormat SwapchainFormat, SDLRendererMetrics *Metrics);
	using SDLRenderPassConstructor =
		std::function<std::unique_ptr<SDLRenderPass>(SDL_GPUDevice *, SDL_GPUTextureFormat, SDLRendererMetrics *)>;
	enum class SDLPassTarget { Scene, Output, Resolve };
	enum class SDLPassPhase { Shadow, Sky, Opaque, Resolve, Gui };
	struct SDLRenderPassDefinition {
		SDLRenderPassConstructor Construct;
		SDLPassTarget Target;
		SDLPassPhase Phase;
	};
	[[nodiscard]] const std::vector<SDLRenderPassDefinition> &GetSDLRenderPassConstructors();
}
