// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "gargantuan/render/RenderExtractor.hpp"
#include "terrain/RenderStage.hpp"
#include "terrain/VisualMemoryPolicy.hpp"
#include "terrain/ThroughputTrace.hpp"
#include "gargantuan/animation/AnimationRuntime.hpp"
#include "gargantuan/classes/ViewportFrame.hpp"

#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/DeformableBody.hpp"
#include "gargantuan/classes/AttachmentMesh.hpp"
#include "gargantuan/classes/Attachment.hpp"
#include "gargantuan/classes/BasePart.hpp"
#include "gargantuan/classes/LocalLight.hpp"
#include "gargantuan/classes/ReflectionProbe.hpp"
#include "gargantuan/classes/MeshPart.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/Sky.hpp"
#include "gargantuan/classes/SpotLight.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/environment/EnvironmentSemantics.hpp"
#include "render/RenderEnvironmentEffects.hpp"
#include "render/RenderWater.hpp"
#include "gargantuan/water/Bed.hpp"
#include "gargantuan/water/Wake.hpp"
#include "gargantuan/environment/ReflectionProbeSemantics.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/SemanticSpatialResolver.hpp"
#include "gargantuan/services/AssetService.hpp"
#include "gargantuan/services/Lighting.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_inverse.hpp>

namespace gargantuan {
	namespace {
		using ProfileClock = std::chrono::steady_clock;

		void ConfigureVisualPreparation(RenderFrameState &Frame, const WorldRoot &World) {
			if (const auto Policy = World.GetVisualPolicy()) {
				Frame.BoundedVisualPreparation = Policy->Enabled;
				Frame.VisualDistanceLimit = Policy->Enabled ? Policy->MaximumDistance : 0;
				return;
			}
			// Detached Edit previews have no TerrainRuntime policy. Their saved
			// blending intent still needs the existing bounded palette preparation.
			if (const auto Setting = World.GetAttributeValue("TerrainMaterialBlending"))
				if (const auto Enabled = std::get_if<bool>(&*Setting)) Frame.BoundedVisualPreparation = *Enabled;
			Frame.VisualDistanceLimit = 0;
		}

		std::uint64_t ProfileNanoseconds(ProfileClock::duration Duration) {
			return static_cast<std::uint64_t>(
				std::chrono::duration_cast<std::chrono::nanoseconds>(Duration).count()
			);
		}

		bool IsFinite(const glm::vec3 &Value) {
			return std::isfinite(Value.x) && std::isfinite(Value.y) && std::isfinite(Value.z);
		}

		bool IsFinite(const glm::vec4 &Value) {
			return std::isfinite(Value.x) && std::isfinite(Value.y) && std::isfinite(Value.z) && std::isfinite(Value.w);
		}

		bool IsFinite(const glm::mat4 &Value) {
			for (glm::length_t Column = 0; Column < 4; ++Column)
				if (!IsFinite(Value[Column])) return false;
			return true;
		}

		bool Equal(const glm::vec3 &Left, const glm::vec3 &Right) {
			return Left.x == Right.x && Left.y == Right.y && Left.z == Right.z;
		}

		bool Equal(const RenderEnvironmentState &Left, const RenderEnvironmentState &Right) {
			if (!Equal(Left.AmbientColor, Right.AmbientColor) || !Equal(Left.SunDirection, Right.SunDirection) ||
				!Equal(Left.SunColor, Right.SunColor) || Left.SunIntensity != Right.SunIntensity ||
				Left.ExposureMultiplier != Right.ExposureMultiplier ||
				!Equal(Left.EnvironmentColor, Right.EnvironmentColor) || Left.Fog.Enabled != Right.Fog.Enabled ||
				!Equal(Left.Fog.Color, Right.Fog.Color) || Left.Fog.Start != Right.Fog.Start ||
				Left.Fog.End != Right.Fog.End || Left.Fog.SkyEnabled != Right.Fog.SkyEnabled ||
				Left.Fog.HorizonAngle != Right.Fog.HorizonAngle || Left.Sky.has_value() != Right.Sky.has_value() ||
				Left.LocalLights != Right.LocalLights || Left.EnvironmentRotation != Right.EnvironmentRotation ||
				Left.IblIntensity != Right.IblIntensity || Left.ToneMapping != Right.ToneMapping ||
				Left.ReflectionProbes != Right.ReflectionProbes || Left.DirectionalShadows != Right.DirectionalShadows ||
				Left.PostProcessing != Right.PostProcessing || Left.Atmosphere != Right.Atmosphere || Left.Occlusion != Right.Occlusion)
				return false;
			if (!Left.Sky) return true;
			if (Left.Sky->FaceDimension != Right.Sky->FaceDimension) return false;
			for (std::size_t Index = 0; Index < Left.Sky->Faces.size(); ++Index)
				if (Left.Sky->Faces[Index].Texture != Right.Sky->Faces[Index].Texture ||
					Left.Sky->Faces[Index].ContentRevision != Right.Sky->Faces[Index].ContentRevision)
					return false;
			return true;
		}

		std::optional<RenderGeometry> GetGeometry(Enums::PartType Shape) {
			switch (Shape) {
				case Enums::PartType::Block: return RenderGeometry::Block;
				case Enums::PartType::Ball: return RenderGeometry::Ball;
				case Enums::PartType::Cylinder: return RenderGeometry::Cylinder;
				case Enums::PartType::Wedge: return RenderGeometry::Wedge;
				case Enums::PartType::CornerWedge: return RenderGeometry::CornerWedge;
			}
			return std::nullopt;
		}

		bool IsInWorld(const Instance &Value, const WorldRoot &World) {
			return WorldRoot::GetEffectiveWorld(Value).get() == &World;
		}

		bool IsVisualInWorld(const Instance &Value, const WorldRoot &World) {
			return WorldRoot::GetEffectiveWorld(Value).get() == &World;
		}

		RenderCameraSnapshot BuildCamera(
			const RenderCameraInput &Input,
			std::uint32_t ViewportWidth,
			std::uint32_t ViewportHeight
		) {
			if (ViewportWidth == 0 || ViewportHeight == 0)
				throw std::invalid_argument("RenderPublication viewport dimensions must be nonzero");
			if (!IsFinite(Input.Position) || !IsFinite(Input.LookDirection) || !IsFinite(Input.UpDirection))
				throw std::invalid_argument("RenderPublication camera vectors must be finite");
			if (!std::isfinite(Input.VerticalFieldOfView) || Input.VerticalFieldOfView <= 0.0f ||
				Input.VerticalFieldOfView >= 180.0f)
				throw std::invalid_argument("RenderPublication camera field of view is invalid");
			if (!std::isfinite(Input.NearPlane) || !std::isfinite(Input.FarPlane) || Input.NearPlane <= 0.0f ||
				Input.FarPlane <= Input.NearPlane)
				throw std::invalid_argument("RenderPublication camera clipping planes are invalid");
			if (glm::length(Input.LookDirection) < 1e-6f || glm::length(Input.UpDirection) < 1e-6f)
				throw std::invalid_argument("RenderPublication camera directions must be nonzero");
			const auto Look = glm::normalize(Input.LookDirection);
			const auto CandidateRight = glm::cross(Look, glm::normalize(Input.UpDirection));
			if (glm::length(CandidateRight) < 1e-6f)
				throw std::invalid_argument("RenderPublication camera look and up directions are collinear");
			const auto Right = glm::normalize(CandidateRight);
			const auto Up = glm::normalize(glm::cross(Right, Look));
			const auto Aspect = static_cast<float>(ViewportWidth) / static_cast<float>(ViewportHeight);
			RenderCameraSnapshot Result;
			Result.Position = Input.Position;
			Result.RightDirection = Right;
			Result.UpDirection = Up;
			Result.LookDirection = Look;
			Result.VerticalFieldOfView = Input.VerticalFieldOfView;
			Result.NearPlane = Input.NearPlane;
			Result.FarPlane = Input.FarPlane;
			Result.ViewMatrix = glm::lookAt(Input.Position, Input.Position + Look, Up);
			Result.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(Input.VerticalFieldOfView), Aspect, Input.NearPlane, Input.FarPlane);
			Result.ViewProjectionMatrix = Result.ProjectionMatrix * Result.ViewMatrix;
			if (!IsFinite(Result.ViewMatrix) || !IsFinite(Result.ProjectionMatrix) || !IsFinite(Result.ViewProjectionMatrix))
				throw std::invalid_argument("RenderPublication camera matrices are not finite");
			return Result;
		}

		std::optional<RenderItem> ExtractItem(
			const std::shared_ptr<Part> &PartValue, ObjectId ExpectedObject,
			RenderExtractionDiagnostic &Diagnostic, const RenderItem *Previous, bool IsPresentation = false
		) {
			const auto Object = ExpectedObject;
			if (!PartValue || PartValue->GetDestroyed() || PartValue->IsDestroying()) {
				Diagnostic = {RenderExtractionIssue::DeadObject, Object, "Skipped a dead renderable object"};
				return std::nullopt;
			}
			if (!Object.IsValid()) {
				Diagnostic = {RenderExtractionIssue::StaleObjectId, Object, "Skipped a renderable object with stale identity"};
				return std::nullopt;
			}
			const auto Geometry = GetGeometry(PartValue->GetShape());
			if (!Geometry) {
				Diagnostic = {RenderExtractionIssue::UnsupportedGeometry, Object, "Skipped a Part with unsupported geometry"};
				return std::nullopt;
			}
			const auto Frame = IsPresentation ? PartValue->GetCFrame() : PartValue->GetRenderCFrame();
			const auto Size = PartValue->GetSize();
			if (!IsFinite(Frame.Position) || !IsFinite(glm::vec4(Frame.Rotation[0], 0.0f)) ||
				!IsFinite(glm::vec4(Frame.Rotation[1], 0.0f)) || !IsFinite(glm::vec4(Frame.Rotation[2], 0.0f)) ||
				!IsFinite(Size) || std::abs(Size.x) < 1e-6f || std::abs(Size.y) < 1e-6f || std::abs(Size.z) < 1e-6f) {
				Diagnostic = {RenderExtractionIssue::InvalidTransform, Object, "Skipped a primitive with an invalid transform"};
				return std::nullopt;
			}
			const auto ColorValue = static_cast<glm::vec3>(PartValue->GetColor());
			const glm::vec4 Color(ColorValue, 1.0f - PartValue->GetTransparency());
			if (!IsFinite(Color)) {
				Diagnostic = {RenderExtractionIssue::InvalidVisualState, Object, "Skipped a primitive with invalid visual state"};
				return std::nullopt;
			}
			const auto Model = glm::translate(glm::mat4(1.0f), Frame.Position) * glm::mat4(Frame.Rotation) *
				glm::scale(glm::mat4(1.0f), Size);
			const auto Inverse = Previous && Previous->ModelMatrix == Model
				? Previous->InverseModelMatrix : glm::inverse(Model);
			if (!IsFinite(Model) || !IsFinite(Inverse)) {
				Diagnostic = {RenderExtractionIssue::InvalidTransform, Object, "Skipped a primitive with a non-invertible transform"};
				return std::nullopt;
			}
			return RenderItem{Object, *Geometry, Model, Inverse, Color, PartValue->GetCastShadow()};
		}

		RenderMaterialState BuildMaterial(const RenderItem &Item) {
			RenderMaterialState Material;
			Material.BaseColorFactor = Item.Color;
			Material.OpacityMode = Item.Color.a < 1.0f ? RenderOpacityMode::Transparent : RenderOpacityMode::Opaque;
			return Material;
		}

		struct ExtractedMeshPart {
			RenderItem Item;
			RenderMeshIdentity Mesh;
			RenderMaterialState Material;
			std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> Primitives;
			RenderSkeletonIdentity Skeleton;
		};

		std::optional<ExtractedMeshPart> ExtractMeshPart(
			AssetService *Assets,
			const std::shared_ptr<MeshPart> &PartValue,
			RenderExtractionDiagnostic &Diagnostic,
			std::optional<ObjectId> ValidatedObject = std::nullopt,
			const RenderItem *Previous = nullptr,
			bool IsPresentation = false
		) {
			const auto Object = ValidatedObject ? *ValidatedObject :
				(PartValue ? PartValue->GetObjectId() : ObjectId{});
			if (!PartValue || PartValue->GetDestroyed() || PartValue->IsDestroying()) {
				Diagnostic = {RenderExtractionIssue::DeadObject, Object, "Skipped a dead MeshPart"};
				return std::nullopt;
			}
			if (!Object.IsValid() ||
				(!ValidatedObject && ObjectRegistry::Get().Lookup(Object).get() != PartValue.get())) {
				Diagnostic = {RenderExtractionIssue::StaleObjectId, Object, "Skipped a MeshPart with stale identity"};
				return std::nullopt;
			}
			const auto Frame = IsPresentation ? PartValue->GetCFrame() : PartValue->GetRenderCFrame();
			const auto Size = PartValue->GetSize();
			if (!IsFinite(Frame.Position) || !IsFinite(glm::vec4(Frame.Rotation[0], 0.0f)) ||
				!IsFinite(glm::vec4(Frame.Rotation[1], 0.0f)) || !IsFinite(glm::vec4(Frame.Rotation[2], 0.0f)) ||
				!IsFinite(Size) || std::abs(Size.x) < 1e-6f || std::abs(Size.y) < 1e-6f || std::abs(Size.z) < 1e-6f) {
				Diagnostic = {RenderExtractionIssue::InvalidTransform, Object, "Skipped a MeshPart with an invalid transform"};
				return std::nullopt;
			}
			const auto ColorValue = static_cast<glm::vec3>(PartValue->GetColor());
			const glm::vec4 Color(ColorValue, 1.0f - PartValue->GetTransparency());
			if (!IsFinite(Color)) {
				Diagnostic = {RenderExtractionIssue::InvalidVisualState, Object, "Skipped a MeshPart with invalid visual state"};
				return std::nullopt;
			}
			const auto Model = glm::translate(glm::mat4(1.0f), Frame.Position) * glm::mat4(Frame.Rotation) *
				glm::scale(glm::mat4(1.0f), Size);
			const auto Inverse = Previous && Previous->ModelMatrix == Model
				? Previous->InverseModelMatrix : glm::inverse(Model);
			if (!IsFinite(Model) || !IsFinite(Inverse)) {
				Diagnostic = {RenderExtractionIssue::InvalidTransform, Object, "Skipped a MeshPart with a non-invertible transform"};
				return std::nullopt;
			}
			auto Mesh = Assets ? Assets->ResolveMeshResource(PartValue->GetMesh()) : std::nullopt;
			if (!Mesh || !Mesh->Value.Indices || Mesh->Value.Indices->empty()) {
				Diagnostic = {RenderExtractionIssue::UnsupportedGeometry, Object,
					"Skipped a MeshPart whose Mesh asset is missing or unavailable"};
				return std::nullopt;
			}

			const RenderItem Item{Object, RenderGeometry::Block, Model, Inverse, Color, PartValue->GetCastShadow()};
			auto ResolveMaterial = [&](std::string_view Reference) {
				auto Resolved = Assets->ResolveMaterial(Reference);
				auto Material = Resolved ? Resolved->RenderState : RenderMaterialState{};
				Material.BaseColorFactor *= Color;
				if (Material.OpacityMode == RenderOpacityMode::Opaque && Material.BaseColorFactor.a < 1.0f)
					Material.OpacityMode = RenderOpacityMode::Transparent;
				return Material;
			};
			auto PrimitiveStates = std::make_shared<std::vector<RenderPrimitiveMaterialState>>();
			if (!PartValue->GetMaterial().empty()) {
				PrimitiveStates->push_back({0, static_cast<std::uint32_t>(Mesh->Value.Indices->size()),
					ResolveMaterial(PartValue->GetMaterial())});
			} else if (Mesh->Value.Primitives && !Mesh->Value.Primitives->empty()) {
				PrimitiveStates->reserve(Mesh->Value.Primitives->size());
				for (const auto &Primitive : *Mesh->Value.Primitives) {
					const auto Reference = Primitive.Material ? AssetReference::FromAssetId(*Primitive.Material).Value : std::string{};
					PrimitiveStates->push_back({
						Primitive.FirstIndex, Primitive.IndexCount, ResolveMaterial(Reference),
					});
				}
			} else PrimitiveStates->push_back({0, static_cast<std::uint32_t>(Mesh->Value.Indices->size()), ResolveMaterial({})});
			return ExtractedMeshPart{Item, Mesh->Mesh, PrimitiveStates->front().Material, PrimitiveStates,
				Mesh->Value.Skeleton ? RenderSkeletonIdentity{Mesh->Value.Skeleton->CompatibilityId.Bytes}
					: RenderSkeletonIdentity{}};
		}

		using MeshLodBindings=std::shared_ptr<const std::vector<RenderGeometryVariant>>;
		template<class ObjectType> MeshLodBindings BuildMeshLodBindings(const ObjectType &Object,
			const AssetPreparedMeshResource &Source,const MeshLodBindings &Previous={}) {
			if (Object.Mesh!=Source.Fine || Object.Material.OpacityMode!=RenderOpacityMode::Opaque ||
				!Object.Primitives || Object.Primitives->empty() || !Source.Levels || Source.Levels->empty() ||
				std::ranges::any_of(*Object.Primitives,[](const auto &Range){return Range.Material.OpacityMode!=RenderOpacityMode::Opaque;})) return {};
			// Transform-only updates retain the exact descriptor without rebuilding
			// its vectors. Actual material/range/source changes take the cold path.
			if (Previous && Previous->size()==Source.Levels->size()) {
				bool Equal=true;
				for (std::size_t I=0;I<Previous->size();++I) {
					const auto &A=Previous->at(I);const auto &Level=Source.Levels->at(I);
					if (!Level.Value.Mesh.Primitives || !Level.Value.Mesh.Indices || !A.Primitives) {Equal=false;break;}
					Equal &= A.Mesh==Level.Mesh && A.TopologyRevision==1 && A.VertexRevision==1 && A.UsesProjectedError &&
						A.FineTopologyRevision==Source.FineRevision && A.FineVertexRevision==Source.FineRevision && A.EstimatedLocalError==Level.Value.EstimatedLocalError;
					const bool Override=Object.Primitives->size()==1 && Object.Primitives->front().FirstIndex==0 && Object.Primitives->front().IndexCount==Source.FineIndexCount;
					if (Override) Equal &= A.Primitives->size()==1 && A.Primitives->front().FirstIndex==0 && A.Primitives->front().IndexCount==Level.Value.Mesh.Indices->size() &&
						A.Primitives->front().Material==Object.Primitives->front().Material;
					else if (A.Primitives->size()==Object.Primitives->size() && A.Primitives->size()==Level.Value.Mesh.Primitives->size()) {
						for (std::size_t P=0;P<A.Primitives->size();++P) Equal &= A.Primitives->at(P).FirstIndex==Level.Value.Mesh.Primitives->at(P).FirstIndex &&
							A.Primitives->at(P).IndexCount==Level.Value.Mesh.Primitives->at(P).IndexCount && A.Primitives->at(P).Material==Object.Primitives->at(P).Material;
					} else Equal=false;
				}
				if (Equal) return Previous;
			}
			auto Values=std::make_shared<std::vector<RenderGeometryVariant>>();Values->reserve(Source.Levels->size());
			for (const auto &Level:*Source.Levels) {
				if (!Level.Value.Mesh.Primitives || !Level.Value.Mesh.Indices) return {};
				auto Primitives=std::make_shared<std::vector<RenderPrimitiveMaterialState>>();
				if (Object.Primitives->size()==1 && Object.Primitives->front().FirstIndex==0 && Object.Primitives->front().IndexCount==Source.FineIndexCount)
					Primitives->push_back({0,static_cast<std::uint32_t>(Level.Value.Mesh.Indices->size()),Object.Primitives->front().Material});
				else {
					if (Object.Primitives->size()!=Level.Value.Mesh.Primitives->size()) return {};
					for (std::size_t I=0;I<Object.Primitives->size();++I) {
						const auto &Range=Level.Value.Mesh.Primitives->at(I);
						Primitives->push_back({Range.FirstIndex,Range.IndexCount,Object.Primitives->at(I).Material});
					}
				}
				const auto Floor=8.f*float(Values->size()+1);
				Values->push_back({Level.Mesh,1,1,std::move(Primitives),Floor,Floor*.75f,Source.FineRevision,Source.FineRevision,Level.Value.EstimatedLocalError,true});
			}
			return Values;
		}
		std::shared_ptr<AssetService> FindAssetService(const WorldRoot &World) {
			const auto Model = World.GetDataModel();
			const auto Service = Model ? Model->FindService("AssetService") : std::nullopt;
			return Service ? std::dynamic_pointer_cast<AssetService>(*Service) : nullptr;
		}

		std::optional<ExtractedMeshPart> ExtractAttachmentMesh(
			const WorldRoot &World,
			const std::shared_ptr<AttachmentMesh> &Visual,
			const std::shared_ptr<SemanticSpatialResolver> &Spatial,
			RenderExtractionDiagnostic &Diagnostic,
			const RenderItem *Previous = nullptr
		) {
			const auto Object = Visual ? Visual->GetObjectId() : ObjectId{};
			if (!Visual || Visual->GetDestroyed() || Visual->IsDestroying() ||
				!Object.IsValid() || ObjectRegistry::Get().Lookup(Object).get() != Visual.get() ||
				!IsVisualInWorld(*Visual, World)) {
				Diagnostic = {RenderExtractionIssue::StaleObjectId, Object, "Skipped an unavailable AttachmentMesh"};
				return std::nullopt;
			}
			if (!Visual->GetVisible()) return std::nullopt;
			if (!Spatial) {
				Diagnostic = {RenderExtractionIssue::InvalidTransform, Object, "AttachmentMesh has no semantic spatial resolver"};
				return std::nullopt;
			}
			std::shared_ptr<BasePart> Owner;
			std::vector<std::string> JointPaths;
			auto Current = std::static_pointer_cast<Instance>(Visual);
			for (std::size_t Depth = 0; Current && Depth < SemanticSpatialResolver::MaximumAttachmentDepth; ++Depth) {
				if (Current->GetDestroyed() || Current->IsDestroying() ||
					ObjectRegistry::Get().Lookup(Current->GetObjectId()).get() != Current.get()) {
					Diagnostic = {RenderExtractionIssue::StaleObjectId, Object,
						"AttachmentMesh socket ancestry contains a stale object"};
					return std::nullopt;
				}
				if (auto Anchor = std::dynamic_pointer_cast<Attachment>(Current)) {
					if (!Anchor->GetJointPath().empty()) JointPaths.push_back(Anchor->GetJointPath());
				} else if (auto Part = std::dynamic_pointer_cast<BasePart>(Current)) {
					Owner = std::move(Part);
					break;
				}
				auto Parent = Current->GetParent();
				Current = Parent ? *Parent : nullptr;
			}
			if (!Owner || Owner->GetDestroyed() || Owner->IsDestroying() ||
				ObjectRegistry::Get().Lookup(Owner->GetObjectId()).get() != Owner.get()) {
				Diagnostic = {RenderExtractionIssue::InvalidTransform, Object,
					"AttachmentMesh has no bounded live BasePart socket owner"};
				return std::nullopt;
			}
			auto WorldValue = World.GetDataModel();
			const auto Service = WorldValue ? WorldValue->FindService("AssetService") : std::nullopt;
			auto Assets = Service ? std::dynamic_pointer_cast<AssetService>(*Service) : nullptr;
			if (!Assets) {
				Diagnostic = {RenderExtractionIssue::UnsupportedGeometry, Object,
					"AttachmentMesh has no canonical AssetService"};
				return std::nullopt;
			}
			if (!JointPaths.empty()) {
				const auto RigOwner = std::dynamic_pointer_cast<MeshPart>(Owner);
				const auto Rig = RigOwner ? Assets->ResolveMeshResource(RigOwner->GetMesh()) : std::nullopt;
				if (!Rig || !Rig->Value.Skeleton || !Rig->Value.Skeleton->Joints) {
					Diagnostic = {RenderExtractionIssue::InvalidTransform, Object,
						"AttachmentMesh joint socket has no available canonical skeleton"};
					return std::nullopt;
				}
				for (const auto &Path : JointPaths)
					if (!std::ranges::any_of(*Rig->Value.Skeleton->Joints,
						[&](const ImportedSkeletonJoint &Joint) { return Joint.Path == Path; })) {
						Diagnostic = {RenderExtractionIssue::InvalidTransform, Object,
							"AttachmentMesh joint socket path is absent from the canonical skeleton"};
						return std::nullopt;
					}
			}
			const auto Socket = Spatial->ResolveAttachment(Visual);
			if (!Socket || (!JointPaths.empty() && !Socket->Animated)) {
				Diagnostic = {RenderExtractionIssue::InvalidTransform, Object,
					"AttachmentMesh socket is unavailable or incompatible with the active rig"};
				return std::nullopt;
			}
			const auto FrameMatrix = [](const CFrame &Frame) {
				return glm::translate(glm::mat4(1.0f), Frame.Position) * glm::mat4(Frame.Rotation);
			};
			const auto OwnerSemantic = FrameMatrix(Owner->GetCFrame());
			const auto OwnerPresentation = FrameMatrix(Owner->GetRenderCFrame());
			const auto Model = OwnerPresentation * glm::inverse(OwnerSemantic) * Socket->Matrix *
				glm::scale(glm::mat4(1.0f), Visual->GetSize());
			const auto Inverse = Previous && Previous->ModelMatrix == Model
				? Previous->InverseModelMatrix : glm::inverse(Model);
			if (!IsFinite(Model) || !IsFinite(Inverse)) {
				Diagnostic = {RenderExtractionIssue::InvalidTransform, Object,
					"AttachmentMesh semantic or presentation transform is non-finite or singular"};
				return std::nullopt;
			}
			const auto ColorValue = static_cast<glm::vec3>(Visual->GetColor());
			const glm::vec4 Color(ColorValue, 1.0f - Visual->GetTransparency());
			if (!IsFinite(Color)) {
				Diagnostic = {RenderExtractionIssue::InvalidVisualState, Object,
					"AttachmentMesh color or transparency is invalid"};
				return std::nullopt;
			}
			const auto Mesh = Assets->ResolveMeshResource(Visual->GetMesh());
			if (!Mesh || !Mesh->Value.Indices || Mesh->Value.Indices->empty() ||
				Mesh->Value.Skeleton || Mesh->Value.SkinInfluences) {
				Diagnostic = {RenderExtractionIssue::UnsupportedGeometry, Object,
					"AttachmentMesh requires an available rigid Mesh asset"};
				return std::nullopt;
			}
			const RenderItem Item{Object, RenderGeometry::Block, Model, Inverse, Color, Visual->GetCastShadow()};
			auto ResolveMaterial = [&](std::string_view Reference) -> std::optional<RenderMaterialState> {
				if (!Reference.empty()) {
					const auto Record = Assets->GetAsset(Reference);
					if (!Record || Record->Kind != AssetKind::Material || !Assets->IsAvailable(Reference))
						return std::nullopt;
				}
				auto Resolved = Assets->ResolveMaterial(Reference);
				if (!Resolved) return std::nullopt;
				auto Material = Resolved->RenderState;
				Material.BaseColorFactor *= Color;
				if (Material.OpacityMode == RenderOpacityMode::Opaque && Material.BaseColorFactor.a < 1.0f)
					Material.OpacityMode = RenderOpacityMode::Transparent;
				return Material;
			};
			auto Primitives = std::make_shared<std::vector<RenderPrimitiveMaterialState>>();
			if (!Visual->GetMaterial().empty()) {
				auto Material = ResolveMaterial(Visual->GetMaterial());
				if (Material) Primitives->push_back({0, static_cast<std::uint32_t>(Mesh->Value.Indices->size()), *Material});
			} else if (Mesh->Value.Primitives && !Mesh->Value.Primitives->empty()) {
				Primitives->reserve(Mesh->Value.Primitives->size());
				for (const auto &Primitive : *Mesh->Value.Primitives) {
					const auto Reference = Primitive.Material
						? AssetReference::FromAssetId(*Primitive.Material).Value : std::string{};
					auto Material = ResolveMaterial(Reference);
					if (!Material) break;
					Primitives->push_back({Primitive.FirstIndex, Primitive.IndexCount, *Material});
				}
			} else if (auto Material = ResolveMaterial({}))
				Primitives->push_back({0, static_cast<std::uint32_t>(Mesh->Value.Indices->size()), *Material});
			if (Primitives->empty() || (Mesh->Value.Primitives && Visual->GetMaterial().empty() &&
				Primitives->size() != Mesh->Value.Primitives->size())) {
				Diagnostic = {RenderExtractionIssue::InvalidVisualState, Object,
					"AttachmentMesh Material asset is missing or unavailable"};
				return std::nullopt;
			}
			return ExtractedMeshPart{Item, Mesh->Mesh, Primitives->front().Material, Primitives};
		}

		struct ExtractedDeformable {
			RenderItem Item;
			RenderMeshIdentity Mesh;
			std::uint64_t TopologyRevision = 0;
			std::uint64_t VertexRevision = 0;
			std::shared_ptr<const std::vector<RenderVertex>> Vertices;
			std::shared_ptr<const std::vector<std::uint32_t>> Indices;
			RenderBounds Bounds;
			bool Visible = true;
		};

		[[nodiscard]] RenderMeshIdentity GetDeformableMeshIdentity(ObjectId Object) {
			return {
				.Slot = (static_cast<std::uint64_t>(Object.Generation) << 32) | Object.Slot,
				.Generation = 1,
			};
		}

		[[nodiscard]] std::optional<ExtractedDeformable> ExtractDeformable(
			const WorldRoot &World,
			const std::shared_ptr<DeformableBody> &Body,
			RenderExtractionDiagnostic &Diagnostic
		) {
			const auto Object = Body ? Body->GetObjectId() : ObjectId{};
			if (!Body || Body->GetDestroyed() || Body->IsDestroying() ||
				WorldRoot::GetEffectiveWorld(*Body).get() != &World) {
				Diagnostic = {RenderExtractionIssue::DeadObject, Object, "Skipped a dead deformable object"};
				return std::nullopt;
			}
			if (!Object.IsValid() || ObjectRegistry::Get().Lookup(Object).get() != Body.get()) {
				Diagnostic = {RenderExtractionIssue::StaleObjectId, Object, "Skipped a deformable object with stale identity"};
				return std::nullopt;
			}
			const auto State = World.GetDeformableState(Object);
			if (!State || State->TopologyRevision == 0 || State->VertexRevision == 0 || !State->Positions ||
				!State->Indices || State->Positions->empty() || State->Indices->empty() || State->Indices->size() % 3 != 0) {
				Diagnostic = {RenderExtractionIssue::UnsupportedGeometry, Object, "Skipped an incomplete deformable mesh"};
				return std::nullopt;
			}

			auto Vertices = std::make_shared<std::vector<RenderVertex>>(State->Positions->size());
			RenderBounds Bounds{State->Positions->front(), State->Positions->front()};
			for (std::size_t Index = 0; Index < State->Positions->size(); ++Index) {
				const auto Position = (*State->Positions)[Index];
				if (!IsFinite(Position)) {
					Diagnostic = {RenderExtractionIssue::InvalidTransform, Object, "Skipped non-finite deformable vertices"};
					return std::nullopt;
				}
				(*Vertices)[Index].Position = Position;
				(*Vertices)[Index].Normal = {};
				Bounds.Minimum = glm::min(Bounds.Minimum, Position);
				Bounds.Maximum = glm::max(Bounds.Maximum, Position);
			}
			for (std::size_t Index = 0; Index < State->Indices->size(); Index += 3) {
				const auto A = (*State->Indices)[Index];
				const auto B = (*State->Indices)[Index + 1];
				const auto C = (*State->Indices)[Index + 2];
				if (A >= Vertices->size() || B >= Vertices->size() || C >= Vertices->size()) {
					Diagnostic = {RenderExtractionIssue::UnsupportedGeometry, Object, "Skipped out-of-range deformable topology"};
					return std::nullopt;
				}
				const auto Normal = glm::cross((*Vertices)[B].Position - (*Vertices)[A].Position, (*Vertices)[C].Position - (*Vertices)[A].Position);
				if (glm::dot(Normal, Normal) <= 1e-12f) continue;
				(*Vertices)[A].Normal += Normal;
				(*Vertices)[B].Normal += Normal;
				(*Vertices)[C].Normal += Normal;
			}
			const auto Extent = glm::max(Bounds.Maximum - Bounds.Minimum, glm::vec3(1e-6f));
			for (auto &Vertex : *Vertices) {
				Vertex.Normal = glm::dot(Vertex.Normal, Vertex.Normal) > 1e-12f ? glm::normalize(Vertex.Normal) : glm::vec3(0.0f, 1.0f, 0.0f);
				Vertex.TextureCoordinate = {
					(Vertex.Position.x - Bounds.Minimum.x) / Extent.x,
					(Vertex.Position.y - Bounds.Minimum.y) / Extent.y,
				};
			}

			const auto ColorValue = static_cast<glm::vec3>(Body->GetColor());
			const glm::vec4 Color(ColorValue, 1.0f - Body->GetTransparency());
			if (!IsFinite(Color)) {
				Diagnostic = {RenderExtractionIssue::InvalidVisualState, Object, "Skipped invalid deformable visual state"};
				return std::nullopt;
			}
			const glm::mat4 Identity(1.0f);
			return ExtractedDeformable{
				.Item = {Object, RenderGeometry::Block, Identity, Identity, Color, Body->GetCastShadow()},
				.Mesh = GetDeformableMeshIdentity(Object),
				.TopologyRevision = State->TopologyRevision,
				.VertexRevision = State->VertexRevision,
				.Vertices = std::move(Vertices),
				.Indices = State->Indices,
				.Bounds = Bounds,
				.Visible = Body->GetVisible(),
			};
		}

		std::size_t AddBounded(std::size_t Left, std::size_t Right) {
			if (Right > std::numeric_limits<std::size_t>::max() - Left)
				return std::numeric_limits<std::size_t>::max();
			return Left + Right;
		}

		std::size_t MultiplyBounded(std::size_t Left, std::size_t Right) {
			if (Left != 0 && Right > std::numeric_limits<std::size_t>::max() / Left)
				return std::numeric_limits<std::size_t>::max();
			return Left * Right;
		}

		std::size_t PreparedTextureBytes(const RenderPreparedTextureViews &Views) {
			std::size_t Bytes = MultiplyBounded(Views.size(), sizeof(RenderPreparedTextureView));
			for (const auto &View : Views) {
				Bytes = AddBounded(Bytes, MultiplyBounded(View.Mips.size(), sizeof(RenderPreparedTextureMip)));
				if (View.Bytes) Bytes = AddBounded(Bytes, View.Bytes->size());
			}
			return Bytes;
		}

		std::size_t EstimatePublicationBytes(const RenderPublication &Publication) {
            terrain::trace::Scope EstimateTrace("RenderPublicationEstimate");
			std::size_t Result = sizeof(RenderPublication);
			if (const auto &Water = Publication.Frame.Water) {
				Result = AddBounded(Result, sizeof(water::Frame));
				// Count the retained payload even on a cache hit. Reserving
				// missing slots too keeps this estimate constant per body.
				for (const auto &Body : std::span(Water->Bodies).first(Water->Count)) {
					if (Body.Wakes) Result = AddBounded(Result, sizeof(water::WakeFrame));
					if (const auto &Bed = Body.Depth.TerrainBed) {
						Result = AddBounded(Result, sizeof(water::Bed));
						Result = AddBounded(Result, MultiplyBounded(Bed->Tiles.size(),
							sizeof(water::BedTile) + sizeof(Bed->Tiles.front())));
					}
				}
			}
			const auto AddVariants=[&](const auto &Object) {
				if (!Object.GeometryVariants) return;
				Result=AddBounded(Result,MultiplyBounded(Object.GeometryVariants->size(),sizeof(RenderGeometryVariant)));
				for (const auto &Variant:*Object.GeometryVariants) if (Variant.Primitives)
					Result=AddBounded(Result,MultiplyBounded(Variant.Primitives->size(),sizeof(RenderPrimitiveMaterialState)));
			};
			for (const auto &Object:Publication.Creates) AddVariants(Object);
			for (const auto &Object:Publication.Updates) AddVariants(Object);
			if (Publication.TerrainDraws) for (const auto &Object:*Publication.TerrainDraws) AddVariants(Object);
			if (Publication.BlockGridDraws) for (const auto &Object:*Publication.BlockGridDraws) AddVariants(Object);
			if (Publication.EnvironmentChanged && Publication.Frame.Environment.LocalLights)
				Result = AddBounded(Result, MultiplyBounded(Publication.Frame.Environment.LocalLights->size(),
					sizeof(RenderLocalLightState)));
			if (Publication.EnvironmentChanged && Publication.Frame.Environment.ReflectionProbes)
				Result = AddBounded(Result, MultiplyBounded(Publication.Frame.Environment.ReflectionProbes->size(),
					sizeof(RenderReflectionProbeState)));
			Result = AddBounded(Result, MultiplyBounded(Publication.Creates.size(), sizeof(RenderObjectCreate)));
			if (Publication.TerrainDraws) {
				Result = AddBounded(Result, MultiplyBounded(Publication.TerrainDraws->size(), sizeof(RenderObjectCreate)));
				for (const auto &Draw : *Publication.TerrainDraws) if (Draw.Primitives)
					Result = AddBounded(Result, MultiplyBounded(Draw.Primitives->size(), sizeof(RenderPrimitiveMaterialState)));
			}
			if (Publication.BlockGridDraws) {
				Result = AddBounded(Result, MultiplyBounded(Publication.BlockGridDraws->size(), sizeof(RenderObjectCreate)));
				for (const auto &Draw : *Publication.BlockGridDraws) if (Draw.Primitives)
					Result = AddBounded(Result, MultiplyBounded(Draw.Primitives->size(), sizeof(RenderPrimitiveMaterialState)));
			}
			Result = AddBounded(Result, MultiplyBounded(Publication.Updates.size(), sizeof(RenderObjectUpdate)));
			Result = AddBounded(Result, MultiplyBounded(Publication.Removes.size(), sizeof(RenderObjectRemove)));
			Result = AddBounded(Result, MultiplyBounded(Publication.MeshCreates.size(), sizeof(RenderMeshCreate)));
			Result = AddBounded(
				Result,
				MultiplyBounded(Publication.MeshVertexUpdates.size(), sizeof(RenderMeshVertexUpdate))
			);
			Result = AddBounded(Result, MultiplyBounded(Publication.MeshRemoves.size(), sizeof(RenderMeshRemove)));
			Result = AddBounded(Result, MultiplyBounded(Publication.TextureCreates.size(), sizeof(RenderTextureCreate)));
			Result = AddBounded(Result, MultiplyBounded(Publication.TextureUpdates.size(), sizeof(RenderTextureUpdate)));
			Result = AddBounded(Result, MultiplyBounded(Publication.TextureRemoves.size(), sizeof(RenderTextureRemove)));
			for (const auto &Create : Publication.MeshCreates)
				if (Create.Vertices && Create.HasIndexData())
					Result = AddBounded(
						Result,
						AddBounded(
							MultiplyBounded(Create.Vertices->size(), sizeof(RenderVertex)),
							Create.GetIndexBytes()
						)
					);
			for (const auto &Create : Publication.MeshCreates) if (Create.TerrainBlend) {
				Result = AddBounded(Result, sizeof(RenderTerrainBlend));
				if(Create.TerrainBlend->MaterialField) Result=AddBounded(Result,Create.TerrainBlend->MaterialField->size());
				Result = AddBounded(Result, MultiplyBounded(Create.TerrainBlend->Ranges.size(), sizeof(RenderTerrainBlendRange)));
				if (Create.TerrainBlend->Palette)
					Result = AddBounded(Result, AddBounded(sizeof(RenderTerrainBlendPalette),
						MultiplyBounded(Create.TerrainBlend->Palette->Layers.size(), sizeof(RenderTerrainBlendLayer))));
			}
			for (const auto &Update : Publication.MeshVertexUpdates)
				if (Update.Vertices)
					Result = AddBounded(Result, MultiplyBounded(Update.Vertices->size(), sizeof(RenderVertex)));
			Result = AddBounded(Result, MultiplyBounded(Publication.AnimationPoseUpdates.size(),
				sizeof(RenderAnimationPoseUpdate)));
			Result = AddBounded(Result, MultiplyBounded(Publication.AnimationPoseRemoves.size(),
				sizeof(RenderAnimationPoseRemove)));
			for (const auto &Update : Publication.AnimationPoseUpdates)
				if (Update.Palette.Entries) Result = AddBounded(Result,
					MultiplyBounded(Update.Palette.Entries->size(), sizeof(RenderSkinPaletteEntry)));
			const auto AddTexture = [&](const auto &Value) {
				if (Value.Pixels) Result = AddBounded(Result, Value.Pixels->size());
				if (Value.PreparedViews) {
					Result = AddBounded(Result, MultiplyBounded(Value.PreparedViews->size(), sizeof(RenderPreparedTextureView)));
					for (const auto &View : *Value.PreparedViews) {
						Result = AddBounded(Result, MultiplyBounded(View.Mips.size(), sizeof(RenderPreparedTextureMip)));
						if (View.Bytes) Result = AddBounded(Result, View.Bytes->size());
					}
				}
			};
			for (const auto &Create : Publication.TextureCreates) AddTexture(Create);
			for (const auto &Update : Publication.TextureUpdates) AddTexture(Update);
			for (const auto &Batch : Publication.GetUi().Batches)
				Result = AddBounded(
					Result,
					AddBounded(
						sizeof(RenderUiBatch),
						AddBounded(
							MultiplyBounded(Batch.Vertices.size(), sizeof(RenderUiVertex)),
							MultiplyBounded(Batch.Indices.size(), sizeof(std::uint32_t))
						)
					)
				);
			if (Publication.Viewports) for (const auto &Scene : *Publication.Viewports) {
				if (!Scene) continue;
				Result = AddBounded(Result, sizeof(RenderViewportScene));
				if (Scene->Geometry) {
					for (const auto &Mesh : Scene->Geometry->Meshes) {
						Result = AddBounded(Result, sizeof(RenderMeshCreate));
						if (Mesh.Vertices) Result = AddBounded(Result, MultiplyBounded(Mesh.Vertices->size(), sizeof(RenderVertex)));
						if (Mesh.HasIndexData()) Result = AddBounded(Result, Mesh.GetIndexBytes());
						if (Mesh.TerrainBlend) {
							Result = AddBounded(Result, AddBounded(sizeof(RenderTerrainBlend),
								MultiplyBounded(Mesh.TerrainBlend->Ranges.size(), sizeof(RenderTerrainBlendRange))));
							if(Mesh.TerrainBlend->MaterialField) Result=AddBounded(Result,Mesh.TerrainBlend->MaterialField->size());
							if (Mesh.TerrainBlend->Palette) Result = AddBounded(Result, AddBounded(sizeof(RenderTerrainBlendPalette),
								MultiplyBounded(Mesh.TerrainBlend->Palette->Layers.size(), sizeof(RenderTerrainBlendLayer))));
						}
					}
					if (Scene->Geometry->Terrain) Result = AddBounded(Result,
						MultiplyBounded(Scene->Geometry->Terrain->size(), sizeof(RenderObjectCreate)));
					if (Scene->Geometry->BlockGridPages) Result = AddBounded(Result,
						MultiplyBounded(Scene->Geometry->BlockGridPages->size(), sizeof(RenderObjectCreate)));
				}
				for (const auto &Object : Scene->Objects) {
					Result = AddBounded(Result, sizeof(RenderViewportObject));
					if (Object.Visual.Primitives) Result = AddBounded(Result,
						MultiplyBounded(Object.Visual.Primitives->size(), sizeof(RenderPrimitiveMaterialState)));
					if (Object.Pose && Object.Pose->Palette.Entries) Result = AddBounded(Result,
						MultiplyBounded(Object.Pose->Palette.Entries->size(), sizeof(RenderSkinPaletteEntry)));
				}
			}
			for (const auto &Diagnostic : Publication.Diagnostics)
				Result = AddBounded(Result, Diagnostic.Message.size());
			return Result;
		}

		void CopyTerrainPublicationWitness(RenderFrameState&Frame,const std::shared_ptr<const terrain::RenderState>&Requested,
			const std::shared_ptr<const terrain::RenderState>&Chosen) {
			const auto*A=Requested&&Requested->Draws?Requested->Draws.get():nullptr;
			const auto*B=Chosen&&Chosen->Draws?Chosen->Draws.get():nullptr;
			Frame.TerrainPublicationAvailable=true;Frame.TerrainRequestedDraws=A?A->size():0;Frame.TerrainChosenDraws=B?B->size():0;
			const auto EqualPrimitives=[](const auto&X,const auto&Y){
				if(X==Y)return true;if(!X||X->empty())return !Y||Y->empty();return Y&&*X==*Y;};
			const auto EqualVariants=[&](const auto&X,const auto&Y){
				if(X==Y)return true;if(!X||X->empty())return !Y||Y->empty();if(!Y||X->size()!=Y->size())return false;
				for(std::size_t I=0;I<X->size();++I){const auto&U=(*X)[I];const auto&V=(*Y)[I];
					if(U.Mesh!=V.Mesh||U.TopologyRevision!=V.TopologyRevision||U.VertexRevision!=V.VertexRevision||
						U.EnterDistance!=V.EnterDistance||U.ExitDistance!=V.ExitDistance||
						U.FineTopologyRevision!=V.FineTopologyRevision||U.FineVertexRevision!=V.FineVertexRevision||
						U.EstimatedLocalError!=V.EstimatedLocalError||U.UsesProjectedError!=V.UsesProjectedError||
						!EqualPrimitives(U.Primitives,V.Primitives))return false;}
				return true;};
			Frame.TerrainPublicationComplete=Frame.TerrainRequestedDraws==Frame.TerrainChosenDraws;
			if(!Frame.TerrainPublicationComplete||A==B||!Frame.TerrainRequestedDraws)return;
			for(std::size_t I=0;I<A->size();++I){const auto&X=(*A)[I];const auto&Y=(*B)[I];
				if(X.Mesh!=Y.Mesh||X.Item!=Y.Item||X.Material!=Y.Material||X.Visible!=Y.Visible||X.LogicalInstance!=Y.LogicalInstance||
					!EqualPrimitives(X.Primitives,Y.Primitives)||!EqualVariants(X.GeometryVariants,Y.GeometryVariants)){
					Frame.TerrainPublicationComplete=false;return;}}
		}

		std::optional<std::shared_ptr<const terrain::RenderState>> AppendBoundedTerrain(
			RenderPublication &Publication, const std::shared_ptr<const terrain::RenderState> &Before,
			const std::shared_ptr<const terrain::RenderState> &Requested,
			const std::optional<std::shared_ptr<const terrain::RenderState>> &Physical,
			std::size_t BaseLimit, std::size_t MaximumBytes, bool SuppressRequested, bool ReusePhysical
		) {
			const auto Created = Publication.MeshCreates.size();
			const auto Removed = Publication.MeshRemoves.size();
			const auto Draws = Publication.TerrainDraws;
			const auto BaseBytes=EstimatePublicationBytes(Publication);
			const auto Rollback=[&]{Publication.MeshCreates.resize(Created);Publication.MeshRemoves.resize(Removed);Publication.TerrainDraws=Draws;};
			std::size_t RequestedBytes{};
			if(!SuppressRequested){
				terrain::AppendTerrainRenderState(Publication,Before,Requested);
				RequestedBytes=EstimatePublicationBytes(Publication);
				if(BaseBytes<=BaseLimit&&RequestedBytes<=MaximumBytes){
					if(RequestedBytes>BaseLimit)terrain::trace::Event("RenderTerrainPublicationExtension",0,BaseBytes,
						RequestedBytes,BaseLimit,MaximumBytes,MaximumBytes-BaseLimit);
					return Requested;
				}
				Rollback();
			}
			// Only the owner can identify hierarchical physical geometry. Legacy
			// callers may still derive the fine side of immutable LOD variants.
			auto Fine=Physical;
			if(!Fine&&Requested&&!Requested->VisualVariants.empty())
				Fine=ReusePhysical?Before:terrain::GetFineTerrainRenderState(Requested);
			else if(Fine&&*Fine&&!(*Fine)->VisualVariants.empty())
				Fine=ReusePhysical?Before:terrain::GetFineTerrainRenderState(*Fine);
			std::size_t PhysicalBytes{},PhysicalCreated{};
			if(Fine){
				terrain::AppendTerrainRenderState(Publication,Before,*Fine);
				PhysicalBytes=EstimatePublicationBytes(Publication);
				PhysicalCreated=Publication.MeshCreates.size()-Created;
			}
			if(!SuppressRequested||!Fine||PhysicalBytes>MaximumBytes||BaseBytes>BaseLimit){
				if(SuppressRequested){
					Rollback();terrain::AppendTerrainRenderState(Publication,Before,Requested);
					RequestedBytes=EstimatePublicationBytes(Publication);Rollback();
				}
				terrain::trace::Event("RenderTerrainPublicationBudget",Fine.has_value(),BaseBytes,
					RequestedBytes,PhysicalBytes,MaximumBytes,Publication.FullResync);
				terrain::trace::Event("RenderTerrainPublicationLimits",0,BaseLimit,MaximumBytes,MaximumBytes-BaseLimit,BaseBytes,Publication.FullResync);
				terrain::trace::Event("RenderTerrainPublicationCounts",0,Created,
					Requested?Requested->Chunks.size():0,Requested?Requested->VisualTiles.size():0,
					Fine&&*Fine?(*Fine)->Chunks.size():0,PhysicalCreated);
			}
			if(Fine&&BaseBytes<=BaseLimit&&PhysicalBytes<=MaximumBytes)return *Fine;
			Rollback();
			return std::nullopt;
		}
	}

	std::optional<RenderViewportScene> ExtractViewportScene(
		const ViewportFrame &Viewport, AssetService &Assets, const AnimationRuntime *Animation,
		std::uint32_t Width, std::uint32_t Height
	) {
		constexpr std::size_t MaximumInspectedNodes = 256;
		constexpr std::size_t MaximumDepth = 32;
		const auto Camera = Viewport.GetCurrentCamera();
		if (!Camera || !Width || !Height || Width > MaximumRenderViewportDimension ||
			Height > MaximumRenderViewportDimension || !Viewport.GetObjectId().IsValid()) return std::nullopt;

		RenderViewportScene Scene{.Viewport = Viewport.GetObjectId(), .Width = Width, .Height = Height};
		try {
			auto Input = MakeRenderCameraInput(**Camera);
			Input.FarPlane = 1000.0f;
			Scene.Camera = BuildCamera(Input, Width, Height);
		} catch (const std::invalid_argument &) {
			return std::nullopt;
		}
		std::size_t Inspected = 0;
		std::size_t Primitives = 0;
		std::size_t MeshIndices = 0;
		std::size_t Rigs = 0;
		auto Extract = [&](auto &Recurse, const Instance &Parent, std::size_t Depth) -> bool {
			if (Depth > MaximumDepth) return false;
			for (const auto &Child : Parent.Children) {
				if (++Inspected > MaximumInspectedNodes) return false;
				if (!Child || Child->GetDestroyed() || Child->IsDestroying()) continue;
				if (Child->GetClassName() == "Folder") {
					if (!Recurse(Recurse, *Child, Depth + 1)) return false;
					continue;
				}
				RenderExtractionDiagnostic Diagnostic;
				RenderViewportObject Object;
				if (auto MeshPartValue = std::dynamic_pointer_cast<MeshPart>(Child)) {
					auto Mesh = ExtractMeshPart(&Assets, MeshPartValue, Diagnostic, Child->GetObjectId(), nullptr, true);
					if (!Mesh) continue;
					Primitives += Mesh->Primitives->size();
					for (const auto &Range : *Mesh->Primitives) {
						MeshIndices += Range.IndexCount;
						if (MeshIndices > MaximumRenderViewportMeshIndices) return false;
					}
					Object.Visual = {Mesh->Item, Mesh->Mesh, Mesh->Material, true, std::move(Mesh->Primitives)};
					if (Animation && Mesh->Skeleton.IsValid()) {
						const auto Pose = Animation->GetPose(Mesh->Item.Object);
						if (Pose && Pose->SkinPalette && Pose->SkeletonCompatibilityId.Bytes == Mesh->Skeleton.Bytes) {
							if (++Rigs > MaximumRenderViewportRigs) return false;
							Object.Pose = RenderAnimationPoseUpdate{
								.Object = Mesh->Item.Object, .SourceMesh = Mesh->Mesh, .PoseRevision = Pose->PoseRevision,
								.Palette = {Mesh->Skeleton, Pose->SkinPalette},
							};
						}
					}
				} else if (auto PartValue = std::dynamic_pointer_cast<Part>(Child)) {
					const auto Item = ExtractItem(PartValue, Child->GetObjectId(), Diagnostic, nullptr, true);
					if (!Item) continue;
					++Primitives;
					Object.Visual = {*Item, std::nullopt, BuildMaterial(*Item)};
				} else continue;
				if (Primitives > MaximumRenderViewportPrimitives || Scene.Objects.size() >= MaximumRenderViewportObjects)
					return false;
				Object.Visual.Item.CastShadow = false;
				Scene.Objects.push_back(std::move(Object));
			}
			return true;
		};
		if (!Extract(Extract, Viewport, 1)) return std::nullopt;
		std::ranges::sort(Scene.Objects, {}, [](const auto &Object) { return Object.Visual.Item.Object; });
		return Scene;
	}

	bool SameViewportScene(const RenderViewportScene &Left, const RenderViewportScene &Right) {
		return Left.Viewport == Right.Viewport && Left.World == Right.World && Left.Geometry == Right.Geometry && Left.Camera == Right.Camera &&
			Left.Width == Right.Width && Left.Height == Right.Height && Left.AssetRevision == Right.AssetRevision &&
			std::ranges::equal(Left.Objects, Right.Objects, [](const auto &A, const auto &B) {
				const auto &First = A.Visual;
				const auto &Second = B.Visual;
				return First.Item == Second.Item && First.Mesh == Second.Mesh && First.Material == Second.Material &&
					First.Visible == Second.Visible && bool(First.Primitives) == bool(Second.Primitives) &&
					(!First.Primitives || *First.Primitives == *Second.Primitives) && bool(A.Pose) == bool(B.Pose) &&
					(!A.Pose || A.Pose->PoseRevision == B.Pose->PoseRevision);
			});
	}

	RenderPublisher::RenderPublisher(RenderDirtyAccumulator *DirtyAccumulator)
		: Dirty(DirtyAccumulator ? DirtyAccumulator : &RenderDirtyAccumulator::Get()),
		  DirtyConsumer(Dirty->CreateConsumer()) {
		PendingAnimationObjects.reserve(64);
		const auto *Setting=std::getenv("GARGANTUAN_RENDER_MESH_LOD");MeshLodEnabled=Setting && std::string_view(Setting)=="1";
	}

	RenderPublisher::~RenderPublisher() {
		ClearVisualDependencies();
		if (Dirty) Dirty->ReleaseConsumer(DirtyConsumer);
	}

	void RenderPublisher::SetSpatialResolver(std::shared_ptr<SemanticSpatialResolver> Resolver) {
		if (SpatialResolver.lock() == Resolver) return;
		SpatialResolver = std::move(Resolver);
		RequestFullResync();
	}

	void RenderPublisher::ClearVisualDependencies() {
		for (auto &[Object, Dependency] : VisualDependencies) {
			(void)Object;
			if (Dependency.PoseConnection) Dependency.PoseConnection->Disconnect();
		}
		VisualDependencies.clear();
		VisualSourceDependents.clear();
		VisualAssetDependents.clear();
	}

	void RenderPublisher::UnindexVisual(ObjectId Object) {
		const auto Found = VisualDependencies.find(Object);
		if (Found == VisualDependencies.end()) return;
		if (Found->second.PoseConnection) Found->second.PoseConnection->Disconnect();
		for (const auto Source : Found->second.Sources) {
			if (auto Dependents = VisualSourceDependents.find(Source); Dependents != VisualSourceDependents.end()) {
				std::erase(Dependents->second, Object);
				if (Dependents->second.empty()) VisualSourceDependents.erase(Dependents);
			}
		}
		for (const auto &Reference : Found->second.Assets) {
			if (auto Dependents = VisualAssetDependents.find(Reference); Dependents != VisualAssetDependents.end()) {
				std::erase(Dependents->second, Object);
				if (Dependents->second.empty()) VisualAssetDependents.erase(Dependents);
			}
		}
		VisualDependencies.erase(Found);
	}

	bool RenderPublisher::IndexVisual(const std::shared_ptr<AttachmentMesh> &Value) {
		if (!Value || Value->GetDestroyed() || Value->IsDestroying()) return false;
		const auto Object = Value->GetObjectId();
		if (!Object.IsValid() || ObjectRegistry::Get().Lookup(Object).get() != Value.get()) return false;
		UnindexVisual(Object);
		if (VisualDependencies.size() >= MaximumVisualAttachments) return false;
		VisualDependency Dependency;
		Dependency.Sources.push_back(Object);
		std::vector<std::shared_ptr<Attachment>> RequiredAnchors;
		auto Parent = Value->GetParent();
		bool OwnerFound = false;
		for (std::size_t Depth = 0; Parent && *Parent && Depth < MaximumVisualAncestry; ++Depth) {
			if (auto Anchor = std::dynamic_pointer_cast<Attachment>(*Parent)) {
				Dependency.Sources.push_back(Anchor->GetObjectId());
				RequiredAnchors.push_back(std::move(Anchor));
			}
			if (auto Part = std::dynamic_pointer_cast<BasePart>(*Parent)) {
				OwnerFound = true;
				Dependency.Sources.push_back(Part->GetObjectId());
				if (auto Rig = std::dynamic_pointer_cast<MeshPart>(Part))
					if (!Rig->GetMesh().empty()) Dependency.Assets.push_back(Rig->GetMesh());
				break;
			}
			Parent = (*Parent)->GetParent();
		}
		if (Parent && *Parent && !OwnerFound) return false;
		if (!Value->GetMesh().empty()) Dependency.Assets.push_back(Value->GetMesh());
		if (!Value->GetMaterial().empty()) Dependency.Assets.push_back(Value->GetMaterial());
		else if (auto Model = Value->GetDataModel()) {
			const auto Service = Model->FindService("AssetService");
			if (auto Assets = Service ? std::dynamic_pointer_cast<AssetService>(*Service) : nullptr)
				if (auto Mesh = Assets->ResolveMeshResource(Value->GetMesh());
					Mesh && Mesh->Value.Primitives) {
					if (Mesh->Value.Primitives->size() > AssetLimits::MaximumMeshSubmeshes) return false;
					for (const auto &Primitive : *Mesh->Value.Primitives)
						if (Primitive.Material)
							Dependency.Assets.push_back(AssetReference::FromAssetId(*Primitive.Material).Value);
				}
		}
		if (Dependency.Assets.size() > MaximumVisualAssetDependencies) return false;
		// The editor may register only the visual lazily. Register its bounded
		// parent Attachment chain before resolving the visual so ancestor CFrame
		// and JointPath signals invalidate the resolver's dependent entry.
		if (auto Spatial = SpatialResolver.lock())
			for (auto It = RequiredAnchors.rbegin(); It != RequiredAnchors.rend(); ++It)
				Spatial->ObserveAttachment(*It);
		for (const auto Source : Dependency.Sources)
			VisualSourceDependents[Source].push_back(Object);
		for (const auto &Reference : Dependency.Assets)
			VisualAssetDependents[Reference].push_back(Object);
		VisualDependencies.emplace(Object, std::move(Dependency));
		return true;
	}

	void RenderPublisher::ConnectVisualPose(const std::shared_ptr<AttachmentMesh> &Value) {
		if (!Value || Value->GetDestroyed() || Value->IsDestroying()) return;
		const auto Object = Value->GetObjectId();
		auto Found = VisualDependencies.find(Object);
		if (Found == VisualDependencies.end() || Found->second.PoseConnection) return;
		// Initial resolution is already in the publication being built. Observe
		// later pose changes only after extraction, so it cannot queue a stale
		// first-frame transform dirty mark behind the captured dirty version.
		Found->second.PoseConnection = Value->GetPropertyChangedSignal("WorldCFrame")->Connect(
			[this, Object](std::monostate) {
				if (Scope.IsValid()) Dirty->Mark(Scope, Object, RenderUpdateDomain::Transform);
			}
		);
	}

	std::shared_ptr<const std::vector<RenderReflectionProbeState>> RenderPublisher::BuildReflectionProbes(
		const WorldRoot &World, std::vector<RenderExtractionDiagnostic> &Diagnostics
	) {
		const auto Model = World.GetDataModel();
		const auto Service = Model ? Model->FindService("AssetService") : std::nullopt;
		const auto Assets = Service ? std::dynamic_pointer_cast<AssetService>(*Service) : nullptr;
		std::vector<RenderReflectionProbeState> Probes;
		Probes.reserve(std::min(World.GetReflectionProbes().size(), MaximumRenderReflectionProbes));
		// Source lookup is bounded even when a world contains many incomplete
		// authoring placeholders. Only coherent probes consume the publication cap.
		constexpr std::size_t MaximumInspectedProbes = MaximumRenderReflectionProbes * 8;
		std::size_t Inspected = 0;
		for (const auto &[Id, WeakProbe] : World.GetReflectionProbes()) {
			const auto Probe = WeakProbe.lock();
			if (!Probe || Probe->GetDestroyed() || Probe->IsDestroying() || !Probe->GetProbeEnabled()) continue;
			if (Inspected++ == MaximumInspectedProbes) {
				Diagnostics.push_back({RenderExtractionIssue::PublicationOverflow, Id,
					"[Environment:ReflectionProbe] World exceeds the 256 probe source inspection limit"});
				break;
			}
			auto Pose = Probe->GetProbeCFrame();
			auto Parent = Probe->GetParent();
			std::shared_ptr<BasePart> Owner;
			while (Parent && !dynamic_cast<const WorldRoot *>(Parent->get())) {
				if (!Owner) Owner = std::dynamic_pointer_cast<BasePart>(*Parent);
				Parent = (*Parent)->GetParent();
			}
			if (!Parent || Parent->get() != &World) continue;
			if (Owner) {
				LocalLightOwners.insert(Owner->GetObjectId());
				Pose = Owner->GetRenderCFrame() * Pose;
			}
			RenderReflectionProbeState State{
				.Object = Id, .Position = Pose.Position, .Rotation = Pose.Rotation,
				.HalfSize = Probe->GetProbeSize() * 0.5f, .CaptureOffset = Probe->GetProbeCaptureOffset(),
				.BlendDistance = Probe->GetProbeBlendDistance(), .Intensity = Probe->GetProbeIntensity(),
				.Priority = Probe->GetProbePriority(), .BoxProjection = Probe->GetProbeBoxProjection(),
			};
			const std::array References{Probe->GetProbePositiveX(), Probe->GetProbeNegativeX(), Probe->GetProbePositiveY(),
				Probe->GetProbeNegativeY(), Probe->GetProbePositiveZ(), Probe->GetProbeNegativeZ()};
			bool Valid = Assets != nullptr;
			for (std::size_t Face = 0; Valid && Face < References.size(); ++Face) {
				const auto Record = Assets->GetAsset(References[Face]);
				const auto *Image = Record && Record->Asset ? std::get_if<ImportedImage>(Record->Asset.get()) : nullptr;
				const auto Resource = Record && Record->Kind == AssetKind::Image && Image && Image->Width == Image->Height &&
					(Record->State == AssetState::Ready || Record->State == AssetState::Stale) ?
					Assets->ResolveImage(References[Face]) : std::nullopt;
				if (!Resource || (State.Source.FaceDimension && State.Source.FaceDimension != Resource->Width) ||
					Resource->Width != Resource->Height) { Valid = false; break; }
				State.Source.FaceDimension = Resource->Width;
				State.Source.Faces[Face] = {Resource->Texture, Resource->TextureRevision};
			}
			if (Valid && IsValidReflectionProbe(State)) {
				if (Probes.size() == MaximumRenderReflectionProbes) {
					Diagnostics.push_back({RenderExtractionIssue::PublicationOverflow, Id,
						"[Environment:ReflectionProbe] World exceeds the 32 coherent probe publication limit"});
					break;
				}
				Probes.push_back(State);
			}
			else Diagnostics.push_back({RenderExtractionIssue::InvalidEnvironment, Id,
				"[Environment:ReflectionProbe] Incoherent source or invalid influence pose; using other probes and global Sky"});
		}
		if (Probes.empty()) return nullptr;
		if (PublishedEnvironment.ReflectionProbes && *PublishedEnvironment.ReflectionProbes == Probes)
			return PublishedEnvironment.ReflectionProbes;
		return std::make_shared<const std::vector<RenderReflectionProbeState>>(std::move(Probes));
	}

	RenderEnvironmentState RenderPublisher::BuildEnvironmentState(
		const WorldRoot &World, std::vector<RenderExtractionDiagnostic> &Diagnostics
	) {
		RenderEnvironmentState Result;
		LocalLightOwners.clear();
		Result.ReflectionProbes = BuildReflectionProbes(World, Diagnostics);
		std::vector<RenderLocalLightState> Lights;
		const auto &Members = World.GetLocalLights();
		Lights.reserve(std::min(Members.size(), MaximumRenderLocalLights));
		bool InvalidLightReported = false;
		std::size_t Considered = 0;
		for (const auto &[Id, WeakLight] : Members) {
			const auto Light = WeakLight.lock();
			if (!Light || Light->GetDestroyed() || Light->IsDestroying() || !Light->GetLightEnabled() ||
				Light->GetLightIntensity() == 0.0f) continue;
			std::shared_ptr<BasePart> Owner;
			auto Parent = Light->GetParent();
			while (Parent && !dynamic_cast<const WorldRoot *>(Parent->get())) {
				if (!Owner) Owner = std::dynamic_pointer_cast<BasePart>(*Parent);
				Parent = (*Parent)->GetParent();
			}
			if (!Parent || Parent->get() != &World) continue;
			if (Considered == MaximumRenderLocalLights) {
				Diagnostics.push_back({RenderExtractionIssue::PublicationOverflow, Id,
					"[Environment:LocalLight] World exceeds the 512 light publication limit"});
				break;
			}
			++Considered;
			auto Frame = Light->GetLightCFrame();
			if (Owner) {
				LocalLightOwners.insert(Owner->GetObjectId());
				Frame = Owner->GetRenderCFrame() * Frame;
			}
			const auto Forward = Frame.GetLookVector();
			const auto ForwardLength = glm::length(Forward);
			if (!IsFinite(Frame.Position) || glm::any(glm::greaterThan(glm::abs(Frame.Position),
					glm::vec3(MaximumLocalLightCoordinate))) || !std::isfinite(ForwardLength) || ForwardLength < 1.0e-6f) {
				if (!InvalidLightReported) {
					Diagnostics.push_back({RenderExtractionIssue::InvalidEnvironment, Id,
						"[Environment:LocalLight] Skipping a light with an invalid world transform"});
					InvalidLightReported = true;
				}
				continue;
			}
			RenderLocalLightState State{
				.Object = Id,
				.Position = Frame.Position,
				.Direction = Forward / ForwardLength,
				.Color = static_cast<glm::vec3>(Light->GetLightColor()),
				.Intensity = Light->GetLightIntensity(),
				.Range = Light->GetLightRange(),
				.ShadowEnabled = Light->GetLightShadows(),
				.ShadowPriority = Light->GetLightShadowPriority(),
			};
			if (const auto *Spot = dynamic_cast<const SpotLight *>(Light.get())) {
				const auto Angles = Spot->GetLightConeAngles();
				State.Kind = RenderLocalLightKind::Spot;
				State.InnerConeCosine = std::cos(glm::radians(Angles.GetX()));
				State.OuterConeCosine = std::cos(glm::radians(Angles.GetY()));
			}
			Lights.push_back(State);
		}
		if (!Lights.empty()) {
			if (PublishedEnvironment.LocalLights && *PublishedEnvironment.LocalLights == Lights)
				Result.LocalLights = PublishedEnvironment.LocalLights;
			else Result.LocalLights = std::make_shared<const std::vector<RenderLocalLightState>>(std::move(Lights));
		}
		auto DataModelValue = World.GetDataModel();
		if (!DataModelValue) return Result;

		auto LightingService = DataModelValue->FindService("Lighting");
		auto LightingValue = LightingService ? std::dynamic_pointer_cast<Lighting>(*LightingService) : nullptr;
		if (!LightingValue) return Result;

		const auto Sun = ComputeEnvironmentSunState(
			LightingValue->GetClockTime(), LightingValue->GetBrightness(), LightingValue->GetSunColor()
		);
		Result.AmbientColor = static_cast<glm::vec3>(LightingValue->GetAmbient());
		Result.SunDirection = Sun.Direction;
		Result.SunColor = Sun.Color;
		Result.SunIntensity = Sun.Intensity;
		Result.ExposureMultiplier = ComputeEnvironmentExposure(LightingValue->GetExposureCompensation());
		Result.EnvironmentColor = static_cast<glm::vec3>(LightingValue->GetEnvironmentColor());
		Result.EnvironmentRotation = LightingValue->GetEnvironmentRotation();
		Result.IblIntensity = LightingValue->GetIblIntensity();
		ExtractRenderEffects(*LightingValue, Result);
		Result.DirectionalShadows.CascadeCount = static_cast<std::uint32_t>(LightingValue->GetShadowCascadeCount());
		Result.DirectionalShadows.Distance = LightingValue->GetShadowDistance();
		Result.ToneMapping = LightingValue->GetToneMapping() == Enums::ToneMappingMode::Reinhard ?
			RenderToneMapping::Reinhard : RenderToneMapping::Filmic;
		Result.Fog = {
			.Enabled = LightingValue->GetFogEnabled(),
			.Color = static_cast<glm::vec3>(LightingValue->GetFogColor()),
			.Start = LightingValue->GetFogStart(),
			.End = LightingValue->GetFogEnd(),
			.SkyEnabled = LightingValue->GetFogSkyEnabled(),
			.HorizonAngle = LightingValue->GetFogHorizonAngle(),
		};

		std::vector<std::shared_ptr<Sky>> EnabledSkies;
		for (const auto &Child : LightingValue->GetChildren()) {
			auto SkyValue = std::dynamic_pointer_cast<Sky>(Child);
			if (SkyValue && !SkyValue->GetDestroyed() && !SkyValue->IsDestroying() && SkyValue->GetEnabled())
				EnabledSkies.push_back(std::move(SkyValue));
		}
		std::ranges::sort(EnabledSkies, {}, [](const auto &Value) { return Value->GetObjectId(); });
		if (EnabledSkies.empty()) {
			LastKnownGoodSky.reset();
			return Result;
		}
		const auto &EffectiveSky = EnabledSkies.front();
		if (EnabledSkies.size() > 1)
			Diagnostics.push_back({
				.Issue = RenderExtractionIssue::InvalidSky,
				.Object = EffectiveSky->GetObjectId(),
				.Message =
					"[Environment:Sky] Multiple enabled direct Sky children found; the lowest ObjectId is effective",
			});

		auto AssetServiceValue = DataModelValue->FindService("AssetService");
		auto Assets = AssetServiceValue ? std::dynamic_pointer_cast<AssetService>(*AssetServiceValue) : nullptr;
		const std::array<std::string, 6> References{
			EffectiveSky->GetSkyboxPositiveX(),
			EffectiveSky->GetSkyboxNegativeX(),
			EffectiveSky->GetSkyboxPositiveY(),
			EffectiveSky->GetSkyboxNegativeY(),
			EffectiveSky->GetSkyboxPositiveZ(),
			EffectiveSky->GetSkyboxNegativeZ(),
		};
		RenderSkyState Candidate;
		bool Valid = Assets != nullptr;
		for (std::size_t Index = 0; Valid && Index < References.size(); ++Index) {
			const auto Record = Assets->GetAsset(References[Index]);
			const auto *Image = Record && Record->Asset ? std::get_if<ImportedImage>(Record->Asset.get()) : nullptr;
			const auto Available = Record && (Record->State == AssetState::Ready || Record->State == AssetState::Stale);
			const auto Resource = Record && Record->Kind == AssetKind::Image && Available && Image &&
										  Image->Width != 0 && Image->Width == Image->Height
									  ? Assets->ResolveImage(References[Index])
									  : std::nullopt;
			if (!Resource || !Resource->Texture.IsValid() || Resource->TextureRevision == 0 ||
				Resource->Width != Resource->Height || Resource->Width != Image->Width ||
				(Candidate.FaceDimension != 0 && Candidate.FaceDimension != Resource->Width)) {
				Valid = false;
				break;
			}
			Candidate.FaceDimension = Resource->Width;
			Candidate.Faces[Index] = {Resource->Texture, Resource->TextureRevision};
		}

		if (Valid) {
			Result.Sky = Candidate;
			LastKnownGoodSky = PublishedSky{EffectiveSky->GetObjectId(), Candidate};
			return Result;
		}

		Diagnostics.push_back({
			.Issue = RenderExtractionIssue::InvalidSky,
			.Object = EffectiveSky->GetObjectId(),
			.Message =
				"[Environment:Sky] Effective Sky is incomplete, unavailable, non-square, or dimension-mismatched",
		});
		const bool LastKnownGoodResident =
			LastKnownGoodSky && std::ranges::all_of(LastKnownGoodSky->State.Faces, [&](const RenderSkyFaceState &Face) {
				const auto Existing = PublishedTextures.find(Face.Texture);
				return Existing != PublishedTextures.end() && Existing->second.Revision == Face.ContentRevision &&
					   Existing->second.Width == LastKnownGoodSky->State.FaceDimension &&
					   Existing->second.Height == LastKnownGoodSky->State.FaceDimension;
			});
		if (LastKnownGoodResident && LastKnownGoodSky->Source == EffectiveSky->GetObjectId()) {
			Result.Sky = LastKnownGoodSky->State;
			Diagnostics.push_back({
				.Issue = RenderExtractionIssue::InvalidSky,
				.Object = EffectiveSky->GetObjectId(),
				.Message = "[Environment:Sky] Retaining the last-known-good coherent Sky",
			});
		} else
			LastKnownGoodSky.reset();
		return Result;
	}

	void RenderPublisher::SetUiFrame(RenderUiFrame UiFrame, ObjectId Source, std::uint64_t SourceGeneration) {
		SetUiFrame(std::make_shared<const RenderUiFrame>(std::move(UiFrame)), Source, SourceGeneration);
	}

	void RenderPublisher::SetUiFrame(
		std::shared_ptr<const RenderUiFrame> UiFrame,
		ObjectId Source,
		std::uint64_t SourceGeneration
	) {
		if (!UiFrame) throw std::invalid_argument("Render publisher requires an immutable UI frame");
		std::size_t Bytes = 0;
		for (const auto &Batch : UiFrame->Batches)
			Bytes = AddBounded(
				Bytes,
				AddBounded(
					sizeof(RenderUiBatch),
					AddBounded(
						MultiplyBounded(Batch.Vertices.size(), sizeof(RenderUiVertex)),
						MultiplyBounded(Batch.Indices.size(), sizeof(std::uint32_t))
					)
				)
			);
		CommittedUi = UiFrame;
		UiSource = Source;
		UiSourceGeneration = SourceGeneration;
		PendingUi = std::move(UiFrame);
		PendingUiGeometryBytes = Bytes;
		CurrentUiGeometryBytes=Bytes;
		if (Scope.IsValid()) Dirty->MarkUi(Scope, Bytes);
	}

	void RenderPublisher::SetViewportScenes(std::shared_ptr<const RenderViewportScenes> Scenes) {
		if (CommittedViewports == Scenes) return;
		if (Scenes && Scenes->size() > MaximumRenderViewports)
			throw std::invalid_argument("Render publisher requires a bounded immutable viewport list");
		CommittedViewports = std::move(Scenes);
		ViewportsChanged = true;
	}

	void RenderPublisher::FitPendingPreparedTextures() {
		if (AddBounded(PendingUiGeometryBytes, PendingTextureBytes) <= Dirty->GetLimits().MaximumUiBytes) return;
		std::size_t RawBytes = 0;
		for (const auto &Value : PendingTextureCreates) if (Value.Pixels) RawBytes = AddBounded(RawBytes, Value.Pixels->size());
		for (const auto &Value : PendingTextureUpdates) if (Value.Pixels) RawBytes = AddBounded(RawBytes, Value.Pixels->size());
		const auto Limit = Dirty->GetLimits().MaximumUiBytes;
		auto Remaining = Limit - std::min(Limit, AddBounded(RawBytes, PendingUiGeometryBytes));
		std::size_t Retained = 0;
		const auto Fit = [&](auto &Value) {
			if (!Value.PreparedViews) return;
			const auto Bytes = PreparedTextureBytes(*Value.PreparedViews);
			if (Bytes <= Remaining) { Remaining -= Bytes; Retained += Bytes; return; }
			Value.PreparedViews.reset();
			if (auto Found = PublishedTextures.find(Value.Texture); Found != PublishedTextures.end() &&
				Found->second.Revision == Value.Revision) Found->second.PreparedViews.reset();
			if (PreparedTextureFallbacks != std::numeric_limits<std::uint64_t>::max()) ++PreparedTextureFallbacks;
		};
		for (auto &Value : PendingTextureCreates) Fit(Value);
		for (auto &Value : PendingTextureUpdates) Fit(Value);
		PendingTextureBytes = AddBounded(RawBytes, Retained);
	}

	void RenderPublisher::FitPreparedTexturePublication(RenderPublication &Publication, std::size_t Limit) {
		// No optional payload can be discarded in an ordinary publication. The
		// caller still performs its mandatory complete publication-bound check.
		const auto Prepared = [](const auto &Value) { return bool(Value.PreparedViews); };
		if (std::ranges::none_of(Publication.TextureCreates, Prepared) &&
			std::ranges::none_of(Publication.TextureUpdates, Prepared)) return;
		const auto Total = EstimatePublicationBytes(Publication);
		if (Total <= Limit) return;
		std::size_t Optional = 0;
		for (const auto &Value : Publication.TextureCreates) if (Value.PreparedViews)
			Optional = AddBounded(Optional, PreparedTextureBytes(*Value.PreparedViews));
		for (const auto &Value : Publication.TextureUpdates) if (Value.PreparedViews)
			Optional = AddBounded(Optional, PreparedTextureBytes(*Value.PreparedViews));
		// Saturation retains the previous safe all-optional fallback. The caller
		// always rechecks the complete publication after this optional fitting.
		const auto Raw = Total == std::numeric_limits<std::size_t>::max() ? Total : Total - Optional;
		auto Remaining = Limit - std::min(Limit, Raw);
		const auto Fit = [&](auto &Value) {
			if (!Value.PreparedViews) return;
			const auto Bytes = PreparedTextureBytes(*Value.PreparedViews);
			if (Bytes <= Remaining) { Remaining -= Bytes; return; }
			Value.PreparedViews.reset();
			if (PreparedTextureFallbacks != std::numeric_limits<std::uint64_t>::max()) ++PreparedTextureFallbacks;
		};
		for (auto &Value : Publication.TextureCreates) Fit(Value);
		for (auto &Value : Publication.TextureUpdates) Fit(Value);
	}

	void RenderPublisher::SetUiTextureChanges(
		std::vector<RenderTextureCreate> Creates,
		std::vector<RenderTextureUpdate> Updates,
		std::vector<RenderTextureRemove> Removes
	) {
		if (!PendingTextureCreates.empty() || !PendingTextureUpdates.empty() || !PendingTextureRemoves.empty())
			throw std::logic_error("Render publisher accepts one coherent UI texture change set per publication");
		const auto PreviousTextures = PublishedTextures;
		auto NextTextures = PublishedTextures;
		std::unordered_set<RenderTextureIdentity, RenderTextureIdentityHash> TouchedTextures;
		std::unordered_map<RenderTextureIdentity, std::size_t, RenderTextureIdentityHash> OperationCounts;
		std::unordered_map<RenderTextureIdentity, RenderTextureUpdate, RenderTextureIdentityHash> LastUpdates;
		TouchedTextures.reserve(Creates.size() + Updates.size() + Removes.size());
		for (const auto &Create : Creates) {
			const auto PixelBytes = GetRenderTexturePixelBytes(Create.Format);
			const auto Expected = static_cast<std::size_t>(Create.Width) * Create.Height * PixelBytes;
			if (!Create.Texture.IsValid() || Create.Revision == 0 || Create.Width == 0 || Create.Height == 0 ||
				PixelBytes == 0 || !Create.Pixels || Create.Pixels->size() != Expected ||
				(Create.PreparedViews && (Create.Format != RenderTextureFormat::Rgba8Unorm ||
					!ValidateRenderPreparedTextureViews(*Create.PreparedViews, Create.Width, Create.Height))) ||
				NextTextures.contains(Create.Texture))
				throw std::invalid_argument("Render publisher rejects an invalid or duplicate UI texture creation");
			NextTextures.emplace(Create.Texture, PublishedTexture{
				Create.Revision, Create.Width, Create.Height, Create.Format, Create.Pixels, Create.PreparedViews});
			TouchedTextures.insert(Create.Texture);
			++OperationCounts[Create.Texture];
		}
		for (const auto &Update : Updates) {
			auto Existing = NextTextures.find(Update.Texture);
			const auto PixelBytes = Existing == NextTextures.end() ? 0u : GetRenderTexturePixelBytes(Existing->second.Format);
			const auto Expected = static_cast<std::size_t>(Update.Width) * Update.Height * PixelBytes;
			if (Existing == NextTextures.end() || Update.Revision <= Existing->second.Revision ||
				Update.X > Existing->second.Width || Update.Y > Existing->second.Height ||
				Update.Width > Existing->second.Width - Update.X || Update.Height > Existing->second.Height - Update.Y ||
				PixelBytes == 0 || !Update.Pixels || Update.Pixels->size() != Expected)
				throw std::invalid_argument("Render publisher rejects an invalid UI texture update");
			if (Update.PreparedViews && (Existing->second.Format != RenderTextureFormat::Rgba8Unorm ||
				Update.X != 0 || Update.Y != 0 || Update.Width != Existing->second.Width || Update.Height != Existing->second.Height ||
				!ValidateRenderPreparedTextureViews(*Update.PreparedViews, Update.Width, Update.Height)))
				throw std::invalid_argument("[Renderer:PreparedTexture] Prepared views require a valid complete source update");
			auto Pixels = std::make_shared<std::vector<std::uint8_t>>(*Existing->second.Pixels);
			for (std::uint32_t Row = 0; Row < Update.Height; ++Row) {
				const auto SourceOffset = static_cast<std::size_t>(Row) * Update.Width * PixelBytes;
				const auto DestinationOffset =
					(static_cast<std::size_t>(Update.Y + Row) * Existing->second.Width + Update.X) * PixelBytes;
				std::copy_n(Update.Pixels->data() + SourceOffset, static_cast<std::size_t>(Update.Width) * PixelBytes,
					Pixels->data() + DestinationOffset);
			}
			Existing->second.Revision = Update.Revision;
			Existing->second.Pixels = std::shared_ptr<const std::vector<std::uint8_t>>(std::move(Pixels));
			Existing->second.PreparedViews = Update.PreparedViews;
			TouchedTextures.insert(Update.Texture);
			++OperationCounts[Update.Texture];
			LastUpdates[Update.Texture] = Update;
		}
		for (const auto &Remove : Removes) {
			if (!NextTextures.erase(Remove.Texture))
				throw std::invalid_argument("Render publisher rejects a stale UI texture removal");
			TouchedTextures.insert(Remove.Texture);
			++OperationCounts[Remove.Texture];
		}

		std::vector<RenderTextureIdentity> OrderedTouched(TouchedTextures.begin(), TouchedTextures.end());
		std::ranges::sort(OrderedTouched);
		std::size_t Bytes = 0;
		for (const auto Texture : OrderedTouched) {
			const auto Previous = PreviousTextures.find(Texture);
			const auto Next = NextTextures.find(Texture);
			if (Previous == PreviousTextures.end() && Next != NextTextures.end()) {
				const auto &Value = Next->second;
				PendingTextureCreates.push_back({Texture, Value.Revision, Value.Width, Value.Height, Value.Format, Value.Pixels, Value.PreparedViews});
				Bytes = AddBounded(Bytes, Value.Pixels ? Value.Pixels->size() : 0);
			} else if (Previous != PreviousTextures.end() && Next == NextTextures.end()) {
				PendingTextureRemoves.push_back({Texture});
			} else if (Previous != PreviousTextures.end() && Next != NextTextures.end()) {
				if (OperationCounts.at(Texture) == 1 && LastUpdates.contains(Texture)) {
					PendingTextureUpdates.push_back(LastUpdates.at(Texture));
					Bytes = AddBounded(Bytes, LastUpdates.at(Texture).Pixels ? LastUpdates.at(Texture).Pixels->size() : 0);
				} else {
					const auto &Value = Next->second;
					PendingTextureUpdates.push_back({Texture, Value.Revision, 0, 0, Value.Width, Value.Height, Value.Pixels, Value.PreparedViews});
					Bytes = AddBounded(Bytes, Value.Pixels ? Value.Pixels->size() : 0);
				}
			}
		}
		const auto RawBytes = Bytes;
		PublishedTextures = std::move(NextTextures);
		for (const auto Texture : OrderedTouched) {
			const auto Next = PublishedTextures.find(Texture);
			if (Next == PublishedTextures.end() || !Next->second.PreparedViews) continue;
			for (const auto &View : *Next->second.PreparedViews) {
				Bytes = AddBounded(Bytes, sizeof(View));
				Bytes = AddBounded(Bytes, MultiplyBounded(View.Mips.size(), sizeof(RenderPreparedTextureMip)));
				if (View.Bytes) Bytes = AddBounded(Bytes, View.Bytes->size());
			}
		}
		PendingTextureBytes = Bytes;
		// Mandatory-byte scheduling estimate only. Optional selection waits for
		// the final UI input at Publish; no candidate is irreversibly dropped here.
		if (Scope.IsValid()) Dirty->MarkUi(Scope, RawBytes);
	}

	void RenderPublisher::SetAssetMeshChanges(
		std::vector<RenderMeshCreate> Creates,
		std::vector<RenderMeshRemove> Removes
	) {
		if (!PendingAssetMeshCreates.empty() || !PendingAssetMeshRemoves.empty())
			throw std::logic_error("Render publisher accepts one coherent asset mesh change set per publication");
		for (const auto &Remove : Removes) {
			if (!Remove.Mesh.IsValid() || !PublishedAssetMeshes.erase(Remove.Mesh))
				throw std::invalid_argument("Render publisher rejects a stale asset mesh removal");
			PendingAssetMeshRemoves.push_back(Remove);
		}
		for (const auto &Create : Creates) {
			if (!Create.Mesh.IsValid() || Create.TopologyRevision == 0 || Create.VertexRevision == 0 ||
				!Create.Vertices || Create.Vertices->empty() || !Create.HasIndexData() || !Create.GetIndexCount() || Create.GetIndexCount() % 3 ||
				PublishedAssetMeshes.contains(Create.Mesh))
				throw std::invalid_argument("Render publisher rejects an invalid or duplicate asset mesh creation");
			if (!Create.AreIndicesInRange(Create.Vertices->size()))
				throw std::invalid_argument("Render publisher rejects an out-of-range asset mesh index");
			if (Create.SkinInfluences) {
				if (!Create.Skeleton.IsValid() || Create.SkeletonJointCount == 0 ||
					Create.SkeletonJointCount > MaximumRenderSkinPaletteEntries ||
					Create.SkinInfluences->size() != Create.Vertices->size())
					throw std::invalid_argument("Render publisher rejects incoherent asset skin metadata");
			} else if (Create.Skeleton.IsValid() || Create.SkeletonJointCount != 0) {
				throw std::invalid_argument("Render publisher rejects skeleton metadata without skin influences");
			}
			PublishedAssetMeshes.emplace(Create.Mesh, PublishedAssetMesh{
				Create.TopologyRevision, Create.VertexRevision, Create.Vertices, Create.Indices, Create.Bounds,
				Create.SkinInfluences, Create.Skeleton, Create.SkeletonJointCount, Create.Indices16
			});
			PendingAssetMeshCreates.push_back(Create);
		}
	}

	void RenderPublisher::SetAnimationPoseChanges(
		std::span<const RenderAnimationPoseState> Updates,
		std::span<const RenderAnimationPoseRemove> Removes
	) {
		auto HasPending = [&](ObjectId Object) {
			const auto Position = std::lower_bound(
				PendingAnimationObjects.begin(), PendingAnimationObjects.end(), Object);
			return Position != PendingAnimationObjects.end() && *Position == Object;
		};
		auto AddPending = [&](ObjectId Object) {
			PendingAnimationObjects.insert(std::lower_bound(
				PendingAnimationObjects.begin(), PendingAnimationObjects.end(), Object), Object);
		};
		for (const auto &Update : Updates) {
			const auto &Pose = Update.Pose;
			if (auto Object = ObjectRegistry::Get().Lookup(Pose.Object);
				Object && ViewportFrame::FindContaining(*Object)) {
				if (AnimationPoses.erase(Pose.Object) && !HasPending(Pose.Object)) AddPending(Pose.Object);
				continue;
			}
			if (!Pose.Object.IsValid() || !Pose.SourceMesh.IsValid() || Pose.PoseRevision == 0 ||
				Update.TopologyRevision == 0 || !Pose.Palette.Skeleton.IsValid() || !Pose.Palette.Entries ||
				Pose.Palette.Entries->empty() || Pose.Palette.Entries->size() > MaximumRenderSkinPaletteEntries ||
				HasPending(Pose.Object))
				throw std::invalid_argument("Render publisher rejects an invalid or duplicate animation pose update");
			for (const auto &Entry : *Pose.Palette.Entries)
				if (!IsFinite(Entry.PositionMatrix) || !IsFinite(Entry.NormalMatrix))
				throw std::invalid_argument("Render publisher rejects a non-finite animation palette");
			if (Pose.Mode == RenderAnimationSkinningMode::GpuPalette) {
				if (Pose.PosedMesh.IsValid() || Update.Vertices || Update.Indices)
					throw std::invalid_argument("Render publisher rejects CPU mesh data in a GPU palette pose");
			} else {
				if (!Pose.PosedMesh.IsValid() || Pose.SourceMesh == Pose.PosedMesh || !Update.Vertices ||
					Update.Vertices->empty() || !Update.Indices || Update.Indices->empty())
					throw std::invalid_argument("Render publisher rejects an incomplete CPU fallback pose");
				for (const auto &Vertex : *Update.Vertices)
					if (!IsFinite(Vertex.Position) || !IsFinite(Vertex.Normal) || !IsFinite(Vertex.Tangent))
						throw std::invalid_argument("Render publisher rejects non-finite CPU-skinned vertices");
				for (const auto Index : *Update.Indices) if (Index >= Update.Vertices->size())
					throw std::invalid_argument("Render publisher rejects an out-of-range animated mesh index");
			}
			if (const auto Existing = AnimationPoses.find(Pose.Object); Existing != AnimationPoses.end() &&
				Pose.PoseRevision <= Existing->second.Pose.PoseRevision)
				throw std::invalid_argument("Render publisher rejects a stale animation pose revision");
			AnimationPoses.insert_or_assign(Pose.Object, Update);
			AddPending(Pose.Object);
		}
		for (const auto &Remove : Removes) {
			if (!Remove.Object.IsValid() || HasPending(Remove.Object))
				throw std::invalid_argument("Render publisher rejects an invalid or duplicate animation pose removal");
			if (AnimationPoses.erase(Remove.Object) == 0 && !CommittedAnimationPoses.contains(Remove.Object))
				continue;
			AddPending(Remove.Object);
		}
	}

	RenderPublicationPtr RenderPublisher::PublishPresentation(std::uint32_t Width, std::uint32_t Height) {
		AssertAuthoritativeMutation("Application presentation publication");
		if (!Width || !Height || LastPublicationId == std::numeric_limits<RenderPublicationId>::max())
			throw std::invalid_argument("[Render:Application] Invalid viewport or exhausted publication identity");
		FitPendingPreparedTextures();
		if (AddBounded(PendingUiGeometryBytes, PendingTextureBytes) > Dirty->GetLimits().MaximumUiBytes)
			throw std::length_error("[Render:Application] GUI content exceeds its pending byte limit");
		auto Result = std::make_shared<RenderPublication>();
		Result->Id = LastPublicationId + 1;
		Result->FullResync = FullResyncRequested;
		Result->BaseId = FullResyncRequested ? InvalidRenderPublicationId : LastPublicationId;
		Result->Frame = {Width, Height, 1.0f, BuildCamera({}, Width, Height), {}};
		Result->EnvironmentChanged = FullResyncRequested;
		Result->UiChanged = FullResyncRequested || PendingUi != nullptr;
		if (Result->UiChanged) Result->SharedUi = CommittedUi;
		if (FullResyncRequested || ViewportsChanged) Result->Viewports = CommittedViewports;
		if (FullResyncRequested) {
			for (const auto &[Texture, State] : PublishedTextures)
				Result->TextureCreates.push_back({Texture, State.Revision, State.Width, State.Height, State.Format, State.Pixels, State.PreparedViews});
			std::ranges::sort(Result->TextureCreates, {}, &RenderTextureCreate::Texture);
		} else {
			Result->TextureCreates = PendingTextureCreates;
			Result->TextureUpdates = PendingTextureUpdates;
			Result->TextureRemoves = PendingTextureRemoves;
		}
		FitPreparedTexturePublication(*Result, Dirty->GetLimits().MaximumPublicationBytes);
		if (EstimatePublicationBytes(*Result) > Dirty->GetLimits().MaximumPublicationBytes)
			throw std::length_error("[Render:Application] GUI publication exceeds the renderer limit");
		PendingTextureCreates.clear();
		PendingTextureUpdates.clear();
		PendingTextureRemoves.clear();
		PendingUi.reset();
		PendingTextureBytes = 0;
		PendingUiGeometryBytes = 0;
		ViewportsChanged = false;
		FullResyncRequested = false;
		LastPublicationId = Result->Id;
		return Result;
	}

	RenderPublicationPtr RenderPublisher::Publish(
		const WorldRoot &World,
		const RenderCameraInput &CameraInput,
		std::uint32_t ViewportWidth,
		std::uint32_t ViewportHeight
	) {
		AssertAuthoritativeMutation("RenderPublication extraction");
		terrain::trace::Scope PublicationTrace("RenderPublicationBuild");
		LastProfile = {};
		if (LastPublicationId == std::numeric_limits<RenderPublicationId>::max())
			throw std::overflow_error("RenderPublication identity exhausted and will not roll over");
		const auto Realm = World.GetDataModel();
		if (!Realm || World.GetDestroyed() || World.IsDestroying() || Realm->GetDestroyed() || Realm->IsDestroying())
			throw std::invalid_argument("RenderPublication requires a live WorldRoot and DataModel scope");
		const auto Camera = BuildCamera(CameraInput, ViewportWidth, ViewportHeight);
		std::optional<std::shared_ptr<AssetService>> Assets;
		auto GetAssets = [&]() {
			if (!Assets) Assets = FindAssetService(World);
			return Assets->get();
		};
		const auto BeginVisualAssetObservation = [&] {
			const auto *Service = GetAssets();
			VisualAssetChangeSequence = Service ? Service->ReadChanges(0).NextSequence : 0;
		};

		const auto Activation = World.GetSpatialActivation();
		const auto Coordinates = Realm->GetWorldOrigin() ? World.GetWorldFrame() : std::nullopt;
		if (Realm->GetWorldOrigin() && !Coordinates)
			throw std::invalid_argument("[Render:Coordinates] World has no active coordinate frame");
		if (PublishedWorld != &World || PublishedWorldActivation != Activation || PublishedWorldLifetime.expired() ||
			PublishedRealm.owner_before(Realm) || Realm.owner_before(PublishedRealm)) {
			const auto CurrentScope = Realm->GetObjectId();
			if (!CurrentScope.IsValid()) throw std::invalid_argument("RenderPublication requires a live DataModel scope");
			ClearVisualDependencies();
			VisualAssetChangeSequence = 0;
			VisualIncomplete = false;
			if (Scope.IsValid()) Dirty->ReleaseConsumer(DirtyConsumer, Scope);
			PublishedWorld = &World;
			PublishedWorldLifetime = World.weak_from_this();
			PublishedWorldActivation = Activation;
			PublishedRealm = Realm;
			PublishedGrids.clear();
			PublishedLogicalTiles.clear();PublishedLogicalDescriptors.clear();PublishedLogicalReuse.reset();LastBlockGridDraws=std::make_shared<const RenderTerrainDraws>();
			Scope = CurrentScope;
			FullResyncRequested = true;
			PublishedItems.clear();
			PublishedDeformables.clear();
			CommittedAnimationPoses.clear();
			HasPublishedEnvironment = false;
			LastKnownGoodSky.reset();
		}
		const auto CaptureStart = ProfilingEnabled ? ProfileClock::now() : ProfileClock::time_point{};
		FitPendingPreparedTextures();
		const auto DirtyBatch = Dirty->Capture(Scope, DirtyConsumer);
		// The owner revision is an O(1) availability witness. Observed revision and
		// admitted closure advance only with a committed full publication below.
		if (MeshLodEnabled) {
			const auto *Owner=GetAssets();
			if (Owner!=MeshLodOwner.lock().get() || (Owner && Owner->ReadGeometryPreparationRevision()!=MeshLodObservedRevision)) FullResyncRequested=true;
			if (std::ranges::any_of(DirtyBatch.Records,[&](const auto &Record) {
				if (HasRenderUpdateDomain(Record.Domains,RenderUpdateDomain::Hierarchy) || HasRenderUpdateDomain(Record.Domains,RenderUpdateDomain::Geometry)) return true;
				if (!HasRenderUpdateDomain(Record.Domains,RenderUpdateDomain::Material) ||
					(!NonOpaqueMeshLodObjects.contains(Record.Object) && !(MeshLodDenied && PublishedMeshLodBindings.contains(Record.Object)))) return false;
				const auto Part=std::dynamic_pointer_cast<MeshPart>(ObjectRegistry::Get().Lookup(Record.Object));
				RenderExtractionDiagnostic Diagnostic;const auto Value=Part?ExtractMeshPart(GetAssets(),Part,Diagnostic):std::nullopt;
				if (!Value) return false;
				const bool Opaque=Value->Material.OpacityMode==RenderOpacityMode::Opaque && Value->Primitives &&
					std::ranges::all_of(*Value->Primitives,[](const auto &Range){return Range.Material.OpacityMode==RenderOpacityMode::Opaque;});
				return (NonOpaqueMeshLodObjects.contains(Record.Object) && Opaque) ||
					(MeshLodDenied && PublishedMeshLodBindings.contains(Record.Object) && !Opaque);
			}) || (MeshLodDenied && PendingUi && CurrentUiGeometryBytes<MeshLodDeniedUiBytes)) FullResyncRequested=true;
		}
		if (ProfilingEnabled)
			LastProfile.DirtyCaptureNanoseconds = ProfileNanoseconds(ProfileClock::now() - CaptureStart);
		if (AddBounded(PendingUiGeometryBytes, PendingTextureBytes) > Dirty->GetLimits().MaximumUiBytes) {
			Dirty->RequestFullResync(Scope, "Pending render UI exceeds its byte limit");
			throw std::length_error("Pending render UI exceeds its byte limit");
		}
		std::size_t TerrainBaseBytes{};
		bool TerrainSuppressed{};
		std::shared_ptr<const terrain::RenderState> TerrainBefore;
		const auto BasePublicationLimit=Dirty->GetLimits().MaximumPublicationBytes;
		const auto TerrainPublicationAllowance=terrain::GetCombinedTerrainRenderLimit(World.GetVisualPolicy())-terrain::RenderStage::MaximumBytes;
		const auto TerrainPublicationLimit=AddBounded(BasePublicationLimit,TerrainPublicationAllowance);
		const auto PrepareTerrain = [&](RenderPublication &Publication) {
			FitPreparedTexturePublication(Publication, BasePublicationLimit);
			TerrainBaseBytes=EstimatePublicationBytes(Publication);TerrainBefore=PublishedTerrain;
			const auto Limit=TerrainPublicationLimit;
			const bool SamePhysical=CurrentPhysicalTerrain.has_value()==SuppressedPhysicalTerrain.has_value()&&
				(!CurrentPhysicalTerrain||(!SuppressedPhysicalTerrain->owner_before(*CurrentPhysicalTerrain)&&
					!CurrentPhysicalTerrain->owner_before(*SuppressedPhysicalTerrain)));
			const bool ReusePhysical=!Publication.FullResync&&CurrentTerrain&&SamePhysical&&SuppressedTerrainVariants.lock()==CurrentTerrain&&
				PublishedTerrain&&PublishedTerrain->VisualTiles.empty()&&PublishedTerrain->VisualVariants.empty();
			const auto Suppress = !Publication.FullResync && CurrentTerrain &&
				SuppressedTerrainVariants.lock()==CurrentTerrain&&!SuppressedTerrainBaseline.owner_before(PublishedTerrain)&&
				!PublishedTerrain.owner_before(SuppressedTerrainBaseline)&&
				SamePhysical&&SuppressedTerrainLimit==Limit&&TerrainBaseBytes>=SuppressedTerrainBaseBytes;
			TerrainSuppressed=Suppress;
			auto Chosen=AppendBoundedTerrain(Publication,PublishedTerrain,CurrentTerrain,CurrentPhysicalTerrain,BasePublicationLimit,Limit,Suppress,ReusePhysical);
			if(Chosen)CopyTerrainPublicationWitness(Publication.Frame,CurrentTerrain,*Chosen);
			return Chosen;
		};
		const auto CommitTerrain = [&](std::shared_ptr<const terrain::RenderState> Published) {
			PublishedTerrain = std::move(Published);
			if (PublishedTerrain == CurrentTerrain) {
				SuppressedTerrainVariants.reset();SuppressedTerrainBaseline.reset();SuppressedPhysicalTerrain.reset();
			}
			else if(!TerrainSuppressed) {
				SuppressedTerrainVariants=CurrentTerrain;SuppressedTerrainBaseline=TerrainBefore;
				SuppressedPhysicalTerrain.reset();if(CurrentPhysicalTerrain)SuppressedPhysicalTerrain=*CurrentPhysicalTerrain;
				SuppressedTerrainBaseBytes=TerrainBaseBytes;SuppressedTerrainLimit=TerrainPublicationLimit;
			}
		};

		auto FullResync = [&]() -> RenderPublicationPtr {
			std::shared_ptr<AssetGeometryPreparationSnapshot> MeshSources,MeshAdmission;
			if (MeshLodEnabled) {
				MeshSources=std::make_shared<AssetGeometryPreparationSnapshot>();
				if (GetAssets()) *MeshSources=GetAssets()->CapturePreparedMeshGeometry();
				MeshAdmission=std::make_shared<AssetGeometryPreparationSnapshot>();MeshAdmission->Revision=MeshSources->Revision;
			}
			// MSVC's empty unordered containers allocate buckets/sentinels. Do not
			// construct this optional admission scratch at all in disabled mode.
			std::optional<std::unordered_map<ObjectId,MeshLodBindings>> MeshBindings;
			std::optional<std::unordered_set<ObjectId>> EligibleMeshObjects,NonOpaqueMeshObjects;
			if (MeshLodEnabled) {MeshBindings.emplace();EligibleMeshObjects.emplace();NonOpaqueMeshObjects.emplace();}
			bool MeshDenied=false;
			ClearVisualDependencies();
			auto Snapshot = FullExtractor.Extract(World, CameraInput, ViewportWidth, ViewportHeight);
			auto Result = std::make_shared<RenderPublication>();
			Result->Id = LastPublicationId + 1;
			Result->FullResync = true;
			Result->Diagnostics = Snapshot->Diagnostics;
			const auto Environment = BuildEnvironmentState(World, Result->Diagnostics);
			Result->Frame = {ViewportWidth, ViewportHeight, 1.0f, Camera, Environment};
			Result->Frame.Coordinates = Coordinates;
			Result->Frame.Water = Snapshot->Water;
			ConfigureVisualPreparation(Result->Frame, World);
			Result->Frame.MeshLodEnabled=MeshLodEnabled;
			Result->EnvironmentChanged = true;
			for (const auto &Diagnostic : DirtyBatch.Diagnostics)
				Result->Diagnostics.push_back({RenderExtractionIssue::PublicationOverflow, {}, Diagnostic});
			Result->Creates.reserve(Snapshot->Items.size() + World.SoftBodies.size());
			std::unordered_map<ObjectId, RenderItem> Replacement;
			Replacement.reserve(Snapshot->Items.size() + World.SoftBodies.size());
			std::unordered_map<ObjectId, PublishedDeformable> DeformableReplacement;
			DeformableReplacement.reserve(World.SoftBodies.size());
			for (const auto &Item : Snapshot->Items) {
				Result->Creates.push_back({Item, std::nullopt, BuildMaterial(Item)});
				Replacement.emplace(Item.Object, Item);
			}
			for (const auto &BasePartValue : World.Parts) {
				auto MeshPartValue = std::dynamic_pointer_cast<MeshPart>(BasePartValue);
				if (!MeshPartValue) continue;
				RenderExtractionDiagnostic Diagnostic;
				auto Extracted = ExtractMeshPart(GetAssets(), MeshPartValue, Diagnostic);
				if (!Extracted) {
					Result->Diagnostics.push_back(std::move(Diagnostic));
					continue;
				}
				auto DisplayMesh = Extracted->Mesh;
				if (const auto Animated = AnimationPoses.find(Extracted->Item.Object);
					Animated != AnimationPoses.end() && Animated->second.Pose.SourceMesh == Extracted->Mesh)
					DisplayMesh = Animated->second.Pose.Mode == RenderAnimationSkinningMode::CpuFallback
						? Animated->second.Pose.PosedMesh : Animated->second.Pose.SourceMesh;
				Result->Creates.push_back({Extracted->Item, DisplayMesh, Extracted->Material, true,
					Extracted->Primitives});
				Replacement.emplace(Extracted->Item.Object, Extracted->Item);
				if (MeshLodEnabled && !Extracted->Skeleton.IsValid() && !AnimationPoses.contains(Extracted->Item.Object)) EligibleMeshObjects->insert(Extracted->Item.Object);
			}
			// Discover visual-only socket meshes once per full resync. The limit is above
			// the saved scene object bound and also bounds runtime-only scenes.
			std::vector<std::shared_ptr<Instance>> Pending;
			const auto StructuralVisual = [](const std::shared_ptr<Instance> &Node) {
				if (!Node || dynamic_cast<WorldRoot *>(Node.get()) || dynamic_cast<ViewportFrame *>(Node.get())) return false;
				const auto *Member = dynamic_cast<SpatialDomainMember *>(Node.get());
				return !Member || !Member->HasAssignedRegion();
			};
			Pending.reserve(std::min(World.Children.size(), MaximumVisualTraversal));
			if (World.Children.size() <= MaximumVisualTraversal)
				for (const auto &Child : World.Children) if (StructuralVisual(Child)) Pending.push_back(Child);
			for (const auto &[Id, Weak] : World.GetExplicitSpatialRoots()) {
				if (Pending.size() > MaximumVisualTraversal) break;
				if (auto Root = Weak.lock()) Pending.push_back(std::move(Root));
			}
			std::vector<std::shared_ptr<AttachmentMesh>> Visuals;
			std::size_t Visited = 1;
			bool VisualOverflow = World.Children.size() > MaximumVisualTraversal || Pending.size() > MaximumVisualTraversal;
			while (!Pending.empty() && !VisualOverflow) {
				auto Current = std::move(Pending.back());
				Pending.pop_back();
				if (!Current || ++Visited > MaximumVisualTraversal ||
					Pending.size() + Current->Children.size() > MaximumVisualTraversal) {
					VisualOverflow = true;
					break;
				}
				if (dynamic_cast<ViewportFrame *>(Current.get())) continue;
				if (auto Visual = std::dynamic_pointer_cast<AttachmentMesh>(Current)) {
					if (Visuals.size() >= MaximumVisualAttachments) { VisualOverflow = true; break; }
					Visuals.push_back(std::move(Visual));
				}
				for (auto It = Current->Children.rbegin(); It != Current->Children.rend(); ++It)
					if (StructuralVisual(*It)) Pending.push_back(*It);
			}
			LastProfile.VisualTraversalObjects = Visited;
			if (!Visuals.empty() || VisualOverflow) BeginVisualAssetObservation();
			if (VisualOverflow) {
				VisualIncomplete = true;
				Result->VisualAttachmentsComplete = false;
				Result->Diagnostics.push_back({RenderExtractionIssue::PublicationOverflow, {},
					"AttachmentMesh discovery exceeded the bounded scene or visual limit; all visual attachments were omitted"});
			} else {
				std::ranges::sort(Visuals, {}, [](const auto &Value) { return Value->GetObjectId(); });
				for (const auto &Visual : Visuals) {
					if (!IndexVisual(Visual)) { VisualOverflow = true; break; }
					RenderExtractionDiagnostic Diagnostic;
					auto Extracted = ExtractAttachmentMesh(World, Visual, SpatialResolver.lock(), Diagnostic);
					ConnectVisualPose(Visual);
					if (!Extracted) {
						if (Visual->GetVisible()) Result->Diagnostics.push_back(std::move(Diagnostic));
						continue;
					}
					Result->Creates.push_back({Extracted->Item, Extracted->Mesh,
						Extracted->Material, true, Extracted->Primitives});
					Replacement.emplace(Extracted->Item.Object, Extracted->Item);
				}
				if (VisualOverflow) {
					VisualIncomplete = true;
					Result->VisualAttachmentsComplete = false;
					Result->Diagnostics.push_back({RenderExtractionIssue::PublicationOverflow, {},
						"AttachmentMesh dependency index exceeded its bound; all visual attachments were omitted"});
					for (const auto &Visual : Visuals) Replacement.erase(Visual->GetObjectId());
					std::erase_if(Result->Creates, [&](const RenderObjectCreate &Create) {
						return std::ranges::any_of(Visuals, [&](const auto &Visual) {
							return Visual->GetObjectId() == Create.Item.Object;
						});
					});
					ClearVisualDependencies();
				}
				else VisualIncomplete = false;
			}
			std::vector<std::shared_ptr<DeformableBody>> OrderedDeformables;
			OrderedDeformables.reserve(World.SoftBodies.size());
			for (const auto &Body : World.SoftBodies)
				if (Body) OrderedDeformables.push_back(Body);
			std::ranges::sort(OrderedDeformables, {}, [](const auto &Body) { return Body->GetObjectId(); });
			for (const auto &Body : OrderedDeformables) {
				RenderExtractionDiagnostic Diagnostic;
				auto Extracted = ExtractDeformable(World, Body, Diagnostic);
				if (!Extracted) {
					Result->Diagnostics.push_back(std::move(Diagnostic));
					continue;
				}
				Result->MeshCreates.push_back({
					.Mesh = Extracted->Mesh,
					.TopologyRevision = Extracted->TopologyRevision,
					.VertexRevision = Extracted->VertexRevision,
					.Vertices = Extracted->Vertices,
					.Indices = Extracted->Indices,
					.Bounds = Extracted->Bounds,
				});
				Result->Creates.push_back({
					Extracted->Item, Extracted->Mesh, BuildMaterial(Extracted->Item), Extracted->Visible
				});
				Replacement.emplace(Extracted->Item.Object, Extracted->Item);
				DeformableReplacement.emplace(
					Extracted->Item.Object,
					PublishedDeformable{Extracted->Mesh, Extracted->TopologyRevision, Extracted->VertexRevision}
				);
			}
			std::vector<std::pair<RenderMeshIdentity, PublishedAssetMesh>> OrderedAssetMeshes(
				PublishedAssetMeshes.begin(), PublishedAssetMeshes.end());
			std::ranges::sort(OrderedAssetMeshes, {}, &std::pair<RenderMeshIdentity, PublishedAssetMesh>::first);
			for (const auto &[Identity, Mesh] : OrderedAssetMeshes)
				Result->MeshCreates.push_back({Identity, Mesh.TopologyRevision, Mesh.VertexRevision,
					Mesh.Vertices, Mesh.Indices, Mesh.Bounds, Mesh.SkinInfluences, Mesh.Skeleton,
					Mesh.SkeletonJointCount, Mesh.Indices16});
			std::vector<std::pair<ObjectId, RenderAnimationPoseState>> OrderedAnimationPoses(
				AnimationPoses.begin(), AnimationPoses.end());
			std::ranges::sort(OrderedAnimationPoses, {},
				&std::pair<ObjectId, RenderAnimationPoseState>::first);
			for (const auto &[Object, State] : OrderedAnimationPoses) {
				(void)Object;
				if (State.Pose.Mode == RenderAnimationSkinningMode::CpuFallback)
					Result->MeshCreates.push_back({State.Pose.PosedMesh, State.TopologyRevision,
						State.Pose.PoseRevision, State.Vertices, State.Indices, State.Bounds});
				Result->AnimationPoseUpdates.push_back(State.Pose);
			}
			Result->UiChanged = true;
			Result->SharedUi = CommittedUi;
			Result->Viewports = CommittedViewports;
			std::vector<std::pair<RenderTextureIdentity, PublishedTexture>> OrderedTextures(
				PublishedTextures.begin(), PublishedTextures.end());
			std::ranges::sort(OrderedTextures, {}, &std::pair<RenderTextureIdentity, PublishedTexture>::first);
			for (const auto &[Texture, State] : OrderedTextures)
				Result->TextureCreates.push_back({Texture, State.Revision, State.Width, State.Height, State.Format, State.Pixels, State.PreparedViews});
			const auto Limit = Dirty->GetLimits().MaximumPublicationBytes;
			GridMeshes Grids;
			if (World.HasBlockGrids()) PrepareBlockGrids(World, *Result,
				Limit - std::min(Limit, EstimatePublicationBytes(*Result)), Grids);
			for (const auto &[Object, Grid] : Grids) Replacement.emplace(Object, Grid.Item);
			auto Terrain = PrepareTerrain(*Result);
			if (!Terrain) {
				Dirty->RequestFullResync(Scope, "Render full-resync publication exceeds its byte limit");
				throw std::length_error("Render full-resync publication exceeds its byte limit");
			}
			PrepareBlockGridLods(*Result,Limit-std::min(Limit,EstimatePublicationBytes(*Result)),Grids);
			LogicalTiles Logical;LogicalDescriptors Descriptors;LogicalReuseState LogicalReuse;
			const bool LogicalChanged=PrepareLogicalBlockGrids(World,Grids,*Result,Limit-std::min(Limit,EstimatePublicationBytes(*Result)),Logical,Descriptors,LogicalReuse);
			// All existing mandatory and optional policies have first choice. A whole
			// mesh bundle must fit the ordinary ceiling; Terrain's extra allowance
			// cannot finance it. No fine resource or prepared texture is displaced.
			if (MeshSources) for (const auto &Source:MeshSources->Meshes) {
				const auto Fine=std::ranges::find(Result->MeshCreates,Source.Fine,&RenderMeshCreate::Mesh);
				if (Fine==Result->MeshCreates.end() || Fine->TopologyRevision!=Source.FineRevision || Fine->VertexRevision!=Source.FineRevision || Fine->SkinInfluences ||
					!Source.Levels || Source.Levels->empty()) continue;
				std::vector<std::pair<std::size_t,MeshLodBindings>> Bindings;
				std::size_t Added=0;
				for (std::size_t I=0;I<Result->Creates.size();++I) if (EligibleMeshObjects->contains(Result->Creates[I].Item.Object) && Result->Creates[I].Mesh==Source.Fine) {
					auto Binding=BuildMeshLodBindings(Result->Creates[I],Source);
					if (!Binding) {NonOpaqueMeshObjects->insert(Result->Creates[I].Item.Object);continue;}
					Added=AddBounded(Added,Binding->size()*sizeof(RenderGeometryVariant));
					for (const auto &Level:*Binding) Added=AddBounded(Added,Level.Primitives->size()*sizeof(RenderPrimitiveMaterialState));
					Bindings.emplace_back(I,std::move(Binding));
				}
				if (Bindings.empty()) continue;
				for (const auto &Level:*Source.Levels) Added=AddBounded(Added,sizeof(RenderMeshCreate)+
					Level.Value.Mesh.Vertices->size()*sizeof(RenderVertex)+Level.Value.Mesh.Indices->size()*sizeof(std::uint32_t));
				if (Added>Limit-std::min(Limit,EstimatePublicationBytes(*Result))) {MeshDenied=true;continue;}
				for (const auto &Level:*Source.Levels) Result->MeshCreates.push_back({Level.Mesh,1,1,Level.Value.Mesh.Vertices,Level.Value.Mesh.Indices,Level.Value.Mesh.Bounds});
				for (auto &[Position,Binding]:Bindings) {
					Result->Creates[Position].GeometryVariants=Binding;MeshBindings->emplace(Result->Creates[Position].Item.Object,std::move(Binding));
				}
				MeshAdmission->Meshes.push_back(Source);
			}
			if(EstimatePublicationBytes(*Result)>TerrainPublicationLimit){
				Dirty->RequestFullResync(Scope,"Render full-resync publication exceeds its effective byte limit");
				throw std::length_error("Render full-resync publication exceeds its effective byte limit");
			}
			PublishedItems = std::move(Replacement);
			PublishedMeshLods=std::move(MeshAdmission);MeshLodDenied=MeshDenied;SuppressedMeshLodObjects.clear();
			if (MeshBindings) PublishedMeshLodBindings=std::move(*MeshBindings);else PublishedMeshLodBindings.clear();
			if (NonOpaqueMeshObjects) NonOpaqueMeshLodObjects=std::move(*NonOpaqueMeshObjects);else NonOpaqueMeshLodObjects.clear();
			MeshLodDeniedUiBytes=CurrentUiGeometryBytes;
			MeshLodObservedRevision=MeshSources?MeshSources->Revision:0;
			MeshLodOwner=MeshLodEnabled?*Assets:std::shared_ptr<AssetService>{};
			PublishedGrids = std::move(Grids);
			if(LogicalChanged){PublishedLogicalTiles=std::move(Logical);PublishedLogicalDescriptors=std::move(Descriptors);PublishedLogicalReuse=std::move(LogicalReuse);}
			if(Result->BlockGridDraws)LastBlockGridDraws=Result->BlockGridDraws;
			PublishedDeformables = std::move(DeformableReplacement);
			CommittedAnimationPoses = AnimationPoses;
			PublishedEnvironment = Environment;
			CommitTerrain(std::move(*Terrain));
			HasPublishedEnvironment = true;
			FullResyncRequested = false;
			LastPublicationId = Result->Id;
			++FullResyncCount;
			Dirty->Acknowledge(DirtyBatch);
			PendingUi.reset();
			ViewportsChanged = false;
			PendingTextureCreates.clear();
			PendingTextureUpdates.clear();
			PendingTextureRemoves.clear();
			PendingAssetMeshCreates.clear();
			PendingAssetMeshRemoves.clear();
			PendingAnimationObjects.clear();
			PendingUiGeometryBytes = 0;
			PendingTextureBytes = 0;
			return std::shared_ptr<const RenderPublication>(std::move(Result));
		};

		if (FullResyncRequested || DirtyBatch.FullResyncRequired) return FullResync();
		std::vector<ObjectId> VisualAssetDirty;
		if (!VisualDependencies.empty() || VisualIncomplete) {
			if (const auto *Service = GetAssets()) {
				auto Changes = Service->ReadChanges(VisualAssetChangeSequence);
				VisualAssetChangeSequence = Changes.NextSequence;
				if (Changes.RescanRequired) return FullResync();
				for (const auto &Change : Changes.Changes)
					if (const auto Dependents = VisualAssetDependents.find(Change.Reference);
						Dependents != VisualAssetDependents.end())
						VisualAssetDirty.insert(VisualAssetDirty.end(),
							Dependents->second.begin(), Dependents->second.end());
			}
		}

		const auto ExpansionStart = ProfilingEnabled ? ProfileClock::now() : ProfileClock::time_point{};
		std::vector<std::pair<ObjectId, RenderUpdateDomain>> DirtyObjects;
		DirtyObjects.reserve(DirtyBatch.Records.size() + PendingAnimationObjects.size());
		const bool HasHierarchyChanges = std::ranges::any_of(DirtyBatch.Records, [](const RenderDirtyRecord &Record) {
			return HasRenderUpdateDomain(Record.Domains, RenderUpdateDomain::Hierarchy);
		});
		if (VisualIncomplete && (HasHierarchyChanges || !VisualAssetDirty.empty())) return FullResync();
		if (!HasHierarchyChanges) {
			for (const auto &Record : DirtyBatch.Records) DirtyObjects.emplace_back(Record.Object, Record.Domains);
		} else {
			std::map<ObjectId, RenderUpdateDomain> Expanded;
			for (const auto &Record : DirtyBatch.Records) {
				Expanded[Record.Object] = Expanded[Record.Object] | Record.Domains;
				if (!HasRenderUpdateDomain(Record.Domains, RenderUpdateDomain::Hierarchy)) continue;
				auto Root = ObjectRegistry::Get().Lookup(Record.Object);
				if (!Root) continue;
				auto AddRenderable = [&](const std::shared_ptr<Instance> &Candidate) {
					if (!std::dynamic_pointer_cast<Part>(Candidate) &&
						!std::dynamic_pointer_cast<MeshPart>(Candidate) &&
						!std::dynamic_pointer_cast<AttachmentMesh>(Candidate) &&
						!std::dynamic_pointer_cast<DeformableBody>(Candidate)) return;
					const auto Object = Candidate->GetObjectId();
					Expanded[Object] = Expanded[Object] | RenderUpdateDomain::Transform | RenderUpdateDomain::Material |
						RenderUpdateDomain::Visibility | RenderUpdateDomain::Geometry | RenderUpdateDomain::Hierarchy;
				};
				AddRenderable(Root);
				for (const auto &Descendant : Root->GetDescendants()) AddRenderable(Descendant);
			}
			DirtyObjects.assign(Expanded.begin(), Expanded.end());
			DirtyObjects.reserve(DirtyObjects.size() + PendingAnimationObjects.size());
		}
		// Capture contains unique sorted object IDs, as does the hierarchy expansion map.
		// Only newly appended dependents or animation marks can disturb that order.
		const auto CapturedObjects = DirtyObjects.size();
		if (!VisualSourceDependents.empty()) {
			for (const auto &Record : DirtyBatch.Records)
				if (const auto Dependents = VisualSourceDependents.find(Record.Object);
					Dependents != VisualSourceDependents.end())
					for (const auto Object : Dependents->second) {
						DirtyObjects.emplace_back(Object, Record.Domains | RenderUpdateDomain::Transform);
						++LastProfile.VisualDependencyExpansions;
					}
		}
		for (const auto Object : VisualAssetDirty)
			DirtyObjects.emplace_back(Object, RenderUpdateDomain::Geometry | RenderUpdateDomain::Material);
		for (const auto Object : PendingAnimationObjects)
			DirtyObjects.emplace_back(Object, RenderUpdateDomain::AnimationPose);
		if (CapturedObjects != DirtyObjects.size()) {
			std::ranges::sort(DirtyObjects, {}, &std::pair<ObjectId, RenderUpdateDomain>::first);
			std::size_t Count = 0;
			for (const auto &Entry : DirtyObjects) {
				if (Count && DirtyObjects[Count - 1].first == Entry.first)
					DirtyObjects[Count - 1].second = DirtyObjects[Count - 1].second | Entry.second;
				else
					DirtyObjects[Count++] = Entry;
			}
			DirtyObjects.resize(Count);
		}
		if (ProfilingEnabled)
			LastProfile.DirtyExpansionNanoseconds = ProfileNanoseconds(ProfileClock::now() - ExpansionStart);
		if (DirtyObjects.size() > Dirty->GetLimits().MaximumDistinctObjects) return FullResync();

		const auto ConstructionStart = ProfilingEnabled ? ProfileClock::now() : ProfileClock::time_point{};
		auto Result = std::make_shared<RenderPublication>();
		Result->Id = LastPublicationId + 1;
		Result->BaseId = LastPublicationId;
		Result->VisualAttachmentsComplete = !VisualIncomplete;
		const bool EnvironmentDirty = !HasPublishedEnvironment || !PendingTextureCreates.empty() ||
									  !PendingTextureUpdates.empty() || !PendingTextureRemoves.empty() ||
								  std::ranges::any_of(DirtyBatch.Records, [&](const RenderDirtyRecord &Record) {
									  return HasRenderUpdateDomain(Record.Domains, RenderUpdateDomain::Environment) ||
										  (HasRenderUpdateDomain(Record.Domains, RenderUpdateDomain::Transform) &&
											  LocalLightOwners.contains(Record.Object));
									  });
		Result->Frame = {ViewportWidth, ViewportHeight, 1.0f, Camera, PublishedEnvironment};
		Result->Frame.Coordinates = Coordinates;
		Result->Frame.Water = ExtractWater(World, Result->Diagnostics);
		ConfigureVisualPreparation(Result->Frame, World);
		Result->Frame.MeshLodEnabled=MeshLodEnabled;
		if (EnvironmentDirty) {
			auto Candidate = BuildEnvironmentState(World, Result->Diagnostics);
			if (!HasPublishedEnvironment || !Equal(Candidate, PublishedEnvironment)) {
				Result->Frame.Environment = std::move(Candidate);
				Result->EnvironmentChanged = true;
			}
		}
		for (const auto &Diagnostic : DirtyBatch.Diagnostics)
			Result->Diagnostics.push_back({RenderExtractionIssue::PublicationOverflow, {}, Diagnostic});
		Result->Updates.reserve(DirtyObjects.size());
		if (ProfilingEnabled)
			LastProfile.PublicationConstructionNanoseconds +=
				ProfileNanoseconds(ProfileClock::now() - ConstructionStart);
		std::vector<std::pair<ObjectId, PublishedDeformable>> DeformableCacheUpdates;
		std::vector<ObjectId> DeformableCacheRemoves;
		for (const auto &[Object, Domains] : DirtyObjects) {
			const auto ExtractionStart = ProfilingEnabled ? ProfileClock::now() : ProfileClock::time_point{};
			auto Previous = PublishedItems.find(Object);
			if (PublishedGrids.contains(Object)) continue;
			auto InstanceValue = ObjectRegistry::Get().Lookup(Object);
			auto PartValue = std::dynamic_pointer_cast<Part>(InstanceValue);
			auto MeshPartValue = std::dynamic_pointer_cast<MeshPart>(InstanceValue);
			auto AttachmentMeshValue = std::dynamic_pointer_cast<AttachmentMesh>(InstanceValue);
			auto DeformableValue = std::dynamic_pointer_cast<DeformableBody>(InstanceValue);
			if (AttachmentMeshValue || VisualDependencies.contains(Object)) {
				const bool InWorld = AttachmentMeshValue && !AttachmentMeshValue->GetDestroyed() &&
					!AttachmentMeshValue->IsDestroying() && IsVisualInWorld(*AttachmentMeshValue, World);
				if (!InWorld) {
					UnindexVisual(Object);
					if (Previous != PublishedItems.end()) Result->Removes.push_back({Object});
					continue;
				}
				const bool RefreshIndex = !VisualDependencies.contains(Object) ||
					HasRenderUpdateDomain(Domains, RenderUpdateDomain::Hierarchy) ||
					HasRenderUpdateDomain(Domains, RenderUpdateDomain::Geometry) ||
					HasRenderUpdateDomain(Domains, RenderUpdateDomain::Material);
				// The first attachment reads authoritative assets during extraction. Start its
				// journal cursor before that read so changes racing extraction remain observable.
				if (VisualDependencies.empty() && !VisualIncomplete) BeginVisualAssetObservation();
				if (RefreshIndex && !IndexVisual(AttachmentMeshValue)) {
					VisualIncomplete = true;
					Dirty->RequestFullResync(Scope, "AttachmentMesh dependency index exceeded its bound");
					return FullResync();
				}
				RenderExtractionDiagnostic Diagnostic;
				auto Extracted = ExtractAttachmentMesh(World, AttachmentMeshValue,
					SpatialResolver.lock(), Diagnostic, Previous == PublishedItems.end() ? nullptr : &Previous->second);
				ConnectVisualPose(AttachmentMeshValue);
				if (!Extracted) {
					if (AttachmentMeshValue->GetVisible()) Result->Diagnostics.push_back(std::move(Diagnostic));
					if (Previous != PublishedItems.end()) Result->Removes.push_back({Object});
					continue;
				}
				if (Previous == PublishedItems.end()) Result->Creates.push_back({
					Extracted->Item, Extracted->Mesh, Extracted->Material, true, Extracted->Primitives
				});
				else Result->Updates.push_back({
					Object, Domains, Extracted->Item, Extracted->Mesh,
					Extracted->Material, true, Extracted->Primitives
				});
				continue;
			}
			if (DeformableValue) {
				const bool ShouldRender = !DeformableValue->GetDestroyed() && !DeformableValue->IsDestroying() &&
					IsInWorld(*DeformableValue, World);
				RenderExtractionDiagnostic Diagnostic;
				auto Extracted = ShouldRender ? ExtractDeformable(World, DeformableValue, Diagnostic) : std::nullopt;
				if (ProfilingEnabled)
					LastProfile.FinalStateExtractionNanoseconds +=
						ProfileNanoseconds(ProfileClock::now() - ExtractionStart);
				const auto OperationStart = ProfilingEnabled ? ProfileClock::now() : ProfileClock::time_point{};
				if (!Extracted) {
					if (ShouldRender) Result->Diagnostics.push_back(std::move(Diagnostic));
					if (Previous != PublishedItems.end()) Result->Removes.push_back({Object});
					if (auto Existing = PublishedDeformables.find(Object); Existing != PublishedDeformables.end()) {
						Result->MeshRemoves.push_back({Existing->second.Mesh});
						DeformableCacheRemoves.push_back(Object);
					}
					if (ProfilingEnabled)
						LastProfile.PublicationConstructionNanoseconds +=
							ProfileNanoseconds(ProfileClock::now() - OperationStart);
					continue;
				}

				auto Existing = PublishedDeformables.find(Object);
				if (Previous == PublishedItems.end()) {
					Result->MeshCreates.push_back({
						.Mesh = Extracted->Mesh,
						.TopologyRevision = Extracted->TopologyRevision,
						.VertexRevision = Extracted->VertexRevision,
						.Vertices = Extracted->Vertices,
						.Indices = Extracted->Indices,
						.Bounds = Extracted->Bounds,
					});
					Result->Creates.push_back({
						Extracted->Item, Extracted->Mesh, BuildMaterial(Extracted->Item), Extracted->Visible
					});
				} else {
					if (Existing == PublishedDeformables.end() || Existing->second.Mesh != Extracted->Mesh ||
						Existing->second.TopologyRevision != Extracted->TopologyRevision) {
						Dirty->RequestFullResync(Scope, "Deformable topology cache changed during incremental publication");
						return FullResync();
					}
					if (Existing->second.VertexRevision != Extracted->VertexRevision)
						Result->MeshVertexUpdates.push_back({
							.Mesh = Extracted->Mesh,
							.VertexRevision = Extracted->VertexRevision,
							.FirstVertex = 0,
							.Vertices = Extracted->Vertices,
							.Bounds = Extracted->Bounds,
						});
					Result->Updates.push_back({
						Object, Domains, Extracted->Item, Extracted->Mesh, BuildMaterial(Extracted->Item), Extracted->Visible
					});
				}
				DeformableCacheUpdates.emplace_back(
					Object, PublishedDeformable{Extracted->Mesh, Extracted->TopologyRevision, Extracted->VertexRevision}
				);
				if (ProfilingEnabled)
					LastProfile.PublicationConstructionNanoseconds +=
						ProfileNanoseconds(ProfileClock::now() - OperationStart);
				continue;
			}
			if (MeshPartValue) {
				const bool ShouldRender = !MeshPartValue->GetDestroyed() && !MeshPartValue->IsDestroying() &&
					IsInWorld(*MeshPartValue, World);
				RenderExtractionDiagnostic Diagnostic;
				auto Extracted = ShouldRender ? ExtractMeshPart(GetAssets(), MeshPartValue, Diagnostic, Object,
				Previous == PublishedItems.end() ? nullptr : &Previous->second) : std::nullopt;
				if (ProfilingEnabled)
					LastProfile.FinalStateExtractionNanoseconds +=
						ProfileNanoseconds(ProfileClock::now() - ExtractionStart);
				const auto OperationStart = ProfilingEnabled ? ProfileClock::now() : ProfileClock::time_point{};
				if (!Extracted) {
					if (ShouldRender) Result->Diagnostics.push_back(std::move(Diagnostic));
					if (Previous != PublishedItems.end()) Result->Removes.push_back({Object});
					if (ProfilingEnabled)
						LastProfile.PublicationConstructionNanoseconds +=
							ProfileNanoseconds(ProfileClock::now() - OperationStart);
					continue;
				}
				auto DisplayMesh = Extracted->Mesh;
				if (const auto Animated = AnimationPoses.find(Object);
					Animated != AnimationPoses.end() && Animated->second.Pose.SourceMesh == Extracted->Mesh)
					DisplayMesh = Animated->second.Pose.Mode == RenderAnimationSkinningMode::CpuFallback
						? Animated->second.Pose.PosedMesh : Animated->second.Pose.SourceMesh;
				if (Previous == PublishedItems.end()) Result->Creates.push_back({
					Extracted->Item, DisplayMesh, Extracted->Material, true, Extracted->Primitives
				});
				else Result->Updates.push_back({
					Object, Domains, Extracted->Item, DisplayMesh, Extracted->Material, true, Extracted->Primitives
				});
				if (MeshLodEnabled && PublishedMeshLods && !SuppressedMeshLodObjects.contains(Object) && !Extracted->Skeleton.IsValid() && !AnimationPoses.contains(Object)) {
					const auto Source=std::ranges::find(PublishedMeshLods->Meshes,DisplayMesh,&AssetPreparedMeshResource::Fine);
					if (Source!=PublishedMeshLods->Meshes.end()) {
						const auto Prior=PublishedMeshLodBindings.find(Object);
						const auto Old=Prior==PublishedMeshLodBindings.end()?MeshLodBindings{}:Prior->second;
						if (Previous==PublishedItems.end()) Result->Creates.back().GeometryVariants=BuildMeshLodBindings(Result->Creates.back(),*Source,Old);
						else Result->Updates.back().GeometryVariants=BuildMeshLodBindings(Result->Updates.back(),*Source,Old);
					}
				}
				if (ProfilingEnabled)
					LastProfile.PublicationConstructionNanoseconds +=
						ProfileNanoseconds(ProfileClock::now() - OperationStart);
				continue;
			}
			const bool ShouldRender = PartValue && !PartValue->GetDestroyed() && !PartValue->IsDestroying() &&
				IsInWorld(*PartValue, World);
			if (!ShouldRender) {
				if (ProfilingEnabled)
					LastProfile.FinalStateExtractionNanoseconds +=
						ProfileNanoseconds(ProfileClock::now() - ExtractionStart);
				const auto OperationStart = ProfilingEnabled ? ProfileClock::now() : ProfileClock::time_point{};
				if (Previous != PublishedItems.end()) {
					Result->Removes.push_back({Object});
				}
				if (auto Existing = PublishedDeformables.find(Object); Existing != PublishedDeformables.end()) {
					Result->MeshRemoves.push_back({Existing->second.Mesh});
					DeformableCacheRemoves.push_back(Object);
				}
				if (ProfilingEnabled)
					LastProfile.PublicationConstructionNanoseconds +=
						ProfileNanoseconds(ProfileClock::now() - OperationStart);
				continue;
			}
			RenderExtractionDiagnostic Diagnostic;
			auto Item = ExtractItem(PartValue, Object, Diagnostic,
				Previous == PublishedItems.end() ? nullptr : &Previous->second);
			if (ProfilingEnabled)
				LastProfile.FinalStateExtractionNanoseconds +=
					ProfileNanoseconds(ProfileClock::now() - ExtractionStart);
			const auto OperationStart = ProfilingEnabled ? ProfileClock::now() : ProfileClock::time_point{};
			if (!Item) {
				Result->Diagnostics.push_back(std::move(Diagnostic));
				if (Previous != PublishedItems.end()) {
					Result->Removes.push_back({Object});
				}
				if (ProfilingEnabled)
					LastProfile.PublicationConstructionNanoseconds +=
						ProfileNanoseconds(ProfileClock::now() - OperationStart);
				continue;
			}
			if (Previous == PublishedItems.end()) {
				Result->Creates.push_back({*Item, std::nullopt, BuildMaterial(*Item)});
			} else {
				Result->Updates.push_back({Object, Domains, *Item, std::nullopt, BuildMaterial(*Item)});
			}
			if (ProfilingEnabled)
				LastProfile.PublicationConstructionNanoseconds +=
					ProfileNanoseconds(ProfileClock::now() - OperationStart);
		}
		const auto FinalConstructionStart = ProfilingEnabled ? ProfileClock::now() : ProfileClock::time_point{};
		if (PendingUi) {
			Result->UiChanged = true;
			Result->SharedUi = PendingUi;
		}
		if (ViewportsChanged) {
			static const auto Empty = std::make_shared<const RenderViewportScenes>();
			Result->Viewports = CommittedViewports ? CommittedViewports : Empty;
		}
		for (const auto Object : PendingAnimationObjects) {
			const auto PreviousPose = CommittedAnimationPoses.find(Object);
			const auto CurrentPose = AnimationPoses.find(Object);
			if (PreviousPose == CommittedAnimationPoses.end() && CurrentPose != AnimationPoses.end()) {
				const auto &State = CurrentPose->second;
				if (State.Pose.Mode == RenderAnimationSkinningMode::CpuFallback)
					Result->MeshCreates.push_back({State.Pose.PosedMesh, State.TopologyRevision,
						State.Pose.PoseRevision, State.Vertices, State.Indices, State.Bounds});
				Result->AnimationPoseUpdates.push_back(State.Pose);
			} else if (PreviousPose != CommittedAnimationPoses.end() && CurrentPose == AnimationPoses.end()) {
				if (PreviousPose->second.Pose.Mode == RenderAnimationSkinningMode::CpuFallback)
					Result->MeshRemoves.push_back({PreviousPose->second.Pose.PosedMesh});
				Result->AnimationPoseRemoves.push_back({Object});
			} else if (PreviousPose != CommittedAnimationPoses.end() && CurrentPose != AnimationPoses.end()) {
				const auto &PreviousState = PreviousPose->second;
				const auto &State = CurrentPose->second;
				const bool CpuFallback = State.Pose.Mode == RenderAnimationSkinningMode::CpuFallback;
				if (PreviousState.Pose.Mode != State.Pose.Mode ||
					PreviousState.Pose.SourceMesh != State.Pose.SourceMesh ||
					PreviousState.Pose.Palette.Skeleton != State.Pose.Palette.Skeleton ||
					PreviousState.TopologyRevision != State.TopologyRevision ||
					PreviousState.Pose.Palette.Entries->size() != State.Pose.Palette.Entries->size() ||
					(CpuFallback && (PreviousState.Pose.PosedMesh != State.Pose.PosedMesh ||
						PreviousState.Vertices->size() != State.Vertices->size() ||
						PreviousState.Indices->size() != State.Indices->size()))) {
					FullResyncRequested = true;
					return FullResync();
				}
				if (State.Pose.PoseRevision > PreviousState.Pose.PoseRevision) {
					if (CpuFallback)
						Result->MeshVertexUpdates.push_back({State.Pose.PosedMesh, State.Pose.PoseRevision,
							0, State.Vertices, State.Bounds});
					Result->AnimationPoseUpdates.push_back(State.Pose);
				}
			}
		}
		Result->MeshCreates.insert(Result->MeshCreates.end(), PendingAssetMeshCreates.begin(), PendingAssetMeshCreates.end());
		Result->MeshRemoves.insert(Result->MeshRemoves.end(), PendingAssetMeshRemoves.begin(), PendingAssetMeshRemoves.end());
		Result->TextureCreates = PendingTextureCreates;
		Result->TextureUpdates = PendingTextureUpdates;
		Result->TextureRemoves = PendingTextureRemoves;
		std::vector<ObjectId> MeshBindingDenials;
		// Optional descriptor bytes must not displace a prepared texture or cause
		// mandatory fine state to fail admission. Once stripped, keep that object's
		// omission stable until a fresh full admission, rather than resurrecting it
		// on every transform. Already published coarse resources remain charged.
		std::optional<std::unordered_map<ObjectId,MeshLodBindings>> IncrementalMeshBindings;
		if (MeshLodEnabled) {
			const auto Defer=[&](auto &Object) {
				if (Object.GeometryVariants && Object.Mesh && Object.Mesh->Domain==RenderMeshDomain::Scene) {
					if (!IncrementalMeshBindings) IncrementalMeshBindings.emplace();
					IncrementalMeshBindings->emplace(Object.Item.Object,std::move(Object.GeometryVariants));
				}
			};
			for (auto &Object:Result->Creates) Defer(Object);for (auto &Object:Result->Updates) Defer(Object);
		}
		std::optional<GridMeshes> Grids;
		if (World.HasBlockGrids() || !PublishedGrids.empty()) {
			const auto Limit = Dirty->GetLimits().MaximumPublicationBytes;
			PrepareBlockGrids(World, *Result, Limit - std::min(Limit, EstimatePublicationBytes(*Result)), Grids.emplace());
		}
		auto Terrain = PrepareTerrain(*Result);
		if (!Terrain) {
			Dirty->RequestFullResync(Scope, "Incremental render publication exceeds its byte limit");
			throw std::length_error("Incremental render publication exceeds its byte limit");
		}
		if (Grids) {
			const auto Limit=Dirty->GetLimits().MaximumPublicationBytes;
			PrepareBlockGridLods(*Result,Limit-std::min(Limit,EstimatePublicationBytes(*Result)),*Grids);
		}
		LogicalTiles Logical;LogicalDescriptors Descriptors;LogicalReuseState LogicalReuse;bool LogicalChanged{};
		{
			const auto Limit=Dirty->GetLimits().MaximumPublicationBytes;
			LogicalChanged=PrepareLogicalBlockGrids(World,Grids?*Grids:PublishedGrids,*Result,Limit-std::min(Limit,EstimatePublicationBytes(*Result)),Logical,Descriptors,LogicalReuse);
		}
		if (IncrementalMeshBindings && !IncrementalMeshBindings->empty()) {
			const auto Limit=Dirty->GetLimits().MaximumPublicationBytes;auto Used=EstimatePublicationBytes(*Result);
			const auto Fit=[&](auto &Object) {
				const auto At=IncrementalMeshBindings->find(Object.Item.Object);if (At==IncrementalMeshBindings->end()) return;
				std::size_t Added=At->second->size()*sizeof(RenderGeometryVariant);
				for (const auto &Level:*At->second) Added=AddBounded(Added,Level.Primitives->size()*sizeof(RenderPrimitiveMaterialState));
				if (Added>Limit-std::min(Limit,Used)) MeshBindingDenials.push_back(Object.Item.Object);
				else {Object.GeometryVariants=At->second;Used=AddBounded(Used,Added);}
			};
			for (auto &Object:Result->Creates) Fit(Object);for (auto &Object:Result->Updates) Fit(Object);
		}
		if(EstimatePublicationBytes(*Result)>TerrainPublicationLimit){
			Dirty->RequestFullResync(Scope,"Incremental render publication exceeds its effective byte limit");
			throw std::length_error("Incremental render publication exceeds its effective byte limit");
		}
		if (ProfilingEnabled)
			LastProfile.PublicationConstructionNanoseconds +=
				ProfileNanoseconds(ProfileClock::now() - FinalConstructionStart);
		const auto ReconciliationStart = ProfilingEnabled ? ProfileClock::now() : ProfileClock::time_point{};
		try {
			if (!Result->Creates.empty()) PublishedItems.reserve(PublishedItems.size() + Result->Creates.size());
			for (const auto &Remove : Result->Removes) PublishedItems.erase(Remove.Object);
			if (MeshLodEnabled) {
			SuppressedMeshLodObjects.insert(MeshBindingDenials.begin(),MeshBindingDenials.end());
			if (!MeshBindingDenials.empty()) {MeshLodDenied=true;MeshLodDeniedUiBytes=CurrentUiGeometryBytes;}
			for (const auto &Remove:Result->Removes) SuppressedMeshLodObjects.erase(Remove.Object);
			for (const auto &Remove:Result->Removes) NonOpaqueMeshLodObjects.erase(Remove.Object);
			for (const auto &Remove:Result->Removes) PublishedMeshLodBindings.erase(Remove.Object);
			for (const auto &Create:Result->Creates) {
				if (Create.GeometryVariants && Create.Mesh && Create.Mesh->Domain==RenderMeshDomain::Scene) PublishedMeshLodBindings[Create.Item.Object]=Create.GeometryVariants;
				else PublishedMeshLodBindings.erase(Create.Item.Object);
			}
			for (const auto &Update:Result->Updates) {
				if (Update.GeometryVariants && Update.Mesh && Update.Mesh->Domain==RenderMeshDomain::Scene) PublishedMeshLodBindings[Update.Object]=Update.GeometryVariants;
				else PublishedMeshLodBindings.erase(Update.Object);
			}
			}
			for (const auto &Create : Result->Creates) PublishedItems.emplace(Create.Item.Object, Create.Item);
			for (const auto &Update : Result->Updates) PublishedItems.at(Update.Object) = Update.Item;
			if (Grids) PublishedGrids = std::move(*Grids);
			if(LogicalChanged){PublishedLogicalTiles=std::move(Logical);PublishedLogicalDescriptors=std::move(Descriptors);PublishedLogicalReuse=std::move(LogicalReuse);}
			if(Result->BlockGridDraws)LastBlockGridDraws=Result->BlockGridDraws;
			for (const auto Object : DeformableCacheRemoves) PublishedDeformables.erase(Object);
			for (const auto &[Object, State] : DeformableCacheUpdates)
				PublishedDeformables.insert_or_assign(Object, State);
			for (const auto Object : PendingAnimationObjects) {
				if (const auto Current = AnimationPoses.find(Object); Current != AnimationPoses.end())
					CommittedAnimationPoses.insert_or_assign(Object, Current->second);
				else CommittedAnimationPoses.erase(Object);
			}
			if (Result->EnvironmentChanged) PublishedEnvironment = Result->Frame.Environment;
			HasPublishedEnvironment = true;
		} catch (...) {
			PublishedItems.clear();
			PublishedDeformables.clear();
			CommittedAnimationPoses.clear();
			FullResyncRequested = true;
			throw;
		}
		if (ProfilingEnabled)
			LastProfile.StateCacheReconciliationNanoseconds =
				ProfileNanoseconds(ProfileClock::now() - ReconciliationStart);
		LastPublicationId = Result->Id;
		CommitTerrain(std::move(*Terrain));
		Dirty->Acknowledge(DirtyBatch);
		PendingUi.reset();
		ViewportsChanged = false;
		PendingTextureCreates.clear();
		PendingTextureUpdates.clear();
		PendingTextureRemoves.clear();
		PendingAssetMeshCreates.clear();
		PendingAssetMeshRemoves.clear();
		PendingAnimationObjects.clear();
		PendingUiGeometryBytes = 0;
		PendingTextureBytes = 0;
		return std::shared_ptr<const RenderPublication>(std::move(Result));
	}
}
