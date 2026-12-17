#include "gargantuan/classes/KinematicCharacter.hpp"

#include <cmath>
#include <stdexcept>

namespace gargantuan {
	void
	KinematicCharacter::ApplyRuntimeControllerFacts(glm::vec3 NewVelocity, glm::vec3 NewFloorNormal, bool NewGrounded) {
		const auto Finite = [](const glm::vec3 &Value) {
			return std::isfinite(Value.x) && std::isfinite(Value.y) && std::isfinite(Value.z);
		};
		if (GetDestroyed() || IsDestroying() || !Finite(NewVelocity) || !Finite(NewFloorNormal))
			throw std::invalid_argument("[Character:Authority] runtime controller facts are invalid");
		const bool VelocityChanged = Velocity != NewVelocity, NormalChanged = FloorNormal != NewFloorNormal, GroundChanged = Grounded != NewGrounded;
		Velocity = NewVelocity;
		FloorNormal = NewFloorNormal;
		Grounded = NewGrounded;
		if (VelocityChanged) NotifyNativePropertyCommitted("Velocity");
		if (NormalChanged) NotifyNativePropertyCommitted("FloorNormal");
		if (GroundChanged) NotifyNativePropertyCommitted("Grounded");
	}
}
