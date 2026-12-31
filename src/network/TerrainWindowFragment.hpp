// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/network/TerrainSession.hpp"

namespace gargantuan::network::detail {
	// A manifest is optional and sent separately. The remaining bytes are one
	// logical stream over all non-reused leaves in the acknowledged order.
	[[nodiscard]] std::vector<std::byte> EncodeTerrainWindowFragment(
		const TerrainSessionWindow &Window, const TerrainWindowOffer &Offer,
		std::size_t Cursor, std::size_t Capacity);
}
