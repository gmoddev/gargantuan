#include "gargantuan/classes/SoftBodyAttachment.hpp"
#include "gargantuan/Log.hpp"

#include <algorithm>
#include <exception>
#include <stdexcept>

namespace gargantuan {
	SoftBodyAttachment::SoftBodyAttachment() {
		Destroying->Once([this](std::monostate) {
			DisconnectTarget();
			Target.reset();
		});
	}

	SoftBodyAttachment::~SoftBodyAttachment() { DisconnectTarget(); }

	void SoftBodyAttachment::DisconnectTarget() {
		if (!TargetDestroyingConnection) return;
		TargetDestroyingConnection->Disconnect();
		if (Target && *Target)
			std::erase((*Target)->Destroying->Connections, TargetDestroyingConnection);
		TargetDestroyingConnection.reset();
	}

	std::optional<std::shared_ptr<Attachment>> SoftBodyAttachment::GetTarget() const { return Target; }

	void SoftBodyAttachment::SetTarget(std::optional<std::shared_ptr<Attachment>> Value) {
		AssertCanMutate();
		if (Value && !*Value) Value.reset();
		if (Value && ((*Value)->GetDestroyed() || (*Value)->IsDestroying()))
			throw std::invalid_argument("[Physics:SoftBody] Target must be a live Attachment");
		ValidatePropertyMutation("Target", Value);
		if (Target == Value) return;
		SignalConnection::Pointer Replacement;
		if (Value) {
			const auto WeakSelf = std::weak_ptr(std::static_pointer_cast<SoftBodyAttachment>(shared_from_this()));
			const auto WeakTarget = std::weak_ptr(*Value);
			Replacement = (*Value)->Destroying->Once([WeakSelf, WeakTarget](std::monostate) {
				const auto Self = WeakSelf.lock();
				const auto RetiringTarget = WeakTarget.lock();
				if (!Self || !RetiringTarget || Self->GetDestroyed() || Self->IsDestroying() ||
					Self->Target.value_or(nullptr) != RetiringTarget) return;
				std::exception_ptr ObserverFailure;
				try { Self->SetEnabled(false); } catch (...) { ObserverFailure = std::current_exception(); }
				// A disable observer may deliberately retarget this pin. The old
				// target's teardown must never clear that newer relationship.
				if (!Self->GetDestroyed() && !Self->IsDestroying() && Self->Target.value_or(nullptr) == RetiringTarget)
					try { Self->SetTarget(std::nullopt); }
					catch (...) { if (!ObserverFailure) ObserverFailure = std::current_exception(); }
				// Like Character teardown, complete lifetime cleanup before reporting
				// observer failure; throwing here would interrupt target destruction.
				if (ObserverFailure) {
					try { std::rethrow_exception(ObserverFailure); }
					catch (const std::exception &Error) {
						LOG_ERROR(App, "[Physics:SoftBody] Target teardown observer failed: %.160s", Error.what());
					} catch (...) { LOG_ERROR(App, "[Physics:SoftBody] Target teardown observer failed"); }
				}
			});
		}
		DisconnectTarget();
		Target = std::move(Value);
		TargetDestroyingConnection = std::move(Replacement);
		NotifyPropertyCommitted("Target");
	}
}
