// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorPackaging.hpp"

#include "editor/EditorCommand.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/filesystem/Paths.hpp"
#include "gargantuan/reflection/PreRunRegistration.hpp"
#include "packaging/CommercialCandidate.hpp"
#include "packaging/ReleasePolicy.hpp"

#include <filesystem>
#include <utility>
#include <vector>

namespace gargantuan::editor_detail {
	namespace {
		Json EncodePackageDiagnostics(const std::vector<PackageDiagnostic> &Diagnostics) {
			Json Result = Json::array();
			for (const auto &Diagnostic : Diagnostics) {
				std::string_view Severity = "Info";
				if (Diagnostic.Severity == PackageDiagnosticSeverity::Warning) Severity = "Warning";
				else if (Diagnostic.Severity == PackageDiagnosticSeverity::Error) Severity = "Error";
				Result.push_back({
					{"Severity", Severity}, {"Category", Diagnostic.Category}, {"Code", Diagnostic.Code},
					{"Message", Diagnostic.Message}, {"Item", Diagnostic.Item},
				});
			}
			return Result;
		}

		release::Selection SelectExport(const Json &Params, PackageConfiguration Configuration,
			std::optional<PackageAudience> Audience = {}) {
			const auto Field = [&](const char *Name) -> std::optional<std::string> {
				if (!Params.contains(Name)) return std::nullopt;
				if (!Params[Name].is_string())
					throw RuntimeDistributionError("MalformedRequest", "ReleaseMode and Target must be strings.");
				return Params[Name].get<std::string>();
			};
			std::optional<RuntimeDistributionRequest> Request;
			if (Params.contains("RuntimeDistribution"))
				Request = ParseRuntimeDistributionRequest(Params["RuntimeDistribution"].dump());
			return release::Select(Configuration, Audience, std::move(Request), Field("ReleaseMode"), Field("Target"));
		}

		void AppendResult(Json &Result, const PackageBuildResult &BuildResult) {
			Json Timings = Json::array();
			for (const auto &Timing : BuildResult.Timings) Timings.push_back({
				{"Phase", GetPackagePhaseName(Timing.Phase)}, {"Microseconds", Timing.Duration.count()},
			});
			Result["Ok"] = BuildResult.Ok;
			Result["Cancelled"] = BuildResult.Cancelled;
			Result["OutputDirectory"] = Paths::ToGenericUtf8(BuildResult.OutputDirectory);
			Result["PlayerExecutable"] = BuildResult.PlayerExecutable.empty()
				? Json(nullptr) : Json(Paths::ToGenericUtf8(BuildResult.PlayerExecutable));
			if (BuildResult.ReleaseMode) Result["ReleaseMode"] = GetPackageReleaseModeName(*BuildResult.ReleaseMode);
			if (BuildResult.Target) {
				Result["Target"] = GetRuntimeDistributionName(*BuildResult.Target);
				Result["ManifestSha256"] = BuildResult.ManifestSha256;
				Result["PlayerExecutableSha256"] = BuildResult.PlayerExecutableSha256;
				if (*BuildResult.Target == RuntimeDistributionTarget::DedicatedServer) {
					auto Executable = std::move(Result["PlayerExecutable"]);
					Result["PlayerExecutable"] = nullptr;
					Result["ServerExecutable"] = std::move(Executable);
				}
				if (BuildResult.Ok && BuildResult.CommercialCandidate)
					Result["CommercialCandidate"] = commercial::EncodeReceipt(BuildResult, "EditorHost");
				if (!BuildResult.PrivateDiagnosticsPath.empty())
					Result["PrivateDiagnosticsPath"] = Paths::ToGenericUtf8(BuildResult.PrivateDiagnosticsPath);
			}
			Result["Size"] = {
				{"TotalBytes", BuildResult.Size.TotalBytes}, {"RuntimeBytes", BuildResult.Size.RuntimeBytes},
				{"ProjectBytes", BuildResult.Size.ProjectBytes}, {"AssetBytes", BuildResult.Size.AssetBytes},
				{"ShaderBytes", BuildResult.Size.ShaderBytes}, {"OtherBytes", BuildResult.Size.OtherBytes},
			};
			Result["Timings"] = std::move(Timings);
			Result["Diagnostics"] = EncodePackageDiagnostics(BuildResult.Diagnostics);
		}
	}

	std::string InspectPackagePolicy(const EditorCommand &Command, const PackageSource &Source) {
		const auto &[CurrentProject, World, PersistedRevision] = Source;
		const auto &Params = Command.Params;
		if (!Command.Security.HasCapability(ScriptCapability::EditorCommands) ||
			!Command.Security.HasCapability(ScriptCapability::ReadDataModel))
			return Command.Fail("Unauthorized", "Package policy preview requires project access.");
		if (!HasOnlyFields(Params, {"ExpectedRevision", "Configuration", "RuntimeDistribution", "ScriptOffset", "ReleaseMode", "Target", "Audience"}) ||
			!Params.contains("ExpectedRevision") ||
			(Params.contains("Configuration") && !Params["Configuration"].is_string()) ||
			(Params.contains("RuntimeDistribution") && !Params["RuntimeDistribution"].is_object()))
			return Command.Fail("MalformedRequest", "Check the package revision and policy preview fields.");
		if (!World || !CurrentProject)
			return Command.Fail("ProjectRequired", "OpenProject must succeed first.");
		if (World->Transactions.GetOpenCount() != 0 || Command.ConflictsWith(*World))
			return Command.Fail("Conflict", "Package policy requires the current committed authoring revision.");
		try {
			const bool Paged = Params.contains("ScriptOffset");
			const auto Offset = Paged ? JsonCodec::DecodeUnsigned32(Params["ScriptOffset"]) : std::optional(0u);
			if (!Offset || *Offset > 4096)
				return Command.Fail("MalformedRequest", "ScriptOffset must be an unsigned script index.");
			const auto Configuration = ParsePackageConfiguration(Params.value("Configuration", std::string("Release")));
			if (!Configuration) return Command.Fail("InvalidConfiguration", "Choose Development or Release.");
			std::optional<PackageAudience> Audience;
			if (Params.contains("Audience")) {
				if (!Params["Audience"].is_string())
					return Command.Fail("MalformedRequest", "Package audience must be a string.");
				Audience = ParsePackageAudience(Params["Audience"].get_ref<const std::string &>());
				if (!Audience)
					return Command.Fail("InvalidAudience", "Package audience must be Trusted or DistributedPlayer");
			}
			const auto Export = SelectExport(Params, *Configuration, Audience);
			if (!Export.Distribution)
				return Command.Fail("InvalidPolicy", "There is no script policy for this source snapshot.");
			const auto &Request = *Export.Distribution;
			const auto Policy = PackageBuilder::CaptureRuntimeDistribution(*CurrentProject, World, Request, false);
			if (*Offset > Policy.Scripts.size())
				return Command.Fail("MalformedRequest", "ScriptOffset exceeds the captured script count.");
			Json Rows = Json::array();
			std::size_t ReportBytes = 0;
			for (std::size_t Index = *Offset; Index < Policy.Scripts.size(); ++Index) {
				const auto &Script = Policy.Scripts[Index];
				std::string DisplayPath;
				for (const auto &Segment : Script.Path) {
					if (!DisplayPath.empty()) DisplayPath += '/';
					if (DisplayPath.size() + Segment.size() > 1023) {
						DisplayPath += "...";
						break;
					}
					DisplayPath += Segment;
				}
				if (DisplayPath.size() > 1024) DisplayPath = "<long script path>";
				ReportBytes += DisplayPath.size() + (Paged ? 224 : 192);
				if (Rows.size() == 128 || ReportBytes > 48 * 1024) break;
				Rows.push_back({
					{"SourceId", Script.SourceId}, {"Path", DisplayPath},
					{"Audience", Script.Eligible ? GetRuntimeDistributionName(Request.Target) : "Excluded"},
					{"Representation", GetRuntimeDistributionName(Script.Representation)},
					{"Diagnostics", GetRuntimeDistributionName(Script.Diagnostics)}, {"Origin", Script.Origin},
				});
				if (Paged) Rows.back()["Class"] = Script.Class;
			}
			const auto Next = *Offset + Rows.size();
			Json Response{
				{"CapturedRevision", World->GetAuthoritativeRevision()},
				{"CapturedUnsavedChanges", World->GetAuthoritativeRevision() != PersistedRevision},
				{"PolicySha256", Policy.PolicySha256}, {"TotalScripts", Policy.Scripts.size()},
				{"Truncated", Next != Policy.Scripts.size()}, {"Rows", std::move(Rows)},
				{"Diagnostics", Json::array()},
			};
			if (*Configuration == PackageConfiguration::Release) {
				Response["ReleaseMode"] = GetPackageReleaseModeName(Export.Mode);
				Response["Target"] = GetRuntimeDistributionName(Export.Target);
			}
			if (Paged) Response["NextScriptOffset"] = Next < Policy.Scripts.size() ? Json(Next) : Json(nullptr);
			return Command.Reply(std::move(Response));
		} catch (const RuntimeDistributionError &Error) {
			return Command.Fail(Error.Code, Error.what());
		} catch (const std::exception &) {
			return Command.Fail("PackageCaptureFailed", "The package policy could not be previewed safely.");
		}
	}

	PackageJob::~PackageJob() {
		Cancellation.Cancel();
	}

	bool PackageJob::Complete() const {
		return Phase.load(std::memory_order_acquire) == PackagePhase::Complete;
	}

	void PackageJob::Launch(PackageBuildRequest Request) {
		Request.Progress = [this](PackagePhase Progress) {
			// The builder announces Complete before it returns its final diagnostics.
			if (Progress != PackagePhase::Complete) Phase.store(Progress, std::memory_order_release);
		};
		Worker = std::jthread([this, Request = std::move(Request)] {
			try {
				Result = PackageBuilder::Build(Request);
			} catch (...) {
				Result.Diagnostics.push_back({
					PackageDiagnosticSeverity::Error, "Packaging", "InternalFailure",
					"The package build stopped because an internal bounded operation failed.", {}
				});
			}
			// The only publication of Result. No writes follow this release.
			Phase.store(PackagePhase::Complete, std::memory_order_release);
		});
	}

	std::string PackageJob::Start(
		const EditorCommand &Command, const PackageSource &Source, const std::optional<std::string> &ActivePreRunSource,
		std::unique_ptr<PackageJob> &Active, std::uint64_t &NextId
	) {
		const auto &[CurrentProject, World, PersistedRevision] = Source;
		const auto &Params = Command.Params;
		if (!Command.Security.HasCapability(ScriptCapability::EditorCommands) ||
			!Command.Security.HasCapability(ScriptCapability::ReadDataModel))
			return Command.Fail("Unauthorized", "Packaging requires EditorCommands and ReadDataModel");
		if (!HasOnlyFields(Params, {"OutputDirectory", "Configuration", "ExpectedRevision", "Audience",
			"RuntimeDistribution", "ExpectedPolicySha256", "ReleaseMode", "Target"}) ||
			!Params.contains("OutputDirectory") || !Params["OutputDirectory"].is_string() ||
			Params["OutputDirectory"].get_ref<const std::string &>().empty() ||
			Params["OutputDirectory"].get_ref<const std::string &>().size() > 32768 ||
			!Params.contains("Configuration") || !Params["Configuration"].is_string() ||
			(Params.contains("Audience") && !Params["Audience"].is_string()) ||
			(Params.contains("RuntimeDistribution") && (!Params.contains("ExpectedRevision") ||
				!Params["RuntimeDistribution"].is_object())) ||
			(Params.contains("ExpectedPolicySha256") &&
				(!Params.contains("ExpectedRevision") || !Params["ExpectedPolicySha256"].is_string() ||
				!AssetContentId::Parse(Params["ExpectedPolicySha256"].get_ref<const std::string &>()))))
			return Command.Fail("MalformedRequest", "StartPackageBuild requires a bounded output directory and configuration");
		if (!World || !CurrentProject)
			return Command.Fail("ProjectRequired", "OpenProject must succeed first");
		if (World->Transactions.GetOpenCount() != 0)
			return Command.Fail("TransactionOpen", "Commit the open authoring transaction before packaging");
		if (ReadProjectPreRunSource(CurrentProject->Root) != ActivePreRunSource)
			return Command.Fail("PreRunReloadRequired", "Reopen the project to activate saved PreRun before packaging");
		if (Command.ConflictsWith(*World))
			return Command.Fail("Conflict", "The authoritative project revision changed before package capture");
		auto Configuration = ParsePackageConfiguration(Params["Configuration"].get_ref<const std::string &>());
		if (!Configuration)
			return Command.Fail("InvalidConfiguration", "Package configuration must be Development or Release");
		auto Audience = ParsePackageAudience(Params.value("Audience", std::string("Trusted")));
		if (!Audience)
			return Command.Fail("InvalidAudience",
				"Package audience must be Trusted or DistributedPlayer");
		if (Active && !Active->Complete())
			return Command.Fail("PackageBuildActive", "One package build is already active");
		if (NextId == 0)
			return Command.Fail("PackageJobExhausted", "Package job identity is exhausted");

		GamePayload Payload;
		release::Selection Export{};
		try {
			Export = SelectExport(Params, *Configuration, Params.contains("Audience") ? Audience : std::nullopt);
			Audience = Export.Audience;
			Payload = PackageBuilder::Capture(
				*CurrentProject, World, World->GetAuthoritativeRevision(), PersistedRevision, *Audience, Export.Distribution
			);
			if (Params.contains("ExpectedPolicySha256") &&
				(!Payload.DistributionPlan || Payload.DistributionPlan->PolicySha256 != Params["ExpectedPolicySha256"]))
				return Command.Fail("PolicyChanged", "The project package policy changed after preview.");
			if (Payload.PreRunSource != ActivePreRunSource)
				return Command.Fail("PreRunReloadRequired", "PreRun source changed during package capture; reopen the project");
		} catch (const RuntimeDistributionError &Error) {
			return Command.Fail(Error.Code, Error.what());
		} catch (const std::exception &) {
			if (*Audience == PackageAudience::DistributedPlayer)
				return Command.Fail("PackageCaptureFailed",
					"Could not capture a distributed Player package. Check the native schema, client code paths, "
					"and .gargantuan/package-audience.json.");
			return Command.Fail("PackageCaptureFailed", "The authoritative project snapshot could not be captured for packaging");
		}
		auto Job = std::make_unique<PackageJob>();
		Job->Id = NextId++;
		Job->CapturedRevision = Payload.AuthoritativeRevision;
		Job->CapturedUnsavedChanges = Payload.UnsavedChanges;
		auto OutputDirectory = std::filesystem::u8path(Params["OutputDirectory"].get<std::string>());
		auto RuntimeDistribution = Paths::GetExecutableDirectory() /
			(Export.Target == RuntimeDistributionTarget::DedicatedServer ?
				"ServerRuntimeDistribution" : "RuntimeDistribution");
		Job->Launch({
			.Payload = std::move(Payload),
			.RuntimeDistributionRoot = std::move(RuntimeDistribution),
			.OutputDirectory = std::move(OutputDirectory),
			.Configuration = *Configuration,
			.ReleaseMode = Export.Mode,
			.ExpectedTarget = *Configuration == PackageConfiguration::Release ? std::optional(Export.Target) : std::nullopt,
			.Cancellation = Job->Cancellation,
		});
		Active = std::move(Job);
		return Command.Reply({
			{"JobId", std::to_string(Active->Id)}, {"CapturedRevision", Active->CapturedRevision},
			{"CapturedUnsavedChanges", Active->CapturedUnsavedChanges}, {"Phase", "Snapshot"},
		});
	}

	std::string PackageJob::PollOrCancel(const EditorCommand &Command, PackageJob *Active) {
		const auto &Params = Command.Params;
		if (!Command.Security.HasCapability(ScriptCapability::EditorCommands) ||
			!Command.Security.HasCapability(ScriptCapability::ReadDataModel))
			return Command.Fail("Unauthorized", "Package job access requires EditorCommands and ReadDataModel");
		if (!HasOnlyFields(Params, {"JobId"}) || !Params.contains("JobId"))
			return Command.Fail("MalformedRequest", "Package job requests require JobId");
		auto JobId = DecodeCanonicalDecimal(Params["JobId"]);
		if (!JobId || !Active || Active->Id != *JobId)
			return Command.Fail("PackageJobNotFound", "Package job is missing or no longer retained");
		if (Command.Method == "CancelPackageBuild") {
			Active->Cancellation.Cancel();
			return Command.Reply({
				{"JobId", std::to_string(*JobId)}, {"CancellationRequested", true},
			});
		}
		const auto Progress = Active->Phase.load(std::memory_order_acquire);
		const bool Finished = Progress == PackagePhase::Complete;
		Json Response{
			{"JobId", std::to_string(*JobId)},
			{"CapturedRevision", Active->CapturedRevision},
			{"CapturedUnsavedChanges", Active->CapturedUnsavedChanges},
			{"Phase", GetPackagePhaseName(Progress)},
			{"Complete", Finished},
		};
		if (Finished) AppendResult(Response, Active->Result);
		return Command.Reply(std::move(Response));
	}
}
