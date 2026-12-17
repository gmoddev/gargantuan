#include "gargantuan/classes/WeldConstraint.hpp"
#include "PhysicsReference.hpp"
#include "gargantuan/classes/WorldRoot.hpp"

namespace gargantuan {
	WeldConstraint::WeldConstraint() {
		OnceRetiring([this](std::monostate) { DisconnectReferences(); });
	}

	WeldConstraint::~WeldConstraint() { DisconnectReferences(); }

	void WeldConstraint::DisconnectReferences() {
		DisconnectPhysicsReference(Part0, Part0Connection);
		DisconnectPhysicsReference(Part1, Part1Connection);
	}

	std::optional<std::shared_ptr<BasePart>> WeldConstraint::GetPart0() const { return Part0; }

	void WeldConstraint::SetPart0(std::optional<std::shared_ptr<BasePart>> Value) {
		SetPhysicsReference(*this, "Part0", Part0, Part0Connection, std::move(Value));
	}

	std::optional<std::shared_ptr<BasePart>> WeldConstraint::GetPart1() const { return Part1; }

	void WeldConstraint::SetPart1(std::optional<std::shared_ptr<BasePart>> Value) {
		SetPhysicsReference(*this, "Part1", Part1, Part1Connection, std::move(Value));
	}

	std::tuple<std::shared_ptr<BasePart>, std::shared_ptr<BasePart>> WeldConstraint::GetActiveParts() const {
		if (!Part0.has_value() || !Part0.value()) return {nullptr, nullptr};
		auto part0 = Part0.value();
		if (!WorldRoot::GetEffectiveWorld(*part0)) return {nullptr, nullptr};

		if (!Part1.has_value() || !Part1.value()) return {nullptr, nullptr};
		auto part1 = Part1.value();
		if (!WorldRoot::GetEffectiveWorld(*part1)) return {nullptr, nullptr};

		return {part0, part1};
	};

	PhysicsConstraintDesc WeldConstraint::GetPhysicsConstraint(
		PhysicsBodyId BodyA,
		PhysicsBodyId BodyB
	) const {
		return {
			.Kind = PhysicsConstraintKind::Weld,
			.BodyA = BodyA,
			.BodyB = BodyB,
			.CollideConnected = true,
		};
	}
}
