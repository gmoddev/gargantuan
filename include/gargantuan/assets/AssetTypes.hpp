// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#pragma once

#include "gargantuan/render/RenderPublication.hpp"
#include "gargantuan/render/RenderPreparedTexture.hpp"

#include <array>
#include <atomic>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

#include <glm/gtc/quaternion.hpp>

namespace gargantuan {
	enum class AssetKind : std::uint8_t { Image, Mesh, Font, Material, Audio, Animation, Collision };
	enum class AssetState : std::uint8_t { Missing, Importing, Ready, Failed, Stale };
	enum class AssetMaterialAlphaMode : std::uint8_t { Opaque, Mask, Blend };
	enum class AssetAnimationInterpolation : std::uint8_t { Step, Linear };
	enum class AssetChangeKind : std::uint8_t {
		Added,
		Removed,
		ContentChanged,
		MetadataChanged,
		DependencyChanged,
		StateChanged,
	};

	[[nodiscard]] std::string_view GetAssetKindName(AssetKind Kind);
	[[nodiscard]] std::optional<AssetKind> ParseAssetKind(std::string_view Value);
	[[nodiscard]] std::string_view GetAssetStateName(AssetState State);
	[[nodiscard]] std::optional<AssetState> ParseAssetState(std::string_view Value);

	struct AssetId {
		std::uint64_t High = 0;
		std::uint64_t Low = 0;

		[[nodiscard]] bool IsValid() const { return High != 0 || Low != 0; }
		[[nodiscard]] std::string ToString() const;
		[[nodiscard]] static std::optional<AssetId> Parse(std::string_view Value);
		[[nodiscard]] static AssetId New();
		[[nodiscard]] static AssetId FromBuiltInName(std::string_view Name);
		auto operator<=>(const AssetId &) const = default;
	};

	struct AssetIdHash {
		[[nodiscard]] std::size_t operator()(AssetId Value) const noexcept {
			return std::hash<std::uint64_t>{}(Value.High) ^ (std::hash<std::uint64_t>{}(Value.Low) << 1);
		}
	};

	struct AssetContentId {
		std::array<std::uint8_t, 32> Bytes{};

		[[nodiscard]] bool IsValid() const;
		[[nodiscard]] std::string ToString() const;
		[[nodiscard]] static std::optional<AssetContentId> Parse(std::string_view Value);
		[[nodiscard]] static AssetContentId Hash(std::span<const std::uint8_t> Bytes);
		auto operator<=>(const AssetContentId &) const = default;
	};

	struct AssetReference {
		std::string Value;
		std::optional<AssetId> ProjectAsset;
		bool BuiltIn = false;

		[[nodiscard]] bool IsValid() const { return ProjectAsset.has_value() || BuiltIn; }
		[[nodiscard]] static std::optional<AssetReference> Parse(std::string_view Value);
		[[nodiscard]] static AssetReference FromAssetId(AssetId Id);
	};

	struct ImportedImage {
		std::uint32_t Width = 0;
		std::uint32_t Height = 0;
		std::shared_ptr<const std::vector<std::uint8_t>> Pixels;
		RenderTextureFormat Format = RenderTextureFormat::Rgba8Unorm;
	};

	struct ImportedMeshPrimitive {
		std::uint32_t FirstIndex = 0;
		std::uint32_t IndexCount = 0;
		std::optional<AssetId> Material;
	};

	struct ImportedSkeletonJoint {
		std::string Path;
		std::int32_t Parent = -1;
		glm::vec3 BindTranslation{0.0f};
		glm::quat BindRotation{1.0f, 0.0f, 0.0f, 0.0f};
		glm::vec3 BindScale{1.0f};
		glm::mat4 InverseBindMatrix{1.0f};
	};

	struct ImportedSkeleton {
		AssetContentId CompatibilityId;
		std::shared_ptr<const std::vector<ImportedSkeletonJoint>> Joints;
	};

	struct ImportedSkinInfluence {
		std::array<std::uint16_t, 4> Joints{};
		glm::vec4 Weights{0.0f};
	};

	struct ImportedMesh {
		std::shared_ptr<const std::vector<RenderVertex>> Vertices;
		std::shared_ptr<const std::vector<std::uint32_t>> Indices;
		RenderBounds Bounds;
		std::uint32_t SubmeshCount = 1;
		std::shared_ptr<const std::vector<ImportedMeshPrimitive>> Primitives;
		std::shared_ptr<const ImportedSkeleton> Skeleton;
		std::shared_ptr<const std::vector<ImportedSkinInfluence>> SkinInfluences;
		std::optional<AssetId> CollisionAsset;
	};

	// Canonical local-space triangles. Backend shapes and instance scaling are derived separately.
	struct ImportedCollision {
		std::shared_ptr<const std::vector<glm::vec3>> Positions;
		std::shared_ptr<const std::vector<std::uint32_t>> Indices;
		RenderBounds Bounds;
	};

	struct ImportedAnimationVectorKey {
		float Time = 0.0f;
		glm::vec3 Value{0.0f};
	};

	struct ImportedAnimationRotationKey {
		float Time = 0.0f;
		glm::quat Value{1.0f, 0.0f, 0.0f, 0.0f};
	};

	struct ImportedAnimationTrack {
		std::string JointPath;
		AssetAnimationInterpolation TranslationInterpolation = AssetAnimationInterpolation::Linear;
		AssetAnimationInterpolation RotationInterpolation = AssetAnimationInterpolation::Linear;
		AssetAnimationInterpolation ScaleInterpolation = AssetAnimationInterpolation::Linear;
		std::shared_ptr<const std::vector<ImportedAnimationVectorKey>> TranslationKeys;
		std::shared_ptr<const std::vector<ImportedAnimationRotationKey>> RotationKeys;
		std::shared_ptr<const std::vector<ImportedAnimationVectorKey>> ScaleKeys;
	};

	struct ImportedAnimation {
		float Duration = 0.0f;
		AssetContentId SkeletonCompatibilityId;
		std::optional<AssetId> SkeletonAsset;
		std::shared_ptr<const std::vector<ImportedAnimationTrack>> Tracks;
	};

	struct ImportedFont {
		std::shared_ptr<const std::vector<std::uint8_t>> Bytes;
		std::uint32_t FaceCount = 1;
	};

	struct ImportedMaterial {
		glm::vec4 BaseColorFactor{1.0f};
		std::optional<AssetId> BaseColorTexture;
		float MetallicFactor = 1.0f;
		float RoughnessFactor = 1.0f;
		std::optional<AssetId> NormalTexture;
		AssetMaterialAlphaMode AlphaMode = AssetMaterialAlphaMode::Opaque;
		float AlphaCutoff = 0.5f;
		bool DoubleSided = false;
		std::optional<AssetId> MetallicRoughnessTexture;
		glm::vec3 EmissiveFactor{0.0f};
		std::optional<AssetId> EmissiveTexture;
		std::optional<AssetId> OcclusionTexture;
		float OcclusionStrength = 1.0f;
		float NormalScale = 1.0f;
		RenderMaterialSamplers TextureSamplers{};

		[[nodiscard]] bool HasAdvancedInputs() const {
			return EmissiveFactor != glm::vec3(0.0f) || EmissiveTexture || OcclusionTexture ||
				OcclusionStrength != 1.0f || NormalScale != 1.0f || TextureSamplers != RenderMaterialSamplers{};
		}
	};

	struct ImportedAudio {
		std::uint32_t SampleRate = 0;
		std::uint8_t Channels = 0;
		std::uint32_t FrameCount = 0;
		std::shared_ptr<const std::vector<std::int16_t>> Pcm16;
	};

	using ImportedAsset = std::variant<ImportedImage, ImportedMesh, ImportedFont, ImportedMaterial, ImportedAudio,
		ImportedAnimation, ImportedCollision>;

	struct AssetDiagnostic {
		std::string Code;
		std::string Message;
	};

	struct AssetPreparedMeshLevel {
		ImportedMesh Mesh;
		std::shared_ptr<const std::vector<std::uint32_t>> SourceVertices;
		float EstimatedLocalError{};
	};
	struct AssetPreparedMesh {
		AssetContentId SourceContent;
		std::uint32_t RecipeVersion=1;
		std::vector<AssetPreparedMeshLevel> Levels;
	};
	struct AssetMeshLodResource {
		RenderMeshIdentity Mesh;
		AssetPreparedMeshLevel Value;
	};
	struct AssetPreparedMeshResource {
		RenderMeshIdentity Fine;
		std::uint64_t FineRevision{};
		std::size_t FineIndexCount{};
		std::shared_ptr<const std::vector<AssetMeshLodResource>> Levels;
	};
	struct AssetGeometryPreparationSnapshot {
		std::uint64_t Revision{};
		std::vector<AssetPreparedMeshResource> Meshes;
	};

	struct AssetRecord {
		AssetId Id;
		AssetReference Reference;
		AssetKind Kind = AssetKind::Image;
		std::string Name;
		std::string Source;
		AssetContentId ContentId;
		std::uint64_t ContentRevision = 0;
		AssetState State = AssetState::Missing;
		std::optional<AssetDiagnostic> Diagnostic;
		std::vector<AssetId> Dependencies;
		std::shared_ptr<const ImportedAsset> Asset;
		bool BuiltIn = false;
		AssetId SourceGroupId;
		std::string LogicalKey = "asset";
		bool PrimarySourceAsset = true;
		// Disposable derived content; canonical ContentId/state remain authoritative.
		std::optional<AssetContentId> PreparedContentId;
		std::shared_ptr<const RenderPreparedTextureViews> PreparedViews;
		std::optional<AssetDiagnostic> PreparedDiagnostic;
		std::shared_ptr<const AssetPreparedMesh> PreparedMesh;
	};

	struct AssetImageResource {
		RenderTextureIdentity Texture;
		std::uint32_t Width = 0;
		std::uint32_t Height = 0;
		// Canonical decoded-content revision; preparation does not change it.
		std::uint64_t ContentRevision = 0;
		// Revision of Texture's current native publication, including derived views.
		std::uint64_t TextureRevision = 0;
	};

	struct AssetFontResource {
		std::shared_ptr<const std::vector<std::uint8_t>> Bytes;
		std::uint64_t ContentRevision = 0;
		std::uint32_t FaceCount = 0;
		AssetId Id;
	};

	struct AssetMeshResource {
		RenderMeshIdentity Mesh;
		ImportedMesh Value;
		std::uint64_t ContentRevision = 0;
	};
	struct AssetMeshPreparationOptions {
		std::size_t MaximumMeshes=8,MaximumSourceBytes=8*1024*1024,MaximumPreparedBytes=16*1024*1024;
		std::optional<std::vector<AssetId>> MeshRoots;
	};
	struct AssetMeshPreparationResult {
		std::size_t Eligible{},Prepared{},Reused{},Deferred{},Stale{},SkippedUnchanged{},SourceBytes{},PreparedBytes{};
		bool Cancelled=false;
		std::vector<AssetDiagnostic> Diagnostics;
	};
	struct AssetMeshPreparationStats {
		// Retained vector capacities and bundle metadata, not process RSS or device bytes.
		std::size_t PreparedCapacityBytes{},PreparedArtifactBytes{},PreparedArtifactCapacityBytes{},PreparedRecords{},InFlightReservedBytes{};
		std::size_t DescriptorReservedBytes{};
		std::uint64_t Revision{};
	};

	struct AssetMaterialResource {
		ImportedMaterial Value;
		RenderMaterialState RenderState;
		std::uint64_t ContentRevision = 0;
	};

	struct AssetAudioResource {
		ImportedAudio Value;
		std::uint64_t ContentRevision = 0;
	};

	struct AssetAnimationResource {
		ImportedAnimation Value;
		std::uint64_t ContentRevision = 0;
	};

	struct AssetCollisionResource {
		AssetId Id;
		ImportedCollision Value;
		std::uint64_t ContentRevision = 0;
		std::size_t CanonicalBytes = 0;
	};

	struct AssetCollisionStats {
		std::size_t ResidentRecords = 0;
		std::size_t CanonicalBytes = 0;
		std::size_t RetainedArtifactBytes = 0;
		// All kinds in the service's artifact map, including paired render meshes.
		std::size_t TotalRetainedArtifactBytes = 0;
		std::size_t PendingMeshPublications = 0;
		std::size_t PendingMeshRemovals = 0;
		std::size_t PendingMeshBytes = 0;
		std::uint64_t RetiredArtifactBytes = 0;
		std::uint64_t RetiredArtifacts = 0;
		std::uint64_t FailedAdmissions = 0;
	};

	struct AssetTextureChanges {
		std::vector<RenderTextureCreate> Creates;
		std::vector<RenderTextureUpdate> Updates;
		std::vector<RenderTextureRemove> Removes;
		std::size_t UploadBytes = 0;
	};

	struct AssetMeshChanges {
		std::vector<RenderMeshCreate> Creates;
		std::vector<RenderMeshRemove> Removes;
	};

	struct AssetChange {
		std::uint64_t Sequence = 0;
		std::string Reference;
		AssetKind Kind = AssetKind::Image;
		std::uint64_t ContentRevision = 0;
		AssetState State = AssetState::Missing;
		AssetChangeKind ChangeKind = AssetChangeKind::StateChanged;
	};

	struct AssetChangeBatch {
		std::uint64_t NextSequence = 1;
		bool RescanRequired = false;
		std::vector<AssetChange> Changes;
	};

	struct AssetArtifactFile {
		std::string RelativePath;
		std::shared_ptr<const std::vector<std::uint8_t>> Bytes;
	};

	struct AssetProjectSnapshot {
		std::string CatalogJson;
		std::vector<AssetArtifactFile> Artifacts;
	};

	struct AssetRuntimeSnapshot {
		std::string CatalogJson;
		std::vector<AssetArtifactFile> Artifacts;
	};

	struct AssetLimits {
		static constexpr std::size_t MaximumCatalogRecords = 4096;
		static constexpr std::size_t MaximumSourceBytes = 8 * 1024 * 1024;
		static constexpr std::size_t MaximumArtifactBytes = 64 * 1024 * 1024;
		static constexpr std::size_t MaximumCpuCacheBytes = 64 * 1024 * 1024;
		static constexpr std::size_t MaximumNameBytes = 256;
		static constexpr std::size_t MaximumSourcePathBytes = 4096;
		static constexpr std::size_t MaximumDiagnosticBytes = 1024;
		static constexpr std::size_t MaximumImportDiagnostics = 64;
		static constexpr std::size_t MaximumDependencies = 256;
		static constexpr std::size_t MaximumGraphDependencies = 8192;
		static constexpr std::size_t MaximumGeneratedAssets = 1024;
		static constexpr std::size_t MaximumExternalResources = 256;
		static constexpr std::size_t MaximumGltfJsonBytes = 4 * 1024 * 1024;
		static constexpr std::size_t MaximumGltfBuffers = 256;
		static constexpr std::size_t MaximumGltfBufferViews = 4096;
		static constexpr std::size_t MaximumGltfAccessors = 4096;
		static constexpr std::size_t MaximumGltfMeshes = 1024;
		static constexpr std::size_t MaximumGltfPrimitives = 4096;
		static constexpr std::size_t MaximumGltfMaterials = 1024;
		static constexpr std::size_t MaximumGltfImages = 1024;
		static constexpr std::size_t MaximumGltfTextures = 1024;
		static constexpr std::size_t MaximumGltfNodes = 4096;
		static constexpr std::size_t MaximumGltfSkins = 256;
		static constexpr std::size_t MaximumGltfAnimations = 256;
		static constexpr std::size_t MaximumGltfAnimationChannels = 4096;
		static constexpr std::size_t MaximumGltfChunks = 8;
		static constexpr std::size_t MaximumGltfDataUriBytes = 8 * 1024 * 1024;
		static constexpr std::size_t MaximumChangeRecords = 512;
		static constexpr std::size_t MaximumInFlightImports = 4;
		static constexpr std::uint32_t MaximumImageDimension = 1024;
		static constexpr std::size_t MaximumImageBytes = 4 * 1024 * 1024;
		static constexpr std::size_t MaximumMeshVertices = 262144;
		static constexpr std::size_t MaximumMeshIndices = 1048576;
		static constexpr std::size_t MaximumMeshSubmeshes = 256;
		static constexpr std::size_t MaximumCollisionPositions = MaximumMeshVertices;
		static constexpr std::size_t MaximumCollisionIndices = MaximumMeshIndices;
		static constexpr std::size_t MaximumSkeletonBones = 256;
		static constexpr std::size_t MaximumJointPathBytes = 256;
		static constexpr std::size_t MaximumAnimationTracks = 256;
		static constexpr std::size_t MaximumAnimationKeyframesPerTrack = 65'536;
		static constexpr std::size_t MaximumAnimationKeyframes = 1'048'576;
		static constexpr float MaximumAnimationDurationSeconds = 3'600.0f;
		static constexpr std::size_t MaximumFontBytes = 8 * 1024 * 1024;
		static constexpr std::uint32_t MinimumAudioSampleRate = 8'000;
		static constexpr std::uint32_t MaximumAudioSampleRate = 48'000;
		static constexpr std::uint8_t MaximumAudioChannels = 2;
		static constexpr std::uint32_t MaximumAudioDurationSeconds = 30;
		static constexpr std::uint32_t MaximumAudioFrames = MaximumAudioSampleRate * MaximumAudioDurationSeconds;
		static constexpr std::size_t MaximumAudioPcmBytes = static_cast<std::size_t>(MaximumAudioFrames) *
			MaximumAudioChannels * sizeof(std::int16_t);
		static constexpr std::size_t MaximumWaveChunks = 128;
	};

	struct AssetCancellationToken {
		std::shared_ptr<std::atomic_bool> Cancelled = std::make_shared<std::atomic_bool>(false);
		void Cancel() const { Cancelled->store(true, std::memory_order_release); }
		[[nodiscard]] bool IsCancelled() const { return Cancelled->load(std::memory_order_acquire); }
	};

	struct AssetTexturePreparationOptions {
		// Trusted caller's complete potential material-consumer snapshot. Absent
		// retains catalog preparation; present empty requests no optional work.
		// The caller cancels/drains this operation before changing that snapshot.
		std::optional<std::vector<AssetId>> MaterialRoots;
		std::size_t MaximumImages = 16;
		std::size_t MaximumSourceBytes = 16 * 1024 * 1024;
		std::size_t MaximumPreparedBytes = 16 * 1024 * 1024;
		std::uint32_t Quality = 1;
		bool CompressBc7 = true;
		bool IncludeUncompressedFallback = false;
	};
	struct AssetTexturePreparationResult {
		std::size_t Prepared = 0, Reused = 0, Deferred = 0, Stale = 0;
		std::size_t Eligible = 0, Attempted = 0, SkippedUnchanged = 0, ReleasedRecords = 0;
		std::uint64_t MaximumQueueAgeBatches = 0;
		std::size_t SourceBytes = 0, PreparedBytes = 0;
		bool Cancelled = false;
		std::vector<AssetDiagnostic> Diagnostics;
	};
	struct AssetTexturePreparationStats {
		std::size_t CanonicalDecodedBytes = 0;
		std::size_t PreparedPayloadBytes = 0, PreparedArtifactBytes = 0;
		// Subset of PreparedPayloadBytes referenced by undrained publications.
		std::size_t PendingPreparedPayloadBytes = 0;
		std::size_t PreparedRecords = 0, InFlightReservedBytes = 0;
		std::uint64_t CookedBundles = 0, ReusedBundles = 0, RejectedCompletions = 0;
	};

	struct AssetOperationResult {
		bool Ok = false;
		std::optional<AssetRecord> Record;
		AssetDiagnostic Diagnostic;
		std::vector<AssetRecord> Records;
	};
}
