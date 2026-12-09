#pragma once

#include "gargantuan/render/RenderEffects.hpp"
#include "render/sdl/SDLShader.hpp"

#include <optional>

namespace gargantuan {
	struct SDLFrameContext;
	struct SDLRendererMetrics;

	// Fixed-size renderer-owned derivative. Prepared on the frame command buffer;
	// cache identity advances only when that command buffer is submitted.
	class SDLAtmosphere final {
	  public:
		explicit SDLAtmosphere(SDL_GPUDevice *Device) : Gpu(Device) {}
		~SDLAtmosphere() { Destroy(); }
		SDLAtmosphere(const SDLAtmosphere &) = delete;
		SDLAtmosphere &operator=(const SDLAtmosphere &) = delete;
		[[nodiscard]] SDL_GPUTextureSamplerBinding Prepare(SDLFrameContext &Frame);
		void OnFrameSubmitted();
		void OnFrameAborted();
		void Destroy();
		[[nodiscard]] static float GetCameraAltitude(float Height);

	  private:
		struct Key {
			glm::vec4 Parameters;
			glm::vec4 SunDirectionAltitude;
			glm::vec4 SunRadianceSamples;
			bool operator==(const Key &) const = default;
		};
		bool EnsureResources(SDLRendererMetrics *Metrics);
		void ReleaseTarget(SDLRendererMetrics *Metrics);
		SDL_GPUDevice *Gpu;
		SDL_GPUTexture *Lookup = nullptr;
		SDL_GPUSampler *Sampler = nullptr;
		SDL_GPUGraphicsPipeline *Pipeline = nullptr;
		SDLFileShader Shader;
		std::optional<Key> ActiveKey;
		std::optional<Key> PendingKey;
		bool Unavailable = false;
	};
}
