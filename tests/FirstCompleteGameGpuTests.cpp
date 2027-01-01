#include "gargantuan/Engine.hpp"
#include "gargantuan/assets/AssetTypes.hpp"
#include "gargantuan/classes/Attachment.hpp"
#include "gargantuan/classes/Animator.hpp"
#include "gargantuan/classes/KinematicCharacter.hpp"
#include "gargantuan/classes/MeshPart.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/packaging/PackageBuilder.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "gargantuan/render/PlayerGraphicsOverlay.hpp"
#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <SDL3/SDL.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/ext/matrix_clip_space.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <limits>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace gargantuan {
	struct SDLRendererTestAccess {
		static bool HasCurrentGpuPose(const SDLRenderer &Renderer, ObjectId Object, RenderPublicationId Publication, std::uint64_t Revision) {
			return Renderer.HasCurrentGpuPoseForTesting(Object, Publication, Revision);
		}
	};
}

namespace {
	using namespace gargantuan;

	PlayerGraphicsSettings ComposedSettings() {
		PlayerGraphicsSettings Value;
		Value.RenderQuality = "High"; Value.ShadowQuality = "High";
		Value.BloomQuality = Value.AmbientOcclusionQuality = Value.AtmosphereQuality = Value.ContactShadowQuality = "High";
		Value.ReflectionQuality = Value.AutoExposure = "Authored";
		Value.SurfaceVariation = "Off"; Value.FoliageFiltering = Value.Fog = "Authored";
		Value.RenderDistance = 0; Value.Antialiasing = "TAA";
		return Value;
	}

	struct SDLGuard {
		SDLGuard() {
			if (!SDL_Init(SDL_INIT_VIDEO))
				throw std::runtime_error(std::string("Failed to initialize SDL video: ") + SDL_GetError());
		}
		~SDLGuard() { SDL_Quit(); }
	};

	class TestWorkspace final {
	  public:
		TestWorkspace() {
			const auto Suffix = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
			Root = std::filesystem::temp_directory_path() / ("gargantuan-first-complete-game-gpu-" + Suffix);
			std::filesystem::create_directory(Root);
			ProjectRoot = Root / "Project";
			PackageRoot = Root / "Package";
			std::filesystem::copy(std::filesystem::path(GARGANTUAN_FIRST_COMPLETE_GAME_ROOT), ProjectRoot,
				std::filesystem::copy_options::recursive);
		}

		~TestWorkspace() {
			std::error_code Ignored;
			std::filesystem::remove_all(Root, Ignored);
		}

		std::filesystem::path Root;
		std::filesystem::path ProjectRoot;
		std::filesystem::path PackageRoot;
	};

	void Require(bool Condition, std::string_view Message) {
		if (!Condition) throw std::runtime_error(std::string(Message));
	}

	bool Near(const glm::mat4 &Left, const glm::mat4 &Right, float Epsilon = 2e-3f) {
		for (std::size_t Column = 0; Column < 4; ++Column)
			for (std::size_t Row = 0; Row < 4; ++Row)
				if (std::abs(Left[Column][Row] - Right[Column][Row]) > Epsilon) return false;
		return true;
	}

	bool Near(const glm::vec3 &Left, const glm::vec3 &Right, float Epsilon = 2e-3f) {
		return glm::length(Left - Right) <= Epsilon;
	}

	glm::mat4 FrameMatrix(const CFrame &Frame) {
		auto Matrix = glm::mat4(Frame.Rotation);
		Matrix[3] = glm::vec4(Frame.Position, 1.0f);
		return Matrix;
	}

	const RenderAnimationPoseUpdate *FindPose(const RenderPublication &Publication, ObjectId Object) {
		const auto Found = std::ranges::find_if(Publication.AnimationPoseUpdates,
			[&](const auto &Pose) { return Pose.Object == Object; });
		return Found == Publication.AnimationPoseUpdates.end() ? nullptr : &*Found;
	}

	bool HasPackageError(const std::vector<PackageDiagnostic> &Diagnostics) {
		return std::ranges::any_of(Diagnostics, [](const auto &Diagnostic) {
			return Diagnostic.Severity == PackageDiagnosticSeverity::Error;
		});
	}

	class InspectingRenderer final : public BaseRenderer {
	  public:
		explicit InspectingRenderer(const Vector2 &ViewportSize, bool UseComposed = false)
			: Backend(ViewportSize,
				SDLRendererOptions{.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false,
					.VisibilityMode = UseComposed ? RenderVisibilityMode::Indexed : RenderVisibilityMode::Linear,
					.EnableInstancing = UseComposed, .UseContiguousInstancing = UseComposed,
					.EnableShadowVisibilityIndex = UseComposed}), Composed(UseComposed) {
			if (Composed) Backend.SetPlayerGraphicsSettings(ComposedSettings());
		}

		void Draw(RenderPublicationPtr Publication) override {
			if (Composed) {
				auto Effective = std::make_shared<RenderPublication>(*Publication);
				Effective->EnvironmentChanged |= Overlay.Apply(Effective->Frame, ComposedSettings());
				Publication = std::move(Effective);
			}
			LastPublication = Publication;
			const auto Before = Backend.GetSubmittedFrames();
			Backend.Draw(Publication);
			if (Composed) Require(Backend.GetSubmittedFrames() == Before + 1, "composed game frame did not complete a native submission");
			SubmittedPublication = Publication->Id;
		}
		void Resize(int Width, int Height) override { Backend.Resize(Width, Height); }
		void Destroy() override { Backend.Destroy(); }
		[[nodiscard]] RendererCapabilities GetCapabilities() const override { return Backend.GetCapabilities(); }
		[[nodiscard]] std::pair<std::uint32_t, std::uint32_t> GetViewportSize() const override {
			return Backend.GetViewportSize();
		}
		[[nodiscard]] SDLRendererMetrics GetMetrics() const { return Backend.GetMetrics(); }
		[[nodiscard]] RenderPreparedTextureInventory GetTextureInventory() const { return Backend.GetTextureInventory(); }
		[[nodiscard]] std::string GetDriverName() const { return Backend.GetDriverName(); }
		[[nodiscard]] RenderPublicationPtr TakePublication() { return std::move(LastPublication); }
		[[nodiscard]] RenderAnimationVisibilityFeedback GetAnimationVisibilityFeedback() const override {
			return Composed ? Backend.GetAnimationVisibilityFeedback() : RenderAnimationVisibilityFeedback{};
		}
		[[nodiscard]] bool HasCurrentGpuPose(ObjectId Object, std::uint64_t Revision) const {
			return SDLRendererTestAccess::HasCurrentGpuPose(Backend, Object, SubmittedPublication, Revision);
		}
		[[nodiscard]] std::string GetEffectiveAntialiasing() const { return Backend.GetEffectivePlayerAntialiasing(); }
		[[nodiscard]] RenderPublicationId GetSubmittedPublication() const { return SubmittedPublication; }

	  private:
		SDLRenderer Backend;
		RenderPublicationPtr LastPublication;
		PlayerGraphicsOverlay Overlay;
		bool Composed = false;
		RenderPublicationId SubmittedPublication = 0;
	};

	RenderPublicationPtr StepAndTake(Engine &RuntimeEngine, InspectingRenderer &Renderer) {
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
		RuntimeEngine.Step();
		auto Publication = Renderer.TakePublication();
		Require(Publication != nullptr, "packaged Engine did not publish a render frame");
		return Publication;
	}

	AnimationPoseSnapshot CheckCharacterPose(Engine &RuntimeEngine, const InspectingRenderer &Renderer,
		ObjectId Object, std::uint64_t &Latest, std::size_t &Updates, const RenderPublication *Publication,
		std::ofstream &Evidence, std::string_view Phase) {
		const auto Current = RuntimeEngine.Animation->GetPose(Object);
		Require(Current && Current->PoseRevision && Current->SkinPalette && !Current->SkinPalette->empty() &&
			Current->PoseRevision >= Latest && Renderer.HasCurrentGpuPose(Object, Current->PoseRevision),
			"actual Character RootPart has no matching current native GPU palette");
		if (Publication) if (const auto *Pose = FindPose(*Publication, Object)) {
			Require(Pose->Mode == RenderAnimationSkinningMode::GpuPalette && Pose->SourceMesh.IsValid() &&
				!Pose->PosedMesh.IsValid() && Pose->Palette.Entries == Current->SkinPalette &&
				Pose->Palette.Skeleton.Bytes == Current->SkeletonCompatibilityId.Bytes &&
				Pose->PoseRevision == Current->PoseRevision &&
				(Pose->PoseRevision > Latest || (Publication->FullResync && Pose->PoseRevision == Latest)),
				"Character-specific neutral/native/semantic pose identities diverged or regressed");
			if (Pose->PoseRevision > Latest) ++Updates;
		}
		Latest = Current->PoseRevision;
		const auto M = Renderer.GetMetrics();
		const auto *Neutral = Publication ? FindPose(*Publication, Object) : nullptr;
		Evidence << Phase << ',' << Renderer.GetSubmittedPublication() << ',' << M.FramesSubmitted << ','
			<< Object.Slot << ',' << Object.Generation << ',' << Latest << ',' << Current->SkinPalette->size() << ',';
		constexpr char Digits[] = "0123456789abcdef";
		for (const auto Byte : Current->SkeletonCompatibilityId.Bytes) Evidence << Digits[Byte >> 4] << Digits[Byte & 15];
		Evidence << ',' << (Neutral ? Neutral->SourceMesh.Slot : 0) << ',' << (Neutral ? Neutral->SourceMesh.Generation : 0)
			<< ',' << (Neutral ? static_cast<unsigned>(Neutral->SourceMesh.Domain) : 0) << ',' << bool(Neutral)
			<< ",1," << M.TemporalPasses << ',' << M.TemporalSubmittedSequence << ',' << M.TemporalHistoryBytes
			<< ',' << M.CpuSkinnedVertexUploads << '\n';
		return *Current;
	}

	void WriteCapture(const std::filesystem::path &Path, const EditorViewportFrame &Image) {
		std::ofstream File(Path, std::ios::binary);
		Require(bool(File), "could not create composed Character diagnostic image");
		File << "P6\n" << Image.Width << ' ' << Image.Height << "\n255\n";
		File.write(reinterpret_cast<const char *>(Image.RgbPixels.data()), static_cast<std::streamsize>(Image.RgbPixels.size()));
		Require(bool(File), "could not finish composed Character diagnostic image");
	}

	void CaptureCharacterPair(const std::filesystem::path &Output, const std::array<RenderPublicationPtr, 2> &Sources,
		const std::array<ObjectId, 2> &Roots) {
		glm::vec3 Minimum(std::numeric_limits<float>::max()), Maximum(std::numeric_limits<float>::lowest());
		for (const auto &Source : Sources) {
			Require(Source && Source->FullResync && Source->BaseId == 0, "diagnostic capture requires complete current Engine publications");
			for (const auto Root : Roots) {
				const auto Object = std::ranges::find(Source->Creates, Root, [](const auto &Value) { return Value.Item.Object; });
				const auto *Pose = FindPose(*Source, Root);
				Require(Object != Source->Creates.end() && Object->Mesh && Pose && Pose->Palette.Entries,
					"complete Character diagnostic omitted actual RootPart geometry or palette");
				const auto Mesh = std::ranges::find(Source->MeshCreates, *Object->Mesh, &RenderMeshCreate::Mesh);
				Require(Mesh != Source->MeshCreates.end() && Mesh->SkinInfluences && Mesh->Vertices && Mesh->Indices,
					"Character diagnostic would seed a fresh renderer with incomplete skinned source");
				for (unsigned Corner = 0; Corner < 8; ++Corner) {
					const auto P = glm::vec3(Object->Item.ModelMatrix * glm::vec4(
						(Corner & 1) ? Mesh->Bounds.Maximum.x : Mesh->Bounds.Minimum.x,
						(Corner & 2) ? Mesh->Bounds.Maximum.y : Mesh->Bounds.Minimum.y,
						(Corner & 4) ? Mesh->Bounds.Maximum.z : Mesh->Bounds.Minimum.z, 1));
					Minimum = glm::min(Minimum, P); Maximum = glm::max(Maximum, P);
				}
			}
		}
		// One diagnostic lens covers both actual poses; no gameplay camera/object mutation.
		const auto Center = (Minimum + Maximum) * .5f;
		const auto Radius = std::max(1.5f, glm::length(Maximum - Minimum) * .5f + 1.f);
		RenderCameraSnapshot Camera;
		Camera.VerticalFieldOfView = 45; Camera.NearPlane = .1f;
		const auto Distance = Radius / std::tan(glm::radians(22.5f)) + Radius;
		Camera.Position = Center + glm::normalize(glm::vec3(.35f, .3f, 1)) * Distance;
		Camera.LookDirection = glm::normalize(Center - Camera.Position);
		Camera.RightDirection = glm::normalize(glm::cross(Camera.LookDirection, glm::vec3(0, 1, 0)));
		Camera.UpDirection = glm::cross(Camera.RightDirection, Camera.LookDirection);
		Camera.FarPlane = std::max(100.f, Distance * 10.f);
		Camera.ViewMatrix = glm::lookAtRH(Camera.Position, Center, Camera.UpDirection);
		Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(45.f), 320.f / 200.f, Camera.NearPlane, Camera.FarPlane);
		Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
		EditorViewportRenderer CaptureView(320, 200);
		auto Quality = ComposedSettings(); Quality.AutoExposure = "Off";
		CaptureView.SetGraphicsQuality(Quality);
		RenderPublicationId Sequence = 0;
		std::ofstream Receipt(Output / "diagnostic-captures.txt");
		Receipt << "Scope=Existing EditorViewport native capture of complete actual Engine snapshots; diagnostic lens, fixed manual exposure.\n"
			<< "NotRuntimeFramebuffer=true\nNotContinuousMotionOrDisplayLatency=true\nAutoExposureOverride=Off\n"
			<< "CameraPosition=" << Camera.Position.x << ',' << Camera.Position.y << ',' << Camera.Position.z << '\n'
			<< "CameraTarget=" << Center.x << ',' << Center.y << ',' << Center.z << '\n'
			<< "Fov=45\nWidth=320\nHeight=200\n";
		for (std::size_t Index = 0; Index < Sources.size(); ++Index) {
			auto Full = std::make_shared<RenderPublication>(*Sources[Index]);
			Full->Id = ++Sequence; Full->BaseId = 0; Full->FullResync = true;
			Full->Frame.Camera = Camera; Full->Frame.ViewportWidth = 320; Full->Frame.ViewportHeight = 200;
			Full->Frame.Environment.ExposureMultiplier = Sources[0]->Frame.Environment.ExposureMultiplier;
			auto Image = CaptureView.Capture(Full);
			// Repeated immutable state only: these eight holds are not Engine/game frames.
			for (unsigned Hold = 0; Hold < 8; ++Hold) {
				auto Delta = std::make_shared<RenderPublication>();
				Delta->Id = ++Sequence; Delta->BaseId = Sequence - 1; Delta->Frame = Full->Frame;
				Image = CaptureView.Capture(Delta);
			}
			Require(CaptureView.GetEffectiveAntialiasing() == "TAA" && CaptureView.GetVisualDiagnostics().TemporalPasses > 0,
				"diagnostic Character capture did not execute requested native TAA");
			WriteCapture(Output / (Index ? "02-Character-Pulse-End-Diagnostic.ppm" : "01-Character-Pulse-Start-Diagnostic.ppm"), Image);
			Receipt << "Pose" << Index << "SourcePublication=" << Sources[Index]->Id << " RepeatedStaticHolds=8 ManualExposure="
				<< Full->Frame.Environment.ExposureMultiplier << '\n';
			for (const auto Root : Roots) {
				const auto *Pose = FindPose(*Full, Root);
				const auto Object = std::ranges::find(Full->Creates, Root, [](const auto &Value) { return Value.Item.Object; });
				Receipt << "Root=" << Root.Slot << ':' << Root.Generation << " PoseRevision=" << Pose->PoseRevision
					<< " SourceMesh=" << Pose->SourceMesh.Slot << ':' << Pose->SourceMesh.Generation << ':'
					<< static_cast<unsigned>(Pose->SourceMesh.Domain) << " Model=";
				for (unsigned Column = 0; Column < 4; ++Column) for (unsigned Row = 0; Row < 4; ++Row)
					Receipt << Object->Item.ModelMatrix[Column][Row] << ',';
				Receipt << '\n';
			}
		}
		Require(bool(Receipt), "could not write diagnostic Character capture receipt");
	}
}

int main(int ArgumentCount, char **Arguments) {
	try {
		const bool Composed = ArgumentCount == 3 && std::string_view(Arguments[1]) == "--composed";
		Require(ArgumentCount == 1 || Composed, "Use --composed <fresh evidence directory> or no arguments");
		std::filesystem::path EvidenceDirectory;
		std::ofstream PoseEvidence;
		if (Composed) {
			EvidenceDirectory = std::filesystem::absolute(Arguments[2]);
			std::filesystem::create_directories(EvidenceDirectory);
			PoseEvidence.open(EvidenceDirectory / "character-poses.csv");
			Require(bool(PoseEvidence), "could not create Character pose evidence receipt");
			PoseEvidence << "phase,publication,completed_frames,root_slot,root_generation,pose_revision,palette_entries,skeleton_compatibility,source_mesh_slot,source_mesh_generation,source_domain,neutral_update_present,native_current,temporal_passes,temporal_sequence,history_bytes,cpu_vertex_uploads\n";
			std::ofstream Configuration(EvidenceDirectory / "requested-configuration.txt");
			Configuration << "Scope=Fixture requested configuration; not an adopted profile or new settings authority.\n"
				<< "RenderQuality=High\nShadowQuality=High\nBloomQuality=High\nAmbientOcclusionQuality=High\nAtmosphereQuality=High\nContactShadowQuality=High\n"
				<< "ReflectionQuality=Authored\nAutoExposure=Authored\nSurfaceVariation=Off\nFoliageFiltering=Authored\nFog=Authored\nRenderDistance=0\n"
				<< "Antialiasing=TAA (separate composed fixture override)\nVisibility=Indexed\nInstancing=true\nContiguousInstancing=true\nShadowVisibilityIndex=true\n"
				<< "PreparedOrLodBenefitClaimed=false\nBeaconLunge=RootTranslationExtractedToCharacter\nBeaconPulsePostAssertions=LocalTipRotationScale\n";
			Require(bool(Configuration), "could not write composed fixture request configuration");
		}
		const SDLGuard SDL;
		TestWorkspace WorkspaceRoot;
		BootstrapProjectRuntimeSchema(WorkspaceRoot.ProjectRoot);
		DiskFilesystem Filesystem(WorkspaceRoot.ProjectRoot);
		auto ProjectValue = Project::fromExisting(&Filesystem);
		auto AuthoringWorld = ProjectValue.DeserializeGame();
		AuthoringWorld->InitializeLoadedProjectRevision();
		AuthoringWorld->Root = WorkspaceRoot.ProjectRoot;
		AuthoringWorld->Filesystem = &Filesystem;
		const auto Revision = AuthoringWorld->GetAuthoritativeRevision();
		auto Payload = PackageBuilder::Capture(ProjectValue, AuthoringWorld, Revision, Revision);
		auto Build = PackageBuilder::Build({
			.Payload = Payload,
			.RuntimeDistributionRoot = std::filesystem::path(GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT),
			.OutputDirectory = WorkspaceRoot.PackageRoot,
			.Configuration = PackageConfiguration::Release,
			.ReleaseMode = PackageReleaseMode::Source,
		});
		if (!Build.Ok || HasPackageError(Build.Diagnostics))
			for (const auto &Diagnostic : Build.Diagnostics)
				std::cerr << "[Game:FirstCompleteGameGpu] Package " << Diagnostic.Code << ": " << Diagnostic.Message << " [" << Diagnostic.Item << "]\n";
		Require(Build.Ok && !HasPackageError(Build.Diagnostics),
			"FirstCompleteGame Release package did not build for the GPU proof");
		Require(!HasPackageError(PackageBuilder::Validate(WorkspaceRoot.PackageRoot)),
			"FirstCompleteGame Release package failed validation before GPU launch");
		std::vector<PackageDiagnostic> LoadDiagnostics;
		auto Loaded = PackageBuilder::Load(WorkspaceRoot.PackageRoot, LoadDiagnostics);
		Require(Loaded && !HasPackageError(LoadDiagnostics),
			"FirstCompleteGame Release package could not be loaded");
		AuthoringWorld->Destroy();
		AuthoringWorld.reset();
		std::filesystem::remove_all(WorkspaceRoot.ProjectRoot);
		BootstrapPackagedRuntimeSchema(Loaded->PreRunSource);
		auto RuntimeWorld = PackageBuilder::LoadWorld(*Loaded, WorkspaceRoot.PackageRoot);
		auto WorkspaceValue = RuntimeWorld ?
			std::dynamic_pointer_cast<Workspace>(RuntimeWorld->GetService("Workspace")) : nullptr;
		auto AnimatedBeacon = WorkspaceValue ? std::dynamic_pointer_cast<MeshPart>(
			WorkspaceValue->FindFirstChild("AnimatedBeacon", true)) : nullptr;
		auto BeaconAnchor = AnimatedBeacon ? std::dynamic_pointer_cast<Attachment>(
			AnimatedBeacon->FindFirstChild("BeaconTipAnchor", false)) : nullptr;
		Require(AnimatedBeacon && BeaconAnchor && BeaconAnchor->GetJointPath() == "BeaconRoot/BeaconTip",
			"FirstCompleteGame GPU proof could not find the semantic AnimatedBeacon anchor");
		const auto BeaconObject = AnimatedBeacon->GetObjectId();

		auto Renderer = std::make_unique<InspectingRenderer>(Vector2(320.0f, 200.0f), Composed);
		Require(Renderer->GetCapabilities().GpuSkinning,
			"the production SDL renderer did not select GPU skinning capability");
		auto LocalContent = PackageBuilder::GetLocalContentConfiguration(*Loaded, WorkspaceRoot.PackageRoot);
		Require(LocalContent.has_value(), "package did not expose local content configuration");
		Engine RuntimeEngine(RuntimeWorld, Renderer.get(), {}, {.Content = std::move(LocalContent)});
		RuntimeEngine.ProcessService->Alive = true;
		std::uint64_t InitialRevision = 0;
		for (std::size_t Attempt = 0; InitialRevision == 0 && Attempt < 30; ++Attempt) {
			auto Publication = StepAndTake(RuntimeEngine, *Renderer);
			if (const auto *Pose = FindPose(*Publication, BeaconObject)) {
				Require(Pose->Mode == RenderAnimationSkinningMode::GpuPalette &&
					!Pose->PosedMesh.IsValid() && Pose->Palette.Entries &&
					Publication->MeshVertexUpdates.empty(),
					"packaged AnimatedBeacon did not enter the renderer-neutral GPU palette path");
				InitialRevision = Pose->PoseRevision;
			}
		}
		Require(InitialRevision != 0, "packaged AnimatedBeacon never published a GPU palette pose");
		auto OpenRootMotionNpc = WorkspaceValue ? std::dynamic_pointer_cast<KinematicCharacter>(
			WorkspaceValue->FindFirstChild("RootMotionOpenNpc", true)) : nullptr;
		auto BlockedRootMotionNpc = WorkspaceValue ? std::dynamic_pointer_cast<KinematicCharacter>(
			WorkspaceValue->FindFirstChild("RootMotionBlockedNpc", true)) : nullptr;
		Require(OpenRootMotionNpc && BlockedRootMotionNpc,
			"packaged graphical runtime did not assemble the root-motion proof Characters");
		std::array<std::shared_ptr<MeshPart>, 2> CharacterRoots;
		std::array<ObjectId, 2> CharacterObjects{};
		std::array<std::uint64_t, 2> CharacterRevisions{};
		std::array<std::size_t, 2> CharacterUpdates{};
		if (Composed) {
			CharacterRoots = {std::dynamic_pointer_cast<MeshPart>(OpenRootMotionNpc->GetRootPart().value_or(nullptr)),
				std::dynamic_pointer_cast<MeshPart>(BlockedRootMotionNpc->GetRootPart().value_or(nullptr))};
			for (std::size_t Index = 0; Index < CharacterRoots.size(); ++Index) {
				Require(CharacterRoots[Index] && CharacterRoots[Index]->GetMesh() == AnimatedBeacon->GetMesh(),
					"actual Character RootPart did not retain the packaged shared skinned Mesh");
				CharacterObjects[Index] = CharacterRoots[Index]->GetObjectId();
				Require(CharacterObjects[Index] != BeaconObject, "aggregate Beacon pose cannot stand in for a Character RootPart");
				(void)CheckCharacterPose(RuntimeEngine, *Renderer, CharacterObjects[Index], CharacterRevisions[Index],
					CharacterUpdates[Index], nullptr, PoseEvidence, "root-motion-initial");
			}
			Require(CharacterObjects[0] != CharacterObjects[1], "root-motion Characters aliased one RootPart identity");
		}
		// The package already contains a prepared badge mip chain. A first Beacon
		// pose is not a completed texture-admission witness. Drain existing backend
		// preparation with normal publisher IDs while simulation/animation stay held;
		// retain the original twelve live steps and every resource-stability guard.
		const auto HeldOpen = OpenRootMotionNpc->GetPosition(), HeldBlocked = BlockedRootMotionNpc->GetPosition();
		const std::array HeldObjects{BeaconObject, OpenRootMotionNpc->GetRootPart().value()->GetObjectId(),
			BlockedRootMotionNpc->GetRootPart().value()->GetObjectId()};
		std::array<std::uint64_t, 3> HeldRevisions{};
		for (std::size_t I = 0; I < HeldObjects.size(); ++I) {
			const auto Pose = RuntimeEngine.Animation->GetPose(HeldObjects[I]);
			Require(Pose.has_value(), "prepared readiness hold lost an actual rig pose");
			HeldRevisions[I] = Pose->PoseRevision;
		}
		const auto PreparationStart = std::chrono::steady_clock::now();
		const auto PendingTextures = Renderer->GetTextureInventory();
		const auto PendingMetrics = Renderer->GetMetrics();
		std::size_t PreparationHolds = 0;
		const auto Ready = [&] {
			const auto Textures = Renderer->GetTextureInventory();
			const auto Metrics = Renderer->GetMetrics();
			return Textures.PreparingTextureCount == 0 && Textures.PreparedSourceHoldLogicalBytes == 0 &&
				Metrics.MaterialPreparationBytes == 0 && Metrics.LastOptionalVisualResources == 0;
		};
		while (!Ready() && PreparationHolds < 64) {
			auto Publication = RuntimeEngine.RenderPublishing.Publish(*WorkspaceValue,
				MakeRenderCameraInput(*WorkspaceValue->GetCurrentCamera()), 320, 200);
			Renderer->Draw(std::move(Publication));
			(void)Renderer->TakePublication();
			++PreparationHolds;
		}
		Require(Ready(), "bounded held-world texture preparation did not settle");
		Require(Near(HeldOpen, OpenRootMotionNpc->GetPosition()) && Near(HeldBlocked, BlockedRootMotionNpc->GetPosition()),
			"render-only preparation advanced authoritative Character positions");
		for (std::size_t I = 0; I < HeldObjects.size(); ++I) {
			const auto Pose = RuntimeEngine.Animation->GetPose(HeldObjects[I]);
			Require(Pose && Pose->PoseRevision == HeldRevisions[I], "render-only preparation advanced animation time");
		}
		const auto ReadyTextures = Renderer->GetTextureInventory();
		const auto ReadyMetrics = Renderer->GetMetrics();
		std::cerr << "[Game:FirstCompleteGameGpu] PreparationHolds=" << PreparationHolds
			<< " pending=" << PendingTextures.PreparingTextureCount << "->" << ReadyTextures.PreparingTextureCount
			<< " sourceHold=" << PendingTextures.PreparedSourceHoldLogicalBytes << "->" << ReadyTextures.PreparedSourceHoldLogicalBytes
			<< " bc7Srgb=" << PendingTextures.CurrentReadyCounts[7] << "->" << ReadyTextures.CurrentReadyCounts[7]
			<< " transfers=" << ReadyMetrics.TransferBufferCreations - PendingMetrics.TransferBufferCreations
			<< " uploaded=" << ReadyMetrics.UploadedBytes - PendingMetrics.UploadedBytes
			<< " wallUs=" << std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-PreparationStart).count()
			<< " engineSteps=0 positionsAndPosesHeld=1\n";
		const auto OpenRootMotionStart = OpenRootMotionNpc->GetPosition();
		const auto BlockedRootMotionStart = BlockedRootMotionNpc->GetPosition();
		auto InitialSemantic = RuntimeEngine.Spatial->ResolveAttachment(BeaconAnchor);
		auto InitialPose = RuntimeEngine.Animation->GetPose(BeaconObject);
		auto MeshResource = RuntimeEngine.Assets->ResolveMeshResource(AnimatedBeacon->GetMesh());
		Require(InitialSemantic && InitialSemantic->Animated && InitialPose &&
			InitialPose->JointModelTransforms && InitialPose->SkinPalette && MeshResource &&
			MeshResource->Value.Skeleton && MeshResource->Value.Skeleton->Joints,
			"packaged GPU proof did not retain the renderer-independent semantic pose");
		const auto &Joints = *MeshResource->Value.Skeleton->Joints;
		const auto Joint = std::ranges::find_if(Joints, [](const auto &Value) {
			return Value.Path == "BeaconRoot/BeaconTip";
		});
		Require(Joint != Joints.end(), "packaged Mesh artifact omitted the canonical BeaconTip joint path");
		const auto JointIndex = static_cast<std::size_t>(std::distance(Joints.begin(), Joint));
		Require(JointIndex < InitialPose->JointModelTransforms->size() &&
			JointIndex < InitialPose->SkinPalette->size(),
			"packaged semantic joint index exceeded the evaluated pose");
		const auto OwnerMatrix = FrameMatrix(AnimatedBeacon->GetCFrame()) *
			glm::scale(glm::mat4(1.0f), AnimatedBeacon->GetSize());
		const auto LocalMatrix = FrameMatrix(BeaconAnchor->GetCFrame());
		const auto ExpectedSemantic = OwnerMatrix * (*InitialPose->JointModelTransforms)[JointIndex] * LocalMatrix;
		const auto BindSocket = glm::inverse(Joint->InverseBindMatrix) *
			glm::vec4(BeaconAnchor->GetCFrame().Position, 1.0f);
		const auto GpuSocket = OwnerMatrix *
			((*InitialPose->SkinPalette)[JointIndex].PositionMatrix * BindSocket);
		Require(Near(InitialSemantic->Matrix, ExpectedSemantic) &&
			Near(InitialSemantic->WorldCFrame.Position, glm::vec3(GpuSocket)),
			"semantic anchor diverged from the packaged GPU palette's skinned socket");
		const auto Baseline = Renderer->GetMetrics();
		Require(Baseline.GpuSkinningRigs >= 1 && Baseline.CpuFallbackRigs == 0 &&
			Baseline.SkinnedSourceResourceCreations == 1 && Baseline.CpuSkinnedVertexUploads == 0,
			"initial FirstCompleteGame GPU residency did not share one skinned source mesh");

		std::uint64_t LatestRevision = InitialRevision;
		std::size_t BeaconPaletteUpdates = 0;
		for (std::size_t Frame = 0; Frame < 12; ++Frame) {
			auto Publication = StepAndTake(RuntimeEngine, *Renderer);
			if (const auto *Pose = FindPose(*Publication, BeaconObject)) {
				Require(Pose->Mode == RenderAnimationSkinningMode::GpuPalette &&
					!Pose->PosedMesh.IsValid() && Publication->MeshVertexUpdates.empty() &&
					Publication->MeshCreates.empty(),
					"packaged AnimatedBeacon steady state published CPU-skinned dynamic geometry");
				Require(Pose->PoseRevision > LatestRevision,
					"packaged AnimatedBeacon pose revisions did not increase monotonically");
				LatestRevision = Pose->PoseRevision;
				++BeaconPaletteUpdates;
			}
			if (Composed) for (std::size_t Index = 0; Index < CharacterObjects.size(); ++Index)
				(void)CheckCharacterPose(RuntimeEngine, *Renderer, CharacterObjects[Index], CharacterRevisions[Index],
					CharacterUpdates[Index], Publication.get(), PoseEvidence, "root-motion-steady");
		}
		const auto Steady = Renderer->GetMetrics();
		std::cerr << "[Game:FirstCompleteGameGpu] SteadyResourceDelta"
			<< " vertex=" << Steady.VertexBufferCreations - Baseline.VertexBufferCreations
			<< " index=" << Steady.IndexBufferCreations - Baseline.IndexBufferCreations
			<< " transfer=" << Steady.TransferBufferCreations - Baseline.TransferBufferCreations
			<< " pipeline=" << Steady.PipelineCreations - Baseline.PipelineCreations
			<< " shader=" << Steady.ShaderCreations - Baseline.ShaderCreations
			<< " paletteBuffer=" << Steady.PaletteBufferCreations - Baseline.PaletteBufferCreations
			<< " paletteTransfer=" << Steady.PaletteTransferBufferCreations - Baseline.PaletteTransferBufferCreations
			<< " paletteScratch=" << Steady.PaletteScratchAllocations - Baseline.PaletteScratchAllocations
			<< " cpuVertices=" << Steady.CpuSkinnedVertexUploads
			<< " poseMismatch=" << Steady.MainShadowPoseMismatches << '\n';
		const auto OpenRootMotionDistance = glm::length(OpenRootMotionNpc->GetPosition() - OpenRootMotionStart);
		const auto BlockedRootMotionDistance = glm::length(
			BlockedRootMotionNpc->GetPosition() - BlockedRootMotionStart
		);
		Require(OpenRootMotionDistance > 0.08f &&
			BlockedRootMotionDistance + 0.05f < OpenRootMotionDistance && BlockedRootMotionDistance < 0.20f,
			"packaged graphical root motion did not distinguish full movement from collision clipping");
		Require(BeaconPaletteUpdates > 0 && LatestRevision > InitialRevision &&
			Steady.PaletteUploads - Baseline.PaletteUploads >= BeaconPaletteUpdates &&
			Steady.VertexBufferCreations == Baseline.VertexBufferCreations &&
			Steady.IndexBufferCreations == Baseline.IndexBufferCreations &&
			Steady.TransferBufferCreations == Baseline.TransferBufferCreations &&
			Steady.PipelineCreations == Baseline.PipelineCreations &&
			Steady.ShaderCreations == Baseline.ShaderCreations &&
			Steady.PaletteBufferCreations == Baseline.PaletteBufferCreations &&
			Steady.PaletteTransferBufferCreations == Baseline.PaletteTransferBufferCreations &&
			Steady.PaletteScratchAllocations == Baseline.PaletteScratchAllocations &&
			Steady.CpuSkinnedVertexUploads == 0 && Steady.MainShadowPoseMismatches == 0,
			"FirstCompleteGame GPU animation created resources or CPU vertex uploads after warmup");
		auto SteadySemantic = RuntimeEngine.Spatial->ResolveAttachment(BeaconAnchor);
		Require(SteadySemantic && SteadySemantic->Animated &&
			SteadySemantic->Revision > InitialSemantic->Revision &&
			glm::length(SteadySemantic->WorldCFrame.Position - InitialSemantic->WorldCFrame.Position) > 0.01f,
			"packaged semantic anchor did not follow the advancing GPU-skinned pose");
		if (Composed) Require(CharacterUpdates[0] > 0 && CharacterUpdates[1] > 0 &&
			Renderer->GetEffectiveAntialiasing() == "TAA" && Steady.TemporalPasses == Baseline.TemporalPasses + 12 &&
			Steady.TemporalSubmittedSequence > Baseline.TemporalSubmittedSequence &&
			Steady.TemporalHistoryBytes > 0 && Steady.TemporalHistoryBytes == Baseline.TemporalHistoryBytes &&
			Steady.TemporalHistoryBytes <= 256ull * 1024 * 1024,
			"composed real Character interval lacked per-actor updates or actual stable native TAA");

		auto RestartedRenderer = std::make_unique<InspectingRenderer>(Vector2(320.0f, 200.0f), Composed);
		RuntimeEngine.Renderer = RestartedRenderer.get();
		Renderer.reset();
		RuntimeEngine.RenderPublishing.RequestFullResync();
		auto CurrentFullPose = StepAndTake(RuntimeEngine, *RestartedRenderer);
		Require(CurrentFullPose != nullptr,
			"renderer restart did not receive the current complete AnimatedBeacon pose");
		const auto *RestartPose = FindPose(*CurrentFullPose, BeaconObject);
		Require(CurrentFullPose->FullResync && RestartPose && RestartPose->PoseRevision > LatestRevision,
			"requesting renderer resync restarted or regressed animation time");
		auto RestartSemantic = RuntimeEngine.Spatial->ResolveAttachment(BeaconAnchor);
		Require(RestartSemantic && RestartSemantic->Animated &&
			RestartSemantic->Revision > SteadySemantic->Revision,
			"renderer replacement interrupted the renderer-independent semantic anchor pose");
		const auto Restarted = RestartedRenderer->GetMetrics();
		Require(Restarted.GpuSkinningRigs >= 1 && Restarted.PaletteUploads >= 1 &&
			Restarted.PaletteBufferCreations >= 1 && Restarted.SkinnedSourceResourceCreations == 1 &&
			Restarted.CpuSkinnedVertexUploads == 0 && Restarted.MainShadowPoseMismatches == 0,
			"fresh SDL renderer did not recreate the current AnimatedBeacon GPU pose");
		if (Composed) {
			for (std::size_t Index = 0; Index < CharacterObjects.size(); ++Index)
				(void)CheckCharacterPose(RuntimeEngine, *RestartedRenderer, CharacterObjects[Index], CharacterRevisions[Index],
					CharacterUpdates[Index], CurrentFullPose.get(), PoseEvidence, "root-motion-restart");
			Require(RestartedRenderer->GetEffectiveAntialiasing() == "TAA" && Restarted.TemporalPasses == 1 &&
				Restarted.TemporalSubmittedSequence == 1 && Restarted.TemporalHistoryBytes > 0,
				"replacement renderer did not independently reconstruct the current TAA game frame");

			// This additional phase follows every original assertion. BeaconLunge is
			// extracted root translation; use existing BeaconPulse for local articulation.
			std::array<std::shared_ptr<AnimationTrack>, 2> PulseTracks;
			for (std::size_t Index = 0; Index < CharacterRoots.size(); ++Index) {
				const auto RootAnimator = std::dynamic_pointer_cast<Animator>(CharacterRoots[Index]->FindFirstChildOfClass("Animator", false));
				Require(RootAnimator != nullptr, "actual Character RootPart omitted its existing RootAnimator");
				PulseTracks[Index] = RootAnimator->CreateTrack("asset://ca34ffb8742655186db2cfb54124a5ff");
				Require(PulseTracks[Index] != nullptr, "already-packaged BeaconPulse could not load on the existing Character");
				PulseTracks[Index]->SetLooped(true); PulseTracks[Index]->SetRootMotionEnabled(false);
				PulseTracks[Index]->SetSpeed(4); PulseTracks[Index]->Play();
			}
			RuntimeEngine.RenderPublishing.RequestFullResync();
			const auto PulseStart = StepAndTake(RuntimeEngine, *RestartedRenderer);
			Require(PulseStart->FullResync, "articulated diagnostic start omitted complete current immutable resources");
			std::array<glm::mat4, 2> InitialTip;
			for (std::size_t Index = 0; Index < CharacterObjects.size(); ++Index) {
				const auto Pose = CheckCharacterPose(RuntimeEngine, *RestartedRenderer, CharacterObjects[Index], CharacterRevisions[Index],
					CharacterUpdates[Index], PulseStart.get(), PoseEvidence, "pulse-start");
				Require(JointIndex < Pose.SkinPalette->size(), "Character palette omitted the canonical BeaconTip index");
				InitialTip[Index] = (*Pose.SkinPalette)[JointIndex].PositionMatrix;
			}
			for (unsigned Frame = 0; Frame < 8; ++Frame) {
				const auto Publication = StepAndTake(RuntimeEngine, *RestartedRenderer);
				for (std::size_t Index = 0; Index < CharacterObjects.size(); ++Index)
					(void)CheckCharacterPose(RuntimeEngine, *RestartedRenderer, CharacterObjects[Index], CharacterRevisions[Index],
						CharacterUpdates[Index], Publication.get(), PoseEvidence, "pulse-advancing");
			}
			RuntimeEngine.RenderPublishing.RequestFullResync();
			const auto PulseEnd = StepAndTake(RuntimeEngine, *RestartedRenderer);
			Require(PulseEnd->FullResync, "articulated diagnostic end omitted complete current immutable resources");
			std::ofstream TipEvidence(EvidenceDirectory / "local-tip-matrices.csv");
			TipEvidence << "root_slot,root_generation,joint,element,start,end\n";
			for (std::size_t Index = 0; Index < CharacterObjects.size(); ++Index) {
				const auto Pose = CheckCharacterPose(RuntimeEngine, *RestartedRenderer, CharacterObjects[Index], CharacterRevisions[Index],
					CharacterUpdates[Index], PulseEnd.get(), PoseEvidence, "pulse-end");
				const auto Tip = (*Pose.SkinPalette)[JointIndex].PositionMatrix;
				Require(!Near(InitialTip[Index], Tip, 1e-3f), "Character's own local tip palette did not articulate under BeaconPulse");
				for (unsigned Column = 0; Column < 4; ++Column) for (unsigned Row = 0; Row < 4; ++Row)
					TipEvidence << CharacterObjects[Index].Slot << ',' << CharacterObjects[Index].Generation << ',' << JointIndex
						<< ',' << Column * 4 + Row << ',' << InitialTip[Index][Column][Row] << ',' << Tip[Column][Row] << '\n';
			}
			const auto Articulated = RestartedRenderer->GetMetrics();
			Require(Articulated.TemporalPasses == Restarted.TemporalPasses + 10 &&
				Articulated.CpuSkinnedVertexUploads == 0 && Articulated.MainShadowPoseMismatches == 0 &&
				Articulated.SkinnedSourceResourceCreations == 1,
				"articulated Character phase lost actual TAA/shared GPU source or used CPU vertex skinning");
			CaptureCharacterPair(EvidenceDirectory, {PulseStart, PulseEnd}, CharacterObjects);
			Require(bool(PoseEvidence) && bool(TipEvidence), "could not finish Character-specific pose evidence");
			std::cout << "[Game:FirstCompleteGameComposed] requested=HighFields+TAA actual=TAA roots="
				<< CharacterObjects[0].Slot << ':' << CharacterObjects[0].Generation << ','
				<< CharacterObjects[1].Slot << ':' << CharacterObjects[1].Generation
				<< " rootMotionThenLocalArticulation=PASS diagnosticCaptures=EditorViewportFrozenSnapshots\n";
		}

		std::cout << "[Game:FirstCompleteGameGpu] package=Release driver=" << RestartedRenderer->GetDriverName()
			<< " poseUpdates=" << BeaconPaletteUpdates
			<< " paletteUploads=" << Steady.PaletteUploads - Baseline.PaletteUploads
			<< " paletteBytes=" << Steady.PaletteUploadBytes - Baseline.PaletteUploadBytes
			<< " skinnedSourceResources=" << Steady.SkinnedSourceResourceCreations
			<< " cpuVertexUploads=" << Steady.CpuSkinnedVertexUploads
			<< " openRootMotion=" << OpenRootMotionDistance
			<< " blockedRootMotion=" << BlockedRootMotionDistance
			<< " rendererRestart=PASS\n";
		RuntimeEngine.Destroy();
		RestartedRenderer.reset();
		RuntimeWorld.reset();
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Game:FirstCompleteGameGpu] FAIL: " << Error.what() << '\n';
		return 1;
	}
}
