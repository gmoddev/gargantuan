// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "gargantuan/render/RenderDirtyAccumulator.hpp"
#include "gargantuan/render/GridRenderBudget.hpp"
#include "gargantuan/render/RenderPublication.hpp"
#include "gargantuan/render/RenderSnapshot.hpp"
#include "gargantuan/datatypes/Signal.hpp"
#include "gargantuan/runtime/WorldVisualPolicy.hpp"

#include <cstddef>
#include <array>
#include <cstdint>
#include <optional>
#include <map>
#include <span>
#include <set>
#include <tuple>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <glm/glm.hpp>

namespace gargantuan {
	class AttachmentMesh;
	class AnimationRuntime;
	class AssetService;
	struct AssetGeometryPreparationSnapshot;
	class DataModel;
	class SemanticSpatialResolver;
	class Camera;
	class ViewportFrame;
	class WorldRoot;
	namespace terrain { struct RenderState; }
	namespace blockgrid { class Field; class Leaf; }
	namespace blockgrid {struct VisualSourceTile;}

	struct RenderCameraInput {
		glm::vec3 Position{0.0f};
		glm::vec3 LookDirection{0.0f, 0.0f, -1.0f};
		glm::vec3 UpDirection{0.0f, 1.0f, 0.0f};
		float VerticalFieldOfView = 70.0f;
		float NearPlane = 0.1f;
		float FarPlane = 100000.0f;
	};

	[[nodiscard]] RenderCameraInput MakeRenderCameraInput(const Camera &camera);
	[[nodiscard]] RenderCameraInput MakeLookAtRenderCameraInput(
		glm::vec3 position,
		glm::vec3 target,
		glm::vec3 up,
		float verticalFieldOfView = 70.0f
	);
	// Main-only extraction. Camera, asset resources and poses are resolved before
	// the immutable scene crosses the renderer boundary.
	[[nodiscard]] std::optional<RenderViewportScene> ExtractViewportScene(
		const ViewportFrame &Viewport, AssetService &Assets, const AnimationRuntime *Animation,
		std::uint32_t Width, std::uint32_t Height
	);
	[[nodiscard]] bool SameViewportScene(const RenderViewportScene &Left, const RenderViewportScene &Right);

	class RenderExtractor {
	  public:
		[[nodiscard]] RenderSnapshotPtr Extract(
			const WorldRoot &world,
			const RenderCameraInput &camera,
			std::uint32_t viewportWidth,
			std::uint32_t viewportHeight
		);

		[[nodiscard]] RenderSnapshotId GetLastSnapshotId() const { return LastSnapshotId; }

	  private:
		RenderSnapshotId LastSnapshotId = InvalidRenderSnapshotId;
	};

	struct RenderPublisherProfile {
		std::uint64_t DirtyCaptureNanoseconds = 0;
		std::uint64_t DirtyExpansionNanoseconds = 0;
		std::uint64_t FinalStateExtractionNanoseconds = 0;
		std::uint64_t PublicationConstructionNanoseconds = 0;
		std::uint64_t StateCacheReconciliationNanoseconds = 0;
		// Full-resync-only scene discovery and incremental reverse-index work.
		std::size_t VisualTraversalObjects = 0;
		std::size_t VisualDependencyExpansions = 0;
	};

	class RenderPublisher final {
	  public:
		explicit RenderPublisher(RenderDirtyAccumulator *DirtyAccumulator = nullptr);
		~RenderPublisher();
		RenderPublisher(const RenderPublisher &) = delete;
		RenderPublisher &operator=(const RenderPublisher &) = delete;
		[[nodiscard]] RenderPublicationPtr Publish(
			const WorldRoot &World,
			const RenderCameraInput &Camera,
			std::uint32_t ViewportWidth,
			std::uint32_t ViewportHeight
		);
		void RequestFullResync() { FullResyncRequested = true; }
		// Applies at publication boundaries. Page size is pinned for each live owner.
		[[nodiscard]] bool SetGridRenderBudget(GridRenderBudget Value, bool AutomaticPages = false) noexcept {
			if (!Value.Valid()) return false;
			GridBudget = Value;
			AutomaticGridPages = AutomaticPages;
			return true;
		}
		void SetMeshLodEnabled(bool Enabled) {
			if (MeshLodEnabled!=Enabled) {MeshLodEnabled=Enabled;FullResyncRequested=true;}
		}
		// Cumulative descriptor omissions during queue/publication admission,
		// including attempted publications; not GPU failure or canonical loss.
		[[nodiscard]] std::uint64_t GetPreparedTextureFallbacks() const { return PreparedTextureFallbacks; }
		[[nodiscard]] RenderPublicationPtr PublishPresentation(std::uint32_t Width, std::uint32_t Height);
		void SetUiFrame(RenderUiFrame UiFrame, ObjectId Source = {}, std::uint64_t SourceGeneration = 0);
		void SetUiFrame(
			std::shared_ptr<const RenderUiFrame> UiFrame,
			ObjectId Source = {},
			std::uint64_t SourceGeneration = 0
		);
		[[nodiscard]] bool HasUiFrame(ObjectId Source, std::uint64_t SourceGeneration) const {
			return UiSource == Source && UiSourceGeneration == SourceGeneration;
		}
		void SetViewportScenes(std::shared_ptr<const RenderViewportScenes> Scenes);
		void SetTerrainRenderState(std::shared_ptr<const terrain::RenderState> State,
			std::optional<std::shared_ptr<const terrain::RenderState>> Physical = std::nullopt) {
			CurrentTerrain = std::move(State);
			CurrentPhysicalTerrain = std::move(Physical);
		}
		void SetUiTextureChanges(
			std::vector<RenderTextureCreate> Creates,
			std::vector<RenderTextureUpdate> Updates,
			std::vector<RenderTextureRemove> Removes
		);
		void SetAssetMeshChanges(std::vector<RenderMeshCreate> Creates, std::vector<RenderMeshRemove> Removes);
		void SetAnimationPoseChanges(
			std::span<const RenderAnimationPoseState> Updates,
			std::span<const RenderAnimationPoseRemove> Removes
		);
		void SetSpatialResolver(std::shared_ptr<SemanticSpatialResolver> Resolver);
		[[nodiscard]] RenderPublicationId GetLastPublicationId() const { return LastPublicationId; }
		[[nodiscard]] std::size_t GetPublishedObjectCount() const { return PublishedItems.size(); }
		[[nodiscard]] std::size_t GetFullResyncCount() const { return FullResyncCount; }
		void SetProfilingEnabled(bool Enabled) { ProfilingEnabled = Enabled; }
		[[nodiscard]] RenderPublisherProfile GetLastProfile() const { return LastProfile; }

	  private:
		static constexpr std::size_t MaximumVisualAttachments = 1024;
		friend struct LogicalVisualPublicationTestAccess;
		static constexpr std::size_t MaximumVisualTraversal = 131072;
		static constexpr std::size_t MaximumVisualAncestry = 64;
		static constexpr std::size_t MaximumVisualAssetDependencies = 258;
		std::shared_ptr<const terrain::RenderState> CurrentTerrain;
		// Unknown preserves legacy variant derivation; engaged null is verified empty.
		std::optional<std::shared_ptr<const terrain::RenderState>> CurrentPhysicalTerrain;
		std::shared_ptr<const terrain::RenderState> PublishedTerrain;
		std::weak_ptr<const terrain::RenderState> SuppressedTerrainVariants;
		std::weak_ptr<const terrain::RenderState> SuppressedTerrainBaseline;
		std::optional<std::weak_ptr<const terrain::RenderState>> SuppressedPhysicalTerrain;
		std::size_t SuppressedTerrainBaseBytes{}, SuppressedTerrainLimit{};
		struct VisualDependency {
			std::vector<ObjectId> Sources;
			std::vector<std::string> Assets;
			SignalConnection::Pointer PoseConnection;
		};
		void ClearVisualDependencies();
		bool IndexVisual(const std::shared_ptr<AttachmentMesh> &Value);
		void ConnectVisualPose(const std::shared_ptr<AttachmentMesh> &Value);
		void UnindexVisual(ObjectId Object);
		std::weak_ptr<SemanticSpatialResolver> SpatialResolver;
		std::unordered_map<ObjectId, VisualDependency> VisualDependencies;
		std::unordered_map<ObjectId, std::vector<ObjectId>> VisualSourceDependents;
		std::unordered_map<std::string, std::vector<ObjectId>> VisualAssetDependents;
		std::uint64_t VisualAssetChangeSequence = 0;
		bool VisualIncomplete = false;
		struct PublishedDeformable {
			RenderMeshIdentity Mesh;
			std::uint64_t TopologyRevision = 0;
			std::uint64_t VertexRevision = 0;
		};
		struct PublishedGrid {
			struct Page {
				RenderMeshCreate Resource;
				std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> Primitives;
				std::optional<RenderMeshCreate> LodResource;
				std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> LodPrimitives;
				std::shared_ptr<const std::vector<RenderGeometryVariant>> GeometryVariants;
				bool LodAttempted{};
			};
			RenderMeshCreate Resource;
			RenderItem Item;
			std::uint64_t Revision;
			std::shared_ptr<const std::map<std::array<std::int32_t, 3>, std::uint32_t>> IsolatedCubeSlots;
			std::size_t VacantSlots{};
			bool Patched{};
			std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> Primitives;
			std::shared_ptr<const blockgrid::Field> FieldSnapshot;
			std::shared_ptr<const std::map<std::array<std::int32_t,3>,const blockgrid::Leaf *>> SourceLeaves;
			std::shared_ptr<const std::map<std::array<std::int32_t,3>, Page>> Pages;
			std::int32_t PageCells = 32;
			bool LodActive{};
			bool LodEnabled{};
			float LodEnterDistance{128.f},LodExitDistance{96.f};
			ObjectId LodWorld;
			std::uint64_t LodWorldActivation{};
			std::size_t LodCacheBudget{},LodPreparationBudget{};
		};
		using GridMeshes = std::unordered_map<ObjectId, PublishedGrid>;
		GridRenderBudget GridBudget;
		bool AutomaticGridPages{};
		GridMeshes PublishedGrids;
		using LogicalDescriptorKey=std::tuple<ObjectId,std::uint64_t,std::uint64_t,std::array<std::uint32_t,14>>;
		struct PublishedLogicalTile {
			std::uint64_t SourceIdentity{};
			std::uint64_t SourceLifetime{},SourceRevision{};
			bool Selected{};
			bool Prepared{};
			std::vector<std::array<std::int32_t,6>> Clips;
			// Immutable after preparation. Unchanged tile maps share their owned
			// instance records instead of copying the complete closure on progress.
			std::shared_ptr<const RenderTerrainDraws> Instances;
			[[nodiscard]] std::span<const RenderObjectCreate> GetInstances()const {
				return Instances?std::span<const RenderObjectCreate>(*Instances):std::span<const RenderObjectCreate>{};
			}
			std::set<RenderMeshIdentity> DescriptorMeshes;
			std::set<LogicalDescriptorKey> EmptyDescriptorProofs;
			std::size_t Bytes{};
		};
		struct PublishedLogicalDescriptor {
			RenderMeshCreate Resource;std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> Primitives;std::size_t Bytes{};
			bool Empty{};
			std::array<std::uint64_t,5> OwnerStamp{}; // source life, world activation, membership, configuration, assets
		};
		using LogicalDescriptors=std::map<LogicalDescriptorKey,PublishedLogicalDescriptor>;
		LogicalDescriptors PublishedLogicalDescriptors;
		using LogicalTileIdentity=std::tuple<ObjectId,std::int64_t,std::int64_t,std::int64_t,std::uint8_t>;
		using LogicalTiles=std::map<LogicalTileIdentity,PublishedLogicalTile>;
		LogicalTiles PublishedLogicalTiles;
		struct LogicalDependencies {
			struct Source {
				ObjectId Object;
				std::array<std::uint64_t,8> Revisions{};
				// Exact ownership witness aligned with the publisher's immutable
				// per-source tile map (at most256), never an instance traversal.
				std::array<std::uint64_t,4> Ownership{};
				bool Eligible{};
				std::vector<std::tuple<std::int64_t,std::int64_t,std::int64_t,std::uint8_t,std::uint64_t>> Tiles;
				std::vector<std::tuple<std::int64_t,std::int64_t,std::int64_t,std::uint8_t>> Demand;
				std::vector<std::array<std::int32_t,6>> Residents;
				bool operator==(const Source &)const=default;
			};
			ObjectId World;
			std::uint64_t Activation{},PolicyRevision{};
			std::optional<WorldVisualPolicy> Policy;
			std::size_t RetainedBudget{},PreparationBudget{};
			std::vector<Source> Sources;
			bool operator==(const LogicalDependencies &)const=default;
		};
		struct LogicalReuseState {
			LogicalDependencies Dependencies;
			bool Complete{},RetryWithoutChange{};
			std::size_t BindingBytes{},RequiredPublicationBudget{},DenialCount{},DescriptorPreparations{};
			std::array<RenderExtractionDiagnostic,8> Denials;
			RenderLogicalBlockGridCoverage Coverage;
		};
		std::optional<LogicalReuseState> PublishedLogicalReuse;
		std::shared_ptr<const RenderTerrainDraws> LastBlockGridDraws=std::make_shared<const RenderTerrainDraws>();
		[[nodiscard]] static bool HasLogicalCapacityDenial(std::span<const RenderExtractionDiagnostic> Denials,ObjectId Owner);
		[[nodiscard]] bool PrepareLogicalBlockGrids(const WorldRoot &World,const GridMeshes &Grids,RenderPublication &Result,std::size_t Budget,LogicalTiles &Next,LogicalDescriptors &Descriptors,LogicalReuseState &Reuse)const;
		void PrepareBlockGrids(const WorldRoot &World, RenderPublication &Result, std::size_t Budget, GridMeshes &Next) const;
		void PrepareBlockGridLods(RenderPublication &Result,std::size_t Budget,GridMeshes &Next) const;
		struct PublishedTexture {
			std::uint64_t Revision = 0;
			std::uint32_t Width = 0;
			std::uint32_t Height = 0;
			RenderTextureFormat Format = RenderTextureFormat::Rgba8Unorm;
			std::shared_ptr<const std::vector<std::uint8_t>> Pixels;
			std::shared_ptr<const RenderPreparedTextureViews> PreparedViews;
		};
		void FitPendingPreparedTextures();
		void FitPreparedTexturePublication(RenderPublication &Publication, std::size_t Limit);
		std::uint64_t PreparedTextureFallbacks = 0;
		struct PublishedAssetMesh {
			std::uint64_t TopologyRevision = 0;
			std::uint64_t VertexRevision = 0;
			std::shared_ptr<const std::vector<RenderVertex>> Vertices;
			std::shared_ptr<const std::vector<std::uint32_t>> Indices;
			RenderBounds Bounds;
			std::shared_ptr<const std::vector<RenderSkinInfluence>> SkinInfluences;
			RenderSkeletonIdentity Skeleton;
			std::uint32_t SkeletonJointCount = 0;
			std::shared_ptr<const std::vector<std::uint16_t>> Indices16;
		};
		struct PublishedSky {
			ObjectId Source;
			RenderSkyState State;
		};

		[[nodiscard]] RenderEnvironmentState BuildEnvironmentState(
			const WorldRoot &World,
			std::vector<RenderExtractionDiagnostic> &Diagnostics
		);
		[[nodiscard]] std::shared_ptr<const std::vector<RenderReflectionProbeState>> BuildReflectionProbes(
			const WorldRoot &World, std::vector<RenderExtractionDiagnostic> &Diagnostics);

		RenderExtractor FullExtractor;
		RenderDirtyAccumulator *Dirty = nullptr;
		RenderDirtyConsumerId DirtyConsumer = InvalidRenderDirtyConsumerId;
		RenderPublicationId LastPublicationId = InvalidRenderPublicationId;
		ObjectId Scope;
		std::weak_ptr<const DataModel> PublishedRealm;
		std::weak_ptr<const Instance> PublishedWorldLifetime;
		const WorldRoot *PublishedWorld = nullptr;
		std::uint64_t PublishedWorldActivation = 0;
		std::unordered_map<ObjectId, RenderItem> PublishedItems;
		std::unordered_map<ObjectId, PublishedDeformable> PublishedDeformables;
		std::unordered_map<RenderTextureIdentity, PublishedTexture, RenderTextureIdentityHash> PublishedTextures;
		std::unordered_map<RenderMeshIdentity, PublishedAssetMesh, RenderMeshIdentityHash> PublishedAssetMeshes;
		bool MeshLodEnabled=false,MeshLodDenied=false;
		std::weak_ptr<AssetService> MeshLodOwner;
		std::uint64_t MeshLodObservedRevision=0;
		std::shared_ptr<const AssetGeometryPreparationSnapshot> PublishedMeshLods;
		std::unordered_map<ObjectId,std::shared_ptr<const std::vector<RenderGeometryVariant>>> PublishedMeshLodBindings;
		std::unordered_set<ObjectId> SuppressedMeshLodObjects;
		std::unordered_set<ObjectId> NonOpaqueMeshLodObjects;
		std::size_t MeshLodDeniedUiBytes=0,CurrentUiGeometryBytes=0;
		std::unordered_map<ObjectId, RenderAnimationPoseState> AnimationPoses;
		std::unordered_map<ObjectId, RenderAnimationPoseState> CommittedAnimationPoses;
		std::vector<ObjectId> PendingAnimationObjects;
		RenderEnvironmentState PublishedEnvironment;
		std::unordered_set<ObjectId> LocalLightOwners;
		std::optional<PublishedSky> LastKnownGoodSky;
		bool HasPublishedEnvironment = false;
		std::shared_ptr<const RenderUiFrame> PendingUi;
		std::shared_ptr<const RenderUiFrame> CommittedUi = std::make_shared<const RenderUiFrame>();
		std::shared_ptr<const RenderViewportScenes> CommittedViewports;
		bool ViewportsChanged = false;
		ObjectId UiSource;
		std::uint64_t UiSourceGeneration = 0;
		std::vector<RenderTextureCreate> PendingTextureCreates;
		std::vector<RenderTextureUpdate> PendingTextureUpdates;
		std::vector<RenderTextureRemove> PendingTextureRemoves;
		std::vector<RenderMeshCreate> PendingAssetMeshCreates;
		std::vector<RenderMeshRemove> PendingAssetMeshRemoves;
		std::size_t PendingUiGeometryBytes = 0;
		std::size_t PendingTextureBytes = 0;
		std::size_t FullResyncCount = 0;
		bool FullResyncRequested = true;
		bool ProfilingEnabled = false;
		RenderPublisherProfile LastProfile;
	};
}
