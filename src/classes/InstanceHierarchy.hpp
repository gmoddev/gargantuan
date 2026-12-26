#pragma once

#include <memory>
#include <span>

namespace gargantuan {
	class DataModel;
	class Instance;
	class Terrain;

	namespace InstanceHierarchy {
		// Service and liveness checks precede even a move to the current parent.
		void ValidateParentTarget(const Instance &Object, const std::shared_ptr<Instance> &NewParent);
		void ValidateGuiReparent(const Instance &Object, const std::shared_ptr<Instance> &OldParent,
			const std::shared_ptr<Instance> &NewParent);
		void ValidateSpatialReparent(const DataModel &Model, const Instance &Self,
			const std::shared_ptr<Instance> &NewParent, std::span<const std::shared_ptr<Instance>> Subtree);
		void ValidateClear(std::span<const std::shared_ptr<Instance>> Children);

		// Returns the same object if it owns a terrain field to retire.
		[[nodiscard]] Terrain *ValidateDestruction(Instance &Object);
	}
}
