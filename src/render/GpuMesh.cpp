#include "render/sdl/SDLGpuMesh.hpp"
#include "terrain/ThroughputTrace.hpp"
#include "gargantuan/render/Mesh.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <span>
#include <stdexcept>
#include <utility>

namespace gargantuan {
	namespace {
		std::optional<RenderBounds> GetImmutablePositionBounds(const std::vector<Vertex> &Vertices) {
			// Match the conservative local-coordinate limit used by opaque coverage.
			// An unsupported mesh may still use ordinary drawing; it cannot instance.
			constexpr float MaximumLocalCoordinate = 1.0e6f;
			if (Vertices.empty()) return std::nullopt;
			RenderBounds Bounds{Vertices.front().Position, Vertices.front().Position};
			for (const auto &VertexValue : Vertices) {
				const auto Position = VertexValue.Position;
				if (!std::isfinite(Position.x) || !std::isfinite(Position.y) || !std::isfinite(Position.z) ||
					glm::any(glm::greaterThan(glm::abs(Position), glm::vec3(MaximumLocalCoordinate))))
					return std::nullopt;
				Bounds.Minimum = glm::min(Bounds.Minimum, Position);
				Bounds.Maximum = glm::max(Bounds.Maximum, Position);
			}
			return Bounds;
		}

		using CopyWindow = SDLGridUploadBatch::Window;

		bool IsImmutableGrid(const SDLGpuMesh &Value) {
			return Value.ImmutableCreate && Value.ImmutableCreate->Mesh.Domain == RenderMeshDomain::BlockGrid &&
				!Value.ImmutableCreate->Skinned && !Value.TerrainBlend && Value.PublishedIndices32;
		}

		// Compare only known active bytes. In particular, a grow into retained
		// capacity must write the entire new tail, even after an exact-prefix shrink.
		// Trim common ends, leaving at most one four-byte aligned copy per buffer.
		CopyWindow ChangedBytes(std::span<const std::byte> Before, std::span<const std::byte> After) {
			std::size_t First = 0, End = After.size();
			for (const std::size_t Step : {256u, 4u}) {
				const auto Common = std::min(Before.size(), End);
				while (Common - First >= Step &&
					!std::memcmp(Before.data() + First, After.data() + First, Step))
					First += Step;
				if (End > Before.size()) continue;
				while (End - First >= Step &&
					!std::memcmp(Before.data() + End - Step, After.data() + End - Step, Step))
					End -= Step;
			}
			return {static_cast<std::uint32_t>(First), static_cast<std::uint32_t>(End - First)};
		}

		Mesh ConvertMesh(const RenderMeshCreate &MeshData, std::vector<Vertex> Storage) {
			if (!MeshData.Vertices || !MeshData.HasIndexData() || !MeshData.GetIndexCount() ||
				MeshData.GetIndexCount() % 3 || !MeshData.AreIndicesInRange(MeshData.Vertices->size()))
				throw std::invalid_argument("[Renderer:Mesh] Invalid index payload");
			Mesh Result;
			Result.Vertices = std::move(Storage);
			Result.Vertices.clear();
			Result.Vertices.reserve(MeshData.Vertices->size());
			for (std::size_t Index = 0; Index < MeshData.Vertices->size(); ++Index) {
				const auto &Source = MeshData.Vertices->at(Index);
				auto &Converted = Result.Vertices.emplace_back();
				Converted.Position = Source.Position;
				Converted.Normal = Source.Normal;
				Converted.UV = Source.TextureCoordinate;
				Converted.Tangent = Source.Tangent;
				Converted.Tint = Source.Tint;
				if (MeshData.SkinInfluences) {
					Converted.Joints = MeshData.SkinInfluences->at(Index).Joints;
					Converted.Weights = MeshData.SkinInfluences->at(Index).Weights;
				}
			}
			return Result;
		}
	}

	SDLGpuMesh::SDLGpuMesh(Mesh mesh, SDLRendererMetrics *MetricsValue)
		: Mesh(std::move(mesh)), Metrics(MetricsValue) {
		constexpr auto MaximumBufferSize = std::numeric_limits<std::uint32_t>::max();
		if (Vertices.size() > MaximumBufferSize / sizeof(Vertex) ||
			Indices.size() > MaximumBufferSize / sizeof(std::uint32_t)) {
			throw std::length_error("Mesh data exceeds the SDL GPU buffer size limit");
		}
		const auto VertexBytes = Vertices.size() * sizeof(Vertex);
		const auto IndexBytes = Indices.size() * sizeof(std::uint32_t);
		if (VertexBytes > MaximumBufferSize - IndexBytes) {
			throw std::length_error("Combined mesh data exceeds the SDL GPU transfer buffer size limit");
		}
		this->VertexCount = static_cast<std::uint32_t>(Vertices.size());
		for (const auto &Value : Vertices) NonOpaqueAlphaVertices += Value.Tint[3] != 255;
		this->VertexBufferSize = static_cast<std::uint32_t>(VertexBytes);
		this->IndexCount = static_cast<std::uint32_t>(Indices.size());
		this->IndexBufferSize = static_cast<std::uint32_t>(IndexBytes);
		ImmutablePositionBounds = GetImmutablePositionBounds(Vertices);
	}

	SDLGpuMesh::SDLGpuMesh(const RenderMeshCreate &MeshData, SDLRendererMetrics *MetricsValue, std::vector<Vertex> Storage)
		: SDLGpuMesh(ConvertMesh(MeshData, std::move(Storage)), MetricsValue) {
		TopologyRevision = MeshData.TopologyRevision;
		VertexRevision = MeshData.VertexRevision;
		TerrainBlend = MeshData.TerrainBlend;
		ImmutableCreate.emplace(MeshData);
		if (MeshData.Indices) {
			constexpr auto MaximumBufferSize = std::numeric_limits<std::uint32_t>::max();
			const auto PayloadBytes = MeshData.GetIndexBytes();
			if (PayloadBytes > MaximumBufferSize - VertexBufferSize)
				throw std::length_error("Combined mesh exceeds SDL transfer buffer limits");
			// Publication indices are immutable and never patched in place. Match
			// compact-index ownership instead of retaining an identical uint32 copy.
			PublishedIndices32 = MeshData.Indices;
			IndexCount = static_cast<std::uint32_t>(MeshData.GetIndexCount());
			IndexBufferSize = static_cast<std::uint32_t>(PayloadBytes);
		} else if (MeshData.Indices16) {
			constexpr auto MaximumBufferSize = std::numeric_limits<std::uint32_t>::max();
			const auto PayloadBytes = MeshData.GetIndexBytes();
			if (PayloadBytes > MaximumBufferSize - 3)
				throw std::length_error("Compact index buffer exceeds SDL buffer limits");
			// Keep copy regions aligned even when an odd triangle count has six
			// payload bytes modulo four. Padding is never an additional index.
			const auto BufferBytes = (PayloadBytes + 3) & ~std::size_t(3);
			if (BufferBytes > MaximumBufferSize - VertexBufferSize)
				throw std::length_error("Combined compact mesh exceeds SDL transfer buffer limits");
			CompactIndices = MeshData.Indices16;
			IndexElementSize = SDL_GPU_INDEXELEMENTSIZE_16BIT;
			IndexCount = static_cast<std::uint32_t>(MeshData.GetIndexCount());
			IndexBufferSize = static_cast<std::uint32_t>(BufferBytes);
		}
		if(TerrainBlend && (TerrainBlend->MaterialField ? TerrainBlend->MaterialField->size() : 1) >
			std::numeric_limits<std::uint32_t>::max()-std::size_t(VertexBufferSize)-IndexBufferSize)
			throw std::length_error("[Render:TerrainMaterialField] Combined mesh transfer exceeds SDL limits");
		if (Metrics && MeshData.SkinInfluences) ++Metrics->SkinnedSourceResourceCreations;
		if (MeshData.SkinInfluences) ImmutablePositionBounds.reset();
	}

	SDLMeshBackingAccounting SDLGpuMesh::GetBackingAccounting() const {
		SDLMeshBackingAccounting Result{
			.OwnedVertexBytes = Vertices.size() * sizeof(Vertex),
			.OwnedVertexCapacityBytes = Vertices.capacity() * sizeof(Vertex),
			.OwnedIndexBytes = Indices.size() * sizeof(std::uint32_t),
			.OwnedIndexCapacityBytes = Indices.capacity() * sizeof(std::uint32_t),
		};
		if (PublishedIndices32) {
			Result.ReferencedIndexBytes = PublishedIndices32->size() * sizeof(std::uint32_t);
			Result.ReferencedIndexCapacityBytes = PublishedIndices32->capacity() * sizeof(std::uint32_t);
		} else if (CompactIndices) {
			Result.ReferencedIndexBytes = CompactIndices->size() * sizeof(std::uint16_t);
			Result.ReferencedIndexCapacityBytes = CompactIndices->capacity() * sizeof(std::uint16_t);
		}
		Result.LogicalVertexBufferBytes = VertexBuffer ? VertexCapacity : 0;
		Result.LogicalIndexBufferBytes = IndexBuffer ? IndexCapacity : 0;
		Result.LogicalUploadStagingBytes = TransferBuffer ? TransferBufferSize : 0;
		if (TerrainBlend && TransferBuffer) {
			const auto Bytes = TerrainBlend->MaterialField ? TerrainBlend->MaterialField->size() : 1;
			if (TransferBufferSize >= std::uint64_t(VertexBufferSize) + IndexBufferSize + Bytes)
				Result.LogicalMaterialFieldStagingBytes = Bytes;
		}
		return Result;
	}

	SDL_GPUBuffer *SDLGpuMesh::CreateVertexBuffer(SDL_GPUDevice *gpu) {
		if (VertexBuffer) {
			return VertexBuffer;
		}

		SDL_GPUBufferCreateInfo info = {.usage = SDL_GPU_BUFFERUSAGE_VERTEX, .size = VertexBufferSize};
		VertexBuffer = SDL_CreateGPUBuffer(gpu, &info);
		if (!VertexBuffer) throw std::runtime_error(std::format("Failed to create vertex buffer: {}", SDL_GetError()));
		VertexCapacity = VertexBufferSize;
		if (Metrics) ++Metrics->VertexBufferCreations;

		return VertexBuffer;
	}

	SDL_GPUBuffer *SDLGpuMesh::CreateIndexBuffer(SDL_GPUDevice *gpu) {
		if (IndexBuffer) {
			return IndexBuffer;
		}

		SDL_GPUBufferCreateInfo info = {.usage = SDL_GPU_BUFFERUSAGE_INDEX, .size = IndexBufferSize};
		IndexBuffer = SDL_CreateGPUBuffer(gpu, &info);
		if (!IndexBuffer) throw std::runtime_error(std::format("Failed to create index buffer: {}", SDL_GetError()));
		IndexCapacity = IndexBufferSize;
		if (Metrics) ++Metrics->IndexBufferCreations;

		return IndexBuffer;
	}

	SDL_GPUTransferBuffer *SDLGpuMesh::CreateTransferBuffer(SDL_GPUDevice *gpu, SDLGpuMesh *Donor) {
		const auto Required = VertexBufferSize + IndexBufferSize + static_cast<std::uint32_t>(
			TerrainBlend ? TerrainBlend->MaterialField ? TerrainBlend->MaterialField->size() : 1 : 0);
		if (TransferBuffer && TransferBufferSize >= Required) return TransferBuffer;
		const bool Refill = Donor && !TransferBuffer && IsImmutableGrid(*this) && IsImmutableGrid(*Donor) &&
			Donor->TransferBuffer && Donor->TransferBufferSize >= Required;
		if (Refill) {
			TransferBuffer = std::exchange(Donor->TransferBuffer, nullptr);
			TransferBufferSize = std::exchange(Donor->TransferBufferSize, 0);
		} else {
			GetStagingBuffer(gpu, Required);
		}

		// A prior submission may still read the donor. Cycle before replacing every active byte.
		void *pointer = SDL_MapGPUTransferBuffer(gpu, TransferBuffer, Refill);
		if (!pointer) {
			DestroyTransferBuffer(gpu);
			throw std::runtime_error(std::format("Failed to map mesh transfer buffer: {}", SDL_GetError()));
		}
		std::memcpy(pointer, Vertices.data(), VertexBufferSize);
		const auto IndexPayloadBytes = CompactIndices ? CompactIndices->size() * sizeof(std::uint16_t) :
			PublishedIndices32 ? PublishedIndices32->size() * sizeof(std::uint32_t) : Indices.size() * sizeof(std::uint32_t);
		std::memcpy((uint8_t *)pointer + VertexBufferSize,
			CompactIndices ? static_cast<const void *>(CompactIndices->data()) :
			PublishedIndices32 ? static_cast<const void *>(PublishedIndices32->data()) : static_cast<const void *>(Indices.data()), IndexPayloadBytes);
		if (IndexPayloadBytes < IndexBufferSize)
			std::memset((uint8_t *)pointer + VertexBufferSize + IndexPayloadBytes, 0, IndexBufferSize - IndexPayloadBytes);
		if(TerrainBlend) {
			auto *Destination=static_cast<std::uint8_t *>(pointer)+VertexBufferSize+IndexBufferSize;
			if(TerrainBlend->MaterialField) std::memcpy(Destination,TerrainBlend->MaterialField->data(),TerrainBlend->MaterialField->size());
			else *Destination=255;
		}
		SDL_UnmapGPUTransferBuffer(gpu, TransferBuffer);
		return TransferBuffer;
	}

	SDL_GPUTransferBuffer *SDLGpuMesh::GetStagingBuffer(SDL_GPUDevice *Gpu, std::uint32_t Required) {
		if (TransferBuffer && TransferBufferSize < Required) DestroyTransferBuffer(Gpu);
		if (TransferBuffer) return TransferBuffer;
		const SDL_GPUTransferBufferCreateInfo Info{
			.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = Required};
		TransferBuffer = SDL_CreateGPUTransferBuffer(Gpu, &Info);
		if (!TransferBuffer)
			throw std::runtime_error(std::format("[Renderer:Mesh] Could not allocate mesh staging: {}", SDL_GetError()));
		TransferBufferSize = Info.size;
		if (Metrics) ++Metrics->TransferBufferCreations;
		return TransferBuffer;
	}

	void SDLGpuMesh::DestroyTransferBuffer(SDL_GPUDevice *gpu) {
		if (TransferBuffer) {
			SDL_ReleaseGPUTransferBuffer(gpu, TransferBuffer);
			TransferBuffer = nullptr;
		}
		TransferBufferSize = 0;
	}

	void SDLGpuMesh::Upload(SDL_GPUDevice *gpu, SDL_GPUCopyPass *copyPass, SDLGridUploadBatch *Batch, SDLGpuMesh *Donor) {
		terrain::trace::Scope Trace("GpuMeshUploadSubmission", 0, 0, 0, 0, 0,
			static_cast<std::uint64_t>(VertexBufferSize) + IndexBufferSize);
		if (Batch && Batch->TryStage(*this, {0, VertexBufferSize}, {0, IndexBufferSize})) return;
		auto transferBuffer = CreateTransferBuffer(gpu, Donor);

		SDL_GPUTransferBufferLocation vertexSource{.transfer_buffer = transferBuffer, .offset = 0};
		SDL_GPUBufferRegion vertexDestination{.buffer = CreateVertexBuffer(gpu), .offset = 0, .size = VertexBufferSize};
		SDL_UploadToGPUBuffer(copyPass, &vertexSource, &vertexDestination, false);

		SDL_GPUTransferBufferLocation indexSource{.transfer_buffer = transferBuffer, .offset = VertexBufferSize};
		SDL_GPUBufferRegion indexDestination{.buffer = CreateIndexBuffer(gpu), .offset = 0, .size = IndexBufferSize};
		SDL_UploadToGPUBuffer(copyPass, &indexSource, &indexDestination, false);
		if(TerrainBlend) {
			const auto E=TerrainBlend->MaterialField ? TerrainBlend->MaterialExtent : glm::uvec3(1);
			if(!MaterialFieldTexture) {
				// SDL GPU forbids sampler usage with integer texture formats. R8_UNORM
				// retains every packed byte; the shader uses unfiltered texelFetch and
				// rounds the normalized value back to its exact palette identity.
				SDL_GPUTextureCreateInfo Info{.type=SDL_GPU_TEXTURETYPE_3D,.format=SDL_GPU_TEXTUREFORMAT_R8_UNORM,
					.usage=SDL_GPU_TEXTUREUSAGE_SAMPLER,.width=E.x,.height=E.y,.layer_count_or_depth=E.z,.num_levels=1};
				MaterialFieldTexture=SDL_CreateGPUTexture(gpu,&Info);
				if(!MaterialFieldTexture) throw std::runtime_error(std::format("[Render:TerrainMaterialField] Texture allocation failed: {}",SDL_GetError()));
				SDL_GPUSamplerCreateInfo Sampler{.min_filter=SDL_GPU_FILTER_NEAREST,.mag_filter=SDL_GPU_FILTER_NEAREST,
					.mipmap_mode=SDL_GPU_SAMPLERMIPMAPMODE_NEAREST,.address_mode_u=SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
					.address_mode_v=SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,.address_mode_w=SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE};
				MaterialFieldSampler=SDL_CreateGPUSampler(gpu,&Sampler);
				if(!MaterialFieldSampler) throw std::runtime_error(std::format("[Render:TerrainMaterialField] Sampler allocation failed: {}",SDL_GetError()));
			}
			SDL_GPUTextureTransferInfo Source{.transfer_buffer=transferBuffer,.offset=VertexBufferSize+IndexBufferSize,
				.pixels_per_row=E.x,.rows_per_layer=E.y};
			SDL_GPUTextureRegion Destination{.texture=MaterialFieldTexture,.w=E.x,.h=E.y,.d=E.z};
			SDL_UploadToGPUTexture(copyPass,&Source,&Destination,false);
			++MaterialFieldUploads;
			MaterialFieldUploadBytes += std::uint64_t(E.x) * E.y * E.z;
			if(Metrics) {++Metrics->UploadOperations;Metrics->UploadedBytes+=std::size_t(E.x)*E.y*E.z;}
		}
		if (Metrics) {
			Metrics->UploadOperations += 2;
			Metrics->UploadedBytes += static_cast<std::uint64_t>(VertexBufferSize) + IndexBufferSize;
		}
	}

	std::uint32_t SDLGridStaging::Bytes() const {
		std::uint32_t Total = 0;
		for (const auto &Slot : Pages) if (Slot.Buffer) Total += PageBytes;
		return Total;
	}

	void SDLGridStaging::Destroy(SDL_GPUDevice *Gpu) {
		// SDL retires submitted uses even when the logical owner goes away.
		for (auto &Slot : Pages) {
			if (Slot.Fence) SDL_ReleaseGPUFence(Gpu, Slot.Fence);
			if (Slot.Buffer) SDL_ReleaseGPUTransferBuffer(Gpu, Slot.Buffer);
			Slot = {};
		}
	}

	SDLGridStaging::Page *SDLGridStaging::Acquire(SDL_GPUDevice *Gpu, SDLRendererMetrics *Metrics) {
		for (auto &Slot : Pages) {
			if (Slot.Fence) {
				if (!SDL_QueryGPUFence(Gpu, Slot.Fence)) continue;
				SDL_ReleaseGPUFence(Gpu, Slot.Fence);
				Slot.Fence = nullptr;
			}
			if (!Slot.Buffer) {
				const SDL_GPUTransferBufferCreateInfo Info{.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = PageBytes};
				Slot.Buffer = SDL_CreateGPUTransferBuffer(Gpu, &Info);
				if (!Slot.Buffer)
					throw std::runtime_error(std::format("[Renderer:Mesh] Grid staging allocation failed: {}", SDL_GetError()));
				if (Metrics) ++Metrics->TransferBufferCreations;
			}
			return &Slot;
		}
		if (Metrics) ++Metrics->GridStagingBusy;
		return nullptr;
	}

	SDLGridUploadBatch::~SDLGridUploadBatch() {
		if (Mapped) SDL_UnmapGPUTransferBuffer(Gpu, Current->Buffer);
	}

	bool SDLGridUploadBatch::TryStage(SDLGpuMesh &Mesh, Window Vertices, Window Indices) {
		const auto Valid = [](Window Part, std::uint32_t Limit) {
			return (Part.Offset | Part.Size) % 4 == 0 && Part.Offset <= Limit && Part.Size <= Limit - Part.Offset;
		};
		if ((Current ? !Mapped : !Available) || Mesh.TransferBuffer || !IsImmutableGrid(Mesh) ||
			!Valid(Vertices, Mesh.VertexBufferSize) || !Valid(Indices, Mesh.IndexBufferSize)) return false;
		const auto Bytes = Vertices.Size + Indices.Size;
		if (!Bytes || Bytes > SDLGridStaging::PageBytes / 2 || Count + 2 > Copies.size()) return false;
		if (Comparison) Comparison->Include(Bytes);
		if (Bytes > PerMeshLimit || Bytes > SDLGridStaging::PageBytes - Used) return false;
		if (!Current) {
			Current = Available->Acquire(Gpu, Mesh.Metrics);
			Available = nullptr; // If busy, use dedicated transfers for the rest of this packet.
			if (!Current) return false;
			Mapped = static_cast<std::byte *>(SDL_MapGPUTransferBuffer(Gpu, Current->Buffer, false));
			if (!Mapped)
				throw std::runtime_error(std::format("[Renderer:Mesh] Grid staging map failed: {}", SDL_GetError()));
		}
		const auto Append = [&](SDL_GPUBuffer *Buffer, Window Part, const void *Source) {
			std::memcpy(Mapped + Used, static_cast<const std::byte *>(Source) + Part.Offset, Part.Size);
			Copies[Count++] = {.buffer = Buffer, .offset = Part.Offset, .size = Part.Size};
			Used += Part.Size;
		};
		if (Vertices.Size) Append(Mesh.CreateVertexBuffer(Gpu), Vertices, Mesh.Vertices.data());
		if (Indices.Size) Append(Mesh.CreateIndexBuffer(Gpu), Indices, Mesh.PublishedIndices32->data());
		return true;
	}

	void SDLGridUploadBatch::Encode(SDL_GPUCopyPass *Pass, SDLRendererMetrics *Metrics) {
		if (!Mapped) return;
		SDL_UnmapGPUTransferBuffer(Gpu, Current->Buffer);
		Mapped = nullptr;
		SDL_GPUTransferBufferLocation Source{.transfer_buffer = Current->Buffer, .offset = 0};
		for (std::size_t I = 0; I < Count; ++I) {
			SDL_UploadToGPUBuffer(Pass, &Source, &Copies[I], false);
			Source.offset += Copies[I].size;
		}
		if (Metrics) {
			Metrics->UploadOperations += Count;
			Metrics->UploadedBytes += Used;
		}
	}

	bool SDLGridUploadBatch::Submit(SDL_GPUCommandBuffer *Commands) {
		if (!Current) return SDL_SubmitGPUCommandBuffer(Commands);
		Current->Fence = SDL_SubmitGPUCommandBufferAndAcquireFence(Commands);
		return Current->Fence != nullptr;
	}

	bool SDLGpuMesh::TryUploadGrid(SDL_GPUDevice *Gpu, SDL_GPUCopyPass *CopyPass, SDLGpuMesh &Retired,
		SDLGridUploadBatch &Batch) {
		static_assert(sizeof(Vertex) % 4 == 0);
		const auto Fits = [](std::uint32_t Size, std::uint32_t Capacity) {
			return Size <= Capacity && Capacity - Size <= Capacity / 8;
		};
		if (!IsImmutableGrid(*this) || !IsImmutableGrid(Retired) || !Retired.VertexBuffer || !Retired.IndexBuffer ||
			!Fits(VertexBufferSize, Retired.VertexCapacity) || !Fits(IndexBufferSize, Retired.IndexCapacity) ||
			ImmutableCreate->Bounds.Minimum != Retired.ImmutableCreate->Bounds.Minimum ||
			ImmutableCreate->Bounds.Maximum != Retired.ImmutableCreate->Bounds.Maximum)
			return false;

		// Bounds are a pairing hint only. Compare the actual uploaded layout, including
		// winding and tint. Keep this create's identity, CPU backing and recovery proof.
		const auto V = std::as_bytes(std::span(Vertices));
		const auto I = std::as_bytes(std::span(*PublishedIndices32));
		const auto VertexRange = ChangedBytes(std::as_bytes(std::span(Retired.Vertices)), V);
		const auto IndexRange = ChangedBytes(std::as_bytes(std::span(*Retired.PublishedIndices32)), I);
		VertexBuffer = std::exchange(Retired.VertexBuffer, nullptr);
		IndexBuffer = std::exchange(Retired.IndexBuffer, nullptr);
		VertexCapacity = std::exchange(Retired.VertexCapacity, 0);
		IndexCapacity = std::exchange(Retired.IndexCapacity, 0);
		TransferBuffer = std::exchange(Retired.TransferBuffer, nullptr);
		TransferBufferSize = std::exchange(Retired.TransferBufferSize, 0);

		const auto Bytes = VertexRange.Size + IndexRange.Size;
		if (!Bytes) return true;
		terrain::trace::Scope Trace("GpuMeshUploadSubmission", 0, 0, 0, 0, 0, Bytes);
		if (!TransferBuffer && Batch.TryStage(*this, VertexRange, IndexRange)) return true;
		auto *Staging = GetStagingBuffer(Gpu, Bytes);
		// Never write a transfer still referenced by prior work. Destinations
		// remain on their current backing so untouched bytes survive the copy.
		auto *Mapped = static_cast<std::byte *>(SDL_MapGPUTransferBuffer(Gpu, Staging, true));
		if (!Mapped) throw std::runtime_error(std::format("[Renderer:Mesh] Grid upload map failed: {}", SDL_GetError()));
		if (VertexRange.Size) std::memcpy(Mapped, V.data() + VertexRange.Offset, VertexRange.Size);
		if (IndexRange.Size) std::memcpy(Mapped + VertexRange.Size, I.data() + IndexRange.Offset, IndexRange.Size);
		SDL_UnmapGPUTransferBuffer(Gpu, Staging);
		const auto Copy = [&](SDL_GPUBuffer *Buffer, CopyWindow Range, std::uint32_t Offset) {
			if (!Range.Size) return;
			const SDL_GPUTransferBufferLocation Source{.transfer_buffer = Staging, .offset = Offset};
			const SDL_GPUBufferRegion Target{.buffer = Buffer, .offset = Range.Offset, .size = Range.Size};
			SDL_UploadToGPUBuffer(CopyPass, &Source, &Target, false);
			if (Metrics) {
				++Metrics->UploadOperations;
				Metrics->UploadedBytes += Range.Size;
			}
		};
		Copy(VertexBuffer, VertexRange, 0);
		Copy(IndexBuffer, IndexRange, VertexRange.Size);
		return true;
	}

	void SDLGpuMesh::UploadVertices(
		SDL_GPUDevice *Gpu,
		SDL_GPUCopyPass *CopyPass,
		std::uint32_t FirstVertex,
		const std::vector<RenderVertex> &UpdatedVertices,
		bool VertexOnlyStaging
	) {
		if (static_cast<std::size_t>(FirstVertex) > Vertices.size() ||
			UpdatedVertices.size() > Vertices.size() - FirstVertex)
			throw std::out_of_range("Dynamic mesh vertex update exceeds its persistent buffer");
		if (UpdatedVertices.size() > std::numeric_limits<std::uint32_t>::max() / sizeof(Vertex))
			throw std::length_error("Dynamic mesh vertex update exceeds the SDL transfer limit");
		ImmutablePositionBounds.reset();
		// Partial updates replace the uploaded contents without replacing the
		// original immutable backing. Never retain an obsolete full-create proof.
		ImmutableCreate.reset();
		for (std::size_t Index = 0; Index < UpdatedVertices.size(); ++Index) {
			const auto &Source = UpdatedVertices[Index];
			auto &Destination = Vertices[FirstVertex + Index];
			NonOpaqueAlphaVertices -= Destination.Tint[3] != 255;
			NonOpaqueAlphaVertices += Source.Tint[3] != 255;
			Destination.Position = Source.Position;
			Destination.Normal = Source.Normal;
			Destination.UV = Source.TextureCoordinate;
			Destination.Tangent = Source.Tangent;
			Destination.Tint = Source.Tint;
		}
		const auto Bytes = static_cast<std::uint32_t>(UpdatedVertices.size() * sizeof(Vertex));
		// Initial index/material bytes have no consumer in a vertex-only update.
		auto *RangeTransfer = VertexOnlyStaging ? GetStagingBuffer(Gpu, VertexBufferSize) : CreateTransferBuffer(Gpu);
		auto *Mapped = SDL_MapGPUTransferBuffer(Gpu, RangeTransfer, true);
		if (!Mapped)
			throw std::runtime_error(std::format("Failed to map dynamic mesh transfer buffer: {}", SDL_GetError()));
		std::memcpy(Mapped, Vertices.data() + FirstVertex, Bytes);
		SDL_UnmapGPUTransferBuffer(Gpu, RangeTransfer);
		SDL_GPUTransferBufferLocation Source{.transfer_buffer = RangeTransfer, .offset = 0};
		SDL_GPUBufferRegion Destination{
			.buffer = VertexBuffer,
			.offset = FirstVertex * static_cast<std::uint32_t>(sizeof(Vertex)),
			.size = Bytes,
		};
		const bool FullReplacement = FirstVertex == 0 && UpdatedVertices.size() == Vertices.size();
		// Cycling the destination is only valid when every byte is replaced. A partial
		// deformable update must preserve the untouched regions of the current backing.
		SDL_UploadToGPUBuffer(CopyPass, &Source, &Destination, FullReplacement);
		if (Metrics) {
			if (FullReplacement) ++Metrics->BufferCycleRequests;
			++Metrics->UploadOperations;
			Metrics->UploadedBytes += Bytes;
		}
	}

	void SDLGpuMesh::Destroy(SDL_GPUDevice *gpu) {
		DestroyTransferBuffer(gpu);
		if(MaterialFieldTexture) {SDL_ReleaseGPUTexture(gpu,MaterialFieldTexture);MaterialFieldTexture=nullptr;}
		if(MaterialFieldSampler) {SDL_ReleaseGPUSampler(gpu,MaterialFieldSampler);MaterialFieldSampler=nullptr;}

		if (VertexBuffer) {
			SDL_ReleaseGPUBuffer(gpu, VertexBuffer);
			VertexBuffer = nullptr;
			VertexCapacity = 0;
		}

		if (IndexBuffer) {
			SDL_ReleaseGPUBuffer(gpu, IndexBuffer);
			IndexBuffer = nullptr;
			IndexCapacity = 0;
		}
	}
} // namespace gargantuan
