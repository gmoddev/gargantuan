#include "terrain/HeightSurface.hpp"
#include "terrain/HeightSurfaceTopology.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vec3.hpp>
#include <limits>
#include <new>
#include <utility>

namespace gargantuan::terrain {
	namespace {
		constexpr std::size_t Core = 33, MaximumVertices = 8192, MaximumIndices = 24576;
		constexpr auto Missing = std::numeric_limits<std::uint32_t>::max();
		using Vector = glm::dvec3;
		struct Rejected {
			HeightSurfaceFailure Why;
		};
		struct Knot {
			double Parameter{};
			SurfaceVertex Vertex;
			std::uint32_t Index{Missing};
		};
		Vector Point(SurfacePoint P) {
			return {P.X, P.Y, P.Z};
		}
		SurfacePoint Point(Vector P) {
			return {float(P.x), float(P.y), float(P.z)};
		}
		bool Finite(Vector P) {
			return std::isfinite(P.x) && std::isfinite(P.y) && std::isfinite(P.z);
		}
		std::size_t Node(int X, int Z) {
			return std::size_t(X + 1 + 35 * (Z + 1));
		}
		bool
		CubeIntersects(const std::array<Vector, 3> &Triangle, Vector Center, bool Layer, double CoordinatePad = 0) {
			auto A = Triangle[0] - Center, B = Triangle[1] - Center, C = Triangle[2] - Center;
			if (Layer) A.y = B.y = C.y = 0;
			const auto Separated = [&](Vector Axis) {
				const auto Radius = (1.5 + CoordinatePad) * (std::abs(Axis.x) + std::abs(Axis.y) + std::abs(Axis.z));
				const auto X = glm::dot(A, Axis), Y = glm::dot(B, Axis), Z = glm::dot(C, Axis);
				// Closed support is deliberately conservative: zero-weight
				// contact may reject, but can never omit a positive contribution.
				const auto Pad = 64 * std::numeric_limits<double>::epsilon() *
								 (Radius + std::max({std::abs(X), std::abs(Y), std::abs(Z)}) + 1);
				return std::min({X, Y, Z}) > Radius + Pad || std::max({X, Y, Z}) < -Radius - Pad;
			};
			for (const auto Axis : {Vector(1, 0, 0), Vector(0, 1, 0), Vector(0, 0, 1)})
				if (Separated(Axis)) return false;
			const std::array Edges{B - A, C - B, A - C};
			if (Separated(glm::cross(Edges[0], Edges[1]))) return false;
			for (const auto E : Edges)
				for (const auto Axis : {Vector(1, 0, 0), Vector(0, 1, 0), Vector(0, 0, 1)})
					if (Separated(glm::cross(E, Axis))) return false;
			return true;
		}
		bool OpenCubeContains(const std::array<Vector, 3> &T, Vector Center, bool Layer, double CoordinatePad = 0) {
			double Weight = 1;
			for (unsigned A = 0; A < 3; ++A)
				if (!Layer || A != 1) {
					double Distance{};
					for (const auto P : T) {
						const auto Pad = 64 * std::numeric_limits<float>::epsilon() *
										 (std::abs(P[A]) + std::abs(Center[A]) + 1);
						Distance = std::max(Distance, std::abs(P[A] - Center[A]) + Pad + CoordinatePad);
					}
					if (Distance >= 1.5) return false;
					Weight *= Distance < .5 ? .75 - Distance * Distance : .5 * (1.5 - Distance) * (1.5 - Distance);
				}
			// The legacy shader substitutes palette slot0 when Total<1e-8.
			// Strictly positive support alone does not establish equivalence.
			// This conservative known-voxel lower bound stays above that branch
			// with a factor-two margin and rounded-coordinate allowance.
			return Weight >= 2e-8;
		}
		struct Builder {
			const HeightSurfaceInput &I;
			const HeightSurfaceOptions &O;
			std::stop_token Stop;
			HeightSurface Result;
			double Step{}, Width{}, Magnitude{1};
			std::array<std::vector<Knot>, 4> Knots;
			std::array<std::uint32_t, 33 * 33> Nodes{};
			std::array<bool, 33 * 33> Constrained{};
			std::array<bool, 4> CoherentLayers{};
			double CoordinatePad(double Spacing, std::array<double, 3> Origin = {}) const {
				const auto WorldX = double(I.Key.X) * I.Key.Span() * I.Grid.GetSpacing(),
						   WorldZ = double(I.Key.Z) * I.Key.Span() * I.Grid.GetSpacing();
				const auto M = std::max({std::abs(WorldX), std::abs(WorldZ), std::abs(I.YOrigin), Magnitude});
				return 64 * std::numeric_limits<float>::epsilon() *
					   (M + Magnitude + std::max({std::abs(Origin[0]), std::abs(Origin[1]), std::abs(Origin[2])}) +
						Spacing) /
					   Spacing;
			}
			void Check() {
				if (Stop.stop_requested()) throw Rejected{HeightSurfaceFailure::Canceled};
			}
			void Tick() {
				Check();
				if (++Result.Metrics.MaterialChecks > O.MaximumMaterialChecks)
					throw Rejected{HeightSurfaceFailure::WorkLimit};
			}
			std::uint32_t Add(SurfaceVertex V) {
				if (Result.Mesh.Vertices.size() == O.Limits.MaxVertices)
					throw Rejected{HeightSurfaceFailure::WorkLimit};
				const auto Index = std::uint32_t(Result.Mesh.Vertices.size());
				Result.Mesh.Vertices.push_back(V);
				return Index;
			}
			SurfaceVertex Vertex(HeightBoundaryPoint P) {
				const auto X = int(std::clamp(std::llround(double(P.Position.X) / Step), 0LL, 32LL));
				const auto Z = int(std::clamp(std::llround(double(P.Position.Z) / Step), 0LL, 32LL));
				const auto At = std::uint32_t(Node(X, Z));
				return {P.Position, P.Normal, I.Payload.Nodes[At].Material, At, 0, 3};
			}
			void Validate() {
				Check();
				if (!I.Grid.IsValid() || !I.Key.IsValid() || !std::isfinite(I.YOrigin) ||
					std::abs(I.YOrigin) > 4194304 || double(float(I.YOrigin)) != I.YOrigin ||
					!std::isfinite(O.MaximumVisualError) || O.MaximumVisualError < 0 ||
					O.MaximumVisualError > 4194304 || !std::isfinite(I.Payload.MaximumError) ||
					I.Payload.MaximumError < 0 || !O.MaximumMaterialChecks || O.MaximumMaterialChecks > 1048576 ||
					!O.MaximumGeometryChecks || O.MaximumGeometryChecks > 1048576 || O.Limits.MaxCells < 1024)
					throw Rejected{HeightSurfaceFailure::InvalidInput};
				if (I.Payload.MaximumError > O.MaximumVisualError) throw Rejected{HeightSurfaceFailure::ErrorLimit};
				if (I.Transition && (!I.Transition->CohortCompatible || I.Transition->Masters.empty() ||
									 I.Transition->Masters.size() > MaximumTerrainMaterialTransitionViews))
					throw Rejected{HeightSurfaceFailure::NeedsVolume};
				Step = I.Grid.GetSpacing() * I.Key.Stride();
				Width = 32 * Step;
				Magnitude = std::abs(I.YOrigin) + Width + 1;
				std::size_t Points{}, Fields{};
				for (const auto &B : I.Boundaries) {
					if (B.Kind != HeightBoundaryKind::None && B.Kind != HeightBoundaryKind::HeightNeighbor &&
						B.Kind != HeightBoundaryKind::CanonicalVolume)
						throw Rejected{HeightSurfaceFailure::InvalidInput};
					if (B.Kind == HeightBoundaryKind::None && (!B.Points.empty() || !B.Materials.empty()))
						throw Rejected{HeightSurfaceFailure::InvalidBoundary};
					if (B.Points.size() > MaximumHeightBoundaryPoints - Points ||
						B.Materials.size() > MaximumHeightMaterialFields - Fields)
						throw Rejected{HeightSurfaceFailure::WorkLimit};
					Points += B.Points.size();
					Fields += B.Materials.size();
					if (B.Kind != HeightBoundaryKind::None &&
						(B.Points.size() < 2 || (!I.Transition && B.Materials.empty())))
						throw Rejected{HeightSurfaceFailure::NeedsVolume};
				}
				Result.Metrics.BoundaryPoints = Points;
				const auto Work = GetHeightSurfaceWorkBytes(O);
				if (Work == std::numeric_limits<std::size_t>::max() || Work > O.MaximumWorkBytes)
					throw Rejected{HeightSurfaceFailure::WorkLimit};
				Result.Metrics.WorkBytes = Work;
				for (const auto &N : I.Payload.Nodes) {
					Check();
					if (!std::isfinite(N.Height) || std::abs(N.Height) > 4194304 || !N.Material)
						throw Rejected{HeightSurfaceFailure::InvalidInput};
					Magnitude = std::max(Magnitude, std::abs(N.Height) + std::abs(I.YOrigin) + Width + 1);
				}
				for (const auto Cell : I.Payload.Cells) {
					if (Cell > 1) throw Rejected{HeightSurfaceFailure::InvalidInput};
					if (!Cell) throw Rejected{HeightSurfaceFailure::NeedsVolume};
				}
				auto &M = Result.Mesh;
				M.Spacing = Step;
				M.MaterialMode = TerrainMaterialFieldMode::SurfaceLayersV1;
				M.MaterialExtent = {35, 1, 35};
				M.Vertices.reserve(O.Limits.MaxVertices);
				M.Indices.reserve(O.Limits.MaxIndices);
				M.MaterialField.reserve(1225);
				for (const auto &N : I.Payload.Nodes)
					M.MaterialField.push_back(N.Material);
				for (int Z = 0; Z < 33; ++Z)
					for (int X = 0; X < 33; ++X) {
						Check();
						const auto H = I.Payload.Nodes[Node(X, Z)].Height;
						const Vector G{
							-(I.Payload.Nodes[Node(X + 1, Z)].Height - I.Payload.Nodes[Node(X - 1, Z)].Height) /
								(2 * Step),
							1,
							-(I.Payload.Nodes[Node(X, Z + 1)].Height - I.Payload.Nodes[Node(X, Z - 1)].Height) /
								(2 * Step)
						};
						Nodes[std::size_t(X + 33 * Z)] = Add(
							Vertex({{float(X * Step), float(H - I.YOrigin), float(Z * Step)}, Point(glm::normalize(G))})
						);
					}
			}
			void Boundaries() {
				for (unsigned Side = 0; Side < 4; ++Side) {
					const auto &B = I.Boundaries[Side];
					auto &K = Knots[Side];
					if (B.Kind == HeightBoundaryKind::None) {
						K.reserve(33);
						for (unsigned Grid = 0; Grid <= 32; ++Grid) {
							const auto X = Side < 2 ? ((Side & 1) ? 32 : 0) : Grid;
							const auto Z = Side < 2 ? Grid : ((Side & 1) ? 32 : 0);
							const auto At = Nodes[std::size_t(X + 33 * Z)];
							K.push_back({Grid * Step, {}, At});
						}
						continue;
					}
					K.reserve(B.Points.size());
					const unsigned Axis = Side < 2 ? 0 : 2, ParameterAxis = Side < 2 ? 2 : 0;
					const float Plane = (Side & 1) ? float(Width) : 0.f;
					double Previous = -1;
					for (const auto &P : B.Points) {
						Check();
						const auto Position = Point(P.Position), Normal = Point(P.Normal);
						const auto T = Position[ParameterAxis];
						if (!Finite(Position) || !Finite(Normal) || Position[Axis] != Plane || T < 0 || T > Width ||
							T <= Previous || std::abs(Position.y) > 8388608 || Normal.y <= 0 ||
							glm::dot(Normal, Normal) < 1e-12 || glm::dot(Normal, Normal) > 4)
							throw Rejected{HeightSurfaceFailure::InvalidBoundary};
						K.push_back({T, Vertex(P)});
						Previous = T;
					}
					if (K.front().Parameter != 0 || K.back().Parameter != Width)
						throw Rejected{HeightSurfaceFailure::InvalidBoundary};
					for (auto &N : K) {
						const auto Grid = N.Parameter / Step;
						if (Grid == std::floor(Grid)) {
							const auto X = Side < 2 ? ((Side & 1) ? 32 : 0) : int(Grid),
									   Z = Side < 2 ? int(Grid) : ((Side & 1) ? 32 : 0);
							const auto At = std::size_t(X + 33 * Z);
							auto &V = Result.Mesh.Vertices[Nodes[At]];
							if (Constrained[At] && (V.Position != N.Vertex.Position || V.Normal != N.Vertex.Normal))
								throw Rejected{HeightSurfaceFailure::InvalidBoundary};
							V = N.Vertex;
							Constrained[At] = true;
							N.Index = Nodes[At];
						} else
							N.Index = Add(N.Vertex);
					}
					Result.Metrics.ConstrainedMask |= std::uint8_t(1u << Side);
				}
			}
			void ValidateMaterials() {
				if (I.Transition) return; // final cohort path validates its explicit finite masters below
				for (unsigned Side = 0; Side < 4; ++Side) {
					const auto &B = I.Boundaries[Side];
					if (B.Kind == HeightBoundaryKind::None) continue;
					for (const auto &S : B.Materials) {
						Check();
						if (!S.Field || !S.BindingsCompatible || !Finite({S.Origin[0], S.Origin[1], S.Origin[2]}) ||
							std::ranges::any_of(S.Origin, [](double V) { return std::abs(V) > 8388608; }))
							throw Rejected{HeightSurfaceFailure::MaterialMismatch};
						const auto &F = *S.Field;
						const auto Count = GetSurfaceMaterialFieldSize(F);
						if (!std::isfinite(F.Spacing) || F.Spacing < I.Grid.GetSpacing() || F.Spacing > 128 ||
							F.Spacing / Step < .5 || F.Spacing / Step > 2 ||
							!IsTerrainMaterialFieldShape(
								F.MaterialMode, F.MaterialExtent[0], F.MaterialExtent[1], F.MaterialExtent[2], Count
							) ||
							(F.SharedMaterialField && !F.SharedMaterialField->IsValid()))
							throw Rejected{HeightSurfaceFailure::MaterialMismatch};
						const auto Ratio = F.Spacing / I.Grid.GetSpacing();
						if (Ratio != std::floor(Ratio) || Ratio > 64 || !std::has_single_bit(std::uint32_t(Ratio)))
							throw Rejected{HeightSurfaceFailure::MaterialMismatch};
						if (B.Kind == HeightBoundaryKind::HeightNeighbor &&
							F.MaterialMode != TerrainMaterialFieldMode::SurfaceLayersV1)
							throw Rejected{HeightSurfaceFailure::MaterialMismatch};
						if (B.Kind == HeightBoundaryKind::CanonicalVolume &&
							F.MaterialMode != TerrainMaterialFieldMode::VolumeV1)
							throw Rejected{HeightSurfaceFailure::MaterialMismatch};
					}
					if (B.Kind == HeightBoundaryKind::HeightNeighbor && B.Materials.size() == 1) {
						const auto &S = B.Materials.front();
						const auto &F = *S.Field;
						const auto X = Side == 0   ? -Width
									   : Side == 1 ? Width
												   : 0.,
								   Z = Side == 2   ? -Width
									   : Side == 3 ? Width
												   : 0.;
						if (F.Spacing == Step && S.Origin[0] == X && S.Origin[2] == Z) {
							std::size_t Compared{};
							for (int Nz = -1; Nz <= 33; ++Nz)
								for (int Nx = -1; Nx <= 33; ++Nx) {
									const auto OtherX = Nx - int(X / Step), OtherZ = Nz - int(Z / Step);
									if (OtherX < -1 || OtherX > 33 || OtherZ < -1 || OtherZ > 33) continue;
									Tick();
									++Compared;
									if (I.Payload.Nodes[Node(Nx, Nz)].Material !=
										GetSurfaceMaterial(F, Node(OtherX, OtherZ)))
										throw Rejected{HeightSurfaceFailure::MaterialMismatch};
								}
							CoherentLayers[Side] = Compared > 0;
						}
					}
				}
			}
			void ConfigureTransitions() {
				if (!I.Transition) return;
				const auto Masters = I.Transition->Masters;
				auto T = std::make_shared<SurfaceMaterialTransitions>();
				T->Views.reserve(Masters.size());
				for (std::size_t Index = 0; Index < Masters.size(); ++Index) {
					Check();
					const auto &S = Masters[Index];
					if (!S.Field || !S.BindingsCompatible || !S.CanonicalBinding.IsValid() ||
						S.CanonicalBinding != Masters.front().CanonicalBinding ||
						!Finite({S.Origin[0], S.Origin[1], S.Origin[2]}) ||
						std::ranges::any_of(S.Origin, [](double V) { return std::abs(V) > 8388608; }))
						throw Rejected{HeightSurfaceFailure::NeedsVolume};
					const auto &F = *S.Field;
					const auto Count = GetSurfaceMaterialFieldSize(F);
					const TerrainMaterialFieldView Chart{F.MaterialMode, F.MaterialExtent, S.Origin, F.Spacing};
					if (!IsTerrainMaterialViewValid(Chart, Count) || F.Spacing < I.Grid.GetSpacing() ||
						F.Spacing > 128 ||
						(F.SharedMaterialField && (!F.SharedMaterialField->IsValid() || !F.MaterialField.empty())))
						throw Rejected{HeightSurfaceFailure::MaterialMismatch};
					const auto Ratio = F.Spacing / I.Grid.GetSpacing();
					if (Ratio != std::floor(Ratio) || Ratio > 64 || !std::has_single_bit(std::uint32_t(Ratio)) ||
						(Index && !TerrainMaterialViewBefore(T->Views.back().Chart, Chart)))
						throw Rejected{HeightSurfaceFailure::NeedsVolume};
					std::shared_ptr<const SurfaceMaterialField> Field = F.SharedMaterialField;
					if (!Field)
						for (std::size_t Prior = 0; Prior < Index; ++Prior)
							if (Masters[Prior].Field == S.Field) {
								Field = T->Views[Prior].Field;
								break;
							}
					if (!Field) {
						auto Copy = std::make_shared<SurfaceMaterialField>();
						Copy->Direct.reserve(Count);
						for (std::size_t N = 0; N < Count; ++N) {
							Check();
							Copy->Direct.push_back(GetSurfaceMaterial(F, N));
						}
						Field = std::move(Copy);
					}
					T->Views.push_back({Chart, std::move(Field)});
					T->Layout.Widths[Index] = .25 * F.Spacing;
				}
				// Tied height models and every overlapping canonical volume
				// model must represent the same actual categorical lattice.
				// Different height spacings use the explicit priority cascade;
				// their propagated-layout agreement is the caller's cohort proof.
				for (std::size_t A = 0; A < Masters.size(); ++A)
					for (std::size_t B = A + 1; B < Masters.size(); ++B) {
						const auto &U = T->Views[A].Chart, &V = T->Views[B].Chart;
						if (U.Mode != V.Mode ||
							(U.Mode == TerrainMaterialFieldMode::SurfaceLayersV1 && U.Spacing != V.Spacing))
							continue;
						const bool Layer = U.Mode == TerrainMaterialFieldMode::SurfaceLayersV1;
						bool Overlap = true;
						for (unsigned Axis = 0; Axis < 3; ++Axis) {
							if (Layer && Axis == 1) continue;
							const auto Up = T->Layout.Widths[A] + CoordinatePad(U.Spacing, U.Origin) * U.Spacing,
									   Vp = T->Layout.Widths[B] + CoordinatePad(V.Spacing, V.Origin) * V.Spacing;
							Overlap &= U.Origin[Axis] - Up < V.Origin[Axis] + (V.Extent[Axis] - 3) * V.Spacing + Vp &&
									   V.Origin[Axis] - Vp < U.Origin[Axis] + (U.Extent[Axis] - 3) * U.Spacing + Up;
						}
						if (!Overlap) continue;
						if (U.Spacing != V.Spacing) throw Rejected{HeightSurfaceFailure::NeedsVolume};
						std::array<int, 3> Offset{};
						for (unsigned Axis = 0; Axis < 3; ++Axis) {
							if (Layer && Axis == 1) continue;
							const auto D = (U.Origin[Axis] - V.Origin[Axis]) / U.Spacing;
							if (!std::isfinite(D) || D != std::floor(D) || std::abs(D) > 34)
								throw Rejected{HeightSurfaceFailure::NeedsVolume};
							Offset[Axis] = int(D);
						}
						std::size_t Compared{};
						for (int Z = -1; Z < int(U.Extent[2]) - 1; ++Z)
							for (int Y = Layer ? 0 : -1; Y < (Layer ? 1 : int(U.Extent[1]) - 1); ++Y)
								for (int X = -1; X < int(U.Extent[0]) - 1; ++X) {
									const auto Nx = X + Offset[0], Ny = Y + Offset[1], Nz = Z + Offset[2];
									if (Nx < -1 || Nx >= int(V.Extent[0]) - 1 || Nz < -1 ||
										Nz >= int(V.Extent[2]) - 1 ||
										(!Layer && (Ny < -1 || Ny >= int(V.Extent[1]) - 1)))
										continue;
									Tick();
									++Compared;
									const auto At = Layer ? std::size_t(X + 1 + 35 * (Z + 1))
														  : std::size_t(
																X + 1 + U.Extent[0] * (Y + 1 + U.Extent[1] * (Z + 1))
															),
											   Bt = Layer ? std::size_t(Nx + 1 + 35 * (Nz + 1))
														  : std::size_t(
																Nx + 1 + V.Extent[0] * (Ny + 1 + V.Extent[1] * (Nz + 1))
															);
									if (T->Views[A].Field->Get(At) != T->Views[B].Field->Get(Bt))
										throw Rejected{HeightSurfaceFailure::MaterialMismatch};
								}
						if (!Compared) throw Rejected{HeightSurfaceFailure::NeedsVolume};
					}
				if (!IsSurfaceMaterialTransitionsValid(*T, Step)) throw Rejected{HeightSurfaceFailure::NeedsVolume};
				Result.Mesh.MaterialMode = TerrainMaterialFieldMode::SurfaceLayersTransitionV1;
				Result.Mesh.MaterialTransitions = std::move(T);
			}
			template <class Read>
			bool UniformSupport(
				const std::array<Vector, 3> &T,
				bool Layer,
				std::array<std::uint32_t, 3> Extent,
				Read Value,
				MaterialId &Expected,
				unsigned Depth = 0,
				bool Uniform = true,
				double CoordinatePad = 0
			) {
				Vector Low = glm::min(T[0], glm::min(T[1], T[2])), High = glm::max(T[0], glm::max(T[1], T[2]));
				std::array<int, 3> First{}, Last{};
				for (unsigned A = 0; A < 3; ++A) {
					if (Layer && A == 1) {
						First[A] = Last[A] = 0;
						continue;
					}
					// Clamp in floating point BEFORE integer conversion. A distant
					// unrelated field cannot overflow a loop bound or make air.
					First[A] = int(std::clamp(std::ceil(Low[A] - 1.5 - CoordinatePad), -1., double(Extent[A] - 1)));
					Last[A] = int(std::clamp(std::floor(High[A] + 1.5 + CoordinatePad), -2., double(Extent[A] - 2)));
				}
				bool Positive = false;
				std::array<bool, 3> VertexPositive{};
				for (int Z = First[2]; Z <= Last[2]; ++Z)
					for (int Y = First[1]; Y <= Last[1]; ++Y)
						for (int X = First[0]; X <= Last[0]; ++X) {
							Tick();
							const Vector Center{X, Y, Z};
							if (!CubeIntersects(T, Center, Layer, CoordinatePad)) continue;
							const auto Id = Value(X, Y, Z);
							if (!Id) continue; // volume reconstruction skips actual air0
							if (Uniform && Expected && Id != Expected)
								throw Rejected{HeightSurfaceFailure::MaterialMismatch};
							if (Uniform) Expected = Id;
							if (OpenCubeContains(T, Center, Layer, CoordinatePad)) Positive = true;
							for (unsigned V = 0; V < 3; ++V)
								VertexPositive[V] = VertexPositive[V] ||
													OpenCubeContains({T[V], T[V], T[V]}, Center, Layer, CoordinatePad);
						}
				if (Positive) return true;
				if (Depth == 10 || !std::ranges::all_of(VertexPositive, [](bool V) { return V; })) return false;
				// A long zipper triangle can cross many positive support boxes.
				// Prove their union with bounded longest-edge bisection; each leaf
				// still needs one open box covering its WHOLE triangle. Pointwise
				// positive vertices alone never establish positive interior weight.
				unsigned Edge{};
				double Longest = -1;
				for (unsigned E = 0; E < 3; ++E) {
					auto D = T[(E + 1) % 3] - T[E];
					if (Layer) D.y = 0;
					const auto Length = glm::dot(D, D);
					if (Length > Longest) {
						Longest = Length;
						Edge = E;
					}
				}
				const auto A = T[Edge], B = T[(Edge + 1) % 3], C = T[(Edge + 2) % 3], Middle = (A + B) * .5;
				return UniformSupport(
						   {A, Middle, C}, Layer, Extent, Value, Expected, Depth + 1, Uniform, CoordinatePad
					   ) &&
					   UniformSupport(
						   {Middle, B, C}, Layer, Extent, Value, Expected, Depth + 1, Uniform, CoordinatePad
					   );
			}
			void TransitionMaterial(std::size_t Region, const std::array<Vector, 3> &Triangle) {
				Tick();
				const auto &S = I.Transition->Masters[Region];
				const auto &F = *S.Field;
				const auto &Chart = Result.Mesh.MaterialTransitions->Views[Region].Chart;
				const auto Width = Result.Mesh.MaterialTransitions->Layout.Widths[Region];
				const bool Layer = F.MaterialMode == TerrainMaterialFieldMode::SurfaceLayersV1;
				const auto Pad = CoordinatePad(F.Spacing, S.Origin);
				// Include every point whose GPU-evaluated finite influence can
				// be positive after bounded f32 chart error, not only the exact
				// double expanded core. No mesh vertices are added by clipping.
				std::array<Vector, 12> Polygon{}, Next{};
				std::copy(Triangle.begin(), Triangle.end(), Polygon.begin());
				std::size_t Count = 3;
				for (unsigned Plane = 0; Plane < 6 && Count; ++Plane) {
					const unsigned Axis = Plane / 2;
					if (Layer && Axis == 1) continue;
					const auto Limit = Chart.Origin[Axis] + ((Plane & 1) ? (Chart.Extent[Axis] - 3) * Chart.Spacing +
																			   Width + Pad * Chart.Spacing
																		 : -Width - Pad * Chart.Spacing);
					const auto Inside = [&](Vector P) { return Plane & 1 ? P[Axis] <= Limit : P[Axis] >= Limit; };
					std::size_t Used{};
					const auto Append = [&](Vector P) {
						if (Used == Next.size()) throw Rejected{HeightSurfaceFailure::WorkLimit};
						Next[Used++] = P;
					};
					for (std::size_t J = 0; J < Count; ++J) {
						const auto A = Polygon[J], B = Polygon[(J + 1) % Count];
						const auto InA = Inside(A), InB = Inside(B);
						if (InA) Append(A);
						if (InA != InB) {
							const auto Alpha = (Limit - A[Axis]) / (B[Axis] - A[Axis]);
							auto P = A + (B - A) * Alpha;
							P[Axis] = Limit;
							Append(P);
						}
					}
					Polygon.swap(Next);
					Count = Used;
				}
				if (Count < 3) return;
				for (std::size_t V = 0; V < Count; ++V)
					for (unsigned A = 0; A < 3; ++A) {
						if (Layer && A == 1) continue;
						const auto P = (Polygon[V][A] - S.Origin[A]) / F.Spacing;
						if (!std::isfinite(P) || P < -.5 + Pad || P > double(F.MaterialExtent[A]) - 2.5 - Pad)
							throw Rejected{HeightSurfaceFailure::NeedsVolume};
					}
				const auto Read = [&](int X, int Y, int Z) {
					const auto At = Layer ? std::size_t(X + 1 + 35 * (Z + 1))
										  : std::size_t(
												X + 1 + F.MaterialExtent[0] * (Y + 1 + F.MaterialExtent[1] * (Z + 1))
											);
					return GetSurfaceMaterial(F, At);
				};
				bool Witnessed = false;
				for (std::size_t V = 1; V + 1 < Count; ++V) {
					const std::array T{Polygon[0], Polygon[V], Polygon[V + 1]};
					const auto Area = (T[1].z - T[0].z) * (T[2].x - T[0].x) - (T[1].x - T[0].x) * (T[2].z - T[0].z);
					if (Area == 0) continue;
					std::array<Vector, 3> Local;
					for (unsigned J = 0; J < 3; ++J)
						Local[J] = (T[J] - Vector(S.Origin[0], S.Origin[1], S.Origin[2])) / F.Spacing;
					MaterialId Unused{};
					if (!UniformSupport(Local, Layer, F.MaterialExtent, Read, Unused, 0, false, Pad))
						throw Rejected{HeightSurfaceFailure::MaterialMismatch};
					Witnessed = true;
				}
				if (Witnessed) Result.Metrics.TransitionRegionMask |= std::uint8_t(1u << Region);
			}
			void Material(unsigned Side, const std::array<Vector, 3> &Triangle) {
				const auto &B = I.Boundaries[Side];
				if (B.Kind == HeightBoundaryKind::None) return;
				if (CoherentLayers[Side]) {
					Result.Metrics.MaterialCompatibleMask |= std::uint8_t(1u << Side);
					return;
				}
				MaterialId Uniform{};
				std::array<Vector, 3> Self;
				for (unsigned V = 0; V < 3; ++V)
					Self[V] = Triangle[V] / Step;
				const auto SelfPositive = UniformSupport(
					Self,
					true,
					{35, 1, 35},
					[&](int X, int, int Z) { return I.Payload.Nodes[Node(X, Z)].Material; },
					Uniform,
					0,
					true,
					CoordinatePad(Step)
				);
				bool Positive = false;
				for (const auto &S : B.Materials) {
					const auto &F = *S.Field;
					const bool Layer = F.MaterialMode == TerrainMaterialFieldMode::SurfaceLayersV1;
					std::array<Vector, 3> Other;
					for (unsigned V = 0; V < 3; ++V)
						Other[V] = (Triangle[V] - Vector(S.Origin[0], S.Origin[1], S.Origin[2])) / F.Spacing;
					const auto Read = [&](int X, int Y, int Z) {
						const auto Index =
							Layer ? std::size_t(X + 1 + 35 * (Z + 1))
								  : std::size_t(X + 1 + F.MaterialExtent[0] * (Y + 1 + F.MaterialExtent[1] * (Z + 1)));
						return GetSurfaceMaterial(F, Index);
					};
					Positive =
						UniformSupport(
							Other, Layer, F.MaterialExtent, Read, Uniform, 0, true, CoordinatePad(F.Spacing, S.Origin)
						) ||
						Positive;
				}
				// Sufficient, conservative proof: one knownM OPEN support cube
				// covers the WHOLE triangle. Merely findingM at sampled points or
				// a zero-weight1.5-cell contact cannot certify positive coverage.
				if (!SelfPositive || !Uniform || !Positive) throw Rejected{HeightSurfaceFailure::MaterialMismatch};
				Result.Metrics.MaterialCompatibleMask |= std::uint8_t(1u << Side);
			}
			double ModelHeight(int X, int Z, Vector P) const {
				const auto U = std::clamp((P.x - X * Step) / Step, 0., 1.),
						   V = std::clamp((P.z - Z * Step) / Step, 0., 1.);
				const auto A = I.Payload.Nodes[Node(X, Z)].Height, B = I.Payload.Nodes[Node(X, Z + 1)].Height,
						   C = I.Payload.Nodes[Node(X + 1, Z + 1)].Height, D = I.Payload.Nodes[Node(X + 1, Z)].Height;
				return U <= V ? A * (1 - V) + B * (V - U) + C * U : A * (1 - U) + C * V + D * (U - V);
			}
			void Certify(int X, int Z, const std::array<Vector, 3> &T) {
				const auto At = [&](Vector P) {
					Result.Metrics.ReconstructionError = std::max(
						Result.Metrics.ReconstructionError, std::abs((I.YOrigin + P.y) - ModelHeight(X, Z, P))
					);
				};
				for (const auto P : T)
					At(P);
				// Overlay extrema of two piecewise-linear graphs occur at their
				// vertices. The only source-cell interior edge is the0-2 diagonal;
				// include ALL intersections with this output triangle's edges.
				for (unsigned Edge = 0; Edge < 3; ++Edge) {
					const auto A = T[Edge], B = T[(Edge + 1) % 3];
					const auto Fa = (A.x - X * Step) - (A.z - Z * Step), Fb = (B.x - X * Step) - (B.z - Z * Step);
					if ((Fa < 0 && Fb > 0) || (Fa > 0 && Fb < 0)) {
						const auto Alpha = Fa / (Fa - Fb);
						At(A + (B - A) * Alpha);
					}
				}
			}
			void CertifyStrip(const std::array<Vector, 3> &T) {
				const auto Low = glm::min(T[0], glm::min(T[1], T[2])), High = glm::max(T[0], glm::max(T[1], T[2]));
				const auto FirstX = int(std::clamp(std::floor(Low.x / Step), 0., 31.));
				const auto LastX = int(std::clamp(std::floor(High.x / Step), 0., 31.));
				const auto FirstZ = int(std::clamp(std::floor(Low.z / Step), 0., 31.));
				const auto LastZ = int(std::clamp(std::floor(High.z / Step), 0., 31.));
				for (int Z = FirstZ; Z <= LastZ; ++Z)
					for (int X = FirstX; X <= LastX; ++X) {
						Check();
						if (++Result.Metrics.GeometryChecks > O.MaximumGeometryChecks)
							throw Rejected{HeightSurfaceFailure::WorkLimit};
						// Virtual clipping only: no new mesh vertex or actual boundary
						// subdivision. A triangle clipped by four halfspaces has <=7
						// vertices; twelve slots conservatively include coincident cuts.
						std::array<Vector, 12> Polygon{}, Next{};
						std::copy(T.begin(), T.end(), Polygon.begin());
						std::size_t Count = 3;
						for (unsigned Plane = 0; Plane < 4 && Count; ++Plane) {
							const unsigned Axis = Plane < 2 ? 0 : 2;
							const auto Limit = ((Plane < 2 ? X : Z) + (Plane & 1)) * Step;
							const auto Inside = [&](Vector P) {
								return (Plane & 1) ? P[Axis] <= Limit : P[Axis] >= Limit;
							};
							std::size_t Used{};
							const auto Append = [&](Vector P) {
								if (Used == Next.size()) throw Rejected{HeightSurfaceFailure::WorkLimit};
								Next[Used++] = P;
							};
							for (std::size_t J = 0; J < Count; ++J) {
								const auto A = Polygon[J], B = Polygon[(J + 1) % Count];
								const auto InA = Inside(A), InB = Inside(B);
								if (InA) Append(A);
								if (InA != InB) {
									const auto Alpha = (Limit - A[Axis]) / (B[Axis] - A[Axis]);
									auto P = A + (B - A) * Alpha;
									P[Axis] = Limit;
									Append(P);
								}
							}
							Polygon.swap(Next);
							Count = Used;
						}
						for (std::size_t J = 1; J + 1 < Count; ++J)
							Certify(X, Z, {Polygon[0], Polygon[J], Polygon[J + 1]});
					}
			}
			void Triangle(int X, int Z, std::uint32_t A, std::uint32_t B, std::uint32_t C, int Side = -1) {
				Check();
				if (Result.Mesh.Indices.size() + 3 > O.Limits.MaxIndices)
					throw Rejected{HeightSurfaceFailure::WorkLimit};
				const std::array T{
					Point(Result.Mesh.Vertices[A].Position),
					Point(Result.Mesh.Vertices[B].Position),
					Point(Result.Mesh.Vertices[C].Position)
				};
				const auto Area = (T[1].z - T[0].z) * (T[2].x - T[0].x) - (T[1].x - T[0].x) * (T[2].z - T[0].z);
				if (!std::isfinite(Area) || Area <= 0) throw Rejected{HeightSurfaceFailure::InvalidBoundary};
				if (Side < 0)
					Certify(X, Z, T);
				else
					CertifyStrip(T);
				// Finite regions also reach incident/diagonal strips and interior
				// triangles. Structural field-domain validation cannot replace the
				// quantitative nonair-mass/float-margin proof on those fragments.
				if (I.Transition) {
					for (std::size_t Region = 0; Region < I.Transition->Masters.size(); ++Region)
						TransitionMaterial(Region, T);
				} else if (Side >= 0)
					Material(unsigned(Side), T);
				Result.Mesh.Indices.insert(Result.Mesh.Indices.end(), {A, B, C});
			}
			void Mesh() {
				std::array<std::size_t,4> Counts;
				for(unsigned Side=0;Side<4;++Side)Counts[Side]=Knots[Side].size();
				VisitHeightSurfaceTopology(Step,Counts,
					[&](int X,int Z){return Nodes[std::size_t(X+33*Z)];},
					[&](unsigned Side,std::size_t N){return Knots[Side][N].Index;},
					[&](unsigned Side,std::size_t N){return Knots[Side][N].Parameter;},
					[&](int X,int Z,std::uint32_t A,std::uint32_t B,std::uint32_t C,int Side){Triangle(X,Z,A,B,C,Side);return true;},
					[&]{Check();});
			}
		};
	}

	std::size_t GetHeightSurfaceWorkBytes(const HeightSurfaceOptions &O) noexcept {
		if (!O.Limits.MaxVertices || O.Limits.MaxVertices > MaximumVertices || !O.Limits.MaxIndices ||
			O.Limits.MaxIndices > MaximumIndices)
			return std::numeric_limits<std::size_t>::max();
		return sizeof(HeightSurface) + std::size_t(O.Limits.MaxVertices) * sizeof(SurfaceVertex) +
			   std::size_t(O.Limits.MaxIndices) * sizeof(std::uint32_t) + 1225 * sizeof(MaterialId) +
			   (MaximumHeightBoundaryPoints + 4 * 33) * sizeof(Knot) +
			   33 * 33 * (sizeof(std::uint32_t) + sizeof(bool)) + sizeof(SurfaceMaterialTransitions) +
			   MaximumTerrainMaterialTransitionViews *
				   (sizeof(SurfaceMaterialTransitionView) + sizeof(SurfaceMaterialField) +
					35 * 35 * 35 * sizeof(MaterialId) + 4 * sizeof(void *)) +
			   65536;
	}
	std::expected<HeightSurface, HeightSurfaceFailure>
	BuildHeightSurface(const HeightSurfaceInput &I, const HeightSurfaceOptions &O, std::stop_token Stop) {
		try {
			Builder B{I, O, Stop};
			B.Validate();
			B.Boundaries();
			B.ValidateMaterials();
			B.ConfigureTransitions();
			B.Mesh();
			if (I.Transition &&
				(B.Result.Metrics.TransitionRegionMask != (1u << I.Transition->Masters.size()) - 1 ||
				 !IsTerrainMaterialTransitionGeometryValid(
					 B.Result.Mesh.MaterialTransitions->Layout,
					 B.Step,
					 B.Result.Mesh.MaterialTransitions->Views.size(),
					 B.Result.Mesh.Indices.size(),
					 [&](auto At) -> const auto & { return B.Result.Mesh.MaterialTransitions->Views[At].Chart; },
					 [&](auto At) {
						 const auto P = B.Result.Mesh.Vertices[B.Result.Mesh.Indices[At]].Position;
						 return std::array<double, 3>{P.X, P.Y, P.Z};
					 }
				 )))
				return std::unexpected(HeightSurfaceFailure::NeedsVolume);
			if (I.Transition) B.Result.Metrics.MaterialCompatibleMask = B.Result.Metrics.ConstrainedMask;
			// Every reconstruction evaluation uses bounded local coordinates and
			// stable opposite-sign diagonal interpolation. This outward allowance
			// covers fewer than64 double operations at the recorded magnitude;
			// actual f32 output positions are already evaluated above.
			B.Result.Metrics.RoundoffAllowance = 512 * std::numeric_limits<double>::epsilon() * B.Magnitude;
			B.Result.Metrics.TotalError = std::nextafter(
				I.Payload.MaximumError + B.Result.Metrics.ReconstructionError + B.Result.Metrics.RoundoffAllowance,
				std::numeric_limits<double>::infinity()
			);
			if (!std::isfinite(B.Result.Metrics.TotalError) || B.Result.Metrics.TotalError > O.MaximumVisualError)
				return std::unexpected(HeightSurfaceFailure::ErrorLimit);
			B.Result.Metrics.Triangles = B.Result.Mesh.Indices.size() / 3;
			return std::expected<HeightSurface, HeightSurfaceFailure>(std::move(B.Result));
		} catch (const Rejected &E) {
			return std::unexpected(E.Why);
		} catch (const std::bad_alloc &) {
			return std::unexpected(HeightSurfaceFailure::AllocationFailure);
		}
	}
}
