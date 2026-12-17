#pragma once

#include "render/sdl/SDLGpuMesh.hpp"
#include "render/sdl/SDLMeshCache.hpp"

#include <SDL3/SDL.h>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace gargantuan::mesh_backing_test {

inline void Require(bool Value, const char *Message) {
	if (!Value) throw std::runtime_error(std::string("[Renderer:MeshBacking] ") + Message);
}

inline RenderMeshCreate Source(bool Compact) {
	RenderMeshCreate Result;
	Result.Mesh = {901, 1}; Result.TopologyRevision = Result.VertexRevision = 1;
	Result.Vertices = std::make_shared<const std::vector<RenderVertex>>(std::initializer_list<RenderVertex>{
		{{-1, -1, 0}, {0, 0, 1}}, {{1, -1, 0}, {0, 0, 1}}, {{0, 1, 0}, {0, 0, 1}}});
	Result.Bounds = {{-1, -1, 0}, {1, 1, 0}};
	if (Compact) Result.Indices16 = std::make_shared<const std::vector<std::uint16_t>>(
		std::initializer_list<std::uint16_t>{0, 1, 2});
	else Result.Indices = std::make_shared<const std::vector<std::uint32_t>>(
		std::initializer_list<std::uint32_t>{0, 1, 2});
	return Result;
}

inline void Cpu() {
	static_assert(std::is_same_v<decltype(SDLGpuMesh::PublishedIndices32),
		std::shared_ptr<const std::vector<std::uint32_t>>>);
	static_assert(std::is_same_v<decltype(SDLGpuMesh::CompactIndices),
		std::shared_ptr<const std::vector<std::uint16_t>>>);
	Mesh Owned;
	Owned.Vertices.resize(3); Owned.Indices = {0, 1, 2};
	for (auto &Value : Owned.Vertices) {
		Value.Position = {0, 0, 0}; Value.Normal = {0, 0, 1}; Value.UV = {0, 0};
	}
	const auto *VertexPointer = Owned.Vertices.data();
	const auto *IndexPointer = Owned.Indices.data();
	const auto VertexCapacity = Owned.Vertices.capacity(), IndexCapacity = Owned.Indices.capacity();
	SDLGpuMesh Moved(std::move(Owned));
	Require(Moved.Vertices.data() == VertexPointer && Moved.Indices.data() == IndexPointer,
		"by-value Mesh failed to transfer its existing arrays");
	const auto OwnedBytes = Moved.GetBackingAccounting();
	Require(OwnedBytes.OwnedVertexCapacityBytes == VertexCapacity * sizeof(Vertex) &&
		OwnedBytes.OwnedIndexCapacityBytes == IndexCapacity * sizeof(std::uint32_t) &&
		OwnedBytes.ReferencedIndexBytes == 0 && OwnedBytes.LogicalUploadStagingBytes == 0,
		"owned CPU capacity and native allocations are conflated");
	for (const bool Compact : {false, true}) {
		auto Input = Source(Compact);
		const auto WeakVertices = std::weak_ptr(Input.Vertices);
		const auto Weak32 = std::weak_ptr(Input.Indices);
		const auto Weak16 = std::weak_ptr(Input.Indices16);
		auto First = std::make_unique<SDLGpuMesh>(Input);
		auto Second = std::make_unique<SDLGpuMesh>(Input);
		Require(First->PublishedIndices32 == Input.Indices && Second->PublishedIndices32 == Input.Indices &&
			First->CompactIndices == Input.Indices16 && Second->CompactIndices == Input.Indices16 &&
			First->Indices.empty() && First->Indices.capacity() == 0,
			"published index backing was copied or changed");
		const auto Counts = First->GetBackingAccounting();
		Require(Counts.OwnedIndexBytes == 0 && Counts.OwnedIndexCapacityBytes == 0 &&
			Counts.ReferencedIndexBytes == (Compact ? 6u : 12u) &&
			Counts.ReferencedIndexCapacityBytes == Input.GetIndexCapacityBytes() &&
			First->IndexBufferSize == (Compact ? 8u : 12u), "shared payload/capacity or compact padding is wrong");
		Input.Vertices.reset(); Input.Indices.reset(); Input.Indices16.reset();
		Require(WeakVertices.expired() && (!Compact ? !Weak32.expired() : !Weak16.expired()),
			"backend must retain only the immutable index source, not the source vertices/publication");
		First.reset();
		Require(!Compact ? !Weak32.expired() : !Weak16.expired(), "one owner prematurely dropped shared indices");
		Second.reset();
		Require(!Compact ? Weak32.expired() : Weak16.expired(), "last backend owner retained source indices");
	}
	for (const unsigned Invalid : {0u, 1u}) {
		auto Input = Source(false);
		if (Invalid == 0) Input.Indices16 = Source(true).Indices16;
		else Input.Indices = std::make_shared<const std::vector<std::uint32_t>>(
			std::initializer_list<std::uint32_t>{0, 1, 3});
		bool Denied = false;
		try { SDLGpuMesh Rejected(Input); } catch (const std::invalid_argument &) { Denied = true; }
		Require(Denied, "ambiguous or out-of-range immutable indices were admitted");
	}
}

// This explicit test waits for its own copy fence. Production upload scheduling
// and physical-retirement semantics are unchanged by the ownership correction.
inline void Gpu() {
	struct VideoOwner {
		VideoOwner() { Require(SDL_InitSubSystem(SDL_INIT_VIDEO), "SDL video startup failed"); }
		~VideoOwner() { SDL_QuitSubSystem(SDL_INIT_VIDEO); }
	} Video;
	std::unique_ptr<SDL_GPUDevice, decltype(&SDL_DestroyGPUDevice)> Device(
		SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_METALLIB,
			false, nullptr), SDL_DestroyGPUDevice);
	Require(bool(Device), "native GPU device unavailable");
	const auto CheckBuffers = [&](const SDLGpuMesh &Mesh) {
		const std::uint32_t Size = Mesh.VertexBufferSize + Mesh.IndexBufferSize;
		const SDL_GPUTransferBufferCreateInfo Info{.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = Size};
		auto ReleaseTransfer = [&](SDL_GPUTransferBuffer *Buffer) { SDL_ReleaseGPUTransferBuffer(Device.get(), Buffer); };
		std::unique_ptr<SDL_GPUTransferBuffer, decltype(ReleaseTransfer)> Download(
			SDL_CreateGPUTransferBuffer(Device.get(), &Info), ReleaseTransfer);
		Require(bool(Download), "native download allocation failed");
		auto *Commands = SDL_AcquireGPUCommandBuffer(Device.get());
		Require(Commands, "native copy commands unavailable");
		auto *Copy = SDL_BeginGPUCopyPass(Commands);
		if (!Copy) { SDL_CancelGPUCommandBuffer(Commands); Require(false, "native copy pass unavailable"); }
		const SDL_GPUBufferRegion VertexSource{.buffer = Mesh.VertexBuffer, .offset = 0, .size = Mesh.VertexBufferSize};
		const SDL_GPUBufferRegion IndexSource{.buffer = Mesh.IndexBuffer, .offset = 0, .size = Mesh.IndexBufferSize};
		const SDL_GPUTransferBufferLocation VertexTarget{.transfer_buffer = Download.get(), .offset = 0};
		const SDL_GPUTransferBufferLocation IndexTarget{.transfer_buffer = Download.get(), .offset = Mesh.VertexBufferSize};
		SDL_DownloadFromGPUBuffer(Copy, &VertexSource, &VertexTarget);
		SDL_DownloadFromGPUBuffer(Copy, &IndexSource, &IndexTarget);
		SDL_EndGPUCopyPass(Copy);
		auto *Fence = SDL_SubmitGPUCommandBufferAndAcquireFence(Commands);
		Require(Fence, "native download submission failed");
		const bool Complete = SDL_WaitForGPUFences(Device.get(), true, &Fence, 1);
		SDL_ReleaseGPUFence(Device.get(), Fence);
		Require(Complete, "native copy did not complete; bytes must not be mapped");
		auto *Bytes = static_cast<const std::uint8_t *>(SDL_MapGPUTransferBuffer(Device.get(), Download.get(), false));
		Require(Bytes, "completed native download could not be mapped");
		const bool VerticesEqual = std::memcmp(Bytes, Mesh.Vertices.data(), Mesh.VertexBufferSize) == 0;
		bool IndicesEqual = false;
		if (Mesh.CompactIndices) {
			IndicesEqual = std::memcmp(Bytes + Mesh.VertexBufferSize, Mesh.CompactIndices->data(), 6) == 0 &&
				Bytes[Mesh.VertexBufferSize + 6] == 0 && Bytes[Mesh.VertexBufferSize + 7] == 0;
		} else IndicesEqual = std::memcmp(Bytes + Mesh.VertexBufferSize,
			Mesh.PublishedIndices32->data(), Mesh.IndexBufferSize) == 0;
		SDL_UnmapGPUTransferBuffer(Device.get(), Download.get());
		Require(VerticesEqual && IndicesEqual, "actual buffer contents differ from retained CPU/upload inputs");
	};
	for (const bool Compact : {false, true}) {
		auto Input = Source(Compact);
		const auto OriginalVertices = Input.Vertices;
		const auto Expected32 = Input.Indices;
		const auto Expected16 = Input.Indices16;
		SDLGpuMesh Mesh(Input);
		struct MeshOwner { SDLGpuMesh &Mesh; SDL_GPUDevice *Device; ~MeshOwner() { Mesh.Destroy(Device); } } Owner{Mesh, Device.get()};
		Input = {};
		const auto Upload = [&](bool Patch, bool Cancel) {
			auto *Commands = SDL_AcquireGPUCommandBuffer(Device.get());
			Require(Commands, "upload commands unavailable");
			auto *Copy = SDL_BeginGPUCopyPass(Commands);
			if (!Copy) { SDL_CancelGPUCommandBuffer(Commands); Require(false, "upload copy pass unavailable"); }
			try {
				if (!Patch) Mesh.Upload(Device.get(), Copy);
				else {
					auto Vertex = OriginalVertices->at(1); Vertex.Position.x = .5f; Vertex.Tint[3] = 127;
					Mesh.UploadVertices(Device.get(), Copy, 1, {Vertex});
				}
			} catch (...) { SDL_EndGPUCopyPass(Copy); SDL_CancelGPUCommandBuffer(Commands); throw; }
			SDL_EndGPUCopyPass(Copy);
			if (Cancel) { SDL_CancelGPUCommandBuffer(Commands); return; }
			auto *Fence = SDL_SubmitGPUCommandBufferAndAcquireFence(Commands);
			Require(Fence, "upload submission failed");
			const bool Complete = SDL_WaitForGPUFences(Device.get(), true, &Fence, 1);
			SDL_ReleaseGPUFence(Device.get(), Fence);
			Require(Complete, "upload did not complete");
		};
		Upload(false, true); // Unsubmitted initial data cannot qualify a native result.
		Mesh.Destroy(Device.get());
		Upload(false, false);
		CheckBuffers(Mesh);
		auto Accounting = Mesh.GetBackingAccounting();
		Require(Accounting.LogicalVertexBufferBytes == Mesh.VertexBufferSize &&
			Accounting.LogicalIndexBufferBytes == Mesh.IndexBufferSize &&
			Accounting.LogicalUploadStagingBytes == Mesh.VertexBufferSize + Mesh.IndexBufferSize,
			"logical native/staging accounting mismatch");
		Upload(true, false);
		Require(!Mesh.ImmutableCreate && !Mesh.ImmutablePositionBounds && Mesh.NonOpaqueAlphaVertices == 1,
			"partial vertex update retained stale immutable eligibility");
		Require(OriginalVertices->at(1).Position.x == 1 && OriginalVertices->at(1).Tint[3] == 255 &&
			Mesh.PublishedIndices32 == Expected32 && Mesh.CompactIndices == Expected16,
			"partial vertex update aliased immutable source inputs");
		CheckBuffers(Mesh);
		Mesh.Destroy(Device.get()); // Device handles gone; CPU inputs survive for reupload.
		Accounting = Mesh.GetBackingAccounting();
		Require(Accounting.LogicalVertexBufferBytes == 0 && Accounting.LogicalIndexBufferBytes == 0 &&
			Accounting.LogicalUploadStagingBytes == 0 && Accounting.ReferencedIndexBytes == (Compact ? 6u : 12u),
			"destroy conflated CPU ownership with logical native lifetime");
		Upload(false, false);
		CheckBuffers(Mesh);
	}
	RenderPublication Publication;
	Publication.FullResync = true; Publication.MeshCreates.push_back(Source(false));
	SDLMeshCache Parent(Device.get());
	struct CacheOwner { SDLMeshCache &Cache; ~CacheOwner() { Cache.Destroy(); } } Owner{Parent};
	Parent.ApplyPublication(Publication);
	SDLMeshCache Child(Device.get(), nullptr, &Parent);
	unsigned ParentEntries = 0, ChildEntries = 0;
	Parent.VisitOwnedMeshes([&](const SDLGpuMesh &Mesh) {
		++ParentEntries;
		Require(Mesh.PublishedIndices32 == Publication.MeshCreates[0].Indices, "accounting visitor lost shared pointer identity");
	});
	Child.VisitOwnedMeshes([&](const SDLGpuMesh &) { ++ChildEntries; });
	Require(ParentEntries == 1 && ChildEntries == 0 && Child.Find(Publication.MeshCreates[0].Mesh),
		"shared view counted the parent's local ownership again");
	for (const bool Compact : {false, true}) {
		SDLRendererMetrics Metrics;
		SDLMeshCache Releasing(Device.get(), &Metrics, nullptr, true);
		CacheOwner ReleasingOwner{Releasing};
		RenderPublication Full;
		Full.FullResync = true; Full.MeshCreates.push_back(Source(Compact));
		auto Blend = std::make_shared<RenderTerrainBlend>();
		Blend->MaterialExtent = {1,1,1};
		Blend->MaterialField = std::make_shared<const std::vector<std::uint8_t>>(std::initializer_list<std::uint8_t>{0});
		Full.MeshCreates.front().TerrainBlend = Blend;
		Releasing.ApplyPublication(Full);
		const auto *Mesh = Releasing.Find(Full.MeshCreates.front().Mesh);
		Require(Mesh && Mesh->TransferBuffer == nullptr && Mesh->TransferBufferSize == 0,
			"submitted initialization retains dead staging");
		Require(Mesh->GetBackingAccounting().LogicalMaterialFieldStagingBytes==0,
			"released initial material staging remains charged");
		CheckBuffers(*Mesh); // The release request must not invalidate in-flight copies.
		const auto BeforeStatic = Metrics;
		Releasing.ApplyPublication(Full);
		Require(Metrics.UploadedBytes == BeforeStatic.UploadedBytes &&
			Metrics.TransferBufferCreations == BeforeStatic.TransferBufferCreations,
			"exact full recovery repeated static preparation/upload");
		RenderPublication Patch;
		auto Vertex = Full.MeshCreates.front().Vertices->at(1); Vertex.Position.x = .5f;
		Patch.MeshVertexUpdates.push_back({Full.MeshCreates.front().Mesh,2,1,
			std::make_shared<const std::vector<RenderVertex>>(std::initializer_list{Vertex}),Full.MeshCreates.front().Bounds});
		Releasing.ApplyPublication(Patch);
		Require(Mesh->TransferBuffer && Mesh->TransferBufferSize == Mesh->VertexBufferSize,
			"first mutable update repacked dead index/material initialization bytes");
		Require(Mesh->GetBackingAccounting().LogicalMaterialFieldStagingBytes==0,
			"vertex-only update incorrectly charges material-field staging");
		CheckBuffers(*Mesh);
		const auto Creations = Metrics.TransferBufferCreations;
		Vertex.Position.x = .25f;
		Patch.MeshVertexUpdates.front().Vertices = std::make_shared<const std::vector<RenderVertex>>(std::initializer_list{Vertex});
		Releasing.ApplyPublication(Patch);
		Require(Metrics.TransferBufferCreations == Creations, "steady mutable update recreated vertex staging");
		CheckBuffers(*Mesh);
		// Later complete vertex replacement must preserve the index buffer too.
		Patch.MeshVertexUpdates.front().FirstVertex = 0;
		Patch.MeshVertexUpdates.front().Vertices = Full.MeshCreates.front().Vertices;
		Releasing.ApplyPublication(Patch);
		CheckBuffers(*Mesh);
		RenderPublication Removed;
		Removed.MeshRemoves.push_back({Full.MeshCreates.front().Mesh});
		Releasing.ApplyPublication(Removed);
		Require(!Releasing.Find(Full.MeshCreates.front().Mesh), "retired staging/mesh remained discoverable");
		Releasing.ApplyPublication(Full);
		Mesh = Releasing.Find(Full.MeshCreates.front().Mesh);
		Require(Mesh && !Mesh->TransferBuffer, "recreated mesh retained initialization staging");
		CheckBuffers(*Mesh);
		Releasing.ApplyPublication(Removed);
		auto Combined=Full;
		Combined.MeshVertexUpdates=Patch.MeshVertexUpdates;
		Combined.MeshVertexUpdates.front().FirstVertex=1;
		Combined.MeshVertexUpdates.front().Vertices=std::make_shared<const std::vector<RenderVertex>>(std::initializer_list{Vertex});
		Releasing.ApplyPublication(Combined);
		Mesh=Releasing.Find(Full.MeshCreates.front().Mesh);
		Require(Mesh && !Mesh->TransferBuffer && !Mesh->ImmutableCreate && Mesh->Vertices[1].Position.x==.25f,
			"create+patch did not retire initial staging after its combined submission");
		CheckBuffers(*Mesh);
		SDLMeshCache Nested(Device.get(),&Metrics,&Releasing);
		CacheOwner NestedOwner{Nested};
		auto NestedFull=Full; NestedFull.MeshCreates.front().Mesh.Slot=902;
		Nested.ApplyPublication(NestedFull);
		const auto *NestedMesh=Nested.Find(NestedFull.MeshCreates.front().Mesh);
		Require(NestedMesh && !NestedMesh->TransferBuffer && Nested.Find(Full.MeshCreates.front().Mesh)==Mesh,
			"nested owner failed to inherit staging policy or shared parent resolution");
		CheckBuffers(*NestedMesh);
	}
}
} // namespace gargantuan::mesh_backing_test
