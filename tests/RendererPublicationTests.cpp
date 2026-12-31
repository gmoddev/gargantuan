// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/PointLight.hpp"
#include "gargantuan/classes/Sky.hpp"
#include "gargantuan/classes/SpotLight.hpp"
#include "gargantuan/classes/ReflectionProbe.hpp"
#include "gargantuan/environment/EnvironmentSemantics.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/SourceMount.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/render/RenderProjection.hpp"
#include "gargantuan/services/AssetService.hpp"
#include "gargantuan/services/Lighting.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "terrain/RenderStage.hpp"
#include "terrain/VisualMemoryPolicy.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"
#include "render/CameraContribution.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <sstream>
#include <string_view>
#include <type_traits>
#include <glm/ext/matrix_clip_space.hpp>

namespace {
	int Failures = 0;

	void Check(bool Condition, const char *Message) {
		if (Condition) return;
		std::cerr << "[Render:PublicationTest] FAIL: " << Message << '\n';
		++Failures;
	}

	template <typename Exception, typename Callback> void CheckThrows(Callback Test, const char *Message) {
		try { Test(); }
		catch (const Exception &) { return; }
		catch (...) {}
		Check(false, Message);
	}

	gargantuan::RenderFrameState MakeFrame() {
		return {.ViewportWidth = 640, .ViewportHeight = 360, .DpiScale = 1.5f};
	}

	gargantuan::RenderItem MakeItem(gargantuan::ObjectId Object, float X = 0.0f) {
		auto Item = gargantuan::RenderItem{.Object = Object};
		Item.ModelMatrix[3].x = X;
		Item.InverseModelMatrix[3].x = -X;
		return Item;
	}

	void TestSavedTerrainVisualPreparation() {
		using namespace gargantuan;
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		RenderPublisher Publisher;
		RenderProjection Projection;
		const auto Verify = [&](bool Bounded, double Distance) {
			Publisher.RequestFullResync();
			for (const bool Full : {true, false}) {
				const auto Publication = Publisher.Publish(*World, RenderCameraInput{}, 64, 64);
				Check(Publication->FullResync == Full, "saved preparation intent covers full and incremental publication paths");
				Check(Publication->Frame.BoundedVisualPreparation == Bounded &&
					Publication->Frame.VisualDistanceLimit == Distance,
					"saved preparation intent preserves strict bool and explicit policy precedence without implicit distance culling");
				(void)Projection.Apply(*Publication);
				Check(Projection.GetFrame().BoundedVisualPreparation == Bounded &&
					Projection.GetFrame().VisualDistanceLimit == Distance,
					"saved preparation intent reaches the renderer projection");
			}
			Check(!World->IsTerrainCollisionReady(), "Edit publication does not initialize TerrainRuntime");
		};
		Verify(false, 0);
		for (const auto &Value : {WireValue{false}, WireValue{std::string("true")}, WireValue{1.0}, WireValue{true}, WireValue{false}}) {
			Check(World->ApplyAttributeMutation("TerrainMaterialBlending", Value) == MutationStatus::Success,
				"set saved preparation fixture attribute");
			const auto Enabled = std::get_if<bool>(&Value);
			Verify(Enabled && *Enabled, 0);
			Check(!World->GetVisualPolicy(), "Edit preparation does not install a runtime visual policy");
		}
		Check(World->ApplyAttributeMutation("TerrainMaterialBlending", WireValue{true}) == MutationStatus::Success,
			"set saved intent before explicit policy override");
		MutationGateway Gateway;
		WorldVisualPolicy Policy;
		for (const bool Enabled : {false, true, false}) {
			Policy.Enabled = Enabled;
			Policy.MaximumDistance = 384;
			const auto Configured = Gateway.Apply(ConfigureWorldVisualsCommand{
				World->GetObjectId(), World->GetReplicationScopeId(), Policy}, ScriptSecurityContext::ServerRuntime());
			Check(Configured.Succeeded(), "configure explicit preparation policy through normal mutation admission");
			Verify(Enabled, Enabled ? Policy.MaximumDistance : 0);
		}
		Game->Destroy();
	}

	void TestCameraTransparencyContribution() {
		using namespace gargantuan;
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto PartValue = std::make_shared<Part>();
		PartValue->SetAnchored(true); PartValue->SetCastShadow(true); PartValue->SetParent(World);
		RenderPublisher Publisher; RenderProjection Projection;
		const auto Camera = MakeLookAtRenderCameraInput({0, 0, 8}, {0, 0, 0}, {0, 1, 0});
		for (const float Transparency : {0.0f, 1.0f, .5f, 0.0f, 1.0f}) {
			PartValue->SetTransparency(Transparency);
			const auto Publication = Publisher.Publish(*World, Camera, 64, 64);
			(void)Projection.Apply(*Publication);
			Check(Projection.GetLastPublicationId() == Publication->Id, "transparency transition projects normally");
			const auto &Object = Projection.GetObjects().at(PartValue->GetObjectId());
			Check(Object.Visible && Object.Item.CastShadow, "camera exclusion retains projected visibility and independent shadows");
			Check(HasCameraContribution(Object.Item) == (Transparency < 1), "camera contribution follows current Part transparency");
			Check(PartValue->GetParent() == World && PartValue->GetCanCollide(), "camera exclusion does not detach or disable collision");
		}
		RenderMaterialState Material; Material.BaseColorFactor.a = 0;
		Material.OpacityMode = RenderOpacityMode::Transparent;
		Check(!HasCameraContribution(Material), "zero-factor transparent primitive contributes no camera fragments");
		Material.OpacityMode = RenderOpacityMode::Masked; Material.AlphaCutoff = 0;
		Check(HasCameraContribution(Material), "masked cutoff-zero semantics are independent of parent Part transparency");
		Material.OpacityMode = RenderOpacityMode::Opaque;
		Check(HasCameraContribution(Material), "opaque material alpha semantics are retained");
		Game->Destroy();
	}

	void TestCameraDepthConvention() {
		using namespace gargantuan;
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		RenderPublisher Publisher;
		RenderExtractor Extractor;
		for (const float Near : {.1f, 1.0f}) for (const float Far : {5000.0f, 100000.0f}) {
			auto Input = MakeLookAtRenderCameraInput({0, 0, 0}, {0, 0, -1}, {0, 1, 0}, 60);
			Input.NearPlane = Near;
			Input.FarPlane = Far;
			const auto Published = Publisher.Publish(*World, Input, 800, 600);
			const auto Extracted = Extractor.Extract(*World, Input, 800, 600);
			for (const auto &Camera : {Published->Frame.Camera, Extracted->Camera}) {
				auto Depth = [&](float Distance) {
					const auto Clip = Camera.ProjectionMatrix * glm::vec4(0, 0, -Distance, 1);
					return Clip.z / Clip.w;
				};
				Check(std::abs(Depth(Near)) < 1e-6f, "declared near plane maps to zero depth");
				Check(std::abs(Depth(Far) - 1) < 1e-6f, "declared far plane maps to one depth");
				Check(Depth(Near * .5f) < 0 && Depth(Far * 2) > 1, "outside geometry is clipped at declared planes");
				Check(Depth(Near * 1.5f) > 0 && Depth(Near * 1.5f) < 1, "near geometry remains inside SDL clip range");
				Check(Depth(Near * 2) < Depth(Far * .5f), "conventional depth increases with distance");
			}
			Check(Published->Frame.Camera.ProjectionMatrix == Extracted->Camera.ProjectionMatrix,
				"incremental and full camera producers have identical explicit depth convention");
		}
		Game->Destroy();
	}

	void TestSceneEnvelopeLifecycle() {
		using namespace gargantuan;
		RenderProjection Projection;
		RenderPublication Initial{.Id = 1, .FullResync = true, .Frame = MakeFrame(),
			.Creates = {{MakeItem({1, 1}, -10.0f)}, {MakeItem({2, 1}, 10.0f)}}};
		(void)Projection.Apply(Initial);
		Check(!Projection.GetSceneEnvelope().Envelope, "scene envelope waits for quiet publications");
		RenderPublication Quiet{.Id = 2, .BaseId = 1, .Frame = MakeFrame()};
		(void)Projection.Apply(Quiet);
		Check(!Projection.GetSceneEnvelope().Envelope, "one quiet publication does not trigger a build");
		Quiet.Id = 3; Quiet.BaseId = 2;
		(void)Projection.Apply(Quiet);
		const auto Built = Projection.GetSceneEnvelope();
		Check(Built.Rebuilt && Built.Envelope && Built.Envelope->VisibleObjects == 2,
			"static scene builds one complete envelope");
		Check(Built.Envelope && Built.Envelope->Minimum.x < -10.5 && Built.Envelope->Maximum.x > 10.5,
			"envelope covers transformed primitive corners");
		Check(!Projection.GetSceneEnvelope().Rebuilt, "unchanged camera reuses the envelope");
		RenderPublication Dynamic{.Id = 4, .BaseId = 3, .Frame = MakeFrame(),
			.Updates = {{{1, 1}, RenderUpdateDomain::Transform, MakeItem({1, 1}, 100.0f)}}};
		(void)Projection.Apply(Dynamic);
		Check(!Projection.GetSceneEnvelope().Envelope, "transform update invalidates the envelope without rebuilding");
		Quiet.Id = 5; Quiet.BaseId = 4; (void)Projection.Apply(Quiet);
		Quiet.Id = 6; Quiet.BaseId = 5; (void)Projection.Apply(Quiet);
		const auto Moved = Projection.GetSceneEnvelope();
		Check(Moved.Envelope && Moved.Envelope->Maximum.x > 100.5,
			"rebuild contains the latest object transform");
		RenderPublication Hidden{.Id = 7, .BaseId = 6, .Frame = MakeFrame(),
			.Updates = {{{1, 1}, RenderUpdateDomain::Visibility, MakeItem({1, 1}, 100.0f),
				{}, {}, false}}};
		(void)Projection.Apply(Hidden);
		Check(!Projection.GetSceneEnvelope().Envelope, "visibility update invalidates the envelope");
		Quiet.Id = 8; Quiet.BaseId = 7; (void)Projection.Apply(Quiet);
		Quiet.Id = 9; Quiet.BaseId = 8; (void)Projection.Apply(Quiet);
		const auto Visible = Projection.GetSceneEnvelope();
		Check(Visible.Envelope && Visible.Envelope->VisibleObjects == 1 && Visible.Envelope->Maximum.x < 11.0,
			"hidden objects are absent from the envelope and cull count");
		RenderPublication Removed{.Id = 10, .BaseId = 9, .Frame = MakeFrame(), .Removes = {{{1, 1}}}};
		(void)Projection.Apply(Removed);
		Check(!Projection.GetSceneEnvelope().Envelope, "removal invalidates the envelope");
		Projection.Clear();
		Check(!Projection.GetSceneEnvelope().Envelope, "restart clears the cached envelope");
	}

	void TestProjectionOrderingAndIdentity() {
		using namespace gargantuan;
		RenderProjection Projection;
		RenderPublication Initial{
			.Id = 1, .FullResync = true, .Frame = MakeFrame(),
			.Creates = {{MakeItem({10, 1})}, {MakeItem({11, 1})}},
		};
		auto Changes = Projection.Apply(Initial);
		Check(Changes.Created == 2 && Projection.GetSize() == 2, "full resync creates a deterministic projection");

		RenderPublication Delta{
			.Id = 2, .BaseId = 1, .Frame = MakeFrame(),
			.Creates = {{MakeItem({11, 2})}},
			.Updates = {{{10, 1}, RenderUpdateDomain::Transform, MakeItem({10, 1}, 4.0f)}},
			.Removes = {{{11, 1}}},
		};
		Changes = Projection.Apply(Delta);
		Check(
			Changes.Created == 1 && Changes.Updated == 1 && Changes.Removed == 1 &&
			Projection.GetItem({11, 1}) == nullptr && Projection.GetItem({11, 2}) != nullptr,
			"remove, recreate, and update preserve generation-safe identity"
		);

		auto Stale = Delta;
		Stale.Id = 3;
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(Stale); }, "stale publication bases are rejected");
		auto Replay = Delta;
		Replay.BaseId = 2;
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(Replay); }, "publication identities must increase");
		auto Duplicate = RenderPublication{.Id = 3, .BaseId = 2, .Frame = MakeFrame()};
		Duplicate.Updates = {
			{{10, 1}, RenderUpdateDomain::Transform, MakeItem({10, 1}, 5.0f)},
			{{10, 1}, RenderUpdateDomain::Material, MakeItem({10, 1}, 5.0f)},
		};
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(Duplicate); }, "duplicate updates are rejected atomically");
		Check(Projection.GetItem({10, 1})->ModelMatrix[3].x == 4.0f, "rejected updates do not mutate the projection");

		RenderPublication Mixed{.Id = 3, .BaseId = 2, .Frame = MakeFrame()};
		Mixed.Updates = {
			{{11, 2}, RenderUpdateDomain::Transform, MakeItem({11, 2}, 6.0f)},
			{{10, 1}, RenderUpdateDomain::Transform, MakeItem({10, 1}, 8.0f)},
		};
		auto Conflicting = Mixed;
		Conflicting.Removes = {{{10, 1}}};
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(Conflicting); },
			"an object cannot be removed and updated in the same publication");
		auto StaleUpdate = Mixed;
		StaleUpdate.Updates[1] = {{11, 1}, RenderUpdateDomain::Transform, MakeItem({11, 1}, 8.0f)};
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(StaleUpdate); },
			"an update to a removed generation rejects the entire publication");
		Check(Projection.GetLastPublicationId() == 2 && Projection.GetItem({11, 2})->ModelMatrix[3].x == 0.0f,
			"the valid prefix of a rejected publication does not mutate the projection");
		for (std::uint32_t Index = 20; Index < 100; ++Index) Mixed.Creates.push_back({MakeItem({Index, 1})});
		Changes = Projection.Apply(Mixed);
		Check(Changes.Created == 80 && Changes.Updated == 2 &&
			Projection.GetItem({10, 1})->ModelMatrix[3].x == 8.0f &&
			Projection.GetItem({11, 2})->ModelMatrix[3].x == 6.0f,
			"unsorted updates apply to the correct identities when new entries grow the projection");

		RenderProjection Restarted;
		auto Restart = Initial;
		Restart.Id = 50;
		Restart.Creates = {{MakeItem({10, 1}, 4.0f)}, {MakeItem({11, 2})}};
		Check(Restarted.Apply(Restart).Created == 2 && Restarted.GetSize() == 2, "a renderer restart accepts a deterministic full resync");
	}

	void TestCompactTraversalOrderAndLifecycle() {
		using namespace gargantuan;
		RenderProjection Projection;
		const auto MirrorsMap = [&] {
			const auto &Records = Projection.GetCompactTraversal();
			Check(Records.size() == Projection.GetObjects().size(), "compact traversal covers every projected object");
			auto Existing = Projection.GetObjects().begin();
			for (const auto &Record : Records) {
				if (Existing == Projection.GetObjects().end()) break;
				Check(Record.Object == Existing->first && Record.Projected == &Existing->second,
					"compact traversal retains exact map order and entry identity");
				Check(Record.Pose == Projection.GetAnimationPose(Record.Object),
					"compact traversal resolves the current animation pose");
				Check(Record.MeshBounds == (Record.Projected->Mesh ?
					Projection.GetMeshBounds(*Record.Projected->Mesh) : nullptr),
					"compact traversal resolves the current mesh bounds");
				++Existing;
			}
		};
		RenderPublication Initial{.Id = 1, .FullResync = true, .Frame = MakeFrame()};
		Initial.Creates = {{MakeItem({10, 1})}, {MakeItem({11, 1})}};
		(void)Projection.Apply(Initial);
		MirrorsMap();
		const auto *StableData = Projection.GetCompactTraversal().data();
		const auto StableRebuilds = Projection.GetCompactTraversalRebuilds();
		std::unordered_map<ObjectId, RenderProjectedObject> LegacyOrder;
		LegacyOrder.reserve(2);
		LegacyOrder.emplace(ObjectId{10, 1}, RenderProjectedObject{MakeItem({10, 1})});
		LegacyOrder.emplace(ObjectId{11, 1}, RenderProjectedObject{MakeItem({11, 1})});
		const auto PreviousBuckets = LegacyOrder.bucket_count();
		LegacyOrder.reserve(LegacyOrder.size());
		const bool Rehashed = PreviousBuckets != LegacyOrder.bucket_count();
		RenderPublication Move{.Id = 2, .BaseId = 1, .Frame = MakeFrame()};
		Move.Updates.push_back({{10, 1}, RenderUpdateDomain::Transform, MakeItem({10, 1}, 4.0f)});
		(void)Projection.Apply(Move);
		Check(Projection.GetObjects().bucket_count() == LegacyOrder.bucket_count() &&
			Projection.GetCompactTraversal().data() == StableData &&
			Projection.GetCompactTraversalRebuilds() == StableRebuilds + (Rehashed ? 1 : 0) &&
			Projection.GetItem({10, 1})->ModelMatrix[3].x == 4.0f,
			"in-place transform updates rebuild compact traversal only when legacy reserve rehashes");
		{
			auto Actual = Projection.GetObjects().begin();
			for (auto Expected = LegacyOrder.begin(); Expected != LegacyOrder.end(); ++Expected, ++Actual)
				Check(Actual != Projection.GetObjects().end() && Actual->first == Expected->first,
					"compact traversal preserves Foundation 4 map iteration after reserve");
		}
		MirrorsMap();
		RenderPublication Grow{.Id = 3, .BaseId = 2, .Frame = MakeFrame()};
		for (std::uint32_t Slot = 20; Slot < 200; ++Slot) Grow.Creates.push_back({MakeItem({Slot, 1})});
		(void)Projection.Apply(Grow);
		MirrorsMap();
		RenderPublication Remove{.Id = 4, .BaseId = 3, .Frame = MakeFrame()};
		Remove.Removes.push_back({{10, 1}});
		(void)Projection.Apply(Remove);
		MirrorsMap();
		RenderPublication Invalid{.Id = 5, .BaseId = 4, .Frame = MakeFrame()};
		Invalid.Updates.push_back({{10, 1}, RenderUpdateDomain::Transform, MakeItem({10, 1})});
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(Invalid); },
			"stale update rejects before compact traversal mutation");
		MirrorsMap();
		RenderPublication Resync{.Id = 100, .FullResync = true, .Frame = MakeFrame()};
		Resync.Creates.push_back({MakeItem({90, 2})});
		(void)Projection.Apply(Resync);
		MirrorsMap();
		const RenderMeshIdentity Mesh{7, 1};
		auto Vertices = std::make_shared<const std::vector<RenderVertex>>(std::vector<RenderVertex>(3));
		auto Indices = std::make_shared<const std::vector<std::uint32_t>>(std::vector<std::uint32_t>{0, 1, 2});
		RenderPublication BindMesh{.Id = 101, .BaseId = 100, .Frame = MakeFrame()};
		BindMesh.MeshCreates.push_back({Mesh, 1, 1, Vertices, Indices,
			{glm::vec3(-1.0f), glm::vec3(1.0f)}});
		BindMesh.Updates.push_back({{90, 2}, RenderUpdateDomain::Geometry, MakeItem({90, 2}), Mesh});
		(void)Projection.Apply(BindMesh);
		MirrorsMap();
		const auto *StableBounds = Projection.GetCompactTraversal().front().MeshBounds;
		const auto BoundsRebuilds = Projection.GetCompactTraversalRebuilds();
		RenderPublication MoveBounds{.Id = 102, .BaseId = 101, .Frame = MakeFrame()};
		MoveBounds.MeshVertexUpdates.push_back({Mesh, 2, 0,
			std::make_shared<const std::vector<RenderVertex>>(std::vector<RenderVertex>(1)),
			{glm::vec3(-2.0f), glm::vec3(2.0f)}});
		(void)Projection.Apply(MoveBounds);
		Check(Projection.GetCompactTraversal().front().MeshBounds == StableBounds &&
			Projection.GetCompactTraversalRebuilds() == BoundsRebuilds &&
			StableBounds->Maximum.x == 2.0f,
			"in-place mesh bounds updates retain live pointers without rebuilding compact traversal");
		const RenderMeshIdentity OtherMesh{8, 1};
		RenderPublication Rebind{.Id = 103, .BaseId = 102, .Frame = MakeFrame()};
		Rebind.MeshCreates.push_back({OtherMesh, 1, 1, Vertices, Indices,
			{glm::vec3(-4.0f), glm::vec3(4.0f)}});
		Rebind.Updates.push_back({{90, 2}, RenderUpdateDomain::Geometry, MakeItem({90, 2}), OtherMesh});
		(void)Projection.Apply(Rebind);
		MirrorsMap();
		Check(Projection.GetCompactTraversal().front().MeshBounds == Projection.GetMeshBounds(OtherMesh) &&
			Projection.GetCompactTraversal().front().MeshBounds->Maximum.x == 4.0f,
			"mesh rebinding refreshes cached bounds identity");
		Projection.Clear();
		Check(Projection.GetCompactTraversal().empty(), "clearing projection retires compact traversal pointers");
	}

	void TestCompactTraversalStableDeltas() {
		using namespace gargantuan;
		for (const std::uint32_t Count : {1u, 2u, 7u, 8u, 9u, 31u, 32u, 33u, 127u, 128u, 129u, 511u, 512u, 513u}) {
			RenderProjection Projection;
			std::unordered_map<ObjectId, RenderProjectedObject> Legacy;
			RenderPublicationId PublicationId = 0;
			const auto CheckOrder = [&] {
				const auto &Records = Projection.GetCompactTraversal();
				Check(Records.size() == Legacy.size() &&
					Projection.GetObjects().bucket_count() == Legacy.bucket_count(),
					"compact cache retains legacy reserve capacity across cardinality boundaries");
				auto Actual = Projection.GetObjects().begin();
				auto Expected = Legacy.begin();
				for (std::size_t Index = 0; Index < Records.size() && Expected != Legacy.end() &&
					Actual != Projection.GetObjects().end(); ++Index, ++Expected, ++Actual) {
					Check(Actual->first == Expected->first && Records[Index].Object == Expected->first &&
						Records[Index].Projected == &Actual->second,
						"stable deltas preserve legacy enumeration and exact cached entry addresses");
				}
			};
			const auto Apply = [&](RenderPublication Publication) {
				Publication.BaseId = PublicationId;
				Publication.Id = ++PublicationId;
				Publication.Frame = MakeFrame();
				if (Publication.FullResync) Legacy.clear();
				for (const auto &Remove : Publication.Removes) Legacy.erase(Remove.Object);
				// Reference the actual legacy reserve on every publication, including
				// empty/update-only deltas; bucket count alone cannot prove tie order.
				Legacy.reserve(Legacy.size() + Publication.Creates.size());
				for (const auto &Create : Publication.Creates)
					Legacy.emplace(Create.Item.Object, RenderProjectedObject{Create.Item});
				for (const auto &Update : Publication.Updates)
					Legacy.at(Update.Object).Item = Update.Item;
				(void)Projection.Apply(Publication);
				CheckOrder();
			};
			RenderPublication Initial{.FullResync = true};
			for (std::uint32_t Slot = 1; Slot <= Count; ++Slot) Initial.Creates.push_back({MakeItem({Slot, 1})});
			Apply(Initial);
			const auto CheckStable = [&] {
				// The first reserve after insertion can change the iteration order.
				// Compare it to the independent legacy map before testing reuse.
				const auto Buckets = Legacy.bucket_count();
				const auto Before = Projection.GetCompactTraversalRebuilds();
				Apply(RenderPublication{});
				Check(Projection.GetCompactTraversalRebuilds() == Before + (Buckets != Legacy.bucket_count() ? 1 : 0),
					"first empty delta rebuilds compact traversal exactly on a legacy rehash");
				const auto Rebuilds = Projection.GetCompactTraversalRebuilds();
				const auto *Entry = Projection.GetCompactTraversal().front().Projected;
				for (unsigned Attempt = 0; Attempt < 4; ++Attempt) {
					Apply(RenderPublication{});
					RenderPublication Changed;
					const auto Object = Legacy.begin()->first;
					Changed.Updates.push_back({Object, RenderUpdateDomain::Transform, MakeItem(Object, float(Attempt + 1))});
					Changed.Updates.back().Visible = Attempt % 2 == 0;
					Changed.Updates.back().Material.Roughness = .25f;
					Apply(Changed);
					const auto *Cached = Projection.GetCompactTraversal().front().Projected;
					Check(Cached->Item.ModelMatrix[3].x == float(Attempt + 1) &&
						Cached->Visible == Changed.Updates.back().Visible && Cached->Material.Roughness == .25f,
						"retained compact records expose current transform, visibility and material values");
				}
				Check(Projection.GetCompactTraversalRebuilds() == Rebuilds &&
					Projection.GetCompactTraversal().front().Projected == Entry,
					"empty and value-only deltas reuse the complete compact cache without rebuilds");
			};
			CheckStable();
			RenderPublication Remove;
			for (std::uint32_t Slot = 2; Slot <= Count; ++Slot) Remove.Removes.push_back({{Slot, 1}});
			Apply(Remove);
			CheckStable();
			RenderPublication Grow;
			for (std::uint32_t Slot = 2; Slot <= Count + 3; ++Slot) Grow.Creates.push_back({MakeItem({Slot, 2})});
			Apply(Grow);
			CheckStable();
			// The snapshot path may retain excess buckets while pruning. The first
			// subsequent publication must preserve the old reserve normalization.
			RenderSnapshot Snapshot;
			Snapshot.Id = 1;
			Snapshot.Items.push_back(MakeItem({901, 4}));
			Legacy.reserve(Snapshot.Items.size());
			Legacy.emplace(Snapshot.Items.front().Object, RenderProjectedObject{Snapshot.Items.front()});
			std::erase_if(Legacy, [&](const auto &Value) { return Value.first != Snapshot.Items.front().Object; });
			(void)Projection.Apply(Snapshot);
			CheckOrder();
			Apply(RenderPublication{});
			CheckStable();
			RenderPublication Resync{.FullResync = true};
			Resync.Creates.push_back({MakeItem({900, 3})});
			Apply(Resync);
			CheckStable();
		}
	}

	void TestIndexedVisibilityLifecycle() {
		using namespace gargantuan;
		RenderProjection Projection;
		RenderVisibilityQuery Query;
		const RenderMeshIdentity Mesh{808,1};
		auto Vertices=std::make_shared<const std::vector<RenderVertex>>(3);
		auto Indices=std::make_shared<const std::vector<std::uint32_t>>(std::initializer_list<std::uint32_t>{0,1,2});
		RenderPublication Initial{.Id=1,.FullResync=true,.Frame=MakeFrame()};
		Initial.Frame.Camera.ProjectionMatrix=glm::perspectiveRH_ZO(glm::radians(60.f),16.f/9,.1f,1000.f);
		Initial.Frame.Camera.ViewProjectionMatrix=Initial.Frame.Camera.ProjectionMatrix;
		Initial.MeshCreates.push_back({Mesh,1,1,Vertices,Indices,{glm::vec3(-.25f),glm::vec3(.25f)}});
		std::size_t MeshUsers=0;
		// A full prime-sized table exercises first-delta rehash and ordinal repair on libstdc++.
		for (std::uint32_t I=1;I<=127;++I) {
			auto Item=MakeItem({I,1},I%2?0:200); Item.ModelMatrix[3].z=-5;Item.InverseModelMatrix[3].z=5;
			RenderObjectCreate Object{.Item=Item};
			if (I==127) Object.Visible=false;
			if (I==125) Object.Item.Color.a=0;
			if (I%3==0) { Object.Mesh=Mesh; ++MeshUsers; }
			Initial.Creates.push_back(Object);
		}
		(void)Projection.Apply(Initial);
		const auto Planes=GetRenderClipPlanes(Initial.Frame.Camera);
		const auto Verify=[&] {
			Check(Projection.QueryVisibility(Planes,Query,RenderVisibilityMode::Indexed),"forced indexed discovery must build ordinary spatial metadata");
			const auto &Traversal=Projection.GetCompactTraversal();
			std::vector<ObjectId> Expected,Actual;
			const RenderBounds Primitive{glm::vec3(-.5f),glm::vec3(.5f)};
			const auto Visible=[&](const RenderProjectedTraversal &Record) {
				const auto &Object=*Record.Projected;
				if (!Object.Visible || !HasCameraContribution(Object.Item)) return false;
				const auto *Bounds=Object.Mesh?Record.MeshBounds:&Primitive;
				return !Bounds || (Record.Pose && Record.Pose->Mode==RenderAnimationSkinningMode::GpuPalette) ||
					!OutsideRenderView(Planes,Object.Item.ModelMatrix,*Bounds);
			};
			for (const auto &Record:Traversal) if (Visible(Record)) Expected.push_back(Record.Object);
			for (const auto &Candidate:Query.Candidates) {
				Check(Candidate.Ordinal<Traversal.size() && Candidate.Traversal.Object==Traversal[Candidate.Ordinal].Object,
					"indexed discovery preserves the actual legacy ordinal after structural publications");
				if (Visible(Candidate.Traversal)) Actual.push_back(Candidate.Traversal.Object);
			}
			Check(Actual==Expected,"incremental indexed visibility matches exact local-frustum selected order");
			Check(Query.Statistics.IndexedObjects==Projection.GetObjects().size(),"ordinary index population excludes separate Terrain/BlockGrid inventories");
		};
		Verify();
		for (const ObjectId Hidden: {ObjectId{125,1},ObjectId{127,1}})
			Check(std::ranges::any_of(Query.Candidates,[&](const auto &Candidate) { return Candidate.Traversal.Object==Hidden; }),
				"generic visibility candidates retain camera-alpha-zero and hidden potential shadow casters");
		RenderProjection Copied(Projection), Assigned;
		Assigned=Projection;
		const auto CheckIndependent=[&](RenderProjection &Value) {
			RenderVisibilityQuery Result;
			Check(Value.QueryVisibility(Planes,Result,RenderVisibilityMode::Indexed),"copied/moved projection rebuilds independent spatial metadata");
			for (const auto &Candidate:Result.Candidates)
				Check(Candidate.Traversal.Projected==&Value.GetObjects().at(Candidate.Traversal.Object) &&
					Candidate.Traversal.Projected!=&Projection.GetObjects().at(Candidate.Traversal.Object),
					"copied/moved traversal pointers belong to their destination map");
		};
		CheckIndependent(Copied); CheckIndependent(Assigned);
		RenderProjection MovedProjection(std::move(Copied)); CheckIndependent(MovedProjection);
		Check(Copied.GetObjects().empty(),"moved-from projection retires semantic and prepared state");
		Assigned=std::move(MovedProjection); CheckIndependent(Assigned);
		Check(MovedProjection.GetObjects().empty(),"move assignment leaves no live source identities");
		Check(!Projection.QueryVisibility(Planes,Query,RenderVisibilityMode::Automatic),"small automatic scenes retain the linear path");
		const auto Before=Projection.GetVisibilityStatistics();
		RenderPublication Empty{.Id=2,.BaseId=1,.Frame=Initial.Frame}; (void)Projection.Apply(Empty); Verify();
		Check(Projection.GetVisibilityStatistics().Updates==Before.Updates,"empty publications do not refit the spatial tree");
		RenderPublication Move{.Id=3,.BaseId=2,.Frame=Initial.Frame};
		auto Moved=Projection.GetObjects().at({1,1}); Moved.Item.ModelMatrix[3].x=300;Moved.Item.InverseModelMatrix[3].x=-300;
		Move.Updates.push_back({Moved.Item.Object,RenderUpdateDomain::Transform,Moved.Item,Moved.Mesh,Moved.Material,Moved.Visible,Moved.Primitives});
		(void)Projection.Apply(Move); Verify();
		Check(Assigned.GetItem({1,1})->ModelMatrix[3].x==Initial.Creates.front().Item.ModelMatrix[3].x,
			"original mutation cannot alter a copied displayed-frame projection");
		const auto BeforeBounds=Projection.GetVisibilityStatistics();
		RenderPublication Bounds{.Id=4,.BaseId=3,.Frame=Initial.Frame};
		Bounds.MeshVertexUpdates.push_back({Mesh,2,0,std::make_shared<const std::vector<RenderVertex>>(1),{glm::vec3(-2),glm::vec3(2)}});
		(void)Projection.Apply(Bounds); Verify();
		Check(Projection.GetVisibilityStatistics().Updates-BeforeBounds.Updates==MeshUsers,
			"shared mesh-bound updates refit only their reverse-indexed ordinary users");
		RenderPublication Remove{.Id=5,.BaseId=4,.Frame=Initial.Frame};Remove.Removes.push_back({{1,1}});
		(void)Projection.Apply(Remove); Verify();
		RenderPublication Replace{.Id=6,.BaseId=5,.Frame=Initial.Frame};
		auto New=Initial.Creates.front();New.Item.Object.Generation=2;Replace.Creates.push_back(New);
		(void)Projection.Apply(Replace); Verify();
		RenderPublication Resync=Initial;Resync.Id=100;(void)Projection.Apply(Resync);Verify();
		Projection.Clear();
		Check(Projection.QueryVisibility(Planes,Query,RenderVisibilityMode::Indexed) && Query.Candidates.empty(),
			"cleared projection cannot return retired visibility identities");
	}

	void TestIndexedTranslationMaintenance() {
		using namespace gargantuan;
		RenderProjection Projection;
		const RenderMeshIdentity Mesh{818,1};
		RenderPublication Initial{.Id=1,.FullResync=true,.Frame=MakeFrame()};
		Initial.Frame.Camera.ProjectionMatrix=glm::perspectiveRH_ZO(glm::radians(60.f),16.f/9,.1f,1000.f);
		Initial.MeshCreates.push_back({Mesh,1,1,std::make_shared<const std::vector<RenderVertex>>(3),
			std::make_shared<const std::vector<std::uint32_t>>(std::initializer_list<std::uint32_t>{0,1,2}),
			{glm::vec3(-.5f),glm::vec3(.5f)}});
		for (std::uint32_t I=1;I<=3;++I) {
			auto Item=MakeItem({I,1},float(I-1)*100); Item.ModelMatrix[3].z=-5; Item.InverseModelMatrix[3].z=5;
			Initial.Creates.push_back({.Item=Item,.Mesh=I==2?std::optional(Mesh):std::nullopt});
		}
		(void)Projection.Apply(Initial);
		const auto Planes=GetRenderClipPlanes(Initial.Frame.Camera);
		const auto Verify=[&] {
			RenderVisibilityQuery Query;
			Check(Projection.QueryVisibility(Planes,Query,RenderVisibilityMode::Indexed),"translation controls must execute indexed discovery");
			const RenderBounds Primitive{glm::vec3(-.5f),glm::vec3(.5f)};
			const auto &Traversal=Projection.GetCompactTraversal();
			std::vector<ObjectId> Expected,Actual;
			const auto Selected=[&](const RenderProjectedTraversal &Record) {
				const auto &Object=*Record.Projected;
				return Object.Visible && HasCameraContribution(Object.Item) &&
					(!Object.Mesh || Record.MeshBounds) && !OutsideRenderView(Planes,Object.Item.ModelMatrix,Object.Mesh?*Record.MeshBounds:Primitive);
			};
			for (const auto &Record:Traversal) if (Selected(Record)) Expected.push_back(Record.Object);
			for (const auto &Candidate:Query.Candidates) {
				Check(Candidate.Ordinal<Traversal.size() && Traversal[Candidate.Ordinal].Object==Candidate.Traversal.Object,
					"translation shortcut preserves the original map ordinal");
				if (Selected(Candidate.Traversal)) Actual.push_back(Candidate.Traversal.Object);
			}
			Check(Expected==Actual,"translation shortcut preserves exact selected output and order");
		};
		Verify();
		std::uint64_t Id=1;
		const auto Change=[&](RenderProjectedObject Value, RenderUpdateDomain Domain=RenderUpdateDomain::Transform) {
			RenderPublication Delta{.Id=Id+1,.BaseId=Id,.Frame=Initial.Frame}; ++Id;
			Delta.Updates.push_back({Value.Item.Object,Domain,Value.Item,Value.Mesh,Value.Material,Value.Visible,Value.Primitives,Value.GeometryVariants});
			return Delta;
		};
		auto Value=Projection.GetObjects().at({1,1}); Value.Item.ModelMatrix[3].x+=.01f; Value.Item.InverseModelMatrix[3].x-=.01f;
		Value.Visible=false;
		auto Before=Projection.GetVisibilityStatistics(); (void)Projection.Apply(Change(Value)); Verify();
		auto After=Projection.GetVisibilityStatistics();
		Check(After.TranslationRetained-Before.TranslationRetained==1 && After.FullBoundsCalculations==Before.FullBoundsCalculations &&
			After.ActiveObjects+1==Before.ActiveObjects,"retained translation avoids full bounds while updating active metadata");
		Value.Visible=true; Value.Item.ModelMatrix[0].y=.25f; Value.Item.InverseModelMatrix=glm::inverse(Value.Item.ModelMatrix);
		Before=After; (void)Projection.Apply(Change(Value,RenderUpdateDomain::Material)); Verify(); After=Projection.GetVisibilityStatistics();
		Check(After.TranslationRetained==Before.TranslationRetained && After.FullBoundsCalculations==Before.FullBoundsCalculations+1,
			"actual linear-matrix changes take full bounds even when dirty domains omit Transform");
		Value.Item.ModelMatrix[1].y=2; Value.Item.InverseModelMatrix=glm::inverse(Value.Item.ModelMatrix);
		Before=After; (void)Projection.Apply(Change(Value)); Verify(); After=Projection.GetVisibilityStatistics();
		Check(After.FullBoundsCalculations==Before.FullBoundsCalculations+1,"nonuniform scale invalidates translation-only eligibility");
		Value.Mesh=Mesh;
		Before=After; (void)Projection.Apply(Change(Value)); Verify(); After=Projection.GetVisibilityStatistics();
		Check(After.FullBoundsCalculations==Before.FullBoundsCalculations+1,"mesh binding changes invalidate translation-only eligibility");
		Value.Item.ModelMatrix[3].y+=.01f; Value.Item.InverseModelMatrix=glm::inverse(Value.Item.ModelMatrix);
		auto Bounds=Change(Value);
		Bounds.MeshVertexUpdates.push_back({Mesh,2,0,std::make_shared<const std::vector<RenderVertex>>(1),{glm::vec3(-2),glm::vec3(2)}});
		auto Unrelated=Projection.GetObjects().at({3,1}); Unrelated.Item.ModelMatrix[3].y+=.01f; Unrelated.Item.InverseModelMatrix[3].y-=.01f;
		Bounds.Updates.push_back({Unrelated.Item.Object,RenderUpdateDomain::Transform,Unrelated.Item});
		Before=After; (void)Projection.Apply(Bounds); Verify(); After=Projection.GetVisibilityStatistics();
		Check(After.TranslationAttempts==Before.TranslationAttempts+1 && After.TranslationRetained==Before.TranslationRetained+1 &&
			After.FullBoundsCalculations==Before.FullBoundsCalculations+3,
			"local bounds changes refit their own users while an unrelated primitive can retain its translation");
		Value.Item.ModelMatrix[3].x=2000000; Value.Item.InverseModelMatrix=glm::inverse(Value.Item.ModelMatrix);
		Before=After; (void)Projection.Apply(Change(Value)); Verify(); After=Projection.GetVisibilityStatistics();
		Check(After.UnknownBounds==1 && After.FullBoundsCalculations==Before.FullBoundsCalculations+1,
			"unsupported translation falls back to full validation and conservative unknown bounds");
	}

	void TestCompactIndexPayloads() {
		using namespace gargantuan;
		auto Vertices = std::make_shared<const std::vector<RenderVertex>>(65536);
		RenderMeshCreate Mesh{{409,1},1,1,Vertices,{}, {glm::vec3(0),glm::vec3(0)}};
		Mesh.Indices16 = std::make_shared<const std::vector<std::uint16_t>>(std::initializer_list<std::uint16_t>{0,1,65535});
		RenderPublication Value{.Id=1,.FullResync=true,.Frame=MakeFrame()};
		Value.MeshCreates.push_back(Mesh);
		RenderProjection Projection;
		const auto Changes = Projection.Apply(Value);
		Check(Changes.VertexUploadBytes == Vertices->size()*sizeof(RenderVertex)+6 && Projection.GetMeshCount()==1,
			"16-bit max index is valid with 65536 vertices and exact upload bytes");
		const auto Denies = [&](RenderMeshCreate Invalid) {
			auto Candidate=Value; Candidate.Id=2; Candidate.MeshCreates={std::move(Invalid)};
			CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(Candidate); }, "invalid compact index payload rejected");
			Check(Projection.GetLastPublicationId()==1 && Projection.GetMeshCount()==1,"compact denial preserves projection atomically");
		};
		auto Both=Mesh; Both.Indices=std::make_shared<const std::vector<std::uint32_t>>(std::initializer_list<std::uint32_t>{0,1,2}); Denies(Both);
		auto Neither=Mesh; Neither.Indices16.reset(); Denies(Neither);
		auto Empty=Mesh; Empty.Indices16=std::make_shared<const std::vector<std::uint16_t>>(); Denies(Empty);
		auto Short=Mesh; Short.Indices16=std::make_shared<const std::vector<std::uint16_t>>(2); Denies(Short);
		auto OutOfRange=Mesh; OutOfRange.Vertices=std::make_shared<const std::vector<RenderVertex>>(3); Denies(OutOfRange);

		auto Game=std::make_shared<DataModel>();
		auto World=std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		RenderPublisher Publisher;
		Publisher.SetAssetMeshChanges({Mesh},{});
		const auto First=Publisher.Publish(*World,RenderCameraInput{},64,64);
		RenderProjection AssetProjection; (void)AssetProjection.Apply(*First);
		Publisher.RequestFullResync();
		const auto Full=Publisher.Publish(*World,RenderCameraInput{},64,64);
		(void)AssetProjection.Apply(*Full);
		Check(Full->MeshCreates.size()==1 && Full->MeshCreates.front().Indices16==Mesh.Indices16 &&
			!Full->MeshCreates.front().Indices,"full resync retains the exact compact immutable asset payload");
	}

	void TestDeformableAndGuiContracts() {
		using namespace gargantuan;
		RenderProjection Projection;
		auto Vertices = std::make_shared<const std::vector<RenderVertex>>(std::vector<RenderVertex>(8));
		auto Indices = std::make_shared<const std::vector<std::uint32_t>>(std::vector<std::uint32_t>{0, 1, 2, 2, 3, 0});
		auto AtlasPixels = std::make_shared<const std::vector<std::uint8_t>>(std::vector<std::uint8_t>(4 * 4 * 4, 255));
		RenderPublication Initial{.Id = 1, .FullResync = true, .Frame = MakeFrame()};
		Initial.MeshCreates.push_back({
			{1, 1}, 1, 1, Vertices, Indices, {glm::vec3(-1.0f), glm::vec3(1.0f)},
		});
		Initial.TextureCreates.push_back({{7, 1}, 1, 4, 4, RenderTextureFormat::Rgba8Unorm, AtlasPixels});
		auto Changes = Projection.Apply(Initial);
		Check(
			Changes.MeshesCreated == 1 && Changes.VertexUploadBytes ==
				8 * sizeof(RenderVertex) + 6 * sizeof(std::uint32_t),
			"stable topology creation reports exact initial upload bytes"
		);
		Check(
			Changes.TexturesCreated == 1 && Changes.TextureUploadBytes == AtlasPixels->size(),
			"texture creation establishes stable renderer-neutral residency"
		);

		RenderPublication BindObject{.Id = 2, .BaseId = 1, .Frame = MakeFrame()};
		RenderMaterialState TexturedMaterial;
		TexturedMaterial.BaseColorTexture = RenderTextureIdentity{7, 1};
		BindObject.Creates.push_back({MakeItem({20, 1}), RenderMeshIdentity{1, 1}, TexturedMaterial});
		Changes = Projection.Apply(BindObject);
		Check(Changes.Created == 1, "objects may bind resident generation-safe meshes and textures");

		RenderPublication MissingMesh{.Id = 3, .BaseId = 2, .Frame = MakeFrame()};
		MissingMesh.Creates.push_back({MakeItem({21, 1}), RenderMeshIdentity{99, 1}});
		CheckThrows<std::invalid_argument>(
			[&] { (void)Projection.Apply(MissingMesh); },
			"object creation rejects a missing mesh identity"
		);
		RenderPublication MissingTexture{.Id = 3, .BaseId = 2, .Frame = MakeFrame()};
		RenderMaterialState MissingTextureMaterial;
		MissingTextureMaterial.BaseColorTexture = RenderTextureIdentity{99, 1};
		MissingTexture.Creates.push_back({MakeItem({21, 1}), std::nullopt, MissingTextureMaterial});
		CheckThrows<std::invalid_argument>(
			[&] { (void)Projection.Apply(MissingTexture); },
			"object creation rejects a material texture without residency"
		);
		RenderPublication ReferencedRemoval{.Id = 3, .BaseId = 2, .Frame = MakeFrame()};
		ReferencedRemoval.MeshRemoves.push_back({{1, 1}});
		CheckThrows<std::invalid_argument>(
			[&] { (void)Projection.Apply(ReferencedRemoval); },
			"mesh removal rejects identities retained by projected objects"
		);
		RenderPublication ReferencedTextureRemoval{.Id = 3, .BaseId = 2, .Frame = MakeFrame()};
		ReferencedTextureRemoval.TextureRemoves.push_back({{7, 1}});
		CheckThrows<std::invalid_argument>(
			[&] { (void)Projection.Apply(ReferencedTextureRemoval); },
			"texture removal rejects identities retained by projected materials"
		);

		auto DirtyVertices = std::make_shared<const std::vector<RenderVertex>>(std::vector<RenderVertex>(2));
		RenderPublication Delta{.Id = 3, .BaseId = 2, .Frame = MakeFrame()};
		Delta.MeshVertexUpdates.push_back({
			{1, 1}, 2, 3, DirtyVertices, {glm::vec3(-1.0f), glm::vec3(1.0f)},
		});
		auto AtlasPatch = std::make_shared<const std::vector<std::uint8_t>>(std::vector<std::uint8_t>(2 * 2 * 4, 127));
		Delta.TextureUpdates.push_back({{7, 1}, 2, 1, 1, 2, 2, AtlasPatch});
		auto ConflictingMesh = Delta;
		ConflictingMesh.MeshRemoves.push_back({{1, 1}});
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(ConflictingMesh); },
			"one publication cannot update and retire the same mesh");
		auto ConflictingTexture = Delta;
		ConflictingTexture.TextureRemoves.push_back({{7, 1}});
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(ConflictingTexture); },
			"one publication cannot update and retire the same texture");
		Check(Projection.GetLastPublicationId() == 2 && Projection.GetMeshCount() == 1 && Projection.GetTextureCount() == 1,
			"conflicting resource operations preserve the last accepted projection");
		RenderUiBatch Batch;
		Batch.Texture = RenderTextureIdentity{7, 1};
		Batch.Clip = RenderUiClipRect{0.0f, 0.0f, 100.0f, 50.0f};
		Batch.Layer = 4;
		Batch.Opacity = 0.75f;
		Batch.Vertices.resize(4);
		Batch.Indices = {0, 1, 2, 2, 3, 0};
		Delta.SharedUi = std::make_shared<const RenderUiFrame>(RenderUiFrame{640, 360, 1.5f, {Batch}});
		Delta.UiChanged = true;
		Changes = Projection.Apply(Delta);
		Check(
			Changes.MeshesUpdated == 1 && Changes.VertexUploadBytes == 2 * sizeof(RenderVertex),
			"bounded deformable dirty ranges upload only the published vertex slice"
		);
		Check(
			Changes.UiBatches == 1 && Changes.UiVertices == 4 && Changes.UiIndices == 6 &&
			&Projection.GetUi() == Delta.SharedUi.get(),
			"renderer-neutral immutable GUI frames preserve geometry and shared ownership without copying"
		);
		Check(
			Changes.TexturesUpdated == 1 && Changes.TextureUploadBytes == AtlasPatch->size(),
			"atlas-like subregion updates preserve texture identity and report exact upload bytes"
		);
		RenderPublication NoUiDelta{.Id = 4, .BaseId = 3, .Frame = MakeFrame()};
		Changes = Projection.Apply(NoUiDelta);
		Check(
			Changes.UiBatches == 0 && Projection.GetUi().Batches.size() == 1,
			"an incremental publication without a UI update preserves committed UI state"
		);
		RenderPublication ClearUi{.Id = 5, .BaseId = 4, .Frame = MakeFrame(), .UiChanged = true};
		ClearUi.Ui = {640, 360, 1.5f, {}};
		Changes = Projection.Apply(ClearUi);
		Check(Changes.UiBatches == 0 && Projection.GetUi().Batches.empty(), "an explicit empty UI update clears committed UI state");

		RenderPublication OutOfRange{.Id = 6, .BaseId = 5, .Frame = MakeFrame()};
		OutOfRange.MeshVertexUpdates.push_back({
			{1, 1}, 3, 7, DirtyVertices, {glm::vec3(-1.0f), glm::vec3(1.0f)},
		});
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(OutOfRange); }, "out-of-range dirty geometry is rejected");

		auto InvalidVertices = std::vector<RenderVertex>(1);
		InvalidVertices[0].Position.x = std::numeric_limits<float>::quiet_NaN();
		RenderPublication Invalid{.Id = 6, .BaseId = 5, .Frame = MakeFrame()};
		Invalid.MeshVertexUpdates.push_back({
			{1, 1}, 3, 0, std::make_shared<const std::vector<RenderVertex>>(std::move(InvalidVertices)),
			{glm::vec3(0.0f), glm::vec3(1.0f)},
		});
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(Invalid); }, "NaN deformable geometry is rejected");

		RenderPublication InvalidTexture{.Id = 6, .BaseId = 5, .Frame = MakeFrame()};
		InvalidTexture.TextureUpdates.push_back({{7, 1}, 3, 3, 3, 2, 2, AtlasPatch});
		CheckThrows<std::invalid_argument>(
			[&] { (void)Projection.Apply(InvalidTexture); },
			"out-of-range texture updates are rejected atomically"
		);

		auto InvalidHdrPixels = std::make_shared<std::vector<std::uint8_t>>(16, 0);
		const auto NanBits = std::bit_cast<std::uint32_t>(std::numeric_limits<float>::quiet_NaN());
		for (unsigned Byte = 0; Byte < 4; ++Byte)
			(*InvalidHdrPixels)[Byte] = static_cast<std::uint8_t>(NanBits >> (Byte * 8));
		RenderPublication InvalidHdr{.Id = 6, .BaseId = 5, .Frame = MakeFrame()};
		InvalidHdr.TextureCreates.push_back({{90, 1}, 1, 1, 1, RenderTextureFormat::Rgba32Float, InvalidHdrPixels});
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(InvalidHdr); },
			"non-finite float texture radiance is rejected before GPU residency");
		auto ExtremeHdrPixels = std::make_shared<std::vector<std::uint8_t>>(16, 0);
		const auto ExtremeBits = std::bit_cast<std::uint32_t>(1000000.0f);
		for (unsigned Byte = 0; Byte < 4; ++Byte)
			(*ExtremeHdrPixels)[Byte] = static_cast<std::uint8_t>(ExtremeBits >> (Byte * 8));
		RenderProjection ExtremeProjection;
		RenderPublication ExtremeHdr{.Id = 1, .FullResync = true, .Frame = MakeFrame()};
		ExtremeHdr.TextureCreates.push_back({{91, 1}, 1, 1, 1, RenderTextureFormat::Rgba32Float, ExtremeHdrPixels});
		Check(ExtremeProjection.Apply(ExtremeHdr).TexturesCreated == 1,
			"finite float radiance above half-float target range survives neutral projection");

		RenderPublication TopologyChange{.Id = 6, .BaseId = 5, .Frame = MakeFrame()};
		TopologyChange.MeshRemoves.push_back({{1, 1}});
		TopologyChange.MeshCreates.push_back({
			{1, 2}, 2, 1, Vertices, Indices, {glm::vec3(-1.0f), glm::vec3(1.0f)},
		});
		TopologyChange.Updates.push_back({
			{20, 1}, RenderUpdateDomain::Geometry, MakeItem({20, 1}), RenderMeshIdentity{1, 2},
		});
		Changes = Projection.Apply(TopologyChange);
		Check(
			Changes.MeshesRemoved == 1 && Changes.MeshesCreated == 1 && Changes.Updated == 1,
			"topology replacement uses a new mesh generation and rebinds the projected object"
		);

		RenderProjection Restarted;
		RenderPublication Restart{.Id = 100, .FullResync = true, .Frame = MakeFrame()};
		Restart.TextureCreates.push_back({{7, 1}, 1, 4, 4, RenderTextureFormat::Rgba8Unorm, AtlasPixels});
		Restart.Ui = {640, 360, 1.5f, {Batch}};
		Check(
			Restarted.Apply(Restart).TexturesCreated == 1 && Restarted.GetTextureCount() == 1,
			"renderer restart reconstructs texture residency from a full publication"
		);
	}

	void TestIncrementalPublisher() {
		using namespace gargantuan;
		ChangeJournal::Get().Clear();
		RenderDirtyAccumulator::Get().Clear();
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto PartValue = std::make_shared<Part>();
		PartValue->SetParent(World);
		const auto Object = PartValue->GetObjectId();
		RenderPublisher Publisher;
		const auto Camera = MakeLookAtRenderCameraInput(
			glm::vec3(0.0f, 0.0f, 10.0f), glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f)
		);

		auto First = Publisher.Publish(*World, Camera, 640, 360);
		Check(First->FullResync && First->Creates.size() == 1, "first publication is a complete reconstructable resync");
		auto Unchanged = Publisher.Publish(*World, Camera, 640, 360);
		Check(
			Unchanged->Creates.empty() && Unchanged->Updates.empty() && Unchanged->Removes.empty(),
			"unchanged objects are not republished"
		);
		PartValue->SetName("IrrelevantToRendering");
		auto Irrelevant = Publisher.Publish(*World, Camera, 640, 360);
		Check(
			Irrelevant->Creates.empty() && Irrelevant->Updates.empty() && Irrelevant->Removes.empty(),
			"irrelevant property mutations do not dirty render publication"
		);

		PartValue->SetCFrame(CFrame(glm::vec3(2.0f, 0.0f, 0.0f)));
		auto Transform = Publisher.Publish(*World, Camera, 640, 360);
		Check(
			Transform->Updates.size() == 1 && Transform->Updates[0].Object == Object &&
			HasRenderUpdateDomain(Transform->Updates[0].Domains, RenderUpdateDomain::Transform) &&
			!HasRenderUpdateDomain(Transform->Updates[0].Domains, RenderUpdateDomain::Material),
			"transform-only mutations publish one classified update"
		);

		PartValue->SetColor(Color3(0.25f, 0.5f, 0.75f));
		auto Material = Publisher.Publish(*World, Camera, 640, 360);
		Check(
			Material->Updates.size() == 1 &&
			HasRenderUpdateDomain(Material->Updates[0].Domains, RenderUpdateDomain::Material) &&
			!HasRenderUpdateDomain(Material->Updates[0].Domains, RenderUpdateDomain::Transform),
			"material-only mutations publish one classified update"
		);

		for (std::size_t Index = 0; Index < 100; ++Index)
			PartValue->SetCFrame(CFrame(glm::vec3(static_cast<float>(Index), 0.0f, 0.0f)));
		for (std::size_t Index = 0; Index < 20; ++Index)
			PartValue->SetColor(Color3(static_cast<float>(Index) / 20.0f, 0.5f, 0.75f));
		auto Coalesced = Publisher.Publish(*World, Camera, 640, 360);
		Check(
			Coalesced->Updates.size() == 1 &&
			HasRenderUpdateDomain(Coalesced->Updates[0].Domains, RenderUpdateDomain::Transform) &&
			HasRenderUpdateDomain(Coalesced->Updates[0].Domains, RenderUpdateDomain::Material) &&
			Coalesced->Updates[0].Item.ModelMatrix[3].x == 99.0f,
			"redundant transform and material writes coalesce into one final-state update"
		);
		RenderPublisher ReferencePublisher;
		const auto Reference = ReferencePublisher.Publish(*World, Camera, 640, 360);
		Check(Reference->FullResync && Reference->Creates.size() == 1,
			"independent full resync captures the updated Part");
		if (Coalesced->Updates.size() == 1 && Reference->Creates.size() == 1) {
			const auto &Incremental = Coalesced->Updates.front().Item;
			const auto &Complete = Reference->Creates.front().Item;
			Check(Incremental.Object == Complete.Object && Incremental.Geometry == Complete.Geometry &&
				Incremental.ModelMatrix == Complete.ModelMatrix &&
				Incremental.InverseModelMatrix == Complete.InverseModelMatrix &&
				Incremental.Color == Complete.Color && Incremental.CastShadow == Complete.CastShadow,
				"incremental final-state extraction matches independent full resync values");
		}

		auto CreatedAndUpdated = std::make_shared<Part>();
		CreatedAndUpdated->SetParent(World);
		CreatedAndUpdated->SetCFrame(CFrame(glm::vec3(7.0f, 0.0f, 0.0f)));
		auto Created = Publisher.Publish(*World, Camera, 640, 360);
		Check(
			Created->Creates.size() == 1 && Created->Creates[0].Item.Object == CreatedAndUpdated->GetObjectId() &&
			Created->Creates[0].Item.ModelMatrix[3].x == 7.0f,
			"create plus updates publishes one create with final initial state"
		);

		CreatedAndUpdated->SetCFrame(CFrame(glm::vec3(8.0f, 0.0f, 0.0f)));
		CreatedAndUpdated->Destroy();
		auto UpdatedAndRemoved = Publisher.Publish(*World, Camera, 640, 360);
		Check(
			UpdatedAndRemoved->Updates.empty() && UpdatedAndRemoved->Removes.size() == 1 &&
			UpdatedAndRemoved->Removes[0].Object == CreatedAndUpdated->GetObjectId(),
			"update plus remove publishes only the removal"
		);

		auto Remaining = std::make_shared<Part>();
		Remaining->SetParent(World);
		auto RemainingCreated = Publisher.Publish(*World, Camera, 640, 360);
		Check(RemainingCreated->Creates.size() == 1, "replacement fixture publishes one create");

		auto Ephemeral = std::make_shared<Part>();
		Ephemeral->SetParent(World);
		const auto EphemeralObject = Ephemeral->GetObjectId();
		Ephemeral->Destroy();
		auto Cancelled = Publisher.Publish(*World, Camera, 640, 360);
		Check(
			Cancelled->Creates.empty() && Cancelled->Updates.empty() && Cancelled->Removes.empty() &&
			Publisher.GetPublishedObjectCount() == 2,
			"create plus remove before publication produces no projected operation"
		);
		(void)EphemeralObject;

		PartValue->Destroy();
		auto Removed = Publisher.Publish(*World, Camera, 640, 360);
		Check(Removed->Removes.size() == 1 && Removed->Removes[0].Object == Object, "destroy publishes one removal");
		Publisher.RequestFullResync();
		auto Resync = Publisher.Publish(*World, Camera, 640, 360);
		Check(
			Resync->FullResync && Resync->Creates.size() == 1 &&
			Resync->Creates[0].Item.Object == Remaining->GetObjectId(),
			"explicit restart resync reconstructs current truth"
		);
		auto SecondGame = std::make_shared<DataModel>();
		auto SecondWorld = std::dynamic_pointer_cast<Workspace>(SecondGame->GetService("Workspace"));
		auto Switched = Publisher.Publish(*SecondWorld, Camera, 640, 360);
		Check(Switched->FullResync && Switched->Creates.empty(), "switching publication scope performs a full resync");
		auto Returned = Publisher.Publish(*World, Camera, 640, 360);
		Check(
			Returned->FullResync && Returned->Creates.size() == 1,
			"returning to a prior publication scope retains the consumer and performs a full resync"
		);
		SecondGame->Destroy();
		Game->Destroy();
	}

	void TestIncrementalWorldMembership() {
		using namespace gargantuan;
		ChangeJournal::Get().Clear();
		RenderDirtyAccumulator::Get().Clear();
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto InWorld = std::make_shared<Folder>();
		InWorld->SetParent(World);
		auto Nested = std::make_shared<Folder>();
		Nested->SetParent(InWorld);
		auto OutsideWorld = std::make_shared<Folder>();
		OutsideWorld->SetParent(Game);
		auto PartValue = std::make_shared<Part>();
		PartValue->SetParent(Nested);
		const auto Object = PartValue->GetObjectId();
		RenderPublisher Publisher;
		const auto Initial = Publisher.Publish(*World, RenderCameraInput{}, 64, 64);
		Check(Initial->FullResync && Initial->Creates.size() == 1 &&
			Initial->Creates.front().Item.Object == Object,
			"full resync includes a Part below nested folders in WorldRoot");
		Nested->SetParent(OutsideWorld);
		const auto Removed = Publisher.Publish(*World, RenderCameraInput{}, 64, 64);
		Check(!Removed->FullResync && Removed->Removes.size() == 1 && Removed->Removes.front().Object == Object,
			"incremental publication removes descendants transferred outside WorldRoot");
		Nested->SetParent(InWorld);
		const auto Restored = Publisher.Publish(*World, RenderCameraInput{}, 64, 64);
		Check(!Restored->FullResync && Restored->Creates.size() == 1 &&
			Restored->Creates.front().Item.Object == Object,
			"incremental publication restores the same generation below nested folders");
		PartValue->Destroy();
		const auto Destroyed = Publisher.Publish(*World, RenderCameraInput{}, 64, 64);
		Check(Destroyed->Removes.size() == 1 && Destroyed->Removes.front().Object == Object,
			"destroyed nested Part removes its generation-safe identity");
		Game->Destroy();
	}

	void TestDirtyDomainsDoNotMaskFinalState() {
		using namespace gargantuan;
		ChangeJournal::Get().Clear();
		RenderDirtyAccumulator::Get().Clear();
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto PartValue = std::make_shared<Part>();
		PartValue->SetParent(World);
		RenderDirtyAccumulator ManualDirty;
		RenderPublisher Publisher(&ManualDirty);
		const auto Initial = Publisher.Publish(*World, RenderCameraInput{}, 64, 64);
		Check(Initial->Creates.size() == 1, "manual dirty fixture starts from one published Part");
		RenderProjection Projection;
		(void)Projection.Apply(*Initial);
		PartValue->SetCFrame(CFrame(glm::vec3(13.0f, 2.0f, -4.0f)));
		ManualDirty.Mark(World->GetReplicationScopeId(), PartValue->GetObjectId(), RenderUpdateDomain::Material);
		const auto Changed = Publisher.Publish(*World, RenderCameraInput{}, 64, 64);
		Check(Initial->Creates.size() == 1 && Changed->Updates.size() == 1 &&
			Changed->Updates.front().Item.ModelMatrix[3].x == 13.0f &&
			Changed->Updates.front().Item.InverseModelMatrix[3].x !=
				Initial->Creates.front().Item.InverseModelMatrix[3].x,
			"material-only dirty hint cannot conceal a changed final transform or inverse");
		(void)Projection.Apply(*Changed);
		const auto Projected = Projection.GetObjects().find(PartValue->GetObjectId());
		Check(Projected != Projection.GetObjects().end() &&
			Projected->second.Item.ModelMatrix[3].x == 13.0f,
			"projection applies the complete final transform despite a material-only hint");
		Game->Destroy();
	}

	void TestOptionalTerrainPublicationBudget() {
		using namespace gargantuan;
		using namespace gargantuan::terrain;
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		RenderDirtyLimits Limits;
		Limits.MaximumPublicationBytes = 32 * 1024;
		RenderDirtyAccumulator Dirty(Limits);
		RenderPublisher Publisher(&Dirty);
		RenderProjection Projection;
		RenderStage Stage(World->GetObjectId());
		const auto MakeSurface = [](std::uint32_t Triangles) {
			auto Surface = std::make_shared<SurfaceMesh>();
			for (std::uint32_t Triangle = 0; Triangle < Triangles; ++Triangle) {
				const auto X = static_cast<float>(Triangle % 12);
				const auto Z = static_cast<float>(Triangle / 12);
				const SurfacePoint Normal{0.0f, 1.0f, 0.0f};
				Surface->Vertices.push_back({{X, 0.0f, Z}, Normal, 1});
				Surface->Vertices.push_back({{X, 0.0f, Z + 0.5f}, Normal, 1});
				Surface->Vertices.push_back({{X + 0.5f, 0.0f, Z}, Normal, 1});
				for (std::uint32_t Vertex = 0; Vertex < 3; ++Vertex)
					Surface->Indices.push_back(3 * Triangle + Vertex);
			}
			return Surface;
		};
		const auto MakeSceneMesh = [](RenderMeshIdentity Mesh, std::size_t VertexCount) {
			return RenderMeshCreate{Mesh, 1, 1,
				std::make_shared<const std::vector<RenderVertex>>(VertexCount),
				std::make_shared<const std::vector<std::uint32_t>>(std::vector<std::uint32_t>{0, 1, 2})};
		};
		const auto Publish = [&] {
			const auto Result = Publisher.Publish(*World, RenderCameraInput{}, 64, 64);
			(void)Projection.Apply(*Result);
			return Result;
		};
		const auto DrawsMesh = [&](RenderMeshIdentity Mesh) {
			return Projection.GetTerrainDraws().size() == 1 && Projection.GetTerrainDraws().front().Mesh == Mesh;
		};
		constexpr ChunkKey Key{-1, 0, 0};
		const std::array Chunks{ChunkPublicationCandidate{Key, MakeSurface(84), {}, true}};
		auto Prepared = Stage.Stage({}, Chunks);
		if (!Prepared) return Check(false, "publication budget fixture stages the fine mesh");
		(*Prepared)->Install(1);
		const auto Fine = Stage.Capture()->Chunks.at(Key).Resource.Mesh;
		Publisher.SetTerrainRenderState(Stage.Capture());
		(void)Publish();
		Check(DrawsMesh(Fine), "publication budget fixture starts with the exact fine draw");

		const auto &Source = Chunks.front().Visual;
		const std::array Warm{RenderVisualChange{Key, Fine, RenderVisualAction::Warm, Source, MakeSurface(60)}};
		Prepared = Stage.StageVisualDensity({}, {}, Warm);
		if (!Prepared) return Check(false, "publication budget fixture stages the optional mesh");
		(*Prepared)->Install(2);
		if (!Stage.Capture()->VisualVariants.contains(Key))
			return Check(false, "publication budget fixture admits its optional mesh");
		const auto Reduced = Stage.Capture()->VisualVariants.at(Key).Reduced.Resource.Mesh;
		const std::array Reduce{RenderVisualChange{Key, Fine, RenderVisualAction::Reduced, Source}};
		Prepared = Stage.StageVisualDensity({}, {}, Reduce);
		if (!Prepared) return Check(false, "publication budget fixture stages the reduced draw");
		(*Prepared)->Install(3);
		Publisher.SetTerrainRenderState(Stage.Capture());

		constexpr RenderMeshIdentity LargeScene{99, 1};
		Publisher.SetAssetMeshChanges({MakeSceneMesh(LargeScene, 520)}, {});
		const auto Incremental = Publish();
		Check(!Incremental->FullResync && Incremental->MeshCreates.size() == 1 &&
			Projection.GetMeshBounds(LargeScene) && !Projection.GetMeshBounds(Reduced) && DrawsMesh(Fine),
			"oversized incremental retains scene changes and binds the exact fine terrain");
		const auto Quiet = Publish();
		Check(Quiet->MeshCreates.size()==1&&Quiet->MeshRemoves.empty()&&Quiet->TerrainDraws&&
			Projection.GetMeshBounds(Reduced)&&DrawsMesh(Reduced),
			"quiet publication room readmits the unchanged legacy variant after transient scene pressure");

		constexpr RenderMeshIdentity SmallScene{100, 1};
		Publisher.SetAssetMeshChanges({MakeSceneMesh(SmallScene, 230)}, {{LargeScene}});
		Publisher.RequestFullResync();
		const auto FullFallback = Publish();
		Check(FullFallback->FullResync && FullFallback->MeshCreates.size() == 2 &&
			Projection.GetMeshBounds(SmallScene) && !Projection.GetMeshBounds(LargeScene) &&
			!Projection.GetMeshBounds(Reduced) && DrawsMesh(Fine),
			"oversized full resync preserves the current scene and includes the original fine mesh");

		Publisher.SetAssetMeshChanges({}, {{SmallScene}});
		Publisher.RequestFullResync();
		const auto FullRecovered = Publish();
		Check(FullRecovered->FullResync && FullRecovered->MeshCreates.size() == 2 &&
			Projection.GetMeshBounds(Fine) && Projection.GetMeshBounds(Reduced) &&
			!Projection.GetMeshBounds(SmallScene) && DrawsMesh(Reduced),
			"a later smaller full resync re-admits both exact current terrain identities");
		const std::array Restore{RenderVisualChange{Key, Fine, RenderVisualAction::Fine}};
		Prepared = Stage.StageVisualDensity({}, {}, Restore);
		if (!Prepared) return Check(false, "publication budget fixture restores the fine draw");
		(*Prepared)->Install(4);
		Publisher.SetTerrainRenderState(Stage.Capture());
		const auto Restored = Publish();
		Check(Restored->TerrainDraws && Restored->MeshCreates.empty() && Restored->MeshRemoves.empty() && DrawsMesh(Fine),
			"the recovered baseline permits a binding-only restoration");

		Publisher.SetAssetMeshChanges({MakeSceneMesh(LargeScene, 750)}, {});
		CheckThrows<std::length_error>([&] { (void)Publisher.Publish(*World, RenderCameraInput{}, 64, 64); },
			"a scene that exceeds the limit by itself still fails the original publication gate");
		Check(Publisher.GetLastPublicationId() == Restored->Id && DrawsMesh(Fine),
			"a hard budget failure leaves the last published terrain in place");
		Game->Destroy();
	}

	void TestHierarchicalTerrainPublicationBudget() {
		using namespace gargantuan;using namespace gargantuan::terrain;
		auto Game=std::make_shared<DataModel>();auto World=std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		RenderDirtyLimits Limits;Limits.MaximumPublicationBytes=32*1024;
		RenderDirtyAccumulator Dirty(Limits);RenderPublisher Publisher(&Dirty);RenderProjection Projection;
		const auto Surface=[](std::size_t Triangles){auto S=std::make_shared<SurfaceMesh>();
			for(std::size_t N=0;N<Triangles;++N){const auto V=std::uint32_t(S->Vertices.size());const auto X=float(N%16),Z=float(N/16);
				S->Vertices.push_back({{X,0,Z},{0,1,0},1});S->Vertices.push_back({{X,0,Z+.5f},{0,1,0},1});S->Vertices.push_back({{X+.5f,0,Z},{0,1,0},1});
				S->Indices.insert(S->Indices.end(),{V,V+1,V+2});}return S;};
		const auto Publish=[&]{const auto R=Publisher.Publish(*World,RenderCameraInput{},64,64);(void)Projection.Apply(*R);
			Check(R->Frame.TerrainPublicationAvailable&&Projection.GetFrame().TerrainPublicationAvailable&&
				Projection.GetFrame().TerrainPublicationComplete==R->Frame.TerrainPublicationComplete&&
				Projection.GetFrame().TerrainRequestedDraws==R->Frame.TerrainRequestedDraws&&
				Projection.GetFrame().TerrainChosenDraws==R->Frame.TerrainChosenDraws,"Terrain intent witness was not copied into projection");return R;};
		const auto Install=[](auto Prepared,std::uint64_t Revision,const char*Label){
			if(!Prepared)throw std::runtime_error(std::string("[Render:PublicationTest] Fixture ")+Label+
				" rejected with EditStatus="+std::to_string(static_cast<unsigned>(Prepared.error())));
			(*Prepared)->Install(Revision);};
		RenderStage Physical(World->GetObjectId()),Huge(World->GetObjectId()),Medium(World->GetObjectId());
		const std::array FineInput{ChunkPublicationCandidate{{0,0,0},Surface(4)}};
		Install(Physical.Stage({},FineInput),1,"initial physical");auto Fine=Physical.Capture();const auto OldFine=Fine->Chunks.begin()->second.Resource.Mesh;
		const std::array HugeInput{VisualTilePublicationCandidate{{4,0,0,0},Surface(1000)}};
		Install(Huge.StageVisualTiles({},HugeInput,RenderStage::MaximumBytes),1,"large hierarchy");
		const std::array MediumInput{VisualTilePublicationCandidate{{4,0,0,0},Surface(Limits.MaximumPublicationBytes/(6*sizeof(RenderVertex)))}};
		Install(Medium.StageVisualTiles({},MediumInput,RenderStage::MaximumBytes),1,"medium hierarchy");
		const auto Combine=[](const std::shared_ptr<const RenderState>&P,const std::shared_ptr<const RenderState>&V){
			auto R=P?std::make_shared<RenderState>(*P):std::make_shared<RenderState>();R->VisualTiles=V->VisualTiles;
			R->Bytes+=V->Bytes;R->AdmissionBytes+=V->AdmissionBytes;auto Draws=std::make_shared<RenderTerrainDraws>();
			for(const auto&[K,C]:R->Chunks)Draws->push_back(C.Draw);for(const auto&[K,C]:R->VisualTiles)Draws->push_back(C.Draw);
			std::ranges::sort(*Draws,{},&RenderObjectCreate::Mesh);R->Draws=std::move(Draws);return std::shared_ptr<const RenderState>(R);};
		Publisher.SetTerrainRenderState(Fine,Fine);const auto Initial=Publish();
		Check(Initial->Frame.TerrainPublicationComplete&&Initial->Frame.TerrainRequestedDraws==1&&Initial->Frame.TerrainChosenDraws==1,
			"physical-only publication is not complete");
		for(unsigned Fault=0;Fault<3;++Fault){RenderPublication Bad;Bad.Id=Initial->Id+1;Bad.BaseId=Initial->Id;Bad.Frame=Initial->Frame;
			if(Fault==0){Bad.Frame.TerrainPublicationComplete=false;Bad.Frame.TerrainChosenDraws=2;}
			if(Fault==1)Bad.Frame.TerrainRequestedDraws=2;
			if(Fault==2){Bad.Frame.TerrainPublicationComplete=false;Bad.Frame.TerrainRequestedDraws=MaximumRenderTerrainChunks+1;}
			CheckThrows<std::invalid_argument>([&]{(void)Projection.Apply(Bad);},"malformed Terrain publication witness was accepted");
			Check(Projection.GetLastPublicationId()==Initial->Id,"invalid Terrain witness mutated the projection");}
		auto Equivalent=std::make_shared<RenderState>(*Fine);Equivalent->Draws=std::make_shared<const RenderTerrainDraws>(*Fine->Draws);
		Publisher.SetTerrainRenderState(Equivalent,Fine);Check(Publish()->Frame.TerrainPublicationComplete,
			"value-equivalent independent draw vectors were mistaken for incomplete intent");
		const auto HugeId=Huge.Capture()->VisualTiles.begin()->second.Resource.Mesh;
		auto Binding=std::make_shared<RenderState>(*Huge.Capture());auto BindingDraws=std::make_shared<RenderTerrainDraws>(*Fine->Draws);
		BindingDraws->front().Material.Roughness=.123f;Binding->Draws=std::move(BindingDraws);
		Publisher.SetTerrainRenderState(Binding,Fine);const auto BindingFallback=Publish();
		Check(!BindingFallback->Frame.TerrainPublicationComplete&&BindingFallback->Frame.TerrainRequestedDraws==1&&
			BindingFallback->Frame.TerrainChosenDraws==1,"equal-count same-mesh changed binding was falsely complete after fallback");
		const auto HierarchyOnly=Combine(Fine,Huge.Capture());
		Check(HierarchyOnly->VisualVariants.empty(),"hierarchy-only fixture unexpectedly contains legacy variants");
		Publisher.SetTerrainRenderState(HierarchyOnly,Fine);const auto PureFallback=Publish();
		Check(!PureFallback->Frame.TerrainPublicationComplete&&PureFallback->Frame.TerrainRequestedDraws==2&&PureFallback->Frame.TerrainChosenDraws==1,
			"hierarchical physical fallback falsely certified requested distant Terrain");
		Check(Projection.GetTerrainDraws().size()==1&&Projection.GetTerrainDraws().front().Mesh==OldFine&&
			!Projection.GetMeshBounds(HugeId),"hierarchy without legacy variants falls back to current verified physical terrain");
		const std::array Warm{RenderVisualChange{{0,0,0},OldFine,RenderVisualAction::Warm,FineInput.front().Visual,Surface(1)}};
		Install(Physical.StageVisualDensity({}, {},Warm),2,"legacy warm");
		const std::array Reduced{RenderVisualChange{{0,0,0},OldFine,RenderVisualAction::Reduced,FineInput.front().Visual}};
		Install(Physical.StageVisualDensity({}, {},Reduced),3,"legacy selection");Fine=Physical.Capture();
		Check(!Fine->VisualVariants.empty()&&Fine->Chunks.begin()->second.Resource.Mesh!=OldFine,
			"explicit physical-family control did not select a legacy proxy");
		const auto MixedHuge=Combine(Fine,Huge.Capture());
		Publisher.SetTerrainRenderState(MixedHuge,Fine);const auto Fallback=Publish();
		Check(!Fallback->Frame.TerrainPublicationComplete,"mixed hierarchy fallback falsely certified requested draw intent");
		Check(!Fallback->FullResync&&Projection.GetTerrainDraws().size()==1&&Projection.GetTerrainDraws().front().Mesh==OldFine&&
			!Projection.GetMeshBounds(HugeId),"mixed hierarchy and legacy variants fall back to exact current physical geometry");
		const auto Quiet=Publish();Check(Quiet->MeshCreates.empty()&&Quiet->MeshRemoves.empty()&&!Quiet->TerrainDraws,
			"identical truly oversized hierarchy preserves its fine baseline without repeated publication work");
		const std::array ChangedInput{ChunkPublicationCandidate{{0,0,0},Surface(2)}};
		Install(Physical.Stage({},ChangedInput),4,"changed physical");Fine=Physical.Capture();const auto NewFine=Fine->Chunks.begin()->second.Resource.Mesh;
		Publisher.SetTerrainRenderState(MixedHuge,Fine);(void)Publish();
		Check(NewFine!=OldFine&&Projection.GetTerrainDraws().size()==1&&Projection.GetTerrainDraws().front().Mesh==NewFine&&
			!Projection.GetMeshBounds(OldFine)&&!Projection.GetFrame().TerrainPublicationComplete,"fallback follows changed physical identity even for an unchanged requested hierarchy pointer");
		Publisher.SetTerrainRenderState(Huge.Capture(),std::shared_ptr<const RenderState>{});const auto EmptyFallback=Publish();
		Check(!EmptyFallback->Frame.TerrainPublicationComplete&&EmptyFallback->Frame.TerrainRequestedDraws==1&&EmptyFallback->Frame.TerrainChosenDraws==0,
			"verified-empty fallback falsely certified a requested height draw");
		Check(Projection.GetTerrainDraws().empty()&&!Projection.GetMeshBounds(NewFine)&&!Projection.GetMeshBounds(HugeId),
			"verified-empty fallback withdraws old physical and optional terrain rather than inferring unknown data");
		{
			RenderDirtyAccumulator UnknownDirty(Limits);RenderPublisher Unknown(&UnknownDirty);Unknown.SetTerrainRenderState(Huge.Capture());
			CheckThrows<std::length_error>([&]{(void)Unknown.Publish(*World,RenderCameraInput{},64,64);},
				"unknown physical closure cannot be reinterpreted as a verified-empty hierarchy fallback");
			Check(Unknown.GetLastPublicationId()==0,"unknown fallback committed an oversized initial publication");
		}
		Publisher.SetTerrainRenderState(Fine,Fine);(void)Publish();
		const auto MixedMedium=Combine(Fine,Medium.Capture());const auto MediumId=Medium.Capture()->VisualTiles.begin()->second.Resource.Mesh;
		constexpr RenderMeshIdentity Scene{700,1};
		const auto MakeScene=[](RenderMeshIdentity Id,std::size_t Count){return RenderMeshCreate{Id,1,1,
			std::make_shared<const std::vector<RenderVertex>>(Count),std::make_shared<const std::vector<std::uint32_t>>(std::vector<std::uint32_t>{0,1,2})};};
		Publisher.SetAssetMeshChanges({MakeScene(Scene,Limits.MaximumPublicationBytes*3/(5*sizeof(RenderVertex)))},{});
		Publisher.SetTerrainRenderState(MixedMedium,Fine);const auto Pressure=Publish();
		Check(!Pressure->FullResync&&Projection.GetMeshBounds(Scene)&&!Projection.GetMeshBounds(MediumId)&&Projection.GetTerrainDraws().size()==1,
			"temporary nonterrain pressure preserves ordinary changes and exact fine fallback");
		const auto Recovery=Publish();
		Check(Recovery->Frame.TerrainPublicationComplete&&Recovery->Frame.TerrainRequestedDraws==2&&Recovery->Frame.TerrainChosenDraws==2&&
			!Recovery->FullResync&&Recovery->MeshCreates.size()==1&&Projection.GetMeshBounds(MediumId)&&Projection.GetTerrainDraws().size()==2,
			"quiet reduced publication pressure readmits the SAME immutable hierarchy without requiring full resync");
		Publisher.RequestFullResync();const auto Full=Publish();
		Check(!Full->Frame.TerrainPublicationComplete&&Full->FullResync&&Projection.GetMeshBounds(Scene)&&!Projection.GetMeshBounds(MediumId)&&Projection.GetTerrainDraws().size()==1,
			"full resync falls back transactionally while retaining current nonterrain content");
		Publisher.SetAssetMeshChanges({},{{Scene}});Publisher.RequestFullResync();const auto Recovered=Publish();
		Check(Recovered->Frame.TerrainPublicationComplete&&Recovered->FullResync&&!Projection.GetMeshBounds(Scene)&&Projection.GetMeshBounds(MediumId)&&Projection.GetTerrainDraws().size()==2,
			"full resync recovers complete hierarchy when current scene pressure shrinks");
		Publisher.SetTerrainRenderState({},std::shared_ptr<const RenderState>{});const auto Removed=Publish();
		Check(Removed->Frame.TerrainPublicationComplete&&Removed->Frame.TerrainRequestedDraws==0&&Removed->Frame.TerrainChosenDraws==0&&
			Removed->MeshRemoves.size()==2&&Projection.GetTerrainDraws().empty()&&!Projection.GetMeshBounds(NewFine)&&!Projection.GetMeshBounds(MediumId),
			"hierarchy removal uses the actual recovered delta baseline");
		constexpr RenderMeshIdentity OversizedScene{701,1};const auto Last=Publisher.GetLastPublicationId();
		Publisher.SetAssetMeshChanges({MakeScene(OversizedScene,Limits.MaximumPublicationBytes/sizeof(RenderVertex)+100)},{});
		CheckThrows<std::length_error>([&]{(void)Publisher.Publish(*World,RenderCameraInput{},64,64);},
			"hard nonterrain publication overflow still fails the original byte policy");
		Check(Publisher.GetLastPublicationId()==Last&&Projection.GetTerrainDraws().empty()&&!Projection.GetMeshBounds(OversizedScene),
			"hard failure acknowledged or installed an over-budget partial scene");
		{
			RenderDirtyAccumulator WarmDirty(Limits);RenderPublisher WarmPublisher(&WarmDirty);RenderProjection WarmProjection;RenderStage WarmStage(World->GetObjectId());
			const std::array WFine{ChunkPublicationCandidate{{0,0,0},Surface(120)}};
			Install(WarmStage.Stage({},WFine),1,"warm witness physical");const auto WId=WarmStage.Capture()->Chunks.begin()->second.Resource.Mesh;
			const auto WP=[&]{auto R=WarmPublisher.Publish(*World,RenderCameraInput{},64,64);(void)WarmProjection.Apply(*R);return R;};
			WarmPublisher.SetTerrainRenderState(WarmStage.Capture());(void)WP();
			const std::array WWarm{RenderVisualChange{{0,0,0},WId,RenderVisualAction::Warm,WFine.front().Visual,Surface(90)}};
			Install(WarmStage.StageVisualDensity({}, {},WWarm),2,"warm witness optional");
			const auto Reduced=WarmStage.Capture()->VisualVariants.begin()->second.Reduced.Resource.Mesh;
			WarmPublisher.SetAssetMeshChanges({MakeScene({702,1},Limits.MaximumPublicationBytes*3/(5*sizeof(RenderVertex)))},{});
			WarmPublisher.SetTerrainRenderState(WarmStage.Capture(),WarmStage.Capture());const auto WarmResult=WP();
			Check(!WarmProjection.GetMeshBounds(Reduced)&&WarmProjection.GetTerrainDraws().front().Mesh==WId&&
				WarmResult->Frame.TerrainPublicationComplete&&WarmResult->Frame.TerrainRequestedDraws==1&&WarmResult->Frame.TerrainChosenDraws==1,
				"resource-only legacy warm fallback with unchanged draw intent was falsely incomplete");
		}
		constexpr std::size_t MiB=1024u*1024u;
		WorldVisualPolicy Policy;Policy.Enabled=Policy.TerrainLod=Policy.HierarchicalTerrain=true;
		Policy.ResidentGeometryBudget=2*MiB;Policy.TerrainResidentGeometryBudget=MiB;
		MutationGateway Gateway;const auto Configured=Gateway.Apply(ConfigureWorldVisualsCommand{World->GetObjectId(),World->GetReplicationScopeId(),Policy},ScriptSecurityContext::ServerRuntime());
		Check(Configured.Succeeded(),"explicit publication allowance profile failed normal native mutation admission");
		WorldVisualPolicy Maximum=Policy;Maximum.ResidentGeometryBudget=256*MiB;Maximum.TerrainResidentGeometryBudget=255*MiB;
		auto Implicit=Policy;Implicit.TerrainResidentGeometryBudget=0;
		auto Historical=Maximum;Historical.TerrainResidentGeometryBudget=224*MiB;
		Check(GetCombinedTerrainRenderLimit(&Maximum)-RenderStage::MaximumBytes==255*MiB&&
			GetCombinedTerrainRenderLimit(&Historical)-RenderStage::MaximumBytes==224*MiB&&
			GetCombinedTerrainRenderLimit(&Implicit)==RenderStage::MaximumBytes&&GetCombinedTerrainRenderLimit(nullptr)==RenderStage::MaximumBytes&&
			RenderDirtyLimits{}.MaximumPublicationBytes==64*MiB,"publication calibration changed legacy base or escaped selected/historical Terrain shares");
		RenderDirtyAccumulator CalibratedDirty(Limits);RenderPublisher Calibrated(&CalibratedDirty);RenderProjection CalibratedProjection;
		Check(Huge.Capture()->AdmissionBytes<Policy.GetTerrainResidentGeometryBudget(),"calibration input exceeds admitted optional allowance");
		Calibrated.SetTerrainRenderState(Huge.Capture(),std::shared_ptr<const RenderState>{});
		const auto Large=Calibrated.Publish(*World,RenderCameraInput{},64,64);(void)CalibratedProjection.Apply(*Large);
		Check(Large->Frame.TerrainPublicationComplete&&Large->Frame.TerrainRequestedDraws==1&&Large->Frame.TerrainChosenDraws==1&&
			CalibratedProjection.GetMeshBounds(HugeId),"explicit admitted Terrain allowance did not carry above-base geometry completely");
		const auto CalibratedId=Calibrated.GetLastPublicationId();
		Calibrated.SetAssetMeshChanges({MakeScene({703,1},Limits.MaximumPublicationBytes/sizeof(RenderVertex)+100)},{});
		CheckThrows<std::length_error>([&]{(void)Calibrated.Publish(*World,RenderCameraInput{},64,64);},
			"optional publication extension admitted nonterrain base payload above its original budget");
		Check(Calibrated.GetLastPublicationId()==CalibratedId&&CalibratedProjection.GetMeshBounds(HugeId),
			"base overflow under explicit policy advanced or damaged the accepted complete projection");
		Game->Destroy();
	}

	void TestDirtyAccumulatorBoundsAndConsumers() {
		using namespace gargantuan;
		RenderDirtyLimits Limits;
		Limits.MaximumScopes = 2;
		Limits.MaximumConsumers = 2;
		Limits.MaximumDistinctObjects = 2;
		Limits.MaximumDeformableBytes = 64;
		Limits.MaximumUiBytes = 64;
		Limits.MaximumPublicationBytes = 4096;
		RenderDirtyAccumulator Accumulator(Limits);
		const ObjectId Scope{100, 1};
		const auto FirstConsumer = Accumulator.CreateConsumer();
		const auto SecondConsumer = Accumulator.CreateConsumer();

		for (std::size_t Index = 0; Index < 100; ++Index)
			Accumulator.Mark(Scope, {1, 1}, RenderUpdateDomain::Transform);
		auto FirstCapture = Accumulator.Capture(Scope, FirstConsumer);
		auto SecondCapture = Accumulator.Capture(Scope, SecondConsumer);
		Check(
			FirstCapture.Records.size() == 1 && SecondCapture.Records.size() == 1 &&
			Accumulator.GetPendingObjectCount(Scope) == 1,
			"raw mutation volume coalesces independently for multiple render consumers"
		);
		Accumulator.Acknowledge(FirstCapture);
		Check(
			Accumulator.GetPendingObjectCount(Scope) == 1,
			"one renderer acknowledgement does not starve another active renderer"
		);
		Accumulator.Acknowledge(SecondCapture);
		Check(Accumulator.GetPendingObjectCount(Scope) == 0, "successful acknowledgement clears consumed state");

		Accumulator.Mark(Scope, {1, 1}, RenderUpdateDomain::Transform);
		auto FailedBuildCapture = Accumulator.Capture(Scope, FirstConsumer);
		auto RetriedCapture = Accumulator.Capture(Scope, FirstConsumer);
		Check(
			FailedBuildCapture.Records.size() == 1 && RetriedCapture.Records.size() == 1,
			"an unacknowledged failed publication preserves dirty state for retry"
		);
		Accumulator.Acknowledge(RetriedCapture);

		Accumulator.Mark(Scope, {1, 1}, RenderUpdateDomain::Transform);
		Accumulator.Mark(Scope, {2, 1}, RenderUpdateDomain::Transform);
		Accumulator.Mark(Scope, {3, 1}, RenderUpdateDomain::Transform);
		auto DistinctOverflow = Accumulator.Capture(Scope, FirstConsumer);
		Check(
			DistinctOverflow.FullResyncRequired && DistinctOverflow.Records.size() == 2,
			"distinct-object safety limit requests full resync without partial third-object publication"
		);

		Accumulator.Clear();
		Accumulator.Mark(Scope, {1, 1}, RenderUpdateDomain::DeformableVertices, 65);
		Accumulator.MarkUi(Scope, 65);
		auto ByteOverflow = Accumulator.Capture(Scope, FirstConsumer);
		Check(
			ByteOverflow.FullResyncRequired && ByteOverflow.UiDirty,
			"deformable and UI dirty-byte safety limits request full resync"
		);

		Accumulator.Clear();
		Accumulator.Mark(Scope, {2, 1}, RenderUpdateDomain::Material);
		Accumulator.Mark(Scope, {1, 1}, RenderUpdateDomain::Transform);
		auto Ordered = Accumulator.Capture(Scope, FirstConsumer);
		Check(
			Ordered.Records.size() == 2 && Ordered.Records[0].Object == ObjectId{1, 1} &&
			Ordered.Records[1].Object == ObjectId{2, 1},
			"dirty publication ordering is deterministic by generation-safe ObjectId"
		);
		Check(
			RenderDirtyAccumulator::Classify(PropertyUpdatedChange{"Name", std::string("Ignored"), false}) ==
				RenderUpdateDomain::None,
			"semantic classification ignores non-render properties"
		);

		CheckThrows<std::length_error>(
			[&] { (void)Accumulator.CreateConsumer(); },
			"render dirty consumer identities are bounded with the configured scope budget"
		);
		Accumulator.Clear();
		const ObjectId SecondScope{101, 1};
		const ObjectId OverflowScope{102, 1};
		Accumulator.Mark(Scope, {1, 1}, RenderUpdateDomain::Transform);
		Accumulator.Mark(SecondScope, {2, 1}, RenderUpdateDomain::Transform);
		auto ScopeOverflow = Accumulator.Capture(OverflowScope, FirstConsumer);
		Check(
			ScopeOverflow.FullResyncRequired && Accumulator.GetPendingObjectCount(OverflowScope) == 0,
			"scope exhaustion requests global recovery without allocating an unbounded scope"
		);
		Accumulator.Acknowledge(ScopeOverflow);
		auto OtherConsumerRecovery = Accumulator.Capture(Scope, SecondConsumer);
		Check(
			OtherConsumerRecovery.FullResyncRequired,
			"one consumer cannot clear another consumer's global recovery epoch"
		);
		Accumulator.Acknowledge(OtherConsumerRecovery);
		auto Recovered = Accumulator.Capture(Scope, FirstConsumer);
		Check(!Recovered.FullResyncRequired, "global recovery completes after every live consumer acknowledges it");
		Accumulator.ReleaseConsumer(FirstConsumer);
		Accumulator.ReleaseConsumer(SecondConsumer);
	}

	void TestDelayedRecoveryReceipt() {
		using namespace gargantuan;
		const ObjectId World{101, 1}, Secondary{102, 1}, Outside{103, 1};
		for (const bool Global : {false, true}) {
			RenderDirtyLimits Limits;
			Limits.MaximumScopes = 2;
			RenderDirtyAccumulator Dirty(Limits);
			const auto Fast = Dirty.CreateConsumer(), Late = Dirty.CreateConsumer(), Exact = Dirty.CreateConsumer();
			for (const auto Reader : {Fast, Late, Exact}) {
				Dirty.Acknowledge(Dirty.Capture(World, Reader));
				Dirty.Acknowledge(Dirty.Capture(Secondary, Reader));
			}
			if (Global) Dirty.Mark(Outside, {8, 1}, RenderUpdateDomain::Transform);
			else Dirty.RequestFullResync(World, "lost detail");
			const auto Before = Dirty.Capture(World, Late);
			Dirty.Acknowledge(Dirty.Capture(World, Fast));
			Dirty.Mark(World, {1, 1}, RenderUpdateDomain::Transform);
			const auto Through = Dirty.Capture(World, Exact);
			Dirty.MarkUi(World, 77);
			const auto Advanced = Dirty.Capture(World, Fast);
			Check(Before.FullResyncRequired && Through.FullResyncRequired && !Advanced.FullResyncRequired &&
				Advanced.Records.size() == 1 && Advanced.UiDirty, "delayed repair fixture covers both kinds of loss");
			Dirty.Acknowledge(Advanced);
			Check(Dirty.GetPendingObjectCount(World) == 0, "readers awaiting recovery still release object detail");
			Dirty.Acknowledge(Before);
			const auto Retry = Dirty.Capture(World, Late);
			Check(Retry.FullResyncRequired && Retry.UiDirty && Retry.Records.empty(),
				Global ? "late global repair missed an evicted transform" : "late local repair missed an evicted transform");
			Dirty.Acknowledge(Through);
			const auto UiOnly = Dirty.Capture(World, Exact);
			Check(!UiOnly.FullResyncRequired && UiOnly.UiDirty && UiOnly.EstimatedUiBytes == 77,
				"an exact transform receipt can still consume the later retained UI change");
			Dirty.Acknowledge(UiOnly);
			Dirty.Acknowledge(Retry);
			Dirty.Acknowledge(Before);
			const auto Settled = Dirty.Capture(World, Late);
			Check(!Settled.FullResyncRequired && !Settled.UiDirty && Settled.Records.empty(),
				"the old acknowledgement cannot undo the second repair");
			Check(Dirty.Capture(Secondary, Late).FullResyncRequired == Global,
				"repair of one world leaves other recovery obligations alone");
		}
	}

	void TestRepeatedDirtyLoss() {
		using namespace gargantuan;
		RenderDirtyLimits Limits;
		Limits.MaximumScopes = 1;
		Limits.MaximumDistinctObjects = 2;
		Limits.MaximumDiagnostics = 1;
		RenderDirtyAccumulator Dirty(Limits);
		const ObjectId Scope{100, 1};
		const auto Fast = Dirty.CreateConsumer();
		const auto Slow = Dirty.CreateConsumer();
		(void)Dirty.Capture(Scope, Slow);
		const auto Mark = [&](std::uint32_t Slot) {
			Dirty.Mark(Scope, {Slot, 1}, RenderUpdateDomain::Transform);
		};
		Mark(1);
		Mark(2);
		Mark(3);
		const auto First = Dirty.Capture(Scope, Fast);
		Mark(4);
		Dirty.Acknowledge(First);
		const auto Second = Dirty.Capture(Scope, Fast);
		Check(First.FullResyncRequired && Second.FullResyncRequired &&
			Second.CaptureVersion > First.CaptureVersion && Second.Diagnostics.size() == 1,
			"a loss during capture survives the previous acknowledgement and diagnostic cap");
		Dirty.Acknowledge(Second);
		Check(!Dirty.GetPendingObjectCount(Scope), "a stalled reader awaiting recovery pinned old detail");
		Mark(5);
		const auto Incremental = Dirty.Capture(Scope, Fast);
		Check(!Incremental.FullResyncRequired && Incremental.Records.size() == 1 &&
			Incremental.Records.front().Object == ObjectId{5, 1}, "recovered reader missed the next movement");
		Dirty.Acknowledge(Incremental);
		const auto Late = Dirty.Capture(Scope, Slow);
		Check(Late.FullResyncRequired && Late.Records.empty(), "slow reader lost its rebuild requirement");

		Dirty.RequestFullResync(Scope, "second recovery while another consumer is behind");
		Dirty.Acknowledge(Late);
		const auto Retry = Dirty.Capture(Scope, Fast);
		Check(Retry.FullResyncRequired && Dirty.Capture(Scope, Slow).FullResyncRequired,
			"an earlier acknowledgement masked a second loss");
		Mark(6);
		Dirty.Acknowledge(Retry);
		Dirty.Acknowledge(Dirty.Capture(Scope, Slow));
		const auto Newer = Dirty.Capture(Scope, Fast);
		Check(!Newer.FullResyncRequired && Newer.Records.size() == 1 && Newer.Records.front().Object == ObjectId{6, 1},
			"recovery reclaimed a write newer than the successful capture");
		Dirty.Acknowledge(Newer);

		const ObjectId Other{200, 1};
		Dirty.Mark(Other, {1, 1}, RenderUpdateDomain::Transform);
		const auto Global = Dirty.Capture(Scope, Fast);
		Dirty.Acknowledge(Global);
		Dirty.Mark(Other, {2, 1}, RenderUpdateDomain::Transform);
		const auto Repeated = Dirty.Capture(Scope, Fast);
		Check(Global.FullResyncRequired && Repeated.FullResyncRequired &&
			Repeated.GlobalCaptureVersion > Global.GlobalCaptureVersion, "a waiting reader masked a new global loss");
		Dirty.ReleaseConsumer(Slow);
		Dirty.Acknowledge(Repeated);
		Check(!Dirty.Capture(Scope, Fast).FullResyncRequired, "releasing the last lagging reader prevented recovery");
		Dirty.ReleaseConsumer(Fast);
	}

	void TestDirtyByteRecovery() {
		using namespace gargantuan;
		RenderDirtyAccumulator Dirty;
		const ObjectId Scope{100, 1};
		const auto Reader = Dirty.CreateConsumer();
		const auto Vertices = RenderUpdateDomain::DeformableVertices;
		const auto Maximum = std::numeric_limits<std::size_t>::max();
		Dirty.Mark(Scope, {1, 1}, Vertices, Maximum - 7);
		Dirty.Mark(Scope, {2, 1}, Vertices, 20);
		const auto Saturated = Dirty.Capture(Scope, Reader);
		Check(Saturated.FullResyncRequired && Saturated.EstimatedDeformableBytes == Maximum, "estimate wrapped");
		Dirty.Mark(Scope, {2, 1}, Vertices, 40);
		Dirty.Acknowledge(Saturated);
		const auto Retained = Dirty.Capture(Scope, Reader);
		Check(Retained.FullResyncRequired && Retained.Records.size() == 1 && Retained.EstimatedDeformableBytes == 40,
			"old acknowledgement corrupted the estimate for newer deformable vertices");
		Dirty.Acknowledge(Retained);
		Dirty.Mark(Scope, {1, 1}, Vertices, 64);
		Dirty.Mark(Scope, {1, 1}, Vertices, 32);
		Dirty.Mark(Scope, {1, 1}, RenderUpdateDomain::Transform);
		const auto Normal = Dirty.Capture(Scope, Reader);
		Check(!Normal.FullResyncRequired && Normal.EstimatedDeformableBytes == 32,
			"recovery must restore normal replacement and coalescing");
		Dirty.ReleaseConsumer(Reader);
	}

	void TestGlobalRecoveryPerScope() {
		using namespace gargantuan;
		RenderDirtyLimits Limits;
		Limits.MaximumScopes = 2;
		RenderDirtyAccumulator Dirty(Limits);
		const ObjectId First{100, 1}, Second{200, 1}, Third{300, 1};
		const auto Reader = Dirty.CreateConsumer();
		Dirty.Acknowledge(Dirty.Capture(First, Reader));
		Dirty.Acknowledge(Dirty.Capture(Second, Reader));
		Dirty.Mark(Third, {1, 1}, RenderUpdateDomain::Transform);
		const auto Recovery = Dirty.Capture(First, Reader);
		Check(Recovery.FullResyncRequired, "global failure did not reach the first scope");
		Dirty.Acknowledge(Recovery);
		const auto Pending = Dirty.Capture(Second, Reader);
		Check(!Dirty.Capture(First, Reader).FullResyncRequired && Pending.FullResyncRequired,
			"one world cleared a shared consumer's rebuild obligation in another world");
		Dirty.Acknowledge(Pending);
		Check(!Dirty.Capture(Second, Reader).FullResyncRequired, "second scope could not recover");
		Dirty.ReleaseConsumer(Reader);
	}

	void TestCaughtUpDirtyReader() {
		using namespace gargantuan;
		RenderDirtyLimits Limits;
		Limits.MaximumScopes = 1;
		RenderDirtyAccumulator Dirty(Limits);
		const auto Fast = Dirty.CreateConsumer(), Slow = Dirty.CreateConsumer();
		const ObjectId Scope{100, 1};
		Dirty.Acknowledge(Dirty.Capture(Scope, Slow));
		for (unsigned Index = 1; Index <= 256; ++Index)
			Dirty.Mark(Scope, {Index, 1}, RenderUpdateDomain::DeformableVertices, 8);
		Dirty.Acknowledge(Dirty.Capture(Scope, Fast));
		const auto Quiet = Dirty.Capture(Scope, Fast);
		Check(Quiet.Records.empty() && Quiet.Records.capacity() == 0 && Quiet.EstimatedDeformableBytes == 2048 &&
			!Quiet.FullResyncRequired && Dirty.GetPendingObjectCount(Scope) == 256,
			"a caught-up reader must preserve estimates without reserving the other reader's records");
		Dirty.Acknowledge(Quiet);
		Dirty.Mark(Scope, {255, 1}, RenderUpdateDomain::Transform);
		const auto Single = Dirty.Capture(Scope, Fast);
		Check(Single.Records.size() == 1 && Single.Records.capacity() < 256 &&
			Single.Records.front().Object == ObjectId{255, 1}, "incremental capacity followed the slow reader");
		Dirty.Acknowledge(Single);
		Dirty.MarkUi(Scope, 12);
		const auto Ui = Dirty.Capture(Scope, Fast);
		Check(Ui.UiDirty && Ui.Records.empty() && Ui.EstimatedUiBytes == 12, "UI-only state was skipped");
		Dirty.Acknowledge(Ui);
		const auto Backlog = Dirty.Capture(Scope, Slow);
		Check(Backlog.UiDirty && Backlog.Records.size() == 256, "slow reader lost its outstanding records");
		Dirty.Acknowledge(Backlog);
		Check(Dirty.GetPendingObjectCount(Scope) == 0, "retained objects survived both acknowledgements");
		Dirty.Mark({200, 1}, {1, 1}, RenderUpdateDomain::Transform);
		Check(Dirty.Capture(Scope, Fast).FullResyncRequired, "no new local version hid a global failure");
		Dirty.ReleaseConsumer(Fast);
		Dirty.ReleaseConsumer(Slow);
	}

	void TestDirtySubscriptionReentry() {
		using namespace gargantuan;
		const ObjectId Scope{100, 1}, Other{200, 1}, Part{1, 1};
		RenderDirtyLimits Limits;
		Limits.MaximumScopes = 1;
		RenderDirtyAccumulator Dirty(Limits);
		const auto Reader = Dirty.CreateConsumer();
		for (bool Clear : {false, true}) {
			for (int Index = 0; Index < 5; ++Index) Dirty.Mark(Scope, Part, RenderUpdateDomain::Transform);
			const auto Late = Dirty.Capture(Scope, Reader);
			if (Clear) Dirty.Clear();
			else Dirty.ReleaseConsumer(Reader, Scope);
			Dirty.Acknowledge(Dirty.Capture(Scope, Reader));
			Dirty.Mark(Scope, Part, RenderUpdateDomain::Material);
			Dirty.MarkUi(Scope, 16);
			Dirty.Acknowledge(Late);
			const auto Newer = Dirty.Capture(Scope, Reader);
			Check(Newer.Records.size() == 1 && Newer.Records.front().Domains == RenderUpdateDomain::Material &&
				Newer.UiDirty, "a delayed receipt consumed changes from a new subscription");
			Dirty.Acknowledge(Newer);
		}
		const auto Overflow = Dirty.Capture(Other, Reader);
		Check(Overflow.FullResyncRequired, "scope limit requires independent recovery");
		Dirty.Clear();
		Dirty.Mark(Scope, Part, RenderUpdateDomain::Transform);
		Dirty.Mark(Other, Part, RenderUpdateDomain::Transform);
		Dirty.Acknowledge(Overflow);
		const auto Pending = Dirty.Capture(Scope, Reader);
		Check(Pending.FullResyncRequired && Pending.GlobalCaptureVersion > Overflow.GlobalCaptureVersion,
			"a late scope overflow receipt hid a global loss after clear");
		Dirty.ReleaseConsumer(Reader);
	}

	void TestSingleObjectBatchDirtyParity() {
		using namespace gargantuan;
		RenderDirtyAccumulator Ordinary;
		RenderDirtyAccumulator Batched;
		const ObjectId Scope{900, 1};
		const ObjectId Object{901, 1};
		const auto OrdinaryFast = Ordinary.CreateConsumer();
		const auto OrdinarySlow = Ordinary.CreateConsumer();
		const auto BatchedFast = Batched.CreateConsumer();
		const auto BatchedSlow = Batched.CreateConsumer();
		std::vector<std::pair<ObjectId, ChangePayload>> Changes{
			{Object, ObjectCreatedChange{"Part"}},
			{Object, PropertyUpdatedChange{"CFrame", WireCFrame{{0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1}}, true}},
			{Object, PropertyUpdatedChange{"Color", WireColor3{1, 0, 0}, true}},
			{Object, ObjectReparentedChange{ObjectId{902, 1}}},
			{Object, ObjectDestroyedChange{}},
		};
		for (const auto &[RecordObject, Payload] : Changes) Ordinary.RecordChange(Scope, RecordObject, Payload);
		Batched.SetProfilingEnabled(true);
		Batched.RecordBatch(Scope, Changes);
		const auto Profile = Batched.GetProfile();
		Check(Profile.ClassificationCalls == Changes.size() && Profile.AccumulationCalls == 1,
			"single-object batch classifies every event and performs one dirty accumulation");
		const auto OrdinaryFirst = Ordinary.Capture(Scope, OrdinaryFast);
		const auto OrdinarySecond = Ordinary.Capture(Scope, OrdinarySlow);
		const auto BatchedFirst = Batched.Capture(Scope, BatchedFast);
		const auto BatchedSecond = Batched.Capture(Scope, BatchedSlow);
		Check(OrdinaryFirst.Records.size() == 1 && OrdinarySecond.Records.size() == 1 &&
			BatchedFirst.Records.size() == 1 && BatchedSecond.Records.size() == 1 &&
			OrdinaryFirst.Records[0].Object == BatchedFirst.Records[0].Object &&
			OrdinaryFirst.Records[0].Domains == BatchedFirst.Records[0].Domains &&
			OrdinarySecond.Records[0].Domains == BatchedSecond.Records[0].Domains &&
			!OrdinaryFirst.FullResyncRequired && !BatchedFirst.FullResyncRequired,
			"create, property, reparent, and destroy union to the same final render domains");
		Ordinary.Acknowledge(OrdinaryFirst);
		Batched.Acknowledge(BatchedFirst);
		Check(Ordinary.GetPendingObjectCount(Scope) == 1 && Batched.GetPendingObjectCount(Scope) == 1,
			"fast consumer acknowledgement retains work for a slow consumer");
		Ordinary.RecordChange(Scope, Object, PropertyUpdatedChange{"CFrame", WireCFrame{}, true});
		Batched.RecordChange(Scope, Object, PropertyUpdatedChange{"CFrame", WireCFrame{}, true});
		Ordinary.Acknowledge(OrdinarySecond);
		Batched.Acknowledge(BatchedSecond);
		const auto OrdinaryAgain = Ordinary.Capture(Scope, OrdinaryFast);
		const auto BatchedAgain = Batched.Capture(Scope, BatchedFast);
		Check(OrdinaryAgain.Records.size() == 1 && BatchedAgain.Records.size() == 1 &&
			OrdinaryAgain.Records[0].Domains == BatchedAgain.Records[0].Domains,
			"later dirty publication survives acknowledgement of an older batch capture");
		Ordinary.Acknowledge(OrdinaryAgain);
		Batched.Acknowledge(BatchedAgain);
		Ordinary.Acknowledge(Ordinary.Capture(Scope, OrdinarySlow));
		Batched.Acknowledge(Batched.Capture(Scope, BatchedSlow));
		Check(Ordinary.GetPendingObjectCount(Scope) == 0 && Batched.GetPendingObjectCount(Scope) == 0,
			"both consumers acknowledge the latest version and release pending dirty state");

		const ObjectId Other{903, 1};
		std::vector<std::pair<ObjectId, ChangePayload>> Mixed{
			{Object, PropertyUpdatedChange{"CFrame", WireCFrame{}, true}},
			{Other, PropertyUpdatedChange{"Color", WireColor3{0, 1, 0}, true}},
		};
		for (const auto &[RecordObject, Payload] : Mixed) Ordinary.RecordChange(Scope, RecordObject, Payload);
		Batched.RecordBatch(Scope, Mixed);
		const auto OrdinaryMixed = Ordinary.Capture(Scope, OrdinaryFast);
		const auto BatchedMixed = Batched.Capture(Scope, BatchedFast);
		Check(OrdinaryMixed.Records.size() == 2 && BatchedMixed.Records.size() == 2 &&
			OrdinaryMixed.Records[0].Object == BatchedMixed.Records[0].Object &&
			OrdinaryMixed.Records[0].Domains == BatchedMixed.Records[0].Domains &&
			OrdinaryMixed.Records[1].Object == BatchedMixed.Records[1].Object &&
			OrdinaryMixed.Records[1].Domains == BatchedMixed.Records[1].Domains,
			"mixed-object batch retains ordinary per-object dirty capture semantics");
		RenderDirtyAccumulator Scoped;
		const auto ScopedConsumer = Scoped.CreateConsumer();
		const ObjectId OtherScope{904, 1};
		Scoped.RecordBatch(Scope, Changes);
		Scoped.RecordBatch(OtherScope, Changes);
		const auto FirstScope = Scoped.Capture(Scope, ScopedConsumer);
		const auto SecondScope = Scoped.Capture(OtherScope, ScopedConsumer);
		Check(FirstScope.Records.size() == 1 && SecondScope.Records.size() == 1 &&
			FirstScope.Records[0].Domains == SecondScope.Records[0].Domains,
			"batch dirty domains remain scoped to each authoritative world");
		Scoped.Acknowledge(FirstScope);
		Check(Scoped.GetPendingObjectCount(Scope) == 0 &&
			Scoped.GetPendingObjectCount(OtherScope) == 1,
			"one scope acknowledgement cannot retire another scope's pending batch");
		Scoped.Acknowledge(SecondScope);
	}

	gargantuan::RenderPublication MakeMeshLookupCohort(std::size_t Count) {
		using namespace gargantuan;
		RenderPublication Publication{.Id = 1, .FullResync = true, .Frame = MakeFrame()};
		auto Vertices = std::make_shared<const std::vector<RenderVertex>>(std::vector<RenderVertex>(3));
		auto FineIndices = std::make_shared<const std::vector<std::uint32_t>>(
			std::initializer_list<std::uint32_t>{0, 1, 2, 0, 2, 1});
		auto CoarseIndices = std::make_shared<const std::vector<std::uint16_t>>(
			std::initializer_list<std::uint16_t>{0, 1, 2});
		auto Draws = std::make_shared<RenderTerrainDraws>();
		for (std::size_t Index = 0; Index < Count; ++Index) {
			const RenderMeshIdentity Fine{2 * Index + 1, 1, RenderMeshDomain::Terrain};
			const RenderMeshIdentity Coarse{2 * Index + 2, 1, RenderMeshDomain::Terrain};
			Publication.MeshCreates.push_back({Fine, 2, 3, Vertices, FineIndices,
				{glm::vec3(-1), glm::vec3(1)}});
			RenderMeshCreate Reduced{Coarse, 5, 7, Vertices, {}, {glm::vec3(-1), glm::vec3(1)}};
			Reduced.Indices16 = CoarseIndices;
			Publication.MeshCreates.push_back(std::move(Reduced));
			auto Primitives = std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(
				std::initializer_list<RenderPrimitiveMaterialState>{{0, 6, {}}});
			auto Variants = std::make_shared<const std::vector<RenderGeometryVariant>>(
				std::initializer_list<RenderGeometryVariant>{{Coarse, 5, 7,
					std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(
						std::initializer_list<RenderPrimitiveMaterialState>{{0, 3, {}}}), 12, 10}});
			Draws->push_back({MakeItem({9001, 1}), Fine, {}, true, Primitives, Variants});
		}
		// Draw order is canonical, but create order deliberately is not.
		std::ranges::reverse(Publication.MeshCreates);
		Publication.TerrainDraws = std::move(Draws);
		return Publication;
	}

	void TestPublicationMeshLookupContracts() {
		using namespace gargantuan;
		RenderProjection Projection;
		auto Initial = MakeMeshLookupCohort(2);
		const auto First = Projection.Apply(Initial);
		Check(First.MeshesCreated == 4 && Projection.GetTerrainDraws().size() == 2 &&
			Projection.GetTerrainDraws().front().Primitives == Initial.TerrainDraws->front().Primitives,
			"unsorted create lookup preserves exact bindings and shared immutable ranges");
		const auto Reject = [&](const RenderPublication &Publication, std::string_view Expected) {
			const auto Id = Projection.GetLastPublicationId();
			const auto Count = Projection.GetMeshCount();
			const auto Draws = Projection.GetTerrainDraws();
			bool Rejected = false;
			try { (void)Projection.Apply(Publication); }
			catch (const std::invalid_argument &Error) { Rejected = true;
				Check(Error.what() == Expected, "mesh lookup retains original validation rejection ordering"); }
			Check(Rejected && Projection.GetLastPublicationId() == Id && Projection.GetMeshCount() == Count &&
				Projection.GetTerrainDraws().size() == Draws.size() &&
				Projection.GetTerrainDraws().front().Mesh == Draws.front().Mesh &&
				Projection.GetTerrainDraws().front().GeometryVariants == Draws.front().GeometryVariants,
				"malformed indexed publication is atomically rejected before projection mutation");
		};
		const RenderMeshIdentity Coarse{2, 1, RenderMeshDomain::Terrain};
		auto RevisedDraws = std::make_shared<RenderTerrainDraws>(*Initial.TerrainDraws);
		auto RevisedVariants = std::make_shared<std::vector<RenderGeometryVariant>>(*RevisedDraws->front().GeometryVariants);
		RevisedVariants->front().VertexRevision = 8;
		RevisedDraws->front().GeometryVariants = RevisedVariants;
		RenderPublication Update{.Id = 2, .BaseId = 1, .Frame = MakeFrame()};
		Update.MeshVertexUpdates.push_back({Coarse, 8, 0,
			std::make_shared<const std::vector<RenderVertex>>(3), {glm::vec3(-2), glm::vec3(2)}});
		Update.TerrainDraws = Initial.TerrainDraws;
		Reject(Update, "Render publication contains an invalid terrain chunk"); // old variant revision
		Update.TerrainDraws = RevisedDraws;
		auto DuplicateUpdate = Update;
		DuplicateUpdate.MeshVertexUpdates.push_back(Update.MeshVertexUpdates.front());
		Reject(DuplicateUpdate, "Render publication mesh update is invalid");
		auto Conflicting = Update;
		Conflicting.MeshRemoves.push_back({Coarse});
		Reject(Conflicting, "Render publication mesh update is invalid");
		auto OutOfRange = MakeMeshLookupCohort(2);
		OutOfRange.Id = 2;
		OutOfRange.MeshCreates.front().Indices16 = std::make_shared<const std::vector<std::uint16_t>>(
			std::initializer_list<std::uint16_t>{0, 1, 3});
		Reject(OutOfRange, "Render publication rejects out-of-range mesh indices");
		auto DuplicateCreate = MakeMeshLookupCohort(2);
		DuplicateCreate.Id = 2;
		DuplicateCreate.MeshCreates.push_back(DuplicateCreate.MeshCreates.front());
		Reject(DuplicateCreate, "Render publication mesh creation is invalid");
		const auto Changed = Projection.Apply(Update);
		Check(Changed.MeshesUpdated == 1 && Projection.GetTerrainDraws().front().GeometryVariants == RevisedVariants,
			"same-call update revision overrides retained mesh revision in exact variant validation");

		RenderPublication Retained{.Id = 3, .BaseId = 2, .Frame = MakeFrame()};
		Retained.TerrainDraws = RevisedDraws;
		(void)Projection.Apply(Retained);
		Check(Projection.GetLastPublicationId() == 3, "fresh empty lookup table resolves retained revisions on the next call");
		RenderPublication Remove{.Id = 4, .BaseId = 3, .Frame = MakeFrame()};
		Remove.MeshRemoves.push_back({Coarse});
		Reject(Remove, "Render publication removes a bound terrain mesh");
		auto Detached = std::make_shared<RenderTerrainDraws>(*RevisedDraws);
		Detached->front().GeometryVariants.reset();
		Remove.TerrainDraws = Detached;
		const auto Removed = Projection.Apply(Remove);
		Check(Removed.MeshesRemoved == 1 && Projection.GetMeshCount() == 3,
			"atomic binding replacement permits exact variant removal");

		auto Resync = MakeMeshLookupCohort(2);
		Resync.Id = 5;
		// A new full state with the SAME identities has different index counts and
		// revisions. Lookup must use this publication, never a retained old mesh.
		for (auto &Mesh : Resync.MeshCreates) if (Mesh.Mesh.Slot % 2 == 0) {
			Mesh.TopologyRevision = 9; Mesh.VertexRevision = 10; Mesh.Indices16.reset();
			Mesh.Indices = std::make_shared<const std::vector<std::uint32_t>>(
				std::initializer_list<std::uint32_t>{0, 1, 2, 2, 1, 0});
		}
		auto ResyncDraws = std::make_shared<RenderTerrainDraws>(*Resync.TerrainDraws);
		for (auto &Draw : *ResyncDraws) {
			auto Variants = std::make_shared<std::vector<RenderGeometryVariant>>(*Draw.GeometryVariants);
			Variants->front().TopologyRevision = 9; Variants->front().VertexRevision = 10;
			Variants->front().Primitives = std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(
				std::initializer_list<RenderPrimitiveMaterialState>{{0, 6, {}}});
			Draw.GeometryVariants = std::move(Variants);
		}
		Resync.TerrainDraws = ResyncDraws;
		auto Missing = Resync;
		std::erase_if(Missing.MeshCreates, [](const auto &Mesh) { return Mesh.Mesh.Slot == 4; });
		Reject(Missing, "Render publication contains an invalid terrain chunk");
		const auto Replaced = Projection.Apply(Resync);
		Check(Replaced.MeshesCreated == 4 && Replaced.MeshesRemoved == 3 && Projection.GetMeshCount() == 4 &&
			Projection.GetTerrainDraws().front().GeometryVariants == ResyncDraws->front().GeometryVariants,
			"full resync uses exact newly created counts/revisions and replaces the old projection");
		RenderPublication Empty{.Id = 6, .FullResync = true, .Frame = MakeFrame()};
		(void)Projection.Apply(Empty);
		Check(Projection.GetMeshCount() == 0 && Projection.GetTerrainDraws().empty(),
			"empty full resync releases all indexed mesh and binding state");
	}

	void MeasurePublicationMeshLookupCohorts() {
		using namespace gargantuan;
		for (const std::size_t Count : {128u, 512u, 1024u}) {
			auto Publication = MakeMeshLookupCohort(Count);
			RenderProjection Projection;
			std::uint64_t Validation = 0, Mutation = 0;
			const auto Start = std::chrono::steady_clock::now();
			for (std::uint64_t Round = 1; Round <= 4; ++Round) {
				Publication.Id = Round;
				const auto Changes = Projection.Apply(Publication);
				Validation += Changes.ValidationNanoseconds; Mutation += Changes.MutationNanoseconds;
				Check(Changes.MeshesCreated == 2 * Count && Projection.GetMeshCount() == 2 * Count &&
					Projection.GetTerrainDraws().size() == Count,
					"bounded large cohort admits every exact fine/variant binding");
			}
			const auto Elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - Start).count();
			std::cout << "[Render:MeshLookupMeasure] Draws=" << Count << " Creates=" << 2 * Count <<
				" Rounds=4 ValidationNs=" << Validation << " MutationNs=" << Mutation << " ElapsedNs=" << Elapsed << '\n';
		}
	}

	void TestAnimationPaletteContracts() {
		using namespace gargantuan;
		const ObjectId Object{30, 1};
		const RenderMeshIdentity SourceMesh{30, 1};
		auto Vertices = std::make_shared<const std::vector<RenderVertex>>(std::vector<RenderVertex>(3));
		auto Indices = std::make_shared<const std::vector<std::uint32_t>>(
			std::vector<std::uint32_t>{0, 1, 2});
		auto Influences = std::make_shared<std::vector<RenderSkinInfluence>>(3);
		for (std::size_t Index = 0; Index < Influences->size(); ++Index) {
			Influences->at(Index).Joints = {0, 1, 0, 0};
			Influences->at(Index).Weights = {0.25f, 0.75f, 0.0f, 0.0f};
		}
		RenderSkeletonIdentity Skeleton;
		Skeleton.Bytes[0] = 1;
		auto Palette = std::make_shared<std::vector<RenderSkinPaletteEntry>>(2);
		Palette->at(1).PositionMatrix[3].x = 0.5f;

		RenderProjection Projection;
		RenderPublication Initial{.Id = 1, .FullResync = true, .Frame = MakeFrame()};
		Initial.MeshCreates.push_back({SourceMesh, 1, 1, Vertices, Indices,
			{glm::vec3(0.0f), glm::vec3(1.0f)}, Influences, Skeleton, 2});
		Initial.Creates.push_back({MakeItem(Object), SourceMesh});
		Initial.AnimationPoseUpdates.push_back({
			.Object = Object,
			.SourceMesh = SourceMesh,
			.PoseRevision = 1,
			.Palette = {Skeleton, Palette},
		});
		const auto Changes = Projection.Apply(Initial);
		Check(Projection.GetCompactTraversal().size() == 1 &&
			Projection.GetCompactTraversal().front().Pose == Projection.GetAnimationPose(Object) &&
			Projection.GetCompactTraversal().front().MeshBounds == Projection.GetMeshBounds(SourceMesh),
			"compact traversal caches a coherent pose and source mesh bounds");
		Check(Changes.AnimationPosesUpdated == 1 &&
			Changes.PaletteUploadBytes == 2 * sizeof(RenderSkinPaletteEntry) &&
			Projection.GetAnimationPose(Object) &&
			Projection.GetAnimationPose(Object)->PoseRevision == 1,
			"GPU pose projection retains one coherent source mesh and exact palette bytes");
		std::vector<ObjectId> VisibleAnimationObjects;
		Check(
			Projection.BuildAnimationVisibilityFeedback(VisibleAnimationObjects, 1) &&
				VisibleAnimationObjects == std::vector<ObjectId>{Object},
			"animation visibility feedback includes a posed rig intersecting the accepted view"
		);
		Check(
			!Projection.BuildAnimationVisibilityFeedback(VisibleAnimationObjects, 0) && VisibleAnimationObjects.empty(),
			"animation visibility feedback fails closed when its bounded identity capacity is exceeded"
		);
		RenderPublication Offscreen{.Id = 2, .BaseId = 1, .Frame = MakeFrame()};
		Offscreen.Updates.push_back({
			Object,
			RenderUpdateDomain::Transform,
			MakeItem(Object, 100.0f),
			SourceMesh,
		});
		(void)Projection.Apply(Offscreen);
		RenderVisibilityQuery Spatial;
		const auto CheckSpatialRig=[&](bool Unknown) {
			Check(Projection.QueryVisibility(GetRenderClipPlanes(MakeFrame().Camera),Spatial,RenderVisibilityMode::Indexed),
				"rig lifecycle uses the actual indexed discovery path");
			Check(Spatial.Statistics.UnknownBounds==(Unknown?1u:0u) && Spatial.Candidates.size()==(Unknown?1u:0u),
				"GPU palettes remain conservative unknowns and pose removal restores offscreen bind-box rejection");
		};
		CheckSpatialRig(true);
		Check(
			Projection.BuildAnimationVisibilityFeedback(VisibleAnimationObjects, 1) && VisibleAnimationObjects.empty(),
			"animation visibility feedback excludes a posed rig wholly outside the accepted view"
		);

		auto InvalidUpdate = [&](std::uint64_t Id = 3) {
			RenderPublication Publication{.Id = Id, .BaseId = 2, .Frame = MakeFrame()};
			Publication.AnimationPoseUpdates.push_back({
				.Object = Object,
				.SourceMesh = SourceMesh,
				.PoseRevision = 2,
				.Palette = {Skeleton, Palette},
			});
			return Publication;
		};

		auto Oversized = InvalidUpdate();
		Oversized.AnimationPoseUpdates[0].Palette.Entries =
			std::make_shared<const std::vector<RenderSkinPaletteEntry>>(
				MaximumRenderSkinPaletteEntries + 1);
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(Oversized); },
			"projection rejects palettes above the 256-joint contract");

		auto CountMismatch = InvalidUpdate();
		CountMismatch.AnimationPoseUpdates[0].Palette.Entries =
			std::make_shared<const std::vector<RenderSkinPaletteEntry>>(1);
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(CountMismatch); },
			"projection rejects palette counts that differ from source skeleton topology");

		auto NonFinite = InvalidUpdate();
		auto NonFiniteEntries = std::make_shared<std::vector<RenderSkinPaletteEntry>>(*Palette);
		NonFiniteEntries->at(1).NormalMatrix[0][0] = std::numeric_limits<float>::quiet_NaN();
		NonFinite.AnimationPoseUpdates[0].Palette.Entries = NonFiniteEntries;
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(NonFinite); },
			"projection rejects non-finite position or normal palette matrices");

		auto Stale = InvalidUpdate();
		Stale.AnimationPoseUpdates[0].PoseRevision = 1;
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(Stale); },
			"projection rejects stale per-rig pose revisions");

		auto MissingSource = InvalidUpdate();
		MissingSource.AnimationPoseUpdates[0].SourceMesh = {99, 1};
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(MissingSource); },
			"projection rejects a palette whose source mesh residency is missing");

		auto Incompatible = InvalidUpdate();
		Incompatible.AnimationPoseUpdates[0].Palette.Skeleton.Bytes[0] = 2;
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(Incompatible); },
			"projection rejects a palette whose skeleton identity is incompatible with its mesh");

		auto UnexpectedPosedMesh = InvalidUpdate();
		UnexpectedPosedMesh.AnimationPoseUpdates[0].PosedMesh = {31, 1};
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(UnexpectedPosedMesh); },
			"GPU palette mode rejects transient CPU posed-mesh identities");

		RenderProjection MalformedMeshProjection;
		auto MalformedInfluences = std::make_shared<std::vector<RenderSkinInfluence>>(*Influences);
		MalformedInfluences->at(0).Joints[0] = 2;
		RenderPublication MalformedMesh{.Id = 1, .FullResync = true, .Frame = MakeFrame()};
		MalformedMesh.MeshCreates.push_back({SourceMesh, 1, 1, Vertices, Indices,
			{glm::vec3(0.0f), glm::vec3(1.0f)}, MalformedInfluences, Skeleton, 2});
		CheckThrows<std::invalid_argument>([&] { (void)MalformedMeshProjection.Apply(MalformedMesh); },
			"renderer validation rejects integer joint indices outside the declared palette range");
		Check(
			Projection.GetAnimationPose(Object) && Projection.GetAnimationPose(Object)->PoseRevision == 1,
			"rejected animation publications leave the previous coherent pose atomically intact"
		);
		auto DeformedPalette = std::make_shared<std::vector<RenderSkinPaletteEntry>>(*Palette);
		for (auto &Entry : *DeformedPalette)
			Entry.PositionMatrix[3].x = -100.0f;
		RenderPublication Deformed{.Id = 3, .BaseId = 2, .Frame = MakeFrame()};
		Deformed.AnimationPoseUpdates.push_back({
			.Object = Object,
			.SourceMesh = SourceMesh,
			.PoseRevision = 2,
			.Palette = {Skeleton, DeformedPalette},
		});
		const auto *StablePose = Projection.GetCompactTraversal().front().Pose;
		const auto PoseRebuilds = Projection.GetCompactTraversalRebuilds();
		(void)Projection.Apply(Deformed);
		CheckSpatialRig(true);
		Check(Projection.GetCompactTraversal().size() == 1 &&
			Projection.GetCompactTraversal().front().Pose == Projection.GetAnimationPose(Object) &&
			Projection.GetCompactTraversal().front().Pose == StablePose &&
			Projection.GetCompactTraversalRebuilds() == PoseRebuilds &&
			Projection.GetCompactTraversal().front().Pose->PoseRevision == 2,
			"existing pose updates retain a live compact traversal pointer without a rebuild");
		Check(
			Projection.BuildAnimationVisibilityFeedback(VisibleAnimationObjects, 1) &&
				VisibleAnimationObjects == std::vector<ObjectId>{Object},
			"GPU visibility bounds conservatively include palette deformation outside the bind-pose bounds"
		);
		RenderPublication RemovePose{.Id = 4, .BaseId = 3, .Frame = MakeFrame()};
		RemovePose.AnimationPoseRemoves.push_back({Object});
		(void)Projection.Apply(RemovePose);
		CheckSpatialRig(false);
		Check(Projection.GetCompactTraversal().size() == 1 &&
			Projection.GetCompactTraversal().front().Pose == nullptr &&
			Projection.GetCompactTraversalRebuilds() == PoseRebuilds + 1,
			"pose removal invalidates compact traversal without retaining a dangling pointer");
		RenderPublication RestorePose{.Id = 5, .BaseId = 4, .Frame = MakeFrame()};
		RestorePose.AnimationPoseUpdates = Deformed.AnimationPoseUpdates;
		(void)Projection.Apply(RestorePose);
		CheckSpatialRig(true);
		Check(Projection.GetCompactTraversal().front().Pose == Projection.GetAnimationPose(Object) &&
			Projection.GetCompactTraversal().front().Pose != nullptr &&
			Projection.GetCompactTraversalRebuilds() == PoseRebuilds + 2,
			"new pose creation refreshes a previously null compact pose binding");
	}

	void TestAnimationVisibilityNearPlane() {
		using namespace gargantuan;
		const ObjectId Object{40, 1};
		const RenderMeshIdentity SourceMesh{40, 1}, PosedMesh{41, 1};
		RenderSkeletonIdentity Skeleton;
		Skeleton.Bytes[0] = 1;
		const auto Vertices = std::make_shared<const std::vector<RenderVertex>>(
			std::initializer_list<RenderVertex>{{{-.003f, -.003f, 0}}, {{.003f, -.003f, 0}}, {{0, .003f, 0}}});
		const auto Indices = std::make_shared<const std::vector<std::uint32_t>>(
			std::initializer_list<std::uint32_t>{0, 1, 2});
		auto Influences = std::make_shared<std::vector<RenderSkinInfluence>>(3);
		for (auto &Influence : *Influences) Influence.Weights = {1, 0, 0, 0};
		const auto Verify = [&](RenderAnimationSkinningMode Mode, float Z, float HalfDepth,
			float PaletteZ, bool ExpectedVisible, bool Overflow, const char *Message) {
			RenderPublication Publication{.Id = 1, .FullResync = true, .Frame = MakeFrame()};
			auto &Camera = Publication.Frame.Camera;
			Camera.NearPlane = .1f; Camera.FarPlane = 1000; Camera.VerticalFieldOfView = 45;
			Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(Camera.VerticalFieldOfView), 16.0f / 9.0f,
				Camera.NearPlane, Camera.FarPlane);
			Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
			const RenderBounds Bounds{{-.003f, -.003f, -HalfDepth}, {.003f, .003f, HalfDepth}};
			Publication.MeshCreates.push_back({SourceMesh, 1, 1, Vertices, Indices, Bounds, Influences, Skeleton, 1});
			const bool Fallback = Mode == RenderAnimationSkinningMode::CpuFallback;
			if (Fallback) Publication.MeshCreates.push_back({PosedMesh, 1, 1, Vertices, Indices, Bounds});
			auto Item = MakeItem(Object);
			Item.ModelMatrix[3].z = Z; Item.InverseModelMatrix[3].z = -Z;
			if (Overflow) {
				Item.ModelMatrix[3].x = std::numeric_limits<float>::max();
				Item.InverseModelMatrix[3].x = -std::numeric_limits<float>::max();
				const auto Clip = Camera.ViewProjectionMatrix * Item.ModelMatrix * glm::vec4(0, 0, 0, 1);
				Check(!std::isfinite(Clip.x), "finite published transforms exercise clip arithmetic overflow");
			}
			Publication.Creates.push_back({Item, Fallback ? PosedMesh : SourceMesh});
			auto Palette = std::make_shared<std::vector<RenderSkinPaletteEntry>>(1);
			Palette->front().PositionMatrix[3].z = PaletteZ;
			Publication.AnimationPoseUpdates.push_back({
				.Object = Object, .SourceMesh = SourceMesh, .PosedMesh = Fallback ? PosedMesh : RenderMeshIdentity{},
				.PoseRevision = 1, .Palette = {Skeleton, Palette}, .Mode = Mode});
			RenderProjection Projection;
			(void)Projection.Apply(Publication);
			std::vector<ObjectId> Visible;
			Check(Projection.BuildAnimationVisibilityFeedback(Visible, 1) &&
				Visible == (ExpectedVisible ? std::vector<ObjectId>{Object} : std::vector<ObjectId>{}), Message);
			Check(!Projection.BuildAnimationVisibilityFeedback(Visible, 0) && Visible.empty(),
				"near-plane feedback retains its bounded-capacity fallback");
		};
		for (const auto Mode : {RenderAnimationSkinningMode::GpuPalette, RenderAnimationSkinningMode::CpuFallback}) {
			Verify(Mode, -.075f, .005f, 0, false, false,
				"zero-to-one visibility excludes a rig wholly between the eye and near plane");
			Verify(Mode, -.11f, .002f, 0, true, false,
				"zero-to-one visibility includes a rig just beyond the near plane");
			Verify(Mode, -.1f, .02f, 0, true, false,
				"zero-to-one visibility conservatively includes a rig straddling the near plane");
			Verify(Mode, .05f, .005f, 0, false, false,
				"zero-to-one visibility excludes a rig wholly behind the eye");
			Verify(Mode, -2000, .005f, 0, false, false,
				"zero-to-one visibility retains the far-plane rejection");
			Verify(Mode, -.11f, .005f, 0, true, true,
				"non-finite clip arithmetic conservatively retains an otherwise valid published rig");
		}
		Verify(RenderAnimationSkinningMode::GpuPalette, -.075f, .005f, -.05f, true, false,
			"palette deformation can move a near-culled bind pose into the view");
		Verify(RenderAnimationSkinningMode::GpuPalette, -.11f, .002f, .05f, false, false,
			"palette deformation can move a visible bind pose entirely before the near plane");
		Verify(RenderAnimationSkinningMode::CpuFallback, -.075f, .005f, -.05f, false, false,
			"CPU fallback tests the posed mesh without applying the GPU palette twice");
		Verify(RenderAnimationSkinningMode::CpuFallback, -.11f, .002f, .05f, true, false,
			"CPU fallback preserves visible posed bounds independently of the source palette");
	}

	void TestEnvironmentLightingFoundation() {
		using namespace gargantuan;
		ChangeJournal::Get().Clear();
		RenderDirtyAccumulator::Get().Clear();
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto LightingValue = std::dynamic_pointer_cast<Lighting>(Game->GetService("Lighting"));
		auto Assets = std::dynamic_pointer_cast<AssetService>(Game->GetService("AssetService"));
		Check(
			LightingValue && Game->FindService("Lighting") && *Game->FindService("Lighting") == LightingValue,
			"Lighting is one discoverable canonical service"
		);
		const Color3 DefaultAmbient = LightingValue->GetAmbient();
		Check(
			LightingValue->GetClockTime() == 12.0f && LightingValue->GetBrightness() == 1.0f &&
				LightingValue->GetEnvironmentRotation() == 0.0f && LightingValue->GetIblIntensity() == 1.0f &&
				LightingValue->GetToneMapping() == Enums::ToneMappingMode::Filmic &&
				DefaultAmbient.R == 0.2f && DefaultAmbient.G == 0.2f && DefaultAmbient.B == 0.2f,
			"Lighting defaults are deterministic"
		);
		CheckThrows<std::invalid_argument>(
			[&] { LightingValue->SetClockTime(24.0f); }, "ClockTime rejects the excluded upper bound"
		);
		CheckThrows<std::invalid_argument>(
			[&] { LightingValue->SetBrightness(9.0f); }, "Brightness rejects out-of-range values"
		);
		CheckThrows<std::invalid_argument>(
			[&] { LightingValue->SetExposureCompensation(std::numeric_limits<float>::quiet_NaN()); },
			"environment properties reject NaN"
		);
		CheckThrows<std::invalid_argument>(
			[&] { LightingValue->SetFogStart(1001.0f); }, "FogStart rejects an inverted fog interval"
		);
		CheckThrows<std::invalid_argument>([&] { LightingValue->SetEnvironmentRotation(181.0f); },
			"environment yaw rejects out-of-range values");
		CheckThrows<std::invalid_argument>([&] { LightingValue->SetFogHorizonAngle(0.0f); },
			"sky fog rejects zero angular transition");
		CheckThrows<std::invalid_argument>([&] { LightingValue->SetFogHorizonAngle(std::numeric_limits<float>::quiet_NaN()); },
			"sky fog rejects nonfinite angular transition");
		CheckThrows<std::invalid_argument>([&] { LightingValue->SetIblIntensity(-0.1f); },
			"image-based light intensity rejects negative values");
		CheckThrows<std::invalid_argument>([&] { LightingValue->SetToneMapping(static_cast<Enums::ToneMappingMode>(2)); },
			"unregistered tone-mapping mode cannot commit");

		const auto Sunrise = ComputeEnvironmentSunState(6.0f, 2.0f, Color3(1.0f, 0.5f, 0.25f));
		const auto Noon = ComputeEnvironmentSunState(12.0f, 2.0f, Color3(1.0f, 0.5f, 0.25f));
		const auto Sunset = ComputeEnvironmentSunState(18.0f, 2.0f, Color3(1.0f, 0.5f, 0.25f));
		Check(
			std::abs(Sunrise.Direction.x - 1.0f) < 1e-5f && std::abs(Noon.Direction.y - 1.0f) < 1e-5f &&
				std::abs(Sunset.Direction.x + 1.0f) < 1e-5f && Noon.Intensity == 2.0f,
			"ClockTime derives the documented sunrise, noon, and sunset vectors"
		);
		Check(
			ComputeEnvironmentExposure(-2.0f) == 0.25f && ComputeEnvironmentExposure(2.0f) == 4.0f,
			"exposure compensation uses powers of two"
		);

		const std::vector<std::uint8_t> RedPixels(4 * 4 * 4, 64);
		const std::vector<std::uint8_t> BluePixels(4 * 4 * 4, 192);
		const auto Red = Assets->RegisterMemoryImage("EnvironmentRed", 4, 4, RedPixels);
		const auto Blue = Assets->RegisterMemoryImage("EnvironmentBlue", 4, 4, BluePixels);
		auto FirstSky = std::make_shared<Sky>();
		FirstSky->SetSkyboxPositiveX(Red);
		FirstSky->SetSkyboxNegativeX(Red);
		FirstSky->SetSkyboxPositiveY(Red);
		FirstSky->SetSkyboxNegativeY(Red);
		FirstSky->SetSkyboxPositiveZ(Red);
		FirstSky->SetSkyboxNegativeZ(Red);
		FirstSky->SetParent(LightingValue);

		RenderPublisher Publisher;
		auto TextureChanges = Assets->DrainTextureChanges();
		Publisher.SetUiTextureChanges(
			std::move(TextureChanges.Creates), std::move(TextureChanges.Updates), std::move(TextureChanges.Removes)
		);
		const auto Camera = MakeLookAtRenderCameraInput(
			glm::vec3(0.0f, 0.0f, 10.0f), glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f)
		);
		auto Initial = Publisher.Publish(*World, Camera, 640, 360);
		Check(
			Initial->FullResync && Initial->EnvironmentChanged && Initial->Frame.Environment.Sky &&
				Initial->Frame.Environment.Sky->FaceDimension == 4,
			"a coherent six-face Sky is included in the initial immutable publication"
		);
		RenderProjection Projection;
		Check(
			Projection.Apply(*Initial).EnvironmentsUpdated == 1,
			"projection applies initial environment state with resident Sky textures"
		);

		for (std::size_t Index = 0; Index < 100; ++Index)
			LightingValue->SetClockTime(static_cast<float>(Index % 24));
		LightingValue->SetAmbient(Color3(0.1f, 0.15f, 0.2f));
		LightingValue->SetExposureCompensation(1.0f);
		LightingValue->SetEnvironmentRotation(-90.0f);
		LightingValue->SetIblIntensity(0.25f);
		LightingValue->SetToneMapping(Enums::ToneMappingMode::Reinhard);
		LightingValue->SetFogEnabled(true);
		LightingValue->SetFogStart(10.0f);
		LightingValue->SetFogEnd(100.0f);
		LightingValue->SetFogSkyEnabled(true);
		LightingValue->SetFogHorizonAngle(20.0f);
		auto Animated = Publisher.Publish(*World, Camera, 640, 360);
		Check(
			Animated->EnvironmentChanged && Animated->Creates.empty() && Animated->Updates.empty() &&
				Animated->Removes.empty() && Animated->Frame.Environment.ExposureMultiplier == 2.0f &&
				Animated->Frame.Environment.Fog.Enabled && Animated->Frame.Environment.Fog.SkyEnabled &&
				Animated->Frame.Environment.Fog.HorizonAngle == 20.0f && Animated->Frame.Environment.EnvironmentRotation == -90.0f &&
				Animated->Frame.Environment.IblIntensity == 0.25f &&
				Animated->Frame.Environment.ToneMapping == RenderToneMapping::Reinhard,
			"many environment edits coalesce into one environment-only final-state publication"
		);
		(void)Projection.Apply(*Animated);
		auto InvalidEnvironment = *Animated;
		InvalidEnvironment.BaseId = Animated->Id;
		++InvalidEnvironment.Id;
		InvalidEnvironment.Frame.Environment.IblIntensity = 9.0f;
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(InvalidEnvironment); },
			"projection rejects an invalid IBL multiplier in a neutral environment payload");
		auto Static = Publisher.Publish(*World, Camera, 640, 360);
		Check(
			!Static->EnvironmentChanged && Static->Creates.empty() && Static->Updates.empty(),
			"static environment frames publish no environment or object delta"
		);
		(void)Projection.Apply(*Static);

		const auto Missing = AssetReference::FromAssetId(AssetId::New()).Value;
		FirstSky->SetSkyboxPositiveX(Missing);
		auto Broken = Publisher.Publish(*World, Camera, 640, 360);
		Check(
			!Broken->EnvironmentChanged && Broken->Frame.Environment.Sky && Broken->Diagnostics.size() >= 2,
			"an incoherent Sky retains its same-source last-known-good state with bounded diagnostics"
		);
		(void)Projection.Apply(*Broken);

		FirstSky->SetEnabled(false);
		auto Fallback = Publisher.Publish(*World, Camera, 640, 360);
		Check(
			Fallback->EnvironmentChanged && !Fallback->Frame.Environment.Sky,
			"disabling the effective Sky publishes the authored background fallback"
		);
		(void)Projection.Apply(*Fallback);

		auto SecondSky = std::make_shared<Sky>();
		SecondSky->SetSkyboxPositiveX(Blue);
		SecondSky->SetSkyboxNegativeX(Blue);
		SecondSky->SetSkyboxPositiveY(Blue);
		SecondSky->SetSkyboxNegativeY(Blue);
		SecondSky->SetSkyboxPositiveZ(Blue);
		SecondSky->SetSkyboxNegativeZ(Blue);
		SecondSky->SetParent(LightingValue);
		FirstSky->SetSkyboxPositiveX(Red);
		FirstSky->SetEnabled(true);
		auto Multiple = Publisher.Publish(*World, Camera, 640, 360);
		const auto RedResource = Assets->ResolveImage(Red);
		Check(
			Multiple->Frame.Environment.Sky && RedResource &&
				Multiple->Frame.Environment.Sky->Faces[0].Texture == RedResource->Texture &&
				std::ranges::any_of(
					Multiple->Diagnostics,
					[](const auto &Diagnostic) {
						return Diagnostic.Message.find("Multiple enabled") != std::string::npos;
					}
				),
			"multiple enabled Skies select the lowest ObjectId and emit a diagnostic"
		);
		(void)Projection.Apply(*Multiple);

		const auto PreviousFaceRevision = Multiple->Frame.Environment.Sky->Faces[0].ContentRevision;
		const std::vector<std::uint8_t> ReimportedRedPixels(4 * 4 * 4, 80);
		Check(
			Assets->RegisterMemoryImage("EnvironmentRed", 4, 4, ReimportedRedPixels) == Red,
			"memory-image reimport preserves the Sky AssetId"
		);
		TextureChanges = Assets->DrainTextureChanges();
		Publisher.SetUiTextureChanges(
			std::move(TextureChanges.Creates), std::move(TextureChanges.Updates), std::move(TextureChanges.Removes)
		);
		auto Reimported = Publisher.Publish(*World, Camera, 640, 360);
		Check(
			Reimported->EnvironmentChanged && Reimported->TextureCreates.empty() &&
				Reimported->TextureUpdates.size() == 1 && Reimported->Creates.empty() && Reimported->Updates.empty() &&
				Reimported->Removes.empty() && Reimported->Frame.Environment.Sky &&
				Reimported->Frame.Environment.Sky->Faces[0].ContentRevision == PreviousFaceRevision + 1,
			"successful Sky face reimport publishes one texture/environment update and no object work"
		);
		(void)Projection.Apply(*Reimported);

		const std::vector<std::uint8_t> InvalidPixels(4, 0);
		CheckThrows<std::invalid_argument>(
			[&] { (void)Assets->RegisterMemoryImage("EnvironmentRed", 4, 4, InvalidPixels); },
			"failed Sky reimport rejects invalid image bytes"
		);
		auto FailedReimport = Publisher.Publish(*World, Camera, 640, 360);
		Check(
			!FailedReimport->EnvironmentChanged && FailedReimport->TextureUpdates.empty(),
			"failed Sky reimport leaves the published environment and resources unchanged"
		);
		(void)Projection.Apply(*FailedReimport);

		Publisher.RequestFullResync();
		auto Restart = Publisher.Publish(*World, Camera, 640, 360);
		Check(
			Restart->FullResync && Restart->EnvironmentChanged && Restart->Frame.Environment.Sky &&
				Restart->Frame.Environment.Sky->Faces[0].ContentRevision == PreviousFaceRevision + 1 &&
				Restart->TextureCreates.size() >= 2,
			"renderer restart full resync recreates current environment and Sky residency without a DataModel mutation"
		);
		RenderProjection RestartedProjection;
		Check(
			RestartedProjection.Apply(*Restart).EnvironmentsUpdated == 1,
			"fresh renderer projection accepts the complete environment resync"
		);
		Game->Destroy();
	}
	void TestRetainedUiTextureLifecycle() {
		using namespace gargantuan;
		const RenderTextureIdentity Texture{90, 1};
		RenderUiBatch Batch;
		Batch.Texture = Texture; Batch.Vertices.resize(3); Batch.Indices = {0, 1, 2};
		RenderPublication Initial{.Id = 1, .FullResync = true, .Frame = MakeFrame(), .UiChanged = true};
		Initial.TextureCreates.push_back({Texture, 1, 1, 1, RenderTextureFormat::Rgba8Unorm,
			std::make_shared<const std::vector<std::uint8_t>>(4, 255)});
		Initial.SharedUi = std::make_shared<const RenderUiFrame>(RenderUiFrame{640, 360, 1.0f, {Batch}});
		RenderProjection Projection;
		(void)Projection.Apply(Initial);
		RenderPublication Remove{.Id = 2, .BaseId = 1, .Frame = MakeFrame()};
		Remove.TextureRemoves.push_back({Texture});
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(Remove); },
			"texture removal cannot strand a retained UI batch");
		Check(Projection.GetLastPublicationId() == 1 && Projection.GetTextureCount() == 1 &&
			Projection.GetUi().Batches.size() == 1, "rejected UI texture removal is atomic");
		Remove.UiChanged = true;
		Remove.Ui = {640, 360, 1.0f, {}};
		(void)Projection.Apply(Remove);
		Check(Projection.GetTextureCount() == 0 && Projection.GetUi().Batches.empty(),
			"explicit UI teardown and texture removal commit together");
	}

	void TestRenderingEffectsPublication() {
		using namespace gargantuan;
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto Light = std::dynamic_pointer_cast<Lighting>(Game->GetService("Lighting"));
		RenderPublisher Publisher;
		RenderProjection Projection;
		const auto Camera = MakeLookAtRenderCameraInput({0, 2, 8}, {0, 0, 0}, {0, 1, 0});
		const auto Initial = Publisher.Publish(*World, Camera, 127, 73);
		(void)Projection.Apply(*Initial);
		const auto &Defaults = Initial->Frame.Environment;
		Check(!Defaults.PostProcessing.BloomEnabled && !Defaults.PostProcessing.AutoExposureEnabled &&
			Defaults.PostProcessing.Saturation == 1 && Defaults.PostProcessing.Contrast == 1 &&
			Defaults.PostProcessing.ColorBalance == glm::vec3(1) && !Defaults.Atmosphere.Enabled &&
			Defaults.Atmosphere.HeightFogDensity == 0 && !Defaults.Occlusion.Enabled && !Defaults.Occlusion.ContactShadowsEnabled,
			"all optional effects default disabled and grading defaults to identity");
		CheckThrows<std::invalid_argument>([&] { Light->SetBloomIntensity(9); }, "bloom rejects excessive intensity");
		CheckThrows<std::invalid_argument>([&] { Light->SetAtmosphereDensity(std::numeric_limits<float>::quiet_NaN()); },
			"atmosphere authoring rejects NaN");
		CheckThrows<std::invalid_argument>([&] { Light->SetAmbientOcclusionRadius(0); }, "AO rejects zero radius");
		CheckThrows<std::invalid_argument>([&] { Light->SetAutoExposureMinimum(32); }, "automatic exposure rejects inverted minimum");
		CheckThrows<std::invalid_argument>([&] { Light->SetAutoExposureMaximum(0.01f); }, "automatic exposure rejects inverted maximum");
		Light->SetBloomEnabled(true); Light->SetBloomIntensity(0.4f); Light->SetBloomSpread(0.8f);
		CheckThrows<std::invalid_argument>([&] { Light->SetColorBalance(glm::vec3(2.1f, 1, 1)); }, "color gains reject excessive components");
		Light->SetColorSaturation(0.85f); Light->SetColorBalance(glm::vec3(1.1f, 1, 0.9f));
		Light->SetAutoExposureEnabled(true); Light->SetAutoExposureMinimum(0.25f); Light->SetAutoExposureMaximum(8);
		Light->SetAtmosphereEnabled(true); Light->SetAtmosphereDensity(1.5f); Light->SetHeightFogDensity(0.01f);
		Light->SetAmbientOcclusionEnabled(true); Light->SetAmbientOcclusionRadius(3);
		Light->SetContactShadowsEnabled(true); Light->SetContactShadowDistance(0.8f);
		const auto Authored = Publisher.Publish(*World, Camera, 127, 73);
		Check(Authored->EnvironmentChanged && Authored->Creates.empty() && Authored->Updates.empty() &&
			Authored->Frame.Environment.PostProcessing.BloomIntensity == 0.4f && Authored->Frame.Environment.Atmosphere.Density == 1.5f &&
			Authored->Frame.Environment.PostProcessing.ColorBalance == glm::vec3(1.1f, 1, 0.9f) &&
			Authored->Frame.Environment.Occlusion.Radius == 3 && Authored->Frame.Environment.Occlusion.ContactShadowsEnabled,
			"effect writes coalesce into one environment-only immutable publication");
		(void)Projection.Apply(*Authored);
		Light->SetBloomIntensity(0.6f);
		Check(Authored->Frame.Environment.PostProcessing.BloomIntensity == 0.4f, "later mutation cannot alter published effects");
		const auto Mutated = Publisher.Publish(*World, Camera, 127, 73);
		(void)Projection.Apply(*Mutated);
		const auto Static = Publisher.Publish(*World, Camera, 127, 73);
		Check(!Static->EnvironmentChanged, "unchanged effects retain the existing projected environment");
		(void)Projection.Apply(*Static);
		auto Invalid = *Static; ++Invalid.Id; Invalid.BaseId = Static->Id; Invalid.EnvironmentChanged = true;
		Invalid.Frame.Environment.PostProcessing.ExposureMinimum = 16; Invalid.Frame.Environment.PostProcessing.ExposureMaximum = 1;
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(Invalid); }, "neutral publication rejects inverted exposure interval");
		Invalid.Frame.Environment = Static->Frame.Environment;
		Invalid.Frame.Environment.Atmosphere.HeightFogFalloff = std::numeric_limits<float>::infinity();
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(Invalid); }, "neutral publication rejects nonfinite height fog");
		Invalid.Frame.Environment = Static->Frame.Environment;
		Invalid.Frame.Environment.Occlusion.ContactShadowDistance = 100;
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(Invalid); }, "neutral publication rejects excessive contact ray length");
		Check(Projection.GetLastPublicationId() == Static->Id && Projection.GetFrame().Environment.PostProcessing.BloomIntensity == 0.6f,
			"invalid effects leave the previous projection and sequence intact");
		RenderExtractor Extractor;
		const auto Snapshot = Extractor.Extract(*World, Camera, 127, 73);
		Check(Snapshot->Environment.PostProcessing == Static->Frame.Environment.PostProcessing &&
			Snapshot->Environment.Atmosphere == Static->Frame.Environment.Atmosphere && Snapshot->Environment.Occlusion == Static->Frame.Environment.Occlusion,
			"compatibility snapshot and normal publication agree on authored effects");
		Game->MarkPersistenceSubtreeArchivable();
		std::shared_ptr<Instance> Root = Game;
		std::istringstream Document(InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, Root));
		auto Saved = InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json, Document);
		auto SavedGame = std::dynamic_pointer_cast<DataModel>(Saved.Instance);
		auto SavedLight = SavedGame ? std::dynamic_pointer_cast<Lighting>(SavedGame->GetService("Lighting")) : nullptr;
		Check(Saved.Ok && SavedLight && SavedLight->GetBloomEnabled() && SavedLight->GetBloomIntensity() == 0.6f &&
			SavedLight->GetAtmosphereDensity() == 1.5f && SavedLight->GetAmbientOcclusionRadius() == 3 &&
			SavedLight->GetAutoExposureMinimum() == 0.25f && SavedLight->GetAutoExposureMaximum() == 8 &&
			SavedLight->GetColorBalance() == glm::vec3(1.1f, 1, 0.9f),
			"existing schema serialization round-trips authored rendering effects");
		if (Saved.Instance) Saved.Instance->Destroy();
		Game->Destroy();
	}

	void TestReflectionProbeContracts() {
		using namespace gargantuan;
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto Probe = std::make_shared<ReflectionProbe>();
		Probe->SetName("Local Environment Witness");
		Probe->SetParent(World);
		Probe->SetProbeSize({20, 10, 12});
		Probe->SetProbeCFrame(CFrame(10, 2, -5));
		Probe->SetProbeIntensity(2.0f);
		Probe->SetProbePriority(3);
		Check(World->GetReflectionProbes().contains(Probe->GetObjectId()), "probe enters scoped weak membership");
		CheckThrows<std::invalid_argument>([&] { Probe->SetProbeCaptureOffset({11, 0, 0}); }, "capture origin must stay inside box");
		CheckThrows<std::invalid_argument>([&] { Probe->SetProbeIntensity(std::numeric_limits<float>::quiet_NaN()); },
			"probe rejects nonfinite radiance multiplier");
		CheckThrows<std::invalid_argument>([&] { Probe->SetProbeCFrame(CFrame(glm::vec3(0), glm::mat3(2))); },
			"probe rejects scaled orientation");
		CheckThrows<std::invalid_argument>([&] { Probe->SetProbePositiveX("../local.hdr"); }, "probe source accepts asset references only");
		auto Assets = std::dynamic_pointer_cast<AssetService>(Game->GetService("AssetService"));
		const auto ProbeRoot = std::filesystem::temp_directory_path() /
			("gargantuan-probe-publication-" + AssetId::New().ToString());
		struct ProbeFixtureRoot final {
			std::filesystem::path Path;
			~ProbeFixtureRoot() {
				std::error_code Error;
				std::filesystem::remove_all(Path, Error);
			}
		} FixtureRoot{ProbeRoot};
		std::filesystem::create_directories(ProbeRoot);
		DiskFilesystem Filesystem(ProbeRoot);
		SourceMount Mount(Filesystem);
		const auto WriteProbeImage = [&](std::uint8_t Channel) {
			std::vector<std::uint8_t> Bytes(54 + 4 * 4 * 4, 0);
			const auto Write16 = [&](std::size_t Offset, std::uint16_t Value) {
				for (unsigned Byte = 0; Byte < 2; ++Byte)
					Bytes[Offset + Byte] = static_cast<std::uint8_t>(Value >> (Byte * 8));
			};
			const auto Write32 = [&](std::size_t Offset, std::uint32_t Value) {
				for (unsigned Byte = 0; Byte < 4; ++Byte)
					Bytes[Offset + Byte] = static_cast<std::uint8_t>(Value >> (Byte * 8));
			};
			Bytes[0] = 'B'; Bytes[1] = 'M';
			Write32(2, static_cast<std::uint32_t>(Bytes.size()));
			Write32(10, 54); Write32(14, 40); Write32(18, 4); Write32(22, 4);
			Write16(26, 1); Write16(28, 32); Write32(34, 4 * 4 * 4);
			for (std::size_t Pixel = 54; Pixel < Bytes.size(); Pixel += 4) {
				Bytes[Pixel] = Channel; Bytes[Pixel + 1] = Channel;
				Bytes[Pixel + 2] = Channel; Bytes[Pixel + 3] = 255;
			}
			std::ofstream File(ProbeRoot / "probe.bmp", std::ios::binary);
			File.write(reinterpret_cast<const char *>(Bytes.data()), static_cast<std::streamsize>(Bytes.size()));
			if (!File) throw std::runtime_error("[Render:PublicationTest] Could not write probe image fixture");
		};
		WriteProbeImage(96);
		const auto ProbeImport = Assets->ImportProjectAsset(Mount, "probe.bmp", AssetKind::Image, "Probe Face");
		if (!ProbeImport.Ok || !ProbeImport.Record) {
			Check(false, "probe fixture imports a project image");
			Game->Destroy();
			return;
		}
		const auto ProbeReference = ProbeImport.Record->Reference.Value;
		Probe->SetProbePositiveX(ProbeReference); Probe->SetProbeNegativeX(ProbeReference);
		Probe->SetProbePositiveY(ProbeReference); Probe->SetProbeNegativeY(ProbeReference);
		Probe->SetProbePositiveZ(ProbeReference); Probe->SetProbeNegativeZ(ProbeReference);
		Check(!Assets->DeleteProjectAsset(ProbeReference).Ok,
			"a probe's image reference prevents deleting its canonical asset group");
		RenderPublisher ProbePublisher;
		auto TextureChanges = Assets->DrainTextureChanges();
		ProbePublisher.SetUiTextureChanges(std::move(TextureChanges.Creates),
			std::move(TextureChanges.Updates), std::move(TextureChanges.Removes));
		const auto FirstProbe = ProbePublisher.Publish(*World, RenderCameraInput{}, 64, 64);
		Check(FirstProbe->Frame.Environment.ReflectionProbes &&
			FirstProbe->Frame.Environment.ReflectionProbes->size() == 1,
			"probe with six canonical image references publishes one local environment");
		WriteProbeImage(128);
		const auto ReimportedImage = Assets->ReimportProjectAsset(Mount, ProbeReference);
		Check(ReimportedImage.Ok && ReimportedImage.Record &&
			ReimportedImage.Record->Reference.Value == ProbeReference,
			"probe face reimport preserves its image identity");
		TextureChanges = Assets->DrainTextureChanges();
		ProbePublisher.SetUiTextureChanges(std::move(TextureChanges.Creates),
			std::move(TextureChanges.Updates), std::move(TextureChanges.Removes));
		const auto ReimportedProbe = ProbePublisher.Publish(*World, RenderCameraInput{}, 64, 64);
		Check(ReimportedProbe->EnvironmentChanged && ReimportedProbe->TextureUpdates.size() == 1 &&
			ReimportedProbe->Frame.Environment.ReflectionProbes &&
			ReimportedProbe->Frame.Environment.ReflectionProbes->front().Source.Faces[0].ContentRevision == 2,
			"probe source reimport invalidates environment without changing the probe identity");
		const std::string HdrHeader = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 4 +X 4\n";
		std::vector<std::uint8_t> HdrBytes(HdrHeader.begin(), HdrHeader.end());
		for (unsigned Pixel = 0; Pixel < 16; ++Pixel)
			HdrBytes.insert(HdrBytes.end(), {128, 64, 32, 137});
		{
			std::ofstream File(ProbeRoot / "probe.hdr", std::ios::binary);
			File.write(reinterpret_cast<const char *>(HdrBytes.data()),
				static_cast<std::streamsize>(HdrBytes.size()));
			if (!File) throw std::runtime_error("[Render:PublicationTest] Could not write HDR probe fixture");
		}
		const auto HdrImport = Assets->ImportProjectAsset(Mount, "probe.hdr", AssetKind::Image, "HDR Probe Face");
		if (HdrImport.Ok && HdrImport.Record) {
			const auto HdrReference = HdrImport.Record->Reference.Value;
			Probe->SetProbePositiveX(HdrReference);
			auto LightingValue = std::dynamic_pointer_cast<Lighting>(Game->GetService("Lighting"));
			auto MixedSky = std::make_shared<Sky>();
			MixedSky->SetSkyboxPositiveX(HdrReference); MixedSky->SetSkyboxNegativeX(ProbeReference);
			MixedSky->SetSkyboxPositiveY(ProbeReference); MixedSky->SetSkyboxNegativeY(ProbeReference);
			MixedSky->SetSkyboxPositiveZ(ProbeReference); MixedSky->SetSkyboxNegativeZ(ProbeReference);
			MixedSky->SetParent(LightingValue);
			TextureChanges = Assets->DrainTextureChanges();
			ProbePublisher.SetUiTextureChanges(std::move(TextureChanges.Creates),
				std::move(TextureChanges.Updates), std::move(TextureChanges.Removes));
			ProbePublisher.RequestFullResync();
			const auto Mixed = ProbePublisher.Publish(*World, RenderCameraInput{}, 64, 64);
			RenderProjection MixedProjection;
			Check(Mixed->Frame.Environment.Sky && Mixed->Frame.Environment.ReflectionProbes &&
				Mixed->Frame.Environment.ReflectionProbes->size() == 1 &&
				std::ranges::any_of(Mixed->TextureCreates, [](const auto &Create) {
					return Create.Format == RenderTextureFormat::Rgba32Float;
				}) && MixedProjection.Apply(*Mixed).EnvironmentsUpdated == 1,
				"mixed RGBA8/HDR cube faces retain their formats through publication and projection");
			MixedSky->Destroy();
		} else Check(false, "square HDR face imports for mixed-format cube publication");
		Game->MarkPersistenceSubtreeArchivable();
		std::shared_ptr<Instance> GameInstance = Game;
		const auto Document = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, GameInstance);
		std::istringstream SavedDocument(Document);
		auto Saved = InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json, SavedDocument);
		const auto Restored = Saved.Instance ? std::dynamic_pointer_cast<ReflectionProbe>(
			Saved.Instance->FindFirstDescendant("Local Environment Witness")) : nullptr;
		Check(Saved.Ok && Restored && Restored->GetProbeSize() == glm::vec3(20, 10, 12) &&
			Restored->GetProbePriority() == 3 && Restored->GetProbeIntensity() == 2.0f, "probe generic schema persistence");
		if (Saved.Instance) Saved.Instance->Destroy();
		Probe->Destroy();
		Check(World->GetReflectionProbes().empty(), "probe membership retires before identity reuse");
		Check(Assets->DeleteProjectAsset(ProbeReference).Ok,
			"probe image asset becomes deletable after the consumer is destroyed");
		Game->Destroy();

		RenderReflectionProbeState State;
		State.Object = {7, 1};
		State.Source.FaceDimension = 1;
		RenderPublication Initial{.Id = 1, .FullResync = true, .Frame = MakeFrame()};
		for (std::size_t Face = 0; Face < 6; ++Face) {
			const RenderTextureIdentity Texture{Face + 1, 1};
			State.Source.Faces[Face] = {Texture, 1};
			Initial.TextureCreates.push_back({Texture, 1, 1, 1, RenderTextureFormat::Rgba8Unorm,
				std::make_shared<const std::vector<std::uint8_t>>(std::initializer_list<std::uint8_t>{255, 255, 255, 255})});
		}
		Initial.Frame.Environment.ReflectionProbes = std::make_shared<const std::vector<RenderReflectionProbeState>>(1, State);
		RenderProjection Projection;
		(void)Projection.Apply(Initial);
		auto Invalid = Initial;
		Invalid.Id = 2;
		State.Source.Faces[0].ContentRevision = 2;
		Invalid.Frame.Environment.ReflectionProbes = std::make_shared<const std::vector<RenderReflectionProbeState>>(1, State);
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(Invalid); }, "probe cannot reference incoherent source revision");
		Check(Projection.GetLastPublicationId() == 1 && Projection.GetFrame().Environment.ReflectionProbes ==
			Initial.Frame.Environment.ReflectionProbes, "invalid probe preserves last accepted immutable publication");
		Invalid = Initial; Invalid.Id = 2; Invalid.Frame.Environment.DirectionalShadows.CascadeCount = 5;
		CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(Invalid); }, "cascade budget rejects before mutation");
	}

	void TestLocalLights() {
		using namespace gargantuan;
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto Owner = std::make_shared<Part>();
		Owner->SetAnchored(true);
		Owner->SetCFrame(CFrame(3, 0, 0));
		Owner->SetParent(World);
		auto Holder = std::make_shared<Folder>();
		Holder->SetParent(Owner);
		auto Point = std::make_shared<PointLight>();
		Point->SetName("Point Witness");
		Point->SetLightColor({.25f, .5f, 1.0f});
		Point->SetLightRange(12.0f);
		Point->SetParent(World);
		auto Spot = std::make_shared<SpotLight>();
		Spot->SetName("Spot Witness");
		Spot->SetLightIntensity(42.0f);
		Spot->SetLightConeAngles({10.0f, 32.0f});
		Spot->SetLightCFrame(CFrame(0, 0, 2));
		Spot->SetParent(Holder);
		CheckThrows<std::invalid_argument>([&] { Spot->SetLightConeAngles({40.0f, 32.0f}); },
			"inverted spot cone does not commit");
		CheckThrows<std::invalid_argument>([&] { Spot->SetLightRange(0.0f); }, "zero light range is rejected");
		CheckThrows<std::invalid_argument>([&] { Point->SetLightIntensity(std::numeric_limits<float>::infinity()); },
			"non-finite intensity is rejected");
		CheckThrows<std::invalid_argument>([&] { Spot->SetLightCFrame(CFrame(glm::vec3(0), glm::mat3(2))); },
			"local light pose rejects a scaled rotation");

		RenderPublisher Publisher;
		RenderProjection Projection;
		const auto Publish = [&] { return Publisher.Publish(*World, RenderCameraInput{}, 640, 360); };
		const auto First = Publish();
		const auto FirstLights = First->Frame.Environment.LocalLights;
		const auto SpotId = Spot->GetObjectId();
		const auto PointId = Point->GetObjectId();
		const auto Find = [](const RenderPublicationPtr &Publication, ObjectId Id) -> const RenderLocalLightState * {
			const auto &Lights = Publication->Frame.Environment.LocalLights;
			if (!Lights) return nullptr;
			const auto Found = std::ranges::find(*Lights, Id, &RenderLocalLightState::Object);
			return Found != Lights->end() ? &*Found : nullptr;
		};
		const auto *FirstPoint = Find(First, PointId);
		const auto *FirstSpot = Find(First, SpotId);
		Check(FirstLights && FirstLights->size() == 2 && FirstPoint && FirstSpot &&
			FirstPoint->Kind == RenderLocalLightKind::Point && FirstPoint->Range == 12.0f &&
			FirstPoint->Color == glm::vec3(.25f, .5f, 1.0f) && FirstSpot->Kind == RenderLocalLightKind::Spot &&
			FirstSpot->Position == glm::vec3(3, 0, 2) && FirstSpot->Direction == glm::vec3(0, 0, -1) &&
			FirstSpot->InnerConeCosine > FirstSpot->OuterConeCosine && FirstSpot->Intensity == 42.0f,
			"PointLight and SpotLight publish stable, scoped identities and effective rigid world poses");
		(void)Projection.Apply(*First);
		const auto Quiet = Publish();
		Check(!Quiet->EnvironmentChanged && Quiet->Frame.Environment.LocalLights == FirstLights,
			"unchanged publication retains the same immutable light payload");
		(void)Projection.Apply(*Quiet);

		Owner->SetCFrame(CFrame(glm::vec3(10, 1, 0), glm::mat3(glm::vec3(0, 0, -1),
			glm::vec3(0, 1, 0), glm::vec3(1, 0, 0))));
		const auto Moved = Publish();
		const auto *MovedSpot = Find(Moved, SpotId);
		Check(Moved->EnvironmentChanged && MovedSpot && MovedSpot->Position == glm::vec3(12, 1, 0) &&
			MovedSpot->Direction == glm::vec3(-1, 0, 0) && FirstSpot && FirstSpot->Position == glm::vec3(3, 0, 2),
			"owner-only transform invalidates its descendant light without altering old publications");
		(void)Projection.Apply(*Moved);
		Holder->SetParent(World);
		const auto Reparented = Publish();
		const auto *DetachedSpot = Find(Reparented, SpotId);
		Check(Reparented->EnvironmentChanged && DetachedSpot && DetachedSpot->Position == glm::vec3(0, 0, 2),
			"same-world ancestor reparent refreshes the nearest BasePart binding");
		(void)Projection.Apply(*Reparented);

		Game->MarkPersistenceSubtreeArchivable();
		std::shared_ptr<Instance> SaveRoot = Game;
		std::istringstream Document(InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, SaveRoot));
		auto Saved = InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json, Document);
		const auto SavedSpot = Saved.Instance ?
			std::dynamic_pointer_cast<SpotLight>(Saved.Instance->FindFirstDescendant("Spot Witness")) : nullptr;
		Check(Saved.Ok && SavedSpot && SavedSpot->GetLightConeAngles() == Vector2(10, 32) &&
			SavedSpot->GetLightIntensity() == 42.0f && SavedSpot->GetLightCFrame().Position == glm::vec3(0, 0, 2),
			"generated local light schema restores authored cone, transform, and intensity");
		if (Saved.Instance) Saved.Instance->Destroy();

		Spot->SetParent(Game->GetService("ReplicatedStorage"));
		Point->SetLightEnabled(false);
		const auto Empty = Publish();
		Check(Empty->EnvironmentChanged && !Empty->Frame.Environment.LocalLights && World->GetLocalLights().size() == 1,
			"disabled and out-of-WorldRoot lights do not contribute");
		(void)Projection.Apply(*Empty);
		Point->Destroy();
		Check(World->GetLocalLights().empty(), "destroyed lights retire WorldRoot membership");

		for (std::size_t Index = 0; Index < MaximumRenderLocalLights + 2; ++Index)
			std::make_shared<PointLight>()->SetParent(World);
		Publisher.RequestFullResync();
		const auto Bounded = Publish();
		const auto BoundedLights = Bounded->Frame.Environment.LocalLights;
		Check(BoundedLights && BoundedLights->size() == MaximumRenderLocalLights &&
			std::ranges::is_sorted(*BoundedLights, {}, &RenderLocalLightState::Object) &&
			std::ranges::any_of(Bounded->Diagnostics, [](const auto &Diagnostic) {
				return Diagnostic.Issue == RenderExtractionIssue::PublicationOverflow;
			}), "local light capacity publishes the first sorted eligible IDs with an overflow diagnostic");
		(void)Projection.Apply(*Bounded);
		if (BoundedLights && !BoundedLights->empty()) {
			auto Invalid = *Bounded;
			++Invalid.Id;
			auto Duplicate = std::make_shared<std::vector<RenderLocalLightState>>(*BoundedLights);
			Duplicate->at(1).Object = Duplicate->front().Object;
			Invalid.Frame.Environment.LocalLights = std::move(Duplicate);
			CheckThrows<std::invalid_argument>([&] { (void)Projection.Apply(Invalid); },
				"projection rejects duplicate local light identities before mutation");
			Check(Projection.GetFrame().Environment.LocalLights == BoundedLights,
				"projection retains the previous immutable light list after rejection");
		}
		Game->Destroy();
	}

	void TestReflectionProbePublicationBudget() {
		using namespace gargantuan;
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto Assets = std::dynamic_pointer_cast<AssetService>(Game->GetService("AssetService"));
		const auto Face = Assets->RegisterMemoryImage("ProbeBudgetFace", 4, 4,
			std::vector<std::uint8_t>(4 * 4 * 4, 255));
		std::vector<std::shared_ptr<ReflectionProbe>> Probes;
		for (std::size_t Index = 0; Index <= MaximumRenderReflectionProbes; ++Index) {
			auto Probe = std::make_shared<ReflectionProbe>();
			Probe->SetParent(World);
			Probes.push_back(std::move(Probe));
		}
		const auto Valid = *std::ranges::max_element(Probes, {}, [](const auto &Probe) {
			return Probe->GetObjectId();
		});
		Valid->SetProbePositiveX(Face); Valid->SetProbeNegativeX(Face);
		Valid->SetProbePositiveY(Face); Valid->SetProbeNegativeY(Face);
		Valid->SetProbePositiveZ(Face); Valid->SetProbeNegativeZ(Face);
		RenderPublisher Publisher;
		auto Changes = Assets->DrainTextureChanges();
		Publisher.SetUiTextureChanges(std::move(Changes.Creates), std::move(Changes.Updates),
			std::move(Changes.Removes));
		const auto Publication = Publisher.Publish(*World, RenderCameraInput{}, 64, 64);
		Check(Publication->Frame.Environment.ReflectionProbes &&
			Publication->Frame.Environment.ReflectionProbes->size() == 1 &&
			Publication->Frame.Environment.ReflectionProbes->front().Object == Valid->GetObjectId(),
			"incomplete probes do not consume the 32 coherent probe publication slots");
		for (const auto &Probe : Probes) {
			Probe->SetProbePositiveX(Face); Probe->SetProbeNegativeX(Face);
			Probe->SetProbePositiveY(Face); Probe->SetProbeNegativeY(Face);
			Probe->SetProbePositiveZ(Face); Probe->SetProbeNegativeZ(Face);
		}
		Publisher.RequestFullResync();
		const auto Full = Publisher.Publish(*World, RenderCameraInput{}, 64, 64);
		Check(Full->Frame.Environment.ReflectionProbes &&
			Full->Frame.Environment.ReflectionProbes->size() == MaximumRenderReflectionProbes &&
			std::ranges::any_of(Full->Diagnostics, [](const auto &Diagnostic) {
				return Diagnostic.Issue == RenderExtractionIssue::PublicationOverflow &&
					Diagnostic.Message.find("coherent probe publication limit") != std::string::npos;
			}), "coherent probe publication stays capped at 32 with a diagnostic");
		Game->Destroy();

		Game = std::make_shared<DataModel>();
		World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		for (std::size_t Index = 0; Index <= MaximumRenderReflectionProbes * 8; ++Index)
			std::make_shared<ReflectionProbe>()->SetParent(World);
		RenderPublisher BoundedPublisher;
		const auto Bounded = BoundedPublisher.Publish(*World, RenderCameraInput{}, 64, 64);
		Check(!Bounded->Frame.Environment.ReflectionProbes &&
			std::ranges::any_of(Bounded->Diagnostics, [](const auto &Diagnostic) {
				return Diagnostic.Issue == RenderExtractionIssue::PublicationOverflow &&
					Diagnostic.Message.find("source inspection limit") != std::string::npos;
			}), "incomplete probe inspection has a finite diagnosed cap");
		Game->Destroy();
	}
}

static_assert(std::is_same_v<gargantuan::RenderPublicationPtr, std::shared_ptr<const gargantuan::RenderPublication>>);
static_assert(!std::is_pointer_v<decltype(gargantuan::RenderObjectCreate::Item)>);

int main(int Argc,char**Argv) {
	try {
		gargantuan::BootstrapNativeRuntimeSchema();
		if (Argc == 2 && std::string_view(Argv[1]) == "--rendering6-effects") {
			TestRenderingEffectsPublication(); return Failures ? 1 : 0;
		}
		if (Argc == 2 && std::string_view(Argv[1]) == "--terrain-edit-preparation") {
			TestSavedTerrainVisualPreparation(); return Failures ? 1 : 0;
		}
		if(Argc==2&&std::string_view(Argv[1])=="--mesh-lookup"){
			TestPublicationMeshLookupContracts();TestCompactIndexPayloads();TestAnimationPaletteContracts();TestDeformableAndGuiContracts();
			return Failures?1:0;
		}
		if(Argc==2&&std::string_view(Argv[1])=="--mesh-lookup-measure"){
			MeasurePublicationMeshLookupCohorts();return Failures?1:0;
		}
		if(Argc==2&&std::string_view(Argv[1])=="--terrain-budget-recovery"){
			TestOptionalTerrainPublicationBudget();TestHierarchicalTerrainPublicationBudget();
			return Failures?1:0;
		}
		TestCameraDepthConvention();
		TestSavedTerrainVisualPreparation();
		TestSceneEnvelopeLifecycle();
		TestProjectionOrderingAndIdentity();
		TestCompactTraversalOrderAndLifecycle();
		TestCompactTraversalStableDeltas();
		TestIndexedVisibilityLifecycle();
		TestIndexedTranslationMaintenance();
		TestCameraTransparencyContribution();
		TestDeformableAndGuiContracts();
		TestCompactIndexPayloads();
		TestAnimationPaletteContracts();
		TestAnimationVisibilityNearPlane();
		TestPublicationMeshLookupContracts();
		TestIncrementalPublisher();
		TestIncrementalWorldMembership();
		TestDirtyDomainsDoNotMaskFinalState();
		TestOptionalTerrainPublicationBudget();
		TestHierarchicalTerrainPublicationBudget();
		TestDirtyAccumulatorBoundsAndConsumers();
		TestRepeatedDirtyLoss();
		TestDelayedRecoveryReceipt();
		TestGlobalRecoveryPerScope();
		TestDirtySubscriptionReentry();
		TestCaughtUpDirtyReader();
		TestDirtyByteRecovery();
		TestSingleObjectBatchDirtyParity();
		TestEnvironmentLightingFoundation();
		TestRenderingEffectsPublication();
		TestLocalLights();
		TestReflectionProbeContracts();
		TestReflectionProbePublicationBudget();
		TestRetainedUiTextureLifecycle();
	} catch (const std::exception &Error) {
		std::cerr << "[Render:PublicationTest] unexpected exception: " << Error.what() << '\n';
		return 1;
	}
	if (Failures != 0) return 1;
	std::cout << "[Render:PublicationTest] All incremental publication tests passed\n";
	return 0;
}
