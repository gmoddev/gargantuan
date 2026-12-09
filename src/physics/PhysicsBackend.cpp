#include "gargantuan/physics/PhysicsBackend.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"

#include <stdexcept>
#include <utility>

namespace gargantuan {
	PhysicsWorld::PhysicsWorld(const PhysicsWorldConfig &Config) : Backend(CreatePhysicsBackend(Config)) {
		if (!Backend || !Backend->IsValid()) throw std::runtime_error("[Physics:Backend] Failed to create physics world");
	}

	PhysicsWorld::PhysicsWorld(std::unique_ptr<IPhysicsBackend> Backend) : Backend(std::move(Backend)) {
		if (!this->Backend || !this->Backend->IsValid())
			throw std::invalid_argument("[Physics:Backend] PhysicsWorld requires a valid backend");
	}

	PhysicsWorld::~PhysicsWorld() = default;
	PhysicsWorld::PhysicsWorld(PhysicsWorld &&) noexcept = default;
	PhysicsWorld &PhysicsWorld::operator=(PhysicsWorld &&) noexcept = default;

	bool PhysicsWorld::IsValid() const { return Backend && Backend->IsValid(); }
	bool PhysicsWorld::IsBodyValid(PhysicsBodyId Body) const { return Backend && Backend->IsBodyValid(Body); }
	bool PhysicsWorld::IsConstraintValid(PhysicsConstraintId Constraint) const {
		return Backend && Backend->IsConstraintValid(Constraint);
	}
	PhysicsBodyId PhysicsWorld::CreateBody(const PhysicsBodyDesc &Description) {
		return Backend ? Backend->CreateBody(Description) : PhysicsBodyId{};
	}
	std::expected<std::shared_ptr<PhysicsMeshPreparation>, PhysicsOperationResult>
	PhysicsWorld::ReserveMeshPreparation(std::span<const PhysicsMeshPreparationSize> Sizes) {
		AssertAuthoritativeMutation("[Physics:ReserveMeshPreparation]");
		if (!Backend) return std::unexpected(PhysicsOperationResult{PhysicsOperationStatus::BackendFailure, "Physics backend is unavailable"});
		return Backend->ReserveMeshPreparation(Sizes);
	}
	std::expected<std::unique_ptr<PhysicsMeshAdoption>, PhysicsOperationResult>
	PhysicsWorld::AdmitMeshPreparation(const std::shared_ptr<PhysicsMeshPreparation> &Preparation) {
		AssertAuthoritativeMutation("[Physics:AdmitMeshPreparation]");
		if (!Backend) return std::unexpected(PhysicsOperationResult{PhysicsOperationStatus::BackendFailure, "Physics backend is unavailable"});
		return Backend->AdmitMeshPreparation(Preparation);
	}
	PhysicsOperationResult PhysicsWorld::UpdateBody(PhysicsBodyId Body, const PhysicsBodyDesc &Description) {
		return Backend ? Backend->UpdateBody(Body, Description)
			: PhysicsOperationResult{PhysicsOperationStatus::BackendFailure, "Physics backend is unavailable"};
	}
	PhysicsOperationResult PhysicsWorld::DestroyBody(PhysicsBodyId Body) {
		return Backend ? Backend->DestroyBody(Body)
			: PhysicsOperationResult{PhysicsOperationStatus::BackendFailure, "Physics backend is unavailable"};
	}
	PhysicsOperationResult PhysicsWorld::PrepareAssemblyReplacement(std::span<const PhysicsBodyId> Existing,std::size_t Staged) {
		return Backend?Backend->PrepareAssemblyReplacement(Existing,Staged):
			PhysicsOperationResult{PhysicsOperationStatus::BackendFailure,"Physics backend is unavailable"};
	}
	PhysicsConstraintId PhysicsWorld::CreateConstraint(const PhysicsConstraintDesc &Description) {
		return Backend ? Backend->CreateConstraint(Description) : PhysicsConstraintId{};
	}
	PhysicsConstraintCreateResult PhysicsWorld::TryCreateConstraint(const PhysicsConstraintDesc &Description) {
		return Backend ? Backend->TryCreateConstraint(Description) : PhysicsConstraintCreateResult{
			{}, {PhysicsOperationStatus::BackendFailure, "Physics backend is unavailable"}};
	}
	PhysicsOperationResult PhysicsWorld::UpdateConstraint(PhysicsConstraintId Constraint, const PhysicsConstraintDesc &Description) {
		return Backend ? Backend->UpdateConstraint(Constraint, Description)
			: PhysicsOperationResult{PhysicsOperationStatus::BackendFailure, "Physics backend is unavailable"};
	}
	PhysicsOperationResult PhysicsWorld::DestroyConstraint(PhysicsConstraintId Constraint) {
		return Backend ? Backend->DestroyConstraint(Constraint)
			: PhysicsOperationResult{PhysicsOperationStatus::BackendFailure, "Physics backend is unavailable"};
	}
	PhysicsOperationResult PhysicsWorld::ApplyLinearImpulse(PhysicsBodyId Body, glm::vec3 Impulse) {
		return Backend ? Backend->ApplyLinearImpulse(Body, Impulse)
			: PhysicsOperationResult{PhysicsOperationStatus::BackendFailure, "Physics backend is unavailable"};
	}
	PhysicsOperationResult PhysicsWorld::ApplyAngularImpulse(PhysicsBodyId Body, glm::vec3 Impulse) {
		return Backend ? Backend->ApplyAngularImpulse(Body, Impulse)
			: PhysicsOperationResult{PhysicsOperationStatus::BackendFailure, "Physics backend is unavailable"};
	}
	PhysicsOperationResult PhysicsWorld::ApplyImpulseAtPosition(PhysicsBodyId Body, glm::vec3 Impulse, glm::vec3 Position) {
		return Backend ? Backend->ApplyImpulseAtPosition(Body, Impulse, Position)
			: PhysicsOperationResult{PhysicsOperationStatus::BackendFailure, "Physics backend is unavailable"};
	}
	PhysicsOperationResult PhysicsWorld::ApplyForce(PhysicsBodyId Body, glm::vec3 Force) {
		return Backend ? Backend->ApplyForce(Body, Force)
			: PhysicsOperationResult{PhysicsOperationStatus::BackendFailure, "Physics backend is unavailable"};
	}
	PhysicsOperationResult PhysicsWorld::ApplyTorque(PhysicsBodyId Body, glm::vec3 Torque) {
		return Backend ? Backend->ApplyTorque(Body, Torque)
			: PhysicsOperationResult{PhysicsOperationStatus::BackendFailure, "Physics backend is unavailable"};
	}
	PhysicsOperationResult PhysicsWorld::SetLinearVelocity(PhysicsBodyId Body, glm::vec3 Velocity) {
		return Backend ? Backend->SetLinearVelocity(Body, Velocity)
			: PhysicsOperationResult{PhysicsOperationStatus::BackendFailure, "Physics backend is unavailable"};
	}
	PhysicsOperationResult PhysicsWorld::SetAngularVelocity(PhysicsBodyId Body, glm::vec3 Velocity) {
		return Backend ? Backend->SetAngularVelocity(Body, Velocity)
			: PhysicsOperationResult{PhysicsOperationStatus::BackendFailure, "Physics backend is unavailable"};
	}
	PhysicsOperationResult PhysicsWorld::SetAwake(PhysicsBodyId Body, bool Awake) {
		return Backend ? Backend->SetAwake(Body, Awake)
			: PhysicsOperationResult{PhysicsOperationStatus::BackendFailure, "Physics backend is unavailable"};
	}
	PhysicsOperationResult PhysicsWorld::SetGravity(glm::vec3 Gravity) {
		return Backend ? Backend->SetGravity(Gravity)
			: PhysicsOperationResult{PhysicsOperationStatus::BackendFailure, "Physics backend is unavailable"};
	}
	std::optional<PhysicsBodyState> PhysicsWorld::GetBodyState(PhysicsBodyId Body) const {
		return Backend ? Backend->GetBodyState(Body) : std::nullopt;
	}
	std::optional<PhysicsMassProperties> PhysicsWorld::GetMassProperties(PhysicsBodyId Body) const {
		return Backend?Backend->GetMassProperties(Body):std::nullopt;
	}
	PhysicsCollisionResidency PhysicsWorld::GetCollisionResidency() const {
		return Backend ? Backend->GetCollisionResidency() : PhysicsCollisionResidency{};
	}
	PhysicsKinematicMotionResult
	PhysicsWorld::MoveKinematicCapsule(const PhysicsKinematicMotionRequest &Request) const {
		return Backend ? Backend->MoveKinematicCapsule(Request)
					   : PhysicsKinematicMotionResult{
							 .Status = PhysicsOperationStatus::BackendFailure,
							 .Message = "Physics backend is unavailable",
						 };
	}
	PhysicsRaycastResult PhysicsWorld::Raycast(const PhysicsRaycastRequest &Request) const {
		return Backend ? Backend->Raycast(Request)
					   : PhysicsRaycastResult{
							 .Status = PhysicsOperationStatus::BackendFailure,
							 .Message = "Physics backend is unavailable",
						 };
	}
	PhysicsRaycastResult PhysicsWorld::ShapeCast(const PhysicsShapeCastRequest &Request) const {
		return Backend ? Backend->ShapeCast(Request) : PhysicsRaycastResult{.Status = PhysicsOperationStatus::BackendFailure, .Message = "Physics backend unavailable"};
	}
	PhysicsOverlapResult PhysicsWorld::Overlap(const PhysicsOverlapRequest &Request) const {
		return Backend ? Backend->Overlap(Request) : PhysicsOverlapResult{.Status = PhysicsOperationStatus::BackendFailure, .Message = "Physics backend unavailable"};
	}
	PhysicsStepResult PhysicsWorld::Step(const PhysicsStepConfig &Config) {
		return Backend ? Backend->Step(Config) : PhysicsStepResult{};
	}
}
