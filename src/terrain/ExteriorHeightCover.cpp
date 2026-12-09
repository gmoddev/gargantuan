#include "terrain/ExteriorHeightCover.hpp"
#include "terrain/HeightSurfaceTopology.hpp"
#include "terrain/ExteriorHeightReadEnvelope.hpp"
#include "terrain/ThroughputTrace.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <tuple>

namespace gargantuan::terrain {
	namespace {
		using Failure = ExteriorHeightCoverFailure;
		using Point = std::array<double, 3>;
		struct Rejected {
			Failure Why;
#if defined(GARGANTUAN_WORK_TRACE)
			std::uint32_t Site{};
			explicit Rejected(Failure Value, std::uint32_t Line = __builtin_LINE())
				: Why(Value), Site(Line) {}
#endif
		};
		constexpr std::size_t MaximumPatches = 2048, MaximumVolumes = 16;
		constexpr std::size_t MaximumFieldSamples = 35 * 35 * 35;
		constexpr std::size_t PlanAllowance = sizeof(ExteriorHeightCoverPlan) +
											  4 * MaximumHeightBoundaryPoints * sizeof(HeightBoundaryPoint) +
											  MaximumTerrainMaterialTransitionViews * (sizeof(ExteriorHeightCoverMaster) + sizeof(SurfaceMaterialField) +
												   MaximumFieldSamples * sizeof(MaterialId)) +
											  131072;
		bool Finite(WorldPoint P) {
			return std::isfinite(P.X) && std::isfinite(P.Y) && std::isfinite(P.Z);
		}
		Point Position(WorldPoint P) {
			return {P.X, P.Y, P.Z};
		}
		double Axis(SurfacePoint P, unsigned A) {
			return A == 0 ? P.X : A == 1 ? P.Y : P.Z;
		}
		Point Low(ExteriorHeightKey K, double Spacing) {
			return {K.X * K.Span() * Spacing, 0, K.Z * K.Span() * Spacing};
		}
		bool Contains(ExteriorHeightKey K, double Spacing, double X, double Z) {
			const auto A = Low(K, Spacing);
			const auto Width = K.Span() * Spacing;
			return X >= A[0] && X <= A[0] + Width && Z >= A[2] && Z <= A[2] + Width;
		}
		SurfacePoint Normal(Point P) {
			const auto N = std::hypot(P[0], P[1], P[2]);
			if (!std::isfinite(N) || N < 1e-12) throw Rejected{Failure::InvalidBoundary};
			return {float(P[0] / N), float(P[1] / N), float(P[2] / N)};
		}
		std::size_t Node(int X, int Z) {
			return std::size_t(X + 1 + 35 * (Z + 1));
		}
		Failure Convert(HeightSurfaceFailure F) {
			switch (F) {
			case HeightSurfaceFailure::NeedsVolume:
				return Failure::NeedsVolume;
			case HeightSurfaceFailure::InvalidBoundary:
				return Failure::InvalidBoundary;
			case HeightSurfaceFailure::MaterialMismatch:
				return Failure::MaterialMismatch;
			case HeightSurfaceFailure::ErrorLimit:
				return Failure::ErrorLimit;
			case HeightSurfaceFailure::WorkLimit:
				return Failure::WorkLimit;
			case HeightSurfaceFailure::Canceled:
				return Failure::Canceled;
			case HeightSurfaceFailure::AllocationFailure:
				return Failure::AllocationFailure;
			default:
				return Failure::InvalidInput;
			}
		}
		Failure Convert(HeightBoundaryCaptureFailure F) {
			switch (F) {
			case HeightBoundaryCaptureFailure::NeedsVolume:
				return Failure::NeedsVolume;
			case HeightBoundaryCaptureFailure::WorkLimit:
				return Failure::WorkLimit;
			case HeightBoundaryCaptureFailure::Canceled:
				return Failure::Canceled;
			case HeightBoundaryCaptureFailure::AllocationFailure:
				return Failure::AllocationFailure;
			default:
				return Failure::InvalidInput;
			}
		}
		struct Planner {
			const ExteriorHeightCoverInput &I;
			const ExteriorHeightCoverOptions &O;
			std::stop_token Stop;
			ExteriorHeightCoverPlan Result;
			double Spacing{}, Width{};
			Point Origin{};
			std::array<std::optional<HeightBoundaryPoint>, 4> CornerPoints;
			std::array<bool, 4> CornerRead{};
			std::array<bool, MaximumPatches> HeightChecked{};
			double MinimumTop{std::numeric_limits<double>::infinity()},
				MaximumTop{-std::numeric_limits<double>::infinity()};
			void Tick() {
				if (Stop.stop_requested()) throw Rejected{Failure::Canceled};
				if (Result.Checks == O.MaximumChecks) throw Rejected{Failure::WorkLimit};
				++Result.Checks;
			}
            void RequestBoundarySupport(SurfacePoint Endpoint,unsigned Side){
                if(!O.BoundaryRefinement)return;
                const auto NormalAxis=Side<2?0u:2u,Along=NormalAxis==0?2u:0u;
                const auto Plane=Origin[NormalAxis]+((Side&1u)?Width:0.);
                const auto AlongPoint=Origin[Along]+Axis(Endpoint,Along);
                const auto Height=I.YOrigin+double(Endpoint.Y);
                for(const auto&Fine:I.Volumes){Tick();if(Fine.Key.Level||!Fine.CanonicalBaseTopology)continue;
                    const auto A=Position(Fine.Origin);const auto W=Fine.Key.Span()*Spacing;
                    if(!((A[NormalAxis]+W==Plane||A[NormalAxis]==Plane)&&A[Along]<=AlongPoint&&AlongPoint<=A[Along]+W))continue;
                    const auto Direction=Height==A[1]?-1:Height==A[1]+W?1:0;
                    if(!Direction)continue;
                    const VisualTileKey Missing{Fine.Key.X,Fine.Key.Y+Direction,Fine.Key.Z,0};
                    if(!Missing.IsValid())continue;
                    for(const auto&Coarse:I.Volumes){Tick();
                        if(Coarse.Key.Level&&Coarse.Key.Contains(Missing)&&
                            (!*O.BoundaryRefinement||Coarse.Key<**O.BoundaryRefinement))*O.BoundaryRefinement=Coarse.Key;
                    }
                }
            }
			void HeightDependency(std::size_t N) {
				if (HeightChecked[N]) return;
				if(!I.Heights[N].Payload){
					if(I.RegionalHeightReads&&O.MissingHeightRead)*O.MissingHeightRead=I.Heights[N].Key;
					throw Rejected{Failure::Unavailable};
				}
				HeightChecked[N] = true;
				Result.HeightDependencies.push_back(N);
				const auto &P = *I.Heights[N].Payload;
				if (!std::isfinite(P.MaximumError) || P.MaximumError < 0 ||
					P.MaximumError > GetExteriorHeightError(I.Definition, I.Grid, I.Heights[N].Key.Level))
					throw Rejected{Failure::InvalidInput};
				for (const auto &V : P.Nodes) {
					Tick();
					if (!std::isfinite(V.Height) || std::abs(V.Height) > 4194304 || V.Height < I.Definition.MinimumY ||
						V.Height > I.Definition.MaximumY || !V.Material)
						throw Rejected{Failure::InvalidInput};
				}
				for (auto C : I.Heights[N].Payload->Cells) {
					Tick();
					if (C != 1) throw Rejected{Failure::NeedsVolume};
				}
			}
			void VolumeDependency(std::size_t N) {
				if (std::ranges::find(Result.VolumeDependencies, N) == Result.VolumeDependencies.end())
					Result.VolumeDependencies.push_back(N);
			}
			void Validate() {
				if (!I.Grid.IsValid() || !I.Definition.IsValid(I.Grid) || !I.Target.IsValid() ||
					!I.CanonicalBinding.IsValid() || !std::isfinite(I.YOrigin) || std::abs(I.YOrigin) > 4194304 ||
					double(float(I.YOrigin)) != I.YOrigin || I.Heights.empty() || I.Heights.size() > MaximumPatches ||
					I.Volumes.size() > MaximumVolumes || !O.MaximumChecks || O.MaximumChecks > 16 * 1048576 ||
					O.MaximumWorkBytes > 16 * 1024 * 1024 || !O.Capture.MaximumPoints ||
					O.Capture.MaximumPoints > MaximumHeightBoundaryPoints)
					throw Rejected{Failure::InvalidInput};
				if (O.MaximumWorkBytes < PlanAllowance ||
					O.Capture.MaximumWorkBytes > O.MaximumWorkBytes - PlanAllowance)
					throw Rejected{Failure::WorkLimit};
				Spacing = I.Grid.GetSpacing();
				Width = I.Target.Span() * Spacing;
				Origin = Low(I.Target, Spacing);
				Origin[1] = I.YOrigin;
				const auto Stride = I.Target.Stride();
				if (I.Target.X * I.Target.Span() - Stride < I.Definition.MinX ||
					I.Target.Z * I.Target.Span() - Stride < I.Definition.MinZ ||
					(I.Target.X + 1) * I.Target.Span() + Stride >= I.Definition.MaxXExclusive ||
					(I.Target.Z + 1) * I.Target.Span() + Stride >= I.Definition.MaxZExclusive)
					throw Rejected{Failure::NeedsVolume};
				bool Target = false;
				std::array<ExteriorHeightKey, MaximumPatches> Keys;
				for (std::size_t A = 0; A < I.Heights.size(); ++A) {
					Tick();
					const auto &P = I.Heights[A];
					if (!P.Key.IsValid() || !std::isfinite(P.YOrigin) || std::abs(P.YOrigin) > 4194304 ||
						double(float(P.YOrigin)) != P.YOrigin)
						throw Rejected{Failure::InvalidInput};
					if(!P.Payload&&!I.RegionalHeightReads&&(!I.MetadataOnlyHeights||ExteriorHeightReadPotential(I.Definition,I.Grid,I.Target,I.YOrigin,P.Key)))
						throw Rejected{I.MetadataOnlyHeights?Failure::Unavailable:Failure::InvalidInput};
					if (P.Key == I.Target) {
						if (Target || P.YOrigin != I.YOrigin || P.Payload != &I.Payload)
							throw Rejected{Failure::InvalidInput};
						Target = true;
					}
					Keys[A] = P.Key;
				}
				if (!Target) throw Rejected{Failure::InvalidInput};
				// Aligned dyadic squares can overlap only by containment. Avoid
				// repeating a whole-horizon quadratic pair pass for every target.
				auto Ordered = std::span(Keys).first(I.Heights.size());
				const auto Before = [&](auto A, auto B) {
					Tick();
					return A < B;
				};
				std::ranges::sort(Ordered, Before);
				for (std::size_t N = 0; N < Ordered.size(); ++N) {
					if (N && Ordered[N] == Ordered[N - 1]) throw Rejected{Failure::InvalidInput};
					auto Ancestor = Ordered[N];
					while (Ancestor.Level < VisualTileKey::MaximumLevel) {
						const auto Half = [](std::int64_t V) { return V / 2 - (V % 2 < 0); };
						Ancestor = {Half(Ancestor.X), Half(Ancestor.Z), std::uint8_t(Ancestor.Level + 1)};
						if (std::ranges::binary_search(Ordered, Ancestor, Before))
							throw Rejected{Failure::InvalidInput};
					}
				}
				for (std::size_t N = 0; N < I.Volumes.size(); ++N) {
					Tick();
					const auto &V = I.Volumes[N];
					if(I.MetadataOnlyHeights&&!V.Key.Level&&ExteriorHeightCoreContact(I.Target,{V.Key.X,V.Key.Z,0}))
						throw Rejected{Failure::Unavailable};
					VolumeDependency(N);
					if (!V.Key.IsValid() || V.Key.Kind != VisualTileKind::Volume || bool(V.Surface) == bool(V.Draw) ||
						!V.Material || !Finite(V.Origin))
						throw Rejected{Failure::InvalidInput};
                    if(V.CanonicalBaseTopology&&V.Key.Level)throw Rejected{Failure::InvalidInput};
					if (V.Draw && (!V.Draw->Mesh.IsValid() || !V.Draw->Vertices || !V.Draw->HasIndexData()))
						throw Rejected{Failure::InvalidInput};
					if (!IndexCount(V) || IndexCount(V) % 3) throw Rejected{Failure::InvalidInput};
					const auto Expected = V.Key.Minimum(Spacing);
					if (V.Origin.X != Expected.x || V.Origin.Y != Expected.y || V.Origin.Z != Expected.z)
						throw Rejected{Failure::InvalidInput};
				}
				for (const auto &N : I.Payload.Nodes) {
					MinimumTop = std::min(MinimumTop, N.Height);
					MaximumTop = std::max(MaximumTop, N.Height);
				}
				for (std::size_t N = 0; N < I.Heights.size(); ++N)
					if (I.Heights[N].Key == I.Target) HeightDependency(N);
				Result.Masters.reserve(MaximumTerrainMaterialTransitionViews);
				Result.WorkBytes = PlanAllowance;
			}
			std::size_t IndexCount(const ExteriorHeightCoverVolume &V) const {
				return V.Surface ? V.Surface->Indices.size() : V.Draw->GetIndexCount();
			}
			std::size_t VertexCount(const ExteriorHeightCoverVolume &V) const {
				return V.Surface ? V.Surface->Vertices.size() : (V.Draw->Vertices ? V.Draw->Vertices->size() : 0);
			}
			HeightBoundaryPoint Vertex(const ExteriorHeightCoverVolume &V, std::size_t Index) const {
				if (Index >= VertexCount(V)) throw Rejected{Failure::InvalidInput};
				HeightBoundaryPoint Result;
				if (V.Surface) {
					const auto &P = V.Surface->Vertices[Index];
					Result = {P.Position, P.Normal};
				} else {
					const auto &P = V.Draw->Vertices->at(Index);
					Result = {{P.Position.x, P.Position.y, P.Position.z}, {P.Normal.x, P.Normal.y, P.Normal.z}};
				}
				for (unsigned A = 0; A < 3; ++A)
					if (!std::isfinite(Axis(Result.Position, A)) || !std::isfinite(Axis(Result.Normal, A)))
						throw Rejected{Failure::InvalidInput};
				return Result;
			}
			Point World(const ExteriorHeightCoverVolume &V, const HeightBoundaryPoint &P) const {
				Point Q{V.Origin.X + P.Position.X, V.Origin.Y + P.Position.Y, V.Origin.Z + P.Position.Z};
				for (auto X : Q)
					if (!std::isfinite(X)) throw Rejected{Failure::InvalidInput};
				return Q;
			}
			void Halos() {
				for (std::size_t N = 0; N < I.Heights.size(); ++N) {
					Tick();
					const auto &P = I.Heights[N];
					if (P.Key == I.Target || P.Key.Level != I.Target.Level) continue;
					const auto Dx = P.Key.X - I.Target.X, Dz = P.Key.Z - I.Target.Z;
					if (std::abs(Dx) > 1 || std::abs(Dz) > 1) continue;
					HeightDependency(N);
					for (int Z = std::max(-1, int(Dz * 32) - 1); Z <= std::min(33, int(Dz * 32) + 33); ++Z)
						for (int X = std::max(-1, int(Dx * 32) - 1); X <= std::min(33, int(Dx * 32) + 33); ++X) {
							Tick();
							if (I.Payload.Nodes[Node(X, Z)] !=
								P.Payload->Nodes[Node(X - int(Dx * 32), Z - int(Dz * 32))])
								throw Rejected{Failure::NeedsVolume};
						}
				}
			}
			std::optional<HeightBoundaryPoint> CanonicalPoint(double X, double Z) {
				if ((X != Origin[0] && X != Origin[0] + Width) || (Z != Origin[2] && Z != Origin[2] + Width)) return {};
				const auto Corner = std::size_t(X == Origin[0] + Width) + 2 * std::size_t(Z == Origin[2] + Width);
				if (CornerRead[Corner]) return CornerPoints[Corner];
				CornerRead[Corner] = true;
				std::optional<HeightBoundaryPoint> Found;
				double Highest = -std::numeric_limits<double>::infinity();
				for (const auto &V : I.Volumes)
					if (V.Key.Level == 0 && X >= V.Origin.X && X <= V.Origin.X + 32 * Spacing && Z >= V.Origin.Z &&
						Z <= V.Origin.Z + 32 * Spacing)
						for (std::size_t N = 0; N < IndexCount(V); ++N) {
							Tick();
							const auto At = V.Surface ? V.Surface->Indices[N] : V.Draw->GetIndex(N);
							const auto P = Vertex(V, At);
							const auto W = World(V, P);
							if (W[0] != X || W[2] != Z || P.Normal.Y <= 0) continue;
							const auto Len = std::hypot(double(P.Normal.X), double(P.Normal.Y), double(P.Normal.Z));
							if (!std::isfinite(Len) || Len < 1e-6 || Len > 2) throw Rejected{Failure::InvalidBoundary};
							HeightBoundaryPoint Local{
								{float(X - Origin[0]), float(W[1] - I.YOrigin), float(Z - Origin[2])}, P.Normal
							};
							if (double(Local.Position.Y) + I.YOrigin != W[1] ||
								double(float(I.YOrigin + Local.Position.Y)) != double(float(V.Origin.Y + P.Position.Y)))
								throw Rejected{Failure::NeedsVolume};
							if (W[1] > Highest) {
								Highest = W[1];
								Found = Local;
							} else if (W[1] == Highest && Found && Found->Normal != P.Normal)
								throw Rejected{Failure::InvalidBoundary};
						}
				CornerPoints[Corner] = Found;
				return Found;
			}
			HeightBoundaryPoint GraphPoint(double X, double Z) {
				const ExteriorHeightCoverPatch *Master = nullptr;
				double Quantum = 0;
				for (std::size_t N = 0; N < I.Heights.size(); ++N) {
					const auto &P = I.Heights[N];
					if (!Contains(P.Key, Spacing, X, Z)) continue;
					Tick();
					HeightDependency(N);
					if (!Master || P.Key.Level > Master->Key.Level ||
						(P.Key.Level == Master->Key.Level && P.Key < Master->Key))
						Master = &P;
				}
				if (!Master) throw Rejected{Failure::NeedsVolume};
				const auto A = Low(Master->Key, Spacing);
				const auto Step = Master->Key.Stride() * Spacing;
				const auto Fx = (X - A[0]) / Step, Fz = (Z - A[2]) / Step;
				const auto Cx = int(std::clamp(std::floor(Fx), 0., 31.)), Cz = int(std::clamp(std::floor(Fz), 0., 31.));
				const auto U = Fx - Cx, V = Fz - Cz;
				std::array<std::array<int, 2>, 3> C;
				std::array<double, 3> Weights;
				if (U <= V) {
					C = {{{Cx, Cz}, {Cx, Cz + 1}, {Cx + 1, Cz + 1}}};
					Weights = {1 - V, V - U, U};
				} else {
					C = {{{Cx, Cz}, {Cx + 1, Cz + 1}, {Cx + 1, Cz}}};
					Weights = {1 - U, V, U - V};
				}
				double H = 0;
				Point N{};
				for (unsigned J = 0; J < 3; ++J) {
					const auto Nx = C[J][0], Nz = C[J][1];
					const auto &P = *Master->Payload;
					H += Weights[J] * P.Nodes[Node(Nx, Nz)].Height;
					const auto Gn = Normal(
						{-(P.Nodes[Node(Nx + 1, Nz)].Height - P.Nodes[Node(Nx - 1, Nz)].Height) / (2 * Step),
						 1,
						 -(P.Nodes[Node(Nx, Nz + 1)].Height - P.Nodes[Node(Nx, Nz - 1)].Height) / (2 * Step)}
					);
					N[0] += Weights[J] * Gn.X;
					N[1] += Weights[J] * Gn.Y;
					N[2] += Weights[J] * Gn.Z;
				}
				for (const auto &P : I.Heights)
					if (Contains(P.Key, Spacing, X, Z)) {
						const auto Magnitude = float(
							std::max({1., std::abs(H), std::abs(H - P.YOrigin), std::abs(P.YOrigin)})
						);
						Quantum = std::max(
							Quantum,
							double(std::nextafter(Magnitude, std::numeric_limits<float>::infinity()) - Magnitude)
						);
					}
				if (!std::isfinite(Quantum) || Quantum <= 0) throw Rejected{Failure::NeedsVolume};
				H = std::round(H / Quantum) * Quantum;
				for (const auto &P : I.Heights)
					if (Contains(P.Key, Spacing, X, Z)) {
						if (double(float(H - P.YOrigin)) + P.YOrigin != H ||
							double(float(float(P.YOrigin) + float(H - P.YOrigin))) != double(float(H)))
							throw Rejected{Failure::NeedsVolume};
					}
				return {{float(X - Origin[0]), float(H - I.YOrigin), float(Z - Origin[2])}, Normal(N)};
			}
			ExteriorHeightCoverMaster HeightField(std::size_t N) {
				HeightDependency(N);
				const auto &P = I.Heights[N];
				const auto A = Low(P.Key, Spacing);
				ExteriorHeightCoverMaster M;
				M.Origin = {A[0], P.YOrigin, A[2]};
				M.SourceIndex = N;
				M.Field.Spacing = P.Key.Stride() * Spacing;
				M.Field.MaterialMode = TerrainMaterialFieldMode::SurfaceLayersV1;
				M.Field.MaterialExtent = {35, 1, 35};
				M.Field.MaterialField.reserve(ExteriorHeightNodeCount);
				for (const auto &V : P.Payload->Nodes) {
					Tick();
					if (!V.Material || !std::isfinite(V.Height)) throw Rejected{Failure::InvalidInput};
					M.Field.MaterialField.push_back(V.Material);
				}
				return M;
			}
			void Boundaries() {
				for (unsigned Side = 0; Side < 4; ++Side) {
					Tick();
					const auto Axis = Side < 2 ? 0u : 2u, Along = Side < 2 ? 2u : 0u;
					const auto Plane = Origin[Axis] + ((Side & 1) ? Width : 0.);
					std::array<HeightBoundaryResource, MaximumVolumes> Resources{};
					std::size_t Count{};
					bool CanonicalTopology = true;
                    bool CanonicalBases=true;
					for (const auto &V : I.Volumes)
						if (V.Key.Level == 0) {
							const auto A = Position(V.Origin);
							const auto W = V.Key.Span() * Spacing;
							if ((A[Axis] + W == Plane || A[Axis] == Plane) && A[Along] < Origin[Along] + Width &&
								A[Along] + W > Origin[Along]) {
								Resources[Count++] = {V.Draw, V.Origin, V.Surface};
								CanonicalTopology &= V.CanonicalTopology;
                                CanonicalBases&=V.CanonicalBaseTopology;
							}
						}
					if (Count) {
                        HeightBoundaryCaptureDiagnostic Diagnostic;
                        auto CaptureOptions=O.Capture;CaptureOptions.Diagnostic=&Diagnostic;
						auto C = CaptureHeightBoundary(
							std::span(Resources).first(Count),
							I.Grid,
							I.Target,
							I.YOrigin,
							Side,
                            CaptureOptions,
							Stop,
							CanonicalTopology ? &I.Definition : nullptr
						);
                        std::size_t AttemptTriangles=Diagnostic.TrianglesRead,AttemptOcclusion=Diagnostic.OcclusionChecks;
						if (!C) {
#if defined(GARGANTUAN_WORK_TRACE)
                            if(Diagnostic.RejectedGraphCaptured&&!CanonicalBases){
                                // Diagnose the exact corresponding canonical
                                // Base graph separately. It never replaces the
                                // rejected selected Final or grants a seam.
                                std::array<HeightBoundaryResource,MaximumVolumes>BaseResources{};
                                std::size_t Bases{};bool Complete=true;
                                for(const auto&V:I.Volumes)if(!V.Key.Level){const auto A=Position(V.Origin);const auto W=V.Key.Span()*Spacing;
                                    if((A[Axis]+W==Plane||A[Axis]==Plane)&&A[Along]<Origin[Along]+Width&&A[Along]+W>Origin[Along]){
                                        trace::Event("SourceExteriorRejectedResource",Bases,unsigned(V.CanonicalTopology)|(unsigned(V.Surface==V.Material)<<1)|(unsigned(bool(V.Draw))<<2),
                                            V.Key.X,V.Key.Y,V.Key.Z,V.Material?V.Material->Indices.size():0);
                                        if(!V.Material||V.Material->Indices.empty())Complete=false;
                                        BaseResources[Bases++]={nullptr,V.Origin,V.Material};
                                    }}
                                if(Complete&&Bases==Count){auto BaseOptions=O.Capture;HeightBoundaryCaptureDiagnostic BaseDiagnostic{.SuppressRejectSite=true};BaseOptions.Diagnostic=&BaseDiagnostic;
                                    const auto Base=CaptureHeightBoundary(std::span(BaseResources).first(Bases),I.Grid,I.Target,I.YOrigin,Side,BaseOptions,Stop,&I.Definition);
                                    trace::Event("SourceExteriorRejectedBase",bool(Base),Base?Base->Points.size():std::uint64_t(Base.error()),I.Target.X,Side,I.Target.Z,Bases);
                                    if(Base)for(std::size_t N=0;N<Base->Points.size();++N){const auto&P=Base->Points[N];
                                        trace::Event("HeightBoundaryBasePoint",N,0,std::bit_cast<std::uint32_t>(P.Position.X),std::bit_cast<std::uint32_t>(P.Position.Y),std::bit_cast<std::uint32_t>(P.Position.Z));
                                        trace::Event("HeightBoundaryBaseNormal",N,0,std::bit_cast<std::uint32_t>(P.Normal.X),std::bit_cast<std::uint32_t>(P.Normal.Y),std::bit_cast<std::uint32_t>(P.Normal.Z));}
                                }else trace::Event("SourceExteriorRejectedBase",0,UINT64_MAX,I.Target.X,Side,I.Target.Z,Bases);
                            }
#endif
                            if(!CanonicalTopology&&CanonicalBases&&C.error()==HeightBoundaryCaptureFailure::NeedsVolume){
                                std::array<HeightBoundaryResource,MaximumVolumes>BaseResources{};std::size_t Bases{};
                                trace::Event("SourceExteriorCanonicalBaseSet",Count,Side,I.Target.X,I.Target.Level,I.Target.Z,0);
                                for(const auto&V:I.Volumes)if(!V.Key.Level){const auto A=Position(V.Origin);const auto W=V.Key.Span()*Spacing;
                                    if((A[Axis]+W==Plane||A[Axis]==Plane)&&A[Along]<Origin[Along]+Width&&A[Along]+W>Origin[Along]){
                                        trace::Event("SourceExteriorCanonicalBaseResource",Bases,V.Key.Level,V.Key.X,V.Key.Y,V.Key.Z,
                                            unsigned(V.CanonicalTopology)|(unsigned(V.CanonicalBaseTopology)<<1)|
                                            (std::uint64_t(V.Material?V.Material->Indices.size():0)<<8));
                                        BaseResources[Bases++]=V.CanonicalTopology?HeightBoundaryResource{V.Draw,V.Origin,V.Surface}:HeightBoundaryResource{nullptr,V.Origin,V.Material};}
                                }
                                const auto Allowance=[&](std::span<const HeightBoundaryResource>Inputs,HeightBoundaryCaptureDiagnostic&Progress,std::size_t LiveBytes)
                                    ->std::optional<HeightBoundaryCaptureOptions>{
                                    if(AttemptTriangles>O.Capture.MaximumTriangles||AttemptOcclusion>=O.Capture.MaximumOcclusionChecks||
                                        Result.Checks>O.MaximumChecks||AttemptTriangles+AttemptOcclusion>O.MaximumChecks-Result.Checks||LiveBytes>=O.Capture.MaximumWorkBytes)return {};
                                    const auto Remaining=O.MaximumChecks-Result.Checks-AttemptTriangles-AttemptOcclusion;
                                    std::size_t Triangles{};for(const auto&R:Inputs){const auto Indices=R.Mesh?R.Mesh->GetIndexCount():(R.Surface?R.Surface->Indices.size():0);
                                        if(!Indices||Indices%3||Indices/3>O.Capture.MaximumTriangles-AttemptTriangles-Triangles)return {};Triangles+=Indices/3;}
                                    if(!Triangles||Triangles>=Remaining)return {};
                                    auto Options=O.Capture;Options.MaximumTriangles=Triangles;
                                    Options.MaximumOcclusionChecks=std::min(O.Capture.MaximumOcclusionChecks-AttemptOcclusion,Remaining-Triangles);
                                    Options.MaximumWorkBytes-=LiveBytes;Options.Diagnostic=&Progress;return Options;
                                };
                                HeightBoundaryCaptureDiagnostic BaseProgress;
                                std::optional<SurfacePoint>IncompleteLowerEndpoint;
                                if(Bases==Count)if(const auto BaseOptions=Allowance(std::span(BaseResources).first(Bases),BaseProgress,0)){
                                    // Bracket the ORIGINAL canonical Base attempt. Its first
                                    // rejecting guard is evidence only; resource accounting,
                                    // returned error and the exact subsequent proof are unchanged.
                                    trace::Event("SourceExteriorCanonicalBaseProbe",Bases,Side,I.Target.X,I.Target.Level,I.Target.Z,0);
                                    auto SupportOptions=*BaseOptions;if(O.BoundaryRefinement)SupportOptions.IncompleteLowerEndpoint=&IncompleteLowerEndpoint;
                                    const auto Base=CaptureHeightBoundary(std::span(BaseResources).first(Bases),I.Grid,I.Target,I.YOrigin,Side,SupportOptions,Stop,&I.Definition);
                                    AttemptTriangles+=BaseProgress.TrianglesRead;AttemptOcclusion+=BaseProgress.OcclusionChecks;
                                    trace::Event("SourceExteriorDerivedBase",bool(Base),Base?Base->Points.size():std::uint64_t(Base.error()),I.Target.X,Side,I.Target.Z,Bases);
                                    if(Base){
                                        const auto LiveBytes=sizeof(CapturedHeightBoundary)+Base->Points.capacity()*sizeof(HeightBoundaryPoint);
                                        HeightBoundaryCaptureDiagnostic FinalProgress{.SuppressRejectSite=true};
                                        if(const auto FinalOptions=Allowance(std::span(Resources).first(Count),FinalProgress,LiveBytes)){
                                            auto Derived=CaptureHeightBoundary(std::span(Resources).first(Count),I.Grid,I.Target,I.YOrigin,Side,*FinalOptions,Stop,&I.Definition,Base->Points);
                                            AttemptTriangles+=FinalProgress.TrianglesRead;AttemptOcclusion+=FinalProgress.OcclusionChecks;
                                            trace::Event("SourceExteriorDerivedTopProof",bool(Derived),Derived?Derived->OccludedEdges:std::uint64_t(Derived.error()),I.Target.X,Side,I.Target.Z,LiveBytes);
                                            // A failed optional proof is the current result.
                                            // In particular, resource unavailability cannot
                                            // preserve the original strict NeedsVolume as
                                            // though derived incompatibility was proved.
                                            C=std::move(Derived);
                                        }else{C=std::unexpected(HeightBoundaryCaptureFailure::WorkLimit);
                                            trace::Event("SourceExteriorDerivedTopBudgetWait",2,AttemptTriangles,I.Target.X,Side,I.Target.Z,LiveBytes);}
                                    }
                                    else{
                                        if(Base.error()==HeightBoundaryCaptureFailure::NeedsVolume&&IncompleteLowerEndpoint){
                                            if(AttemptTriangles+AttemptOcclusion>O.MaximumChecks-Result.Checks)throw Rejected{Failure::WorkLimit};
                                            Result.Checks+=AttemptTriangles+AttemptOcclusion;
                                            RequestBoundarySupport(*IncompleteLowerEndpoint,Side);
                                        }
                                        C=std::unexpected(Base.error());
                                    }
                                }else{C=std::unexpected(HeightBoundaryCaptureFailure::WorkLimit);
                                    trace::Event("SourceExteriorDerivedTopBudgetWait",1,AttemptTriangles,I.Target.X,Side,I.Target.Z,0);}
                            }
                            if(!C){
							trace::Event("SourceExteriorBoundaryReject", std::uint64_t(C.error()), Side, I.Target.X, 0, I.Target.Z,
								(std::uint64_t(I.Target.Level) << 8) | unsigned(CanonicalTopology));
							throw Rejected{Convert(C.error())};
                            }
						}
                        Result.Checks += AttemptTriangles + AttemptOcclusion;
						if (Result.Checks > O.MaximumChecks) throw Rejected{Failure::WorkLimit};
						Result.Boundaries[Side] = std::move(C->Points);
						Result.Kinds[Side] = HeightBoundaryKind::CanonicalVolume;
						++Result.CanonicalSides;
						for (const auto &P : Result.Boundaries[Side]) {
							MinimumTop = std::min(MinimumTop, I.YOrigin + P.Position.Y);
							MaximumTop = std::max(MaximumTop, I.YOrigin + P.Position.Y);
						}
						continue;
					}
					auto Level = I.Target.Level;
					bool Neighbor = false;
					std::optional<std::size_t> SameLevel;
					for (std::size_t N = 0; N < I.Heights.size(); ++N) {
						const auto &P = I.Heights[N];
						if (P.Key == I.Target) continue;
						Tick();
						const auto A = Low(P.Key, Spacing);
						const auto W = P.Key.Span() * Spacing;
						if ((A[Axis] + W == Plane || A[Axis] == Plane) && A[Along] < Origin[Along] + Width &&
							A[Along] + W > Origin[Along]) {
							if (std::abs(int(P.Key.Level) - int(I.Target.Level)) > 1)
								throw Rejected{Failure::NeedsVolume};
							Neighbor = true;
							Level = std::min(Level, P.Key.Level);
							if (P.Key.Level == I.Target.Level && A[Along] < Origin[Along] + Width &&
								A[Along] + W > Origin[Along])
								SameLevel = N;
						}
					}
					if (!Neighbor) continue;
					if (SameLevel) Result.BoundaryMaterials[Side] = HeightField(*SameLevel);
					auto &Points = Result.Boundaries[Side];
					const auto Step = Spacing * (1LL << Level);
					const auto Segments = std::size_t(std::llround(Width / Step));
					if (Segments + 1 > O.Capture.MaximumPoints) throw Rejected{Failure::WorkLimit};
					Points.reserve(Segments + 1);
					for (std::size_t T = 0; T <= Segments; ++T) {
						Tick();
						Point P = Origin;
						P[Axis] = Plane;
						P[Along] += T * Step;
						const auto Canonical = CanonicalPoint(P[0], P[2]);
						Points.push_back(Canonical ? *Canonical : GraphPoint(P[0], P[2]));
					}
					Result.Kinds[Side] = HeightBoundaryKind::HeightNeighbor;
					++Result.HeightSides;
				}
				// An isolated diagonal contact can have no axial height neighbor.
				// Constrain one incident graph edge so its ACTUAL output corner is
				// the same proposed anchor, without inventing a canonical full face.
				for (unsigned Corner = 0; Corner < 4; ++Corner) {
					const auto Xside = Corner & 1u, Zside = 2u + ((Corner >> 1) & 1u);
					if (Result.Kinds[Xside] != HeightBoundaryKind::None ||
						Result.Kinds[Zside] != HeightBoundaryKind::None)
						continue;
					const auto X = Origin[0] + ((Corner & 1) ? Width : 0.), Z = Origin[2] + ((Corner & 2) ? Width : 0.);
					auto Level = I.Target.Level;
					bool Contact = CanonicalPoint(X, Z).has_value();
					for (const auto &P : I.Heights)
						if (P.Key != I.Target && Contains(P.Key, Spacing, X, Z)) {
							Tick();
							if (std::abs(int(P.Key.Level) - int(I.Target.Level)) > 1)
								throw Rejected{Failure::NeedsVolume};
							Contact = true;
							Level = std::min(Level, P.Key.Level);
						}
					if (!Contact) continue;
					const auto Step = Spacing * (1LL << Level);
					const auto Segments = std::size_t(std::llround(Width / Step));
					if (Segments + 1 > O.Capture.MaximumPoints) throw Rejected{Failure::WorkLimit};
					auto &Points = Result.Boundaries[Xside];
					Points.reserve(Segments + 1);
					for (std::size_t N = 0; N <= Segments; ++N) {
						Tick();
						const auto Pz = Origin[2] + N * Step;
						const auto C = CanonicalPoint(X, Pz);
						Points.push_back(C ? *C : GraphPoint(X, Pz));
					}
					Result.Kinds[Xside] = HeightBoundaryKind::HeightNeighbor;
					++Result.HeightSides;
				}
				// A canonical corner is authoritative for every incident
				// proposed height edge, including the diagonal tile.
				for (unsigned Side = 0; Side < 4; ++Side)
					if (!Result.Boundaries[Side].empty())
						for (auto At : {std::size_t(0), Result.Boundaries[Side].size() - 1}) {
							const auto &P = Result.Boundaries[Side][At];
							const auto C = CanonicalPoint(Origin[0] + P.Position.X, Origin[2] + P.Position.Z);
							if (C && (C->Position != P.Position || C->Normal != P.Normal))
								throw Rejected{Failure::InvalidBoundary};
						}
				for (const auto &B : Result.Boundaries)
					for (const auto &P : B) {
						MinimumTop = std::min(MinimumTop, I.YOrigin + P.Position.Y);
						MaximumTop = std::max(MaximumTop, I.YOrigin + P.Position.Y);
					}
			}
			void Lower() {
				if (std::ranges::none_of(I.Volumes, [](const auto &V) { return V.Key.Level != 0; })) return;
				double Top = std::numeric_limits<double>::infinity(), GpuTop = Top;
				const auto Observe = [&](float Y) {
					Tick();
					Top = std::min(Top, I.YOrigin + double(Y));
					GpuTop = std::min(GpuTop, double(float(float(I.YOrigin) + Y)));
				};
				// ALL possible output vertex controls: HeightSurface creates the
				// 33x33 grid, then substitutes/adds only actual proposed/canonical
				// boundary points. Triangle interiors are convex combinations.
				// Include unused grid controls conservatively; a diagonal-only
				// target need not invent a canonical full SIDE for this independent
				// below-output geometry witness. This classifies no canonical air
				// or omitted canonical component.
				for (int Z = 0; Z <= 32; ++Z)
					for (int X = 0; X <= 32; ++X)
						Observe(float(I.Payload.Nodes[Node(X, Z)].Height - I.YOrigin));
				for (const auto &Boundary : Result.Boundaries)
					for (const auto &P : Boundary)
						Observe(P.Position.Y);
				for (const auto &V : I.Volumes)
					if (V.Key.Level) {
						Tick();
						if (!IndexCount(V) || IndexCount(V) % 3) throw Rejected{Failure::NeedsVolume};
						double Highest = -std::numeric_limits<double>::infinity(), GpuHighest = Highest;
						for (std::size_t At = 0; At < IndexCount(V); ++At) {
							Tick();
							const auto N = V.Surface ? V.Surface->Indices[At] : V.Draw->GetIndex(At);
							const auto P = Vertex(V, N);
							const auto W = World(V, P);
							Highest = std::max(Highest, W[1]);
							GpuHighest = std::max(GpuHighest, double(float(float(V.Origin.Y) + P.Position.Y)));
						}
						const auto Margin = 16 * std::numeric_limits<float>::epsilon() *
											(1 + std::abs(Top) + std::abs(Highest) + std::abs(I.YOrigin) +
											 std::abs(V.Origin.Y));
						if (!(Top - Highest > Margin && GpuTop - GpuHighest > Margin))
							throw Rejected{Failure::NeedsVolume};
						++Result.LowerResources;
					}
			}
			TerrainMaterialFieldView Chart(const ExteriorHeightCoverMaster &M) const {
				return {
					M.Field.MaterialMode, M.Field.MaterialExtent, {M.Origin.X, M.Origin.Y, M.Origin.Z}, M.Field.Spacing
				};
			}
			void AddMaster(ExteriorHeightCoverMaster M) {
				if (Result.Masters.size() == MaximumTerrainMaterialTransitionViews) throw Rejected{Failure::NeedsVolume};
				Result.Masters.push_back(std::move(M));
			}
			void ReserveMasterSlot() {
				if (Result.Masters.size() == MaximumTerrainMaterialTransitionViews) throw Rejected{Failure::NeedsVolume};
			}
			SurfacePoint CorePoint(int X,int Z) const {
				const auto Step=I.Target.Stride()*Spacing;
				return {float(X*Step),float(I.Payload.Nodes[Node(X,Z)].Height-I.YOrigin),float(Z*Step)};
			}
			SurfacePoint OuterPoint(unsigned Side,std::size_t N) const {
				if(!Result.Boundaries[Side].empty())return Result.Boundaries[Side][N].Position;
				const auto X=Side<2?((Side&1)?32:0):int(N),Z=Side<2?int(N):((Side&1)?32:0);
				auto P=CorePoint(X,Z);
				// None knots share the builder's grid indices: an incident
				// constrained side can replace their common corner after creation.
				if((X==0||X==32)&&(Z==0||Z==32))for(const auto&B:Result.Boundaries)if(!B.empty())
					for(auto At:{std::size_t(0),B.size()-1})if(B[At].Position.X==P.X&&B[At].Position.Z==P.Z)P=B[At].Position;
				return P;
			}
			bool TriangleRegion(std::array<Point,3> Triangle,Point A,Point B,double Pad,bool Layer){
				Tick();
				for(unsigned Axis=0;Axis<3;++Axis){if(Layer&&Axis==1)continue;
					const auto L=std::min({Triangle[0][Axis],Triangle[1][Axis],Triangle[2][Axis]}),
						H=std::max({Triangle[0][Axis],Triangle[1][Axis],Triangle[2][Axis]});
					if(A[Axis]-Pad>H||B[Axis]+Pad<L)return false;
				}
				std::array<Point,12>Polygon{},Next{};std::copy(Triangle.begin(),Triangle.end(),Polygon.begin());std::size_t Count=3;
				for(unsigned Plane=0;Plane<6&&Count;++Plane){const auto Axis=Plane/2;if(Layer&&Axis==1)continue;
					const auto Distance=[&](const Point&P){return Plane&1?B[Axis]+Pad-P[Axis]:P[Axis]-(A[Axis]-Pad);};
					std::size_t Used{};const auto Append=[&](Point P){if(Used==Next.size())throw Rejected{Failure::WorkLimit};Next[Used++]=P;};
					auto Previous=Polygon[Count-1];auto PreviousD=Distance(Previous);
					for(std::size_t N=0;N<Count;++N){Tick();const auto P=Polygon[N];const auto D=Distance(P);
						if((D>=0)!=(PreviousD>=0)){const auto T=PreviousD/(PreviousD-D);Point Q;
							for(unsigned C=0;C<3;++C)Q[C]=Previous[C]+T*(P[C]-Previous[C]);Append(Q);}
						if(D>=0)Append(P);Previous=P;PreviousD=D;
					}Polygon.swap(Next);Count=Used;
				}
				return Count!=0;
			}
			bool GeometryRegion(Point A,Point B,double Pad,bool Layer){
				std::array<std::size_t,4>Counts;
				for(unsigned Side=0;Side<4;++Side)Counts[Side]=Result.Boundaries[Side].empty()?33:Result.Boundaries[Side].size();
				const auto Step=I.Target.Stride()*Spacing;bool Affects=false;
				VisitHeightSurfaceTopology(Step,Counts,[&](int X,int Z){return CorePoint(X,Z);},
					[&](unsigned Side,std::size_t N){return OuterPoint(Side,N);},
					[&](unsigned Side,std::size_t N){return Result.Boundaries[Side].empty()?N*Step:Axis(Result.Boundaries[Side][N].Position,Side<2?2:0);},
					[&](int,int,SurfacePoint P,SurfacePoint Q,SurfacePoint R,int){
						std::array<Point,3>Native,Gpu;const std::array Local{P,Q,R};
						for(unsigned N=0;N<3;++N)for(unsigned C=0;C<3;++C){const auto O=C==1?I.YOrigin:Origin[C];
							Native[N][C]=O+Axis(Local[N],C);Gpu[N][C]=double(float(float(O)+float(Axis(Local[N],C))));}
						Affects=TriangleRegion(Native,A,B,Pad,Layer)||TriangleRegion(Gpu,A,B,Pad,Layer);return !Affects;
					},[&]{Tick();});
				if(!Affects)trace::Event("SourceExteriorMasterPruned",0,Layer,I.Target.X,0,I.Target.Z,I.Target.Level);
				return Affects;
			}
			void Masters() {
				const auto Intersects = [&](Point A, Point B, double Pad, bool Layer) {
					const auto Magnitude = 2 * (1 + std::abs(I.YOrigin) + Width) +
										   std::max(std::abs(MinimumTop), std::abs(MaximumTop));
					const auto M = std::max({std::abs(Origin[0]), std::abs(Origin[2]), Magnitude});
					const auto Relative = std::max(
						{std::abs(A[0] - Origin[0]), std::abs(A[1] - I.YOrigin), std::abs(A[2] - Origin[2])}
					);
					Pad += 64 * std::numeric_limits<float>::epsilon() * (M + Magnitude + Relative + 4 * Pad);
					for (unsigned D = 0; D < 3; ++D) {
						if (Layer && D == 1) continue;
						const auto L = D == 1 ? MinimumTop : Origin[D], H = D == 1 ? MaximumTop : Origin[D] + Width;
						if (A[D] - Pad >= H || B[D] + Pad <= L) return false;
					}
					return GeometryRegion(A,B,Pad,Layer);
				};
				bool Finer = false;
				for (const auto &P : I.Heights)
					if (P.Key.Level < I.Target.Level) {
						const auto A = Low(P.Key, Spacing);
						const auto W = P.Key.Span() * Spacing;
						Finer |= Intersects(A, {A[0] + W, 0, A[2] + W}, .25 * P.Key.Stride() * Spacing, true);
					}
				if (Finer)
					for (std::size_t N = 0; N < I.Heights.size(); ++N)
						if (I.Heights[N].Key == I.Target) {
							ReserveMasterSlot();
							AddMaster(HeightField(N));
							break;
						}
				for (std::size_t N = 0; N < I.Heights.size(); ++N) {
					Tick();
					const auto &P = I.Heights[N];
					if (P.Key.Level <= I.Target.Level) continue;
					const auto A = Low(P.Key, Spacing);
					const auto W = P.Key.Span() * Spacing, Step = P.Key.Stride() * Spacing;
					if (!Intersects(A, {A[0] + W, 0, A[2] + W}, .25 * Step, true)) continue;
					ReserveMasterSlot();
					AddMaster(HeightField(N));
				}
				for (std::size_t N = 0; N < I.Volumes.size(); ++N) {
					Tick();
					const auto &V = I.Volumes[N];
					if (V.Key.Level) continue;
					const auto &F = *V.Material;
					if (F.MaterialMode != TerrainMaterialFieldMode::VolumeV1 || !std::isfinite(F.Spacing) ||
						F.MaterialExtent != std::array<std::uint32_t, 3>{35, 35, 35})
						throw Rejected{Failure::MaterialMismatch};
					const auto A = Position(V.Origin);
					const Point B{A[0] + 32 * F.Spacing, A[1] + 32 * F.Spacing, A[2] + 32 * F.Spacing};
					if (!Intersects(A, B, .25 * F.Spacing, false)) continue;
					if (!V.BindingsCompatible || F.MaterialMode != TerrainMaterialFieldMode::VolumeV1 ||
						F.Spacing != Spacing || F.MaterialExtent != std::array<std::uint32_t, 3>{35, 35, 35} ||
						GetSurfaceMaterialFieldSize(F) != MaximumFieldSamples ||
						(F.SharedMaterialField && (!F.SharedMaterialField->IsValid() || !F.MaterialField.empty())))
						throw Rejected{Failure::MaterialMismatch};
					bool Duplicate = false;
					for (const auto &M : Result.Masters)
						if (M.Volume && M.Origin.X == V.Origin.X && M.Origin.Y == V.Origin.Y &&
							M.Origin.Z == V.Origin.Z) {
							for (std::size_t K = 0; K < MaximumFieldSamples; ++K) {
								Tick();
								if (GetSurfaceMaterial(M.Field, K) != GetSurfaceMaterial(F, K))
									throw Rejected{Failure::MaterialMismatch};
							}
							Duplicate = true;
						}
					if (Duplicate) continue;
					ReserveMasterSlot();
					ExteriorHeightCoverMaster M;
					M.Origin = V.Origin;
					M.SourceIndex = N;
					M.Volume = true;
					M.Field.Spacing = F.Spacing;
					M.Field.MaterialExtent = F.MaterialExtent;
					M.Field.MaterialMode = F.MaterialMode;
					M.Field.SharedMaterialField = F.SharedMaterialField;
					if (!M.Field.SharedMaterialField) M.Field.MaterialField = F.MaterialField;
					AddMaster(std::move(M));
				}
				// Only a genuinely strict path needs this self-field fallback.
				// Fine->coarse edges already have their common coarse finite master;
				// adding another self region there spends a slot without changing
				// the effective shared material baseline.
				if (Result.Masters.empty())
					for (unsigned Side = 0; Side < 4; ++Side)
						if (Result.Kinds[Side] == HeightBoundaryKind::HeightNeighbor &&
							!Result.BoundaryMaterials[Side]) {
							for (std::size_t N = 0; N < I.Heights.size(); ++N)
								if (I.Heights[N].Key == I.Target) {
									ReserveMasterSlot();
									AddMaster(HeightField(N));
									break;
								}
							break;
						}
				std::ranges::sort(Result.Masters, [&](const auto &A, const auto &B) {
					return TerrainMaterialViewBefore(Chart(A), Chart(B));
				});
				// Every actual canonical segment must be completely inside a
				// canonical master core (weight1), in native AND GPU coordinates.
				// A merely positive transition influence cannot match Volume27.
				for (unsigned Side = 0; Side < 4; ++Side)
					if (Result.Kinds[Side] == HeightBoundaryKind::CanonicalVolume) {
						const auto &Points = Result.Boundaries[Side];
						for (std::size_t N = 1; N < Points.size(); ++N) {
							bool Covered = false;
							for (const auto &M : Result.Masters)
								if (M.Volume) {
									Tick();
									const auto A = Position(M.Origin);
									bool Inside = true;
									for (auto At : {N - 1, N})
										for (unsigned D = 0; D < 3; ++D) {
											const auto World = Origin[D] + Axis(Points[At].Position, D),
													   Gpu = double(
														   float(float(Origin[D]) + float(Axis(Points[At].Position, D)))
													   );
											const auto End = A[D] + 32 * M.Field.Spacing;
											Inside &= World >= A[D] && World <= End && Gpu >= double(float(A[D])) &&
													  Gpu <= double(float(End));
										}
									Covered |= Inside;
								}
							if (!Covered) throw Rejected{Failure::MaterialMismatch};
						}
					}
			}
		};
	}
	std::expected<ExteriorHeightCoverPlan, ExteriorHeightCoverFailure> PlanExteriorHeightCover(
		const ExteriorHeightCoverInput &I, const ExteriorHeightCoverOptions &O, std::stop_token Stop
	) try {
		if(O.MissingHeightRead)O.MissingHeightRead->reset();
        if(O.BoundaryRefinement)O.BoundaryRefinement->reset();
		Planner P{I, O, Stop};
		P.Validate();
		P.Halos();
		P.Boundaries();
		P.Lower();
		P.Masters();
		return std::move(P.Result);
	} catch (const Rejected &E) {
#if defined(GARGANTUAN_WORK_TRACE)
		trace::Event("SourceExteriorPlanReject", E.Site, std::uint64_t(E.Why), I.Target.X, 0, I.Target.Z, I.Target.Level);
#endif
		return std::unexpected(E.Why);
	} catch (const std::bad_alloc &) {
		return std::unexpected(Failure::AllocationFailure);
	}

	std::expected<HeightSurface, ExteriorHeightCoverFailure> BuildExteriorHeightCover(
		const ExteriorHeightCoverInput &I,
		const ExteriorHeightCoverPlan &P,
		const ExteriorHeightCoverOptions &O,
		bool CohortCompatible,
		std::stop_token Stop
	) {
		if(I.MetadataOnlyHeights||I.RegionalHeightReads)return std::unexpected(Failure::Unavailable);
		return BuildExteriorHeightCover(ExteriorHeightBuildInput{I.Grid,I.Target,I.YOrigin,I.Payload,I.CanonicalBinding},
			P,O,CohortCompatible,Stop);
	}
	std::expected<HeightSurface, ExteriorHeightCoverFailure> BuildExteriorHeightCover(
		const ExteriorHeightBuildInput &I,
		const ExteriorHeightCoverPlan &P,
		const ExteriorHeightCoverOptions &O,
		bool CohortCompatible,
		std::stop_token Stop
	) try {
		if (!I.Grid.IsValid() || !I.Target.IsValid() || !I.CanonicalBinding.IsValid() ||
			!std::isfinite(I.YOrigin) || std::abs(I.YOrigin)>4194304 || double(float(I.YOrigin))!=I.YOrigin)
			return std::unexpected(Failure::InvalidInput);
		if (P.Masters.size() > MaximumTerrainMaterialTransitionViews || (!P.Masters.empty() && !CohortCompatible))
			return std::unexpected(Failure::NeedsVolume);
		if (P.WorkBytes > O.MaximumWorkBytes || GetHeightSurfaceWorkBytes(O.Surface) > O.MaximumWorkBytes - P.WorkBytes)
			return std::unexpected(Failure::WorkLimit);
		std::array<HeightBoundary, 4> Boundaries;
		std::array<HeightMaterialSource, 4> BoundaryFields{};
		for (unsigned S = 0; S < 4; ++S) {
			Boundaries[S] = {P.Kinds[S], P.Boundaries[S], {}};
			if (P.BoundaryMaterials[S]) {
				const auto &M = *P.BoundaryMaterials[S];
				BoundaryFields[S] = {
					&M.Field,
					{M.Origin.X - I.Target.X * I.Target.Span() * I.Grid.GetSpacing(),
					 M.Origin.Y - I.YOrigin,
					 M.Origin.Z - I.Target.Z * I.Target.Span() * I.Grid.GetSpacing()},
					true,
					I.CanonicalBinding
				};
				Boundaries[S].Materials = std::span(BoundaryFields).subspan(S, 1);
			}
		}
		std::array<HeightMaterialSource, MaximumTerrainMaterialTransitionViews> Masters{};
		for (std::size_t N = 0; N < P.Masters.size(); ++N) {
			const auto &M = P.Masters[N];
			Masters[N] = {
				&M.Field,
				{M.Origin.X - I.Target.X * I.Target.Span() * I.Grid.GetSpacing(),
				 M.Origin.Y - I.YOrigin,
				 M.Origin.Z - I.Target.Z * I.Target.Span() * I.Grid.GetSpacing()},
				true,
				I.CanonicalBinding
			};
		}
		HeightSurfaceInput Input{I.Payload, I.Grid, I.Target, I.YOrigin, Boundaries, {}};
		if (!P.Masters.empty())
			Input.Transition = HeightTransitionWitness{std::span(Masters).first(P.Masters.size()), CohortCompatible};
		auto Built = BuildHeightSurface(Input, O.Surface, Stop);
		if (!Built) return std::unexpected(Convert(Built.error()));
		return std::move(*Built);
	} catch (const std::bad_alloc &) {
		return std::unexpected(Failure::AllocationFailure);
	}
	std::expected<bool, ExteriorHeightCoverFailure> AreExteriorHeightCoverPlansCompatible(
		const ExteriorHeightCoverInput &A,
		const ExteriorHeightCoverPlan &Pa,
		const ExteriorHeightCoverInput &B,
		const ExteriorHeightCoverPlan &Pb,
		std::size_t MaximumChecks,
		std::stop_token Stop
	) try {
		std::size_t Checks{};
		const auto Tick = [&] {
			if (Stop.stop_requested()) throw Rejected{Failure::Canceled};
			if (Checks == MaximumChecks) throw Rejected{Failure::WorkLimit};
			++Checks;
		};
		const auto RejectPair = [&](unsigned Stage) {
			trace::Event("SourceExteriorPairRejected", Stage, 0, A.Target.X, A.Target.Level, A.Target.Z);
			return false;
		};
		if (!MaximumChecks || MaximumChecks > 16 * 1048576 || A.Grid != B.Grid || A.Definition != B.Definition ||
			!A.CanonicalBinding.IsValid() || A.CanonicalBinding != B.CanonicalBinding || !A.Target.IsValid() ||
			!B.Target.IsValid() || Pa.Masters.size() > MaximumTerrainMaterialTransitionViews || Pb.Masters.size() > MaximumTerrainMaterialTransitionViews)
			return RejectPair(1);
		const auto Spacing = A.Grid.GetSpacing();
		const auto La = Low(A.Target, Spacing), Lb = Low(B.Target, Spacing);
		const auto Wa = A.Target.Span() * Spacing, Wb = B.Target.Span() * Spacing;
		Point Lo{std::max(La[0], Lb[0]), std::numeric_limits<double>::infinity(), std::max(La[2], Lb[2])};
		Point Hi{
			std::min(La[0] + Wa, Lb[0] + Wb), -std::numeric_limits<double>::infinity(), std::min(La[2] + Wa, Lb[2] + Wb)
		};
		if (Lo[0] > Hi[0] || Lo[2] > Hi[2] || (Lo[0] < Hi[0] && Lo[2] < Hi[2]) ||
			std::abs(int(A.Target.Level) - int(B.Target.Level)) > 1)
			return RejectPair(2);
		const auto WorldPointOf = [&](const ExteriorHeightCoverInput &I, const HeightBoundaryPoint &P) {
			return Point{
				I.Target.X * I.Target.Span() * Spacing + P.Position.X,
				I.YOrigin + P.Position.Y,
				I.Target.Z * I.Target.Span() * Spacing + P.Position.Z
			};
		};
		const auto GpuPointOf = [&](const ExteriorHeightCoverInput &I, const HeightBoundaryPoint &P) {
			return Point{
				double(float(float(I.Target.X * I.Target.Span() * Spacing) + P.Position.X)),
				double(float(float(I.YOrigin) + P.Position.Y)),
				double(float(float(I.Target.Z * I.Target.Span() * Spacing) + P.Position.Z))
			};
		};
		std::optional<HeightBoundaryPoint> SharedCorner;
		if (Lo[0] == Hi[0] && Lo[2] == Hi[2]) {
			std::optional<HeightBoundaryPoint> Qa, Qb;
			const auto Find = [&](const auto &I, const auto &P, std::optional<HeightBoundaryPoint> &Found) {
				for (const auto &Side : P.Boundaries)
					for (const auto &V : Side) {
						Tick();
						const auto W = WorldPointOf(I, V);
						if (W[0] != Lo[0] || W[2] != Lo[2]) continue;
						if (Found && (Found->Position != V.Position || Found->Normal != V.Normal)) return false;
						Found = V;
					}
				return Found.has_value();
			};
			if (!Find(A, Pa, Qa) || !Find(B, Pb, Qb) || WorldPointOf(A, *Qa) != WorldPointOf(B, *Qb) ||
				GpuPointOf(A, *Qa) != GpuPointOf(B, *Qb) || Qa->Normal != Qb->Normal)
				return RejectPair(3);
			Lo[1] = Hi[1] = WorldPointOf(A, *Qa)[1];
			SharedCorner=*Qa;
		} else {
			const auto Axis = Lo[0] == Hi[0] ? 0u : 2u, Along = Axis == 0 ? 2u : 0u;
			const auto Sa = (Axis == 0 ? 0u : 2u) + (Lo[Axis] == La[Axis] + Wa),
					   Sb = (Axis == 0 ? 0u : 2u) + (Lo[Axis] == Lb[Axis] + Wb);
			if (Pa.Kinds[Sa] != HeightBoundaryKind::HeightNeighbor ||
				Pb.Kinds[Sb] != HeightBoundaryKind::HeightNeighbor)
				return RejectPair(4);
			std::size_t Ib{}, Count{};
			for (const auto &Va : Pa.Boundaries[Sa]) {
				Tick();
				const auto W = WorldPointOf(A, Va);
				if (W[Along] < Lo[Along] || W[Along] > Hi[Along]) continue;
				while (Ib < Pb.Boundaries[Sb].size() && WorldPointOf(B, Pb.Boundaries[Sb][Ib])[Along] < Lo[Along]) {
					Tick();
					++Ib;
				}
				if (Ib == Pb.Boundaries[Sb].size()) return RejectPair(5);
				const auto &Vb = Pb.Boundaries[Sb][Ib++];
				if (W != WorldPointOf(B, Vb) || GpuPointOf(A, Va) != GpuPointOf(B, Vb) || Va.Normal != Vb.Normal)
					return RejectPair(6);
				if (!Count && W[Along] != Lo[Along]) return RejectPair(7);
				++Count;
				Lo[1] = std::min(Lo[1], W[1]);
				Hi[1] = std::max(Hi[1], W[1]);
			}
			if (Count < 2 || Ib == 0 || WorldPointOf(B, Pb.Boundaries[Sb][Ib - 1])[Along] != Hi[Along]) return RejectPair(8);
			if (Ib < Pb.Boundaries[Sb].size() && WorldPointOf(B, Pb.Boundaries[Sb][Ib])[Along] <= Hi[Along])
				return RejectPair(9);
		}
		struct View {
			TerrainMaterialFieldView Chart;
			const SurfaceMesh *Field{};
			const ExteriorHeightPayload *Payload{};
		};
		const auto Base = [&](const auto &I) {
			const auto L = Low(I.Target, Spacing);
			return View{
				{TerrainMaterialFieldMode::SurfaceLayersV1,
				 {35, 1, 35},
				 {L[0], I.YOrigin, L[2]},
				 I.Target.Stride() * Spacing},
				nullptr,
				&I.Payload
			};
		};
		const auto Master = [](const ExteriorHeightCoverMaster &M) {
			return View{
				{M.Field.MaterialMode, M.Field.MaterialExtent, {M.Origin.X, M.Origin.Y, M.Origin.Z}, M.Field.Spacing},
				&M.Field,
				nullptr
			};
		};
		const auto Read = [&](const View &V, std::size_t N) {
			Tick();
			return V.Payload ? V.Payload->Nodes[N].Material : GetSurfaceMaterial(*V.Field, N);
		};
		const auto Shape = [](const View &V) {
			return V.Payload ? ExteriorHeightNodeCount : GetSurfaceMaterialFieldSize(*V.Field);
		};
		const auto Valid = [&](const View &V) {
			return IsTerrainMaterialViewValid(V.Chart, Shape(V)) &&
				   (!V.Field || !V.Field->SharedMaterialField || V.Field->SharedMaterialField->IsValid());
		};
		const auto Equal = [&](const View &U, const View &V) {
			if (U.Chart != V.Chart || Shape(U) != Shape(V) || !Valid(U) || !Valid(V)) return false;
			for (std::size_t N = 0; N < Shape(U); ++N)
				if (Read(U, N) != Read(V, N)) return false;
			return true;
		};
		const auto Overlap = [&](const View &U, const View &V) {
			if (!Valid(U) || !Valid(V) || U.Chart.Mode != TerrainMaterialFieldMode::SurfaceLayersV1 ||
				V.Chart.Mode != U.Chart.Mode || U.Chart.Spacing != V.Chart.Spacing)
				return false;
			const auto Dx = (U.Chart.Origin[0] - V.Chart.Origin[0]) / U.Chart.Spacing,
					   Dz = (U.Chart.Origin[2] - V.Chart.Origin[2]) / U.Chart.Spacing;
			if (Dx != std::floor(Dx) || Dz != std::floor(Dz) || std::abs(Dx) > 34 || std::abs(Dz) > 34) return false;
			std::size_t Found{};
			for (int Z = -1; Z <= 33; ++Z)
				for (int X = -1; X <= 33; ++X) {
					Tick();
					const auto Nx = X + int(Dx), Nz = Z + int(Dz);
					if (Nx < -1 || Nx > 33 || Nz < -1 || Nz > 33) continue;
					++Found;
					if (Read(U, Node(X, Z)) != Read(V, Node(Nx, Nz))) return false;
				}
			return Found > 0;
		};
		const auto Common = A.Target.Level >= B.Target.Level ? Base(A) : Base(B);
		if (A.Target.Level == B.Target.Level) {
			if (!Overlap(Base(A), Base(B))) return RejectPair(10);
		} else {
			const auto &Fine = A.Target.Level < B.Target.Level ? Pa : Pb;
			bool Found = false;
			for (const auto &M : Fine.Masters)
				if (Equal(Master(M), Common)) {
					Found = true;
					break;
				}
			if (!Found) return RejectPair(11);
		}
		const auto Affects = [&](const View &V) {
			double Magnitude = 1 + Wa + Wb + std::abs(A.YOrigin) + std::abs(B.YOrigin);
			for (unsigned D = 0; D < 3; ++D)
				Magnitude += std::max(std::abs(Lo[D]), std::abs(Hi[D])) + std::abs(V.Chart.Origin[D]);
			const auto Pad = .25 * V.Chart.Spacing + 64 * std::numeric_limits<float>::epsilon() * Magnitude;
			for (unsigned D = 0; D < 3; ++D) {
				if (D == 1 && V.Chart.Mode == TerrainMaterialFieldMode::SurfaceLayersV1) continue;
				if (V.Chart.Origin[D] - Pad > Hi[D] ||
					V.Chart.Origin[D] + (V.Chart.Extent[D] - 3) * V.Chart.Spacing + Pad < Lo[D])
					return false;
			}
			const auto Segment=[&](Point P,Point Q){
				double Enter=0,Leave=1;
				for(unsigned Axis=0;Axis<3;++Axis){Tick();
					if(Axis==1&&V.Chart.Mode==TerrainMaterialFieldMode::SurfaceLayersV1)continue;
					const auto Low=V.Chart.Origin[Axis]-Pad,High=V.Chart.Origin[Axis]+(V.Chart.Extent[Axis]-3)*V.Chart.Spacing+Pad;
					const auto Delta=Q[Axis]-P[Axis];
					if(Delta==0){if(P[Axis]<Low||P[Axis]>High)return false;continue;}
					auto First=(Low-P[Axis])/Delta,Last=(High-P[Axis])/Delta;if(First>Last)std::swap(First,Last);
					Enter=std::max(Enter,First);Leave=std::min(Leave,Last);if(Enter>Leave)return false;
				}
				return true;
			};
			if(SharedCorner){const auto Native=WorldPointOf(A,*SharedCorner),Gpu=GpuPointOf(A,*SharedCorner);
				return Segment(Native,Native)||Segment(Gpu,Gpu);}
			// The complete common polyline has already matched point-for-point
			// in both charts. Its AABB may include a region that intersects NO
			// actual segment (for example, the low corner of a sloped edge).
			// Require propagation only for actual padded segment/region contact.
			const auto Axis=Lo[0]==Hi[0]?0u:2u,Along=Axis==0?2u:0u;
			const auto Side=(Axis==0?0u:2u)+(Lo[Axis]==La[Axis]+Wa);
			std::optional<HeightBoundaryPoint>Previous;
			for(const auto&P:Pa.Boundaries[Side]){Tick();const auto World=WorldPointOf(A,P);
				if(World[Along]<Lo[Along]||World[Along]>Hi[Along])continue;
				if(Previous&&(Segment(WorldPointOf(A,*Previous),World)||Segment(GpuPointOf(A,*Previous),GpuPointOf(A,P))))return true;
				Previous=P;
			}
			return false;
		};
		const auto Propagated = [&](const auto &P, const auto &Q) {
			for (const auto &M : P.Masters) {
				Tick();
				const auto V = Master(M);
				if (!Valid(V)) return false;
				if (!Affects(V)) continue;
				if (V.Chart.Mode == TerrainMaterialFieldMode::SurfaceLayersV1 &&
					V.Chart.Spacing <= Common.Chart.Spacing) {
					if (V.Chart.Spacing == Common.Chart.Spacing && !Overlap(V, Common)) return false;
					continue;
				}
				bool Found = false;
				for (const auto &N : Q.Masters)
					if (Equal(V, Master(N))) {
						Found = true;
						break;
					}
				if (!Found) return false;
			}
			return true;
		};
		return (Propagated(Pa, Pb) && Propagated(Pb, Pa)) || RejectPair(12);
	} catch (const Rejected &E) {
		return std::unexpected(E.Why);
	} catch (const std::bad_alloc &) {
		return std::unexpected(Failure::AllocationFailure);
	}
}
