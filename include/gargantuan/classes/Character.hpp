#pragma once

#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/generated/Character.hpp"
#include "gargantuan/physics/PhysicsTypes.hpp"
#include "gargantuan/runtime/WorldCoordinates.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <variant>

namespace gargantuan {
	class WorldRoot;
	namespace network {
		struct SpatialTransferFrame;
		struct SpatialTransferAdapters;
		const char *InstallSpatialControllerCheckpoint(const SpatialTransferFrame &, WorldRoot &, const SpatialTransferAdapters &);
	}

	enum class CharacterMotionSource : std::uint8_t {
		Script,
		Animation,
	};

	struct CharacterMotionRequest {
		glm::vec3 Translation{0.0f};
		glm::vec3 Velocity{0.0f};
		float YawRadians = 0.0f;
		CharacterMotionSource Source = CharacterMotionSource::Script;
		bool LocalSpace = false;
	};

	struct CharacterMotionResult {
		PhysicsOperationStatus Status = PhysicsOperationStatus::Success;
		glm::vec3 RequestedTranslation{0.0f};
		glm::vec3 AppliedTranslation{0.0f};
		glm::vec3 Position{0.0f};
		glm::vec3 Velocity{0.0f};
		glm::vec3 ContactNormal{0.0f};
		glm::vec3 FloorNormal{0.0f};
		float RequestedYawRadians = 0.0f;
		float AppliedYawRadians = 0.0f;
		std::uint64_t PhysicsCpuNanoseconds = 0;
		bool Collided = false;
		bool HasFloor = false;
		bool PlanesTruncated = false;

		[[nodiscard]] bool Succeeded() const { return Status == PhysicsOperationStatus::Success; }
	};

	class Character : public Folder {
		I_Character;
		friend class WorldRoot;

		CFrame Transform{0.0f, 6.0f, 0.0f};
		std::optional<CFrame> PresentationOffset;
		std::shared_ptr<BasePart> RootPartValue;

		void SynchronizeRootPart(bool Simulation = false);
		void CommitSimulationTransform(const CFrame &Value, std::optional<glm::dvec3> Position, WorldOrigin Reference);

	  private:
		// Binary64 translation relative to the immutable DataModel reference.
		// Transform is the local presentation and collision projection.
		std::optional<glm::dvec3> PrecisePosition;
		// The source is retained while a deserialized subtree is detached.
		WorldOrigin PositionOrigin;
		// False closes movement. A successful empty route permits an unmanaged caller's fallback.
		[[nodiscard]] bool ResolveMotionWorld(std::shared_ptr<WorldRoot> &World) const;
		using MotionCaller = std::variant<std::reference_wrapper<WorldRoot>, std::reference_wrapper<DataModel>>;
		[[nodiscard]] CharacterMotionResult AdmitRoutedMotion(
			MotionCaller Caller, const CharacterMotionRequest &Request);
		friend const char *network::InstallSpatialControllerCheckpoint(const network::SpatialTransferFrame &, WorldRoot &,
			const network::SpatialTransferAdapters &);
		[[nodiscard]] bool ApplyRuntimeSourceCheckpoint(const CFrame &Pose, glm::vec3 Velocity, glm::vec3 FloorNormal,
			bool Grounded, std::optional<glm::dvec3> Position = {});

	  public:
		static constexpr float MaximumMotionTranslation = 16.0f;
		static constexpr float MaximumMotionYawRadians = 1.57079632679489661923f;

		[[nodiscard]] CharacterMotionResult AdmitMotion(
			WorldRoot &World,
			const CharacterMotionRequest &Request
		);
		[[nodiscard]] glm::dvec3 GetPreciseLocalPosition() const noexcept {
			return PrecisePosition.value_or(glm::dvec3(Transform.Position));
		}
		[[nodiscard]] std::optional<glm::dvec3> ReadWorldPosition() const;
		[[nodiscard]] bool CanAdoptCoordinates(const std::optional<WorldOrigin> &Origin) const noexcept;
		void ApplyRuntimeTransform(const CFrame &Value, std::optional<glm::dvec3> Position = {},
			std::optional<WorldOrigin> Source = {});
		void ApplyRuntimePresentationOffset(std::optional<CFrame> Value);
		[[nodiscard]] CFrame GetPresentationCFrame() const;
	};
}
