#include "gargantuan/physics/PhysicsBackend.hpp"
#include "gargantuan/runtime/WorldCoordinates.hpp"
#include "physics/Box3DConversions.hpp"
#include "Box3DShapeQuery.hpp"
#include "Box3DMeshChunks.hpp"
#include "Box3DMeshPreparation.hpp"
#include "../runtime/RuntimeWorkDiagnostics.hpp"

#include <box3d/box3d.h>
#include <box3d/collision.h>
#include <box3d/id.h>
#include <box3d/types.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace gargantuan {
	namespace {
		constexpr int CylinderSides = 24;
		constexpr float MaximumMeshCoordinate = 100'000.0f;

		[[nodiscard]] bool IsFinite(const glm::vec3 &Value) {
			return std::isfinite(Value.x) && std::isfinite(Value.y) && std::isfinite(Value.z);
		}

		[[nodiscard]] bool IsFinite(const CFrame &Value) {
			if (!IsFinite(Value.Position)) return false;
			for (int Column = 0; Column < 3; ++Column)
				for (int Row = 0; Row < 3; ++Row)
					if (!std::isfinite(Value.Rotation[Column][Row])) return false;
			return true;
		}

		[[nodiscard]] bool IsRigidRotation(const CFrame &Value) {
			if (!IsFinite(Value)) return false;
			constexpr float Tolerance = 1.0e-5f;
			const auto &Rotation = Value.Rotation;
			for (int Axis = 0; Axis < 3; ++Axis) {
				if (std::abs(glm::dot(Rotation[Axis], Rotation[Axis]) - 1.0f) > Tolerance) return false;
				for (int Other = Axis + 1; Other < 3; ++Other)
					if (std::abs(glm::dot(Rotation[Axis], Rotation[Other])) > Tolerance) return false;
			}
			return std::abs(glm::dot(glm::cross(Rotation[0], Rotation[1]), Rotation[2]) - 1.0f) <= Tolerance;
		}

		[[nodiscard]] bool IsValidConstraintDescription(const PhysicsConstraintDesc &Description) {
			if (!IsRigidRotation(Description.LocalFrameA) || !IsRigidRotation(Description.LocalFrameB) ||
				glm::length(Description.LocalFrameA.Position) > MaximumMeshCoordinate ||
				glm::length(Description.LocalFrameB.Position) > MaximumMeshCoordinate ||
				!std::isfinite(Description.LowerLimit) || !std::isfinite(Description.UpperLimit) ||
				!std::isfinite(Description.MotorSpeed) || !std::isfinite(Description.MaximumMotorForce) ||
				!std::isfinite(Description.RestLength) || !std::isfinite(Description.SpringFrequency) ||
				!std::isfinite(Description.SpringDamping) || !std::isfinite(Description.TargetPosition) ||
				!std::isfinite(Description.BreakForce) || Description.BreakForce < 0.0f ||
				!std::isfinite(Description.BreakTorque) || Description.BreakTorque < 0.0f ||
				Description.MaximumMotorForce < 0.0f || (Description.EnableServo && Description.EnableMotor) ||
				Description.SpringFrequency < 0.0f || Description.SpringFrequency > 15.0f ||
				Description.SpringDamping < 0.0f || Description.SpringDamping > 2.0f) return false;
			// Box3D checks limit ordering even when the limit is disabled.
			if (Description.LowerLimit > Description.UpperLimit) return false;
			switch (Description.Kind) {
			case PhysicsConstraintKind::Weld:
			case PhysicsConstraintKind::BallSocket:
				return !Description.EnableLimit && !Description.EnableMotor && !Description.EnableServo &&
					Description.TargetPosition == 0.0f &&
					Description.MotorSpeed == 0.0f && Description.MaximumMotorForce == 0.0f &&
					Description.SpringFrequency == 0.0f;
			case PhysicsConstraintKind::Hinge:
				return (!Description.EnableServo || Description.SpringFrequency > 0.0f) &&
					Description.TargetPosition >= -3.1f && Description.TargetPosition <= 3.1f &&
					(!Description.EnableLimit || (Description.LowerLimit >= -3.1f && Description.UpperLimit <= 3.1f)) &&
					(!Description.EnableMotor || Description.MaximumMotorForce > 0.0f);
			case PhysicsConstraintKind::Slider:
				return (!Description.EnableServo || Description.SpringFrequency > 0.0f) &&
					std::abs(Description.TargetPosition) <= MaximumMeshCoordinate &&
					(!Description.EnableLimit || (Description.LowerLimit >= -MaximumMeshCoordinate &&
						Description.UpperLimit <= MaximumMeshCoordinate)) &&
					(!Description.EnableMotor || Description.MaximumMotorForce > 0.0f);
			case PhysicsConstraintKind::Distance:
				return !Description.EnableMotor && !Description.EnableServo && Description.TargetPosition == 0.0f &&
					Description.MotorSpeed == 0.0f &&
					Description.MaximumMotorForce == 0.0f && Description.RestLength >= 0.001f &&
					Description.RestLength <= MaximumMeshCoordinate &&
					(!Description.EnableLimit || (Description.SpringFrequency > 0.0f &&
						Description.LowerLimit >= 0.001f && Description.UpperLimit <= MaximumMeshCoordinate));
			}
			return false;
		}

		[[nodiscard]] b3Transform ToLocalFrame(const CFrame &Frame) {
			return {Box3DConversions::ToBox3(Frame.Position), Box3DConversions::ToBox3(Frame.ToQuaternion())};
		}

		[[nodiscard]] bool IsValidBodyDescription(const PhysicsBodyDesc &Description) {
			if (Description.Shape.Kind==PhysicsShapeKind::ConvexAssembly) {
				const auto& Hulls=Description.Shape.Hulls;
				if (!Hulls || Hulls->empty() || Hulls->size()>MaximumPhysicsAssemblyHulls || Description.Shape.Mesh ||
					Description.Shape.Size!=glm::vec3(1) || !IsRigidRotation(Description.Transform) || Description.Density<=0) return false;
				for (const auto& H:*Hulls)
					if ((H.Kind!=PhysicsShapeKind::Box && H.Kind!=PhysicsShapeKind::Wedge) || !IsFinite(H.Local) ||
						!IsRigidRotation(H.Local) || glm::length(H.Local.Position)>256 || !IsFinite(H.Size) ||
						glm::any(glm::lessThan(H.Size,glm::vec3(.01f))) || glm::any(glm::greaterThan(H.Size,glm::vec3(128)))) return false;
			} else if (Description.Shape.Hulls) return false;
			if (Description.Shape.Kind == PhysicsShapeKind::StaticTriangleMesh &&
				(!Description.Anchored || Description.Kinematic || !Description.Shape.Mesh ||
				Description.Shape.Size.x < 0.01f || Description.Shape.Size.y < 0.01f ||
				Description.Shape.Size.z < 0.01f || !IsRigidRotation(Description.Transform))) return false;
			return !(Description.Anchored && Description.Kinematic) &&
				(!Description.MovingBodyCCD || (!Description.Anchored && !Description.Kinematic && Description.CanCollide &&
					Description.Shape.Kind != PhysicsShapeKind::StaticTriangleMesh)) &&
				Description.CollisionGroup <= MaximumPhysicsCollisionGroup &&
				std::isfinite(Description.LinearDamping) && Description.LinearDamping >= 0.0f && Description.LinearDamping <= 100.0f &&
				std::isfinite(Description.AngularDamping) && Description.AngularDamping >= 0.0f && Description.AngularDamping <= 100.0f &&
				std::isfinite(Description.GravityScale) && Description.GravityScale >= 0.0f && Description.GravityScale <= 100.0f &&
				std::isfinite(Description.Friction) && Description.Friction >= 0.0f && Description.Friction <= MaximumPhysicsFriction &&
				std::isfinite(Description.Restitution) && Description.Restitution >= 0.0f && Description.Restitution <= 1.0f &&
				IsFinite(Description.Transform) && IsFinite(Description.Shape.Size) &&
				Description.Shape.Size.x > 0.0f && Description.Shape.Size.y > 0.0f &&
				Description.Shape.Size.z > 0.0f && std::isfinite(Description.Density) && Description.Density >= 0.0f;
		}

		[[nodiscard]] bool SameSize(const glm::vec3 &A, const glm::vec3 &B) {
			return A.x == B.x && A.y == B.y && A.z == B.z;
		}

		[[nodiscard]] bool SameMesh(
			const std::shared_ptr<const PhysicsTriangleMesh> &A,
			const std::shared_ptr<const PhysicsTriangleMesh> &B
		) {
			if (!A || !B) return A == B;
			return A->ResourceId == B->ResourceId && A->ContentRevision == B->ContentRevision &&
				A->Positions == B->Positions && A->Indices == B->Indices;
		}

		[[nodiscard]] bool IsValidScaledMesh(const PhysicsBodyDesc &Description) {
			const auto &Mesh = Description.Shape.Mesh;
			if (!Mesh || Mesh->ResourceId.empty() ||
				Mesh->ResourceId.size() > MaximumPhysicsCollisionResourceIdBytes ||
				!Mesh->Positions || !Mesh->Indices ||
				Mesh->Positions->size() < 3 || Mesh->Positions->size() > 262144 ||
				Mesh->Indices->empty() || Mesh->Indices->size() > 1048575 ||
				Mesh->Indices->size() % 3 != 0) return false;
			const auto OriginLength = glm::length(Description.Transform.Position);
			if (!std::isfinite(OriginLength) || OriginLength > MaximumMeshCoordinate) return false;
			const auto NativeRotation = glm::mat3_cast(Box3DConversions::FromBox3(
				Box3DConversions::ToBox3(Description.Transform.ToQuaternion())));
			for (const auto &Position : *Mesh->Positions) {
				const auto Scaled = Position * Description.Shape.Size;
				const auto WorldPosition = NativeRotation * Scaled + Description.Transform.Position;
				const auto Distance = glm::length(WorldPosition);
				if (!IsFinite(Scaled) || !IsFinite(WorldPosition) || !std::isfinite(Distance) ||
					Distance > MaximumMeshCoordinate) return false;
			}
			for (std::size_t Index = 0; Index < Mesh->Indices->size(); Index += 3) {
				const auto A = (*Mesh->Indices)[Index];
				const auto B = (*Mesh->Indices)[Index + 1];
				const auto C = (*Mesh->Indices)[Index + 2];
				if (A >= Mesh->Positions->size() || B >= Mesh->Positions->size() ||
					C >= Mesh->Positions->size()) return false;
				const auto EdgeA = ((*Mesh->Positions)[B] - (*Mesh->Positions)[A]) * Description.Shape.Size;
				const auto EdgeB = ((*Mesh->Positions)[C] - (*Mesh->Positions)[A]) * Description.Shape.Size;
				const auto Cross = glm::cross(EdgeA, EdgeB);
				if (!IsFinite(Cross) || glm::dot(Cross, Cross) < 1.0e-10f) return false;
			}
			return true;
		}

		class Box3DPhysicsBackend final : public IPhysicsBackend
#if defined(BOX3D_DOUBLE_PRECISION)
			, public IPhysicsTranslation
#endif
		{
			struct NativeMesh;
			struct MeshAdoption;
		  public:
			explicit Box3DPhysicsBackend(const PhysicsWorldConfig &Config) {
				CollisionResourceLimit = std::min(Config.CollisionResourceLimit, MaximumPhysicsCollisionResources);
				CollisionConsumerLimit = std::min(Config.CollisionConsumerLimit, MaximumPhysicsCollisionConsumers);
				CollisionCanonicalByteLimit = std::min(Config.CollisionCanonicalByteLimit, MaximumPhysicsCollisionCanonicalBytes);
				CollisionNativeByteLimit = std::min(Config.CollisionNativeByteLimit, MaximumPhysicsCollisionNativeBytes);
				CollisionMeshShapeLimit = std::min(Config.CollisionMeshShapeLimit, MaximumPhysicsCollisionMeshShapes);
				ConstraintLimit = std::min(Config.ConstraintLimit, MaximumPhysicsConstraints);
				if (!IsFinite(Config.Gravity)) return;
				b3WorldDef Definition = b3DefaultWorldDef();
				Definition.enableSleep = Config.EnableSleep;
				Definition.gravity = Box3DConversions::ToBox3(Config.Gravity);
				World = b3CreateWorld(&Definition);
				BodySlots.push_back({});
				ConstraintSlots.push_back({});
			}

			~Box3DPhysicsBackend() override {
				if (CookLedger) CookLedger->Alive.store(false, std::memory_order_release);
				if (!b3World_IsValid(World)) return;
				for (std::size_t Index = 1; Index < ConstraintSlots.size(); ++Index) {
					auto &Entry = ConstraintSlots[Index];
					if (Entry.Record && b3Joint_IsValid(Entry.Record->Joint)) b3DestroyJoint(Entry.Record->Joint, false);
					Entry.Record.reset();
				}
				for (std::size_t Index = 1; Index < BodySlots.size(); ++Index) {
					auto &Entry = BodySlots[Index];
					if (Entry.Record && b3Body_IsValid(Entry.Record->Body)) b3DestroyBody(Entry.Record->Body);
					if (Entry.Record && Entry.Record->Mesh) RetireMeshConsumer(*Entry.Record);
					Entry.Record.reset();
				}
				ShapeOwners.clear();
				b3DestroyWorld(World);
				World = b3_nullWorldId;
			}

			[[nodiscard]] bool IsValid() const override { return b3World_IsValid(World); }

			std::expected<std::shared_ptr<PhysicsMeshPreparation>, PhysicsOperationResult>
			ReserveMeshPreparation(std::span<const PhysicsMeshPreparationSize> Sizes) override {
				using namespace physics_detail;
				if (!IsValid() || Sizes.empty() || Sizes.size() > MaximumMeshCookSources)
					return std::unexpected(PhysicsOperationResult{PhysicsOperationStatus::InvalidDescription, "Mesh preparation batch is invalid"});
				try {
					auto Prepared = std::make_shared<Box3DMeshPreparation>();
					auto Lease = std::make_shared<Box3DMeshCookLease>();
					Prepared->Lease = Lease; Prepared->Entries.reserve(Sizes.size());
					for (const auto Size : Sizes) {
						if (Size.Vertices < 3 || Size.Vertices > 262144 || !Size.Indices ||
							Size.Indices > 1048575 || Size.Indices % 3)
							return std::unexpected(PhysicsOperationResult{PhysicsOperationStatus::InvalidDescription, "Mesh preparation geometry count is invalid"});
						const auto Native = MeshCookNativeBound(Size.Vertices, Size.Indices / 3);
						const auto Canonical = Size.Vertices * sizeof(glm::vec3) + Size.Indices * sizeof(std::uint32_t);
						const auto Scratch = MeshCookScratchBound(Size.Vertices, Size.Indices / 3);
						if (Native > CollisionNativeByteLimit - std::min(Lease->Native, CollisionNativeByteLimit) ||
							Canonical > CollisionCanonicalByteLimit - std::min(Lease->Canonical, CollisionCanonicalByteLimit) ||
							Scratch > MaximumMeshCookScratchBytes - std::min(Lease->Scratch, MaximumMeshCookScratchBytes))
							return std::unexpected(PhysicsOperationResult{PhysicsOperationStatus::ResourceLimit, "Mesh preparation aggregate byte limit reached"});
						Lease->Native += Native; Lease->Canonical += Canonical; Lease->Scratch += Scratch;
						Prepared->Entries.push_back({{}, Size, Native, {}});
					}
					if (!CookLedger) CookLedger = std::make_shared<Box3DMeshCookLedger>();
					Lease->Ledger = CookLedger; Lease->Resources = Sizes.size();
					std::scoped_lock Lock(CookLedger->Mutex);
					if (CookLedger->Batches >= MaximumMeshCookBatches ||
						Lease->Resources > CollisionResourceLimit - std::min(CollisionResourceLimit, ActiveMeshResources + CookLedger->Resources) ||
						Lease->Canonical > CollisionCanonicalByteLimit - std::min(CollisionCanonicalByteLimit, ActiveCanonicalBytes + CookLedger->Canonical) ||
						Lease->Native > CollisionNativeByteLimit - std::min(CollisionNativeByteLimit, ActiveNativeBytes + CookLedger->Native) ||
						Lease->Scratch > MaximumMeshCookScratchBytes - CookLedger->Scratch)
						return std::unexpected(PhysicsOperationResult{PhysicsOperationStatus::ResourceLimit, "Mesh preparation reservation unavailable"});
					++CookLedger->Batches; CookLedger->Resources += Lease->Resources;
					CookLedger->Canonical += Lease->Canonical; CookLedger->Native += Lease->Native; CookLedger->Scratch += Lease->Scratch;
					Lease->Held = true;
					Prepared->Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
					return std::shared_ptr<PhysicsMeshPreparation>(std::move(Prepared));
				} catch (const std::bad_alloc &) {
					return std::unexpected(PhysicsOperationResult{PhysicsOperationStatus::ResourceLimit, "Mesh preparation allocation unavailable"});
				}
			}

			std::expected<std::unique_ptr<PhysicsMeshAdoption>, PhysicsOperationResult>
			AdmitMeshPreparation(const std::shared_ptr<PhysicsMeshPreparation> &Value) override {
				terrain::trace::Scope Trace("PhysicsCookedMeshAdmission");
				auto Prepared = std::dynamic_pointer_cast<physics_detail::Box3DMeshPreparation>(Value);
				if (!Prepared || !CookLedger || Prepared->Lease->Ledger != CookLedger ||
					!CookLedger->Alive.load(std::memory_order_acquire) || !IsValid() ||
					Prepared->State.load(std::memory_order_acquire) != 2)
					return std::unexpected(PhysicsOperationResult{PhysicsOperationStatus::InvalidDescription, "Mesh preparation owner or state is stale"});
				try {
					auto Handle = std::make_unique<MeshAdoption>();
					Handle->Resources.reserve(Prepared->Entries.size());
					std::size_t Canonical{}, Native{};
					for (const auto &Entry : Prepared->Entries) {
						if (!Entry.Source || Entry.Built.Chunks.empty())
							return std::unexpected(PhysicsOperationResult{PhysicsOperationStatus::InvalidDescription, "Mesh preparation has no cooked geometry"});
						const auto Key = Entry.Source->ResourceId + ":" + std::to_string(Entry.Source->ContentRevision);
						if (const auto At = NativeMeshes.find(Key); At != NativeMeshes.end() && !At->second.expired())
							return std::unexpected(PhysicsOperationResult{PhysicsOperationStatus::InvalidDescription, "Mesh preparation identity conflicts with an active resource"});
						Canonical += Entry.Source->Positions->size() * sizeof(glm::vec3) + Entry.Source->Indices->size() * sizeof(std::uint32_t);
						Native += Entry.Built.NativeBytes;
					}
					// The permit is still charged. Adoption transfers its conservative
					// reservation to exact active charges without another Main caller.
					if (Canonical > Prepared->Lease->Canonical || Native > Prepared->Lease->Native ||
						Prepared->Entries.size() > Prepared->Lease->Resources)
						return std::unexpected(PhysicsOperationResult{PhysicsOperationStatus::ResourceLimit, "Mesh preparation exceeded reservation"});
					std::erase_if(NativeMeshes, [](const auto &Entry) { return Entry.second.expired(); });
					NativeMeshes.reserve(NativeMeshes.size() + Prepared->Entries.size());
					for (auto &Entry : Prepared->Entries) {
						auto Mesh = std::make_shared<NativeMesh>();
						Mesh->Source = Entry.Source; Mesh->Lifetime = CookLedger;
						Mesh->CanonicalBytes = Entry.Source->Positions->size() * sizeof(glm::vec3) + Entry.Source->Indices->size() * sizeof(std::uint32_t);
						Mesh->NativeBytes = Entry.Built.NativeBytes;
						Handle->Resources.push_back(std::move(Mesh));
					}
					// Reserve cache nodes before moving any cooked resource. Failed
					// allocation can leave only expired weak entries, never live state.
					for (const auto &Mesh : Handle->Resources)
						NativeMeshes.try_emplace(Mesh->Source->ResourceId + ":" + std::to_string(Mesh->Source->ContentRevision));
					for (std::size_t I = 0; I < Handle->Resources.size(); ++I) {
						auto &Mesh = Handle->Resources[I];
						Mesh->Chunks = std::move(Prepared->Entries[I].Built.Chunks);
						NativeMeshes.at(Mesh->Source->ResourceId + ":" + std::to_string(Mesh->Source->ContentRevision)) = Mesh;
					}
					PeakBuildNativeBytes = std::max(PeakBuildNativeBytes, ActiveNativeBytes + Prepared->PeakNative);
					Prepared->Lease->Release();
					for (const auto &Mesh : Handle->Resources) {
						Mesh->Owner = this;
						++ActiveMeshResources; ++CreatedMeshResources;
						ActiveCanonicalBytes += Mesh->CanonicalBytes; ActiveNativeBytes += Mesh->NativeBytes; ActiveNativeChunks += Mesh->Chunks.size();
					}
					Prepared->State.store(4, std::memory_order_release);
					return std::unique_ptr<PhysicsMeshAdoption>(std::move(Handle));
				} catch (const std::bad_alloc &) {
					Prepared->State.store(3, std::memory_order_release); Prepared->Lease->Release();
					return std::unexpected(PhysicsOperationResult{PhysicsOperationStatus::ResourceLimit, "Mesh admission allocation unavailable"});
				}
			}

			[[nodiscard]] bool IsBodyValid(PhysicsBodyId Body) const override {
				return FindBody(Body) != nullptr;
			}

			[[nodiscard]] bool IsConstraintValid(PhysicsConstraintId Constraint) const override {
				return FindConstraint(Constraint) != nullptr;
			}

#if defined(BOX3D_DOUBLE_PRECISION)
			static_assert(sizeof(b3Pos::x) == sizeof(double) && sizeof(b3Vec3::x) == sizeof(float));
			IPhysicsTranslation *GetWorldTranslation() noexcept override { return this; }

			void RetainBodyProjection(PhysicsBodyId Body, glm::vec3 Position) noexcept override {
				if (auto *Record = FindBody(Body); Record && !Record->RequiresReference)
					Record->RetainedProjection = Position;
			}

			// A mixed solver owns the unprojected point. Its stored description and
			// motion events are compatibility projections, never authoring input.
			[[nodiscard]] std::optional<glm::dvec3> GetBodyPosition(PhysicsBodyId Body) const override {
				const auto *Record = FindBody(Body);
				if (!Record) return {};
				const auto P = b3Body_GetPosition(Record->Body);
				const glm::dvec3 Position(P.x, P.y, P.z);
				if (!WorldOrigin::Near(Position)) return {};
				return Position;
			}

			static std::optional<glm::dvec3> BodyPosition(const WorldOrigin &Reference, glm::dvec3 Local,
				const PhysicsBodyDesc &Description) {
				const auto P = Reference.ToWorld(Local);
				// Mesh and assembly admission still use the existing fixed local frame.
				if (!P || !WorldOrigin::Near(*P) || glm::vec3(Local) != Description.Transform.Position ||
					!IsRigidRotation(Description.Transform) || Description.Shape.Kind > PhysicsShapeKind::CornerWedge ||
					Description.Shape.Mesh || Description.Shape.Hulls ||
					glm::any(glm::greaterThan(Description.Shape.Size, glm::vec3(256.f))) ||
					glm::any(glm::lessThan(Description.Shape.Size, glm::vec3(.01f)))) return {};
				return P;
			}

			PhysicsBodyId CreateBodyIn(const WorldOrigin &Reference, glm::dvec3 Local,
				const PhysicsBodyDesc &Description) override {
				const auto P = BodyPosition(Reference, Local, Description);
				if (!P) return {};
				const auto Id = CreateBodyAt(Description, Box3DConversions::ToPosition(*P));
				if (auto *Record = FindBody(Id)) {
					Record->RequiresReference = true;
					Record->Description.Transform.Position = glm::vec3(*P);
				}
				return Id;
			}

			PhysicsOperationResult UpdateBodyIn(PhysicsBodyId Body, const WorldOrigin &Reference,
				glm::dvec3 Local, const PhysicsBodyDesc &Description) override {
				const auto P = BodyPosition(Reference, Local, Description);
				if (!P) return {PhysicsOperationStatus::InvalidDescription, "[Physics:Body] Invalid referenced body"};
				auto Projection = Description;
				Projection.Transform.Position = glm::vec3(*P);
				return UpdateBodyAt(Body, Projection, Box3DConversions::ToPosition(*P), true);
			}
#endif

			[[nodiscard]] PhysicsBodyId CreateBody(const PhysicsBodyDesc &Description) override {
				return CreateBodyAt(Description, Box3DConversions::ToPosition(Description.Transform.Position));
			}

			PhysicsBodyId CreateBodyAt(const PhysicsBodyDesc &Description, b3Pos Position) {
				terrain::trace::Scope Trace("PhysicsLiveBodyCreate");
				runtime_detail::WorkScope Work(runtime_detail::WorkPhase::PhysicsBodyCreate);
				if (!b3World_IsValid(World) || !IsValidBodyDescription(Description)) {
					if (Description.Shape.Kind == PhysicsShapeKind::StaticTriangleMesh) {
						++FailedMeshAdmissions;
						LastMeshAdmissionFailure = "Static mesh collision description is invalid";
					}
					return {};
				}
				const auto Id = AllocateBody();
				auto &Entry = BodySlots[Id.Slot];
				Entry.Record = std::make_unique<BodyRecord>();
				Entry.Record->Id = Id;
				Entry.Record->Description = Description;

				b3BodyDef BodyDefinition = b3DefaultBodyDef();
				BodyDefinition.position = Position;
				BodyDefinition.rotation = Box3DConversions::ToBox3(Description.Transform.ToQuaternion());
				BodyDefinition.type = Description.Anchored ? b3_staticBody :
					Description.Kinematic ? b3_kinematicBody : b3_dynamicBody;
				BodyDefinition.linearDamping = Description.LinearDamping;
				BodyDefinition.angularDamping = Description.AngularDamping;
				BodyDefinition.gravityScale = Description.GravityScale;
				BodyDefinition.enableSleep = Description.SleepEnabled;
				BodyDefinition.isBullet = Description.MovingBodyCCD;
				BodyDefinition.userData = Entry.Record.get();
				Entry.Record->Body = b3CreateBody(World, &BodyDefinition);
				if (!b3Body_IsValid(Entry.Record->Body)) {
					ReleaseBody(Id);
					return {};
				}
				StaticWorldDirty = true;
				if (!Description.Anchored) ++DynamicBodyCount;

				Entry.Record->Shape = CreateShape(Entry.Record->Body, Id, Description, true,
					Entry.Record->Mesh, Entry.Record->AdditionalShapes);
				if (!b3Shape_IsValid(Entry.Record->Shape)) {
					b3DestroyBody(Entry.Record->Body);
					if (!Description.Anchored) --DynamicBodyCount;
					ReleaseBody(Id);
					return {};
				}
				runtime_detail::RecordWorkUnits(runtime_detail::WorkPhase::PhysicsBodyCreate);
				return Id;
			}

			PhysicsOperationResult UpdateBody(
				PhysicsBodyId Body,
				const PhysicsBodyDesc &Description
			) override {
				return UpdateBodyAt(Body, Description, Box3DConversions::ToPosition(Description.Transform.Position), false);
			}

			PhysicsOperationResult UpdateBodyAt(PhysicsBodyId Body, const PhysicsBodyDesc &Description,
				b3Pos Position, [[maybe_unused]] bool Referenced) {
				auto *Record = FindBody(Body);
				if (!Record) return InvalidBody();
#if defined(BOX3D_DOUBLE_PRECISION)
				if (Record->RequiresReference != Referenced)
					return {PhysicsOperationStatus::InvalidDescription, "[Physics:Body] Mismatched translation profile"};
				// A friction, shape or rotation update must not write the last rounded
				// motion event back to the solver as a new position.
				if (!Referenced && (Record->Description.Transform.Position == Description.Transform.Position ||
					Record->RetainedProjection == Description.Transform.Position))
					Position = b3Body_GetPosition(Record->Body);
#endif
				if (!IsValidBodyDescription(Description)) {
					if (Description.Shape.Kind == PhysicsShapeKind::StaticTriangleMesh) {
						++FailedMeshAdmissions;
						LastMeshAdmissionFailure = "Static mesh collision description is invalid";
					}
					return {PhysicsOperationStatus::InvalidDescription, "Physics body description is invalid"};
				}
				if (Description.Shape.Kind == PhysicsShapeKind::StaticTriangleMesh && !IsValidScaledMesh(Description)) {
					++FailedMeshAdmissions;
					LastMeshAdmissionFailure = "Scaled mesh collision geometry is invalid";
					return {PhysicsOperationStatus::InvalidDescription, "Scaled mesh collision geometry is invalid"};
				}

				const auto &Previous = Record->Description;
				// A non-colliding, non-touching anchored body cannot change any
				// contact/sensor pair. Its native transform and query proxy still
				// update synchronously below; this is not deferred activation.
				if (!Previous.Anchored || !Description.Anchored || Previous.CanCollide ||
					Description.CanCollide || Previous.CanTouch || Description.CanTouch)
					StaticWorldDirty = true;
				const bool RebuildShape = Previous.Shape.Kind != Description.Shape.Kind ||
					!SameSize(Previous.Shape.Size, Description.Shape.Size) ||
					!SameMesh(Previous.Shape.Mesh, Description.Shape.Mesh) ||
					Previous.Shape.Hulls!=Description.Shape.Hulls ||
					Previous.CanCollide != Description.CanCollide || Previous.CanTouch != Description.CanTouch ||
					Previous.Density != Description.Density;
				if (RebuildShape) {
					std::shared_ptr<NativeMesh> ReplacementMesh;
					std::vector<b3ShapeId> ReplacementAdditionalShapes;
					const auto Replacement = CreateShape(Record->Body, Body, Description, false,
						ReplacementMesh, ReplacementAdditionalShapes);
					if (!b3Shape_IsValid(Replacement))
						return {PhysicsOperationStatus::BackendFailure,
							Description.Shape.Kind == PhysicsShapeKind::StaticTriangleMesh && !LastMeshAdmissionFailure.empty()
								? LastMeshAdmissionFailure : "Physics shape replacement failed"};
					ForEachShape(*Record, [&](b3ShapeId Shape) {
						ShapeOwners.erase(b3StoreShapeId(Shape));
						b3DestroyShape(Shape, false);
					});
					if (Record->Mesh) RetireMeshConsumer(*Record);
					Record->Shape = Replacement;
					Record->AdditionalShapes = std::move(ReplacementAdditionalShapes);
					Record->Mesh = std::move(ReplacementMesh);
					b3Body_ApplyMassFromShapes(Record->Body);
				} else if (Previous.Friction != Description.Friction || Previous.Restitution != Description.Restitution) {
					ForEachShape(*Record, [&](b3ShapeId Shape) {
						auto Material = b3Shape_GetSurfaceMaterial(Shape);
						Material.friction = Description.Friction;
						Material.restitution = Description.Restitution;
						b3Shape_SetSurfaceMaterial(Shape, Material);
					});
				}

				if (Previous.Anchored != Description.Anchored) {
					if (Description.Anchored) --DynamicBodyCount;
					else ++DynamicBodyCount;
				}
				if (Previous.Anchored != Description.Anchored || Previous.Kinematic != Description.Kinematic)
					b3Body_SetType(Record->Body, Description.Anchored ? b3_staticBody :
						Description.Kinematic ? b3_kinematicBody : b3_dynamicBody);
				if (Previous.MovingBodyCCD != Description.MovingBodyCCD)
					b3Body_SetBullet(Record->Body, Description.MovingBodyCCD);
				if (Previous.CollisionGroup != Description.CollisionGroup || Previous.CollisionMask != Description.CollisionMask) {
					const auto Filter = b3Filter{std::uint64_t{1} << Description.CollisionGroup, Description.CollisionMask, 0};
					ForEachShape(*Record, [&](b3ShapeId Shape) { b3Shape_SetFilter(Shape, Filter, true); });
				}
				if (Previous.LinearDamping != Description.LinearDamping)
					b3Body_SetLinearDamping(Record->Body, Description.LinearDamping);
				if (Previous.AngularDamping != Description.AngularDamping)
					b3Body_SetAngularDamping(Record->Body, Description.AngularDamping);
				if (Previous.GravityScale != Description.GravityScale)
					b3Body_SetGravityScale(Record->Body, Description.GravityScale);
				if (Previous.SleepEnabled != Description.SleepEnabled)
					b3Body_EnableSleep(Record->Body, Description.SleepEnabled);
				b3Body_SetTransform(
					Record->Body,
					Position,
					Box3DConversions::ToBox3(Description.Transform.ToQuaternion())
				);
				Record->Description = Description;
#if defined(BOX3D_DOUBLE_PRECISION)
				Record->RetainedProjection.reset();
#endif
				return {};
			}

			PhysicsOperationResult PrepareAssemblyReplacement(std::span<const PhysicsBodyId> Existing,std::size_t Staged) override {
				if (Existing.empty() || Existing.size()>2 || !Staged || Staged>2)
					return {PhysicsOperationStatus::InvalidDescription,"Invalid assembly replacement arity"};
				for (const auto Id:Existing) {
					const auto* Record=FindBody(Id);
					if (!Record || !b3Body_IsValid(Record->Body)) return InvalidBody();
					if (Record->Description.Shape.Kind!=PhysicsShapeKind::ConvexAssembly ||
						Record->Description.Anchored || b3Body_GetJointCount(Record->Body))
						return {PhysicsOperationStatus::InvalidDescription,"Assembly replacement requires unconstrained convex bodies"};
				}
				// Rollback can retire all prepared bodies, commit can retire all originals, without reallocating the free list.
				FreeBodySlots.reserve(FreeBodySlots.size()+Existing.size()+Staged);
				return {};
			}
			PhysicsOperationResult DestroyBody(PhysicsBodyId Body) override {
				terrain::trace::Scope Trace("PhysicsLiveBodyRetirement");
				runtime_detail::WorkScope Work(runtime_detail::WorkPhase::PhysicsBodyDestroy);
				auto *Record = FindBody(Body);
				if (!Record) return InvalidBody();
				StaticWorldDirty = true;
				std::vector<PhysicsConstraintId> Attached;
				for (std::size_t Index = 1; Index < ConstraintSlots.size(); ++Index) {
					const auto &Entry = ConstraintSlots[Index];
					if (!Entry.Record) continue;
					if (Entry.Record->Description.BodyA == Body || Entry.Record->Description.BodyB == Body)
						Attached.push_back({static_cast<std::uint32_t>(Index), Entry.Generation});
				}
				for (const auto Constraint : Attached) DestroyConstraint(Constraint);
				ForEachShape(*Record, [&](b3ShapeId Shape) { ShapeOwners.erase(b3StoreShapeId(Shape)); });
				ForgetBodyContacts(Body);
				if (b3Body_IsValid(Record->Body)) b3DestroyBody(Record->Body);
				if (Record->Mesh) RetireMeshConsumer(*Record);
				if (!Record->Description.Anchored) --DynamicBodyCount;
				ReleaseBody(Body);
				runtime_detail::RecordWorkUnits(runtime_detail::WorkPhase::PhysicsBodyDestroy);
				return {};
			}

			[[nodiscard]] PhysicsConstraintId CreateConstraint(
				const PhysicsConstraintDesc &Description
			) override {
				return TryCreateConstraint(Description).Constraint;
			}

			[[nodiscard]] PhysicsConstraintCreateResult TryCreateConstraint(
				const PhysicsConstraintDesc &Description
			) override {
				runtime_detail::WorkScope Work(runtime_detail::WorkPhase::PhysicsConstraintCreate);
				auto *BodyA = FindBody(Description.BodyA);
				auto *BodyB = FindBody(Description.BodyB);
				if (!BodyA || !BodyB || Description.BodyA == Description.BodyB)
					return {{}, {PhysicsOperationStatus::InvalidId, "Constraint endpoints are invalid, stale, or identical"}};
				if (!IsValidConstraintDescription(Description))
					return {{}, {PhysicsOperationStatus::InvalidDescription, "Constraint description is invalid"}};
				if (ActiveConstraintCount >= ConstraintLimit)
					return {{}, {PhysicsOperationStatus::ResourceLimit, "Physics joint limit reached"}};
				StaticWorldDirty = true;
				const auto Id = AllocateConstraint();
				auto &Entry = ConstraintSlots[Id.Slot];
				Entry.Record = std::make_unique<ConstraintRecord>();
				Entry.Record->Id = Id;
				Entry.Record->Description = Description;
				switch (Description.Kind) {
				case PhysicsConstraintKind::Weld: {
					b3WeldJointDef Definition = b3DefaultWeldJointDef();
					Definition.base.bodyIdA = BodyA->Body;
					Definition.base.bodyIdB = BodyB->Body;
					Definition.base.localFrameA = ToLocalFrame(Description.LocalFrameA);
					Definition.base.localFrameB = ToLocalFrame(Description.LocalFrameB);
					Definition.base.collideConnected = Description.CollideConnected;
					Entry.Record->Joint = b3CreateWeldJoint(World, &Definition);
					break;
				}
				case PhysicsConstraintKind::BallSocket: {
					b3SphericalJointDef Definition = b3DefaultSphericalJointDef();
					Definition.base.bodyIdA = BodyA->Body;
					Definition.base.bodyIdB = BodyB->Body;
					Definition.base.localFrameA = ToLocalFrame(Description.LocalFrameA);
					Definition.base.localFrameB = ToLocalFrame(Description.LocalFrameB);
					Definition.base.collideConnected = Description.CollideConnected;
					Entry.Record->Joint = b3CreateSphericalJoint(World, &Definition);
					break;
				}
				case PhysicsConstraintKind::Hinge: {
					b3RevoluteJointDef Definition = b3DefaultRevoluteJointDef();
					Definition.base.bodyIdA = BodyA->Body;
					Definition.base.bodyIdB = BodyB->Body;
					Definition.base.localFrameA = ToLocalFrame(Description.LocalFrameA);
					Definition.base.localFrameB = ToLocalFrame(Description.LocalFrameB);
					Definition.base.collideConnected = Description.CollideConnected;
					Definition.enableLimit = Description.EnableLimit;
					Definition.lowerAngle = Description.LowerLimit;
					Definition.upperAngle = Description.UpperLimit;
					Definition.enableMotor = Description.EnableMotor;
					Definition.motorSpeed = Description.MotorSpeed;
					Definition.maxMotorTorque = Description.MaximumMotorForce;
					Definition.enableSpring = Description.EnableServo;
					Definition.hertz = Description.SpringFrequency;
					Definition.dampingRatio = Description.SpringDamping;
					Definition.targetAngle = Description.TargetPosition;
					Entry.Record->Joint = b3CreateRevoluteJoint(World, &Definition);
					break;
				}
				case PhysicsConstraintKind::Slider: {
					b3PrismaticJointDef Definition = b3DefaultPrismaticJointDef();
					Definition.base.bodyIdA = BodyA->Body;
					Definition.base.bodyIdB = BodyB->Body;
					Definition.base.localFrameA = ToLocalFrame(Description.LocalFrameA);
					Definition.base.localFrameB = ToLocalFrame(Description.LocalFrameB);
					Definition.base.collideConnected = Description.CollideConnected;
					Definition.enableLimit = Description.EnableLimit;
					Definition.lowerTranslation = Description.LowerLimit;
					Definition.upperTranslation = Description.UpperLimit;
					Definition.enableMotor = Description.EnableMotor;
					Definition.motorSpeed = Description.MotorSpeed;
					Definition.maxMotorForce = Description.MaximumMotorForce;
					Definition.enableSpring = Description.EnableServo;
					Definition.hertz = Description.SpringFrequency;
					Definition.dampingRatio = Description.SpringDamping;
					Definition.targetTranslation = Description.TargetPosition;
					Entry.Record->Joint = b3CreatePrismaticJoint(World, &Definition);
					break;
				}
				case PhysicsConstraintKind::Distance: {
					b3DistanceJointDef Definition = b3DefaultDistanceJointDef();
					Definition.base.bodyIdA = BodyA->Body;
					Definition.base.bodyIdB = BodyB->Body;
					Definition.base.localFrameA = ToLocalFrame(Description.LocalFrameA);
					Definition.base.localFrameB = ToLocalFrame(Description.LocalFrameB);
					Definition.base.collideConnected = Description.CollideConnected;
					Definition.length = Description.RestLength;
					Definition.enableSpring = Description.SpringFrequency > 0.0f;
					Definition.hertz = Description.SpringFrequency;
					Definition.dampingRatio = Description.SpringDamping;
					Definition.enableLimit = Description.EnableLimit;
					Definition.minLength = Description.LowerLimit;
					Definition.maxLength = Description.UpperLimit;
					Entry.Record->Joint = b3CreateDistanceJoint(World, &Definition);
					break;
				}
				}
				if (!b3Joint_IsValid(Entry.Record->Joint)) {
					ReleaseConstraint(Id);
					return {{}, {PhysicsOperationStatus::BackendFailure, "Native joint creation failed"}};
				}
				b3Joint_SetUserData(Entry.Record->Joint, Entry.Record.get());
				b3Joint_SetForceThreshold(Entry.Record->Joint,
					Description.BreakForce > 0.0f ? Description.BreakForce : FLT_MAX);
				b3Joint_SetTorqueThreshold(Entry.Record->Joint,
					Description.BreakTorque > 0.0f ? Description.BreakTorque : FLT_MAX);
				++ActiveConstraintCount;
				runtime_detail::RecordWorkUnits(runtime_detail::WorkPhase::PhysicsConstraintCreate);
				return {Id, {}};
			}

			PhysicsOperationResult UpdateConstraint(
				PhysicsConstraintId Constraint, const PhysicsConstraintDesc &Description
			) override {
				auto *Record = FindConstraint(Constraint);
				if (!Record)
					return {PhysicsOperationStatus::InvalidId, "Physics constraint identity is invalid or stale"};
				if (!IsValidConstraintDescription(Description))
					return {PhysicsOperationStatus::InvalidDescription, "Constraint description is invalid"};
				const auto &Previous = Record->Description;
				if (Previous.Kind != Description.Kind || Previous.BodyA != Description.BodyA ||
					Previous.BodyB != Description.BodyB ||
					Previous.LocalFrameA.Position != Description.LocalFrameA.Position ||
					Previous.LocalFrameA.Rotation != Description.LocalFrameA.Rotation ||
					Previous.LocalFrameB.Position != Description.LocalFrameB.Position ||
					Previous.LocalFrameB.Rotation != Description.LocalFrameB.Rotation)
					return {PhysicsOperationStatus::BackendFailure, "Constraint structural changes require replacement"};
				// Validate the complete candidate before touching native state. Tuning does
				// not change endpoints, frames, joint count or neutral identity.
				const auto Joint = Record->Joint;
				bool Changed = false;
				if (Previous.CollideConnected != Description.CollideConnected) {
					b3Joint_SetCollideConnected(Joint, Description.CollideConnected);
					Changed = true;
				}
				if (Previous.BreakForce != Description.BreakForce) {
					b3Joint_SetForceThreshold(Joint, Description.BreakForce > 0.0f ? Description.BreakForce : FLT_MAX);
					Changed = true;
				}
				if (Previous.BreakTorque != Description.BreakTorque) {
					b3Joint_SetTorqueThreshold(Joint, Description.BreakTorque > 0.0f ? Description.BreakTorque : FLT_MAX);
					Changed = true;
				}
				switch (Description.Kind) {
				case PhysicsConstraintKind::Hinge:
					if (Previous.EnableLimit != Description.EnableLimit) {
						b3RevoluteJoint_EnableLimit(Joint, Description.EnableLimit); Changed = true;
					}
					if (Previous.LowerLimit != Description.LowerLimit || Previous.UpperLimit != Description.UpperLimit) {
						b3RevoluteJoint_SetLimits(Joint, Description.LowerLimit, Description.UpperLimit); Changed = true;
					}
					if (Previous.EnableMotor != Description.EnableMotor) {
						b3RevoluteJoint_EnableMotor(Joint, Description.EnableMotor); Changed = true;
					}
					if (Previous.MotorSpeed != Description.MotorSpeed) {
						b3RevoluteJoint_SetMotorSpeed(Joint, Description.MotorSpeed); Changed = true;
					}
					if (Previous.MaximumMotorForce != Description.MaximumMotorForce) {
						b3RevoluteJoint_SetMaxMotorTorque(Joint, Description.MaximumMotorForce); Changed = true;
					}
					if (Previous.EnableServo != Description.EnableServo) {
						b3RevoluteJoint_EnableSpring(Joint, Description.EnableServo); Changed = true;
					}
					if (Previous.SpringFrequency != Description.SpringFrequency) {
						b3RevoluteJoint_SetSpringHertz(Joint, Description.SpringFrequency); Changed = true;
					}
					if (Previous.SpringDamping != Description.SpringDamping) {
						b3RevoluteJoint_SetSpringDampingRatio(Joint, Description.SpringDamping); Changed = true;
					}
					if (Previous.TargetPosition != Description.TargetPosition) {
						b3RevoluteJoint_SetTargetAngle(Joint, Description.TargetPosition); Changed = true;
					}
					break;
				case PhysicsConstraintKind::Slider:
					if (Previous.EnableLimit != Description.EnableLimit) {
						b3PrismaticJoint_EnableLimit(Joint, Description.EnableLimit); Changed = true;
					}
					if (Previous.LowerLimit != Description.LowerLimit || Previous.UpperLimit != Description.UpperLimit) {
						b3PrismaticJoint_SetLimits(Joint, Description.LowerLimit, Description.UpperLimit); Changed = true;
					}
					if (Previous.EnableMotor != Description.EnableMotor) {
						b3PrismaticJoint_EnableMotor(Joint, Description.EnableMotor); Changed = true;
					}
					if (Previous.MotorSpeed != Description.MotorSpeed) {
						b3PrismaticJoint_SetMotorSpeed(Joint, Description.MotorSpeed); Changed = true;
					}
					if (Previous.MaximumMotorForce != Description.MaximumMotorForce) {
						b3PrismaticJoint_SetMaxMotorForce(Joint, Description.MaximumMotorForce); Changed = true;
					}
					if (Previous.EnableServo != Description.EnableServo) {
						b3PrismaticJoint_EnableSpring(Joint, Description.EnableServo); Changed = true;
					}
					if (Previous.SpringFrequency != Description.SpringFrequency) {
						b3PrismaticJoint_SetSpringHertz(Joint, Description.SpringFrequency); Changed = true;
					}
					if (Previous.SpringDamping != Description.SpringDamping) {
						b3PrismaticJoint_SetSpringDampingRatio(Joint, Description.SpringDamping); Changed = true;
					}
					if (Previous.TargetPosition != Description.TargetPosition) {
						b3PrismaticJoint_SetTargetTranslation(Joint, Description.TargetPosition); Changed = true;
					}
					break;
				case PhysicsConstraintKind::Distance:
					if (Previous.RestLength != Description.RestLength) {
						b3DistanceJoint_SetLength(Joint, Description.RestLength); Changed = true;
					}
					if (Previous.EnableLimit != Description.EnableLimit) {
						b3DistanceJoint_EnableLimit(Joint, Description.EnableLimit); Changed = true;
					}
					if (Previous.LowerLimit != Description.LowerLimit || Previous.UpperLimit != Description.UpperLimit) {
						b3DistanceJoint_SetLengthRange(Joint, Description.LowerLimit, Description.UpperLimit); Changed = true;
					}
					if ((Previous.SpringFrequency > 0.0f) != (Description.SpringFrequency > 0.0f)) {
						b3DistanceJoint_EnableSpring(Joint, Description.SpringFrequency > 0.0f); Changed = true;
					}
					if (Previous.SpringFrequency != Description.SpringFrequency) {
						b3DistanceJoint_SetSpringHertz(Joint, Description.SpringFrequency); Changed = true;
					}
					if (Previous.SpringDamping != Description.SpringDamping) {
						b3DistanceJoint_SetSpringDampingRatio(Joint, Description.SpringDamping); Changed = true;
					}
					break;
				case PhysicsConstraintKind::Weld:
				case PhysicsConstraintKind::BallSocket:
					break;
				}
				Record->Description = Description;
				if (Changed) {
					b3Joint_WakeBodies(Joint);
					StaticWorldDirty = true;
				}
				return {};
			}

			PhysicsOperationResult DestroyConstraint(PhysicsConstraintId Constraint) override {
				runtime_detail::WorkScope Work(runtime_detail::WorkPhase::PhysicsConstraintDestroy);
				auto *Record = FindConstraint(Constraint);
				if (!Record)
					return {PhysicsOperationStatus::InvalidId, "Physics constraint identity is invalid or stale"};
				StaticWorldDirty = true;
				if (b3Joint_IsValid(Record->Joint)) b3DestroyJoint(Record->Joint, false);
				ReleaseConstraint(Constraint);
				--ActiveConstraintCount;
				runtime_detail::RecordWorkUnits(runtime_detail::WorkPhase::PhysicsConstraintDestroy);
				return {};
			}

			PhysicsOperationResult ApplyLinearImpulse(PhysicsBodyId Body, glm::vec3 Impulse) override {
				auto *Record = FindBody(Body);
				if (!Record) return InvalidBody();
				if (!IsFinite(Impulse))
					return {PhysicsOperationStatus::InvalidDescription, "Physics impulse is not finite"};
				// Preserve the original center-impulse contract: static bodies accept
				// a finite impulse as a no-op and invalidate the static-step cache.
				if (Record->Description.Kinematic)
					return {PhysicsOperationStatus::InvalidDescription, "Impulse requires a dynamic body"};
				StaticWorldDirty = true;
				b3Body_ApplyLinearImpulseToCenter(Record->Body, Box3DConversions::ToBox3(Impulse), true);
				return {};
			}

			PhysicsOperationResult ApplyAngularImpulse(PhysicsBodyId Body, glm::vec3 Impulse) override {
				auto *Record = FindBody(Body);
				if (!Record) return InvalidBody();
				if (!IsFinite(Impulse) || Record->Description.Anchored || Record->Description.Kinematic)
					return {PhysicsOperationStatus::InvalidDescription, "Angular impulse requires a finite value and dynamic body"};
				StaticWorldDirty = true;
				b3Body_ApplyAngularImpulse(Record->Body, Box3DConversions::ToBox3(Impulse), true);
				return {};
			}

#if defined(BOX3D_DOUBLE_PRECISION)
			PhysicsOperationResult ApplyImpulseIn(PhysicsBodyId Body, glm::vec3 Impulse,
				const WorldOrigin &Reference, glm::dvec3 Local) override {
				const auto P = Reference.ToWorld(Local);
				const auto Center = GetBodyPosition(Body);
				if (!Center) return InvalidBody();
				if (!P || !WorldOrigin::Near(*P) || !Reference.ToLocal(*Center))
					return {PhysicsOperationStatus::InvalidDescription, "[Physics:Impulse] Body or point outside reference"};
				return ApplyPointImpulse(Body, Impulse, Box3DConversions::ToPosition(*P));
			}
#endif
			PhysicsOperationResult ApplyImpulseAtPosition(PhysicsBodyId Body, glm::vec3 Impulse, glm::vec3 Position) override {
#if defined(BOX3D_DOUBLE_PRECISION)
				if (const auto *Record = FindBody(Body); Record && Record->RequiresReference)
					return {PhysicsOperationStatus::InvalidDescription, "[Physics:Impulse] Body requires a reference"};
#endif
				if (!IsFinite(Position)) return {PhysicsOperationStatus::InvalidDescription, "Point impulse requires a finite position"};
				return ApplyPointImpulse(Body, Impulse, Box3DConversions::ToPosition(Position));
			}

			PhysicsOperationResult ApplyPointImpulse(PhysicsBodyId Body, glm::vec3 Impulse, b3Pos Position) {
				auto *Record = FindBody(Body);
				if (!Record) return InvalidBody();
				if (!IsFinite(Impulse) || Record->Description.Anchored || Record->Description.Kinematic)
					return {PhysicsOperationStatus::InvalidDescription, "Point impulse requires finite values and dynamic body"};
				StaticWorldDirty = true;
				b3Body_ApplyLinearImpulse(Record->Body, Box3DConversions::ToBox3(Impulse),
					Position, true);
				return {};
			}

			PhysicsOperationResult ApplyForce(PhysicsBodyId Body, glm::vec3 Force) override {
				auto *Record = FindBody(Body);
				if (!Record) return InvalidBody();
				if (!IsFinite(Force) || Record->Description.Anchored || Record->Description.Kinematic)
					return {PhysicsOperationStatus::InvalidDescription, "Force requires a finite value and dynamic body"};
				StaticWorldDirty = true;
				b3Body_ApplyForceToCenter(Record->Body, Box3DConversions::ToBox3(Force), true);
				return {};
			}

			PhysicsOperationResult ApplyTorque(PhysicsBodyId Body, glm::vec3 Torque) override {
				auto *Record = FindBody(Body);
				if (!Record) return InvalidBody();
				if (!IsFinite(Torque) || Record->Description.Anchored || Record->Description.Kinematic)
					return {PhysicsOperationStatus::InvalidDescription, "Torque requires a finite value and dynamic body"};
				StaticWorldDirty = true;
				b3Body_ApplyTorque(Record->Body, Box3DConversions::ToBox3(Torque), true);
				return {};
			}

			PhysicsOperationResult SetLinearVelocity(PhysicsBodyId Body, glm::vec3 Velocity) override {
				auto *Record = FindBody(Body);
				if (!Record) return InvalidBody();
				if (!IsFinite(Velocity) || Record->Description.Anchored)
					return {PhysicsOperationStatus::InvalidDescription, "Velocity requires a finite value and moving body"};
				StaticWorldDirty = true;
				b3Body_SetLinearVelocity(Record->Body, Box3DConversions::ToBox3(Velocity));
				return {};
			}

			PhysicsOperationResult SetAngularVelocity(PhysicsBodyId Body, glm::vec3 Velocity) override {
				auto *Record = FindBody(Body);
				if (!Record) return InvalidBody();
				if (!IsFinite(Velocity) || Record->Description.Anchored)
					return {PhysicsOperationStatus::InvalidDescription, "Velocity requires a finite value and moving body"};
				StaticWorldDirty = true;
				b3Body_SetAngularVelocity(Record->Body, Box3DConversions::ToBox3(Velocity));
				return {};
			}

			PhysicsOperationResult SetAwake(PhysicsBodyId Body, bool Awake) override {
				auto *Record = FindBody(Body);
				if (!Record) return InvalidBody();
				if (Record->Description.Anchored)
					return {PhysicsOperationStatus::InvalidDescription, "Sleep control requires a moving body"};
				StaticWorldDirty = true;
				b3Body_SetAwake(Record->Body, Awake);
				return {};
			}

			PhysicsOperationResult SetGravity(glm::vec3 Gravity) override {
				if (!b3World_IsValid(World))
					return {PhysicsOperationStatus::BackendFailure, "Physics world is unavailable"};
				if (!IsFinite(Gravity))
					return {PhysicsOperationStatus::InvalidDescription, "Physics gravity is not finite"};
				StaticWorldDirty = true;
				b3World_SetGravity(World, Box3DConversions::ToBox3(Gravity));
				return {};
			}

			[[nodiscard]] std::optional<PhysicsBodyState> GetBodyState(PhysicsBodyId Body) const override {
				const auto *Record = FindBody(Body);
				if (!Record) return std::nullopt;
				return PhysicsBodyState{
					.Transform = Box3DConversions::FromBox3(b3Body_GetTransform(Record->Body)),
					.LinearVelocity = Box3DConversions::FromBox3(b3Body_GetLinearVelocity(Record->Body)),
					.AngularVelocity = Box3DConversions::FromBox3(b3Body_GetAngularVelocity(Record->Body)),
					.Mass = b3Body_GetMass(Record->Body),
					.LocalInertia = [&] {
						const auto Inertia = b3Body_GetLocalRotationalInertia(Record->Body);
						return glm::vec3{Inertia.cx.x, Inertia.cy.y, Inertia.cz.z};
					}(),
					.Awake = b3Body_IsAwake(Record->Body),
					.Description = Record->Description,
				};
			}
			[[nodiscard]] std::optional<PhysicsMassProperties> GetMassProperties(PhysicsBodyId Body) const override {
				const auto* R=FindBody(Body);
				if (!R) return {};
				const auto M=b3Body_GetMassData(R->Body);
				return PhysicsMassProperties{M.mass,Box3DConversions::FromBox3(M.center),glm::mat3(
					Box3DConversions::FromBox3(M.inertia.cx),Box3DConversions::FromBox3(M.inertia.cy),Box3DConversions::FromBox3(M.inertia.cz))};
			}

			[[nodiscard]] PhysicsCollisionResidency GetCollisionResidency() const override {
				PhysicsCollisionResidency Result;
				Result.ResourceLimit = CollisionResourceLimit;
				Result.ConsumerLimit = CollisionConsumerLimit;
				Result.CanonicalByteLimit = CollisionCanonicalByteLimit;
				Result.NativeByteLimit = CollisionNativeByteLimit;
				Result.FailedAdmissions = FailedMeshAdmissions;
				Result.ActiveResources = ActiveMeshResources;
				Result.ActiveConsumers = ActiveMeshConsumers;
				Result.CanonicalBytes = ActiveCanonicalBytes;
				Result.NativeMeshBytes = ActiveNativeBytes;
				Result.CreatedResources = CreatedMeshResources;
				Result.RetiredResources = RetiredMeshResources;
				Result.CreatedConsumers = CreatedMeshConsumers;
				Result.RetiredConsumers = RetiredMeshConsumers;
				Result.MeshShapeLimit = CollisionMeshShapeLimit;
				Result.ActiveMeshShapes = ActiveMeshShapes;
				Result.CreatedMeshShapes = CreatedMeshShapes;
				Result.RetiredMeshShapes = RetiredMeshShapes;
				Result.NativeChunks = ActiveNativeChunks;
				Result.ChunkTriangleLimit = physics_detail::MaximumBox3DMeshChunkTriangles;
				Result.PeakBuildNativeBytes = PeakBuildNativeBytes;
				Result.PreparationScratchLimit = physics_detail::MaximumMeshCookScratchBytes;
				if (CookLedger) {
					std::scoped_lock Lock(CookLedger->Mutex);
					Result.MeshPreparationBatches = CookLedger->Batches;
					Result.PreparedCanonicalBytes = CookLedger->Canonical;
					Result.PreparedNativeReservationBytes = CookLedger->Native;
					Result.PreparedScratchReservationBytes = CookLedger->Scratch;
				}
				Result.LastAdmissionFailure = LastMeshAdmissionFailure;
				return Result;
			}

			[[nodiscard]] PhysicsKinematicMotionResult
			MoveKinematicCapsule(const PhysicsKinematicMotionRequest &Request) const override {
				if (!Request.PrecisePosition) return SolveCapsule(Request, Request.Position);
				const auto Start = *Request.PrecisePosition;
				if (!WorldOrigin::ContainsLocal(Start) || glm::vec3(Start) != Request.Position ||
					!WorldOrigin::ContainsLocal(Start + glm::dvec3(Request.Translation)))
					return {.Status = PhysicsOperationStatus::InvalidDescription,
						.Message = "[Physics:Motion] Invalid local translation or projection"};
				return SolveCapsule(Request, Start);
			}

#if defined(BOX3D_DOUBLE_PRECISION)
			PhysicsKinematicMotionResult MoveKinematicCapsuleIn(const WorldOrigin &Reference,
				const PhysicsKinematicMotionRequest &Request) const override {
				if (Reference.IsValid() && Request.PrecisePosition) {
					const auto Start = *Request.PrecisePosition;
					const auto End = Start + glm::dvec3(Request.Translation);
					if (WorldOrigin::ContainsLocal(Start) && WorldOrigin::ContainsLocal(End) &&
						glm::vec3(Start) == Request.Position && Request.Height <= 256.f &&
						WorldOrigin::Near(Reference.Position() + Start) && WorldOrigin::Near(Reference.Position() + End))
						return SolveCapsule<glm::dvec3, true>(Request, Start, Reference.Position());
				}
				return {.Status = PhysicsOperationStatus::InvalidDescription,
					.Message = "[Physics:Motion] Invalid referenced capsule or displacement"};
			}
#endif

			// Accumulate the displacement actually accepted by each sweep and
			// depenetration, before rounding the next query for the local solver.
			template <typename Point, bool Referenced = false>
			PhysicsKinematicMotionResult SolveCapsule(const PhysicsKinematicMotionRequest &Request, Point Start,
				[[maybe_unused]] Point Offset = Point(0)) const {
				const auto SolverPoint = [&](Point Local) {
					if constexpr (Referenced) return Box3DConversions::ToPosition(Offset + Local);
					else return Box3DConversions::ToPosition(Local);
				};
				PhysicsKinematicMotionResult Result{
					.Position = Request.Position,
					.Velocity = Request.Velocity,
				};
				if (!b3World_IsValid(World)) {
					Result.Status = PhysicsOperationStatus::BackendFailure;
					Result.Message = "Physics world is unavailable";
					return Result;
				}
				if (!IsFinite(Request.Position) || !IsFinite(Request.Translation) || !IsFinite(Request.Velocity) ||
					!std::isfinite(Request.Radius) || !std::isfinite(Request.Height) || Request.Radius <= 0.0f ||
					Request.Height < Request.Radius * 2.0f) {
					Result.Status = PhysicsOperationStatus::InvalidDescription;
					Result.Message = "Kinematic capsule request is invalid";
					return Result;
				}

				const float HalfSegment = std::max(0.0f, Request.Height * 0.5f - Request.Radius);
				const b3Capsule Mover{
					.center1 = {0.0f, -HalfSegment, 0.0f},
					.center2 = {0.0f, HalfSegment, 0.0f},
					.radius = Request.Radius,
				};
				auto AcceptCollidable = [](b3ShapeId Shape, void *Context) {
					auto *Self = static_cast<const Box3DPhysicsBackend *>(Context);
					auto Owner = Self->FindShapeOwner(Shape);
					if (!Owner) return false;
					const auto *Record = Self->FindBody(*Owner);
					return Record && Record->Description.CanCollide;
				};
				struct PlaneContext {
					const Box3DPhysicsBackend *Self = nullptr;
					std::array<b3CollisionPlane, MaximumKinematicCollisionPlanes> Planes{};
					std::size_t PlaneCount = 0;
					glm::vec3 ContactNormal{0.0f};
					glm::vec3 FloorNormal{0.0f};
					float ContactScore = 1.0f;
					float FloorScore = 0.0f;
					glm::vec3 MotionDirection{0.0f};
					bool Truncated = false;
				} Context;
				Context.Self = this;
				Context.MotionDirection = Request.Translation == glm::vec3(0.0f) ? glm::vec3(0.0f)
																				 : glm::normalize(Request.Translation);

				auto CollectPlanes =
					[](b3ShapeId Shape, const b3PlaneResult *Planes, int PlaneCount, void *RawContext) {
						auto *Context = static_cast<PlaneContext *>(RawContext);
						auto Owner = Context->Self->FindShapeOwner(Shape);
						if (!Owner) return true;
						const auto *Record = Context->Self->FindBody(*Owner);
						if (!Record || !Record->Description.CanCollide) return true;
						for (int Index = 0; Index < PlaneCount; ++Index) {
							const auto &Plane = Planes[Index].plane;
							bool Duplicate = false;
							for (std::size_t Existing = 0; Existing < Context->PlaneCount; ++Existing) {
								const auto &Prior = Context->Planes[Existing].plane;
								if (Prior.normal.x == Plane.normal.x && Prior.normal.y == Plane.normal.y &&
									Prior.normal.z == Plane.normal.z && Prior.offset == Plane.offset) {
									Duplicate = true;
									break;
								}
							}
							if (Duplicate) continue;
							if (Context->PlaneCount == MaximumKinematicCollisionPlanes) {
								Context->Truncated = true;
								return false;
							}
							Context->Planes[Context->PlaneCount++] = {
								.plane = Planes[Index].plane,
								.pushLimit = FLT_MAX,
								.push = 0.0f,
								.clipVelocity = true,
							};
							const auto Normal = Box3DConversions::FromBox3(Planes[Index].plane.normal);
							if (Normal.y > Context->FloorScore) {
								Context->FloorScore = Normal.y;
								Context->FloorNormal = Normal;
							}
							const float Score = glm::dot(Normal, Context->MotionDirection);
							if (Score < Context->ContactScore) {
								Context->ContactScore = Score;
								Context->ContactNormal = Normal;
							}
						}
						return true;
					};
				auto GatherPlanes = [&](Point Position) {
					Context.PlaneCount = 0;
					Context.ContactNormal = {};
					Context.FloorNormal = {};
					Context.ContactScore = 1.0f;
					Context.FloorScore = 0.0f;
					Context.Truncated = false;
					const auto Origin = SolverPoint(Position);
					b3World_CollideMover(World, Origin, &Mover, b3DefaultQueryFilter(), CollectPlanes, &Context);
				};

				const Point TargetPosition = Start + Point(Request.Translation);
				auto CoverageDenied = [&]() {
					Result.Status = PhysicsOperationStatus::ResourceLimit;
					Result.Message = "[Terrain:Collision] Capsule sweep extends beyond ready coverage";
					return Result;
				};
				if (Request.IsCenterCovered &&
					(!Request.IsCenterCovered(Request.Position) || !Request.IsCenterCovered(glm::vec3(TargetPosition))))
					return CoverageDenied();
				Point CurrentPosition = Start;
				bool Collided = false;
				bool PlanesTruncated = false;
				constexpr float MotionToleranceSquared = 0.0001f;
				for (std::size_t Iteration = 0; Iteration < MaximumKinematicMotionIterations; ++Iteration) {
					GatherPlanes(CurrentPosition);
					Collided = Collided || Context.PlaneCount != 0;
					PlanesTruncated = PlanesTruncated || Context.Truncated;
					const auto TargetDelta = glm::vec3(TargetPosition - CurrentPosition);
					const auto SolvedDelta = Box3DConversions::FromBox3(
						b3SolvePlanes(
							Box3DConversions::ToBox3(TargetDelta),
							Context.Planes.data(),
							static_cast<int>(Context.PlaneCount)
						).delta
					);
					// The convergence tolerance applies to residuals after the first sweep.
					if (SolvedDelta == glm::vec3(0.0f) ||
						(Iteration > 0 && glm::dot(SolvedDelta, SolvedDelta) < MotionToleranceSquared)) break;
					if (Request.IsCenterCovered && !Request.IsCenterCovered(glm::vec3(CurrentPosition + Point(SolvedDelta))))
						return CoverageDenied();

					const auto Origin = SolverPoint(CurrentPosition);
					const auto Box3Delta = Box3DConversions::ToBox3(SolvedDelta);
					const float Fraction = std::clamp(
						b3World_CastMover(
							World,
							Origin,
							&Mover,
							Box3Delta,
							b3DefaultQueryFilter(),
							AcceptCollidable,
							const_cast<Box3DPhysicsBackend *>(this)
						),
						0.0f,
						1.0f
					);
					Collided = Collided || Fraction < 1.0f;
					const auto AppliedDelta = SolvedDelta * Fraction;
					CurrentPosition += Point(AppliedDelta);
					if (glm::dot(AppliedDelta, AppliedDelta) < MotionToleranceSquared) break;
				}

				GatherPlanes(CurrentPosition);
				Collided = Collided || Context.PlaneCount != 0;
				PlanesTruncated = PlanesTruncated || Context.Truncated;
				if (Context.PlaneCount != 0) {
					const auto Correction = Box3DConversions::FromBox3(
						b3SolvePlanes(b3Vec3_zero, Context.Planes.data(), static_cast<int>(Context.PlaneCount)).delta
					);
					CurrentPosition += Point(Correction);
					if (Request.IsCenterCovered && !Request.IsCenterCovered(glm::vec3(CurrentPosition))) return CoverageDenied();
					// Clip against contact planes even when positional correction stayed within Box3D slop.
					for (std::size_t Index = 0; Index < Context.PlaneCount; ++Index)
						Context.Planes[Index].push = 1.0f;
					Result.Velocity = Box3DConversions::FromBox3(b3ClipVector(
						Box3DConversions::ToBox3(Request.Velocity),
						Context.Planes.data(),
						static_cast<int>(Context.PlaneCount)
					));
				}
				if constexpr (std::is_same_v<Point, glm::dvec3>) {
					if (!WorldOrigin::ContainsLocal(CurrentPosition) ||
						(Referenced && !WorldOrigin::Near(Offset + CurrentPosition)))
						return {.Status = PhysicsOperationStatus::ResourceLimit,
							.Message = "[Physics:Motion] Solver left the local frame"};
					Result.PrecisePosition = CurrentPosition;
				}
				Result.Position = glm::vec3(CurrentPosition);
				Result.AppliedTranslation = glm::vec3(CurrentPosition - Start);
				Result.ContactNormal = Context.ContactNormal;
				Result.FloorNormal = Context.FloorNormal;
				Result.HasFloor = Context.FloorScore > 0.0f;
				Result.Collided = Collided;
				Result.PlanesTruncated = PlanesTruncated;
				return Result;
			}

#if defined(BOX3D_DOUBLE_PRECISION)
			PhysicsRaycastResult RaycastIn(const WorldOrigin &Reference, glm::dvec3 Local,
				const PhysicsRaycastRequest &Request) const override {
				const auto P = Reference.ToWorld(Local);
				const auto End = Local + glm::dvec3(Request.Direction);
				if (!P || glm::vec3(Local) != Request.Origin || !WorldOrigin::ContainsLocal(End) ||
					!WorldOrigin::Near(*P) || !WorldOrigin::Near(Reference.Position() + End))
					return {.Status = PhysicsOperationStatus::InvalidDescription,
						.Message = "[Physics:Raycast] Invalid referenced ray"};
				return RaycastAt<true>(Request, Box3DConversions::ToPosition(*P), Reference.Position());
			}
#endif

			[[nodiscard]] PhysicsRaycastResult Raycast(const PhysicsRaycastRequest &Request) const override {
				return RaycastAt<false>(Request, Box3DConversions::ToPosition(Request.Origin), {});
			}

			template <bool Referenced>
			PhysicsRaycastResult RaycastAt(const PhysicsRaycastRequest &Request, b3Pos Origin,
				glm::dvec3 Offset) const {
				PhysicsRaycastResult Result;
				if (!b3World_IsValid(World)) {
					Result.Status = PhysicsOperationStatus::BackendFailure;
					Result.Message = "Physics world is unavailable";
					return Result;
				}
				const float Distance = glm::length(Request.Direction);
				if (!IsFinite(Request.Origin) || !IsFinite(Request.Direction) || !std::isfinite(Distance) ||
					Distance < MinimumRaycastDistance || Distance > MaximumRaycastDistance ||
					Request.Filter.Bodies.size() > MaximumRaycastFilterBodies ||
					Request.Filter.Providers.size() > MaximumRaycastFilterBodies || !std::ranges::is_sorted(Request.Filter.Providers) ||
					!std::ranges::is_sorted(Request.Filter.Bodies) ||
					Request.Filter.CollisionGroup > MaximumPhysicsCollisionGroup) {
					Result.Status = PhysicsOperationStatus::InvalidDescription;
					Result.Message = "Physics raycast request is invalid or exceeds a query bound";
					return Result;
				}

				struct RayHit {
					PhysicsBodyId Body{};
					glm::vec3 Position{0.0f};
					glm::vec3 Normal{0.0f};
					float Fraction = 0.0f;
				};
				struct RayContext {
					const Box3DPhysicsBackend *Self = nullptr;
					const PhysicsQueryFilter *Filter = nullptr;
					glm::dvec3 Offset;
					std::uint64_t Epoch = 0;
					std::vector<RayHit> Hits;
					bool Truncated = false;
				} Context{.Self = this, .Filter = &Request.Filter, .Offset = Offset};
				if (++RaycastEpoch == 0) {
					for (const auto &Entry : BodySlots)
						if (Entry.Record) Entry.Record->RaycastEpoch = 0;
					++RaycastEpoch;
				}
				Context.Epoch = RaycastEpoch;
				Context.Hits.reserve(std::min<std::size_t>(BodySlots.size(), MaximumRaycastCandidates));

				auto CollectHit = [](b3ShapeId Shape,
									 b3Pos Point,
									 b3Vec3 Normal,
									 float Fraction,
									 std::uint64_t,
									 int,
									 int,
									 void *RawContext) {
					auto *Context = static_cast<RayContext *>(RawContext);
					auto Owner = Context->Self->FindShapeOwner(Shape);
					if (!Owner) return 1.0f;
					const auto *Record = Context->Self->FindBody(*Owner);
					if (!Record || !Record->Description.CanQuery.value_or(Record->Description.CanCollide) ||
						(Record->Description.RequiresBlockGridQuery && !Context->Filter->IncludeBlockGrids) ||
						(Record->Description.RequiresTerrainQuery && !Context->Filter->IncludeTerrain) ||
						!PhysicsCanCollide(Context->Filter->CollisionGroup, Context->Filter->CollisionMask,
							Record->Description.CollisionGroup, Record->Description.CollisionMask)) return 1.0f;
					const bool Listed = (Record->Description.QueryProvider && std::binary_search(
						Context->Filter->Providers.begin(), Context->Filter->Providers.end(), Record->Description.QueryProvider)) ||
						(Record->Description.RequiresTerrainQuery && Context->Filter->TerrainListed) || std::binary_search(
						Context->Filter->Bodies.begin(), Context->Filter->Bodies.end(), *Owner
					);
					const bool Accepted = Context->Filter->Type == PhysicsQueryFilterType::Include ? Listed : !Listed;
					if (!Accepted) return 1.0f;
					glm::dvec3 Position(Point.x, Point.y, Point.z);
					if constexpr (Referenced) Position -= Context->Offset;
					const RayHit Candidate{
						.Body = *Owner,
						.Position = glm::vec3(Position),
						.Normal = Box3DConversions::FromBox3(Normal),
						.Fraction = Fraction,
					};
					if (Record->RaycastEpoch == Context->Epoch) {
						auto &Previous = Context->Hits[Record->RaycastHitIndex];
						if (Candidate.Fraction < Previous.Fraction ||
							(Candidate.Fraction == Previous.Fraction &&
							 std::tie(Candidate.Normal.x, Candidate.Normal.y, Candidate.Normal.z) <
							 std::tie(Previous.Normal.x, Previous.Normal.y, Previous.Normal.z)))
							Previous = Candidate;
						return 1.0f;
					}
					if (Context->Hits.size() == MaximumRaycastCandidates) {
						Context->Truncated = true;
						return 0.0f;
					}
					Record->RaycastEpoch = Context->Epoch;
					Record->RaycastHitIndex = Context->Hits.size();
					Context->Hits.push_back(Candidate);
					return 1.0f;
				};

				auto NativeFilter = b3DefaultQueryFilter();
				NativeFilter.categoryBits = std::uint64_t{1} << Request.Filter.CollisionGroup;
				NativeFilter.maskBits = Request.Filter.CollisionMask;
				(void)b3World_CastRay(
					World,
					Origin,
					Box3DConversions::ToBox3(Request.Direction),
					NativeFilter,
					CollectHit,
					&Context
				);
				if (Context.Truncated) {
					Result.Status = PhysicsOperationStatus::BackendFailure;
					Result.Message = "Physics raycast candidate limit reached";
					Result.CandidatesTruncated = true;
					return Result;
				}
				if (Context.Hits.empty()) return Result;

				std::ranges::sort(Context.Hits, [](const RayHit &Left, const RayHit &Right) {
					if (Left.Fraction != Right.Fraction) return Left.Fraction < Right.Fraction;
					return Left.Body < Right.Body;
				});
				Result.Candidates.reserve(Context.Hits.size());
				for (const auto &Hit : Context.Hits) {
					const float NormalLength = glm::length(Hit.Normal);
					if (!IsFinite(Hit.Position) || !IsFinite(Hit.Normal) || !std::isfinite(Hit.Fraction) ||
						Hit.Fraction < 0.0f || Hit.Fraction > 1.0f || !std::isfinite(NormalLength) ||
						NormalLength < MinimumRaycastDistance) {
						Result.Status = PhysicsOperationStatus::BackendFailure;
						Result.Message = "Physics backend returned an invalid raycast hit";
						Result.Candidates.clear();
						return Result;
					}
					Result.Candidates.push_back({
						.Body = Hit.Body,
						.Position = Hit.Position,
						.Normal = Hit.Normal / NormalLength,
						.Distance = Hit.Fraction * Distance,
					});
				}
				return Result;
			}

#include "Box3DAdvancedQueries.inl"

			[[nodiscard]] PhysicsStepResult Step(const PhysicsStepConfig &Config) override {
				PhysicsStepResult Result;
				Result.EventsTruncated = ContactTrackingOverflow;
				if (!b3World_IsValid(World) || !std::isfinite(Config.DeltaTime) || Config.DeltaTime <= 0.0f ||
					Config.SubStepCount <= 0) return Result;
				runtime_detail::RecordWorkUnits(runtime_detail::WorkPhase::PhysicsBackendStep);
				const bool NeedsStep = DynamicBodyCount != 0 || StaticWorldDirty;
				runtime_detail::RecordWorkDisposition(runtime_detail::WorkPhase::PhysicsBackendStep, NeedsStep);
				// Once a wholly static world has processed its mutations, no body
				// motion or overlap can change until the next participating mutation.
				// Return fresh empty events: native event buffers must not be replayed.
				// Even sleeping dynamic bodies retain the full backend stepping path.
				if (!NeedsStep) return Result;
				StaticWorldDirty = true;
				runtime_detail::MeasureWork(runtime_detail::WorkPhase::PhysicsBackendStep,
					[&] { b3World_Step(World, Config.DeltaTime, Config.SubStepCount); });
				if (runtime_detail::ActiveWorkSample) {
					const auto Profile = b3World_GetProfile(World);
					auto Record = [](runtime_detail::WorkPhase Phase, float Milliseconds) {
						if (std::isfinite(Milliseconds) && Milliseconds >= 0 && Milliseconds < 1e12f)
							runtime_detail::RecordReportedWork(Phase, static_cast<std::uint64_t>(static_cast<double>(Milliseconds) * 1e6));
					};
					Record(runtime_detail::WorkPhase::PhysicsPairsProfile, Profile.pairs);
					Record(runtime_detail::WorkPhase::PhysicsCollideProfile, Profile.collide);
					Record(runtime_detail::WorkPhase::PhysicsSolveProfile, Profile.solve);
					Record(runtime_detail::WorkPhase::PhysicsSensorsProfile, Profile.sensors);
				}

				const auto BodyEvents = b3World_GetBodyEvents(World);
				const auto MotionCount = std::min(
					static_cast<std::size_t>(std::max(BodyEvents.moveCount, 0)),
					MaximumPhysicsEventsPerStep
				);
				Result.Motions.reserve(MotionCount);
				Result.EventsTruncated = static_cast<std::size_t>(std::max(BodyEvents.moveCount, 0)) > MotionCount;
				for (std::size_t Index = 0; Index < MotionCount; ++Index) {
					const auto &Move = BodyEvents.moveEvents[Index];
					auto *Record = static_cast<BodyRecord *>(Move.userData);
					if (!Record || FindBody(Record->Id) != Record) continue;
					// The pinned backend captures move events before its continuous pass.
					// Publish final owned body state, including any CCD correction.
#if defined(BOX3D_DOUBLE_PRECISION)
					Record->RetainedProjection.reset();
#endif
					Record->Description.Transform = Box3DConversions::FromBox3(b3Body_GetTransform(Record->Body));
					Result.Motions.push_back({Record->Id, Record->Description.Transform});
				}

				std::map<BodyPair, bool> PreviousContacts;
				auto AddContact = [&](b3ShapeId ShapeA, b3ShapeId ShapeB, PhysicsContactPhase Phase) {
					const auto ShapeKeyA = b3StoreShapeId(ShapeA);
					const auto ShapeKeyB = b3StoreShapeId(ShapeB);
					const NativePair NativeKey{std::min(ShapeKeyA, ShapeKeyB), std::max(ShapeKeyA, ShapeKeyB)};
					auto Existing = NativeContacts.find(NativeKey);
					if (Phase == PhysicsContactPhase::Began && Existing != NativeContacts.end()) return;
					if (Phase == PhysicsContactPhase::Ended && Existing == NativeContacts.end()) return;
					BodyPair Bodies;
					if (Existing != NativeContacts.end()) Bodies = Existing->second;
					else {
						auto BodyA = FindShapeOwner(ShapeA);
						auto BodyB = FindShapeOwner(ShapeB);
						if (!BodyA || !BodyB || *BodyA == *BodyB) return;
						if (*BodyB < *BodyA) std::swap(BodyA, BodyB);
						Bodies = {*BodyA, *BodyB};
					}
					if ((!PreviousContacts.contains(Bodies) && PreviousContacts.size() == MaximumPhysicsEventsPerStep) ||
						(Phase == PhysicsContactPhase::Began && NativeContacts.size() == MaximumPhysicsEventsPerStep)) {
						ContactTrackingOverflow = true;
						return;
					}
					PreviousContacts.try_emplace(Bodies, BodyContacts.contains(Bodies));
					if (Phase == PhysicsContactPhase::Began) {
						NativeContacts.emplace(NativeKey, Bodies);
						++BodyContacts[Bodies];
					} else {
						NativeContacts.erase(Existing);
						auto Count = BodyContacts.find(Bodies);
						if (Count != BodyContacts.end() && --Count->second == 0) BodyContacts.erase(Count);
					}
				};

				const auto ContactEvents = b3World_GetContactEvents(World);
				for (int Index = 0; Index < ContactEvents.beginCount; ++Index)
					AddContact(
						ContactEvents.beginEvents[Index].shapeIdA,
						ContactEvents.beginEvents[Index].shapeIdB,
						PhysicsContactPhase::Began
					);
				const auto SensorEvents = b3World_GetSensorEvents(World);
				for (int Index = 0; Index < SensorEvents.beginCount; ++Index)
					AddContact(
						SensorEvents.beginEvents[Index].sensorShapeId,
						SensorEvents.beginEvents[Index].visitorShapeId,
						PhysicsContactPhase::Began
					);
				for (int Index = 0; Index < ContactEvents.endCount; ++Index)
					AddContact(ContactEvents.endEvents[Index].shapeIdA,
						ContactEvents.endEvents[Index].shapeIdB, PhysicsContactPhase::Ended);
				for (int Index = 0; Index < SensorEvents.endCount; ++Index)
					AddContact(
						SensorEvents.endEvents[Index].sensorShapeId,
						SensorEvents.endEvents[Index].visitorShapeId,
						PhysicsContactPhase::Ended
					);
				for (const auto &[Bodies, WasTouching] : PreviousContacts) {
					const bool IsTouching = BodyContacts.contains(Bodies);
					if (IsTouching != WasTouching && FindBody(Bodies.first) && FindBody(Bodies.second))
						Result.Contacts.push_back({Bodies.first, Bodies.second,
							IsTouching ? PhysicsContactPhase::Began : PhysicsContactPhase::Ended});
				}
				Result.EventsTruncated = Result.EventsTruncated || ContactTrackingOverflow;
				StaticWorldDirty = false;
				// Copy the entire bounded native event batch before retiring any joint;
				// userData is backend-owned and never leaves this adapter.
				const auto JointEvents = b3World_GetJointEvents(World);
				const auto JointEventCount = std::min<std::size_t>(std::max(JointEvents.count, 0), MaximumPhysicsConstraints);
				Result.ConstraintEventsTruncated = static_cast<std::size_t>(std::max(JointEvents.count, 0)) > JointEventCount;
				Result.EventsTruncated = Result.EventsTruncated || Result.ConstraintEventsTruncated;
				Result.BrokenConstraints.reserve(JointEventCount);
				for (std::size_t Index = 0; Index < JointEventCount; ++Index) {
					const auto &Event = JointEvents.jointEvents[Index];
					auto *Record = static_cast<ConstraintRecord *>(Event.userData);
					if (!Record || FindConstraint(Record->Id) != Record || !B3_ID_EQUALS(Record->Joint, Event.jointId)) continue;
					if (Record->Description.BreakForce > 0.0f || Record->Description.BreakTorque > 0.0f)
						Result.BrokenConstraints.push_back(Record->Id);
				}
				std::sort(Result.BrokenConstraints.begin(), Result.BrokenConstraints.end());
				Result.BrokenConstraints.erase(std::unique(Result.BrokenConstraints.begin(), Result.BrokenConstraints.end()),
					Result.BrokenConstraints.end());
				for (const auto Constraint : Result.BrokenConstraints) (void)DestroyConstraint(Constraint);
				return Result;
			}

		  private:
			using BodyPair = std::pair<PhysicsBodyId, PhysicsBodyId>;
			using NativePair = std::pair<std::uint64_t, std::uint64_t>;
			std::map<NativePair, BodyPair> NativeContacts;
			std::map<BodyPair, std::size_t> BodyContacts;
			bool ContactTrackingOverflow = false;

			void ForgetBodyContacts(PhysicsBodyId Body) {
				std::erase_if(NativeContacts, [&](const auto &Entry) {
					return Entry.second.first == Body || Entry.second.second == Body;
				});
				std::erase_if(BodyContacts, [&](const auto &Entry) {
					return Entry.first.first == Body || Entry.first.second == Body;
				});
			}
			struct NativeMesh {
				std::vector<physics_detail::OwnedBox3DMesh> Chunks;
				std::shared_ptr<const PhysicsTriangleMesh> Source;
				Box3DPhysicsBackend *Owner = nullptr;
				std::shared_ptr<physics_detail::Box3DMeshCookLedger> Lifetime;
				std::size_t CanonicalBytes = 0;
				std::size_t NativeBytes = 0;
				~NativeMesh() {
					if (Owner && (!Lifetime || Lifetime->Alive.load(std::memory_order_acquire))) Owner->RetireNativeMesh(*this);
				}
			};
			struct MeshAdoption final : PhysicsMeshAdoption {
				std::vector<std::shared_ptr<NativeMesh>> Resources;
			};

			struct BodyRecord {
#if defined(BOX3D_DOUBLE_PRECISION)
				bool RequiresReference = false;
				std::optional<glm::vec3> RetainedProjection;
#endif
				PhysicsBodyId Id{};
				PhysicsBodyDesc Description{};
				b3BodyId Body{};
				b3ShapeId Shape{};
				std::vector<b3ShapeId> AdditionalShapes;
				std::shared_ptr<NativeMesh> Mesh;
				mutable std::uint64_t RaycastEpoch = 0;
				mutable std::size_t RaycastHitIndex = 0;
			};

			template <typename Callback> static void ForEachShape(const BodyRecord &Record, Callback &&Visit) {
				Visit(Record.Shape);
				for (const auto Shape : Record.AdditionalShapes) Visit(Shape);
			}

			struct ConstraintRecord {
				PhysicsConstraintId Id{};
				PhysicsConstraintDesc Description{};
				b3JointId Joint{};
			};

			template <typename RecordType> struct SlotEntry {
				std::uint32_t Generation = 1;
				std::unique_ptr<RecordType> Record;
			};

			b3WorldId World{};
			std::size_t DynamicBodyCount = 0;
			std::size_t FailedMeshAdmissions = 0;
			std::size_t ActiveMeshResources = 0;
			std::size_t ActiveMeshConsumers = 0;
			std::size_t ActiveCanonicalBytes = 0;
			std::size_t ActiveNativeBytes = 0;
			std::size_t CreatedMeshResources = 0;
			std::size_t RetiredMeshResources = 0;
			std::size_t CreatedMeshConsumers = 0;
			std::size_t RetiredMeshConsumers = 0;
			std::size_t ActiveMeshShapes = 0;
			std::size_t CreatedMeshShapes = 0;
			std::size_t RetiredMeshShapes = 0;
			std::size_t ActiveNativeChunks = 0;
			std::size_t PeakBuildNativeBytes = 0;
			std::string LastMeshAdmissionFailure;
			std::size_t CollisionResourceLimit = MaximumPhysicsCollisionResources;
			std::size_t CollisionConsumerLimit = MaximumPhysicsCollisionConsumers;
			std::size_t CollisionCanonicalByteLimit = MaximumPhysicsCollisionCanonicalBytes;
			std::size_t CollisionNativeByteLimit = MaximumPhysicsCollisionNativeBytes;
			std::size_t CollisionMeshShapeLimit = MaximumPhysicsCollisionMeshShapes;
			std::size_t ConstraintLimit = MaximumPhysicsConstraints;
			std::size_t ActiveConstraintCount = 0;
			mutable std::uint64_t RaycastEpoch = 0;
			bool StaticWorldDirty = true;
			std::vector<SlotEntry<BodyRecord>> BodySlots;
			std::vector<std::uint32_t> FreeBodySlots;
			std::vector<SlotEntry<ConstraintRecord>> ConstraintSlots;
			std::vector<std::uint32_t> FreeConstraintSlots;
			std::unordered_map<std::uint64_t, PhysicsBodyId> ShapeOwners;
			std::unordered_map<std::string, std::weak_ptr<NativeMesh>> NativeMeshes;
			std::shared_ptr<physics_detail::Box3DMeshCookLedger> CookLedger;

			void RetireMeshConsumer(const BodyRecord &Record) {
				--ActiveMeshConsumers;
				++RetiredMeshConsumers;
				ActiveMeshShapes -= Record.Mesh->Chunks.size();
				RetiredMeshShapes += Record.Mesh->Chunks.size();
			}

			void RetireNativeMesh(const NativeMesh &Mesh) {
				--ActiveMeshResources;
				ActiveCanonicalBytes -= Mesh.CanonicalBytes;
				ActiveNativeBytes -= Mesh.NativeBytes;
				ActiveNativeChunks -= Mesh.Chunks.size();
				++RetiredMeshResources;
			}

			[[nodiscard]] std::shared_ptr<NativeMesh> GetNativeMesh(
				const std::shared_ptr<const PhysicsTriangleMesh> &Source
			) {
				terrain::trace::Scope Trace("PhysicsNativeMeshLookupOrCook");
				if (!Source || !Source->Positions || !Source->Indices || Source->ResourceId.empty() ||
					Source->ResourceId.size() > MaximumPhysicsCollisionResourceIdBytes ||
					Source->Positions->size() < 3 || Source->Positions->size() > 262144 ||
					Source->Indices->empty() || Source->Indices->size() > 1048575 ||
					Source->Indices->size() % 3 != 0) {
					LastMeshAdmissionFailure = "Mesh collision resource exceeds a geometry bound or is malformed";
					return {};
				}
				const auto Key = Source->ResourceId + ":" + std::to_string(Source->ContentRevision);
				if (auto Found = NativeMeshes.find(Key); Found != NativeMeshes.end()) {
					if (auto Cached = Found->second.lock()) {
						if (Cached->Source->Positions == Source->Positions && Cached->Source->Indices == Source->Indices)
							return Cached;
						LastMeshAdmissionFailure = "Mesh collision resource revision conflicts with an active resource";
						return {};
					}
					NativeMeshes.erase(Found);
				}
				const auto CanonicalBytes = Source->Positions->size() * sizeof(glm::vec3) +
					Source->Indices->size() * sizeof(std::uint32_t);
				std::size_t ReservedResources{}, ReservedCanonical{}, ReservedNative{};
				if (CookLedger) {
					std::scoped_lock Lock(CookLedger->Mutex);
					ReservedResources = CookLedger->Resources; ReservedCanonical = CookLedger->Canonical; ReservedNative = CookLedger->Native;
				}
				if (ActiveMeshResources + ReservedResources >= CollisionResourceLimit) {
					LastMeshAdmissionFailure = "Mesh collision resource limit reached";
					return {};
				}
				if (CanonicalBytes > CollisionCanonicalByteLimit - std::min(CollisionCanonicalByteLimit, ActiveCanonicalBytes + ReservedCanonical)) {
					LastMeshAdmissionFailure = "Mesh collision canonical-byte limit reached";
					return {};
				}
				std::erase_if(NativeMeshes, [](const auto &Entry) { return Entry.second.expired(); });
				std::vector<b3Vec3> Vertices;
				Vertices.reserve(Source->Positions->size());
				for (const auto &Position : *Source->Positions) {
					if (!IsFinite(Position)) {
						LastMeshAdmissionFailure = "Mesh collision contains non-finite vertices";
						return {};
					}
					Vertices.push_back(Box3DConversions::ToBox3(Position));
				}
				std::vector<std::int32_t> Indices;
				Indices.reserve(Source->Indices->size());
				for (const auto Index : *Source->Indices) {
					if (Index >= Vertices.size()) {
						LastMeshAdmissionFailure = "Mesh collision index exceeds vertex count";
						return {};
					}
					Indices.push_back(static_cast<std::int32_t>(Index));
				}
				for (std::size_t Index = 0; Index < Indices.size(); Index += 3) {
					const auto &A = (*Source->Positions)[Indices[Index]];
					const auto &B = (*Source->Positions)[Indices[Index + 1]];
					const auto &C = (*Source->Positions)[Indices[Index + 2]];
					const auto Cross = glm::cross(B - A, C - A);
					if (!IsFinite(Cross) || glm::dot(Cross, Cross) < 1.0e-10f) {
						LastMeshAdmissionFailure = "Mesh collision contains degenerate triangles";
						return {};
					}
				}
				auto Built = physics_detail::BuildBox3DMeshChunks(Vertices, Indices,
					CollisionNativeByteLimit - std::min(CollisionNativeByteLimit, ActiveNativeBytes + ReservedNative));
				if (!Built) {
					LastMeshAdmissionFailure = Built.error() == "Mesh chunk staging exceeds native-byte budget"
						? "Mesh collision native-byte limit reached" : Built.error();
					return {};
				}
				auto Mesh = std::make_shared<NativeMesh>();
				Mesh->Chunks = std::move(Built->Chunks);
				Mesh->Source = Source;
				Mesh->Owner = this;
				Mesh->CanonicalBytes = CanonicalBytes;
				Mesh->NativeBytes = Built->NativeBytes;
				PeakBuildNativeBytes = std::max(PeakBuildNativeBytes, ActiveNativeBytes + Built->PeakStagingNativeBytes);
				++ActiveMeshResources;
				ActiveCanonicalBytes += CanonicalBytes;
				ActiveNativeBytes += Mesh->NativeBytes;
				ActiveNativeChunks += Mesh->Chunks.size();
				++CreatedMeshResources;
				NativeMeshes[Key] = Mesh;
				return Mesh;
			}

			[[nodiscard]] BodyRecord *FindBody(PhysicsBodyId Id) {
				return const_cast<BodyRecord *>(std::as_const(*this).FindBody(Id));
			}

			[[nodiscard]] const BodyRecord *FindBody(PhysicsBodyId Id) const {
				if (!Id.IsValid() || Id.Slot >= BodySlots.size()) return nullptr;
				const auto &Entry = BodySlots[Id.Slot];
				if (Entry.Generation != Id.Generation || !Entry.Record || !b3Body_IsValid(Entry.Record->Body)) return nullptr;
				return Entry.Record.get();
			}

			[[nodiscard]] ConstraintRecord *FindConstraint(PhysicsConstraintId Id) {
				return const_cast<ConstraintRecord *>(std::as_const(*this).FindConstraint(Id));
			}

			[[nodiscard]] const ConstraintRecord *FindConstraint(PhysicsConstraintId Id) const {
				if (!Id.IsValid() || Id.Slot >= ConstraintSlots.size()) return nullptr;
				const auto &Entry = ConstraintSlots[Id.Slot];
				if (Entry.Generation != Id.Generation || !Entry.Record || !b3Joint_IsValid(Entry.Record->Joint))
					return nullptr;
				return Entry.Record.get();
			}

			[[nodiscard]] PhysicsBodyId AllocateBody() {
				std::uint32_t Slot;
				if (FreeBodySlots.empty()) {
					Slot = static_cast<std::uint32_t>(BodySlots.size());
					BodySlots.push_back({});
				} else {
					Slot = FreeBodySlots.back();
					FreeBodySlots.pop_back();
				}
				return {Slot, BodySlots[Slot].Generation};
			}

			void ReleaseBody(PhysicsBodyId Id) {
				auto &Entry = BodySlots[Id.Slot];
				Entry.Record.reset();
				if (Entry.Generation == std::numeric_limits<std::uint32_t>::max()) return;
				++Entry.Generation;
				FreeBodySlots.push_back(Id.Slot);
			}

			[[nodiscard]] PhysicsConstraintId AllocateConstraint() {
				std::uint32_t Slot;
				if (FreeConstraintSlots.empty()) {
					Slot = static_cast<std::uint32_t>(ConstraintSlots.size());
					ConstraintSlots.push_back({});
				} else {
					Slot = FreeConstraintSlots.back();
					FreeConstraintSlots.pop_back();
				}
				return {Slot, ConstraintSlots[Slot].Generation};
			}

			void ReleaseConstraint(PhysicsConstraintId Id) {
				auto &Entry = ConstraintSlots[Id.Slot];
				Entry.Record.reset();
				if (Entry.Generation == std::numeric_limits<std::uint32_t>::max()) return;
				++Entry.Generation;
				FreeConstraintSlots.push_back(Id.Slot);
			}

			[[nodiscard]] b3ShapeId CreateShape(
				b3BodyId Body,
				PhysicsBodyId Owner,
				const PhysicsBodyDesc &Description,
				bool UpdateMass,
				std::shared_ptr<NativeMesh> &Mesh,
				std::vector<b3ShapeId> &AdditionalShapes
			) {
				b3ShapeDef ShapeDefinition = b3DefaultShapeDef();
				ShapeDefinition.density = Description.Density;
				ShapeDefinition.baseMaterial.friction = Description.Friction;
				ShapeDefinition.baseMaterial.restitution = Description.Restitution;
				ShapeDefinition.filter.categoryBits = std::uint64_t{1} << Description.CollisionGroup;
				ShapeDefinition.filter.maskBits = Description.CollisionMask;
				ShapeDefinition.filter.groupIndex = 0;
				ShapeDefinition.isSensor = !Description.CanCollide;
				ShapeDefinition.enableSensorEvents = Description.CanTouch;
				ShapeDefinition.enableContactEvents = Description.CanCollide && Description.CanTouch;
				ShapeDefinition.updateBodyMass = UpdateMass;
				const auto Size = Description.Shape.Size;
				const auto HalfSize = Size * 0.5f;
				b3ShapeId Shape{};
				auto Rollback = [&] {
					if (b3Shape_IsValid(Shape)) {
						ShapeOwners.erase(b3StoreShapeId(Shape));
						b3DestroyShape(Shape, false);
					}
					for (const auto Extra : AdditionalShapes) {
						ShapeOwners.erase(b3StoreShapeId(Extra));
						b3DestroyShape(Extra, false);
					}
					AdditionalShapes.clear();
					Mesh.reset();
				};
				try {
				switch (Description.Shape.Kind) {
				case PhysicsShapeKind::ConvexAssembly: {
					const auto& Hulls=*Description.Shape.Hulls;
					AdditionalShapes.reserve(Hulls.size()-1);
					ShapeOwners.reserve(ShapeOwners.size()+Hulls.size());
					ShapeDefinition.updateBodyMass=false;
					const auto Cube=b3MakeBoxHull(.5f,.5f,.5f);
					const b3Vec3 Ramp[]={{-.5f,-.5f,-.5f},{.5f,-.5f,-.5f},{.5f,-.5f,.5f},{-.5f,-.5f,.5f},{.5f,.5f,-.5f},{-.5f,.5f,-.5f}};
					std::unique_ptr<b3HullData,decltype(&b3DestroyHull)> Wedge(nullptr,&b3DestroyHull);
					for (const auto& C:Hulls) {
						if (C.Kind==PhysicsShapeKind::Wedge && !Wedge) Wedge.reset(b3CreateHull(Ramp,6,6));
						const auto* Hull=C.Kind==PhysicsShapeKind::Box?&Cube.base:Wedge.get();
						if (!Hull) { Rollback(); return {}; }
						const auto New=b3CreateTransformedHullShape(Body,&ShapeDefinition,Hull,ToLocalFrame(C.Local),Box3DConversions::ToBox3(C.Size));
						if (!b3Shape_IsValid(New)) { Rollback(); return {}; }
						if (!b3Shape_IsValid(Shape)) Shape=New; else AdditionalShapes.push_back(New);
						ShapeOwners.emplace(b3StoreShapeId(New),Owner);
					}
					if (UpdateMass) b3Body_ApplyMassFromShapes(Body);
					break;
				}
				case PhysicsShapeKind::StaticTriangleMesh: {
					LastMeshAdmissionFailure.clear();
					if (ActiveMeshConsumers >= CollisionConsumerLimit) {
						++FailedMeshAdmissions;
						LastMeshAdmissionFailure = "Mesh collision consumer limit reached";
						break;
					}
					if (!IsValidScaledMesh(Description)) {
						LastMeshAdmissionFailure = "Scaled mesh collision geometry is invalid";
					} else {
						const auto Count = (Description.Shape.Mesh->Indices->size() / 3 +
							physics_detail::MaximumBox3DMeshChunkTriangles - 1) /
							physics_detail::MaximumBox3DMeshChunkTriangles;
						if (Count > CollisionMeshShapeLimit - ActiveMeshShapes) {
							++FailedMeshAdmissions;
							LastMeshAdmissionFailure = "Mesh collision native-shape limit reached";
							return {};
						}
						Mesh = GetNativeMesh(Description.Shape.Mesh);
					}
					if (Mesh) {
						AdditionalShapes.reserve(Mesh->Chunks.size() - 1);
						ShapeOwners.reserve(ShapeOwners.size() + Mesh->Chunks.size());
						for (const auto &Chunk : Mesh->Chunks) {
							const auto Created = b3CreateMeshShape(Body, &ShapeDefinition, Chunk.get(),
								Box3DConversions::ToBox3(Size));
							if (!b3Shape_IsValid(Created)) {
								Rollback();
								++FailedMeshAdmissions;
								LastMeshAdmissionFailure = "Box3D mesh chunk shape construction failed";
								return {};
							}
							if (!b3Shape_IsValid(Shape)) Shape = Created;
							else AdditionalShapes.push_back(Created);
							ShapeOwners.emplace(b3StoreShapeId(Created), Owner);
						}
					}
					if (!b3Shape_IsValid(Shape)) {
						++FailedMeshAdmissions;
						if (LastMeshAdmissionFailure.empty()) LastMeshAdmissionFailure = "Box3D mesh shape construction failed";
					}
					else {
						++ActiveMeshConsumers;
						++CreatedMeshConsumers;
						ActiveMeshShapes += Mesh->Chunks.size();
						CreatedMeshShapes += Mesh->Chunks.size();
					}
					break;
				}
				case PhysicsShapeKind::Box: {
					auto Hull = b3MakeBoxHull(HalfSize.x, HalfSize.y, HalfSize.z);
					Shape = b3CreateHullShape(Body, &ShapeDefinition, &Hull.base);
					break;
				}
				case PhysicsShapeKind::Wedge: {
					b3Vec3 Points[6] = {
						{-HalfSize.x, -HalfSize.y, -HalfSize.z},
						{HalfSize.x, -HalfSize.y, -HalfSize.z},
						{HalfSize.x, -HalfSize.y, HalfSize.z},
						{-HalfSize.x, -HalfSize.y, HalfSize.z},
						{HalfSize.x, HalfSize.y, -HalfSize.z},
						{-HalfSize.x, HalfSize.y, -HalfSize.z},
					};
					auto *Hull = b3CreateHull(Points, 6, 6);
					if (Hull) {
						Shape = b3CreateHullShape(Body, &ShapeDefinition, Hull);
						b3DestroyHull(Hull);
					}
					break;
				}
				case PhysicsShapeKind::CornerWedge: {
					b3Vec3 Points[5] = {
						{-HalfSize.x, -HalfSize.y, -HalfSize.z},
						{HalfSize.x, -HalfSize.y, -HalfSize.z},
						{HalfSize.x, -HalfSize.y, HalfSize.z},
						{-HalfSize.x, -HalfSize.y, HalfSize.z},
						{-HalfSize.x, HalfSize.y, -HalfSize.z},
					};
					auto *Hull = b3CreateHull(Points, 5, 5);
					if (Hull) {
						Shape = b3CreateHullShape(Body, &ShapeDefinition, Hull);
						b3DestroyHull(Hull);
					}
					break;
				}
				case PhysicsShapeKind::Ball: {
					b3Sphere Sphere{.center = {0.0f, 0.0f, 0.0f}, .radius = std::min({HalfSize.x, HalfSize.y, HalfSize.z})};
					Shape = b3CreateSphereShape(Body, &ShapeDefinition, &Sphere);
					break;
				}
				case PhysicsShapeKind::Cylinder: {
					auto *Cylinder = b3CreateCylinder(
						Size.y,
						std::min(HalfSize.x, HalfSize.z),
						-HalfSize.y,
						CylinderSides
					);
					if (Cylinder) {
						Shape = b3CreateHullShape(Body, &ShapeDefinition, Cylinder);
						b3DestroyHull(Cylinder);
					}
					break;
				}
				}
				if (b3Shape_IsValid(Shape) && !Mesh) ShapeOwners[b3StoreShapeId(Shape)] = Owner;
				return Shape;
				} catch (const std::exception &) {
					Rollback();
					if (Description.Shape.Kind == PhysicsShapeKind::StaticTriangleMesh) {
						++FailedMeshAdmissions;
						LastMeshAdmissionFailure = "GeometryMemory";
					}
					return {};
				}
			}

			[[nodiscard]] std::optional<PhysicsBodyId> FindShapeOwner(b3ShapeId Shape) const {
				auto Found = ShapeOwners.find(b3StoreShapeId(Shape));
				if (Found == ShapeOwners.end() || !FindBody(Found->second)) return std::nullopt;
				return Found->second;
			}

			[[nodiscard]] static PhysicsOperationResult InvalidBody() {
				return {PhysicsOperationStatus::InvalidId, "Physics body identity is invalid or stale"};
			}
		};
	}

	std::unique_ptr<IPhysicsBackend> CreatePhysicsBackend(const PhysicsWorldConfig &Config) {
		return std::make_unique<Box3DPhysicsBackend>(Config);
	}
}
