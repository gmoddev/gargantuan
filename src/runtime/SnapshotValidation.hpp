#pragma once

#include "gargantuan/runtime/Snapshot.hpp"
#include "gargantuan/runtime/WorldCoordinates.hpp"

#include <cstddef>
#include <optional>
#include <vector>

namespace gargantuan {
	// Private semantic validation shared by codec experiments. This is not a
	// serializer contract and must not be exposed through public headers.
	void ValidateSnapshotSemantic(const Snapshot &SnapshotValue);

	namespace runtime_detail {
		class ReplicaCharacterProjection {
		  public:
			static bool TryWrite(Instance &Target, std::string_view Property, const std::shared_ptr<Instance> &Value);
		};

		struct ReplicaValueEdit {
			std::size_t Offset;
			std::optional<decltype(SnapshotObject::Properties)> Properties;
			std::optional<decltype(SnapshotObject::Attributes)> Attributes;
		};

		// Zero selects the committed object. Other slots address one private
		// edit per touched identity. Within an edit each map is independent.
		struct ReplicaValueEdits {
			std::vector<std::size_t> Slots;
			std::vector<ReplicaValueEdit> Changes;

			const ReplicaValueEdit *Find(std::size_t Index) const {
				if (Slots.empty() || !Slots[Index]) return nullptr;
				return &Changes.at(Slots[Index] - 1);
			}
		};

		// Only for edits over the applier's private, fully validated snapshot
		// in the same frozen schema. False requires ordinary whole-graph loading.
		bool PreflightReplicaAttributes(
			const Snapshot &Committed, const ReplicaValueEdits &Edits, SnapshotLoadProfile &Profile
		);

		// Structural packets carry local properties. Only an origin-negotiated
		// session may use them as a projection of a precision-enabled scene.
		Snapshot CaptureSessionSnapshot(const std::shared_ptr<Instance> &Root, std::optional<WorldOrigin> Origin);
		SnapshotObject CaptureSessionObject(const std::shared_ptr<Instance> &Object, std::optional<WorldOrigin> Origin);

		SnapshotLoadResult LoadReplicaSnapshot(
			const Snapshot &Value,
			SnapshotLoadProfile *Profile = nullptr,
			const ReplicaValueEdits &Edits = {},
			std::optional<WorldOrigin> Origin = {}
		);
	}
}
