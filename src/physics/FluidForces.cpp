#include "gargantuan/physics/FluidForces.hpp"

#include <algorithm>
#include <cmath>

namespace gargantuan {
	namespace {
		bool Finite(glm::vec3 Value) {
			return std::isfinite(Value.x) && std::isfinite(Value.y) && std::isfinite(Value.z);
		}
		bool ValidVector(glm::vec3 Value) { return Finite(Value) && glm::dot(Value, Value) <= 1.0e12f; }
		bool ValidBox(const FluidBoxMotion &Box) {
			if (!ValidVector(Box.Transform.Position) || !ValidVector(Box.CenterOfMass) ||
				!ValidVector(Box.LinearVelocity) || !ValidVector(Box.AngularVelocity) ||
				!Finite(Box.Size) || glm::any(glm::lessThanEqual(Box.Size, glm::vec3(0.0f))) ||
				!std::isfinite(Box.Drag) || Box.Drag < 0.0f || Box.Drag > 100.0f) return false;
			const auto &R = Box.Transform.Rotation;
			for (int Axis = 0; Axis < 3; ++Axis)
				if (!Finite(R[Axis]) || std::abs(glm::dot(R[Axis], R[Axis]) - 1.0f) > 1.0e-5f) return false;
			return std::abs(glm::dot(R[0], R[1])) <= 1.0e-5f &&
				std::abs(glm::dot(R[0], R[2])) <= 1.0e-5f &&
				std::abs(glm::dot(R[1], R[2])) <= 1.0e-5f && glm::determinant(R) > 0.0f;
		}
		PhysicsOperationResult Invalid(const char *Message) {
			return {PhysicsOperationStatus::InvalidDescription, Message};
		}

		// Clip a finite cell in a unit cube. A plane adds at most one face
		// and one vertex per convex face. The two cuts leave <= 8 faces with
		// <= 7 vertices each. Summing tetrahedra from an interior point gives
		// both volume and first moment, even if the two planes intersect.
		struct Face {
			std::array<glm::dvec3, 8> Points{};
			std::size_t Count = 0;
		};

		struct Cut {
			glm::dvec3 Normal;
			double Offset;
		};

		bool Clip(std::array<Face, 8> &Faces, std::size_t &Count, const Cut &Plane) {
			Face Cap;
			std::size_t Kept = 0;
			for (std::size_t I = 0; I < Count; ++I) {
				const auto &Polygon = Faces[I];
				Face Result;
				auto A = Polygon.Points[Polygon.Count - 1];
				double From = glm::dot(Plane.Normal, A) - Plane.Offset;
				for (std::size_t J = 0; J < Polygon.Count; ++J) {
					const auto B = Polygon.Points[J];
					const double To = glm::dot(Plane.Normal, B) - Plane.Offset;
					if ((From < 0) != (To < 0)) {
						const auto Hit = A + (B - A) * (From / (From - To));
						if (Result.Count >= Result.Points.size()) return false;
						Result.Points[Result.Count++] = Hit;
						// Each crossed face supplies one exit. Face winding
						// is consistent on the original six cube faces.
						if (From < 0) {
							if (Cap.Count >= Cap.Points.size()) return false;
							Cap.Points[Cap.Count++] = Hit;
						}
					}
					if (To < 0) {
						if (Result.Count >= Result.Points.size()) return false;
						Result.Points[Result.Count++] = B;
					}
					A = B;
					From = To;
				}
				if (Result.Count >= 3) Faces[Kept++] = Result;
			}
			Count = Kept;
			if (Cap.Count < 3) return true;
			// Order the cap counterclockwise about its outward normal.
			glm::dvec3 Center(0);
			for (std::size_t I = 0; I < Cap.Count; ++I) Center += Cap.Points[I];
			Center /= static_cast<double>(Cap.Count);
			const auto N = glm::normalize(Plane.Normal);
			const auto U = glm::normalize(glm::cross(N, std::abs(N.x) < 0.8 ?
				glm::dvec3(1, 0, 0) : glm::dvec3(0, 1, 0)));
			const auto V = glm::cross(N, U);
			std::array<double, 8> Angles;
			for (std::size_t I = 0; I < Cap.Count; ++I) {
				const auto P = Cap.Points[I];
				const double Angle = std::atan2(glm::dot(P - Center, V), glm::dot(P - Center, U));
				auto J = I;
				while (J > 0 && Angle < Angles[J - 1]) {
					Angles[J] = Angles[J - 1];
					Cap.Points[J] = Cap.Points[J - 1];
					--J;
				}
				Angles[J] = Angle;
				Cap.Points[J] = P;
			}
			if (Count >= Faces.size()) return false;
			Faces[Count++] = Cap;
			return true;
		}

		bool WetCell(const FluidBoxMotion &Box, const FluidSample &Sample, float Y,
			double &Fraction, glm::vec3 &Arm, glm::vec3 &SpinDrag) {
			const auto &R = Box.Transform.Rotation;
			const auto Dimensions = glm::dvec3(Box.Size) * 0.5;
			const auto Plane = [&](glm::vec3 N, float Height) {
				return Cut{glm::dvec3(glm::transpose(R) * N) * Dimensions,
					(static_cast<double>(Height) - Y) * N.y};
			};
			const std::array Cuts{Plane(Sample.SurfaceNormal, Sample.SurfaceHeight),
				Plane(-Sample.BedNormal, Sample.BedHeight)};
			Fraction = 0;
			std::array<Face, 8> Faces;
			std::size_t Count = 0;
			for (const auto &Cut : Cuts) {
				const auto A = glm::abs(Cut.Normal);
				const double Extent = (A.x + A.y + A.z) * 0.5;
				if (Cut.Offset <= -Extent) return true;
				if (Cut.Offset >= Extent) continue;
				if (!Count) {
					for (int Axis = 0; Axis < 3; ++Axis) {
						for (int Sign : {-1, 1}) {
							auto &Face = Faces[Count++];
							Face.Count = 4;
							for (int I = 0; I < 4; ++I) {
								auto &P = Face.Points[I];
								P[Axis] = Sign * 0.5;
								P[(Axis + 1) % 3] = (I == 1 || I == 2 ? 0.5 : -0.5) * Sign;
								P[(Axis + 2) % 3] = I >= 2 ? 0.5 : -0.5;
							}
						}
					}
				}
				if (!Clip(Faces, Count, Cut)) return false;
				if (!Count) return true;
			}
			const auto Omega = glm::dvec3(glm::transpose(R) * Box.AngularVelocity);
			if (!Count) {
				Fraction = 1;
				const auto V = Dimensions * Dimensions / 12.0;
				SpinDrag = R * glm::vec3(Omega * glm::dvec3(V.y + V.z, V.x + V.z, V.x + V.y));
				return true;
			}
			const auto Spin = [&](glm::dvec3 P) {
				P *= Dimensions;
				return glm::cross(P, glm::cross(Omega, P));
			};
			glm::dvec3 Angular(0);
			const auto Origin = Faces[0].Points[0];
			glm::dvec3 Moment(0);
			for (std::size_t I = 0; I < Count; ++I) {
				const auto &Face = Faces[I];
				const auto A = Face.Points[0];
				for (std::size_t J = 2; J < Face.Count; ++J) {
					const auto B = Face.Points[J - 1], C = Face.Points[J];
					const double Volume = std::abs(glm::dot(A - Origin, glm::cross(B - Origin, C - Origin))) / 6;
					Fraction += Volume;
					const auto Sum = Origin + A + B + C;
					Moment += Sum * (0.25 * Volume);
					// Second moment of a uniform tetrahedron, then shift
					// to the wet centroid for the angular drag term.
					if (Box.Drag > 0) Angular += (Spin(Sum) + Spin(Origin) + Spin(A) +
						Spin(B) + Spin(C)) * (Volume / 20.0);
				}
			}
			if (Fraction > 0) {
				Arm += R * glm::vec3(Moment / Fraction * Dimensions);
				if (Box.Drag > 0) SpinDrag = R * glm::vec3(Angular / Fraction - Spin(Moment / Fraction));
			}
			Fraction = std::min(Fraction, 1.0);
			return true;
		}

		// A plane N·P <= D clips either end of a tilted local-Y segment.
		void ClipSegment(float Projection, float Distance, double &Low, double &High) {
			if (Projection > 0) High = std::min(High, static_cast<double>(Distance) / Projection);
			else if (Projection < 0) Low = std::max(Low, static_cast<double>(Distance) / Projection);
			else if (Distance <= 0) High = Low;
		}

		// Midpoints along the longer side avoid clustering samples at the
		// ends. Adjust the weights to integrate x² and use two Gauss points
		// across the beam. Both axes integrate cubics exactly on a flat box.
		static_assert(FluidSamplesPerBox == 8);
		glm::vec3 ColumnStation(glm::vec3 Size, std::size_t Index) {
			const float Length = (static_cast<float>(Index % 4) - 1.5f) * 0.25f;
			constexpr float Offset = 0.28867513459481287f; // 1 / (2 sqrt(3))
			const float Beam = Index < 4 ? -Offset : Offset;
			return Size.x >= Size.z ? glm::vec3(Length, 0, Beam) : glm::vec3(Beam, 0, Length);
		}

		double ColumnWeight(std::size_t Index) {
			return Index % 4 == 0 || Index % 4 == 3 ? 13.0 / 96.0 : 11.0 / 96.0;
		}
	}

	PhysicsOperationResult FlatFluidProvider::SampleBatch(
		std::span<const glm::vec3> Positions, double SimulationTime, std::span<FluidSample> Samples
	) const {
		if (Positions.size() != Samples.size() || Positions.size() > MaximumFluidSamples ||
			!std::isfinite(SimulationTime) || SimulationTime < 0.0 ||
			!std::isfinite(Description.SurfaceHeight) || std::abs(Description.SurfaceHeight) > 100'000.0f ||
			!std::isfinite(Description.Density) || Description.Density <= 0.0f || Description.Density > 1000.0f ||
			!ValidVector(Description.Velocity)) return Invalid("Invalid flat fluid batch or description");
		for (int Axis = 0; Axis < 2; ++Axis)
			if (!std::isfinite(Description.MinimumXZ[Axis]) || !std::isfinite(Description.MaximumXZ[Axis]) ||
				Description.MinimumXZ[Axis] > Description.MaximumXZ[Axis]) return Invalid("Invalid flat fluid influence bounds");
		for (const auto Position : Positions)
			if (!ValidVector(Position)) return Invalid("Invalid fluid sample position");
		for (std::size_t Index = 0; Index < Positions.size(); ++Index) {
			const auto Position = Positions[Index];
			Samples[Index] = {
				.InInfluence = Position.x >= Description.MinimumXZ.x && Position.x <= Description.MaximumXZ.x &&
					Position.z >= Description.MinimumXZ.y && Position.z <= Description.MaximumXZ.y,
				.SurfaceHeight = Description.SurfaceHeight,
				.SurfaceNormal = {0.0f, 1.0f, 0.0f},
				.Density = Description.Density,
				.Velocity = Description.Velocity,
				.SimulationTime = SimulationTime,
			};
		}
		return {};
	}

	PhysicsOperationResult BuildFluidBoxSamples(
		const FluidBoxMotion &Box, std::span<glm::vec3, FluidSamplesPerBox> Positions
	) {
		if (!ValidBox(Box)) return Invalid("Invalid buoyancy box motion");
		std::array<glm::vec3, FluidSamplesPerBox> Candidate;
		for (std::size_t Index = 0; Index < Candidate.size(); ++Index) {
			const auto Local = Box.UseBuoyancyColumns ? ColumnStation(Box.Size, Index) :
				glm::vec3((Index & 1) ? 0.25f : -0.25f, (Index & 2) ? 0.25f : -0.25f,
					(Index & 4) ? 0.25f : -0.25f);
			Candidate[Index] = Box.Transform.Position + Box.Transform.Rotation * (Box.Size * Local);
			if (!ValidVector(Candidate[Index])) return Invalid("Buoyancy sample is outside the supported coordinate bound");
		}
		std::copy(Candidate.begin(), Candidate.end(), Positions.begin());
		return {};
	}

	PhysicsOperationResult ComputeFluidBoxForces(
		const FluidBoxMotion &Box, std::span<const FluidSample, FluidSamplesPerBox> Samples,
		glm::vec3 Gravity, double SimulationTime, FluidBoxForces &Output
	) {
		std::array<glm::vec3, FluidSamplesPerBox> Positions;
		if (!ValidVector(Gravity) || !std::isfinite(SimulationTime) || SimulationTime < 0.0 ||
			!BuildFluidBoxSamples(Box, Positions).Succeeded()) return Invalid("Invalid buoyancy force request");
		const double CellVolume = static_cast<double>(Box.Size.x) * Box.Size.y * Box.Size.z / FluidSamplesPerBox;
		if (!std::isfinite(CellVolume) || CellVolume <= 0.0) return Invalid("Invalid buoyancy volume");
		FluidBoxForces Candidate;
		for (std::size_t Index = 0; Index < Samples.size(); ++Index) {
			const auto &Sample = Samples[Index];
			if (!std::isfinite(Sample.SimulationTime) || Sample.SimulationTime != SimulationTime)
				return Invalid("Malformed or stale fluid sample time");
			if (Sample.Unavailable) return Invalid("Unavailable water column");
			if (!Sample.InInfluence) continue;
			if (Sample.HasBed && (!std::isfinite(Sample.BedHeight) || Sample.BedHeight >= Sample.SurfaceHeight ||
				!Finite(Sample.BedNormal) || Sample.BedNormal.y <= 0.0001f ||
				std::abs(glm::dot(Sample.BedNormal, Sample.BedNormal) - 1.0f) > 1.0e-4f))
				return Invalid("Malformed fluid bed");
			if (!std::isfinite(Sample.SurfaceHeight) || !Finite(Sample.SurfaceNormal) ||
				std::abs(glm::dot(Sample.SurfaceNormal, Sample.SurfaceNormal) - 1.0f) > 1.0e-4f ||
				Sample.SurfaceNormal.y <= 0.0001f || !std::isfinite(Sample.Density) ||
				Sample.Density <= 0.0f || Sample.Density > 1000.0f || !ValidVector(Sample.Velocity) ||
				Sample.SimulationTime != SimulationTime) return Invalid("Malformed or stale fluid sample");
			const auto &N = Sample.SurfaceNormal;
			const auto &R = Box.Transform.Rotation;
			const float SignedDepth = (Sample.SurfaceHeight - Positions[Index].y) * N.y;
			auto Arm = Positions[Index] - Box.CenterOfMass;
			double Fraction;
			double Volume = CellVolume;
			const auto Apply = [&](double WetVolume, glm::vec3 Offset, glm::vec3 SpinDrag) {
				const auto Mass = static_cast<float>(Sample.Density * WetVolume);
				const auto Velocity = Box.LinearVelocity + glm::cross(Box.AngularVelocity, Offset) - Sample.Velocity;
				const auto Force = Mass * (-Gravity - Box.Drag * Velocity);
				Candidate.Force += Force;
				Candidate.Torque += glm::cross(Offset, Force);
				if (Box.Drag > 0 && (Sample.HasBed || Box.UseBuoyancyColumns))
					Candidate.Torque -= SpinDrag * (Mass * Box.Drag);
				Candidate.SubmergedVolume += static_cast<float>(WetVolume);
			};
			float WetLength = 0;
			glm::vec3 SpinDrag(0);
			if (Sample.HasBed && Box.UseBuoyancyColumns) {
				// Near capsize, the local-Y segments can lie entirely
				// parallel to the waterline. Smoothly switch to integrating
				// their eight rectangular prisms against the same samples.
				const float Alignment = std::min(std::abs(glm::dot(N, R[1])),
					std::abs(glm::dot(Sample.BedNormal, R[1])));
				if (Alignment < 0.6f) {
					const auto Blend = glm::smoothstep(0.25f, 0.6f, Alignment);
					const int Length = Box.Size.x >= Box.Size.z ? 0 : 2;
					const int Beam = 2 - Length;
					auto Prism = Box;
					Prism.Size.y *= 2;
					Prism.Size[Length] *= 0.5f;
					const float Shift = (Index < 4 ? 1.0f : -1.0f) * (0.28867513459481287f - 0.25f);
					const auto Delta = R[Beam] * (Shift * Box.Size[Beam]);
					auto At = Sample;
					At.SurfaceHeight -= glm::dot(N, Delta) / N.y;
					At.BedHeight -= glm::dot(Sample.BedNormal, Delta) / Sample.BedNormal.y;
					auto Center = Arm + Delta;
					if (!WetCell(Prism, At, Positions[Index].y, Fraction, Center, SpinDrag))
						return Invalid("Invalid clipped prism");
					if (Fraction > 0) Apply(CellVolume * Fraction * (1.0 - Blend), Center, SpinDrag);
					if (Blend <= 0) continue;
					Volume *= Blend;
					SpinDrag = {};
				}
				double Low = -0.5 * Box.Size.y, High = -Low;
				ClipSegment(glm::dot(N, R[1]), SignedDepth, Low, High);
				ClipSegment(-glm::dot(Sample.BedNormal, R[1]),
					(Positions[Index].y - Sample.BedHeight) * Sample.BedNormal.y, Low, High);
				if (High <= Low) continue;
				Fraction = (High - Low) / Box.Size.y;
				WetLength = static_cast<float>(High - Low);
				Arm += R[1] * static_cast<float>((Low + High) * 0.5);
				Volume *= FluidSamplesPerBox * ColumnWeight(Index);
			} else if (Sample.HasBed) {
				if (!WetCell(Box, Sample, Positions[Index].y, Fraction, Arm, SpinDrag)) return Invalid("Invalid clipped cell");
				if (Fraction <= 0) continue;
			} else if (Box.UseBuoyancyColumns) {
				// Clip the local-Y segment against this station's tangent
				// plane. With a vertical side and flat water this also moves
				// the roll lever to the actual submerged centroid.
				const float Projection = glm::dot(N, R[1]);
				const double Extent = std::abs(static_cast<double>(Projection)) * Box.Size.y;
				Fraction = Extent > 0 ? std::clamp(0.5 + SignedDepth / Extent, 0.0, 1.0) :
					(SignedDepth > 0 ? 1.0 : SignedDepth < 0 ? 0.0 : 0.5);
				WetLength = static_cast<float>(Box.Size.y * Fraction);
				if (Projection != 0)
					Arm -= R[1] * std::copysign(0.5f * (Box.Size.y - WetLength), Projection);
				Volume *= FluidSamplesPerBox * ColumnWeight(Index);
			} else {
				const float HalfDepth = 0.25f * (std::abs(glm::dot(N, R[0])) * Box.Size.x +
					std::abs(glm::dot(N, R[1])) * Box.Size.y + std::abs(glm::dot(N, R[2])) * Box.Size.z);
				Fraction = std::clamp(0.5 + static_cast<double>(SignedDepth) / (2.0 * HalfDepth), 0.0, 1.0);
			}
			if (Box.UseBuoyancyColumns && WetLength > 0 && Box.Drag > 0) {
				const auto Spin = Box.AngularVelocity - R[1] * glm::dot(Box.AngularVelocity, R[1]);
				SpinDrag = Spin * (WetLength * WetLength / 12.0f);
			}
			Apply(Volume * Fraction, Arm, SpinDrag);
		}
		if (!ValidVector(Candidate.Force) || !ValidVector(Candidate.Torque) ||
			!std::isfinite(Candidate.SubmergedVolume)) return Invalid("Fluid force exceeds rigid control bounds");
		Output = Candidate;
		return {};
	}
}
