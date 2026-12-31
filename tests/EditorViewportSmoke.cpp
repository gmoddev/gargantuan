#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "render/sdl/SDLGpuMesh.hpp"

#include <SDL3/SDL.h>

#include <cassert>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <format>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <memory>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

using namespace gargantuan;

namespace gargantuan {
	struct EditorViewportRendererTestAccess {
		static void SetVisibilityMode(EditorViewportRenderer &Renderer, RenderVisibilityMode Mode) {
			Renderer.SetVisibilityModeForTesting(Mode);
		}
		static void SetCompactTraversal(EditorViewportRenderer &Renderer, bool Enabled) {
			Renderer.SetCompactTraversalForTesting(Enabled);
		}
		static std::uint64_t CompactTraversalRebuilds(const EditorViewportRenderer &Renderer) {
			return Renderer.GetCompactTraversalRebuildsForTesting();
		}
		static void InjectPaletteUploadFailure(EditorViewportRenderer &Renderer) {
			Renderer.InjectPaletteUploadFailureForTesting();
		}
		static SDLRendererMetrics GetMetrics(EditorViewportRenderer &Renderer) { return Renderer.GetMetricsForTesting(); }
		static void InjectPostResolveFailure(EditorViewportRenderer &Renderer) { Renderer.InjectPostResolveFailureForTesting(); }
	};
}

namespace {
	std::shared_ptr<RenderPublication>
	MakePublication(std::uint32_t Width, std::uint32_t Height, RenderPublicationId Id) {
		auto Publication = std::make_shared<RenderPublication>();
		Publication->Id = Id;
		Publication->FullResync = true;
		Publication->Frame.ViewportWidth = Width;
		Publication->Frame.ViewportHeight = Height;
		return Publication;
	}

	std::shared_ptr<const std::vector<std::uint8_t>>
	SolidPixels(std::uint8_t Red, std::uint8_t Green, std::uint8_t Blue) {
		return std::make_shared<const std::vector<std::uint8_t>>(
			std::initializer_list<std::uint8_t>{Red, Green, Blue, 255}
		);
	}

	RenderUiFrame FullscreenUi(std::uint32_t Width, std::uint32_t Height) {
		RenderUiFrame Ui{Width, Height, 1.0f, {}};
		RenderUiBatch Batch;
		Batch.Vertices = {
			{{0.0f, 0.0f}, {0.0f, 0.0f}, {0.2f, 0.8f, 0.3f, 1.0f}},
			{{static_cast<float>(Width), 0.0f}, {1.0f, 0.0f}, {0.2f, 0.8f, 0.3f, 1.0f}},
			{{static_cast<float>(Width), static_cast<float>(Height)}, {1.0f, 1.0f}, {0.2f, 0.8f, 0.3f, 1.0f}},
			{{0.0f, static_cast<float>(Height)}, {0.0f, 1.0f}, {0.2f, 0.8f, 0.3f, 1.0f}},
		};
		Batch.Indices = {0, 1, 2, 2, 3, 0};
		Ui.Batches.push_back(std::move(Batch));
		return Ui;
	}

	std::shared_ptr<const RenderViewportScene> MakeViewport(
		ObjectId Viewport, std::uint32_t Width, std::uint32_t Height, glm::vec4 Color, float X = 0.0f
	) {
		auto Scene = std::make_shared<RenderViewportScene>();
		Scene->Viewport = Viewport;
		Scene->Width = Width;
		Scene->Height = Height;
		Scene->Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(54.0f),
			static_cast<float>(Width) / Height, 0.1f, 1000.0f);
		Scene->Camera.ViewProjectionMatrix = Scene->Camera.ProjectionMatrix;
		RenderViewportObject Box;
		Box.Visual.Item.Object = {Viewport.Slot + 1000, Viewport.Generation};
		Box.Visual.Item.ModelMatrix = glm::translate(glm::mat4(1.0f), glm::vec3(X, 0.0f, -3.5f));
		Box.Visual.Item.InverseModelMatrix = glm::inverse(Box.Visual.Item.ModelMatrix);
		Box.Visual.Item.Color = Color;
		Box.Visual.Item.CastShadow = false;
		Box.Visual.Material.BaseColorFactor = Color;
		if (Color.a < 1.0f) Box.Visual.Material.OpacityMode = RenderOpacityMode::Transparent;
		Scene->Objects.push_back(Box);
		return Scene;
	}

	RenderUiBatch ViewportQuad(ObjectId Viewport, float X, float Y, float Width, float Height) {
		RenderUiBatch Batch;
		Batch.Viewport = Viewport;
		Batch.Vertices = {
			{{X, Y}, {0, 0}, {1, 1, 1, 1}},
			{{X + Width, Y}, {1, 0}, {1, 1, 1, 1}},
			{{X + Width, Y + Height}, {1, 1}, {1, 1, 1, 1}},
			{{X, Y + Height}, {0, 1}, {1, 1, 1, 1}},
		};
		Batch.Indices = {0, 1, 2, 2, 3, 0};
		return Batch;
	}

	void CheckViewportComposition(bool EnableHdrScene) {
		EditorViewportRenderer Renderer(96, 48, EnableHdrScene);
		if (!EnableHdrScene && Renderer.UsesHdrScene())
			throw std::runtime_error("[Render:ViewportFrame] Direct SDR fallback did not activate");
		auto First = MakePublication(96, 48, 1);
		First->Frame.Environment.EnvironmentColor = {0.02f, 0.02f, 0.45f};
		const ObjectId Left{1, 1};
		const ObjectId Right{2, 1};
		First->Ui = {96, 48, 1.0f, {ViewportQuad(Left, 0, 0, 48, 48), ViewportQuad(Right, 48, 0, 48, 48)}};
		First->Ui.Batches[1].Clip = RenderUiClipRect{72.0f, 0.0f, 24.0f, 48.0f};
		First->Viewports = std::make_shared<const RenderViewportScenes>(RenderViewportScenes{
			MakeViewport(Left, 48, 48, {1, 0, 0, 1}), MakeViewport(Right, 48, 48, {0, 1, 0, 0.65f}),
		});
		const auto Captured = Renderer.Capture(First);
		const auto At = [&](std::size_t X, std::size_t Y, std::size_t Channel) {
			return static_cast<int>(Captured.RgbPixels[(Y * 96 + X) * 3 + Channel]);
		};
		if (At(24, 24, 0) <= At(24, 24, 2) + 30 || At(75, 24, 1) <= At(75, 24, 0) + 25 ||
			At(70, 24, 2) <= At(70, 24, 1) + 40 || At(3, 3, 2) <= At(3, 3, 0) + 40)
			throw std::runtime_error("[Render:ViewportFrame] Independent camera, alpha or clipping readback failed");
		const auto Created = EditorViewportRendererTestAccess::GetMetrics(Renderer);
		if (Created.ViewportFailures || Created.ViewportRenders != 2 ||
			Created.ViewportTargetBytes != 2 * 48 * 48 * 8)
			throw std::runtime_error("[Render:ViewportFrame] Native target budget differs from the expected two views");

		auto Next = std::make_shared<RenderPublication>();
		Next->Id = 2;
		Next->BaseId = 1;
		Next->Frame = First->Frame;
		if (Renderer.Capture(Next).RgbPixels != Captured.RgbPixels ||
			EditorViewportRendererTestAccess::GetMetrics(Renderer).ViewportRenders != 2)
			throw std::runtime_error("[Render:ViewportFrame] Static viewport image did not reuse its targets");
		auto Cleared = std::make_shared<RenderPublication>();
		Cleared->Id = 3;
		Cleared->BaseId = 2;
		Cleared->Frame = First->Frame;
		Cleared->UiChanged = true;
		Cleared->Viewports = std::make_shared<const RenderViewportScenes>();
		const auto ClearedFrame = Renderer.Capture(Cleared);
		if (EditorViewportRendererTestAccess::GetMetrics(Renderer).ViewportTargetBytes != 0 ||
			ClearedFrame.RgbPixels == Captured.RgbPixels)
			throw std::runtime_error("[Render:ViewportFrame] Hidden view retained pixels or GPU targets");
	}

	void CheckAsyncReadback() {
		EditorViewportRenderer Renderer(96, 48);
		auto First = MakePublication(96, 48, 1);
		First->Frame.Environment.EnvironmentColor = {1, 0, 0};
		auto Second = MakePublication(96, 48, 2);
		Second->Frame.Environment.EnvironmentColor = {0, 1, 0};
		auto Third = MakePublication(96, 48, 3);
		Third->Frame.Environment.EnvironmentColor = {0, 0, 1};
		const ObjectId Left{1, 1}, Right{2, 1};
		Third->Ui = {96, 48, 1.0f, {ViewportQuad(Left, 0, 0, 48, 48), ViewportQuad(Right, 48, 0, 48, 48)}};
		Third->Viewports = std::make_shared<const RenderViewportScenes>(RenderViewportScenes{
			MakeViewport(Left, 48, 48, {1, 0, 0, 1}), MakeViewport(Right, 48, 48, {0, 1, 0, 0.65f}),
		});
		const RenderMeshIdentity ChurnMesh{98000, 1, RenderMeshDomain::Scene};
		const RenderTextureIdentity ChurnTexture{98000, 1};
		auto Vertices = std::make_shared<std::vector<RenderVertex>>(3);
		(*Vertices)[0].Position = {-.5f, -.5f, 0}; (*Vertices)[1].Position = {.5f, -.5f, 0}; (*Vertices)[2].Position = {0, .5f, 0};
		const auto Indices = std::make_shared<const std::vector<std::uint32_t>>(std::initializer_list<std::uint32_t>{0, 1, 2});
		const RenderBounds Bounds{glm::vec3(-.5f), glm::vec3(.5f)};
		auto Overlay = ViewportQuad({}, 40, 16, 16, 16);
		Overlay.Texture = ChurnTexture;
		Third->Ui.Batches.push_back(std::move(Overlay));
		for (const auto &Publication : {First, Second, Third}) {
			Publication->MeshCreates.push_back({ChurnMesh, 1, 1, Vertices, Indices, Bounds});
			Publication->TextureCreates.push_back({ChurnTexture, 1, 1, 1, RenderTextureFormat::Rgba8Unorm, SolidPixels(255, 0, 0)});
		}
		const auto A = Renderer.TrySubmitPresentation(First);
		const auto B = Renderer.TrySubmitPresentation(Second);
		const auto C = Renderer.TrySubmitPresentation(Third);
		const auto BeforeChurn = EditorViewportRendererTestAccess::GetMetrics(Renderer);
		RenderProjection Semantic;
		(void)Semantic.Apply(*Third);
		std::shared_ptr<RenderPublication> Churn;
		std::shared_ptr<const std::vector<RenderVertex>> FinalVertices = Vertices;
		for (std::uint64_t Revision = 2; Revision <= 9; ++Revision) {
			Churn = std::make_shared<RenderPublication>();
			Churn->Id = Revision + 2; Churn->BaseId = Churn->Id - 1; Churn->Frame = Third->Frame;
			auto ChangedVertices = std::make_shared<std::vector<RenderVertex>>(*Vertices);
			(*ChangedVertices)[0].Position.z = -static_cast<float>(Revision) * .01f;
			FinalVertices = ChangedVertices;
			Churn->MeshVertexUpdates.push_back({ChurnMesh, Revision, 0, FinalVertices, Bounds});
			Churn->TextureUpdates.push_back({ChurnTexture, Revision, 0, 0, 1, 1,
				SolidPixels(static_cast<std::uint8_t>(255 - Revision * 25), static_cast<std::uint8_t>(Revision * 25), 0)});
			(void)Semantic.Apply(*Churn);
			if (Renderer.TrySubmitPresentation(Churn))
				throw std::runtime_error("[Renderer:AsyncReadback] Full ring admitted resource churn");
		}
		const auto AfterChurn = EditorViewportRendererTestAccess::GetMetrics(Renderer);
		if (!A || !B || !C || Renderer.GetReadbackMetrics().Pending != 3 || Renderer.GetReadbackMetrics().SkippedBusy != 8 ||
			!Renderer.GetPresentationReadiness().RequiresFullResync ||
			BeforeChurn.UploadedBytes != AfterChurn.UploadedBytes || BeforeChurn.TransferBufferCreations != AfterChurn.TransferBufferCreations ||
			Semantic.GetLastPublicationId() != Churn->Id ||
			Renderer.GetReadbackMetrics().SynchronousWaits != 0)
			throw std::runtime_error("[Renderer:AsyncReadback] Busy semantic updates queued native resource work");
		bool RejectedDelta = false;
		try { (void)Renderer.CaptureBgra(Churn); } catch (const std::logic_error &) { RejectedDelta = true; }
		if (!RejectedDelta) throw std::runtime_error("[Renderer:AsyncReadback] Explicit capture accepted a broken native delta chain");
		const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
		std::uint64_t LastCompleted = 0;
		std::vector<std::uint8_t> BeforeGapPixels;
		while (Renderer.GetReadbackMetrics().Pending) {
			if (const auto Complete = Renderer.TakeLatestPresentation()) {
				if (Complete->Ticket.Sequence <= LastCompleted || Complete->Capture.GpuReadbackWait.count())
					throw std::runtime_error("[Renderer:AsyncReadback] Completion regressed or waited");
				LastCompleted = Complete->Ticket.Sequence;
				if (LastCompleted == C->Sequence)
					BeforeGapPixels.assign(Complete->Capture.BgraPixels.begin(), Complete->Capture.BgraPixels.end());
			}
			if (std::chrono::steady_clock::now() >= Deadline) throw std::runtime_error("[Renderer:AsyncReadback] Busy fences did not drain");
			SDL_Delay(1);
		}
		if (LastCompleted != C->Sequence || !Renderer.GetPresentationReadiness().RequiresFullResync)
			throw std::runtime_error("[Renderer:AsyncReadback] Completion lost its latest identity or gap state");
		auto Full = std::make_shared<RenderPublication>(*Third);
		Full->Id = 12; Full->MeshCreates.front().VertexRevision = 9;
		Full->MeshCreates.front().Vertices = FinalVertices;
		Full->TextureCreates.front().Revision = 9; Full->TextureCreates.front().Pixels = SolidPixels(30, 225, 0);
		const auto Resumed = Renderer.TrySubmitPresentation(Full);
		(void)Renderer.CaptureBgra(Full); // explicit fixture barrier, counted separately
		const auto ResumedFrame = Renderer.TakeLatestPresentation();
		std::vector<std::uint8_t> ResumedPixels;
		if (ResumedFrame) ResumedPixels.assign(ResumedFrame->Capture.BgraPixels.begin(), ResumedFrame->Capture.BgraPixels.end());
		EditorViewportRenderer Fresh(96, 48);
		const auto Reference = Fresh.CaptureBgra(Full);
		if (!Resumed || !ResumedFrame || ResumedFrame->Ticket.Sequence != Resumed->Sequence ||
			Renderer.GetPresentationReadiness().RequiresFullResync ||
			BeforeGapPixels.empty() || ResumedPixels == BeforeGapPixels ||
			ResumedPixels != std::vector<std::uint8_t>(Reference.BgraPixels.begin(), Reference.BgraPixels.end()))
			throw std::runtime_error("[Renderer:AsyncReadback] Full resync recovery differs from a fresh multi-view scene");

		auto Fifth = std::make_shared<RenderPublication>();
		Fifth->Id = 13; Fifth->BaseId = 12; Fifth->Frame = Third->Frame;
		if (!Renderer.TrySubmitPresentation(Fifth))
			throw std::runtime_error("[Renderer:AsyncReadback] Busy-frame publication delta was lost");
		for (std::uint32_t Index = 0; Index < 3; ++Index) {
			const std::uint32_t Width = 80 - Index * 16, Height = 40 - Index * 8;
			Renderer.Resize(Width, Height);
			auto Resized = MakePublication(Width, Height, 14 + Index);
			const auto Ticket = Renderer.TrySubmitPresentation(Resized);
			if (static_cast<bool>(Ticket) != (Index < 2))
				throw std::runtime_error("[Renderer:AsyncReadback] Resize reused an incomplete slot or grew the ring");
		}
		const auto BeforeDrain = Renderer.GetReadbackMetrics();
		if (BeforeDrain.Pending != 3 || BeforeDrain.Cancelled != 3 || BeforeDrain.PeakPending != 3 ||
			BeforeDrain.PeakStagingBytes > 4ull * 96 * 48 * 4)
			throw std::runtime_error("[Renderer:AsyncReadback] Cross-generation staging is not bounded");
		(void)Renderer.CaptureBgra(MakePublication(48, 24, 16));
		if (Renderer.TakeLatestPresentation() || Renderer.GetReadbackMetrics().Pending)
			throw std::runtime_error("[Renderer:AsyncReadback] Cancelled dimensions escaped into presentation");

		const auto Submitted = EditorViewportRendererTestAccess::GetMetrics(Renderer).FramesSubmitted;
		EditorViewportRendererTestAccess::InjectPostResolveFailure(Renderer);
		bool Failed = false;
		try { (void)Renderer.TrySubmitPresentation(MakePublication(48, 24, 17)); }
		catch (const std::runtime_error &) { Failed = true; }
		if (!Failed || Renderer.GetReadbackMetrics().Pending ||
			EditorViewportRendererTestAccess::GetMetrics(Renderer).FramesSubmitted != Submitted)
			throw std::runtime_error("[Renderer:AsyncReadback] Aborted recording committed submitted state");
		auto Recovered = MakePublication(48, 24, 18);
		const auto Ticket = Renderer.TrySubmitPresentation(Recovered);
		(void)Renderer.CaptureBgra(Recovered);
		const auto Recovery = Renderer.TakeLatestPresentation();
		if (!Ticket || !Recovery || Recovery->Ticket.Sequence != Ticket->Sequence || Renderer.GetReadbackMetrics().Pending)
			throw std::runtime_error("[Renderer:AsyncReadback] Recording abort did not recover");
		// Deliberately destroy with submitted work still owned; the explicit final
		// device-retirement boundary must not free an in-flight fence or staging.
		if (!Renderer.TrySubmitPresentation(Recovered)) throw std::runtime_error("[Renderer:AsyncReadback] Final submit failed");
		const auto Metrics = Renderer.GetReadbackMetrics();
		std::cout << "[Renderer:AsyncReadback] Submitted=" << Metrics.Submitted << " Completed=" << Metrics.Completed
			<< " Dropped=" << Metrics.Dropped << " Busy=" << Metrics.SkippedBusy << " Cancelled=" << Metrics.Cancelled
			<< " Pending=" << Metrics.Pending << " PeakPending=" << Metrics.PeakPending
			<< " StagingBytes=" << Metrics.StagingBytes << " PeakStagingBytes=" << Metrics.PeakStagingBytes
			<< " CompletionLatencyUs=" << Metrics.LastCompletionLatencyUs << " FrameAgeUs=" << Metrics.LastFrameAgeUs
			<< " FencePolls=" << Metrics.FencePolls << " ExplicitWaits=" << Metrics.SynchronousWaits
			<< " ExplicitWaitUs=" << Metrics.SynchronousWaitUs << '\n';
	}

	void RunViewportWorkloads() {
		constexpr std::uint32_t SurfaceWidth = 640;
		constexpr std::uint32_t SurfaceHeight = 360;
		constexpr std::size_t Frames = 240;
		struct Workload {
			const char *Name;
			std::size_t Count;
			bool Animated;
			bool Resizing;
			bool Turnover;
			std::size_t Visible = Count;
		};
		for (const auto &Load : {
			Workload{"gameplay", 0, false, false, false}, Workload{"one-static", 1, false, false, false},
			Workload{"eight-static", 8, false, false, false}, Workload{"mostly-hidden", 8, false, false, false, 1},
			Workload{"eight-animated", 8, true, false, false}, Workload{"resize", 4, false, true, false},
			Workload{"turnover", 8, false, false, true},
		}) {
			SDLRenderer Renderer(Vector2(SurfaceWidth, SurfaceHeight), SDLRendererOptions{
				.Offscreen = true, .WaitForGpuCompletion = true,
			});
			std::uint64_t PeakBytes = 0;
			const auto WorldCamera = MakeViewport({2000, 1}, SurfaceWidth, SurfaceHeight, {1, 1, 1, 1})->Camera;
			const auto Start = std::chrono::steady_clock::now();
			for (std::size_t Index = 0; Index < Frames; ++Index) {
				auto Publication = MakePublication(SurfaceWidth, SurfaceHeight, Index + 1);
				Publication->Frame.Camera = WorldCamera;
				if (Index == 0) {
					for (std::uint32_t Object = 0; Object < 24; ++Object) {
						const auto Item = MakeViewport({3000 + Object, 1}, 96, 96, {0.6f, 0.6f, 0.6f, 1.0f},
							static_cast<float>(Object) / 8.0f - 1.5f);
						Publication->Creates.push_back(Item->Objects.front().Visual);
					}
				} else {
					Publication->FullResync = false;
					Publication->BaseId = Index;
				}
				const bool Turned = Load.Turnover && Index % 12 == 0;
				if (Index == 0 || Turned) {
					Publication->UiChanged = true;
					Publication->Ui = {SurfaceWidth, SurfaceHeight, 1.0f, {}};
					for (std::size_t View = 0; View < Load.Visible; ++View) {
						const ObjectId Id{static_cast<std::uint32_t>(View + 1),
							Load.Turnover ? static_cast<std::uint32_t>(Index / 12 + 1) : 1u};
						Publication->Ui.Batches.push_back(ViewportQuad(Id,
							static_cast<float>(View % 4) * 150, static_cast<float>(View / 4) * 140, 128, 108));
					}
				}
				if (Index == 0 || Turned || ((Load.Animated || Load.Resizing) && Index % 2 == 0)) {
					RenderViewportScenes Scenes;
					for (std::size_t View = 0; View < Load.Count; ++View) {
						const ObjectId Id{static_cast<std::uint32_t>(View + 1),
							Load.Turnover ? static_cast<std::uint32_t>(Index / 12 + 1) : 1u};
						const std::uint32_t Width = Load.Resizing ? 96 + static_cast<std::uint32_t>(Index % 50) : 128;
						Scenes.push_back(MakeViewport(Id, Width, 108, {0.9f, 0.2f, 0.1f, 1.0f},
							Load.Animated ? static_cast<float>(Index % 50) / 50 : 0.0f));
					}
					Publication->Viewports = std::make_shared<const RenderViewportScenes>(std::move(Scenes));
				}
				Renderer.Draw(Publication);
				PeakBytes = std::max(PeakBytes, Renderer.GetMetrics().ViewportTargetBytes);
			}
			const auto &Metrics = Renderer.GetMetrics();
			const auto Elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
				std::chrono::steady_clock::now() - Start).count();
			std::cout << "[Render:ViewportWorkload] " << Load.Name << " frames=" << Metrics.FramesSubmitted
				<< " elapsed_us=" << Elapsed << " secondary_cpu_ns=" << Metrics.CpuViewportNanoseconds
				<< " submit_ns=" << Metrics.CpuSubmissionNanoseconds << " gpu_wait_ns=" << Metrics.GpuCompletionWaitNanoseconds
				<< " renders=" << Metrics.ViewportRenders << " failures=" << Metrics.ViewportFailures
				<< " target_peak_bytes=" << PeakBytes << " allocations=" << Metrics.ViewportTargetAllocations
				<< " releases=" << Metrics.ViewportTargetReleases << '\n';
			if (Metrics.FramesSubmitted != Frames || Metrics.ViewportFailures ||
				Metrics.ViewportRenders > 2 * Frames ||
				(Load.Visible < Load.Count && (Metrics.ViewportRenders != Load.Visible ||
					Metrics.ViewportTargetAllocations != Load.Visible || PeakBytes != Load.Visible * 128 * 108 * 8)))
				throw std::runtime_error(std::string("Unexpected viewport work or failure in ") + Load.Name);
		}
	}

	std::size_t CenterPixel(std::uint32_t Width, std::uint32_t Height) {
		return (static_cast<std::size_t>(Height / 2) * Width + Width / 2) * 3;
	}

	int DisplayByte(double Linear, double Exposure, bool Reinhard = false) {
		const auto Value = Linear * Exposure;
		const auto Mapped = Reinhard ? Value / (Value + 1.0) : std::clamp((Value * (2.51 * Value + 0.03)) /
			(Value * (2.43 * Value + 0.59) + 0.14), 0.0, 1.0);
		const auto Encoded = Mapped <= 0.0031308 ? Mapped * 12.92 : 1.055 * std::pow(Mapped, 1.0 / 2.4) - 0.055;
		return static_cast<int>(std::lround(Encoded * 255.0));
	}

	std::shared_ptr<RenderPublication> MaterialScene(RenderPublicationId Id, RenderMaterialState Material) {
		auto Publication = MakePublication(64, 64, Id);
		auto &Camera = Publication->Frame.Camera;
		Camera.Position = {0.0f, 0.0f, 3.0f};
		Camera.ViewMatrix = glm::lookAtRH(Camera.Position, glm::vec3(0.0f), glm::vec3(0, 1, 0));
		Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(45.0f), 1.0f, 0.1f, 10.0f);
		Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
		Publication->Frame.Environment.EnvironmentColor = glm::vec3(0.0f);
		Publication->Frame.Environment.SunDirection = {0.0f, 0.0f, 1.0f};
		Publication->Frame.Environment.SunIntensity = 0.0f;
		Publication->Frame.Environment.AmbientColor = glm::vec3(1.0f);
		Publication->EnvironmentChanged = true;
		const RenderMeshIdentity Mesh{100, 1};
		auto Vertices = std::make_shared<const std::vector<RenderVertex>>(std::initializer_list<RenderVertex>{
			{{-1, -1, 0}, {0, 0, 1}, {1, 0, 0, 1}, {0.5f, 0.5f}},
			{{1, -1, 0}, {0, 0, 1}, {1, 0, 0, 1}, {0.5f, 0.5f}},
			{{1, 1, 0}, {0, 0, 1}, {1, 0, 0, 1}, {0.5f, 0.5f}},
			{{-1, 1, 0}, {0, 0, 1}, {1, 0, 0, 1}, {0.5f, 0.5f}},
		});
		auto Indices = std::make_shared<const std::vector<std::uint32_t>>(
			std::initializer_list<std::uint32_t>{0, 1, 2, 0, 2, 3});
		Publication->MeshCreates.push_back({
			.Mesh = Mesh, .TopologyRevision = 1, .VertexRevision = 1,
			.Vertices = Vertices, .Indices = Indices, .Bounds = {{-1, -1, 0}, {1, 1, 0}},
		});
		RenderItem Item;
		Item.Object = {90, 1};
		Item.CastShadow = false;
		Publication->Creates.push_back({.Item = Item, .Mesh = Mesh, .Material = Material});
		return Publication;
	}

	void CheckMeshResync() {
		const auto Require = [](bool Condition, const char *Message) {
			if (!Condition) throw std::runtime_error(std::string("[Renderer:MeshResync] ") + Message);
		};
		RenderMaterialState Material;
		Material.DoubleSided = true;
		auto Initial = MaterialScene(1, Material);
		auto Large = std::make_shared<std::vector<RenderVertex>>(*Initial->MeshCreates.front().Vertices);
		Large->resize(65536, Large->front());
		Initial->MeshCreates.front().Vertices = Large;
		const auto Original = Initial->MeshCreates.front();
		const SDLMeshCreateWitness Witness(Original);
		Require(Witness.Matches(Original), "exact immutable source did not match");
		auto Changed = Original;
		++Changed.Mesh.Generation; Require(!Witness.Matches(Changed), "generation change retained");
		Changed = Original; ++Changed.TopologyRevision; Require(!Witness.Matches(Changed), "topology revision retained");
		Changed = Original; ++Changed.VertexRevision; Require(!Witness.Matches(Changed), "vertex revision retained");
		Changed = Original; Changed.Vertices = std::make_shared<const std::vector<RenderVertex>>(*Original.Vertices);
		Require(!Witness.Matches(Changed), "new equal vertex backing retained");
		Changed = Original; Changed.Indices = std::make_shared<const std::vector<std::uint32_t>>(*Original.Indices);
		Require(!Witness.Matches(Changed), "new equal index backing retained");
		Changed = Original; Changed.Indices.reset();
		Changed.Indices16 = std::make_shared<const std::vector<std::uint16_t>>(std::initializer_list<std::uint16_t>{0,1,2,0,2,3});
		Require(!Witness.Matches(Changed), "index format change retained");
		Changed = Original; Changed.Bounds.Maximum.x += .1f;
		Require(!Witness.Matches(Changed), "changed bounds retained");
		Changed = Original; Changed.SkinInfluences = std::make_shared<const std::vector<RenderSkinInfluence>>(Large->size());
		Changed.Skeleton.Bytes[0] = 1; Changed.SkeletonJointCount = 1;
		const SDLMeshCreateWitness SkinWitness(Changed);
		Require(SkinWitness.Matches(Changed) && !Witness.Matches(Changed), "skin witness mismatch");
		auto SkinChanged = Changed; SkinChanged.Skeleton.Bytes[0] = 2;
		Require(!SkinWitness.Matches(SkinChanged), "skeleton identity change retained");
		SkinChanged = Changed; ++SkinChanged.SkeletonJointCount;
		Require(!SkinWitness.Matches(SkinChanged), "skeleton extent change retained");
		SkinChanged = Changed; SkinChanged.SkinInfluences = std::make_shared<const std::vector<RenderSkinInfluence>>(Large->size());
		Require(!SkinWitness.Matches(SkinChanged), "skin backing change retained");
		Changed = Original; Changed.TerrainBlend = std::make_shared<const RenderTerrainBlend>();
		const SDLMeshCreateWitness BlendWitness(Changed);
		Require(BlendWitness.Matches(Changed) && !Witness.Matches(Changed), "terrain blend witness mismatch");
		auto BlendChanged = Changed;
		auto NewBlend = std::make_shared<RenderTerrainBlend>(*Changed.TerrainBlend);
		NewBlend->MaterialField = std::make_shared<const std::vector<std::uint8_t>>(1, 0);
		BlendChanged.TerrainBlend = NewBlend;
		Require(!BlendWitness.Matches(BlendChanged), "material-field backing change retained");
		auto Ephemeral = Original;
		Ephemeral.Vertices = std::make_shared<const std::vector<RenderVertex>>(*Original.Vertices);
		const SDLMeshCreateWitness Expiring(Ephemeral);
		Ephemeral.Vertices.reset();
		Require(Expiring.Vertices.expired() && !Expiring.Matches(Original), "expired weak input retained");

		auto Dynamic = Original;
		Dynamic.Mesh = {101, 1};
		Dynamic.Vertices = std::make_shared<const std::vector<RenderVertex>>(
			Original.Vertices->begin(), Original.Vertices->begin() + 4);
		Initial->MeshCreates.push_back(Dynamic);
		EditorViewportRenderer Renderer(64, 64);
		RenderPublicationId Id = 1;
		auto Current = Initial;
		const auto CheckCreation = [&](const SDLRendererMetrics &Before, unsigned Count) {
			const auto After = EditorViewportRendererTestAccess::GetMetrics(Renderer);
			Require(After.VertexBufferCreations == Before.VertexBufferCreations + Count &&
				After.IndexBufferCreations == Before.IndexBufferCreations + Count,
				"full resync recreated an unchanged mesh or retained a changed mesh");
		};
		const auto ReferencePixels = [&](const auto &Full, const auto &Pixels) {
			EditorViewportRenderer Fresh(64, 64);
			Require(Fresh.Capture(Full).RgbPixels == Pixels, "recovered image differs from fresh complete state");
		};
		auto OriginalPixels = Renderer.Capture(Current).RgbPixels;
		for (unsigned Cycle = 0; Cycle < 3; ++Cycle) {
			for (unsigned Slot = 0; Slot < 3; ++Slot) {
				auto Next = std::make_shared<RenderPublication>(*Current); Next->Id = ++Id;
				auto &Moving = Next->MeshCreates.back(); ++Moving.VertexRevision;
				Moving.Vertices = std::make_shared<const std::vector<RenderVertex>>(*Moving.Vertices);
				const auto Before = EditorViewportRendererTestAccess::GetMetrics(Renderer);
				Require(bool(Renderer.TrySubmitPresentation(Next)), "free recovery slot was not admitted");
				CheckCreation(Before, 1); Current = std::move(Next);
			}
			const auto BeforeBusy = EditorViewportRendererTestAccess::GetMetrics(Renderer);
			Require(!Renderer.TrySubmitPresentation(Current), "full ring admitted a fourth image");
			Require(EditorViewportRendererTestAccess::GetMetrics(Renderer).UploadedBytes == BeforeBusy.UploadedBytes,
				"busy attempt uploaded geometry");
			auto Full = std::make_shared<RenderPublication>(*Current); Full->Id = ++Id;
			++Full->MeshCreates.back().VertexRevision;
			const auto Before = EditorViewportRendererTestAccess::GetMetrics(Renderer);
			const auto Pixels = Renderer.Capture(Full).RgbPixels; // explicit fixture barrier, not routine presentation
			CheckCreation(Before, 1); ReferencePixels(Full, Pixels);
			(void)Renderer.TakeLatestPresentation();
			Require(!Renderer.GetReadbackMetrics().Pending && !Renderer.GetPresentationReadiness().RequiresFullResync,
				"full recovery did not retire the fixed ring");
			Current = std::move(Full);
		}
		const auto Replace = [&](auto Mutate) {
			auto Full = std::make_shared<RenderPublication>(*Current); Full->Id = ++Id;
			Mutate(*Full);
			const auto Before = EditorViewportRendererTestAccess::GetMetrics(Renderer);
			const auto Pixels = Renderer.Capture(Full).RgbPixels;
			CheckCreation(Before, 1); ReferencePixels(Full, Pixels); Current = std::move(Full);
		};
		Replace([](auto &Full) { auto &Mesh = Full.MeshCreates.front(); ++Mesh.VertexRevision; });
		Replace([](auto &Full) { auto &Mesh = Full.MeshCreates.front();
			Mesh.Vertices = std::make_shared<const std::vector<RenderVertex>>(*Mesh.Vertices); });
		Replace([](auto &Full) { ++Full.MeshCreates.front().Mesh.Generation;
			Full.Creates.front().Mesh = Full.MeshCreates.front().Mesh; });
		auto Removed = std::make_shared<RenderPublication>(*Current); Removed->Id = ++Id;
		Removed->MeshCreates.erase(Removed->MeshCreates.begin()); Removed->Creates.clear();
		auto Before = EditorViewportRendererTestAccess::GetMetrics(Renderer);
		const auto RemovedPixels = Renderer.Capture(Removed).RgbPixels;
		CheckCreation(Before, 0);
		Require(RemovedPixels != OriginalPixels, "removed mesh remained visible");
		auto Restored = std::make_shared<RenderPublication>(*Current); Restored->Id = ++Id;
		Before = EditorViewportRendererTestAccess::GetMetrics(Renderer);
		OriginalPixels = Renderer.Capture(Restored).RgbPixels;
		CheckCreation(Before, 1); Current = Restored;
		auto Delta = std::make_shared<RenderPublication>();
		Delta->Id = ++Id; Delta->BaseId = Current->Id; Delta->Frame = Current->Frame;
		auto MovedVertices = std::make_shared<std::vector<RenderVertex>>(*Current->MeshCreates.front().Vertices);
		for (auto &Vertex : *MovedVertices) Vertex.Position.x += 6.f;
		auto Bounds = Current->MeshCreates.front().Bounds; Bounds.Minimum.x += 6.f; Bounds.Maximum.x += 6.f;
		Delta->MeshVertexUpdates.push_back({Current->MeshCreates.front().Mesh,
			Current->MeshCreates.front().VertexRevision + 1, 0, MovedVertices, Bounds});
		Require(Renderer.Capture(Delta).RgbPixels != OriginalPixels, "partial vertex update did not affect visible pixels");
		auto Rewind = std::make_shared<RenderPublication>(*Current); Rewind->Id = ++Id;
		Before = EditorViewportRendererTestAccess::GetMetrics(Renderer);
		Require(Renderer.Capture(Rewind).RgbPixels == OriginalPixels, "old backing was reused after a partial vertex update");
		CheckCreation(Before, 1);
		std::cout << "[Renderer:MeshResync] Weak witness denials, three busy recoveries, per-mesh retention and vertex retry passed\n";
	}

	void CheckCompactTraversal(RenderVisibilityMode Mode = RenderVisibilityMode::Linear) {
		constexpr unsigned Width = 64, Height = 64;
		EditorViewportRenderer Legacy(Width, Height, false), Compact(Width, Height, false);
		EditorViewportRendererTestAccess::SetCompactTraversal(Legacy, false);
		EditorViewportRendererTestAccess::SetCompactTraversal(Compact, true);
		if (Mode!=RenderVisibilityMode::Linear) {
			EditorViewportRendererTestAccess::SetCompactTraversal(Compact,false);
			EditorViewportRendererTestAccess::SetVisibilityMode(Compact,Mode);
		}
		RenderMaterialState Red;
		Red.DoubleSided = true; Red.BaseColorFactor = {1, 0, 0, 1};
		auto Initial = MaterialScene(1, Red);
		auto Green = Initial->Creates.front(); Green.Item.Object = {91, 1}; Green.Material.BaseColorFactor = {0, 1, 0, 1};
		Initial->Creates.push_back(Green);
		auto Culled = Green; Culled.Item.Object = {92, 1};
		Culled.Item.ModelMatrix[3].x = 20; Culled.Item.InverseModelMatrix[3].x = -20;
		Initial->Creates.push_back(Culled);
		if (Mode!=RenderVisibilityMode::Linear) {
			auto Transparent=Green; Transparent.Item.Object={94,1};
			Transparent.Item.ModelMatrix[3].z=.1f; Transparent.Item.InverseModelMatrix[3].z=-.1f;
			Transparent.Material.OpacityMode=RenderOpacityMode::Transparent;
			Transparent.Material.BaseColorFactor={0,0,1,.25f}; Initial->Creates.push_back(Transparent);
		}
		const auto Pair = [&](const std::shared_ptr<RenderPublication> &Publication, std::uint64_t Rebuilds, const char *Stage) {
			const auto Ordinary = Legacy.Capture(Publication), Cached = Compact.Capture(Publication);
			if (Ordinary.Width != Cached.Width || Ordinary.Height != Cached.Height || Ordinary.RgbPixels != Cached.RgbPixels)
				throw std::runtime_error(std::format("[Renderer:Compact] {} differs from ordinary traversal pixels", Stage));
			if (EditorViewportRendererTestAccess::CompactTraversalRebuilds(Legacy) != 0 ||
				EditorViewportRendererTestAccess::CompactTraversalRebuilds(Compact) != Rebuilds)
				throw std::runtime_error(std::format("[Renderer:Compact] {} did not exercise the expected traversal/cache path", Stage));
			if (Mode==RenderVisibilityMode::Indexed && !EditorViewportRendererTestAccess::GetMetrics(Compact).Visibility.UsedIndex)
				throw std::runtime_error("[Renderer:Visibility] Pixel control did not exercise indexed native discovery");
			std::cout << "[Renderer:Compact] stage=" << Stage << " mode=" << unsigned(Mode)
				<< " pixels=exact rebuilds=" << Rebuilds << '\n';
			return Ordinary;
		};
		const auto Delta = [&](RenderPublicationId Id) {
			auto Value = std::make_shared<RenderPublication>();
			Value->Id = Id; Value->BaseId = Id - 1; Value->Frame = Initial->Frame;
			return Value;
		};
		const auto First = Pair(Initial, 1, "initial-coplanar");
		const auto Center = CenterPixel(Width, Height);
		const auto RedWins = int(First.RgbPixels[Center]) > int(First.RgbPixels[Center + 1]) + 40;
		const auto GreenWins = int(First.RgbPixels[Center + 1]) > int(First.RgbPixels[Center]) + 40;
		if (!RedWins && !GreenWins) throw std::runtime_error("[Renderer:Compact] Coplanar controls did not draw distinct colors");
		if (Pair(Delta(2), 1, "empty").RgbPixels != First.RgbPixels)
			throw std::runtime_error("[Renderer:Compact] Empty publication changed coplanar pixels");
		auto Winner = Initial->Creates[RedWins ? 0 : 1];
		Winner.Material.BaseColorFactor = {0, 0, 1, 1};
		auto Material = Delta(3);
		Material->Updates.push_back({Winner.Item.Object, RenderUpdateDomain::Material,
			Winner.Item, Winner.Mesh, Winner.Material, Winner.Visible, Winner.Primitives});
		const auto Blue = Pair(Material, 1, "material-update");
		if (int(Blue.RgbPixels[Center + 2]) <= std::max(int(Blue.RgbPixels[Center]), int(Blue.RgbPixels[Center + 1])) + 40)
			throw std::runtime_error("[Renderer:Compact] Retained traversal did not expose the current winner material");
		Winner.Item.ModelMatrix[3].x = 20; Winner.Item.InverseModelMatrix[3].x = -20;
		auto Moved = Delta(4);
		Moved->Updates.push_back({Winner.Item.Object, RenderUpdateDomain::Transform,
			Winner.Item, Winner.Mesh, Winner.Material, Winner.Visible, Winner.Primitives});
		if (Pair(Moved, 1, "transform-and-cull").RgbPixels == Blue.RgbPixels)
			throw std::runtime_error("[Renderer:Compact] Transform/cull control did not change the image");
		auto Added = Delta(5);
		auto Yellow = Green; Yellow.Item.Object = {93, 1}; Yellow.Material.BaseColorFactor = {1, 1, 0, 1};
		Added->Creates.push_back(Yellow);
		(void)Pair(Added, 2, "create");
		auto Removed = Delta(6);
		for (const auto &Object : Initial->Creates) Removed->Removes.push_back({Object.Item.Object});
		Removed->Removes.push_back({Yellow.Item.Object});
		const auto Empty = Pair(Removed, 3, "remove");
		for (unsigned Channel = 0; Channel < 3; ++Channel)
			if (Empty.RgbPixels[Center + Channel] > 3)
				throw std::runtime_error("[Renderer:Compact] Removed objects retained center pixels");
		auto Replacement = Delta(7);
		auto Magenta = Initial->Creates[RedWins ? 0 : 1];
		++Magenta.Item.Object.Generation; Magenta.Material.BaseColorFactor = {1, 0, 1, 1};
		Replacement->Creates.push_back(Magenta);
		const auto Replaced = Pair(Replacement, 4, "generation-replacement");
		if (int(Replaced.RgbPixels[Center]) <= int(Replaced.RgbPixels[Center + 1]) + 40 ||
			int(Replaced.RgbPixels[Center + 2]) <= int(Replaced.RgbPixels[Center + 1]) + 40)
			throw std::runtime_error("[Renderer:Compact] Replacement generation did not supply the expected material");
		auto Resync = MaterialScene(8, Red);
		Resync->Creates.front().Item.Object = {90, 3}; Resync->Creates.front().Material.BaseColorFactor = {0, 1, 1, 1};
		Yellow.Item.Object.Generation = 3; Resync->Creates.push_back(Yellow);
		const auto Restarted = Pair(Resync, 5, "full-resync-coplanar");
		if (Restarted.RgbPixels[Center + 1] < 64 || Pair(Delta(9), 5, "post-resync-empty").RgbPixels != Restarted.RgbPixels)
			throw std::runtime_error("[Renderer:Compact] Full-resync or stable successor retained stale pixels");
	}

	void CheckMaterials(EditorViewportRenderer &Renderer) {
		const RenderTextureIdentity Texture{200, 1};
		RenderMaterialState Material;
		Material.ShadingModel = RenderShadingModel::MetallicRoughness;
		Material.DoubleSided = true;
		Material.BaseColorTexture = Texture;
		auto Filter = MaterialScene(10, Material);
		Filter->TextureCreates.push_back({
			Texture, 1, 2, 1, RenderTextureFormat::Rgba8Unorm,
			std::make_shared<const std::vector<std::uint8_t>>(
				std::initializer_list<std::uint8_t>{0, 0, 0, 255, 255, 255, 255, 255}),
		});
		const auto Filtered = Renderer.Capture(Filter);
		const auto Center = CenterPixel(64, 64);
		const auto Channel = Filtered.RgbPixels[Center];
		// The midpoint of black and white is 0.5 linear, approximately 206
		// after the world tone curve and sRGB transfer.
		if (Channel < 203 || Channel > 209)
			throw std::runtime_error("[Renderer:Material] Base color filtered outside the linear-light pixel bound");

		Material.BaseColorTexture.reset();
		Material.NormalTexture = Texture;
		const auto LitNormal = [&](RenderPublicationId Id, std::uint8_t X, std::uint8_t Z) {
			auto Scene = MaterialScene(Id, Material);
			Scene->Frame.Environment.AmbientColor = glm::vec3(0.0f);
			Scene->Frame.Environment.SunIntensity = 1.0f;
			Scene->TextureCreates.push_back({
				Texture, 1, 1, 1, RenderTextureFormat::Rgba8Unorm, SolidPixels(X, 128, Z),
			});
			return Renderer.Capture(Scene).RgbPixels[Center];
		};
		const auto Flat = LitNormal(11, 128, 255);
		const auto Tilted = LitNormal(12, 255, 128);
		if (int(Flat) < int(Tilted) + 32)
			throw std::runtime_error("[Renderer:Material] Tangent-space normal did not redirect the direct light");

		Material.NormalTexture.reset();
		Material.Metallic = 1.0f;
		Material.MetallicRoughnessTexture = Texture;
		const auto PackedMaterial = [&](RenderPublicationId Id, std::uint8_t Blue) {
			auto Scene = MaterialScene(Id, Material);
			Scene->TextureCreates.push_back({
				Texture, 1, 1, 1, RenderTextureFormat::Rgba8Unorm, SolidPixels(255, 180, Blue),
			});
			return Renderer.Capture(Scene).RgbPixels[Center];
		};
		const auto Dielectric = PackedMaterial(13, 0);
		const auto Metal = PackedMaterial(14, 255);
		if (Dielectric < 200 || Metal > 3)
			throw std::runtime_error("[Renderer:Material] Packed metallic blue channel did not gate diffuse ambient");

		Material = {};
		Material.DoubleSided = true;
		Material.OpacityMode = RenderOpacityMode::Transparent;
		Material.BaseColorFactor = {1.0f, 0.0f, 0.0f, 0.5f};
		auto Blended = MaterialScene(15, Material);
		auto Far = Blended->Creates.front();
		Far.Item.Object = {91, 1};
		Far.Item.ModelMatrix = glm::translate(glm::mat4(1), glm::vec3(0, 0, -1));
		Far.Item.InverseModelMatrix = glm::translate(glm::mat4(1), glm::vec3(0, 0, 1));
		Far.Material.BaseColorFactor = {0.0f, 0.0f, 1.0f, 0.5f};
		Blended->Creates.push_back(Far);
		const auto Composition = Renderer.Capture(Blended);
		const auto Red = Composition.RgbPixels[Center];
		const auto Blue = Composition.RgbPixels[Center + 2];
		const bool CompositionValid = Renderer.UsesHdrScene()
			? std::abs(int(Red) - DisplayByte(0.5, 1.0)) <= 2 &&
				std::abs(int(Blue) - DisplayByte(0.25, 1.0)) <= 2
			: Red >= 95 && Red <= 110 && Blue >= 45 && Blue <= 58;
		if (!CompositionValid)
			throw std::runtime_error("[Renderer:Material] Blended surfaces did not composite back to front");

		const auto ShadowScene = [&](RenderPublicationId Id, bool AddCaster) {
			RenderMaterialState Receiver;
			Receiver.DoubleSided = true;
			auto Scene = MaterialScene(Id, Receiver);
			auto &Light = Scene->Frame.Environment;
			Light.SunDirection = glm::normalize(glm::vec3(0.5f, 0.0f, 1.0f));
			Light.SunIntensity = 1.0f;
			Light.AmbientColor = glm::vec3(0.0f);
			if (AddCaster) {
				auto Caster = Scene->Creates.front();
				Caster.Item.Object = {91, 1};
				Caster.Item.CastShadow = true;
				Caster.Item.ModelMatrix = glm::translate(glm::mat4(1), glm::vec3(0.5f, 0, 1)) *
					glm::scale(glm::mat4(1), glm::vec3(0.18f));
				Caster.Item.InverseModelMatrix = glm::inverse(Caster.Item.ModelMatrix);
				Caster.Material.BaseColorTexture = Texture;
				Caster.Material.OpacityMode = RenderOpacityMode::Masked;
				Scene->Creates.push_back(Caster);
				Scene->TextureCreates.push_back({
					Texture, 1, 1, 1, RenderTextureFormat::Rgba8Unorm,
					SolidPixels(255, 255, 255),
				});
			}
			return Scene;
		};
		const auto Unshadowed = Renderer.Capture(ShadowScene(16, false)).RgbPixels[Center];
		const auto SolidScene = ShadowScene(17, true);
		const auto SolidImage = Renderer.Capture(SolidScene).RgbPixels;
		const auto SolidShadow = SolidImage[Center];
		const auto ShadowDelta = [&](RenderPublicationId Id, RenderPublicationId Base) {
			auto Delta = std::make_shared<RenderPublication>();
			Delta->Id = Id;
			Delta->BaseId = Base;
			Delta->Frame = SolidScene->Frame;
			return Delta;
		};
		if (Renderer.Capture(ShadowDelta(18, 17)).RgbPixels != SolidImage)
			throw std::runtime_error("[Renderer:Shadow] A cached static map changed exact viewport pixels");
		auto Cutout = ShadowDelta(19, 18);
		Cutout->TextureUpdates.push_back({Texture, 2, 0, 0, 1, 1,
			std::make_shared<const std::vector<std::uint8_t>>(std::initializer_list<std::uint8_t>{255, 255, 255, 0})});
		const auto CutoutShadow = Renderer.Capture(Cutout).RgbPixels[Center];
		if (Unshadowed < 150 || int(Unshadowed) - int(SolidShadow) < 80 ||
			std::abs(int(Unshadowed) - int(CutoutShadow)) > 2)
			throw std::runtime_error(std::format(
				"[Renderer:Shadow] A masked shadow did not follow the sampled alpha (lit {}, solid {}, cutout {})",
				Unshadowed, SolidShadow, CutoutShadow));
		auto Restore = ShadowDelta(20, 19);
		Restore->TextureUpdates.push_back({Texture, 3, 0, 0, 1, 1, SolidPixels(255, 255, 255)});
		if (Renderer.Capture(Restore).RgbPixels != SolidImage)
			throw std::runtime_error("[Renderer:Shadow] Restoring only mask pixels did not restore the exact image");

		auto CameraMove = ShadowDelta(21, 20);
		auto &MovedCamera = CameraMove->Frame.Camera;
		MovedCamera.Position.x += 0.06f;
		MovedCamera.ViewMatrix = glm::lookAtRH(MovedCamera.Position,
			MovedCamera.Position + MovedCamera.LookDirection, MovedCamera.UpDirection);
		MovedCamera.ViewProjectionMatrix = MovedCamera.ProjectionMatrix * MovedCamera.ViewMatrix;
		const auto CachedCameraImage = Renderer.Capture(CameraMove).RgbPixels;
		auto Reconstruct = ShadowScene(22, true);
		Reconstruct->Frame = CameraMove->Frame;
		if (Renderer.Capture(Reconstruct).RgbPixels != CachedCameraImage)
			throw std::runtime_error("[Renderer:Shadow] Camera motion differs between cached and reconstructed depth");
		bool Rejected = false;
		try { (void)Renderer.Capture(ShadowDelta(23, 21)); }
		catch (const std::invalid_argument &) { Rejected = true; }
		auto Retry = ShadowDelta(23, 22);
		Retry->Frame = CameraMove->Frame;
		if (!Rejected || Renderer.Capture(Retry).RgbPixels != CachedCameraImage)
			throw std::runtime_error("[Renderer:Shadow] Stale publication or retry changed the committed shadow image");

		auto MoveCaster = ShadowDelta(24, 23);
		MoveCaster->Frame = CameraMove->Frame;
		auto Caster = Reconstruct->Creates.back();
		Caster.Item.ModelMatrix[3].x += 6.0f;
		Caster.Item.InverseModelMatrix = glm::inverse(Caster.Item.ModelMatrix);
		MoveCaster->Updates.push_back({Caster.Item.Object, RenderUpdateDomain::Transform, Caster.Item,
			Caster.Mesh, Caster.Material, Caster.Visible, Caster.Primitives});
		if (Renderer.Capture(MoveCaster).RgbPixels[Center] < 150)
			throw std::runtime_error("[Renderer:Shadow] A moved caster left stale depth on the receiver");
	}

	void CheckWorldSubmission() {
		SDLRenderer Renderer(Vector2(64, 64), {
			.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false,
		});
		auto Scene = MaterialScene(1, {});
		Scene->Frame.Environment.SunIntensity = 1.0f;
		Scene->Creates.front().Item.CastShadow = true;
		auto Outside = Scene->Creates.front();
		Outside.Item.Object = {91, 1};
		Outside.Item.ModelMatrix = glm::translate(glm::mat4(1), glm::vec3(32, 0, 0));
		Outside.Item.InverseModelMatrix = glm::translate(glm::mat4(1), glm::vec3(-32, 0, 0));
		Scene->Creates.push_back(Outside);
		auto Inside = Scene->Creates.front();
		Inside.Item.Object = {92, 1};
		Scene->Creates.push_back(Inside);
		Renderer.Draw(Scene);
		const auto Metrics = Renderer.GetMetrics();
		if (Metrics.CameraCulledObjects != 1 || Metrics.WorldGeometryBindings != 1 || Metrics.WorldMaterialBindings != 1)
			throw std::runtime_error("[Renderer:Material] Camera culling or shared submission bindings differ from the fixture");
		if ((Metrics.HdrSceneBytes != 0) != (Metrics.SceneResolveDraws == 1) ||
			(Metrics.HdrSceneBytes && Metrics.HdrSceneBytes != 64 * 64 * 8))
			throw std::runtime_error("[Renderer:HDR] Resolve and target memory metrics do not agree");
		auto Static = std::make_shared<RenderPublication>();
		Static->Id = 2;
		Static->BaseId = 1;
		Static->Frame = Scene->Frame;
		Renderer.Draw(Static);
		const auto Warm = Renderer.GetMetrics();
		if (Metrics.ShadowMapBuilds != 1 || Metrics.ShadowMapPasses != 1 || Metrics.ShadowCasterDraws == 0 ||
			Warm.ShadowCacheHits != 1 || Warm.ShadowMapBuilds != Metrics.ShadowMapBuilds ||
			Warm.ShadowMapPasses != Metrics.ShadowMapPasses || Warm.ShadowCasterDraws != Metrics.ShadowCasterDraws)
			throw std::runtime_error("[Renderer:Shadow] Static runtime frame did not skip the entire shadow pass");
	}

	void CheckPublicationRecovery() {
		EditorViewportRenderer Renderer(64, 64);
		RenderMaterialState Material;
		Material.DoubleSided = true;
		Material.BaseColorFactor = {1.0f, 0.0f, 0.0f, 1.0f};
		const auto Initial = MaterialScene(40, Material);
		auto &Mesh = Initial->MeshCreates.front();
		Mesh.Skeleton.Bytes[0] = 1;
		Mesh.SkeletonJointCount = 1;
		Mesh.SkinInfluences = std::make_shared<const std::vector<RenderSkinInfluence>>(
			Mesh.Vertices->size(), RenderSkinInfluence{{0, 0, 0, 0}, {1.0f, 0.0f, 0.0f, 0.0f}});
		const auto InitialPixels = Renderer.Capture(Initial).RgbPixels;
		if (!Renderer.Pick(32, 32) || InitialPixels[CenterPixel(64, 64)] < 150)
			throw std::runtime_error("[Renderer:Viewport] Recovery fixture did not begin with visible geometry");

		auto Stale = std::make_shared<RenderPublication>();
		Stale->Id = 41;
		Stale->BaseId = 39;
		Stale->Frame = Initial->Frame;
		bool RejectedStale = false;
		try { Renderer.ApplyPublication(Stale); }
		catch (const std::invalid_argument &) { RejectedStale = true; }
		if (!RejectedStale || Renderer.Capture(Initial).RgbPixels != InitialPixels)
			throw std::runtime_error("[Renderer:Viewport] Malformed delta disturbed the last valid frame");

		auto Delta = std::make_shared<RenderPublication>(*Stale);
		Delta->BaseId = Initial->Id;
		Delta->AnimationPoseUpdates.push_back({
			.Object = Initial->Creates.front().Item.Object, .SourceMesh = Mesh.Mesh, .PoseRevision = 1,
			.Palette = {Mesh.Skeleton, std::make_shared<const std::vector<RenderSkinPaletteEntry>>(1)},
		});
		EditorViewportRendererTestAccess::InjectPaletteUploadFailure(Renderer);
		bool ObservedFailure = false;
		try { Renderer.ApplyPublication(Delta); }
		catch (const std::runtime_error &Error) {
			ObservedFailure = std::string_view(Error.what()).find("injected palette upload failure") != std::string_view::npos;
		}
		if (!ObservedFailure || Renderer.Pick(32, 32))
			throw std::runtime_error("[Renderer:Viewport] Failed palette publication left live projection state");

		auto Next = std::make_shared<RenderPublication>();
		Next->Id = 42;
		Next->BaseId = Delta->Id;
		Next->Frame = Initial->Frame;
		for (const auto &Publication : {Delta, Next}) {
			bool RequestedResync = false;
			try { Renderer.ApplyPublication(Publication); }
			catch (const std::logic_error &Error) {
				RequestedResync = std::string_view(Error.what()).find("requires a full RenderPublication") != std::string_view::npos;
			}
			if (!RequestedResync) throw std::runtime_error("[Renderer:Viewport] Native failure admitted a delta before resync");
		}
		auto Recovery = std::make_shared<RenderPublication>(*Initial);
		Recovery->Id = 43;
		Recovery->AnimationPoseUpdates = Delta->AnimationPoseUpdates;
		if (Renderer.Capture(Recovery).RgbPixels != InitialPixels || !Renderer.Pick(32, 32))
			throw std::runtime_error("[Renderer:Viewport] Full resync did not restore projection and native residency");
		Next->Id = 44;
		Next->BaseId = Recovery->Id;
		if (Renderer.Capture(Next).RgbPixels != InitialPixels)
			throw std::runtime_error("[Renderer:Viewport] Valid delta did not resume after full resync");
	}

	void CheckRadianceReadback() {
		EditorViewportRenderer Renderer(64, 64);
		auto Publication = MakePublication(64, 64, 1);
		RenderSkyState Sky{.FaceDimension = 16};
		auto Bytes = std::make_shared<std::vector<std::uint8_t>>(16 * 16 * 4 * sizeof(float));
		const std::array<float, 4> Expected{4.0f, 0.5f, 0.125f, 1.0f};
		for (std::size_t Offset = 0; Offset < Bytes->size(); Offset += sizeof(Expected))
			std::memcpy(Bytes->data() + Offset, Expected.data(), sizeof(Expected));
		for (std::size_t Face = 0; Face < 6; ++Face) {
			const RenderTextureIdentity Identity{800 + Face, 1};
			Publication->TextureCreates.push_back({Identity, 1, 16, 16, RenderTextureFormat::Rgba32Float, Bytes});
			Sky.Faces[Face] = {Identity, 1};
		}
		Publication->Frame.Environment.Sky = Sky;
		Publication->Frame.Environment.ExposureMultiplier = 0.01f;
		const auto First = Renderer.CaptureRadiance(Publication);
		Publication->Id = 2;
		Publication->Frame.Environment.ExposureMultiplier = 100.0f;
		const auto Second = Renderer.CaptureRadiance(Publication);
		if (First.RgbaPixels != Second.RgbaPixels || First.DepthPixels.size() != 64 * 64)
			throw std::runtime_error("[Renderer:Radiance] Exposure changed raw radiance or depth size is invalid");
		for (std::size_t Pixel = 0; Pixel < First.DepthPixels.size(); ++Pixel) {
			if (First.DepthPixels[Pixel] != 1.0f)
				throw std::runtime_error("[Renderer:Radiance] Empty-scene depth did not preserve clear value");
			for (std::size_t Channel = 0; Channel < 4; ++Channel)
				if (std::abs(First.RgbaPixels[Pixel * 4 + Channel] - Expected[Channel]) > 0.005f)
					throw std::runtime_error("[Renderer:Radiance] Raw HDR readback lost linear energy above white");
		}
		const auto Surface = Renderer.CaptureRadiance(MaterialScene(3, {}));
		const float CenterDepth = Surface.DepthPixels[32 * 64 + 32];
		if (!std::isfinite(CenterDepth) || CenterDepth <= 0.0f || CenterDepth >= 1.0f)
			throw std::runtime_error("[Renderer:Radiance] Visible surface depth did not survive readback");
		const auto RadianceReadback = Renderer.GetReadbackMetrics();
		if (RadianceReadback.ColorDownloadBytes || RadianceReadback.StagingBytes || RadianceReadback.SynchronousWaits != 3)
			throw std::runtime_error("[Renderer:Radiance] HDR/depth capture retained a discarded SDR download or extra wait");
		EditorViewportRenderer Sdr(64, 64, false);
		bool Rejected = false;
		try { (void)Sdr.CaptureRadiance(MakePublication(64, 64, 1)); }
		catch (const std::invalid_argument &) { Rejected = true; }
		if (!Rejected) throw std::runtime_error("[Renderer:Radiance] SDR capture was accepted as linear HDR");
	}

	void CheckHdrExposure(EditorViewportRenderer &Renderer) {
		const auto Center = CenterPixel(64, 64);
		RenderPublicationId Id = 100;
		for (const bool Reinhard : {false, true}) for (const auto Exposure : {1.0f / 256.0f, 0.125f, 1.0f, 256.0f}) {
			auto Scene = MaterialScene(Id++, {});
			auto &Light = Scene->Frame.Environment;
			Light.AmbientColor = glm::vec3(0.0f);
			Light.SunIntensity = 8.0f;
			Light.ExposureMultiplier = Exposure;
			Light.ToneMapping = Reinhard ? RenderToneMapping::Reinhard : RenderToneMapping::Filmic;
			Scene->Creates.front().Material.DoubleSided = true;
			const auto Frame = Renderer.Capture(Scene);
			const auto Expected = DisplayByte(8.0, Exposure, Reinhard);
			if (std::abs(int(Frame.RgbPixels.at(Center)) - Expected) > 2)
				throw std::runtime_error(std::format("[Renderer:HDR] Exposure {} yielded {}, expected {}",
					Exposure, Frame.RgbPixels.at(Center), Expected));
		}
	}

	void CheckAdvancedMaterials(EditorViewportRenderer &Renderer) {
		const RenderTextureIdentity Image{404, 1};
		RenderMaterialState Material;
		Material.DoubleSided = true;
		Material.ShadingModel = RenderShadingModel::MetallicRoughness;
		Material.EmissiveFactor = {0.5f, 0.5f, 0.5f};
		Material.EmissiveTexture = Image;
		auto Emissive = MaterialScene(30, Material);
		Emissive->Frame.Environment.AmbientColor = glm::vec3(0.0f);
		Emissive->TextureCreates.push_back({Image, 1, 1, 1, RenderTextureFormat::Rgba8Unorm, SolidPixels(255, 0, 0)});
		const auto Center = CenterPixel(64, 64);
		const auto Emission = Renderer.Capture(Emissive).RgbPixels;
		if (std::abs(int(Emission.at(Center)) - DisplayByte(0.5, 1.0)) > 2 || Emission.at(Center + 1) > 2)
			throw std::runtime_error("[Renderer:Material] Textured emissive radiance failed the no-light probe");

		Material.EmissiveFactor = glm::vec3(0.0f);
		Material.EmissiveTexture.reset();
		Material.OcclusionTexture = Image;
		const auto AmbientProbe = [&](RenderPublicationId Id, float OcclusionStrength, bool DirectOnly) {
			Material.OcclusionStrength = OcclusionStrength;
			auto Scene = MaterialScene(Id, Material);
			if (DirectOnly) {
				Scene->Frame.Environment.AmbientColor = glm::vec3(0.0f);
				Scene->Frame.Environment.SunIntensity = 1.0f;
			}
			Scene->TextureCreates.push_back({Image, 1, 1, 1, RenderTextureFormat::Rgba8Unorm, SolidPixels(0, 255, 255)});
			return Renderer.Capture(Scene).RgbPixels.at(Center);
		};
		const auto Ambient = AmbientProbe(31, 0.0f, false);
		const auto Occluded = AmbientProbe(32, 1.0f, false);
		if (Ambient < 200 || Occluded > 2 || AmbientProbe(33, 0.0f, true) != AmbientProbe(34, 1.0f, true))
			throw std::runtime_error("[Renderer:Material] Occlusion must attenuate indirect light only");
	}

	void CheckMipSampling(EditorViewportRenderer &Renderer) {
		const RenderTextureIdentity Image{404, 1};
		constexpr std::uint32_t Dimension = 256;
		auto Pixels = std::make_shared<std::vector<std::uint8_t>>(Dimension * Dimension * 4, 255);
		for (std::uint32_t Y = 0; Y < Dimension; ++Y) for (std::uint32_t X = 0; X < Dimension; ++X) {
			const auto At = (Y * Dimension + X) * 4;
			const std::uint8_t Value = ((X + Y) % 2) ? 255 : 0;
			for (unsigned Channel = 0; Channel < 3; ++Channel) (*Pixels)[At + Channel] = Value;
		}
		const auto MakeChecker = [&](RenderPublicationId Id, RenderTextureMinFilter Min) {
			RenderMaterialState Material;
			Material.DoubleSided = true;
			Material.ShadingModel = RenderShadingModel::MetallicRoughness;
			Material.BaseColorTexture = Image;
			Material.TextureSamplers[0].MinFilter = Min;
			Material.TextureSamplers[0].MagFilter = RenderTextureMagFilter::Linear;
			auto Scene = MaterialScene(Id, Material);
			auto Vertices = std::make_shared<std::vector<RenderVertex>>(*Scene->MeshCreates.front().Vertices);
			const std::array Coordinates{glm::vec2(0, 0), glm::vec2(16, 0), glm::vec2(16, 16), glm::vec2(0, 16)};
			for (std::size_t Index = 0; Index < Coordinates.size(); ++Index)
				(*Vertices)[Index].TextureCoordinate = Coordinates[Index];
			Scene->MeshCreates.front().Vertices = Vertices;
			Scene->TextureCreates.push_back({Image, 1, Dimension, Dimension, RenderTextureFormat::Rgba8Unorm, Pixels});
			return Scene;
		};
		const auto Center = CenterPixel(64, 64);
		const auto MipScene = MakeChecker(35, RenderTextureMinFilter::LinearMipmapLinear);
		const auto Mipped = Renderer.Capture(MipScene).RgbPixels.at(Center);
		for (std::uint64_t Revision = 2; Revision <= 3; ++Revision) {
			const auto Value = static_cast<std::uint8_t>(Revision == 2 ? 0 : 255);
			auto Solid = std::make_shared<std::vector<std::uint8_t>>(Dimension * Dimension * 4, Value);
			for (std::size_t Alpha = 3; Alpha < Solid->size(); Alpha += 4) (*Solid)[Alpha] = 255;
			auto Update = std::make_shared<RenderPublication>();
			Update->Id = MipScene->Id + Revision - 1;
			Update->BaseId = Update->Id - 1;
			Update->Frame = MipScene->Frame;
			Update->TextureUpdates.push_back({Image, Revision, 0, 0, Dimension, Dimension, std::move(Solid)});
			const auto Pixel = Renderer.Capture(Update).RgbPixels.at(Center);
			if (std::abs(int(Pixel) - DisplayByte(Value / 255.0, 1.0)) > 3)
				throw std::runtime_error("[Renderer:Material] Warm mip refresh sampled an obsolete texture revision");
		}
		const auto Nearest = Renderer.Capture(MakeChecker(38, RenderTextureMinFilter::Nearest)).RgbPixels.at(Center);
		if (std::abs(int(Mipped) - DisplayByte(0.5, 1.0)) > 3 || std::abs(int(Mipped) - int(Nearest)) < 15)
			throw std::runtime_error(std::format("[Renderer:Material] Minified sRGB checker differs from the linear mip reference ({} vs {})",
				Mipped, Nearest));
	}

	void CheckLocalLights(EditorViewportRenderer &Renderer) {
		const auto Center = CenterPixel(64, 64);
		RenderMaterialState Material;
		Material.DoubleSided = true;
		Material.ShadingModel = RenderShadingModel::MetallicRoughness;
		const auto Capture = [&](RenderPublicationId Id, RenderLocalLightKind Kind, const glm::vec3 &Direction) {
			auto Scene = MaterialScene(Id, Material);
			auto &Environment = Scene->Frame.Environment;
			Environment.AmbientColor = glm::vec3(0.0f);
			Environment.LocalLights = std::make_shared<const std::vector<RenderLocalLightState>>(
				std::initializer_list<RenderLocalLightState>{{.Object = {1, 1}, .Kind = Kind, .Position = {0, 0, 1.5f},
					.Direction = Direction, .Color = {0, 0, 1}, .Intensity = 8.0f, .Range = 6.0f,
					.InnerConeCosine = Kind == RenderLocalLightKind::Point ? 1.0f : 0.95f,
					.OuterConeCosine = Kind == RenderLocalLightKind::Point ? 1.0f : 0.8f}});
			return Renderer.Capture(Scene).RgbPixels.at(Center + 2);
		};
		const auto Point = Capture(40, RenderLocalLightKind::Point, {0, 0, -1});
		const auto OnCone = Capture(41, RenderLocalLightKind::Spot, {0, 0, -1});
		const auto OffCone = Capture(42, RenderLocalLightKind::Spot, {1, 0, 0});
		if (Point < 100 || std::abs(int(Point) - int(OnCone)) > 2 || OffCone > 2)
			throw std::runtime_error(std::format("[Renderer:LocalLights] Point/cone response failed ({} {} {})", Point, OnCone, OffCone));
	}

	void CheckLocalLightBudget() {
		SDLRenderer Renderer(Vector2(64, 64), {
			.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false,
		});
		auto Scene = MaterialScene(1, {});
		auto Lights = std::make_shared<std::vector<RenderLocalLightState>>();
		for (std::uint32_t Index = 1; Index <= 500; ++Index)
			Lights->push_back({.Object = {Index, 1}, .Position = {0, 0, 1.0f}, .Range = 4.0f});
		Lights->push_back({.Object = {501, 1}, .Position = {50, 0, 0}, .Range = 1.0f});
		Scene->Frame.Environment.LocalLights = Lights;
		Renderer.Draw(Scene);
		const auto Metrics = Renderer.GetMetrics();
		if (Metrics.VisibleLocalLights != 500 || Metrics.OverBudgetLightTiles != 4 ||
			Metrics.DroppedLightTileIndices != 4 * (500 - 24) || Metrics.LocalLightUploadBytes == 0)
			throw std::runtime_error("[Renderer:LocalLights] The tiled light budget did not bound overlap");
		auto Unchanged = std::make_shared<RenderPublication>();
		Unchanged->Id = 2;
		Unchanged->BaseId = 1;
		Unchanged->Frame = Scene->Frame;
		Renderer.Draw(Unchanged);
		if (Renderer.GetMetrics().LocalLightUploadBytes != Metrics.LocalLightUploadBytes)
			throw std::runtime_error("[Renderer:LocalLights] An unchanged view rebuilt its tile lists");
	}
}

int main(int ArgumentCount, char **Arguments) try {
	if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(std::string("SDL video initialization failed: ") + SDL_GetError());
	struct SdlVideoLifetime { ~SdlVideoLifetime() { SDL_QuitSubSystem(SDL_INIT_VIDEO); } } VideoLifetime;
	if (ArgumentCount == 2 && std::string_view(Arguments[1]) == "--mesh-resync") {
		CheckMeshResync();
		return 0;
	}
	if (ArgumentCount == 2 && std::string_view(Arguments[1]) == "--async-readback") {
		CheckAsyncReadback();
		return 0;
	}
	if (ArgumentCount == 2 && std::string_view(Arguments[1]) == "--viewport-workloads") {
		RunViewportWorkloads();
		return 0;
	}
	if (ArgumentCount==2 && std::string_view(Arguments[1])=="--indexed-visibility") {
		CheckCompactTraversal(RenderVisibilityMode::Indexed); return 0;
	}
	CheckCompactTraversal();
	CheckCompactTraversal(RenderVisibilityMode::Indexed);
	if (ArgumentCount == 2 && std::string_view(Arguments[1]) == "--compact-traversal") return 0;
	CheckViewportComposition(true);
	CheckViewportComposition(false);
	if (ArgumentCount == 2 && std::string_view(Arguments[1]) == "--viewport-composition") return 0;
	const bool RequireHdr = ArgumentCount == 2 && std::string_view(Arguments[1]) == "--require-hdr";
	{
		EditorViewportRenderer Renderer(64, 64);
		if (RequireHdr && !Renderer.UsesHdrScene()) throw std::runtime_error("[Renderer:HDR] RGBA16F scene required");
		auto RedFallback = MakePublication(64, 64, 1);
		RedFallback->Frame.Environment.EnvironmentColor = {1.0f, 0.0f, 0.0f};
		auto Frame = Renderer.Capture(RedFallback);
		assert(Frame.Width == 64 && Frame.Height == 64);
		assert(Frame.RgbPixels.size() == static_cast<std::size_t>(64 * 64 * 3));
		const auto Center = CenterPixel(64, 64);
		assert(Frame.RgbPixels[Center] > Frame.RgbPixels[Center + 1] + 100);

		auto GreenFallback = MakePublication(64, 64, 2);
		GreenFallback->Frame.Environment.EnvironmentColor = {0.0f, 1.0f, 0.0f};
		Frame = Renderer.Capture(GreenFallback);
		assert(Frame.RgbPixels[Center + 1] > Frame.RgbPixels[Center] + 100);

		auto SixFaceSky = MakePublication(64, 64, 3);
		SixFaceSky->EnvironmentChanged = true;
		RenderSkyState Sky{.FaceDimension = 1};
		for (std::size_t Index = 0; Index < Sky.Faces.size(); ++Index) {
			const RenderTextureIdentity Texture{100 + Index, 1};
			Sky.Faces[Index] = {Texture, 1};
			const bool NegativeZ = Index == static_cast<std::size_t>(RenderSkyFace::NegativeZ);
			SixFaceSky->TextureCreates.push_back(
				{Texture,
				 1,
				 1,
				 1,
				 RenderTextureFormat::Rgba8Unorm,
				 NegativeZ ? SolidPixels(0, 0, 255) : SolidPixels(255, 0, 0)}
			);
		}
		SixFaceSky->Frame.Environment.Sky = Sky;
		Frame = Renderer.Capture(SixFaceSky);
		if (Frame.RgbPixels[Center + 2] <= Frame.RgbPixels[Center] + 100)
			throw std::runtime_error("[Renderer:HDR] Sky face orientation differs from the reference");
		auto RotatedSky = std::make_shared<RenderPublication>();
		RotatedSky->Id = 70;
		RotatedSky->BaseId = SixFaceSky->Id;
		RotatedSky->Frame = SixFaceSky->Frame;
		RotatedSky->Frame.Environment.EnvironmentRotation = 90.0f;
		RotatedSky->EnvironmentChanged = true;
		Frame = Renderer.Capture(RotatedSky);
		if (Frame.RgbPixels[Center] <= Frame.RgbPixels[Center + 2] + 100)
			throw std::runtime_error("[Renderer:HDR] Authored Sky rotation did not change the sampled face");

		auto LowExposureUi = MakePublication(64, 64, 4);
		LowExposureUi->Frame.Environment.ExposureMultiplier = 1.0f / 256.0f;
		LowExposureUi->UiChanged = true;
		LowExposureUi->Ui = FullscreenUi(64, 64);
		const auto LowExposureFrame = Renderer.Capture(LowExposureUi);
		auto HighExposureUi = MakePublication(64, 64, 5);
		HighExposureUi->Frame.Environment.ExposureMultiplier = 256.0f;
		HighExposureUi->UiChanged = true;
		HighExposureUi->Ui = FullscreenUi(64, 64);
		const auto HighExposureFrame = Renderer.Capture(HighExposureUi);
		for (std::size_t Channel = 0; Channel < 3; ++Channel)
			if (LowExposureFrame.RgbPixels[Center + Channel] != HighExposureFrame.RgbPixels[Center + Channel])
				throw std::runtime_error("[Renderer:HDR] World exposure affected the GUI");

		CheckMaterials(Renderer);
		if (Renderer.UsesHdrScene()) CheckHdrExposure(Renderer);
		CheckAdvancedMaterials(Renderer);
		CheckMipSampling(Renderer);
		CheckLocalLights(Renderer);
		Renderer.Resize(32, 48);
		Frame = Renderer.Capture(MakePublication(32, 48, 19));
		assert(Frame.Width == 32 && Frame.Height == 48);
		assert(Frame.RgbPixels.size() == static_cast<std::size_t>(32 * 48 * 3));
	}

	EditorViewportRenderer Restarted(32, 48);
	auto RestartedFrame = Restarted.Capture(MakePublication(32, 48, 50));
	assert(RestartedFrame.Width == 32 && RestartedFrame.Height == 48);
	assert(RestartedFrame.RgbPixels.size() == static_cast<std::size_t>(32 * 48 * 3));
	CheckWorldSubmission();
	CheckPublicationRecovery();
	CheckRadianceReadback();
	CheckLocalLightBudget();
	EditorViewportRenderer Fallback(64, 64, false);
	if (Fallback.UsesHdrScene()) throw std::runtime_error("[Renderer:HDR] Direct SDR fallback did not activate");
	CheckMaterials(Fallback);
	return 0;
} catch (const std::exception &Error) {
	std::cerr << "[Render:ViewportSmoke] " << std::string_view(Error.what()).substr(0, 512) << '\n';
	return 1;
}
