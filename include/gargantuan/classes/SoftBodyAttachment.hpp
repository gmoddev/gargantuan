#pragma once

#include "gargantuan/classes/generated/SoftBodyAttachment.hpp"

namespace gargantuan {
	class SoftBodyAttachment : public Instance {
		I_SoftBodyAttachment;

	  public:
		SoftBodyAttachment();
		~SoftBodyAttachment() override;

	  private:
		std::optional<std::shared_ptr<Attachment>> Target;
		SignalConnection::Pointer TargetDestroyingConnection;
		void DisconnectTarget();
	};
}
