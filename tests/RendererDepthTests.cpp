#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/render/PrimitiveMeshes.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "render/sdl/SDLGpuMesh.hpp"
#include "render/sdl/SDLMeshCache.hpp"
#include "render/RenderGeometrySelection.hpp"
#include "render/sdl/SDLSceneDepth.hpp"
#include "render/sdl/SDLPipelineBuilder.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "RendererMeshBackingChecks.hpp"
#include "RendererInstanceUploadChecks.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <tuple>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace gargantuan;

namespace gargantuan {
	struct EditorViewportRendererTestAccess {
		static SDLRendererMetrics Metrics(const EditorViewportRenderer &Renderer) { return Renderer.GetMetricsForTesting(); }
		static void Visibility(EditorViewportRenderer &Renderer, RenderVisibilityMode Mode) { Renderer.SetVisibilityModeForTesting(Mode); }
		static void Compact(EditorViewportRenderer &Renderer, bool Enabled) { Renderer.SetCompactTraversalForTesting(Enabled); }
		static void AbortAfterResolve(EditorViewportRenderer &Renderer) { Renderer.InjectPostResolveFailureForTesting(); }
	};
}

namespace {

void CheckPrimitivePositionBounds() {
	const auto CheckMesh = [](Mesh Source, const glm::vec3 &Minimum, const glm::vec3 &Maximum) {
		SDLGpuMesh GpuMesh(std::move(Source));
		if (!GpuMesh.ImmutablePositionBounds ||
			!glm::all(glm::equal(GpuMesh.ImmutablePositionBounds->Minimum, Minimum)) ||
			!glm::all(glm::equal(GpuMesh.ImmutablePositionBounds->Maximum, Maximum)))
			throw std::runtime_error("Primitive immutable bounds differ from uploaded vertex positions");
	};
	CheckMesh(PrimitiveMeshes::Block(), glm::vec3(-0.5f), glm::vec3(0.5f));
	CheckMesh(PrimitiveMeshes::Wedge(), glm::vec3(-0.5f), glm::vec3(0.5f));
	SDLGpuMesh Empty(Mesh{});
	if (Empty.ImmutablePositionBounds)
		throw std::runtime_error("Empty mesh must not expose immutable instancing bounds");
	RenderMeshCreate Compact;
	Compact.Vertices=std::make_shared<const std::vector<RenderVertex>>(3);
	Compact.Indices16=std::make_shared<const std::vector<std::uint16_t>>(std::initializer_list<std::uint16_t>{0,1,2});
	SDLGpuMesh CompactGpu(Compact);
	if (CompactGpu.IndexElementSize!=SDL_GPU_INDEXELEMENTSIZE_16BIT || CompactGpu.IndexCount!=3 ||
		CompactGpu.IndexBufferSize!=8 || !CompactGpu.Indices.empty() || CompactGpu.CompactIndices!=Compact.Indices16)
		throw std::runtime_error("Compact SDL mesh must retain and upload exactly the 16-bit payload");
	auto Invalid = PrimitiveMeshes::Block();
	Invalid.Vertices.front().Position.x = std::numeric_limits<float>::infinity();
	if (SDLGpuMesh(std::move(Invalid)).ImmutablePositionBounds)
		throw std::runtime_error("Nonfinite mesh must not expose immutable instancing bounds");
	auto Unbounded = PrimitiveMeshes::Block();
	Unbounded.Vertices.front().Position.x = 1.0e7f;
	if (SDLGpuMesh(std::move(Unbounded)).ImmutablePositionBounds)
		throw std::runtime_error("Out-of-range mesh must not expose immutable instancing bounds");
}

void CheckPrimitivePartInstancing() {
	struct VideoGuard {
		VideoGuard() {
			if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
				throw std::runtime_error(std::string("[Render:Depth] SDL video initialization failed: ") + SDL_GetError());
		}
		~VideoGuard() { SDL_QuitSubSystem(SDL_INIT_VIDEO); }
	};
	const VideoGuard Video;
	BootstrapNativeRuntimeSchema();
	const std::array Shapes{Enums::PartType::Block, Enums::PartType::Ball, Enums::PartType::Cylinder};
	const std::array Names{"Block", "Ball", "Cylinder"};
	for (std::size_t ShapeIndex = 0; ShapeIndex < Shapes.size(); ++ShapeIndex) {
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		// Both candidates share one mesh and are the only scene objects, so
		// either map traversal order must form the same two-instance batch.
		std::array<std::shared_ptr<Part>, 2> Parts;
		for (std::size_t Index = 0; Index < Parts.size(); ++Index) {
			auto Value = std::make_shared<Part>();
			Value->SetShape(Shapes[ShapeIndex]);
			Value->SetColor(ShapeIndex == 0 ? Color3(1.0f, 0.0f, 0.0f)
				: ShapeIndex == 1 ? Color3(0.0f, 1.0f, 0.0f) : Color3(0.0f, 0.0f, 1.0f));
			Value->SetAnchored(true);
			Value->SetCastShadow(false);
			Value->SetCFrame(CFrame(glm::vec3(static_cast<float>(Index) * 4.0f - 2.0f, 0.0f, 0.0f)));
			Value->SetParent(World);
			Parts[Index] = std::move(Value);
		}
		RenderPublisher Publisher;
		const auto Camera = MakeLookAtRenderCameraInput(
			{0.0f, 0.0f, 20.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
		auto Publication = Publisher.Publish(*World, Camera, 800, 600);
		if (!Publication->FullResync || Publication->Creates.size() != Parts.size())
			throw std::runtime_error(std::string(Names[ShapeIndex]) + " Part publication fixture is incomplete");
		SDLRenderer Renderer({800, 600}, {.Offscreen = true, .WaitForGpuCompletion = true,
			.DebugDevice = false, .EnableInstancing = true, .UseContiguousInstancing = true});
		if (Renderer.GetDriverName() != "vulkan")
			throw std::runtime_error("Primitive Part instancing physical gate requires Vulkan");
		SDLRenderer Capped({800, 600}, {.Offscreen = true, .WaitForGpuCompletion = true,
			.DebugDevice = false, .EnableInstancing = true, .UseContiguousInstancing = true});
		Capped.Draw(Publication, false);
		if (Capped.GetSubmittedFrames() != 0)
			throw std::runtime_error("A suppressed presentation submitted a GPU frame");
		auto Retained = std::make_shared<RenderPublication>();
		Retained->Id = Publication->Id + 1;
		Retained->BaseId = Publication->Id;
		Retained->Frame = Publication->Frame;
		Capped.Draw(Retained, true);
		Capped.WaitForIdle();
		if (Capped.GetSubmittedFrames() != 1 || Capped.GetMetrics().InstancedObjects < Parts.size())
			throw std::runtime_error("A capped presentation discarded the preceding structural publication");
		if (ShapeIndex == 0) {
			const auto Before = Capped.GetMetrics().ShadowMapPasses;
			Capped.SetPlayerGraphicsSettings({.ShadowQuality = "Off"});
			auto Off = std::make_shared<RenderPublication>(*Retained);
			Off->BaseId = Retained->Id; Off->Id = Retained->Id + 1;
			Off->Frame.Environment.DirectionalShadows.CascadeCount = 4;
			auto Lights = std::make_shared<std::vector<RenderLocalLightState>>(1);
			Lights->front().Object = Parts[0]->GetObjectId(); Lights->front().Kind = RenderLocalLightKind::Spot;
			Lights->front().ShadowEnabled = true; Off->Frame.Environment.LocalLights = Lights;
			Capped.Draw(Off); Capped.WaitForIdle();
			if (Capped.GetMetrics().ShadowMapPasses != Before) throw std::runtime_error("Shadows Off recorded a legacy/cascade/spot caster pass");
			Capped.SetPlayerGraphicsSettings({});
			auto Enabled = std::make_shared<RenderPublication>(*Retained);
			Enabled->BaseId = Off->Id; Enabled->Id = Off->Id + 1;
			Capped.Draw(Enabled); Capped.WaitForIdle();
			if (Capped.GetMetrics().ShadowMapPasses <= Before) throw std::runtime_error("Shadows did not resume after the native Off override");
		}
		Renderer.Draw(Publication);
		Renderer.WaitForIdle();
		const auto Metrics = Renderer.GetMetrics();
		if (Metrics.LastGuiRecordingNanoseconds == 0 ||
			(Metrics.LastResolveRecordingNanoseconds > 0) != (Metrics.HdrSceneBytes > 0))
			throw std::runtime_error("HDR/fallback pass recording metrics have incorrect phase attribution");
		SDLRenderer SdrRenderer({800, 600}, {.Offscreen = true, .WaitForGpuCompletion = true,
			.DebugDevice = false, .EnableHdrScene = false});
		SdrRenderer.Draw(Publication);
		SdrRenderer.WaitForIdle();
		const auto SdrMetrics = SdrRenderer.GetMetrics();
		if (SdrMetrics.FramesSubmitted != 1 || SdrMetrics.HdrSceneBytes != 0 ||
			SdrMetrics.LastResolveRecordingNanoseconds != 0 || SdrMetrics.LastGuiRecordingNanoseconds == 0)
			throw std::runtime_error("SDR GUI recording was attributed to an absent resolve pass");
		if (Metrics.FramesSubmitted != 1 || Metrics.FullResyncs != 1 ||
			Metrics.ContiguousInstancedDrawCalls < 1 || Metrics.InstancedObjects < Parts.size())
			throw std::runtime_error(std::string(Names[ShapeIndex]) + " Parts did not form a native instance batch");
		bool UnsupportedAaDenied = false;
		try { SdrRenderer.SetPlayerGraphicsSettings({.Antialiasing = "FXAA"}); }
		catch (const std::invalid_argument &) { UnsupportedAaDenied = true; }
		if (!UnsupportedAaDenied || SdrRenderer.GetEffectivePlayerAntialiasing() != "Off" || SdrMetrics.WorldAntialiasingDraws != 0)
			throw std::runtime_error("The no-HDR path silently enabled antialiasing without a resolve target");
		if (Metrics.HdrSceneBytes > 0) {
			Renderer.SetPlayerGraphicsSettings({.Antialiasing = "FXAA"});
			auto Antialiased = std::make_shared<RenderPublication>(*Retained);
			Renderer.Draw(Antialiased); Renderer.WaitForIdle();
			if (Renderer.GetMetrics().WorldAntialiasingDraws != 1 || Renderer.GetEffectivePlayerAntialiasing() != "FXAA")
				throw std::runtime_error("FXAA did not execute through the existing world resolve");
			Renderer.SetPlayerGraphicsSettings({});
			auto Disabled = std::make_shared<RenderPublication>(*Antialiased);
			Disabled->BaseId = Antialiased->Id; Disabled->Id = Antialiased->Id + 1;
			Renderer.Draw(Disabled); Renderer.WaitForIdle();
			if (Renderer.GetMetrics().WorldAntialiasingDraws != 1 || Renderer.GetEffectivePlayerAntialiasing() != "Off")
				throw std::runtime_error("FXAA continued executing after the explicit disabled option");
		}
		EditorViewportRenderer Candidate(800, 600, true, true, false, true);
		EditorViewportRenderer Reference(800, 600);
		auto PreviousPixels = Candidate.Capture(Publication).RgbPixels;
		if (PreviousPixels.empty() || PreviousPixels != Reference.Capture(Publication).RgbPixels)
			throw std::runtime_error(std::string(Names[ShapeIndex]) +
				" Parts changed visible pixels under contiguous instancing");
		for (const auto &PartValue : Parts) {
			PartValue->SetTransparency(1.0f);
			auto Changed = Publisher.Publish(*World, Camera, 800, 600);
			auto ActualPixels = Candidate.Capture(Changed).RgbPixels;
			if (ActualPixels != Reference.Capture(Changed).RgbPixels)
				throw std::runtime_error(std::string(Names[ShapeIndex]) +
					" Part update changed visible pixels under contiguous instancing");
			if (ActualPixels == PreviousPixels)
				throw std::runtime_error(std::string(Names[ShapeIndex]) + " Part contributed no visible pixels");
			PreviousPixels = std::move(ActualPixels);
		}
		std::cout << "[Render:PrimitiveInstances] shape=" << Names[ShapeIndex]
			<< " draws=" << Metrics.ContiguousInstancedDrawCalls
			<< " objects=" << Metrics.InstancedObjects << '\n';
		Game->Destroy();
	}
}

void CheckFogHorizon() {
	if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
	struct VideoGuard { ~VideoGuard() { SDL_QuitSubSystem(SDL_INIT_VIDEO); } } Video;
	BootstrapNativeRuntimeSchema();
	auto Game = std::make_shared<DataModel>();
	auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
	auto PartValue = std::make_shared<Part>();
	PartValue->SetAnchored(true); PartValue->SetCastShadow(false);
	PartValue->SetSize({100,100,1}); PartValue->SetParent(World);
	RenderPublisher Publisher;
	const auto Base = Publisher.Publish(*World,
		MakeLookAtRenderCameraInput({0,0,8},{0,0,0},{0,1,0},60),128,128);
	EditorViewportRenderer Renderer(128,128);
	if (!Renderer.UsesHdrScene()) throw std::runtime_error("Fog horizon test requires HDR scene support");
	std::uint64_t Sequence = 0;
	const auto Capture = [&](bool SkyFog, bool Geometry) {
		auto Frame = std::make_shared<RenderPublication>(*Base);
		Frame->Id = ++Sequence; Frame->BaseId = 0; Frame->FullResync = true;
		if (!Geometry) Frame->Creates.clear();
		auto &Environment = Frame->Frame.Environment;
		Environment.EnvironmentColor = {.05f,.1f,.5f};
		Environment.Fog = {.Enabled=true,.Color={.4f,.5f,.3f},.Start=0,.End=1,.SkyEnabled=SkyFog,.HorizonAngle=12};
		return Renderer.Capture(Frame).RgbPixels;
	};
	const auto Blue = Capture(false,false), Haze = Capture(true,false), Ground = Capture(true,true);
	std::size_t Changed = 0;
	for (std::size_t I=0;I<Blue.size();++I) Changed += Blue[I]!=Haze[I];
	if (!Changed) throw std::runtime_error("Sky fog changed no background pixels");
	for (unsigned X : {16u,64u,112u}) for (unsigned C=0;C<3;++C) {
		const auto Top=(16*128+X)*3+C, Bottom=(112*128+X)*3+C;
		if (Blue[Top]!=Haze[Top]) throw std::runtime_error("Sky fog altered sky above its angular band");
		if (std::abs(int(Haze[Bottom])-int(Ground[Bottom]))>1)
			throw std::runtime_error("Fully fogged geometry and lower background do not match");
	}
	if (Capture(false,false)!=Blue) throw std::runtime_error("Disabling sky fog failed to restore the original background");
	std::cout << "[Render:FogHorizon] GPU=" << Renderer.GetGpuBackend() << " changedBytes=" << Changed << '\n';
}

void CheckTransparentCameraContribution() {
	if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
	struct VideoGuard { ~VideoGuard() { SDL_QuitSubSystem(SDL_INIT_VIDEO); } } Video;
	BootstrapNativeRuntimeSchema();
	auto Game = std::make_shared<DataModel>();
	auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
	auto PartValue = std::make_shared<Part>();
	PartValue->SetAnchored(true); PartValue->SetCastShadow(false);
	PartValue->SetColor(Color3(1, 0, 0)); PartValue->SetParent(World);
	RenderPublisher Publisher;
	const auto Base = Publisher.Publish(*World,
		MakeLookAtRenderCameraInput({0, 0, 8}, {0, 0, 0}, {0, 1, 0}), 128, 128);
	if (Base->Creates.size() != 1) throw std::runtime_error("Transparency fixture object missing");
	for (const bool Instancing : {false, true}) {
		EditorViewportRenderer Renderer(128, 128, true, Instancing, false, Instancing);
		std::uint64_t Sequence = 0;
		const auto Capture = [&](std::optional<RenderObjectCreate> Object) {
			auto Frame = std::make_shared<RenderPublication>(*Base);
			Frame->Id = ++Sequence; Frame->BaseId = 0; Frame->FullResync = true;
			Frame->Creates.clear(); if (Object) Frame->Creates.push_back(*Object);
			return Renderer.Capture(Frame).RgbPixels;
		};
		const auto Empty = Capture({});
		const auto Opaque = Capture(Base->Creates.front());
		if (Empty.empty() || Empty == Opaque) throw std::runtime_error("Opaque transparency fixture is invisible");
		for (const auto Mode : {RenderOpacityMode::Opaque, RenderOpacityMode::Masked, RenderOpacityMode::Transparent}) {
			auto Hidden = Base->Creates.front();
			Hidden.Item.Color.a = 0; Hidden.Material.BaseColorFactor.a = 0;
			Hidden.Material.OpacityMode = Mode; Hidden.Material.AlphaCutoff = 0;
			if (Capture(Hidden) != Empty) throw std::runtime_error("Fully transparent object changed camera pixels");
		}
		auto Partial = Base->Creates.front(); Partial.Item.Color.a = .5f;
		Partial.Material.BaseColorFactor.a = .5f; Partial.Material.OpacityMode = RenderOpacityMode::Transparent;
		const auto Blended = Capture(Partial);
		const auto Difference = [](const auto &Left, const auto &Right) {
			std::size_t Count = 0;
			for (std::size_t Index = 0; Index < Left.size(); ++Index) Count += Left[Index] != Right[Index];
			return Count;
		};
		const auto Center = (64 * 128 + 64) * 3;
		std::cout << "[Render:Transparency] instancing=" << Instancing
			<< " emptyOpaqueBytes=" << Difference(Empty, Opaque) << " emptyPartialBytes=" << Difference(Empty, Blended)
			<< " opaquePartialBytes=" << Difference(Opaque, Blended) << " centerRGB="
			<< unsigned(Empty[Center]) << ',' << unsigned(Empty[Center + 1]) << ',' << unsigned(Empty[Center + 2]) << '/'
			<< unsigned(Opaque[Center]) << ',' << unsigned(Opaque[Center + 1]) << ',' << unsigned(Opaque[Center + 2]) << '/'
			<< unsigned(Blended[Center]) << ',' << unsigned(Blended[Center + 1]) << ',' << unsigned(Blended[Center + 2]) << '\n';
		if (Blended == Empty || Blended == Opaque) throw std::runtime_error("Intermediate transparency did not blend");
		if (Capture(Base->Creates.front()) != Opaque) throw std::runtime_error("Opaque restoration changed camera pixels");
	}
	Game->Destroy();
	std::cout << "[Render:Transparency] alpha zero, masked cutoff zero, intermediate alpha and restoration passed\n";
}

struct Box { glm::dvec3 Center; glm::dvec3 Size; };
const std::array<Box, 2> Scene{{{{-50.125, 0, 74.25}, {205.75, 1, 341}},
                               {{-10.5, 24, -28.75}, {30.5, 59, 135}}}};

double Intersect(const Box &Value, glm::dvec3 Eye, glm::dvec3 Ray) {
	double Near = 0, Far = std::numeric_limits<double>::infinity();
	for (int Axis = 0; Axis < 3; ++Axis) {
		const double Minimum = Value.Center[Axis] - Value.Size[Axis] * .5;
		const double Maximum = Value.Center[Axis] + Value.Size[Axis] * .5;
		if (std::abs(Ray[Axis]) < 1e-12) {
			if (Eye[Axis] < Minimum || Eye[Axis] > Maximum) return std::numeric_limits<double>::infinity();
			continue;
		}
		const double A = (Minimum - Eye[Axis]) / Ray[Axis], B = (Maximum - Eye[Axis]) / Ray[Axis];
		Near = std::max(Near, std::min(A, B)); Far = std::min(Far, std::max(A, B));
	}
	return Near <= Far ? Near : std::numeric_limits<double>::infinity();
}

struct Coverage { std::size_t Expected = 0, Missing = 0; };
Coverage Measure(const EditorViewportFrame &Frame, const RenderCameraSnapshot &Camera, double Scale) {
	const double Tangent = std::tan(glm::radians(static_cast<double>(Camera.VerticalFieldOfView)) * .5);
	std::vector<bool> Expected(Frame.Width * Frame.Height);
	for (unsigned Y = 0; Y < Frame.Height; ++Y) for (unsigned X = 0; X < Frame.Width; ++X) {
		const auto Ray = glm::dvec3(Camera.LookDirection) + glm::dvec3(Camera.RightDirection) *
			((2.0 * (X + .5) / Frame.Width - 1) * Frame.Width / Frame.Height * Tangent) +
			glm::dvec3(Camera.UpDirection) * ((1 - 2.0 * (Y + .5) / Frame.Height) * Tangent);
		const auto Floor = Intersect({Scene[0].Center * Scale, Scene[0].Size * Scale}, Camera.Position, Ray);
		const auto Block = Intersect({Scene[1].Center * Scale, Scene[1].Size * Scale}, Camera.Position, Ray);
		Expected[Y * Frame.Width + X] = Block < Floor && Block > Camera.NearPlane && Block < Camera.FarPlane;
	}
	Coverage Result;
	for (unsigned Y = 1; Y + 1 < Frame.Height; ++Y) for (unsigned X = 1; X + 1 < Frame.Width; ++X) {
		const auto Index = Y * Frame.Width + X;
		if (!Expected[Index] || !Expected[Index-1] || !Expected[Index+1] ||
			!Expected[Index-Frame.Width] || !Expected[Index+Frame.Width]) continue;
		++Result.Expected;
		const auto Pixel = Index * 3;
		if (Frame.RgbPixels[Pixel] != Frame.RgbPixels[Pixel+1] || Frame.RgbPixels[Pixel+1] != Frame.RgbPixels[Pixel+2])
			++Result.Missing;
	}
	return Result;
}

void WriteFrame(const std::filesystem::path &Path, const EditorViewportFrame &Frame) {
	std::ofstream File(Path, std::ios::binary);
	File << "P6\n" << Frame.Width << ' ' << Frame.Height << "\n255\n";
	File.write(reinterpret_cast<const char *>(Frame.RgbPixels.data()), Frame.RgbPixels.size());
	if (!File) throw std::runtime_error("Could not write raw frame");
}

void CheckBlockGridLod(const std::filesystem::path &Output) {
	using RenderBlockGridDraws = RenderTerrainDraws;
	if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
	struct VideoGuard { ~VideoGuard() { SDL_QuitSubSystem(SDL_INIT_VIDEO); } } Video;
	constexpr unsigned Size = 256;
	constexpr RenderMeshIdentity Fine{801, 1, RenderMeshDomain::BlockGrid}, Reduced{802, 1, RenderMeshDomain::BlockGrid};
	constexpr RenderTextureIdentity Texture{803, 1};
	auto FineVertices = std::make_shared<std::vector<RenderVertex>>();
	auto FineIndices = std::make_shared<std::vector<std::uint32_t>>();
	const auto AppendQuad = [](auto &Vertices, auto &Indices, float Left, float Bottom, float Width, float Height,
		float U, float V) {
		const auto Base = static_cast<std::uint32_t>(Vertices.size());
		Vertices.push_back({.Position = {Left, Bottom, 0}, .Normal = {0, 0, 1}, .TextureCoordinate = {0, 0}});
		Vertices.push_back({.Position = {Left + Width, Bottom, 0}, .Normal = {0, 0, 1}, .TextureCoordinate = {U, 0}});
		Vertices.push_back({.Position = {Left + Width, Bottom + Height, 0}, .Normal = {0, 0, 1}, .TextureCoordinate = {U, V}});
		Vertices.push_back({.Position = {Left, Bottom + Height, 0}, .Normal = {0, 0, 1}, .TextureCoordinate = {0, V}});
		for (const auto Index : {0u, 1u, 2u, 0u, 2u, 3u}) Indices.push_back(Base + Index);
	};
	for (int Y = 0; Y < 2; ++Y) for (int X = 0; X < 4; ++X)
		AppendQuad(*FineVertices, *FineIndices, X - 2.f, Y - 1.f, 1, 1, 1, 1);
	auto ReducedVertices = std::make_shared<std::vector<RenderVertex>>();
	auto ReducedIndices = std::make_shared<std::vector<std::uint32_t>>();
	AppendQuad(*ReducedVertices, *ReducedIndices, -2, -1, 4, 2, 4, 2);
	const RenderBounds Bounds{{-2, -1, 0}, {2, 1, 0}};
	const RenderMeshCreate FineMesh{Fine, 1, 1, FineVertices, FineIndices, Bounds};
	const RenderMeshCreate ReducedMesh{Reduced, 1, 1, ReducedVertices, ReducedIndices, Bounds};
	auto Pixels = std::make_shared<std::vector<std::uint8_t>>(8 * 8 * 4);
	for (unsigned Y = 0; Y < 8; ++Y) for (unsigned X = 0; X < 8; ++X) {
		const auto Index = (Y * 8 + X) * 4;
		(*Pixels)[Index] = X < 4 ? 240 : 40;
		(*Pixels)[Index + 1] = Y < 4 ? 170 : 50;
		(*Pixels)[Index + 2] = ((X + Y) & 1) ? 200 : 30;
		(*Pixels)[Index + 3] = 255;
	}
	RenderMaterialState Material;
	Material.BaseColorTexture = Texture;
	Material.TextureSamplers[0].MinFilter = RenderTextureMinFilter::Nearest;
	Material.TextureSamplers[0].MagFilter = RenderTextureMagFilter::Nearest;
	const auto FineRanges = std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(
		std::vector<RenderPrimitiveMaterialState>{{0, 48, Material}});
	const auto ReducedRanges = std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(
		std::vector<RenderPrimitiveMaterialState>{{0, 6, Material}});
	const auto Variants = std::make_shared<const std::vector<RenderGeometryVariant>>(
		std::vector<RenderGeometryVariant>{{Reduced, 1, 1, ReducedRanges, 10, 8}});
	const RenderObjectCreate Page{{.Object = {804, 1}, .CastShadow = false}, Fine, Material, true, FineRanges, Variants};
	const auto Configuration = [](float Distance, bool Enabled) {
		RenderFrameState Frame{.ViewportWidth = Size, .ViewportHeight = Size};
		Frame.BoundedVisualPreparation = Enabled;
		auto &Camera = Frame.Camera;
		Camera.Position = {0, 0, Distance}; Camera.VerticalFieldOfView = 90; Camera.FarPlane = 128;
		Camera.LookDirection = {0, 0, -1}; Camera.RightDirection = {1, 0, 0}; Camera.UpDirection = {0, 1, 0};
		Camera.ViewMatrix = glm::lookAtRH(Camera.Position, glm::vec3(0), Camera.UpDirection);
		Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(90.f), 1.f, Camera.NearPlane, Camera.FarPlane);
		Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
		Frame.Environment.AmbientColor = glm::vec3(.7f); Frame.Environment.SunIntensity = 0;
		return Frame;
	};
	EditorViewportRenderer Candidate(Size, Size), Reference(Size, Size);
	RenderPublicationId Sequence = 1, Accepted = 0;
	const auto Packet = [&](float Distance, bool Enabled, bool Initial = false) {
		auto Result = std::make_shared<RenderPublication>();
		Result->Id = Sequence++; Result->BaseId = Accepted; Result->FullResync = Initial;
		Result->Frame = Configuration(Distance, Enabled); Result->EnvironmentChanged = Initial;
		if (Initial) {
			Result->MeshCreates = {FineMesh, ReducedMesh};
			Result->TextureCreates.push_back({Texture, 1, 8, 8, RenderTextureFormat::Rgba8Unorm, Pixels});
			Result->BlockGridDraws = std::make_shared<const RenderBlockGridDraws>(RenderBlockGridDraws{Page});
		}
		return Result;
	};
	const auto Compare = [&](std::string_view Name, std::shared_ptr<RenderPublication> Input, bool VariantExpected) {
		auto Control = std::make_shared<RenderPublication>(*Input);
		if (Input->BlockGridDraws) {
			auto Draws = std::make_shared<RenderBlockGridDraws>(*Input->BlockGridDraws);
			for (auto &Draw : *Draws) Draw.GeometryVariants.reset();
			Control->BlockGridDraws = Draws;
		}
		const auto Before = EditorViewportRendererTestAccess::Metrics(Candidate);
		const auto Actual = Candidate.Capture(Input);
		const auto Expected = Reference.Capture(Control);
		const auto After = EditorViewportRendererTestAccess::Metrics(Candidate);
		if (Actual.RgbPixels != Expected.RgbPixels) throw std::runtime_error("Repeat-textured BlockGrid variant changed camera pixels");
		if ((After.GeometryVariantDrawCalls > Before.GeometryVariantDrawCalls) != VariantExpected)
			throw std::runtime_error("Native BlockGrid variant consumer did not follow distance/disable policy");
		if (!Output.empty()) {
			WriteFrame(Output / (std::string(Name) + "-candidate.ppm"), Actual);
			WriteFrame(Output / (std::string(Name) + "-fine-control.ppm"), Expected);
		}
		Accepted = Input->Id;
		std::cout << "[Render:BlockGridLOD] " << Name << " imageParity=true variantDraws="
			<< After.GeometryVariantDrawCalls - Before.GeometryVariantDrawCalls << '\n';
		return Actual;
	};
	Compare("near", Packet(4, true, true), false);
	const auto Far = Compare("far", Packet(16, true), true);
	Compare("hysteresis", Packet(9, true), true);
	Compare("return-near", Packet(7, true), false);
	Compare("disabled-far", Packet(16, false), false);

	// Incoherent associations are rejected before renderer mutation. Actual GPU
	// resource readiness is checked separately below; no fault injection is added.
	auto Bad = Packet(16, true);
	auto Wrong = std::make_shared<std::vector<RenderGeometryVariant>>(*Variants);
	Wrong->front().VertexRevision = 2;
	auto BadPage = Page; BadPage.GeometryVariants = Wrong;
	Bad->BlockGridDraws = std::make_shared<const RenderBlockGridDraws>(RenderBlockGridDraws{BadPage});
	bool Denied = false;
	try { (void)Candidate.Capture(Bad); } catch (const std::invalid_argument &) { Denied = true; }
	if (!Denied) throw std::runtime_error("Mismatched BlockGrid association was admitted");
	const auto Recovered = Compare("after-rejected-revision", Packet(16, true), true);
	if (Recovered.RgbPixels != Far.RgbPixels) throw std::runtime_error("Revision rejection changed the last coherent far representation");

	{
		const std::unique_ptr<SDL_GPUDevice, decltype(&SDL_DestroyGPUDevice)> Gpu(
			SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_METALLIB,
				false, nullptr), SDL_DestroyGPUDevice);
		if (!Gpu) throw std::runtime_error(SDL_GetError());
		struct CacheOwner {
			SDLMeshCache Meshes;
			explicit CacheOwner(SDL_GPUDevice *Device) : Meshes(Device) {}
			~CacheOwner() { Meshes.Destroy(); }
		} Cache(Gpu.get());
		RenderPublication Resources; Resources.MeshCreates = {FineMesh, ReducedMesh};
		Cache.Meshes.ApplyPublication(Resources);
		RenderProjectedObject Object{Page.Item, Page.Mesh, Page.Material, true, Page.Primitives, Page.GeometryVariants};
		RenderGeometrySelectionState State;
		const auto Ready = [&](const RenderGeometryVariant &Value) {
			const auto *Mesh = Cache.Meshes.Find(Value.Mesh);
			return Mesh && Mesh->VertexBuffer && Mesh->IndexBuffer && Mesh->TopologyRevision == Value.TopologyRevision &&
				Mesh->VertexRevision == Value.VertexRevision;
		};
		if (!SelectRenderGeometryVariant(Object, 1, 16, true, Ready, State)) throw std::runtime_error("Uploaded GPU variant was not ready");
		Object.GeometryVariants = Wrong;
		if (SelectRenderGeometryVariant(Object, 1, 16, true, Ready, State)) throw std::runtime_error("Wrong GPU vertex revision bypassed fine fallback");
		Wrong = std::make_shared<std::vector<RenderGeometryVariant>>(*Variants); Wrong->front().TopologyRevision = 2;
		Object.GeometryVariants = Wrong;
		if (SelectRenderGeometryVariant(Object, 1, 16, true, Ready, State)) throw std::runtime_error("Wrong GPU topology revision bypassed fine fallback");
		RenderPublication Remove; Remove.MeshRemoves = {{Fine}, {Reduced}};
		Cache.Meshes.ApplyPublication(Remove);
		if (Cache.Meshes.Find(Fine) || Cache.Meshes.Find(Reduced)) throw std::runtime_error("Removed GPU BlockGrid resources remain resident");
	}
	auto Remove = Packet(16, true);
	Remove->BlockGridDraws = std::make_shared<const RenderBlockGridDraws>();
	Remove->MeshRemoves = {{Fine}, {Reduced}}; Remove->TextureRemoves.push_back({Texture});
	const auto Empty = Compare("retired", Remove, false);
	auto EmptyPacket = std::make_shared<RenderPublication>();
	EmptyPacket->Id = 1; EmptyPacket->FullResync = true; EmptyPacket->EnvironmentChanged = true;
	EmptyPacket->Frame = Configuration(16, true);
	EditorViewportRenderer EmptyRenderer(Size, Size);
	if (Empty.RgbPixels != EmptyRenderer.Capture(EmptyPacket).RgbPixels || Empty.RgbPixels == Far.RgbPixels)
		throw std::runtime_error("Retired BlockGrid geometry still contributes pixels or fixture was empty");
	const auto Retired = EditorViewportRendererTestAccess::Metrics(Candidate);
	if (Retired.MaterialViewBytes || Retired.MaterialSourceBytes) throw std::runtime_error("Retired grid material resources remain charged");
	std::cout << "[Render:BlockGridLOD] GPU revision guards and resource retirement passed\n";
}

constexpr std::uint32_t ORDER_WIDTH = 640;
constexpr std::uint32_t ORDER_HEIGHT = 480;
constexpr RenderMeshIdentity ORDER_MESH{1, 1};

RenderPublication MakeOrderingScene(RenderPublicationId Id, const glm::mat4 &First, const glm::mat4 &Second,
	bool Reverse, bool Masked, bool Shadows) {
	RenderPublication Value{.Id = Id, .FullResync = true,
		.Frame = {.ViewportWidth = ORDER_WIDTH, .ViewportHeight = ORDER_HEIGHT}};
	auto &Camera = Value.Frame.Camera;
	Camera.Position = {0, 0, 3};
	Camera.VerticalFieldOfView = 45;
	Camera.FarPlane = 10;
	Camera.ViewMatrix = glm::lookAtRH(Camera.Position, glm::vec3(0), Camera.UpDirection);
	Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(Camera.VerticalFieldOfView),
		static_cast<float>(ORDER_WIDTH) / ORDER_HEIGHT, Camera.NearPlane, Camera.FarPlane);
	Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
	Value.Frame.Environment.SunDirection = {0, 0, 1};
	Value.Frame.Environment.SunIntensity = Shadows ? 1.0f : 0.0f;
	Value.Frame.Environment.AmbientColor = {0.7f, 0.7f, 0.7f};
	Value.MeshCreates.push_back({ORDER_MESH, 1, 1,
		std::make_shared<const std::vector<RenderVertex>>(std::initializer_list<RenderVertex>{
			{{-.01f, -.01f, 0}, {0, 0, 1}}, {{.01f, -.01f, 0}, {0, 0, 1}},
			{{.01f, .01f, 0}, {0, 0, 1}}, {{-.01f, .01f, 0}, {0, 0, 1}},
		}),
		std::make_shared<const std::vector<std::uint32_t>>(std::initializer_list<std::uint32_t>{0, 1, 2, 0, 2, 3}),
		{{-.01f, -.01f, 0}, {.01f, .01f, 0}},
	});
	const auto Append = [&](ObjectId Id, const glm::mat4 &Matrix, const glm::vec4 &Color) {
		RenderMaterialState FirstMaterial{.BaseColorFactor = Color, .DoubleSided = true};
		RenderMaterialState SecondMaterial{.BaseColorFactor = {0, 0, 1, 1}, .DoubleSided = true};
		constexpr RenderTextureIdentity Texture{1, 1};
		SecondMaterial.BaseColorTexture = Texture;
		if (Value.TextureCreates.empty()) Value.TextureCreates.push_back({Texture, 1, 1, 1,
			RenderTextureFormat::Rgba8Unorm,
			std::make_shared<const std::vector<std::uint8_t>>(std::initializer_list<std::uint8_t>{255, 255, 255, 255})});
		if (Masked) FirstMaterial.OpacityMode = RenderOpacityMode::Masked;
		Value.Creates.push_back({.Item = {.Object = Id, .ModelMatrix = Matrix, .InverseModelMatrix = glm::inverse(Matrix),
			.CastShadow = Shadows}, .Mesh = ORDER_MESH,
			.Primitives = std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(
				std::initializer_list<RenderPrimitiveMaterialState>{{0, 3, FirstMaterial}, {3, 3, SecondMaterial}})});
	};
	Append({1, 1}, First, {1, 0, 0, 1});
	Append({2, 1}, Second, {0, 1, 0, 1});
	if (Reverse) std::swap(Value.Creates[0], Value.Creates[1]);
	return Value;
}

RenderPublication WithoutSharedMesh(RenderPublication Value) {
	auto Separate = Value.MeshCreates.front();
	Separate.Mesh = {2, 1};
	Value.MeshCreates.push_back(Separate);
	Value.Creates[1].Mesh = Separate.Mesh;
	return Value;
}

void CheckOpaqueOrdering(const std::filesystem::path &Output) {
	EditorViewportRenderer Candidate(ORDER_WIDTH, ORDER_HEIGHT);
	EditorViewportRenderer Reference(ORDER_WIDTH, ORDER_HEIGHT);
	SDLRenderer MetricsRenderer({ORDER_WIDTH, ORDER_HEIGHT}, {
		.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false,
	});
	const bool Vulkan = MetricsRenderer.GetDriverName() == "vulkan";
	const auto Draw = [](auto &Renderer, const RenderPublication &Publication) {
		return Renderer.Capture(std::make_shared<const RenderPublication>(Publication));
	};
	const auto CheckPixels = [&](std::string_view Name, const RenderPublication &Shared, const RenderPublication &Control) {
		const auto Actual = Draw(Candidate, Shared);
		if (!Output.empty()) WriteFrame(Output / (std::string(Name) + "-candidate.ppm"), Actual);
		const auto Expected = Draw(Reference, Control);
		if (!Output.empty()) WriteFrame(Output / (std::string(Name) + "-legacy-order.ppm"), Expected);
		if (Actual.RgbPixels != Expected.RgbPixels)
			throw std::runtime_error(std::format("Opaque ordering changed visible pixels for {}", Name));
		if (!std::ranges::any_of(Actual.RgbPixels, [](std::uint8_t Channel) { return Channel > 150; }))
			throw std::runtime_error(std::format("Opaque ordering fixture {} produced no bright material pixels", Name));
	};
	const glm::mat4 Identity(1.0f);
	const auto Translate = [&](float X, float Z) { return glm::translate(Identity, glm::vec3(X, 0, Z)); };
	const auto First = Translate(-.045f, 0);
	const auto Second = Translate(.045f, 0);
	const auto Rotation = glm::rotate(Identity, glm::radians(45.0f), glm::vec3(0, 1, 0));
	const auto Large = glm::scale(Identity, glm::vec3(12));
	RenderPublicationId Next = 1;
	const auto Check = [&](std::string_view Name, const glm::mat4 &A, const glm::mat4 &B, bool Grouped,
		bool Conflict = false, bool Depth = false, bool Budget = false, bool Reverse = false,
		bool Mask = false, bool Shadow = false) {
		const auto Value = MakeOrderingScene(Next++, A, B, Reverse, Mask, Shadow);
		CheckPixels(Name, Value, WithoutSharedMesh(Value));
		const auto Before = MetricsRenderer.GetMetrics();
		MetricsRenderer.Draw(std::make_shared<const RenderPublication>(Value));
		const auto After = MetricsRenderer.GetMetrics();
		const auto GroupedCount = After.OpaqueGroupedObjects - Before.OpaqueGroupedObjects;
		const auto Conflicts = After.OpaqueGroupingConflictBarriers - Before.OpaqueGroupingConflictBarriers;
		const auto DepthProofs = After.OpaqueGroupingDepthProofs - Before.OpaqueGroupingDepthProofs;
		const auto Budgets = After.OpaqueGroupingBudgetBarriers - Before.OpaqueGroupingBudgetBarriers;
		const auto Binds = After.WorldMaterialBindings - Before.WorldMaterialBindings;
		std::cout << "[Render:OpaqueOrdering] " << Name << " grouped=" << GroupedCount << " conflicts=" << Conflicts
			<< " depthProofs=" << DepthProofs << " budgets=" << Budgets << " binds=" << Binds << '\n';
		if (GroupedCount != (Vulkan && Grouped ? 2 : 0) || (Conflicts > 0) != (Vulkan && Conflict) ||
			(DepthProofs > 0) != (Vulkan && Depth) || (Budgets > 0) != (Vulkan && Budget) ||
			Binds != (Vulkan && Grouped ? 2 : 4))
			throw std::runtime_error(std::format("Unexpected grouping or material bindings for {}", Name));
	};
	Check("screen-separated", First, Second, true);
	Check("depth-separated", Identity, Translate(0, -1.5f), true, false, true);
	Check("coplanar", Identity, Identity, false, true);
	Check("coplanar-reversed", Identity, Identity, false, true, false, false, true);
	Check("near-equal", Identity, Translate(0, 1e-7f), false, true);
	Check("intersecting", Identity, Rotation, false, true);
	Check("coverage-budget", Large, Large, false, false, false, true);
	Check("alpha-mask", First, Second, false, false, false, false, false, true);
	Check("shadow-casters", First, Second, true, false, false, false, false, false, true);

	const auto Initial = MakeOrderingScene(Next++, First, Second, false, false, false);
	const auto Control = WithoutSharedMesh(Initial);
	CheckPixels("before-moving-overlap", Initial, Control);
	RenderPublication Move{.Id = Next++, .BaseId = Initial.Id, .Frame = Initial.Frame};
	const auto &Object = Initial.Creates[1];
	Move.Updates.push_back({.Object = Object.Item.Object, .Domains = RenderUpdateDomain::Transform,
		.Item = Object.Item, .Mesh = Object.Mesh, .Primitives = Object.Primitives});
	Move.Updates[0].Item.ModelMatrix = First;
	Move.Updates[0].Item.InverseModelMatrix = glm::inverse(First);
	auto ControlMove = Move;
	ControlMove.Updates[0].Mesh = Control.Creates[1].Mesh;
	CheckPixels("moving-overlap", Move, ControlMove);

	EditorViewportRenderer Restarted(ORDER_WIDTH, ORDER_HEIGHT);
	const auto Resync = MakeOrderingScene(Next, First, First, false, false, false);
	if (Draw(Restarted, Resync).RgbPixels != Draw(Reference, WithoutSharedMesh(Resync)).RgbPixels)
		throw std::runtime_error("Opaque ordering changed visible pixels after renderer recreation");
	for (const bool Mask : {false,true}) for (const bool Shadow : {false,true}) {
		auto Control=MakeOrderingScene(++Next,Large,Translate(.1f,-.1f)*Large,false,Mask,Shadow);
		auto Compact=Control;
		auto &Mesh=Compact.MeshCreates.front();
		Mesh.Indices16=std::make_shared<const std::vector<std::uint16_t>>(Mesh.Indices->begin(),Mesh.Indices->end());
		Mesh.Indices.reset();
		CheckPixels("compact-index-ranges",Compact,Control);
	}
}

RenderPublication MakeInstanceScene(RenderPublicationId Id, const glm::mat4 &First,
	const glm::mat4 &Second, bool Reverse = false, bool Shadows = false) {
	auto Value = MakeOrderingScene(Id, First, Second, Reverse, false, Shadows);
	Value.TextureCreates.clear();
	for (auto &Create : Value.Creates) {
		auto Material = Create.Primitives->front().Material;
		Create.Material = Material;
		Create.Primitives = std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(
			std::initializer_list<RenderPrimitiveMaterialState>{{0, 6, Material}});
	}
	return Value;
}

void CheckInstancingOrdering(const std::filesystem::path &Output) {
	EditorViewportRenderer Candidate(ORDER_WIDTH, ORDER_HEIGHT, true, true);
	EditorViewportRenderer Reference(ORDER_WIDTH, ORDER_HEIGHT, true, false);
	const auto Compare = [&](std::string_view Name, const RenderPublication &Value) {
		const auto Publication = std::make_shared<const RenderPublication>(Value);
		const auto Actual = Candidate.Capture(Publication);
		const auto Expected = Reference.Capture(Publication);
		if (!Output.empty()) {
			WriteFrame(Output / (std::string(Name) + "-instanced.ppm"), Actual);
			WriteFrame(Output / (std::string(Name) + "-individual.ppm"), Expected);
		}
		if (Actual.RgbPixels != Expected.RgbPixels)
			throw std::runtime_error(std::format("Instancing changed visible pixels for {}", Name));
		if (!std::ranges::any_of(Actual.RgbPixels, [](std::uint8_t Channel) { return Channel > 150; }))
			throw std::runtime_error(std::format("Instancing fixture {} produced no bright material pixels", Name));
		const auto CandidatePick = Candidate.Pick(ORDER_WIDTH * 0.5f, ORDER_HEIGHT * 0.5f);
		const auto ReferencePick = Reference.Pick(ORDER_WIDTH * 0.5f, ORDER_HEIGHT * 0.5f);
		if (CandidatePick.has_value() != ReferencePick.has_value() ||
			(CandidatePick && CandidatePick->Object != ReferencePick->Object))
			throw std::runtime_error(std::format("Instancing changed picking identity for {}", Name));
	};
	const glm::mat4 Identity(1.0f);
	const auto Translate = [&](float X, float Z) { return glm::translate(Identity, glm::vec3(X, 0, Z)); };
	const auto First = Translate(-.045f, 0);
	const auto Second = Translate(.045f, 0);
	const auto Rotation = glm::rotate(Identity, glm::radians(45.0f), glm::vec3(0, 1, 0));
	RenderPublicationId Next = 1;
	const auto ScreenSeparated = MakeInstanceScene(Next++, First, Second);
	Compare("screen-separated", ScreenSeparated);
	SDLRenderer MetricsRenderer({ORDER_WIDTH, ORDER_HEIGHT}, {
		.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false,
		.EnableInstancing = true,
	});
	MetricsRenderer.Draw(std::make_shared<const RenderPublication>(ScreenSeparated));
	const auto Metrics = MetricsRenderer.GetMetrics();
	const bool Vulkan = MetricsRenderer.GetDriverName() == "vulkan";
	if (Vulkan && (Metrics.InstancedDrawCalls == 0 || Metrics.InstancedObjects < 2))
		throw std::runtime_error("Screen-separated fixture did not issue a native instanced draw");
	std::cout << "[Render:Instancing] driver=" << MetricsRenderer.GetDriverName()
		<< " nativeDraws=" << Metrics.InstancedDrawCalls << " objects=" << Metrics.InstancedObjects << '\n';
	Compare("depth-separated", MakeInstanceScene(Next++, Identity, Translate(0, -1.5f)));
	Compare("coplanar", MakeInstanceScene(Next++, Identity, Identity));
	Compare("coplanar-reversed", MakeInstanceScene(Next++, Identity, Identity, true));
	Compare("near-equal", MakeInstanceScene(Next++, Identity, Translate(0, 1e-7f)));
	Compare("intersecting", MakeInstanceScene(Next++, Identity, Rotation));
	Compare("multiple-ranges", MakeOrderingScene(Next++, First, Second, false, false, false));
	Compare("masked-material", MakeOrderingScene(Next++, First, Second, false, true, false));
	Compare("separate-meshes", WithoutSharedMesh(MakeInstanceScene(Next++, First, Second)));
	Compare("shadow-casters", MakeInstanceScene(Next++, First, Second, false, true));
	auto Frustum = MakeInstanceScene(Next++, Translate(0, 6), Second);
	Compare("frustum-culled", Frustum);
	const auto BeforeCulled = MetricsRenderer.GetMetrics();
	MetricsRenderer.Draw(std::make_shared<const RenderPublication>(Frustum));
	const auto AfterCulled = MetricsRenderer.GetMetrics();
	if (AfterCulled.CameraCulledObjects != BeforeCulled.CameraCulledObjects + 1)
		throw std::runtime_error("Instancing counted a preclassified camera cull more than once");

	const auto Initial = MakeInstanceScene(Next++, First, Second);
	Compare("before-rehash", Initial);
	// The first empty delta normalizes the map reservation; subsequent unchanged
	// deltas must reuse the prepared grouping with identical pixels and picking.
	RenderPublication StaticDelta{.Id = Next++, .BaseId = Initial.Id, .Frame = Initial.Frame};
	Compare("first-empty-order-normalization", StaticDelta);
	StaticDelta.BaseId = StaticDelta.Id;
	StaticDelta.Id = Next++;
	const auto BeforeReuse = EditorViewportRendererTestAccess::Metrics(Candidate);
	Compare("unchanged-group-reuse", StaticDelta);
	const auto AfterReuse = EditorViewportRendererTestAccess::Metrics(Candidate);
	if (Vulkan && AfterReuse.InstancePreparationReuses != BeforeReuse.InstancePreparationReuses + 1)
		throw std::runtime_error("Unchanged instancing did not reuse prepared grouping");
	StaticDelta.BaseId = StaticDelta.Id;
	StaticDelta.Id = Next++;
	StaticDelta.Frame.Camera.ViewMatrix[3].x += .025f;
	StaticDelta.Frame.Camera.ViewProjectionMatrix = StaticDelta.Frame.Camera.ProjectionMatrix * StaticDelta.Frame.Camera.ViewMatrix;
	const auto BeforeCamera = EditorViewportRendererTestAccess::Metrics(Candidate);
	Compare("camera-group-invalidation", StaticDelta);
	const auto AfterCamera = EditorViewportRendererTestAccess::Metrics(Candidate);
	if (Vulkan && AfterCamera.InstancePreparationBuilds != BeforeCamera.InstancePreparationBuilds + 1)
		throw std::runtime_error("Camera motion reused an obsolete instancing group");
	StaticDelta.BaseId = StaticDelta.Id;
	StaticDelta.Id = Next++;
	StaticDelta.Frame.Camera.ProjectionMatrix[0].x *= 1.1f;
	StaticDelta.Frame.Camera.ViewProjectionMatrix = StaticDelta.Frame.Camera.ProjectionMatrix * StaticDelta.Frame.Camera.ViewMatrix;
	const auto BeforeProjection = EditorViewportRendererTestAccess::Metrics(Candidate);
	Compare("projection-group-invalidation", StaticDelta);
	if (Vulkan && EditorViewportRendererTestAccess::Metrics(Candidate).InstancePreparationBuilds !=
		BeforeProjection.InstancePreparationBuilds + 1)
		throw std::runtime_error("Projection change reused an obsolete instancing group");
	RenderPublication VisibilityOff{.Id = Next++, .BaseId = StaticDelta.Id, .Frame = Initial.Frame};
	const auto &FirstCreate = Initial.Creates.front();
	VisibilityOff.Updates.push_back({.Object = FirstCreate.Item.Object,
		.Domains = RenderUpdateDomain::Visibility, .Item = FirstCreate.Item,
		.Mesh = FirstCreate.Mesh, .Material = FirstCreate.Material, .Visible = false,
		.Primitives = FirstCreate.Primitives});
	Compare("visibility-off", VisibilityOff);
	RenderPublication VisibilityOn{.Id = Next++, .BaseId = VisibilityOff.Id, .Frame = Initial.Frame};
	VisibilityOn.Updates = VisibilityOff.Updates;
	VisibilityOn.Updates.front().Visible = true;
	Compare("visibility-on", VisibilityOn);
	RenderPublication Insert{.Id = Next++, .BaseId = VisibilityOn.Id, .Frame = Initial.Frame};
	for (std::uint32_t Slot = 3; Slot <= 82; ++Slot) {
		auto Create = Initial.Creates.front();
		Create.Item.Object = {Slot, 1};
		Create.Item.ModelMatrix = Translate(100.0f + Slot, 0);
		Create.Item.InverseModelMatrix = glm::inverse(Create.Item.ModelMatrix);
		Insert.Creates.push_back(Create);
	}
	Compare("late-create-rehash", Insert);
	RenderPublication Sparse{.Id = Next++, .BaseId = Insert.Id, .Frame = Initial.Frame};
	Sparse.Removes.push_back({{3, 1}});
	auto Replacement = Initial.Creates.front();
	Replacement.Item.Object = {3, 2};
	Replacement.Item.ModelMatrix = Translate(103, 0);
	Replacement.Item.InverseModelMatrix = glm::inverse(Replacement.Item.ModelMatrix);
	Sparse.Creates.push_back(Replacement);
	Compare("remove-recreate-generation", Sparse);
	RenderPublication MaterialChange{.Id = Next++, .BaseId = Sparse.Id, .Frame = Initial.Frame};
	RenderObjectUpdate Masked{.Object = Initial.Creates.front().Item.Object,
		.Domains = RenderUpdateDomain::Material, .Item = Initial.Creates.front().Item,
		.Mesh = ORDER_MESH, .Material = Initial.Creates.front().Material};
	Masked.Material.OpacityMode = RenderOpacityMode::Masked;
	Masked.Primitives = std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(
		std::initializer_list<RenderPrimitiveMaterialState>{{0, 6, Masked.Material}});
	MaterialChange.Updates.push_back(Masked);
	Compare("material-eligibility-transition", MaterialChange);
	RenderPublication Dense{.Id = Next++, .BaseId = MaterialChange.Id, .Frame = Initial.Frame};
	for (std::uint32_t Slot = 4; Slot <= 82; ++Slot) {
		RenderObjectUpdate Update{.Object = {Slot, 1}, .Domains = RenderUpdateDomain::Transform,
			.Item = Insert.Creates[Slot - 3].Item, .Mesh = ORDER_MESH,
			.Material = Insert.Creates[Slot - 3].Material,
			.Primitives = Insert.Creates[Slot - 3].Primitives};
		Update.Item.ModelMatrix[3].x += 1;
		Update.Item.InverseModelMatrix = glm::inverse(Update.Item.ModelMatrix);
		Dense.Updates.push_back(Update);
	}
	const auto BeforeDense = EditorViewportRendererTestAccess::Metrics(Candidate);
	Compare("dense-update", Dense);
	const auto AfterDense = EditorViewportRendererTestAccess::Metrics(Candidate);
	if (Vulkan && (AfterDense.InstancePreparationBuilds != BeforeDense.InstancePreparationBuilds + 1 ||
		AfterDense.InstancePreparationRevalidations != BeforeDense.InstancePreparationRevalidations))
		throw std::runtime_error("Proof-mode dynamic coverage did not rebuild");
	Compare("full-resync", MakeInstanceScene(Next++, First, Second));
	EditorViewportRenderer Restarted(ORDER_WIDTH, ORDER_HEIGHT, true, true);
	EditorViewportRenderer RestartReference(ORDER_WIDTH, ORDER_HEIGHT, true, false);
	const auto Restart = std::make_shared<const RenderPublication>(MakeInstanceScene(Next, First, Second));
	if (Restarted.Capture(Restart).RgbPixels != RestartReference.Capture(Restart).RgbPixels)
		throw std::runtime_error("Instancing changed visible pixels after renderer recreation");
	auto Control=MakeInstanceScene(++Next,First,Second,false,true);
	auto Compact=Control;
	auto &Mesh=Compact.MeshCreates.front();
	Mesh.Indices16=std::make_shared<const std::vector<std::uint16_t>>(Mesh.Indices->begin(),Mesh.Indices->end());
	Mesh.Indices.reset();
	if (Candidate.Capture(std::make_shared<const RenderPublication>(Compact)).RgbPixels !=
		Reference.Capture(std::make_shared<const RenderPublication>(Control)).RgbPixels)
		throw std::runtime_error("Compact instanced/shadow index binding changed visible pixels");
	Candidate.Resize(ORDER_WIDTH + 11, ORDER_HEIGHT + 7);
	Reference.Resize(ORDER_WIDTH + 11, ORDER_HEIGHT + 7);
	auto Resized = MakeInstanceScene(++Next, First, Second);
	Resized.Frame.ViewportWidth = ORDER_WIDTH + 11;
	Resized.Frame.ViewportHeight = ORDER_HEIGHT + 7;
	Compare("resize-group-invalidation", Resized);
}

void CheckSceneEnvelopePixels(const std::filesystem::path &Output) {
	EditorViewportRenderer Candidate(ORDER_WIDTH, ORDER_HEIGHT, true, false, true);
	EditorViewportRenderer Reference(ORDER_WIDTH, ORDER_HEIGHT);
	SDLRenderer MetricsRenderer({ORDER_WIDTH, ORDER_HEIGHT}, {
		.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false,
		.EnableSceneEnvelope = true});
	const auto CaptureEqual = [&](std::string_view Name, const RenderPublication &Value) {
		const auto Publication = std::make_shared<const RenderPublication>(Value);
		const auto Actual = Candidate.Capture(Publication);
		const auto Expected = Reference.Capture(Publication);
		MetricsRenderer.Draw(Publication);
		if (!Output.empty()) {
			WriteFrame(Output / (std::string(Name) + "-envelope.ppm"), Actual);
			WriteFrame(Output / (std::string(Name) + "-linear.ppm"), Expected);
		}
		if (Actual.RgbPixels != Expected.RgbPixels)
			throw std::runtime_error(std::format("Scene envelope changed visible pixels for {}", Name));
	};
	const glm::mat4 Identity(1.0f);
	const auto Translate = [&](float X, float Z) {
		return glm::translate(Identity, glm::vec3(X, 0, Z));
	};
	RenderPublicationId Id = 1;
	auto Initial = MakeInstanceScene(Id++, Translate(1'000'000.0f, 0), Translate(1'000'002.0f, 0));
	CaptureEqual("all-offscreen-initial", Initial);
	for (int Index = 0; Index < 3; ++Index) {
		RenderPublication Quiet{.Id = Id, .BaseId = Id - 1, .Frame = Initial.Frame};
		++Id;
		CaptureEqual("all-offscreen-quiet-" + std::to_string(Index), Quiet);
	}
	const auto Rejected = MetricsRenderer.GetMetrics();
	if (Rejected.EnvelopeRejections == 0 || Rejected.EnvelopeRebuilds == 0 ||
		Rejected.CameraCulledObjects < 2 * Rejected.EnvelopeRejections)
		throw std::runtime_error("Scene envelope did not reject the static offscreen camera scene");
	RenderPublication Move{.Id = Id, .BaseId = Id - 1, .Frame = Initial.Frame};
	++Id;
	const auto &Object = Initial.Creates[0];
	Move.Updates.push_back({.Object = Object.Item.Object, .Domains = RenderUpdateDomain::Transform,
		.Item = Object.Item, .Mesh = Object.Mesh, .Material = Object.Material,
		.Primitives = Object.Primitives});
	Move.Updates[0].Item.ModelMatrix = Translate(0, 0);
	Move.Updates[0].Item.InverseModelMatrix = glm::inverse(Move.Updates[0].Item.ModelMatrix);
	CaptureEqual("move-into-view", Move);
	RenderPublication Near{.Id = Id, .BaseId = Id - 1, .Frame = Initial.Frame};
	++Id;
	Near.Updates = Move.Updates;
	Near.Updates[0].Item.ModelMatrix = Translate(0, 2.9f);
	Near.Updates[0].Item.InverseModelMatrix = glm::inverse(Near.Updates[0].Item.ModelMatrix);
	CaptureEqual("near-plane", Near);
	for (int Index = 0; Index < 3; ++Index) {
		RenderPublication Quiet{.Id = Id, .BaseId = Id - 1, .Frame = Initial.Frame};
		++Id;
		CaptureEqual("near-plane-cached-" + std::to_string(Index), Quiet);
	}
	auto Resync = MakeInstanceScene(Id, Translate(1'000'000.0f, 0), Translate(1'000'002.0f, 0));
	CaptureEqual("full-resync", Resync);
	std::cout << "[Render:SceneEnvelope] rejections=" << Rejected.EnvelopeRejections
		<< " rebuilds=" << Rejected.EnvelopeRebuilds << " culled=" << Rejected.CameraCulledObjects << '\n';
}

void CheckLogicalTexturedInstancing(const std::filesystem::path &Output) {
	EditorViewportRenderer Candidate(ORDER_WIDTH,ORDER_HEIGHT,true,true,false,true);
	EditorViewportRenderer Reference(ORDER_WIDTH,ORDER_HEIGHT);
	SDLRenderer Metrics({ORDER_WIDTH,ORDER_HEIGHT},{.Offscreen=true,.WaitForGpuCompletion=true,.DebugDevice=false,
		.EnableInstancing=true,.UseContiguousInstancing=true});
	RenderPublicationId Id=1;
	const auto Scene=[&](bool Masked,bool Mixed,bool Coplanar,bool Physical) {
		auto P=MakeInstanceScene(Id++,glm::translate(glm::mat4(1),glm::vec3(-.55f,0,0)),
			glm::translate(glm::mat4(1),glm::vec3(Coplanar?-.55f:.55f,0,0)));
		auto Vertices=std::make_shared<std::vector<RenderVertex>>(*P.MeshCreates.front().Vertices);
		for(std::size_t I=0;I<Vertices->size();++I){(*Vertices)[I].Position*=40.f;(*Vertices)[I].TextureCoordinate={float(I==1||I==2),float(I>=2)};}
		P.MeshCreates.front().Vertices=Vertices;P.MeshCreates.front().Bounds={{-.4f,-.4f,0},{.4f,.4f,0}};
		P.MeshCreates.front().Mesh={100,1,RenderMeshDomain::BlockGrid};
		RenderMaterialState M;M.ShadingModel=Physical?RenderShadingModel::MetallicRoughness:RenderShadingModel::Legacy;M.DoubleSided=true;
		M.OpacityMode=Masked?RenderOpacityMode::Masked:RenderOpacityMode::Opaque;M.BaseColorFactor={.8f,.9f,.7f,1};
		M.BaseColorTexture=RenderTextureIdentity{10,1};M.NormalTexture=RenderTextureIdentity{11,1};
		M.MetallicRoughnessTexture=RenderTextureIdentity{12,1};M.EmissiveTexture=RenderTextureIdentity{13,1};M.OcclusionTexture=RenderTextureIdentity{14,1};
		if(!Physical){M.NormalTexture.reset();M.MetallicRoughnessTexture.reset();M.EmissiveTexture.reset();M.OcclusionTexture.reset();}
		M.EmissiveFactor={.1f,.05f,.03f};M.WorldTextureScale=0;
		const std::array<std::array<std::uint8_t,4>,5> Colors{{{70,190,40,255},{128,128,255,255},{255,180,0,255},{40,60,80,255},{190,190,190,255}}};
		for(unsigned Slot=0;Slot<5;++Slot){
			auto Pixels=std::make_shared<std::vector<std::uint8_t>>();
			for(unsigned I=0;I<4;++I){auto C=Colors[Slot];if(Slot==0&&I==0)C[3]=0;Pixels->insert(Pixels->end(),C.begin(),C.end());}
			P.TextureCreates.push_back({{10+Slot,1},1,2,2,RenderTextureFormat::Rgba8Unorm,Pixels});
		}
		auto Draws=std::make_shared<RenderTerrainDraws>();
		for(unsigned I=0;I<P.Creates.size();++I){auto D=P.Creates[I];D.Item.Object={20,1};D.Mesh=P.MeshCreates.front().Mesh;D.LogicalInstance=I+1;D.Material=M;
			auto Ranges=std::make_shared<std::vector<RenderPrimitiveMaterialState>>(std::initializer_list<RenderPrimitiveMaterialState>{{0,3,M},{3,3,M}});
			if(Mixed)(*Ranges)[1].Material.BaseColorFactor.x=.2f;D.Primitives=Ranges;Draws->push_back(D);}
		P.Creates.clear();P.BlockGridDraws=Draws;P.Frame.Environment.SunIntensity=1;return P;
	};
	for(bool Physical:{false,true})for(bool Masked:{false,true})for(bool Mixed:{false,true})for(bool Coplanar:{false,true}){
		auto P=std::make_shared<const RenderPublication>(Scene(Masked,Mixed,Coplanar,Physical));
		const auto Actual=Candidate.Capture(P),Expected=Reference.Capture(P);
		const auto Name=std::format("logical-{}-{}-{}-{}",Physical,Masked,Mixed,Coplanar);
		if(!Output.empty()){WriteFrame(Output/(Name+"-instanced.ppm"),Actual);WriteFrame(Output/(Name+"-ordinary.ppm"),Expected);}
		if(Actual.RgbPixels!=Expected.RgbPixels)throw std::runtime_error("Textured logical instancing changed pixels: "+Name);
		const auto Before=Metrics.GetMetrics();Metrics.Draw(P);const auto After=Metrics.GetMetrics();
		const auto Batches=After.InstancedDrawCalls-Before.InstancedDrawCalls;
		if(Metrics.GetDriverName()=="vulkan"&&Batches!=unsigned(!Mixed))throw std::runtime_error("Logical textured fixture missed expected batching/fallback: "+Name);
		std::cout<<"[Render:LogicalInstances] "<<Name<<" pixel-identical batches="<<Batches<<'\n';
	}
}

void CheckContiguousInstancing(const std::filesystem::path &Output) {
	EditorViewportRenderer Candidate(ORDER_WIDTH, ORDER_HEIGHT, true, true, false, true);
	EditorViewportRenderer Reference(ORDER_WIDTH, ORDER_HEIGHT);
	SDLRenderer MetricsRenderer({ORDER_WIDTH, ORDER_HEIGHT}, {
		.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false,
		.EnableInstancing = true, .UseContiguousInstancing = true});
	const bool Vulkan = MetricsRenderer.GetDriverName() == "vulkan";
	RenderPublicationId Id = 1;
	const glm::mat4 Identity(1.0f);
	const auto Translate = [&](float X, float Z) {
		return glm::translate(Identity, glm::vec3(X, 0, Z));
	};
	const auto Compare = [&](std::string_view Name, const RenderPublication &Value, bool Eligible,
		std::uint64_t ExpectedObjects = 2, std::uint64_t ExpectedBatches = 1) {
		const auto Publication = std::make_shared<const RenderPublication>(Value);
		const auto Actual = Candidate.Capture(Publication);
		const auto Expected = Reference.Capture(Publication);
		if (!Output.empty()) {
			WriteFrame(Output / (std::string(Name) + "-contiguous.ppm"), Actual);
			WriteFrame(Output / (std::string(Name) + "-individual.ppm"), Expected);
		}
		if (Actual.RgbPixels != Expected.RgbPixels)
			throw std::runtime_error(std::format("Contiguous instancing changed visible pixels for {}", Name));
		const auto Before = MetricsRenderer.GetMetrics();
		MetricsRenderer.Draw(Publication);
		const auto After = MetricsRenderer.GetMetrics();
		const auto Batches = After.ContiguousInstancedDrawCalls - Before.ContiguousInstancedDrawCalls;
		const auto Objects = After.InstancedObjects - Before.InstancedObjects;
		if (Vulkan && (Batches != (Eligible ? ExpectedBatches : 0u) ||
			Objects != (Eligible ? ExpectedObjects : 0u)))
			throw std::runtime_error(std::format("Contiguous fixture {} issued {} batches for {} objects", Name, Batches, Objects));
		std::cout << "[Render:ContiguousInstances] " << Name << " batches=" << Batches
			<< " objects=" << Objects << '\n';
		return Expected;
	};
	// Build the order-dependent offset fixture first, while all renderer maps
	// have the same fresh bucket policy as this independent projection.
	auto Offset = MakeInstanceScene(Id++, Identity, Identity);
	for (std::uint32_t Slot = 3; Slot <= 4; ++Slot) {
		auto Create = Offset.Creates.front();
		Create.Item.Object = {Slot, 1};
		Offset.Creates.push_back(Create);
	}
	RenderProjection Order;
	(void)Order.Apply(Offset);
	const auto &Traversal = Order.GetCompactTraversal();
	for (std::size_t Position = 2; Position < Traversal.size(); ++Position) {
		const auto Object = Traversal[Position].Object;
		auto Create = std::ranges::find_if(Offset.Creates,
			[&](const RenderObjectCreate &Entry) { return Entry.Item.Object == Object; });
		Create->Material.DoubleSided = false;
		Create->Primitives = std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(
			std::initializer_list<RenderPrimitiveMaterialState>{{0, 6, Create->Material}});
	}
	Compare("nonzero-first-instance", Offset, true, 4, 2);
	Compare("screen-separated", MakeInstanceScene(Id++, Translate(-.045f, 0), Translate(.045f, 0)), true);
	Compare("depth-separated", MakeInstanceScene(Id++, Identity, Translate(0, -1.5f)), true);
	Compare("coplanar", MakeInstanceScene(Id++, Identity, Identity), true);
	Compare("coplanar-reversed", MakeInstanceScene(Id++, Identity, Identity, true), true);
	Compare("near-equal-depth", MakeInstanceScene(Id++, Identity, Translate(0, 1e-7f)), true);
	Compare("intersecting", MakeInstanceScene(Id++, Identity,
		glm::rotate(Identity, glm::radians(45.0f), glm::vec3(0, 1, 0))), true);
	Compare("shadow-casters", MakeInstanceScene(Id++, Identity, Translate(0, -1.5f), false, true), true);
	auto Nonunit = MakeInstanceScene(Id++, Identity, Translate(0, -1.5f));
	Nonunit.Frame.Environment.SunIntensity = 3.0f;
	Nonunit.Frame.Environment.SunDirection = glm::normalize(glm::vec3(0.5f, 0.4f, 1.0f));
	Nonunit.Frame.Environment.AmbientColor = {0.02f, 0.02f, 0.02f};
	auto Vertices = std::make_shared<std::vector<RenderVertex>>(*Nonunit.MeshCreates.front().Vertices);
	const std::array<glm::vec3, 4> NonunitNormals{{{4, 0, 1}, {0, 3, 1}, {-4, 0, 1}, {0, -3, 1}}};
	for (std::size_t Index = 0; Index < Vertices->size(); ++Index) {
		auto &Vertex = Vertices->at(Index);
		Vertex.Position *= 30.0f;
		Vertex.Normal = NonunitNormals[Index];
		Vertex.Tangent.x *= 2.3f;
		Vertex.Tangent.y *= 2.3f;
		Vertex.Tangent.z *= 2.3f;
	}
	auto Flat = Nonunit;
	auto FlatVertices = std::make_shared<std::vector<RenderVertex>>(*Vertices);
	for (auto &Vertex : *FlatVertices) Vertex.Normal = {0, 0, 1};
	Flat.MeshCreates.front().Vertices = FlatVertices;
	Nonunit.MeshCreates.front().Vertices = Vertices;
	Nonunit.MeshCreates.front().Bounds = {{-.3f, -.3f, 0}, {.3f, .3f, 0}};
	Flat.MeshCreates.front().Bounds = Nonunit.MeshCreates.front().Bounds;
	const auto NonunitPixels = Compare("nonunit-normal-tangent", Nonunit, true);
	EditorViewportRenderer FlatRenderer(ORDER_WIDTH, ORDER_HEIGHT);
	const auto FlatPixels = FlatRenderer.Capture(std::make_shared<const RenderPublication>(Flat));
	if (FlatPixels.RgbPixels == NonunitPixels.RgbPixels)
		throw std::runtime_error("Nonunit normal fixture did not exercise sun-lit shading");
	auto Dense = MakeInstanceScene(Id++, Identity, Identity);
	for (std::uint32_t Slot = 3; Slot <= 64; ++Slot) {
		auto Create = Dense.Creates.front();
		Create.Item.Object = {Slot, 1};
		Dense.Creates.push_back(Create);
	}
	Compare("dense-overlap-64", Dense, true, 64);
	Compare("multiple-ranges", MakeOrderingScene(Id++, Identity, Identity, false, false, false), false);
	Compare("masked-material", MakeOrderingScene(Id++, Identity, Identity, false, true, false), false);
	Compare("separate-meshes", WithoutSharedMesh(MakeInstanceScene(Id++, Identity, Identity)), false);
}

void CheckDynamicInstanceReuse(const std::filesystem::path &Output) {
	for (const auto Mode : {RenderVisibilityMode::Linear, RenderVisibilityMode::Indexed})
	for (const bool Compact : {false, true}) {
		EditorViewportRenderer Candidate(ORDER_WIDTH, ORDER_HEIGHT, true, true, false, true);
		EditorViewportRenderer Reference(ORDER_WIDTH, ORDER_HEIGHT);
		EditorViewportRendererTestAccess::Visibility(Candidate, Mode);
		EditorViewportRendererTestAccess::Visibility(Reference, Mode);
		EditorViewportRendererTestAccess::Compact(Candidate, Compact);
		EditorViewportRendererTestAccess::Compact(Reference, Compact);
		SDLRenderer Forced({ORDER_WIDTH, ORDER_HEIGHT}, {.Offscreen = true, .WaitForGpuCompletion = true,
			.DebugDevice = false, .UseCompactTraversal = Compact, .VisibilityMode = Mode,
			.EnableInstancing = true, .UseContiguousInstancing = true, .ReuseInstancePreparation = false});
		RenderPublicationId Next = 1;
		const auto Translate = [](float X, float Z = 0.f) { return glm::translate(glm::mat4(1), glm::vec3(X, 0, Z)); };
		const auto Prefix = std::format("{}-{}-", Mode == RenderVisibilityMode::Linear ? "linear" : "indexed",
			Compact ? "compact" : "map");
		const auto Compare = [&](std::string_view Name, const RenderPublication &Value, bool Reuse, bool Revalidation) {
			const auto Before = EditorViewportRendererTestAccess::Metrics(Candidate);
			const auto ForcedBefore = Forced.GetMetrics();
			const auto Publication = std::make_shared<const RenderPublication>(Value);
			const auto Actual = Candidate.Capture(Publication);
			const auto Expected = Reference.Capture(Publication);
			Forced.Draw(Publication);
			const auto After = EditorViewportRendererTestAccess::Metrics(Candidate);
			const auto ForcedAfter = Forced.GetMetrics();
			if (Actual.RgbPixels != Expected.RgbPixels)
				throw std::runtime_error(std::format("Dynamic instancing changed pixels for {}{}", Prefix, Name));
			bool PickedVisibleObject = false;
			for (float X = ORDER_WIDTH * .5f - 10; X <= ORDER_WIDTH * .5f + 10; ++X) {
				const auto Pick = Candidate.Pick(X, ORDER_HEIGHT * .5f);
				const auto ExpectedPick = Reference.Pick(X, ORDER_HEIGHT * .5f);
				if (Pick.has_value() != ExpectedPick.has_value() || (Pick && Pick->Object != ExpectedPick->Object))
					throw std::runtime_error(std::format("Dynamic instancing changed picking for {}{}", Prefix, Name));
				PickedVisibleObject |= Pick.has_value();
			}
			if (!PickedVisibleObject) throw std::runtime_error("Dynamic fixture picking probes missed all visible objects");
			if (Forced.GetDriverName() == "vulkan" &&
				(After.InstancePreparationReuses - Before.InstancePreparationReuses != std::uint64_t(Reuse) ||
				 After.InstancePreparationRevalidations - Before.InstancePreparationRevalidations != std::uint64_t(Revalidation) ||
				 After.InstancePreparationBuilds - Before.InstancePreparationBuilds != std::uint64_t(!Reuse) ||
				 ForcedAfter.InstancePreparationBuilds != ForcedBefore.InstancePreparationBuilds + 1 ||
				 ForcedAfter.InstancePreparationReuses != ForcedBefore.InstancePreparationReuses ||
				 After.InstancedObjects - Before.InstancedObjects != ForcedAfter.InstancedObjects - ForcedBefore.InstancedObjects ||
				 After.InstancedDrawCalls - Before.InstancedDrawCalls != ForcedAfter.InstancedDrawCalls - ForcedBefore.InstancedDrawCalls ||
				 After.InstanceUploadBytes - Before.InstanceUploadBytes != ForcedAfter.InstanceUploadBytes - ForcedBefore.InstanceUploadBytes ||
				 After.CameraCulledObjects - Before.CameraCulledObjects != ForcedAfter.CameraCulledObjects - ForcedBefore.CameraCulledObjects))
				throw std::runtime_error(std::format("Unexpected dynamic preparation/work counters for {}{}", Prefix, Name));
			if (!Output.empty()) {
				WriteFrame(Output / (Prefix + std::string(Name) + "-retained.ppm"), Actual);
				WriteFrame(Output / (Prefix + std::string(Name) + "-ordinary.ppm"), Expected);
			}
			std::cout << "[Render:DynamicInstances] " << Prefix << Name << " reuse=" << Reuse
				<< " revalidation=" << Revalidation << " objects=" << After.InstancedObjects - Before.InstancedObjects << '\n';
			return Actual.RgbPixels;
		};
		auto Current = MakeInstanceScene(Next++, Translate(-.045f), Translate(.045f));
		// An initially rejected third object exercises exact membership and broad
		// candidate-list changes independently of compatibility of the visible pair.
		auto Hidden = Current.Creates.front();
		Hidden.Item.Object = {3, 1};
		Hidden.Item.ModelMatrix = Translate(100.f);
		Hidden.Item.InverseModelMatrix = glm::inverse(Hidden.Item.ModelMatrix);
		Current.Creates.push_back(Hidden);
		auto OtherMesh = Current.MeshCreates.front();
		OtherMesh.Mesh = {11, 1};
		Current.MeshCreates.push_back(OtherMesh);
		const auto Prime = [&] {
			Current.Id = Next++;
			Compare("full-prime", Current, false, false);
			RenderPublication Normalize{.Id = Next++, .BaseId = Current.Id, .Frame = Current.Frame};
			Compare("first-reservation", Normalize, false, false);
			return Normalize.Id;
		};
		auto Accepted = Prime();
		RenderPublication Quiet{.Id = Next++, .BaseId = Accepted, .Frame = Current.Frame};
		const auto StaticPixels = Compare("unchanged", Quiet, true, false);
		Accepted = Quiet.Id;
		std::vector<std::uint8_t> MovedPixels;
		for (int Step = 1; Step <= 4; ++Step) {
			RenderPublication Move{.Id = Next++, .BaseId = Accepted, .Frame = Current.Frame};
			for (std::size_t Index = 0; Index < 2; ++Index) {
				const auto &Source = Current.Creates[Index];
				RenderObjectUpdate Update{.Object = Source.Item.Object, .Domains = RenderUpdateDomain::Transform,
					.Item = Source.Item, .Mesh = Source.Mesh, .Material = Source.Material, .Primitives = Source.Primitives};
				Update.Item.ModelMatrix = Translate((Index ? .045f : -.045f) + .003f * Step);
				Update.Item.InverseModelMatrix = glm::inverse(Update.Item.ModelMatrix);
				Move.Updates.push_back(Update);
			}
			MovedPixels = Compare("within-frustum-" + std::to_string(Step), Move, true, true);
			Accepted = Move.Id;
		}
		if (MovedPixels == StaticPixels) throw std::runtime_error("Dynamic fixture did not visibly exercise transform uploads");
		// Value-only material changes are fetched from the current GPU records;
		// reusing a group must not freeze the previous color payload.
		RenderPublication Color{.Id = Next++, .BaseId = Accepted, .Frame = Current.Frame};
		const auto &Source = Current.Creates.front();
		RenderObjectUpdate ColorUpdate{.Object = Source.Item.Object, .Domains = RenderUpdateDomain::Material,
			.Item = Source.Item, .Mesh = Source.Mesh, .Material = Source.Material};
		ColorUpdate.Item.ModelMatrix = Translate(-.045f + .012f);
		ColorUpdate.Item.InverseModelMatrix = glm::inverse(ColorUpdate.Item.ModelMatrix);
		ColorUpdate.Material.BaseColorFactor = {.2f, .3f, 1.f, 1.f};
		ColorUpdate.Primitives = std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(
			std::initializer_list<RenderPrimitiveMaterialState>{{0, 6, ColorUpdate.Material}});
		Color.Updates.push_back(ColorUpdate);
		if (Compare("current-record-color", Color, true, true) == MovedPixels)
			throw std::runtime_error("Dynamic fixture did not visibly exercise current material records");
		RenderPublication Mirrored{.Id = Next++, .BaseId = Color.Id, .Frame = Current.Frame};
		for (std::size_t Index = 0; Index < 2; ++Index) {
			const auto &Base = Current.Creates[Index];
			RenderObjectUpdate Update{.Object = Base.Item.Object, .Domains = RenderUpdateDomain::Transform,
				.Item = Base.Item, .Mesh = Base.Mesh, .Material = Index ? Base.Material : ColorUpdate.Material};
			Update.Item.ModelMatrix = Translate((Index ? .045f : -.045f) + .012f) *
				glm::scale(glm::mat4(1), glm::vec3(-1, 1, 1));
			Update.Item.InverseModelMatrix = glm::inverse(Update.Item.ModelMatrix);
			Update.Primitives = std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(
				std::initializer_list<RenderPrimitiveMaterialState>{{0, 6, Update.Material}});
			Mirrored.Updates.push_back(Update);
		}
		Compare("mirrored-transform", Mirrored, true, true);
		auto Aborted = Mirrored;
		Aborted.Id = Next++;
		Aborted.BaseId = Mirrored.Id;
		Aborted.Updates.front().Item.ModelMatrix[3].x += .002f;
		Aborted.Updates.front().Item.InverseModelMatrix = glm::inverse(Aborted.Updates.front().Item.ModelMatrix);
		const auto BeforeAbort = EditorViewportRendererTestAccess::Metrics(Candidate);
		EditorViewportRendererTestAccess::AbortAfterResolve(Candidate);
		bool Failed = false;
		try { (void)Candidate.Capture(std::make_shared<const RenderPublication>(Aborted)); }
		catch (const std::runtime_error &) { Failed = true; }
		const auto AfterAbort = EditorViewportRendererTestAccess::Metrics(Candidate);
		if (!Failed || AfterAbort.FramesSubmitted != BeforeAbort.FramesSubmitted ||
			(Forced.GetDriverName() == "vulkan" &&
			 AfterAbort.InstancePreparationRevalidations != BeforeAbort.InstancePreparationRevalidations + 1))
			throw std::runtime_error("Dynamic validated group did not reach the explicit recording-abort control");
		Compare("abort-retry-rebuild", Aborted, false, false);
		RenderPublication Camera{.Id = Next++, .BaseId = Aborted.Id, .Frame = Current.Frame};
		Camera.Frame.Camera.ViewMatrix[3].x += .025f;
		Camera.Frame.Camera.ViewProjectionMatrix = Camera.Frame.Camera.ProjectionMatrix * Camera.Frame.Camera.ViewMatrix;
		Compare("camera-invalidates", Camera, false, false);
		for (const auto Name : {"enter-frustum", "leave-frustum", "visibility", "transparent", "texture", "range", "double-sided", "shading", "mesh"}) {
			Accepted = Prime();
			const auto &Base = Current.Creates[std::string_view(Name) == "enter-frustum" ? 2 : 0];
			RenderPublication Change{.Id = Next++, .BaseId = Accepted, .Frame = Current.Frame};
			RenderObjectUpdate Update{.Object = Base.Item.Object, .Domains = RenderUpdateDomain::Transform,
				.Item = Base.Item, .Mesh = Base.Mesh, .Material = Base.Material};
			if (std::string_view(Name) == "enter-frustum") Update.Item.ModelMatrix = Translate(0);
			if (std::string_view(Name) == "leave-frustum") Update.Item.ModelMatrix = Translate(100);
			if (std::string_view(Name) == "visibility") Update.Visible = false;
			if (std::string_view(Name) == "transparent") Update.Material.OpacityMode = RenderOpacityMode::Transparent;
			if (std::string_view(Name) == "texture") {
				constexpr RenderTextureIdentity Texture{99, 1};
				Change.TextureCreates.push_back({Texture, 1, 1, 1, RenderTextureFormat::Rgba8Unorm,
					std::make_shared<const std::vector<std::uint8_t>>(std::initializer_list<std::uint8_t>{255, 255, 255, 255})});
				Update.Material.BaseColorTexture = Texture;
			}
			if (std::string_view(Name) == "double-sided") Update.Material.DoubleSided = !Update.Material.DoubleSided;
			if (std::string_view(Name) == "shading") Update.Material.ShadingModel = RenderShadingModel::MetallicRoughness;
			if (std::string_view(Name) == "mesh") Update.Mesh = OtherMesh.Mesh;
			Update.Item.InverseModelMatrix = glm::inverse(Update.Item.ModelMatrix);
			Update.Primitives = std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(
				std::initializer_list<RenderPrimitiveMaterialState>{{0, std::string_view(Name) == "range" ? 3u : 6u, Update.Material}});
			Change.Updates.push_back(Update);
			const auto Before = EditorViewportRendererTestAccess::Metrics(Candidate);
			Compare(Name, Change, false, false);
			const auto After = EditorViewportRendererTestAccess::Metrics(Candidate);
			if (Forced.GetDriverName() == "vulkan" &&
				After.InstancePreparationRevalidationMisses != Before.InstancePreparationRevalidationMisses + 1)
				throw std::runtime_error(std::format("Unsafe dynamic group was not denied for {}{}", Prefix, Name));
		}
	}
}
}

int main(int Argc, char **Argv) {
#ifdef _WIN32
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
	try {
		bool LogicalInstances=false, InstanceUploads=false;
		bool Observe = false, Extended = false, OpaqueOrdering = false, InstancingOrdering = false,
			SceneEnvelopePixels = false, ContiguousInstancing = false, PrimitiveInstancing = false, TransparentContribution = false,
			FogHorizon = false, BlockGridLod = false, DynamicInstancing = false, MeshBacking = false;
		float Near = .1f, Far = 100000;
		std::string Projection = "production";
		std::filesystem::path Output;
		for (int Index = 1; Index < Argc; ++Index) {
			const std::string Argument = Argv[Index];
			if (Argument == "--observe") Observe = true;
			else if (Argument == "--extended") Extended = true;
			else if (Argument == "--opaque-ordering") OpaqueOrdering = true;
			else if (Argument == "--instancing-ordering") InstancingOrdering = true;
			else if (Argument == "--scene-envelope-pixels") SceneEnvelopePixels = true;
			else if (Argument == "--contiguous-instancing") ContiguousInstancing = true;
			else if (Argument == "--dynamic-instancing") DynamicInstancing = true;
			else if (Argument == "--mesh-backing") MeshBacking = true;
			else if (Argument == "--instance-uploads") InstanceUploads = true;
			else if (Argument == "--logical-instances") LogicalInstances=true;
			else if (Argument == "--primitive-instancing") PrimitiveInstancing = true;
			else if (Argument == "--transparent-contribution") TransparentContribution = true;
			else if (Argument == "--fog-horizon") FogHorizon = true;
			else if (Argument == "--blockgrid-lod") BlockGridLod = true;
			else if (Argument.starts_with("--near=")) Near = std::stof(Argument.substr(7));
			else if (Argument.starts_with("--far=")) Far = std::stof(Argument.substr(6));
			else if (Argument.starts_with("--projection=")) Projection = Argument.substr(13);
			else if (Argument.starts_with("--output=")) Output = Argument.substr(9);
			else throw std::invalid_argument("Unknown depth test argument");
		}
		if (!Output.empty()) std::filesystem::create_directories(Output);
		CheckPrimitivePositionBounds();
		if (InstanceUploads) { instance_upload_test::Gpu(); return 0; }
		if (MeshBacking) {
			mesh_backing_test::Cpu();
			mesh_backing_test::Gpu();
			std::cout << "[Renderer:MeshBacking] Immutable shared indices, moved arrays, native copies, partial updates and reupload passed\n";
			return 0;
		}
		if (DynamicInstancing) { CheckDynamicInstanceReuse(Output); return 0; }
		if (FogHorizon) { CheckFogHorizon(); return 0; }
		if (BlockGridLod) { CheckBlockGridLod(Output); return 0; }
		if (TransparentContribution) { CheckTransparentCameraContribution(); return 0; }
		if (LogicalInstances) {CheckLogicalTexturedInstancing(Output);return 0;}
		if (PrimitiveInstancing) {
			CheckPrimitivePartInstancing();
			return 0;
		}
		if (OpaqueOrdering) {
			CheckOpaqueOrdering(Output);
			return 0;
		}
		if (InstancingOrdering) {
			CheckInstancingOrdering(Output);
			return 0;
		}
		if (SceneEnvelopePixels) {
			CheckSceneEnvelopePixels(Output);
			return 0;
		}
		if (ContiguousInstancing) {
			CheckContiguousInstancing(Output);
			return 0;
		}
		BootstrapNativeRuntimeSchema();
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		std::array<std::shared_ptr<Part>, 2> Parts;
		for (std::size_t Index = 0; Index < Parts.size(); ++Index) {
			Parts[Index] = std::make_shared<Part>();
			Parts[Index]->SetColor(Index == 0 ? Color3(.5f, .5f, 1) : Color3(1, 1, 1));
			Parts[Index]->SetParent(World);
		}
		RenderPublisher Publisher;
		EditorViewportRenderer Renderer(800, 600);
		auto *Device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_METALLIB, false, nullptr);
		if (!Device) throw std::runtime_error(SDL_GetError());
		std::cout << "[Render:Depth] Driver=" << SDL_GetGPUDeviceDriver(Device)
			<< " D16=" << SDL_GPUTextureSupportsFormat(Device, SDL_GPU_TEXTUREFORMAT_D16_UNORM, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)
			<< " D24=" << SDL_GPUTextureSupportsFormat(Device, SDL_GPU_TEXTUREFORMAT_D24_UNORM, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)
			<< " D32=" << SDL_GPUTextureSupportsFormat(Device, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET) << '\n';
		SDL_DestroyGPUDevice(Device);
		auto Builder = SDLPipelineBuilder().SetDepthEnabled(true).SetDepthFormat(SDLSceneDepthFormat);
		const auto PipelineInfo = Builder.BuildInfo();
		if (SDLSceneDepthFormat != SDL_GPU_TEXTUREFORMAT_D32_FLOAT ||
			PipelineInfo.depth_stencil_state.compare_op != SDL_GPU_COMPAREOP_LESS ||
			!PipelineInfo.depth_stencil_state.enable_depth_test || !PipelineInfo.depth_stencil_state.enable_depth_write)
			throw std::runtime_error("Unexpected scene depth state");
		std::size_t MissingTotal = 0, Cases = 0;
		std::cout << "[Render:Depth] Near=" << Near << " Far=" << Far << " Projection=" << Projection << '\n';
		for (unsigned Variant = 0; Variant < 3; ++Variant) {
			const double Scale = Variant == 2 ? .1 : 1;
			for (std::size_t Index = 0; Index < Parts.size(); ++Index) {
				Parts[Index]->SetSize(glm::vec3(Scene[Index].Size * Scale));
				Parts[Index]->SetCFrame(CFrame(glm::vec3(Scene[Index].Center * Scale)));
				Parts[Index]->SetCastShadow(Variant == 0);
			}
			for (int Distance : {200, 500, 1000, 2000}) for (int Angle : {0, 45, 90}) {
				const double Radians = glm::radians(static_cast<double>(Angle));
				const auto Target = glm::vec3(glm::dvec3(-10.5, 15, -28.75) * Scale);
				const auto Position = Target + glm::vec3(glm::dvec3(std::cos(Radians), .55, std::sin(Radians)) * (Distance * Scale));
				auto Input = MakeLookAtRenderCameraInput(Position, Target, {0, 1, 0}, 60);
				Input.NearPlane = Near; Input.FarPlane = Far;
				auto Value = std::make_shared<RenderPublication>(*Publisher.Publish(*World, Input, 800, 600));
				auto &Camera = Value->Frame.Camera;
				if (Projection == "zo") Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(60.0f), 800.0f/600, Near, Far);
				else if (Projection == "no") Camera.ProjectionMatrix = glm::perspectiveRH_NO(glm::radians(60.0f), 800.0f/600, Near, Far);
				else if (Projection != "production") throw std::invalid_argument("Unknown projection");
				Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
				if (Cases == 0) std::cout << "[Render:Depth] Matrix22=" << Camera.ProjectionMatrix[2][2]
					<< " Matrix32=" << Camera.ProjectionMatrix[3][2] << '\n';
				const auto Frame = Renderer.Capture(Value);
				const auto Result = Measure(Frame, Camera, Scale);
				const auto Name = std::to_string(Variant) + "-" + std::to_string(Distance) + "-" + std::to_string(Angle);
				std::cout << "[Render:Depth] " << Name << " missing=" << Result.Missing << " expected=" << Result.Expected << '\n';
				if (!Output.empty()) WriteFrame(Output / (Name + ".ppm"), Frame);
				if (!Result.Expected) throw std::runtime_error("Empty coverage oracle");
				MissingTotal += Result.Missing; ++Cases;
			}
		}
		if (Extended) {
			// Independent occluders with known, nonzero surface separation.
			// Near/far probes also distinguish API clipping from depth rejection.
			for (const auto &[Depth, Gap, Visible] : std::array<std::tuple<float, float, bool>, 7>{{
				{.15f, .001f, true}, {.05f, .001f, false}, {1, .001f, true},
				{500, .5f, true}, {2000, 8, true}, {10000, 256, true}, {110000, 256, false}}}) {
				Parts[0]->SetSize({Depth, Depth, .001f});
				Parts[0]->SetCFrame(CFrame(glm::vec3(0, 0, -Depth - Gap)));
				Parts[1]->SetSize({Depth * .5f, Depth * .5f, .001f});
				Parts[1]->SetCFrame(CFrame(glm::vec3(0, 0, -Depth)));
				for (auto &PartValue : Parts) PartValue->SetCastShadow(false);
				const auto Input = MakeLookAtRenderCameraInput({0, 0, 0}, {0, 0, -1}, {0, 1, 0}, 60);
				const auto Frame = Renderer.Capture(Publisher.Publish(*World, Input, 800, 600));
				std::size_t Wrong = 0;
				for (unsigned Y = 294; Y <= 306; ++Y) for (unsigned X = 394; X <= 406; ++X) {
					const auto Pixel = (Y * Frame.Width + X) * 3;
					const bool White = Frame.RgbPixels[Pixel] > 20 && Frame.RgbPixels[Pixel] == Frame.RgbPixels[Pixel+1] && Frame.RgbPixels[Pixel+1] == Frame.RgbPixels[Pixel+2];
					Wrong += White != Visible;
				}
				std::cout << "[Render:Depth] separation depth=" << Depth << " gap=" << Gap << " visible=" << Visible << " wrong=" << Wrong << '\n';
				MissingTotal += Wrong;
			}
			for (std::size_t Index = 0; Index < Parts.size(); ++Index) {
				Parts[Index]->SetSize(glm::vec3(Scene[Index].Size));
				Parts[Index]->SetCFrame(CFrame(glm::vec3(Scene[Index].Center)));
				Parts[Index]->SetCastShadow(true);
			}
			SDLRenderer Runtime({800, 600}, {.Offscreen = true, .WaitForGpuCompletion = true});
			RenderPublisher RuntimePublisher;
			for (const auto &[Width, Height] : std::array<std::pair<unsigned, unsigned>, 5>{{{1920,1080},{2560,1440},{3840,2160},{320,240},{800,600}}}) {
				const auto Begin = std::chrono::steady_clock::now();
				Renderer.Resize(Width, Height);
				Publisher.RequestFullResync();
				const auto ResizeUs = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - Begin).count();
				const auto Input = MakeLookAtRenderCameraInput({343.0534f,290,-28.75f + 353.5534f}, {-10.5f,15,-28.75f}, {0,1,0}, 60);
				std::vector<long long> Times;
				for (int Index = 0; Index < 24; ++Index) {
					const auto View = Renderer.CaptureBgra(Publisher.Publish(*World, Input, Width, Height));
					if (Index >= 4) Times.push_back(View.Total.count());
				}
				std::sort(Times.begin(), Times.end());
				const auto Value = Publisher.Publish(*World, Input, Width, Height);
				const auto Frame = Renderer.Capture(Value);
				const auto Result = Measure(Frame, Value->Frame.Camera, 1);
				MissingTotal += Result.Missing;
				Runtime.Resize(Width, Height);
				Runtime.Draw(RuntimePublisher.Publish(*World, Input, Width, Height));
				Runtime.WaitForIdle();
				std::cout << "[Render:Depth] resize=" << Width << 'x' << Height << " resizeUs=" << ResizeUs
					<< " captureMedianUs=" << Times[Times.size()/2] << " captureMaxUs=" << Times.back() << " missing=" << Result.Missing << '\n';
			}
			if (Runtime.GetMetrics().FramesSubmitted != 5) throw std::runtime_error("Runtime resize path did not submit all frames");
		}
		Game->Destroy();
		std::cout << "[Render:Depth] Cases=" << Cases << " MissingTotal=" << MissingTotal << '\n';
		return Observe || MissingTotal == 0 ? 0 : 1;
	} catch (const std::exception &Error) {
		std::cerr << "[Render:Depth] " << Error.what() << '\n';
		return 1;
	}
}
