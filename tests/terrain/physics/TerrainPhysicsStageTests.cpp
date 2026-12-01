// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0

#include "terrain/PhysicsStage.hpp"
#include "terrain/TerrainMutation.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <atomic>
#include <thread>

namespace {
	using namespace gargantuan;
	using namespace gargantuan::terrain;

	void Require(bool Result, std::string_view Message) {
		if (!Result)
			throw std::runtime_error(std::string(Message));
	}

	ChunkPublicationCandidate MakePlane(ChunkKey Key, float Height, bool Geometry = true) {
		CollisionSurfaceMesh Mesh;
		Mesh.Positions = {{0,Height,0}, {32,Height,0}, {32,Height,32}, {0,Height,32}};
		Mesh.Indices = {0,2,1,0,3,2};
		Mesh.TriangleMaterials = {7,7};
		return {Key, nullptr, std::move(Mesh), Geometry};
	}

	PhysicsRaycastHit Ground(const PhysicsWorld &World, float X, float Z = 12.25f) {
		const auto Hit = World.Raycast({{X,7,Z}, {0,-9,0}, {}});
		Require(Hit.Succeeded() && Hit.HasHit(), "downward native ray");
		return Hit.Candidates.front();
	}

	void TestNativeCohort() {
		PhysicsWorldConfig Config;
		Config.CollisionResourceLimit = 3;
		PhysicsWorld World(Config);
		std::unique_ptr<StagedPublication> Late;
		{
			PhysicsStage Adapter(World);
			Require(Adapter.IsHealthy(), "terrain physics starts healthy");
			const std::array Initial{MakePlane({-1,0,0}, 1), MakePlane({0,0,0}, 1)};
			auto Staged = Adapter.Stage({}, Initial);
			Require(Staged.has_value() && Adapter.IsStaging() && Adapter.GetBodyCount() == 0,
				"staged bodies have no published terrain owner");
			Require(World.GetCollisionResidency().ActiveResources == 2, "native reserved cohort");
			const auto Reentered = Adapter.Stage({}, Initial);
			Require(!Reentered && Reentered.error() == EditStatus::Unavailable, "denied staging reentrancy");
			(*Staged)->Install(10);
			Require((*Staged)->IsInstalled() && !Adapter.IsStaging() && Adapter.GetBodyCount() == 2,
				"install cohort maps");
			const auto Left = Ground(World, -0.25f), Right = Ground(World, 0.25f);
			Require(Left.Body != Right.Body && Left.Position.y == 1 && Right.Position.y == 1 &&
				Left.Normal.y > .99f && Right.Normal.y > .99f, "native seam rays");
			const auto LeftOwner = Adapter.FindOwner(Left.Body), RightOwner = Adapter.FindOwner(Right.Body);
			Require(LeftOwner && RightOwner && LeftOwner->Key == ChunkKey{-1,0,0} &&
				RightOwner->SurfaceRevision == 10, "native query maps hidden bodies");

			PhysicsShapeCastRequest Shape;
			Shape.Shape.Kind = PhysicsQueryShapeKind::Sphere;
			Shape.Shape.Transform.Position = {0,4,12.25f};
			Shape.Shape.Radius = 0.4f;
			Shape.Direction = {0,-5,0};
			const auto ShapeHit = World.ShapeCast(Shape);
			Require(ShapeHit.Succeeded() && ShapeHit.HasHit() && ShapeHit.Candidates.front().Normal.y > .9f,
				"native sphere cast overlaps chunk seam");
			Shape.Shape.Transform.Position.y = 1.18f;
			const auto Overlap = World.Overlap({Shape.Shape, {}});
			Require(Overlap.Succeeded() && !Overlap.Bodies.empty(), "native overlap at chunk seam");
			const auto Mover = World.MoveKinematicCapsule({{-1,2.05f,12.25f}, .35f, 2.0f,
				{2,-0.1f,0}, {0,0,0}});
			Require(Mover.Succeeded() && Mover.AppliedTranslation.x > 1.9f && Mover.HasFloor &&
				Mover.FloorNormal.y > .9f,
				"kinematic capsule crosses split terrain surface");

			// The first edit body fits beside the originals. The following body
			// exceeds the real provider's live resource limit.
			const std::array TooMany{MakePlane({-1,0,0}, 2), MakePlane({0,0,0}, 2)};
			const auto Before = World.GetCollisionResidency();
			const auto Denied = Adapter.Stage({}, TooMany);
			const auto After = World.GetCollisionResidency();
			Require(!Denied && Denied.error() == EditStatus::PublicationDenied && !Adapter.IsStaging(),
				"provider failure rolls back a partly prepared cohort");
			Require(After.ActiveResources == 2 && After.ActiveConsumers == 2 &&
				After.CreatedResources == Before.CreatedResources + 1 &&
				After.RetiredResources == Before.RetiredResources + 1 &&
				After.FailedAdmissions == Before.FailedAdmissions + 1, "native accounting after partial denial");
			Require(Ground(World, -.25f).Body == Left.Body && Ground(World, .25f).Body == Right.Body,
				"provider denial retains old collision");

			auto Discarded = Adapter.Stage({}, std::span{TooMany}.first(1));
			Require(Discarded.has_value() && World.GetCollisionResidency().ActiveResources == 3,
				"explicitly discarded native candidate was admitted");
			Discarded->reset();
			Require(!Adapter.IsStaging() && Ground(World, -.25f).Body == Left.Body &&
				World.GetCollisionResidency().ActiveResources == 2, "discard restores prior native view");

			auto Replacement = Adapter.Stage({}, std::span{TooMany}.first(1));
			Require(Replacement.has_value(), "admit one replacement");
			(*Replacement)->Install(11);
			const auto New = Ground(World, -.25f);
			const auto NewOwner = Adapter.FindOwner(New.Body);
			Require(New.Body != Left.Body && New.Position.y == 2 && !World.IsBodyValid(Left.Body) &&
				!Adapter.FindOwner(Left.Body) && NewOwner && NewOwner->SurfaceRevision == 11,
				"install updates canonical ownership and retires old live body");

			auto Paint = MakePlane({-1,0,0}, 2, false);
			Paint.Collision.TriangleMaterials = {8,8};
			const auto BeforePaint = World.GetCollisionResidency();
			auto Painted = Adapter.Stage({}, std::span{&Paint, 1});
			Require(Painted.has_value(), "stage material-only revision");
			(*Painted)->Install(12);
			const auto PaintedOwner = Adapter.FindOwner(New.Body);
			Require(World.GetCollisionResidency().CreatedResources == BeforePaint.CreatedResources &&
				Ground(World, -.25f).Body == New.Body && PaintedOwner && PaintedOwner->SurfaceRevision == 12,
				"paint updates ownership metadata without native recook");

			ChunkPublicationCandidate Cleared{{-1,0,0}, nullptr, {}, true};
			auto Clearing = Adapter.Stage({}, std::span{&Cleared, 1});
			Require(Clearing.has_value(), "empty replacement can retire original");
			(*Clearing)->Install(13);
			Require(!World.Raycast({{-.25f,7,12.25f},{0,-9,0},{}}).HasHit() &&
				!World.IsBodyValid(New.Body) && Adapter.GetBodyCount() == 1, "chunk removal");

			auto Final = Adapter.Stage({}, std::span{TooMany}.first(1));
			Require(Final.has_value(), "staged handle outlives adapter test");
			Late = std::move(*Final);
		}
		Late->Install(14);
		Require(!Late->IsInstalled() && World.GetCollisionResidency().ActiveResources == 0 &&
			World.GetCollisionResidency().ActiveConsumers == 0, "teardown retires old and staged bodies");
	}

	void TestConditionedCook() {
		PhysicsWorld World(PhysicsWorldConfig{});
		PhysicsStage Adapter(World);
		constexpr std::uint32_t Width = 7;
		std::vector<Sample> Samples(Width * Width * Width, AirSample);
		// Hint forced below the provider area floor before interpolation conditioning.
		Samples[(2 * Width + 2) * Width + 2] = {-1,1};
		SurfaceMesh Visual;
		Require(ExtractSurface({Samples,4,4,4,1.0}, {}, Visual) == SurfaceStatus::Success, "closed sliver extraction");
		ChunkPublicationCandidate Chunk{{0,0,0}, nullptr, {}, true};
		for (const auto &Vertex : Visual.Vertices)
			Chunk.Collision.Positions.push_back(Vertex.Position);
		Chunk.Collision.Indices = Visual.Indices;
		Chunk.Collision.TriangleMaterials.resize(Visual.Indices.size() / 3, 1);
		const auto Rejected = Adapter.Stage({}, std::span{&Chunk, 1});
		Require(!Rejected && Rejected.error() == EditStatus::PublicationDenied, "actual provider rejects raw slivers");
		Require(BuildCollisionSurface(Visual, {}, Chunk.Collision) == SurfaceStatus::Success,
			"condition closed slivers without deleting any faces");
		auto Accepted = Adapter.Stage({}, std::span{&Chunk, 1});
		Require(Accepted.has_value(), "actual provider cooks condition-preserved shell");
		(*Accepted)->Install(1);
		const auto Hit = Ground(World, 1.0001f, 1.0001f);
		Require(Adapter.FindOwner(Hit.Body).has_value() && Hit.Position.y > 1.0f, "query conditioned closed shell");
	}

	void TestBudgetDiagnostics() {
		PhysicsStageLimits Footprint, PreparedBytes, LiveChunks;
		Footprint.MaxCohortChunks = 1;
		PreparedBytes.MaxCandidateBytes = 4 * sizeof(glm::vec3) + 6 * sizeof(std::uint32_t);
		LiveChunks.MaxLiveChunks = 1;
		struct Case {
			PhysicsStageLimits Limits;
			EditStatus Status;
			std::string_view Resource;
		};
		const std::array Cases{
			Case{Footprint, EditStatus::CollisionFootprintExceeded, "CollisionFootprint"},
			Case{PreparedBytes, EditStatus::CollisionPreparedBytesExceeded, "PreparedCollision"},
			Case{LiveChunks, EditStatus::CollisionChunksExceeded, "CollisionChunks"},
		};
		for (const auto &Test : Cases) {
			Require(GetEditStatusName(Test.Status) == "LimitExceeded" && GetEditResourceName(Test.Status) == Test.Resource &&
				!GetEditStatusDiagnostic(Test.Status).empty() &&
				GetEditStatusDiagnostic(Test.Status) != GetEditStatusDiagnostic(EditStatus::LimitExceeded),
				"collision budget keeps public status and supplies precise resource diagnostic");
			PhysicsWorld World(PhysicsWorldConfig{});
			PhysicsStage Adapter(World, Test.Limits);
			const auto Initial = MakePlane({0,0,0}, 1);
			auto First = Adapter.Stage({}, std::span{&Initial, 1});
			Require(First.has_value(), "single plane fits collision budget");
			(*First)->Install(3);
			const auto Prior = Ground(World, .25f);
			const auto Before = World.GetCollisionResidency();
			const std::array Excess{MakePlane({0,0,0}, 2), MakePlane({1,0,0}, 2)};
			const auto Denied = Adapter.Stage({}, Excess);
			const auto After = World.GetCollisionResidency();
			const auto Owner = Adapter.FindOwner(Prior.Body);
			Require(!Denied && Denied.error() == Test.Status && Adapter.IsHealthy() && !Adapter.IsStaging() &&
				Adapter.GetBodyCount() == 1 && Owner && Owner->SurfaceRevision == 3 &&
				Ground(World, .25f).Body == Prior.Body && Ground(World, .25f).Position.y == 1,
				"collision budget denial preserves the installed body and owner revision");
			Require(After.ActiveResources == Before.ActiveResources && After.ActiveConsumers == Before.ActiveConsumers &&
				After.CreatedResources == Before.CreatedResources && After.RetiredResources == Before.RetiredResources &&
				After.FailedAdmissions == Before.FailedAdmissions,
				"collision budget denial precedes provider allocation and publication");
			auto Retry = Adapter.Stage({}, std::span{Excess}.first(1));
			Require(Retry.has_value(), "smaller collision cohort remains admissible after denial");
			(*Retry)->Install(4);
			Require(Adapter.GetBodyCount() == 1 && Ground(World, .25f).Position.y == 2 && !World.IsBodyValid(Prior.Body),
				"bounded retry atomically replaces original collision");
		}
		Require(GetEditResourceName(EditStatus::LimitExceeded).empty(),
			"unclassified allocation or resource revision exhaustion has no collision category");
	}

	ChunkPublicationCandidate MakeTunnelChunk(int ChunkX, bool Open) {
		constexpr int Width = ChunkSide + 3;
		std::vector<Sample> Samples;
		Samples.reserve(Width * Width * Width);
		for (int Z = -1; Z <= ChunkSide + 1; ++Z)
			for (int Y = -1; Y <= ChunkSide + 1; ++Y)
				for (int X = -1; X <= ChunkSide + 1; ++X) {
					const float Box = static_cast<float>(std::max({
						std::abs(X + ChunkX * ChunkSide) - 12, std::abs(Y - 8) - 6, std::abs(Z - 10) - 7
					}));
					const float Tunnel = std::hypot(static_cast<float>(Y - 8), static_cast<float>(Z - 10)) - 1.9f;
					const float Field = Open ? std::max(Box, -Tunnel) : Box;
					Samples.push_back({static_cast<std::int16_t>(std::lround(200 * Field)), Field < 0 ? 1u : 0u});
				}
		SurfaceMesh Visual;
		Require(ExtractSurface({Samples,ChunkSide,ChunkSide,ChunkSide,1.0}, {}, Visual) == SurfaceStatus::Success,
			"volumetric tunnel fixture extraction");
		ChunkPublicationCandidate Result{{ChunkX,0,0}, nullptr, {}, true};
		Require(BuildCollisionSurface(Visual, {}, Result.Collision) == SurfaceStatus::Success,
			"volumetric tunnel fixture conditioning");
		return Result;
	}

	void TestTunnelFill() {
		PhysicsWorld World(PhysicsWorldConfig{});
		PhysicsStage Adapter(World);
		const std::array Open{MakeTunnelChunk(-1, true), MakeTunnelChunk(0, true)};
		auto Tunnel = Adapter.Stage({}, Open);
		Require(Tunnel.has_value(), "native two-chunk tunnel cook");
		(*Tunnel)->Install(1);
		const PhysicsRaycastRequest Passage{{-15,8,10}, {30,0,0}, {}};
		const PhysicsRaycastRequest Wall{{-15,11,10}, {30,0,0}, {}};
		Require(!World.Raycast(Passage).HasHit() && World.Raycast(Wall).HasHit(),
			"conditioned tunnel stays open across seam while surrounding rock remains");
		PhysicsShapeCastRequest Traverse;
		Traverse.Shape.Transform.Position = Passage.Origin;
		Traverse.Shape.Radius = .4f;
		Traverse.Direction = Passage.Direction;
		const auto Traversal = World.ShapeCast(Traverse);
		Require(Traversal.Succeeded() && !Traversal.HasHit(), "sphere traverses conditioned tunnel seam");

		const std::array Closed{MakeTunnelChunk(-1, false), MakeTunnelChunk(0, false)};
		auto Fill = Adapter.Stage({}, Closed);
		Require(Fill.has_value(), "native two-chunk tunnel fill cook");
		(*Fill)->Install(2);
		const auto Hit = World.Raycast(Passage);
		Require(Hit.Succeeded() && Hit.HasHit(), "filled tunnel now blocks the center query");
		const auto Owner = Adapter.FindOwner(Hit.Candidates.front().Body);
		Require(Owner && Owner->SurfaceRevision == 2, "tunnel fill publishes the replacement revision");
	}

	std::shared_ptr<const PhysicsTriangleMesh> CanonicalPlane(std::string Name) {
		auto Mesh = std::make_shared<PhysicsTriangleMesh>();
		Mesh->ResourceId = std::move(Name); Mesh->ContentRevision = 1;
		Mesh->Positions = std::make_shared<const std::vector<glm::vec3>>(
			std::initializer_list<glm::vec3>{{0,1,0},{32,1,0},{32,1,32},{0,1,32}});
		Mesh->Indices = std::make_shared<const std::vector<std::uint32_t>>(
			std::initializer_list<std::uint32_t>{0,2,1,0,3,2});
		return Mesh;
	}

	void TestDetachedCookAndAtomicSwap() {
		PhysicsWorld World(PhysicsWorldConfig{});
		PhysicsStage Adapter(World);
		const std::array Initial{MakePlane({0,0,0}, 1)};
		auto Old = Adapter.Stage({}, Initial); Require(bool(Old), "initial detached-cook fixture"); (*Old)->Install(1);
		const auto OldBody = Ground(World, 12).Body;
		const std::array Changed{MakeTunnelChunk(0, true)};
		auto Prepared = Adapter.ReservePreparation({}, Changed);
		Require(Prepared && *Prepared, "native backend returns detached preparation");
		const auto Reserved = World.GetCollisionResidency();
		Require(Reserved.MeshPreparationBatches == 1 && Reserved.PreparedCanonicalBytes > 0 &&
			Reserved.PreparedNativeReservationBytes > 0 && Reserved.PreparedScratchReservationBytes > 0 &&
			Reserved.ActiveConsumers == 1 && Ground(World, 12).Body == OldBody,
			"reservation cannot expose new collision or remove prior bodies");
		std::atomic<bool> Finished{};
		EditStatus Status{EditStatus::PreparationFailed};
		std::jthread Worker([&] {
			ExecutionDomainScope Domain(ExecutionDomain::Worker);
			Status = (*Prepared)->Prepare({}); Finished.store(true, std::memory_order_release);
		});
		unsigned Queries{};
		do { Require(Ground(World, 12).Body == OldBody, "queries retain old collision while detached worker cooks"); ++Queries; }
		while (!Finished.load(std::memory_order_acquire) && Queries < 1000);
		Worker.join(); Require(Status == EditStatus::Committed && Queries > 0, "detached cook completed off Main");
		Require(World.GetCollisionResidency().ActiveConsumers == 1 && Ground(World, 12).Body == OldBody,
			"completed immutable result is not collision readiness");
		auto Wrong = Changed; Wrong[0].Collision.Positions[0].Y += .25f;
		const auto Rejected = Adapter.StagePrepared({}, Wrong, *Prepared);
		Require(!Rejected && Rejected.error() == EditStatus::Stale,
			"same key with different geometry rejects cooked result");
		auto Installed = Adapter.StagePrepared({}, Changed, *Prepared);
		Require(bool(Installed), "prepared geometry stages in one Main safe point");
		(*Installed)->Install(2); Require((*Installed)->IsInstalled(), "prepared cohort atomic install");
		Require(World.GetCollisionResidency().MeshPreparationBatches == 0 &&
			World.GetCollisionResidency().PreparedNativeReservationBytes == 0,
			"adoption transfers and releases reservation exactly once");
		const auto Passage = World.Raycast({{-1,8,10},{30,0,0},{}});
		Require(Passage.Succeeded() && !Passage.HasHit(), "prepared tunnel preserves exact open passage query");
		Require(!Adapter.StagePrepared({}, Changed, *Prepared), "prepared result cannot be admitted twice");
		const auto OldInstalled = Adapter.GetBodyCount();
		const std::array Replacement{MakePlane({0,0,0}, 3)};
		auto Rollback = Adapter.ReservePreparation({}, Replacement);
		Require(Rollback && *Rollback && (*Rollback)->Prepare({}) == EditStatus::Committed, "prepared rollback fixture");
		{ auto Staged = Adapter.StagePrepared({}, Replacement, *Rollback); Require(bool(Staged), "prepared rollback stages"); }
		Require(Adapter.GetBodyCount() == OldInstalled && !Adapter.IsStaging() &&
			World.GetCollisionResidency().MeshPreparationBatches == 0 && !World.Raycast({{-1,8,10},{30,0,0},{}}).HasHit(),
			"discard after prepared live staging retires additions and keeps old collision");
	}

	void TestDetachedCookBoundsAndLifetime() {
		PhysicsWorldConfig Config; Config.CollisionResourceLimit = 2;
		auto World = std::make_unique<PhysicsWorld>(Config);
		const std::array Size{PhysicsMeshPreparationSize{4,6}};
		auto First = World->ReserveMeshPreparation(Size); auto Second = World->ReserveMeshPreparation(Size);
		Require(First && *First && Second && *Second && !World->ReserveMeshPreparation(Size),
			"aggregate resource permits reserve before dispatch");
		const auto Source = CanonicalPlane("cook/bounded");
		PhysicsBodyDesc Body; Body.Anchored = true; Body.Shape = {PhysicsShapeKind::StaticTriangleMesh,glm::vec3(1),Source};
		Require(!World->CreateBody(Body).IsValid(), "synchronous admissions cannot steal reserved resources");
		Second->reset(); Require(World->GetCollisionResidency().MeshPreparationBatches == 1,
			"abandoned permit returns all charges");
		Require((*First)->SetSources(std::array{Source}).Succeeded(), "bind exact immutable canonical input");
		Require(!(*First)->SetSources(std::array{Source}).Succeeded(), "source binding is one-shot");
		std::stop_source Stop; Stop.request_stop();
		Require(!(*First)->Run(Stop.get_token()).Succeeded() && World->GetCollisionResidency().MeshPreparationBatches == 0,
			"canceled cook releases reservation without publication");
		bool Denied{};
		{ ExecutionDomainScope Domain(ExecutionDomain::Worker);
			try { static_cast<void>(World->ReserveMeshPreparation(Size)); } catch (const std::logic_error &) { Denied = true; } }
		Require(Denied, "worker cannot reserve from a live world");
		auto Late = World->ReserveMeshPreparation(Size); Require(Late && *Late, "late result fixture");
		Require((*Late)->SetSources(std::array{Source}).Succeeded(), "late fixture canonical binding");
		World.reset(); Require(!(*Late)->Run({}).Succeeded(), "retired world invalidates detached work without dereferencing it");
		Late->reset();

		World = std::make_unique<PhysicsWorld>(PhysicsWorldConfig{});
		auto Successful = World->ReserveMeshPreparation(Size); Require(Successful && *Successful, "adoption lifetime fixture");
		Require((*Successful)->SetSources(std::array{Source}).Succeeded() && (*Successful)->Run({}).Succeeded(), "valid detached mesh cook");
		PhysicsWorld Other(PhysicsWorldConfig{});
		Require(!Other.AdmitMeshPreparation(*Successful), "different world cannot adopt a foreign permit");
		auto Adopted = World->AdmitMeshPreparation(*Successful); Require(bool(Adopted), "Main adopts valid batch");
		Require(World->CreateBody(Body).IsValid(), "adopted native mesh is reused by exact canonical identity");
		World.reset(); Adopted->reset(); Successful->reset();

		PhysicsWorld Scratch(PhysicsWorldConfig{});
		const std::array LargeSize{PhysicsMeshPreparationSize{120000,3}};
		std::vector<std::shared_ptr<PhysicsMeshPreparation>> Held;
		for (int I = 0; I < 3; ++I) { auto P = Scratch.ReserveMeshPreparation(LargeSize); Require(P && *P, "scratch budget permits bounded batch"); Held.push_back(*P); }
		Require(!Scratch.ReserveMeshPreparation(LargeSize) &&
			Scratch.GetCollisionResidency().PreparedScratchReservationBytes <= Scratch.GetCollisionResidency().PreparationScratchLimit,
			"aggregate scratch reservation denies before source allocation");
		Held.clear(); Require(Scratch.GetCollisionResidency().MeshPreparationBatches == 0, "scratch permits retire cleanly");
		Require(!Scratch.ReserveMeshPreparation(std::array{PhysicsMeshPreparationSize{2,3}}), "malformed count denied before dispatch");
		auto Bad = Scratch.ReserveMeshPreparation(Size); Require(Bad && *Bad, "malformed canonical fixture");
		auto Mutable = std::make_shared<PhysicsTriangleMesh>(*CanonicalPlane("cook/invalid"));
		Mutable->Indices = std::make_shared<const std::vector<std::uint32_t>>(std::initializer_list<std::uint32_t>{0,2,99,0,3,2});
		const std::shared_ptr<const PhysicsTriangleMesh> Invalid = Mutable;
		Require((*Bad)->SetSources(std::array{Invalid}).Succeeded() && !(*Bad)->Run({}).Succeeded() &&
			Scratch.GetCollisionResidency().MeshPreparationBatches == 0, "invalid canonical input fails closed and returns permit");

		std::array<std::shared_ptr<PhysicsMeshPreparation>, 2> Parallel;
		std::array<PhysicsOperationResult, 2> Results;
		for (std::size_t I = 0; I < Parallel.size(); ++I) {
			auto Permit = Scratch.ReserveMeshPreparation(Size); Require(Permit && *Permit, "parallel fixture reserve");
			Parallel[I] = *Permit;
			Require(Parallel[I]->SetSources(std::array{CanonicalPlane("cook/parallel/" + std::to_string(I))}).Succeeded(), "parallel fixture bind");
		}
		std::atomic<unsigned> Arrived{};
		std::jthread A([&] { ExecutionDomainScope Domain(ExecutionDomain::Worker); Arrived.fetch_add(1); while (Arrived.load() != 2) std::this_thread::yield(); Results[0] = Parallel[0]->Run({}); });
		std::jthread B([&] { ExecutionDomainScope Domain(ExecutionDomain::Worker); Arrived.fetch_add(1); while (Arrived.load() != 2) std::this_thread::yield(); Results[1] = Parallel[1]->Run({}); });
		A.join(); B.join();
		Require(Results[0].Succeeded() && Results[1].Succeeded(), "independent detached native mesh cooks may execute concurrently");
		Parallel = {}; Require(Scratch.GetCollisionResidency().MeshPreparationBatches == 0, "unadopted parallel results retire all charges");
	}
}

int main() {
	try {
		TestNativeCohort();
		TestConditionedCook();
		TestBudgetDiagnostics();
		TestTunnelFill();
		TestDetachedCookAndAtomicSwap();
		TestDetachedCookBoundsAndLifetime();
		std::cout << "[Terrain:PhysicsStage] Native staging and conditioned cook checks passed\n";
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Terrain:PhysicsStage] " << Error.what() << '\n';
		return 1;
	}
}
