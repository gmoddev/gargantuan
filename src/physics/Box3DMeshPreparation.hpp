// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Box3DMeshChunks.hpp"
#include "Box3DConversions.hpp"
#include "gargantuan/physics/PhysicsMeshPreparation.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "terrain/ThroughputTrace.hpp"
#include <atomic>
#include <mutex>

namespace gargantuan::physics_detail {
	inline constexpr std::size_t MaximumMeshCookBatches = 4;
	inline constexpr std::size_t MaximumMeshCookSources = 128;
	inline constexpr std::size_t MaximumMeshCookScratchBytes = 64 * 1024 * 1024;

	// No backend/world pointer. A detached worker may only release reservation
	// charges; Main alone reserves, admits and mutates the live backend cache.
	struct Box3DMeshCookLedger {
		std::atomic<bool> Alive{true};
		std::mutex Mutex;
		std::size_t Batches{}, Resources{}, Canonical{}, Native{}, Scratch{};
	};

	struct Box3DMeshCookLease {
		std::shared_ptr<Box3DMeshCookLedger> Ledger;
		std::size_t Resources{}, Canonical{}, Native{}, Scratch{};
		bool Held{};
		~Box3DMeshCookLease() { Release(); }
		void Release() noexcept {
			if (!Ledger) return;
			std::scoped_lock Lock(Ledger->Mutex);
			if (!Held) return;
			Held = false;
			--Ledger->Batches; Ledger->Resources -= Resources;
			Ledger->Canonical -= Canonical; Ledger->Native -= Native; Ledger->Scratch -= Scratch;
		}
	};

	struct Box3DMeshCookEntry {
		std::shared_ptr<const PhysicsTriangleMesh> Source;
		PhysicsMeshPreparationSize Size;
		std::size_t NativeBound{};
		Box3DMeshChunkSet Built;
	};

	// Bounds derive from the pinned non-welding Box3D builder. Native counts the
	// global edge-identified blob plus all chunk blobs alive together. Scratch is
	// a separate conservative work reservation, including input conversions,
	// expanding builder arrays/hash tables and bounded recursive builder stack;
	// it is not a claim to measure allocator overhead or total process memory.
	inline std::size_t MeshCookNativeBound(std::size_t Vertices, std::size_t Triangles) {
		auto Bytes = Box3DMeshChunkDetail::MeshBytesUpperBound(Vertices, Triangles);
		if (Triangles <= MaximumBox3DMeshChunkTriangles) return Bytes;
		for (std::size_t At = 0; At < Triangles; At += MaximumBox3DMeshChunkTriangles) {
			const auto Count = std::min(MaximumBox3DMeshChunkTriangles, Triangles - At);
			Bytes += Box3DMeshChunkDetail::MeshBytesUpperBound(3 * Count, Count);
		}
		return Bytes;
	}

	inline std::size_t MeshCookScratchBound(std::size_t Vertices, std::size_t Triangles) {
		return 2 * 1024 * 1024 + 128 * Vertices + 512 * Triangles;
	}

	class Box3DMeshPreparation final : public PhysicsMeshPreparation {
	public:
		std::shared_ptr<Box3DMeshCookLease> Lease;
		std::vector<Box3DMeshCookEntry> Entries;
		std::atomic<unsigned> State{}; // reserved, running, ready, failed, adopted, binding
		std::chrono::steady_clock::time_point Deadline;
		std::size_t PeakNative{};
		bool Bound{};
		PhysicsOperationResult SetSources(std::span<const std::shared_ptr<const PhysicsTriangleMesh>> Sources) override {
			AssertAuthoritativeMutation("[Physics:BindMeshPreparation]");
			unsigned Expected{};
			if (!State.compare_exchange_strong(Expected, 5, std::memory_order_acq_rel))
				return {PhysicsOperationStatus::InvalidDescription, "Mesh preparation source binding is stale or repeated"};
			const auto Finish = [&](PhysicsOperationResult Result) { State.store(0, std::memory_order_release); return Result; };
			if (Bound || Sources.size() != Entries.size() || !Lease->Ledger->Alive.load(std::memory_order_acquire))
				return Finish({PhysicsOperationStatus::InvalidDescription, "Mesh preparation source binding is stale or repeated"});
			for (std::size_t I = 0; I < Sources.size(); ++I) {
				const auto &S = Sources[I];
				if (!S || !S->Positions || !S->Indices || S->ResourceId.empty() ||
					S->ResourceId.size() > MaximumPhysicsCollisionResourceIdBytes ||
					S->Positions->size() != Entries[I].Size.Vertices || S->Indices->size() != Entries[I].Size.Indices)
					return Finish({PhysicsOperationStatus::InvalidDescription, "Mesh preparation source exceeds reservation"});
				for (std::size_t J = 0; J < I; ++J)
					if (Sources[J]->ResourceId == S->ResourceId && Sources[J]->ContentRevision == S->ContentRevision)
						return Finish({PhysicsOperationStatus::InvalidDescription, "Mesh preparation source identity is duplicated"});
			}
			for (std::size_t I = 0; I < Sources.size(); ++I) Entries[I].Source = Sources[I];
			Bound = true;
			return Finish({});
		}
		PhysicsOperationResult Run(std::stop_token Stop) override {
			unsigned Expected{};
			if (!State.compare_exchange_strong(Expected, 1))
				return {PhysicsOperationStatus::InvalidDescription, "Mesh preparation can run only once"};
			terrain::trace::Scope Trace("PhysicsDetachedMeshCook", 0, 0, 0, 0, 0, Entries.size());
			const auto Fail = [&](PhysicsOperationStatus Status, std::string Message) {
				for (auto &Entry : Entries) Entry.Built = {};
				Lease->Release(); State.store(3, std::memory_order_release);
				return PhysicsOperationResult{Status, std::move(Message)};
			};
			try {
				if (!Bound) return Fail(PhysicsOperationStatus::InvalidDescription, "Mesh preparation has no bound source");
				std::size_t Retained{};
				for (auto &Entry : Entries) {
					if (Stop.stop_requested() || !Lease->Ledger->Alive.load(std::memory_order_acquire) ||
						std::chrono::steady_clock::now() >= Deadline)
						return Fail(PhysicsOperationStatus::BackendFailure, "Mesh preparation canceled or expired");
					std::vector<b3Vec3> Vertices;
					std::vector<std::int32_t> Indices;
					Vertices.reserve(Entry.Source->Positions->size());
					Indices.reserve(Entry.Source->Indices->size());
					for (const auto &Position : *Entry.Source->Positions) {
						if ((Vertices.size() & 255) == 0 && (Stop.stop_requested() || !Lease->Ledger->Alive.load(std::memory_order_acquire)))
							return Fail(PhysicsOperationStatus::BackendFailure, "Mesh preparation canceled");
						Vertices.push_back(Box3DConversions::ToBox3(Position));
					}
					for (const auto Index : *Entry.Source->Indices) {
						if (Index > std::numeric_limits<std::int32_t>::max())
							return Fail(PhysicsOperationStatus::InvalidDescription, "Mesh preparation index is invalid");
						Indices.push_back(static_cast<std::int32_t>(Index));
					}
					auto Built = BuildBox3DMeshChunks(Vertices, Indices, Entry.NativeBound, Stop, Deadline);
					if (!Built) return Fail(PhysicsOperationStatus::BackendFailure, Built.error());
					PeakNative = std::max(PeakNative, Retained + Built->PeakStagingNativeBytes);
					Retained += Built->NativeBytes; Entry.Built = std::move(*Built);
				}
				if (!Lease->Ledger->Alive.load(std::memory_order_acquire) || Stop.stop_requested())
					return Fail(PhysicsOperationStatus::BackendFailure, "Mesh preparation owner retired");
				State.store(2, std::memory_order_release);
				return {};
			} catch (const std::bad_alloc &) { return Fail(PhysicsOperationStatus::ResourceLimit, "Mesh preparation allocation unavailable"); }
			catch (...) { return Fail(PhysicsOperationStatus::BackendFailure, "Mesh preparation failed"); }
		}
	};
}
