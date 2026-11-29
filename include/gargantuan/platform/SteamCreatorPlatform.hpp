// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/platform/CreatorPlatform.hpp"
namespace gargantuan {
	// Optional trusted native-host composition, never authored or reflected.
	// Link gargantuan_steamworks to use this factory. No SDK header is public.
	struct SteamCreatorPlatformConfiguration {
		std::uint32_t ApplicationId = 0;
		std::string ProjectId;
		bool TrustedSessionBroker = false;
	};
	[[nodiscard]] std::shared_ptr<ICreatorPlatformProvider> MakeSteamCreatorPlatform(const SteamCreatorPlatformConfiguration &Configuration);
}
