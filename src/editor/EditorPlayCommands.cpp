// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorPlayCommands.hpp"

#include "editor/EditorHostSchedule.hpp"
#include "editor/StreamingDiagnosticsEncoding.hpp"
#include "gargantuan/persistence/PersistenceRuntime.hpp"
#include "gargantuan/runtime/ApplicationPresentation.hpp"

#include <chrono>
#include <thread>
#include <utility>

namespace gargantuan {
	using editor_detail::DecodeCanonicalDecimal;
	using editor_detail::Json;
	using JsonCodec::HasOnlyFields;

	EditorHost::PlayCommands::Route EditorHost::PlayCommands::GetRoute(std::string_view Method) {
		if (Method == "StartPlaySession") return {Start};
		if (Method == "StopPlaySession") return {Stop};
		if (Method == "GetPlaySessionState") return {SessionState};
		if (Method == "PollPlayDiagnostics") return {PollDiagnostics};
		if (Method == "SendPlayInput") return {SendInput};
		if (Method == "GetPlayInputSnapshot") return {.Handle = InspectInput, .PreserveTransaction = true};
		if (Method == "GetPlayRootDebugState" || Method == "ResumePlayRootDebug") return {Debug};
		if (Method == "GetStreamingDiagnostics" || Method == "ConfigureStreamingDiagnostics")
			return {.Handle = Streaming, .PreserveTransaction = true};
		if (Method == "InspectPlayPersistenceRecord" || Method == "ResetPlayPersistenceRecord")
			return {.Handle = StorageRecord, .PreserveTransaction = true};
		return {};
	}

	PlaySession *EditorHost::PlayCommands::GetSession(EditorHost &Host, std::optional<std::uint64_t> Id) {
		auto *Session = Host.ActivePlaySession.get();
		return Id && Session && Session->GetId().Value == *Id ? Session : nullptr;
	}

	void EditorHost::PumpPlaySession() {
		if (!ActivePlaySession || ActivePlaySession->GetState() != PlaySessionState::Running) return;
		if (!Schedule->BeginPlay(std::chrono::steady_clock::now())) return;
		(void)PlayCommands::Step(*this);
	}

	void EditorHost::PumpPlaySessionForTesting() {
		Schedule->RequestPlay(std::chrono::steady_clock::now());
		PumpPlaySession();
	}

	bool EditorHost::PlayCommands::Step(EditorHost &Host) {
		// Scheduled and capture-driven steps retire the same viewport. Keep the
		// terminal session for diagnostics and an explicit Stop from its owner.
		Host.ActivePlaySession->Step();
		const auto State = Host.ActivePlaySession->GetState();
		if (State == PlaySessionState::Running) return true;
		Host.LastPlaySessionState = State;
		Host.AdvanceViewportGeneration();
		Host.ViewportRenderer.reset();
		return false;
	}

	void EditorHost::PlayCommands::AbortCapture(EditorHost &Host) {
		Host.ActivePlaySession->Stop();
		Host.LastPlaySessionState = PlaySessionState::Failed;
	}

	namespace {
		Json EncodePlayScriptLocation(const PlayScriptFailureLocation &Source) {
			return {
				{"Binding", {{"Version", 1}, {"ProjectId", Source.Project.ToString()}, {"SourceId", Source.SourceId},
					{"ClassSchemaId", Source.Binding.ClassSchemaId.ToString()},
					{"ClassDefinitionVersion", Source.Binding.ClassDefinitionVersion}}},
				{"Scope", JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Source.Scope))},
				{"Object", JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Source.Binding.AuthoringObject))},
				{"LaunchAuthoritativeRevision", Source.LaunchRevision},
				{"SourceVersion", Source.Binding.SourceVersion}, {"Line", Source.Line},
			};
		}
	}

	Json EditorHost::PlayCommands::EncodePlayRootDebugPause(const PlaySession &Session) {
		const auto Pause = Session.GetRootDebugPause();
		return Pause ? Json({{"Serial", Pause->Serial}, {"CanResume", Pause->CanResume},
			{"Source", EncodePlayScriptLocation(Pause->Source)}}) : Json(nullptr);
	}

	Json EditorHost::PlayCommands::EncodePlayDiagnostics(std::vector<PlayDiagnostic> Diagnostics) {
		Json Result = Json::array();
		Result.get_ref<Json::array_t &>().reserve(Diagnostics.size());
		for (auto &Diagnostic : Diagnostics) {
			Json Entry = {
				{"Sequence", Diagnostic.Sequence}, {"TimestampMilliseconds", Diagnostic.TimestampMilliseconds},
				{"Severity", std::move(Diagnostic.Severity)}, {"Category", std::move(Diagnostic.Category)},
				{"Message", std::move(Diagnostic.Message)},
			};
			if (const auto &Source = Diagnostic.Source) Entry["Source"] = EncodePlayScriptLocation(*Source);
			Result.push_back(std::move(Entry));
		}
		return Result;
	}

	std::string EditorHost::PlayCommands::Stop(EditorHost &Host, const CommandType &Command) {
		const auto &Params = Command.Params;
		if (!HasOnlyFields(Params, {"PlaySessionId"}) || !Params.contains("PlaySessionId"))
			return Command.Fail("MalformedRequest", "StopPlaySession requires PlaySessionId");
		const auto Id = DecodeCanonicalDecimal(Params["PlaySessionId"]);
		if (!Id)
			return Command.Fail("MalformedRequest", "PlaySessionId is invalid");
		auto *Session = GetSession(Host, Id);
		if (!Session)
			return Command.Fail("StalePlaySession", "PlaySessionId is not the active owned session");
		// The caller already waits for Stop asynchronously. Bound this final
		// local commit and keep the sandbox/writer alive on an uncertain result.
		const auto Deadline = PersistenceClock::now() + PersistenceRuntime::MaximumDeadline;
		auto Save = Session->PrepareStop();
		while (Save == PersistenceStatus::Pending && PersistenceClock::now() < Deadline) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
			Save = Session->PrepareStop();
		}
		if (Save != PersistenceStatus::Ok)
			return Command.Fail("PlaySaveIncomplete", GetPersistenceStatusName(Save));
		Session->Stop();
		auto Diagnostics = Session->DrainDiagnostics();
		Host.LastPlaySessionId = Session->GetId();
		Host.LastPlaySessionState = PlaySessionState::Stopped;
		Host.ActivePlaySession.reset();
		Host.AdvanceViewportGeneration();
		Host.ViewportRenderer.reset();
		return Command.Reply({
			{"PlaySessionId", std::to_string(*Id)}, {"State", "Stopped"},
			{"ViewportGeneration", Host.ViewportGeneration},
			{"Diagnostics", EncodePlayDiagnostics(std::move(Diagnostics))},
		});
	}

	std::string EditorHost::PlayCommands::SessionState(EditorHost &Host, const CommandType &Command) {
		const auto &Params = Command.Params;
		if (!Params.empty())
			return Command.Fail("MalformedRequest", "GetPlaySessionState takes no parameters");
		const auto State = Host.ActivePlaySession ? Host.ActivePlaySession->GetState() : Host.LastPlaySessionState;
		const auto Id = Host.ActivePlaySession ? Host.ActivePlaySession->GetId() : Host.LastPlaySessionId;
		Json Result = {
			{"PlaySessionId", Id.Value == 0 ? Json(nullptr) : Json(std::to_string(Id.Value))},
			{"State", GetPlaySessionStateName(State)}, {"Active", Host.ActivePlaySession != nullptr},
		};
		if (const auto *App = Host.ActivePlaySession ? Host.ActivePlaySession->GetApplication() : nullptr) {
			Result["Application"] = {{"MenuVisible", App->IsMainMenuVisible()},
				{"WorldActive", App->Sessions.IsActive()}, {"GameplayPaused", App->Sessions.IsPaused()}};
		}
		return Command.Reply(std::move(Result));
	}

	std::string EditorHost::PlayCommands::Debug(EditorHost &Host, const CommandType &Command) {
		const auto &Params = Command.Params;
		if (!Command.Security.HasCapability(ScriptCapability::EditorCommands) ||
			!Command.Security.HasCapability(ScriptCapability::ReadDataModel))
			return Command.Fail("Unauthorized", "Debugger requires local owner access");
		const bool Resume = Command.Method == "ResumePlayRootDebug";
		if (!(Resume ? HasOnlyFields(Params, {"PlaySessionId", "PauseSerial", "Action"}) :
			HasOnlyFields(Params, {"PlaySessionId"})) || !Params.contains("PlaySessionId"))
			return Command.Fail("MalformedRequest", "Invalid debugger request");
		const auto Id = DecodeCanonicalDecimal(Params["PlaySessionId"]);
		auto *Session = GetSession(Host, Id);
		if (!Session)
			return Command.Fail("StalePlaySession", "Debugger requires the owned Play session");
		if (Resume) {
			const auto Serial = Params.contains("PauseSerial") ? JsonCodec::DecodeUnsigned32(Params["PauseSerial"]) : std::nullopt;
			const auto Action = Params.contains("Action") && Params["Action"].is_string()
				? Params["Action"].get<std::string>() : std::string{};
			if (!Serial || *Serial == 0 || (Action != "NextLine" && Action != "Continue"))
				return Command.Fail("MalformedRequest", "Debugger requires an exact pause and NextLine or Continue");
			if (!Session->ResumeRootDebug(*Serial, Action == "NextLine"))
				return Command.Fail("DebugPauseUnavailable", "Debugger pause is stale or its execution budget is spent");
		}
		return Command.Reply({
			{"PlaySessionId", std::to_string(*Id)}, {"DebugPause", EncodePlayRootDebugPause(*Session)},
		});
	}

	std::string EditorHost::PlayCommands::PollDiagnostics(EditorHost &Host, const CommandType &Command) {
		const auto &Params = Command.Params;
		if (!HasOnlyFields(Params, {"PlaySessionId"}) || !Params.contains("PlaySessionId"))
			return Command.Fail("MalformedRequest", "PollPlayDiagnostics requires PlaySessionId");
		const auto Id = DecodeCanonicalDecimal(Params["PlaySessionId"]);
		auto *Session = GetSession(Host, Id);
		if (!Session)
			return Command.Fail("StalePlaySession", "PlaySessionId is not active");
		return Command.Reply({
			{"PlaySessionId", std::to_string(*Id)},
			{"State", GetPlaySessionStateName(Session->GetState())},
			{"Diagnostics", EncodePlayDiagnostics(Session->DrainDiagnostics())},
		});
	}

	std::string EditorHost::PlayCommands::Streaming(EditorHost &Host, const CommandType &Command) {
		const auto &Params = Command.Params;
		const bool Configure = Command.Method == "ConfigureStreamingDiagnostics";
		if (!Command.Security.HasCapability(ScriptCapability::ReadDataModel) ||
			(Configure && !Command.Security.HasCapability(ScriptCapability::EditorCommands)))
			return Command.Fail("Unauthorized", "Streaming diagnostics require owner read access");
		if (!(Configure ? HasOnlyFields(Params, {"PlaySessionId", "Enabled"}) :
			HasOnlyFields(Params, {"PlaySessionId", "StartIndex", "MaximumUnits", "MaximumTimingSamples"})) ||
			!Params.contains("PlaySessionId"))
			return Command.Fail("MalformedRequest", "Streaming diagnostic fields are malformed");
		const auto Id = DecodeCanonicalDecimal(Params["PlaySessionId"]);
		auto *Session = GetSession(Host, Id);
		if (!Session)
			return Command.Fail("StalePlaySession", "Streaming diagnostics require the active owned Play session");
		if (Configure) {
			if (!Params.contains("Enabled") || !Params["Enabled"].is_boolean())
				return Command.Fail("MalformedRequest", "Enabled must be boolean");
			Session->SetStreamingDiagnosticsEnabled(Params["Enabled"].get<bool>());
		}
		const auto Size = [&](const char *Name, std::size_t Default, std::size_t Maximum) -> std::optional<std::size_t> {
			if (!Params.contains(Name)) return Default;
			if (!Params[Name].is_number_unsigned()) return std::nullopt;
			const auto Value = Params[Name].get<std::uint64_t>();
			return Value <= Maximum ? std::optional<std::size_t>(static_cast<std::size_t>(Value)) : std::nullopt;
		};
		const auto Start = Size("StartIndex", 0, MaximumPackageContentUnits);
		const auto Units = Size("MaximumUnits", 64, MaximumResidencyDiagnosticUnits);
		const auto Samples = Size("MaximumTimingSamples", 32, MaximumResidencyDiagnosticSamples);
		if (!Start || !Units || !Samples)
			return Command.Fail("MalformedRequest", "Streaming diagnostic query exceeds bounds");
		return Command.Reply({
			{"PlaySessionId", std::to_string(*Id)},
			{"Diagnostics", EncodeStreamingDiagnosticsSnapshot(Session->GetStreamingDiagnostics({*Start, *Units, *Samples}))}});
	}
}
