#pragma once

#include "gargantuan/render/Mesh.hpp"
#include "gargantuan/render/RenderPublication.hpp"

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

namespace gargantuan {
	struct SDLRendererMetrics;
	class SDLGridUploadBatch;
	// Per-mesh ownership, not aggregate process memory or physical GPU residency.
	// Referenced indices can alias canonical/publication/other mesh backing: merge
	// their pointers into the existing unique ledger before adding any totals.
	struct SDLMeshBackingAccounting {
		std::uint64_t OwnedVertexBytes = 0, OwnedVertexCapacityBytes = 0;
		std::uint64_t OwnedIndexBytes = 0, OwnedIndexCapacityBytes = 0;
		std::uint64_t ReferencedIndexBytes = 0, ReferencedIndexCapacityBytes = 0;
		std::uint64_t LogicalVertexBufferBytes = 0, LogicalIndexBufferBytes = 0;
		std::uint64_t LogicalUploadStagingBytes = 0;
		std::uint64_t LogicalMaterialFieldStagingBytes = 0;
	};

	// A weak proof of the exact immutable input currently uploaded. It owns no
	// publication history and deliberately cannot prove equivalent new backing.
	struct SDLMeshCreateWitness {
		RenderMeshIdentity Mesh;
		std::uint64_t TopologyRevision{}, VertexRevision{};
		RenderBounds Bounds;
		RenderSkeletonIdentity Skeleton;
		std::uint32_t SkeletonJointCount{};
		bool Compact{}, Skinned{}, Blended{};
		std::weak_ptr<const std::vector<RenderVertex>> Vertices;
		std::weak_ptr<const std::vector<std::uint32_t>> Indices;
		std::weak_ptr<const std::vector<std::uint16_t>> Indices16;
		std::weak_ptr<const std::vector<RenderSkinInfluence>> SkinInfluences;
		std::weak_ptr<const RenderTerrainBlend> TerrainBlend;

		explicit SDLMeshCreateWitness(const RenderMeshCreate &Create)
			: Mesh(Create.Mesh), TopologyRevision(Create.TopologyRevision), VertexRevision(Create.VertexRevision),
			  Bounds(Create.Bounds), Skeleton(Create.Skeleton), SkeletonJointCount(Create.SkeletonJointCount),
			  Compact(bool(Create.Indices16)), Skinned(bool(Create.SkinInfluences)), Blended(bool(Create.TerrainBlend)),
			  Vertices(Create.Vertices), Indices(Create.Indices), Indices16(Create.Indices16),
			  SkinInfluences(Create.SkinInfluences), TerrainBlend(Create.TerrainBlend) {}
		[[nodiscard]] bool Matches(const RenderMeshCreate &Create) const noexcept {
			return Mesh == Create.Mesh && TopologyRevision == Create.TopologyRevision && VertexRevision == Create.VertexRevision &&
				Bounds.Minimum == Create.Bounds.Minimum && Bounds.Maximum == Create.Bounds.Maximum &&
				Skeleton == Create.Skeleton && SkeletonJointCount == Create.SkeletonJointCount &&
				Compact == bool(Create.Indices16) && Skinned == bool(Create.SkinInfluences) && Blended == bool(Create.TerrainBlend) &&
				Create.Vertices && Vertices.lock() == Create.Vertices &&
				(Compact ? Create.Indices16 && Indices16.lock() == Create.Indices16 :
					Create.Indices && Indices.lock() == Create.Indices) &&
				(!Skinned || SkinInfluences.lock() == Create.SkinInfluences) &&
				(!Blended || TerrainBlend.lock() == Create.TerrainBlend);
		}
	};

	struct SDLGpuMesh final : public Mesh {
		SDL_GPUBuffer *VertexBuffer = nullptr;
		std::uint32_t VertexCount = 0;
		std::uint32_t VertexBufferSize = 0;
		SDL_GPUBuffer *IndexBuffer = nullptr;
		std::uint32_t IndexCount = 0;
		std::uint32_t IndexBufferSize = 0;
		// Active byte counts above always describe the CPU arrays. A grid edit
		// can keep a slightly larger allocation until the next replacement.
		std::uint32_t VertexCapacity = 0, IndexCapacity = 0;
		SDL_GPUIndexElementSize IndexElementSize = SDL_GPU_INDEXELEMENTSIZE_32BIT;
		std::shared_ptr<const std::vector<std::uint32_t>> PublishedIndices32;
		std::shared_ptr<const std::vector<std::uint16_t>> CompactIndices;
		SDL_GPUTransferBuffer *TransferBuffer = nullptr;
		std::uint32_t TransferBufferSize = 0;
		SDLRendererMetrics *Metrics = nullptr;
		std::optional<RenderBounds> ImmutablePositionBounds;
		std::uint64_t TopologyRevision = 0;
		std::uint64_t VertexRevision = 0;
		std::optional<SDLMeshCreateWitness> ImmutableCreate;
		// Maintained with vertex updates; no per-draw scan for mask-mip eligibility.
		std::uint32_t NonOpaqueAlphaVertices = 0;
		std::shared_ptr<const RenderTerrainBlend> TerrainBlend;
		SDL_GPUTexture *MaterialFieldTexture = nullptr;
		SDL_GPUSampler *MaterialFieldSampler = nullptr;
		std::uint64_t MaterialFieldUploads = 0, MaterialFieldUploadBytes = 0;

		explicit SDLGpuMesh(Mesh MeshData, SDLRendererMetrics *MetricsValue = nullptr);
		explicit SDLGpuMesh(const RenderMeshCreate &MeshData, SDLRendererMetrics *MetricsValue = nullptr,
			std::vector<Vertex> Storage = {});
		SDL_GPUBuffer *CreateVertexBuffer(SDL_GPUDevice *Gpu);
		SDL_GPUBuffer *CreateIndexBuffer(SDL_GPUDevice *Gpu);
		SDL_GPUTransferBuffer *CreateTransferBuffer(SDL_GPUDevice *Gpu, SDLGpuMesh *Donor = nullptr);
		SDL_GPUTransferBuffer *GetStagingBuffer(SDL_GPUDevice *Gpu, std::uint32_t Required);
		void DestroyTransferBuffer(SDL_GPUDevice *Gpu);
		void Upload(SDL_GPUDevice *Gpu, SDL_GPUCopyPass *CopyPass, SDLGridUploadBatch *Batch = nullptr,
			SDLGpuMesh *Donor = nullptr);
		// Only for a fresh replacement and a retired local mesh in one incremental packet.
		bool TryUploadGrid(SDL_GPUDevice *Gpu, SDL_GPUCopyPass *CopyPass, SDLGpuMesh &Retired, SDLGridUploadBatch &Batch);
		void UploadVertices(
			SDL_GPUDevice *Gpu,
			SDL_GPUCopyPass *CopyPass,
			std::uint32_t FirstVertex,
			const std::vector<RenderVertex> &UpdatedVertices,
			bool VertexOnlyStaging = false
		);
		void Destroy(SDL_GPUDevice *Gpu);
		[[nodiscard]] SDLMeshBackingAccounting GetBackingAccounting() const;

		SDLGpuMesh(const SDLGpuMesh &) = delete;
		SDLGpuMesh &operator=(const SDLGpuMesh &) = delete;
	};

	// One owner per mesh cache. Each page services at most one outstanding
	// copy submission. No mesh keeps a pointer into this storage.
	class SDLGridStaging final {
	  public:
		static constexpr std::uint32_t PageBytes = 64 * 1024;
		static constexpr std::size_t PageCount = 3;
		SDLGridStaging() = default;
		SDLGridStaging(const SDLGridStaging &) = delete;
		SDLGridStaging &operator=(const SDLGridStaging &) = delete;
		[[nodiscard]] std::uint32_t Bytes() const;
		void Destroy(SDL_GPUDevice *Gpu);

	  private:
		friend class SDLGridUploadBatch;
		struct Page {
			SDL_GPUTransferBuffer *Buffer = nullptr;
			SDL_GPUFence *Fence = nullptr;
		};
		std::array<Page, PageCount> Pages{};
		Page *Acquire(SDL_GPUDevice *Gpu, SDLRendererMetrics *Metrics);
	};

	// Simulate the same ordered packet against the two automatic limits, using
	// only eligible bytes. No GPU calls, lookahead, handles or per-mesh storage.
	struct SDLGridUploadFit {
		std::uint32_t Ordinary{}, Narrow{};
		std::int32_t Saving{};

		void Include(std::uint32_t Bytes) noexcept {
			if (Bytes <= SDLGridStaging::PageBytes - Ordinary) {
				Ordinary += Bytes;
				--Saving;
			}
			if (Bytes <= SDLGridStaging::PageBytes / 4 && Bytes <= SDLGridStaging::PageBytes - Narrow) {
				Narrow += Bytes;
				++Saving;
			}
		}
	};

	// Stack-local recording state. Map once and finish the shared copies
	// before any same-publication patches can touch their destinations.
	class SDLGridUploadBatch final {
	  public:
		static constexpr std::size_t MaxMeshes = 32;
		struct Window {
			std::uint32_t Offset, Size;
		};
		SDLGridUploadBatch(
			SDL_GPUDevice *Device,
			SDLGridStaging *Storage,
			std::uint32_t PerMeshBytes = SDLGridStaging::PageBytes / 2,
			SDLGridUploadFit *Fit = nullptr
		)
			: Gpu(Device), Available(Storage), PerMeshLimit(PerMeshBytes), Comparison(Fit) {}
		~SDLGridUploadBatch();
		SDLGridUploadBatch(const SDLGridUploadBatch &) = delete;
		SDLGridUploadBatch &operator=(const SDLGridUploadBatch &) = delete;
		bool TryStage(SDLGpuMesh &Mesh, Window Vertices, Window Indices);
		void Encode(SDL_GPUCopyPass *Pass, SDLRendererMetrics *Metrics);
		[[nodiscard]] bool Submit(SDL_GPUCommandBuffer *Commands);

	  private:
		SDL_GPUDevice *Gpu;
		SDLGridStaging *Available;
		const std::uint32_t PerMeshLimit;
		SDLGridUploadFit *Comparison;
		SDLGridStaging::Page *Current = nullptr;
		std::byte *Mapped = nullptr;
		std::uint32_t Used = 0;
		std::size_t Count = 0;
		std::array<SDL_GPUBufferRegion, 2 * MaxMeshes> Copies;
	};
}
