// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "gargantuan/packaging/PackageBuilder.hpp"
#include "serialization/JsonCodec.hpp"

namespace gargantuan::commercial {
	// Both producers check the same frozen inputs on the packaging worker. The resulting
	// private receipt is evidence for release review, never an admission credential.
	[[nodiscard]] CommercialCandidateSummary ReviewPlan(
		const PackageBuildRequest &Request, const RuntimeDistributionPlan &Plan
	);
	[[nodiscard]] JsonCodec::Json EncodeReceipt(const PackageBuildResult &Result, std::string_view Producer);
}
