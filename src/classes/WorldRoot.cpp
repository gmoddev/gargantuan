#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "BlockGridWorldState.hpp"
#include "gargantuan/blockgrid/Picking.hpp"
#include "gargantuan/classes/ViewportFrame.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/network/SpatialTransferProtection.hpp"
#include "gargantuan/classes/MeshPart.hpp"
#include "gargantuan/classes/JointConstraint.hpp"
#include "gargantuan/classes/WeldConstraint.hpp"
#include "gargantuan/classes/Attachment.hpp"
#include "gargantuan/classes/LocalLight.hpp"
#include "gargantuan/classes/ReflectionProbe.hpp"
#include "gargantuan/classes/WaterBody.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/services/AssetService.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "../runtime/RuntimeWorkDiagnostics.hpp"
#include "../terrain/PhysicsStage.hpp"
#include "../terrain/TerrainMutation.hpp"
#include "../terrain/TerrainRuntime.hpp"
#include "../terrain/SourceResidency.hpp"
#include "../terrain/ThroughputTrace.hpp"
#include "gargantuan/Log.hpp"
#include "gargantuan/render/RenderDirtyAccumulator.hpp"

#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "gargantuan/scripting/StackValue.hpp"

#include <algorithm>
#include <any>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <exception>
#include <limits>
#include <lua.h>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace gargantuan {
	int WorldRoot::ConfigureVisuals(lua_State *L, Instance *Object) {
		auto &Owner = *static_cast<WorldRoot *>(Object);
		const auto Engine = ScriptEngine::Get(L);
		const auto &Security = GetCurrentScriptSecurityContext();
		const auto Issuer = std::dynamic_pointer_cast<Script>(ObjectRegistry::Get().Lookup(Security.IssuingScript));
		if (GetCurrentExecutionDomain() != ExecutionDomain::Main || !Engine || Engine->IsStopping() ||
			Engine->Mode != RuntimeMode::Offline || !Engine->DataModel || Owner.GetDataModel() != Engine->DataModel ||
			Owner.GetDestroyed() || Owner.IsDestroying() || Security.Domain != ScriptExecutionDomain::Server ||
			!Security.HasCapability(ScriptCapability::MutateDataModel) || !Issuer ||
			!Issuer->IsCurrentExecution(Security.ExecutionGeneration) ||
			SpatialRegion::FindAttachedWorld(*Issuer) != Engine->DataModel)
			throw std::runtime_error("[World:Visuals] An authoritative offline server Script execution is required");
		if (!lua_istable(L, 2)) throw std::invalid_argument("[World:Visuals] Expected a bounded options table");
		WorldVisualPolicy Policy;
		std::size_t Count = 0;
		lua_pushnil(L);
		while (lua_next(L, 2)) {
			if (++Count > 16 || lua_type(L, -2) != LUA_TSTRING)
				throw std::invalid_argument("[World:Visuals] Unknown options field");
			std::size_t Size = 0;
			const auto *Text = lua_tolstring(L, -2, &Size);
			const std::string_view Name(Text, Size);
			auto Boolean = [&](bool &Value) {
				if (!lua_isboolean(L, -1)) throw std::invalid_argument("[World:Visuals] Expected boolean option");
				Value = lua_toboolean(L, -1);
			};
			auto Number = [&]() {
				if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1)))
					throw std::invalid_argument("[World:Visuals] Expected finite numerical option");
				return lua_tonumber(L, -1);
			};
			if (Name == "Enabled") Boolean(Policy.Enabled);
			else if (Name == "TerrainLod") Boolean(Policy.TerrainLod);
			else if (Name == "BlockGridLod") Boolean(Policy.BlockGridLod);
			else if (Name == "MaterialBlending") Boolean(Policy.MaterialBlending);
			else if (Name == "HierarchicalTerrain") Boolean(Policy.HierarchicalTerrain);
			else if(Name=="TerrainSurfaceView"){
				if(lua_type(L,-1)!=LUA_TSTRING)throw std::invalid_argument("[World:Visuals] Expected Volume or HybridExterior");
				std::size_t Length{};const auto*Value=lua_tolstring(L,-1,&Length);const std::string_view View(Value,Length);
				if(View=="Volume")Policy.SurfaceView=TerrainSurfaceView::Volume;
				else if(View=="HybridExterior")Policy.SurfaceView=TerrainSurfaceView::HybridExterior;
				else throw std::invalid_argument("[World:Visuals] Expected Volume or HybridExterior");
			}
			else if(Name=="TerrainSurfaceErrorPixels")Policy.TerrainSurfaceErrorPixels=Number();
			else if (Name == "BlockGridLodErrorPixels") Policy.BlockGridLodErrorPixels = Number();
			else if (Name == "MaximumDistance") Policy.MaximumDistance = Number();
			else if (Name == "DetailedDistance") Policy.DetailedDistance = Number();
			else if (Name == "LodEnterDistance") Policy.LodEnterDistance = static_cast<float>(Number());
			else if (Name == "LodExitDistance") Policy.LodExitDistance = static_cast<float>(Number());
			else if (Name == "ResidentGeometryBudget" || Name == "PreparedGeometryBudget" ||
				Name == "TerrainResidentGeometryBudget" || Name == "TerrainPreparedGeometryBudget") {
				const auto Value = Number();
				const auto Maximum = static_cast<double>(Name == "ResidentGeometryBudget" || Name == "TerrainResidentGeometryBudget" ?
					WorldVisualPolicy::MaximumResidentGeometryBudget : Name == "PreparedGeometryBudget" ?
					WorldVisualPolicy::MaximumPreparedGeometryBudget : WorldVisualPolicy::MaximumTerrainPreparedGeometryBudget);
				if (Value < 0 || Value > Maximum || std::floor(Value) != Value)
					throw std::invalid_argument("[World:Visuals] Expected bounded whole byte count");
				if (Name == "ResidentGeometryBudget") Policy.ResidentGeometryBudget = static_cast<std::size_t>(Value);
				else if (Name == "PreparedGeometryBudget") Policy.PreparedGeometryBudget = static_cast<std::size_t>(Value);
				else if (Name == "TerrainResidentGeometryBudget") Policy.TerrainResidentGeometryBudget = static_cast<std::size_t>(Value);
				else Policy.TerrainPreparedGeometryBudget = static_cast<std::size_t>(Value);
			} else throw std::invalid_argument("[World:Visuals] Unknown options field");
			lua_pop(L, 1);
		}
		MutationGateway Gateway;
		const auto Result = Gateway.Apply(ConfigureWorldVisualsCommand{Owner.GetObjectId(), Owner.GetReplicationScopeId(), Policy});
		if (!Result.Succeeded()) throw std::runtime_error(Result.Message);
		return 0;
	}

	struct WorldRoot::TerrainTickets {
		struct Record {
			std::uint64_t Ticket{};
			std::optional<terrain::EditReceipt> Completion;
		};
		std::array<Record, 128> Records;
		bool ProviderFailureLogged{};
	};

	namespace {
		[[nodiscard]] bool HasImpulse(const glm::vec3 &Impulse) {
			return Impulse.x != 0.0f || Impulse.y != 0.0f || Impulse.z != 0.0f;
		}

		[[nodiscard]] SoftBodyQuality ToSoftBodyQuality(Enums::DeformableQuality Quality) {
			switch (Quality) {
				case Enums::DeformableQuality::Low: return SoftBodyQuality::Low;
				case Enums::DeformableQuality::Medium: return SoftBodyQuality::Medium;
				case Enums::DeformableQuality::High: return SoftBodyQuality::High;
				case Enums::DeformableQuality::Automatic: return SoftBodyQuality::Automatic;
			}
			return SoftBodyQuality::Automatic;
		}

		[[nodiscard]] SoftBodyCollisionMode ToSoftBodyCollisionMode(Enums::DeformableCollisionMode Mode) {
			return Mode == Enums::DeformableCollisionMode::None ? SoftBodyCollisionMode::None :
				SoftBodyCollisionMode::RigidPrimitives;
		}

		[[nodiscard]] std::vector<ObjectId> SortedIds(const std::unordered_set<ObjectId> &Ids) {
			std::vector<ObjectId> Result(Ids.begin(), Ids.end());
			std::sort(Result.begin(), Result.end());
			return Result;
		}
	}

	glm::vec3 WorldRoot::GetWindVelocity() const { return WindVelocity; }

	void WorldRoot::SetWindVelocity(glm::vec3 Value) {
		AssertCanMutate();
		if (!std::isfinite(Value.x) || !std::isfinite(Value.y) || !std::isfinite(Value.z) ||
			glm::any(glm::greaterThan(glm::abs(Value), glm::vec3(1000.0f))))
			throw std::invalid_argument("[Physics:Wind] Velocity components must be finite and within [-1000, 1000]");
		ValidatePropertyMutation("WindVelocity", Value);
		if (WindVelocity == Value) return;
		WindVelocity = Value;
		NotifyPropertyCommitted("WindVelocity");
	}

	PhysicsBodyDesc WorldRoot::DescribePart(const BasePart &Part) {
		PhysicsBodyDesc Description{
			.Transform = Part.GetCFrame(),
			.Shape = Part.GetPhysicsShape(),
			.Anchored = Part.GetAnchored(),
			.CanCollide = Part.GetCanCollide(),
			.CanTouch = Part.GetCanTouch(),
			.Density = 0.7f,
			.Kinematic = !Part.GetAnchored() && Part.GetKinematic(),
			.CollisionGroup = static_cast<std::uint16_t>(Part.GetCollisionGroup()),
			.CollisionMask = static_cast<std::uint16_t>(Part.GetCollisionMask()),
			.LinearDamping = Part.GetLinearDamping(),
			.AngularDamping = Part.GetAngularDamping(),
			.GravityScale = Part.GetGravityScale(),
			.SleepEnabled = Part.GetSleepEnabled(),
			.MovingBodyCCD = !Part.GetAnchored() && !Part.GetKinematic() && Part.GetCanCollide() && Part.GetMovingBodyCCD(),
			.Friction = Part.GetFriction(),
			.Restitution = Part.GetRestitution(),
		};
		const auto *Mesh = dynamic_cast<const MeshPart *>(&Part);
		if (!Mesh || Mesh->GetCollisionMode() != Enums::MeshCollisionMode::StaticMesh) return Description;
		if (!Description.Anchored) {
			if (!DynamicMeshFallbackLogged) {
				LOG_WARN(App, "[Physics:Mesh] Unanchored StaticMesh collision uses the inherited Box shape");
				DynamicMeshFallbackLogged = true;
			}
			return Description;
		}
		// The pinned Box3D adapter clamps each mesh scale component below 0.01.
		// Preserve authored geometry alignment by using Box for smaller sizes.
		if (Description.Shape.Size.x < 0.01f || Description.Shape.Size.y < 0.01f ||
			Description.Shape.Size.z < 0.01f) {
			if (!MeshScaleFallbackLogged) {
				LOG_WARN(App, "[Physics:Mesh] StaticMesh size below Box3D scale limit uses the inherited Box shape");
				MeshScaleFallbackLogged = true;
			}
			return Description;
		}
		Description.Shape.Kind = PhysicsShapeKind::StaticTriangleMesh;
		auto DataModelValue = GetDataModel();
		auto Assets = DataModelValue ? std::dynamic_pointer_cast<AssetService>(DataModelValue->GetService("AssetService")) : nullptr;
		auto Collision = Assets ? Assets->ResolveCollisionForMesh(Mesh->GetMesh()) : std::nullopt;
		if (!Collision || !Collision->Value.Positions || !Collision->Value.Indices) return Description;
		Description.Shape.Mesh = std::make_shared<PhysicsTriangleMesh>(PhysicsTriangleMesh{
			.ResourceId = AssetReference::FromAssetId(Collision->Id).Value,
			.ContentRevision = Collision->ContentRevision,
			.Positions = Collision->Value.Positions,
			.Indices = Collision->Value.Indices,
		});
		return Description;
	}

	SoftBodyDefinition WorldRoot::DescribeDeformable(DeformableBody &Body) {
		SoftBodyMaterialDesc Material;
		if (const auto MaterialValue = Body.GetMaterial(); MaterialValue && *MaterialValue &&
			!(*MaterialValue)->GetDestroyed() && !(*MaterialValue)->IsDestroying()) {
			Material = {
				.ParticleMass = (*MaterialValue)->GetParticleMass(),
				.Damping = (*MaterialValue)->GetDamping(),
				.StretchCompliance = (*MaterialValue)->GetStretchCompliance(),
				.BendCompliance = (*MaterialValue)->GetBendCompliance(),
				.ShapeCompliance = (*MaterialValue)->GetShapeCompliance(),
				.VolumeCompliance = (*MaterialValue)->GetVolumeCompliance(),
				.Friction = (*MaterialValue)->GetFriction(),
				.Thickness = (*MaterialValue)->GetThickness(),
				.AirDrag = (*MaterialValue)->GetAirDrag(),
			};
		}

		std::map<std::uint32_t, std::pair<ObjectId, glm::vec3>> AttachmentPositions;
		bool HasRigidTarget = false;
		for (const auto &Candidate : Body.GetDescendants()) {
			auto Attachment = std::dynamic_pointer_cast<SoftBodyAttachment>(Candidate);
			if (!Attachment || !Attachment->GetEnabled() || Attachment->GetVertexIndex() < 0 ||
				Attachment->GetDestroyed() || Attachment->IsDestroying()) continue;
			glm::vec3 TargetPosition = Attachment->GetPosition();
			if (const auto Target = Attachment->GetTarget(); Target) {
				HasRigidTarget = true;
				const auto RigidPart = *Target ? std::dynamic_pointer_cast<BasePart>((*Target)->GetParent().value_or(nullptr)) : nullptr;
				if (!*Target || (*Target)->GetDestroyed() || (*Target)->IsDestroying() || !RigidPart ||
					RigidPart->GetDestroyed() || RigidPart->IsDestroying() ||
					GetEffectiveWorld(**Target).get() != this || GetEffectiveWorld(*RigidPart).get() != this)
					continue;
				TargetPosition = (*Target)->GetWorldCFrame().Position;
				if (!std::isfinite(TargetPosition.x) || !std::isfinite(TargetPosition.y) ||
					!std::isfinite(TargetPosition.z)) continue;
			}
			const auto Vertex = static_cast<std::uint32_t>(Attachment->GetVertexIndex());
			const auto Position = AttachmentPositions.find(Vertex);
			if (Position == AttachmentPositions.end() || Attachment->GetObjectId() < Position->second.first)
				AttachmentPositions[Vertex] = {Attachment->GetObjectId(), TargetPosition};
		}
		std::vector<SoftBodyAttachmentDesc> Attachments;
		if (HasRigidTarget) RigidSoftBodyAttachmentOwners.insert(Body.GetObjectId());
		else RigidSoftBodyAttachmentOwners.erase(Body.GetObjectId());
		Attachments.reserve(AttachmentPositions.size());
		for (const auto &[Vertex, Entry] : AttachmentPositions)
			Attachments.push_back({Vertex, Entry.second});

		const auto Resolution = Body.GetSoftBodyResolution();
		return {
			.Kind = Body.GetSoftBodyKind(),
			.Position = Body.GetPosition(),
			.Size = Body.GetSize(),
			.ResolutionX = Resolution.x,
			.ResolutionY = Resolution.y,
			.ResolutionZ = Resolution.z,
			.Material = Material,
			.Quality = ToSoftBodyQuality(Body.GetQuality()),
			.CollisionMode = ToSoftBodyCollisionMode(Body.GetCollisionMode()),
			.Enabled = Body.GetEnabled(),
			.Attachments = std::move(Attachments),
		};
	}

	PhysicsBodyId WorldRoot::CreatePartBody(const std::shared_ptr<BasePart> &Part) {
		if (!Part || Part->GetDestroyed() || Part->IsDestroying() || !Physics.IsValid()) return {};
		const auto Object = Part->GetObjectId();
		if (auto Existing = PartBodies.find(Object); Existing != PartBodies.end()) {
			if (Physics.IsBodyValid(Existing->second)) return Existing->second;
			AcceptedDynamicBodyCountKnown = false;
			FullDynamicReadbackNeeded = true;
			RemoveDynamicReadback(Object);
			BodyParts.erase(Existing->second);
			PartBodies.erase(Existing);
		}
		const auto Body = Physics.CreateBody(DescribePart(*Part));
		if (!Body.IsValid()) {
			if (std::dynamic_pointer_cast<MeshPart>(Part)) {
				if (FailedMeshUpdatesLogged.insert(Object).second) {
					const auto Failure = Physics.GetCollisionResidency().LastAdmissionFailure;
					LOG_WARN(App, "[Physics:Mesh] Failed to create collision body for %s: %s",
						Part->GetFullName().c_str(), Failure.c_str());
				}
			} else LOG_ERROR(App, "[Physics:Backend] Failed to create body for %s", Part->GetFullName().c_str());
			return {};
		}
		FailedMeshUpdatesLogged.erase(Object);
		bool AddedMembership = false;
		try {
			AddedMembership = PartMembership.insert(Object).second;
			if (AddedMembership) Parts.push_back(Part);
			PartBodies[Object] = Body;
			BodyParts[Body] = Part;
		} catch (...) {
			BodyParts.erase(Body);
			PartBodies.erase(Object);
			if (AddedMembership) {
				erase(Parts, Part);
				PartMembership.erase(Object);
			}
			(void)Physics.DestroyBody(Body);
			throw;
		}
		if (auto State = Physics.GetBodyState(Body)) {
			Part->PublishedPhysicsState = *State;
			if (AcceptedDynamicBodyCountKnown && !State->Description.Anchored) ++AcceptedDynamicBodyCount;
			SyncDynamicReadback(Part, Body);
		} else {
			AcceptedDynamicBodyCountKnown = false;
			FullDynamicReadbackNeeded = true;
		}
		return Body;
	}

	void WorldRoot::RemoveDynamicReadback(ObjectId Object) {
		auto Found = DynamicReadbackPositions.find(Object);
		if (Found == DynamicReadbackPositions.end()) return;
		const auto Index = Found->second;
		const auto Last = DynamicReadback.size() - 1;
		if (Index != Last) {
			DynamicReadback[Index] = std::move(DynamicReadback[Last]);
			DynamicReadbackPositions.find(DynamicReadback[Index].Object)->second = Index;
		}
		DynamicReadback.pop_back();
		DynamicReadbackPositions.erase(Found);
	}

	void WorldRoot::SyncDynamicReadback(const std::shared_ptr<BasePart> &Part, PhysicsBodyId Body) {
		if (!IndexedDynamicReadbackActive) return;
		const auto Object = Part->GetObjectId();
		if (Part->PublishedPhysicsState.Description.Anchored) {
			RemoveDynamicReadback(Object);
			return;
		}
		if (auto Found = DynamicReadbackPositions.find(Object); Found != DynamicReadbackPositions.end()) {
			DynamicReadback[Found->second] = {Object, Body, Part};
			return;
		}
		if (FullDynamicReadbackNeeded) return;
		try {
			DynamicReadback.push_back({Object, Body, Part});
			DynamicReadbackPositions.emplace(Object, DynamicReadback.size() - 1);
		} catch (...) {
			// The authoritative body and Part remain committed. Scan them until a
			// later fixed step can rebuild this derived readback view.
			DynamicReadback.clear();
			DynamicReadbackPositions.clear();
			FullDynamicReadbackNeeded = true;
		}
	}

	void WorldRoot::DeactivateDynamicReadback() {
		const bool HadView = IndexedDynamicReadbackActive ||
			!DynamicReadback.empty() || !DynamicReadbackPositions.empty();
		IndexedDynamicReadbackActive = false;
		if (!HadView) return;
		DynamicReadback.clear();
		DynamicReadbackPositions.clear();
		decltype(DynamicReadback) EmptyReadback;
		DynamicReadback.swap(EmptyReadback);
		try {
			decltype(DynamicReadbackPositions) EmptyPositions;
			DynamicReadbackPositions.swap(EmptyPositions);
		} catch (...) {
			// A failed empty-map allocation leaves cleared buckets, not a live view.
		}
	}

	bool WorldRoot::ShouldIndexDynamicReadback() const {
		if (!AcceptedDynamicBodyCountKnown) return false;
		if (IndexedDynamicReadbackActive)
			return Parts.size() >= ReadbackPolicy.RetirePartCount &&
				AcceptedDynamicBodyCount <= Parts.size() / ReadbackPolicy.RetireDynamicDivisor;
		return Parts.size() >= ReadbackPolicy.ActivatePartCount &&
			AcceptedDynamicBodyCount <= Parts.size() / ReadbackPolicy.ActivateDynamicDivisor;
	}

	void WorldRoot::ReadbackOrderedParts(bool RecountAcceptedDynamics) {
		if (!RecountAcceptedDynamics) {
			if (AcceptedDynamicBodyCountKnown && AcceptedDynamicBodyCount == 0) return;
			for (const auto &Part : Parts) {
				if (!Part || Part->GetDestroyed() || Part->IsDestroying() ||
					Part->PublishedPhysicsState.Description.Anchored) continue;
				auto Found = PartBodies.find(Part->GetObjectId());
				if (Found == PartBodies.end()) continue;
				auto State = Physics.GetBodyState(Found->second);
				if (!State) { AcceptedDynamicBodyCountKnown = false; continue; }
				if (Part->PublishedPhysicsState.Description.Anchored != State->Description.Anchored)
					AcceptedDynamicBodyCountKnown = false;
				Part->PublishedPhysicsState = *State;
			}
			return;
		}
		std::size_t RecountedDynamics = 0;
		bool Complete = true;
		for (const auto &Part : Parts) {
			if (!Part || Part->GetDestroyed() || Part->IsDestroying()) continue;
			auto Found = PartBodies.find(Part->GetObjectId());
			if (Found == PartBodies.end()) continue;
			auto State = Physics.GetBodyState(Found->second);
			if (!State) { Complete = false; continue; }
			Part->PublishedPhysicsState = *State;
			if (!State->Description.Anchored) ++RecountedDynamics;
		}
		AcceptedDynamicBodyCountKnown = Complete;
		if (Complete) AcceptedDynamicBodyCount = RecountedDynamics;
	}

	void WorldRoot::ReadbackDynamicBodies() {
		if (!AcceptedDynamicBodyCountKnown) {
			DeactivateDynamicReadback();
			ReadbackOrderedParts(true);
			FullDynamicReadbackNeeded = !AcceptedDynamicBodyCountKnown;
			if (!AcceptedDynamicBodyCountKnown) return;
		}
		if (!ShouldIndexDynamicReadback()) {
			const bool RecountAcceptedDynamics = FullDynamicReadbackNeeded;
			DeactivateDynamicReadback();
			ReadbackOrderedParts(RecountAcceptedDynamics);
			FullDynamicReadbackNeeded = !AcceptedDynamicBodyCountKnown;
			if (!ShouldIndexDynamicReadback()) return;
		}
		if (!IndexedDynamicReadbackActive) FullDynamicReadbackNeeded = true;
		if (!FullDynamicReadbackNeeded) {
			for (const auto &Record : DynamicReadback) {
				auto Part = Record.Part.lock();
				if (!Part || Part->GetDestroyed() || Part->IsDestroying() ||
					Part->GetObjectId() != Record.Object) {
					FullDynamicReadbackNeeded = true;
					continue;
				}
				auto Found = PartBodies.find(Record.Object);
				if (Found == PartBodies.end() || Found->second != Record.Body) {
					FullDynamicReadbackNeeded = true;
					continue;
				}
				if (auto State = Physics.GetBodyState(Record.Body)) {
					if (Part->PublishedPhysicsState.Description.Anchored != State->Description.Anchored)
						AcceptedDynamicBodyCountKnown = false;
					Part->PublishedPhysicsState = *State;
					if (State->Description.Anchored) FullDynamicReadbackNeeded = true;
				} else FullDynamicReadbackNeeded = true;
			}
			if (!FullDynamicReadbackNeeded) return;
		}
		if (!AcceptedDynamicBodyCountKnown) {
			DeactivateDynamicReadback();
			ReadbackOrderedParts(true);
			FullDynamicReadbackNeeded = !AcceptedDynamicBodyCountKnown;
			if (!ShouldIndexDynamicReadback()) return;
		}

		// Fallback reads the accepted backend state in the original Parts order.
		// Build a replacement view only after every candidate state was available.
		std::vector<DynamicReadbackRecord> Rebuilt;
		std::optional<std::unordered_map<ObjectId, std::size_t>> Positions;
		bool Complete = true;
		try {
			Positions.emplace();
			Rebuilt.reserve(AcceptedDynamicBodyCount);
			Positions->reserve(AcceptedDynamicBodyCount);
		} catch (...) { Complete = false; }
		for (const auto &Part : Parts) {
			if (!Part || Part->GetDestroyed() || Part->IsDestroying() ||
				(Part->PublishedPhysicsState.Description.Anchored && Part->GetAnchored())) continue;
			auto Found = PartBodies.find(Part->GetObjectId());
			if (Found == PartBodies.end()) continue;
			auto State = Physics.GetBodyState(Found->second);
			if (!State) { Complete = false; continue; }
			if (Part->PublishedPhysicsState.Description.Anchored != State->Description.Anchored)
				AcceptedDynamicBodyCountKnown = false;
			Part->PublishedPhysicsState = *State;
			if (State->Description.Anchored || !Complete) continue;
			try {
				Rebuilt.push_back({Part->GetObjectId(), Found->second, Part});
				Positions->emplace(Part->GetObjectId(), Rebuilt.size() - 1);
			} catch (...) { Complete = false; }
		}
		if (Complete && AcceptedDynamicBodyCountKnown) {
			DynamicReadback.swap(Rebuilt);
			DynamicReadbackPositions.swap(*Positions);
			IndexedDynamicReadbackActive = true;
			FullDynamicReadbackNeeded = false;
		} else {
			DeactivateDynamicReadback();
			FullDynamicReadbackNeeded = true;
		}
	}

	SoftBodyId WorldRoot::CreateDeformableBody(const std::shared_ptr<DeformableBody> &Body) {
		if (!Body || Body->GetDestroyed() || Body->IsDestroying() || !Deformables.IsValid()) return {};
		const auto Object = Body->GetObjectId();
		if (auto Existing = DeformableIds.find(Object); Existing != DeformableIds.end()) {
			if (Deformables.IsBodyValid(Existing->second)) return Existing->second;
			IdDeformables.erase(Existing->second);
			DeformableIds.erase(Existing);
		}
		const auto Id = Deformables.CreateBody(DescribeDeformable(*Body));
		if (!Id.IsValid()) {
			LOG_ERROR(App, "[Physics:SoftBody] Failed to create deformable body for %s", Body->GetFullName().c_str());
			return {};
		}
		if (std::find(SoftBodies.begin(), SoftBodies.end(), Body) == SoftBodies.end()) SoftBodies.push_back(Body);
		DeformableIds[Object] = Id;
		IdDeformables[Id] = Body;
		if (auto State = Deformables.GetBodyState(Id)) DeformableStates[Object] = std::move(*State);
		RenderDirtyAccumulator::Get().Mark(
			GetReplicationScopeId(), Object,
			RenderUpdateDomain::Transform | RenderUpdateDomain::Material | RenderUpdateDomain::Visibility |
				RenderUpdateDomain::Geometry | RenderUpdateDomain::DeformableVertices | RenderUpdateDomain::Hierarchy,
			DeformableStates.contains(Object) && DeformableStates.at(Object).Positions ?
				DeformableStates.at(Object).Positions->size() * sizeof(glm::vec3) * 4 : 0
		);
		return Id;
	}

	PhysicsConstraintId WorldRoot::CreateConstraintJoint(const std::shared_ptr<Constraint> &Constraint) {
		if (!Constraint || Constraint->GetDestroyed() || Constraint->IsDestroying() || !Constraint->GetEnabled() ||
			!Physics.IsValid()) return {};
		if (auto Existing = ConstraintJoints.find(Constraint->GetObjectId()); Existing != ConstraintJoints.end())
			return Physics.IsConstraintValid(Existing->second) ? Existing->second : PhysicsConstraintId{};
		auto [PartA, PartB] = Constraint->GetActiveParts();
		if (!PartA || !PartB || PartA == PartB || PartA->GetDestroyed() || PartB->GetDestroyed() ||
			PartA->IsDestroying() || PartB->IsDestroying()) return {};

		const auto ConstraintWorld = GetEffectiveWorld(*Constraint);
		const auto PartAWorld = GetEffectiveWorld(*PartA);
		const auto PartBWorld = GetEffectiveWorld(*PartB);
		if (ConstraintWorld.get() != this || PartAWorld.get() != this || PartBWorld.get() != this) return {};

		const auto BodyA = CreatePartBody(PartA);
		const auto BodyB = CreatePartBody(PartB);
		if (!BodyA.IsValid() || !BodyB.IsValid()) return {};
		const auto Creation = Physics.TryCreateConstraint(Constraint->GetPhysicsConstraint(BodyA, BodyB));
		if (!Creation.Succeeded()) {
			if (FailedConstraintUpdatesLogged.insert(Constraint->GetObjectId()).second)
				LOG_ERROR(App, "[Physics:Constraint] Failed to create constraint for %s: %s",
					Constraint->GetFullName().c_str(), Creation.Operation.Message.c_str());
			return {};
		}
		FailedConstraintUpdatesLogged.erase(Constraint->GetObjectId());
		ConstraintJoints[Constraint->GetObjectId()] = Creation.Constraint;
		return Creation.Constraint;
	}

	bool WorldRoot::MarkPartDirty(ObjectId Object) {
		try {
			return DirtyBodies.insert(Object).second;
		} catch (...) {
			// A failed dirty hint must not lose the committed Part state.
			FullPartScanNeeded = true;
			throw;
		}
	}

	void WorldRoot::TrackPart(const std::shared_ptr<BasePart> &Part) {
		if (!Part || Part->GetDestroyed() || Part->IsDestroying()) return;
		const auto Id = Part->GetObjectId();
		const bool IsMeshPart = dynamic_cast<const MeshPart *>(Part.get()) != nullptr;
		auto MeshCursor = CollisionAssetChangeSequence;
		if (IsMeshPart && TrackedMeshPartCount == 0) {
			// CreatePartBody reads the current asset. Observe only edits made after this admission.
			if (const auto Assets = CollisionAssets.lock()) MeshCursor = Assets->ReadChanges(0).NextSequence;
		}
		// The listener first locks its exact connection and checks Connected. Registration
		// cannot dispatch, and removal and shutdown disconnect before dispatch resumes.
		// A retained callback therefore cannot mark a later admission of the same ObjectId.
		auto MarkDirty = [this, Id](std::monostate) {
			if (!ShuttingDownPhysics) (void)MarkPartDirty(Id);
		};
		auto MarkCFrameDirty = [this, Id](std::monostate) {
			if (!ProfileCFrameDirtyCallback) {
				if (!ShuttingDownPhysics && PublishingPhysicsPart != Id) (void)MarkPartDirty(Id);
				return;
			}
			const auto Start = std::chrono::steady_clock::now();
			++CFrameDirtyProfile.Calls;
			if (!ShuttingDownPhysics && PublishingPhysicsPart != Id) {
				if (MarkPartDirty(Id)) ++CFrameDirtyProfile.NewDirty;
				else ++CFrameDirtyProfile.Coalesced;
			} else ++CFrameDirtyProfile.Suppressed;
			CFrameDirtyProfile.Nanoseconds += static_cast<std::uint64_t>(
				std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - Start).count());
		};

		static constexpr std::array Properties{"Size", "Anchored", "Kinematic", "CanCollide", "CanTouch",
			"CollisionGroup", "CollisionMask", "LinearDamping", "AngularDamping", "GravityScale", "SleepEnabled",
			"MovingBodyCCD", "Friction", "Restitution"};
		static constexpr std::array MeshProperties{"Mesh", "CollisionMode"};
		const bool HasShape = Part->FindProperty("Shape") != nullptr;
		auto [Entry, Inserted] = PhysicsConnections.try_emplace(Id);
		if (!Inserted) return;
		auto &Connections = Entry->second;
		// Keep the sources only during registration, so a failed attempt can remove its own listeners.
		std::array<BaseSignal::Pointer, 2 + Properties.size() + MeshProperties.size()> Sources;
		auto Observe = [&](const char *Name, auto Callback) {
			auto &Source = Sources[Connections.size()];
			Source = Part->GetPropertyChangedSignal(Name);
			// Keep the typed argument check and the lifetime of this exact registration without
			// nesting another std::function inside the signal's type-erased callback.
			struct PartListener {
				decltype(Callback) Mark;
				std::weak_ptr<SignalConnection> Handle;

				void operator()(const std::any &Argument) const {
					const auto Current = Handle.lock();
					if (!Current || !Current->Connected) return;
					if (const auto *Value = std::any_cast<std::monostate>(&Argument)) Mark(*Value);
				}
			};
			// A reused Part may never fire this property between moves. Retire only our old
			// disconnected entries. A foreign copy of the callable owns a different connection.
			std::erase_if(Source->Connections, [](const SignalConnection::Pointer &Prior) {
				if (!Prior || Prior->Connected) return false;
				const auto *Old = Prior->Callback.target<PartListener>();
				return Old && Old->Handle.lock() == Prior;
			});
			auto &Listener = Connections.emplace_back(Source->Connect({}));
			Listener->Callback = PartListener{Callback, Listener};
		};
		try {
			// A successful Connect must never be followed by a throwing vector growth.
			Connections.reserve(1 + Properties.size() + HasShape + (IsMeshPart ? MeshProperties.size() : 0));
			Observe("CFrame", MarkCFrameDirty);
			for (const auto *Name : Properties) Observe(Name, MarkDirty);
			if (HasShape) Observe("Shape", MarkDirty);
			if (IsMeshPart)
				for (const auto *Name : MeshProperties) Observe(Name, MarkDirty);
			if (TrackedParts.emplace(Id, Part).second && IsMeshPart) {
				++TrackedMeshPartCount;
				CollisionAssetChangeSequence = MeshCursor;
			}
		} catch (...) {
			for (std::size_t Index = 0; Index < Connections.size(); ++Index) {
				Connections[Index]->Disconnect();
				std::erase(Sources[Index]->Connections, Connections[Index]);
			}
			PhysicsConnections.erase(Entry);
			throw;
		}
	}

	void WorldRoot::TrackDeformable(const std::shared_ptr<DeformableBody> &Body) {
		if (!Body || Body->GetDestroyed() || Body->IsDestroying()) return;
		const auto Id = Body->GetObjectId();
		TrackedDeformables[Id] = Body;
		if (PhysicsConnections.contains(Id)) return;
		auto MarkDirty = [this, Id](std::monostate) {
			if (!ShuttingDownPhysics && TrackedDeformables.contains(Id)) DirtyDeformables.insert(Id);
		};
		auto &Connections = PhysicsConnections[Id];
		for (const std::string_view Name : {
				 "Enabled", "Position", "Size", "Quality", "CollisionMode", "Material", "ResolutionX",
				 "ResolutionY", "ResolutionZ"
			})
			if (Body->FindProperty(std::string(Name)))
				Connections.push_back(Body->GetPropertyChangedSignal(std::string(Name))->Connect(MarkDirty));
		Connections.push_back(Body->DescendantAdded->Connect([MarkDirty](std::shared_ptr<Instance>) {
			MarkDirty(std::monostate{});
		}));
		Connections.push_back(Body->DescendantRemoved->Connect([MarkDirty](std::shared_ptr<Instance>) {
			MarkDirty(std::monostate{});
		}));
	}

	void WorldRoot::TrackSoftBodyAttachment(const std::shared_ptr<SoftBodyAttachment> &Attachment) {
		if (!Attachment || Attachment->GetDestroyed() || Attachment->IsDestroying()) return;
		auto Owner = std::dynamic_pointer_cast<DeformableBody>(Attachment->FindFirstAncestorWhichIsA("DeformableBody"));
		if (!Owner) return;
		const auto Id = Attachment->GetObjectId();
		const auto OwnerId = Owner->GetObjectId();
		SoftBodyAttachmentOwners[Id] = OwnerId;
		DirtyDeformables.insert(OwnerId);
		if (PhysicsConnections.contains(Id)) return;
		auto MarkDirty = [this, Id](std::monostate) {
			auto Found = SoftBodyAttachmentOwners.find(Id);
			if (!ShuttingDownPhysics && Found != SoftBodyAttachmentOwners.end())
				DirtyDeformables.insert(Found->second);
		};
		auto &Connections = PhysicsConnections[Id];
		for (const std::string_view Name : {"Enabled", "VertexIndex", "Position", "Target"})
			Connections.push_back(Attachment->GetPropertyChangedSignal(std::string(Name))->Connect(MarkDirty));
	}

	void WorldRoot::TrackSoftBodyMaterial(const std::shared_ptr<SoftBodyMaterial> &Material) {
		if (!Material || Material->GetDestroyed() || Material->IsDestroying()) return;
		const auto Id = Material->GetObjectId();
		TrackedSoftBodyMaterials[Id] = Material;
		if (PhysicsConnections.contains(Id)) return;
		auto MarkUsersDirty = [this, Id](std::monostate) {
			if (ShuttingDownPhysics) return;
			for (const auto &[BodyId, WeakBody] : TrackedDeformables) {
				auto Body = WeakBody.lock();
				const auto BodyMaterial = Body ? Body->GetMaterial() : std::nullopt;
				if (BodyMaterial && *BodyMaterial && (*BodyMaterial)->GetObjectId() == Id)
					DirtyDeformables.insert(BodyId);
			}
		};
		auto &Connections = PhysicsConnections[Id];
		for (const std::string_view Name : {
				 "ParticleMass", "Damping", "StretchCompliance", "BendCompliance", "ShapeCompliance",
				 "VolumeCompliance", "Friction", "Thickness", "AirDrag"
			})
			Connections.push_back(Material->GetPropertyChangedSignal(std::string(Name))->Connect(MarkUsersDirty));
	}

	void WorldRoot::TrackConstraint(const std::shared_ptr<Constraint> &Constraint) {
		if (!Constraint || Constraint->GetDestroyed() || Constraint->IsDestroying()) return;
		const auto Id = Constraint->GetObjectId();
		TrackedConstraints[Id] = Constraint;
		if (PhysicsConnections.contains(Id)) return;
		auto MarkDirty = [this, Id](std::monostate) {
			if (!ShuttingDownPhysics && TrackedConstraints.contains(Id)) DirtyConstraints.insert(Id);
		};
		auto &Connections = PhysicsConnections[Id];
		for (const std::string_view Name : {"Enabled", "Attachment0", "Attachment1"})
			Connections.push_back(Constraint->GetPropertyChangedSignal(std::string(Name))->Connect(MarkDirty));
		for (const std::string_view Name : {"Part0", "Part1"})
			if (Constraint->FindProperty(std::string(Name)))
				Connections.push_back(Constraint->GetPropertyChangedSignal(std::string(Name))->Connect(MarkDirty));
		if (std::dynamic_pointer_cast<JointConstraint>(Constraint)) {
			for (const std::string_view Name : {"JointType", "CollideConnected", "EnableLimit", "LowerLimit",
				"UpperLimit", "EnableMotor", "MotorSpeed", "MaximumMotorForce", "RestLength",
				"SpringFrequency", "SpringDamping", "EnableServo", "TargetPosition", "BreakForce", "BreakTorque"})
				Connections.push_back(Constraint->GetPropertyChangedSignal(std::string(Name))->Connect(MarkDirty));
			RefreshJointAttachmentConnections(Constraint);
		}
	}

	void WorldRoot::RefreshJointAttachmentConnections(const std::shared_ptr<Constraint> &Constraint) {
		const auto Id = Constraint->GetObjectId();
		auto &Connections = JointAttachmentConnections[Id];
		for (const auto &Connection : Connections) Connection->Disconnect();
		Connections.clear();
		const auto MarkDirty = [this, Id](std::monostate) {
			if (!ShuttingDownPhysics && TrackedConstraints.contains(Id)) DirtyConstraints.insert(Id);
		};
		for (const auto &Attachment : {Constraint->GetAttachment0(), Constraint->GetAttachment1()}) {
			if (!Attachment || !*Attachment) continue;
			Connections.push_back((*Attachment)->GetPropertyChangedSignal("CFrame")->Connect(MarkDirty));
			Connections.push_back((*Attachment)->GetPropertyChangedSignal("Parent")->Connect(MarkDirty));
		}
	}

	void WorldRoot::RemovePart(const std::shared_ptr<BasePart> &Part, bool PreserveMotion) {
		if (!Part) return;
		const auto Object = Part->GetObjectId();
		erase(Parts, Part);
		PartMembership.erase(Object);
		RemoveDynamicReadback(Object);
		DirtyBodies.erase(Object);
		FailedMeshUpdatesLogged.erase(Object);
		if (TrackedParts.erase(Object) && dynamic_cast<const MeshPart *>(Part.get())) --TrackedMeshPartCount;
		if (auto Connections = PhysicsConnections.find(Object); Connections != PhysicsConnections.end()) {
			for (const auto &Connection : Connections->second) Connection->Disconnect();
			PhysicsConnections.erase(Connections);
		}
		if (auto Found = PartBodies.find(Object); Found != PartBodies.end()) {
			if (AcceptedDynamicBodyCountKnown && !Part->PublishedPhysicsState.Description.Anchored) {
				if (AcceptedDynamicBodyCount > 0) --AcceptedDynamicBodyCount;
				else AcceptedDynamicBodyCountKnown = false;
			}
			BodyParts.erase(Found->second);
			if (Physics.IsBodyValid(Found->second)) {
				auto Result = Physics.DestroyBody(Found->second);
				if (!Result.Succeeded()) LOG_ERROR(App, "[Physics:Backend] Body destruction failed: %s", Result.Message.c_str());
			}
			PartBodies.erase(Found);
		}
		if (!PreserveMotion) {
			Part->PublishedPhysicsState = {};
			Part->AccumulatedImpulse = {};
			Part->AccumulatedAngularImpulse = {};
			Part->AccumulatedForce = {};
			Part->AccumulatedTorque = {};
			Part->AccumulatedPointImpulses.clear();
			Part->PendingLinearVelocity.reset();
			Part->PendingAngularVelocity.reset();
			Part->PendingAwake.reset();
		}
		RemoveInvalidConstraintMappings();
		for (const auto &[Id, _] : TrackedConstraints) DirtyConstraints.insert(Id);
	}

	void WorldRoot::RemoveDeformable(const std::shared_ptr<DeformableBody> &Body) {
		if (!Body) return;
		const auto Object = Body->GetObjectId();
		std::erase(SoftBodies, Body);
		DirtyDeformables.erase(Object);
		RigidSoftBodyAttachmentOwners.erase(Object);
		TrackedDeformables.erase(Object);
		if (auto Connections = PhysicsConnections.find(Object); Connections != PhysicsConnections.end()) {
			for (const auto &Connection : Connections->second) Connection->Disconnect();
			PhysicsConnections.erase(Connections);
		}
		if (auto Found = DeformableIds.find(Object); Found != DeformableIds.end()) {
			IdDeformables.erase(Found->second);
			if (Deformables.IsBodyValid(Found->second)) {
				auto Result = Deformables.DestroyBody(Found->second);
				if (!Result.Succeeded())
					LOG_ERROR(App, "[Physics:SoftBody] Body destruction failed: %s", Result.Message.c_str());
			}
			DeformableIds.erase(Found);
		}
		DeformableStates.erase(Object);
		std::erase_if(SoftBodyAttachmentOwners, [Object](const auto &Entry) { return Entry.second == Object; });
	}

	void WorldRoot::RemoveSoftBodyAttachment(const std::shared_ptr<SoftBodyAttachment> &Attachment) {
		if (!Attachment) return;
		const auto Id = Attachment->GetObjectId();
		if (auto Found = SoftBodyAttachmentOwners.find(Id); Found != SoftBodyAttachmentOwners.end()) {
			DirtyDeformables.insert(Found->second);
			SoftBodyAttachmentOwners.erase(Found);
		}
		if (auto Connections = PhysicsConnections.find(Id); Connections != PhysicsConnections.end()) {
			for (const auto &Connection : Connections->second) Connection->Disconnect();
			PhysicsConnections.erase(Connections);
		}
	}

	void WorldRoot::RemoveSoftBodyMaterial(const std::shared_ptr<SoftBodyMaterial> &Material) {
		if (!Material) return;
		const auto Id = Material->GetObjectId();
		for (const auto &[BodyId, WeakBody] : TrackedDeformables) {
			auto Body = WeakBody.lock();
			const auto BodyMaterial = Body ? Body->GetMaterial() : std::nullopt;
			if (BodyMaterial && *BodyMaterial && (*BodyMaterial)->GetObjectId() == Id)
				DirtyDeformables.insert(BodyId);
		}
		TrackedSoftBodyMaterials.erase(Id);
		if (auto Connections = PhysicsConnections.find(Id); Connections != PhysicsConnections.end()) {
			for (const auto &Connection : Connections->second) Connection->Disconnect();
			PhysicsConnections.erase(Connections);
		}
	}

	void WorldRoot::RemoveConstraint(const std::shared_ptr<Constraint> &Constraint) {
		if (!Constraint) return;
		const auto Object = Constraint->GetObjectId();
		DirtyConstraints.erase(Object);
		FailedConstraintUpdatesLogged.erase(Object);
		TrackedConstraints.erase(Object);
		if (auto Connections = JointAttachmentConnections.find(Object); Connections != JointAttachmentConnections.end()) {
			for (const auto &Connection : Connections->second) Connection->Disconnect();
			JointAttachmentConnections.erase(Connections);
		}
		if (auto Connections = PhysicsConnections.find(Object); Connections != PhysicsConnections.end()) {
			for (const auto &Connection : Connections->second) Connection->Disconnect();
			PhysicsConnections.erase(Connections);
		}
		if (auto Found = ConstraintJoints.find(Object); Found != ConstraintJoints.end()) {
			if (Physics.IsConstraintValid(Found->second)) {
				auto Result = Physics.DestroyConstraint(Found->second);
				if (!Result.Succeeded()) LOG_ERROR(App, "[Physics:Backend] Constraint destruction failed: %s", Result.Message.c_str());
			}
			ConstraintJoints.erase(Found);
		}
	}

	void WorldRoot::ReconcileConstraint(const std::shared_ptr<Constraint> &Constraint) {
		if (!Constraint || Constraint->GetDestroyed() || Constraint->IsDestroying()) return;
		if (std::dynamic_pointer_cast<JointConstraint>(Constraint)) RefreshJointAttachmentConnections(Constraint);
		const auto Object = Constraint->GetObjectId();
		auto [PartA, PartB] = Constraint->GetActiveParts();
		const bool ShouldExist = Constraint->GetEnabled() && PartA && PartB && PartA != PartB &&
			!PartA->GetDestroyed() && !PartB->GetDestroyed() && !PartA->IsDestroying() && !PartB->IsDestroying() &&
			GetEffectiveWorld(*Constraint).get() == this &&
			GetEffectiveWorld(*PartA).get() == this &&
			GetEffectiveWorld(*PartB).get() == this;
		auto Existing = ConstraintJoints.find(Object);
		if (!ShouldExist) {
			if (Existing != ConstraintJoints.end()) {
				if (Physics.IsConstraintValid(Existing->second)) Physics.DestroyConstraint(Existing->second);
				ConstraintJoints.erase(Existing);
			}
			return;
		}

		const auto BodyA = CreatePartBody(PartA);
		const auto BodyB = CreatePartBody(PartB);
		if (!BodyA.IsValid() || !BodyB.IsValid()) {
			DirtyConstraints.insert(Object);
			return;
		}
		const auto Description = Constraint->GetPhysicsConstraint(BodyA, BodyB);
		// JointConstraint owns live tuning. Legacy WeldConstraint retains its
		// historical candidate-first reconciliation and native admission history.
		if (std::dynamic_pointer_cast<JointConstraint>(Constraint) &&
			Existing != ConstraintJoints.end() && Physics.IsConstraintValid(Existing->second) &&
			Physics.UpdateConstraint(Existing->second, Description).Succeeded()) {
			FailedConstraintUpdatesLogged.erase(Object);
			return;
		}
		const auto Replacement = Physics.TryCreateConstraint(Description);
		if (!Replacement.Succeeded()) {
			if (Replacement.Operation.Status == PhysicsOperationStatus::ResourceLimit) {
				// A saturated legacy weld may already match its admitted state.
				// Acknowledge that no-op without changing normal-capacity ordering;
				// changed endpoints still require replacement and remain pending.
				if (std::dynamic_pointer_cast<WeldConstraint>(Constraint) &&
					Existing != ConstraintJoints.end() && Physics.IsConstraintValid(Existing->second) &&
					Physics.UpdateConstraint(Existing->second, Description).Succeeded()) {
					FailedConstraintUpdatesLogged.erase(Object);
					return;
				}
				DirtyConstraints.insert(Object);
			}
			if (FailedConstraintUpdatesLogged.insert(Object).second)
				LOG_ERROR(App, "[Physics:Constraint] Constraint update failed for %s: %s",
					Constraint->GetFullName().c_str(), Replacement.Operation.Message.c_str());
			return;
		}
		FailedConstraintUpdatesLogged.erase(Object);
		if (Existing != ConstraintJoints.end() && Physics.IsConstraintValid(Existing->second))
			Physics.DestroyConstraint(Existing->second);
		ConstraintJoints[Object] = Replacement.Constraint;
	}

	void WorldRoot::ObserveCollisionAssetChanges() {
		// Detached stack worlds are supported native query/prediction fixtures.
		// They cannot own an AssetService, and GetDataModel needs shared ownership.
		if (weak_from_this().expired()) return;
		auto DataModelValue = GetDataModel();
		const auto Previous = CollisionAssets.lock();
		// Keep first service materialization and replacement observable even in a world of primitives.
		if (TrackedMeshPartCount == 0 && Previous && !Previous->GetDestroyed() && !Previous->IsDestroying() &&
			DataModelValue && Previous->GetParent().value_or(nullptr) == DataModelValue) return;
		auto Assets = DataModelValue ? std::dynamic_pointer_cast<AssetService>(DataModelValue->GetService("AssetService")) : nullptr;
		if (Assets != Previous) {
			CollisionAssets = Assets;
			CollisionAssetChangeSequence = 0;
		}
		if (!Assets || TrackedMeshPartCount == 0) return;
		const auto Changes = Assets->ReadChanges(CollisionAssetChangeSequence);
		CollisionAssetChangeSequence = Changes.NextSequence;
		if (Changes.RescanRequired) {
			for (const auto &[Id, WeakPart] : TrackedParts)
				if (std::dynamic_pointer_cast<MeshPart>(WeakPart.lock())) (void)MarkPartDirty(Id);
			return;
		}
		for (const auto &Change : Changes.Changes) {
			if (Change.Kind != AssetKind::Mesh) continue;
			for (const auto &[Id, WeakPart] : TrackedParts) {
				auto Part = std::dynamic_pointer_cast<MeshPart>(WeakPart.lock());
				if (Part && Part->GetMesh() == Change.Reference) (void)MarkPartDirty(Id);
			}
		}
	}

	void WorldRoot::ApplyPendingPhysicsChanges() {
		if (ShuttingDownPhysics || !Physics.IsValid()) return;
		ObserveCollisionAssetChanges();
		// Observing a mesh replacement can dirty a previously idle world.
		if (!FullPartScanNeeded && !GravityDirty && DirtyBodies.empty() &&
			DirtyConstraints.empty() && DirtyDeformables.empty()) return;
		if (GravityDirty) {
			auto Result = Physics.SetGravity({0.0f, -GetGravity(), 0.0f});
			if (Result.Succeeded()) GravityDirty = false;
			else LOG_ERROR(App, "[Physics:Backend] Gravity update failed: %s", Result.Message.c_str());
		}

		std::vector<ObjectId> BodyUpdates;
		if (FullPartScanNeeded) {
			BodyUpdates.reserve(TrackedParts.size());
			for (const auto &[Object, _] : TrackedParts) BodyUpdates.push_back(Object);
			std::sort(BodyUpdates.begin(), BodyUpdates.end());
		} else BodyUpdates = SortedIds(DirtyBodies);
		DirtyBodies.clear();
		FullPartScanNeeded = false;
		const auto Realm=BodyUpdates.empty()?nullptr:GetDataModel();
		const auto Transfer=Realm?Realm->GetSpatialTransferProtection():nullptr;
		for (const auto Object : BodyUpdates) {
			if (Transfer && (Transfer->Reservations.HoldsProvider(Object) || Transfer->Reservations.HoldsMember(Object))) {
				DirtyBodies.insert(Object); continue;
			}
			auto Tracked = TrackedParts.find(Object);
			auto Part = Tracked == TrackedParts.end() ? nullptr : Tracked->second.lock();
			if (!Part || Part->GetDestroyed() || Part->IsDestroying() ||
				GetEffectiveWorld(*Part).get() != this) continue;
			auto Found = PartBodies.find(Object);
			if (Found == PartBodies.end() || !Physics.IsBodyValid(Found->second)) {
				if (!CreatePartBody(Part).IsValid()) (void)MarkPartDirty(Object);
				continue;
			}
			auto Result = Physics.UpdateBody(Found->second, DescribePart(*Part));
			if (!Result.Succeeded()) {
				if (std::dynamic_pointer_cast<MeshPart>(Part)) {
					if (FailedMeshUpdatesLogged.insert(Object).second)
						LOG_WARN(App, "[Physics:Mesh] Collision update failed for %s: %s", Part->GetFullName().c_str(), Result.Message.c_str());
				} else LOG_ERROR(App, "[Physics:Backend] Body update failed for %s: %s", Part->GetFullName().c_str(), Result.Message.c_str());
				(void)MarkPartDirty(Object);
			} else {
				FailedMeshUpdatesLogged.erase(Object);
				if (auto State = Physics.GetBodyState(Found->second)) {
					if (AcceptedDynamicBodyCountKnown) {
						if (!Part->PublishedPhysicsState.Description.Anchored) {
							if (AcceptedDynamicBodyCount > 0) --AcceptedDynamicBodyCount;
							else AcceptedDynamicBodyCountKnown = false;
						}
						if (AcceptedDynamicBodyCountKnown && !State->Description.Anchored)
							++AcceptedDynamicBodyCount;
					}
					Part->PublishedPhysicsState = *State;
					SyncDynamicReadback(Part, Found->second);
				} else {
					AcceptedDynamicBodyCountKnown = false;
					FullDynamicReadbackNeeded = true;
				}
			}
		}

		ApplyPendingDeformableChanges();

		const auto ConstraintUpdates = SortedIds(DirtyConstraints);
		DirtyConstraints.clear();
		for (const auto Object : ConstraintUpdates) {
			auto Tracked = TrackedConstraints.find(Object);
			auto Constraint = Tracked == TrackedConstraints.end() ? nullptr : Tracked->second.lock();
			if (Constraint) ReconcileConstraint(Constraint);
		}
	}

	void WorldRoot::ApplyPendingDeformableChanges() {
		const auto DeformableUpdates = SortedIds(DirtyDeformables);
		DirtyDeformables.clear();
		for (const auto Object : DeformableUpdates) {
			auto Tracked = TrackedDeformables.find(Object);
			auto Body = Tracked == TrackedDeformables.end() ? nullptr : Tracked->second.lock();
			if (!Body || Body->GetDestroyed() || Body->IsDestroying() ||
				GetEffectiveWorld(*Body).get() != this) continue;
			auto Found = DeformableIds.find(Object);
			if (Found == DeformableIds.end() || !Deformables.IsBodyValid(Found->second)) {
				if (!CreateDeformableBody(Body).IsValid()) DirtyDeformables.insert(Object);
				continue;
			}
			const auto Previous = Deformables.GetBodyState(Found->second);
			auto Result = Deformables.UpdateBody(Found->second, DescribeDeformable(*Body));
			if (!Result.Succeeded()) {
				LOG_ERROR(
					App, "[Physics:SoftBody] Body update failed for %s: %s", Body->GetFullName().c_str(),
					Result.Message.c_str()
				);
				DirtyDeformables.insert(Object);
				continue;
			}
			if (auto State = Deformables.GetBodyState(Found->second)) {
				const auto TopologyChanged = Previous && Previous->TopologyRevision != State->TopologyRevision;
				DeformableStates[Object] = *State;
				if (TopologyChanged)
					RenderDirtyAccumulator::Get().RequestFullResync(
						GetReplicationScopeId(), "Deformable topology changed; stable mesh residency was rebuilt"
					);
				RenderDirtyAccumulator::Get().Mark(
					GetReplicationScopeId(), Object,
					RenderUpdateDomain::Transform | RenderUpdateDomain::Material | RenderUpdateDomain::Visibility |
						RenderUpdateDomain::Geometry | RenderUpdateDomain::DeformableVertices,
					State->Positions ? State->Positions->size() * sizeof(glm::vec3) * 4 : 0
				);
			}
		}
	}

	void WorldRoot::RefreshRigidSoftBodyAttachments() {
		// Only admitted bodies participate (at most MaximumSoftBodies). Capture
		// targets after rigid publication; jobs receive copied positions only.
		if (RigidSoftBodyAttachmentOwners.empty()) {
			ApplyPendingDeformableChanges();
			return;
		}
		std::vector<ObjectId> Owners;
		Owners.reserve(DeformableIds.size());
		for (const auto &[Object, Id] : DeformableIds)
			if (RigidSoftBodyAttachmentOwners.contains(Object)) Owners.push_back(Object);
		std::sort(Owners.begin(), Owners.end());
		for (const auto Object : Owners) {
			const auto Tracked = TrackedDeformables.find(Object);
			auto Body = Tracked == TrackedDeformables.end() ? nullptr : Tracked->second.lock();
			if (!Body || Body->GetDestroyed() || Body->IsDestroying() || GetEffectiveWorld(*Body).get() != this) continue;
			const auto Id = DeformableIds.at(Object);
			const auto State = Deformables.GetBodyState(Id);
			const auto Info = Deformables.GetBodyInspection(Id);
			if (!State || !State->Positions || !Info) continue;
			const auto Description = DescribeDeformable(*Body);
			bool Changed = Info->AttachmentCount != Description.Attachments.size();
			for (const auto &Pin : Description.Attachments)
				if (Pin.Vertex >= State->Positions->size() || (*State->Positions)[Pin.Vertex] != Pin.Position) {
					Changed = true;
					break;
				}
			if (Changed) DirtyDeformables.insert(Object);
		}
		ApplyPendingDeformableChanges();
	}

	void WorldRoot::ApplyPendingImpulses() {
		std::optional<std::shared_ptr<network::SpatialTransferProtection>> Transfer;
		for (const auto &Part : Parts) {
			if (!Part || Part->GetDestroyed() || Part->IsDestroying()) continue;
			if (!Part->PendingLinearVelocity && !Part->PendingAngularVelocity && !Part->PendingAwake &&
				!HasImpulse(Part->AccumulatedImpulse) && !HasImpulse(Part->AccumulatedAngularImpulse) &&
				Part->AccumulatedPointImpulses.empty() && !HasImpulse(Part->AccumulatedForce) &&
				!HasImpulse(Part->AccumulatedTorque)) continue;
			if (!Transfer) {
				const auto Realm = GetDataModel();
				Transfer.emplace(Realm ? Realm->GetSpatialTransferProtection() : nullptr);
			}
			if (*Transfer && (*Transfer)->Reservations.HoldsMember(Part->GetObjectId())) continue;
			auto Found = PartBodies.find(Part->GetObjectId());
			if (Found == PartBodies.end()) continue;
			const auto Body = Found->second;
			if (Part->PendingLinearVelocity) {
				(void)Physics.SetLinearVelocity(Body, *Part->PendingLinearVelocity);
				Part->PendingLinearVelocity.reset();
			}
			if (Part->PendingAngularVelocity) {
				(void)Physics.SetAngularVelocity(Body, *Part->PendingAngularVelocity);
				Part->PendingAngularVelocity.reset();
			}
			if (Part->PendingAwake) {
				(void)Physics.SetAwake(Body, *Part->PendingAwake);
				Part->PendingAwake.reset();
			}
			if (HasImpulse(Part->AccumulatedImpulse)) {
				(void)Physics.ApplyLinearImpulse(Body, Part->AccumulatedImpulse);
				Part->AccumulatedImpulse = {};
			}
			if (HasImpulse(Part->AccumulatedAngularImpulse)) {
				(void)Physics.ApplyAngularImpulse(Body, Part->AccumulatedAngularImpulse);
				Part->AccumulatedAngularImpulse = {};
			}
			for (const auto &[Impulse, Position] : Part->AccumulatedPointImpulses)
				(void)Physics.ApplyImpulseAtPosition(Body, Impulse, Position);
			Part->AccumulatedPointImpulses.clear();
			if (HasImpulse(Part->AccumulatedForce)) {
				(void)Physics.ApplyForce(Body, Part->AccumulatedForce);
				Part->AccumulatedForce = {};
			}
			if (HasImpulse(Part->AccumulatedTorque)) {
				(void)Physics.ApplyTorque(Body, Part->AccumulatedTorque);
				Part->AccumulatedTorque = {};
			}
		}
	}

	void WorldRoot::ApplyPendingDeformableForces() {
		for (const auto &Body : SoftBodies) {
			if (!Body || Body->GetDestroyed() || Body->IsDestroying()) continue;
			auto Found = DeformableIds.find(Body->GetObjectId());
			if (Found == DeformableIds.end()) continue;
			if (HasImpulse(Body->AccumulatedForce)) {
				auto Result = Deformables.ApplyForce(Found->second, Body->AccumulatedForce);
				if (Result.Succeeded()) Body->AccumulatedForce = {};
				else LOG_ERROR(App, "[Physics:SoftBody] Force application failed: %s", Result.Message.c_str());
			}
			if (HasImpulse(Body->AccumulatedImpulse)) {
				auto Result = Deformables.ApplyImpulse(Found->second, Body->AccumulatedImpulse);
				if (Result.Succeeded()) Body->AccumulatedImpulse = {};
				else LOG_ERROR(App, "[Physics:SoftBody] Impulse application failed: %s", Result.Message.c_str());
			}
			std::size_t AppliedPointImpulses = 0;
			for (const auto &PointImpulse : Body->AccumulatedPointImpulses) {
				auto Result = Deformables.ApplyImpulseAtPosition(
					Found->second, PointImpulse.Impulse, PointImpulse.Position
				);
				if (!Result.Succeeded()) {
					LOG_ERROR(App, "[Physics:SoftBody] Point impulse application failed: %s", Result.Message.c_str());
					break;
				}
				++AppliedPointImpulses;
			}
			if (AppliedPointImpulses != 0)
				Body->AccumulatedPointImpulses.erase(
					Body->AccumulatedPointImpulses.begin(),
					Body->AccumulatedPointImpulses.begin() + static_cast<std::ptrdiff_t>(AppliedPointImpulses)
				);
		}
	}

	std::vector<SoftBodyCollider> WorldRoot::BuildSoftBodyColliders() const {
		std::vector<std::shared_ptr<BasePart>> Ordered;
		Ordered.reserve(Parts.size());
		for (const auto &Part : Parts)
			if (Part && !Part->GetDestroyed() && !Part->IsDestroying() && Part->GetCanCollide())
				Ordered.push_back(Part);
		std::ranges::sort(Ordered, {}, [](const std::shared_ptr<BasePart> &Part) { return Part->GetObjectId(); });
		std::vector<SoftBodyCollider> Result;
		Result.reserve(Ordered.size());
		for (const auto &Part : Ordered)
			Result.push_back({Part->GetPhysicsShape(), Part->GetCFrame()});
		return Result;
	}

	void WorldRoot::RemoveInvalidConstraintMappings() {
		std::erase_if(ConstraintJoints, [this](const auto &Entry) {
			return !Physics.IsConstraintValid(Entry.second);
		});
	}

	void WorldRoot::ShutdownPhysics() {
		if (ShuttingDownPhysics) return;
		ShuttingDownPhysics = true;
		FluidProvider.reset();
		WaterBodies.clear();
		LastFluidProfile = {};
		while (BlockGridState && !BlockGridState->Members.empty())
			RemoveBlockGrid(BlockGridState->Members.begin()->second.Grid);
		BlockGridState.reset();
		TerrainSourceValue.reset();
		TerrainRuntimeValue.reset();
		TerrainEditTickets.reset();
		Deformables.Shutdown();
		if (UnbindDescendants) UnbindDescendants();
		if (DescendantRemovedConnection) DescendantRemovedConnection->Disconnect();
		if (DestroyingConnection) DestroyingConnection->Disconnect();
		if (GravityConnection) GravityConnection->Disconnect();
		for (auto &[_, Connections] : PhysicsConnections)
			for (const auto &Connection : Connections) Connection->Disconnect();
		PhysicsConnections.clear();
		for (auto &[_, Connections] : JointAttachmentConnections)
			for (const auto &Connection : Connections) Connection->Disconnect();
		JointAttachmentConnections.clear();
		DirtyBodies.clear();
		FullPartScanNeeded = false;
		FailedMeshUpdatesLogged.clear();
		DirtyDeformables.clear();
		RigidSoftBodyAttachmentOwners.clear();
		DirtyConstraints.clear();
		FailedConstraintUpdatesLogged.clear();
		TrackedParts.clear();
		TrackedMeshPartCount = 0;
		CollisionAssets.reset();
		TrackedDeformables.clear();
		TrackedSoftBodyMaterials.clear();
		SoftBodyAttachmentOwners.clear();
		TrackedConstraints.clear();
		ConstraintJoints.clear();
		PartBodies.clear();
		BodyParts.clear();
		DeformableIds.clear();
		IdDeformables.clear();
		DeformableStates.clear();
		LastSoftBodyProfile = {};
		Parts.clear();
		PartMembership.clear();
		DynamicReadback.clear();
		DynamicReadbackPositions.clear();
		FullDynamicReadbackNeeded = false;
		IndexedDynamicReadbackActive = false;
		AcceptedDynamicBodyCountKnown = true;
		AcceptedDynamicBodyCount = 0;
		SoftBodies.clear();
	}

	std::shared_ptr<BasePart> WorldRoot::ResolvePart(PhysicsBodyId Body) const {
		auto Found = BodyParts.find(Body);
		if (Found == BodyParts.end()) return nullptr;
		auto Part = Found->second.lock();
		if (!Part || Part->GetDestroyed() || Part->IsDestroying()) return nullptr;
		auto Current = PartBodies.find(Part->GetObjectId());
		return Current != PartBodies.end() && Current->second == Body ? Part : nullptr;
	}

	bool WorldRoot::HasCurrentPartCollision(std::span<const std::shared_ptr<BasePart>> RequiredParts) {
		AssertAuthoritativeMutation("[Physics:Admission] Resident Part collision proof");
		if (RequiredParts.size()>MaximumRaycastFilterTraversal || SteppingPhysics || ShuttingDownPhysics || !Physics.IsValid()) return false;
		ApplyPendingPhysicsChanges();
		if (FullPartScanNeeded) return false;
		for (const auto &Part:RequiredParts) {
			if (!Part || Part->GetDestroyed() || Part->IsDestroying() || GetEffectiveWorld(*Part).get()!=this) return false;
			const auto Object=Part->GetObjectId();
			const auto Found=PartBodies.find(Object);
			if (DirtyBodies.contains(Object) || Found==PartBodies.end() || !Physics.GetBodyState(Found->second)) return false;
		}
		return true;
	}

	std::optional<SoftBodyState> WorldRoot::GetDeformableState(ObjectId Object) const {
		auto Found = DeformableStates.find(Object);
		return Found == DeformableStates.end() ? std::nullopt : std::optional(Found->second);
	}

	std::optional<SoftBodyInspection> WorldRoot::GetDeformableInspection(ObjectId Object) const {
		auto Found = DeformableIds.find(Object);
		return Found == DeformableIds.end() ? std::nullopt : Deformables.GetBodyInspection(Found->second);
	}

	std::optional<glm::vec3> WorldRoot::GetDeformableVertex(ObjectId Object, std::size_t VertexIndex) const {
		auto Found = DeformableIds.find(Object);
		if (Found == DeformableIds.end()) return std::nullopt;
		auto State = Deformables.GetBodyState(Found->second);
		if (!State || !State->Positions || VertexIndex >= State->Positions->size()) return std::nullopt;
		return (*State->Positions)[VertexIndex];
	}

	bool WorldRoot::ResolveLocalSpatialWorld(std::shared_ptr<WorldRoot> &World) const {
		World = std::static_pointer_cast<WorldRoot>(const_cast<WorldRoot *>(this)->shared_from_this());
		return true;
	}

	bool WorldRoot::FindEffectiveWorld(
		const Instance &Member, std::shared_ptr<WorldRoot> &World, const Instance *RequiredAncestor
	) {
		std::shared_ptr<Instance> Parent;
		for (const Instance *Current = &Member; Current; Current = Parent.get()) {
			if (Current == RequiredAncestor) RequiredAncestor = nullptr;
			if (Current->ResolveLocalSpatialWorld(World)) {
				// An explicit assignment can precede the character that owns a RootPart.
				while (RequiredAncestor && (Parent = Current->ParentReference.lock())) {
					Current = Parent.get();
					if (Current == RequiredAncestor) RequiredAncestor = nullptr;
				}
				if (RequiredAncestor) World.reset();
				return true;
			}
			Parent = Current->ParentReference.lock();
		}
		return RequiredAncestor != nullptr;
	}

	std::shared_ptr<WorldRoot> WorldRoot::GetEffectiveWorld(const Instance &Member) {
		std::shared_ptr<WorldRoot> World;
		(void)FindEffectiveWorld(Member, World);
		return World;
	}

	WorldRoot::WorldRoot() : Physics(PhysicsWorldConfig{.Gravity = {0.0f, -Gravity, 0.0f}}) {
		static std::atomic<std::uint64_t> NextWaterEpoch{1};
		WaterEpoch = NextWaterEpoch.fetch_add(1, std::memory_order_relaxed);
		GravityConnection = GetPropertyChangedSignal("Gravity")->Connect([this](std::monostate) {
			if (!ShuttingDownPhysics) GravityDirty = true;
		});

		DestroyingConnection = Destroying->Once([this](std::monostate) { ShutdownPhysics(); });

		UnbindDescendants = BindDescendants([this](std::shared_ptr<Instance> Instance) {
			if (SpatialDomainMember::GetAssignmentRoot(*Instance) || GetEffectiveWorld(*Instance).get() != this ||
				ViewportFrame::FindContaining(*Instance))
				return;
			AdmitSpatialMember(Instance);
		});

		DescendantRemovedConnection = DescendantRemoved->Connect([this](std::shared_ptr<Instance> Value) {
			// Reparent emits removed/added notifications even for shared ancestors.
			// A construction that stayed in this chart keeps its registration and body.
			if (dynamic_cast<const BlockGrid*>(Value.get()) && IsSpatiallyAvailable() && GetEffectiveWorld(*Value).get()==this) return;
			if (!ShuttingDownPhysics && !SpatialDomainMember::GetAssignmentRoot(*Value)) RemoveSpatialMember(Value);
		});
	}

	void WorldRoot::AdmitSpatialMember(const std::shared_ptr<Instance> &Instance) {
			AddBlockGrid(Instance);
		if(const auto Grid=std::dynamic_pointer_cast<BlockGrid>(Instance);Grid&&Grid->HasVisualSource())NoteLogicalVisualSource();
		if (auto Part = std::dynamic_pointer_cast<BasePart>(Instance)) {
			if (TrackedParts.contains(Part->GetObjectId())) return;
			TrackPart(Part);
			(void)CreatePartBody(Part);
			for (const auto &[Id, _] : TrackedConstraints)
				DirtyConstraints.insert(Id);
		} else if (auto Body = std::dynamic_pointer_cast<DeformableBody>(Instance)) {
			TrackDeformable(Body);
			(void)CreateDeformableBody(Body);
		} else if (auto Attachment = std::dynamic_pointer_cast<SoftBodyAttachment>(Instance)) {
			TrackSoftBodyAttachment(Attachment);
		} else if (auto Material = std::dynamic_pointer_cast<SoftBodyMaterial>(Instance)) {
			TrackSoftBodyMaterial(Material);
		} else if (auto Constraint = std::dynamic_pointer_cast<gargantuan::Constraint>(Instance)) {
			TrackConstraint(Constraint);
			(void)CreateConstraintJoint(Constraint);
		} else if (auto Light = std::dynamic_pointer_cast<LocalLight>(Instance)) {
			LocalLights.insert_or_assign(Light->GetObjectId(), Light);
		} else if (auto Probe = std::dynamic_pointer_cast<ReflectionProbe>(Instance)) {
			ReflectionProbes.insert_or_assign(Probe->GetObjectId(), Probe);
		} else if (auto Water = std::dynamic_pointer_cast<WaterBody>(Instance)) {
			if (WaterBodies.try_emplace(Water->GetObjectId(), WaterMember{Water, NextWaterId}).second) ++NextWaterId;
		}
	}

	void WorldRoot::RemoveSpatialMember(const std::shared_ptr<Instance> &Instance, bool PreserveMotion) {
			RemoveBlockGrid(Instance);
		if (auto Part = std::dynamic_pointer_cast<BasePart>(Instance)) {
			if (TrackedParts.contains(Part->GetObjectId())) RemovePart(Part, PreserveMotion);
		} else if (auto Body = std::dynamic_pointer_cast<DeformableBody>(Instance))
			RemoveDeformable(Body);
		else if (auto Attachment = std::dynamic_pointer_cast<SoftBodyAttachment>(Instance))
			RemoveSoftBodyAttachment(Attachment);
		else if (auto Material = std::dynamic_pointer_cast<SoftBodyMaterial>(Instance))
			RemoveSoftBodyMaterial(Material);
		else if (auto Constraint = std::dynamic_pointer_cast<gargantuan::Constraint>(Instance))
			RemoveConstraint(Constraint);
		else if (auto Light = std::dynamic_pointer_cast<LocalLight>(Instance))
			LocalLights.erase(Light->GetObjectId());
		else if (auto Probe = std::dynamic_pointer_cast<ReflectionProbe>(Instance))
			ReflectionProbes.erase(Probe->GetObjectId());
		else if (auto Water = std::dynamic_pointer_cast<WaterBody>(Instance))
			WaterBodies.erase(Water->GetObjectId());
	}

	WorldRoot::~WorldRoot() {
		RetireSpatialCollision();
		ShutdownPhysics();
		if (auto Child = TerrainChild.lock()) Child->RetireField();
	}

	std::shared_ptr<Terrain> WorldRoot::GetOwnedTerrain() const {
		const auto Child = TerrainChild.lock();
		if (!Child || Child->GetDestroyed() || Child->IsDestroying()) return {};
		return Child->ParentReference.lock().get() == this ? Child : nullptr;
	}

	void WorldRoot::InitializeTerrain() {
		if (GetOwnedTerrain()) return;
		auto Child = std::shared_ptr<Terrain>(new Terrain());
		TerrainChild = Child;
		Child->SetParent(shared_from_this());
	}

	void WorldRoot::RestoreTerrainField(std::unique_ptr<terrain::Field> Restored, std::shared_ptr<terrain::RegionSource> Source) {
		AssertAuthoritativeMutation("RestoreTerrainField");
		const auto Child = GetOwnedTerrain();
		if (!Restored || !Child || !Child->Field || TerrainRestored || TerrainRuntimeValue ||
			Child->Field->GetRevision() != 0 || GetDestroyed() || IsDestroying())
			throw std::runtime_error("[Terrain:Persistence] The world cannot admit a terrain field");
		if (Source && Source->GetDefinition().Grid != Restored->GetGrid())
			throw std::invalid_argument("[Terrain:Source] Restored source and Field lattices differ");
		if (const auto Realm=GetDataModel()) if (const auto Guard=Realm->GetSpatialTransferProtection(); Guard && !Guard->AllowsResource(*Child))
			throw std::runtime_error("[Terrain:Restore] Collision is reserved for an active transfer");
		Child->Field = std::move(Restored);
		Child->Source = std::move(Source);
		TerrainRestored = true;
	}

	void WorldRoot::InitializeTerrainRuntime(RuntimeMode Mode, bool AdmitNetworkTerrain, bool ExperimentalVisualDensity,
		std::shared_ptr<const terrain::TerrainMaterialPalette> Palette) {
		if (TerrainRuntimeValue || ShuttingDownPhysics || !IsSpatiallyAvailable()) return;
		TerrainMode = Mode;
		auto Owner = GetOwnedTerrain();
		if (!Owner || !Owner->Field) return;
		if (Owner->Source && Mode != RuntimeMode::Offline)
			throw std::runtime_error("[Terrain:Source] Source-backed network admission is not supported by this foundation");
		const bool Materialized = Owner->Field->GetStats().MaterializedPages != 0;
		if (Mode == RuntimeMode::NetworkClient && !AdmitNetworkTerrain) {
			if (Materialized)
				throw std::runtime_error("[Terrain:Startup] Network client terrain requires peer readiness");
			return;
		}
		if (Mode == RuntimeMode::NetworkServer && !Materialized && !AdmitNetworkTerrain) return;
		if (!Physics.IsValid() && !Materialized) return;
		const bool AllowEdits = Mode == RuntimeMode::Offline || (Mode == RuntimeMode::NetworkServer && AdmitNetworkTerrain);
		const bool AllowReplicaReplacement = Mode == RuntimeMode::NetworkClient && AdmitNetworkTerrain;
		// Ordinary attributes persist through GAS; the runtime policy remains an
		// initialization snapshot. An explicitly configured policy always wins.
		std::unique_ptr<const WorldVisualPolicy> InitialVisualPolicy;
		if (!VisualPolicy) {
			if (const auto Setting = GetAttributeValue("TerrainMaterialBlending")) {
				if (const auto Enabled = std::get_if<bool>(&*Setting); Enabled && *Enabled) {
					if (VisualPolicyRevision == std::numeric_limits<std::uint64_t>::max())
						throw std::runtime_error("[Terrain:Material] Visual policy revision exhausted");
					WorldVisualPolicy Policy;
					Policy.Enabled = true;
					Policy.MaterialBlending = true;
					InitialVisualPolicy = std::make_unique<const WorldVisualPolicy>(Policy);
				}
			}
		}
		const auto Policy = VisualPolicy ? VisualPolicy.get() : InitialVisualPolicy.get();
		auto Tickets = AllowEdits ? std::make_unique<TerrainTickets>() : nullptr;
		auto Runtime = terrain::TerrainRuntime::Start(*Owner->Field, Owner->GetObjectId(), Physics, AllowEdits,
            AllowReplicaReplacement, ExperimentalVisualDensity, std::move(Palette),
            Policy && Policy->Enabled && Policy->MaterialBlending);
		if (!Runtime)
			throw std::runtime_error("[Terrain:Startup] Restore residency failed: " +
				std::string(terrain::GetEditStatusName(Runtime.error())));
		if (InitialVisualPolicy) {
			VisualPolicy = std::move(InitialVisualPolicy);
			++VisualPolicyRevision;
		}
		TerrainEditTickets = std::move(Tickets);
		TerrainRuntimeValue = std::move(*Runtime);
		TerrainReplicaCoverageRequired = AllowReplicaReplacement;
	}

    std::string WorldRoot::ApplyVisualPolicy(const WorldVisualPolicy &Policy) {
        if (!Policy.IsValid()) return "Visual policy exceeds supported bounds";
        if (VisualPolicyRevision == std::numeric_limits<std::uint64_t>::max()) return "Visual policy revision exhausted";
        if (HasTerrainRuntime() && !TerrainRuntimeValue->CanConfigureMaterialBlending(Policy.Enabled && Policy.MaterialBlending))
            return "Material blending can change only before Terrain work or geometry admission";
        try {
            auto Prepared = std::make_unique<const WorldVisualPolicy>(Policy);
            const auto NextRevision = VisualPolicyRevision + 1;
            if (HasTerrainRuntime() && !TerrainRuntimeValue->ConfigureVisuals(Prepared.get(), NextRevision))
                return "Visual policy could not prepare a coherent Terrain publication";
            VisualPolicy = std::move(Prepared); VisualPolicyRevision = NextRevision;
            return {};
        } catch (const std::bad_alloc &) { return "Visual policy allocation unavailable"; }
    }

    void WorldRoot::UpdateTerrainVisualDensity(const RenderCameraInput &Camera, std::uint32_t Width, std::uint32_t Height) {
        if(HasLogicalVisualSourceParticipants)ForEachBlockGrid([&](const BlockGrid &Grid){Grid.UpdateVisualSourceDemand(Camera,Width,Height);});
        if (!HasTerrainRuntime()) return;
        if (!TerrainRuntimeValue->ConfigureVisuals(GetVisualPolicy(), GetVisualPolicyRevision())) return;
        if (TerrainSourceValue) TerrainSourceValue->UpdateVisualDemand(Camera, Width, Height, GetVisualPolicy(), GetVisualPolicyRevision());
        TerrainRuntimeValue->UpdateVisualDensity(Camera, Width, Height);
	}
    bool WorldRoot::QueueSourceVisualWork(std::function<void()> Work){
        AssertAuthoritativeMutation("[World:VisualPreparation]");
        if(!TerrainRuntimeValue||!Work||HasPendingPhysicalSourceWork())return false;
        TerrainRuntimeValue->QueueSourceRead(std::move(Work));return true;
    }
    bool WorldRoot::HasPendingPhysicalSourceWork()const {
        if(TerrainRuntimeValue&&TerrainRuntimeValue->NeedsPoll())return true;
        if(TerrainSourceValue){const auto I=TerrainSourceValue->GetPhysicalInfo();return I.Requested||I.Generating||I.Loading||I.Admitting||I.Retiring;}
        return false;
    }

	bool WorldRoot::InstallTerrainReplica(std::unique_ptr<terrain::Field> Field,
		std::vector<terrain::ChunkPublicationCandidate> Chunks, std::uint64_t Publication, bool BindDatasetSpacing) {
		if (!Field || !HasTerrainRuntime() || SteppingPhysics) return false;
		const auto Owner = GetTerrainQueryOwner();
		if (!Owner || !Owner->Field) return false;
		if (Owner->Field->GetGrid() != Field->GetGrid() &&
			!(TerrainReplicaCoverageRequired && (BindDatasetSpacing || dynamic_cast<SpatialRegion *>(this)))) return false;
		if (const auto Realm=GetDataModel()) if (const auto Guard=Realm->GetSpatialTransferProtection(); Guard && !Guard->AllowsResource(*Owner)) return false;
		if (!TerrainRuntimeValue->InstallReplica(Field->GetGrid(), std::move(Chunks), Publication)) return false;
		Owner->Field = std::move(Field);
		return true;
	}

	void WorldRoot::InvalidateTerrainReplica() noexcept {
		if (!TerrainReplicaCoverageRequired) return;
		TerrainMotionAdmission.reset();
		TerrainSourceValue.reset();
		TerrainRuntimeValue.reset();
		if (const auto Owner = GetOwnedTerrain()) Owner->RetireField();
	}

	const terrain::PhysicsStage *WorldRoot::GetTerrainPhysics() const noexcept {
		return TerrainRuntimeValue ? &TerrainRuntimeValue->GetPhysicsStage() : nullptr;
	}

	bool WorldRoot::IsSpatiallyAvailable() const {
		return !dynamic_cast<const SpatialRegion *>(this) || bool(SpatialRegion::FindAttachedWorld(*this));
	}

	void WorldRoot::RetireDomainRuntime() {
		RetireSpatialCollision();
		while (BlockGridState && !BlockGridState->Members.empty()) {
			const auto Grid = BlockGridState->Members.begin()->second.Grid;
			RemoveBlockGrid(Grid);
		}
		TerrainSourceValue.reset();
		TerrainRuntimeValue.reset();
		if (const auto Owner = GetOwnedTerrain(); Owner && Owner->Source)
			Owner->Field = std::make_unique<terrain::Field>(Owner->Source->GetDefinition().Grid);
		TerrainEditTickets.reset();
		TerrainTicketBase = LastTerrainTicket;
	}

	bool WorldRoot::HasTerrainRuntime() const noexcept {
		const auto *TerrainPhysics = GetTerrainPhysics();
		return TerrainPhysics && TerrainPhysics->IsHealthy() && !ShuttingDownPhysics;
	}

	std::expected<std::uint64_t, terrain::EditStatus>
	WorldRoot::SubmitTerrainEdit(const Terrain &Owner, const terrain::TerrainMutation &Edit) {

		if (!HasTerrainRuntime() || !TerrainEditTickets || GetTerrainQueryOwner().get() != &Owner || SteppingPhysics)
			return std::unexpected(terrain::EditStatus::Unavailable);
		if (const auto Realm=GetDataModel()) if (const auto Guard=Realm->GetSpatialTransferProtection(); Guard && !Guard->AllowsResource(Owner))
			return std::unexpected(terrain::EditStatus::Unavailable);
		if (Edit.ExpectedRevision && *Edit.ExpectedRevision != Owner.GetContentRevision())
			return std::unexpected(terrain::EditStatus::Stale);
		if (Owner.Source) {
			const auto Bounds = terrain::GetTerrainEditBounds(Owner.GetField().GetGrid(), Edit.Request);
			if (!Bounds) return std::unexpected(terrain::EditStatus::InvalidInput);
			const float Spacing = static_cast<float>(Owner.GetField().GetGrid().GetSpacing());
			if (!HasTerrainQueryCoverage(glm::vec3(Bounds->Min.X, Bounds->Min.Y, Bounds->Min.Z) * Spacing,
				glm::vec3(Bounds->MaxExclusive.X - 1, Bounds->MaxExclusive.Y - 1, Bounds->MaxExclusive.Z - 1) * Spacing, {}))
				return std::unexpected(terrain::EditStatus::Unavailable);
			if (!TerrainSourceValue || !TerrainSourceValue->TrackEdit(*Bounds))
				return std::unexpected(terrain::EditStatus::Unavailable);
		}
		if (LastTerrainTicket == std::numeric_limits<std::uint64_t>::max()) return std::unexpected(terrain::EditStatus::LimitExceeded);
		auto Ticket = TerrainRuntimeValue->Submit(Edit.Request, Edit.ExpectedRevision);
		if (Ticket) {
			*Ticket += TerrainTicketBase;
			LastTerrainTicket = *Ticket;
			auto &Records = TerrainEditTickets->Records;
			Records[*Ticket % Records.size()] = {*Ticket, std::nullopt};
		}
		return Ticket;
	}

	bool WorldRoot::CancelTerrainEdit(const Terrain &Owner, std::uint64_t Ticket) noexcept {
		return Ticket > TerrainTicketBase && Ticket <= LastTerrainTicket && HasTerrainRuntime() &&
			GetTerrainQueryOwner().get() == &Owner && TerrainRuntimeValue->Cancel(Ticket - TerrainTicketBase);
	}

	std::optional<WorldRoot::TerrainTicketInfo> WorldRoot::GetTerrainTicket(std::uint64_t Ticket) const noexcept {
		if (!TerrainEditTickets || Ticket == 0) return std::nullopt;
		const auto &Records = TerrainEditTickets->Records;
		const auto &Receipt = Records[Ticket % Records.size()];
		if (Receipt.Ticket != Ticket) return std::nullopt;
        if (!Receipt.Completion) return TerrainTicketInfo{"Pending", std::nullopt, {}, {}};
		const auto &Completion = *Receipt.Completion;
		return TerrainTicketInfo{terrain::GetEditStatusName(Completion.Status),
			Completion.Status == terrain::EditStatus::Committed
				? std::optional(Completion.ContentRevision.value_or(Completion.CommittedRevision)) : std::nullopt,
			terrain::GetEditStatusDiagnostic(Completion.Status), terrain::GetEditResourceName(Completion.Status)};
	}

	void WorldRoot::PollTerrainWork(bool DiscoverDemand) {
		terrain::trace::Scope Trace("TerrainPollOpportunity", 0, 0, 0, 0, 0, DiscoverDemand);
		if (!TerrainRuntimeValue || !TerrainEditTickets) return;
		if (const auto Realm=GetDataModel()) if (const auto Guard=Realm->GetSpatialTransferProtection(); Guard && Guard->Reservations.HoldsDomain(GetObjectId())) return;
		const auto *TerrainPhysics = GetTerrainPhysics();
		if (DiscoverDemand) UpdateTerrainSourceDemand();
		if (!TerrainRuntimeValue->NeedsPoll() && (TerrainPhysics->IsHealthy() || TerrainEditTickets->ProviderFailureLogged))
			return;
		if (const auto Realm = GetDataModel()) {
			const auto Guard = Realm->GetSpatialTransferProtection();
			if (Guard && Guard->Reservations.HoldsDomain(GetObjectId())) return;
		}
		auto &Records = TerrainEditTickets->Records;
		for (auto &Completion : TerrainRuntimeValue->Poll()) {
			if (TerrainSourceValue && TerrainSourceValue->Consume(Completion)) continue;
			Completion.Ticket += TerrainTicketBase;
			auto &Record = Records[Completion.Ticket % Records.size()];
			if (Record.Ticket == Completion.Ticket) Record.Completion = Completion;
		}
		if (TerrainPhysics && !TerrainPhysics->IsHealthy() && !TerrainEditTickets->ProviderFailureLogged) {
			TerrainEditTickets->ProviderFailureLogged = true;
			LOG_ERROR(App, "[Terrain:Collision] Provider retirement failed; terrain publication and world stepping paused");
		}
	}

	std::shared_ptr<const terrain::RenderState> WorldRoot::GetTerrainRenderState() const noexcept {
		return HasTerrainRuntime() ? TerrainRuntimeValue->CaptureRender() : nullptr;
	}
	std::optional<std::shared_ptr<const terrain::RenderState>> WorldRoot::GetPhysicalTerrainRenderState() const noexcept {
		if(!HasTerrainRuntime())return std::shared_ptr<const terrain::RenderState>{};
		const auto Raw=TerrainRuntimeValue->CaptureRetainedPhysicalRender();
		const auto Fine=TerrainRuntimeValue->CapturePhysicalRender();
		if(Raw&&!Raw->Chunks.empty()&&!Fine)return std::nullopt;
		return Fine;
	}
    terrain::SourceVisualInfo WorldRoot::GetTerrainVisualInfo() const {
        auto Info = TerrainSourceValue ? TerrainSourceValue->GetInfo().Visual : terrain::SourceVisualInfo{};
        Info.Configured = GetVisualPolicy() && GetVisualPolicy()->Enabled && GetVisualPolicy()->TerrainLod;
        return Info;
    }

	PhysicsKinematicMotionResult WorldRoot::ResolveKinematicMotion(const PhysicsKinematicMotionRequest &Request) {
		if (!IsSpatiallyAvailable()) return {.Status = PhysicsOperationStatus::InvalidDescription,
			.Message = "[Spatial:Motion] The destination domain is detached"};
		const glm::vec3 Extents(Request.Radius, Request.Height * .5f, Request.Radius);
		auto End = Request.Position + Request.Translation;
		if (Request.PrecisePosition) {
			const auto Start = *Request.PrecisePosition;
			const auto Destination = Start + glm::dvec3(Request.Translation);
			const auto Realm = GetDataModel();
			if (!Realm || !Realm->GetWorldOrigin() || Realm->GetDestroyed() || Realm->IsDestroying() ||
				GetDestroyed() || IsDestroying() || !SpatialActivation ||
				!WorldOrigin::ContainsLocal(Start) || glm::vec3(Start) != Request.Position ||
				!WorldOrigin::ContainsLocal(Destination))
				return {.Status = PhysicsOperationStatus::InvalidDescription,
					.Message = "[World:Motion] Invalid local translation or projection"};
			End = glm::vec3(Destination);
		}
		if (!HasTerrainQueryCoverage(Request.Position, End, Extents))
			return {.Status = PhysicsOperationStatus::ResourceLimit, .Message = "[Terrain:Source] Required source collision is unavailable"};
		const auto *TerrainPhysics = GetTerrainPhysics();
		if (TerrainPhysics && (TerrainPhysics->IsStaging() || !TerrainPhysics->IsHealthy()))
			return {.Status = PhysicsOperationStatus::BackendFailure, .Message = "[Terrain:Query] Terrain collision is unavailable"};
		ApplyPendingPhysicsChanges();
		if (!SyncBlockGridCollision())
			return {.Status = PhysicsOperationStatus::ResourceLimit, .Message = "[BlockGrid:Motion] Collision is unavailable"};
		auto Checked = Request;
		const auto Previous = Request.IsCenterCovered;
		if (TerrainSourceValue || TerrainReplicaCoverageRequired || !TerrainMotionAdmission.expired())
			Checked.IsCenterCovered = [this, Previous, Extents](glm::vec3 Position) {
				return HasTerrainQueryCoverage(Position, Position, Extents) && (!Previous || Previous(Position));
			};
		auto Result = Physics.MoveKinematicCapsule(Checked);
		if (Result.Succeeded() && !HasTerrainQueryCoverage(Result.Position, Result.Position, Extents))
			return {.Status = PhysicsOperationStatus::ResourceLimit, .Message = "[Terrain:Source] Solver destination is unavailable"};
		return Result;
	}

	PhysicsOperationResult
	WorldRoot::BuildRaycastFilter(const RaycastParams &Params, PhysicsQueryFilter &Filter) {
		if (!IsSpatiallyAvailable())
			return {PhysicsOperationStatus::InvalidDescription, "[Spatial:Query] The requested domain is detached"};
		const auto *TerrainPhysics = GetTerrainPhysics();
		if (TerrainPhysics && (TerrainPhysics->IsStaging() || !TerrainPhysics->IsHealthy()))
			return {PhysicsOperationStatus::BackendFailure, "[Terrain:Query] Terrain collision is unavailable"};
		ApplyPendingPhysicsChanges();
		Filter.IncludeBlockGrids = Params.IncludeBlockGrids;
		Filter.ControllerGroups = Params.CharacterMotion;
		Filter.RequireCollidable = Params.CharacterMotion;
		if (Filter.IncludeBlockGrids && !SyncBlockGridCollision())
			return {PhysicsOperationStatus::ResourceLimit, "[BlockGrid:Query] Collision is unavailable"};
		if (Params.CollisionGroup < 0 || Params.CollisionGroup > MaximumPhysicsCollisionGroup ||
			Params.CollisionMask < 0 || Params.CollisionMask > MaximumPhysicsCollisionMask)
			return {PhysicsOperationStatus::InvalidDescription, "RaycastParams collision filter is outside the 16-group bound"};
		Filter.CollisionGroup = static_cast<std::uint16_t>(Params.CollisionGroup);
		Filter.CollisionMask = static_cast<std::uint16_t>(Params.CollisionMask);
		Filter.Type = Params.FilterType == Enums::RaycastFilterType::Include ? PhysicsQueryFilterType::Include
																			 : PhysicsQueryFilterType::Exclude;
		if (Params.FilterDescendantsInstances.Values.size() > RaycastParams::MaximumFilterRoots)
			return {PhysicsOperationStatus::InvalidDescription, "RaycastParams exceeds the 128-root limit"};

		Filter.IncludeTerrain = Params.IncludeTerrain;
		// An empty include list still means include nothing. Only skip
		// hierarchy traversal when there is no exact support exclusion either.
		if (Params.FilterDescendantsInstances.Values.empty() && Params.ExactExcludedPart.expired()) return {};

		const auto CandidateTerrain = Params.IncludeTerrain ? GetTerrainQueryOwner() : nullptr;
		std::vector<std::shared_ptr<Instance>> Pending;
		Pending.reserve(Params.FilterDescendantsInstances.Values.size());
		std::unordered_set<ObjectId> Seen;
		for (const auto &WeakRoot : Params.FilterDescendantsInstances.Values) {
			auto Root = WeakRoot.lock();
			if (!Root || Root->GetDestroyed() || Root->IsDestroying())
				return {PhysicsOperationStatus::InvalidDescription, "RaycastParams contains a destroyed filter root"};
			if (GetEffectiveWorld(*Root).get() != this)
				return {
					PhysicsOperationStatus::InvalidDescription, "RaycastParams filter root belongs to another world"
				};
			if (Seen.insert(Root->GetObjectId()).second) Pending.push_back(std::move(Root));
		}

		std::size_t Traversed = 0;
		while (!Pending.empty()) {
			auto Value = std::move(Pending.back());
			Pending.pop_back();
			if (!Value || Value->GetDestroyed() || Value->IsDestroying())
				return {
					PhysicsOperationStatus::InvalidDescription,
					"RaycastParams filter hierarchy changed during query preparation"
				};
			if (++Traversed > MaximumRaycastFilterTraversal)
				return {PhysicsOperationStatus::InvalidDescription, "RaycastParams descendant traversal limit reached"};
			if (Value == CandidateTerrain) Filter.TerrainListed = true;
			if (Params.IncludeBlockGrids && std::dynamic_pointer_cast<BlockGrid>(Value)) {
				const auto Owner = Value->GetObjectId();
				Filter.Providers.push_back((std::uint64_t{Owner.Generation} << 32) | Owner.Slot);
				if (Filter.Providers.size() > MaximumRaycastFilterBodies)
					return {PhysicsOperationStatus::InvalidDescription, "RaycastParams provider limit reached"};
			}
			if (auto Part = std::dynamic_pointer_cast<BasePart>(Value)) {
				auto Found = PartBodies.find(Part->GetObjectId());
				if (Found != PartBodies.end() && Physics.IsBodyValid(Found->second)) {
					Filter.Bodies.push_back(Found->second);
					if (Filter.Bodies.size() > MaximumRaycastFilterBodies)
						return {PhysicsOperationStatus::InvalidDescription, "RaycastParams collider limit reached"};
				}
			}
			const auto Enqueue = [&](const std::shared_ptr<Instance> &Child) {
				if (!Child || Child->GetDestroyed() || Child->IsDestroying() ||
					GetEffectiveWorld(*Child).get() != this || !Seen.insert(Child->GetObjectId()).second) return true;
				if (Seen.size() > MaximumRaycastFilterTraversal) return false;
				Pending.push_back(Child);
				return true;
			};
			for (const auto &Child : Value->Children)
				if (!Enqueue(Child))
					return {PhysicsOperationStatus::InvalidDescription, "RaycastParams descendant traversal limit reached"};
			// A world root names its entire domain, including members authored below a different hierarchy.
			if (Value.get() == this)
				for (const auto &[Id, Weak] : ExplicitSpatialRoots)
					if (!Enqueue(Weak.lock()))
						return {PhysicsOperationStatus::InvalidDescription, "RaycastParams descendant traversal limit reached"};
		}
		if (const auto Exact=Params.ExactExcludedPart.lock()) {
			if (!Params.CharacterMotion || Params.FilterType!=Enums::RaycastFilterType::Exclude ||
				Exact->GetDestroyed() || Exact->IsDestroying() || !std::dynamic_pointer_cast<BasePart>(Exact) ||
				GetEffectiveWorld(*Exact).get()!=this)
				return {PhysicsOperationStatus::InvalidDescription,"[Physics:Query] Invalid exact Character support exclusion"};
			const auto Object=Exact->GetObjectId(); const auto Found=PartBodies.find(Object);
			if (DirtyBodies.contains(Object) || Found==PartBodies.end() || !Physics.IsBodyValid(Found->second))
				return {PhysicsOperationStatus::BackendFailure,"[Physics:Query] Character support collision is unavailable"};
			Filter.Bodies.push_back(Found->second);
		}
		std::ranges::sort(Filter.Bodies);
		std::ranges::sort(Filter.Providers);
		Filter.Bodies.erase(std::unique(Filter.Bodies.begin(), Filter.Bodies.end()), Filter.Bodies.end());
		return {};
	}

	std::optional<PhysicsPoseSample> WorldRoot::CapturePhysicsBody(const WorldFrame &Frame, ObjectId Part) const {
		const auto *Translation = Physics.GetWorldTranslation();
		if (!Translation || GetWorldFrame() != Frame || SteppingPhysics || ShuttingDownPhysics ||
			FullPartScanNeeded || DirtyBodies.contains(Part)) return {};
		const auto Body = PartBodies.find(Part);
		if (Body == PartBodies.end()) return {};
		const auto Member = ResolvePart(Body->second);
		if (!Member || Member->GetObjectId() != Part || Member->IsDestroying() || Member->GetDestroyed() ||
			GetEffectiveWorld(*Member).get() != this) return {};
		const auto Position = Translation->GetBodyPosition(Body->second);
		if (!Position) return {};
		const auto State = Physics.GetBodyState(Body->second);
		if (!State) return {};
		return PhysicsPoseSample(Frame, Part, *Position, *State);
	}

	std::optional<PhysicsPoseView> PhysicsPoseSample::Project(WorldOrigin View) const {
		if (!View.IsValid()) return {};
		// Subtract the two exact references first. Even a small relative
		// displacement at a large world offset survives this conversion.
		const auto Local = Position + (Frame.Origin.Position() - View.Position());
		if (!WorldOrigin::ContainsLocal(Local)) return {};
		return PhysicsPoseView{Frame, Part, View, Frame.Origin.Position() + Position,
			CFrame(glm::vec3(Local), Rotation), LinearVelocity, AngularVelocity, Awake};
	}

	std::optional<PhysicsPoseView> WorldRoot::ProjectPhysicsBody(
		const WorldFrame &Frame, ObjectId Part, WorldOrigin View
	) const {
		if (!View.IsValid()) return {};
		const auto Sample = CapturePhysicsBody(Frame, Part);
		return Sample ? Sample->Project(View) : std::nullopt;
	}

	std::optional<glm::dvec3> WorldRoot::ReadPhysicsWorldPosition(const WorldFrame &Frame, ObjectId Part) const {
		const auto Pose = ProjectPhysicsBody(Frame, Part, Frame.Origin);
		return Pose ? std::optional(Pose->AbsolutePosition) : std::nullopt;
	}

	std::optional<WorldFrame> WorldRoot::GetWorldFrame() const {
		const auto Realm = GetDataModel();
		if (!Realm || !Realm->GetWorldOrigin() || Realm->GetDestroyed() || Realm->IsDestroying() ||
			GetDestroyed() || IsDestroying() || !SpatialActivation || !IsSpatiallyAvailable()) return {};
		return WorldFrame{*Realm->GetWorldOrigin(), Realm->GetObjectId(), GetObjectId(), SpatialActivation};
	}

	namespace {
		// The native ray reports float distance. For a confirmed box face,
		// evaluate its plane on the same double segment as the grid. Merely
		// widening the native hit can let a coincident cell win. Never infer
		// a hit, change the physics filter or order two grid hits here.
		float BlockerDistance(const WorldRoot &World, const WorldRaycastResult &Hit,
			const IPhysicsTranslation *Translation, glm::dvec3 Start, glm::dvec3 Segment, double Length) {
			if (!Hit.Instance || Hit.Distance == 0.f) return Hit.Distance;
			const auto Face = glm::abs(Hit.Normal);
			if (Face != glm::vec3(1, 0, 0) && Face != glm::vec3(0, 1, 0) && Face != glm::vec3(0, 0, 1))
				return Hit.Distance;
			const auto Part = World.PartBodies.find(Hit.Instance->GetObjectId());
			if (Part == World.PartBodies.end()) return Hit.Distance;
			const auto Body = World.Physics.GetBodyState(Part->second);
			if (!Body || Body->Description.Shape.Kind != PhysicsShapeKind::Box) return Hit.Distance;
			auto Center = glm::dvec3(Body->Transform.Position);
			if (Translation) {
				const auto Position = Translation->GetBodyPosition(Part->second);
				if (!Position) return Hit.Distance;
				Center = *Position;
			}
			for (int I = 0; I < 3; ++I) {
				const auto Axis = Body->Transform.Rotation[I];
				if (Hit.Normal != Axis && Hit.Normal != -Axis) continue;
				const auto Normal = glm::dvec3(Hit.Normal);
				const double Closing = -glm::dot(Segment, Normal);
				const double Gap = glm::dot(Start - Center, Normal) - .5 * Body->Description.Shape.Size[I];
				if (Closing > 0 && Gap >= 0 && Gap <= Closing) return static_cast<float>(Gap / Closing * Length);
			}
			return Hit.Distance;
		}

		// Even double subtraction can round a value just below a seam up to
		// that seam, e.g. nextafter(0, -inf) relative to a grid at -64.
		// For an axis-aligned face use the original ray to decide its side.
		void PreserveGridSide(glm::dvec3 Absolute, glm::dvec3 Reference, const CFrame &Pose, double Unit,
			glm::dvec3 &Local, glm::dvec3 Delta) {
			for (unsigned Axis = 0; Axis < 3; ++Axis) {
				if (Delta[Axis] != 0 || std::floor(Local[Axis]) != Local[Axis]) continue;
				const auto Basis = Pose.Rotation[Axis];
				for (unsigned World = 0; World < 3; ++World) {
					if (std::abs(Basis[World]) != 1 || Basis[(World + 1) % 3] != 0 ||
						Basis[(World + 2) % 3] != 0) continue;
					const double Boundary = Reference[World] +
						(double(Pose.Position[World]) + double(Basis[World]) * Local[Axis] * Unit);
					if ((Absolute[World] - Boundary) * Basis[World] < 0)
						Local[Axis] = std::nextafter(Local[Axis], -std::numeric_limits<double>::infinity());
					break;
				}
			}
		}
	}

	WorldRaycastResult WorldRoot::ResolveWorldRaycast(const WorldFrame &Frame,
		glm::dvec3 AbsoluteOrigin, glm::vec3 Direction, const RaycastParams &Params) {
		if (GetWorldFrame() != Frame)
			return {.Status = PhysicsOperationStatus::InvalidDescription,
				.Message = "[World:Raycast] Stale or mismatched world frame"};
		const auto Local = Frame.Origin.ToLocal(AbsoluteOrigin);
		if (!Local || !WorldOrigin::ContainsLocal(*Local + glm::dvec3(Direction)))
			return {.Status = PhysicsOperationStatus::InvalidDescription,
				.Message = "[World:Raycast] Segment outside the local frame"};
		const glm::vec3 Origin(*Local);
		const auto *Translation = Physics.GetWorldTranslation();
		if (!Params.IncludeBlockGrids && !Translation) return ResolveRaycast(Origin, Direction, Params);
		if (Params.IncludeTerrain && !HasTerrainQueryCoverage(Origin, Origin + Direction, glm::vec3(0)))
			return {.Status = PhysicsOperationStatus::ResourceLimit, .Message = "[Terrain:Query] Collision coverage is unavailable"};
		PhysicsQueryFilter Filter;
		if (auto Prepared = BuildRaycastFilter(Params, Filter); !Prepared.Succeeded())
			return {.Status = Prepared.Status, .Message = std::move(Prepared.Message)};
		if (GetWorldFrame() != Frame)
			return {.Status = PhysicsOperationStatus::InvalidDescription, .Message = "[World:Raycast] Frame changed during preparation"};

		// Parts and terrain still participate in the same query. A narrowed
		// collider contact cannot identify the grid or cell at a shared face.
		Filter.IncludeBlockGrids = false;
		auto Providers = std::move(Filter.Providers);
		const bool Include = Filter.Type == PhysicsQueryFilterType::Include;
		const bool GridGroup = PhysicsCanCollide(Filter.CollisionGroup, Filter.CollisionMask, 0, MaximumPhysicsCollisionMask);
		const PhysicsRaycastRequest Request{.Origin = Origin, .Direction = Direction, .Filter = std::move(Filter)};
		// The solver already uses the DataModel's fixed local coordinates.
		// Avoid adding the global reference a second time.
		auto Best = ResolveQueryHit(Translation ? Translation->RaycastIn({}, *Local, Request) :
			Physics.Raycast(Request), Params.IncludeTerrain);
		if (!Params.IncludeBlockGrids || !Best.Succeeded() || !GridGroup || !BlockGridState) return Best;
		if (BlockGridState->Members.size() > MaximumRaycastCandidates)
			return {.Status = PhysicsOperationStatus::ResourceLimit, .Message = "[BlockGrid:Raycast] Too many grid owners"};

		const glm::dvec3 Segment(Direction);
		const double Length = glm::length(Segment);
		double Nearest = std::numeric_limits<double>::infinity();
		std::optional<float> Blocker;
		blockgrid::WorldRayBudget Budget;
		// Members are ordered by ObjectId. Equal distances preserve the
		// earlier owner, with an ordinary physical blocker first.
		for (const auto &[Id, Member] : BlockGridState->Members) {
			const auto Provider = (std::uint64_t{Id.Generation} << 32) | Id.Slot;
			if (!Member.Queryable || std::binary_search(Providers.begin(), Providers.end(), Provider) != Include) continue;
			const auto &Grid = Member.Grid;
			if (!Member.Ready || !Grid || Grid->GetDestroyed() || Grid->IsDestroying())
				return {.Status = PhysicsOperationStatus::ResourceLimit, .Message = "[BlockGrid:Raycast] Grid unavailable"};
			const auto Basis = glm::dmat3(Member.Pose.Rotation);
			const auto Inverse = glm::transpose(Basis);
			const double Unit = Member.CellSize;
			auto Start = Inverse * (*Local - glm::dvec3(Member.Pose.Position)) / Unit;
			const auto Delta = Inverse * Segment / Unit;
			PreserveGridSide(AbsoluteOrigin, Frame.Origin.Position(), Member.Pose, Unit, Start, Delta);
			std::optional<blockgrid::CellHit> Hit;
			try {
				Hit = blockgrid::CastWorldSegment(Grid->GetField(), {Start.x, Start.y, Start.z},
					{Delta.x, Delta.y, Delta.z}, Budget, Grid->InstalledCoverage.get());
			} catch (const std::length_error &Error) {
				return {.Status = PhysicsOperationStatus::ResourceLimit, .Message = Error.what()};
			} catch (const std::runtime_error &Error) {
				return {.Status = PhysicsOperationStatus::ResourceLimit, .Message = Error.what()};
			}
			if (!Hit) continue;
			const double Distance = Hit->Fraction * Length;
			if (Distance >= Nearest) continue;
			if (Best.HasHit() && !Best.GridInstance) {
				if (!Blocker) Blocker = BlockerDistance(*this, Best, Translation, *Local, Segment, Length);
				// Physics wins ties in the reported distance. Keep the full
				// double fraction for comparisons between grid candidates.
				if (static_cast<float>(Distance) >= *Blocker) continue;
			}
			const auto &N = Hit->Normal;
			const auto &Cell = Hit->Position;
			Best = WorldRaycastResult{
				.Position = glm::vec3(*Local + Hit->Fraction * Segment),
				.Normal = glm::vec3(glm::normalize(Basis * glm::dvec3(N[0], N[1], N[2]))),
				.Distance = static_cast<float>(Distance),
				.GridInstance = Grid,
				.Cell = glm::ivec3(Cell.X, Cell.Y, Cell.Z),
			};
			Nearest = Distance;
		}
		return Best;
	}

	WorldRaycastResult WorldRoot::ResolveRaycast(glm::vec3 Origin, glm::vec3 Direction, const RaycastParams &Params) {
		if (Params.IncludeTerrain && !HasTerrainQueryCoverage(Origin, Origin + Direction, glm::vec3(0.0f)))
			return {.Status = PhysicsOperationStatus::ResourceLimit, .Message = "[Terrain:Query] Collision coverage is unavailable"};
		PhysicsQueryFilter Filter;
		if (auto Prepared = BuildRaycastFilter(Params, Filter); !Prepared.Succeeded())
			return {.Status = Prepared.Status, .Message = std::move(Prepared.Message)};
		auto BackendResult = Physics.Raycast({
			.Origin = Origin,
			.Direction = Direction,
			.Filter = std::move(Filter),
		});
		return ResolveQueryHit(std::move(BackendResult), Params.IncludeTerrain);
	}

	bool WorldRoot::HasTerrainQueryCoverage(glm::vec3 Origin, glm::vec3 Destination, glm::vec3 Extents) const {
		if (!HasTerrainSourceCoverage(
			{glm::min(Origin, Destination) - Extents, glm::max(Origin, Destination) + Extents})) return false;
		const auto Admission = TerrainMotionAdmission.lock();
		if (!Admission) return !TerrainReplicaCoverageRequired;
		return HasTerrainRuntime() && (*Admission)({}, Origin, Extents) && (*Admission)({}, Destination, Extents);
	}

	std::shared_ptr<Terrain> WorldRoot::GetTerrainQueryOwner() const {
		if (!GetTerrainPhysics()) return {};
		return GetOwnedTerrain();
	}

	std::shared_ptr<gargantuan::Instance> WorldRaycastResult::GetHitInstance() const {
		if (Instance) return Instance;
		if (GridInstance) return GridInstance;
		return TerrainInstance;
	}

	WorldRaycastResult WorldRoot::ResolveQueryHit(PhysicsRaycastResult BackendResult, bool IncludeTerrain) {
		auto Fail = [this](PhysicsOperationStatus Status, std::string Message) {
			if (Status == PhysicsOperationStatus::BackendFailure && !RaycastFailureLogged) {
				RaycastFailureLogged = true;
				LOG_ERROR(App, "[Physics:Query] Cast failed: %s", Message.c_str());
			}
			return WorldRaycastResult{.Status = Status, .Message = std::move(Message)};
		};
		if (!BackendResult.Succeeded()) return Fail(BackendResult.Status, std::move(BackendResult.Message));
		if (!BackendResult.HasHit()) return {};
		const float NearestDistance = BackendResult.Candidates.front().Distance;
		const float TieEpsilon = std::max(
			0.00001f, 8.0f * std::numeric_limits<float>::epsilon() * std::max(1.0f, std::abs(NearestDistance))
		);
		const PhysicsRaycastHit *SelectedHit = nullptr;
		std::shared_ptr<BasePart> SelectedPart;
		std::shared_ptr<BlockGrid> SelectedGrid;
		std::optional<glm::ivec3> SelectedCell;
		const auto *TerrainPhysics = GetTerrainPhysics();
		const auto CandidateTerrain = IncludeTerrain ? GetTerrainQueryOwner() : nullptr;
		std::optional<terrain::ChunkKey> SelectedChunk;
		ObjectId SelectedObject{};
		for (const auto &Candidate : BackendResult.Candidates) {
			if (Candidate.Distance - NearestDistance > TieEpsilon) break;
			auto CandidatePart = ResolvePart(Candidate.Body);
			auto CandidateGrid = CandidatePart ? nullptr : ResolveBlockGrid(Candidate.Body);
			const auto Cell = CandidateGrid ? ResolveBlockCell(Candidate.Body, Candidate.Position, Candidate.Normal) : std::nullopt;
			std::optional<terrain::ChunkKey> CandidateChunk;
			ObjectId CandidateObject{};
			if (CandidatePart) CandidateObject = CandidatePart->GetObjectId();
			else if (CandidateGrid) CandidateObject = CandidateGrid->GetObjectId();
			else if (CandidateTerrain) {
				if (const auto Owner = TerrainPhysics->FindOwner(Candidate.Body)) {
					CandidateObject = CandidateTerrain->GetObjectId();
					CandidateChunk = Owner->Key;
				}
			}
			if (!CandidateObject.IsValid())
				return Fail(PhysicsOperationStatus::BackendFailure, "Physics raycast hit has no live semantic owner");
			const bool SameClass=bool(CandidateGrid)==bool(SelectedGrid);
			if (!SelectedHit || (!CandidateGrid && SelectedGrid && Candidate.Distance==NearestDistance) || (SameClass && (CandidateObject < SelectedObject ||
				(CandidateObject == SelectedObject && (CandidateChunk < SelectedChunk ||
					(Cell && SelectedCell && std::tie(Cell->x, Cell->y, Cell->z) <
						std::tie(SelectedCell->x, SelectedCell->y, SelectedCell->z))))))) {
				SelectedHit = &Candidate;
				SelectedPart = std::move(CandidatePart);
				SelectedGrid = std::move(CandidateGrid);
				SelectedCell = Cell;
				SelectedChunk = CandidateChunk;
				SelectedObject = CandidateObject;
			}
		}
		if (!SelectedHit)
			return Fail(PhysicsOperationStatus::BackendFailure, "Physics raycast hit has no live semantic owner");
		return {
			.Instance = std::move(SelectedPart),
			.Position = SelectedHit->Position,
			.Normal = SelectedHit->Normal,
			.Distance = SelectedHit->Distance,
			.TerrainInstance = SelectedChunk ? CandidateTerrain : nullptr,
			.GridInstance = std::move(SelectedGrid),
			.Cell = SelectedCell,
		};
	}

	namespace {
		WorldFrame RequireWorldFrame(Instance *Object) {
			if (!GetCurrentScriptSecurityContext().HasCapability(ScriptCapability::ReadDataModel))
				throw std::runtime_error("[World:Coordinates] Coordinate queries require ReadDataModel");
			const auto *World = dynamic_cast<const WorldRoot *>(Object);
			const auto Frame = World ? World->GetWorldFrame() : std::nullopt;
			if (!Frame) throw std::runtime_error("[World:Coordinates] No active coordinate frame");
			return *Frame;
		}

		glm::dvec3 ReadAbsolutePosition(lua_State *L) {
			for (int Index = 2; Index <= 4; ++Index)
				if (lua_type(L, Index) != LUA_TNUMBER)
					throw std::invalid_argument("[World:Coordinates] Expected three numeric coordinates");
			return {lua_tonumber(L, 2), lua_tonumber(L, 3), lua_tonumber(L, 4)};
		}
	}

	int WorldRoot::ToLocalPosition(lua_State *L, Instance *Object) {
		const auto Frame = RequireWorldFrame(Object);
		const auto Local = Frame.Origin.ToLocal(ReadAbsolutePosition(L));
		if (!Local) throw std::invalid_argument("[World:Coordinates] Point outside local frame");
		return StackValue<glm::vec3>::Push(L, glm::vec3(*Local));
	}

	int WorldRoot::ToWorldPosition(lua_State *L, Instance *Object) {
		const auto Frame = RequireWorldFrame(Object);
		const auto Point = Frame.Origin.ToWorld(glm::dvec3(CheckStackValue<glm::vec3>(L, 2)));
		if (!Point) throw std::invalid_argument("[World:Coordinates] Point outside local frame");
		lua_pushnumber(L, Point->x);
		lua_pushnumber(L, Point->y);
		lua_pushnumber(L, Point->z);
		return 3;
	}

	int WorldRoot::RaycastWorld(lua_State *L, Instance *Object) {
		const auto Frame = RequireWorldFrame(Object);
		RaycastParams Params;
		if (!lua_isnoneornil(L, 6)) Params = CheckStackValue<RaycastParams>(L, 6);
		return PushRaycastResult(L, static_cast<WorldRoot *>(Object)->ResolveWorldRaycast(
			Frame, ReadAbsolutePosition(L), CheckStackValue<glm::vec3>(L, 5), Params));
	}

	int WorldRoot::Raycast(lua_State *L, Instance *InstanceValue) {
		if (!GetCurrentScriptSecurityContext().HasCapability(ScriptCapability::ReadDataModel))
			throw std::runtime_error("Physics world queries require ReadDataModel");
		auto *World = dynamic_cast<WorldRoot *>(InstanceValue);
		if (!World || World->GetDestroyed() || World->IsDestroying())
			throw std::runtime_error("Raycast requires a live WorldRoot");
		RaycastParams Params;
		if (!lua_isnoneornil(L, 4)) Params = CheckStackValue<RaycastParams>(L, 4);
		return PushRaycastResult(L, World->ResolveRaycast(CheckStackValue<glm::vec3>(L, 2), CheckStackValue<glm::vec3>(L, 3), Params));
	}

	int WorldRoot::PushRaycastResult(lua_State *L, const WorldRaycastResult &Result) {
		if (!Result.Succeeded())
			throw std::runtime_error(Result.Message.empty() ? "Physics raycast failed" : Result.Message);
		if (!Result.HasHit()) {
			lua_pushnil(L);
			return 1;
		}
		lua_createtable(L, 0, 4);
		StackValue<std::shared_ptr<Instance>>::Push(L, Result.GetHitInstance());
		lua_setfield(L, -2, "Instance");
		if (Result.Cell) {
			Result.GridInstance->PushGridHit(L, {Result.Cell->x, Result.Cell->y, Result.Cell->z}, Result.Position, Result.Normal);
			lua_setfield(L, -2, "GridHit");
		}
		StackValue<glm::vec3>::Push(L, Result.Position);
		lua_setfield(L, -2, "Position");
		StackValue<glm::vec3>::Push(L, Result.Normal);
		lua_setfield(L, -2, "Normal");
		lua_pushnumber(L, Result.Distance);
		lua_setfield(L, -2, "Distance");
		lua_setreadonly(L, -1, true);
		return 1;
	}

	int WorldRoot::GetDeformableInfo(lua_State *L, Instance *InstanceValue) {
		if (!GetCurrentScriptSecurityContext().HasCapability(ScriptCapability::ReadDataModel))
			throw std::runtime_error("Deformable inspection requires ReadDataModel");
		auto *World = dynamic_cast<WorldRoot *>(InstanceValue);
		auto Body = StackValue<std::shared_ptr<Instance>>::Is(L, 2)
			? std::dynamic_pointer_cast<DeformableBody>(StackValue<std::shared_ptr<Instance>>::From(L, 2))
			: nullptr;
		if (!World || World->GetDestroyed() || World->IsDestroying() || !Body || Body->GetDestroyed() ||
			Body->IsDestroying() || GetEffectiveWorld(*Body).get() != World) {
			lua_pushnil(L);
			return 1;
		}
		auto Info = World->GetDeformableInspection(Body->GetObjectId());
		if (!Info) {
			lua_pushnil(L);
			return 1;
		}
		lua_createtable(L, 0, 7);
		auto SetCount = [L](const char *Name, std::size_t Count) {
			lua_pushnumber(L, static_cast<lua_Number>(Count));
			lua_setfield(L, -2, Name);
		};
		SetCount("VertexCount", Info->VertexCount);
		SetCount("ConstraintCount", Info->ConstraintCount);
		SetCount("AttachmentCount", Info->AttachmentCount);
		SetCount("TopologyRevision", Info->TopologyRevision);
		SetCount("VertexRevision", Info->VertexRevision);
		lua_pushboolean(L, Info->Enabled);
		lua_setfield(L, -2, "Enabled");
		lua_pushboolean(L, Info->Simulated);
		lua_setfield(L, -2, "Simulated");
		lua_setreadonly(L, -1, true);
		return 1;
	}

	int WorldRoot::GetDeformableVertex(lua_State *L, Instance *InstanceValue) {
		if (!GetCurrentScriptSecurityContext().HasCapability(ScriptCapability::ReadDataModel))
			throw std::runtime_error("Deformable inspection requires ReadDataModel");
		auto *World = dynamic_cast<WorldRoot *>(InstanceValue);
		auto Body = StackValue<std::shared_ptr<Instance>>::Is(L, 2)
			? std::dynamic_pointer_cast<DeformableBody>(StackValue<std::shared_ptr<Instance>>::From(L, 2))
			: nullptr;
		const auto Index = lua_isnumber(L, 3) ? lua_tonumber(L, 3) : -1.0;
		if (!World || World->GetDestroyed() || World->IsDestroying() || !Body || Body->GetDestroyed() ||
			Body->IsDestroying() || !std::isfinite(Index) || Index < 0 || Index >= MaximumSoftBodyVertices ||
			std::trunc(Index) != Index || GetEffectiveWorld(*Body).get() != World) {
			lua_pushnil(L);
			return 1;
		}
		auto Position = World->GetDeformableVertex(Body->GetObjectId(), static_cast<std::size_t>(Index));
		if (!Position) lua_pushnil(L);
		else StackValue<glm::vec3>::Push(L, *Position);
		return 1;
	}

	int WorldRoot::GetSoftBodyStepInfo(lua_State *L, Instance *InstanceValue) {
		if (!GetCurrentScriptSecurityContext().HasCapability(ScriptCapability::ReadDataModel))
			throw std::runtime_error("Deformable inspection requires ReadDataModel");
		auto *World = dynamic_cast<WorldRoot *>(InstanceValue);
		if (!World || World->GetDestroyed() || World->IsDestroying()) {
			lua_pushnil(L);
			return 1;
		}
		const auto &Profile = World->GetLastSoftBodyProfile();
		lua_createtable(L, 0, 8);
		auto SetCount = [L](const char *Name, std::size_t Count) {
			lua_pushnumber(L, static_cast<lua_Number>(Count));
			lua_setfield(L, -2, Name);
		};
		SetCount("SimulatedBodies", Profile.SimulatedBodies);
		SetCount("SimulatedVertices", Profile.SimulatedVertices);
		SetCount("JobsDispatched", Profile.JobsDispatched);
		SetCount("ColliderQueries", Profile.ColliderQueries);
		SetCount("CandidateColliders", Profile.CandidateColliders);
		SetCount("FrozenBodies", Profile.FrozenBodies);
		SetCount("BacklogDrops", Profile.BacklogDrops);
		SetCount("StaleResults", Profile.StaleResults);
		lua_setreadonly(L, -1, true);
		return 1;
	}

	int WorldRoot::MoveKinematicCapsule(lua_State *L, Instance *InstanceValue) {
		if (!GetCurrentScriptSecurityContext().HasCapability(ScriptCapability::ReadDataModel))
			throw std::runtime_error("Kinematic world queries require ReadDataModel");
		auto *World = dynamic_cast<WorldRoot *>(InstanceValue);
		if (!World || World->GetDestroyed() || World->IsDestroying())
			throw std::runtime_error("MoveKinematicCapsule requires a live WorldRoot");
		PhysicsKinematicMotionRequest Request{
			.Position = CheckStackValue<glm::vec3>(L, 2),
			.Radius = static_cast<float>(luaL_checknumber(L, 3)),
			.Height = static_cast<float>(luaL_checknumber(L, 4)),
			.Translation = CheckStackValue<glm::vec3>(L, 5),
			.Velocity = CheckStackValue<glm::vec3>(L, 6),
		};
		auto Result = World->ResolveKinematicMotion(Request);
		if (!Result.Succeeded())
			throw std::runtime_error(Result.Message.empty() ? "Kinematic capsule query failed" : Result.Message);

		lua_createtable(L, 0, 8);
		auto SetVector = [L](const char *Name, const glm::vec3 &Value) {
			StackValue<glm::vec3>::Push(L, Value);
			lua_setfield(L, -2, Name);
		};
		auto SetBoolean = [L](const char *Name, bool Value) {
			lua_pushboolean(L, Value);
			lua_setfield(L, -2, Name);
		};
		SetVector("Position", Result.Position);
		SetVector("AppliedTranslation", Result.AppliedTranslation);
		SetVector("Velocity", Result.Velocity);
		SetVector("ContactNormal", Result.ContactNormal);
		SetVector("FloorNormal", Result.FloorNormal);
		SetBoolean("Collided", Result.Collided);
		SetBoolean("HasFloor", Result.HasFloor);
		SetBoolean("PlanesTruncated", Result.PlanesTruncated);
		return 1;
	}

	void WorldRoot::StepPhysics(
		double DeltaTime,
		std::optional<std::vector<std::shared_ptr<Instance>>> Instances
	) {
		if (!GetCurrentScriptSecurityContext().HasCapability(ScriptCapability::MutateDataModel))
			throw std::runtime_error("[Physics:Authority] Stepping requires MutateDataModel");
		AssertCanMutate();
		if (!std::isfinite(DeltaTime) || DeltaTime < 0.0)
			throw std::invalid_argument("[Physics:Step] DeltaTime must be finite and nonnegative");
		if (SteppingPhysics)
			throw std::logic_error("[Physics:Step] Cannot advance a world already stepping");
		(void)Instances;
		if (!IsSpatiallyAvailable()) return;
		PollTerrainWork();
		if (SpatialDemandScheduled) (void)PumpSpatialCollision(SpatialResidencyClock::now());
		const auto *TerrainPhysics = GetTerrainPhysics();
		if (TerrainPhysics && (TerrainPhysics->IsStaging() || !TerrainPhysics->IsHealthy())) return;
		if (!IsTerrainSimulationCovered()) return;

		struct StepGuard {
			bool &Active;
			~StepGuard() { Active = false; }
		};
		SteppingPhysics = true;
		const StepGuard Guard{SteppingPhysics};
		runtime_detail::MeasureWork(runtime_detail::WorkPhase::PhysicsUpdate, [&] { ApplyPendingPhysicsChanges(); });
		if (TerrainSourceValue) {
			// Authored Anchored can be newer than the accepted backend body after
			// a failed update. Confirm the native state after applying transitions;
			// otherwise an old dynamic body could escape source coverage.
			if (!AcceptedDynamicBodyCountKnown) ReadbackOrderedParts(true);
			if (!AcceptedDynamicBodyCountKnown || AcceptedDynamicBodyCount != 0) return;
		}
		if (!SyncBlockGridCollision()) return;
		constexpr auto MaximumAccumulatedTime = static_cast<double>(MAX_STEPS_PER_FRAME) * STEP_INTERVAL;
		StepAccumulator = static_cast<float>(std::min(
			static_cast<double>(StepAccumulator) + DeltaTime, MaximumAccumulatedTime));
		const auto SessionRealm=GetDataModel();
		const auto Protection=SessionRealm?SessionRealm->GetSpatialTransferProtection():nullptr;
		auto *Translations = SessionRealm && SessionRealm->GetWorldOrigin() ? Physics.GetWorldTranslation() : nullptr;
		int Steps = 0;
		while (StepAccumulator >= STEP_INTERVAL && Steps < MAX_STEPS_PER_FRAME) {
			ApplyPendingImpulses();
			ApplyFluidForces();
			ApplyPendingDeformableForces();
			auto Result = runtime_detail::MeasureWork(runtime_detail::WorkPhase::PhysicsRigidStep,
				[&] { return Physics.Step({.DeltaTime = STEP_INTERVAL, .SubStepCount = GetRigidSubsteps()}); });
			StepAccumulator -= STEP_INTERVAL;
			FluidSimulationTime += STEP_INTERVAL;
			++FluidStep;
			++Steps;
			if (Steps == MAX_STEPS_PER_FRAME) StepAccumulator = 0.0f;
			ReadbackDynamicBodies();
			if (BlockGridState && !BlockGridState->Assemblies.empty()) ReadGridMotion();
			{
			runtime_detail::WorkScope Work(runtime_detail::WorkPhase::PhysicsEvents);
			if (Result.EventsTruncated)
				LOG_ERROR(App, "[Physics:Backend] Step event limit reached; excess events were rejected");
			if (Result.ConstraintEventsTruncated)
				LOG_ERROR(App, "[Physics:Constraint] Native break-event limit reached; breakage history is incomplete");
			// Snapshot value identities before setters can synchronously destroy or
			// reconstruct another mechanism. No native pointer enters the graph.
			std::vector<std::pair<ObjectId, PhysicsConstraintId>> BrokenObjects;
			if (!Result.BrokenConstraints.empty()) {
				BrokenObjects.reserve(std::min(ConstraintJoints.size(), MaximumPhysicsConstraints));
				for (const auto &[Object, Joint] : ConstraintJoints)
					if (std::binary_search(Result.BrokenConstraints.begin(), Result.BrokenConstraints.end(), Joint))
						BrokenObjects.emplace_back(Object, Joint);
				std::sort(BrokenObjects.begin(), BrokenObjects.end());
			}
			std::exception_ptr BreakObserverFailure;
			for (const auto &[Object, Joint] : BrokenObjects) {
				auto Existing = ConstraintJoints.find(Object);
				if (Existing == ConstraintJoints.end() || Existing->second != Joint) continue;
				ConstraintJoints.erase(Existing);
				auto Tracked = TrackedConstraints.find(Object);
				auto Constraint = Tracked == TrackedConstraints.end() ? nullptr : Tracked->second.lock();
				if (!Constraint || Constraint->GetDestroyed() || Constraint->IsDestroying()) continue;
				try { Constraint->SetEnabled(false); }
				catch (...) { if (!BreakObserverFailure) BreakObserverFailure = std::current_exception(); }
			}
			if (BreakObserverFailure) std::rethrow_exception(BreakObserverFailure);
			for (const auto &Motion : Result.Motions) {
				auto Part = ResolvePart(Motion.Body);
				if (!Part) continue;
				const auto Pose = Part->GetCFrame();
				if (Pose.FuzzyEq(Motion.Transform)) {
					// Keep the normal event threshold. An unrelated property
					// update will carry the retained graph pose, not a teleport.
					if (Translations && Pose.Position != Motion.Transform.Position)
						Translations->RetainBodyProjection(Motion.Body, Pose.Position);
					continue;
				}
				const auto Object = Part->GetObjectId();
				const auto PreviousPublishingPart = PublishingPhysicsPart;
				PublishingPhysicsPart = Object;
				try {
					if (Protection && Protection->Controls(*Part)) {
						if (!Protection->AllowsSimulationPose(*Part,Motion.Transform)) {
							auto Description=DescribePart(*Part);
							(void)Physics.UpdateBody(Motion.Body,Description);
						} else {
							Part->ValidateAdmittedSpatialProperty("CFrame",Motion.Transform);
							Part->CFrame=Motion.Transform; Part->NotifyPropertyCommitted("CFrame");
						}
					} else Part->SetCFrame(Motion.Transform);
				} catch (...) {
					PublishingPhysicsPart = PreviousPublishingPart;
					if (!Part->GetDestroyed() && !Part->IsDestroying() && TrackedParts.contains(Object) &&
						!Part->GetCFrame().FuzzyEq(Motion.Transform)) (void)MarkPartDirty(Object);
					throw;
				}
				PublishingPhysicsPart = PreviousPublishingPart;
				if (!Part->GetDestroyed() && !Part->IsDestroying() && TrackedParts.contains(Object) &&
					!Part->GetCFrame().FuzzyEq(Motion.Transform)) (void)MarkPartDirty(Object);
			}

			for (const auto &Contact : Result.Contacts) {
				auto PartA = ResolvePart(Contact.BodyA);
				auto PartB = ResolvePart(Contact.BodyB);
				if (!PartA || !PartB) continue;
				if (Contact.Phase == PhysicsContactPhase::Began) {
					if (PartA->GetCanTouch()) PartA->Touched->Fire(PartB);
					if (PartB->GetCanTouch()) PartB->Touched->Fire(PartA);
				} else {
					if (PartA->GetCanTouch()) PartA->TouchEnded->Fire(PartB);
					if (PartB->GetCanTouch()) PartB->TouchEnded->Fire(PartA);
				}
			}

			}
			// The ordered rigid collider list is consumed only by registered deformables.
			RefreshRigidSoftBodyAttachments();
			auto Colliders = IdDeformables.empty() ? std::vector<SoftBodyCollider>{}
				: runtime_detail::MeasureWork(runtime_detail::WorkPhase::PhysicsSoftColliders,
					[&] { return BuildSoftBodyColliders(); });
			auto SoftResult = runtime_detail::MeasureWork(runtime_detail::WorkPhase::PhysicsSoftStep, [&] { return Deformables.Step({
				.DeltaTime = STEP_INTERVAL,
				.Gravity = {0.0f, -GetGravity(), 0.0f},
				.Colliders = std::move(Colliders),
				.WindVelocity = GetWindVelocity(),
			}); });
			LastSoftBodyProfile = SoftResult.Profile;
			if (SoftResult.CollidersTruncated)
				LOG_ERROR(App, "[Physics:SoftBody] Collider limit reached; excess colliders were rejected");
			for (auto &State : SoftResult.States) {
				auto Found = IdDeformables.find(State.Body);
				auto Body = Found == IdDeformables.end() ? nullptr : Found->second.lock();
				if (!Body || Body->GetDestroyed() || Body->IsDestroying()) continue;
				const auto Object = Body->GetObjectId();
				DeformableStates[Object] = State;
				if (!State.Simulated) continue;
				RenderDirtyAccumulator::Get().Mark(
					GetReplicationScopeId(), Object, RenderUpdateDomain::DeformableVertices,
					State.Positions ? State.Positions->size() * sizeof(glm::vec3) * 4 : 0
				);
			}
		}
	}
}
