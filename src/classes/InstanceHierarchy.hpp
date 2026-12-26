#pragma once

namespace gargantuan {
	class Instance;
	class Terrain;

	namespace InstanceHierarchy {
		// Returns the same object if it owns a terrain field to retire.
		[[nodiscard]] Terrain *ValidateDestruction(Instance &Object);
	}
}
