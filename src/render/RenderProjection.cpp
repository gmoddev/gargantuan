// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "gargantuan/render/RenderProjection.hpp"
#include "gargantuan/environment/ReflectionProbeSemantics.hpp"
#include "render/RenderTerrainBlendValidation.hpp"

#include <algorithm>
#include <chrono>
#include <bit>
#include <glm/geometric.hpp>
#include <limits>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <cmath>

namespace gargantuan {
	namespace {
		enum class ResourceOperation { None, Create, Update, Remove };

		template<class Identity, class Hash>
		class ResourceOperations {
		  public:
			explicit ResourceOperations(std::size_t Count) {
				if (Count) Operations.emplace().reserve(Count);
			}

			bool Record(Identity Id, ResourceOperation Operation) {
				return Operations->emplace(Id, Operation).second;
			}

			[[nodiscard]] ResourceOperation Get(Identity Id) const {
				if (!Operations) return ResourceOperation::None;
				const auto Found = Operations->find(Id);
				return Found == Operations->end() ? ResourceOperation::None : Found->second;
			}

		  private:
			std::optional<std::unordered_map<Identity, ResourceOperation, Hash>> Operations;
		};

		bool IsFinite(const glm::vec2 &Value) { return std::isfinite(Value.x) && std::isfinite(Value.y); }
		bool IsFinite(const glm::vec3 &Value) { return std::isfinite(Value.x) && std::isfinite(Value.y) && std::isfinite(Value.z); }
		bool IsFinite(const glm::vec4 &Value) {
			return std::isfinite(Value.x) && std::isfinite(Value.y) && std::isfinite(Value.z) && std::isfinite(Value.w);
		}
		bool IsFinite(const glm::mat4 &Value) {
			for (glm::length_t Column = 0; Column < 4; ++Column) if (!IsFinite(Value[Column])) return false;
			return true;
		}
		bool IsValid(const RenderBounds &Bounds) {
			return IsFinite(Bounds.Minimum) && IsFinite(Bounds.Maximum) &&
				Bounds.Minimum.x <= Bounds.Maximum.x && Bounds.Minimum.y <= Bounds.Maximum.y &&
				Bounds.Minimum.z <= Bounds.Maximum.z;
		}
		bool IsValid(const RenderItem &Item) {
			return Item.Object.IsValid() && IsFinite(Item.ModelMatrix) && IsFinite(Item.InverseModelMatrix) &&
				IsFinite(Item.Color);
		}
		bool IsUnitColor(const glm::vec3 &Value) {
			return IsFinite(Value) && Value.x >= 0.0f && Value.x <= 1.0f && Value.y >= 0.0f &&
				Value.y <= 1.0f && Value.z >= 0.0f && Value.z <= 1.0f;
		}
		bool IsValid(const RenderMaterialState &Material) {
			const bool OpacityModeValid = Material.OpacityMode == RenderOpacityMode::Opaque ||
				Material.OpacityMode == RenderOpacityMode::Masked || Material.OpacityMode == RenderOpacityMode::Transparent;
			const bool ShadingModelValid = Material.ShadingModel == RenderShadingModel::Legacy ||
				Material.ShadingModel == RenderShadingModel::MetallicRoughness;
			return ShadingModelValid && Material.Revision != 0 && IsFinite(Material.BaseColorFactor) &&
				(!Material.BaseColorTexture || Material.BaseColorTexture->IsValid()) &&
				(!Material.NormalTexture || Material.NormalTexture->IsValid()) &&
				(!Material.MetallicRoughnessTexture || (Material.MetallicRoughnessTexture->IsValid() &&
					Material.ShadingModel == RenderShadingModel::MetallicRoughness)) &&
				(!Material.EmissiveTexture || Material.EmissiveTexture->IsValid()) &&
				(!Material.OcclusionTexture || Material.OcclusionTexture->IsValid()) &&
				IsUnitColor(Material.EmissiveFactor) && std::isfinite(Material.OcclusionStrength) &&
				Material.OcclusionStrength >= 0.0f && Material.OcclusionStrength <= 1.0f &&
				std::isfinite(Material.NormalScale) && std::abs(Material.NormalScale) <= MaximumRenderNormalScale &&
				std::isfinite(Material.WorldTextureScale) && Material.WorldTextureScale >= 0.0f && Material.WorldTextureScale <= 16.0f &&
				std::ranges::all_of(Material.TextureSamplers, &RenderSamplerState::IsValid) &&
				std::isfinite(Material.Metallic) && Material.Metallic >= 0.0f && Material.Metallic <= 1.0f &&
				std::isfinite(Material.Roughness) && Material.Roughness >= 0.0f && Material.Roughness <= 1.0f &&
				OpacityModeValid && std::isfinite(Material.AlphaCutoff) && Material.AlphaCutoff >= 0.0f &&
				Material.AlphaCutoff <= 1.0f;
		}
		bool AreValid(const std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> &Primitives) {
			if (!Primitives) return true;
			if (Primitives->empty()) return false;
			std::uint64_t PreviousEnd = 0;
			for (const auto &Primitive : *Primitives) {
				const auto End = static_cast<std::uint64_t>(Primitive.FirstIndex) + Primitive.IndexCount;
				if (Primitive.IndexCount == 0 || Primitive.IndexCount % 3 != 0 ||
					Primitive.FirstIndex < PreviousEnd || End > std::numeric_limits<std::uint32_t>::max() ||
					!IsValid(Primitive.Material)) return false;
				PreviousEnd = End;
			}
			return true;
		}
		bool IsValid(const RenderVertex &Vertex) {
			return IsFinite(Vertex.Position) && IsFinite(Vertex.Normal) && IsFinite(Vertex.Tangent) &&
				IsFinite(Vertex.TextureCoordinate);
		}
		bool AreValidGeometryVariants(const std::shared_ptr<const std::vector<RenderGeometryVariant>> &Variants) {
			if (!Variants) return true;
			if (Variants->empty() || Variants->size()>MaximumRenderGeometryVariants) return false;
			float PreviousEnter=0,PreviousExit=0;
			for (const auto &Variant:*Variants) {
				if (!Variant.Mesh.IsValid() || !Variant.TopologyRevision || !Variant.VertexRevision ||
					!AreValid(Variant.Primitives) || !std::isfinite(Variant.EnterDistance) || !std::isfinite(Variant.ExitDistance) ||
					Variant.ExitDistance<=PreviousExit || Variant.EnterDistance<=PreviousEnter ||
					Variant.EnterDistance<=Variant.ExitDistance) return false;
				PreviousEnter=Variant.EnterDistance; PreviousExit=Variant.ExitDistance;
			}
			return true;
		}
		bool IsValid(const RenderEnvironmentState &Environment) {
			if (!IsUnitColor(Environment.AmbientColor) || !IsFinite(Environment.SunDirection) ||
				!IsUnitColor(Environment.SunColor) || !std::isfinite(Environment.SunIntensity) ||
				Environment.SunIntensity < 0.0f || Environment.SunIntensity > 8.0f ||
				!std::isfinite(Environment.ExposureMultiplier) || Environment.ExposureMultiplier < (1.0f / 256.0f) ||
				Environment.ExposureMultiplier > 256.0f || !IsUnitColor(Environment.EnvironmentColor) ||
				!IsUnitColor(Environment.Fog.Color) || !std::isfinite(Environment.Fog.Start) ||
				!std::isfinite(Environment.Fog.End) || Environment.Fog.Start < 0.0f ||
				Environment.Fog.End < Environment.Fog.Start || Environment.Fog.End > 100000.0f ||
				!std::isfinite(Environment.Fog.HorizonAngle) || Environment.Fog.HorizonAngle < 1.0f || Environment.Fog.HorizonAngle > 45.0f ||
				!std::isfinite(Environment.EnvironmentRotation) || std::abs(Environment.EnvironmentRotation) > 180.0f ||
				!std::isfinite(Environment.IblIntensity) || Environment.IblIntensity < 0.0f || Environment.IblIntensity > 8.0f ||
				(Environment.ToneMapping != RenderToneMapping::Filmic && Environment.ToneMapping != RenderToneMapping::Reinhard) ||
				std::abs(glm::length(Environment.SunDirection) - 1.0f) > 1e-4f) return false;
			const auto &Shadows = Environment.DirectionalShadows;
			if (Shadows.CascadeCount > 4 || (Shadows.Resolution != 512 && Shadows.Resolution != 1024 && Shadows.Resolution != 2048) ||
				!std::isfinite(Shadows.Distance) || Shadows.Distance < 1 || Shadows.Distance > 4096 ||
				!std::isfinite(Shadows.SplitLambda) || Shadows.SplitLambda < 0 || Shadows.SplitLambda > 1 ||
				!std::isfinite(Shadows.TransitionFraction) || Shadows.TransitionFraction < 0 || Shadows.TransitionFraction > 0.25f ||
				!std::isfinite(Shadows.DepthBias) || Shadows.DepthBias < 0 || Shadows.DepthBias > 0.01f ||
				!std::isfinite(Shadows.NormalBias) || Shadows.NormalBias < 0 || Shadows.NormalBias > 1) return false;
			if (Environment.ReflectionProbes) {
				if (Environment.ReflectionProbes->size() > MaximumRenderReflectionProbes) return false;
				ObjectId Previous;
				for (const auto &Probe : *Environment.ReflectionProbes) {
					if (!IsValidReflectionProbe(Probe) || (Previous.IsValid() && Probe.Object <= Previous)) return false;
					Previous = Probe.Object;
				}
			}
			if (!Environment.Sky) return true;
			if (Environment.Sky->FaceDimension == 0 || Environment.Sky->FaceDimension > 1024) return false;
			for (const auto &Face : Environment.Sky->Faces)
				if (!Face.Texture.IsValid() || Face.ContentRevision == 0) return false;
			return true;
		}
		bool IsValid(const RenderFrameState &Frame) {
			const auto &Camera = Frame.Camera;
			return Frame.ViewportWidth != 0 && Frame.ViewportHeight != 0 && std::isfinite(Frame.DpiScale) &&
				Frame.DpiScale > 0.0f && IsValid(Frame.Environment) &&
				IsFinite(Camera.Position) && IsFinite(Camera.RightDirection) && IsFinite(Camera.UpDirection) &&
				IsFinite(Camera.LookDirection) && std::isfinite(Camera.VerticalFieldOfView) &&
				Camera.VerticalFieldOfView > 0.0f && Camera.VerticalFieldOfView < 180.0f &&
				std::isfinite(Camera.NearPlane) && std::isfinite(Camera.FarPlane) && Camera.NearPlane > 0.0f &&
				Camera.FarPlane > Camera.NearPlane && IsFinite(Camera.ViewMatrix) && IsFinite(Camera.ProjectionMatrix) &&
				IsFinite(Camera.ViewProjectionMatrix);
		}

		bool AreValidLocalLights(const std::vector<RenderLocalLightState> &Lights) {
			if (Lights.size() > MaximumRenderLocalLights) return false;
			ObjectId Previous;
			for (const auto &Light : Lights) {
				const bool ValidCone = Light.Kind == RenderLocalLightKind::Point ?
					Light.InnerConeCosine == 1.0f && Light.OuterConeCosine == 1.0f :
					Light.Kind == RenderLocalLightKind::Spot && Light.OuterConeCosine > 0.0f &&
						Light.InnerConeCosine >= Light.OuterConeCosine && Light.InnerConeCosine <= 1.0f;
				if (!Light.Object.IsValid() || Light.Object <= Previous || !ValidCone || !IsFinite(Light.Position) ||
					glm::any(glm::greaterThan(glm::abs(Light.Position), glm::vec3(MaximumLocalLightCoordinate))) ||
					!IsFinite(Light.Direction) || std::abs(glm::length(Light.Direction) - 1.0f) > 1.0e-4f ||
					!IsUnitColor(Light.Color) || !std::isfinite(Light.Intensity) || Light.Intensity < 0.0f ||
					Light.Intensity > MaximumLocalLightIntensity || !std::isfinite(Light.Range) ||
					Light.Range < MinimumLocalLightRange || Light.Range > MaximumLocalLightRange ||
					Light.ShadowPriority < -1024 || Light.ShadowPriority > 1024) return false;
				Previous = Light.Object;
			}
			return true;
		}

		bool HasExactTextureBytes(
			std::uint32_t Width,
			std::uint32_t Height,
			RenderTextureFormat Format,
			const std::shared_ptr<const std::vector<std::uint8_t>> &Pixels
		) {
			const auto PixelBytes = GetRenderTexturePixelBytes(Format);
			if (Width == 0 || Height == 0 || PixelBytes == 0 || !Pixels) return false;
			const auto Expected = static_cast<std::uint64_t>(Width) * static_cast<std::uint64_t>(Height) * PixelBytes;
			if (Expected > std::numeric_limits<std::size_t>::max() || Pixels->size() != Expected) return false;
			if (Format == RenderTextureFormat::Rgba32Float) {
				for (std::size_t Offset = 0; Offset < Pixels->size(); Offset += 4) {
					std::uint32_t Bits = 0;
					for (unsigned Byte = 0; Byte < 4; ++Byte)
						Bits |= static_cast<std::uint32_t>((*Pixels)[Offset + Byte]) << (Byte * 8);
					const auto Value = std::bit_cast<float>(Bits);
					if (!std::isfinite(Value) || Value < 0.0f) return false;
				}
			}
			return true;
		}

		bool ItemsEqual(const RenderItem &Left, const RenderItem &Right) {
			return Left.Object == Right.Object && Left.Geometry == Right.Geometry &&
				Left.ModelMatrix == Right.ModelMatrix && Left.InverseModelMatrix == Right.InverseModelMatrix &&
				Left.Color == Right.Color && Left.CastShadow == Right.CastShadow;
		}
		bool IsValid(const RenderLogicalBlockGridCoverage &C){
			constexpr std::size_t MaximumSources=131072,MaximumTiles=256;
			if(C.SourceCount>MaximumSources||C.OwnerCount!=std::min(C.SourceCount,C.Owners.size())||
				(C.SourceCount&&!C.World.IsValid())||!std::isfinite(C.MaximumDistance)||C.MaximumDistance<0||C.MaximumDistance>4096||
				C.Required>C.SourceCount*MaximumTiles||C.Held>C.Required||C.Incomplete!=C.Required-C.Held||C.CapacityBlocked>C.Incomplete)return false;
			std::size_t Required{},Held{},Incomplete{},Blocked{};
			for(std::size_t I=0;I<C.OwnerCount;++I){const auto &O=C.Owners[I];
				if(!O.Source.IsValid()||!O.Lifetime||!O.Revision||O.Required>MaximumTiles||O.Held>O.Required||O.Incomplete!=O.Required-O.Held||O.CapacityBlocked>O.Incomplete)return false;
				for(std::size_t J=0;J<I;++J)if(C.Owners[J].Source==O.Source)return false;
				Required+=O.Required;Held+=O.Held;Incomplete+=O.Incomplete;Blocked+=O.CapacityBlocked;
			}
			if(C.SourceCount==C.OwnerCount)return Required==C.Required&&Held==C.Held&&Incomplete==C.Incomplete&&Blocked==C.CapacityBlocked;
			return Required<=C.Required&&Held<=C.Held&&Incomplete<=C.Incomplete&&Blocked<=C.CapacityBlocked;
		}
	}

	RenderProjectionChanges RenderProjection::Apply(const RenderPublication &Publication) {
		const auto ValidationStart = std::chrono::steady_clock::now();
		if (Publication.Id == InvalidRenderPublicationId)
			throw std::invalid_argument("Render projection requires a valid RenderPublication identity");
		if (!Publication.FullResync && Publication.BaseId != LastPublicationId)
			throw std::invalid_argument("Render projection rejects a stale or out-of-order publication");
		if (!Publication.FullResync && Publication.Id <= Publication.BaseId)
			throw std::invalid_argument("Render projection requires publication identities to increase");
		if (Publication.FullResync && (!Publication.Updates.empty() || !Publication.Removes.empty() ||
			!Publication.MeshVertexUpdates.empty() || !Publication.MeshRemoves.empty() ||
			!Publication.AnimationPoseRemoves.empty() || !Publication.TextureUpdates.empty() ||
			!Publication.TextureRemoves.empty()))
			throw std::invalid_argument("A full RenderPublication may contain only complete create state");
		if (!IsValid(Publication.Frame))
			throw std::invalid_argument("Render publication frame state is invalid");
		if(Publication.LogicalBlockGridCoverage&&!IsValid(*Publication.LogicalBlockGridCoverage))throw std::invalid_argument("[Render:LogicalCoverage] Invalid copied coverage counters");
		const auto &LocalLights = Publication.Frame.Environment.LocalLights;
		if (LocalLights && (Publication.FullResync || LocalLights != Frame.Environment.LocalLights) &&
			!AreValidLocalLights(*LocalLights))
			throw std::invalid_argument("Render publication local light list is invalid");
		const auto &PublishedUi = Publication.GetUi();
		const bool HasUiUpdate = Publication.FullResync || Publication.UiChanged || Publication.SharedUi ||
			PublishedUi.ViewportWidth != 0 || PublishedUi.ViewportHeight != 0 || !PublishedUi.Batches.empty();

		TouchedObjectScratch.clear();
		TouchedObjectScratch.reserve(Publication.Creates.size() + Publication.Updates.size() + Publication.Removes.size());
		for (const auto &Remove : Publication.Removes) {
			if (!Remove.Object.IsValid())
				throw std::invalid_argument("Render publication contains an invalid object removal");
			TouchedObjectScratch.push_back(Remove.Object);
		}
		for (const auto &Create : Publication.Creates) {
			if (Create.LogicalInstance || !IsValid(Create.Item) || !IsValid(Create.Material) || !AreValid(Create.Primitives) || !AreValidGeometryVariants(Create.GeometryVariants) ||
				(Create.Mesh && !Create.Mesh->IsValid()))
				throw std::invalid_argument("Render publication contains an invalid object creation");
			TouchedObjectScratch.push_back(Create.Item.Object);
		}
		for (const auto &Update : Publication.Updates) {
			constexpr auto ValidUpdateDomains = static_cast<std::uint32_t>(RenderUpdateDomain::Transform) |
				static_cast<std::uint32_t>(RenderUpdateDomain::Material) |
				static_cast<std::uint32_t>(RenderUpdateDomain::Visibility) |
				static_cast<std::uint32_t>(RenderUpdateDomain::Geometry) |
				static_cast<std::uint32_t>(RenderUpdateDomain::DeformableVertices) |
				static_cast<std::uint32_t>(RenderUpdateDomain::Hierarchy) |
				static_cast<std::uint32_t>(RenderUpdateDomain::Environment) |
				static_cast<std::uint32_t>(RenderUpdateDomain::AnimationPose);
			if (!Update.Object.IsValid() || Update.Item.Object != Update.Object || !IsValid(Update.Item) ||
				!IsValid(Update.Material) || !AreValid(Update.Primitives) || !AreValidGeometryVariants(Update.GeometryVariants) || (Update.Mesh && !Update.Mesh->IsValid()) ||
				Update.Domains == RenderUpdateDomain::None ||
				(static_cast<std::uint32_t>(Update.Domains) & ~ValidUpdateDomains) != 0)
				throw std::invalid_argument("Render publication contains an invalid object update");
			TouchedObjectScratch.push_back(Update.Object);
		}
		if (!std::ranges::is_sorted(TouchedObjectScratch)) std::ranges::sort(TouchedObjectScratch);
		if (std::ranges::adjacent_find(TouchedObjectScratch) != TouchedObjectScratch.end())
			throw std::invalid_argument("Render publication contains duplicate object operations");

		ResourceOperations<RenderMeshIdentity, RenderMeshIdentityHash> MeshChanges(
			Publication.MeshCreates.size() + Publication.MeshVertexUpdates.size() + Publication.MeshRemoves.size());
		for (const auto &Remove : Publication.MeshRemoves)
			if (!Remove.Mesh.IsValid() || !MeshChanges.Record(Remove.Mesh, ResourceOperation::Remove))
				throw std::invalid_argument("Render publication contains an invalid or duplicate mesh operation");
		for (const auto &Create : Publication.MeshCreates) {
			if (!Create.Mesh.IsValid() || Create.TopologyRevision == 0 || Create.VertexRevision == 0 ||
				!Create.Vertices || !Create.HasIndexData() || Create.Vertices->empty() || !Create.GetIndexCount() ||
				Create.GetIndexCount() % 3 ||
				!IsValid(Create.Bounds) || !MeshChanges.Record(Create.Mesh, ResourceOperation::Create))
				throw std::invalid_argument("Render publication mesh creation is invalid");
			for (const auto &Vertex : *Create.Vertices) if (!IsValid(Vertex))
				throw std::invalid_argument("Render publication rejects non-finite mesh vertices");
			if (!Create.AreIndicesInRange(Create.Vertices->size()))
				throw std::invalid_argument("Render publication rejects out-of-range mesh indices");
			if (!IsTerrainBlendValid(Create, [](const auto &Material) { return IsValid(Material); }))
				throw std::invalid_argument("[Render:TerrainBlend] Invalid typed immutable mesh payload");
			if (Create.SkinInfluences) {
				if (!Create.Skeleton.IsValid() || Create.SkeletonJointCount == 0 ||
					Create.SkeletonJointCount > MaximumRenderSkinPaletteEntries ||
					Create.SkinInfluences->size() != Create.Vertices->size())
					throw std::invalid_argument("Render publication skin influence count differs from vertices");
				for (const auto &Influence : *Create.SkinInfluences) {
					float Sum = 0.0f;
					for (std::size_t Index = 0; Index < 4; ++Index) {
						if (Influence.Joints[Index] >= Create.SkeletonJointCount ||
							!std::isfinite(Influence.Weights[Index]) ||
							Influence.Weights[Index] < 0.0f)
							throw std::invalid_argument("Render publication rejects malformed skin weights");
						Sum += Influence.Weights[Index];
					}
					if (std::abs(Sum - 1.0f) > 1.0e-4f)
						throw std::invalid_argument("Render publication rejects non-normalized skin weights");
				}
			} else if (Create.Skeleton.IsValid() || Create.SkeletonJointCount != 0) {
				throw std::invalid_argument("Render publication rejects skeleton metadata without skin influences");
			}
		}
		for (const auto &Update : Publication.MeshVertexUpdates) {
			if (const auto Existing = Meshes.find(Update.Mesh); Existing != Meshes.end() && Existing->second.TerrainBlend)
				throw std::invalid_argument("[Render:TerrainBlend] Derived tuples require complete immutable mesh replacement");
			if (!Update.Mesh.IsValid() || Update.VertexRevision == 0 || !Update.Vertices || Update.Vertices->empty() ||
				!IsValid(Update.Bounds) || !MeshChanges.Record(Update.Mesh, ResourceOperation::Update))
				throw std::invalid_argument("Render publication mesh update is invalid");
			for (const auto &Vertex : *Update.Vertices) if (!IsValid(Vertex))
				throw std::invalid_argument("Render publication rejects non-finite deformable vertices");
		}

		ResourceOperations<RenderTextureIdentity, RenderTextureIdentityHash> TextureChanges(
			Publication.TextureCreates.size() + Publication.TextureUpdates.size() + Publication.TextureRemoves.size());
		for (const auto &Remove : Publication.TextureRemoves)
			if (!Remove.Texture.IsValid() || !TextureChanges.Record(Remove.Texture, ResourceOperation::Remove))
				throw std::invalid_argument("Render publication contains an invalid or duplicate texture operation");
		for (const auto &Create : Publication.TextureCreates) {
			if (!Create.Texture.IsValid() || Create.Revision == 0 ||
				!HasExactTextureBytes(Create.Width, Create.Height, Create.Format, Create.Pixels) ||
				!TextureChanges.Record(Create.Texture, ResourceOperation::Create))
				throw std::invalid_argument("Render publication texture creation is invalid");
		}
		for (const auto &Update : Publication.TextureUpdates) {
			RenderTextureFormat Format = RenderTextureFormat::Rgba8Unorm;
			if (const auto Existing = Textures.find(Update.Texture); Existing != Textures.end()) Format = Existing->second.Format;
			else if (const auto Created = std::ranges::find_if(Publication.TextureCreates, [&](const auto &Create) {
				return Create.Texture == Update.Texture;
			}); Created != Publication.TextureCreates.end()) Format = Created->Format;
			if (!Update.Texture.IsValid() || Update.Revision == 0 ||
				!HasExactTextureBytes(Update.Width, Update.Height, Format, Update.Pixels) ||
				!TextureChanges.Record(Update.Texture, ResourceOperation::Update))
				throw std::invalid_argument("Render publication texture update is invalid");
		}

		const auto TextureExistsAfterPublication = [&](const RenderTextureIdentity &Texture) {
			const auto Change = TextureChanges.Get(Texture);
			return Change == ResourceOperation::Create ||
				(!Publication.FullResync && Change != ResourceOperation::Remove && Textures.contains(Texture));
		};
		const auto TextureMatchesSkyFace = [&](const RenderSkyFaceState &Face, std::uint32_t Dimension) {
			for (const auto &Create : Publication.TextureCreates)
				if (Create.Texture == Face.Texture)
					return Create.Revision == Face.ContentRevision && Create.Width == Dimension && Create.Height == Dimension;
			if (Publication.FullResync || TextureChanges.Get(Face.Texture) == ResourceOperation::Remove) return false;
			const auto Existing = Textures.find(Face.Texture);
			if (Existing == Textures.end() || Existing->second.Width != Dimension || Existing->second.Height != Dimension)
				return false;
			for (const auto &Update : Publication.TextureUpdates)
				if (Update.Texture == Face.Texture) return Update.Revision == Face.ContentRevision;
			return Existing->second.Revision == Face.ContentRevision;
		};
		if (Publication.Frame.Environment.Sky)
			for (const auto &Face : Publication.Frame.Environment.Sky->Faces)
				if (!TextureMatchesSkyFace(Face, Publication.Frame.Environment.Sky->FaceDimension))
					throw std::invalid_argument("Render publication Sky references an unavailable or incoherent texture");
		if (Publication.Frame.Environment.ReflectionProbes)
			for (const auto &Probe : *Publication.Frame.Environment.ReflectionProbes)
				for (const auto &Face : Probe.Source.Faces)
					if (!TextureMatchesSkyFace(Face, Probe.Source.FaceDimension))
						throw std::invalid_argument("Render publication probe references an unavailable or incoherent texture");
		const auto MaterialTexturesExist = [&](const RenderMaterialState &Material) {
			return (!Material.BaseColorTexture || TextureExistsAfterPublication(*Material.BaseColorTexture)) &&
				(!Material.NormalTexture || TextureExistsAfterPublication(*Material.NormalTexture)) &&
				(!Material.MetallicRoughnessTexture || TextureExistsAfterPublication(*Material.MetallicRoughnessTexture)) &&
				(!Material.EmissiveTexture || TextureExistsAfterPublication(*Material.EmissiveTexture)) &&
				(!Material.OcclusionTexture || TextureExistsAfterPublication(*Material.OcclusionTexture));
		};
		const auto ObjectTexturesExist = [&](const auto &Object) {
			if (!MaterialTexturesExist(Object.Material)) return false;
			if (Object.GeometryVariants) for (const auto &Variant:*Object.GeometryVariants)
				if (Variant.Primitives && !std::ranges::all_of(*Variant.Primitives,[&](const auto &Primitive) {
					return MaterialTexturesExist(Primitive.Material);
				})) return false;
			return !Object.Primitives || std::ranges::all_of(*Object.Primitives, [&](const auto &Primitive) {
				return MaterialTexturesExist(Primitive.Material);
			});
		};
		const auto BlendTexturesExist = [&](const RenderTerrainBlend &Blend) {
			return std::ranges::all_of(Blend.Palette->Layers, [&](const auto &Layer) { return MaterialTexturesExist(Layer.Material); });
		};
		for (const auto &Create : Publication.MeshCreates) if (Create.TerrainBlend && !BlendTexturesExist(*Create.TerrainBlend))
			throw std::invalid_argument("[Render:TerrainBlend] Palette references an unavailable texture");
		if (!Publication.FullResync && !Publication.TextureRemoves.empty())
			for (const auto &[Identity, Mesh] : Meshes)
				if (Mesh.TerrainBlend && MeshChanges.Get(Identity) != ResourceOperation::Remove &&
					!BlendTexturesExist(*Mesh.TerrainBlend))
					throw std::invalid_argument("[Render:TerrainBlend] Removal invalidates a retained palette");
		for (const auto &Create : Publication.Creates) if (!ObjectTexturesExist(Create))
			throw std::invalid_argument("Render publication material references a texture without residency");
		for (const auto &Update : Publication.Updates) if (!ObjectTexturesExist(Update))
			throw std::invalid_argument("Render publication material references a texture without residency");
		if (Publication.TerrainDraws) for (const auto &Draw : *Publication.TerrainDraws) if (!ObjectTexturesExist(Draw))
			throw std::invalid_argument("Terrain draw references a texture without residency");
		if (!Publication.FullResync && !Publication.TerrainDraws && !Publication.TextureRemoves.empty())
			for (const auto &Draw : Terrain) if (!ObjectTexturesExist(Draw))
				throw std::invalid_argument("Render publication removes a retained Terrain texture");
		if (Publication.BlockGridDraws) for (const auto &Draw : *Publication.BlockGridDraws) if (!ObjectTexturesExist(Draw))
			throw std::invalid_argument("BlockGrid page references a texture without residency");
		if (!Publication.FullResync && !Publication.BlockGridDraws && !Publication.TextureRemoves.empty())
			for (const auto &Draw : GridPages) if (!ObjectTexturesExist(Draw))
				throw std::invalid_argument("Render publication removes a retained BlockGrid page texture");
		if (!Publication.FullResync && !Publication.TextureRemoves.empty()) {
			if (!HasUiUpdate && Ui) for (const auto &Batch : Ui->Batches)
				if (Batch.Texture && !TextureExistsAfterPublication(*Batch.Texture))
					throw std::invalid_argument("Render publication removes a texture that remains referenced by retained UI");
			for (const auto &[Object, Existing] : Entries) {
				if (std::ranges::binary_search(TouchedObjectScratch, Object)) continue;
				if (!ObjectTexturesExist(Existing))
					throw std::invalid_argument("Render publication removes a texture that remains referenced by a material");
			}
		}

		if (HasUiUpdate && (PublishedUi.ViewportWidth != 0 || PublishedUi.ViewportHeight != 0 ||
			!PublishedUi.Batches.empty())) {
			if (PublishedUi.ViewportWidth != Publication.Frame.ViewportWidth ||
				PublishedUi.ViewportHeight != Publication.Frame.ViewportHeight ||
				!std::isfinite(PublishedUi.DpiScale) || PublishedUi.DpiScale <= 0.0f)
				throw std::invalid_argument("Render publication UI frame does not match frame state");
			for (const auto &Batch : PublishedUi.Batches) {
				if ((Batch.Texture && (Batch.Viewport.IsValid() || !Batch.Texture->IsValid() ||
					!TextureExistsAfterPublication(*Batch.Texture))) ||
					!std::isfinite(Batch.Opacity) ||
					Batch.Opacity < 0.0f || Batch.Opacity > 1.0f)
					throw std::invalid_argument("Render publication UI batch state is invalid");
				if (Batch.Clip && (!std::isfinite(Batch.Clip->X) || !std::isfinite(Batch.Clip->Y) ||
					!std::isfinite(Batch.Clip->Width) || !std::isfinite(Batch.Clip->Height) ||
					Batch.Clip->Width < 0.0f || Batch.Clip->Height < 0.0f))
					throw std::invalid_argument("Render publication UI clip is invalid");
				for (const auto &Vertex : Batch.Vertices)
					if (!IsFinite(Vertex.Position) || !IsFinite(Vertex.TextureCoordinate) || !IsFinite(Vertex.Color))
						throw std::invalid_argument("Render publication rejects non-finite UI vertices");
				for (const auto Index : Batch.Indices) if (Index >= Batch.Vertices.size())
					throw std::invalid_argument("Render publication rejects out-of-range UI indices");
			}
		}
		if (Publication.Viewports) {
			if (Publication.Viewports->size() > MaximumRenderViewports)
				throw std::length_error("Render publication exceeds its viewport scene bound");
			std::array<ObjectId, MaximumRenderViewports> Seen;
			std::size_t Count = 0;
			for (const auto &Scene : *Publication.Viewports) {
				if (!Scene || !Scene->Viewport.IsValid() || Scene->Width > MaximumRenderViewportDimension ||
					Scene->Height > MaximumRenderViewportDimension || Scene->Objects.size() > MaximumRenderViewportObjects ||
					!IsValid(RenderFrameState{Scene->Width, Scene->Height, 1.0f, Scene->Camera}) ||
					std::find(Seen.begin(), Seen.begin() + Count, Scene->Viewport) != Seen.begin() + Count)
					throw std::invalid_argument("Render publication contains an invalid viewport scene");
				Seen[Count++] = Scene->Viewport;
				std::size_t Primitives = 0;
				std::size_t MeshIndices = 0;
				std::size_t Rigs = 0;
				if (Scene->Geometry) {
					const auto &Geometry = *Scene->Geometry;
					if (!Scene->World.IsValid() || Geometry.Meshes.size() > MaximumRenderViewportPrimitives ||
						(Geometry.Terrain && Geometry.Terrain->size() > MaximumRenderViewportPrimitives) ||
						(Geometry.BlockGridPages && Geometry.BlockGridPages->size() > MaximumRenderViewportPrimitives))
						throw std::length_error("Render publication exceeds the domain viewport geometry bound");
					Primitives = Geometry.Terrain ? Geometry.Terrain->size() : 0;
					Primitives += Geometry.BlockGridPages ? Geometry.BlockGridPages->size() : 0;
					if (Primitives > MaximumRenderViewportPrimitives) throw std::length_error("Viewport generated geometry exceeds the primitive bound");
					std::size_t Bytes = 0;
					RenderMeshIdentity PreviousMesh{};
					for (const auto &Mesh : Geometry.Meshes) {
						if (!Mesh.Mesh.IsValid() || Mesh.Mesh <= PreviousMesh || !Mesh.Vertices || !Mesh.HasIndexData() ||
							!Mesh.GetIndexCount() || Mesh.GetIndexCount() % 3 || !Mesh.AreIndicesInRange(Mesh.Vertices->size()) ||
							Mesh.GetIndexCount() > MaximumRenderViewportMeshIndices - MeshIndices ||
							Mesh.Vertices->size() > (MaximumRenderViewportGeometryBytes - Bytes) / sizeof(RenderVertex))
							throw std::invalid_argument("Render publication contains invalid domain mesh geometry");
						PreviousMesh = Mesh.Mesh;
						MeshIndices += Mesh.GetIndexCount(); Bytes += Mesh.Vertices->size() * sizeof(RenderVertex);
						if (Mesh.GetIndexBytes() > MaximumRenderViewportGeometryBytes - Bytes)
							throw std::length_error("Render publication exceeds the domain viewport mesh byte bound");
						Bytes += Mesh.GetIndexBytes();
						if (!IsTerrainBlendValid(Mesh, [&](const auto &Material) { return IsValid(Material) && MaterialTexturesExist(Material); }))
							throw std::invalid_argument("[Render:TerrainBlend] Invalid domain viewport palette payload");
						if (Mesh.TerrainBlend) {
							const auto Extra = (Mesh.TerrainBlend->MaterialField ? Mesh.TerrainBlend->MaterialField->size() : 0) + sizeof(RenderTerrainBlend) + Mesh.TerrainBlend->Ranges.size() * sizeof(RenderTerrainBlendRange) +
								sizeof(RenderTerrainBlendPalette) + Mesh.TerrainBlend->Palette->Layers.size() * sizeof(RenderTerrainBlendLayer);
							if (Extra > MaximumRenderViewportGeometryBytes - Bytes)
								throw std::length_error("[Render:TerrainBlend] Domain viewport palette byte limit");
							Bytes += Extra;
						}
					}
				}
				ObjectId Previous;
				for (const auto &Object : Scene->Objects) {
					const auto &Visual = Object.Visual;
					const bool Generated = Visual.Mesh && Scene->Geometry &&
						std::ranges::binary_search(Scene->Geometry->Meshes, *Visual.Mesh, {}, &RenderMeshCreate::Mesh);
					Primitives += Visual.Primitives ? Visual.Primitives->size() : 1;
					if (Primitives > MaximumRenderViewportPrimitives || !IsValid(Visual.Item) ||
						Visual.Item.Object <= Previous || !IsValid(Visual.Material) || !AreValid(Visual.Primitives) || Visual.GeometryVariants ||
						(!Generated && (bool(Visual.Primitives) != bool(Visual.Mesh))))
						throw std::invalid_argument("Render publication contains invalid viewport geometry");
					Previous = Visual.Item.Object;
					if (Visual.Primitives && !Generated) for (const auto &Range : *Visual.Primitives) {
						MeshIndices += Range.IndexCount;
						if (MeshIndices > MaximumRenderViewportMeshIndices)
							throw std::length_error("Render publication exceeds the viewport index bound");
					}
					if (Object.Pose) {
						const auto &Pose = *Object.Pose;
						if (++Rigs > MaximumRenderViewportRigs || Pose.Object != Visual.Item.Object ||
							!Visual.Mesh || *Visual.Mesh != Pose.SourceMesh || Pose.PoseRevision == 0 ||
							!Pose.Palette.Skeleton.IsValid() || !Pose.Palette.Entries || Pose.Palette.Entries->empty() ||
							Pose.Palette.Entries->size() > MaximumRenderSkinPaletteEntries ||
							Pose.PosedMesh.IsValid() || Pose.Mode != RenderAnimationSkinningMode::GpuPalette ||
							!std::ranges::all_of(*Pose.Palette.Entries, [](const auto &Entry) {
								return IsFinite(Entry.PositionMatrix) && IsFinite(Entry.NormalMatrix);
							}))
							throw std::invalid_argument("Render publication contains an invalid viewport animation pose");
					}
				}
			}
		}

		const auto MeshExistsAfterPublication = [&](const RenderMeshIdentity &Mesh) {
			const auto Change = MeshChanges.Get(Mesh);
			return Change == ResourceOperation::Create ||
				(!Publication.FullResync && Change != ResourceOperation::Remove && Meshes.contains(Mesh));
		};
		const auto MeshIndexCountAfterPublication = [&](const RenderMeshIdentity &Mesh) -> std::optional<std::size_t> {
			for (const auto &Create : Publication.MeshCreates) if (Create.Mesh == Mesh) return Create.GetIndexCount();
			if (!Publication.FullResync) if (const auto Existing = Meshes.find(Mesh); Existing != Meshes.end() &&
				MeshChanges.Get(Mesh) != ResourceOperation::Remove) return Existing->second.IndexCount;
			return std::nullopt;
		};
		const auto PrimitiveRangesFit = [&](const auto &Object) {
			if (!Object.Primitives) return true;
			if (!Object.Mesh) return false;
			const auto Count = MeshIndexCountAfterPublication(*Object.Mesh);
			return Count && std::ranges::all_of(*Object.Primitives, [&](const auto &Primitive) {
				return Primitive.FirstIndex <= *Count && Primitive.IndexCount <= *Count - Primitive.FirstIndex;
			});
		};
		const auto GeometryVariantsFit = [&](const auto &Object) {
			if (!Object.GeometryVariants) return true;
			if (!Object.Mesh || !AreValidGeometryVariants(Object.GeometryVariants)) return false;
			for (const auto &Create:Publication.MeshCreates) if (Create.Mesh==*Object.Mesh && Create.SkinInfluences) return false;
			if (!Publication.FullResync) if (const auto Fine=Meshes.find(*Object.Mesh);Fine!=Meshes.end() && Fine->second.SkinInfluences) return false;
			for (const auto &Variant:*Object.GeometryVariants) {
				if (Variant.Mesh==*Object.Mesh || Variant.Mesh.Domain!=Object.Mesh->Domain || !MeshExistsAfterPublication(Variant.Mesh)) return false;
				if (std::ranges::count(*Object.GeometryVariants,Variant.Mesh,&RenderGeometryVariant::Mesh)!=1) return false;
				std::uint64_t Topology=0,Vertex=0;
				bool Skinned=false;
				for (const auto &Create:Publication.MeshCreates) if (Create.Mesh==Variant.Mesh) {
					Topology=Create.TopologyRevision; Vertex=Create.VertexRevision; Skinned=bool(Create.SkinInfluences); break;
				}
				if (!Topology && !Publication.FullResync) if (const auto Existing=Meshes.find(Variant.Mesh);Existing!=Meshes.end()) {
					Topology=Existing->second.TopologyRevision; Vertex=Existing->second.VertexRevision; Skinned=bool(Existing->second.SkinInfluences);
				}
				for (const auto &Update:Publication.MeshVertexUpdates) if (Update.Mesh==Variant.Mesh) Vertex=Update.VertexRevision;
				if (Topology!=Variant.TopologyRevision || Vertex!=Variant.VertexRevision || Skinned) return false;
				const auto Count=MeshIndexCountAfterPublication(Variant.Mesh);
				if (!Count || (Variant.Primitives && !std::ranges::all_of(*Variant.Primitives,[&](const auto &Range) {
					return Range.FirstIndex<=*Count && Range.IndexCount<=*Count-Range.FirstIndex &&
						(Object.Mesh->Domain!=RenderMeshDomain::Terrain || Range.Material.OpacityMode!=RenderOpacityMode::Transparent);
				}))) return false;
			}
			return true;
		};
		std::vector<RenderProjectedObject> PreparedTerrain;
		if (Publication.TerrainDraws) {
			if (Publication.TerrainDraws->size() > MaximumRenderTerrainChunks)
				throw std::invalid_argument("Render publication exceeds the terrain projection limit");
			PreparedTerrain.reserve(Publication.TerrainDraws->size());
			RenderMeshIdentity Previous{};
			ObjectId Owner{};
			for (const auto &Draw : *Publication.TerrainDraws) {
				if (!Draw.Mesh || Draw.Mesh->Domain != RenderMeshDomain::Terrain || !Draw.Mesh->IsValid() ||
					*Draw.Mesh <= Previous || !IsValid(Draw.Item) || !IsValid(Draw.Material) ||
					!AreValid(Draw.Primitives) || !PrimitiveRangesFit(Draw) || !GeometryVariantsFit(Draw) || !MeshExistsAfterPublication(*Draw.Mesh) ||
					Draw.LogicalInstance || (Owner.IsValid() && Owner != Draw.Item.Object))
					throw std::invalid_argument("Render publication contains an invalid terrain chunk");
				if (Draw.Material.OpacityMode == RenderOpacityMode::Transparent ||
					(Draw.Primitives && std::ranges::any_of(*Draw.Primitives, [](const auto &Primitive) {
						return Primitive.Material.OpacityMode == RenderOpacityMode::Transparent;
					})))
					throw std::invalid_argument("Terrain render bindings require opaque or masked materials");
				Owner = Draw.Item.Object;
				Previous = *Draw.Mesh;
				PreparedTerrain.push_back({Draw.Item, Draw.Mesh, Draw.Material, Draw.Visible, Draw.Primitives, Draw.GeometryVariants});
			}
		} else if (!Publication.FullResync && !Publication.MeshRemoves.empty()) {
			for (const auto &Draw : Terrain)
				if (!MeshExistsAfterPublication(*Draw.Mesh) || !GeometryVariantsFit(Draw))
					throw std::invalid_argument("Render publication removes a bound terrain mesh");
		}
		std::vector<RenderProjectedObject> PreparedGridPages;
		if (Publication.BlockGridDraws) {
			if (Publication.BlockGridDraws->size() > MaximumRenderBlockGridPages+MaximumRenderLogicalBlockGridInstances)
				throw std::length_error("Render publication exceeds the BlockGrid page limit");
			RenderMeshIdentity Previous{};
			std::uint64_t PreviousLogical{};std::size_t PhysicalCount{},LogicalCount{};
			for (const auto &Draw : *Publication.BlockGridDraws) {
				if (!Draw.Mesh || Draw.Mesh->Domain != RenderMeshDomain::BlockGrid || !Draw.Mesh->IsValid() ||
					!IsValid(Draw.Item) || !IsValid(Draw.Material) ||
					!AreValid(Draw.Primitives) || !PrimitiveRangesFit(Draw) || !GeometryVariantsFit(Draw) || !MeshExistsAfterPublication(*Draw.Mesh))
					throw std::invalid_argument("Render publication contains an invalid BlockGrid page");
				if(Draw.LogicalInstance){
					if(Draw.LogicalInstance<=PreviousLogical||++LogicalCount>MaximumRenderLogicalBlockGridInstances||Draw.GeometryVariants)
						throw std::invalid_argument("Render publication contains an invalid logical BlockGrid instance");
					PreviousLogical=Draw.LogicalInstance;
				}else{
					if(PreviousLogical||*Draw.Mesh<=Previous||++PhysicalCount>MaximumRenderBlockGridPages)
						throw std::invalid_argument("Render publication contains an invalid BlockGrid page order");
					Previous=*Draw.Mesh;
				}
				PreparedGridPages.push_back({Draw.Item, Draw.Mesh, Draw.Material, Draw.Visible, Draw.Primitives, Draw.GeometryVariants,Draw.LogicalInstance});
			}
		} else if (!Publication.FullResync) {
			for (const auto &Draw : GridPages) if (!MeshExistsAfterPublication(*Draw.Mesh) || !GeometryVariantsFit(Draw))
				throw std::invalid_argument("Render publication removes a bound BlockGrid page");
		}
		const auto ObjectMeshAfterPublication = [&](ObjectId Object) -> std::optional<RenderMeshIdentity> {
			for (const auto &Create : Publication.Creates)
				if (Create.Item.Object == Object) return Create.Mesh;
			for (const auto &Update : Publication.Updates)
				if (Update.Object == Object) return Update.Mesh;
			for (const auto &Remove : Publication.Removes)
				if (Remove.Object == Object) return std::nullopt;
			if (!Publication.FullResync) {
				const auto Existing = Entries.find(Object);
				if (Existing != Entries.end()) return Existing->second.Mesh;
			}
			return std::nullopt;
		};
		const auto SkeletonAfterPublication = [&](RenderMeshIdentity Mesh) -> std::optional<RenderSkeletonIdentity> {
			for (const auto &Create : Publication.MeshCreates)
				if (Create.Mesh == Mesh && Create.SkinInfluences) return Create.Skeleton;
			if (!Publication.FullResync) if (const auto Existing = Meshes.find(Mesh);
				Existing != Meshes.end() && Existing->second.SkinInfluences) return Existing->second.Skeleton;
			return std::nullopt;
		};
		const auto SkeletonJointCountAfterPublication = [&](RenderMeshIdentity Mesh) -> std::uint32_t {
			for (const auto &Create : Publication.MeshCreates)
				if (Create.Mesh == Mesh) return Create.SkeletonJointCount;
			if (!Publication.FullResync) if (const auto Existing = Meshes.find(Mesh); Existing != Meshes.end())
				return Existing->second.SkeletonJointCount;
			return 0;
		};
		TouchedPoseScratch.clear();
		TouchedPoseScratch.reserve(Publication.AnimationPoseUpdates.size() + Publication.AnimationPoseRemoves.size());
		for (const auto &Remove : Publication.AnimationPoseRemoves) {
			if (!Remove.Object.IsValid() ||
				(!Publication.FullResync && !AnimationPoses.contains(Remove.Object)))
				throw std::invalid_argument("Render publication contains an invalid or stale animation pose removal");
			TouchedPoseScratch.push_back(Remove.Object);
		}
		for (const auto &Update : Publication.AnimationPoseUpdates) {
			const auto SourceSkeleton = SkeletonAfterPublication(Update.SourceMesh);
			const auto SourceJointCount = SkeletonJointCountAfterPublication(Update.SourceMesh);
			if (!Update.Object.IsValid() || !Update.SourceMesh.IsValid() || Update.PoseRevision == 0 ||
				!Update.Palette.Skeleton.IsValid() || !Update.Palette.Entries || Update.Palette.Entries->empty() ||
				Update.Palette.Entries->size() > MaximumRenderSkinPaletteEntries ||
				!MeshExistsAfterPublication(Update.SourceMesh) ||
				!SourceSkeleton || *SourceSkeleton != Update.Palette.Skeleton ||
				SourceJointCount != Update.Palette.Entries->size())
				throw std::invalid_argument("Render publication animation pose update is invalid or incoherent");
			TouchedPoseScratch.push_back(Update.Object);
			if (Update.Mode == RenderAnimationSkinningMode::GpuPalette) {
				if (Update.PosedMesh.IsValid() ||
					ObjectMeshAfterPublication(Update.Object) != std::optional(Update.SourceMesh))
					throw std::invalid_argument("Render publication GPU pose must retain the source mesh binding");
			} else if (!Update.PosedMesh.IsValid() || Update.SourceMesh == Update.PosedMesh ||
				!MeshExistsAfterPublication(Update.PosedMesh) ||
				ObjectMeshAfterPublication(Update.Object) != std::optional(Update.PosedMesh)) {
				throw std::invalid_argument("Render publication CPU fallback pose must bind its posed mesh");
			}
			for (const auto &Entry : *Update.Palette.Entries)
				if (!IsFinite(Entry.PositionMatrix) || !IsFinite(Entry.NormalMatrix))
					throw std::invalid_argument("Render publication rejects a non-finite animation pose palette");
			// Source influences were validated against SkeletonJointCount at mesh
			// creation, and the palette count is required to match that exact count.
			// Re-walking shared source vertices here would multiply validation cost by
			// the number of rigs without strengthening the shader bounds guarantee.
			if (!Publication.FullResync) if (const auto Existing = AnimationPoses.find(Update.Object);
				Existing != AnimationPoses.end() && Update.PoseRevision <= Existing->second.PoseRevision)
				throw std::invalid_argument("Render publication rejects a stale animation pose update");
		}
		std::ranges::sort(TouchedPoseScratch);
		if (std::ranges::adjacent_find(TouchedPoseScratch) != TouchedPoseScratch.end())
			throw std::invalid_argument("Render publication contains duplicate animation pose operations");
		for (const auto &Create : Publication.Creates)
			if ((Create.Mesh && !MeshExistsAfterPublication(*Create.Mesh)) || !PrimitiveRangesFit(Create) || !GeometryVariantsFit(Create))
				throw std::invalid_argument("Render publication object creation references a missing mesh");
		for (const auto &Update : Publication.Updates)
			if ((Update.Mesh && !MeshExistsAfterPublication(*Update.Mesh)) || !PrimitiveRangesFit(Update) || !GeometryVariantsFit(Update))
				throw std::invalid_argument("Render publication object update references a missing mesh");

		if (!Publication.FullResync && (!Publication.MeshRemoves.empty() || !Publication.MeshVertexUpdates.empty())) {
			for (const auto &[Object, Existing] : Entries) {
				if (!Existing.Mesh || std::ranges::binary_search(TouchedObjectScratch, Object)) continue;
				if (!MeshExistsAfterPublication(*Existing.Mesh) || !GeometryVariantsFit(Existing))
					throw std::invalid_argument("Render publication removes a mesh that remains referenced");
			}
			for (const auto &[Object, Pose] : AnimationPoses) {
				if (std::ranges::binary_search(TouchedPoseScratch, Object)) continue;
				if (!MeshExistsAfterPublication(Pose.SourceMesh) ||
					(Pose.Mode == RenderAnimationSkinningMode::CpuFallback &&
						!MeshExistsAfterPublication(Pose.PosedMesh)))
					throw std::invalid_argument("Render publication removes a mesh that remains referenced by an animation pose");
			}
		}

		UpdatedEntryScratch.clear();
		if (!Publication.FullResync) {
			for (const auto &Remove : Publication.Removes) if (!Entries.contains(Remove.Object))
				throw std::invalid_argument("Render publication rejects a stale object removal");
			for (const auto &Create : Publication.Creates) if (Entries.contains(Create.Item.Object))
				throw std::invalid_argument("Render publication rejects a duplicate object creation");
			UpdatedEntryScratch.reserve(Publication.Updates.size());
			for (const auto &Update : Publication.Updates) {
				const auto Existing = Entries.find(Update.Object);
				if (Existing == Entries.end())
					throw std::invalid_argument("Render publication rejects a stale object update");
				UpdatedEntryScratch.push_back(&Existing->second);
			}
			for (const auto &Remove : Publication.MeshRemoves) if (!Meshes.contains(Remove.Mesh))
				throw std::invalid_argument("Render publication rejects a stale mesh removal");
			for (const auto &Create : Publication.MeshCreates) if (Meshes.contains(Create.Mesh))
				throw std::invalid_argument("Render publication rejects a duplicate mesh creation");
			for (const auto &Update : Publication.MeshVertexUpdates) {
				auto Existing = Meshes.find(Update.Mesh);
				if (Existing == Meshes.end() || Update.VertexRevision <= Existing->second.VertexRevision ||
					static_cast<std::size_t>(Update.FirstVertex) > Existing->second.VertexCount ||
					Update.Vertices->size() > Existing->second.VertexCount - Update.FirstVertex)
					throw std::invalid_argument("Render publication rejects a stale or out-of-range mesh update");
			}
			for (const auto &Remove : Publication.TextureRemoves) if (!Textures.contains(Remove.Texture))
				throw std::invalid_argument("Render publication rejects a stale texture removal");
			for (const auto &Create : Publication.TextureCreates) if (Textures.contains(Create.Texture))
				throw std::invalid_argument("Render publication rejects a duplicate texture creation");
			for (const auto &Update : Publication.TextureUpdates) {
				const auto Existing = Textures.find(Update.Texture);
				if (Existing == Textures.end() || Update.Revision <= Existing->second.Revision ||
					Update.X > Existing->second.Width || Update.Y > Existing->second.Height ||
					Update.Width > Existing->second.Width - Update.X ||
					Update.Height > Existing->second.Height - Update.Y)
					throw std::invalid_argument("Render publication rejects a stale or out-of-range texture update");
			}
		}

		bool MeshBindingChanged = false;
		if (CompactTraversalValid) for (std::size_t Index = 0; Index < Publication.Updates.size(); ++Index)
			if (UpdatedEntryScratch[Index]->Mesh != Publication.Updates[Index].Mesh) {
				MeshBindingChanged = true;
				break;
			}
		const bool InvalidateCompactTraversal = CompactTraversalValid && (MeshBindingChanged ||
			Publication.FullResync || !Publication.Creates.empty() ||
			!Publication.Removes.empty() || !Publication.MeshCreates.empty() || !Publication.MeshRemoves.empty() ||
			!Publication.AnimationPoseRemoves.empty() || std::ranges::any_of(Publication.AnimationPoseUpdates,
				[&](const RenderAnimationPoseUpdate &Update) { return !AnimationPoses.contains(Update.Object); }));
		const bool InvalidateSceneEnvelope = Publication.FullResync || Publication.TerrainDraws || Publication.BlockGridDraws || !Publication.Creates.empty() ||
			!Publication.Updates.empty() || !Publication.Removes.empty() || !Publication.MeshCreates.empty() ||
			!Publication.MeshVertexUpdates.empty() || !Publication.MeshRemoves.empty() ||
			!Publication.AnimationPoseUpdates.empty() || !Publication.AnimationPoseRemoves.empty();
		RenderProjectionChanges Changes;
		const auto MutationStart = std::chrono::steady_clock::now();
		Changes.ValidationNanoseconds = static_cast<std::uint64_t>(
			std::chrono::duration_cast<std::chrono::nanoseconds>(MutationStart - ValidationStart).count());
		if (InvalidateCompactTraversal) CompactTraversalValid = false;
		if (InvalidateSceneEnvelope) {
			SceneEnvelope.reset();
			SceneEnvelopeValid = false;
			SceneEnvelopeQuietFrames = 0;
		} else if (SceneEnvelopeQuietFrames < 2) ++SceneEnvelopeQuietFrames;
		if (Publication.FullResync) {
			Changes.Removed = Entries.size();
			Changes.MeshesRemoved = Meshes.size();
			Changes.TexturesRemoved = Textures.size();
			Changes.AnimationPosesRemoved = AnimationPoses.size();
			Entries.clear();
			Meshes.clear();
			Textures.clear();
			AnimationPoses.clear();
		}
		for (const auto &Remove : Publication.Removes) { Entries.erase(Remove.Object); ++Changes.Removed; }
		for (const auto &Remove : Publication.MeshRemoves) { Meshes.erase(Remove.Mesh); ++Changes.MeshesRemoved; }
		// Preserve Foundation 4's reserve(size) call and its map iteration policy.
		// Some standard libraries reorder nodes even when the bucket count stays
		// the same. Node addresses survive, but the positional traversal does not.
		Entries.reserve(Entries.size() + Publication.Creates.size());
		CompactTraversalValid = false;
		for (const auto &Create : Publication.Creates) {
			Entries.emplace(Create.Item.Object, RenderProjectedObject{
				Create.Item, Create.Mesh, Create.Material, Create.Visible, Create.Primitives, Create.GeometryVariants
			});
			++Changes.Created;
		}
		// The validated entries are disjoint from removals, and rehash preserves their addresses.
		for (std::size_t Index = 0; Index < Publication.Updates.size(); ++Index) {
			const auto &Update = Publication.Updates[Index];
			*UpdatedEntryScratch[Index] = RenderProjectedObject{
				Update.Item, Update.Mesh, Update.Material, Update.Visible, Update.Primitives, Update.GeometryVariants
			};
			++Changes.Updated;
		}
		UpdatedEntryScratch.clear();
		Meshes.reserve(Meshes.size() + Publication.MeshCreates.size());
		for (const auto &Create : Publication.MeshCreates) {
			Meshes.emplace(Create.Mesh, MeshEntry{Create.TopologyRevision, Create.VertexRevision,
				Create.Vertices->size(), Create.GetIndexCount(), Create.Bounds, Create.SkinInfluences,
				Create.Skeleton, Create.SkeletonJointCount, Create.TerrainBlend});
			++Changes.MeshesCreated;
			Changes.VertexUploadBytes += Create.Vertices->size() * sizeof(RenderVertex) + Create.GetIndexBytes();
		}
		for (const auto &Update : Publication.MeshVertexUpdates) {
			auto &Existing = Meshes.at(Update.Mesh);
			Existing.VertexRevision = Update.VertexRevision;
			Existing.Bounds = Update.Bounds;
			++Changes.MeshesUpdated;
			Changes.VertexUploadBytes += Update.Vertices->size() * sizeof(RenderVertex);
		}
		for (const auto &Remove : Publication.AnimationPoseRemoves) {
			AnimationPoses.erase(Remove.Object);
			++Changes.AnimationPosesRemoved;
		}
		AnimationPoses.reserve(AnimationPoses.size() + Publication.AnimationPoseUpdates.size());
		for (const auto &Update : Publication.AnimationPoseUpdates) {
			AnimationPoses.insert_or_assign(Update.Object, Update);
			++Changes.AnimationPosesUpdated;
			Changes.PaletteUploadBytes += Update.Palette.Entries->size() * sizeof(RenderSkinPaletteEntry);
		}
		for (const auto &Remove : Publication.TextureRemoves) {
			Textures.erase(Remove.Texture);
			++Changes.TexturesRemoved;
		}
		Textures.reserve(Textures.size() + Publication.TextureCreates.size());
		for (const auto &Create : Publication.TextureCreates) {
			Textures.emplace(Create.Texture, TextureEntry{Create.Revision, Create.Width, Create.Height, Create.Format});
			++Changes.TexturesCreated;
			Changes.TextureUploadBytes += Create.Pixels->size();
		}
		for (const auto &Update : Publication.TextureUpdates) {
			auto &Existing = Textures.at(Update.Texture);
			Existing.Revision = Update.Revision;
			++Changes.TexturesUpdated;
			Changes.TextureUploadBytes += Update.Pixels->size();
		}
		if (HasUiUpdate) {
			UiPublicationId = Publication.Id;
			Changes.UiBatches = PublishedUi.Batches.size();
			for (const auto &Batch : PublishedUi.Batches) {
				Changes.UiVertices += Batch.Vertices.size();
				Changes.UiIndices += Batch.Indices.size();
			}
			Ui = Publication.SharedUi ? Publication.SharedUi : std::make_shared<const RenderUiFrame>(PublishedUi);
		}
		if (Publication.FullResync || Publication.Viewports) Viewports = Publication.Viewports;
		if (Publication.FullResync || Publication.TerrainDraws) Terrain = std::move(PreparedTerrain);
		if (Publication.FullResync || Publication.BlockGridDraws) GridPages = std::move(PreparedGridPages);
		if(Publication.LogicalBlockGridCoverage)LogicalCoverage=*Publication.LogicalBlockGridCoverage;else if(Publication.FullResync)LogicalCoverage={};
		if (Publication.FullResync || Publication.EnvironmentChanged) ++Changes.EnvironmentsUpdated;
		Frame = Publication.Frame;
		VisualAttachmentsComplete = Publication.VisualAttachmentsComplete;
		LastPublicationId = Publication.Id;
		Changes.MutationNanoseconds = static_cast<std::uint64_t>(
			std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - MutationStart).count());
		return Changes;
	}

	void RenderProjection::ApplyViewportScene(const RenderViewportScene &Scene, const RenderProjection &Resources) {
		Clear();
		Frame = {Scene.Width, Scene.Height, 1.0f, Scene.Camera};
		if (Scene.Geometry) {
			RenderPublication Geometry;
			Geometry.Id = 1; Geometry.FullResync = true; Geometry.Frame = Frame;
			Geometry.MeshCreates = Scene.Geometry->Meshes;
			Geometry.TerrainDraws = Scene.Geometry->Terrain;
			Geometry.BlockGridDraws = Scene.Geometry->BlockGridPages;
			(void)Apply(Geometry);
		}
		Frame.Environment.AmbientColor = glm::vec3(0.45f);
		Frame.Environment.SunDirection = glm::normalize(glm::vec3(-0.5f, 1.0f, 0.75f));
		const auto Available = [&](const RenderMaterialState &Material) {
			for (const auto &Texture : {Material.BaseColorTexture, Material.NormalTexture,
				Material.MetallicRoughnessTexture, Material.EmissiveTexture, Material.OcclusionTexture})
				if (Texture && !Resources.Textures.contains(*Texture)) return false;
			return true;
		};
		for (const auto &Object : Scene.Objects) {
			const auto &Visual = Object.Visual;
			if (!Available(Visual.Material)) continue;
			if (Visual.Mesh) {
				auto Mesh = Meshes.find(*Visual.Mesh);
				if (Mesh == Meshes.end()) {
					const auto Shared = Resources.Meshes.find(*Visual.Mesh);
					if (Shared == Resources.Meshes.end()) continue;
					Mesh = Meshes.emplace(Shared->first, Shared->second).first;
				}
				if (Visual.Primitives && (!std::ranges::all_of(*Visual.Primitives, [&](const auto &Primitive) {
					return static_cast<std::uint64_t>(Primitive.FirstIndex) + Primitive.IndexCount <= Mesh->second.IndexCount &&
						Available(Primitive.Material);
				}))) continue;

				if (Object.Pose && Mesh->second.Skeleton == Object.Pose->Palette.Skeleton &&
					Mesh->second.SkeletonJointCount == Object.Pose->Palette.Entries->size())
					AnimationPoses.insert_or_assign(Visual.Item.Object, *Object.Pose);
			} else if (Visual.Primitives) continue;
			Entries.try_emplace(Visual.Item.Object,
				RenderProjectedObject{Visual.Item, Visual.Mesh, Visual.Material, Visual.Visible, Visual.Primitives});
		}
	}

	RenderProjectionChanges RenderProjection::Apply(const RenderSnapshot &Snapshot) {
		if (Snapshot.Id == InvalidRenderSnapshotId)
			throw std::invalid_argument("Render projection requires a valid RenderSnapshot identity");

		std::unordered_set<ObjectId> Seen;
		Seen.reserve(Snapshot.Items.size());
		for (const auto &Item : Snapshot.Items) {
			if (!Item.Object.IsValid())
				throw std::invalid_argument("Render projection requires valid ObjectId values");
			if (!Seen.insert(Item.Object).second)
				throw std::invalid_argument("Render projection rejects duplicate ObjectId values");
		}

		RenderProjectionChanges Changes;
		CompactTraversalValid = false;
		LogicalCoverage={};
		SceneEnvelope.reset();
		SceneEnvelopeValid = false;
		SceneEnvelopeQuietFrames = 0;
		Entries.reserve(Snapshot.Items.size());
		for (const auto &Item : Snapshot.Items) {
			auto Existing = Entries.find(Item.Object);
			if (Existing == Entries.end()) {
				Entries.emplace(Item.Object, RenderProjectedObject{Item});
				++Changes.Created;
				continue;
			}

			if (ItemsEqual(Existing->second.Item, Item)) {
				++Changes.Unchanged;
			} else {
				Existing->second.Item = Item;
				++Changes.Updated;
			}
		}

		for (auto Existing = Entries.begin(); Existing != Entries.end();) {
			if (Seen.contains(Existing->first)) {
				++Existing;
				continue;
			}
			Existing = Entries.erase(Existing);
			++Changes.Removed;
		}
		Frame.ViewportWidth = Snapshot.ViewportWidth;
		Frame.ViewportHeight = Snapshot.ViewportHeight;
		Frame.Camera = Snapshot.Camera;
		Frame.Environment = Snapshot.Environment;
		Frame.BoundedVisualPreparation = Snapshot.BoundedVisualPreparation;
		++Changes.EnvironmentsUpdated;
		Ui.reset();
		UiPublicationId = InvalidRenderPublicationId;
		Viewports.reset();
		VisualAttachmentsComplete = true;
		return Changes;
	}

	void RenderProjection::Clear() noexcept {
		UpdatedEntryScratch.clear();
		CompactTraversal.clear();
		CompactTraversalValid = false;
		SceneEnvelope.reset();
		SceneEnvelopeValid = false;
		SceneEnvelopeQuietFrames = 0;
		Entries.clear();
		Terrain.clear();
		GridPages.clear();
		LogicalCoverage={};
		Meshes.clear();
		Textures.clear();
		AnimationPoses.clear();
		LastPublicationId = InvalidRenderPublicationId;
		Frame = {};
		VisualAttachmentsComplete = true;
		Ui.reset();
		UiPublicationId = InvalidRenderPublicationId;
		Viewports.reset();
	}

	const RenderItem *RenderProjection::GetItem(ObjectId Object) const {
		const auto Existing = Entries.find(Object);
		return Existing == Entries.end() ? nullptr : &Existing->second.Item;
	}

	RenderSceneEnvelopeResult RenderProjection::GetSceneEnvelope() const {
		if (!Terrain.empty() || !GridPages.empty()) return {};
		if (SceneEnvelopeValid) return {SceneEnvelope ? &*SceneEnvelope : nullptr};
		if (SceneEnvelopeQuietFrames < 2) return {};
		const auto Start = std::chrono::steady_clock::now();
		SceneEnvelopeValid = true;
		RenderSceneEnvelope Candidate;
		Candidate.Minimum = glm::dvec3(std::numeric_limits<double>::infinity());
		Candidate.Maximum = glm::dvec3(-std::numeric_limits<double>::infinity());
		constexpr RenderBounds PrimitiveBounds{glm::vec3(-0.5f), glm::vec3(0.5f)};
		bool Bounded = true;
		for (const auto &[Object, Projected] : Entries) {
			if (!Projected.Visible) continue;
			if (AnimationPoses.contains(Object)) { Bounded = false; break; }
			const RenderBounds *Bounds = &PrimitiveBounds;
			if (Projected.Mesh) {
				const auto Mesh = Meshes.find(*Projected.Mesh);
				if (Mesh == Meshes.end() || Mesh->second.SkinInfluences) { Bounded = false; break; }
				Bounds = &Mesh->second.Bounds;
			}
			const auto &Model = Projected.Item.ModelMatrix;
			for (int Column = 0; Column < 4; ++Column)
				for (int Axis = 0; Axis < 4; ++Axis)
					if (std::abs(Model[Column][Axis]) > 1e7f) Bounded = false;
			for (int Axis = 0; Axis < 3; ++Axis)
				if (std::abs(Bounds->Minimum[Axis]) > 1e7f || std::abs(Bounds->Maximum[Axis]) > 1e7f)
					Bounded = false;
			if (!Bounded) break;
			if (Model[0].w != 0.0f || Model[1].w != 0.0f || Model[2].w != 0.0f || Model[3].w != 1.0f) {
				Bounded = false; break;
			}
			for (int Corner = 0; Corner < 8; ++Corner) {
				const glm::dvec4 Local{
					(Corner & 1) ? Bounds->Maximum.x : Bounds->Minimum.x,
					(Corner & 2) ? Bounds->Maximum.y : Bounds->Minimum.y,
					(Corner & 4) ? Bounds->Maximum.z : Bounds->Minimum.z, 1.0};
				const glm::dvec3 World = glm::dvec3(glm::dmat4(Model) * Local);
				for (int Axis = 0; Axis < 3; ++Axis) {
					if (!std::isfinite(World[Axis])) { Bounded = false; break; }
					// Covers the float matrix/corner operations in the ordinary culler.
					const double Padding = 1e-4 * (1.0 + std::abs(World[Axis]));
					Candidate.Minimum[Axis] = std::min(Candidate.Minimum[Axis], World[Axis] - Padding);
					Candidate.Maximum[Axis] = std::max(Candidate.Maximum[Axis], World[Axis] + Padding);
				}
				if (!Bounded) break;
			}
			if (!Bounded) break;
			++Candidate.VisibleObjects;
		}
		if (Bounded && Candidate.VisibleObjects) SceneEnvelope = Candidate;
		else SceneEnvelope.reset();
		return {SceneEnvelope ? &*SceneEnvelope : nullptr,
			static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
				std::chrono::steady_clock::now() - Start).count()), true};
	}

	const std::vector<RenderProjectedTraversal> &RenderProjection::GetCompactTraversal() const {
		if (CompactTraversalValid) return CompactTraversal;
		// Apply invalidates positional order after the legacy map reserve. Reuse
		// this bounded storage while rebuilding in the map's current order;
		// no traversal reference remains live across a publication.
		CompactTraversal.clear();
		CompactTraversal.reserve(Entries.size());
		for (const auto &[Object, Projected] : Entries) {
			const auto Pose = AnimationPoses.find(Object);
			const auto Mesh = Projected.Mesh ? Meshes.find(*Projected.Mesh) : Meshes.end();
			CompactTraversal.push_back({Object, &Projected,
				Pose == AnimationPoses.end() ? nullptr : &Pose->second,
				Mesh == Meshes.end() ? nullptr : &Mesh->second.Bounds});
		}
		CompactTraversalValid = true;
		return CompactTraversal;
	}

	const RenderAnimationPoseUpdate *RenderProjection::GetAnimationPose(ObjectId Object) const {
		const auto Existing = AnimationPoses.find(Object);
		return Existing == AnimationPoses.end() ? nullptr : &Existing->second;
	}

	const RenderBounds *RenderProjection::GetMeshBounds(RenderMeshIdentity Mesh) const {
		const auto Existing = Meshes.find(Mesh);
		return Existing == Meshes.end() ? nullptr : &Existing->second.Bounds;
	}

	bool RenderProjection::BuildAnimationVisibilityFeedback(
		std::vector<ObjectId> &VisibleObjects, std::size_t MaximumObjects
	) const {
		VisibleObjects.clear();
		if (AnimationPoses.size() > MaximumObjects) return false;
		for (const auto &[Object, Pose] : AnimationPoses) {
			const auto Projected = Entries.find(Object);
			if (Projected == Entries.end() || !Projected->second.Visible || !Projected->second.Mesh) continue;
			const auto Mesh = Meshes.find(*Projected->second.Mesh);
			if (Mesh == Meshes.end()) {
				VisibleObjects.push_back(Object);
				continue;
			}
			bool AllLeft = true;
			bool AllRight = true;
			bool AllBottom = true;
			bool AllTop = true;
			bool AllNear = true;
			bool AllFar = true;
			bool Finite = true;
			auto IncludeCorner = [&](const glm::mat4 &PoseMatrix, const glm::vec3 &Corner) {
				const auto Clip = Frame.Camera.ViewProjectionMatrix * Projected->second.Item.ModelMatrix * PoseMatrix *
								  glm::vec4(Corner, 1.0f);
				if (!IsFinite(Clip)) {
					Finite = false;
					return;
				}
				AllLeft = AllLeft && Clip.x < -Clip.w;
				AllRight = AllRight && Clip.x > Clip.w;
				AllBottom = AllBottom && Clip.y < -Clip.w;
				AllTop = AllTop && Clip.y > Clip.w;
				AllNear = AllNear && Clip.z < -Clip.w;
				AllFar = AllFar && Clip.z > Clip.w;
			};
			auto IncludeBounds = [&](const glm::mat4 &PoseMatrix) {
				for (std::uint32_t CornerIndex = 0; CornerIndex < 8; ++CornerIndex) {
					const glm::vec3 Corner{
						(CornerIndex & 1u) ? Mesh->second.Bounds.Maximum.x : Mesh->second.Bounds.Minimum.x,
						(CornerIndex & 2u) ? Mesh->second.Bounds.Maximum.y : Mesh->second.Bounds.Minimum.y,
						(CornerIndex & 4u) ? Mesh->second.Bounds.Maximum.z : Mesh->second.Bounds.Minimum.z,
					};
					IncludeCorner(PoseMatrix, Corner);
				}
			};
			if (Pose.Mode == RenderAnimationSkinningMode::GpuPalette && Pose.Palette.Entries)
				for (const auto &Entry : *Pose.Palette.Entries)
					IncludeBounds(Entry.PositionMatrix);
			else
				IncludeBounds(glm::mat4(1.0f));
			if (!Finite || !(AllLeft || AllRight || AllBottom || AllTop || AllNear || AllFar))
				VisibleObjects.push_back(Object);
		}
		std::ranges::sort(VisibleObjects);
		return true;
	}

	RenderSnapshotPtr RenderProjection::BuildCompatibilitySnapshot() const {
		auto Snapshot = std::make_shared<RenderSnapshot>();
		Snapshot->Id = LastPublicationId;
		Snapshot->ViewportWidth = Frame.ViewportWidth;
		Snapshot->ViewportHeight = Frame.ViewportHeight;
		Snapshot->Camera = Frame.Camera;
		Snapshot->Environment = Frame.Environment;
		Snapshot->BoundedVisualPreparation = Frame.BoundedVisualPreparation;
		std::vector<const RenderProjectedObject *> Ordered;
		Ordered.reserve(Entries.size());
		for (const auto &[Object, EntryValue] : Entries) {
			(void)Object;
			if (EntryValue.Visible) Ordered.push_back(&EntryValue);
		}
		std::ranges::sort(Ordered, {}, [](const RenderProjectedObject *EntryValue) { return EntryValue->Item.Object; });
		Snapshot->Items.reserve(Ordered.size());
		for (const auto *EntryValue : Ordered) Snapshot->Items.push_back(EntryValue->Item);
		return std::shared_ptr<const RenderSnapshot>(std::move(Snapshot));
	}
}
