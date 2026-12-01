// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/render/RenderProjection.hpp"
#include <cmath>

namespace gargantuan {
	// Owned by one render view; its caller bounds and retires the per-page entries.
	// Full object generation, fine mesh generation and view lifetime prevent reuse.
	struct RenderGeometrySelectionState {
		ObjectId Object;
		std::optional<RenderMeshIdentity> FineMesh;
		std::uint64_t ViewLifetime{};
		std::shared_ptr<const std::vector<RenderGeometryVariant>> Variants;
		int Selected{-1};
	};

	// Ready must check immutable GPU identity AND topology/vertex revisions. A
	// missing upload always returns null (fine), never an unready distant mesh.
	template<class ReadyPredicate>
	[[nodiscard]] const RenderGeometryVariant *SelectRenderGeometryVariant(const RenderProjectedObject &Object,
		std::uint64_t ViewLifetime, float Distance, bool Enabled, ReadyPredicate &&Ready,
		RenderGeometrySelectionState &State) {
		if (State.Object!=Object.Item.Object || State.FineMesh!=Object.Mesh || State.ViewLifetime!=ViewLifetime ||
			State.Variants!=Object.GeometryVariants) {
			State={Object.Item.Object,Object.Mesh,ViewLifetime,Object.GeometryVariants,-1};
		}
		if (!Enabled || !ViewLifetime || !std::isfinite(Distance) || Distance<0 || !State.Variants) {
			State.Selected=-1; return nullptr;
		}
		const auto &Variants=*State.Variants;
		int Selected=-1;
		for (std::size_t I=0;I<Variants.size();++I)
			if (Distance>=Variants[I].EnterDistance ||
				(State.Selected==static_cast<int>(I) && Distance>=Variants[I].ExitDistance)) Selected=static_cast<int>(I);
		State.Selected=Selected;
		if (Selected<0 || !Ready(Variants[Selected])) return nullptr;
		return &Variants[Selected];
	}
}
