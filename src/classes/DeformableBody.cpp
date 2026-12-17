#include "gargantuan/classes/DeformableBody.hpp"
#include "PhysicsReference.hpp"

#include <cmath>
#include <stdexcept>

namespace gargantuan {
	DeformableBody::DeformableBody() {
		OnceRetiring([this](std::monostate) { DisconnectReferences(); });
	}

	DeformableBody::~DeformableBody() { DisconnectReferences(); }

	void DeformableBody::DisconnectReferences() {
		DisconnectPhysicsReference(Material, MaterialConnection);
	}

	std::optional<std::shared_ptr<SoftBodyMaterial>> DeformableBody::GetMaterial() const { return Material; }

	void DeformableBody::SetMaterial(std::optional<std::shared_ptr<SoftBodyMaterial>> Value) {
		SetPhysicsReference(*this, "Material", Material, MaterialConnection, std::move(Value));
	}

	namespace {
		[[nodiscard]] bool IsFinite(const glm::vec3 &Value) {
			return std::isfinite(Value.x) && std::isfinite(Value.y) && std::isfinite(Value.z);
		}
	}

	void DeformableBody::ApplyForce(glm::vec3 Force) {
		if (!GetCurrentScriptSecurityContext().HasCapability(ScriptCapability::MutateDataModel))
			throw std::runtime_error("[Physics:Authority] Force requires MutateDataModel");
		AssertCanMutate();
		const auto Candidate = AccumulatedForce + Force;
		if (!IsFinite(Force) || !IsFinite(Candidate))
			throw std::invalid_argument("[Physics:SoftBody] ApplyForce requires a finite bounded value");
		AccumulatedForce = Candidate;
	}

	void DeformableBody::ApplyImpulse(glm::vec3 Impulse) {
		if (!GetCurrentScriptSecurityContext().HasCapability(ScriptCapability::MutateDataModel))
			throw std::runtime_error("[Physics:Authority] Impulse requires MutateDataModel");
		AssertCanMutate();
		const auto Candidate = AccumulatedImpulse + Impulse;
		if (!IsFinite(Impulse) || !IsFinite(Candidate))
			throw std::invalid_argument("[Physics:SoftBody] ApplyImpulse requires a finite bounded value");
		AccumulatedImpulse = Candidate;
	}

	void DeformableBody::ApplyImpulseAtPosition(glm::vec3 Impulse, glm::vec3 Position) {
		if (!GetCurrentScriptSecurityContext().HasCapability(ScriptCapability::MutateDataModel))
			throw std::runtime_error("[Physics:Authority] Point impulse requires MutateDataModel");
		AssertCanMutate();
		if (!IsFinite(Impulse) || !IsFinite(Position))
			throw std::invalid_argument("[Physics:SoftBody] ApplyImpulseAtPosition requires finite values");
		if (AccumulatedPointImpulses.size() == MaximumSoftBodyPointImpulsesPerStep)
			throw std::runtime_error("[Physics:SoftBody] Point impulse limit reached for this fixed step");
		AccumulatedPointImpulses.push_back({Impulse, Position});
	}
}
