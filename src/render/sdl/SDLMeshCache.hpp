#pragma once

#include "gargantuan/render/RenderPublication.hpp"
#include "gargantuan/render/RenderProjection.hpp"
#include "gargantuan/render/RenderSnapshot.hpp"
#include "render/sdl/SDLGpuMesh.hpp"

#include <SDL3/SDL_gpu.h>

#include <memory>
#include <unordered_map>

namespace gargantuan {
	struct SDLRendererMetrics;

	class SDLMeshCache final {
	  public:
		explicit SDLMeshCache(SDL_GPUDevice *GpuDevice, SDLRendererMetrics *MetricsValue = nullptr,
			const SDLMeshCache *SharedResources = nullptr, bool ReleaseUploadStagingValue = false)
			: Gpu(GpuDevice), Metrics(MetricsValue), Shared(SharedResources),
			  ReleaseUploadStaging(ReleaseUploadStagingValue || (SharedResources && SharedResources->ReleaseUploadStaging)) {}

		SDLMeshCache(const SDLMeshCache &) = delete;
		SDLMeshCache &operator=(const SDLMeshCache &) = delete;

		[[nodiscard]] bool HasGridMeshes() const noexcept {
			return LocalGrids != 0;
		}
		void SetSharedUploadBytes(std::uint32_t Bytes) noexcept {
			SharedUploadBytes = Bytes;
		}
		void TrackGridUploads(bool Enabled) noexcept {
			Track = Enabled;
			Fit = {};
		}
		[[nodiscard]] std::int32_t NarrowBatchSaving() const noexcept {
			return Fit.Saving;
		}
		void UploadToGpu();
		void ApplyPublication(const RenderPublication &Publication);
		void Destroy();
		[[nodiscard]] const SDLGpuMesh *Find(RenderGeometry Geometry) const;
		[[nodiscard]] const SDLGpuMesh *Find(RenderMeshIdentity Mesh) const;
		[[nodiscard]] bool HasSharedResources() const { return Shared != nullptr; }
		[[nodiscard]] std::uint32_t GridStagingBytes() const { return Staging.Bytes(); }
		// Local ownership only. Shared parents are separate existing owners; do
		// not count them again for every view. Visit during a quiescent diagnostic
		// observation and merge shared index pointers into the unique backing ledger.
		template<class Visitor> void VisitOwnedMeshes(Visitor &&Visit) const {
			for (const auto &[Geometry, Value] : Meshes) { (void)Geometry; Visit(*Value); }
			for (const auto &[Identity, Value] : DynamicMeshes) { (void)Identity; Visit(*Value); }
		}
		template<class Visitor> void VisitTerrainBlendPalettes(const RenderProjection &Projection, Visitor &&Visit) const {
			// Reuse admitted mesh ownership; do not create a second palette-owner
			// table. Removed/full-resync geometry stops renewing demand naturally.
			const auto Inspect=[&](const RenderProjectedObject &Draw) {
				if (!Draw.Visible || !Draw.Mesh) return;
				const auto *Mesh=Find(*Draw.Mesh);
				if (Mesh && Mesh->TerrainBlend && Mesh->TerrainBlend->Palette) Visit(Mesh->TerrainBlend->Palette);
			};
			for (const auto &Draw:Projection.GetTerrainDraws()) Inspect(Draw);
			for (const auto &[Object,Draw]:Projection.GetObjects()) {static_cast<void>(Object);Inspect(Draw);}
		}

	  private:
		SDL_GPUDevice *Gpu = nullptr;
		SDLRendererMetrics *Metrics = nullptr;
		const SDLMeshCache *Shared = nullptr;
		bool Uploaded = false;
		bool ReleaseUploadStaging = false;
		std::uint32_t SharedUploadBytes = SDLGridStaging::PageBytes / 2;
		SDLGridUploadFit Fit;
		bool Track = false;
		SDLGridStaging Staging;
		std::size_t LocalGrids = 0;
		std::unordered_map<RenderGeometry, std::unique_ptr<SDLGpuMesh>> Meshes;
		std::unordered_map<RenderMeshIdentity, std::unique_ptr<SDLGpuMesh>, RenderMeshIdentityHash> DynamicMeshes;
		void DestroyDynamic();
	};
}
