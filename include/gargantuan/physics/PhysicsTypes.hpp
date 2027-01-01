#pragma once

#include "gargantuan/datatypes/CFrame.hpp"
#include "gargantuan/physics/PhysicsTriangleMesh.hpp"

#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace gargantuan {
	inline constexpr std::size_t MaximumPhysicsEventsPerStep = 65536;

	inline constexpr std::size_t MaximumKinematicCollisionPlanes = 32;
	inline constexpr std::size_t MaximumKinematicMotionIterations = 5;
	inline constexpr std::size_t MaximumRaycastFilterBodies = 4096;
	inline constexpr std::uint16_t MaximumPhysicsCollisionMask = 0xffff;
	inline constexpr std::uint16_t MaximumPhysicsCollisionGroup = 15;
	inline constexpr float MaximumPhysicsFriction = 4.0f;
	[[nodiscard]] inline constexpr bool PhysicsCanCollide(
		std::uint16_t GroupA, std::uint16_t MaskA, std::uint16_t GroupB, std::uint16_t MaskB
	) {
		return GroupA <= MaximumPhysicsCollisionGroup && GroupB <= MaximumPhysicsCollisionGroup &&
			(MaskA & (std::uint16_t{1} << GroupB)) != 0 &&
			(MaskB & (std::uint16_t{1} << GroupA)) != 0;
	}
	inline constexpr std::size_t MaximumRaycastCandidates = 4096;
	inline constexpr float MaximumRaycastDistance = 100'000.0f;
	inline constexpr float MinimumRaycastDistance = 0.0001f;
	inline constexpr std::size_t MaximumPhysicsCollisionResources = 1024;
	inline constexpr std::size_t MaximumPhysicsCollisionConsumers = 65536;
	inline constexpr std::size_t MaximumPhysicsCollisionMeshShapes = 65536;
	inline constexpr std::size_t MaximumPhysicsCollisionCanonicalBytes = 64 * 1024 * 1024;
	inline constexpr std::size_t MaximumPhysicsCollisionNativeBytes = 64 * 1024 * 1024;
	inline constexpr std::size_t MaximumPhysicsCollisionResourceIdBytes = 128;
	inline constexpr std::size_t MaximumPhysicsConstraints = 4096;

	struct PhysicsBodyId {
		std::uint32_t Slot = 0;
		std::uint32_t Generation = 0;

		[[nodiscard]] bool IsValid() const { return Slot != 0 && Generation != 0; }
		auto operator<=>(const PhysicsBodyId &) const = default;
	};

	struct PhysicsConstraintId {
		std::uint32_t Slot = 0;
		std::uint32_t Generation = 0;

		[[nodiscard]] bool IsValid() const { return Slot != 0 && Generation != 0; }
		auto operator<=>(const PhysicsConstraintId &) const = default;
	};

	enum class PhysicsShapeKind : std::uint8_t {
		Box,
		Ball,
		Cylinder,
		Wedge,
		CornerWedge,
		StaticTriangleMesh,
		ConvexAssembly,
	};
	inline constexpr std::size_t MaximumPhysicsAssemblyHulls=128;
	struct PhysicsConvexChild {
		PhysicsShapeKind Kind{PhysicsShapeKind::Box};
		CFrame Local;
		glm::vec3 Size{1.f};
	};
	struct PhysicsMassProperties {
		float Mass{};
		glm::vec3 LocalCenter{};
		glm::mat3 LocalInertia{0.f};
	};

	struct PhysicsShapeDesc {
		PhysicsShapeKind Kind = PhysicsShapeKind::Box;
		glm::vec3 Size{1.0f};
		std::shared_ptr<const PhysicsTriangleMesh> Mesh;
		std::shared_ptr<const std::vector<PhysicsConvexChild>> Hulls;
	};

	struct PhysicsBodyDesc {
		CFrame Transform{};
		PhysicsShapeDesc Shape{};
		bool Anchored = false;
		bool CanCollide = true;
		bool CanTouch = true;
		float Density = 0.7f;
		bool Kinematic = false;
		std::uint16_t CollisionGroup = 0;
		std::uint16_t CollisionMask = MaximumPhysicsCollisionMask;
		float LinearDamping = 0.0f;
		float AngularDamping = 0.0f;
		float GravityScale = 1.0f;
		bool SleepEnabled = true;
		// Opt into swept collision against moving non-bullet rigid bodies.
		// Static-body CCD remains a world policy independent of this flag.
		bool MovingBodyCCD = false;
		float Friction = 0.6f;
		float Restitution = 0.0f;
		// An omitted query override follows the existing rigid-body collision policy.
		std::optional<bool> CanQuery;
		bool RequiresBlockGridQuery = false;
		bool RequiresTerrainQuery = false;
		// Opaque, generation-bearing semantic provider identity; never a native pointer.
		std::uint64_t QueryProvider = 0;
	};

	enum class PhysicsConstraintKind : std::uint8_t {
		Weld,
		BallSocket,
		Hinge,
		Slider,
		Distance,
	};

	struct PhysicsConstraintDesc {
		PhysicsConstraintKind Kind = PhysicsConstraintKind::Weld;
		PhysicsBodyId BodyA{};
		PhysicsBodyId BodyB{};
		bool CollideConnected = true;
		CFrame LocalFrameA{};
		CFrame LocalFrameB{};
		bool EnableLimit = false;
		float LowerLimit = 0.0f;
		float UpperLimit = 0.0f;
		bool EnableMotor = false;
		float MotorSpeed = 0.0f;
		float MaximumMotorForce = 0.0f;
		float RestLength = 1.0f;
		float SpringFrequency = 0.0f;
		float SpringDamping = 0.7f;
		bool EnableServo = false;
		// Hinge angle (radians) or slider translation (world units), in the joint frames.
		float TargetPosition = 0.0f;
		// Zero disables the corresponding native reaction threshold.
		float BreakForce = 0.0f;
		float BreakTorque = 0.0f;
	};

	struct PhysicsWorldConfig {
		glm::vec3 Gravity{0.0f, -196.2f, 0.0f};
		bool EnableSleep = true;
		std::size_t CollisionResourceLimit = MaximumPhysicsCollisionResources;
		std::size_t CollisionConsumerLimit = MaximumPhysicsCollisionConsumers;
		std::size_t CollisionCanonicalByteLimit = MaximumPhysicsCollisionCanonicalBytes;
		std::size_t CollisionNativeByteLimit = MaximumPhysicsCollisionNativeBytes;
		std::size_t CollisionMeshShapeLimit = MaximumPhysicsCollisionMeshShapes;
		std::size_t ConstraintLimit = MaximumPhysicsConstraints;
	};

	struct PhysicsStepConfig {
		float DeltaTime = 1.0f / 60.0f;
		int SubStepCount = 4;
	};

	struct PhysicsBodyState {
		CFrame Transform{};
		glm::vec3 LinearVelocity{0.0f};
		glm::vec3 AngularVelocity{0.0f};
		float Mass = 0.0f;
		glm::vec3 LocalInertia{0.0f};
		bool Awake = false;
		PhysicsBodyDesc Description{};
	};

	struct PhysicsCollisionResidency {
		std::size_t ResourceLimit = 0;
		std::size_t ConsumerLimit = 0;
		std::size_t CanonicalByteLimit = 0;
		std::size_t NativeByteLimit = 0;
		std::size_t ActiveResources = 0;
		std::size_t ActiveConsumers = 0;
		std::size_t CanonicalBytes = 0;
		std::size_t NativeMeshBytes = 0;
		std::size_t FailedAdmissions = 0;
		std::size_t CreatedResources = 0;
		std::size_t RetiredResources = 0;
		std::size_t CreatedConsumers = 0;
		std::size_t RetiredConsumers = 0;
		std::size_t MeshShapeLimit = 0;
		std::size_t ActiveMeshShapes = 0;
		std::size_t CreatedMeshShapes = 0;
		std::size_t RetiredMeshShapes = 0;
		std::size_t NativeChunks = 0;
		std::size_t ChunkTriangleLimit = 0;
		// Peak charged native mesh blobs during building; excludes builder scratch.
		std::size_t PeakBuildNativeBytes = 0;
		// Detached preparation reservations, not measured allocator/GPU memory.
		std::size_t MeshPreparationBatches = 0;
		std::size_t PreparedCanonicalBytes = 0;
		std::size_t PreparedNativeReservationBytes = 0;
		std::size_t PreparedScratchReservationBytes = 0;
		std::size_t PreparationScratchLimit = 0;
		std::string LastAdmissionFailure;
		// Box3D does not expose per-shape storage size.
		bool NativeShapeBytesKnown = false;
	};

	struct PhysicsBodyMotion {
		PhysicsBodyId Body{};
		CFrame Transform{};
	};

	struct PhysicsKinematicMotionRequest {
		glm::vec3 Position{0.0f};
		float Radius = 1.0f;
		float Height = 4.0f;
		glm::vec3 Translation{0.0f};
		glm::vec3 Velocity{0.0f};
		// A synchronous caller can require every attempted sweep to stay in ready collision coverage.
		std::function<bool(glm::vec3)> IsCenterCovered;
		// When present this is the authoritative local translation. Position
		// remains its exact float projection for current coverage consumers.
		std::optional<glm::dvec3> PrecisePosition;
	};

	enum class PhysicsQueryFilterType : std::uint8_t {
		Exclude,
		Include,
	};

	struct PhysicsQueryFilter {
		PhysicsQueryFilterType Type = PhysicsQueryFilterType::Exclude;
		std::vector<PhysicsBodyId> Bodies;
		std::uint16_t CollisionGroup = 0;
		std::uint16_t CollisionMask = MaximumPhysicsCollisionMask;
		bool IncludeBlockGrids = false;
		bool RequireCollidable = false;
		bool ControllerGroups = false;
		bool IncludeTerrain = true;
		bool TerrainListed = false;
		std::vector<std::uint64_t> Providers;
	};

	struct PhysicsRaycastRequest {
		glm::vec3 Origin{0.0f};
		glm::vec3 Direction{0.0f};
		PhysicsQueryFilter Filter;
	};

	enum class PhysicsContactPhase : std::uint8_t {
		Began,
		Ended,
	};

	struct PhysicsContactEvent {
		PhysicsBodyId BodyA{};
		PhysicsBodyId BodyB{};
		PhysicsContactPhase Phase = PhysicsContactPhase::Began;
	};

	struct PhysicsStepResult {
		std::vector<PhysicsBodyMotion> Motions;
		std::vector<PhysicsContactEvent> Contacts;
		bool EventsTruncated = false;
		// Sorted, unique identities retired by native threshold events this completed step.
		std::vector<PhysicsConstraintId> BrokenConstraints;
		bool ConstraintEventsTruncated = false;
	};

	enum class PhysicsOperationStatus : std::uint8_t {
		Success,
		InvalidId,
		InvalidDescription,
		BackendFailure,
		ResourceLimit,
	};

	struct PhysicsOperationResult {
		PhysicsOperationStatus Status = PhysicsOperationStatus::Success;
		std::string Message;

		[[nodiscard]] bool Succeeded() const { return Status == PhysicsOperationStatus::Success; }
	};

	struct PhysicsConstraintCreateResult {
		PhysicsConstraintId Constraint{};
		PhysicsOperationResult Operation{};

		[[nodiscard]] bool Succeeded() const { return Operation.Succeeded() && Constraint.IsValid(); }
	};

	struct PhysicsKinematicMotionResult {
		PhysicsOperationStatus Status = PhysicsOperationStatus::Success;
		std::string Message;
		glm::vec3 Position{0.0f};
		glm::vec3 AppliedTranslation{0.0f};
		glm::vec3 Velocity{0.0f};
		glm::vec3 ContactNormal{0.0f};
		glm::vec3 FloorNormal{0.0f};
		bool Collided = false;
		bool HasFloor = false;
		bool PlanesTruncated = false;
		std::optional<glm::dvec3> PrecisePosition;

		[[nodiscard]] bool Succeeded() const { return Status == PhysicsOperationStatus::Success; }
	};

	struct PhysicsRaycastHit {
		PhysicsBodyId Body{};
		glm::vec3 Position{0.0f};
		glm::vec3 Normal{0.0f};
		float Distance = 0.0f;
	};

	struct PhysicsRaycastResult {
		PhysicsOperationStatus Status = PhysicsOperationStatus::Success;
		std::string Message;
		std::vector<PhysicsRaycastHit> Candidates;
		bool CandidatesTruncated = false;

		[[nodiscard]] bool Succeeded() const {
			return Status == PhysicsOperationStatus::Success;
		}
		[[nodiscard]] bool HasHit() const {
			return !Candidates.empty();
		}
	};
}

template <> struct std::hash<gargantuan::PhysicsBodyId> {
	std::size_t operator()(const gargantuan::PhysicsBodyId &Id) const noexcept {
		const auto Combined = (static_cast<std::uint64_t>(Id.Generation) << 32) | Id.Slot;
		return std::hash<std::uint64_t>{}(Combined);
	}
};

template <> struct std::hash<gargantuan::PhysicsConstraintId> {
	std::size_t operator()(const gargantuan::PhysicsConstraintId &Id) const noexcept {
		const auto Combined = (static_cast<std::uint64_t>(Id.Generation) << 32) | Id.Slot;
		return std::hash<std::uint64_t>{}(Combined);
	}
};
