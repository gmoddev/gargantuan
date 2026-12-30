#include "render/sdl/SDLMeshCache.hpp"
#include "gargantuan/render/PrimitiveMeshes.hpp"
#include "gargantuan/render/SDLRenderer.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <format>
#include <memory>
#include <stdexcept>
#include <utility>
#include <unordered_set>

namespace gargantuan {
	namespace {
		// A local grid replacement may consume an allocation removed in this
		// packet. Never retain spare meshes between publications or use the
		// shared parent. Bound both donor search and temporarily held payload.
		struct RetiredGrids {
			SDL_GPUDevice *Gpu;
			std::vector<std::unique_ptr<SDLGpuMesh>> Meshes;
			std::uint64_t Remaining = 32 * 1024 * 1024;

			void Retire(std::unique_ptr<SDLGpuMesh> &Mesh) {
				const auto Bytes = std::uint64_t(Mesh->VertexCapacity) + Mesh->IndexCapacity;
				if (!Mesh->ImmutableCreate || Bytes > Remaining) return;
				Meshes.push_back(std::move(Mesh));
				Remaining -= Bytes;
			}

			bool TryUpload(SDLGpuMesh &Fresh, SDL_GPUCopyPass *Pass) {
				for (auto &Mesh : Meshes)
					if (Fresh.TryUploadGrid(Gpu, Pass, *Mesh)) return true;
				return false;
			}

			void Release() {
				for (auto &Mesh : Meshes) Mesh->Destroy(Gpu);
				Meshes.clear();
			}

			~RetiredGrids() { Release(); }
		};

		std::vector<std::pair<RenderGeometry, Mesh>> CreatePrimitiveMeshes() {
			return {
				{RenderGeometry::Ball, PrimitiveMeshes::Block()},
				{RenderGeometry::Block, PrimitiveMeshes::Block()},
				{RenderGeometry::Cylinder, PrimitiveMeshes::Block()},
				{RenderGeometry::Wedge, PrimitiveMeshes::Wedge()},
				{RenderGeometry::CornerWedge, PrimitiveMeshes::Block()},
			};
		}
	}

	void SDLMeshCache::Destroy() {
		if (!Gpu) return;
		DestroyDynamic();
		for (auto &[geometry, gpuMesh] : Meshes) {
			(void)geometry;
			gpuMesh->Destroy(Gpu);
		}
		Meshes.clear();
		Uploaded = false;
	}

	void SDLMeshCache::DestroyDynamic() {
		if (!Gpu) return;
		for (auto &[Mesh, GpuMesh] : DynamicMeshes) {
			(void)Mesh;
			GpuMesh->Destroy(Gpu);
		}
		DynamicMeshes.clear();
	}

	void SDLMeshCache::ApplyPublication(const RenderPublication &Publication) {
		if (!Gpu) throw std::logic_error("Cannot apply dynamic meshes without an SDL GPU device");
		if (Publication.FullResync) {
			std::unordered_set<RenderMeshIdentity, RenderMeshIdentityHash> Retained;
			Retained.reserve(Publication.MeshCreates.size());
			// This proof is only needed on full recovery. Ordinary incremental
			// publications retain their existing preparation/upload path.
			for (const auto &Create : Publication.MeshCreates) {
				const auto Found = DynamicMeshes.find(Create.Mesh);
				if (Found != DynamicMeshes.end() && Found->second->VertexBuffer && Found->second->IndexBuffer &&
					Found->second->ImmutableCreate && Found->second->ImmutableCreate->Matches(Create))
					Retained.insert(Create.Mesh);
			}
			for (auto Entry = DynamicMeshes.begin(); Entry != DynamicMeshes.end();) {
				if (Retained.contains(Entry->first)) { ++Entry; continue; }
				Entry->second->Destroy(Gpu);
				Entry = DynamicMeshes.erase(Entry);
			}
		}
		RetiredGrids Retired{Gpu, {}};
		const bool CanPair = !Publication.FullResync && !Publication.MeshCreates.empty() &&
			Publication.MeshCreates.size() <= 32 && Publication.MeshRemoves.size() <= 32;
		for (const auto &Remove : Publication.MeshRemoves) {
			auto Found = DynamicMeshes.find(Remove.Mesh);
			if (Found == DynamicMeshes.end()) continue;
			if (CanPair && Remove.Mesh.Domain == RenderMeshDomain::BlockGrid) Retired.Retire(Found->second);
			if (Found->second) Found->second->Destroy(Gpu);
			DynamicMeshes.erase(Found);
		}
		const bool NeedsCreates = Publication.FullResync ?
			std::ranges::any_of(Publication.MeshCreates, [&](const auto &Create) { return !DynamicMeshes.contains(Create.Mesh); }) :
			!Publication.MeshCreates.empty();
		if (!NeedsCreates && Publication.MeshVertexUpdates.empty()) return;
		auto *Commands = SDL_AcquireGPUCommandBuffer(Gpu);
		if (!Commands) throw std::runtime_error(std::format("Failed to acquire dynamic mesh commands: {}", SDL_GetError()));
		auto *CopyPass = SDL_BeginGPUCopyPass(Commands);
		if (!CopyPass) {
			SDL_CancelGPUCommandBuffer(Commands);
			throw std::runtime_error(std::format("Failed to begin dynamic mesh upload: {}", SDL_GetError()));
		}
		bool CopyPassOpen = true;
		bool SubmitAttempted = false;
		std::vector<SDLGpuMesh *> InitialUploads;
		try {
			for (const auto &Create : Publication.MeshCreates) {
				if (Publication.FullResync && DynamicMeshes.contains(Create.Mesh)) continue;
				const bool CpuSkinned = std::ranges::any_of(Publication.AnimationPoseUpdates,
					[&](const auto &Pose) {
						return Pose.Mode == RenderAnimationSkinningMode::CpuFallback && Pose.PosedMesh == Create.Mesh;
					});
				auto Mesh = std::make_unique<SDLGpuMesh>(Create, Metrics);
				const auto [Position, Inserted] = DynamicMeshes.try_emplace(Create.Mesh);
				if (!Inserted) throw std::logic_error("Mesh publication attempted duplicate SDL residency");
				Position->second = std::move(Mesh);
				if (Create.Mesh.Domain != RenderMeshDomain::BlockGrid || !Retired.TryUpload(*Position->second, CopyPass))
					Position->second->Upload(Gpu, CopyPass);
				if (ReleaseUploadStaging) InitialUploads.push_back(Position->second.get());
				if (Metrics && CpuSkinned) ++Metrics->CpuSkinnedVertexUploads;
			}
			Retired.Release();
			for (const auto &Update : Publication.MeshVertexUpdates) {
				DynamicMeshes.at(Update.Mesh)->UploadVertices(Gpu, CopyPass, Update.FirstVertex, *Update.Vertices, ReleaseUploadStaging);
				if (Metrics && std::ranges::any_of(Publication.AnimationPoseUpdates, [&](const auto &Pose) {
					return Pose.Mode == RenderAnimationSkinningMode::CpuFallback && Pose.PosedMesh == Update.Mesh;
				})) ++Metrics->CpuSkinnedVertexUploads;
			}
			SDL_EndGPUCopyPass(CopyPass);
			CopyPassOpen = false;
			SubmitAttempted = true;
			if (!SDL_SubmitGPUCommandBuffer(Commands))
				throw std::runtime_error(std::format("Failed to submit dynamic mesh upload: {}", SDL_GetError()));
			// SDL retains submitted uses until completion. Full recovery can retain
			// unchanged mutable meshes; retire only transfers actually initialized
			// here, including create+patch in the same publication.
			for (auto *Mesh : InitialUploads) Mesh->DestroyTransferBuffer(Gpu);
			for (const auto &Update : Publication.MeshVertexUpdates)
				DynamicMeshes.at(Update.Mesh)->VertexRevision = Update.VertexRevision;
		} catch (...) {
			if (CopyPassOpen) SDL_EndGPUCopyPass(CopyPass);
			if (!SubmitAttempted) SDL_CancelGPUCommandBuffer(Commands);
			DestroyDynamic();
			throw;
		}
	}

	void SDLMeshCache::UploadToGpu() {
		if (Uploaded) return;
		if (!Gpu) throw std::logic_error("Cannot upload primitive meshes without an SDL GPU device");
		auto cmd = SDL_AcquireGPUCommandBuffer(Gpu);
		if (!cmd) throw std::runtime_error(std::format("Failed to acquire mesh upload commands: {}", SDL_GetError()));
		auto copyPass = SDL_BeginGPUCopyPass(cmd);
		if (!copyPass) {
			SDL_CancelGPUCommandBuffer(cmd);
			throw std::runtime_error(std::format("Failed to begin mesh upload: {}", SDL_GetError()));
		}

		bool SubmitAttempted = false;
		try {
			for (auto &[Geometry, MeshData] : CreatePrimitiveMeshes()) {
				auto Mesh = std::make_unique<SDLGpuMesh>(std::move(MeshData), Metrics);
				const auto [Position, Inserted] = Meshes.try_emplace(Geometry);
				if (!Inserted) throw std::logic_error("Primitive mesh attempted duplicate SDL residency");
				Position->second = std::move(Mesh);
				Position->second->Upload(Gpu, copyPass);
			}
			SDL_EndGPUCopyPass(copyPass);
			copyPass = nullptr;
			SubmitAttempted = true;
			if (!SDL_SubmitGPUCommandBuffer(cmd))
				throw std::runtime_error(std::format("Failed to submit mesh upload: {}", SDL_GetError()));
			if (ReleaseUploadStaging) for (auto &[Geometry, Mesh] : Meshes) {
				(void)Geometry;
				Mesh->DestroyTransferBuffer(Gpu);
			}
		} catch (...) {
			if (copyPass) SDL_EndGPUCopyPass(copyPass);
			if (!SubmitAttempted) SDL_CancelGPUCommandBuffer(cmd);
			Destroy();
			throw;
		}
		Uploaded = true;
	}

	const SDLGpuMesh *SDLMeshCache::Find(RenderGeometry geometry) const {
		auto mesh = Meshes.find(geometry);
		if (mesh != Meshes.end()) return mesh->second.get();
		return Shared ? Shared->Find(geometry) : nullptr;
	}

	const SDLGpuMesh *SDLMeshCache::Find(RenderMeshIdentity Mesh) const {
		const auto Found = DynamicMeshes.find(Mesh);
		if (Found != DynamicMeshes.end()) return Found->second.get();
		return Shared ? Shared->Find(Mesh) : nullptr;
	}
}
