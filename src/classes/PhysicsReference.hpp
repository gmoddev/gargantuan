#pragma once

#include "gargantuan/Log.hpp"
#include "gargantuan/classes/Instance.hpp"

#include <algorithm>
#include <optional>
#include <stdexcept>

namespace gargantuan {
	template <class T>
	void DisconnectPhysicsReference(std::optional<std::shared_ptr<T>> &Slot, SignalConnection::Pointer &Connection) {
		if (Connection) {
			Connection->Disconnect();
			std::erase((*Slot)->Destroying->Connections, Connection);
			Connection.reset();
		}
		Slot.reset();
	}

	// The saved property owns the strong edge. Only its current target may
	// release it. Parent changes and physics activation never change this edge.
	template <class T>
	void SetPhysicsReference(Instance &Owner, const char *Name, std::optional<std::shared_ptr<T>> &Slot,
		SignalConnection::Pointer &Connection, std::optional<std::shared_ptr<T>> Value) {
		Owner.AssertCanMutate();
		if (Value && !*Value) Value.reset();
		if (Value && ((*Value)->GetDestroyed() || (*Value)->IsDestroying()))
			throw std::invalid_argument("[Physics:Reference] Expected a live target");
		Owner.ValidatePropertyMutation(Name, Value);
		if (Slot == Value) return;

		SignalConnection::Pointer Replacement;
		if (Value) {
			// Slot and Connection are members of Owner. Pin it before accessing either.
			Replacement = (*Value)->OnceRetiring([WeakOwner = Owner.weak_from_this(), Target = Value->get(),
				Name, &Slot, &Connection](std::monostate) {
				const auto Self = WeakOwner.lock();
				if (!Self || Self->GetDestroyed() || !Slot || Slot->get() != Target) return;
				DisconnectPhysicsReference(Slot, Connection);
				try {
					Self->NotifyPropertyCommitted(Name);
				} catch (...) {
					// A failing observer must not interrupt retirement of the remaining edges.
					LOG_ERROR(App, "[Physics:Reference] Observer failed while clearing %s", Name);
				}
			});
		}
		DisconnectPhysicsReference(Slot, Connection);
		Slot = std::move(Value);
		Connection = std::move(Replacement);
		Owner.NotifyPropertyCommitted(Name);
	}
}
