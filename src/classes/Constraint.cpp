#include "gargantuan/classes/Constraint.hpp"
#include "PhysicsReference.hpp"
#include "gargantuan/classes/BasePart.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include <memory>

namespace gargantuan {
	Constraint::Constraint() {
		OnceRetiring([this](std::monostate) { DisconnectReferences(); });
	}

	Constraint::~Constraint() { DisconnectReferences(); }

	void Constraint::DisconnectReferences() {
		DisconnectPhysicsReference(Attachment0, Attachment0Connection);
		DisconnectPhysicsReference(Attachment1, Attachment1Connection);
	}

	std::optional<std::shared_ptr<Attachment>> Constraint::GetAttachment0() const { return Attachment0; }

	void Constraint::SetAttachment0(std::optional<std::shared_ptr<Attachment>> Value) {
		SetPhysicsReference(*this, "Attachment0", Attachment0, Attachment0Connection, std::move(Value));
	}

	std::optional<std::shared_ptr<Attachment>> Constraint::GetAttachment1() const { return Attachment1; }

	void Constraint::SetAttachment1(std::optional<std::shared_ptr<Attachment>> Value) {
		SetPhysicsReference(*this, "Attachment1", Attachment1, Attachment1Connection, std::move(Value));
	}

	std::tuple<std::shared_ptr<BasePart>, std::shared_ptr<BasePart>> Constraint::GetActiveParts() const {
		if (!Attachment0 || !*Attachment0 || !Attachment1 || !*Attachment1) return {nullptr, nullptr};
		auto maybePart0 = (*Attachment0)->GetParent();
		if (!maybePart0 || !WorldRoot::GetEffectiveWorld(**maybePart0)) return {nullptr, nullptr};
		auto part0 = std::dynamic_pointer_cast<BasePart>(*maybePart0);
		if (!part0) return {nullptr, nullptr};

		auto maybePart1 = (*Attachment1)->GetParent();
		if (!maybePart1 || !WorldRoot::GetEffectiveWorld(**maybePart1)) return {nullptr, nullptr};
		auto part1 = std::dynamic_pointer_cast<BasePart>(*maybePart1);
		if (!part1) return {nullptr, nullptr};

		return {part0, part1};
	};

	bool Constraint::GetActive() const {
		if (!GetEnabled()) return false;

		auto [part0, part1] = GetActiveParts();
		const auto World = WorldRoot::GetEffectiveWorld(*this);
		const auto *Region = dynamic_cast<const SpatialRegion *>(World.get());
		return World && part0 && part1 && (!Region || SpatialRegion::FindAttachedWorld(*Region)) &&
			WorldRoot::GetEffectiveWorld(*part0) == World && WorldRoot::GetEffectiveWorld(*part1) == World;
	}
}
