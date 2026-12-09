// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "gargantuan/render/RenderSnapshot.hpp"
#include "gargantuan/render/RenderPublication.hpp"
#include "gargantuan/render/RenderVisibility.hpp"

#include <cstddef>
#include <unordered_map>
#include <unordered_set>

namespace gargantuan {
	struct RenderProjectedObject {
		RenderItem Item;
		std::optional<RenderMeshIdentity> Mesh;
		RenderMaterialState Material;
		bool Visible = true;
		std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> Primitives;
		std::shared_ptr<const std::vector<RenderGeometryVariant>> GeometryVariants;
		std::uint64_t LogicalInstance{};
	};

	struct RenderProjectedTraversal {
		ObjectId Object;
		const RenderProjectedObject *Projected = nullptr;
		const RenderAnimationPoseUpdate *Pose = nullptr;
		// Null denotes a primitive; its bounds remain pass-local.
		const RenderBounds *MeshBounds = nullptr;
	};
	struct RenderVisibilityCandidate {
		std::size_t Ordinal{};
		RenderProjectedTraversal Traversal;
	};
	struct RenderVisibilityQuery {
		std::vector<RenderVisibilityCandidate> Candidates;
		RenderVisibilityStatistics Statistics;
	};

	struct RenderProjectionChanges {
		// Publication validation and committed projection mutation are distinct CPU costs.
		std::uint64_t ValidationNanoseconds = 0;
		std::uint64_t MutationNanoseconds = 0;
		std::size_t Created = 0;
		std::size_t Updated = 0;
		std::size_t Removed = 0;
		std::size_t Unchanged = 0;
		std::size_t MeshesCreated = 0;
		std::size_t MeshesUpdated = 0;
		std::size_t MeshesRemoved = 0;
		std::size_t TexturesCreated = 0;
		std::size_t TexturesUpdated = 0;
		std::size_t TexturesRemoved = 0;
		std::size_t VertexUploadBytes = 0;
		std::size_t TextureUploadBytes = 0;
		std::size_t PaletteUploadBytes = 0;
		std::size_t AnimationPosesUpdated = 0;
		std::size_t AnimationPosesRemoved = 0;
		std::size_t EnvironmentsUpdated = 0;
		std::size_t UiBatches = 0;
		std::size_t UiVertices = 0;
		std::size_t UiIndices = 0;
	};

	struct RenderSceneEnvelope {
		glm::dvec3 Minimum{0.0};
		glm::dvec3 Maximum{0.0};
		std::size_t VisibleObjects = 0;
	};

	struct RenderSceneEnvelopeResult {
		const RenderSceneEnvelope *Envelope = nullptr;
		std::uint64_t BuildNanoseconds = 0;
		bool Rebuilt = false;
	};

	class RenderProjection final {
	  public:
		RenderProjection() = default;
		RenderProjection(const RenderProjection &Other);
		RenderProjection &operator=(const RenderProjection &Other);
		RenderProjection(RenderProjection &&Other) noexcept;
		RenderProjection &operator=(RenderProjection &&Other) noexcept;
		[[nodiscard]] RenderProjectionChanges Apply(const RenderSnapshot &Snapshot);
		[[nodiscard]] RenderProjectionChanges Apply(const RenderPublication &Publication);
		void ApplyViewportScene(const RenderViewportScene &Scene, const RenderProjection &Resources);
		void Clear() noexcept;

		[[nodiscard]] const RenderItem *GetItem(ObjectId Object) const;
		[[nodiscard]] const RenderAnimationPoseUpdate *GetAnimationPose(ObjectId Object) const;
		[[nodiscard]] const RenderBounds *GetMeshBounds(RenderMeshIdentity Mesh) const;
		[[nodiscard]] bool
		BuildAnimationVisibilityFeedback(std::vector<ObjectId> &VisibleObjects, std::size_t MaximumObjects) const;
		[[nodiscard]] const std::unordered_map<ObjectId, RenderAnimationPoseUpdate> &GetAnimationPoses() const {
			return AnimationPoses;
		}
		[[nodiscard]] std::size_t GetSize() const { return Entries.size(); }
		[[nodiscard]] std::size_t GetMeshCount() const { return Meshes.size(); }
		[[nodiscard]] std::size_t GetTextureCount() const { return Textures.size(); }
		[[nodiscard]] std::pair<std::uint64_t, std::uint64_t> GetMeshRevisions(RenderMeshIdentity Mesh) const {
			const auto At = Meshes.find(Mesh);
			return At == Meshes.end() ? std::pair<std::uint64_t, std::uint64_t>{} :
				std::pair{At->second.TopologyRevision, At->second.VertexRevision};
		}
		[[nodiscard]] std::uint64_t GetTextureRevision(RenderTextureIdentity Texture) const {
			const auto At = Textures.find(Texture);
			return At == Textures.end() ? 0 : At->second.Revision;
		}
		[[nodiscard]] std::shared_ptr<const RenderTerrainBlend> GetMeshTerrainBlend(RenderMeshIdentity Mesh) const {
			const auto At = Meshes.find(Mesh);
			return At == Meshes.end() ? nullptr : At->second.TerrainBlend;
		}
		[[nodiscard]] std::shared_ptr<const RenderPreparedTextureViews> GetTexturePreparedViews(RenderTextureIdentity Texture) const {
			const auto At=Textures.find(Texture); return At==Textures.end()?nullptr:At->second.PreparedViews;
		}
		[[nodiscard]] RenderPublicationId GetLastPublicationId() const { return LastPublicationId; }
		[[nodiscard]] bool AreVisualAttachmentsComplete() const { return VisualAttachmentsComplete; }
		[[nodiscard]] const RenderFrameState &GetFrame() const { return Frame; }
		[[nodiscard]] const RenderUiFrame &GetUi() const {
			static const RenderUiFrame Empty;
			return Ui ? *Ui : Empty;
		}
		[[nodiscard]] RenderPublicationId GetUiPublicationId() const { return UiPublicationId; }
		[[nodiscard]] const RenderViewportScenes &GetViewports() const {
			static const RenderViewportScenes Empty;
			return Viewports ? *Viewports : Empty;
		}
		[[nodiscard]] const std::unordered_map<ObjectId, RenderProjectedObject> &GetObjects() const { return Entries; }
		[[nodiscard]] const std::vector<RenderProjectedObject> &GetTerrainDraws() const { return Terrain; }
		[[nodiscard]] const std::vector<RenderProjectedObject> &GetBlockGridDraws() const { return GridPages; }
		[[nodiscard]] const RenderLogicalBlockGridCoverage &GetLogicalBlockGridCoverage()const{return LogicalCoverage;}
		// Mirrors GetObjects() iteration exactly until a structural publication changes it.
		[[nodiscard]] const std::vector<RenderProjectedTraversal> &GetCompactTraversal() const;
		// Cumulative completed rebuilds for renderer preparation diagnostics.
		[[nodiscard]] std::uint64_t GetCompactTraversalRebuilds() const { return CompactTraversalRebuilds; }
		// True returns conservative candidates in exact GetObjects() order. False
		// requires the unchanged linear path; it never means an empty visible set.
		// Owner-thread only: lazy preparation and scratch are not concurrent queries.
		[[nodiscard]] bool QueryVisibility(const RenderClipPlanes &Planes, RenderVisibilityQuery &Query,
			RenderVisibilityMode Mode = RenderVisibilityMode::Automatic) const;
		[[nodiscard]] bool QueryVisibility(const RenderBroadClipPlanes &Planes, RenderVisibilityQuery &Query,
			RenderVisibilityMode Mode = RenderVisibilityMode::Automatic) const;
		// Resolves only an already prepared current index, without allocation.
		[[nodiscard]] std::optional<RenderVisibilityCandidate> GetIndexedVisibilityCandidate(ObjectId Object) const;
		[[nodiscard]] RenderVisibilityStatistics GetVisibilityStatistics() const;
		[[nodiscard]] RenderSceneEnvelopeResult GetSceneEnvelope() const;
		[[nodiscard]] RenderSnapshotPtr BuildCompatibilitySnapshot() const;

	  private:
		std::unordered_map<ObjectId, RenderProjectedObject> Entries;
		std::vector<RenderProjectedObject> Terrain;
		std::vector<RenderProjectedObject> GridPages;
		RenderLogicalBlockGridCoverage LogicalCoverage;
		bool VisualAttachmentsComplete = true;
		struct MeshEntry {
			std::uint64_t TopologyRevision = 0;
			std::uint64_t VertexRevision = 0;
			std::size_t VertexCount = 0;
			std::size_t IndexCount = 0;
			RenderBounds Bounds;
			std::shared_ptr<const std::vector<RenderSkinInfluence>> SkinInfluences;
			RenderSkeletonIdentity Skeleton;
			std::uint32_t SkeletonJointCount = 0;
			std::shared_ptr<const RenderTerrainBlend> TerrainBlend;
		};
		std::unordered_map<RenderMeshIdentity, MeshEntry, RenderMeshIdentityHash> Meshes;
		struct TextureEntry {
			std::uint64_t Revision = 0;
			std::uint32_t Width = 0;
			std::uint32_t Height = 0;
			RenderTextureFormat Format = RenderTextureFormat::Rgba8Unorm;
			std::shared_ptr<const RenderPreparedTextureViews> PreparedViews;
		};
		std::unordered_map<RenderTextureIdentity, TextureEntry, RenderTextureIdentityHash> Textures;
		std::unordered_map<ObjectId, RenderAnimationPoseUpdate> AnimationPoses;
		// Retain validation scratch across publications to avoid per-operation allocation.
		std::vector<ObjectId> TouchedObjectScratch;
		std::vector<RenderProjectedObject *> UpdatedEntryScratch;
		std::vector<ObjectId> TouchedPoseScratch;
		mutable std::vector<RenderProjectedTraversal> CompactTraversal;
		mutable bool CompactTraversalValid = false;
		mutable std::uint64_t CompactTraversalRebuilds = 0;
		bool EntriesReservationCurrent = false;
		mutable RenderVisibilityIndex VisibilityIndex;
		mutable std::unordered_map<RenderMeshIdentity, std::unordered_set<ObjectId>, RenderMeshIdentityHash> VisibilityMeshUsers;
		mutable std::vector<RenderVisibilityIdentity> VisibilityIdentities;
		// One eligibility byte per update, allocated only after indexed discovery.
		mutable std::vector<std::uint8_t> VisibilityTranslationUpdates;
		mutable std::uint64_t VisibilityTranslationPreparationNanoseconds = 0;
		mutable bool VisibilityIndexReady = false;
		mutable bool VisibilityOrderDirty = true;
		mutable std::uint64_t VisibilityMaintenanceNanoseconds = 0, VisibilityMaintenanceFailures = 0;
		mutable std::uint64_t VisibilityReverseCapacityBytes = 0;
		mutable bool VisibilityMemoryDirty = true;
		void UpdateVisibility(const RenderPublication &Publication);
		void ResetVisibility() const noexcept;
		void UpdateVisibilityObject(ObjectId Object) const;
		mutable std::optional<RenderSceneEnvelope> SceneEnvelope;
		mutable bool SceneEnvelopeValid = false;
		std::uint8_t SceneEnvelopeQuietFrames = 0;
		RenderPublicationId LastPublicationId = InvalidRenderPublicationId;
		RenderFrameState Frame;
		std::shared_ptr<const RenderUiFrame> Ui;
		RenderPublicationId UiPublicationId = InvalidRenderPublicationId;
		std::shared_ptr<const RenderViewportScenes> Viewports;
	};
} // namespace gargantuan
