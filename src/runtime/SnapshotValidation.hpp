#pragma once

#include "gargantuan/runtime/Snapshot.hpp"

#include <optional>
#include <span>

namespace gargantuan {
	// Private semantic validation shared by codec experiments. This is not a
	// serializer contract and must not be exposed through public headers.
	void ValidateSnapshotSemantic(const Snapshot &SnapshotValue);

	namespace runtime_detail {
		class ReplicaCharacterProjection {
		  public:
			static bool TryWrite(Instance &Target, std::string_view Property, const std::shared_ptr<Instance> &Value);
		};

		// An empty view uses the snapshot as-is. Otherwise every snapshot
		// offset has either its committed properties or one staged replacement.
		using ReplicaPropertyEdit = std::optional<decltype(SnapshotObject::Properties)>;
		SnapshotLoadResult LoadReplicaSnapshot(
			const Snapshot &Value,
			SnapshotLoadProfile *Profile = nullptr,
			std::span<const ReplicaPropertyEdit> Edits = {}
		);
	}
}
