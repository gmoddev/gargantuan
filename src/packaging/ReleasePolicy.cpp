// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "ReleasePolicy.hpp"

namespace gargantuan {
	std::string_view GetPackageReleaseModeName(PackageReleaseMode Mode) {
		switch (Mode) {
		case PackageReleaseMode::Standard: return "Standard";
		case PackageReleaseMode::Source: return "Source";
		case PackageReleaseMode::Advanced: return "Advanced";
		case PackageReleaseMode::StrictCommercial: return "StrictCommercial";
		}
		return "Unknown";
	}
}

namespace gargantuan::release {
	using Mode = PackageReleaseMode;
	using Role = RuntimeDistributionTarget;
	using Representation = RuntimeDistributionRepresentation;

	namespace {
		[[noreturn]] void Invalid(const char *Message) {
			throw RuntimeDistributionError("InvalidReleaseMode", Message);
		}

		Role ReadTarget(const std::string &Name) {
			for (const auto Target : {Role::OfflinePlayer, Role::DistributedPlayer, Role::DedicatedServer})
				if (GetRuntimeDistributionName(Target) == Name) return Target;
			throw RuntimeDistributionError("AudienceViolation",
				"Choose OfflinePlayer, DistributedPlayer or DedicatedServer.");
		}

		Mode ReadMode(const std::optional<std::string> &Name, bool Commercial) {
			// CommercialCandidate is an explicit request, including for existing v1 private tooling.
			if (!Name) return Commercial ? Mode::StrictCommercial : Mode::Standard;
			for (const auto Value : {Mode::Standard, Mode::Source, Mode::Advanced, Mode::StrictCommercial})
				if (GetPackageReleaseModeName(Value) == *Name) return Value;
			Invalid("Choose Standard, Source, Advanced or StrictCommercial.");
		}

		void CheckRequest(Mode Value, const RuntimeDistributionRequest &Request) {
			if ((Value == Mode::StrictCommercial) != !Request.CommercialChannel.empty())
				Invalid("Strict Commercial requires a CommercialCandidate channel and cannot be combined with another mode.");
			if (Value == Mode::Source || Value == Mode::StrictCommercial) return;
			if (Request.Preset == RuntimeDistributionPreset::Open)
				Invalid("Open includes readable game code. Choose Compiled, or select Source explicitly to distribute it.");
			if (Value == Mode::Standard &&
				(Request.Preset != RuntimeDistributionPreset::Compiled ||
				(Request.Diagnostics && Request.Diagnostics != RuntimeDistributionDiagnostics::Minimal) ||
				Request.KeyAccess != RuntimeDistributionKeyAccess::None || !Request.ContentKeyId.empty() ||
				Request.RequirePublisher || !Request.SigningKeyId.empty()))
				Invalid("Standard requires Compiled and Minimal. Use Advanced for custom diagnostics, signing or protection.");
		}
	}

	Selection Select(PackageConfiguration Configuration, std::optional<PackageAudience> Audience,
		std::optional<RuntimeDistributionRequest> Distribution, const std::optional<std::string> &ModeName,
		const std::optional<std::string> &TargetName, const std::optional<std::filesystem::path> &RuntimeRoot) {
		const bool Commercial = Distribution && !Distribution->CommercialChannel.empty();
		const auto Value = ReadMode(ModeName, Commercial);
		const bool Release = Configuration == PackageConfiguration::Release;
		if (!Release && (Commercial || ModeName))
			Invalid("Release modes require the Release configuration. Omit ReleaseMode for Development.");

		auto Target = TargetName ? ReadTarget(*TargetName) : Distribution ? Distribution->Target :
			Audience == PackageAudience::DistributedPlayer ? Role::DistributedPlayer : Role::OfflinePlayer;
		if (Release && RuntimeRoot && !TargetName && !Distribution && Target == Role::OfflinePlayer &&
			IsServerDistribution(*RuntimeRoot))
			Target = Role::DedicatedServer;
		const auto Required = Target == Role::DistributedPlayer ? PackageAudience::DistributedPlayer : PackageAudience::Trusted;
		if ((Audience && *Audience != Required) || (Distribution && Target != Distribution->Target))
			throw RuntimeDistributionError("AudienceViolation", "Package target, audience and distribution request must agree.");
		if (!Release && TargetName && !Distribution)
			Invalid("Development uses the existing runtime and audience or an explicit distribution request.");

		if (Release) {
			if (Value == Mode::Standard && !Distribution) {
				Distribution = RuntimeDistributionRequest{
					.Target = Target, .Preset = RuntimeDistributionPreset::Compiled,
					.Diagnostics = RuntimeDistributionDiagnostics::Minimal,
				};
			}
			if (!Distribution && Value != Mode::Source)
				Invalid("Advanced and Strict Commercial require an explicit distribution request.");
			if (Distribution) {
				CheckRequest(Value, *Distribution);
				Distribution->StandardRelease = Value == Mode::Standard;
				if (Distribution->StandardRelease) Distribution->Diagnostics = RuntimeDistributionDiagnostics::Minimal;
			}
		}
		return {Required, Target, Value, std::move(Distribution)};
	}

	void CheckPlan(Mode Value, const std::optional<RuntimeDistributionPlan> &Plan) {
		if (!Plan) {
			if (Value != Mode::Source)
				Invalid("Release requires a captured distribution plan. Only explicit Source can package a legacy snapshot.");
			return;
		}
		CheckRequest(Value, Plan->Request);
		if (Value == Mode::Source || Value == Mode::StrictCommercial) return;
		for (const auto &Script : Plan->Scripts) {
			if (!Script.Eligible) continue;
			if (Script.Representation == Representation::Source)
				throw RuntimeDistributionError("ReadableSource",
					"A script rule selects readable source. Update the rule or choose Source explicitly.", Script.SourceId);
			if (Script.Representation == Representation::Excluded ||
				(Value == Mode::Standard && (Script.Representation != Representation::Compiled ||
				Script.Diagnostics != RuntimeDistributionDiagnostics::Minimal)))
				throw RuntimeDistributionError("InvalidReleaseScript",
					"Standard requires Compiled and Minimal on every eligible script. Check groups and overrides.", Script.SourceId);
		}
	}
}
