// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/physics/PhysicsTypes.hpp"
#include <stop_token>
#include <span>

namespace gargantuan {
	struct PhysicsMeshPreparationSize {
		std::size_t Vertices{}, Indices{};
	};
	// Opaque detached backend preparation. Run owns only immutable source and
	// reserved scratch/results: it may run on Worker and never calls a live world.
	// Reservation and adoption remain Main-only PhysicsWorld operations.
	class PhysicsMeshPreparation {
	public:
		virtual ~PhysicsMeshPreparation() = default;
		// Main binds exact immutable buffers after the count-based reservation,
		// so canonical conversion/copy allocation is covered before it happens.
		[[nodiscard]] virtual PhysicsOperationResult SetSources(
			std::span<const std::shared_ptr<const PhysicsTriangleMesh>> Sources) = 0;
		[[nodiscard]] virtual PhysicsOperationResult Run(std::stop_token Stop) = 0;
	};

	// A Main-only adoption handle keeps newly admitted resources alive until all
	// shape consumers have been created or rolled back. Never hand it to Worker.
	class PhysicsMeshAdoption {
	public:
		virtual ~PhysicsMeshAdoption() = default;
	};
}
