#include "render/sdl/SDLSpotShadowAtlas.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
	void Require(bool Condition, const char *Message) {
		if (!Condition) throw std::runtime_error(Message);
	}

	void CheckCasterMaterialInvalidation() {
		using namespace gargantuan;
		const ObjectId Caster{100, 1}, Noncaster{101, 1};
		const RenderMeshIdentity Mesh{100, 1};
		const RenderTextureIdentity Mask{100, 1};
		for (const bool PrimitiveRanges : {false, true}) {
			RenderPublication Scene{.Id = 1, .FullResync = true,
				.Frame = {.ViewportWidth = 1280, .ViewportHeight = 720}};
			Scene.Frame.Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(70.0f), 16.0f / 9.0f, .1f, 100.0f);
			Scene.Frame.Camera.ViewProjectionMatrix = Scene.Frame.Camera.ProjectionMatrix;
			RenderLocalLightState Light;
			Light.Object = {1, 1}; Light.Kind = RenderLocalLightKind::Spot; Light.ShadowEnabled = true;
			Scene.Frame.Environment.LocalLights = std::make_shared<const std::vector<RenderLocalLightState>>(1, Light);
			Scene.MeshCreates.push_back({Mesh, 1, 1,
				std::make_shared<const std::vector<RenderVertex>>(
					std::initializer_list<RenderVertex>{{{-.5f, -.5f, 0}}, {{.5f, -.5f, 0}}, {{0, .5f, 0}}}),
				std::make_shared<const std::vector<std::uint32_t>>(
					std::initializer_list<std::uint32_t>{0, 1, 2, 0, 1, 2, 0, 1, 2, 0, 1, 2}),
				{{-.5f, -.5f, 0}, {.5f, .5f, 0}}});
			Scene.TextureCreates.push_back({Mask, 1, 1, 1, RenderTextureFormat::Rgba8Unorm,
				std::make_shared<const std::vector<std::uint8_t>>(4, 255)});
			RenderObjectCreate Object;
			Object.Item.Object = Caster; Object.Item.ModelMatrix[3].z = -4; Object.Item.InverseModelMatrix[3].z = 4;
			Object.Mesh = Mesh; Object.Material.OpacityMode = RenderOpacityMode::Masked;
			Object.Material.BaseColorTexture = Mask;
			if (PrimitiveRanges) {
				auto Solid = Object.Material; Solid.OpacityMode = RenderOpacityMode::Opaque;
				auto Blend = Object.Material; Blend.OpacityMode = RenderOpacityMode::Transparent;
				Object.Primitives = std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(
					std::initializer_list<RenderPrimitiveMaterialState>{{0, 3, Solid}, {6, 3, Object.Material}, {9, 3, Blend}});
			}
			Scene.Creates.push_back(Object);
			auto Hidden = Object; Hidden.Item.Object = Noncaster; Hidden.Item.CastShadow = false;
			Scene.Creates.push_back(Hidden);
			RenderProjection Projection;
			(void)Projection.Apply(Scene);
			SDLSpotShadowAtlas Atlas;
			const auto CheckUpdate = [&](const RenderObjectUpdate &Update, bool ExpectedReuse, const char *Message) {
				Atlas.Invalidate(); Atlas.Prepare(Scene.Frame, nullptr);
				Require(Atlas.GetAssignments().size() == 1, "caster-material fixture must admit one spotlight");
				const auto Layer = Atlas.GetAssignments().front().Layer;
				Atlas.BeginRecording(Layer); Atlas.DependOnMesh(Layer, Mesh); Atlas.DependOnMask(Layer, Mask);
				Atlas.FinishRecording(Layer, true, true);
				Require(Atlas.OnFrameSubmitted() == 1, "caster-material fixture must warm its submitted map");
				RenderPublication Delta{.Id = 2, .BaseId = 1, .Frame = Scene.Frame};
				Delta.Updates.push_back(Update);
				Atlas.ApplyPublication(Projection, Delta); Atlas.Prepare(Delta.Frame, nullptr);
				Require(Atlas.GetAssignments().size() == 1 &&
					!Atlas.GetAssignments().front().Dirty == ExpectedReuse, Message);
			};
			const auto UpdateObject = [&] {
				return RenderObjectUpdate{Caster, RenderUpdateDomain::Material, Object.Item, Object.Mesh,
					Object.Material, Object.Visible, Object.Primitives};
			};
			const auto EditMaterials = [&](RenderObjectUpdate &Update, auto Edit) {
				if (!Update.Primitives) { Edit(Update.Material); return; }
				auto Ranges = std::make_shared<std::vector<RenderPrimitiveMaterialState>>(*Update.Primitives);
				for (auto &Range : *Ranges) Edit(Range.Material);
				Update.Primitives = std::move(Ranges);
			};
			auto Update = UpdateObject();
			EditMaterials(Update, [](auto &Material) {
				Material.BaseColorFactor.r = .25f; Material.Roughness = .1f;
				Material.Metallic = .8f; Material.EmissiveFactor = {.5f, .25f, .1f};
			});
			CheckUpdate(Update, true, "caster RGB, roughness, metal and emission preserve spotlight depth");
			Update = UpdateObject();
			EditMaterials(Update, [](auto &Material) { Material.BaseColorFactor.a = .75f; });
			CheckUpdate(Update, false, "masked caster alpha invalidates spotlight depth");
			Update = UpdateObject();
			EditMaterials(Update, [](auto &Material) { Material.AlphaCutoff = .25f; });
			CheckUpdate(Update, false, "masked caster cutoff invalidates spotlight depth");
			Update = UpdateObject();
			EditMaterials(Update, [](auto &Material) { Material.TextureSamplers[0].WrapU = RenderTextureWrap::ClampToEdge; });
			CheckUpdate(Update, false, "masked caster sampler invalidates spotlight depth");
			Update = UpdateObject();
			EditMaterials(Update, [](auto &Material) { Material.BaseColorTexture = RenderTextureIdentity{101, 1}; });
			CheckUpdate(Update, false, "masked caster texture binding invalidates spotlight depth");
			Update = UpdateObject();
			EditMaterials(Update, [](auto &Material) { Material.DoubleSided = !Material.DoubleSided; });
			CheckUpdate(Update, false, "caster sidedness invalidates spotlight depth");
			Update = UpdateObject(); Update.Item.ModelMatrix[3].x += .1f;
			CheckUpdate(Update, false, "caster movement invalidates spotlight depth");
			Update = UpdateObject(); Update.Visible = false;
			CheckUpdate(Update, false, "caster visibility invalidates spotlight depth");
			Update = UpdateObject(); Update.Item.CastShadow = false;
			CheckUpdate(Update, false, "caster participation invalidates spotlight depth");
			Update = UpdateObject(); Update.Mesh = RenderMeshIdentity{101, 1};
			CheckUpdate(Update, false, "caster mesh binding invalidates spotlight depth");
			Update = UpdateObject(); Update.Item.Geometry = RenderGeometry::Ball;
			CheckUpdate(Update, false, "caster primitive geometry invalidates spotlight depth");
			Update = UpdateObject(); Update.Object = Noncaster; Update.Item = Hidden.Item;
			Update.Item.ModelMatrix[3].x += .1f;
			CheckUpdate(Update, true, "noncaster changes preserve spotlight depth");
			if (PrimitiveRanges) {
				Update = UpdateObject();
				auto Ranges = std::make_shared<std::vector<RenderPrimitiveMaterialState>>(*Object.Primitives);
				Ranges->at(0).Material.OpacityMode = RenderOpacityMode::Transparent;
				Ranges->at(2).Material.BaseColorFactor.a = .2f;
				Update.Primitives = Ranges;
				CheckUpdate(Update, true, "transparent and opaque ranges retain the same solid-shadow coverage policy");
				Ranges = std::make_shared<std::vector<RenderPrimitiveMaterialState>>(*Object.Primitives);
				Ranges->at(1).FirstIndex = 3; Update.Primitives = Ranges;
				CheckUpdate(Update, false, "caster primitive range offset invalidates spotlight depth");
				Ranges = std::make_shared<std::vector<RenderPrimitiveMaterialState>>(*Object.Primitives);
				Ranges->at(0).IndexCount = 6; Update.Primitives = Ranges;
				CheckUpdate(Update, false, "caster primitive range count invalidates spotlight depth");
			}

			// A page can enter the light without any ordinary object or mesh removal.
			auto GridMesh = Scene.MeshCreates.front();
			GridMesh.Mesh = {110, 1, RenderMeshDomain::BlockGrid};
			auto Page = Object;
			Page.Item.Object = {110, 1};
			Page.Mesh = GridMesh.Mesh;
			Atlas.Invalidate();
			Atlas.Prepare(Scene.Frame, nullptr);
			Require(Atlas.GetAssignments().size() == 1, "grid spotlight must be admitted");
			const auto Layer = Atlas.GetAssignments().front().Layer;
			Atlas.BeginRecording(Layer);
			Atlas.FinishRecording(Layer, true, true);
			Require(Atlas.OnFrameSubmitted() == 1, "grid spotlight is warm");
			RenderPublication Grid{.Id = 2, .BaseId = 1, .Frame = Scene.Frame};
			Grid.MeshCreates.push_back(GridMesh);
			Grid.BlockGridDraws = std::make_shared<const std::vector<RenderObjectCreate>>(1, Page);
			Atlas.ApplyPublication(Projection, Grid);
			(void)Projection.Apply(Grid);
			Atlas.Prepare(Grid.Frame, nullptr);
			Require(
				Atlas.GetAssignments().size() == 1 && Atlas.GetAssignments().front().Dirty,
				"a new grid caster invalidates existing spotlight depth"
			);
		}
	}
}

int main() try {
	using namespace gargantuan;
	CheckCasterMaterialInvalidation();
	RenderFrameState Frame;
	Frame.ViewportWidth = 1280;
	Frame.ViewportHeight = 720;
	Frame.Camera.ViewMatrix = glm::lookAt(glm::vec3(0), glm::vec3(0, 0, -1), glm::vec3(0, 1, 0));
	Frame.Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(70.0f), 16.0f / 9.0f, 0.1f, 100.0f);
	Frame.Camera.ViewProjectionMatrix = Frame.Camera.ProjectionMatrix * Frame.Camera.ViewMatrix;
	auto Lights = std::make_shared<std::vector<RenderLocalLightState>>();
	for (std::uint32_t Index = 1; Index <= 12; ++Index) {
		RenderLocalLightState Light;
		Light.Object = {Index, 1};
		Light.Kind = RenderLocalLightKind::Spot;
		Light.Position = {0, 0, -4};
		Light.Direction = {0, 0, -1};
		Light.Intensity = static_cast<float>(Index);
		Light.ShadowEnabled = true;
		Light.ShadowPriority = Index == 1 ? 10 : 0;
		Lights->push_back(Light);
	}
	Frame.Environment.LocalLights = Lights;
	SDLSpotShadowAtlas Atlas;
	Atlas.Prepare(Frame, nullptr);
	Require(Atlas.GetAssignments().size() == MaximumShadowedSpotlights && Atlas.GetDroppedCount() == 4,
		"the spotlight budget selects exactly eight visible winners");
	Require(Atlas.GetAssignments()[0].Light == ObjectId{1, 1},
		"priority precedes contribution score");
	const auto OriginMatrix = Atlas.GetAssignments()[0].Matrix;
	for (const auto &Entry : Atlas.GetAssignments()) {
		Require(Entry.Dirty && !Entry.Sampleable && Entry.Layer < MaximumShadowedSpotlights,
			"first admission requires a bounded layer render");
		Atlas.BeginRecording(Entry.Layer);
		if (Entry.Light == ObjectId{1, 1}) Atlas.RecordPose(Entry.Layer, {100, 1}, 5);
		Atlas.FinishRecording(Entry.Layer, true, Entry.Light == ObjectId{1, 1});
	}
	for (const auto &Entry : Atlas.GetAssignments())
		Require(Entry.Sampleable, "a complete first-frame map is sampleable after its depth pass");
	Require(Atlas.OnFrameSubmitted() == 8, "all eight submitted maps commit");
	Atlas.Prepare(Frame, nullptr);
	for (const auto &Entry : Atlas.GetAssignments())
		Require(!Entry.Dirty && Entry.Sampleable, "unchanged lights reuse their depth layers");
	const auto RetainedLayer = Atlas.GetAssignments()[0].Layer;
	SDLShadowPoseRevisions CachedPoses;
	Atlas.MergeCommittedPoses(RetainedLayer, CachedPoses);
	Require(CachedPoses.size() == 1 && CachedPoses.at(ObjectId{100, 1}) == 5,
		"warm spotlight restores the exact submitted GPU skin pose revision");
	auto ChangedLights = std::make_shared<std::vector<RenderLocalLightState>>(*Lights);
	(*ChangedLights)[0].Intensity = 1.5f;
	(*ChangedLights)[0].Color = {0.8f, 0.7f, 0.6f};
	Frame.Environment.LocalLights = ChangedLights;
	Atlas.Prepare(Frame, nullptr);
	Require(Atlas.GetAssignments()[0].Layer == RetainedLayer &&
		!Atlas.GetAssignments()[0].Dirty, "color and intensity edits preserve a static spotlight map");
	auto DirectedLights = std::make_shared<std::vector<RenderLocalLightState>>(*ChangedLights);
	(*DirectedLights)[0].Direction = glm::normalize(glm::vec3(0.2f, 0.0f, -1.0f));
	Frame.Environment.LocalLights = DirectedLights;
	Atlas.Prepare(Frame, nullptr);
	Require(Atlas.GetAssignments()[0].Dirty, "light direction invalidates its own map");
	CachedPoses.clear();
	Atlas.MergeCommittedPoses(RetainedLayer, CachedPoses);
	Require(CachedPoses.empty(), "invalid spotlight depth cannot restore stale poses");
	Require(Atlas.OnFrameSubmitted() == 0, "unsubmitted depth never commits");
	Atlas.Invalidate();
	Atlas.Prepare(Frame, nullptr);
	for (const auto &Entry : Atlas.GetAssignments())
		Require(Entry.Dirty, "device recreation invalidates every selected map");
	const auto CanceledLayer = Atlas.GetAssignments().front().Layer;
	Atlas.BeginRecording(CanceledLayer);
	Atlas.RecordPose(CanceledLayer, {100, 1}, 7);
	Atlas.FinishRecording(CanceledLayer, true, true);
	const auto IncompleteCanceledLayer = Atlas.GetAssignments()[1].Layer;
	Atlas.BeginRecording(IncompleteCanceledLayer);
	Atlas.RecordPose(IncompleteCanceledLayer, {101, 1}, 7);
	Atlas.FinishRecording(IncompleteCanceledLayer, false, true);
	Atlas.ApplyPublication(RenderProjection{}, RenderPublication{});
	Atlas.Invalidate(); // A later render pass canceled this command buffer.
	Require(Atlas.OnFrameSubmitted() == 0,
		"a successful empty frame cannot commit any partially canceled spotlight candidate");
	CachedPoses.clear();
	Atlas.MergeCommittedPoses(CanceledLayer, CachedPoses);
	Atlas.MergeCommittedPoses(IncompleteCanceledLayer, CachedPoses);
	Require(CachedPoses.empty(), "canceled spotlight depth cannot restore a skin receipt");
	Atlas.Prepare(Frame, nullptr);
	Require(Atlas.GetAssignments().front().Dirty,
		"resumed spotlight must rebuild after a canceled recording");
	const auto IncompleteLayer = Atlas.GetAssignments().front().Layer;
	Atlas.BeginRecording(IncompleteLayer);
	Atlas.FinishRecording(IncompleteLayer, false, true);
	Require(!Atlas.GetAssignments().front().Sampleable && Atlas.OnFrameSubmitted() == 0,
		"missing caster residency cannot publish a sampleable atlas layer");
	auto PointLights = std::make_shared<std::vector<RenderLocalLightState>>(*DirectedLights);
	(*PointLights)[0].Kind = RenderLocalLightKind::Point;
	Frame.Environment.LocalLights = PointLights;
	Atlas.Prepare(Frame, nullptr);
	for (const auto &Entry : Atlas.GetAssignments())
		Require(Entry.Light != ObjectId{1, 1}, "point lights cannot acquire spot atlas layers");
	auto DistantLights = std::make_shared<std::vector<RenderLocalLightState>>(*Lights);
	const glm::vec3 Offset(900000.0f, 2000.0f, -900000.0f);
	for (auto &Light : *DistantLights) Light.Position += Offset;
	Frame.Camera.Position = Offset;
	Frame.Camera.ViewMatrix = glm::lookAt(Offset, Offset + glm::vec3(0, 0, -1), glm::vec3(0, 1, 0));
	Frame.Camera.ViewProjectionMatrix = Frame.Camera.ProjectionMatrix * Frame.Camera.ViewMatrix;
	Frame.Environment.LocalLights = DistantLights;
	SDLSpotShadowAtlas DistantAtlas;
	DistantAtlas.Prepare(Frame, nullptr);
	Require(DistantAtlas.GetAssignments().size() == 8 &&
		DistantAtlas.GetAssignments()[0].Matrix == OriginMatrix &&
		DistantAtlas.GetAssignments()[0].Origin == (*DistantLights)[0].Position,
		"spot projection remains origin-relative at large coordinates");
	// Projection accepts every positive outer cosine through one. Direct
	// publications wider than the atlas quality limit must be entirely
	// unshadowed, while supported cones stay finite and depth ordered.
	for (const float Range : {0.101f, 6.0f, 1024.0f}) {
		for (const float Outer : {0.000001f, 0.01f, 0.8f, 0.9999f, 1.0f}) {
			for (const glm::vec3 Direction : {glm::vec3(0, 1, 0),
				glm::vec3(std::sqrt(1.0f - 0.9899f * 0.9899f), 0.9899f, 0),
				glm::vec3(std::sqrt(1.0f - 0.9901f * 0.9901f), 0.9901f, 0),
				glm::vec3(0, -1, 0), glm::vec3(0, 0, -1)}) {
				RenderLocalLightState Extreme = (*Lights)[0];
				Extreme.Range = Range;
				Extreme.Direction = Direction;
				Extreme.OuterConeCosine = Outer;
				Extreme.InnerConeCosine = 1.0f;
				Frame.Environment.LocalLights =
					std::make_shared<const std::vector<RenderLocalLightState>>(
						std::initializer_list<RenderLocalLightState>{Extreme});
				Frame.Camera.Position = {0, 0, 0};
				Frame.Camera.ViewMatrix = glm::lookAt(glm::vec3(0), glm::vec3(0, 0, -1),
					glm::vec3(0, 1, 0));
				Frame.Camera.ViewProjectionMatrix = Frame.Camera.ProjectionMatrix * Frame.Camera.ViewMatrix;
				SDLSpotShadowAtlas ExtremeAtlas;
				ExtremeAtlas.Prepare(Frame, nullptr);
				if (Outer < 0.01f) {
					Require(ExtremeAtlas.GetAssignments().empty(),
						"unsupported wide spotlight admitted a partially covered shadow layer");
					continue;
				}
				Require(ExtremeAtlas.GetAssignments().size() == 1,
					"supported spotlight cone and range lost atlas eligibility");
				const auto &Matrix = ExtremeAtlas.GetAssignments().front().Matrix;
				for (int Column = 0; Column < 4; ++Column)
					for (int Row = 0; Row < 4; ++Row)
						Require(std::isfinite(Matrix[Column][Row]),
							"legal spotlight cone made a nonfinite depth matrix");
				const auto Near = Matrix * glm::vec4(Direction * (Range * 0.01f), 1.0f);
				const auto Far = Matrix * glm::vec4(Direction * Range, 1.0f);
				Require(Near.w > 0.0f && Far.w > 0.0f &&
					Near.z / Near.w < Far.z / Far.w,
					"legal spotlight cone reversed forward depth ordering");
			}
		}
	}
	const auto LightPlaneX = [&Frame, &Lights](glm::vec3 Direction) {
		RenderLocalLightState Light = (*Lights)[0];
		Light.Direction = glm::normalize(Direction);
		Frame.Environment.LocalLights = std::make_shared<const std::vector<RenderLocalLightState>>(
			std::initializer_list<RenderLocalLightState>{Light});
		SDLSpotShadowAtlas PoleAtlas;
		PoleAtlas.Prepare(Frame, nullptr);
		Require(PoleAtlas.GetAssignments().size() == 1,
			"spotlight pole continuity fixture lost its atlas layer");
		const auto &Matrix = PoleAtlas.GetAssignments().front().Matrix;
		return glm::normalize(glm::vec3(Matrix[0][0], Matrix[1][0], Matrix[2][0]));
	};
	const auto BeforeSwitch = LightPlaneX({std::sqrt(1.0f - 0.9899f * 0.9899f), 0.9899f, 0});
	const auto AfterSwitch = LightPlaneX({std::sqrt(1.0f - 0.9901f * 0.9901f), 0.9901f, 0});
	Require(glm::dot(BeforeSwitch, AfterSwitch) > 0.999f,
		"spotlight light plane jumped while crossing the old up-axis threshold");
	const auto BeforePole = LightPlaneX({0.000001f, 1, 0});
	const auto AfterPole = LightPlaneX({-0.000001f, 1, 0});
	Require(glm::dot(BeforePole, AfterPole) > 0.999f,
		"spotlight light plane jumped at the positive Y pole");
	const auto BeforeNegativePole = LightPlaneX({0.000001f, -1, 0});
	const auto AfterNegativePole = LightPlaneX({-0.000001f, -1, 0});
	Require(glm::dot(BeforeNegativePole, AfterNegativePole) > 0.999f,
		"spotlight light plane jumped at the negative Y pole");
	// Internal direct-frame adversary: this light lies beyond the neutral
	// MaximumLocalLightCoordinate (1e6). Its VP is recomputed canonically on
	// this compiler. This checks conservative adapter behavior.
	RenderFrameState LargeFrame;
	LargeFrame.Camera.Position = {8970941.0f, 8221246.5f, 9602025.0f};
	LargeFrame.Camera.ProjectionMatrix = glm::mat4(
		glm::vec4(0.8033333f, 0, 0, 0), glm::vec4(0, 1.428148f, 0, 0),
		glm::vec4(0, 0, -1.001001f, -1), glm::vec4(0, 0, -0.1001001f, 0));
	LargeFrame.Camera.ViewMatrix = glm::mat4(
		glm::vec4(-0.72518361f, -0.56743336f, 0.39003608f, 0),
		glm::vec4(0, 0.56645548f, 0.82409233f, 0),
		glm::vec4(-0.68855554f, 0.59761822f, -0.41078421f, 0),
		glm::vec4(13117107.0f, -5304904.0f, -6329696.5f, 1));
	LargeFrame.Camera.ViewProjectionMatrix = LargeFrame.Camera.ProjectionMatrix *
		LargeFrame.Camera.ViewMatrix;
	RenderLocalLightState EdgeLight = (*Lights)[0];
	EdgeLight.Position = {8970932.0f, 8221241.0f, 9602022.0f};
	EdgeLight.Range = 0.101f;
	Require(glm::any(glm::greaterThan(glm::abs(EdgeLight.Position),
		glm::vec3(MaximumLocalLightCoordinate))),
		"direct-frame adversary unexpectedly became an in-range fixture");
	LargeFrame.Environment.LocalLights = std::make_shared<const std::vector<RenderLocalLightState>>(
		std::initializer_list<RenderLocalLightState>{EdgeLight});
	const glm::vec4 Staged = LargeFrame.Camera.ProjectionMatrix *
		(LargeFrame.Camera.ViewMatrix * glm::vec4(EdgeLight.Position, 1.0f));
	Require(Staged.w > 0.0f && Staged.w - Staged.x > 0.0f,
		"out-of-range direct-frame center left the right clip half-space");
	SDLSpotShadowAtlas EdgeAtlas;
	EdgeAtlas.Prepare(LargeFrame, nullptr);
	Require(EdgeAtlas.GetAssignments().size() == 1,
		"out-of-range direct-frame spotlight lost conservative atlas admission");
	std::cout << "[Render:SpotShadowAtlas] Budget, stable assignment and lifetime passed\n";
	return 0;
} catch (const std::exception &Error) {
	std::cerr << "[Render:SpotShadowAtlas] " << Error.what() << '\n';
	return 1;
}
