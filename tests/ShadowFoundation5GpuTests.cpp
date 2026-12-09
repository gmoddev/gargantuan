// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, you can obtain one at http://mozilla.org/MPL/2.0/.

#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "render/sdl/SDLDirectionalCascadePlan.hpp"
#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <format>
#include <iostream>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>

namespace gargantuan {
	struct SDLRendererTestAccess {
		static void SetSolidShadowDepthExperiment(SDLRenderer &Renderer, bool Enabled) {
			Renderer.SetSolidShadowDepthExperimentForTesting(Enabled);
		}
		static void InjectLegacyAllocationFailure(SDLRenderer &Renderer) {
			Renderer.InjectLegacyShadowAllocationFailureForTesting();
		}
		static void InjectPostShadowFailure(SDLRenderer &Renderer) {
			Renderer.InjectPostShadowFailureForTesting();
		}
	};
	struct EditorViewportRendererTestAccess {
		static void SetShadowVisibilityIndex(EditorViewportRenderer &Renderer, bool Enabled) {
			Renderer.SetShadowVisibilityIndexForTesting(Enabled);
		}
		static void SetSolidShadowDepthExperiment(EditorViewportRenderer &Renderer, bool Enabled) {
			Renderer.SetSolidShadowDepthExperimentForTesting(Enabled);
		}
		static void InjectPostShadowFailure(EditorViewportRenderer &Renderer) {
			Renderer.InjectPostShadowFailureForTesting();
		}
		static void InjectLegacyAllocationFailure(EditorViewportRenderer &Renderer) {
			Renderer.InjectLegacyShadowAllocationFailureForTesting();
		}
		static SDLRendererMetrics GetMetrics(const EditorViewportRenderer &Renderer) {
			return Renderer.GetMetricsForTesting();
		}
	};
}

namespace {
	using namespace gargantuan;
	struct SDLVideoReference {
		SDLVideoReference() {
			if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
				throw std::runtime_error(std::string("could not initialize shadow fixture video: ") + SDL_GetError());
		}
		~SDLVideoReference() { SDL_QuitSubSystem(SDL_INIT_VIDEO); }
	};
	constexpr std::uint32_t Size = 96;
	constexpr RenderMeshIdentity ReceiverMesh{100, 1};
	constexpr RenderMeshIdentity CasterMesh{101, 1};
	constexpr RenderTextureIdentity Mask{200, 1};
	constexpr ObjectId ReceiverObject{300, 1};
	constexpr ObjectId CasterObject{301, 1};
	std::filesystem::path EvidenceDirectory;
	std::ofstream EvidenceReceipt;
	std::string CurrentCase;
	std::uint64_t EvidenceSerial = 0;
	bool PointCostMode = false;

	void RecordResult(std::string_view Result, std::string_view Detail) {
		EvidenceReceipt << "result," << CurrentCase << "," << EvidenceSerial << ",0,,0,0,0,0,0,0," << Result;
		if (!Detail.empty()) EvidenceReceipt << ':' << Detail;
		EvidenceReceipt << '\n' << std::flush;
	}

	EditorViewportFrame Capture(EditorViewportRenderer &Renderer,
		const std::shared_ptr<RenderPublication> &Publication) {
		EditorViewportFrame Frame;
		try {
			Frame = Renderer.Capture(Publication);
		} catch (...) {
			EvidenceReceipt << "capture-failed," << CurrentCase << ',' << ++EvidenceSerial << ','
				<< Publication->Id << ",,0,0,0,0,0,0,renderer-capture\n" << std::flush;
			throw;
		}
		const auto Serial = ++EvidenceSerial;
		const auto Name = std::format("{}-{:04}-publication-{}.ppm", CurrentCase, Serial, Publication->Id);
		const auto Path = EvidenceDirectory / Name;
		std::ofstream Output(Path, std::ios::binary | std::ios::trunc);
		if (!Output) throw std::runtime_error("could not open shadow evidence image");
		Output << "P6\n" << Frame.Width << ' ' << Frame.Height << "\n255\n";
		Output.write(reinterpret_cast<const char *>(Frame.RgbPixels.data()),
			static_cast<std::streamsize>(Frame.RgbPixels.size()));
		Output.close();
		if (!Output) throw std::runtime_error("could not write shadow evidence image");
		std::uint64_t Hash = 14695981039346656037ull;
		for (const auto Byte : Frame.RgbPixels) Hash = (Hash ^ Byte) * 1099511628211ull;
		const auto Center = Frame.RgbPixels.at((std::size_t(Frame.Height / 2) * Frame.Width + Frame.Width / 2) * 3);
		EvidenceReceipt << "capture," << CurrentCase << ',' << Serial << ',' << Publication->Id << ',' << Name
			<< ',' << Frame.Width << ',' << Frame.Height << ',' << static_cast<unsigned>(Center)
			<< ',' << Hash << ",0,0,ok\n" << std::flush;
		return Frame;
	}

	void Draw(SDLRenderer &Renderer, const std::shared_ptr<RenderPublication> &Publication) {
		try {
			Renderer.Draw(Publication);
		} catch (...) {
			EvidenceReceipt << "draw-failed," << CurrentCase << ',' << ++EvidenceSerial << ','
				<< Publication->Id << ",,0,0,0,0," << Renderer.GetMetrics().ShadowMapPasses
				<< ',' << Renderer.GetMetrics().ShadowCasterDraws << ",renderer-draw\n" << std::flush;
			throw;
		}
		const auto Metrics = Renderer.GetMetrics();
		EvidenceReceipt << "draw," << CurrentCase << ',' << ++EvidenceSerial << ',' << Publication->Id
			<< ",,0,0,0,0," << Metrics.ShadowMapPasses << ',' << Metrics.ShadowCasterDraws
			<< ",cache_hits=" << Metrics.ShadowCacheHits << ";pose_checks=" << Metrics.ShadowPoseChecks
			<< ";pose_mismatches=" << Metrics.MainShadowPoseMismatches << '\n' << std::flush;
	}

	void Require(bool Condition, const char *Message) {
		if (!Condition) throw std::runtime_error(Message);
	}

	std::shared_ptr<const std::vector<RenderVertex>> Quad(float OffsetX = 0.0f) {
		return std::make_shared<const std::vector<RenderVertex>>(std::initializer_list<RenderVertex>{
			{{-1 + OffsetX, -1, 0}, {0, 0, 1}, {1, 0, 0, 1}, {0, 0}},
			{{ 1 + OffsetX, -1, 0}, {0, 0, 1}, {1, 0, 0, 1}, {1, 0}},
			{{ 1 + OffsetX,  1, 0}, {0, 0, 1}, {1, 0, 0, 1}, {1, 1}},
			{{-1 + OffsetX,  1, 0}, {0, 0, 1}, {1, 0, 0, 1}, {0, 1}},
		});
	}

	void SetCamera(RenderCameraSnapshot &Camera, glm::vec3 Position) {
		Camera.Position = Position;
		Camera.RightDirection = {1, 0, 0};
		Camera.UpDirection = {0, 1, 0};
		Camera.LookDirection = {0, 0, -1};
		Camera.NearPlane = 0.1f;
		Camera.FarPlane = 10.0f;
		Camera.VerticalFieldOfView = 45.0f;
		Camera.ViewMatrix = glm::lookAtRH(Position, Position + Camera.LookDirection, Camera.UpDirection);
		Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(Camera.VerticalFieldOfView),
			1.0f, Camera.NearPlane, Camera.FarPlane);
		Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
	}

	std::shared_ptr<RenderPublication> Scene(RenderPublicationId Id, bool Caster,
		bool Cascades = true, bool Spot = false, glm::vec3 Offset = {}, float ReceiverZ = 0.0f) {
		auto Value = std::make_shared<RenderPublication>();
		Value->Id = Id;
		Value->FullResync = true;
		Value->Frame.ViewportWidth = Size;
		Value->Frame.ViewportHeight = Size;
		SetCamera(Value->Frame.Camera, Offset + glm::vec3(0, 0, 3));
		auto &Light = Value->Frame.Environment;
		Light.AmbientColor = glm::vec3(0);
		Light.EnvironmentColor = glm::vec3(0);
		Light.SunDirection = glm::normalize(glm::vec3(0.5f, 0, 1));
		Light.SunIntensity = Spot ? 0.0f : 1.0f;
		Light.DirectionalShadows.CascadeCount = Cascades ? 4 : 0;
		Light.DirectionalShadows.Resolution = 512;
		Light.DirectionalShadows.Distance = 10.0f;
		Light.DirectionalShadows.SplitLambda = 0.6f;
		Light.DirectionalShadows.TransitionFraction = 0.1f;
		Light.IblIntensity = 0.0f;
		Value->EnvironmentChanged = true;
		if (Spot) {
			RenderLocalLightState Local;
			Local.Object = {400, 1};
			Local.Kind = RenderLocalLightKind::Spot;
			Local.Position = Offset + glm::vec3(0.5f, 0, ReceiverZ + 1.5f);
			Local.Direction = glm::normalize(glm::vec3(-0.5f, 0, -1.5f));
			Local.Color = glm::vec3(1);
			Local.Intensity = 8.0f;
			Local.Range = 6.0f;
			Local.InnerConeCosine = 0.95f;
			Local.OuterConeCosine = 0.8f;
			Local.ShadowEnabled = true;
			Light.LocalLights = std::make_shared<const std::vector<RenderLocalLightState>>(
				std::initializer_list<RenderLocalLightState>{Local});
		}
		const auto Indices = std::make_shared<const std::vector<std::uint32_t>>(
			std::initializer_list<std::uint32_t>{0, 1, 2, 0, 2, 3});
		Value->MeshCreates.push_back({.Mesh = ReceiverMesh, .TopologyRevision = 1, .VertexRevision = 1,
			.Vertices = Quad(), .Indices = Indices, .Bounds = {{-1, -1, 0}, {1, 1, 0}}});
		Value->MeshCreates.push_back({.Mesh = CasterMesh, .TopologyRevision = 1, .VertexRevision = 1,
			.Vertices = Quad(), .Indices = Indices, .Bounds = {{-1, -1, 0}, {1, 1, 0}}});
		RenderMaterialState Material;
		Material.DoubleSided = true;
		Material.ShadingModel = RenderShadingModel::MetallicRoughness;
		RenderItem Receiver;
		Receiver.Object = ReceiverObject;
		Receiver.CastShadow = false;
		Receiver.ModelMatrix = glm::translate(glm::mat4(1), Offset + glm::vec3(0, 0, ReceiverZ));
		Receiver.InverseModelMatrix = glm::inverse(Receiver.ModelMatrix);
		Value->Creates.push_back({.Item = Receiver, .Mesh = ReceiverMesh, .Material = Material});
		if (Caster) {
			RenderItem Part;
			Part.Object = CasterObject;
			Part.CastShadow = true;
			Part.ModelMatrix = glm::translate(glm::mat4(1), Offset +
				(Spot ? glm::vec3(0.25f, 0, ReceiverZ + 0.75f)
					: glm::vec3(0.5f, 0, ReceiverZ + 1.0f))) *
				glm::scale(glm::mat4(1), glm::vec3(0.16f));
			Part.InverseModelMatrix = glm::inverse(Part.ModelMatrix);
			auto CasterMaterial = Material;
			CasterMaterial.OpacityMode = RenderOpacityMode::Masked;
			CasterMaterial.BaseColorTexture = Mask;
			Value->Creates.push_back({.Item = Part, .Mesh = CasterMesh, .Material = CasterMaterial});
			Value->TextureCreates.push_back({Mask, 1, 1, 1, RenderTextureFormat::Rgba8Unorm,
				std::make_shared<const std::vector<std::uint8_t>>(
					std::initializer_list<std::uint8_t>{255, 255, 255, 255})});
		}
		return Value;
	}

	std::shared_ptr<RenderPublication> Delta(RenderPublicationId Id, RenderPublicationId Base,
		const RenderFrameState &Frame) {
		auto Value = std::make_shared<RenderPublication>();
		Value->Id = Id;
		Value->BaseId = Base;
		Value->Frame = Frame;
		return Value;
	}

	void AddGpuSkinnedCaster(RenderPublication &Publication) {
		auto &Mesh = Publication.MeshCreates.back();
		Mesh.Skeleton.Bytes[0] = 1;
		Mesh.SkeletonJointCount = 1;
		Mesh.SkinInfluences = std::make_shared<const std::vector<RenderSkinInfluence>>(
			Mesh.Vertices->size(), RenderSkinInfluence{{0, 0, 0, 0}, {1, 0, 0, 0}});
		RenderSkinPaletteEntry Entry;
		Publication.AnimationPoseUpdates.push_back({
			.Object = CasterObject, .SourceMesh = CasterMesh, .PoseRevision = 1,
			.Palette = {Mesh.Skeleton,
				std::make_shared<const std::vector<RenderSkinPaletteEntry>>(
					std::initializer_list<RenderSkinPaletteEntry>{Entry})},
		});
	}

	void SetNearPlane(RenderPublication &Publication, float NearPlane) {
		auto &Camera = Publication.Frame.Camera;
		Camera.NearPlane = NearPlane;
		Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(Camera.VerticalFieldOfView),
			1.0f, Camera.NearPlane, Camera.FarPlane);
		Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
	}

	std::shared_ptr<RenderPublication> PointCostScene(std::uint32_t Layers, std::uint32_t CasterCount,
		bool OpaqueMaterial) {
		auto Publication = Scene(1, true, true, true);
		Publication->Frame.Environment.DirectionalShadows.Distance = 1.0f;
		SetNearPlane(*Publication, 2.0f); // Configured-empty cascades keep directional work out of this comparison.
		std::vector<RenderVertex> Vertices;
		for (const glm::vec3 Position : {glm::vec3(-1, -1, -1), glm::vec3(1, -1, -1),
			glm::vec3(1, 1, -1), glm::vec3(-1, 1, -1), glm::vec3(-1, -1, 1),
			glm::vec3(1, -1, 1), glm::vec3(1, 1, 1), glm::vec3(-1, 1, 1)})
			Vertices.push_back({.Position = Position});
		const std::vector<std::uint32_t> Indices{
			0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6,
			0, 5, 1, 0, 4, 5, 3, 2, 6, 3, 6, 7,
			0, 3, 7, 0, 7, 4, 1, 5, 6, 1, 6, 2,
		};
		auto &Mesh = Publication->MeshCreates.back();
		Mesh.Vertices = std::make_shared<const std::vector<RenderVertex>>(std::move(Vertices));
		Mesh.Indices = std::make_shared<const std::vector<std::uint32_t>>(Indices);
		Mesh.Bounds = {{-1, -1, -1}, {1, 1, 1}};
		auto &Caster = Publication->Creates.back();
		Caster.Item.ModelMatrix = glm::mat4(1);
		Caster.Item.InverseModelMatrix = glm::mat4(1);
		if (OpaqueMaterial) {
			Caster.Material.OpacityMode = RenderOpacityMode::Opaque;
			Caster.Material.BaseColorTexture.reset();
		}
		const auto BaseCaster = Caster;
		// Each overlapping cube is a separate published object with the same
		// mesh/material. This deliberately exercises the maximal per-face caster
		// list; only CasterObject moves after the initial publication.
		for (std::uint32_t Index = 1; Index < CasterCount; ++Index) {
			auto Clone = BaseCaster;
			Clone.Item.Object = {1000u + Index, 1};
			Publication->Creates.push_back(std::move(Clone));
		}
		std::vector<RenderLocalLightState> Lights;
		const std::array CubeFaces{glm::vec3(1, 0, 0), glm::vec3(-1, 0, 0),
			glm::vec3(0, 1, 0), glm::vec3(0, -1, 0), glm::vec3(0, 0, 1), glm::vec3(0, 0, -1)};
		const std::array Octants{glm::vec3(1, 1, 1), glm::vec3(1, 1, -1),
			glm::vec3(1, -1, 1), glm::vec3(1, -1, -1), glm::vec3(-1, 1, 1),
			glm::vec3(-1, 1, -1), glm::vec3(-1, -1, 1), glm::vec3(-1, -1, -1)};
		for (std::uint32_t Index = 0; Index < Layers; ++Index) {
			auto Light = Publication->Frame.Environment.LocalLights->front();
			Light.Object = {400 + Index, 1};
			Light.Position = glm::vec3(0);
			Light.Direction = glm::normalize(Layers == 6 ? CubeFaces[Index] : Octants[Index]);
			Light.Intensity = 1.0f;
			Light.Range = 6.0f;
			Light.InnerConeCosine = 0.8f;
			Light.OuterConeCosine = 0.70710678f; // 90-degree face cone.
			Lights.push_back(Light);
		}
		Publication->Frame.Environment.LocalLights =
			std::make_shared<const std::vector<RenderLocalLightState>>(std::move(Lights));
		return Publication;
	}

	struct PointCostSample {
		std::uint64_t ShadowRecordNs = 0;
		std::uint64_t CpuSubmitNs = 0;
		std::uint64_t FenceWaitNs = 0;
		std::uint64_t WallNs = 0;
	};

	void CheckPointCostGate(const std::filesystem::path &Directory, std::uint32_t CasterCount,
		bool SolidDepthExperiment, bool OpaqueMaterial) {
		constexpr std::uint32_t WarmupFrames = 4;
		constexpr std::uint32_t MeasuredFrames = 24;
		struct Workload {
			std::uint32_t Layers;
			std::shared_ptr<RenderPublication> Initial;
			std::unique_ptr<SDLRenderer> Renderer;
			std::vector<PointCostSample> Samples;
		};
		std::array<Workload, 3> Workloads{{{1, PointCostScene(1, CasterCount, OpaqueMaterial)},
			{6, PointCostScene(6, CasterCount, OpaqueMaterial)},
			{8, PointCostScene(8, CasterCount, OpaqueMaterial)}}};
		const SDLRendererOptions Options{.Offscreen = true, .WaitForGpuCompletion = true,
			.DebugDevice = false, .EnableHdrScene = false};
		std::ofstream Manifest(Directory / "point-shadow-cost-manifest.txt", std::ios::trunc);
		if (!Manifest) throw std::runtime_error("could not open point-shadow cost manifest");
		Manifest << "one/six/eight production spotlight depth layers, 1024x1024 D32, "
			"36-index cube, four warmups, 24 measured frames, one transform update per frame\n"
			<< "caster_material=" << (OpaqueMaterial ? "opaque" : "masked") << '\n'
			<< "solid_depth_experiment=" << (SolidDepthExperiment ? "on" : "off") << '\n'
			<< "caster_count=" << CasterCount << "; all casters overlap at the light origin and share one mesh/material; "
			"this is a synthetic maximal face-overlap workload, not a typical scene\n"
			<< std::flush;
		for (auto &Workload : Workloads) {
			Workload.Renderer = std::make_unique<SDLRenderer>(Vector2(Size, Size), Options);
			SDLRendererTestAccess::SetSolidShadowDepthExperiment(*Workload.Renderer, SolidDepthExperiment);
			Workload.Renderer->Draw(Workload.Initial);
			Manifest << Workload.Layers << " layers: " << Workload.Renderer->GetDriverName()
				<< "\n" << std::flush;
		}
		std::ofstream Csv(Directory / "point-shadow-cost.csv", std::ios::trunc);
		if (!Csv) throw std::runtime_error("could not open point-shadow cost receipt");
		Csv << "mode,iteration,publication_id,layers,caster_count,caster_material,solid_depth_experiment,expected_depth_draws,"
			"shadow_passes,shadow_caster_draws,solid_shadow_caster_draws,shadow_cache_hits,"
			"upload_operations,uploaded_bytes,"
			"local_light_upload_bytes,shadow_record_cpu_ns,cpu_submission_ns,fence_wait_ns,wall_ns\n" << std::flush;
		for (std::uint32_t Iteration = 0; Iteration < WarmupFrames + MeasuredFrames; ++Iteration) {
			const std::array Order = Iteration % 2 == 0 ? std::array{0u, 1u, 2u}
				: std::array{2u, 1u, 0u};
			for (const auto Index : Order) {
				auto &Workload = Workloads[Index];
				const auto PublicationId = static_cast<RenderPublicationId>(Iteration + 2);
				auto Publication = Delta(PublicationId, PublicationId - 1, Workload.Initial->Frame);
				auto Caster = Workload.Initial->Creates[1];
				const float Offset = Iteration % 2 == 0 ? 0.02f : -0.02f;
				Caster.Item.ModelMatrix = glm::translate(glm::mat4(1), glm::vec3(Offset, 0, 0));
				Caster.Item.InverseModelMatrix = glm::inverse(Caster.Item.ModelMatrix);
				Publication->Updates.push_back({.Object = CasterObject, .Domains = RenderUpdateDomain::Transform,
					.Item = Caster.Item, .Mesh = Caster.Mesh, .Material = Caster.Material});
				const auto Before = Workload.Renderer->GetMetrics();
				const auto Started = std::chrono::steady_clock::now();
				Workload.Renderer->Draw(Publication);
				const auto WallNs = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
					std::chrono::steady_clock::now() - Started).count());
				const auto After = Workload.Renderer->GetMetrics();
				const auto Passes = After.ShadowMapPasses - Before.ShadowMapPasses;
				const auto Draws = After.ShadowCasterDraws - Before.ShadowCasterDraws;
				const auto SolidDraws = After.SolidShadowCasterDraws - Before.SolidShadowCasterDraws;
				const auto ExpectedDraws = static_cast<std::uint64_t>(Workload.Layers) * CasterCount;
				Require(After.FramesSubmitted == Before.FramesSubmitted + 1 &&
					Passes == Workload.Layers && Draws == ExpectedDraws &&
					SolidDraws == (SolidDepthExperiment && OpaqueMaterial ? ExpectedDraws : 0),
					"spotlight and cube-face workloads must draw every overlapping cube in every active layer");
				const auto Mode = Workload.Layers == 1 ? "one-spot" :
					Workload.Layers == 6 ? "six-face-equivalent" : "eight-spot-atlas";
				const auto Phase = Iteration < WarmupFrames ? "warmup" : "measured";
				Csv << Mode << '-' << Phase << ',' << Iteration << ',' << PublicationId << ','
					<< Workload.Layers << ',' << CasterCount << ',' << (OpaqueMaterial ? "opaque" : "masked")
					<< ',' << (SolidDepthExperiment ? "on" : "off")
					<< ',' << ExpectedDraws << ',' << Passes << ',' << Draws << ',' << SolidDraws << ','
					<< After.ShadowCacheHits - Before.ShadowCacheHits << ','
					<< After.UploadOperations - Before.UploadOperations << ','
					<< After.UploadedBytes - Before.UploadedBytes << ','
					<< After.LocalLightUploadBytes - Before.LocalLightUploadBytes << ','
					<< After.LastShadowRecordingNanoseconds << ',' << After.LastSubmissionNanoseconds << ','
					<< After.LastGpuCompletionWaitNanoseconds << ',' << WallNs << '\n' << std::flush;
				if (Iteration >= WarmupFrames) Workload.Samples.push_back({
					After.LastShadowRecordingNanoseconds, After.LastSubmissionNanoseconds,
					After.LastGpuCompletionWaitNanoseconds, WallNs});
			}
		}
		const auto Median = [](const std::vector<PointCostSample> &Samples,
			std::uint64_t PointCostSample::*Field) {
			std::vector<std::uint64_t> Values;
			for (const auto &Sample : Samples) Values.push_back(Sample.*Field);
			std::ranges::sort(Values);
			return Values[Values.size() / 2];
		};
		std::ofstream Summary(Directory / "point-shadow-cost-summary.txt", std::ios::trunc);
		if (!Summary) throw std::runtime_error("could not open point-shadow cost summary");
		Summary << "D32 1024x1024 per layer, " << CasterCount
			<< " submitted " << (OpaqueMaterial ? "opaque" : "masked")
			<< " 36-index double-sided cube draws per layer.\n"
			<< "caster_material=" << (OpaqueMaterial ? "opaque" : "masked") << '\n'
			<< "solid_depth_experiment=" << (SolidDepthExperiment ? "on" : "off") << '\n'
			<< "Six orthogonal 90-degree spot cones approximate cube faces; no production point-shadow path is used.\n"
			"All cube casters overlap the light origin: synthetic maximal per-face geometry workload, not a typical scene.\n"
			"All workloads allocate the production eight-layer atlas (32 MiB logical); active layers touch 4, 24 or 32 MiB.\n"
			"CPU recording and submission are host clocks. Fence wait includes the entire rendered frame, not a GPU timestamp.\n";
		for (const auto &Workload : Workloads)
			Summary << (Workload.Layers == 1 ? "one-spot" :
				Workload.Layers == 6 ? "six-face-equivalent" : "eight-spot-atlas")
				<< " median_shadow_record_cpu_ns=" << Median(Workload.Samples, &PointCostSample::ShadowRecordNs)
				<< " median_cpu_submission_ns=" << Median(Workload.Samples, &PointCostSample::CpuSubmitNs)
				<< " median_fence_wait_ns=" << Median(Workload.Samples, &PointCostSample::FenceWaitNs)
				<< " median_wall_ns=" << Median(Workload.Samples, &PointCostSample::WallNs) << '\n';
		Summary << std::flush;
	}

	int RedCenter(const std::vector<std::uint8_t> &Pixels) {
		return Pixels.at((std::size_t(Size / 2) * Size + Size / 2) * 3);
	}

	int RedCenter(const EditorViewportFrame &Frame) {
		return RedCenter(Frame.RgbPixels);
	}

	void CheckSolidDepthPixelParity() {
		struct Case {
			const char *Name;
			RenderOpacityMode Opacity;
			bool Cutout = false;
			bool Mirrored = false;
			bool Spot = false;
			bool SingleSided = false;
			bool Cascades = true;
		};
		const std::array Cases{
			Case{"opaque-directional", RenderOpacityMode::Opaque},
			Case{"opaque-legacy-directional", RenderOpacityMode::Opaque, false, false, false, false, false},
			Case{"transparent-solid-directional", RenderOpacityMode::Transparent},
			Case{"masked-solid-directional", RenderOpacityMode::Masked},
			Case{"masked-cutout-directional", RenderOpacityMode::Masked, true},
			Case{"mirrored-opaque-spot", RenderOpacityMode::Opaque, false, true, true},
			Case{"single-sided-mirrored-opaque-spot", RenderOpacityMode::Opaque, false, true, true, true},
		};
		int MaskedSolidCenter = -1;
		int MaskedCutoutCenter = -1;
		for (const auto &Test : Cases) {
			auto Publication = Scene(1, true, Test.Cascades, Test.Spot);
			auto &Caster = Publication->Creates.back();
			Caster.Material.OpacityMode = Test.Opacity;
			Caster.Material.DoubleSided = !Test.SingleSided;
			if (Test.Opacity != RenderOpacityMode::Masked) Caster.Material.BaseColorTexture.reset();
			if (Test.Cutout) Publication->TextureCreates.back().Pixels =
				std::make_shared<const std::vector<std::uint8_t>>(
					std::initializer_list<std::uint8_t>{255, 255, 255, 0});
			if (Test.Mirrored) {
				Caster.Item.ModelMatrix *= glm::scale(glm::mat4(1), glm::vec3(-1, 1, 1));
				Caster.Item.InverseModelMatrix = glm::inverse(Caster.Item.ModelMatrix);
			}
			EditorViewportRenderer Old(Size, Size);
			EditorViewportRenderer Solid(Size, Size);
			EditorViewportRendererTestAccess::SetSolidShadowDepthExperiment(Old, false);
			EditorViewportRendererTestAccess::SetSolidShadowDepthExperiment(Solid, true);
			CurrentCase = std::string("solid-depth-off-") + Test.Name;
			const auto OldPixels = Capture(Old, Publication);
			CurrentCase = std::string("solid-depth-on-") + Test.Name;
			const auto SolidPixels = Capture(Solid, Publication);
			Require(OldPixels.RgbPixels == SolidPixels.RgbPixels,
				"experimental solid shadow depth changed exact receiver pixels");
			const auto OldMetrics = EditorViewportRendererTestAccess::GetMetrics(Old);
			const auto SolidMetrics = EditorViewportRendererTestAccess::GetMetrics(Solid);
			Require(OldMetrics.SolidShadowCasterDraws == 0 &&
				OldMetrics.ShadowCasterDraws == SolidMetrics.ShadowCasterDraws,
				"solid shadow depth changed caster classification or the default path");
			Require(SolidMetrics.SolidShadowCasterDraws ==
				(Test.Opacity == RenderOpacityMode::Masked ? 0 : SolidMetrics.ShadowCasterDraws),
				"experimental solid shadow pipeline was not selected for its expected casters");
			Require(SolidMetrics.ShadowCasterDraws > 0,
				"solid depth pixel control did not record a caster");
			if (std::string_view(Test.Name) == "masked-solid-directional")
				MaskedSolidCenter = RedCenter(SolidPixels);
			if (Test.Cutout) MaskedCutoutCenter = RedCenter(SolidPixels);
		}
		Require(MaskedCutoutCenter > MaskedSolidCenter + 25,
			"masked cutout control did not expose the receiver");

		auto Mixed = Scene(1, true, true, true);
		auto &FirstCaster = Mixed->Creates.back();
		FirstCaster.Material.OpacityMode = RenderOpacityMode::Opaque;
		FirstCaster.Material.BaseColorTexture.reset();
		const auto Clone = FirstCaster;
		for (std::uint32_t Index = 0; Index < 2; ++Index) {
			auto Next = Clone;
			Next.Item.Object = {310u + Index, 1};
			Mixed->Creates.push_back(std::move(Next));
		}
		// RenderProjection's map order is the actual shadow draw order. Mark its
		// middle caster masked so a single spotlight pass selects solid, mask,
		// then solid again, independent of unordered_map bucket policy.
		RenderProjection OrderProbe;
		(void)OrderProbe.Apply(*Mixed);
		std::vector<ObjectId> OrderedCasters;
		for (const auto &[Id, Projected] : OrderProbe.GetObjects())
			if (Projected.Visible && Projected.Item.CastShadow) OrderedCasters.push_back(Id);
		Require(OrderedCasters.size() == 3, "mixed shadow pipeline control needs three casters");
		// At z=.75, the camera enlarges each ±.16 caster by about 4/3.
		// Place the two solid silhouettes away from the center receiver ray;
		// the masked middle caster at x=.25 lies on the light-to-center ray.
		const std::array CasterX{-0.30f, 0.25f, 0.75f};
		for (std::size_t Index = 0; Index < OrderedCasters.size(); ++Index) {
			for (auto &Create : Mixed->Creates) if (Create.Item.Object == OrderedCasters[Index]) {
				const float Shift = CasterX[Index] - Create.Item.ModelMatrix[3].x;
				Create.Item.ModelMatrix = glm::translate(glm::mat4(1), glm::vec3(Shift, 0, 0)) *
					Create.Item.ModelMatrix;
				Create.Item.InverseModelMatrix = glm::inverse(Create.Item.ModelMatrix);
				if (Index == 1) {
					Create.Material.OpacityMode = RenderOpacityMode::Masked;
					Create.Material.BaseColorTexture = Mask;
				}
			}
		}
		Mixed->TextureCreates.back().Pixels = std::make_shared<const std::vector<std::uint8_t>>(
			std::initializer_list<std::uint8_t>{255, 255, 255, 0});
		EditorViewportRenderer OldMixed(Size, Size);
		EditorViewportRenderer SolidMixed(Size, Size);
		EditorViewportRendererTestAccess::SetSolidShadowDepthExperiment(OldMixed, false);
		EditorViewportRendererTestAccess::SetSolidShadowDepthExperiment(SolidMixed, true);
		CurrentCase = "solid-depth-off-mixed-opaque-mask-opaque";
		const auto OldMixedPixels = Capture(OldMixed, Mixed);
		CurrentCase = "solid-depth-on-mixed-opaque-mask-opaque";
		const auto SolidMixedPixels = Capture(SolidMixed, Mixed);
		Require(OldMixedPixels.RgbPixels == SolidMixedPixels.RgbPixels,
			"solid and masked shadow pipeline switches changed exact receiver pixels");
		const auto OldMixedMetrics = EditorViewportRendererTestAccess::GetMetrics(OldMixed);
		const auto SolidMixedMetrics = EditorViewportRendererTestAccess::GetMetrics(SolidMixed);
		Require(OldMixedMetrics.ShadowCasterDraws == 3 && SolidMixedMetrics.ShadowCasterDraws == 3 &&
			OldMixedMetrics.SolidShadowCasterDraws == 0 && SolidMixedMetrics.SolidShadowCasterDraws == 2,
			"mixed spotlight control did not record opaque, masked, opaque depth draws");

		auto MaskSolid = std::make_shared<RenderPublication>(*Mixed);
		MaskSolid->TextureCreates.back().Pixels = std::make_shared<const std::vector<std::uint8_t>>(
			std::initializer_list<std::uint8_t>{255, 255, 255, 255});
		EditorViewportRenderer SolidMaskControl(Size, Size);
		EditorViewportRendererTestAccess::SetSolidShadowDepthExperiment(SolidMaskControl, true);
		CurrentCase = "solid-depth-on-mixed-middle-mask-solid-control";
		const auto SolidMaskPixels = Capture(SolidMaskControl, MaskSolid);
		Require(EditorViewportRendererTestAccess::GetMetrics(SolidMaskControl).SolidShadowCasterDraws == 2,
			"mixed alpha-one control did not select both solid shadow draws");
		std::size_t ChangedPixels = 0;
		for (std::uint32_t Y = Size / 4; Y < Size * 3 / 4; ++Y) {
			for (std::uint32_t X = Size / 4; X < Size * 3 / 4; ++X) {
				const auto Pixel = (std::size_t(Y) * Size + X) * 3;
				if (static_cast<int>(SolidMixedPixels.RgbPixels[Pixel]) -
					static_cast<int>(SolidMaskPixels.RgbPixels[Pixel]) > 10) ++ChangedPixels;
			}
		}
		Require(RedCenter(SolidMixedPixels) > RedCenter(SolidMaskPixels) + 20 && ChangedPixels > 24,
			"mixed alpha-zero mask did not expose a distinct bounded receiver region");
	}

	void CheckDirectionalPixels() {
		CurrentCase = "directional-pixels";
		EditorViewportRenderer Renderer(Size, Size);
		const auto Lit = Capture(Renderer, Scene(1, false)).RgbPixels;
		auto ShadowScene = Scene(2, true);
		const auto Shadow = Capture(Renderer, ShadowScene).RgbPixels;
		Require(RedCenter(Lit) > RedCenter(Shadow) + 25,
			"camera-relative directional caster did not darken the receiver");
		Require(Capture(Renderer, Delta(3, 2, ShadowScene->Frame)).RgbPixels == Shadow,
			"static cascaded depth changed exact pixels on a warm publication");
		RenderPublicationId Base = 3;
		for (const float X : {0.005f, 0.02f, 0.06f, 0.12f}) {
			auto Moved = Delta(Base + 1, Base, ShadowScene->Frame);
			SetCamera(Moved->Frame.Camera, {X, 0, 3});
			const auto Cached = Capture(Renderer, Moved).RgbPixels;
			auto Rebuilt = Scene(Base + 2, true);
			Rebuilt->Frame = Moved->Frame;
			Require(Capture(Renderer, Rebuilt).RgbPixels == Cached,
				"camera motion differs between reused and freshly built cascades");
			Base += 2;
		}
		const auto Settings = SDLDirectionalCascadeSettings{.Count = 4, .Resolution = 512,
			.MaximumDistance = 10.0f, .SplitLambda = 0.6f, .TransitionFraction = 0.1f};
		const auto Plan = MakeSDLDirectionalCascadePlan(ShadowScene->Frame.Camera,
			ShadowScene->Frame.Environment.SunDirection, 1.0f, Settings);
		Require(Plan.has_value(), "split-boundary GPU fixture did not build a numerical plan");
		const float Boundary = Plan->Cascades[1].Far;
		for (const float Distance : {Boundary - 0.03f, Boundary + 0.03f}) {
			auto BoundaryScene = Scene(++Base, true, true, false, {}, 3.0f - Distance);
			const auto WithShadow = Capture(Renderer, BoundaryScene).RgbPixels;
			auto NoCaster = Scene(++Base, false, true, false, {}, 3.0f - Distance);
			const auto Control = Capture(Renderer, NoCaster).RgbPixels;
			Require(RedCenter(Control) > RedCenter(WithShadow) + 12,
				"cascade transition lost a shadowed receiver");
		}
		auto Distant = Scene(++Base, true, true, false, {900000, 2000, -900000});
		const auto DistantShadow = Capture(Renderer, Distant).RgbPixels;
		Require(std::abs(RedCenter(DistantShadow) - RedCenter(Shadow)) < 24,
			"camera-relative cascade changed distant-world receiver lighting");
		auto DistantWarm = Delta(++Base, Distant->Id, Distant->Frame);
		Require(Capture(Renderer, DistantWarm).RgbPixels == DistantShadow,
			"large-coordinate warm cascade changed exact pixels");
	}

	void CheckIndexedShadowDiscovery() {
		for (const bool Spot : {false, true}) for (const bool Distant : {false, true}) {
			CurrentCase = std::format("indexed-discovery-{}-{}", Spot ? "spot" : "cascade", Distant ? "distant" : "local");
			EditorViewportRenderer Indexed(Size, Size), Linear(Size, Size);
			EditorViewportRendererTestAccess::SetShadowVisibilityIndex(Indexed, true);
			const glm::vec3 Origin = Distant ? glm::vec3(900000, 2000, -900000) : glm::vec3(0);
			auto Initial = Scene(1, true, !Spot, Spot, Origin);
			auto &Camera = Initial->Frame.Camera;
			Camera.VerticalFieldOfView = 3.f;
			Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(3.f), 1.f, Camera.NearPlane, Camera.FarPlane);
			Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
			const auto Caster = Initial->Creates.back();
			const auto Left = Camera.ViewProjectionMatrix * Caster.Item.ModelMatrix * glm::vec4(-1, 0, 0, 1);
			if (!Distant) Require(Left.w > 0 && Left.x > Left.w, "indexed shadow fixture caster is not off-camera");
			for (std::uint32_t I = 0; I < 16; ++I) {
				auto Far = Caster;
				Far.Item.Object = {1000 + I, 1};
				Far.Item.ModelMatrix[3] += glm::vec4(100.f + I * 10.f, 0, 0, 0);
				Far.Item.InverseModelMatrix = glm::inverse(Far.Item.ModelMatrix);
				Far.Material.OpacityMode = RenderOpacityMode::Opaque;
				Initial->Creates.push_back(Far);
			}
			const auto Equal = [&](std::string_view Stage, const std::shared_ptr<RenderPublication> &Value) {
				CurrentCase = std::format("indexed-{}-{}-{}", Spot ? "spot" : "cascade", Distant ? "distant" : "local", Stage);
				const auto A = Capture(Indexed, Value), B = Capture(Linear, Value);
				Require(A.RgbPixels == B.RgbPixels, "indexed shadow discovery changed exact native pixels");
				return A;
			};
			const auto Dark = Equal("off-camera-caster", Initial);
			Require(EditorViewportRendererTestAccess::GetMetrics(Indexed).ShadowIndexQueries > 0,
				"indexed shadow control did not execute a native light query");
			Equal("warm", Delta(2, 1, Initial->Frame));
			auto Cutout = Delta(3, 2, Initial->Frame);
			Cutout->TextureUpdates.push_back({Mask, 2, 0, 0, 1, 1,
				std::make_shared<const std::vector<std::uint8_t>>(std::initializer_list<std::uint8_t>{255,255,255,0})});
			const auto Bright = Equal("alpha-replacement", Cutout);
			Require(RedCenter(Bright) > RedCenter(Dark) + 12, "off-camera caster did not produce a visible shadow control");
			auto Restore = Delta(4, 3, Initial->Frame);
			Restore->TextureUpdates.push_back({Mask, 3, 0, 0, 1, 1,
				std::make_shared<const std::vector<std::uint8_t>>(std::initializer_list<std::uint8_t>{255,255,255,255})});
			Require(Equal("alpha-restore", Restore).RgbPixels == Dark.RgbPixels, "indexed alpha restore changed pixels");
			auto Moved = Delta(5, 4, Initial->Frame);
			auto Item = Caster.Item;
			Item.ModelMatrix[3].x += 20.f;
			Item.InverseModelMatrix = glm::inverse(Item.ModelMatrix);
			Moved->Updates.push_back({.Object = Item.Object, .Domains = RenderUpdateDomain::Transform,
				.Item = Item, .Mesh = Caster.Mesh, .Material = Caster.Material, .Visible = true});
			Equal("moving-caster", Moved);
		}
	}

	std::shared_ptr<RenderPublication> OutdoorResolutionScene(RenderPublicationId Id, bool Caster,
		std::uint32_t Resolution) {
		// Preserve the near fixture's screen-space layout at view depth 200:
		// the receiver remains under the center pixel while the caster is off
		// the center camera ray and lies on its sun ray.
		constexpr float Scale = 200.0f / 3.0f;
		constexpr float ReceiverZ = 3.0f - 200.0f;
		auto Publication = Scene(Id, Caster, true, false, {}, ReceiverZ);
		auto &Camera = Publication->Frame.Camera;
		Camera.FarPlane = 512.0f;
		Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(Camera.VerticalFieldOfView),
			1.0f, Camera.NearPlane, Camera.FarPlane);
		Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
		auto &Settings = Publication->Frame.Environment.DirectionalShadows;
		Settings = RenderDirectionalShadowSettings{};
		Settings.CascadeCount = 4;
		if (Resolution != Settings.Resolution) Settings.Resolution = Resolution;
		auto &Receiver = Publication->Creates.front().Item;
		Receiver.ModelMatrix = glm::translate(glm::mat4(1), glm::vec3(0, 0, ReceiverZ)) *
			glm::scale(glm::mat4(1), glm::vec3(Scale));
		Receiver.InverseModelMatrix = glm::inverse(Receiver.ModelMatrix);
		if (Caster) {
			auto &Part = Publication->Creates.back().Item;
			Part.ModelMatrix = glm::translate(glm::mat4(1),
				glm::vec3(0.5f * Scale, 0, ReceiverZ + Scale)) *
				glm::scale(glm::mat4(1), glm::vec3(0.16f * Scale));
			Part.InverseModelMatrix = glm::inverse(Part.ModelMatrix);
		}
		return Publication;
	}

	void CheckOutdoorResolutionCase(std::uint32_t Resolution) {
		CurrentCase = std::format("outdoor-resolution-{}", Resolution);
		const RenderDirectionalShadowSettings Defaults{};
		Require(Defaults.Resolution == 2048 && Defaults.Distance == 250.0f,
			"outdoor fixture no longer exercises the default shadow extent");
		auto LitScene = OutdoorResolutionScene(1, false, Resolution);
		const auto Plan = MakeSDLDirectionalCascadePlan(LitScene->Frame.Camera,
			LitScene->Frame.Environment.SunDirection, 1.0f, {
				.Count = 4, .Resolution = Resolution, .MaximumDistance = Defaults.Distance,
				.SplitLambda = Defaults.SplitLambda, .TransitionFraction = Defaults.TransitionFraction});
		Require(Plan && Plan->Count == 4 && Plan->Cascades[3].Far >= 200.0f,
			"outdoor receiver is outside the four-cascade plan");
		std::vector<std::uint8_t> Shadow;
		{
			EditorViewportRenderer Renderer(Size, Size);
			const auto Lit = Capture(Renderer, LitScene).RgbPixels;
			auto ShadowScene = OutdoorResolutionScene(2, true, Resolution);
			const auto &Camera = ShadowScene->Frame.Camera;
			const auto &Receiver = ShadowScene->Creates.front().Item;
			const auto &Caster = ShadowScene->Creates.back().Item;
			const glm::vec4 ReceiverView = Camera.ViewMatrix * Receiver.ModelMatrix * glm::vec4(0, 0, 0, 1);
			const glm::vec4 CasterLeftClip = Camera.ProjectionMatrix * Camera.ViewMatrix *
				Caster.ModelMatrix * glm::vec4(-1, 0, 0, 1);
			const glm::vec3 ShadowRay = glm::normalize(glm::vec3(Caster.ModelMatrix[3] -
				Receiver.ModelMatrix[3]));
			Require(std::abs(ReceiverView.z + 200.0f) < 0.02f && CasterLeftClip.w > 0.0f &&
				CasterLeftClip.x > 0.3f * CasterLeftClip.w &&
				glm::dot(ShadowRay, ShadowScene->Frame.Environment.SunDirection) > 0.999f,
				"outdoor fixture no longer isolates a depth-200 receiver from direct caster occlusion");
			const auto Before = EditorViewportRendererTestAccess::GetMetrics(Renderer);
			Shadow = Capture(Renderer, ShadowScene).RgbPixels;
			const auto Cold = EditorViewportRendererTestAccess::GetMetrics(Renderer);
			Require(RedCenter(Lit) > 100 && RedCenter(Lit) > RedCenter(Shadow) + 25,
				"outdoor receiver was unlit or its distant caster failed to shadow the center");
			Require(Cold.ShadowMapPasses == Before.ShadowMapPasses + 4 &&
				Cold.ShadowCasterDraws > Before.ShadowCasterDraws,
				"outdoor scene did not build four depth layers with its caster");
			const auto Warm = Capture(Renderer, Delta(3, 2, ShadowScene->Frame)).RgbPixels;
			const auto WarmMetrics = EditorViewportRendererTestAccess::GetMetrics(Renderer);
			Require(Warm == Shadow && WarmMetrics.ShadowMapPasses == Cold.ShadowMapPasses &&
				WarmMetrics.ShadowCacheHits >= Cold.ShadowCacheHits + 4,
				"warm outdoor cascades changed pixels or rebuilt static layers");
		}
		EditorViewportRenderer FreshRenderer(Size, Size);
		const auto Fresh = Capture(FreshRenderer, OutdoorResolutionScene(1, true, Resolution)).RgbPixels;
		Require(Fresh == Shadow, "fresh and warm outdoor shadow pixels differ");
	}

	std::shared_ptr<RenderPublication> ZenithScene(RenderPublicationId Id, float Hour, bool Caster = true) {
		auto Publication = Scene(Id, Caster);
		const float Angle = (Hour - 6.0f) * (2.0f * std::numbers::pi_v<float> / 24.0f);
		Publication->Frame.Environment.SunDirection =
			glm::normalize(glm::vec3(std::cos(Angle), std::sin(Angle), 0.0f));
		const auto Ground = std::make_shared<const std::vector<RenderVertex>>(
			std::initializer_list<RenderVertex>{
				{{-1, 0, -1}, {0, 1, 0}, {1, 0, 0, 1}, {0, 0}},
				{{-1, 0,  1}, {0, 1, 0}, {1, 0, 0, 1}, {0, 1}},
				{{ 1, 0,  1}, {0, 1, 0}, {1, 0, 0, 1}, {1, 1}},
				{{ 1, 0, -1}, {0, 1, 0}, {1, 0, 0, 1}, {1, 0}},
			});
		for (auto &Mesh : Publication->MeshCreates) {
			Mesh.Vertices = Ground;
			Mesh.Bounds = {{-1, 0, -1}, {1, 0, 1}};
		}
		Publication->Creates.front().Item.ModelMatrix = glm::mat4(1);
		Publication->Creates.front().Item.InverseModelMatrix = glm::mat4(1);
		if (Caster) {
			auto &Item = Publication->Creates.back().Item;
			Item.ModelMatrix = glm::translate(glm::mat4(1), glm::vec3(0, 0.75f, 0)) *
				glm::scale(glm::mat4(1), glm::vec3(0.3f));
			Item.InverseModelMatrix = glm::inverse(Item.ModelMatrix);
		}
		auto &Camera = Publication->Frame.Camera;
		Camera.Position = {0, 2, 3};
		Camera.LookDirection = glm::normalize(-Camera.Position);
		Camera.RightDirection = glm::normalize(glm::cross(Camera.LookDirection, glm::vec3(0, 1, 0)));
		Camera.UpDirection = glm::normalize(glm::cross(Camera.RightDirection, Camera.LookDirection));
		Camera.ViewMatrix = glm::lookAtRH(Camera.Position, glm::vec3(0), Camera.UpDirection);
		Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
		return Publication;
	}

	void CheckSunZenithPixels() {
		CurrentCase = "sun-zenith-pixels";
		EditorViewportRenderer WarmRenderer(Size, Size);
		EditorViewportRenderer FreshRenderer(Size, Size);
		std::vector<int> Centers;
		for (const auto [Index, Hour] : {std::pair{1u, 11.99f}, std::pair{2u, 12.0f},
			std::pair{3u, 12.01f}}) {
			auto Fresh = ZenithScene(Index, Hour);
			std::shared_ptr<RenderPublication> Warm = Fresh;
			if (Index > 1) {
				Warm = Delta(Index, Index - 1, Fresh->Frame);
				Warm->EnvironmentChanged = true;
			}
			const auto CachedPixels = Capture(WarmRenderer, Warm).RgbPixels;
			Require(CachedPixels == Capture(FreshRenderer, Fresh).RgbPixels,
				"noon sun motion differs between warm and freshly built cascades");
			Centers.push_back(RedCenter(CachedPixels));
		}
		const auto Control = Capture(FreshRenderer, ZenithScene(4, 12.0f, false));
		Require(RedCenter(Control) > Centers[1] + 15,
			"noon pixel control did not show the overhead caster shadow");
		Require(std::abs(Centers[0] - Centers[1]) <= 12 &&
			std::abs(Centers[1] - Centers[2]) <= 12,
			"canonical noon motion caused a discontinuous shadow pixel");
	}

	void CheckMaskAndDeformable() {
		CurrentCase = "mask-deformable";
		EditorViewportRenderer Renderer(Size, Size);
		auto Initial = Scene(1, true);
		const auto Dark = Capture(Renderer, Initial).RgbPixels;
		auto Cutout = Delta(2, 1, Initial->Frame);
		Cutout->TextureUpdates.push_back({Mask, 2, 0, 0, 1, 1,
			std::make_shared<const std::vector<std::uint8_t>>(
				std::initializer_list<std::uint8_t>{255, 255, 255, 0})});
		const auto Bright = Capture(Renderer, Cutout).RgbPixels;
		Require(RedCenter(Bright) > RedCenter(Dark) + 25,
			"alpha reimport left stale cascade depth");
		auto Restore = Delta(3, 2, Initial->Frame);
		Restore->TextureUpdates.push_back({Mask, 3, 0, 0, 1, 1,
			std::make_shared<const std::vector<std::uint8_t>>(
				std::initializer_list<std::uint8_t>{255, 255, 255, 255})});
		Require(Capture(Renderer, Restore).RgbPixels == Dark,
			"restored mask alpha did not restore exact cascade pixels");
		auto Moved = Delta(4, 3, Initial->Frame);
		Moved->MeshVertexUpdates.push_back({.Mesh = CasterMesh, .VertexRevision = 2,
			.FirstVertex = 0, .Vertices = Quad(10.0f), .Bounds = {{9, -1, 0}, {11, 1, 0}}});
		Require(RedCenter(Capture(Renderer, Moved)) > RedCenter(Dark) + 25,
			"deformable caster vertex update left stale cascade depth");
	}

	void CheckCascadePasses() {
		CurrentCase = "cascade-passes";
		SDLRenderer Renderer(Vector2(Size, Size), {
			.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false,
		});
		auto Initial = Scene(1, true);
		Draw(Renderer, Initial);
		const auto Cold = Renderer.GetMetrics();
		Require(Cold.ShadowMapPasses == 4 && Cold.ShadowCasterDraws > 0,
			"four cascades did not record separate depth passes");
		Draw(Renderer, Delta(2, 1, Initial->Frame));
		const auto Warm = Renderer.GetMetrics();
		Require(Warm.ShadowMapPasses == Cold.ShadowMapPasses &&
			Warm.ShadowCasterDraws == Cold.ShadowCasterDraws &&
			Warm.ShadowCacheHits >= Cold.ShadowCacheHits + 4,
			"static cascades did not reuse all four depth layers");
		auto Alpha = Delta(3, 2, Initial->Frame);
		Alpha->TextureUpdates.push_back({Mask, 2, 0, 0, 1, 1,
			std::make_shared<const std::vector<std::uint8_t>>(
				std::initializer_list<std::uint8_t>{255, 255, 255, 0})});
		Draw(Renderer, Alpha);
		const auto AlphaMetrics = Renderer.GetMetrics();
		Require(AlphaMetrics.ShadowMapPasses > Warm.ShadowMapPasses &&
			AlphaMetrics.ShadowMapPasses <= Warm.ShadowMapPasses + 4,
			"mask alpha revision did not invalidate bounded cascade layers");
		auto Moved = Delta(4, 3, Initial->Frame);
		auto Caster = Initial->Creates.back();
		Caster.Item.ModelMatrix = glm::translate(glm::mat4(1), glm::vec3(2, 0, 1)) *
			glm::scale(glm::mat4(1), glm::vec3(0.16f));
		Caster.Item.InverseModelMatrix = glm::inverse(Caster.Item.ModelMatrix);
		Moved->Updates.push_back({.Object = CasterObject, .Domains = RenderUpdateDomain::Transform,
			.Item = Caster.Item, .Mesh = Caster.Mesh, .Material = Caster.Material});
		Draw(Renderer, Moved);
		const auto MoveMetrics = Renderer.GetMetrics();
		Require(MoveMetrics.ShadowMapPasses > AlphaMetrics.ShadowMapPasses &&
			MoveMetrics.ShadowMapPasses <= AlphaMetrics.ShadowMapPasses + 4,
			"caster motion did not invalidate bounded cascade layers");
		std::cout << "[Render:ShadowGpu] cascade passes cold=" << Cold.ShadowMapPasses
			<< " warm=" << Warm.ShadowMapPasses << " alpha=" << AlphaMetrics.ShadowMapPasses
			<< " motion=" << MoveMetrics.ShadowMapPasses << '\n';
	}

	void CheckSpotPixels() {
		CurrentCase = "spot-pixels";
		EditorViewportRenderer Renderer(Size, Size);
		auto ShadowScene = Scene(1, true, false, true);
		const auto Shadow = Capture(Renderer, ShadowScene).RgbPixels;
		auto Unshadowed = Scene(2, true, false, true);
		auto Lights = std::make_shared<std::vector<RenderLocalLightState>>(
			*Unshadowed->Frame.Environment.LocalLights);
		Lights->front().ShadowEnabled = false;
		Unshadowed->Frame.Environment.LocalLights = Lights;
		const auto Control = Capture(Renderer, Unshadowed).RgbPixels;
		Require(RedCenter(Control) > RedCenter(Shadow) + 20,
			"spot shadow toggle did not change the receiver pixel");
		auto RestoredScene = Scene(3, true, false, true);
		const auto Restored = Capture(Renderer, RestoredScene).RgbPixels;
		Require(Restored == Shadow, "spot shadow toggle did not restore exact pixels");
		Require(Capture(Renderer, Delta(4, 3, RestoredScene->Frame)).RgbPixels == Shadow,
			"static spotlight depth changed exact warm pixels");
		auto Distant = Scene(5, true, false, true, {900000, 2000, -900000});
		const auto DistantShadow = Capture(Renderer, Distant).RgbPixels;
		Require(std::abs(RedCenter(DistantShadow) - RedCenter(Shadow)) < 24,
			"large-coordinate spotlight altered receiver shadowing");
		Require(Capture(Renderer, Delta(6, 5, Distant->Frame)).RgbPixels == DistantShadow,
			"large-coordinate spotlight map changed exact warm pixels");
	}

	void CheckSpotCasterMaterialCache() {
		CurrentCase = "spot-caster-material-cache";
		EditorViewportRenderer Renderer(Size, Size), FreshRenderer(Size, Size);
		auto Initial = Scene(1, true, false, true);
		const auto InitialPixels = Capture(Renderer, Initial).RgbPixels;
		const auto Cold = EditorViewportRendererTestAccess::GetMetrics(Renderer);
		const auto WarmPixels = Capture(Renderer, Delta(2, 1, Initial->Frame)).RgbPixels;
		const auto Warm = EditorViewportRendererTestAccess::GetMetrics(Renderer);
		Require(WarmPixels == InitialPixels && Warm.ShadowMapPasses == Cold.ShadowMapPasses,
			"spot caster-material fixture failed to warm an unchanged depth map");
		auto Material = Initial->Creates.back().Material;
		Material.BaseColorFactor = {.3f, .6f, .9f, 1};
		Material.Roughness = .2f; Material.Metallic = .6f; Material.EmissiveFactor = {.03f, .02f, .01f};
		const auto MaterialDelta = [&](RenderPublicationId Id, RenderPublicationId Base,
			const RenderMaterialState &Next) {
			auto Value = Delta(Id, Base, Initial->Frame);
			const auto &Caster = Initial->Creates.back();
			Value->Updates.push_back({.Object = CasterObject, .Domains = RenderUpdateDomain::Material,
				.Item = Caster.Item, .Mesh = Caster.Mesh, .Material = Next,
				.Visible = Caster.Visible, .Primitives = Caster.Primitives});
			return Value;
		};
		const auto EditedPixels = Capture(Renderer, MaterialDelta(3, 2, Material)).RgbPixels;
		const auto Edited = EditorViewportRendererTestAccess::GetMetrics(Renderer);
		Require(Edited.ShadowMapPasses == Warm.ShadowMapPasses &&
			Edited.ShadowCasterDraws == Warm.ShadowCasterDraws,
			"caster RGB/PBR/emission-only edit unnecessarily redrew spotlight depth");
		auto FreshEdited = Scene(1, true, false, true);
		FreshEdited->Creates.back().Material = Material;
		Require(Capture(FreshRenderer, FreshEdited).RgbPixels == EditedPixels,
			"cached spotlight after caster RGB/PBR/emission edit differs from a fresh edited scene");
		Material.BaseColorFactor.a = 0;
		const auto AlphaPixels = Capture(Renderer, MaterialDelta(4, 3, Material)).RgbPixels;
		const auto Alpha = EditorViewportRendererTestAccess::GetMetrics(Renderer);
		Require(Alpha.ShadowMapPasses == Edited.ShadowMapPasses + 1,
			"masked caster alpha edit did not redraw exactly its spotlight layer");
		auto FreshAlpha = Scene(2, true, false, true);
		FreshAlpha->Creates.back().Material = Material;
		Require(Capture(FreshRenderer, FreshAlpha).RgbPixels == AlphaPixels,
			"invalidated spotlight after masked alpha edit differs from a fresh edited scene");
		Require(RedCenter(AlphaPixels) > RedCenter(EditedPixels) + 20,
			"masked alpha negative control did not remove the receiver shadow");
		Require(Capture(Renderer, Delta(5, 4, Initial->Frame)).RgbPixels == AlphaPixels &&
			EditorViewportRendererTestAccess::GetMetrics(Renderer).ShadowMapPasses == Alpha.ShadowMapPasses,
			"edited empty spotlight depth did not return to exact cache reuse");
		Material.BaseColorFactor.a = 1;
		Require(Capture(Renderer, MaterialDelta(6, 5, Material)).RgbPixels == EditedPixels &&
			EditorViewportRendererTestAccess::GetMetrics(Renderer).ShadowMapPasses == Alpha.ShadowMapPasses + 1,
			"restored caster alpha did not rebuild and restore exact spotlight pixels");
		std::cout << "[Render:SpotMaterialCache] warm=" << Warm.ShadowMapPasses
			<< " material=" << Edited.ShadowMapPasses << " alpha=" << Alpha.ShadowMapPasses
			<< " cachedFreshPixels=exact captures=8\n";
	}

	void CheckCachedSkinPoseReceipts() {
		CurrentCase = "cached-skin-pose";
		for (const bool Spot : {false, true}) {
			SDLRenderer Renderer(Vector2(Size, Size), {
				.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false,
			});
			auto Initial = Scene(1, true, !Spot, Spot);
			AddGpuSkinnedCaster(*Initial);
			Draw(Renderer, Initial);
			const auto Cold = Renderer.GetMetrics();
			Require(Cold.ShadowPoseChecks > 0 && Cold.MainShadowPoseMismatches == 0,
				"first directional or local map did not compare a submitted skin pose");
			Draw(Renderer, Delta(2, 1, Initial->Frame));
			const auto Warm = Renderer.GetMetrics();
			Require(Warm.ShadowMapPasses == Cold.ShadowMapPasses &&
				Warm.ShadowPoseChecks > Cold.ShadowPoseChecks && Warm.MainShadowPoseMismatches == 0,
				"cached directional or local map lost its exact skin pose receipt");
		}
	}

	void CheckLegacyStaticCompatibility() {
		CurrentCase = "legacy-static-compatibility";
		EditorViewportRenderer Viewport(Size, Size);
		const auto Lit = Capture(Viewport, Scene(1, false, false)).RgbPixels;
		auto Initial = Scene(2, true, false);
		const auto Shadow = Capture(Viewport, Initial).RgbPixels;
		Require(RedCenter(Lit) > RedCenter(Shadow) + 25,
			"legacy static caster lost its receiver shadow without a skin pose ledger");
		Require(Capture(Viewport, Delta(3, 2, Initial->Frame)).RgbPixels == Shadow,
			"legacy static shadow changed exact warm pixels");
		SDLRenderer Renderer(Vector2(Size, Size), {
			.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false,
		});
		auto PassScene = Scene(1, true, false);
		Draw(Renderer, PassScene);
		const auto Cold = Renderer.GetMetrics();
		Require(Cold.ShadowMapPasses == 1 && Cold.ShadowPoseChecks == 0,
			"legacy static depth did not record one map without GPU skin checks");
		Draw(Renderer, Delta(2, 1, PassScene->Frame));
		const auto Warm = Renderer.GetMetrics();
		Require(Warm.ShadowMapPasses == Cold.ShadowMapPasses && Warm.ShadowCacheHits > Cold.ShadowCacheHits,
			"legacy static depth did not reuse its submitted cache");
	}

	template<class View> SDLRendererMetrics ShadowResourceMetrics(const View &Renderer) {
		if constexpr (std::is_same_v<View, SDLRenderer>) return Renderer.GetMetrics();
		else return EditorViewportRendererTestAccess::GetMetrics(Renderer);
	}
	template<class View> void ShadowResourceQuality(View &Renderer, bool Off) {
		PlayerGraphicsSettings Settings;
		Settings.ShadowQuality = Off ? "Off" : "Authored";
		if constexpr (std::is_same_v<View, SDLRenderer>) Renderer.SetPlayerGraphicsSettings(Settings);
		else Renderer.SetGraphicsQuality(Settings);
	}
	template<class View> void DenyLegacyShadow(View &Renderer) {
		if constexpr (std::is_same_v<View, SDLRenderer>) SDLRendererTestAccess::InjectLegacyAllocationFailure(Renderer);
		else EditorViewportRendererTestAccess::InjectLegacyAllocationFailure(Renderer);
	}
	template<class View> void AbortShadow(View &Renderer) {
		if constexpr (std::is_same_v<View, SDLRenderer>) SDLRendererTestAccess::InjectPostShadowFailure(Renderer);
		else EditorViewportRendererTestAccess::InjectPostShadowFailure(Renderer);
	}
	template<class View> std::vector<std::uint8_t> ObserveShadowResources(View &Renderer,
		const std::shared_ptr<RenderPublication> &Publication) {
		std::vector<std::uint8_t> Pixels;
		if constexpr (std::is_same_v<View, SDLRenderer>) Draw(Renderer, Publication);
		else Pixels = Capture(Renderer, Publication).RgbPixels;
		const auto M = ShadowResourceMetrics(Renderer);
		Require(M.ShadowTargetBytes == M.LegacyShadowBytes + M.CascadeShadowBytes + M.LocalShadowBytes + M.ShadowFallbackBytes,
			"shadow owner aggregate double counted or omitted a target");
		EvidenceReceipt << "resources," << CurrentCase << ',' << ++EvidenceSerial << ',' << Publication->Id
			<< ",,0,0,0,0," << M.ShadowMapPasses << ',' << M.ShadowCasterDraws
			<< ",logical_bytes=" << M.ShadowTargetBytes << ";legacy=" << M.LegacyShadowBytes
			<< ";cascade=" << M.CascadeShadowBytes << ";local=" << M.LocalShadowBytes
			<< ";fallback=" << M.ShadowFallbackBytes << ";allocations=" << M.ShadowTargetAllocations
			<< ";releases=" << M.ShadowTargetReleases << ";denials=" << M.ShadowTargetDenials << '\n' << std::flush;
		return Pixels;
	}

	template<class View> void CheckShadowResourceLifecycle(View &Renderer) {
		CurrentCase = std::is_same_v<View, SDLRenderer> ? "runtime-shadow-resources" : "editor-shadow-resources";
		constexpr std::uint64_t LegacyBytes = 2048ull * 2048 * 4;
		constexpr std::uint64_t LocalBytes = 1024ull * 1024 * 8 * 4;
		Require(ShadowResourceMetrics(Renderer).ShadowTargetBytes == 0,
			"cold owner eagerly allocated shadow targets before policy was known");
		RenderPublicationId Id = 1;
		ShadowResourceQuality(Renderer, true);
		auto Initial = Scene(Id++, true, false);
		(void)ObserveShadowResources(Renderer, Initial);
		const auto Off = ShadowResourceMetrics(Renderer);
		Require(Off.LegacyShadowBytes == 0 && Off.CascadeShadowBytes == 0 && Off.LocalShadowBytes == 0 &&
			Off.ShadowFallbackBytes == 8 && Off.ShadowTargetAllocations == 2 && Off.ShadowMapPasses == 0,
			"cold Off failed initialized tiny fallback ownership or allocated a large target");
		(void)ObserveShadowResources(Renderer, Delta(Id, Id - 1, Initial->Frame)); ++Id;
		Require(ShadowResourceMetrics(Renderer).ShadowTargetAllocations == Off.ShadowTargetAllocations,
			"warm Off reallocated shadow fallback resources");

		ShadowResourceQuality(Renderer, false);
		auto Legacy = Scene(Id++, true, false);
		const auto OriginalPixels = ObserveShadowResources(Renderer, Legacy);
		const auto Cold = ShadowResourceMetrics(Renderer);
		Require(Cold.LegacyShadowBytes == LegacyBytes && Cold.CascadeShadowBytes == 0 && Cold.ShadowMapPasses == 1,
			"legacy admission did not own/record exactly the established target");
		(void)ObserveShadowResources(Renderer, Delta(Id, Id - 1, Legacy->Frame)); ++Id;
		const auto Warm = ShadowResourceMetrics(Renderer);
		Require(Warm.ShadowTargetAllocations == Cold.ShadowTargetAllocations && Warm.ShadowMapPasses == Cold.ShadowMapPasses &&
			Warm.ShadowCacheHits > Cold.ShadowCacheHits, "warm legacy target did not reuse its submitted contents");

		auto Cascades = Delta(Id, Id - 1, Legacy->Frame); ++Id;
		Cascades->Frame.Environment.DirectionalShadows.CascadeCount = 4;
		Cascades->EnvironmentChanged = true;
		(void)ObserveShadowResources(Renderer, Cascades);
		const auto Cascade = ShadowResourceMetrics(Renderer);
		Require(Cascade.LegacyShadowBytes == 0 && Cascade.CascadeShadowBytes == 512ull * 512 * 4 * 4 &&
			Cascade.ShadowTargetReleases == Warm.ShadowTargetReleases + 1,
			"cascade selection retained the inactive legacy allocation");
		auto Return = Delta(Id, Id - 1, Legacy->Frame); ++Id; Return->EnvironmentChanged = true;
		const auto ReturnedPixels = ObserveShadowResources(Renderer, Return);
		const auto Returned = ShadowResourceMetrics(Renderer);
		Require(Returned.LegacyShadowBytes == LegacyBytes && Returned.CascadeShadowBytes == 0 &&
			Returned.ShadowMapPasses == Cascade.ShadowMapPasses + 1 && ReturnedPixels == OriginalPixels,
			"return to a fresh legacy target reused stale cache contents or changed exact pixels");
		(void)ObserveShadowResources(Renderer, Delta(Id, Id - 1, Legacy->Frame)); ++Id;
		const auto BeforeResize = ShadowResourceMetrics(Renderer);
		Renderer.Resize(Size + 16, Size + 16);
		auto Resized = Scene(Id++, true, false);
		Resized->Frame.ViewportWidth = Resized->Frame.ViewportHeight = Size + 16;
		(void)ObserveShadowResources(Renderer, Resized);
		Require(ShadowResourceMetrics(Renderer).ShadowTargetAllocations == BeforeResize.ShadowTargetAllocations &&
			ShadowResourceMetrics(Renderer).LegacyShadowBytes == LegacyBytes,
			"scene resize recreated an unchanged legacy shadow allocation");
		Renderer.Resize(Size, Size);
		auto Canceled = Scene(Id++, true, false);
		AbortShadow(Renderer);
		const auto BeforeAbort = ShadowResourceMetrics(Renderer);
		bool Failed = false;
		try { (void)ObserveShadowResources(Renderer, Canceled); }
		catch (const std::runtime_error &Error) {
			Failed = std::string_view(Error.what()).find("injected post-shadow failure") != std::string_view::npos;
		}
		Require(Failed, "legacy cancellation control did not abort the actual recorded command buffer");
		(void)ObserveShadowResources(Renderer, Delta(Id, Id - 1, Canceled->Frame)); ++Id;
		const auto Resumed = ShadowResourceMetrics(Renderer);
		Require(Resumed.ShadowMapPasses == BeforeAbort.ShadowMapPasses + 2 &&
			Resumed.FramesSubmitted == BeforeAbort.FramesSubmitted + 1 &&
			Resumed.ShadowTargetAllocations == BeforeAbort.ShadowTargetAllocations,
			"canceled legacy contents were acknowledged or target ownership changed on resume");

		ShadowResourceQuality(Renderer, true);
		(void)ObserveShadowResources(Renderer, Scene(Id++, true, false));
		Require(ShadowResourceMetrics(Renderer).ShadowTargetBytes == 8,
			"legacy Off retained its inactive large target");
		DenyLegacyShadow(Renderer);
		ShadowResourceQuality(Renderer, false);
		auto DeniedScene = Scene(Id++, true, false);
		const auto DeniedPixels = ObserveShadowResources(Renderer, DeniedScene);
		const auto Denied = ShadowResourceMetrics(Renderer);
		Require(Denied.LegacyShadowBytes == 0 && Denied.ShadowTargetDenials == 1 &&
			Denied.ShadowMapPasses == Resumed.ShadowMapPasses && Denied.FramesSubmitted > Resumed.FramesSubmitted,
			"optional legacy denial aborted direct rendering or recorded a missing target");
		(void)ObserveShadowResources(Renderer, Delta(Id, Id - 1, DeniedScene->Frame)); ++Id;
		Require(ShadowResourceMetrics(Renderer).ShadowTargetDenials == Denied.ShadowTargetDenials &&
			ShadowResourceMetrics(Renderer).ShadowTargetAllocations == Denied.ShadowTargetAllocations,
			"unchanged legacy denial retried admission every frame");
		Renderer.Resize(Size + 16, Size + 16);
		auto DeniedResize = Scene(Id++, true, false);
		DeniedResize->Frame.ViewportWidth = DeniedResize->Frame.ViewportHeight = Size + 16;
		(void)ObserveShadowResources(Renderer, DeniedResize);
		Renderer.Resize(Size, Size);
		(void)ObserveShadowResources(Renderer, Scene(Id++, true, false));
		Require(ShadowResourceMetrics(Renderer).ShadowTargetDenials == Denied.ShadowTargetDenials &&
			ShadowResourceMetrics(Renderer).ShadowTargetAllocations == Denied.ShadowTargetAllocations,
			"scene resize reset a still-active legacy admission failure latch");
		if constexpr (std::is_same_v<View, EditorViewportRenderer>) {
			EditorViewportRenderer Fresh(Size, Size);
			ShadowResourceQuality(Fresh, true);
			Require(Capture(Fresh, Scene(1, true, false)).RgbPixels == DeniedPixels &&
				std::ranges::any_of(DeniedPixels, [](auto Value) { return Value > 0; }),
				"optional shadow denial changed direct pixels from the initialized Off fallback");
		}
		auto Spot = Scene(Id++, true, false, true);
		const auto SpotPixels = ObserveShadowResources(Renderer, Spot);
		const auto Local = ShadowResourceMetrics(Renderer);
		Require(Local.LegacyShadowBytes == 0 && Local.LocalShadowBytes == LocalBytes &&
			Local.ShadowMapPasses == Denied.ShadowMapPasses + 1 && Local.ShadowTargetDenials == 1,
			"legacy denial suppressed local spotlight shadows or lost its bounded latch");
		if constexpr (std::is_same_v<View, EditorViewportRenderer>) {
			EditorViewportRenderer Fresh(Size, Size);
			Require(Capture(Fresh, Scene(1, true, false, true)).RgbPixels == SpotPixels,
				"legacy denial changed local spotlight pixels");
		}
		ShadowResourceQuality(Renderer, true);
		(void)ObserveShadowResources(Renderer, Scene(Id++, true, false));
		ShadowResourceQuality(Renderer, false);
		(void)ObserveShadowResources(Renderer, Scene(Id++, true, false));
		Require(ShadowResourceMetrics(Renderer).LegacyShadowBytes == LegacyBytes &&
			ShadowResourceMetrics(Renderer).ShadowTargetDenials == 1,
			"inactive legacy request did not clear the failure latch for a successful later admission");
	}

	void CheckShadowResourceOwners() {
		{
			SDLRenderer Runtime(Vector2(Size, Size), {.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false});
			CheckShadowResourceLifecycle(Runtime);
			Runtime.Destroy();
			const auto Released = Runtime.GetMetrics();
			Require(Released.ShadowTargetBytes == 0 && Released.ShadowTargetAllocations == Released.ShadowTargetReleases,
				"runtime shadow owner destruction retained a logical target");
		}
		{
			EditorViewportRenderer Editor(Size, Size);
			CheckShadowResourceLifecycle(Editor);
		}
		CurrentCase = "simultaneous-shadow-owners";
		SDLRenderer Runtime(Vector2(Size, Size), {.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false});
		EditorViewportRenderer Editor(Size, Size);
		ShadowResourceQuality(Runtime, true);
		(void)ObserveShadowResources(Runtime, Scene(1, true, false));
		auto ColdCascade = Scene(1, true);
		(void)ObserveShadowResources(Editor, ColdCascade);
		Require(ShadowResourceMetrics(Editor).LegacyShadowBytes == 0 &&
			ShadowResourceMetrics(Editor).CascadeShadowBytes == 512ull * 512 * 4 * 4,
			"cold cascaded owner unnecessarily admitted legacy depth");
		auto EditorLegacy = Delta(2, 1, ColdCascade->Frame);
		EditorLegacy->Frame.Environment.DirectionalShadows.CascadeCount = 0;
		EditorLegacy->EnvironmentChanged = true;
		(void)ObserveShadowResources(Editor, EditorLegacy);
		const auto RuntimeOff = Runtime.GetMetrics();
		const auto EditorOn = ShadowResourceMetrics(Editor);
		Require(RuntimeOff.ShadowTargetBytes + EditorOn.ShadowTargetBytes == 2048ull * 2048 * 4 + 16,
			"simultaneously alive owners did not sum their actual local targets once");
		Runtime.Destroy();
		Require(Runtime.GetMetrics().ShadowTargetBytes == 0 &&
			ShadowResourceMetrics(Editor).ShadowTargetBytes == EditorOn.ShadowTargetBytes,
			"retiring one device owner changed another owner's shadow resources");
		Editor.Resize(Size + 16, Size + 16);
		auto Resized = Scene(3, true, false);
		Resized->Frame.ViewportWidth = Resized->Frame.ViewportHeight = Size + 16;
		(void)ObserveShadowResources(Editor, Resized);
		Require(ShadowResourceMetrics(Editor).ShadowTargetAllocations == EditorOn.ShadowTargetAllocations,
			"another owner's retirement or editor resize recreated a live legacy target");
	}

	void CheckEmptyDirectionalCoverage() {
		CurrentCase = "empty-directional-coverage";
		SDLRenderer Renderer(Vector2(Size, Size), {
			.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false,
		});
		auto Initial = Scene(1, true);
		Initial->Frame.Environment.DirectionalShadows.Distance = 1.0f;
		SetNearPlane(*Initial, 2.0f);
		AddGpuSkinnedCaster(*Initial);
		Draw(Renderer, Initial);
		const auto Empty = Renderer.GetMetrics();
		Require(Empty.ShadowMapPasses == 0 && Empty.ShadowPoseChecks == 0 &&
			Empty.MainShadowPoseMismatches == 0,
			"shadow distance below camera near plane recorded legacy directional depth");
		auto Local = Scene(1, true, true, true);
		Local->Frame.Environment.SunIntensity = 1.0f;
		Local->Frame.Environment.DirectionalShadows.Distance = 1.0f;
		SetNearPlane(*Local, 2.0f);
		SDLRenderer LocalRenderer(Vector2(Size, Size), {
			.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false,
		});
		Draw(LocalRenderer, Local);
		Require(LocalRenderer.GetMetrics().ShadowMapPasses == 1,
			"empty directional coverage suppressed a valid local spotlight depth pass");
	}

	void CheckCanceledShadowCandidate() {
		CurrentCase = "canceled-shadow-candidate";
		EditorViewportRenderer Renderer(Size, Size);
		auto Canceled = Scene(1, true);
		EditorViewportRendererTestAccess::InjectPostShadowFailure(Renderer);
		bool AbortedAfterShadow = false;
		try { (void)Capture(Renderer, Canceled); }
		catch (const std::runtime_error &Error) {
			AbortedAfterShadow = std::string_view(Error.what()).find("injected post-shadow failure") !=
				std::string_view::npos;
		}
		Require(AbortedAfterShadow, "GPU fixture did not cancel a recorded cascade command buffer");
		const auto Attempted = EditorViewportRendererTestAccess::GetMetrics(Renderer);
		Require(Attempted.ShadowMapPasses == 4,
			"canceled frame did not attempt all four cascade depth layers");
		auto Empty = Delta(2, 1, Canceled->Frame);
		Empty->Frame.Environment.DirectionalShadows.Distance = 1.0f;
		SetNearPlane(*Empty, 2.0f);
		Empty->EnvironmentChanged = true;
		(void)Capture(Renderer, Empty);
		const auto AfterEmpty = EditorViewportRendererTestAccess::GetMetrics(Renderer);
		Require(AfterEmpty.ShadowMapPasses == Attempted.ShadowMapPasses,
			"configured-empty frame recorded unexpected legacy or canceled cascade depth");
		auto Resumed = Delta(3, 2, Canceled->Frame);
		Resumed->EnvironmentChanged = true;
		const auto ResumedPixels = Capture(Renderer, Resumed).RgbPixels;
		const auto AfterResume = EditorViewportRendererTestAccess::GetMetrics(Renderer);
		Require(AfterResume.ShadowMapPasses == Attempted.ShadowMapPasses + 4,
			"resumed frame reused canceled depth instead of rebuilding all cascades");
		EditorViewportRenderer Fresh(Size, Size);
		auto FreshScene = Scene(4, true);
		FreshScene->Frame = Resumed->Frame;
		const auto FreshPixels = Capture(Fresh, FreshScene).RgbPixels;
		Require(ResumedPixels == FreshPixels,
			"resumed cascade pixels differ from a newly submitted reference map");
	}

	void CheckIncomingDynamicCasters() {
		CurrentCase = "incoming-dynamic-casters";
		const auto MoveOutside = [](RenderPublication &Publication) {
			auto &Item = Publication.Creates.back().Item;
			Item.ModelMatrix = glm::translate(glm::mat4(1), glm::vec3(10, 0, 1)) *
				glm::scale(glm::mat4(1), glm::vec3(0.16f));
			Item.InverseModelMatrix = glm::inverse(Item.ModelMatrix);
		};
		{
			EditorViewportRenderer Renderer(Size, Size);
			auto Initial = Scene(1, true);
			MoveOutside(*Initial);
			const auto Bright = Capture(Renderer, Initial).RgbPixels;
			auto Moved = Delta(2, 1, Initial->Frame);
			const auto Vertices = Quad(-59.375f);
			Moved->MeshVertexUpdates.push_back({.Mesh = CasterMesh, .VertexRevision = 2,
				.FirstVertex = 0, .Vertices = Vertices,
				.Bounds = {{-60.375f, -1, 0}, {-58.375f, 1, 0}}});
			const auto Dark = Capture(Renderer, Moved).RgbPixels;
			Require(RedCenter(Bright) > RedCenter(Dark) + 25,
				"outside deformable caster entered without invalidating empty cascade depth");
		}
		{
			EditorViewportRenderer Renderer(Size, Size);
			auto Initial = Scene(1, true);
			MoveOutside(*Initial);
			auto &Mesh = Initial->MeshCreates.back();
			Mesh.Skeleton.Bytes[0] = 1;
			Mesh.SkeletonJointCount = 1;
			Mesh.SkinInfluences = std::make_shared<const std::vector<RenderSkinInfluence>>(
				Mesh.Vertices->size(), RenderSkinInfluence{{0, 0, 0, 0}, {1, 0, 0, 0}});
			const auto Bright = Capture(Renderer, Initial).RgbPixels;
			auto Posed = Delta(2, 1, Initial->Frame);
			RenderSkinPaletteEntry Entry;
			Entry.PositionMatrix = glm::translate(glm::mat4(1), glm::vec3(-59.375f, 0, 0));
			Posed->AnimationPoseUpdates.push_back({
				.Object = CasterObject, .SourceMesh = CasterMesh, .PoseRevision = 1,
				.Palette = {Mesh.Skeleton,
					std::make_shared<const std::vector<RenderSkinPaletteEntry>>(
						std::initializer_list<RenderSkinPaletteEntry>{Entry})},
			});
			const auto Dark = Capture(Renderer, Posed).RgbPixels;
			Require(RedCenter(Bright) > RedCenter(Dark) + 25,
				"newly posed outside caster entered without invalidating empty cascade depth");
		}
		{
			EditorViewportRenderer Renderer(Size, Size);
			auto Initial = Scene(1, true, false, true);
			auto &Item = Initial->Creates.back().Item;
			Item.ModelMatrix = glm::translate(glm::mat4(1), glm::vec3(10, 0, 0.75f)) *
				glm::scale(glm::mat4(1), glm::vec3(0.16f));
			Item.InverseModelMatrix = glm::inverse(Item.ModelMatrix);
			const auto Bright = Capture(Renderer, Initial).RgbPixels;
			auto Moved = Delta(2, 1, Initial->Frame);
			Moved->MeshVertexUpdates.push_back({.Mesh = CasterMesh, .VertexRevision = 2,
				.FirstVertex = 0, .Vertices = Quad(-60.9375f),
				.Bounds = {{-61.9375f, -1, 0}, {-59.9375f, 1, 0}}});
			const auto Dark = Capture(Renderer, Moved).RgbPixels;
			Require(RedCenter(Bright) > RedCenter(Dark) + 20,
				"outside deformable caster entered without invalidating empty spot depth");
		}
		{
			EditorViewportRenderer Renderer(Size, Size);
			auto Initial = Scene(1, true, false, true);
			auto &Item = Initial->Creates.back().Item;
			Item.ModelMatrix = glm::translate(glm::mat4(1), glm::vec3(10, 0, 0.75f)) *
				glm::scale(glm::mat4(1), glm::vec3(0.16f));
			Item.InverseModelMatrix = glm::inverse(Item.ModelMatrix);
			auto &Mesh = Initial->MeshCreates.back();
			Mesh.Skeleton.Bytes[0] = 1;
			Mesh.SkeletonJointCount = 1;
			Mesh.SkinInfluences = std::make_shared<const std::vector<RenderSkinInfluence>>(
				Mesh.Vertices->size(), RenderSkinInfluence{{0, 0, 0, 0}, {1, 0, 0, 0}});
			const auto Bright = Capture(Renderer, Initial).RgbPixels;
			auto Posed = Delta(2, 1, Initial->Frame);
			RenderSkinPaletteEntry Entry;
			Entry.PositionMatrix = glm::translate(glm::mat4(1), glm::vec3(-60.9375f, 0, 0));
			Posed->AnimationPoseUpdates.push_back({
				.Object = CasterObject, .SourceMesh = CasterMesh, .PoseRevision = 1,
				.Palette = {Mesh.Skeleton,
					std::make_shared<const std::vector<RenderSkinPaletteEntry>>(
						std::initializer_list<RenderSkinPaletteEntry>{Entry})},
			});
			const auto Dark = Capture(Renderer, Posed).RgbPixels;
			Require(RedCenter(Bright) > RedCenter(Dark) + 20,
				"newly posed outside caster entered without invalidating empty spot depth");
		}
	}

	void CheckAtlasPasses() {
		CurrentCase = "atlas-passes";
		SDLRenderer Renderer(Vector2(Size, Size), {
			.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false,
		});
		auto Initial = Scene(1, true, false, true);
		auto Lights = std::make_shared<std::vector<RenderLocalLightState>>();
		for (std::uint32_t Index = 0; Index < 9; ++Index) {
			auto Light = Initial->Frame.Environment.LocalLights->front();
			Light.Object = {400 + Index, 1};
			Light.ShadowPriority = Index < 8 ? 10 : 0;
			Lights->push_back(Light);
		}
		Initial->Frame.Environment.LocalLights = Lights;
		Draw(Renderer, Initial);
		const auto Cold = Renderer.GetMetrics();
		Require(Cold.ShadowMapPasses >= 8 && Cold.ShadowMapPasses <= 9 && Cold.ShadowCasterDraws >= 8,
			"nine overlapping spots did not produce eight bounded depth layers");
		Draw(Renderer, Delta(2, 1, Initial->Frame));
		const auto Warm = Renderer.GetMetrics();
		Require(Warm.ShadowMapPasses == Cold.ShadowMapPasses &&
			Warm.ShadowCasterDraws == Cold.ShadowCasterDraws,
			"static spotlight atlas rebuilt depth work");
		auto Evict = Delta(3, 2, Initial->Frame);
		auto Reprioritized = std::make_shared<std::vector<RenderLocalLightState>>(*Lights);
		Reprioritized->back().ShadowPriority = 20;
		Evict->Frame.Environment.LocalLights = Reprioritized;
		Evict->EnvironmentChanged = true;
		Draw(Renderer, Evict);
		const auto Changed = Renderer.GetMetrics();
		Require(Changed.ShadowMapPasses == Warm.ShadowMapPasses + 1,
			"one spotlight eviction rebuilt unrelated atlas layers");
		auto Reimport = Delta(4, 3, Evict->Frame);
		Reimport->TextureUpdates.push_back({Mask, 2, 0, 0, 1, 1,
			std::make_shared<const std::vector<std::uint8_t>>(
				std::initializer_list<std::uint8_t>{255, 255, 255, 0})});
		Draw(Renderer, Reimport);
		const auto Alpha = Renderer.GetMetrics();
		Require(Alpha.ShadowMapPasses == Changed.ShadowMapPasses + 8,
			"sampled alpha reimport failed to invalidate all eight overlapping spot maps");
		bool Rejected = false;
		auto Stale = Delta(5, 2, Reimport->Frame);
	try { Draw(Renderer, Stale); } catch (const std::invalid_argument &) {
		Rejected = true;
		EvidenceReceipt << "rejected," << CurrentCase << ',' << ++EvidenceSerial << ',' << Stale->Id
			<< ",,0,0,0,0," << Renderer.GetMetrics().ShadowMapPasses
			<< ',' << Renderer.GetMetrics().ShadowCasterDraws << ",stale-publication\n" << std::flush;
	}
		Require(Rejected && Renderer.GetMetrics().ShadowMapPasses == Alpha.ShadowMapPasses,
			"rejected publication changed submitted shadow passes");
		bool NeedsResync = false;
		try { Draw(Renderer, Delta(5, 4, Reimport->Frame)); }
		catch (const std::logic_error &Error) {
			NeedsResync = std::string_view(Error.what()).find("requires a full RenderPublication") != std::string_view::npos;
			if (!NeedsResync) throw;
		}
		Require(NeedsResync && Renderer.GetMetrics().FramesSubmitted == Alpha.FramesSubmitted,
			"runtime projection rejection did not enforce its full-resync recovery contract");
		auto Recovery = std::make_shared<RenderPublication>(*Initial);
		Recovery->Id = 6;
		Recovery->Frame = Reimport->Frame;
		for (auto &Texture : Recovery->TextureCreates) if (Texture.Texture == Mask) {
			Texture.Revision = Reimport->TextureUpdates.front().Revision;
			Texture.Pixels = Reimport->TextureUpdates.front().Pixels;
		}
		Draw(Renderer, Recovery);
		const auto Recovered = Renderer.GetMetrics();
		Require(Recovered.FramesSubmitted == Alpha.FramesSubmitted + 1 &&
			Recovered.ShadowMapPasses >= Alpha.ShadowMapPasses + 8 &&
			Recovered.ShadowMapPasses <= Alpha.ShadowMapPasses + 9,
			"full resync did not rebuild all spotlight depth after runtime rejection");
		Draw(Renderer, Delta(7, 6, Recovery->Frame));
		Require(Renderer.GetMetrics().ShadowMapPasses == Recovered.ShadowMapPasses,
			"recovered static spotlight layers did not return to cache reuse");
		std::cout << "[Render:ShadowGpu] passes cold=" << Cold.ShadowMapPasses
			<< " warm=" << Warm.ShadowMapPasses << " eviction=" << Changed.ShadowMapPasses
			<< " alpha=" << Alpha.ShadowMapPasses << '\n';
	}

	void CheckAtlasEvictionPixels() {
		CurrentCase = "atlas-eviction-pixels";
		EditorViewportRenderer Renderer(Size, Size);
		auto Initial = Scene(1, true, false, true);
		auto Lights = std::make_shared<std::vector<RenderLocalLightState>>();
		for (std::uint32_t Index = 0; Index < 9; ++Index) {
			auto Light = Initial->Frame.Environment.LocalLights->front();
			Light.Object = {400 + Index, 1};
			Light.ShadowPriority = Index < 8 ? 10 : 0;
			Light.Intensity = Index < 8 ? 0.5f : 8.0f;
			Light.Color = Index < 8 ? glm::vec3(1) : glm::vec3(1, 0, 0);
			Lights->push_back(Light);
		}
		Initial->Frame.Environment.LocalLights = Lights;
		const auto Denied = Capture(Renderer, Initial).RgbPixels;
		auto Evict = Delta(2, 1, Initial->Frame);
		auto Changed = std::make_shared<std::vector<RenderLocalLightState>>(*Lights);
		Changed->back().ShadowPriority = 20;
		Evict->Frame.Environment.LocalLights = Changed;
		Evict->EnvironmentChanged = true;
		const auto Allocated = Capture(Renderer, Evict).RgbPixels;
		Require(RedCenter(Denied) > RedCenter(Allocated) + 20,
			"spotlight eviction left stale packed atlas indices or shadowed a denied light");
		Require(Capture(Renderer, Delta(3, 2, Evict->Frame)).RgbPixels == Allocated,
			"stable spotlight atlas assignment changed exact warm pixels");
	}
}

int main(int ArgumentCount, char **Arguments) try {
	const SDLVideoReference Video;
	if (ArgumentCount > 1 && std::string_view(Arguments[1]) == "--resource-lifecycle") {
		if (ArgumentCount != 3) throw std::invalid_argument("--resource-lifecycle requires an evidence directory");
		EvidenceDirectory = Arguments[2];
		std::filesystem::create_directories(EvidenceDirectory);
		EvidenceReceipt.open(EvidenceDirectory / "shadow-receipt.csv", std::ios::trunc);
		if (!EvidenceReceipt) throw std::runtime_error("could not open shadow resource receipt");
		EvidenceReceipt << "kind,case,iteration,publication_id,image,width,height,center_red,rgb_fingerprint,shadow_passes,shadow_caster_draws,outcome\n";
		CheckShadowResourceOwners();
		RecordResult("passed", "logical-local-owner-resource-lifecycle");
		return 0;
	}
	PointCostMode = ArgumentCount > 1 && std::string_view(Arguments[1]) == "--point-cost";
	std::uint32_t PointCostCasters = 1;
	bool SolidDepthExperiment = false;
	bool OpaquePointCostMaterial = false;
	if (PointCostMode) {
		if (ArgumentCount < 3 || ArgumentCount > 6)
			throw std::invalid_argument("--point-cost requires an evidence directory and optional --casters=N, --material=opaque|masked, --solid-depth=on|off");
		bool SeenCasters = false;
		bool SeenSolidDepth = false;
		bool SeenMaterial = false;
		for (int Index = 3; Index < ArgumentCount; ++Index) {
			constexpr std::string_view Prefix = "--casters=";
			constexpr std::string_view SolidPrefix = "--solid-depth=";
			constexpr std::string_view MaterialPrefix = "--material=";
			const std::string_view Option(Arguments[Index]);
			if (Option.starts_with(Prefix) && !SeenCasters) {
				SeenCasters = true;
				const auto Digits = Option.substr(Prefix.size());
				const auto [End, Error] = std::from_chars(Digits.data(), Digits.data() + Digits.size(), PointCostCasters);
				if (Error != std::errc{} || End != Digits.data() + Digits.size() ||
					PointCostCasters < 1 || PointCostCasters > 1024)
					throw std::invalid_argument("--casters must be an integer in [1,1024]");
			} else if (Option.starts_with(SolidPrefix) && !SeenSolidDepth) {
				SeenSolidDepth = true;
				const auto Value = Option.substr(SolidPrefix.size());
				if (Value != "on" && Value != "off")
					throw std::invalid_argument("--solid-depth must be on or off");
				SolidDepthExperiment = Value == "on";
			} else if (Option.starts_with(MaterialPrefix) && !SeenMaterial) {
				SeenMaterial = true;
				const auto Value = Option.substr(MaterialPrefix.size());
				if (Value != "opaque" && Value != "masked")
					throw std::invalid_argument("--material must be opaque or masked");
				OpaquePointCostMaterial = Value == "opaque";
			} else throw std::invalid_argument("unknown or duplicate point cost option");
		}
	}
	EvidenceDirectory = PointCostMode ? std::filesystem::path(Arguments[2]) :
		ArgumentCount > 1 ? std::filesystem::path(Arguments[1]) :
		std::filesystem::path("renderer-shadow-evidence");
	std::filesystem::create_directories(EvidenceDirectory);
	EvidenceReceipt.open(EvidenceDirectory / "shadow-receipt.csv", std::ios::trunc);
	if (!EvidenceReceipt) throw std::runtime_error("could not open shadow evidence receipt");
	EvidenceReceipt << "kind,case,iteration,publication_id,image,width,height,center_red,rgb_fingerprint,shadow_passes,shadow_caster_draws,outcome\n" << std::flush;
	CheckSolidDepthPixelParity();
	CheckIndexedShadowDiscovery();
	if (PointCostMode) {
		CurrentCase = "point-cost";
		CheckPointCostGate(EvidenceDirectory, PointCostCasters, SolidDepthExperiment, OpaquePointCostMaterial);
		std::ofstream(EvidenceDirectory / "point-shadow-cost-status.txt", std::ios::trunc)
			<< "passed\n";
		std::cout << "[Render:ShadowGpu] Point-equivalent cost receipt passed\n";
		return 0;
	}
	CheckDirectionalPixels();
	for (const std::uint32_t Resolution : {512u, 1024u, 2048u})
		CheckOutdoorResolutionCase(Resolution);
	CheckSunZenithPixels();
	CheckMaskAndDeformable();
	CheckCascadePasses();
	CheckSpotPixels();
	CheckSpotCasterMaterialCache();
	CheckCachedSkinPoseReceipts();
	CheckLegacyStaticCompatibility();
	CheckShadowResourceOwners();
	CheckEmptyDirectionalCoverage();
	CheckCanceledShadowCandidate();
	CheckIncomingDynamicCasters();
	CheckAtlasPasses();
	CheckAtlasEvictionPixels();
	RecordResult("passed", "");
	std::cout << "[Render:ShadowGpu] Cascades, spots and temporal pixels passed\n";
	return 0;
} catch (const std::exception &Error) {
	if (PointCostMode && !EvidenceDirectory.empty()) {
		std::ofstream(EvidenceDirectory / "point-shadow-cost-status.txt", std::ios::trunc)
			<< "failed: " << Error.what() << '\n';
	}
	if (EvidenceReceipt) RecordResult("failed", Error.what());
	std::cerr << "[Render:ShadowGpu] " << Error.what() << '\n';
	return 1;
}
