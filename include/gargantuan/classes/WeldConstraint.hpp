#pragma once

#include "gargantuan/classes/generated/WeldConstraint.hpp"

namespace gargantuan {
	class WeldConstraint : public Constraint {
		I_WeldConstraint;

		WeldConstraint();
		~WeldConstraint() override;

	  private:
		std::optional<std::shared_ptr<BasePart>> Part0;
		SignalConnection::Pointer Part0Connection;
		std::optional<std::shared_ptr<BasePart>> Part1;
		SignalConnection::Pointer Part1Connection;
		void DisconnectReferences();

	  public:

		virtual std::tuple<std::shared_ptr<BasePart>, std::shared_ptr<BasePart>> GetActiveParts() const override;
		[[nodiscard]] PhysicsConstraintDesc GetPhysicsConstraint(
			PhysicsBodyId BodyA,
			PhysicsBodyId BodyB
		) const override;
	};
}
