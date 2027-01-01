// Copyright (c) 2027 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/assets/InstanceSerialization.hpp"

namespace gargantuan::InstanceSerialization {
	inline constexpr int CoordinateSceneVersion = 9;

	// Native opt-in only. This is a scene and its authenticated dependencies,
	// not a replacement for a package, game-specific save or editor history.
	[[nodiscard]] std::string SerializeCoordinateScene(const std::shared_ptr<DataModel> &World,
		std::optional<AssetContentId> TerrainManifest = {}, const terrain::DomainTerrainBindings &Domains = {},
		blockgrid::SegmentCapture *GridSegments = nullptr);
	[[nodiscard]] DeserializationState DeserializeCoordinateScene(std::istream &Input,
		const TerrainSceneAdmission &AdmitTerrain = {}, const DomainTerrainAdmission &AdmitDomains = {},
		const blockgrid::SegmentMap *GridSegments = nullptr);
}
