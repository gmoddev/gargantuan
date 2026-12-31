// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorPlayCommands.hpp"

#include "editor/EditorHostSchedule.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/reflection/PreRunRegistration.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "gargantuan/services/AssetService.hpp"
#include "packaging/ApplicationTemplate.hpp"
#include "terrain/ScenePersistence.hpp"

#include <chrono>
#include <span>
#include <utility>

namespace gargantuan {
	using editor_detail::Json;
	using JsonCodec::HasOnlyFields;

	namespace {
		PlayScriptSources CapturePlayScriptSources(const Project &ProjectValue, const std::shared_ptr<DataModel> &World) {
			PlayScriptSources Sources{.Project = ProjectValue.Identity, .Scope = World->GetObjectId()};
			std::vector<std::shared_ptr<Instance>> Pending{World};
			std::size_t Visited = 0;
			while (!Pending.empty()) {
				auto Object = std::move(Pending.back());
				Pending.pop_back();
				if (++Visited > MaximumPersistenceObjects) return {};
				if (Object->GetDestroyed() || !Object->GetArchivable() || Object->GetReplicationScopeId() != Sources.Scope)
					continue;
				if (auto ScriptValue = std::dynamic_pointer_cast<Script>(Object)) {
					const auto *Definition = InstanceClassRegistry::GetDefinition(ScriptValue.get());
					if (Sources.Bindings.size() == PlayScriptSources::MaximumBindings ||
						!Sources.Bindings.emplace(ScriptValue->GetSourceId(), PlayScriptBinding{
							Definition->Id, Definition->DefinitionVersion, ScriptValue->GetSourceVersion(), ScriptValue->GetObjectId()}).second)
						return {};
				}
				if (Object->Children.size() > MaximumPersistenceObjects - Visited - Pending.size()) return {};
				Pending.insert(Pending.end(), Object->Children.begin(), Object->Children.end());
			}
			return Sources;
		}

		std::string GetPlayWorldBaseline(const ProjectId &Identity, const Project::PersistenceSnapshot &Snapshot,
			std::string_view PreRun) {
			if (auto Declared = application_template::DeclaredWorldBaseline(Identity, Snapshot.Contents, PreRun))
				return std::move(*Declared);

			// Undeclared Play worlds retain the original three-part identity.
			const auto Hash = [](std::string_view Bytes) {
				return AssetContentId::Hash(std::span(reinterpret_cast<const std::uint8_t *>(Bytes.data()), Bytes.size())).ToString();
			};
			return Hash(Snapshot.Contents) + "/" + Hash(Snapshot.Assets.CatalogJson) + "/" + Hash(PreRun);
		}

		// An Application can open more than one world after Start returns. Capture
		// the launch data by value and keep the borrowed request and host out.
		auto GetWorldFactory(const Project &ProjectValue, const std::shared_ptr<Project::PersistenceSnapshot> &Snapshot,
			PlaySessionId Id, bool Lifecycle, bool EnableAudio, PlaySession::Presentation Presentation, PlayScriptSources ScriptSources,
			std::shared_ptr<IPersistenceProvider> Persistence) {
			return [Snapshot, Id, Format = ProjectValue.InstanceFileFormat, Root = ProjectValue.Root,
				ProjectIdentity = ProjectValue.Identity, EnableAudio, Lifecycle, Presentation,
				ScriptSources = std::move(ScriptSources), Persistence = std::move(Persistence)]
				(std::uint32_t Width, std::uint32_t Height, std::shared_ptr<IAudioOutput> Output, const WorldSlot *Slot,
				 std::shared_ptr<IPersistenceProvider> Selected) {
				const auto Reader = terrain::BudgetDocumentTerrainReads(
					[Snapshot](const terrain::TerrainArtifactId &Artifact, std::size_t Maximum) {
						const auto Artifacts = Snapshot->Terrain ? std::span<const terrain::TerrainArtifact>(Snapshot->Terrain->Artifacts)
							: std::span<const terrain::TerrainArtifact>{};
						if (terrain::FindTerrainArtifact(Artifacts, Artifact))
							return terrain::ReadCapturedTerrainArtifact(Artifacts, Artifact, Maximum);
						for (const auto &[Node, Capture] : Snapshot->Domains)
							if (terrain::FindTerrainArtifact(Capture.Artifacts, Artifact))
								return terrain::ReadCapturedTerrainArtifact(Capture.Artifacts, Artifact, Maximum);
						return std::expected<std::vector<std::uint8_t>, terrain::TerrainPersistenceError>(
							std::unexpected(terrain::TerrainPersistenceError::MissingArtifact));
					});
				const auto AdmitTerrain = terrain::GetSceneTerrainAdmission(ProjectIdentity, Reader);
				const auto AdmitDomains = terrain::GetDomainTerrainAdmission(ProjectIdentity, Reader);
				return std::make_unique<PlaySession>(
					Id, Lifecycle ? Snapshot->Contents : std::move(Snapshot->Contents), Format, Root,
					Width, Height, Snapshot->Revision, Lifecycle ? Snapshot->Assets : std::move(Snapshot->Assets),
					EnableAudio, Slot ? Selected : Persistence, AdmitTerrain, ScriptSources, AdmitDomains,
					&Snapshot->GridSegments, std::move(Output), Lifecycle, Slot, Presentation
				);
			};
		}
	}

	std::string EditorHost::PlayCommands::Start(EditorHost &Host, const CommandType &Command) {
		const auto &Params = Command.Params;
		if (!HasOnlyFields(Params, {"PersistenceMode", "IncludeScriptFailureLocations", "DebugRoot", "LaunchMode"}) ||
			(Params.contains("PersistenceMode") && !Params["PersistenceMode"].is_string()) ||
			(Params.contains("IncludeScriptFailureLocations") && !Params["IncludeScriptFailureLocations"].is_boolean()))
			return Command.Fail("MalformedRequest", "Invalid Play launch parameters");
		if (Params.contains("LaunchMode") && (!Params["LaunchMode"].is_string() ||
			(Params["LaunchMode"] != "Application" && Params["LaunchMode"] != "Gameplay")))
			return Command.Fail("MalformedRequest", "Invalid Play launch mode");
		const bool LaunchApplication = Params.value("LaunchMode", std::string("Gameplay")) == "Application";
		const auto PersistenceMode = Params.value("PersistenceMode", std::string("Disabled"));
		const bool NodeMode = PersistenceMode == "NodeDevelopment";
		if (PersistenceMode != "Disabled" && PersistenceMode != "Disposable" && PersistenceMode != "Persistent" && !NodeMode)
			return Command.Fail("MalformedRequest", "Unknown Play persistence mode");
		if (!Command.Security.HasCapability(ScriptCapability::EditorCommands) ||
			!Command.Security.HasCapability(ScriptCapability::ReadDataModel))
			return Command.Fail("Unauthorized", "Play requires EditorCommands and ReadDataModel");
		if (!Host.World || !Host.CurrentProject)
			return Command.Fail("ProjectRequired", "OpenProject must succeed first");
		if (Host.World->Transactions.GetOpenCount() != 0)
			return Command.Fail("TransactionOpen", "Commit the open authoring transaction before Play");
		if (ReadProjectPreRunSource(Host.CurrentProject->Root) != Host.ActivePreRunSource)
			return Command.Fail("PreRunReloadRequired", "Reopen the project to activate saved PreRun before Play");
		if (Host.ActivePlaySession)
			return Command.Fail("PlaySessionActive", "One local Play session is already active");
		if (Host.NextPlaySessionId == 0)
			return Command.Fail("PlaySessionExhausted", "Play session identity is exhausted");
		std::optional<std::string> DebugSourceId;
		if (Params.contains("DebugRoot")) {
			const auto &Root = Params["DebugRoot"];
			if (!Root.is_object() || !HasOnlyFields(Root, {"Object", "SourceVersion"}) ||
				!Root.contains("Object") || !Root.contains("SourceVersion") || PersistenceMode != "Disabled")
				return Command.Fail("MalformedRequest", "Root debugging requires a Script and disabled persistence");
			const auto Object = JsonCodec::DecodeObjectId(Root["Object"]);
			const auto Version = JsonCodec::DecodeUnsigned32(Root["SourceVersion"]);
			if (!Object || !Version || *Version == 0)
				return Command.Fail("MalformedRequest", "Debug source identity is invalid");
			const auto Target = std::dynamic_pointer_cast<Script>(ObjectRegistry::Get().Lookup(Object->ToObjectId()));
			if (!Target || Target->GetReplicationScopeId() != Host.World->GetObjectId() ||
				static_cast<std::uint32_t>(Target->GetSourceVersion()) != *Version || !Target->GetEnabled())
				return Command.Fail("DebugSourceUnavailable", "The enabled authored Script or its source version changed");
			DebugSourceId = Target->GetSourceId();
		}
		auto Persistence = AdmitPersistence(Host, Command, PersistenceMode);
		if (!Persistence) return std::move(Persistence.error());

		const auto Id = PlaySessionId{Host.NextPlaySessionId++};
		try {
			auto Snapshot = std::make_shared<Project::PersistenceSnapshot>(
				Host.CurrentProject->CaptureGame(Host.World, Host.World->GetAuthoritativeRevision()));
			const auto Entry = LaunchApplication ? Host.World->GetApplicationEntry() : std::string{};
			auto ScriptSources = (DebugSourceId || Params.value("IncludeScriptFailureLocations", false))
				? CapturePlayScriptSources(*Host.CurrentProject, Host.World) : PlayScriptSources{};
			ScriptSources.DebugSourceId = DebugSourceId;
			// A configured viewport consumes graphical publications even though Play
			// owns no GPU. Keep the launch policy across application world restarts.
			const auto Presentation = Host.ViewportWidth && Host.ViewportHeight
				? PlaySession::Presentation::Viewport : PlaySession::Presentation::Headless;
			auto Open = GetWorldFactory(*Host.CurrentProject, Snapshot, Id, !Entry.empty(),
				Host.AudioEnabled && !DebugSourceId, Presentation, std::move(ScriptSources), std::move(*Persistence));
			const auto Width = Host.ViewportWidth ? Host.ViewportWidth : 720;
			const auto Height = Host.ViewportHeight ? Host.ViewportHeight : 540;
			std::unique_ptr<PlaySession> NewPlaySession;
			if (Entry.empty()) NewPlaySession = Open(Width, Height, {}, nullptr, {});
			else {
				auto Template = application_template::Extract(Snapshot->Contents, Entry);
				auto Storage = GetPlayWorldStorage(*Host.CurrentProject, PersistenceMode);
				const auto PreRun = Host.ActivePreRunSource ? std::string_view(*Host.ActivePreRunSource) : std::string_view("");
				Storage.Baseline = GetPlayWorldBaseline(Host.CurrentProject->Identity, *Snapshot, PreRun);
				Storage.CompatibleBaselines = application_template::CompatibleWorldBaselines(Snapshot->Contents);
				auto Assets = std::dynamic_pointer_cast<AssetService>(Host.World->GetService("AssetService"));
				NewPlaySession = std::make_unique<PlaySession>(Id, Snapshot->Revision, Width, Height,
					std::move(Template), Assets->CaptureRuntimeAssets(), Host.AudioEnabled, std::move(Open), std::move(Storage));
			}
			Host.AdvanceViewportGeneration();
			Host.ActivePlaySession = std::move(NewPlaySession);
			Host.LastPlaySessionId = Id;
			Host.LastPlaySessionState = Host.ActivePlaySession->GetState();
			Host.Schedule->RequestPlay(std::chrono::steady_clock::now());
			Host.ViewportRenderer.reset();
			Json Result = {
				{"PlaySessionId", std::to_string(Id.Value)},
				{"State", GetPlaySessionStateName(Host.LastPlaySessionState)},
				{"PersistenceMode", PersistenceMode},
				{"LaunchAuthoritativeRevision", Snapshot->Revision},
				{"ViewportGeneration", Host.ViewportGeneration},
				{"Diagnostics", EncodePlayDiagnostics(Host.ActivePlaySession->DrainDiagnostics())},
			};
			if (DebugSourceId) Result["DebugPause"] = EncodePlayRootDebugPause(*Host.ActivePlaySession);
			return Command.Reply(std::move(Result));
		} catch (const std::exception &Error) {
			Host.ActivePlaySession.reset();
			Host.LastPlaySessionId = Id;
			Host.LastPlaySessionState = PlaySessionState::Failed;
			return Command.Fail("PlayStartFailed", Error.what());
		}
	}
}
