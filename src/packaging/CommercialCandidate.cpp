// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "CommercialCandidate.hpp"

#include <span>

namespace gargantuan::commercial {
	using Json = JsonCodec::Json;

	CommercialCandidateSummary ReviewPlan(const PackageBuildRequest &Request, const RuntimeDistributionPlan &Plan) {
		const auto &Policy = Plan.Request;
		if (Request.Configuration != PackageConfiguration::Release || Request.Payload.UnsavedChanges ||
			Request.Payload.ApplicationTemplate || Request.Payload.PreRunSource ||
			!IsRuntimeDistributionIdentifier(Policy.CommercialChannel) || !Policy.PolicyTarget.empty() ||
			Policy.Preset != RuntimeDistributionPreset::Compiled || Policy.Diagnostics != RuntimeDistributionDiagnostics::Minimal ||
			Policy.RequirePublisher || !Policy.SigningKeyId.empty() || Policy.KeyAccess != RuntimeDistributionKeyAccess::None ||
			!Policy.ContentKeyId.empty() || !AssetContentId::Parse(Plan.PolicySha256))
			throw RuntimeDistributionError("CommercialPolicy", "Commercial candidates require a saved Compiled Minimal Release.");

		if (Plan.GeneratedSourceIds)
			throw RuntimeDistributionError("CommercialPolicy",
				"Save and reopen this project before requesting review so every script has a persistent SourceId.");

		CommercialCandidateSummary Summary{
			.Channel = Policy.CommercialChannel, .PolicySha256 = Plan.PolicySha256, .TotalScripts = Plan.Scripts.size(),
		};
		// Bind every resolution, including excluded identities, to the private review.
		// Paths and code in the delivered projection are pinned by the native manifest.
		Json Decisions = Json::array();
		for (const auto &Script : Plan.Scripts) {
			if (Script.Eligible) {
				if (Script.Representation != RuntimeDistributionRepresentation::Compiled ||
					Script.Diagnostics != RuntimeDistributionDiagnostics::Minimal)
					throw RuntimeDistributionError("CommercialPolicy",
						"An eligible script did not resolve to Compiled and Minimal.", Script.SourceId);
				++Summary.IncludedScripts;
			}
			Decisions.push_back({Script.SourceId, Script.Class, Script.Eligible, Script.Origin,
				GetRuntimeDistributionName(Script.Representation), GetRuntimeDistributionName(Script.Diagnostics)});
		}
		const auto Bytes = Decisions.dump();
		Summary.PlanSha256 = AssetContentId::Hash(std::span(
			reinterpret_cast<const std::uint8_t *>(Bytes.data()), Bytes.size())).ToString();
		return Summary;
	}

	Json EncodeReceipt(const PackageBuildResult &Result, std::string_view Producer) {
		const auto &Review = Result.CommercialCandidate.value();
		return {
			{"Version", 1}, {"Status", "ReviewRequired"}, {"Producer", Producer}, {"Channel", Review.Channel},
			{"Target", GetRuntimeDistributionName(Result.Target.value())}, {"ProjectId", Result.Identity.ToString()},
			{"Revision", Result.PackagedRevision}, {"PolicySha256", Review.PolicySha256},
			{"TotalScripts", Review.TotalScripts}, {"IncludedScripts", Review.IncludedScripts}, {"PlanSha256", Review.PlanSha256},
			{"ManifestSha256", Result.ManifestSha256}, {"ExecutableSha256", Result.PlayerExecutableSha256},
		};
	}
}
