// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "gargantuan/packaging/PackageBuilder.hpp"

namespace gargantuan::release {
	struct Selection {
		PackageAudience Audience;
		RuntimeDistributionTarget Target;
		PackageReleaseMode Mode;
		std::optional<RuntimeDistributionRequest> Distribution;
	};

	// Shared by CLI, policy preview and EditorHost capture. An omitted mode cannot opt into readable source.
	[[nodiscard]] Selection Select(PackageConfiguration Configuration, std::optional<PackageAudience> Audience,
		std::optional<RuntimeDistributionRequest> Distribution, const std::optional<std::string> &Mode,
		const std::optional<std::string> &Target, const std::optional<std::filesystem::path> &RuntimeRoot = {});
	[[nodiscard]] bool IsServerDistribution(const std::filesystem::path &Root);
	void CheckPlan(PackageReleaseMode Mode, const std::optional<RuntimeDistributionPlan> &Plan);
}
