#pragma once

#include "gargantuan/physics/PhysicsQueryTypes.hpp"
#include "gargantuan/physics/PhysicsMeshPreparation.hpp"

#include <memory>
#include <expected>
#include <optional>
#include <span>

namespace gargantuan {
	struct WorldOrigin;

	// Optional synchronous native operations in a single solver. Reference is
	// relative to the fixed solver frame. All descriptor and query projections
	// are local to Reference. Local values are authoritative before projection.
	// A different reference is a change of coordinates, never a physics write.
	class IPhysicsTranslation {
		friend class WorldRoot;
		// Only the owner applying the current movement may report that it
		// kept an earlier rounded projection below its notification threshold.
		virtual void RetainBodyProjection(PhysicsBodyId Body, glm::vec3 Position) noexcept = 0;

	  public:
		virtual ~IPhysicsTranslation() = default;
		[[nodiscard]] virtual PhysicsBodyId CreateBodyIn(const WorldOrigin &Reference, glm::dvec3 Local,
			const PhysicsBodyDesc &Description) = 0;
		virtual PhysicsOperationResult UpdateBodyIn(PhysicsBodyId Body, const WorldOrigin &Reference,
			glm::dvec3 Local, const PhysicsBodyDesc &Description) = 0;
		[[nodiscard]] virtual std::optional<glm::dvec3> GetBodyPosition(PhysicsBodyId Body) const = 0;
		virtual PhysicsOperationResult ApplyImpulseIn(PhysicsBodyId Body, glm::vec3 Impulse,
			const WorldOrigin &Reference, glm::dvec3 Local) = 0;
		[[nodiscard]] virtual PhysicsRaycastResult RaycastIn(const WorldOrigin &Reference, glm::dvec3 Local,
			const PhysicsRaycastRequest &Request) const = 0;
		[[nodiscard]] virtual PhysicsKinematicMotionResult MoveKinematicCapsuleIn(const WorldOrigin &Reference,
			const PhysicsKinematicMotionRequest &Request) const = 0;
	};

	class IPhysicsBackend {
	  public:
		virtual ~IPhysicsBackend() = default;
		[[nodiscard]] virtual IPhysicsTranslation *GetWorldTranslation() noexcept { return nullptr; }

		[[nodiscard]] virtual bool IsValid() const = 0;
		[[nodiscard]] virtual bool IsBodyValid(PhysicsBodyId Body) const = 0;
		[[nodiscard]] virtual bool IsConstraintValid(PhysicsConstraintId Constraint) const = 0;
		[[nodiscard]] virtual PhysicsBodyId CreateBody(const PhysicsBodyDesc &Description) = 0;
		// Success with a null permit means the provider retains synchronous cooking.
		[[nodiscard]] virtual std::expected<std::shared_ptr<PhysicsMeshPreparation>, PhysicsOperationResult>
		ReserveMeshPreparation(std::span<const PhysicsMeshPreparationSize>) {
			return std::shared_ptr<PhysicsMeshPreparation>{};
		}
		[[nodiscard]] virtual std::expected<std::unique_ptr<PhysicsMeshAdoption>, PhysicsOperationResult>
		AdmitMeshPreparation(const std::shared_ptr<PhysicsMeshPreparation> &) {
			return std::unexpected(PhysicsOperationResult{PhysicsOperationStatus::BackendFailure, "Detached mesh preparation is unsupported"});
		}
		virtual PhysicsOperationResult UpdateBody(PhysicsBodyId Body, const PhysicsBodyDesc &Description) = 0;
		virtual PhysicsOperationResult DestroyBody(PhysicsBodyId Body) = 0;
		// Preflight a bounded Main-only swap. Jointed or stale native bodies must remain live.
		virtual PhysicsOperationResult PrepareAssemblyReplacement(std::span<const PhysicsBodyId>,std::size_t) {
			return {PhysicsOperationStatus::BackendFailure,"Assembly replacement is unsupported"};
		}
		[[nodiscard]] virtual PhysicsConstraintId CreateConstraint(const PhysicsConstraintDesc &Description) = 0;
		[[nodiscard]] virtual PhysicsConstraintCreateResult TryCreateConstraint(const PhysicsConstraintDesc &Description) {
			const auto Constraint = CreateConstraint(Description);
			return {Constraint, Constraint.IsValid() ? PhysicsOperationResult{} :
				PhysicsOperationResult{PhysicsOperationStatus::BackendFailure, "Constraint creation failed"}};
		}
		// Updates live tuning without changing identity. Unsupported structural changes fail
		// without mutation so the coordinator can attempt candidate-first replacement.
		virtual PhysicsOperationResult UpdateConstraint(PhysicsConstraintId, const PhysicsConstraintDesc &) {
			return {PhysicsOperationStatus::BackendFailure, "In-place constraint updates are unsupported"};
		}
		virtual PhysicsOperationResult DestroyConstraint(PhysicsConstraintId Constraint) = 0;
		virtual PhysicsOperationResult ApplyLinearImpulse(PhysicsBodyId Body, glm::vec3 Impulse) = 0;
		virtual PhysicsOperationResult ApplyAngularImpulse(PhysicsBodyId, glm::vec3) { return {PhysicsOperationStatus::BackendFailure, "Angular impulse is unsupported"}; }
		virtual PhysicsOperationResult ApplyImpulseAtPosition(PhysicsBodyId, glm::vec3, glm::vec3) { return {PhysicsOperationStatus::BackendFailure, "Point impulse is unsupported"}; }
		virtual PhysicsOperationResult ApplyForce(PhysicsBodyId, glm::vec3) { return {PhysicsOperationStatus::BackendFailure, "Force is unsupported"}; }
		virtual PhysicsOperationResult ApplyTorque(PhysicsBodyId, glm::vec3) { return {PhysicsOperationStatus::BackendFailure, "Torque is unsupported"}; }
		virtual PhysicsOperationResult SetLinearVelocity(PhysicsBodyId, glm::vec3) { return {PhysicsOperationStatus::BackendFailure, "Linear velocity is unsupported"}; }
		virtual PhysicsOperationResult SetAngularVelocity(PhysicsBodyId, glm::vec3) { return {PhysicsOperationStatus::BackendFailure, "Angular velocity is unsupported"}; }
		virtual PhysicsOperationResult SetAwake(PhysicsBodyId, bool) { return {PhysicsOperationStatus::BackendFailure, "Sleep control is unsupported"}; }
		virtual PhysicsOperationResult SetGravity(glm::vec3 Gravity) = 0;
		[[nodiscard]] virtual std::optional<PhysicsBodyState> GetBodyState(PhysicsBodyId Body) const = 0;
		[[nodiscard]] virtual std::optional<PhysicsMassProperties> GetMassProperties(PhysicsBodyId) const { return {}; }
		[[nodiscard]] virtual PhysicsCollisionResidency GetCollisionResidency() const { return {}; }
		[[nodiscard]] virtual PhysicsKinematicMotionResult
		MoveKinematicCapsule(const PhysicsKinematicMotionRequest &Request) const = 0;
		[[nodiscard]] virtual PhysicsRaycastResult Raycast(const PhysicsRaycastRequest &Request) const = 0;
		[[nodiscard]] virtual PhysicsRaycastResult ShapeCast(const PhysicsShapeCastRequest &) const { return {.Status = PhysicsOperationStatus::BackendFailure, .Message = "Shape casts are unsupported"}; }
		[[nodiscard]] virtual PhysicsOverlapResult Overlap(const PhysicsOverlapRequest &) const { return {.Status = PhysicsOperationStatus::BackendFailure, .Message = "Overlaps are unsupported"}; }
		[[nodiscard]] virtual PhysicsStepResult Step(const PhysicsStepConfig &Config) = 0;
	};

	[[nodiscard]] std::unique_ptr<IPhysicsBackend> CreatePhysicsBackend(const PhysicsWorldConfig &Config);

	class PhysicsWorld {
	  public:
		explicit PhysicsWorld(const PhysicsWorldConfig &Config);
		explicit PhysicsWorld(std::unique_ptr<IPhysicsBackend> Backend);
		~PhysicsWorld();

		PhysicsWorld(const PhysicsWorld &) = delete;
		PhysicsWorld &operator=(const PhysicsWorld &) = delete;
		PhysicsWorld(PhysicsWorld &&) noexcept;
		PhysicsWorld &operator=(PhysicsWorld &&) noexcept;

		// Borrowed for the lifetime of this backend. Null means unsupported.
		[[nodiscard]] IPhysicsTranslation *GetWorldTranslation() noexcept {
			return Backend ? Backend->GetWorldTranslation() : nullptr;
		}
		[[nodiscard]] const IPhysicsTranslation *GetWorldTranslation() const noexcept {
			return Backend ? Backend->GetWorldTranslation() : nullptr;
		}
		[[nodiscard]] bool IsValid() const;
		[[nodiscard]] bool IsBodyValid(PhysicsBodyId Body) const;
		[[nodiscard]] bool IsConstraintValid(PhysicsConstraintId Constraint) const;
		[[nodiscard]] PhysicsBodyId CreateBody(const PhysicsBodyDesc &Description);
		[[nodiscard]] std::expected<std::shared_ptr<PhysicsMeshPreparation>, PhysicsOperationResult>
		ReserveMeshPreparation(std::span<const PhysicsMeshPreparationSize> Sizes);
		[[nodiscard]] std::expected<std::unique_ptr<PhysicsMeshAdoption>, PhysicsOperationResult>
		AdmitMeshPreparation(const std::shared_ptr<PhysicsMeshPreparation> &Preparation);
		PhysicsOperationResult UpdateBody(PhysicsBodyId Body, const PhysicsBodyDesc &Description);
		PhysicsOperationResult DestroyBody(PhysicsBodyId Body);
		PhysicsOperationResult PrepareAssemblyReplacement(std::span<const PhysicsBodyId> Existing,std::size_t Staged);
		[[nodiscard]] PhysicsConstraintId CreateConstraint(const PhysicsConstraintDesc &Description);
		[[nodiscard]] PhysicsConstraintCreateResult TryCreateConstraint(const PhysicsConstraintDesc &Description);
		PhysicsOperationResult UpdateConstraint(PhysicsConstraintId Constraint, const PhysicsConstraintDesc &Description);
		PhysicsOperationResult DestroyConstraint(PhysicsConstraintId Constraint);
		PhysicsOperationResult ApplyLinearImpulse(PhysicsBodyId Body, glm::vec3 Impulse);
		PhysicsOperationResult ApplyAngularImpulse(PhysicsBodyId Body, glm::vec3 Impulse);
		PhysicsOperationResult ApplyImpulseAtPosition(PhysicsBodyId Body, glm::vec3 Impulse, glm::vec3 Position);
		PhysicsOperationResult ApplyForce(PhysicsBodyId Body, glm::vec3 Force);
		PhysicsOperationResult ApplyTorque(PhysicsBodyId Body, glm::vec3 Torque);
		PhysicsOperationResult SetLinearVelocity(PhysicsBodyId Body, glm::vec3 Velocity);
		PhysicsOperationResult SetAngularVelocity(PhysicsBodyId Body, glm::vec3 Velocity);
		PhysicsOperationResult SetAwake(PhysicsBodyId Body, bool Awake);
		PhysicsOperationResult SetGravity(glm::vec3 Gravity);
		[[nodiscard]] std::optional<PhysicsBodyState> GetBodyState(PhysicsBodyId Body) const;
		[[nodiscard]] std::optional<PhysicsMassProperties> GetMassProperties(PhysicsBodyId Body) const;
		[[nodiscard]] PhysicsCollisionResidency GetCollisionResidency() const;
		[[nodiscard]] PhysicsKinematicMotionResult
		MoveKinematicCapsule(const PhysicsKinematicMotionRequest &Request) const;
		[[nodiscard]] PhysicsRaycastResult Raycast(const PhysicsRaycastRequest &Request) const;
		[[nodiscard]] PhysicsRaycastResult ShapeCast(const PhysicsShapeCastRequest &Request) const;
		[[nodiscard]] PhysicsOverlapResult Overlap(const PhysicsOverlapRequest &Request) const;
		[[nodiscard]] PhysicsStepResult Step(const PhysicsStepConfig &Config);

	  private:
		std::unique_ptr<IPhysicsBackend> Backend;
	};
}
