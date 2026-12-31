// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/blockgrid/Picking.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/Log.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "gargantuan/render/PlayerEffectsQuality.hpp"
#include "gargantuan/render/PlayerGraphicsOverlay.hpp"

#include "render/sdl/SDLDirectionalShadowCache.hpp"
#include "render/sdl/SDLInstanceGpuCache.hpp"
#include "render/sdl/SDLIblDeviceCapture.hpp"
#include "render/sdl/SDLMaterialSamplers.hpp"
#include "render/sdl/SDLMeshCache.hpp"
#include "render/sdl/SDLResourceEconomics.hpp"
#include "render/sdl/SDLRenderPass.hpp"
#include "render/sdl/SDLSceneColor.hpp"
#include "render/sdl/SDLSceneDepth.hpp"
#include "render/sdl/SDLTemporalState.hpp"
#include "render/sdl/SDLShadowResources.hpp"
#include "render/sdl/SDLSpotShadowAtlas.hpp"
#include "render/sdl/SDLSkinPaletteCache.hpp"
#include "render/sdl/SDLTextureCache.hpp"
#include "render/sdl/SDLViewportRenderer.hpp"
#include "terrain/ThroughputTrace.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <format>
#include <glm/geometric.hpp>
#include <glm/gtc/packing.hpp>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

namespace gargantuan {
	namespace {
		constexpr SDL_GPUShaderFormat ShaderFormats = static_cast<SDL_GPUShaderFormat>(
			SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_METALLIB | SDL_GPU_SHADERFORMAT_MSL
		);

		struct PickRay {
			glm::vec3 Origin, Direction;
			float Minimum, Maximum;
		};

		std::optional<PickRay> MakePickRay(const RenderCameraSnapshot &Camera, std::uint32_t Width,
			std::uint32_t Height, float X, float Y) {
			if (!Width || !Height || !std::isfinite(X) || !std::isfinite(Y) || X < 0.0f || Y < 0.0f ||
				X >= Width || Y >= Height || !std::isfinite(Camera.NearPlane) || !std::isfinite(Camera.FarPlane) ||
				Camera.NearPlane <= 0.0f || Camera.FarPlane <= Camera.NearPlane) return std::nullopt;
			const float Tangent = std::tan(glm::radians(Camera.VerticalFieldOfView) * 0.5f);
			const float NormalizedX = ((X + 0.5f) / static_cast<float>(Width)) * 2.0f - 1.0f;
			const float NormalizedY = 1.0f - ((Y + 0.5f) / static_cast<float>(Height)) * 2.0f;
			const auto Direction = glm::normalize(Camera.LookDirection +
				Camera.RightDirection * (NormalizedX * Tangent * Width / Height) +
				Camera.UpDirection * (NormalizedY * Tangent));
			// Camera clipping is planar. At off-center pixels, eye depth is shorter than ray distance.
			const float Forward = glm::dot(Direction, Camera.LookDirection);
			if (!std::isfinite(Forward) || Forward <= 0.0f) return std::nullopt;
			return PickRay{Camera.Position, Direction, Camera.NearPlane / Forward, Camera.FarPlane / Forward};
		}

		std::optional<float> IntersectItem(const RenderItem &Item, const PickRay &Ray) {
			const auto LocalOrigin = glm::vec3(Item.InverseModelMatrix * glm::vec4(Ray.Origin, 1.0f));
			const auto LocalDirection = glm::vec3(Item.InverseModelMatrix * glm::vec4(Ray.Direction, 0.0f));
			constexpr glm::vec3 HalfSize(0.5f);
			float Minimum = Ray.Minimum;
			float Maximum = Ray.Maximum;
			for (int Axis = 0; Axis < 3; ++Axis) {
				if (std::abs(LocalDirection[Axis]) < 1e-6f) {
					if (LocalOrigin[Axis] < -HalfSize[Axis] || LocalOrigin[Axis] > HalfSize[Axis]) return std::nullopt;
					continue;
				}
				float First = (-HalfSize[Axis] - LocalOrigin[Axis]) / LocalDirection[Axis];
				float Second = (HalfSize[Axis] - LocalOrigin[Axis]) / LocalDirection[Axis];
				if (First > Second) std::swap(First, Second);
				Minimum = std::max(Minimum, First);
				Maximum = std::min(Maximum, Second);
				if (Maximum < Minimum) return std::nullopt;
			}
			return Minimum;
		}
	}

	std::optional<EditorViewportPick> PickEditorViewport(const RenderSnapshot &Snapshot, float X, float Y) {
		if (Snapshot.Id == InvalidRenderSnapshotId) return std::nullopt;
		const auto Ray = MakePickRay(Snapshot.Camera, Snapshot.ViewportWidth, Snapshot.ViewportHeight, X, Y);
		if (!Ray) return std::nullopt;

		std::optional<EditorViewportPick> Closest;
		for (const auto &Item : Snapshot.Items) {
			auto Distance = IntersectItem(Item, *Ray);
			if (!Distance || (Closest && *Distance >= Closest->Distance)) continue;
			Closest = EditorViewportPick{Item.Object, *Distance};
		}
		return Closest;
	}

	std::optional<EditorViewportPick> PickEditorViewport(const RenderProjection &Projection, float X, float Y,
		const WorldRoot *EditWorld) {
		const auto &Frame = Projection.GetFrame();
		if (Projection.GetLastPublicationId() == InvalidRenderPublicationId) return std::nullopt;
		const auto Ray = MakePickRay(Frame.Camera, Frame.ViewportWidth, Frame.ViewportHeight, X, Y);
		if (!Ray) return std::nullopt;

		std::optional<EditorViewportPick> Closest;
		for (const auto &[Object, Projected] : Projection.GetObjects()) {
			if (!Projected.Visible) continue;
			EditorViewportPick Candidate{Object, 0};
			if (Projected.Mesh && Projected.Mesh->Domain == RenderMeshDomain::BlockGrid) {
				if (!EditWorld) continue;
				const auto Grid = std::dynamic_pointer_cast<BlockGrid>(ObjectRegistry::Get().Lookup(Object));
				const auto *Bounds = Projection.GetMeshBounds(*Projected.Mesh);
				if (!Grid || !Bounds || WorldRoot::GetEffectiveWorld(*Grid).get() != EditWorld) continue;
				const auto Inverse = glm::dmat4(Projected.Item.InverseModelMatrix);
				const auto Local = glm::dvec3(Inverse * glm::dvec4(Ray->Origin, 1));
				const auto Direction = glm::dvec3(Inverse * glm::dvec4(Ray->Direction, 0));
				double Enter = Ray->Minimum, Exit = Ray->Maximum;
				if (Closest) Exit = std::min<double>(Exit, std::nextafter(Closest->Distance, std::numeric_limits<float>::infinity()));
				for (unsigned Axis = 0; Axis < 3; ++Axis) {
					if (Direction[Axis] == 0) {
						if (Local[Axis] < Bounds->Minimum[Axis] || Local[Axis] > Bounds->Maximum[Axis]) Exit = -1;
						continue;
					}
					const double A = (Bounds->Minimum[Axis] - Local[Axis]) / Direction[Axis];
					const double B = (Bounds->Maximum[Axis] - Local[Axis]) / Direction[Axis];
					Enter = std::max(Enter, std::min(A, B));
					Exit = std::min(Exit, std::max(A, B));
				}
				if (Exit < Enter) continue;
				// Include the mesh bounds themselves while tracing only the visible camera segment.
				Enter = std::max<double>(Ray->Minimum, Enter - 0.0001);
				Exit = std::min<double>(Ray->Maximum, Exit + 0.0001);
				if (Exit <= Enter) continue;
				const auto Start = Local + Direction * Enter;
				const auto Span = Direction * (Exit - Enter);
				const auto Hit = blockgrid::CastVisibleSegment(Grid->GetField(), {Start.x,Start.y,Start.z}, {Span.x,Span.y,Span.z});
				if (!Hit) continue;
				Candidate.Distance = static_cast<float>(Enter + (Exit - Enter) * Hit->Fraction);
				Candidate.Cell = glm::ivec3(Hit->Position.X, Hit->Position.Y, Hit->Position.Z);
				// Adjacent placement needs one local cell step, including on a slope or authored mesh.
				unsigned Face = 0;
				for (unsigned Axis = 1; Axis < 3; ++Axis)
					if (std::abs(Hit->Normal[Axis]) > std::abs(Hit->Normal[Face])) Face = Axis;
				glm::ivec3 Normal(0);
				Normal[Face] = Hit->Normal[Face] < 0 ? -1 : 1;
				Candidate.LocalNormal = Normal;
			} else {
				const auto Distance = IntersectItem(Projected.Item, *Ray);
				if (!Distance) continue;
				Candidate.Distance = *Distance;
			}
			if (!Closest || Candidate.Distance < Closest->Distance ||
				(Candidate.Distance == Closest->Distance && Object < Closest->Object))
				Closest = Candidate;
		}
		return Closest;
	}

	struct EditorViewportRenderer::Backend final {
		SDL_GPUTextureFormat ColorFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
		bool OwnsVideoSubsystem = false;
		std::uint32_t Width = 0;
		std::uint32_t Height = 0;
		SDL_GPUDevice *Gpu = nullptr;
		SDL_GPUTexture *ColorTexture = nullptr;
		SDL_GPUTexture *HdrSceneTexture = nullptr;
		bool HdrSceneEnabled = false;
		SDL_GPUTexture *DepthTexture = nullptr;
		bool TemporalDepthSampleable = false, TemporalDepthAttempted = false;
		bool TemporalPolicyActive = false;
		bool TemporalFallback = false;
		bool TemporalMetadataUnavailable = false;
		bool TemporalHaveResourceWitness = false;
		std::uint64_t TemporalResidencyWitness = 0, TemporalMaskWitness = 0;
		std::uint64_t TemporalCandidateResidency = 0, TemporalCandidateMask = 0;
		std::uint64_t TemporalMaterialWitness = 0, TemporalCandidateMaterial = 0;
		SDLTemporalState Temporal;
		SDL_GPUSampler *ShadowSampler = nullptr;
		struct Readback {
			SDL_GPUTransferBuffer *Buffer = nullptr;
			SDL_GPUFence *Fence = nullptr;
			std::uint32_t Width = 0, Height = 0, Bytes = 0;
			std::uint64_t Sequence = 0;
			bool Discard = false;
			std::chrono::steady_clock::time_point Started{}, Submitted{};
			std::chrono::microseconds RenderSubmission{};
		};
		// The final slot belongs exclusively to explicit synchronous capture.
		std::array<Readback, EditorViewportPresentationSlots + 1> Readbacks;
		EditorViewportReadbackMetrics ReadbackMetrics;
		std::uint64_t NextReadbackSequence = 1, LastPresentedSequence = 0;
		std::chrono::steady_clock::time_point LastImageStarted{};
		std::vector<SDLActiveRenderPass> RenderPasses;
		std::unique_ptr<SDLMeshCache> MeshResources;
		std::unique_ptr<SDLInstanceGpuCache> InstanceResources;
		bool EnableInstancing = false;
		bool ReuseInstancePreparation = true;
		bool EnableSceneEnvelope = false;
		bool UseContiguousInstancing = false;
		bool UseCompactTraversal = false;
		RenderVisibilityMode VisibilityMode = RenderVisibilityMode::Linear;
		bool UseSolidShadowDepth = true;
		bool EnableShadowVisibilityIndex = false;
		RenderVisibilityMode ShadowVisibilityMode = RenderVisibilityMode::Automatic;
		bool IblDeviceCaptureAttempted = false;
		RenderEffectsQuality EffectsQuality;
		std::optional<PlayerGraphicsSettings> GraphicsQuality;
		PlayerGraphicsOverlay GraphicsOverlay;
		std::unique_ptr<SDLTextureCache> TextureResources;
		SDLMaterialSamplers MaterialSamplers;
		std::unique_ptr<SDLSkinPaletteCache> SkinPalettes;
		RenderProjection Projection;
		SDLViewportRenderer Viewports;
		SDLDirectionalShadowCache ShadowCache;
		std::uint64_t MaskViewGeneration = 0;
		SDLShadowResources ShadowResources;
		SDLSpotShadowAtlas SpotShadowAtlas;
		SDLRendererMetrics Metrics;
		SDLVisualUploadBudget VisualUploadBudget;
		bool RequiresFullResync = false;
		std::uint32_t RemainingPaletteUploadFailures = 0;
		bool PostShadowFailure = false;
		bool PostSkyFailure = false;
		bool PostResolveFailure = false;
		std::uint32_t RadianceFailureStage = 0;
		std::unordered_map<ObjectId, std::uint64_t> ShadowPoseRevisions;
		std::vector<std::uint8_t> BgraPixels;

		void InvalidatePublication() {
			Temporal.Reset();
			TemporalMetadataUnavailable = false;
			TemporalHaveResourceWitness = false;
			Metrics.TemporalSubmittedSequence = 0;
			for (auto &[Phase, Pass] : RenderPasses) Pass->ResetTemporalHistory();
			RequiresFullResync = true;
			Viewports.Destroy(Gpu, Metrics);
			MeshResources->Destroy();
			if (InstanceResources) InstanceResources->Destroy();
			TextureResources->Destroy();
			SkinPalettes->Destroy();
			ShadowCache.Invalidate();
			SpotShadowAtlas.Invalidate();
			ShadowPoseRevisions.clear();
			Projection.Clear();
		}

		void Destroy() {
			if (Gpu) SDL_WaitForGPUIdle(Gpu);
			if (Gpu) Viewports.Destroy(Gpu, Metrics);
			if (MeshResources) { MeshResources->Destroy(); MeshResources.reset(); }
			if (InstanceResources) { InstanceResources->Destroy(); InstanceResources.reset(); }
			if (TextureResources) { TextureResources->Destroy(); TextureResources.reset(); }
			if (SkinPalettes) { SkinPalettes->Destroy(); SkinPalettes.reset(); }
			for (auto &[Phase, Pass] : RenderPasses) if (Pass) Pass->Destroy(Gpu);
			RenderPasses.clear();
			if (Gpu) ShadowResources.Destroy(Gpu);
			if (Gpu) MaterialSamplers.Destroy(Gpu);
			for (auto &Readback : Readbacks) {
				if (Readback.Fence && Gpu) SDL_ReleaseGPUFence(Gpu, Readback.Fence);
				if (Readback.Buffer && Gpu) SDL_ReleaseGPUTransferBuffer(Gpu, Readback.Buffer);
				Readback = {};
			}
			if (ColorTexture && Gpu) SDL_ReleaseGPUTexture(Gpu, ColorTexture);
			if (HdrSceneTexture && Gpu) SDL_ReleaseGPUTexture(Gpu, HdrSceneTexture);
			if (DepthTexture && Gpu) SDL_ReleaseGPUTexture(Gpu, DepthTexture);
			if (ShadowSampler && Gpu) SDL_ReleaseGPUSampler(Gpu, ShadowSampler);
			ColorTexture = nullptr;
			HdrSceneTexture = nullptr;
			DepthTexture = nullptr;
			ShadowSampler = nullptr;
			if (Gpu) SDL_DestroyGPUDevice(Gpu);
			Gpu = nullptr;
			if (OwnsVideoSubsystem) SDL_QuitSubSystem(SDL_INIT_VIDEO);
			OwnsVideoSubsystem = false;
			BgraPixels.clear();
			ShadowPoseRevisions.clear();
		}

		void RecreateTargets() {
			terrain::trace::Scope Trace("ViewportRecreateTargets", 0, 0, Width, Height);
			if (!Gpu || Width == 0 || Height == 0) throw std::invalid_argument("Viewport dimensions must be nonzero");
			const auto DownloadBytes = static_cast<std::uint64_t>(Width) * Height * 4;
			if (DownloadBytes > std::numeric_limits<std::uint32_t>::max())
				throw std::invalid_argument("Viewport dimensions exceed the GPU download buffer size limit");
			std::vector<std::uint8_t> ReplacementPixels(static_cast<std::size_t>(DownloadBytes));
			SDL_GPUTextureCreateInfo ColorInfo{
				.type = SDL_GPU_TEXTURETYPE_2D, .format = ColorFormat, .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET,
				.width = Width, .height = Height, .layer_count_or_depth = 1, .num_levels = 1,
			};
			const auto DepthInfo = GetSDLSceneDepthTargetInfo(Gpu, Width, Height);
			auto *ReplacementColor = SDL_CreateGPUTexture(Gpu, &ColorInfo);
			auto *ReplacementDepth = SDL_CreateGPUTexture(Gpu, &DepthInfo);
			auto *ReplacementHdr = HdrSceneEnabled ? CreateSDLHdrScene(Gpu, Width, Height) : nullptr;
			if (!ReplacementColor || !ReplacementDepth || (HdrSceneEnabled && !ReplacementHdr)) {
				if (ReplacementColor) SDL_ReleaseGPUTexture(Gpu, ReplacementColor);
				if (ReplacementDepth) SDL_ReleaseGPUTexture(Gpu, ReplacementDepth);
				if (ReplacementHdr) SDL_ReleaseGPUTexture(Gpu, ReplacementHdr);
				throw std::runtime_error(std::format("Failed to create viewport targets: {}", SDL_GetError()));
			}
			// SDL retains submitted references until GPU completion. Pending readbacks
			// retain their own fixed slot buffers and fences across target replacement.
			if (ColorTexture) SDL_ReleaseGPUTexture(Gpu, ColorTexture);
			if (HdrSceneTexture) SDL_ReleaseGPUTexture(Gpu, HdrSceneTexture);
			if (DepthTexture) SDL_ReleaseGPUTexture(Gpu, DepthTexture);
			ColorTexture = ReplacementColor;
			HdrSceneTexture = ReplacementHdr;
			DepthTexture = ReplacementDepth;
			TemporalDepthSampleable = TemporalDepthAttempted = false;
			TemporalFallback = false;
			Metrics.TemporalDepthBytes = 0;
			BgraPixels = std::move(ReplacementPixels);
		}
	};

	EditorViewportRenderer::EditorViewportRenderer(std::uint32_t Width, std::uint32_t Height,
		bool EnableHdrScene, bool EnableInstancing, bool EnableSceneEnvelope, bool UseContiguousInstancing)
		: State(std::make_unique<Backend>()) {
		State->Width = Width;
		State->Height = Height;
		bool ReleaseStaging = false, BoundedUploads = false;
		ApplySDLResourceEconomicsControls(ReleaseStaging, BoundedUploads);
		// Private capture controls do not add a creator or protocol surface.
		const auto Experiment = [](const char *Name) {
			const auto *Value = SDL_getenv(Name);
			return Value ? std::string_view(Value) : std::string_view{};
		};
		const auto Visibility = Experiment("GARGANTUAN_RENDER_VISIBILITY");
		if (Visibility == "Linear") State->VisibilityMode = RenderVisibilityMode::Linear;
		else if (Visibility == "Automatic") State->VisibilityMode = RenderVisibilityMode::Automatic;
		else if (Visibility == "Indexed") State->VisibilityMode = RenderVisibilityMode::Indexed;
		else if (!Visibility.empty()) throw std::invalid_argument("[Renderer:Experiment] Invalid visibility mode");
		const auto Instances = Experiment("GARGANTUAN_RENDER_INSTANCING");
		if (Instances == "Off") EnableInstancing = false;
		else if (Instances == "Proof" || Instances == "Contiguous") {
			EnableInstancing = true;
			UseContiguousInstancing = Instances == "Contiguous";
		} else if (!Instances.empty()) throw std::invalid_argument("[Renderer:Experiment] Invalid instancing mode");
		const auto Reuse = Experiment("GARGANTUAN_RENDER_INSTANCE_REUSE");
		if (Reuse == "On") State->ReuseInstancePreparation = true;
		else if (Reuse == "Off") State->ReuseInstancePreparation = false;
		else if (!Reuse.empty()) throw std::invalid_argument("[Renderer:Experiment] Invalid instance reuse mode");
		const auto Shadows = Experiment("GARGANTUAN_RENDER_SHADOW_INDEX");
		if (Shadows == "Off") State->EnableShadowVisibilityIndex = false;
		else if (Shadows == "Automatic" || Shadows == "Indexed") {
			State->EnableShadowVisibilityIndex = true;
			State->ShadowVisibilityMode = Shadows == "Indexed" ? RenderVisibilityMode::Indexed : RenderVisibilityMode::Automatic;
		} else if (!Shadows.empty()) throw std::invalid_argument("[Renderer:Experiment] Invalid shadow index mode");
		// Each offscreen renderer holds its own SDL subsystem reference. A preview
		// must survive recreation/destruction of the authoring viewport, and vice versa.
		if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
			throw std::runtime_error(std::format("Failed to initialize SDL video: {}", SDL_GetError()));
		State->OwnsVideoSubsystem = true;
		State->Gpu = SDL_CreateGPUDevice(ShaderFormats, true, nullptr);
		if (!State->Gpu) {
			State->Destroy();
			throw std::runtime_error(std::format("Failed to create viewport GPU device: {}", SDL_GetError()));
		}
		State->HdrSceneEnabled = EnableHdrScene && SupportsSDLHdrScene(State->Gpu);
		// Match the mailbox byte order at the final render target when the driver supports it.
		const auto *ForceRgba = SDL_getenv("GARGANTUAN_VIEWPORT_FORCE_RGBA");
		if (!(ForceRgba && std::strcmp(ForceRgba, "1") == 0) && SDL_GPUTextureSupportsFormat(State->Gpu,
			SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET))
			State->ColorFormat = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
		State->EnableInstancing = EnableInstancing;
		State->EnableSceneEnvelope = EnableSceneEnvelope;
		State->UseContiguousInstancing = UseContiguousInstancing;
		if (EnableInstancing) {
			const auto SceneFormat = State->HdrSceneEnabled ? SDLHdrSceneFormat : State->ColorFormat;
			const float OutputMode = SceneFormat == SDLHdrSceneFormat ? 2.0f :
				SDLTargetEncodesSrgb(SceneFormat) ? 0.0f : 1.0f;
			State->InstanceResources = std::make_unique<SDLInstanceGpuCache>(State->Gpu, OutputMode, BoundedUploads);
		}
		State->MeshResources = std::make_unique<SDLMeshCache>(State->Gpu, &State->Metrics, nullptr, ReleaseStaging);
		State->TextureResources = std::make_unique<SDLTextureCache>(State->Gpu, &State->Metrics);
		State->SkinPalettes = std::make_unique<SDLSkinPaletteCache>(State->Gpu, &State->Metrics, &State->RemainingPaletteUploadFailures);

		SDL_GPUSamplerCreateInfo SamplerInfo{
			.min_filter = SDL_GPU_FILTER_LINEAR, .mag_filter = SDL_GPU_FILTER_LINEAR,
			.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR,
			.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
			.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
			.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
			.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL, .enable_compare = true,
		};
		State->ShadowSampler = SDL_CreateGPUSampler(State->Gpu, &SamplerInfo);
		if (!State->ShadowSampler) {
			State->Destroy();
			throw std::runtime_error(std::format("Failed to create viewport shadow resources: {}", SDL_GetError()));
		}
		try {
			State->RecreateTargets();
			const auto &Definitions = GetSDLRenderPassConstructors();
			State->RenderPasses.reserve(Definitions.size());
			for (const auto &Definition : Definitions) {
				if (Definition.Target == SDLPassTarget::Resolve && !State->HdrSceneEnabled) continue;
				const auto Format = State->HdrSceneEnabled && Definition.Target == SDLPassTarget::Scene
					? SDLHdrSceneFormat : State->ColorFormat;
				auto Pass = Definition.Construct(State->Gpu, Format, &State->Metrics);
				if (!Pass) throw std::runtime_error("Failed to construct viewport pass");
				State->RenderPasses.push_back({Definition.Phase, std::move(Pass)});
			}
		} catch (...) {
			State->Destroy();
			throw;
		}
	}

	EditorViewportRenderer::~EditorViewportRenderer() { if (State) State->Destroy(); }

	void EditorViewportRenderer::ResetTemporalHistory() {
		if (!State) return;
		if (State->TemporalPolicyActive || State->Temporal.Sequence) ++State->Metrics.TemporalResets;
		State->Temporal.Reset();
		State->TemporalMetadataUnavailable = false;
		State->TemporalHaveResourceWitness = false;
		State->Metrics.TemporalSubmittedSequence = 0;
		State->Metrics.TemporalCpuCapacityBytes = State->Temporal.GetCpuCapacityBytes();
		for (auto &[Phase, Pass] : State->RenderPasses) Pass->ResetTemporalHistory();
	}

	void EditorViewportRenderer::SetEffectsQuality(const RenderEffectsQuality &Quality) {
		if (Quality.BloomLevels > 6 || Quality.OcclusionSamples < 4 || Quality.OcclusionSamples > 16 ||
			Quality.OcclusionResolutionDivisor < 1 || Quality.OcclusionResolutionDivisor > 4 ||
			Quality.ContactShadowSamples < 4 || Quality.ContactShadowSamples > 16 ||
			Quality.ContactShadowResolutionDivisor < 1 || Quality.ContactShadowResolutionDivisor > 4 ||
			Quality.AtmosphereSamples < 8 || Quality.AtmosphereSamples > 32)
			throw std::invalid_argument("[Renderer:Quality] Invalid viewport effect quality");
		if (State->EffectsQuality.MaskMipmaps != Quality.MaskMipmaps) {
			State->ShadowCache.Invalidate();
			State->SpotShadowAtlas.Invalidate();
		}
		State->EffectsQuality = Quality;
	}

	void EditorViewportRenderer::SetGraphicsQuality(std::optional<PlayerGraphicsSettings> Quality) {
		if (Quality) {
			if (!IsValidRenderQuality(Quality->RenderQuality) || !IsValidPlayerEffects(*Quality) ||
				!IsValidPlayerAntialiasing(Quality->Antialiasing) || !IsValidPlayerShadowQuality(Quality->ShadowQuality) ||
				Quality->Fog != "Authored" || Quality->RenderDistance != 0)
				throw std::invalid_argument("[Renderer:Quality] Invalid viewport graphics quality");
			if (Quality->Antialiasing != "Off" && !State->HdrSceneEnabled)
				throw std::invalid_argument("[Renderer:Quality] Antialiasing requires the supported HDR scene resolve");
		}
		if (State->GraphicsQuality == Quality) return;
		if ((!State->GraphicsQuality && Quality) || (State->GraphicsQuality && !Quality) ||
			(State->GraphicsQuality && Quality && State->GraphicsQuality->Antialiasing != Quality->Antialiasing))
		{
			ResetTemporalHistory();
			State->TemporalFallback = false;
			State->TemporalDepthAttempted = false;
		}
		State->GraphicsQuality = std::move(Quality);
		State->GraphicsOverlay = {};
		State->ShadowCache.Invalidate();
		State->SpotShadowAtlas.Invalidate();
		if (State->Projection.GetLastPublicationId() != InvalidRenderPublicationId) State->RequiresFullResync = true;
	}

	std::string EditorViewportRenderer::GetEffectiveAntialiasing() const {
		if (!State->HdrSceneEnabled || !State->GraphicsQuality) return "Off";
		return State->GraphicsQuality->Antialiasing == "TAA" && State->TemporalFallback ? "FXAA" : State->GraphicsQuality->Antialiasing;
	}
	std::string EditorViewportRenderer::GetEffectiveShadowQuality() const {
		return State->GraphicsQuality ? GetEffectivePlayerShadowQuality(*State->GraphicsQuality) : "Authored";
	}

	bool EditorViewportRenderer::UsesHdrScene() const { return State && State->HdrSceneEnabled; }
	bool EditorViewportRenderer::UsesNativeBgra() const { return State->ColorFormat == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM; }
	const char *EditorViewportRenderer::GetGpuBackend() const { return SDL_GetGPUDeviceDriver(State->Gpu); }
	const char *EditorViewportRenderer::GetGpuAdapter() const {
		return SDL_GetStringProperty(SDL_GetGPUDeviceProperties(State->Gpu), SDL_PROP_GPU_DEVICE_NAME_STRING, "Unknown");
	}

	void EditorViewportRenderer::Resize(std::uint32_t Width, std::uint32_t Height) {
		if (!State || (Width == State->Width && Height == State->Height)) return;
		terrain::trace::Scope Trace("ViewportResize", 0, 0, Width, Height);
		const auto PreviousWidth = State->Width;
		const auto PreviousHeight = State->Height;
		State->Width = Width;
		State->Height = Height;
		try { State->RecreateTargets(); }
		catch (...) { State->Width = PreviousWidth; State->Height = PreviousHeight; throw; }
		CancelPresentations();
		ResetTemporalHistory();
		State->Projection.Clear();
		State->RequiresFullResync = true;
	}

	void EditorViewportRenderer::ApplyPublication(RenderPublicationPtr Publication) {
		if (!State || !State->Gpu) throw std::logic_error("Viewport renderer is not initialized");
		if (!Publication) throw std::invalid_argument("Viewport requires an immutable RenderPublication");
		terrain::trace::Scope Trace("ViewportApplyPublication", Publication->Id, 0,
			Publication->FullResync, Publication->TextureCreates.size(), Publication->MeshCreates.size());
		if (State->RequiresFullResync && !Publication->FullResync)
			throw std::logic_error("Viewport renderer requires a full RenderPublication after resource recovery");
		if (!State->RequiresFullResync && Publication->Id != InvalidRenderPublicationId && State->Projection.GetLastPublicationId() == Publication->Id) return;
		if (State->GraphicsQuality) {
			auto Effective = std::make_shared<RenderPublication>(*Publication);
			Effective->EnvironmentChanged |= State->GraphicsOverlay.Apply(Effective->Frame, *State->GraphicsQuality);
			Publication = std::move(Effective);
		}
		bool ApplyingNativeResources = false;
		try {
			State->ShadowCache.ApplyPublication(State->Projection, *Publication);
			State->SpotShadowAtlas.ApplyPublication(State->Projection, *Publication);
			{
				terrain::trace::Scope Phase("ViewportProjection", Publication->Id);
				(void)State->Projection.Apply(*Publication);
			}
			State->VisualUploadBudget.Reset(State->Projection.GetFrame().BoundedVisualPreparation);
			if (State->EnableInstancing && State->InstanceResources)
				(void)State->InstanceResources->Apply(*Publication);
			ApplyingNativeResources = true;
			{
				terrain::trace::Scope Phase("ViewportMeshApply", Publication->Id);
				State->MeshResources->ApplyPublication(*Publication);
			}
			State->MeshResources->VisitTerrainBlendPalettes(State->Projection,[&](const auto &Palette) {
				(void)State->TextureResources->FindTerrainBlendPalette(Palette);
			});
			State->TextureResources->ApplyPublication(*Publication, &State->VisualUploadBudget);
			const auto MaskGeneration = State->TextureResources->GetMaskViewGeneration();
			if (MaskGeneration != State->MaskViewGeneration) {
				State->ShadowCache.Invalidate();
				State->SpotShadowAtlas.Invalidate();
				State->MaskViewGeneration = MaskGeneration;
			}
			State->SkinPalettes->ApplyPublication(*Publication);
		} catch (const std::invalid_argument &) {
			// Neutral validation rejects before changing the last accepted projection.
			if (ApplyingNativeResources) State->InvalidatePublication();
			throw;
		} catch (...) {
			State->InvalidatePublication();
			throw;
		}
		State->RequiresFullResync = false;
		if (Publication->FullResync) State->ShadowPoseRevisions.clear();
		for (const auto &Remove : Publication->Removes)
			State->ShadowPoseRevisions.erase(Remove.Object);
	}

	void EditorViewportRenderer::SubmitReadback(RenderPublicationPtr Publication, std::uint32_t SlotIndex, bool DownloadBgra) {
		terrain::trace::Scope Trace("ViewportSubmitReadback", Publication ? Publication->Id : 0,
			SlotIndex, State->Width, State->Height);
		const auto TotalStart = std::chrono::steady_clock::now();
		auto &Slot = State->Readbacks.at(SlotIndex);
		if (Slot.Fence) throw std::logic_error("Viewport readback slot is still submitted");
		State->TextureResources->BeginMaskDraw();
		ApplyPublication(std::move(Publication));
		const auto &FrameState = State->Projection.GetFrame();
		if (FrameState.ViewportWidth != State->Width || FrameState.ViewportHeight != State->Height)
			throw std::invalid_argument("RenderPublication dimensions do not match the viewport target");
		const auto Bytes = static_cast<std::uint32_t>(State->Width * State->Height * 4ull);
		if (DownloadBgra && (!Slot.Buffer || Slot.Bytes != Bytes)) {
			// This slot has no submitted fence. Its completed old storage need not
			// coexist with a replacement allocation during resize.
			if (Slot.Buffer) SDL_ReleaseGPUTransferBuffer(State->Gpu, Slot.Buffer);
			State->ReadbackMetrics.StagingBytes -= Slot.Bytes;
			Slot.Buffer = nullptr;
			Slot.Bytes = 0;
			SDL_GPUTransferBufferCreateInfo Info{.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = Bytes};
			auto *Replacement = SDL_CreateGPUTransferBuffer(State->Gpu, &Info);
			if (!Replacement) throw std::runtime_error(std::format("Failed to create viewport readback slot: {}", SDL_GetError()));
			State->ReadbackMetrics.StagingBytes += Bytes;
			State->ReadbackMetrics.PeakStagingBytes = std::max(State->ReadbackMetrics.PeakStagingBytes, State->ReadbackMetrics.StagingBytes);
			Slot.Buffer = Replacement;
			Slot.Bytes = Bytes;
		}
		try {
			terrain::trace::Scope Phase("ViewportMeshUpload");
			State->MeshResources->UploadToGpu();
		} catch (...) {
			State->InvalidatePublication();
			throw;
		}
		auto *Commands = SDL_AcquireGPUCommandBuffer(State->Gpu);
		if (!Commands) throw std::runtime_error(std::format("Failed to acquire viewport command buffer: {}", SDL_GetError()));
		SDLFrameContext Frame(
			State->Projection, *State->MeshResources, *State->SkinPalettes, State->ShadowCache, State->ShadowPoseRevisions);
		Frame.Commands = Commands;
		Frame.PreserveSceneDepth = !DownloadBgra;
		Frame.UseSolidShadowDepth = State->UseSolidShadowDepth;
		Frame.EnableShadowVisibilityIndex = State->EnableShadowVisibilityIndex;
		Frame.ShadowVisibilityMode = State->ShadowVisibilityMode;
		Frame.EffectsQuality = State->GraphicsQuality ? GetPlayerEffectsQuality(*State->GraphicsQuality) : State->EffectsQuality;
		Frame.PlayerShadowsEnabled = GetEffectiveShadowQuality() != "Off";
		Frame.PlayerAntialiasing = GetEffectiveAntialiasing() == "FXAA";
		Frame.Metrics = &State->Metrics;
		Frame.SwapchainTexture = State->ColorTexture;
		Frame.HdrSceneTexture = State->HdrSceneTexture;
		Frame.DepthTexture = State->DepthTexture;
		Frame.ShadowSampler = State->ShadowSampler;
		Frame.TextureResources = State->TextureResources.get();
		Frame.VisualUploadBudget = &State->VisualUploadBudget;
		Frame.InstanceResources = State->InstanceResources.get();
		Frame.EnableInstancing = State->EnableInstancing && State->InstanceResources &&
			State->InstanceResources->GetRecords().IsAvailable();
		Frame.EnableSceneEnvelope = State->EnableSceneEnvelope;
		Frame.UseContiguousInstancing = State->UseContiguousInstancing;
		Frame.ReuseInstancePreparation = State->ReuseInstancePreparation;
		Frame.UseCompactTraversal = State->UseCompactTraversal;
		Frame.VisibilityMode = State->VisibilityMode;
		Frame.MaterialSamplers = &State->MaterialSamplers;
		Frame.Width = State->Width;
		Frame.Height = State->Height;
		try {
			const bool Requested = DownloadBgra && State->HdrSceneEnabled && State->GraphicsQuality && State->GraphicsQuality->Antialiasing == "TAA";
			if (Requested || State->TemporalPolicyActive) {
				const auto TemporalStart = std::chrono::steady_clock::now();
				if (Requested && State->TemporalHaveResourceWitness &&
					(State->TemporalResidencyWitness != State->TextureResources->GetResidencyGeneration() ||
					 State->TemporalMaterialWitness != State->TextureResources->GetMaterialViewGeneration() ||
					 State->TemporalMaskWitness != State->TextureResources->GetMaskViewGeneration())) ResetTemporalHistory();
				State->TemporalCandidateResidency = State->TextureResources->GetResidencyGeneration();
				State->TemporalCandidateMask = State->TextureResources->GetMaskViewGeneration();
				State->TemporalCandidateMaterial = State->TextureResources->GetMaterialViewGeneration();
				const bool WasSampleable = State->TemporalDepthSampleable;
				Frame.TemporalRequested = Requested && State->TemporalCandidateMaterial != ~std::uint64_t{0} && PrepareSDLTemporalSceneDepth(State->Gpu, State->DepthTexture,
					Frame.Width, Frame.Height, State->TemporalDepthSampleable, State->TemporalDepthAttempted);
				Frame.DepthTexture = State->DepthTexture;
				if (!WasSampleable && State->TemporalDepthSampleable) ++State->Metrics.TemporalDepthAllocations;
				State->Metrics.TemporalDepthBytes = State->TemporalDepthSampleable ? std::uint64_t{Frame.Width} * Frame.Height * 4 : 0;
				for (auto &[Phase, Pass] : State->RenderPasses) Frame.TemporalReady |= Pass->PrepareTemporal(State->Gpu, Frame);
				Frame.TemporalReady &= !State->TemporalMetadataUnavailable;
				if (Frame.TemporalReady) {
					try { State->Temporal.Begin(State->Projection, Frame.Width, Frame.Height); }
					catch (const std::bad_alloc &) {
						State->Temporal.Abort();
						State->TemporalMetadataUnavailable = true;
						Frame.TemporalReady = false;
						for (auto &[Phase, Pass] : State->RenderPasses) Pass->ResetTemporalHistory();
					}
					if (Frame.TemporalReady) {
						Frame.TemporalFrame = &State->Temporal;
						Frame.CameraViewProjection = State->Temporal.CurrentViewProjection;
						Frame.CameraProjection = Frame.CameraViewProjection * glm::inverse(FrameState.Camera.ViewMatrix);
						Frame.PreserveSceneDepth = true;
						State->Metrics.TemporalCpuCapacityBytes = State->Temporal.GetCpuCapacityBytes();
					}
				} else if (State->TemporalPolicyActive) State->Temporal.Reset();
				if (Requested && !Frame.TemporalReady && !State->TemporalFallback)
					SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "[Renderer:Temporal] Optional history/depth unavailable; using unjittered FXAA.");
				State->TemporalFallback = Requested && !Frame.TemporalReady;
				State->Metrics.TemporalCpuCapacityBytes = State->Temporal.GetCpuCapacityBytes();
				Frame.PlayerAntialiasing = GetEffectiveAntialiasing() == "FXAA" || (Requested && !Frame.TemporalReady);
				State->TemporalPolicyActive = Requested;
				State->Metrics.TemporalPrepareNanoseconds += static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
					std::chrono::steady_clock::now() - TemporalStart).count());
			}
			State->ShadowResources.PrepareFrame(State->Gpu, Frame, State->SpotShadowAtlas);
			if (Frame.EnableInstancing) {
				try { State->InstanceResources->Upload(Commands, &State->Metrics); }
				catch (const std::exception &Error) {
					LOG_WARN(App, "[Renderer:Instances] Disabled optional viewport instancing: %s", Error.what());
					State->InstanceResources->OnFrameAborted();
					State->EnableInstancing = false;
					Frame.EnableInstancing = false;
				}
			}
			for (auto &[Phase, Pass] : State->RenderPasses) {
				if (Frame.TemporalReady && Phase == SDLPassPhase::Resolve &&
					(State->TemporalCandidateResidency != State->TextureResources->GetResidencyGeneration() ||
					 State->TemporalCandidateMaterial != State->TextureResources->GetMaterialViewGeneration() ||
					 State->TemporalCandidateMask != State->TextureResources->GetMaskViewGeneration())) {
					State->Temporal.HistoryValid = false;
					State->TemporalCandidateResidency = State->TextureResources->GetResidencyGeneration();
					State->TemporalCandidateMask = State->TextureResources->GetMaskViewGeneration();
					State->TemporalCandidateMaterial = State->TextureResources->GetMaterialViewGeneration();
					++State->Metrics.TemporalResets;
				}
				if (Phase == SDLPassPhase::Gui) State->Viewports.Draw(State->Gpu, Frame);
				if (auto *Recorded = Pass->Draw(State->Gpu, Frame)) SDL_EndGPURenderPass(Recorded);
				if (State->PostShadowFailure && Phase == SDLPassPhase::Shadow) {
					State->PostShadowFailure = false;
					throw std::runtime_error("[Renderer:Shadow] injected post-shadow failure");
				}
				if (State->PostSkyFailure && Phase == SDLPassPhase::Sky) {
					State->PostSkyFailure = false;
					throw std::runtime_error("[Renderer:Probe] injected post-sky failure");
				}
				if (State->PostResolveFailure && Phase == SDLPassPhase::Resolve) {
					State->PostResolveFailure = false;
					throw std::runtime_error("[Renderer:PostProcessing] injected post-resolve failure");
				}
			}
		} catch (...) {
			if (Frame.TemporalRequested || State->TemporalPolicyActive) State->Temporal.Abort();
			if (State->InstanceResources) State->InstanceResources->OnFrameAborted();
			State->Viewports.OnFrameAborted();
			for (auto &[Phase, Pass] : State->RenderPasses) Pass->OnFrameAborted();
			SDL_CancelGPUCommandBuffer(Commands);
			throw;
		}
		if (DownloadBgra) {
			auto *CopyPass = SDL_BeginGPUCopyPass(Commands);
			if (!CopyPass) {
				if (State->TemporalPolicyActive) State->Temporal.Abort();
				if (State->InstanceResources) State->InstanceResources->OnFrameAborted();
				State->Viewports.OnFrameAborted();
				for (auto &[Phase, Pass] : State->RenderPasses) Pass->OnFrameAborted();
				SDL_CancelGPUCommandBuffer(Commands);
				throw std::runtime_error(std::format("Failed to begin viewport download: {}", SDL_GetError()));
			}
			SDL_GPUTextureRegion Source{.texture = State->ColorTexture, .w = State->Width, .h = State->Height, .d = 1};
			SDL_GPUTextureTransferInfo Destination{
				.transfer_buffer = Slot.Buffer, .pixels_per_row = State->Width, .rows_per_layer = State->Height,
			};
			SDL_DownloadFromGPUTexture(CopyPass, &Source, &Destination);
			SDL_EndGPUCopyPass(CopyPass);
		}
		auto *Fence = SDL_SubmitGPUCommandBufferAndAcquireFence(Commands);
		if (!Fence) {
			if (State->TemporalPolicyActive) State->Temporal.Abort();
			if (State->InstanceResources) State->InstanceResources->OnFrameAborted();
			State->Viewports.OnFrameAborted();
			for (auto &[Phase, Pass] : State->RenderPasses) Pass->OnFrameAborted();
			throw std::runtime_error(std::format("Failed to submit viewport frame: {}", SDL_GetError()));
		}
		// Commit cache state on successful submission, independently of readback.
		Slot.Fence = Fence;
		Slot.Width = State->Width;
		Slot.Height = State->Height;
		Slot.Discard = false;
		Slot.Started = TotalStart;
		Slot.Submitted = std::chrono::steady_clock::now();
		Slot.RenderSubmission = std::chrono::duration_cast<std::chrono::microseconds>(Slot.Submitted - TotalStart);
		if (Frame.TemporalReady) {
			State->Metrics.TemporalValidHistoryFrames += State->Temporal.HistoryValid ? 1 : 0;
			State->Temporal.Commit();
			State->Metrics.TemporalSubmittedSequence = State->Temporal.Sequence;
			State->Metrics.TemporalCpuCapacityBytes = State->Temporal.GetCpuCapacityBytes();
			State->TemporalHaveResourceWitness = true;
			State->TemporalResidencyWitness = State->TemporalCandidateResidency;
			State->TemporalMaskWitness = State->TemporalCandidateMask;
			State->TemporalMaterialWitness = State->TemporalCandidateMaterial;
		}
		if (State->InstanceResources) State->InstanceResources->OnFrameSubmitted();
		if (State->ShadowCache.OnFrameSubmitted()) ++State->Metrics.ShadowMapBuilds;
		++State->Metrics.FramesSubmitted;
		if (DownloadBgra) State->ReadbackMetrics.ColorDownloadBytes += Bytes;
		State->ShadowResources.OnFrameSubmitted();
		State->Viewports.OnFrameSubmitted();
		for (auto &[Phase, Pass] : State->RenderPasses) Pass->OnFrameSubmitted();
		(void)State->SpotShadowAtlas.OnFrameSubmitted();
	}

	EditorViewportCaptureView EditorViewportRenderer::ExtractReadback(std::uint32_t SlotIndex) {
		auto &Slot = State->Readbacks.at(SlotIndex);
		terrain::trace::Scope Trace("ViewportExtractReadback", Slot.Sequence, SlotIndex, Slot.Width, Slot.Height);
		const auto ReadbackComplete = std::chrono::steady_clock::now();
		State->BgraPixels.resize(Slot.Bytes);
		auto *Rgba = static_cast<const std::uint8_t *>(SDL_MapGPUTransferBuffer(State->Gpu, Slot.Buffer, false));
		if (!Rgba) {
			throw std::runtime_error(std::format("Failed to map viewport frame: {}", SDL_GetError()));
		}
		if (UsesNativeBgra()) {
			std::memcpy(State->BgraPixels.data(), Rgba, State->BgraPixels.size());
		} else for (std::size_t Index = 0; Index < State->BgraPixels.size(); Index += 4) {
			State->BgraPixels[Index] = Rgba[Index + 2];
			State->BgraPixels[Index + 1] = Rgba[Index + 1];
			State->BgraPixels[Index + 2] = Rgba[Index];
			State->BgraPixels[Index + 3] = Rgba[Index + 3];
		}
		SDL_UnmapGPUTransferBuffer(State->Gpu, Slot.Buffer);
		const auto Extracted = std::chrono::steady_clock::now();
		return {
			.Width = Slot.Width,
			.Height = Slot.Height,
			.BgraPixels = State->BgraPixels,
			.RenderSubmission = Slot.RenderSubmission,
			.CpuExtraction = std::chrono::duration_cast<std::chrono::microseconds>(Extracted - ReadbackComplete),
			.Total = std::chrono::duration_cast<std::chrono::microseconds>(Extracted - Slot.Started),
		};
	}

	EditorViewportCaptureView EditorViewportRenderer::CaptureBgra(RenderPublicationPtr Publication) {
		constexpr auto Index = EditorViewportPresentationSlots;
		auto &Slot = State->Readbacks[Index];
		// A failed explicit wait leaves ownership intact for device teardown.
		if (Slot.Fence) throw std::logic_error("An explicit viewport capture has not retired");
		SubmitReadback(std::move(Publication), Index);
		const auto Start = std::chrono::steady_clock::now();
		++State->ReadbackMetrics.SynchronousWaits;
		const bool Complete = SDL_WaitForGPUFences(State->Gpu, true, &Slot.Fence, 1);
		const auto Wait = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - Start);
		State->ReadbackMetrics.SynchronousWaitUs += static_cast<std::uint64_t>(Wait.count());
		if (!Complete) throw std::runtime_error(std::format("Failed to wait for viewport frame: {}", SDL_GetError()));
		EditorViewportCaptureView Capture;
		try { Capture = ExtractReadback(Index); }
		catch (...) { SDL_ReleaseGPUFence(State->Gpu, Slot.Fence); Slot.Fence = nullptr; throw; }
		SDL_ReleaseGPUFence(State->Gpu, Slot.Fence);
		Slot.Fence = nullptr;
		Capture.GpuReadbackWait = Wait;
		return Capture;
	}

	std::optional<EditorViewportPresentationTicket> EditorViewportRenderer::TrySubmitPresentation(RenderPublicationPtr Publication) {
		if (!Publication) throw std::invalid_argument("Viewport requires an immutable RenderPublication");
		for (std::uint32_t Index = 0; Index < EditorViewportPresentationSlots; ++Index) {
			auto &Slot = State->Readbacks[Index];
			if (Slot.Fence) continue;
			SubmitReadback(std::move(Publication), Index);
			Slot.Sequence = State->NextReadbackSequence++;
			terrain::trace::Event("ViewportReadbackSubmitted", Slot.Sequence, Index, Slot.Width, Slot.Height);
			++State->ReadbackMetrics.Submitted;
			++State->ReadbackMetrics.Pending;
			State->ReadbackMetrics.PeakPending = std::max(State->ReadbackMetrics.PeakPending, State->ReadbackMetrics.Pending);
			return EditorViewportPresentationTicket{Slot.Sequence, Index};
		}
		// Skipping an incremental publication loses the native chain. Do not
		// enqueue uploads while images are backed up; recover from one full state.
		State->RequiresFullResync = true;
		++State->ReadbackMetrics.SkippedBusy;
		return std::nullopt;
	}

	EditorViewportPresentationReadiness EditorViewportRenderer::GetPresentationReadiness() const {
		if (!State) return {};
		std::uint32_t Pending = 0;
		for (std::uint32_t Index = 0; Index < EditorViewportPresentationSlots; ++Index)
			Pending += State->Readbacks[Index].Fence != nullptr;
		return {Pending < EditorViewportPresentationSlots, State->RequiresFullResync, Pending};
	}

	void EditorViewportRenderer::CancelPresentations() {
		if (!State) return;
		for (std::uint32_t Index = 0; Index < EditorViewportPresentationSlots; ++Index) {
			auto &Slot = State->Readbacks[Index];
			if (Slot.Fence && !Slot.Discard) {
				Slot.Discard = true;
				++State->ReadbackMetrics.Cancelled;
			}
		}
	}

	std::optional<EditorViewportPresentationFrame> EditorViewportRenderer::TakeLatestPresentation() {
		std::array<bool, EditorViewportPresentationSlots> Complete{};
		std::optional<std::uint32_t> Latest;
		for (std::uint32_t Index = 0; Index < EditorViewportPresentationSlots; ++Index) {
			auto &Slot = State->Readbacks[Index];
			if (!Slot.Fence) continue;
			++State->ReadbackMetrics.FencePolls;
			Complete[Index] = SDL_QueryGPUFence(State->Gpu, Slot.Fence);
			if (Complete[Index] && !Slot.Discard && Slot.Sequence > State->LastPresentedSequence &&
				(!Latest || Slot.Sequence > State->Readbacks[*Latest].Sequence)) Latest = Index;
		}
		std::optional<EditorViewportPresentationFrame> Result;
		if (Latest) {
			auto &Slot = State->Readbacks[*Latest];
			terrain::trace::Event("ViewportFenceReady", Slot.Sequence, *Latest, Slot.Width, Slot.Height);
			try { Result = EditorViewportPresentationFrame{{Slot.Sequence, *Latest}, ExtractReadback(*Latest)}; }
			catch (...) { Slot.Discard = true; throw; }
			State->LastPresentedSequence = Slot.Sequence;
			State->LastImageStarted = Slot.Started;
			const auto Now = std::chrono::steady_clock::now();
			State->ReadbackMetrics.LastCompletionLatencyUs = static_cast<std::uint64_t>(
				std::chrono::duration_cast<std::chrono::microseconds>(Now - Slot.Submitted).count());
			State->ReadbackMetrics.LastFrameAgeUs = static_cast<std::uint64_t>(Result->Capture.Total.count());
		}
		for (std::uint32_t Index = 0; Index < EditorViewportPresentationSlots; ++Index) {
			if (!Complete[Index]) continue;
			auto &Slot = State->Readbacks[Index];
			SDL_ReleaseGPUFence(State->Gpu, Slot.Fence);
			Slot.Fence = nullptr;
			--State->ReadbackMetrics.Pending;
			++State->ReadbackMetrics.Completed;
			if (!Latest || Index != *Latest) ++State->ReadbackMetrics.Dropped;
		}
		return Result;
	}

	EditorViewportReadbackMetrics EditorViewportRenderer::GetReadbackMetrics() const {
		if (!State) return {};
		auto Metrics = State->ReadbackMetrics;
		const auto Now = std::chrono::steady_clock::now();
		if (State->LastImageStarted != std::chrono::steady_clock::time_point{})
			Metrics.LastImageAgeUs = static_cast<std::uint64_t>(
				std::chrono::duration_cast<std::chrono::microseconds>(Now - State->LastImageStarted).count());
		for (std::uint32_t Index = 0; Index < EditorViewportPresentationSlots; ++Index) {
			const auto &Slot = State->Readbacks[Index];
			if (Slot.Fence) Metrics.OldestPendingAgeUs = std::max(Metrics.OldestPendingAgeUs, static_cast<std::uint64_t>(
				std::chrono::duration_cast<std::chrono::microseconds>(Now - Slot.Started).count()));
		}
		return Metrics;
	}

	EditorViewportFrame EditorViewportRenderer::Capture(RenderPublicationPtr Publication) {
		const auto Captured = CaptureBgra(std::move(Publication));
		EditorViewportFrame Result{.Width = Captured.Width, .Height = Captured.Height};
		Result.RenderSubmission=Captured.RenderSubmission;
		Result.GpuReadbackWait=Captured.GpuReadbackWait;
		Result.CpuExtraction=Captured.CpuExtraction;
		const auto ConversionStart=std::chrono::steady_clock::now();
		Result.RgbPixels.resize(static_cast<std::size_t>(Captured.Width) * Captured.Height * 3);
		for (std::size_t SourceIndex = 0, DestinationIndex = 0;
			SourceIndex < Captured.BgraPixels.size(); SourceIndex += 4, DestinationIndex += 3) {
			Result.RgbPixels[DestinationIndex] = Captured.BgraPixels[SourceIndex + 2];
			Result.RgbPixels[DestinationIndex + 1] = Captured.BgraPixels[SourceIndex + 1];
			Result.RgbPixels[DestinationIndex + 2] = Captured.BgraPixels[SourceIndex];
		}
		Result.CpuExtraction+=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-ConversionStart);
		return Result;
	}

	EditorViewportRadianceFrame EditorViewportRenderer::CaptureRadiance(RenderPublicationPtr Publication) {
		if (!State || !State->HdrSceneEnabled || State->Width > 256 || State->Height > 256)
			throw std::invalid_argument("[Renderer:Radiance] Requires an HDR viewport no larger than 256x256");
		// Raw HDR/device-Z diagnostics retain their original unjittered camera
		// meaning. This explicit operation is a deliberate temporal discontinuity.
		const bool HadTemporal = State->TemporalPolicyActive ||
			(State->GraphicsQuality && State->GraphicsQuality->Antialiasing == "TAA");
		struct ResetHistoryOnExit {
			EditorViewportRenderer &Renderer;
			bool Enabled;
			~ResetHistoryOnExit() { if (Enabled) Renderer.ResetTemporalHistory(); }
		} Reset{*this, HadTemporal};
		if (HadTemporal) ResetTemporalHistory();
		// Reuse ordinary production rendering without a discarded SDR download.
		auto &RenderSlot = State->Readbacks[EditorViewportPresentationSlots];
		SubmitReadback(std::move(Publication), EditorViewportPresentationSlots, false);
		const auto FailureStage = std::exchange(State->RadianceFailureStage, 0u);
		const auto InjectFailure = [&](std::uint32_t Stage) {
			if (FailureStage == Stage) throw std::runtime_error("[Renderer:Radiance] injected setup failure");
		};
		const auto WaitExplicitFence = [&] {
			const auto Started = std::chrono::steady_clock::now();
			++State->ReadbackMetrics.SynchronousWaits;
			const bool Complete = SDL_WaitForGPUFences(State->Gpu, true, &RenderSlot.Fence, 1);
			State->ReadbackMetrics.SynchronousWaitUs += static_cast<std::uint64_t>(
				std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - Started).count());
			return Complete;
		};
		const auto RetireExplicitFence = [&] {
			SDL_ReleaseGPUFence(State->Gpu, std::exchange(RenderSlot.Fence, nullptr));
		};
		const auto Release = [Gpu = State->Gpu](SDL_GPUTransferBuffer *Buffer) {
			if (Buffer) SDL_ReleaseGPUTransferBuffer(Gpu, Buffer);
		};
		std::unique_ptr<SDL_GPUTransferBuffer, decltype(Release)> Buffer(nullptr, Release);
		SDL_GPUCommandBuffer *Commands = nullptr;
		bool CompletionWaitFailed = false;
		try {
			const auto Pixels = State->Width * State->Height;
			const auto HdrBytes = Pixels * 8u;
			const SDL_GPUTransferBufferCreateInfo Info{
				.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = HdrBytes + Pixels * 4u};
			InjectFailure(1);
			Buffer.reset(SDL_CreateGPUTransferBuffer(State->Gpu, &Info));
			if (!Buffer) throw std::runtime_error(std::format("[Renderer:Radiance] Transfer allocation failed: {}", SDL_GetError()));
			InjectFailure(2);
			Commands = SDL_AcquireGPUCommandBuffer(State->Gpu);
			if (!Commands) throw std::runtime_error(std::format("[Renderer:Radiance] Command allocation failed: {}", SDL_GetError()));
			InjectFailure(3);
			auto *Copy = SDL_BeginGPUCopyPass(Commands);
			if (!Copy) throw std::runtime_error(std::format("[Renderer:Radiance] Copy pass failed: {}", SDL_GetError()));
			SDL_GPUTextureRegion Source{.texture = State->HdrSceneTexture, .w = State->Width, .h = State->Height, .d = 1};
			SDL_GPUTextureTransferInfo Destination{.transfer_buffer = Buffer.get(),
				.pixels_per_row = State->Width, .rows_per_layer = State->Height};
			SDL_DownloadFromGPUTexture(Copy, &Source, &Destination);
			Source.texture = State->DepthTexture;
			Destination.offset = HdrBytes;
			SDL_DownloadFromGPUTexture(Copy, &Source, &Destination);
			SDL_EndGPUCopyPass(Copy);
			InjectFailure(4);
			auto *Fence = SDL_SubmitGPUCommandBufferAndAcquireFence(std::exchange(Commands, nullptr));
			if (!Fence) throw std::runtime_error(std::format("[Renderer:Radiance] Submit failed: {}", SDL_GetError()));
			// The ordered HDR/depth fence covers both this copy and the preceding
			// scene. Retain that stronger fence if completion cannot be proven.
			SDL_ReleaseGPUFence(State->Gpu, RenderSlot.Fence);
			RenderSlot.Fence = Fence;
			if (!WaitExplicitFence()) {
				CompletionWaitFailed = true;
				throw std::runtime_error(std::format("[Renderer:Radiance] Wait failed: {}", SDL_GetError()));
			}
			RetireExplicitFence();
			InjectFailure(5);
			const auto *Mapped = static_cast<const std::uint8_t *>(SDL_MapGPUTransferBuffer(State->Gpu, Buffer.get(), false));
			if (!Mapped) throw std::runtime_error(std::format("[Renderer:Radiance] Map failed: {}", SDL_GetError()));
			EditorViewportRadianceFrame Result{.Width = State->Width, .Height = State->Height};
			try {
				Result.RgbaPixels.resize(Pixels * 4u);
				Result.DepthPixels.resize(Pixels);
				for (std::size_t Index = 0; Index < Result.RgbaPixels.size(); ++Index) {
					std::uint16_t Half;
					std::memcpy(&Half, Mapped + Index * 2u, sizeof(Half));
					Result.RgbaPixels[Index] = glm::unpackHalf1x16(Half);
				}
				std::memcpy(Result.DepthPixels.data(), Mapped + HdrBytes, Pixels * sizeof(float));
			} catch (...) {
				SDL_UnmapGPUTransferBuffer(State->Gpu, Buffer.get());
				throw;
			}
			SDL_UnmapGPUTransferBuffer(State->Gpu, Buffer.get());
			return Result;
		} catch (...) {
			// Only explicit capture may wait to retire a submitted scene after a
			// healthy setup failure. Never free/reuse a slot on unproven completion.
			if (Commands) SDL_CancelGPUCommandBuffer(Commands);
			if (RenderSlot.Fence && !CompletionWaitFailed && WaitExplicitFence()) RetireExplicitFence();
			// Buffer outlives cancellation and retires through SDL if submitted.
			throw;
		}
	}

	std::optional<EditorViewportPick> EditorViewportRenderer::Pick(float X, float Y) const {
		if (!State || State->RequiresFullResync) return std::nullopt;
		return PickEditorViewport(State->Projection, X, Y);
	}

	void EditorViewportRenderer::InjectPaletteUploadFailureForTesting() {
		State->RemainingPaletteUploadFailures = 1;
	}
	void EditorViewportRenderer::InjectPostShadowFailureForTesting() {
		State->PostShadowFailure = true;
	}
	void EditorViewportRenderer::InjectLegacyShadowAllocationFailureForTesting() {
		State->ShadowResources.InjectLegacyAllocationFailureForTesting();
	}
	void EditorViewportRenderer::InjectPostSkyFailureForTesting() {
		State->PostSkyFailure = true;
	}
	void EditorViewportRenderer::InjectPostResolveFailureForTesting() {
		State->PostResolveFailure = true;
	}
	void EditorViewportRenderer::InjectTemporalDepthFailureForTesting() {
		State->TemporalDepthAttempted = true;
		State->TemporalDepthSampleable = false;
	}
	glm::vec2 EditorViewportRenderer::GetTemporalJitterForTesting() const { return State->Temporal.JitterPixels; }
	std::uint64_t EditorViewportRenderer::GetTemporalMaterialGenerationForTesting() const {
		return State->TextureResources->GetMaterialViewGeneration();
	}
	void EditorViewportRenderer::InjectRadianceFailureForTesting(std::uint32_t Stage) {
		if (Stage < 1 || Stage > 5) throw std::invalid_argument("[Renderer:Radiance] Invalid failure stage");
		State->RadianceFailureStage = Stage;
	}
	void EditorViewportRenderer::SetSolidShadowDepthExperimentForTesting(bool Enabled) {
		if (State) State->UseSolidShadowDepth = Enabled;
	}
	void EditorViewportRenderer::SetCompactTraversalForTesting(bool Enabled) {
		if (State) State->UseCompactTraversal = Enabled;
	}
	void EditorViewportRenderer::SetShadowVisibilityIndexForTesting(bool Enabled) {
		State->EnableShadowVisibilityIndex = Enabled;
		State->ShadowVisibilityMode = RenderVisibilityMode::Indexed;
		State->ShadowCache.Invalidate();
		State->SpotShadowAtlas.Invalidate();
	}

	void EditorViewportRenderer::SetVisibilityModeForTesting(RenderVisibilityMode Mode) {
		if (State) State->VisibilityMode = Mode;
	}
	std::uint64_t EditorViewportRenderer::GetCompactTraversalRebuildsForTesting() const {
		return State ? State->Projection.GetCompactTraversalRebuilds() : 0;
	}
	EditorViewportVisualDiagnostics EditorViewportRenderer::GetVisualDiagnostics() const {
		if (!State) return {};
		if (SDLIblDeviceCapture::Enabled() && !State->IblDeviceCaptureAttempted) {
			SDL_GPUCommandBuffer *Commands = nullptr;
			try {
				const auto RequestedFrame = SDLIblDeviceCapture::CaptureFrame();
				if (State->Metrics.FramesSubmitted >= RequestedFrame) {
					State->IblDeviceCaptureAttempted = true;
					SDLIblDeviceCapture Capture(State->Gpu);
					const auto Properties = SDL_GetGPUDeviceProperties(State->Gpu);
					Capture.Metadata = {{"Schema", 1}, {"Stage", "ExplicitPostFrameQuery"},
						{"RequestedFrame", RequestedFrame}, {"FramesSubmitted", State->Metrics.FramesSubmitted},
						{"Publication", State->Projection.GetLastPublicationId()},
						{"Width", State->Width}, {"Height", State->Height},
						{"Backend", SDL_GetGPUDeviceDriver(State->Gpu)},
						{"Device", SDL_GetStringProperty(Properties, SDL_PROP_GPU_DEVICE_NAME_STRING, "")},
						{"Driver", SDL_GetStringProperty(Properties, SDL_PROP_GPU_DEVICE_DRIVER_NAME_STRING, "")},
						{"DriverVersion", SDL_GetStringProperty(Properties, SDL_PROP_GPU_DEVICE_DRIVER_VERSION_STRING, "")},
						{"DriverInfo", SDL_GetStringProperty(Properties, SDL_PROP_GPU_DEVICE_DRIVER_INFO_STRING, "")},
						{"HandleScope", "Process-local SDL handles; compare bytes and logical identities across processes"}};
					const auto Output = SDLIblDeviceCapture::Directory() / ("Frame" + std::to_string(State->Metrics.FramesSubmitted));
					if (std::filesystem::exists(Output)) throw std::runtime_error("[Renderer:IblDevice] Fresh output directory required");
					Commands = SDL_AcquireGPUCommandBuffer(State->Gpu);
					if (!Commands) throw std::runtime_error(SDL_GetError());
					for (const auto &[Phase, Pass] : State->RenderPasses) Pass->CollectIblDeviceCapture(Capture, Commands);
					Capture.Complete(Commands);
					Capture.Write(Output);
					std::fprintf(stderr, "[Renderer:IblDevice] Exported device bytes at frame %llu RequiredStagesPresent=%u\n",
						static_cast<unsigned long long>(State->Metrics.FramesSubmitted),
						unsigned(Capture.Metadata.value("AllRequiredIblStagesCaptured", true)));
				}
			} catch (const std::exception &Error) {
				if (Commands) SDL_CancelGPUCommandBuffer(Commands);
				State->IblDeviceCaptureAttempted = true;
				std::fprintf(stderr, "[Renderer:IblDevice] Diagnostic capture failed: %s\n", Error.what());
			}
		}
		static const bool AuditDiagnostics = [] {
			const auto *Value = SDL_getenv("GARGANTUAN_RENDER_AUDIT_DIAGNOSTICS");
			return Value && std::strcmp(Value, "1") == 0;
		}();
		if (AuditDiagnostics) {
			const auto Metrics = GetMetricsForTesting();
			std::fprintf(stderr, "[Renderer:Execution] VisibilityMode=%u IndexUsed=%u Candidates=%llu Nodes=%llu Instancing=%u ReuseEnabled=%u Builds=%llu Reuses=%llu ShadowIndex=%u ShadowMode=%u ShadowQueries=%llu ShadowNodes=%llu\n",
				static_cast<unsigned>(State->VisibilityMode), static_cast<unsigned>(Metrics.Visibility.UsedIndex),
				static_cast<unsigned long long>(Metrics.Visibility.Candidates), static_cast<unsigned long long>(Metrics.Visibility.NodesVisited),
				static_cast<unsigned>(State->EnableInstancing), static_cast<unsigned>(State->ReuseInstancePreparation),
				static_cast<unsigned long long>(Metrics.InstancePreparationBuilds), static_cast<unsigned long long>(Metrics.InstancePreparationReuses),
				static_cast<unsigned>(State->EnableShadowVisibilityIndex), static_cast<unsigned>(State->ShadowVisibilityMode),
				static_cast<unsigned long long>(Metrics.ShadowIndexQueries), static_cast<unsigned long long>(Metrics.ShadowIndexNodesVisited));
			const auto &Frame = State->Projection.GetFrame();
			const auto &Occlusion = Frame.Environment.Occlusion;
			const auto Quality = State->GraphicsQuality ? GetPlayerEffectsQuality(*State->GraphicsQuality) : State->EffectsQuality;
			const auto Selected = GetRenderOcclusionQuality(Occlusion, Quality, Frame.Environment.SunIntensity > 0);
			std::uint64_t OrderHash = 14695981039346656037ull;
			const auto HashValue = [&](std::uint32_t Value) {
				for (unsigned Byte = 0; Byte < 4; ++Byte) {
					OrderHash ^= (Value >> (Byte * 8)) & 0xffu;
					OrderHash *= 1099511628211ull;
				}
			};
			for (const auto &[Object, Projected] : State->Projection.GetObjects()) {
				(void)Projected;
				HashValue(Object.Slot); HashValue(Object.Generation);
			}
			const auto U64 = [](auto Value) { return static_cast<unsigned long long>(Value); };
			std::fprintf(stderr,
				"[Renderer:Audit] Adapter=\"%s\" Publication=%llu Frames=%llu Objects=%zu OrderHash=%016llx "
				"OcclusionPasses=%llu OcclusionTargetBytes=%llu IblBuilds=%llu IblCacheHits=%llu "
				"ProbeBuilds=%llu ResidentProbes=%llu ProbeUpdates=%llu MaterialSourceBytes=%llu MaterialViewBytes=%llu "
				"MaterialFallbacks=%llu MaterialViewEvictions=%llu DeferredMaterialViews=%llu ShadowPasses=%llu "
				"UploadedBytes=%llu PipelineCreates=%llu AoEnabled=%u AoRadius=%.9g AoStrength=%.9g AoBias=%.9g "
				"IblIntensity=%.9g AoQualityAllowed=%u AoQualitySamples=%u AoQualityDivisor=%u "
				"SelectedOcclusionSamples=%u SelectedOcclusionDivisor=%u\n",
				GetGpuAdapter(), U64(State->Projection.GetLastPublicationId()), U64(Metrics.FramesSubmitted),
				State->Projection.GetObjects().size(), U64(OrderHash), U64(Metrics.OcclusionPasses), U64(Metrics.OcclusionTargetBytes),
				U64(Metrics.IblBuilds), U64(Metrics.IblCacheHits), U64(Metrics.ProbePreprocessBuilds),
				U64(Metrics.ResidentReflectionProbes), U64(Metrics.ProbeUpdates), U64(Metrics.MaterialSourceBytes),
				U64(Metrics.MaterialViewBytes), U64(Metrics.MaterialViewFallbacks), U64(Metrics.MaterialViewEvictions),
				U64(Metrics.DeferredMaterialViewUploads), U64(Metrics.ShadowMapPasses), U64(Metrics.UploadedBytes),
				U64(Metrics.PipelineCreations), unsigned(Occlusion.Enabled), double(Occlusion.Radius),
				double(Occlusion.Strength), double(Occlusion.Bias), double(Frame.Environment.IblIntensity),
				unsigned(Quality.AmbientOcclusion), Quality.OcclusionSamples, Quality.OcclusionResolutionDivisor,
				Selected.Samples, Selected.ResolutionDivisor);
			const auto Readback = GetReadbackMetrics();
			const auto Readiness = GetPresentationReadiness();
			std::fprintf(stderr,
				"[Renderer:Readback] Submitted=%llu Completed=%llu Busy=%llu Dropped=%llu Cancelled=%llu "
				"Pending=%llu PeakPending=%llu StagingBytes=%llu PeakStagingBytes=%llu ColorDownloadBytes=%llu "
				"CompletionLatencyUs=%llu FrameAgeUs=%llu LastImageAgeUs=%llu OldestPendingAgeUs=%llu "
				"FencePolls=%llu ExplicitWaits=%llu ExplicitWaitUs=%llu Ready=%u RequiresFullResync=%u\n",
				U64(Readback.Submitted), U64(Readback.Completed), U64(Readback.SkippedBusy), U64(Readback.Dropped),
				U64(Readback.Cancelled), U64(Readback.Pending), U64(Readback.PeakPending), U64(Readback.StagingBytes),
				U64(Readback.PeakStagingBytes), U64(Readback.ColorDownloadBytes), U64(Readback.LastCompletionLatencyUs), U64(Readback.LastFrameAgeUs),
				U64(Readback.LastImageAgeUs), U64(Readback.OldestPendingAgeUs), U64(Readback.FencePolls),
				U64(Readback.SynchronousWaits), U64(Readback.SynchronousWaitUs), unsigned(Readiness.Available), unsigned(Readiness.RequiresFullResync));
			std::fflush(stderr);
		}
		std::uint64_t LogicalInstances=0;
		std::set<RenderMeshIdentity> LogicalMeshes;
		for (const auto &Draw:State->Projection.GetBlockGridDraws()) if (Draw.LogicalInstance) {
			++LogicalInstances; if(Draw.Mesh) LogicalMeshes.insert(*Draw.Mesh);
		}
		return {
			State->Projection.GetFrame().BoundedVisualPreparation,
			State->TextureResources->GetTerrainBlendReadyCount(),
			State->TextureResources->GetTerrainBlendBytes(),
			State->TextureResources->GetTerrainBlendUnsupportedCount(),
			State->Metrics.TerrainBlendDrawCalls,
			State->TextureResources->GetMaterialPreparationBytes(),
			State->Projection.GetTerrainDraws().size(), State->Projection.GetBlockGridDraws().size(),
			LogicalInstances, LogicalMeshes.size(), State->Metrics.UploadedBytes,State->Projection.GetLogicalBlockGridCoverage(),
			State->Projection.GetFrame().TerrainPublicationAvailable,State->Projection.GetFrame().TerrainPublicationComplete,
			State->Projection.GetFrame().TerrainRequestedDraws,State->Projection.GetFrame().TerrainChosenDraws,
			State->TextureResources->GetReadyPreparedAccounting(),
			State->Metrics.TemporalPasses, State->Metrics.TemporalHistoryBytes, State->Metrics.TemporalSubmittedSequence,
		};
	}
	SDLRendererMetrics EditorViewportRenderer::GetMetricsForTesting() const {
		if (!State) return {};
		auto Result = State->Metrics;
		State->ShadowResources.UpdateMetrics(Result);
		// Query the existing accepted native palette/projection owners. These
		// gauges describe resident rigs and selected CPU fallback, not raster work.
		Result.GpuSkinningRigs = State->SkinPalettes->GetGpuRigCount();
		Result.CpuFallbackRigs = 0;
		for (const auto &[Object, Pose] : State->Projection.GetAnimationPoses()) {
			(void)Object;
			if (Pose.Mode == RenderAnimationSkinningMode::CpuFallback) ++Result.CpuFallbackRigs;
		}
		Result.TerrainBlendPalettesReady = State->TextureResources->GetTerrainBlendReadyCount();
		Result.TerrainBlendPaletteBytes = State->TextureResources->GetTerrainBlendBytes();
		Result.TerrainBlendUnsupportedPalettes = State->TextureResources->GetTerrainBlendUnsupportedCount();
		Result.MaterialPreparationBytes = State->TextureResources->GetMaterialPreparationBytes();
		Result.MaterialSourceBytes = State->TextureResources->GetMaterialSourceBytes();
		Result.MaterialViewBytes = State->TextureResources->GetMaterialViewBytes();
		Result.MaterialViewFallbacks = State->TextureResources->GetMaterialViewFallbacks();
		Result.MaterialViewEvictions = State->TextureResources->GetMaterialViewEvictions();
		Result.DeferredMaterialViewUploads = State->TextureResources->GetDeferredMaterialViewUploads();
		Result.LastOptionalVisualUploadBytes = State->VisualUploadBudget.Enabled ? SDLVisualUploadBudget::MaximumBytes - State->VisualUploadBudget.Bytes : 0;
		Result.LastOptionalVisualResources = State->VisualUploadBudget.Enabled ? SDLVisualUploadBudget::MaximumResources - State->VisualUploadBudget.Resources : 0;
		Result.LastOptionalVisualMipPixels = State->VisualUploadBudget.Enabled ? SDLVisualUploadBudget::MaximumMipPixels - State->VisualUploadBudget.MipPixels : 0;
		return Result;
	}
}
