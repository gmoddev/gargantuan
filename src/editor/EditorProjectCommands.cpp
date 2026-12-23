// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorProjectCommands.hpp"

#include "editor/EditorAnimationCommands.hpp"
#include "editor/EditorHostSchedule.hpp"
#include "editor/EditorTerrainAuthoring.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/filesystem/Paths.hpp"
#include "gargantuan/reflection/PreRunRegistration.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "terrain/RenderStage.hpp"
#include "terrain/ScenePersistence.hpp"

#include <atomic>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <format>
#include <stdexcept>
#include <utility>

namespace gargantuan {
	using editor_detail::EncodeProjectState;
	using editor_detail::GetEditorTerrainMaterialBlending;
	using editor_detail::GetEditorTerrainPalette;
	using editor_detail::Json;
	using editor_detail::SuccessResponse;
	using JsonCodec::HasOnlyFields;

	namespace {
		std::optional<std::filesystem::path> ValidateProjectDestination(const Json &value) {
			if (!value.is_string()) return std::nullopt;
			const auto &encoded = value.get_ref<const std::string &>();
			if (encoded.empty() || encoded.size() > 32768 || encoded.find('\0') != std::string::npos ||
				encoded.find("://") != std::string::npos)
				return std::nullopt;
			const auto candidate = std::filesystem::u8path(encoded);
			if (!candidate.is_absolute() || candidate.filename().empty()) return std::nullopt;
			std::error_code error;
			auto normalized = std::filesystem::weakly_canonical(candidate, error);
			if (error || normalized.empty() || !normalized.is_absolute()) return std::nullopt;
			if (std::filesystem::exists(normalized, error) && !std::filesystem::is_directory(normalized, error))
				return std::nullopt;
			return normalized;
		}

		bool IsValidProjectName(std::string_view Name) {
			if (Name.empty() || Name.size() > 100 || !IsValidProtocolUtf8(Name) ||
				Name.find('\0') != std::string_view::npos)
				return false;
			bool HasVisibleCharacter = false;
			for (const auto Character : Name) {
				const auto Byte = static_cast<unsigned char>(Character);
				if (Byte < 0x20 || Byte == 0x7f) return false;
				if (Byte >= 0x80 || !std::isspace(Byte)) HasVisibleCharacter = true;
			}
			return HasVisibleCharacter;
		}

		std::filesystem::path CreateOwnedStagingDirectory(const std::filesystem::path &Destination) {
			static std::atomic_uint64_t Counter = 1;
			for (std::size_t Attempt = 0; Attempt < 32; ++Attempt) {
				const auto Candidate = Destination.parent_path() / std::format(
					".garg-creating-{}-{}",
					std::chrono::steady_clock::now().time_since_epoch().count(),
					Counter.fetch_add(1, std::memory_order_relaxed)
				);
				std::error_code Error;
				if (std::filesystem::create_directory(Candidate, Error)) return Candidate;
				if (Error && Error != std::errc::file_exists) throw std::filesystem::filesystem_error(
					"Could not create project staging directory", Candidate, Error
				);
			}
			throw std::runtime_error("Could not allocate a unique project staging directory");
		}

		// Own only the sibling directory we exclusively created. A successful
		// rename transfers it to the caller, even if later activation fails.
		class ProjectStaging final {
		  public:
			const std::filesystem::path Path;
			explicit ProjectStaging(const std::filesystem::path &Destination)
				: Path(CreateOwnedStagingDirectory(Destination)) {}
			ProjectStaging(const ProjectStaging &) = delete;
			ProjectStaging &operator=(const ProjectStaging &) = delete;

			~ProjectStaging() {
				if (!Owned) return;
				std::error_code Ignored;
				std::filesystem::remove_all(Path, Ignored);
			}

			void Publish(const std::filesystem::path &Destination) {
				std::filesystem::rename(Path, Destination);
				Owned = false;
			}

		  private:
			bool Owned = true;
		};
	}

	Json editor_detail::EncodeProjectState(
		const std::shared_ptr<DataModel> &world,
		std::uint64_t persistedRevision,
		const std::optional<Project> &project,
		std::uint64_t TeamAuthor
	) {
		if (!world || !project) return {
			{"AuthoritativeRevision", 0}, {"PersistedRevision", 0},
			{"Dirty", false}, {"CurrentDestination", nullptr},
			{"History", {{"CanUndo", false}, {"CanRedo", false}, {"UndoLabel", nullptr}, {"RedoLabel", nullptr}}}
		};
		const auto authoritativeRevision = world->GetAuthoritativeRevision();
		const auto History = world->Transactions.GetStatus();
		Json Result = {
			{"AuthoritativeRevision", authoritativeRevision},
			{"PersistedRevision", persistedRevision},
			{"Dirty", authoritativeRevision != persistedRevision},
			{"CurrentDestination", Paths::ToGenericUtf8(project->Root)},
			{"History", {
				{"CanUndo", History.CanUndo}, {"CanRedo", History.CanRedo},
				{"UndoLabel", History.UndoLabel ? Json(*History.UndoLabel) : Json(nullptr)},
				{"RedoLabel", History.RedoLabel ? Json(*History.RedoLabel) : Json(nullptr)},
				{"RetainedCount", History.RetainedCount}, {"SemanticBytes", History.SemanticBytes}
			}},
		};
		if (TeamAuthor != 0) {
			const auto *Undo = world->Transactions.GetUndoTransaction();
			const auto *Redo = world->Transactions.GetRedoTransaction();
			auto &Actions = Result["History"];
			if (!Undo || Undo->Author != TeamAuthor) {
				Actions["CanUndo"] = false;
				Actions["UndoLabel"] = nullptr;
			}
			if (!Redo || Redo->Author != TeamAuthor) {
				Actions["CanRedo"] = false;
				Actions["RedoLabel"] = nullptr;
			}
			Result["CurrentDestination"] = nullptr;
			Result["ProjectId"] = project->Identity.ToString();
			Result["SchemaGeneration"] = GetRuntimeSchemaLifecycle().GetActiveGeneration();
		}
		return Result;
	}

	EditorHost::ProjectCommands::StagedWorld::~StagedWorld() {
		if (!Value) return;
		try {
			ScopedChangeJournalSuppression Suppression;
			Value->Destroy();
		} catch (...) {
			// Preserve the original failure during rollback.
		}
	}

	Json EditorHost::ProjectCommands::ActiveState(
		const std::shared_ptr<DataModel> &Document, std::uint64_t SavedRevision,
		const std::optional<Project> &ProjectValue
	) const {
		auto State = EncodeProjectState(Document, SavedRevision, ProjectValue, TeamAuthor);
		if (TeamAuthor == 0 && Host.HasNodeDevelopmentPersistence())
			State["PlayNodeDevelopmentAvailable"] = Host.MatchesNodeDevelopmentProject(ProjectValue);
		return State;
	}

	Json EditorHost::ProjectCommands::CurrentState() const {
		return ActiveState(Host.World, Host.PersistedRevision, Host.CurrentProject);
	}

	std::optional<std::string> EditorHost::ProjectCommands::TryLifecycle() const {
		const auto Method = Command.Method;
		if (Method == "OpenProject") return Open();
		if (Method == "CreateProject") return Create();
		if (Method == "SaveProject" || Method == "SaveProjectAs") return Save();
		if (Method == "GetPreRunSource" || Method == "SetPreRunSource" || Method == "ValidatePreRun")
			return PreRun();
		if (Method != "GetProjectState") return std::nullopt;
		if (!Params.empty()) return Command.Fail("MalformedRequest", "GetProjectState takes no parameters");
		if (!Host.World || !Host.CurrentProject) return Command.Fail("NoProjectLoaded", "No project is loaded");
		return Command.Reply(CurrentState());
	}

	// Only full project replacement retires the filesystem and presentation
	// configuration. Opening a GAS place keeps the current project bindings.
	void EditorHost::ProjectCommands::RetireProject() const {
		Host.ResetEditorViewportDocument();
		if (Host.World) {
			(void)Host.World->Transactions.TerminateOwner(*Host.World, TransactionOwner);
			Host.World->Destroy();
		}
		Host.ActiveAnimationPreview.reset();
		Host.World.reset();
		Host.Filesystem.reset();
		Host.CurrentProject.reset();
		Host.PersistedRevision = 0;
		Host.ViewportCamera.reset();
		Host.LastViewportPublication.reset();
		Host.ViewportProjection.Clear();
		Host.ViewportPublisher->RequestFullResync();
		Host.ResetAuthoringCursors();
		Host.ViewportWidth = 0;
		Host.ViewportHeight = 0;
		Host.Schedule->StopViewport();
		Host.AdvanceViewportGeneration();
	}

	std::string EditorHost::ProjectCommands::Open() const {
		if (!HasOnlyFields(Params, {"Root"}) || !Params.contains("Root") ||
			!Params["Root"].is_string())
			return Command.Fail("MalformedRequest", "OpenProject requires a bounded Root");

		const auto &EncodedRoot = Params["Root"].get_ref<const std::string &>();
		if (EncodedRoot.empty() || EncodedRoot.size() > 32768 || EncodedRoot.find('\0') != std::string::npos)
			return Command.Fail("MalformedRequest", "OpenProject requires a bounded Root");
		const auto Root = std::filesystem::weakly_canonical(std::filesystem::u8path(EncodedRoot));
		if (!std::filesystem::is_directory(Root))
			return Command.Fail("ProjectNotFound", "Project root is not a directory");

		auto CandidateFilesystem = std::make_unique<DiskFilesystem>(Root);
		std::optional<Project> CandidateProject = Project::fromExisting(CandidateFilesystem.get());
		const auto CandidatePreRun = ReadProjectPreRunSource(Root);
		const bool MatchingSchema = Host.World && CandidatePreRun == Host.ActivePreRunSource &&
			Host.ActivePreRunSchemaGeneration == GetRuntimeSchemaLifecycle().GetActiveGeneration();
		auto Prepared = CandidateProject->PrepareGameLoad();
		terrain::TerrainRenderPreview Preview;
		if (const auto *Field = Prepared.GetTerrain()) {
			auto Ready = terrain::TerrainRenderPreview::Prepare(*Field);
			if (!Ready && Ready.error() == terrain::EditStatus::ReopenCapacityExceeded)
				return Command.Fail("TerrainReopenCapacityExceeded",
					"Editable terrain supports up to 512 stored pages and 1024 contour candidates.");
			if (!Ready)
				return Command.Fail("TerrainPreviewUnavailable",
					"The project exceeds the edit viewport terrain budget or could not be prepared.");
			Preview = std::move(*Ready);
		}
		StagedWorld CandidateWorld;
		std::string Response;
		ObjectId TerrainOwner;
		const auto LoadDocument = [&] {
			ScopedChangeJournalSuppression Suppression;
			CandidateWorld.Value = CandidateProject->DeserializeGame(std::move(Prepared));
			auto &Document = CandidateWorld.Value;
			Document->InitializeLoadedProjectRevision();
			const auto Space = std::dynamic_pointer_cast<Workspace>(Document->GetService("Workspace"));
			if (!Space || !Space->GetTerrain()) {
				Response = Command.Fail("InvalidProject", "Project has no valid Workspace");
				return false;
			}
			TerrainOwner = Space->GetTerrain()->GetObjectId();
			auto Palette = GetEditorTerrainPalette(Document);
			const bool CaptureMaterials = GetEditorTerrainMaterialBlending(*Space);
			if (Palette || CaptureMaterials) {
				// Preserve the early tint/capacity preflight above, but never
				// retain both candidate mesh payloads during replacement.
				Preview = {};
				auto Ready = terrain::TerrainRenderPreview::Prepare(Space->GetTerrain()->GetField(), std::move(Palette), CaptureMaterials);
				if (!Ready) {
					Response = Command.Fail("TerrainPreviewUnavailable",
						"The project material preview exceeds the edit viewport terrain budget or could not be prepared.");
					return false;
				}
				Preview = std::move(*Ready);
			}
			auto Encoded = JsonCodec::Encode(SuccessResponse(Command.RequestId, {
				{"Root", JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Document->GetObjectId()))},
				{"ProjectState", ActiveState(Document, Document->GetAuthoritativeRevision(), CandidateProject)},
			}), "EditorHost OpenProject response");
			if (!Encoded || Encoded->size() > EditorHostMaximumResponseBytes) {
				Response = Command.Fail("ResponseTooLarge",
					"EditorHost response exceeded its byte limit");
				return false;
			}
			Response = std::move(*Encoded);
			return true;
		};

		if (MatchingSchema && !LoadDocument()) return Response;

		RetireProject();
		if (!MatchingSchema) {
			Host.ActivePreRunSource = BootstrapProjectRuntimeSchema(Root);
			Host.ActivePreRunSchemaGeneration = GetRuntimeSchemaLifecycle().GetActiveGeneration();
			if (!LoadDocument()) return Response;
		}
		Host.Filesystem = std::move(CandidateFilesystem);
		Host.CurrentProject = std::move(CandidateProject);
		Host.World = std::move(CandidateWorld.Value);
		Host.World->Filesystem = Host.Filesystem.get();
		Host.DefaultViewportTerrain = std::move(Preview).Bind(TerrainOwner);
		Host.ViewportPublisher->SetTerrainRenderState(Host.DefaultViewportTerrain);
		Host.PersistedRevision = Host.World->GetAuthoritativeRevision();
		Host.ViewportCamera = RenderCameraInput{};
		return Response;
	}

	std::string EditorHost::ProjectCommands::Create() const {
		if (!Command.Security.HasCapability(ScriptCapability::EditorCommands))
			return Command.Fail("Unauthorized", "Project creation requires EditorCommands");
		if (!HasOnlyFields(Params, {"Destination", "Name", "TerrainSampleSpacing"}) ||
			!Params.contains("Destination") || !Params.contains("Name") ||
			!Params["Name"].is_string())
			return Command.Fail("MalformedRequest", "CreateProject requires Destination and Name");
		terrain::GridSpec Grid;
		if (Params.contains("TerrainSampleSpacing")) {
			const auto &Value = Params["TerrainSampleSpacing"];
			const auto Spacing = Value.is_number() ? Value.get<double>() : 0.0;
			if (Spacing != 0.5 && Spacing != 1.0 && Spacing != 2.0)
				return Command.Fail("InvalidTerrainSpacing", "Terrain sample spacing must be 0.5, 1 or 2 world units");
			Grid.SpacingShift = Spacing == 0.5 ? -1 : (Spacing == 2.0 ? 1 : 0);
		}
		const auto &Name = Params["Name"].get_ref<const std::string &>();
		if (!IsValidProjectName(Name))
			return Command.Fail("InvalidProjectName", "Project Name must be valid visible UTF-8 within 100 bytes");
		auto Destination = ValidateProjectDestination(Params["Destination"]);
		if (!Destination)
			return Command.Fail("InvalidDestination", "Project destination is not a normalized absolute local directory path");
		std::error_code FilesystemError;
		if (std::filesystem::exists(*Destination, FilesystemError)) {
			const auto ProjectConfiguration = *Destination / ".gargantuan";
			const bool ExistingProject =
				std::filesystem::is_regular_file(ProjectConfiguration / "project.instance.json", FilesystemError) ||
				std::filesystem::is_regular_file(ProjectConfiguration / "project.instance.bin", FilesystemError);
			return Command.Fail(ExistingProject ? "ExistingProject" : "DestinationExists",
				"New Project requires a destination that does not already exist");
		}
		if (FilesystemError || !std::filesystem::is_directory(Destination->parent_path(), FilesystemError))
			return Command.Fail("InvalidDestination", "Project destination parent is not an accessible directory");
		if (Host.World && Host.World->Transactions.GetOpenCount() != 0)
			return Command.Fail("TransactionOpen", "Commit the open authoring transaction before creating a project");

		try {
			ProjectStaging Staging(*Destination);
			auto StagingFilesystem = std::make_unique<DiskFilesystem>(Staging.Path);
			auto StagingProject = Project::forDestination(
				StagingFilesystem.get(), InstanceSerialization::InstanceFormat::Json
			);
			StagedWorld Temporary;
			auto &NewWorld = Temporary.Value;
			NewWorld = std::make_shared<DataModel>();
			NewWorld->SetName(Name);
			const auto Space = std::dynamic_pointer_cast<Workspace>(NewWorld->GetService("Workspace"));
			if (!Space)
				throw std::runtime_error("The canonical new project could not create Workspace");
			if (Grid != terrain::GridSpec{})
				Space->RestoreTerrainField(std::make_unique<terrain::Field>(Grid));
			NewWorld->MarkPersistenceSubtreeArchivable();
			NewWorld->Root = Staging.Path;
			NewWorld->Filesystem = StagingFilesystem.get();
			NewWorld->InitializeLoadedProjectRevision();
			auto Snapshot = StagingProject.CaptureGame(NewWorld, NewWorld->GetAuthoritativeRevision());
			StagingProject.PersistGameAtomically(Snapshot, Host.PersistenceCheckpointForTesting);
			NewWorld->Destroy();
			NewWorld.reset();
			Staging.Publish(*Destination);
		} catch (const std::filesystem::filesystem_error &) {
			return Command.Fail("FilesystemFailure", "The new project could not be established atomically");
		} catch (const std::exception &) {
			return Command.Fail("PersistenceFailure", "The new project could not be serialized and persisted");
		}

		try {
			RetireProject();
			Host.ActivePreRunSource = BootstrapProjectRuntimeSchema(*Destination);
			Host.ActivePreRunSchemaGeneration = GetRuntimeSchemaLifecycle().GetActiveGeneration();
			auto NewFilesystem = std::make_unique<DiskFilesystem>(*Destination);
			auto NewProject = Project::fromExisting(NewFilesystem.get());
			auto LoadedWorld = NewProject.DeserializeGame();
			LoadedWorld->InitializeLoadedProjectRevision();
			Host.Filesystem = std::move(NewFilesystem);
			Host.CurrentProject = std::move(NewProject);
			Host.World = std::move(LoadedWorld);
			Host.World->Filesystem = Host.Filesystem.get();
			Host.PersistedRevision = Host.World->GetAuthoritativeRevision();
			if (!std::dynamic_pointer_cast<Workspace>(Host.World->GetService("Workspace")))
				throw std::runtime_error("New project has no valid Workspace");
			Host.ViewportCamera = RenderCameraInput{};
		} catch (const std::exception &) {
			Host.ResetViewportSpatial();
			if (Host.World) {
				try { Host.World->Destroy(); }
				catch (...) {}
			}
			Host.World.reset();
			Host.Filesystem.reset();
			Host.CurrentProject.reset();
			Host.PersistedRevision = 0;
			Host.ViewportCamera.reset();
			Host.ResetAuthoringCursors();
			return Command.Fail("ProjectActivationFailure", "The persisted new project could not be activated");
		}
		return Command.Reply({
			{"Root", JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Host.World->GetObjectId()))},
			{"ProjectState", CurrentState()},
		});
	}

	std::string EditorHost::ProjectCommands::Save() const {
		if (!Command.Security.HasCapability(ScriptCapability::EditorCommands))
			return Command.Fail("Unauthorized", "Project persistence requires EditorCommands");
		if (!Host.World || !Host.CurrentProject || !Host.Filesystem)
			return Command.Fail("NoProjectLoaded", "No project is loaded");
		if (Host.World->Transactions.GetOpenCount() != 0)
			return Command.Fail("TransactionOpen", "Commit the open authoring transaction before saving");
		const bool SaveAs = Command.Method == "SaveProjectAs";
		if ((!SaveAs && !HasOnlyFields(Params, {"ExpectedRevision"})) ||
			(SaveAs && (!HasOnlyFields(Params, {"Destination", "ExpectedRevision"}) ||
				!Params.contains("Destination"))))
			return Command.Fail("MalformedRequest", "Project persistence parameters are invalid");
		if (Command.ConflictsWith(*Host.World))
			return Command.Fail("Conflict", "The authoritative project revision changed before persistence");

		std::unique_ptr<DiskFilesystem> DestinationFilesystem;
		std::optional<Project> DestinationProject;
		if (SaveAs) {
			auto Destination = ValidateProjectDestination(Params["Destination"]);
			if (!Destination)
				return Command.Fail("InvalidDestination", "Save As destination is not a valid local project directory");
			DestinationFilesystem = std::make_unique<DiskFilesystem>(*Destination);
			DestinationProject.emplace(Project::forDestination(
				DestinationFilesystem.get(), Host.CurrentProject->InstanceFileFormat
			));
			DestinationProject->Identity = Host.CurrentProject->Identity;
		}
		auto &DestinationValue = SaveAs ? *DestinationProject : *Host.CurrentProject;
		Project::PersistenceSnapshot Snapshot;
		try {
			Snapshot = DestinationValue.CaptureGame(Host.World, Host.World->GetAuthoritativeRevision(), !SaveAs);
		} catch (const std::exception &) {
			return Command.Fail("SerializationFailure", "The authoritative project could not be serialized");
		}
		try {
			const bool CopyProject = SaveAs && DestinationValue.Root != Host.CurrentProject->Root;
			const auto PreRun = CopyProject ? ReadProjectPreRunSource(Host.CurrentProject->Root) : std::nullopt;
			const auto Persist = [&](const Project &Candidate) {
				Candidate.ValidatePersistenceDestination();
				if (CopyProject) {
					const auto ExistingPreRun = ReadProjectPreRunSource(Candidate.Root);
					if (ExistingPreRun != PreRun) {
						// An already saved scene must keep the schema with which it was written.
						if (!PreRun || std::filesystem::exists(Candidate.InstanceFilePath) ||
							!Candidate.ReplacePreRunSource(ExistingPreRun, *PreRun))
							throw PreRunSourceConflict("PreRun destination conflicts with the project being saved");
					}
				}
				Candidate.PersistGameAtomically(Snapshot, Host.PersistenceCheckpointForTesting);
			};
			if (CopyProject && !std::filesystem::exists(DestinationValue.Root)) {
				// Publish a new destination only after the complete project closure is present.
				std::filesystem::create_directories(DestinationValue.Root.parent_path());
				ProjectStaging Staging(DestinationValue.Root);
				DiskFilesystem StagingFilesystem(Staging.Path);
				auto Candidate = Project::forDestination(&StagingFilesystem, DestinationValue.InstanceFileFormat);
				Candidate.Identity = DestinationValue.Identity;
				Persist(Candidate);
				if (std::filesystem::exists(DestinationValue.Root))
					throw std::runtime_error("Save As destination appeared during persistence");
				Staging.Publish(DestinationValue.Root);
			} else {
				Persist(DestinationValue);
			}
			Host.PersistedRevision = Snapshot.Revision;
			if (SaveAs) {
				Host.Filesystem = std::move(DestinationFilesystem);
				Host.CurrentProject = std::move(DestinationProject);
				Host.World->Root = Host.CurrentProject->Root;
				Host.World->Filesystem = Host.Filesystem.get();
			}
			return Command.Reply(CurrentState());
		} catch (const std::filesystem::filesystem_error &) {
			return Command.Fail("FilesystemFailure", "The project destination could not be written atomically");
		} catch (const std::exception &) {
			return Command.Fail("PersistenceFailure", "The project could not be persisted atomically");
		}
	}
}
