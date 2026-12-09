#include "terrain/HeightSurface.hpp"
#include "terrain/TerrainBlendGeometry.hpp"
#include "terrain/VisualMeshCodec.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <glm/geometric.hpp>
#include <glm/vec3.hpp>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string>

namespace {
	using namespace gargantuan;
	using namespace gargantuan::terrain;
	void Require(bool V, const char *Text) {
		if (!V) throw std::runtime_error(Text);
	}
	std::size_t Node(int X, int Z) {
		return std::size_t(X + 1 + 35 * (Z + 1));
	}
	glm::dvec3 Vector(SurfacePoint P) {
		return {P.X, P.Y, P.Z};
	}
	using Point = std::array<std::uint32_t, 3>;
	Point Key(SurfacePoint P) {
		return {
			std::bit_cast<std::uint32_t>(P.X), std::bit_cast<std::uint32_t>(P.Y), std::bit_cast<std::uint32_t>(P.Z)
		};
	}
	template <class Height, class Material> ExteriorHeightPayload Payload(Height H, Material M, double Step = 1) {
		ExteriorHeightPayload P;
		P.Cells.fill(1);
		P.MaximumError = .01;
		for (int Z = -1; Z <= 33; ++Z)
			for (int X = -1; X <= 33; ++X)
				P.Nodes[Node(X, Z)] = {H(X * Step, Z * Step), M(X, Z)};
		return P;
	}
	SurfaceMesh LayerField(double Step, double OriginX, double OriginZ, const std::function<MaterialId(int, int)> &M) {
		SurfaceMesh F;
		F.Spacing = Step;
		F.MaterialMode = TerrainMaterialFieldMode::SurfaceLayersV1;
		F.MaterialExtent = {35, 1, 35};
		F.MaterialField.resize(1225);
		for (int Z = -1; Z <= 33; ++Z)
			for (int X = -1; X <= 33; ++X)
				F.MaterialField[Node(X, Z)] = M(X + int(OriginX / Step), Z + int(OriginZ / Step));
		return F;
	}
	std::vector<HeightBoundaryPoint>
	Line(unsigned Side, double Step, const std::function<double(double, double)> &H, bool Extra = true) {
		std::vector<double> T;
		for (unsigned I = 0; I <= 32; ++I)
			T.push_back(I * Step);
		if (Extra) T.push_back(.375 * Step);
		std::ranges::sort(T);
		std::vector<HeightBoundaryPoint> P;
		for (const auto At : T) {
			const auto X = Side < 2 ? ((Side & 1) ? 32 * Step : 0) : At,
					   Z = Side < 2 ? At : ((Side & 1) ? 32 * Step : 0);
			P.push_back({{float(X), float(H(X, Z)), float(Z)}, {0, 1, 0}});
		}
		return P;
	}
	void Geometry(const HeightSurface &Out, const HeightSurfaceInput &I) {
		const auto &M = Out.Mesh;
		const auto Step = I.Grid.GetSpacing() * I.Key.Stride(), Width = 32 * Step;
		Require(
			IsSurfaceMaterialField(M.MaterialMode) && M.MaterialExtent == std::array<std::uint32_t, 3>{35, 1, 35} &&
				GetSurfaceMaterialFieldSize(M) == 1225,
			"2D material contract changed"
		);
		for (std::size_t N = 0; N < 1225; ++N)
			Require(GetSurfaceMaterial(M, N) == I.Payload.Nodes[N].Material, "top ID changed");
		using Edge = std::pair<Point, Point>;
		std::map<Edge, unsigned> Edges;
		for (const auto &V : M.Vertices)
			Require(
				V.EdgeAxis == 3 && V.MaterialSample < 1225 && std::isfinite(V.Position.Y),
				"height geometry invented MC33 metadata"
			);
		for (std::size_t N = 0; N < M.Indices.size(); N += 3)
			for (unsigned J = 0; J < 3; ++J) {
				auto A = Key(M.Vertices[M.Indices[N + J]].Position),
					 B = Key(M.Vertices[M.Indices[N + (J + 1) % 3]].Position);
				if (B < A) std::swap(A, B);
				Require(A != B, "collapsed height edge");
				++Edges[{A, B}];
			}
		for (const auto &[E, N] : Edges) {
			Require(N <= 2, "nonmanifold height mesh");
			if (N == 2) continue;
			bool Outer = false;
			for (const auto A : {0u, 2u}) {
				const auto X = std::bit_cast<float>(E.first[A]), Y = std::bit_cast<float>(E.second[A]);
				Outer |= (X == 0 && Y == 0) || (X == Width && Y == Width);
			}
			Require(Outer, "height strip left an internal crack");
		}
		for (unsigned Side = 0; Side < 4; ++Side) {
			const auto &B = I.Boundaries[Side];
			if (B.Kind == HeightBoundaryKind::None) continue;
			const auto Axis = Side < 2 ? 0u : 2u, Parameter = Side < 2 ? 2u : 0u;
			const auto Plane = (Side & 1) ? Width : 0.;
			std::vector<std::pair<double, double>> Intervals;
			for (const auto &[E, N] : Edges)
				if (N == 1) {
					glm::dvec3 A, Bp;
					for (unsigned K = 0; K < 3; ++K) {
						A[K] = std::bit_cast<float>(E.first[K]);
						Bp[K] = std::bit_cast<float>(E.second[K]);
					}
					if (A[Axis] != Plane || Bp[Axis] != Plane) continue;
					if (A[Parameter] > Bp[Parameter]) std::swap(A, Bp);
					const auto OnLine = [&](glm::dvec3 P) {
						const auto Next = std::lower_bound(
							B.Points.begin(), B.Points.end(), P[Parameter], [&](const auto &V, double T) {
								return Vector(V.Position)[Parameter] < T;
							}
						);
						if (Next != B.Points.end() && Vector(Next->Position)[Parameter] == P[Parameter])
							return P.y == Next->Position.Y;
						if (Next == B.Points.begin() || Next == B.Points.end()) return false;
						const auto U = Vector((Next - 1)->Position), V = Vector(Next->Position);
						const auto T = (P[Parameter] - U[Parameter]) / (V[Parameter] - U[Parameter]);
						return P.y == U.y + (V.y - U.y) * T;
					};
					Require(OnLine(A) && OnLine(Bp), "actual canonical polyline was replaced by a skirt/cap");
					for (const auto &P : B.Points) {
						const auto T = Vector(P.Position)[Parameter];
						Require(
							!(T > A[Parameter] && T < Bp[Parameter]), "original collinear boundary breakpoint skipped"
						);
					}
					Intervals.emplace_back(A[Parameter], Bp[Parameter]);
				}
			std::ranges::sort(Intervals);
			double End = 0;
			for (const auto &[A, C] : Intervals) {
				Require(A == End && C > A, "boundary segments have a gap or overlap");
				End = C;
			}
			Require(End == Width, "boundary coverage truncated");
			for (const auto &P : B.Points)
				Require(
					std::ranges::any_of(
						M.Vertices, [&](const auto &V) { return V.Position == P.Position && V.Normal == P.Normal; }
					),
					"actual boundary point/normal mutated"
				);
		}
	}
	void BaseAndDenials() {
		auto P = Payload(
			[](double X, double Z) { return 5.125 + .125 * X + .0625 * Z; },
			[](int X, int Z) { return MaterialId(1 + ((X + Z + 128) % 3)); }
		);
		HeightSurfaceInput I{P, GridSpec{}, ExteriorHeightKey{-2, -3, 0}, 0};
		HeightSurfaceOptions O;
		const auto Good = BuildHeightSurface(I, O);
		Require(bool(Good), "2D base construction failed");
		Geometry(*Good, I);
		Require(
			Good->Mesh.Vertices.size() == 1089 && Good->Mesh.Indices.size() == 6144 &&
				Good->Metrics.ConstrainedMask == 0 && Good->Metrics.MaterialCompatibleMask == 0,
			"base preparation invented interface readiness"
		);
		Require(
			Good->Metrics.TotalError >= P.MaximumError && Good->Metrics.TotalError <= O.MaximumVisualError,
			"source and reconstruction errors not accumulated"
		);
		const auto Denied = [&](HeightSurfaceFailure Why) {
			const auto R = BuildHeightSurface(I, O);
			Require(!R && R.error() == Why, "2D typed denial changed");
		};
		P.Cells[0] = 0;
		Denied(HeightSurfaceFailure::NeedsVolume);
		P.Cells[0] = 2;
		Denied(HeightSurfaceFailure::InvalidInput);
		P.Cells[0] = 1;
		const auto Original = P.Nodes[0];
		P.Nodes[0].Height = std::numeric_limits<double>::quiet_NaN();
		Denied(HeightSurfaceFailure::InvalidInput);
		P.Nodes[0] = Original;
		P.Nodes[0].Material = 0;
		Denied(HeightSurfaceFailure::InvalidInput);
		P.Nodes[0] = Original;
		P.MaximumError = .5;
		Denied(HeightSurfaceFailure::ErrorLimit);
		P.MaximumError = .01;
		O.MaximumWorkBytes = GetHeightSurfaceWorkBytes(O) - 1;
		Denied(HeightSurfaceFailure::WorkLimit);
		O.MaximumWorkBytes = 4 * 1024 * 1024;
		O.Limits.MaxIndices = 3;
		Denied(HeightSurfaceFailure::WorkLimit);
		O.Limits.MaxIndices = 24576;
		O.MaximumVisualError = std::numeric_limits<double>::infinity();
		Denied(HeightSurfaceFailure::InvalidInput);
		O.MaximumVisualError = .25;
		std::stop_source Stop;
		Stop.request_stop();
		const auto Cancel = BuildHeightSurface(I, O, Stop.get_token());
		Require(!Cancel && Cancel.error() == HeightSurfaceFailure::Canceled, "canceled2D construction produced output");
	}
	void CoherentSides() {
		for (const auto Grid : std::array<GridSpec, 3>{{{-1}, {0}, {1}}}) {
			const auto Step = Grid.GetSpacing();
			const auto H = [](double X, double Z) { return 8 + .125 * X + .0625 * Z; };
			const auto M = [](int X, int Z) { return MaterialId(1 + ((X + Z + 256) % 3)); };
			auto P = Payload(H, M, Step);
			HeightSurfaceInput I{P, Grid, ExteriorHeightKey{-1, -2, 0}, 0};
			std::array<SurfaceMesh, 4> Fields;
			std::array<std::vector<HeightBoundaryPoint>, 4> Lines;
			std::array<HeightMaterialSource, 4> Sources;
			for (unsigned S = 0; S < 4; ++S) {
				const auto X = S == 0	? -32 * Step
							   : S == 1 ? 32 * Step
										: 0.,
						   Z = S == 2	? -32 * Step
							   : S == 3 ? 32 * Step
										: 0.;
				Fields[S] = LayerField(Step, X, Z, M);
				Sources[S] = {&Fields[S], {X, 0, Z}, true};
				Lines[S] = Line(S, Step, H);
				I.Boundaries[S] = {HeightBoundaryKind::HeightNeighbor, Lines[S], std::span(&Sources[S], 1)};
			}
			const auto Good = BuildHeightSurface(I, {});
			Require(bool(Good), "coherent2D material/geometry side rejected");
			Geometry(*Good, I);
			Require(
				Good->Metrics.ConstrainedMask == 15 && Good->Metrics.MaterialCompatibleMask == 15,
				"native interface facts missing"
			);
			auto Saved = Lines[0][0];
			Lines[0][0].Position.Y += .125f;
			const auto Corner = BuildHeightSurface(I, {});
			Require(
				!Corner && Corner.error() == HeightSurfaceFailure::InvalidBoundary,
				"mismatched corner was averaged/capped"
			);
			Lines[0][0] = Saved;
			const auto Old = Fields[0].MaterialField[Node(32, 3)];
			Fields[0].MaterialField[Node(32, 3)] = Old + 8;
			const auto Material = BuildHeightSurface(I, {});
			Require(
				!Material && Material.error() == HeightSurfaceFailure::MaterialMismatch,
				"same-lattice conflicting halo accepted"
			);
			Fields[0].MaterialField[Node(32, 3)] = Old;
			Sources[0].BindingsCompatible = false;
			Require(!BuildHeightSurface(I, {}), "unverified native binding tuple accepted");
			Sources[0].BindingsCompatible = true;
			Lines[0][1].Position.Z = Lines[0][0].Position.Z;
			Require(!BuildHeightSurface(I, {}), "vertical/multisheet boundary masqueraded as a graph");
		}
	}
	void ExactAnchor() {
		auto P = Payload([](double, double) { return .25; }, [](int, int) { return MaterialId(3); });
		auto F = LayerField(2, -64, 0, [](int, int) { return MaterialId(3); });
		HeightMaterialSource Source{&F, {-64, 0, 0}, true};
		std::vector<HeightBoundaryPoint> Points{
			{{0, .25f, 0}, {0, 1, 0}}, {{0, .3333333432674408f, 2}, {0, 1, 0}}, {{0, .3333333432674408f, 32}, {0, 1, 0}}
		};
		HeightSurfaceInput I{P, GridSpec{}, ExteriorHeightKey{0, 0, 0}, 0};
		I.Boundaries[0] = {HeightBoundaryKind::HeightNeighbor, Points, std::span(&Source, 1)};
		const auto Preserved = BuildHeightSurface(I, {});
		Require(
			bool(Preserved),
			"zipper rejected a finite nonrepresentable midpoint instead of preserving its actual segment"
		);
		Geometry(*Preserved, I);
		for (const auto Index : Preserved->Mesh.Indices) {
			const auto P = Preserved->Mesh.Vertices[Index].Position;
			Require(!(P.X == 0 && P.Z == 1), "zipper invented an unshared rounded outer anchor");
		}
		Points[1].Position.Y = Points[2].Position.Y = .375f;
		const auto Exact = BuildHeightSurface(I, {});
		Require(bool(Exact), "exactly representable dyadic segment anchor was rejected");
		Geometry(*Exact, I);
	}
	void GraphCertificate() {
		auto P = Payload([](double, double) { return 0.; }, [](int, int) { return MaterialId(3); });
		P.Nodes[Node(1, 2)].Height = 1;
		P.MaximumError = .05;
		HeightSurfaceInput I{P, GridSpec{}, ExteriorHeightKey{0, 0, 0}, 0};
		auto F = LayerField(1, -32, 0, [](int, int) { return MaterialId(3); });
		HeightMaterialSource Source{&F, {-32, 0, 0}, true};
		std::vector<HeightBoundaryPoint> Points{{{0, 0, 0}, {0, 1, 0}}, {{0, 0, 32}, {0, 1, 0}}};
		I.Boundaries[0] = {HeightBoundaryKind::HeightNeighbor, Points, std::span(&Source, 1)};
		HeightSurfaceOptions O;
		O.MaximumVisualError = .8;
		const auto R = BuildHeightSurface(I, O);
		if (!R)
			std::cerr << "[Terrain:GraphCertificate] Failure=" << int(R.error())
					  << " Allowance=" << O.MaximumVisualError << " SourceError=" << P.MaximumError << '\n';
		Require(bool(R), "graph certificate fixture failed");
		Geometry(*R, I);
		// The sparse outer segment is never split. A zipper triangle spans
		// source cells0/1/2. At(2/3,2), edge outer(0,0)->inner(1,3) has
		// height0 while the source is2/3. The extremum occurs at a virtual
		// cell-edge intersection, not a vertex (the .5 at(.5,1) is smaller).
		Require(
			std::abs(R->Metrics.ReconstructionError - 2. / 3.) < 1e-12 && R->Metrics.TotalError > .7166 &&
				R->Metrics.TotalError < .7167,
			"PL reconstruction/source error composition changed"
		);
		double Observed{};
		for (std::size_t N = 0; N < R->Mesh.Indices.size(); N += 3) {
			const auto A = Vector(R->Mesh.Vertices[R->Mesh.Indices[N]].Position),
					   B = Vector(R->Mesh.Vertices[R->Mesh.Indices[N + 1]].Position),
					   C = Vector(R->Mesh.Vertices[R->Mesh.Indices[N + 2]].Position);
			if (std::max({A.x, B.x, C.x}) > 1 || std::max({A.z, B.z, C.z}) > 3) continue;
			for (unsigned U = 0; U <= 24; ++U)
				for (unsigned V = 0; V <= 24 - U; ++V) {
					const auto Q = A + (B - A) * (U / 24.) + (C - A) * (V / 24.);
					const auto Expected = Q.z <= 1	 ? 0.
										  : Q.z <= 2 ? std::min(Q.x, Q.z - 1)
													 : std::max(0., Q.x - Q.z + 2);
					Observed = std::max(Observed, std::abs(Q.y - Expected));
				}
		}
		Require(
			Observed <= R->Metrics.ReconstructionError + R->Metrics.RoundoffAllowance &&
				std::abs(Observed - 2. / 3.) < 1e-12,
			"complete PL overlay bound missed independent surface samples"
		);
		O.MaximumVisualError = .7;
		const auto Tight = BuildHeightSurface(I, O);
		Require(
			!Tight && Tight.error() == HeightSurfaceFailure::ErrorLimit,
			"native visual allowance was silently increased"
		);
		O.MaximumVisualError = .8;
		O.MaximumGeometryChecks = 1;
		const auto Bound = BuildHeightSurface(I, O);
		Require(!Bound && Bound.error() == HeightSurfaceFailure::WorkLimit, "strip overlay work was unbounded");
	}
	SurfaceMesh VolumeField(bool Positive = true) {
		SurfaceMesh F;
		F.Spacing = 1;
		F.MaterialExtent = {35, 35, 35};
		F.MaterialField.resize(35 * 35 * 35);
		for (int Z = -1; Z <= 33; ++Z)
			for (int Y = -1; Y <= 33; ++Y)
				for (int X = -1; X <= 33; ++X)
					F.MaterialField[std::size_t(X + 1 + 35 * (Y + 1 + 35 * (Z + 1)))] = Y < 0				? 8
																						: Positive && Y < 2 ? 3
																											: 0;
		return F;
	}
	void MaterialWitness() {
		auto P = Payload([](double, double) { return 1.25; }, [](int, int) { return MaterialId(3); });
		HeightSurfaceInput I{P, GridSpec{}, ExteriorHeightKey{0, 0, 0}, 0};
		auto F = VolumeField();
		HeightMaterialSource Source{&F, {-32, 0, 0}, true};
		auto Points = Line(0, 1, [](double, double) { return 1.25; });
		I.Boundaries[0] = {HeightBoundaryKind::CanonicalVolume, Points, std::span(&Source, 1)};
		const auto Good = BuildHeightSurface(I, {});
		Require(bool(Good), "uniform positive-volume support incorrectly included irrelevant underground rock");
		Geometry(*Good, I);
		Require(
			Good->Metrics.MaterialCompatibleMask == 1 && Good->Metrics.MaterialChecks > 0,
			"volume material witness was not evaluated"
		);
		const auto At = std::size_t(33 + 1 + 35 * (0 + 1 + 35 * (10 + 1)));
		F.MaterialField[At] = 2;
		const auto Mixed = BuildHeightSurface(I, {});
		Require(
			!Mixed && Mixed.error() == HeightSurfaceFailure::MaterialMismatch,
			"contributing noncentral B-spline voxel ignored"
		);
		F.MaterialField[At] = 3;
		F = VolumeField(false);
		const auto Air = BuildHeightSurface(I, {});
		Require(
			!Air && Air.error() == HeightSurfaceFailure::MaterialMismatch,
			"all-air default material treated as positiveM coverage"
		);
		P = Payload([](double, double) { return 1.5; }, [](int, int) { return MaterialId(3); });
		Points = Line(0, 1, [](double, double) { return 1.5; });
		I.Boundaries[0].Points = Points;
		std::ranges::fill(F.MaterialField, 0);
		for (int Z = -1; Z <= 33; ++Z)
			for (int X = -1; X <= 33; ++X)
				F.MaterialField[std::size_t(X + 1 + 35 * (1 + 35 * (Z + 1)))] = 3;
		const auto Contact = BuildHeightSurface(I, {});
		Require(
			!Contact && Contact.error() == HeightSurfaceFailure::MaterialMismatch,
			"zero-weight1.5cell contact certified positive support"
		);
		P = Payload([](double, double) { return double(float(1.49999)); }, [](int, int) { return MaterialId(3); });
		Points = Line(0, 1, [](double, double) { return double(float(1.49999)); });
		I.Boundaries[0].Points = Points;
		const auto Grazing = BuildHeightSurface(I, {});
		Require(
			!Grazing && Grazing.error() == HeightSurfaceFailure::MaterialMismatch,
			"tiny positive volume support entered legacy palette-slot0 fallback while height rendersM"
		);
		auto Coarse = LayerField(2, -64, 0, [](int, int) { return MaterialId(3); });
		Source = {&Coarse, {-64, 0, 0}, true};
		I.Boundaries[0].Kind = HeightBoundaryKind::HeightNeighbor;
		Require(bool(BuildHeightSurface(I, {})), "uniform dyadic height material witness rejected");
		Coarse.MaterialField[Node(32, 5)] = 7;
		Require(!BuildHeightSurface(I, {}), "dyadic common-node IDs substituted for complete stencil compatibility");
		Coarse.MaterialField[Node(32, 5)] = 3;
		HeightSurfaceOptions O;
		O.MaximumMaterialChecks = 1;
		const auto Work = BuildHeightSurface(I, O);
		Require(!Work && Work.error() == HeightSurfaceFailure::WorkLimit, "material support checks unbounded");
		std::vector<HeightBoundaryPoint> TooMany(MaximumHeightBoundaryPoints + 1);
		I.Boundaries[0].Points = TooMany;
		const auto Bound = BuildHeightSurface(I, {});
		Require(!Bound && Bound.error() == HeightSurfaceFailure::WorkLimit, "boundary point cap ignored");
	}
	void TransitionAttachment() {
		auto P = Payload([](double, double) { return 12.25; }, [](int, int) { return MaterialId(7); });
		SurfaceMesh F;
		F.Spacing = 1;
		F.MaterialExtent = {35, 35, 35};
		F.MaterialField.resize(35 * 35 * 35);
		for (int Z = -1; Z <= 33; ++Z)
			for (int Y = -1; Y <= 33; ++Y)
				for (int X = -1; X <= 33; ++X)
					F.MaterialField[std::size_t(X + 1 + 35 * (Y + 1 + 35 * (Z + 1)))] = Y < 12 ? 2 : Y == 12 ? 7 : 0;
		const auto Binding = AssetContentId::Hash(std::array<std::uint8_t, 1>{9});
		HeightMaterialSource Source{&F, {-32, 0, 0}, true, Binding};
		auto Points = Line(0, 1, [](double, double) { return 12.25; });
		HeightSurfaceInput I{P, GridSpec{}, ExteriorHeightKey{0, 0, 0}, 0};
		I.Boundaries[0] = {HeightBoundaryKind::CanonicalVolume, Points, std::span(&Source, 1)};
		const auto Strict = BuildHeightSurface(I, {});
		Require(
			!Strict && Strict.error() == HeightSurfaceFailure::MaterialMismatch,
			"mixed volume support bypassed strict singleton mode"
		);
		I.Transition = HeightTransitionWitness{std::span(&Source, 1), true};
		const auto Good = BuildHeightSurface(I, {});
		Require(bool(Good), "helper did not produce finite mixed material regions");
		Geometry(*Good, I);
		const auto &T = Good->Mesh.MaterialTransitions;
		Require(
			Good->Mesh.MaterialMode == TerrainMaterialFieldMode::SurfaceLayersTransitionV1 && T &&
				T->Views.size() == 1 && T->Views[0].Chart.Origin == Source.Origin && T->Layout.Widths[0] == .25 &&
				Good->Metrics.MaterialCompatibleMask == 1 && Good->Metrics.TransitionRegionMask == 1,
			"native finite region layout was lost or invented"
		);
		for (std::size_t N = 0; N < F.MaterialField.size(); ++N)
			Require(T->Views[0].Field->Get(N) == F.MaterialField[N], "attachment changed mixed/air IDs");
		const auto Before = T->Views[0].Field->Get(0);
		F.MaterialField[0] = 99;
		Require(T->Views[0].Field->Get(0) == Before, "legacy field borrowed mutable backing");
		F.MaterialField[0] = Before;
		auto Palette = std::make_shared<RenderTerrainBlendPalette>();
		for (const auto Id : {2u, 3u, 7u}) {
			RenderMaterialState M;
			M.ShadingModel = RenderShadingModel::MetallicRoughness;
			Palette->Layers.push_back({Id, M});
		}
		const auto Converted = MakeTerrainBlendGeometry(Good->Mesh, Palette, 1024 * 1024);
		Require(
			Converted && Converted->Blend->TransitionViewCount == 1, "helper output required private renderer bypass"
		);
		const auto Packed = PackVisualMesh(Good->Mesh, MaximumPackedTransitionVisualMeshBytes);
		Require(bool(Packed), "helper finite region cold pack failed");
		const auto Decoded = UnpackVisualMesh(**Packed);
		Require(
			Decoded && AreSurfaceMaterialFieldsEqual(Good->Mesh, **Decoded) &&
				Good->Mesh.Vertices == (*Decoded)->Vertices && Good->Mesh.Indices == (*Decoded)->Indices,
			"finite region cold roundtrip lost fields or geometry"
		);
		// The region also reaches the incident strip: an asserted native cohort
		// cannot substitute for actual per-fragment quantitative support.
		auto HeightNeighbor = LayerField(1, 0, -32, [](int, int) { return MaterialId(7); });
		HeightMaterialSource BottomSource{&HeightNeighbor, {0, 0, -32}, true, Binding};
		std::vector<HeightBoundaryPoint> Bottom{
			{{0, 12.25f, 0}, {0, 1, 0}}, {{1, 20, 0}, {0, 1, 0}}, {{32, 12.25f, 0}, {0, 1, 0}}
		};
		I.Boundaries[2] = {HeightBoundaryKind::HeightNeighbor, Bottom, std::span(&BottomSource, 1)};
		HeightSurfaceOptions Diagnostic;
		Diagnostic.MaximumVisualError = 16;
		const auto Adjacent = BuildHeightSurface(I, Diagnostic);
		Require(
			!Adjacent && Adjacent.error() == HeightSurfaceFailure::MaterialMismatch,
			"region omitted unsupported incident-strip corner fragments"
		);
		I.Boundaries[2] = {};
		const auto Deny = [&](HeightSurfaceFailure Why) {
			const auto R = BuildHeightSurface(I, {});
			Require(!R && R.error() == Why, "finite transition denial changed");
		};
		I.Transition->CohortCompatible = false;
		Deny(HeightSurfaceFailure::NeedsVolume);
		I.Transition->CohortCompatible = true;
		Source.CanonicalBinding = {};
		Deny(HeightSurfaceFailure::NeedsVolume);
		Source.CanonicalBinding = Binding;
		Source.Origin[0] = -33;
		Deny(HeightSurfaceFailure::NeedsVolume);
		Source.Origin[0] = -32;
		std::array<HeightMaterialSource, 5> TooMany{Source, Source, Source, Source, Source};
		I.Transition->Masters = TooMany;
		Deny(HeightSurfaceFailure::NeedsVolume);
		I.Transition->Masters = std::span(&Source, 1);
		const auto Saved = F.MaterialField;
		std::ranges::fill(F.MaterialField, 0);
		Deny(HeightSurfaceFailure::MaterialMismatch);
		F.MaterialField = Saved;
		// A diagonal height tile needs only a finite corner of the canonical
		// region, not an entire32m side outside the actual source halo.
		HeightMaterialSource Diagonal = Source;
		Diagonal.Origin[2] = 32;
		HeightSurfaceInput DiagonalInput{P, GridSpec{}, ExteriorHeightKey{0, -1, 0}, 0};
		DiagonalInput.Transition = HeightTransitionWitness{std::span(&Diagonal, 1), true};
		const auto DiagonalMesh = BuildHeightSurface(DiagonalInput, {});
		Require(bool(DiagonalMesh), "finite canonical corner could not reach the diagonal height tile");
		Geometry(*DiagonalMesh, DiagonalInput);
		Require(
			DiagonalMesh->Metrics.ConstrainedMask == 0 && DiagonalMesh->Metrics.MaterialCompatibleMask == 0 &&
				DiagonalMesh->Metrics.TransitionRegionMask == 1,
			"unconstrained diagonal preparation claimed boundary readiness"
		);
		const auto &Chart = DiagonalMesh->Mesh.MaterialTransitions->Views[0].Chart;
		Require(
			TerrainMaterialRegionInfluence(Chart, .25, {.1, 12.25, 31.9}) > 0 &&
				TerrainMaterialRegionInfluence(Chart, .25, {1, 12.25, 31.9}) == 0 &&
				TerrainMaterialRegionInfluence(Chart, .25, {.1, 12.25, 20}) == 0,
			"finite corner influence expanded into an infinite side band"
		);
		const auto &Original = T->Views[0].Chart;
		for (const auto X : {0., .05, .1, .2, .25, 1.})
			Require(
				TerrainMaterialRegionInfluence(Original, .25, {X, 12.25, 0}) ==
					TerrainMaterialRegionInfluence(Chart, .25, {X, 12.25, 32}),
				"rebased adjacent/diagonal region weights disagree on common edge"
			);
		auto Second = F;
		std::array Masters{Source, HeightMaterialSource{&Second, {0, 0, -32}, true, Binding}};
		auto Front = Line(2, 1, [](double, double) { return 12.25; });
		I.Boundaries[2] = {HeightBoundaryKind::CanonicalVolume, Front, {}};
		I.Transition = HeightTransitionWitness{Masters, true};
		const auto Corner = BuildHeightSurface(I, {});
		Require(bool(Corner), "coherent canonical region overlap rejected");
		Geometry(*Corner, I);
		Require(
			Corner->Mesh.MaterialTransitions->Views.size() == 2 && Corner->Metrics.MaterialCompatibleMask == 5 &&
				Corner->Metrics.TransitionRegionMask == 3,
			"canonical region overlap flattened or omitted fields"
		);
		std::swap(Masters[0], Masters[1]);
		Deny(HeightSurfaceFailure::NeedsVolume);
		std::swap(Masters[0], Masters[1]);
		Masters[1].CanonicalBinding = AssetContentId::Hash(std::array<std::uint8_t, 1>{8});
		Deny(HeightSurfaceFailure::NeedsVolume);
		Masters[1].CanonicalBinding = Binding;
		const auto At = std::size_t(1 + 35 * (13 + 35 * 33));
		Second.MaterialField[At] = 2;
		Deny(HeightSurfaceFailure::MaterialMismatch);
		Second.MaterialField[At] = 7;
		Masters[1].Origin[0] = .25;
		Deny(HeightSurfaceFailure::NeedsVolume);
		Masters[1].Origin[0] = 0;
		auto Coarse = LayerField(2, -64, 0, [](int, int) { return MaterialId(3); });
		std::array Cascade{HeightMaterialSource{&Coarse, {-64, 0, 0}, true, Binding}, Source};
		I.Transition = HeightTransitionWitness{Cascade, true};
		I.Boundaries[2] = {};
		const auto Priority = BuildHeightSurface(I, {});
		Require(
			Priority &&
				Priority->Mesh.MaterialTransitions->Views[0].Chart.Mode == TerrainMaterialFieldMode::SurfaceLayersV1 &&
				Priority->Mesh.MaterialTransitions->Views[1].Chart.Mode == TerrainMaterialFieldMode::VolumeV1,
			"height-first canonical-last priority changed"
		);
		std::stop_source Stop;
		Stop.request_stop();
		const auto Canceled = BuildHeightSurface(I, {}, Stop.get_token());
		Require(
			!Canceled && Canceled.error() == HeightSurfaceFailure::Canceled, "canceled region returned partial output"
		);
	}
	// Optional external corpus oracle. MC is confined to this test, never the
	// height builder. Perimeter edges, including ambiguous-face connectivity,
	// come from actual reference triangles rather than a boundary vertex set.
	std::vector<HeightBoundaryPoint> ActualLine(const SurfaceMesh &M, unsigned Side) {
		const auto Axis = Side < 2 ? 0u : 2u, Parameter = Side < 2 ? 2u : 0u;
		const auto Plane = (Side & 1) ? 32.f : 0.f;
		using Edge = std::pair<Point, Point>;
		std::set<Edge> Edges;
		std::map<Point, HeightBoundaryPoint> Points;
		for (std::size_t I = 0; I < M.Indices.size(); I += 3)
			for (unsigned J = 0; J < 3; ++J) {
				const auto &A = M.Vertices[M.Indices[I + J]], &B = M.Vertices[M.Indices[I + (J + 1) % 3]];
				if (Vector(A.Position)[Axis] != Plane || Vector(B.Position)[Axis] != Plane) continue;
				auto Ka = Key(A.Position), Kb = Key(B.Position);
				if (Kb < Ka) std::swap(Ka, Kb);
				Edges.emplace(Ka, Kb);
				for (const auto *V : {&A, &B}) {
					const auto At = Key(V->Position);
					const HeightBoundaryPoint P{V->Position, V->Normal};
					const auto [It, New] = Points.emplace(At, P);
					if (!New && It->second.Normal != P.Normal) return {};
				}
			}
		std::vector<HeightBoundaryPoint> Line;
		for (const auto &[K, P] : Points)
			Line.push_back(P);
		std::ranges::sort(Line, [&](const auto &A, const auto &B) {
			return Vector(A.Position)[Parameter] < Vector(B.Position)[Parameter];
		});
		if (Line.size() < 2 || Vector(Line.front().Position)[Parameter] != 0 ||
			Vector(Line.back().Position)[Parameter] != 32 || Edges.size() + 1 != Line.size())
			return {};
		for (std::size_t I = 1; I < Line.size(); ++I) {
			if (Vector(Line[I - 1].Position)[Parameter] >= Vector(Line[I].Position)[Parameter]) return {};
			auto A = Key(Line[I - 1].Position), B = Key(Line[I].Position);
			if (B < A) std::swap(A, B);
			if (!Edges.contains({A, B})) return {};
		}
		return Line;
	}
	void RecordedMaterialAcceptance(const std::filesystem::path &Directory) {
		std::ifstream Requests(Directory / "Requests.bin", std::ios::binary),
			Baseline(Directory / "Baseline.bin", std::ios::binary);
		Require(bool(Requests) && bool(Baseline), "recorded material corpus unavailable");
		std::ofstream Csv(Directory / "HeightSurfaceMaterial.csv");
		Require(bool(Csv), "material diagnostic output unavailable");
		Csv << "Record,Side,LinePoints,StrictOutcome,MaterialChecks,Error,TransitionOutcome,TransitionChecks\n";
		const auto U32 = [](const unsigned char *P) {
			return std::uint32_t(P[0]) | (std::uint32_t(P[1]) << 8) | (std::uint32_t(P[2]) << 16) |
				   (std::uint32_t(P[3]) << 24);
		};
		std::size_t Count{}, Bytes{}, Level0{}, Graphs{}, Lines{}, Accepted{}, Mixed{}, Other{}, TransitionAccepted{},
			TransitionFallback{};
		for (;;) {
			std::array<unsigned char, 4> H{};
			Requests.read(reinterpret_cast<char *>(H.data()), 4);
			if (!Requests) {
				Require(Requests.eof() && Requests.gcount() == 0, "truncated material request frame");
				break;
			}
			const auto N = U32(H.data());
			Require(N >= 72 && N <= 200 && Count < 597, "invalid recorded material input size");
			std::vector<unsigned char> Q(N);
			Require(bool(Requests.read(reinterpret_cast<char *>(Q.data()), N)), "truncated material input");
			const auto V = U32(Q.data() + 8), L = U32(Q.data() + 12), Stride = U32(Q.data() + 16),
					   S = U32(Q.data() + 20);
			Require(
				U32(Q.data()) == 1 && U32(Q.data() + 4) <= 128 && N == 72 + U32(Q.data() + 4) && V <= 1 && L <= 6 &&
					Stride == (1u << L) && S == (V ? 35u : 32u),
				"invalid recorded material lattice"
			);
			std::vector<unsigned char> Raw(std::size_t(S) * S * S * 6);
			Require(
				bool(Baseline.read(reinterpret_cast<char *>(Raw.data()), Raw.size())), "truncated material baseline"
			);
			const auto Record = Count++;
			Bytes += Raw.size();
			if (!V || L) continue;
			++Level0;
			std::vector<Sample> Data(Raw.size() / 6);
			for (std::size_t I = 0; I < Data.size(); ++I) {
				const auto D = std::uint16_t(Raw[I * 6]) | (std::uint16_t(Raw[I * 6 + 1]) << 8);
				Data[I] = {std::bit_cast<std::int16_t>(std::uint16_t(D)), U32(Raw.data() + I * 6 + 2)};
			}
			const auto At = [&](int X, int Y, int Z) -> const Sample & {
				return Data[std::size_t(X + 1 + 35 * (Y + 1 + 35 * (Z + 1)))];
			};
			ExteriorHeightPayload P;
			P.Cells.fill(1);
			P.MaximumError = 0;
			bool Graph = true;
			for (int Z = -1; Z <= 33 && Graph; ++Z)
				for (int X = -1; X <= 33 && Graph; ++X) {
					int Crossing = -2;
					auto Previous = At(X, -1, Z).Density;
					if (Previous >= 0) {
						Graph = false;
						break;
					}
					for (int Y = 0; Y <= 33; ++Y) {
						const auto Current = At(X, Y, Z).Density;
						if (Current < Previous) {
							Graph = false;
							break;
						}
						if (Previous < 0 && Current >= 0) Crossing = Y - 1;
						Previous = Current;
					}
					if (!Graph || Crossing < 0 || Crossing >= 32) {
						Graph = false;
						break;
					}
					const auto A = double(At(X, Crossing, Z).Density),
							   B = At(X, Crossing + 1, Z).Density == 0 ? .5 : double(At(X, Crossing + 1, Z).Density);
					P.Nodes[Node(X, Z)] = {Crossing + A / (A - B), At(X, Crossing, Z).Material};
				}
			if (!Graph) continue;
			++Graphs;
			SurfaceMesh Reference;
			const SurfaceInput Volume{Data, 32, 32, 32, 1, true};
			Require(
				ExtractSurface(Volume, {}, Reference) == SurfaceStatus::Success, "actual MC material oracle failed"
			);
			HeightMaterialSource Source{&Reference, {0, 0, 0}, true, AssetContentId::Hash(Q)};
			for (unsigned Side = 0; Side < 4; ++Side) {
				auto Line = ActualLine(Reference, Side);
				if (Line.empty()) continue;
				++Lines;
				HeightSurfaceInput I{P, GridSpec{}, ExteriorHeightKey{0, 0, 0}, 0};
				I.Boundaries[Side] = {HeightBoundaryKind::CanonicalVolume, Line, std::span(&Source, 1)};
				HeightSurfaceOptions O;
				O.MaximumVisualError = 4194304;
				O.MaximumMaterialChecks = 1048576;
				// Deliberately diagnostic allowance isolates material rejection;
				// it is NOT a production .25m quality/coverage acceptance grant.
				const auto R = BuildHeightSurface(I, O);
				if (R) {
					++Accepted;
					Geometry(*R, I);
				} else if (R.error() == HeightSurfaceFailure::MaterialMismatch)
					++Mixed;
				else
					++Other;

				I.Transition = HeightTransitionWitness{std::span(&Source, 1), true};
				// Numerical test-cohort proof only. This does not simulate or
				// qualify the live native owner's neighbor-layout negotiation.
				const auto Transition = BuildHeightSurface(I, O);
				if (Transition) {
					++TransitionAccepted;
					Geometry(*Transition, I);
				} else
					++TransitionFallback;
				Csv << Record << ',' << Side << ',' << Line.size() << ',' << (R ? -1 : int(R.error())) << ','
					<< (R ? R->Metrics.MaterialChecks : 0) << ',' << (R ? R->Metrics.TotalError : 0) << ','
					<< (Transition ? -1 : int(Transition.error())) << ','
					<< (Transition ? Transition->Metrics.MaterialChecks : 0) << '\n';
			}
		}
		Require(
			Count == 597 && Bytes == 149030100 && Baseline.peek() == std::char_traits<char>::eof(),
			"recorded material corpus framing changed"
		);
		Require(Level0 && Graphs && Lines && Mixed, "actual GWI1 material rejection witness missing");
		std::cout << "[Terrain:HeightMaterialCorpus] Level0=" << Level0 << " Graphs=" << Graphs
				  << " ActualLines=" << Lines << " Accepted=" << Accepted << " MaterialFallback=" << Mixed
				  << " OtherFallback=" << Other << " diagnostic allowance only; no mixed-owner closure grant\n";
		std::cout << "[Terrain:HeightMaterialCorpus] TransitionAccepted=" << TransitionAccepted
				  << " TransitionFallback=" << TransitionFallback
				  << " testcohort/diagnostic geometry allowance only; live layout negotiation not exercised\n";
	}
}
int main(int Argc, char **Argv) try {
	BaseAndDenials();
	CoherentSides();
	ExactAnchor();
	GraphCertificate();
	MaterialWitness();
	TransitionAttachment();
	if (Argc == 3 && std::string(Argv[1]) == "--material-corpus")
		RecordedMaterialAcceptance(Argv[2]);
	else
		Require(Argc == 1, "unknown height surface test arguments");
	std::cout << "[Terrain:HeightSurface] PASS pure2D graph/error, actual boundary, material support and typedfallback "
				 "controls; no public owner/gameplay qualification\n";
	return 0;
} catch (const std::exception &E) {
	std::cerr << "[Terrain:HeightSurface] " << E.what() << '\n';
	return 1;
}
