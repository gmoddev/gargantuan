#define GLM_FORCE_DEPTH_ZERO_TO_ONE

#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/render/SDLRenderer.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace gargantuan {
	struct EditorViewportRendererTestAccess {
		static void InjectPostSkyFailure(EditorViewportRenderer &Renderer) {
			Renderer.InjectPostSkyFailureForTesting();
		}
		static SDLRendererMetrics GetMetrics(const EditorViewportRenderer &Renderer) {
			return Renderer.GetMetricsForTesting();
		}
	};
}

namespace {
	using namespace gargantuan;
	constexpr std::uint32_t Width = 256, Height = 192;
	constexpr RenderMeshIdentity PanelMesh{1, 1};
	constexpr RenderTextureIdentity RedImage{100, 1}, BlueImage{101, 1};
	constexpr RenderTextureIdentity LinearRedImage{300, 1}, EncodedRedImage{301, 1};

	void Require(bool Condition, std::string_view Message) {
		if (!Condition) throw std::runtime_error(std::string(Message));
	}

	std::shared_ptr<const std::vector<std::uint8_t>> Solid(std::uint8_t Red, std::uint8_t Green, std::uint8_t Blue,
		std::uint32_t Dimension = 1) {
		auto Pixels = std::make_shared<std::vector<std::uint8_t>>(Dimension * Dimension * 4);
		for (std::size_t Index = 0; Index < Pixels->size(); Index += 4) {
			(*Pixels)[Index] = Red; (*Pixels)[Index + 1] = Green;
			(*Pixels)[Index + 2] = Blue; (*Pixels)[Index + 3] = 255;
		}
		return Pixels;
	}

	std::shared_ptr<const std::vector<std::uint8_t>> DirectionalFace(std::size_t Face) {
		if (Face == 0) return Solid(0, 0, 255, 8);
		if (Face == 1) return Solid(0, 255, 0, 8);
		if (Face != 4) return Solid(8, 8, 8, 8);
		auto Pixels = std::make_shared<std::vector<std::uint8_t>>(8 * 8 * 4);
		for (std::uint32_t Y = 0; Y < 8; ++Y) for (std::uint32_t X = 0; X < 8; ++X) {
			const auto Offset = (Y * 8 + X) * 4;
			(*Pixels)[Offset] = static_cast<std::uint8_t>(24 + X * 32);
			(*Pixels)[Offset + 3] = 255;
		}
		return Pixels;
	}

	RenderSkyState Source(RenderTextureIdentity Image, std::uint32_t Dimension, std::uint64_t Revision = 1) {
		RenderSkyState Result{.FaceDimension = Dimension};
		Result.Faces.fill({Image, Revision});
		return Result;
	}

	RenderSkyState DirectionalSource() {
		RenderSkyState Result{.FaceDimension = 8};
		for (std::size_t Face = 0; Face < 6; ++Face) Result.Faces[Face] = {{200 + Face, 1}, 1};
		return Result;
	}
	RenderSkyState MixedSource(bool Linear) {
		auto Result = Source(BlueImage, 1);
		Result.Faces[4] = Result.Faces[5] = {Linear ? LinearRedImage : EncodedRedImage, 1};
		return Result;
	}

	RenderReflectionProbeState Probe(ObjectId Object, glm::vec3 Position, RenderSkyState Sky) {
		RenderReflectionProbeState Result;
		Result.Object = Object;
		Result.Position = Position;
		Result.HalfSize = {3, 4, 4};
		Result.BlendDistance = 1.5f;
		Result.Source = Sky;
		return Result;
	}

	std::array<int, 3> Pixel(const EditorViewportFrame &Frame, std::uint32_t X, std::uint32_t Y) {
		const auto Offset = (static_cast<std::size_t>(Y) * Frame.Width + X) * 3;
		return {Frame.RgbPixels[Offset], Frame.RgbPixels[Offset + 1], Frame.RgbPixels[Offset + 2]};
	}

	int Difference(const std::array<int, 3> &Left, const std::array<int, 3> &Right) {
		return std::abs(Left[0] - Right[0]) + std::abs(Left[1] - Right[1]) + std::abs(Left[2] - Right[2]);
	}

	void WriteFrame(const std::filesystem::path &Path, const EditorViewportFrame &Frame) {
		std::ofstream File(Path, std::ios::binary);
		Require(static_cast<bool>(File), "[Render:ProbeGpu] Could not create capture image");
		File << "P6\n" << Frame.Width << ' ' << Frame.Height << "\n255\n";
		File.write(reinterpret_cast<const char *>(Frame.RgbPixels.data()),
			static_cast<std::streamsize>(Frame.RgbPixels.size()));
		Require(static_cast<bool>(File), "[Render:ProbeGpu] Could not write capture image");
	}

	class ProbeSuite final {
	  public:
		explicit ProbeSuite(const std::filesystem::path &Directory)
			: Evidence(Directory), CaptureRenderer(Width, Height), MetricsRenderer({Width, Height},
				{.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false}) {
			std::filesystem::create_directories(Evidence);
			Csv.open(Evidence / "ReflectionProbeFrames.csv");
			Require(static_cast<bool>(Csv), "[Render:ProbeGpu] Could not create frame log");
			Csv << "case,iteration,center_r,center_g,center_b,left_r,left_g,left_b,right_r,right_g,right_b,"
				"resident,array_bytes,updates,preprocess_builds,upload_bytes\n";
			Require(CaptureRenderer.UsesHdrScene(), "[Render:ProbeGpu] HDR scene target is required");
		}

		std::uint64_t RedRevision = 1;
		std::optional<RenderSkyState> GlobalOverride;
		bool BluePixelsGreen = false;
		glm::vec3 AmbientColor{0};
		float IblIntensity = 1.0f;

		EditorViewportFrame Run(std::string_view Name, std::vector<RenderReflectionProbeState> Probes,
			float CameraX = 0.0f, bool FullResync = false, bool Glossy = false,
			glm::vec3 Shift = {}, bool ReimportRed = false, unsigned Frames = 6, bool Cancel = false,
			bool GlobalSky = false, bool SaveFrame = true, bool UnrelatedTexture = false, bool RemoveUnrelatedTexture = false) {
			EditorViewportFrame Last;
			for (auto &Value : Probes) Value.Position += Shift;
			for (unsigned Iteration = 0; Iteration < Frames; ++Iteration) {
				auto Publication = std::make_shared<RenderPublication>();
				Publication->Id = NextId++;
				Publication->BaseId = FullResync && Iteration == 0 ? 0 : PreviousId;
				Publication->FullResync = FullResync && Iteration == 0;
				Publication->EnvironmentChanged = true;
				Publication->Frame.ViewportWidth = CurrentWidth;
				Publication->Frame.ViewportHeight = CurrentHeight;
				const glm::vec3 Eye = Shift + glm::vec3(CameraX, 0, 8);
				const glm::vec3 Target = Shift + glm::vec3(CameraX, 0, 0);
				auto &Camera = Publication->Frame.Camera;
				Camera.Position = Eye;
				Camera.LookDirection = glm::normalize(Target - Eye);
				Camera.RightDirection = glm::normalize(glm::cross(Camera.LookDirection, glm::vec3(0, 1, 0)));
				Camera.UpDirection = glm::normalize(glm::cross(Camera.RightDirection, Camera.LookDirection));
				Camera.VerticalFieldOfView = 45.0f;
				Camera.FarPlane = 100.0f;
				Camera.ViewMatrix = glm::lookAtRH(Eye, Target, Camera.UpDirection);
				Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(45.0f),
					static_cast<float>(CurrentWidth) / CurrentHeight, Camera.NearPlane, Camera.FarPlane);
				Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
				auto &Environment = Publication->Frame.Environment;
				Environment.EnvironmentColor = glm::vec3(0);
				Environment.AmbientColor = AmbientColor;
				Environment.SunIntensity = 0;
				Environment.IblIntensity = IblIntensity;
				if (GlobalSky) Environment.Sky = GlobalOverride.value_or(Source(BlueImage, 1));
				Environment.ReflectionProbes = std::make_shared<const std::vector<RenderReflectionProbeState>>(Probes);
				if (Publication->FullResync) AppendScene(*Publication, Glossy, Shift);
				if (UnrelatedTexture && Iteration == 0)
					Publication->TextureCreates.push_back({{999,1},1,1,1,RenderTextureFormat::Rgba8Unorm,Solid(17,31,47)});
				if (RemoveUnrelatedTexture && Iteration == 0)
					Publication->TextureRemoves.push_back({{999,1}});
				if (ReimportRed && Iteration == 0) Publication->TextureUpdates.push_back({RedImage,
					RedRevision, 0, 0, 1, 1, Solid(0, 255, 0)});
				if (Cancel) {
					Require(Frames == 1, "[Render:ProbeGpu] Canceled fixture requires one attempted frame");
					EditorViewportRendererTestAccess::InjectPostSkyFailure(CaptureRenderer);
					bool Rejected = false;
					try { (void)CaptureRenderer.Capture(Publication); }
					catch (const std::exception &Error) {
						if (std::string_view(Error.what()).find("injected post-sky failure") == std::string_view::npos) throw;
						Rejected = true;
					}
					Require(Rejected, "[Render:ProbeGpu] Post-sky injection did not cancel the frame");
					MetricsRenderer.Draw(Publication);
					PreviousId = Publication->Id;
					Csv << Name << ",0,0,0,0,0,0,0,0,0,0,0,0,0,0,"
						<< CaptureMetrics().ProbeUploadBytes << '\n' << std::flush;
					return {};
				}
				Last = CaptureRenderer.Capture(Publication);
				MetricsRenderer.Draw(Publication);
				PreviousId = Publication->Id;
				const auto Center = Pixel(Last, Last.Width / 2, Last.Height / 2);
				const auto Left = Pixel(Last, Last.Width / 4, Last.Height / 2);
				const auto Right = Pixel(Last, Last.Width * 3 / 4, Last.Height / 2);
				const auto Metrics = MetricsRenderer.GetMetrics();
				Csv << Name << ',' << Iteration << ',' << Center[0] << ',' << Center[1] << ',' << Center[2]
					<< ',' << Left[0] << ',' << Left[1] << ',' << Left[2]
					<< ',' << Right[0] << ',' << Right[1] << ',' << Right[2]
					<< ',' << Metrics.ResidentReflectionProbes << ',' << Metrics.ProbeArrayBytes
					<< ',' << Metrics.ProbeUpdates << ',' << Metrics.ProbePreprocessBuilds
					<< ',' << Metrics.ProbeUploadBytes << '\n' << std::flush;
				Require(Metrics.ResidentReflectionProbes <= MaximumResidentReflectionProbes &&
					Metrics.ProbeArrayBytes <= 4ull * 1024 * 1024,
					"[Render:ProbeGpu] Probe array residency exceeded its bound");
			}
			if (SaveFrame) WriteFrame(Evidence / (std::string(Name) + ".ppm"), Last);
			return Last;
		}
		void Resize(std::uint32_t NewWidth, std::uint32_t NewHeight) {
			CaptureRenderer.Resize(NewWidth, NewHeight);
			MetricsRenderer.Resize(static_cast<int>(NewWidth), static_cast<int>(NewHeight));
			CurrentWidth = NewWidth; CurrentHeight = NewHeight;
		}

		[[nodiscard]] SDLRendererMetrics Metrics() const { return MetricsRenderer.GetMetrics(); }
		[[nodiscard]] SDLRendererMetrics CaptureMetrics() const {
			return EditorViewportRendererTestAccess::GetMetrics(CaptureRenderer);
		}

	  private:
		void AppendScene(RenderPublication &Publication, bool Glossy, glm::vec3 Shift) {
			const std::array<float, 4> Radiance{0.25f, 0.0f, 0.0f, 1.0f};
			if (!LinearSourcePixels) {
				auto Pixels = std::make_shared<std::vector<std::uint8_t>>(sizeof(Radiance));
				std::memcpy(Pixels->data(), Radiance.data(), sizeof(Radiance));
				LinearSourcePixels = Pixels;
			}
			// Match a creator-held immutable HDR source: a weak residency witness
			// remains provable across full publications without a new cache ledger.
			Publication.TextureCreates.push_back({LinearRedImage, 1, 1, 1, RenderTextureFormat::Rgba32Float, LinearSourcePixels});
			// sRGB 137/255 decodes to approximately 0.25016 linear.
			Publication.TextureCreates.push_back({EncodedRedImage, 1, 1, 1, RenderTextureFormat::Rgba8Unorm, Solid(137, 0, 0)});
			Publication.TextureCreates.push_back({RedImage, RedRevision, 1, 1, RenderTextureFormat::Rgba8Unorm,
				RedRevision == 1 ? Solid(255, 8, 8) : Solid(0, 255, 0)});
			Publication.TextureCreates.push_back({BlueImage, 1, 1, 1, RenderTextureFormat::Rgba8Unorm,
				BluePixelsGreen ? Solid(8,255,8) : Solid(8,8,255)});
			for (std::size_t Face = 0; Face < 6; ++Face)
				Publication.TextureCreates.push_back({{200 + Face, 1}, 1, 8, 8,
					RenderTextureFormat::Rgba8Unorm, DirectionalFace(Face)});
			if (FirstRgba8Sources.empty()) {
				for (const auto &Texture : Publication.TextureCreates)
					if (Texture.Format == RenderTextureFormat::Rgba8Unorm) FirstRgba8Sources.push_back(Texture);
			} else for (const auto &Texture : Publication.TextureCreates) if (Texture.Format == RenderTextureFormat::Rgba8Unorm) {
				const auto Found = std::ranges::find(FirstRgba8Sources,Texture.Texture,&RenderTextureCreate::Texture);
				Require(Found != FirstRgba8Sources.end() && Found->Pixels.get() != Texture.Pixels.get(),
					"[Render:ProbeGpu] Full-resync byte-proof fixture reused an RGBA8 vector address");
			}
			Publication.MeshCreates.push_back({
				.Mesh = PanelMesh, .TopologyRevision = 1, .VertexRevision = 1,
				.Vertices = std::make_shared<const std::vector<RenderVertex>>(
					std::initializer_list<RenderVertex>{
						{{-6, -4, 0}, {0, 0, 1}}, {{6, -4, 0}, {0, 0, 1}},
						{{6, 4, 0}, {0, 0, 1}}, {{-6, 4, 0}, {0, 0, 1}},
					}),
				.Indices = std::make_shared<const std::vector<std::uint32_t>>(
					std::initializer_list<std::uint32_t>{0, 1, 2, 0, 2, 3}),
				.Bounds = {{-6, -4, 0}, {6, 4, 0}},
			});
			RenderItem Item;
			Item.Object = {1, 1};
			Item.CastShadow = false;
			Item.ModelMatrix = glm::translate(glm::mat4(1), Shift);
			Item.InverseModelMatrix = glm::inverse(Item.ModelMatrix);
			RenderMaterialState Material;
			Material.ShadingModel = RenderShadingModel::MetallicRoughness;
			Material.BaseColorFactor = {1, 1, 1, 1};
			Material.Metallic = Glossy ? 1.0f : 0.0f;
			Material.Roughness = Glossy ? 0.05f : 1.0f;
			Material.DoubleSided = true;
			Publication.Creates.push_back({.Item = Item, .Mesh = PanelMesh, .Material = Material});
		}

		std::filesystem::path Evidence;
		std::shared_ptr<const std::vector<std::uint8_t>> LinearSourcePixels;
		// Only the fixed first small source set is pinned, never churn history.
		std::vector<RenderTextureCreate> FirstRgba8Sources;
		EditorViewportRenderer CaptureRenderer;
		SDLRenderer MetricsRenderer;
		std::ofstream Csv;
		RenderPublicationId NextId = 1, PreviousId = 0;
		std::uint32_t CurrentWidth = Width, CurrentHeight = Height;
	};

	void RunCases(const std::filesystem::path &Evidence, unsigned ChurnFrames) {
		ProbeSuite Suite(Evidence);
		const auto Red = Probe({10, 1}, {-2, 0, 0}, Source(RedImage, 1));
		const auto Blue = Probe({11, 1}, {2, 0, 0}, Source(BlueImage, 1));
		const auto Empty = Suite.Run("outdoor-global-only", {}, 0, true);
		const auto EmptyCenter = Pixel(Empty, Width / 2, Height / 2);
		Require(std::max({EmptyCenter[0], EmptyCenter[1], EmptyCenter[2]}) <= 8,
			"[Render:ProbeGpu] Unlit baseline unexpectedly contains local radiance");
		{
			ProbeSuite FastPaths(Evidence / "EnvironmentFastPaths");
			FastPaths.AmbientColor = {.12f,.06f,.02f};
			const auto AmbientOnly = FastPaths.Run("ambient-without-environment", {}, 0, true);
			const auto Ambient = Pixel(AmbientOnly, Width / 2, Height / 2);
			Require(Ambient[0] > Ambient[1] + 10 && Ambient[1] > Ambient[2] + 10 && Ambient[2] > 8,
				"[Render:ProbeGpu] Empty environment path lost nonzero colored ambient");
			FastPaths.IblIntensity = 0;
			const auto DisabledGlobal = FastPaths.Run("ambient-with-zero-global-intensity", {}, 0,
				false, false, {}, false, 6, false, true);
			Require(Pixel(DisabledGlobal, Width / 2, Height / 2) == Ambient,
				"[Render:ProbeGpu] Zero global IBL intensity changed ambient-only lighting");
			auto Local = Red;
			Local.Position = {};
			const auto ProbeOnly = FastPaths.Run("probe-with-zero-global-intensity", {Local}, 0,
				false, false, {}, false, 6, false, true);
			Require(Pixel(ProbeOnly, Width / 2, Height / 2)[0] > Ambient[0] + 15,
				"[Render:ProbeGpu] Disabled global IBL suppressed an active local probe");
			FastPaths.IblIntensity = 1;
			const auto WithoutGlobal = FastPaths.Run("probe-without-global-sky", {Local});
			Require(Pixel(WithoutGlobal, Width / 2, Height / 2) == Pixel(ProbeOnly, Width / 2, Height / 2),
				"[Render:ProbeGpu] Global-only intensity scaled local probe lighting");
			const auto Removed = FastPaths.Run("ambient-after-last-probe-removal", {});
			Require(Pixel(Removed, Width / 2, Height / 2) == Ambient,
				"[Render:ProbeGpu] Empty environment path retained removed probe light");
			const auto Metallic = FastPaths.Run("metallic-without-environment", {}, 0, true, true);
			const auto MetallicCenter = Pixel(Metallic, Width / 2, Height / 2);
			Require(std::max({MetallicCenter[0], MetallicCenter[1], MetallicCenter[2]}) <= 8,
				"[Render:ProbeGpu] Empty environment path changed metallic ambient semantics");
		}
		const auto Left = Suite.Run("red-room", {Red, Blue}, -2);
		const auto BuildsAfterAdmission = Suite.Metrics().ProbePreprocessBuilds;
		const auto Right = Suite.Run("blue-room", {Red, Blue}, 2);
		const auto RedCenter = Pixel(Left, Width / 2, Height / 2);
		const auto BlueCenter = Pixel(Right, Width / 2, Height / 2);
		Require(RedCenter[0] > RedCenter[2] + 35 && BlueCenter[2] > BlueCenter[0] + 35,
			"[Render:ProbeGpu] Adjacent local rooms do not preserve their colored radiance");
		const auto Doorway = Suite.Run("doorway-blend", {Red, Blue});
		const auto Blend = Pixel(Doorway, Width / 2, Height / 2);
		Require(Blend[0] > EmptyCenter[0] + 25 && Blend[2] > EmptyCenter[2] + 25,
			"[Render:ProbeGpu] Doorway loses the two local contributions");
		{
			// A separate fixture preserves every existing camera/reimport/churn
			// gate and its source-build accounting. Full resync changes texture
			// residency but not either exact source identity/content revision.
			ProbeSuite ResyncSuite(Evidence / "ResyncControls");
			const auto Reference = ResyncSuite.Run("two-source-doorway-settled", {Red,Blue}, 0, true);
			Require(ResyncSuite.CaptureMetrics().ResidentReflectionProbes == 2 && ResyncSuite.Metrics().ResidentReflectionProbes == 2,
				"[Render:ProbeGpu] Same-source resync control did not warm both colored probes");
			const auto BuildsBeforeDelta = ResyncSuite.CaptureMetrics().ProbePreprocessBuilds;
			const auto Delta = ResyncSuite.Run("two-source-unrelated-texture-delta", {Red,Blue},
				0, false, false, {}, false, 1, false, false, true, true);
			Require(Delta.RgbPixels == Reference.RgbPixels && ResyncSuite.CaptureMetrics().ResidentReflectionProbes == 2 &&
				ResyncSuite.CaptureMetrics().ProbePreprocessBuilds == BuildsBeforeDelta,
				"[Render:ProbeGpu] An unrelated texture delta changed ready local radiance");
			const auto RemovedDelta = ResyncSuite.Run("two-source-unrelated-texture-remove", {Red,Blue},
				0, false, false, {}, false, 1, false, false, true, false, true);
			Require(RemovedDelta.RgbPixels == Reference.RgbPixels && ResyncSuite.CaptureMetrics().ResidentReflectionProbes == 2 &&
				ResyncSuite.CaptureMetrics().ProbePreprocessBuilds == BuildsBeforeDelta,
				"[Render:ProbeGpu] Removing an unrelated texture changed ready local radiance");
			const auto First = ResyncSuite.Run("two-source-identical-resync-first", {Red,Blue},
				0, true, false, {}, false, 1);
			const auto FirstCaptureMetrics = ResyncSuite.CaptureMetrics();
			const auto FirstDrawMetrics = ResyncSuite.Metrics();
			const auto Settled = ResyncSuite.Run("two-source-identical-resync-settled", {Red,Blue});
			std::size_t ChangedPixels = 0;
			int MaximumDifference = 0;
			std::uint64_t AbsoluteSum = 0;
			for (std::size_t At = 0; At < First.RgbPixels.size(); At += 3) {
				bool Changed = false;
				for (unsigned Channel = 0; Channel < 3; ++Channel) {
					const auto Difference = std::abs(int(First.RgbPixels[At+Channel])-int(Reference.RgbPixels[At+Channel]));
					Changed |= Difference != 0; MaximumDifference = std::max(MaximumDifference,Difference); AbsoluteSum += Difference;
				}
				ChangedPixels += Changed;
			}
			std::ofstream ResyncCsv(Evidence / "ProbeResyncFirstFrame.csv");
			ResyncCsv << "capture_resident,draw_resident,changed_pixels,max_channel_difference,mean_absolute_rgb,capture_probe_builds,draw_probe_builds,capture_texture_creations,capture_uploaded_bytes\n"
				<< FirstCaptureMetrics.ResidentReflectionProbes << ',' << FirstDrawMetrics.ResidentReflectionProbes << ','
				<< ChangedPixels << ',' << MaximumDifference << ',' << double(AbsoluteSum)/First.RgbPixels.size() << ','
				<< FirstCaptureMetrics.ProbePreprocessBuilds << ',' << FirstDrawMetrics.ProbePreprocessBuilds << ','
				<< FirstCaptureMetrics.TextureCreations << ',' << FirstCaptureMetrics.UploadedBytes << '\n' << std::flush;
			Require(bool(ResyncCsv),"[Render:ProbeGpu] Could not retain first-resync evidence");
			Require(FirstCaptureMetrics.ResidentReflectionProbes == 2 && FirstDrawMetrics.ResidentReflectionProbes == 2,
				"[Render:ProbeGpu] Identical-source full resync dropped a ready probe on its first draw");
			Require(First.RgbPixels == Reference.RgbPixels && First.RgbPixels == Settled.RgbPixels,
				"[Render:ProbeGpu] Identical-source full resync changed first-draw radiance before settling");
			// Full resync can reuse identity/revision while replacing source bytes.
			// An exact-source preservation shortcut must reject this changed set.
			ResyncSuite.BluePixelsGreen = true;
			const auto ChangedFirst = ResyncSuite.Run("two-source-changed-bytes-first", {Red,Blue},
				2, true, false, {}, false, 1);
			const auto ChangedFirstColor = Pixel(ChangedFirst,Width/2,Height/2);
			Require(ChangedFirstColor[2] <= ChangedFirstColor[1] + 8,
				"[Render:ProbeGpu] Changed same-identity/revision source displayed stale blue radiance");
			const auto ChangedSettled = ResyncSuite.Run("two-source-changed-bytes-settled", {Red,Blue},2);
			const auto ChangedColor = Pixel(ChangedSettled,Width/2,Height/2);
			Require(ChangedColor[1] > ChangedColor[2] + 35 && ResyncSuite.CaptureMetrics().ResidentReflectionProbes == 2,
				"[Render:ProbeGpu] Changed same-identity/revision bytes failed to rebuild fresh green radiance");
		}
		const auto Outside = Suite.Run("outside-both-volumes", {Red, Blue}, 5);
		Require(Difference(Pixel(Outside, Width / 2, Height / 2), EmptyCenter) <= 8,
			"[Render:ProbeGpu] Local lighting leaked outside both authored volumes");
		auto PriorityRed = Red, PriorityBlue = Blue;
		PriorityRed.Position = PriorityBlue.Position = {0, 0, 0};
		PriorityRed.Priority = 2;
		const auto Priority = Suite.Run("overlap-priority", {PriorityRed, PriorityBlue});
		const auto PriorityColor = Pixel(Priority, Width / 2, Height / 2);
		Require(PriorityColor[0] > PriorityColor[2] + 25,
			"[Render:ProbeGpu] Highest-priority overlapping probe did not dominate");
		Require(Suite.Metrics().ProbePreprocessBuilds == BuildsAfterAdmission,
			"[Render:ProbeGpu] Camera movement, blend, or priority needlessly rebuilt a probe source");
		auto CanceledRed = PriorityRed;
		CanceledRed.Priority += 1;
		Suite.Run("canceled-probe-record-upload", {CanceledRed, PriorityBlue}, 0, false, false, {}, false, 1, true);
		const auto BytesAfterCancel = Suite.CaptureMetrics().ProbeUploadBytes;
		const auto RestoredPriority = Suite.Run("restored-after-canceled-upload", {PriorityRed, PriorityBlue},
			0, false, false, {}, false, 1);
		Require(RestoredPriority.RgbPixels == Priority.RgbPixels,
			"[Render:ProbeGpu] Canceled probe update changed the restored frame");
		Require(Suite.CaptureMetrics().ProbeUploadBytes >= BytesAfterCancel + 2 * 112,
			"[Render:ProbeGpu] Canceled upload left the cycled record backing trusted");
		const auto GlobalOnly = Suite.Run("global-sky-only", {}, 0, false, false, {}, false, 6, false, true);
		const auto GlobalColor = Pixel(GlobalOnly, Width / 2, Height / 2);
		Require(GlobalColor[2] > GlobalColor[0] + 35,
			"[Render:ProbeGpu] Actual global Sky does not illuminate the receiver");
		auto Inside = PriorityRed;
		Inside.Position = {};
		const auto LocalOverGlobal = Suite.Run("local-over-global-sky", {Inside}, 0,
			false, false, {}, false, 6, false, true);
		auto PreviousColor = Pixel(LocalOverGlobal, Width / 2, Height / 2);
		Require(PreviousColor[0] > PreviousColor[2] + 35,
			"[Render:ProbeGpu] Global Sky leaked through a full-weight local source");
		for (unsigned Step = 1; Step <= 16; ++Step) {
			const auto Transition = Suite.Run("local-global-transition-" + std::to_string(Step), {Inside},
				Step * 0.25f, false, false, {}, false, 1, false, true);
			const auto CurrentColor = Pixel(Transition, Width / 2, Height / 2);
			Require(CurrentColor[0] <= PreviousColor[0] + 2 && CurrentColor[2] + 2 >= PreviousColor[2],
				"[Render:ProbeGpu] Local/global transition reverses while moving out of the volume");
			PreviousColor = CurrentColor;
		}
		Require(Difference(PreviousColor, GlobalColor) <= 8,
			"[Render:ProbeGpu] Leaving the volume did not restore actual global Sky IBL");
		Suite.RedRevision = 2;
		PriorityRed.Source = Source(RedImage, 1, 2);
		const auto BuildsBeforeReimport = Suite.Metrics().ProbePreprocessBuilds;
		const auto Reimported = Suite.Run("source-face-reimport", {PriorityRed}, 0, false, false, {}, true);
		const auto ReimportedColor = Pixel(Reimported, Width / 2, Height / 2);
		Require(ReimportedColor[1] > ReimportedColor[0] + 35,
			"[Render:ProbeGpu] Same-identity source reimport left stale probe radiance");
		Require(Suite.Metrics().ProbePreprocessBuilds == BuildsBeforeReimport + 1,
			"[Render:ProbeGpu] Source-face reimport did not rebuild exactly one probe source");
		const auto Resynced = Suite.Run("source-resync", {PriorityRed}, 0, true);
		Require(Resynced.RgbPixels == Reimported.RgbPixels,
			"[Render:ProbeGpu] Full resync changed the settled reimported probe frame");
		const auto Removed = Suite.Run("probe-removed", {});
		Require(Difference(Pixel(Removed, Width / 2, Height / 2), EmptyCenter) <= 8,
			"[Render:ProbeGpu] Removed probe left local light behind");
		const auto Added = Suite.Run("probe-added", {PriorityRed});
		Require(Difference(Pixel(Added, Width / 2, Height / 2), ReimportedColor) <= 8,
			"[Render:ProbeGpu] Re-added probe failed to restore its source radiance");
		const glm::vec3 LargeShift(900000, 0, 0);
		const auto Large = Suite.Run("large-coordinate-room", {PriorityRed}, 0, true, false, LargeShift);
		Require(Difference(Pixel(Large, Width / 2, Height / 2), ReimportedColor) <= 18,
			"[Render:ProbeGpu] Large world coordinates changed local probe lighting beyond float tolerance");

		auto Directional = Probe({12, 1}, {0, 0, 0}, DirectionalSource());
		Directional.HalfSize = {4, 4, 4};
		const auto Unrotated = Suite.Run("directional-unrotated", {Directional}, 0, true, true);
		Directional.Rotation = glm::mat3(glm::rotate(glm::mat4(1), glm::radians(90.0f), glm::vec3(0, 1, 0)));
		const auto Rotated = Suite.Run("directional-rotated", {Directional}, 0, false, true);
		Require(Difference(Pixel(Unrotated, Width / 2, Height / 2), Pixel(Rotated, Width / 2, Height / 2)) > 25,
			"[Render:ProbeGpu] Probe rotation did not redirect the reflection source");
		Directional.Rotation = glm::mat3(1);
		Directional.CaptureOffset = {2.5f, 0, 0};
		const auto Offset = Suite.Run("directional-capture-offset", {Directional}, 0, false, true);
		Require(Difference(Pixel(Unrotated, Width / 2, Height / 2), Pixel(Offset, Width / 2, Height / 2)) > 8,
			"[Render:ProbeGpu] Capture offset did not change box-projected reflection sampling");

		std::vector<RenderReflectionProbeState> Many;
		for (std::uint32_t Index = 0; Index < 16; ++Index) {
			auto Value = Probe({100 + Index, 1}, {static_cast<float>(Index) * 2.0f - 15.0f, 0, 0},
				Source(Index & 1 ? BlueImage : RedImage, 1, Index & 1 ? 1 : Suite.RedRevision));
			Many.push_back(Value);
		}
		Suite.Run("resident-budget-16-authored", Many, 0, true, false, {}, false, 16);
		Suite.Run("resident-budget-shift", Many, 4, false, false, {}, false, 8);
		Require(Suite.Metrics().ProbeArrayBytes <= 4ull * 1024 * 1024 &&
			Suite.Metrics().ResidentReflectionProbes == MaximumResidentReflectionProbes,
			"[Render:ProbeGpu] Sixteen authored probes exceeded or failed twelve-slot residency");
		std::vector<RenderReflectionProbeState> FarPriority;
		for (std::uint32_t Index = 0; Index < 12; ++Index) {
			auto Value = Probe({200 + Index, 1}, {1000.0f + 10.0f * Index, 0, 0}, Source(BlueImage, 1));
			Value.Priority = 10;
			FarPriority.push_back(Value);
		}
		FarPriority.push_back(Probe({220, 1}, {0, 0, 0}, Source(RedImage, 1, Suite.RedRevision)));
		const auto Nearby = Suite.Run("nearby-over-far-priority-residency", FarPriority, 0, true, false, {}, false, 16);
		const auto NearbyColor = Pixel(Nearby, Width / 2, Height / 2);
		Require(NearbyColor[1] > NearbyColor[2] + 35,
			"[Render:ProbeGpu] Distant high-priority probes evicted the only nearby probe");
		const auto Equivalent = [](const EditorViewportFrame &Left, const EditorViewportFrame &Right) {
			if (Left.Width != Right.Width || Left.Height != Right.Height) return false;
			for (std::size_t Index = 0; Index < Left.RgbPixels.size(); ++Index)
				if (std::abs(int(Left.RgbPixels[Index]) - int(Right.RgbPixels[Index])) > 3) return false;
			return true;
		};
		Suite.GlobalOverride = MixedSource(false);
		const auto EncodedGlobal = Suite.Run("encoded-global-reference", {}, 0, true, true, {}, false, 6, false, true);
		Suite.GlobalOverride = MixedSource(true);
		const auto MixedGlobal = Suite.Run("mixed-format-global-ibl", {}, 0, false, true, {}, false, 6, false, true);
		Require(Equivalent(EncodedGlobal, MixedGlobal),
			"[Render:ProbeGpu] Float faces did not match equivalent sRGB in global IBL");
		Suite.GlobalOverride = MixedSource(false);
		const auto EncodedBackground = Suite.Run("encoded-sky-reference", {}, 8, false, true, {}, false, 6, false, true);
		Suite.GlobalOverride = MixedSource(true);
		const auto MixedBackground = Suite.Run("mixed-format-sky-background", {}, 8, false, true, {}, false, 6, false, true);
		Require(Equivalent(EncodedBackground, MixedBackground),
			"[Render:ProbeGpu] Float Sky face was not sampled in linear space");
		Suite.GlobalOverride.reset();
		auto MixedProbe = Probe({500, 1}, {}, MixedSource(false));
		MixedProbe.HalfSize = {20, 20, 20};
		const auto EncodedProbe = Suite.Run("encoded-probe-reference", {MixedProbe}, 0, true, true);
		MixedProbe.Source = MixedSource(true);
		const auto LinearProbe = Suite.Run("mixed-format-local-probe", {MixedProbe}, 0, false, true);
		Require(Equivalent(EncodedProbe, LinearProbe),
			"[Render:ProbeGpu] Mixed-format local source changed equivalent linear radiance");
		for (unsigned Index = 0; Index < ChurnFrames; ++Index) {
			const bool Resized = Index % 37 == 0;
			const bool Full = Resized || Index % 31 == 0;
			if (Resized) Suite.Resize((Index / 37) % 2 ? Width : Width / 2,
				(Index / 37) % 2 ? Height : Height / 2);
			const bool Reimport = !Full && Index % 17 == 0;
			if (Reimport) ++Suite.RedRevision;
			auto Churn = Many;
			for (auto &Value : Churn) if (Value.Source.Faces[0].Texture == RedImage)
				Value.Source = Source(RedImage, 1, Suite.RedRevision);
			if (Index % 8 == 0) Churn.clear();
			Suite.Run("churn-" + std::to_string(Index), std::move(Churn),
				static_cast<float>(static_cast<int>((Index * 7) % 17) - 8), Full, false, {}, Reimport,
				1, false, true, Index % 64 == 0 || Index + 1 == ChurnFrames);
		}
		std::cout << "[Render:ProbeGpu] captures=" << Evidence.string() << " resident="
			<< Suite.Metrics().ResidentReflectionProbes << " updates=" << Suite.Metrics().ProbeUpdates
			<< " churn_frames=" << ChurnFrames << '\n';
	}
}

int main(int ArgumentCount, char **Arguments) {
	try {
		const auto Evidence = ArgumentCount >= 2 ? std::filesystem::path(Arguments[1]) :
			std::filesystem::current_path() / "ReflectionProbeGpuEvidence";
		unsigned ChurnFrames = 0;
		if (ArgumentCount >= 3) {
			const auto Argument = std::string_view(Arguments[2]);
			Require(Argument.starts_with("--churn="), "[Render:ProbeGpu] Expected --churn=N");
			std::size_t Parsed = 0;
			const auto Value = std::stoul(std::string(Argument.substr(8)), &Parsed);
			Require(Parsed == Argument.size() - 8 && Value <= 4096,
				"[Render:ProbeGpu] Churn frames must be within [0,4096]");
			ChurnFrames = static_cast<unsigned>(Value);
		}
		Require(ArgumentCount <= 3, "[Render:ProbeGpu] Too many arguments");
		RunCases(Evidence, ChurnFrames);
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Render:ProbeGpu] " << Error.what() << '\n';
		return 1;
	}
}
