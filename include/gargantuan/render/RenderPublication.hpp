// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "gargantuan/render/RenderEnvironment.hpp"
#include "gargantuan/render/RenderSnapshot.hpp"
#include "gargantuan/render/RenderPreparedTexture.hpp"
#include "gargantuan/runtime/TerrainMaterialField.hpp"
#include "gargantuan/runtime/WorldCoordinates.hpp"
#include "gargantuan/water/Surface.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <compare>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace gargantuan {
	using RenderPublicationId = std::uint64_t;
	inline constexpr RenderPublicationId InvalidRenderPublicationId = 0;

	struct RenderFrameState {
		std::uint32_t ViewportWidth = 0;
		std::uint32_t ViewportHeight = 0;
		float DpiScale = 1.0f;
		RenderCameraSnapshot Camera;
		RenderEnvironmentState Environment;
		// Opt-in creator visual preparation policy. It grants no simulation demand.
		bool BoundedVisualPreparation = false;
		// Copied native world policy ceiling, for presentation-only fog scaling.
		// Zero preserves authored fog in worlds without a visual residency policy.
		double VisualDistanceLimit = 0;
		// Copied publication intent, not GPU/upload/raster coverage readiness.
		bool TerrainPublicationAvailable = false;
		bool TerrainPublicationComplete = false;
		std::uint64_t TerrainRequestedDraws = 0, TerrainChosenDraws = 0;
		// Independent native experimental mesh policy; no Terrain demand authority.
		bool MeshLodEnabled = false;
		// Published at the same completed simulation boundary as world transforms.
		std::shared_ptr<const water::Frame> Water;
		// All geometry, lights and cameras in this publication use this local frame.
		// A retained view must never ask the live world to interpret a past point.
		std::optional<WorldFrame> Coordinates;
	};

	enum class RenderUpdateDomain : std::uint32_t {
		None = 0,
		Transform = 1u << 0,
		Material = 1u << 1,
		Visibility = 1u << 2,
		Geometry = 1u << 3,
		DeformableVertices = 1u << 4,
		Hierarchy = 1u << 5,
		Environment = 1u << 6,
		AnimationPose = 1u << 7,
	};

	[[nodiscard]] constexpr RenderUpdateDomain operator|(RenderUpdateDomain Left, RenderUpdateDomain Right) {
		return static_cast<RenderUpdateDomain>(static_cast<std::uint32_t>(Left) | static_cast<std::uint32_t>(Right));
	}

	[[nodiscard]] constexpr bool HasRenderUpdateDomain(RenderUpdateDomain Value, RenderUpdateDomain Domain) {
		return (static_cast<std::uint32_t>(Value) & static_cast<std::uint32_t>(Domain)) != 0;
	}

	enum class RenderMeshDomain : std::uint8_t { Scene, Terrain, BlockGrid, PreparedMesh0, PreparedMesh1 };
	[[nodiscard]] inline bool IsPreparedMeshDomain(RenderMeshDomain Domain) {
		return Domain==RenderMeshDomain::PreparedMesh0 || Domain==RenderMeshDomain::PreparedMesh1;
	}

	struct RenderMeshIdentity {
		std::uint64_t Slot = 0;
		std::uint32_t Generation = 0;
		RenderMeshDomain Domain = RenderMeshDomain::Scene;
		auto operator<=>(const RenderMeshIdentity &) const = default;
		[[nodiscard]] bool IsValid() const {
			return Slot != 0 && Generation != 0 &&
				(Domain == RenderMeshDomain::Scene || Domain == RenderMeshDomain::Terrain ||
				 Domain == RenderMeshDomain::BlockGrid || IsPreparedMeshDomain(Domain));
		}
	};

	enum class RenderTextureFormat : std::uint8_t { Rgba8Unorm, Rgba32Float };

	[[nodiscard]] constexpr std::uint32_t GetRenderTexturePixelBytes(RenderTextureFormat Format) {
		return Format == RenderTextureFormat::Rgba8Unorm ? 4u :
			Format == RenderTextureFormat::Rgba32Float ? 16u : 0u;
	}

	struct RenderTextureCreate {
		RenderTextureIdentity Texture;
		std::uint64_t Revision = 0;
		std::uint32_t Width = 0;
		std::uint32_t Height = 0;
		RenderTextureFormat Format = RenderTextureFormat::Rgba8Unorm;
		std::shared_ptr<const std::vector<std::uint8_t>> Pixels;
		std::shared_ptr<const RenderPreparedTextureViews> PreparedViews;
	};

	struct RenderTextureUpdate {
		RenderTextureIdentity Texture;
		std::uint64_t Revision = 0;
		std::uint32_t X = 0;
		std::uint32_t Y = 0;
		std::uint32_t Width = 0;
		std::uint32_t Height = 0;
		std::shared_ptr<const std::vector<std::uint8_t>> Pixels;
		std::shared_ptr<const RenderPreparedTextureViews> PreparedViews;
	};

	struct RenderTextureRemove { RenderTextureIdentity Texture; };

	enum class RenderOpacityMode : std::uint8_t { Opaque, Masked, Transparent };
	enum class RenderShadingModel : std::uint8_t { Legacy, MetallicRoughness };

	enum class RenderTextureMinFilter : std::uint8_t {
		Default, Nearest, Linear, NearestMipmapNearest, LinearMipmapNearest, NearestMipmapLinear, LinearMipmapLinear,
	};
	enum class RenderTextureMagFilter : std::uint8_t { Default, Nearest, Linear };
	enum class RenderTextureWrap : std::uint8_t { Repeat, MirroredRepeat, ClampToEdge };
	enum class RenderMaterialTextureSlot : std::uint8_t { BaseColor, Normal, MetallicRoughness, Emissive, Occlusion, Count };

	struct RenderSamplerState {
		RenderTextureMinFilter MinFilter = RenderTextureMinFilter::Default;
		RenderTextureMagFilter MagFilter = RenderTextureMagFilter::Default;
		RenderTextureWrap WrapU = RenderTextureWrap::Repeat;
		RenderTextureWrap WrapV = RenderTextureWrap::Repeat;

		auto operator<=>(const RenderSamplerState &) const = default;
		[[nodiscard]] constexpr bool IsValid() const {
			return MinFilter <= RenderTextureMinFilter::LinearMipmapLinear &&
				MagFilter <= RenderTextureMagFilter::Linear && WrapU <= RenderTextureWrap::ClampToEdge &&
				WrapV <= RenderTextureWrap::ClampToEdge;
		}
	};

	using RenderMaterialSamplers = std::array<RenderSamplerState, static_cast<std::size_t>(RenderMaterialTextureSlot::Count)>;
	inline constexpr float MaximumRenderNormalScale = 64.0f;

	struct RenderMaterialState {
		std::uint64_t Revision = 1;
		glm::vec4 BaseColorFactor{1.0f};
		std::optional<RenderTextureIdentity> BaseColorTexture;
		std::optional<RenderTextureIdentity> NormalTexture;
		float Metallic = 0.0f;
		float Roughness = 1.0f;
		RenderOpacityMode OpacityMode = RenderOpacityMode::Opaque;
		float AlphaCutoff = 0.5f;
		bool DoubleSided = false;
		RenderShadingModel ShadingModel = RenderShadingModel::Legacy;
		std::optional<RenderTextureIdentity> MetallicRoughnessTexture;
		glm::vec3 EmissiveFactor{0.0f};
		std::optional<RenderTextureIdentity> EmissiveTexture;
		std::optional<RenderTextureIdentity> OcclusionTexture;
		float OcclusionStrength = 1.0f;
		float NormalScale = 1.0f;
		// Zero uses authored UVs. Positive values select world-space triplanar repeats per unit.
		float WorldTextureScale = 0.0f;
		RenderMaterialSamplers TextureSamplers{};
		bool operator==(const RenderMaterialState &) const = default;
	};

	struct RenderPrimitiveMaterialState {
		std::uint32_t FirstIndex = 0;
		std::uint32_t IndexCount = 0;
		RenderMaterialState Material;
		bool operator==(const RenderPrimitiveMaterialState &) const = default;
	};
	struct RenderGeometryVariant {
		RenderMeshIdentity Mesh;
		std::uint64_t TopologyRevision{}, VertexRevision{};
		std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> Primitives;
		float EnterDistance{}, ExitDistance{};
		// Legacy distance variants leave these zero. Projected-error variants
		// additionally bind the exact fine source and require a per-view estimate.
		std::uint64_t FineTopologyRevision{}, FineVertexRevision{};
		float EstimatedLocalError{};
		bool UsesProjectedError = false;
	};
	inline constexpr std::size_t MaximumRenderGeometryVariants = 2;

	struct RenderObjectCreate {
		RenderItem Item;
		std::optional<RenderMeshIdentity> Mesh;
		RenderMaterialState Material;
		bool Visible = true;
		std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> Primitives;
		std::shared_ptr<const std::vector<RenderGeometryVariant>> GeometryVariants;
		// Derived render-only instance identity, never an ObjectRegistry identity.
		std::uint64_t LogicalInstance{};
	};
	struct RenderObjectUpdate {
		ObjectId Object;
		RenderUpdateDomain Domains = RenderUpdateDomain::None;
		RenderItem Item;
		std::optional<RenderMeshIdentity> Mesh;
		RenderMaterialState Material;
		bool Visible = true;
		std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> Primitives;
		std::shared_ptr<const std::vector<RenderGeometryVariant>> GeometryVariants;
	};
	struct RenderObjectRemove { ObjectId Object; };

	struct RenderMeshIdentityHash {
		std::size_t operator()(const RenderMeshIdentity &Value) const noexcept {
			return std::hash<std::uint64_t>{}(Value.Slot) ^ (std::hash<std::uint32_t>{}(Value.Generation) << 1) ^
				(static_cast<std::size_t>(Value.Domain) << 2);
		}
	};

	struct RenderVertex {
		glm::vec3 Position{0.0f};
		glm::vec3 Normal{0.0f, 1.0f, 0.0f};
		glm::vec4 Tangent{1.0f, 0.0f, 0.0f, 1.0f};
		glm::vec2 TextureCoordinate{0.0f};
		// Linear RGBA multiplier, normalized by the mesh vertex input.
		std::array<std::uint8_t, 4> Tint{255, 255, 255, 255};
	};

	struct RenderBounds {
		glm::vec3 Minimum{0.0f};
		glm::vec3 Maximum{0.0f};
	};

	struct RenderSkinInfluence {
		std::array<std::uint16_t, 4> Joints{};
		glm::vec4 Weights{0.0f};
	};

	struct RenderSkeletonIdentity {
		std::array<std::uint8_t, 32> Bytes{};
		auto operator<=>(const RenderSkeletonIdentity &) const = default;
		[[nodiscard]] bool IsValid() const {
			return std::ranges::any_of(Bytes, [](std::uint8_t Value) { return Value != 0; });
		}
	};

	struct alignas(16) RenderSkinPaletteEntry {
		glm::mat4 PositionMatrix{1.0f};
		glm::mat4 NormalMatrix{1.0f};
	};
	static_assert(sizeof(RenderSkinPaletteEntry) == 128,
		"The renderer-neutral skin palette must remain two tightly packed mat4 values");
	inline constexpr std::uint32_t MaximumRenderSkinPaletteEntries = 256;

	// Derived presentation data only. Terrain source samples retain their exact
	// authored material IDs. A tuple range uses TextureCoordinate.xy as its first
	// two normalized weights; Tint keeps its ordinary color meaning.
	struct RenderTerrainBlendLayer {
		std::uint32_t MaterialId = 0;
		RenderMaterialState Material;
	};
	struct RenderTerrainBlendPalette {
		static constexpr std::size_t MaximumLayers = 64;
		std::vector<RenderTerrainBlendLayer> Layers;
	};
	struct RenderTerrainBlendRange {
		std::uint32_t FirstIndex = 0;
		std::uint32_t IndexCount = 0;
		std::array<std::uint8_t, 3> Layers{};
		std::uint8_t LayerCount = 0;
	};
	struct RenderTerrainBlend {
		static constexpr std::size_t MaximumRanges = 256;
		std::shared_ptr<const RenderTerrainBlendPalette> Palette;
		std::vector<RenderTerrainBlendRange> Ranges;
		// Optional X-fast categorical halo. Slots are exact palette indices;255 is air.
		std::shared_ptr<const std::vector<std::uint8_t>> MaterialField;
		glm::uvec3 MaterialExtent{};
		float MaterialSpacing = 1.f;
		TerrainMaterialFieldMode MaterialMode{TerrainMaterialFieldMode::VolumeV1};
		TerrainMaterialTransitionLayout TransitionLayout;
		std::array<TerrainMaterialFieldView,MaximumTerrainMaterialTransitionViews> TransitionViews{};
		std::array<std::uint32_t,MaximumTerrainMaterialTransitionViews> TransitionAtlasY{};
		std::uint8_t TransitionViewCount{};
	};

	struct RenderSkinPalette {
		RenderSkeletonIdentity Skeleton;
		std::shared_ptr<const std::vector<RenderSkinPaletteEntry>> Entries;
	};

	enum class RenderAnimationSkinningMode : std::uint8_t {
		GpuPalette,
		CpuFallback,
	};

	struct RenderMeshCreate {
		RenderMeshIdentity Mesh;
		std::uint64_t TopologyRevision = 0;
		std::uint64_t VertexRevision = 0;
		std::shared_ptr<const std::vector<RenderVertex>> Vertices;
		std::shared_ptr<const std::vector<std::uint32_t>> Indices;
		RenderBounds Bounds;
		std::shared_ptr<const std::vector<RenderSkinInfluence>> SkinInfluences;
		RenderSkeletonIdentity Skeleton;
		std::uint32_t SkeletonJointCount = 0;
		// Exactly one index payload is present. Offsets/counts remain index units.
		std::shared_ptr<const std::vector<std::uint16_t>> Indices16;
		std::shared_ptr<const RenderTerrainBlend> TerrainBlend;
		[[nodiscard]] bool HasIndexData() const noexcept { return bool(Indices) != bool(Indices16); }
		[[nodiscard]] std::size_t GetIndexCount() const noexcept {
			return Indices ? Indices->size() : Indices16 ? Indices16->size() : 0;
		}
		[[nodiscard]] std::size_t GetIndexElementBytes() const noexcept { return Indices16 ? 2 : 4; }
		[[nodiscard]] std::size_t GetIndexBytes() const noexcept { return GetIndexCount() * GetIndexElementBytes(); }
		[[nodiscard]] std::size_t GetIndexCapacityBytes() const noexcept {
			return Indices ? Indices->capacity() * sizeof(std::uint32_t) :
				Indices16 ? Indices16->capacity() * sizeof(std::uint16_t) : 0;
		}
		[[nodiscard]] std::uint32_t GetIndex(std::size_t Offset) const {
			return Indices ? Indices->at(Offset) : Indices16->at(Offset);
		}
		[[nodiscard]] bool AreIndicesInRange(std::size_t VertexCount) const noexcept {
			const auto Valid = [VertexCount](auto Index) { return Index < VertexCount; };
			return HasIndexData() && (Indices ? std::ranges::all_of(*Indices, Valid) : std::ranges::all_of(*Indices16, Valid));
		}
	};

	struct RenderAnimationPoseUpdate {
		ObjectId Object;
		RenderMeshIdentity SourceMesh;
		RenderMeshIdentity PosedMesh;
		std::uint64_t PoseRevision = 0;
		RenderSkinPalette Palette;
		RenderAnimationSkinningMode Mode = RenderAnimationSkinningMode::GpuPalette;
	};

	struct RenderAnimationPoseRemove { ObjectId Object; };

	// Complete renderer-neutral state handed from animation evaluation to the
	// publisher. The publication separates the semantic palette update from the
	// optional CPU-skinned mesh fallback. GPU-capable backends consume only the
	// static source mesh and final position/normal palette.
	struct RenderAnimationPoseState {
		RenderAnimationPoseUpdate Pose;
		std::uint64_t TopologyRevision = 0;
		std::shared_ptr<const std::vector<RenderVertex>> Vertices;
		std::shared_ptr<const std::vector<std::uint32_t>> Indices;
		RenderBounds Bounds;
	};

	struct RenderMeshVertexUpdate {
		RenderMeshIdentity Mesh;
		std::uint64_t VertexRevision = 0;
		std::uint32_t FirstVertex = 0;
		std::shared_ptr<const std::vector<RenderVertex>> Vertices;
		RenderBounds Bounds;
	};

	struct RenderMeshRemove { RenderMeshIdentity Mesh; };

	struct RenderUiClipRect {
		float X = 0.0f;
		float Y = 0.0f;
		float Width = 0.0f;
		float Height = 0.0f;
	};

	struct RenderUiVertex {
		glm::vec2 Position{0.0f};
		glm::vec2 TextureCoordinate{0.0f};
		glm::vec4 Color{1.0f};
	};

	struct RenderUiBatch {
		std::optional<RenderTextureIdentity> Texture;
		std::optional<RenderUiClipRect> Clip;
		std::int32_t Layer = 0;
		float Opacity = 1.0f;
		std::vector<RenderUiVertex> Vertices;
		std::vector<std::uint32_t> Indices;
		// Generation-safe reference to a renderer-owned presentation target.
		// Mutually exclusive with an uploaded GUI texture.
		ObjectId Viewport;
	};

	struct RenderUiFrame {
		std::uint32_t ViewportWidth = 0;
		std::uint32_t ViewportHeight = 0;
		float DpiScale = 1.0f;
		std::vector<RenderUiBatch> Batches;
	};

	inline constexpr std::size_t MaximumRenderViewports = 8;
	inline constexpr std::uint32_t MaximumRenderViewportDimension = 512;
	inline constexpr std::size_t MaximumRenderViewportObjects = 64;
	inline constexpr std::size_t MaximumRenderViewportPrimitives = 256;
	inline constexpr std::size_t MaximumRenderViewportMeshIndices = 1'048'576;
	inline constexpr std::size_t MaximumRenderViewportRigs = 8;
	inline constexpr std::size_t MaximumRenderViewportGeometryBytes = 4 * 1024 * 1024;

	struct RenderViewportObject {
		RenderObjectCreate Visual;
		std::optional<RenderAnimationPoseUpdate> Pose;
	};

	struct RenderViewportGeometry {
		std::vector<RenderMeshCreate> Meshes;
		std::shared_ptr<const std::vector<RenderObjectCreate>> Terrain;
		std::shared_ptr<const std::vector<RenderObjectCreate>> BlockGridPages;
	};

	struct RenderViewportScene {
		ObjectId Viewport;
		RenderCameraSnapshot Camera;
		std::uint32_t Width = 0;
		std::uint32_t Height = 0;
		std::uint64_t AssetRevision = 0;
		std::vector<RenderViewportObject> Objects;
		ObjectId World;
		std::shared_ptr<const RenderViewportGeometry> Geometry;
	};
	using RenderViewportScenes = std::vector<std::shared_ptr<const RenderViewportScene>>;
	// Display records, including independently derived distant visuals. This is
	// not the physical Terrain/Field admission count.
	// Actual1024m mixed coverage exceeds the historical1024 display records.
	// Byte admission and physical512 limits remain independent and unchanged.
	inline constexpr std::size_t MaximumRenderTerrainChunks = 4096;
	// Item.Object is the common Terrain shell. Each draw has its own terrain
	// mesh identity and remains outside the ordinary Instance projection.
	using RenderTerrainDraws = std::vector<RenderObjectCreate>;
	inline constexpr std::size_t MaximumRenderBlockGridPages = 4096;
	inline constexpr std::size_t MaximumRenderLogicalBlockGridInstances = 131'072;
	// Per-tile Boolean preparation remains separately bounded on Main. Raising
	// aggregate display capacity must not double one tile's clipping workload.
	inline constexpr std::size_t MaximumRenderLogicalBlockGridTileParts = 65'536;
	// Copied renderer observations, never source/physics readiness or authority.
	struct RenderLogicalBlockGridSourceCoverage {
		ObjectId Source;
		std::uint64_t Lifetime{},Revision{};
		bool Eligible{};
		std::size_t Required{},Held{},Incomplete{},CapacityBlocked{};
	};
	struct RenderLogicalBlockGridCoverage {
		ObjectId World;
		std::uint64_t Activation{},PolicyRevision{};
		bool Enabled{};
		double MaximumDistance{};
		std::size_t ResidentBudget{},PreparedBudget{},SourceCount{},OwnerCount{},Required{},Held{},Incomplete{},CapacityBlocked{};
		std::array<RenderLogicalBlockGridSourceCoverage,4> Owners;
	};

	struct RenderPublication {
		RenderPublicationId Id = InvalidRenderPublicationId;
		RenderPublicationId BaseId = InvalidRenderPublicationId;
		bool FullResync = false;
		// False means bounded visual attachment extraction omitted the visual-only subset.
		bool VisualAttachmentsComplete = true;
		RenderFrameState Frame;
		bool EnvironmentChanged = false;
		std::vector<RenderObjectCreate> Creates;
		std::vector<RenderObjectUpdate> Updates;
		std::vector<RenderObjectRemove> Removes;
		std::vector<RenderMeshCreate> MeshCreates;
		std::vector<RenderMeshVertexUpdate> MeshVertexUpdates;
		std::vector<RenderMeshRemove> MeshRemoves;
		std::vector<RenderAnimationPoseUpdate> AnimationPoseUpdates;
		std::vector<RenderAnimationPoseRemove> AnimationPoseRemoves;
		std::vector<RenderTextureCreate> TextureCreates;
		std::vector<RenderTextureUpdate> TextureUpdates;
		std::vector<RenderTextureRemove> TextureRemoves;
		// A UI frame is complete state when present. Incremental publications leave
		// the projection's committed UI untouched unless this bit is set.
		bool UiChanged = false;
		RenderUiFrame Ui;
		// Foundation 2 can publish the same immutable complete frame through the
		// runtime, publisher, projection, and renderer without copying its geometry.
		// Ui remains the value-form compatibility surface for direct producers.
		std::shared_ptr<const RenderUiFrame> SharedUi;
		[[nodiscard]] const RenderUiFrame &GetUi() const { return SharedUi ? *SharedUi : Ui; }
		// A non-null list replaces all active scenes. An empty list removes them.
		std::shared_ptr<const RenderViewportScenes> Viewports;
		// Optional complete terrain draw binding state. GPU resources use the
		// ordinary mesh create/remove feed in the same immutable publication.
		std::shared_ptr<const RenderTerrainDraws> TerrainDraws;
		// Private page draws share their canonical grid owner; no synthetic Instances.
		std::shared_ptr<const std::vector<RenderObjectCreate>> BlockGridDraws;
		std::optional<RenderLogicalBlockGridCoverage> LogicalBlockGridCoverage;
		std::vector<RenderExtractionDiagnostic> Diagnostics;
	};

	using RenderPublicationPtr = std::shared_ptr<const RenderPublication>;
}
