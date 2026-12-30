// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "PixelGridFixture.hpp"
#include "gargantuan/blockgrid/Edit.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/render/RenderProjection.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "render/RenderGeometrySelection.hpp"

#include <SDL3/SDL.h>
#include <array>
#include <chrono>
#include <cmath>
#include <map>

namespace gargantuan {
	struct EditorViewportRendererTestAccess {
		static SDLRendererMetrics Metrics(const EditorViewportRenderer &View) { return View.GetMetricsForTesting(); }
	};
}

namespace {
	using namespace gargantuan;
	using namespace gargantuan::gridtest;
	using Clock = std::chrono::steady_clock;

	std::size_t Bytes(const RenderMeshCreate &Mesh) {
		return Mesh.Vertices->size() * sizeof(RenderVertex) +
			Mesh.GetIndexCount() * (Mesh.Indices ? sizeof(std::uint32_t) : sizeof(std::uint16_t));
	}

	struct Frame {
		double PublishUs{}, ProjectUs{};
		std::size_t Uploaded{}, Resident{}, FineTriangles{}, FarTriangles{}, Variants{};
	};

	struct Scene {
		std::shared_ptr<DataModel> Game = std::make_shared<DataModel>();
		std::shared_ptr<Workspace> Space = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		RenderPublisher Publisher;
		RenderProjection Projection;
		std::map<RenderMeshIdentity, RenderMeshCreate> Meshes;

		void Configure(bool Enabled, float Enter = 128.f) {
			WorldVisualPolicy Policy;
			Policy.Enabled = Enabled;
			Policy.BlockGridLod = true;
			Policy.LodEnterDistance = Enter;
			MutationGateway Gateway;
			const auto Result = Gateway.Apply(ConfigureWorldVisualsCommand{
				Space->GetObjectId(), Game->GetObjectId(), Policy}, ScriptSecurityContext::ServerRuntime());
			if (!Result.Succeeded()) throw std::runtime_error(Result.Message);
		}

		std::shared_ptr<BlockGrid> Find(const char *Name) const {
			auto Grid = std::dynamic_pointer_cast<BlockGrid>(Space->FindFirstChild(Name, false));
			Check(Grid != nullptr, "missing visual owner");
			return Grid;
		}

		bool Ready(const RenderGeometryVariant &Variant) const {
			return Projection.GetMeshRevisions(Variant.Mesh) == std::pair{Variant.TopologyRevision, Variant.VertexRevision}
				&& Meshes.contains(Variant.Mesh);
		}

		Frame Publish(float Distance = 240.f) {
			Frame Out;
			const auto Camera = MakeLookAtRenderCameraInput({0, 6, Distance}, {0, 6, 0}, {0, 1, 0}, 70);
			const auto Start = Clock::now();
			const auto Packet = Publisher.Publish(*Space, Camera, 960, 600);
			const auto Middle = Clock::now();
			Check(Packet && Packet->VisualAttachmentsComplete && Packet->Diagnostics.empty(), "incomplete visual publication");
			(void)Projection.Apply(*Packet);
			Out.PublishUs = std::chrono::duration<double, std::micro>(Middle - Start).count();
			Out.ProjectUs = std::chrono::duration<double, std::micro>(Clock::now() - Middle).count();
			if (Packet->FullResync) Meshes.clear();
			Check(Packet->MeshVertexUpdates.empty(), "unexpected isolated-cube patch in dense scene");
			for (const auto &Removed : Packet->MeshRemoves) Check(Meshes.erase(Removed.Mesh) == 1, "lost mesh retirement");
			for (const auto &Mesh : Packet->MeshCreates) {
				Check(Meshes.emplace(Mesh.Mesh, Mesh).second, "duplicate mesh creation");
				Out.Uploaded += Bytes(Mesh);
			}
			Check(Projection.GetMeshCount() == Meshes.size(), "projected resource count diverged");
			for (const auto &[Id, Mesh] : Meshes) Out.Resident += Bytes(Mesh);
			const auto Count = [&](const RenderProjectedObject &Draw) {
				if (!Draw.Visible || !Draw.Mesh) return;
				Out.FineTriangles += Meshes.at(*Draw.Mesh).GetIndexCount() / 3;
				RenderGeometrySelectionState State;
				const auto *Variant = SelectRenderGeometryVariant(Draw, 1, 240.f, true,
					[&](const auto &V) { return Ready(V); }, State);
				Out.Variants += bool(Variant);
				Out.FarTriangles += Meshes.at(Variant ? Variant->Mesh : *Draw.Mesh).GetIndexCount() / 3;
			};
			for (const auto &[Id, Draw] : Projection.GetObjects()) Count(Draw);
			for (const auto &Draw : Projection.GetBlockGridDraws()) Count(Draw);
			return Out;
		}

		void Edit(const BlockGrid &Grid, blockgrid::Cell Cell, std::uint16_t Value) {
			auto Request = std::make_shared<blockgrid::EditRequest>();
			Request->ExpectedRevision = Grid.GetBlockRevision();
			Request->Writes.push_back({blockgrid::SingleCell(Cell), {Value, 0}});
			MutationGateway Gateway;
			Check(Gateway.Apply(SubmitBlockGridEditCommand{Grid.GetObjectId(), Game->GetObjectId(), Request},
				ScriptSecurityContext::CoreTrusted()).Succeeded(), "visual fixture edit failed");
		}
	};

	// Compare exact unit surfaces, including the walls of holes, across
	// different partitions. A bounding box or face count would miss tint swaps.
	using Surface = std::map<std::array<int, 4>, std::array<std::uint8_t, 4>>;

	void Expand(Surface &Faces, const RenderMeshCreate &Mesh) {
		const auto &Vertices = *Mesh.Vertices;
		Check(Vertices.size() % 4 == 0 && Mesh.GetIndexCount() == 6 * (Vertices.size() / 4), "expected cube quads");
		for (std::size_t I = 0; I < Vertices.size(); I += 4) {
			const auto &First = Vertices[I];
			const auto Normal = First.Normal;
			for (std::size_t Triangle : {0u, 3u}) {
				const auto Base = I / 4 * 6 + Triangle;
				const auto At = [&](unsigned J) { return Vertices.at(Mesh.GetIndex(Base + J)).Position; };
				Check(glm::dot(glm::cross(At(1) - At(0), At(2) - At(0)), Normal) > 0, "flipped face winding");
			}
			const int Axis = Normal.x ? 0 : Normal.y ? 1 : 2;
			const int U = (Axis + 1) % 3, V = (Axis + 2) % 3;
			const auto A = glm::ivec3(First.Position), B = glm::ivec3(Vertices[I + 2].Position);
			Check(B[U] > A[U] && B[V] > A[V] && B[Axis] == A[Axis], "degenerate visual rectangle");
			for (int J = 0; J < 4; ++J)
				Check(Vertices[I + J].Tint == First.Tint && Vertices[I + J].Normal == Normal, "face attributes changed");
			for (int Y = A[V]; Y < B[V]; ++Y) for (int X = A[U]; X < B[U]; ++X)
				Check(Faces.emplace(std::array{2 * Axis + int(Normal[Axis] < 0), A[Axis], X, Y}, First.Tint).second,
					"overlapping coplanar visual faces");
		}
	}

	Surface Coverage(const Scene &S, ObjectId Owner, bool Far) {
		Surface Faces;
		const auto Add = [&](const RenderProjectedObject &Draw) {
			if (Draw.Item.Object != Owner || !Draw.Visible || !Draw.Mesh) return;
			const auto &Variants = Draw.GeometryVariants;
			if (Far && Variants) Check(S.Ready(Variants->front()), "incomplete variant mesh");
			Expand(Faces, S.Meshes.at(Far && Variants ? Variants->front().Mesh : *Draw.Mesh));
		};
		Add(S.Projection.GetObjects().at(Owner));
		for (const auto &Draw : S.Projection.GetBlockGridDraws()) Add(Draw);
		Check(!Faces.empty(), "missing exposed surface");
		return Faces;
	}

	// Independent of page grouping and leaf shortcuts. Enumerate exposed
	// unit faces through ordinary cell lookups on the exact authoritative field.
	Surface ExpectedFaces(const blockgrid::Field &Field) {
		Surface Faces;
		Field.ForEachOccupied([&](blockgrid::Cell Cell, blockgrid::Block Block) {
			const auto &Color = Field.GetDefinition(Block.Definition).Color;
			std::array<std::uint8_t, 4> Tint{0, 0, 0, 255};
			for (unsigned I = 0; I < 3; ++I) Tint[I] = std::uint8_t(std::lround(Color[I] * 255.f));
			const std::array P{Cell.X, Cell.Y, Cell.Z};
			for (int I = 0; I < 3; ++I) for (int Step : {-1, 1}) {
				auto N = P;
				N[I] += Step;
				if (Field.Get({N[0], N[1], N[2]}).Definition != blockgrid::Air) continue;
				Faces.emplace(std::array{2*I + int(Step < 0), P[I] + int(Step > 0), P[(I+1)%3], P[(I+2)%3]}, Tint);
			}
		});
		return Faces;
	}

	void CheckLeafCoverage(bool Paged) {
		Scene S;
		S.Configure(Paged);
		auto Grid = std::make_shared<BlockGrid>();
		Grid->SetCanCollide(false);
		blockgrid::Field Seed;
		// Uniform, mixed-full, dense-with-cavity and sparse leaves around
		// the eight-page origin. Include two opposite air-facing boundaries.
		const std::vector<blockgrid::Write> Writes{
			{{{-8,-8,-8}, {8,8,8}}, {blockgrid::Stone, 0}},
			{{{-7,-7,-7}, {-3,-3,-3}}, {blockgrid::Brick, 0}},
			{{{1,1,1}, {4,4,4}}, {}},
			{{{8,0,-1}, {11,1,1}}, {blockgrid::Brick, 0}},
			{{{-9,-1,0}, {-8,1,1}}, {blockgrid::Stone, 0}},
		};
		Check(Seed.Apply(Writes), "leaf coverage seed failed");
		Grid->RestoreField(std::move(Seed));
		Grid->SetParent(S.Space);
		const auto Verify = [&] {
			S.Publish();
			Check((!S.Projection.GetBlockGridDraws().empty()) == Paged, "wrong leaf coverage publication mode");
			const auto Expected = ExpectedFaces(Grid->GetField());
			for (bool Far : {false, true})
				Check(Coverage(S, Grid->GetObjectId(), Far) == Expected, "edited solid or cavity surface diverged");
		};
		Verify();
		for (auto P : {blockgrid::Cell{-1,-1,-1}, {0,-1,-1}, {0,0,-1}, {0,0,0}, {7,0,-1}, {8,0,-1}}) {
			const auto Initial = Grid->GetField().Get(P);
			S.Edit(*Grid, P, blockgrid::Air);
			Verify();
			S.Edit(*Grid, P, Initial.Definition);
			Verify();
		}
	}

	void CheckGridBudget() {
		Scene S;
		S.Configure(true);
		Check(
			!S.Publisher.SetGridRenderBudget({24, 1, 8192}) && !S.Publisher.SetGridRenderBudget({16, 3, 8192}) &&
				!S.Publisher.SetGridRenderBudget({32, 1, 65536}),
			"unsupported grid budget"
		);
		Check(S.Publisher.SetGridRenderBudget({16, 0, 8192}), "compact budget");
		auto Grid = std::make_shared<BlockGrid>();
		Grid->SetName("Compact");
		Grid->SetCanCollide(false);
		blockgrid::Field Seed;
		const std::vector<blockgrid::Write> Writes{
			{{{-32, -16, -1}, {32, 16, 0}}, {blockgrid::Brick, 0}},
			{{{-23, -3, -4}, {-9, 6, 3}}, {blockgrid::Stone, 0}},
		};
		Check(Seed.Apply(Writes), "compact seed");
		Grid->RestoreField(std::move(Seed));
		Grid->SetParent(S.Space);
		const auto Verify = [&](std::size_t Pages) {
			const auto Revision = Grid->GetBlockRevision();
			const auto Frame = S.Publish();
			Check(S.Projection.GetBlockGridDraws().size() == Pages, "wrong partition or missing page");
			Check(Grid->GetBlockRevision() == Revision, "publishing changed the field");
			const auto Expected = ExpectedFaces(Grid->GetField());
			for (bool Far : {false, true})
				Check(Coverage(S, Grid->GetObjectId(), Far) == Expected, "compact seam or variant mismatch");
			return Frame;
		};
		// Eight thin pages plus four across Z=0. Budget changes cannot repartition a live owner.
		Check(Verify(12).Variants == 0 && Verify(12).Variants == 0, "preparation cap ignored");
		Check(S.Publisher.SetGridRenderBudget({32, 1, 16384}), "single-job budget");
		for (std::size_t Count = 1; Count <= 12; ++Count)
			Check(Verify(12).Variants == Count, "single-job LOD did not progress exactly once");
		for (auto P : {blockgrid::Cell{-17, -1, 0}, {-16, 0, 0}, {-16, 1, -1}, {15, 0, -1}, {16, 0, -1}}) {
			const auto Initial = Grid->GetField().Get(P);
			S.Edit(*Grid, P, blockgrid::Air);
			Verify(12);
			S.Edit(*Grid, P, Initial.Definition);
			Verify(12);
		}
		S.Publisher.RequestFullResync();
		Verify(12);
		Run(S.Game,
			R"(
			local G = game:GetService("Workspace"):FindFirstChild("Compact")
			G:DefineBlock("project:compact_custom", {Shape="Cube"})
		)",
			"CompactDefinition");
		Check(Grid->GetField().GetDefinitionCount() == 1, "custom definition not installed");
		Verify(6);
		S.Edit(*Grid, {-16, 0, 0}, blockgrid::Air);
		Verify(6);
		S.Configure(false);
		Verify(0);
		S.Configure(true);
		Verify(6);
	}

	void CheckAutomaticPageAdmission() {
		Scene S;
		S.Configure(true);
		const auto Add = [&](int Count, int Z) {
			auto Grid = std::make_shared<BlockGrid>();
			Grid->SetCanCollide(false);
			blockgrid::Field Seed;
			std::vector<blockgrid::Write> Writes;
			for (int I = 0; I < Count; ++I)
				Writes.push_back({blockgrid::SingleCell({-256 + 16 * I, 0, Z}), {blockgrid::Brick, 0}});
			Check(Seed.Apply(Writes) && Seed.GetLeafCount() == Writes.size(), "automatic page seed");
			Grid->RestoreField(std::move(Seed));
			Grid->SetParent(S.Space);
			return Grid;
		};
		const auto A = Add(16, -1);
		const auto B = Add(16, 0);
		const auto C = Add(17, 1);
		const auto Verify = [&](std::size_t Count) {
			const auto Before = std::array{A->GetBlockRevision(), B->GetBlockRevision(), C->GetBlockRevision()};
			S.Publish();
			Check(S.Meshes.size() == Count && S.Projection.GetBlockGridDraws().size() == Count,
				"wrong admission count or retained mesh");
			Check(Before == std::array{A->GetBlockRevision(), B->GetBlockRevision(), C->GetBlockRevision()},
				"visual admission mutated the field");
			for (const auto &Grid : {A, B, C})
				if (Grid->GetVisible())
					Check(Coverage(S, Grid->GetObjectId(), false) == ExpectedFaces(Grid->GetField()),
						"automatic admission lost faces");
		};
		const auto Show = [&](bool Visible) {
			A->SetVisible(Visible);
			B->SetVisible(Visible);
			C->SetVisible(Visible);
		};
		Check(S.Publisher.SetGridRenderBudget({16, 0, 32768}, true), "automatic page budget");
		C->SetVisible(false);
		Verify(16 + 8); // Two fresh owners share one allowance, independent of visitation order.
		S.Publisher.RequestFullResync();
		Verify(16 + 8);
		Check(S.Publisher.SetGridRenderBudget({16, 0, 32768}), "manual page budget");
		Verify(16 + 8); // No live repartition.
		Show(false);
		Verify(0);
		Show(true);
		Verify(16 + 16 + 17);
		Check(S.Publisher.SetGridRenderBudget({16, 0, 32768}, true), "automatic re-entry");
		Verify(16 + 16 + 17);
		Show(false);
		Verify(0);
		C->SetVisible(true);
		Verify(9); // The first leaf beyond the allowance keeps the whole owner at 32.
		A->SetVisible(true);
		Verify(9 + 16);
		S.Edit(*A, {0, 0, -1}, blockgrid::Stone);
		Verify(9 + 17); // Ordinary growth does not reevaluate the initial allowance.
		S.Edit(*A, {0, 0, -1}, blockgrid::Air);
		Verify(9 + 16);
		B->SetVisible(true);
		Verify(9 + 16 + 16); // A fresh publication replenishes the allowance.
		Show(false);
		Verify(0);
		Show(true);
		Check(!S.Publisher.SetGridRenderBudget({24, 0, 32768}), "invalid policy changed the source");
		Verify(9 + 16 + 8);
	}

	void CheckCompactGrowth() {
		Scene S;
		S.Configure(true);
		Check(S.Publisher.SetGridRenderBudget({16, 0, 32768}), "compact growth budget");
		auto Grid = std::make_shared<BlockGrid>();
		Grid->SetCanCollide(false);
		blockgrid::Field Seed;
		std::vector<blockgrid::Write> Writes;
		for (int X = -32; X < 32; X += 8)
			for (int Y = -32; Y < 32; Y += 8)
				for (int Z = 0; Z < 32; Z += 8)
					Writes.push_back({blockgrid::SingleCell({X, Y, Z}), {blockgrid::Brick, 0}});
		Check(Seed.Apply(Writes) && Seed.GetLeafCount() == 256, "compact growth seed");
		Grid->RestoreField(std::move(Seed));
		Grid->SetParent(S.Space);
		const auto Verify = [&](std::size_t Count) {
			const auto Before = Grid->GetBlockRevision();
			S.Publish();
			Check(
				S.Meshes.size() == Count && S.Projection.GetBlockGridDraws().size() == Count,
				"old partitions leaked or were partially replaced"
			);
			Check(
				Grid->GetBlockRevision() == Before &&
					Coverage(S, Grid->GetObjectId(), false) == ExpectedFaces(Grid->GetField()),
				"growth changed logical geometry"
			);
		};
		Verify(32);
		S.Edit(*Grid, {-40, -8, 24}, blockgrid::Stone);
		Check(Grid->GetField().GetLeafCount() == 257, "growth did not cross the eligibility threshold");
		Verify(5);
		S.Edit(*Grid, {-40, -8, 24}, blockgrid::Air);
		Verify(4);
		S.Publisher.RequestFullResync();
		Verify(4);
		Grid->SetVisible(false);
		S.Publish();
		Check(S.Meshes.empty() && S.Projection.GetBlockGridDraws().empty(), "hidden owner survived");
		Grid->SetVisible(true);
		Verify(32);
	}

	// The unused custom shape keeps the second field on the general emitter.
	// Compare ordered data, including UVs and tangents beyond face coverage.
	void CheckCubePreparation(bool Paged, int Side) {
		Scene S;
		S.Configure(Paged);
		blockgrid::Field Seed;
		const blockgrid::Cell Corner{-1, -1, -1};
		const std::vector<blockgrid::Write> Cube{
			{{{-Side, -Side, -Side}, {0, 0, 0}}, {blockgrid::Stone, 0}},
		};
		const std::vector<blockgrid::Write> Changes{
			{blockgrid::SingleCell(Corner), {}},
			{blockgrid::SingleCell({-Side, -1, -1}), {blockgrid::Brick, 7}},
		};
		Check(Seed.Apply(Cube) && Seed.Apply(Changes), "cube seed failed");
		auto Reference = Seed;
		Check(Reference.Define({"project:spare", blockgrid::Shape::Wedge}), "unused definition failed");
		const auto Attach = [&](blockgrid::Field Field) {
			auto Grid = std::make_shared<BlockGrid>();
			Grid->SetCanCollide(false);
			Grid->RestoreField(std::move(Field));
			Grid->SetParent(S.Space);
			return Grid;
		};
		const auto A = Attach(std::move(Seed)), B = Attach(std::move(Reference));
		const auto Fine = [&](const BlockGrid &Grid) {
			std::map<std::array<float, 6>, const RenderMeshCreate *> Out;
			const auto Add = [&](const RenderProjectedObject &Draw) {
				if (Draw.Item.Object != Grid.GetObjectId() || !Draw.Mesh || !Draw.Visible) return;
				const auto &Mesh = S.Meshes.at(*Draw.Mesh);
				const auto Low = Mesh.Bounds.Minimum, High = Mesh.Bounds.Maximum;
				Check(Out.emplace(std::array{Low.x, Low.y, Low.z, High.x, High.y, High.z}, &Mesh).second,
					"repeated cube bounds");
			};
			Add(S.Projection.GetObjects().at(Grid.GetObjectId()));
			for (const auto &Draw : S.Projection.GetBlockGridDraws()) Add(Draw);
			return Out;
		};
		const auto Compare = [&] {
			S.Publish();
			Check((!S.Projection.GetBlockGridDraws().empty()) == Paged, "wrong planned surface publication mode");
			const auto Left = Fine(*A), Right = Fine(*B);
			Check(!Left.empty() && Left.size() == Right.size(), "fine page count changed");
			for (const auto &[Bounds, X] : Left) {
				const auto *Y = Right.at(Bounds);
				Check(X->Vertices && Y->Vertices && X->Indices && Y->Indices && *X->Indices == *Y->Indices &&
					X->Vertices->size() == Y->Vertices->size(), "cube face order changed");
				for (std::size_t I = 0; I < X->Vertices->size(); ++I) {
					const auto &U = X->Vertices->at(I), &V = Y->Vertices->at(I);
					Check(U.Position == V.Position && U.Normal == V.Normal && U.TextureCoordinate == V.TextureCoordinate &&
						U.Tangent == V.Tangent && U.Tint == V.Tint, "cube data changed across planning boundary");
				}
			}
		};
		Compare();
		// Cross 511/512 and 32768/32769 for whole meshes, and open and
		// close a negative-to-positive seam with the page policy enabled.
		for (const auto Cell : {Corner, blockgrid::Cell{0, -1, -1}}) {
			for (const auto &Grid : {A, B}) S.Edit(*Grid, Cell, blockgrid::Brick);
			Compare();
		}
		for (const auto &Grid : {A, B}) S.Edit(*Grid, {0, -1, -1}, blockgrid::Air);
		Compare();
		if (Side == 8) {
			// A one-cell neighbor covers just one face. Exercise all six
			// directions, then remove the last cell from each adjacent leaf.
			constexpr std::array<blockgrid::Cell, 6> Adjacent{{
				{0, -4, -2}, {-9, -3, -5}, {-5, 0, -2}, {-3, -9, -4}, {-1, -3, 0}, {-2, -4, -9},
			}};
			for (const auto Value : {blockgrid::Brick, blockgrid::Air}) {
				for (const auto Cell : Adjacent) {
					for (const auto &Grid : {A, B}) S.Edit(*Grid, Cell, Value);
					Compare();
				}
			}
			// Cross the sparse cutoff in a partially filled neighbor that
			// shares a strip of faces with the original leaf.
			for (int Y = -8; Y < 0; ++Y) {
				for (const auto &Grid : {A, B}) S.Edit(*Grid, {0, Y, -3}, blockgrid::Brick);
				if (Y >= -2) Compare();
			}
			for (const auto &Grid : {A, B}) S.Edit(*Grid, {0, -4, -3}, blockgrid::Air);
			Compare();
		}
	}

	void CheckDistance() {
		Scene S;
		Run(S.Game, R"lua(
			local G = Instance.new("BlockGrid")
			G.Name, G.CellSize, G.Parent = "Board", 1, game.Workspace
			local V, P = Vector3.new, Vector2.new
			local B = PixelGrid.new(G, V(-32, 0, 0), P(64, 16))
			B:Fill(P(0, 0), P(64, 16), "Stone")
			B:DrawLine(P(26, 3), P(40, 13), "Brick")
			local Q = Instance.new("BlockGrid")
			Q.Name, Q.CellSize, Q.CFrame = "Quarry", 1, CFrame.new(0, 0, -32)
			Q.Parent = game.Workspace
			Q:Fill(V(-8, 0, 0), V(8, 8, 8), "Brick")
			Q:RemoveBlock(V(-2, 3, 2))
		)lua", "=GridLodSeed");
		const auto Board = S.Find("Board"), Quarry = S.Find("Quarry");
		const auto B = Board->GetObjectId(), Q = Quarry->GetObjectId();
		const auto Source = blockgrid::Encode(Board->GetField()), Solid = blockgrid::Encode(Quarry->GetField());
		const auto Revision = Board->GetBlockRevision();
		S.Space->StepPhysics(1. / 60, std::nullopt);
		const auto Before = S.Space->GetGridCollisionInfo(*Board);
		Check(Before.Ready && Before.InstalledProviders > 0, "no collision at source");
		Check(!S.Publish().Variants && S.Projection.GetBlockGridDraws().empty(), "default policy changed");
		const auto Flat = Coverage(S, B, false), Volume = Coverage(S, Q, false);
		S.Configure(true);
		const auto First = S.Publish();
		Check(First.Variants > 0 && First.Variants <= 2, "missing or unbounded first tint preparation");
		const auto Far = S.Publish();
		Check(Far.Variants == 4 && Far.FarTriangles < Far.FineTriangles, "missing planar or volume reduction");
		Check(Flat == Coverage(S, B, true) && Volume == Coverage(S, Q, true), "source coverage changed");
		Check(Source == blockgrid::Encode(Board->GetField()) && Solid == blockgrid::Encode(Quarry->GetField())
			&& Board->GetBlockRevision() == Revision, "LOD changed authoritative state");
		const auto After = S.Space->GetGridCollisionInfo(*Board);
		Check(After.Ready && Before.InstalledProviders == After.InstalledProviders &&
			Before.ReservedPieces == After.ReservedPieces, "variant changed physical coverage");
		const auto Draw = S.Projection.GetBlockGridDraws().front();
		RenderGeometrySelectionState State;
		const auto Select = [&](float Distance, bool Available = true) {
			return SelectRenderGeometryVariant(Draw, 1, Distance, true, [&](const auto &V) {
				return Available && S.Ready(V);
			}, State);
		};
		Check(!Select(110) && Select(128) && Select(96) && !Select(95) && !Select(127), "page hysteresis");
		Check(!Select(240, false) && !Select(110) && Select(240), "missing upload must retain fine geometry");
		S.Configure(true, 180);
		Check(!S.Publish().Uploaded, "threshold change rebuilt geometry");
		for (const auto &Page : S.Projection.GetBlockGridDraws())
			Check(Page.GeometryVariants && Page.GeometryVariants->front().EnterDistance == 180, "stale distance binding");

		// Removal touches the seam on both sides. Both optional meshes must
		// retire even though only one native leaf changed on each owner.
		Run(S.Game, R"lua(
			local G, Q = game.Workspace.Board, game.Workspace.Quarry
			local V, P = Vector3.new, Vector2.new
			local B = PixelGrid.new(G, V(-32, 0, 0), P(64, 16))
			local Eye, Cast = V(-.5, 5.5, 4), V(0, 0, -8)
			local Options = RaycastParams.new()
			Options.IncludeBlockGrids = true
			local Hit = B:Raycast(Eye, Cast)
			assert(Hit.Pixel == P(31, 5) and game.Workspace:Raycast(Eye, Cast, Options).GridHit.Cell == Hit.Cell)
			B:BreakPixel(Hit.Pixel, Hit.Revision)
			assert(not B:Raycast(Eye, Cast) and not game.Workspace:Raycast(Eye, Cast, Options))
			Q:BreakBlock(V(0, 3, 7), Q:GetRevision())
		)lua", "=GridLodMining");
		const auto Changed = S.Publish();
		Check(Changed.Variants <= 2 && !S.Ready(Draw.GeometryVariants->front()), "stale cross-page mesh survived");
		const auto Hole = Coverage(S, B, false), Tunnel = Coverage(S, Q, false);
		Check(Hole != Flat && Tunnel != Volume && Hole == Coverage(S, B, true) && Tunnel == Coverage(S, Q, true),
			"mining disagrees with in-flight pages");
		Check(S.Publish().Variants == 4 && Hole == Coverage(S, B, true) && Tunnel == Coverage(S, Q, true),
			"mining disagrees with rebuilt pages");
		S.Space->StepPhysics(1. / 60, std::nullopt);
		Check(S.Space->GetGridCollisionInfo(*Board).Ready && S.Space->GetGridCollisionInfo(*Quarry).Ready,
			"physical coverage failed after mining");
		S.Publisher.RequestFullResync();
		Check(S.Publish().Variants == 4 && Coverage(S, B, true) == Hole, "full resync lost a variant");
		const auto Old = S.Projection.GetBlockGridDraws();
		S.Edit(*Quarry, {3, 3, 7}, blockgrid::Air);
		Check(S.Publish().Variants == 4, "interior update missing variant");
		auto Retained = 0;
		for (const auto &Page : Old) Retained += S.Ready(Page.GeometryVariants->front());
		Check(Retained == 3, "a non-edge point invalidated the other page");
		// The most recent delta is interior but a preceding edit touched a seam.
		S.Edit(*Quarry, {0, 3, 7}, blockgrid::Brick);
		S.Edit(*Quarry, {3, 3, 7}, blockgrid::Brick);
		S.Publish();
		Check(Volume == Coverage(S, Q, true), "coalesced cross-page repair left stale geometry");
		S.Configure(false);
		Check(!S.Publish().Variants && S.Projection.GetBlockGridDraws().empty() && S.Meshes.size() == 2,
			"disable leaked optional pages");
		Check(Hole == Coverage(S, B, false) && Volume == Coverage(S, Q, false), "disable changed visible surface");
		S.Configure(true);
		S.Publish();
		Board->SetVisible(false);
		Quarry->SetVisible(false);
		S.Publish();
		Check(S.Meshes.empty() && S.Projection.GetBlockGridDraws().empty(), "hidden grid retained geometry");
	}

	void CheckFallbacks() {
		Scene S;
		S.Configure(true);
		Run(S.Game, R"lua(
			local G = Instance.new("BlockGrid")
			G.Name, G.CanCollide, G.Parent = "Ink", false, game.Workspace
			G:DefineBlock("project:ink", { Shape = "Cube", Color = Color3.fromRGB(70, 110, 40) })
			G:DefineBlock("project:half", { Shape = "Slab" })
			local P = PixelGrid.new(G, Vector3.new(-2, 4, 2), Vector2.new(16, 16), "YZ")
			P:Fill(Vector2.new(0, 0), P:GetSize(), "project:ink")
			P:SetPixel(Vector2.new(0, 0), "project:half")
		)lua", "=GridLodInk");
		const auto Ink = S.Find("Ink");
		Check(!S.Publish().Variants && S.Projection.GetBlockGridDraws().size() == 1, "partial primitive merged");
		S.Edit(*Ink, {-2, 4, 2}, blockgrid::Brick);
		Check(S.Publish().Variants == 1 && Coverage(S, Ink->GetObjectId(), false) == Coverage(S, Ink->GetObjectId(), true),
			"rotated plane lost custom tint");

		// A sparse owner that cannot fit the page cap must remain visible
		// through the original single-mesh path.
		auto Sparse = std::make_shared<BlockGrid>();
		Sparse->SetCanCollide(false);
		blockgrid::Field Source;
		std::vector<blockgrid::Write> Cells;
		for (int I = 0; I <= int(MaximumRenderBlockGridPages); ++I) {
			Cells.push_back({blockgrid::SingleCell({32 * I, -1, 0}), {blockgrid::Stone, 0}});
			if (Cells.size() == blockgrid::MaximumCommands || I == int(MaximumRenderBlockGridPages)) {
				Check(Source.Apply(Cells), "sparse seed failed");
				Cells.clear();
			}
		}
		Sparse->RestoreField(std::move(Source));
		Sparse->SetParent(S.Space);
		S.Publish();
		const auto &Fallback = S.Projection.GetObjects().at(Sparse->GetObjectId());
		Check(Fallback.Visible && Fallback.Mesh && S.Meshes.at(*Fallback.Mesh).GetIndexCount() ==
			36 * (MaximumRenderBlockGridPages + 1), "optional paging displaced sparse fine geometry");
	}

	void CaptureDistance() {
		SDL_SetHintWithPriority(SDL_HINT_GPU_DRIVER, "vulkan", SDL_HINT_OVERRIDE);
		if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
		struct VideoLifetime {
			~VideoLifetime() { SDL_Quit(); }
		} Video;
		Scene S;
		S.Configure(true);
		Run(S.Game, R"lua(
			local V, P = Vector3.new, Vector2.new
			local G = Instance.new("BlockGrid")
			G.Name, G.CellSize, G.CFrame = "Sign", 1, CFrame.new(-18, 0, 0)
			G.Parent = game.Workspace
			local B = PixelGrid.new(G, V(0,0,0), P(16,16))
			B:Fill(P(0,0), P(16,16), "Stone")
			B:DrawRect(P(2,2), P(14,14), "Brick")
			local Q = Instance.new("BlockGrid")
			Q.Name, Q.CellSize, Q.CFrame = "Ore", 1, CFrame.new(2,0,-7)
			Q.Parent = game.Workspace
			Q:Fill(V(0,0,0), V(16,16,8), "Brick")
			Q:SetBlock(V(8,8,7), "Stone")
		)lua", "=GridLodViewport");
		constexpr unsigned Width = 640, Height = 400;
		EditorViewportRenderer Candidate(Width, Height), Reference(Width, Height);
		const auto Compare = [&](float Z, bool Distant) {
			const auto Camera = MakeLookAtRenderCameraInput({0, 8, Z}, {0, 8, 0}, {0, 1, 0}, 40);
			const auto Packet = S.Publisher.Publish(*S.Space, Camera, Width, Height);
			auto Control = std::make_shared<RenderPublication>(*Packet);
			if (Packet->BlockGridDraws) {
				auto Draws = std::make_shared<std::vector<RenderObjectCreate>>(*Packet->BlockGridDraws);
				for (auto &Draw : *Draws) Draw.GeometryVariants.reset();
				Control->BlockGridDraws = Draws;
			}
			const auto Before = EditorViewportRendererTestAccess::Metrics(Candidate);
			auto Actual = Candidate.Capture(Packet);
			const auto After = EditorViewportRendererTestAccess::Metrics(Candidate);
			const auto Fine = Reference.Capture(Control);
			const auto Draws = After.GeometryVariantDrawCalls - Before.GeometryVariantDrawCalls;
			const auto Triangles = After.GeometryVariantIndexedTriangles - Before.GeometryVariantIndexedTriangles;
			std::cout << "[Grid:Viewport] Z=" << Z << " variantDraws=" << Draws << " triangles=" << Triangles << '\n';
			Check(Distant ? Draws >= 2 : !Draws, "unexpected camera variant draws");
			Check(Actual.RgbPixels.size() == Width * Height * 3 && Actual.RgbPixels == Fine.RgbPixels,
				"distant color differs from the same fine-only camera");
			return std::move(Actual.RgbPixels);
		};
		(void)Compare(44, false);
		const auto Original = Compare(192, true);
		const auto Board = S.Find("Sign"), Quarry = S.Find("Ore");
		S.Edit(*Board, {8, 8, 0}, blockgrid::Air);
		const auto Hole = Compare(192, true);
		Check(Hole != Original, "distant mined pixel remained visible");
		S.Edit(*Quarry, {8, 8, 7}, blockgrid::Air);
		Check(Compare(192, true) != Hole, "distant mined cube remained visible");
		S.Edit(*Board, {8, 8, 0}, blockgrid::Stone);
		S.Edit(*Quarry, {8, 8, 7}, blockgrid::Stone);
		Check(Compare(192, true) == Original, "placing both cells did not restore the camera");
		(void)Compare(44, false);
		std::cout << "[Grid:Viewport] " << Candidate.GetGpuAdapter() << " mixed restoration passed\n";
	}

	void Profile(std::string_view Kind, bool Enabled) {
		Scene S;
		const bool Flat = Kind != "bulk", Volume = Kind != "flat";
		if (Flat) Run(S.Game, R"lua(
			local G = Instance.new("BlockGrid")
			G.Name, G.CanCollide, G.Parent = "Board", false, game.Workspace
			local Size = Vector2.new(128, 128)
			PixelGrid.new(G, Vector3.new(-64, -64, 0), Size):Fill(Vector2.new(0, 0), Size, "Stone")
		)lua", "=LodFlat");
		if (Volume) Run(S.Game, R"lua(
			local Q = Instance.new("BlockGrid")
			Q.Name, Q.CanCollide, Q.CFrame, Q.Parent = "Quarry", false, CFrame.new(0, 0, -38), game.Workspace
			for X = -32, 0, 32 do
				Q:Fill(Vector3.new(X, 0, 0), Vector3.new(X+32, 32, 32), "Brick")
			end
		)lua", "=LodVolume");
		S.Configure(Enabled);
		const auto Board = Flat ? S.Find("Board") : nullptr;
		const auto Quarry = Volume ? S.Find("Quarry") : nullptr;
		for (int I = 0; I < 52; ++I) {
			const bool Edit = I >= 12 && I % 2 == 0;
			if (Edit) {
				const bool Remove = I % 4 == 0;
				if (Board) S.Edit(*Board, {3, 8, 0}, Remove ? blockgrid::Air : blockgrid::Stone);
				if (Quarry) S.Edit(*Quarry, {3, 8, 31}, Remove ? blockgrid::Air : blockgrid::Brick);
			}
			const auto F = S.Publish(20.f + 10.f * float(I % 24));
			Check(F.FineTriangles && F.FarTriangles && F.FarTriangles <= F.FineTriangles, "invalid selection");
			std::cout << "[Grid:Distance] " << Kind << ' ' << Enabled << ' ' << I << ' '
				<< F.PublishUs << ' ' << F.ProjectUs << ' ' << F.Uploaded << ' ' << F.Resident << ' '
				<< F.FineTriangles << ' ' << F.FarTriangles << ' ' << F.Variants << '\n';
		}
	}
}

int main(int Count, char **Arguments) try {
	gargantuan::BootstrapNativeRuntimeSchema();
	if (Count == 2 && std::string_view(Arguments[1]) == "--vulkan") {
		CaptureDistance();
		return 0;
	}
	if (Count == 2 && std::string_view(Arguments[1]) == "--profile") {
		for (const auto *Kind : {"flat", "bulk", "mixed"})
			for (bool Enabled : {false, true}) Profile(Kind, Enabled);
		return 0;
	}
	Check(Count == 1, "expected no arguments, --profile or --vulkan");
	CheckDistance();
	CheckGridBudget();
	CheckAutomaticPageAdmission();
	CheckCompactGrowth();
	CheckLeafCoverage(false);
	CheckLeafCoverage(true);
	for (bool Paged : {false, true})
		for (int Side : {8, 32}) CheckCubePreparation(Paged, Side);
	CheckFallbacks();
	std::cout << "[Grid:Distance] Paired visual coverage, selection and edit lifetime passed\n";
	return 0;
} catch (const std::exception &Error) {
	std::cerr << "[Grid:Distance] " << Error.what() << '\n';
	return 1;
}
