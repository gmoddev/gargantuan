// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#include "gargantuan/water/Surface.hpp"
#include "gargantuan/water/Bed.hpp"
#include "gargantuan/water/Wake.hpp"
#include <glm/common.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <glm/geometric.hpp>
#include <numbers>

namespace gargantuan::water {
	namespace {
		constexpr double Tau = 2.0 * std::numbers::pi;

		bool InRange(float Value, float Minimum, float Maximum) {
			return std::isfinite(Value) && Value >= Minimum && Value <= Maximum;
		}

		bool InRange(glm::vec3 Value, float Minimum, float Maximum) {
			return InRange(Value.x, Minimum, Maximum) && InRange(Value.y, Minimum, Maximum) &&
				InRange(Value.z, Minimum, Maximum);
		}

		// Content stamps are for correlating snapshots. They confer no authority.
		void Mix(std::uint64_t &Hash, std::uint64_t Value) {
			Hash = (Hash ^ Value) * 1099511628211ULL;
		}

		std::uint64_t Revision(const Description &Body, float Gravity) {
			std::uint64_t Hash = 14695981039346656037ULL;
			Mix(Hash, Body.Id);
			for (float Value : {Body.Center.x, Body.Center.y, Body.Center.z, Body.Size.x, Body.Size.y,
					Body.Density, Body.Current.x, Body.Current.y, Body.Current.z,
					Body.Color.x, Body.Color.y, Body.Color.z, Body.Transparency,
					Body.RippleStrength, Body.WaveSpread, Gravity})
				Mix(Hash, std::bit_cast<std::uint32_t>(Value));
			for (const auto &Wave : Body.Waves)
				for (float Value : {Wave.Amplitude, Wave.Length, Wave.Direction, Wave.Phase})
					Mix(Hash, std::bit_cast<std::uint32_t>(Value));
			const auto &Depth = Body.Depth;
			if (Depth.WakeStrength > 0) Mix(Hash, std::bit_cast<std::uint32_t>(Depth.WakeStrength));
			if (Depth.Mode != DepthMode::Unbounded) {
				Mix(Hash, static_cast<std::uint64_t>(Depth.Mode));
				Mix(Hash, static_cast<std::uint64_t>(Depth.Failure));
				Mix(Hash, Depth.TerrainBed ? Depth.TerrainBed->Revision : 0);
				for (float Value : {Depth.Mode == DepthMode::Fixed ? Depth.FixedDepth : Depth.TerrainDepthLimit,
					Depth.WaveAttenuationDepth, Depth.ShallowColor.x, Depth.ShallowColor.y, Depth.ShallowColor.z,
					Depth.ShallowDepth, Depth.ShoreFoam})
					Mix(Hash, std::bit_cast<std::uint32_t>(Value));
			}
			return Hash;
		}

		bool ValidAppearance(const Surface &Body) {
			const auto &Depth = Body.Depth;
			if (Depth.Mode > DepthMode::Terrain || !InRange(Depth.WakeStrength, 0, 1)) return false;
			if (!InRange(Depth.WaveAttenuationDepth, 0, 128) ||
				!InRange(Depth.ShallowColor, 0, 1) || !InRange(Depth.ShallowDepth, 0, 128) ||
				!InRange(Depth.ShoreFoam, 0, 1) || !InRange(Depth.FixedDepth, 0.01f, 4096) ||
				!InRange(Depth.TerrainDepthLimit, 1, 128)) return false;
			if (Depth.TerrainBed && (Depth.Mode != DepthMode::Terrain ||
				Depth.Failure != Issue::None || !Depth.TerrainBed->Valid())) return false;
			return InRange(Body.Center, -30000, 30000) && InRange(Body.Size.x, 1, 4096) &&
				InRange(Body.Size.y, 1, 4096) && InRange(Body.Color, 0, 1) &&
				InRange(Body.Transparency, 0, 0.9f) && InRange(Body.RippleStrength, 0, 1) &&
				InRange(Body.RippleDirection, -360, 360);
		}

		// Use the same rounded, closed world-space endpoints as the outer
		// vertices. Subtracting a large center first can reject the edge itself.
		struct Bounds {
			glm::vec2 Low, High;
			explicit Bounds(const Surface &Body) {
				const glm::vec2 Center(Body.Center.x, Body.Center.z);
				Low = Center - Body.Size * 0.5f;
				High = Center + Body.Size * 0.5f;
			}
		};

		bool Intersects(const Surface &A, const Surface &B) {
			const Bounds First(A), Second(B);
			return First.Low.x <= Second.High.x && First.High.x >= Second.Low.x &&
				First.Low.y <= Second.High.y && First.High.y >= Second.Low.y;
		}

		float Strength(float Depth, float Limit) {
			if (Limit == 0) return 1.0f;
			const float T = std::clamp(Depth / Limit, 0.0f, 1.0f);
			return T * T * (3.0f - 2.0f * T);
		}

		Issue ReadBed(const Surface &Body, glm::vec2 Position, float &Height, glm::vec3 &Normal) {
			const auto &Depth = Body.Depth;
			if (Depth.Failure != Issue::None) return Depth.Failure;
			if (!Depth.TerrainBed) return Issue::NoTerrain;
			const auto Failure = Depth.TerrainBed->Read(Position, Height, Normal);
			if (Failure != Issue::None) return Failure;
			if (Height < Body.Center.y - Depth.TerrainDepthLimit) return Issue::MissingBed;
			return Issue::None;
		}

		// Use the actual strip triangle for spatially varying attenuation.
		// A second derivative bound for an unmodulated cosine cannot bound a
		// sharp shore gradient. Interpolating all three modal samples instead
		// keeps height, normal and rates on the same surface as the mesh.
		struct CoastalVertex {
			glm::vec2 Local;
			float Weight, Scale, Offset = 0;
		};
		struct CoastalTriangle {
			std::array<CoastalVertex, 3> Vertices;
			glm::vec2 SlopeScale;
		};

		CoastalTriangle Triangle(const Surface &Body, glm::vec2 Local) {
			const glm::vec2 Cells(Body.CellsX, Body.CellsZ);
			auto Grid = glm::clamp((Local / Body.Size + 0.5f) * Cells, glm::vec2(0), Cells);
			if (Body.FlipDiagonal) Grid.x = Cells.x - Grid.x;
			const auto Base = glm::min(glm::floor(Grid), Cells - 1.0f);
			const auto UV = Grid - Base;
			const bool Second = UV.x + UV.y > 1.0f;
			const float Sign = Second ? -1.0f : 1.0f;
			const glm::vec2 Origin = Second ? Base + 1.0f : Base;
			const auto Vertex = [&](glm::vec2 Cell, float Weight) {
				if (Body.FlipDiagonal) Cell.x = Cells.x - Cell.x;
				const auto P = (Cell / Cells - 0.5f) * Body.Size;
				float Y;
				glm::vec3 N;
				const auto Failure = ReadBed(Body, glm::vec2(Body.Center.x, Body.Center.z) + P, Y, N);
				return CoastalVertex{P, Weight, Failure == Issue::None ?
					Strength(Body.Center.y - Y, Body.Depth.WaveAttenuationDepth) : 0.0f};
			};
			const auto Fraction = Second ? 1.0f - UV : UV;
			return {{Vertex(Origin, 1.0f - Fraction.x - Fraction.y),
				Vertex(Origin + glm::vec2(Sign, 0), Fraction.x),
				Vertex(Origin + glm::vec2(0, Sign), Fraction.y)},
				Cells / Body.Size * glm::vec2(Body.FlipDiagonal ? -Sign : Sign, Sign)};
		}

		template <DepthMode Kind, bool Attenuated = false>
		Sample EvaluateBody(const Surface &Body, std::size_t Index, glm::vec3 Position) {
			const glm::vec2 Local(Position.x - Body.Center.x, Position.z - Body.Center.z);
			Sample Result{.InInfluence = true, .Index = static_cast<std::uint8_t>(Index), .Height = Body.Center.y, .Velocity = Body.Current};
			constexpr bool Finite = Kind != DepthMode::Unbounded;
			Result.HasBed = Finite;
			if constexpr (Kind == DepthMode::Fixed) Result.BedHeight = Body.Center.y - Body.Depth.FixedDepth;
			if constexpr (Kind == DepthMode::Terrain) {
				const auto Failure = ReadBed(Body, {Position.x, Position.z}, Result.BedHeight, Result.BedNormal);
				if (Failure != Issue::None) return Sample{.Index = static_cast<std::uint8_t>(Index), .Failure = Failure};
			}
			if (!Body.ModeCount) return Result.HasBed && Result.Height <= Result.BedHeight ? Sample{} : Result;
			CoastalTriangle Patch;
			if constexpr (Attenuated) Patch = Triangle(Body, Local);
			std::array<glm::vec3, MaximumModes> Orbital;
			float Offset = 0;
			for (std::size_t I = 0; I < Body.ModeCount; ++I) {
				const auto &Mode = Body.Modes[I];
				const auto K = Mode.WaveVector;
				float S = 0, C = 0;
				if constexpr (Attenuated) {
					for (auto &Node : Patch.Vertices) {
						const float Phase = glm::dot(K, Node.Local) + Mode.Phase;
						const float Y = Mode.Amplitude * std::cos(Phase) * Node.Scale;
						Node.Offset += Y;
						S += Mode.Amplitude * std::sin(Phase) * Node.Scale * Node.Weight;
						C += Y * Node.Weight;
					}
				} else {
					const float Phase = glm::dot(K, Local) + Mode.Phase;
					S = Mode.Amplitude * std::sin(Phase);
					C = Mode.Amplitude * std::cos(Phase);
				}
				Offset += C;
				Result.Normal.x += K.x * S;
				Result.Normal.z += K.y * S;
				Result.VerticalRate += Mode.AngularFrequency * S;
				// Particle motion uses the intrinsic frequency. The height derivative
				// also includes advection. Neither is the horizontal crest speed.
				Orbital[I] = {Mode.OrbitalDirection.x * C, S * Mode.IntrinsicFrequency, Mode.OrbitalDirection.y * C};
			}
			Result.Height += Offset;
			if (Result.HasBed && Result.Height <= Result.BedHeight) return {};
			if constexpr (Attenuated) {
				const auto &[A, B, C] = Patch.Vertices;
				Result.Normal = {(A.Offset - B.Offset) * Patch.SlopeScale.x, 1, (A.Offset - C.Offset) * Patch.SlopeScale.y};
			}
			// A query in air reports the velocity just at the actual interface,
			// including a trough below mean level. Limit linear theory at datum.
			const float Depth = std::min(0.0f, std::min(Position.y, Result.Height) - Body.Center.y);
			if constexpr (!Finite) {
				if (Depth == 0) {
					for (std::size_t I = 0; I < Body.ModeCount; ++I) Result.Velocity += Orbital[I];
				} else {
					for (std::size_t I = 0; I < Body.ModeCount; ++I)
						Result.Velocity += Orbital[I] * std::exp(Body.Modes[I].WaveNumber * Depth);
				}
			} else {
				// Stable sinh/cosh ratios without large positive exponents.
				// Clamp probes below the bed to its no-penetration limit.
				constexpr bool Fixed = Kind == DepthMode::Fixed;
				const float H = Fixed ? Body.Depth.FixedDepth : std::max(0.0f, Body.Center.y - Result.BedHeight);
				const float Above = std::clamp(std::min(Position.y, Result.Height) - Result.BedHeight, 0.0f, H);
				for (std::size_t I = 0; I < Body.ModeCount; ++I) {
					const float K = Body.Modes[I].WaveNumber;
					const float Falloff = std::exp(K * (Above - H));
					const float Denominator = -std::expm1(-2 * K * H);
					const float Vertical = H > 0 ? Falloff * -std::expm1(-2 * K * Above) / Denominator : 0;
					const float Lateral = Fixed ? Falloff * (1 + std::exp(-2 * K * Above)) / Denominator : Falloff;
					Result.Velocity += Orbital[I] * glm::vec3(Lateral, Vertical, Lateral);
				}
			}
			Result.Normal = glm::normalize(Result.Normal);
			return Result;
		}

		Issue PrepareBody(const Description &Source, float Gravity, double Time, Surface &Body) {
			if (!ValidAppearance(Body) || !InRange(Body.Current, -100, 100) || Body.Current.y != 0 ||
				Body.Id == 0) return Issue::InvalidDescription;
			if (!InRange(Source.WaveSpread, 0, 1)) return Issue::InvalidDescription;
			const bool Fixed = Body.Depth.Mode == DepthMode::Fixed;
			const float ScaleAtDepth = Fixed ? Strength(Body.Depth.FixedDepth, Body.Depth.WaveAttenuationDepth) : 1.0f;
			double Slope = 0, XX = 0, ZZ = 0, XZ = 0;
			const auto Add = [&](const Wave &Input, float Weight, double Scale, double AngleOffset) {
				const double Angle = (Input.Direction + AngleOffset) * (Tau / 360.0);
				const double K = Tau / (Input.Length * Scale);
				auto &Mode = Body.Modes[Body.ModeCount++];
				Mode.Amplitude = Input.Amplitude * Weight * ScaleAtDepth;
				Mode.WaveNumber = static_cast<float>(K);
				const double Kx = K * std::cos(Angle), Kz = K * std::sin(Angle);
				Mode.WaveVector = {static_cast<float>(Kx), static_cast<float>(Kz)};
				// Never multiply elapsed time by a spatially varying frequency.
				const double Sigma = std::sqrt(Gravity * K * (Fixed ? std::tanh(K * Body.Depth.FixedDepth) : 1.0));
				const double Omega = Sigma + Kx * Body.Current.x + Kz * Body.Current.z;
				Mode.IntrinsicFrequency = static_cast<float>(Sigma);
				Mode.OrbitalDirection = Mode.WaveVector * (Mode.IntrinsicFrequency / Mode.WaveNumber);
				Mode.AngularFrequency = static_cast<float>(Omega);
				Mode.Phase = static_cast<float>(std::remainder(Input.Phase * (Tau / 360.0) - Omega * Time, Tau));
				Slope += K * Mode.Amplitude;
				const double X = Mode.WaveVector.x, Z = Mode.WaveVector.y;
				XX += Mode.Amplitude * X * X;
				ZZ += Mode.Amplitude * Z * Z;
				XZ += Mode.Amplitude * X * Z;
				return std::isfinite(Mode.Phase);
			};

			// At full spread, half the amplitude remains in the named direction.
			// The side waves disperse independently and preserve the crest bound.
			for (std::size_t I = 0; I < Source.Waves.size(); ++I) {
				const auto &Input = Source.Waves[I];
				if (!InRange(Input.Amplitude, 0, I == 0 ? 16.0f : 4.0f) ||
					!InRange(Input.Length, 8, 2048) || !InRange(Input.Direction, -360, 360) ||
					!InRange(Input.Phase, -360, 360)) return Issue::InvalidDescription;
				if (Input.Amplitude == 0) continue;
				const float Side = 0.25f * Source.WaveSpread;
				if (!InRange(Gravity, 0.000001f, 1.0e6f) || !Add(Input, 1 - 2 * Side, 1, 0))
					return Issue::InvalidDescription;
				if (Side > 0 && (!Add(Input, Side, 1.31, I == 0 ? 19 : 36) ||
					!Add(Input, Side, 0.83, I == 0 ? -25 : -48))) return Issue::InvalidDescription;
			}
			if (Slope > 0.45) return Issue::Steepness;

			// Bound linear interpolation error with the phase variance over a
			// triangle. Orient the diagonal so the cross term is nonpositive.
			// For edge lengths in the wave metric <= L and correlation R,
			// max error <= L^2 / (4 * (1 + R)). See WaterSurface.md.
			Body.FlipDiagonal = XZ < 0;
			const double R = XX * ZZ > 0 ? std::min(1.0, std::abs(XZ) / std::sqrt(XX * ZZ)) : 1.0;
			const double Limit = std::sqrt(4.0 * GridError * (1.0 + R));
			Body.CellsX = std::max(1u, static_cast<std::uint32_t>(std::ceil(Body.Size.x * std::sqrt(XX) / Limit)));
			Body.CellsZ = std::max(1u, static_cast<std::uint32_t>(std::ceil(Body.Size.y * std::sqrt(ZZ) / Limit)));
			if (Body.ModeCount && Body.Depth.Mode == DepthMode::Terrain && Body.Depth.WaveAttenuationDepth > 0) {
				Body.CellsX = std::max(Body.CellsX, static_cast<unsigned>(std::ceil(Body.Size.x * 0.5f)));
				Body.CellsZ = std::max(Body.CellsZ, static_cast<unsigned>(std::ceil(Body.Size.y * 0.5f)));
			}
			return Issue::None;
		}
	}

	const char *Describe(Issue Value) {
		switch (Value) {
			case Issue::None: return "None";
			case Issue::InactiveWorld: return "InactiveWorld";
			case Issue::ExternalProvider: return "ExternalProvider";
			case Issue::TooManyBodies: return "TooManyBodies";
			case Issue::InvalidDescription: return "InvalidDescription";
			case Issue::Overlap: return "Overlap";
			case Issue::Steepness: return "Steepness";
			case Issue::GridLimit: return "GridLimit";
			case Issue::NoTerrain: return "NoTerrain";
			case Issue::BedLimit: return "BedLimit";
			case Issue::TerrainCoverage: return "TerrainCoverage";
			case Issue::MissingBed: return "MissingBed";
			case Issue::UnsupportedColumn: return "UnsupportedColumn";
		}
		return "Unknown";
	}

	Frame Prepare(std::span<const Description> Bodies, float Gravity, double Time,
		std::uint64_t Step, std::uint64_t WorldEpoch, bool LegacyFlat) {
		Frame Result{.WorldEpoch = WorldEpoch, .Step = Step, .SimulationTime = Time, .LegacyFlat = LegacyFlat};
		const auto Fail = [&](Issue Failure) {
			return Frame{.WorldEpoch = WorldEpoch, .Step = Step, .SimulationTime = Time, .Failure = Failure};
		};
		if (Bodies.size() > MaximumBodies) return Fail(Issue::TooManyBodies);
		if (!std::isfinite(Time) || Time < 0 || (LegacyFlat && Bodies.size() != 1))
			return Fail(Issue::InvalidDescription);
		std::uint64_t Cells = 0;
		Result.Revision = LegacyFlat ? 1 : 2;
		for (const auto &Input : Bodies) {
			auto &Body = Result.Bodies[Result.Count];
			Body = {.Id = Input.Id, .Revision = Revision(Input, Gravity), .Center = Input.Center, .Size = Input.Size,
				.Density = Input.Density, .Current = Input.Current, .Color = Input.Color, .Transparency = Input.Transparency,
				.RippleStrength = Input.RippleStrength, .RippleDirection = Input.Waves[0].Direction,
				.Depth = Input.Depth, .Wakes = Input.Wakes};
			if (!InRange(Body.Density, 0.000001f, 1000) || !ValidPoint(Body.Current))
				return Fail(Issue::InvalidDescription);
			if (Body.Depth.Mode == DepthMode::Terrain && !Body.Depth.TerrainBed && Body.Depth.Failure == Issue::None)
				Body.Depth.Failure = Issue::NoTerrain;
			if (LegacyFlat) {
				if (Body.Depth.Mode != DepthMode::Unbounded) return Fail(Issue::InvalidDescription);
				if (!InRange(Body.Center.y, -100000, 100000)) return Fail(Issue::InvalidDescription);
				Body.Center = {0, Body.Center.y, 0};
				Body.Size = glm::vec2(200000.0f);
			} else {
				const auto Failure = PrepareBody(Input, Gravity, Time, Body);
				if (Failure != Issue::None) return Fail(Failure);
				for (std::size_t I = 0; I < Result.Count; ++I) {
					if (Body.Id == Result.Bodies[I].Id) return Fail(Issue::InvalidDescription);
					if (Intersects(Body, Result.Bodies[I])) return Fail(Issue::Overlap);
				}
				Cells += static_cast<std::uint64_t>(Body.CellsX) * Body.CellsZ;
				if (Cells > MaximumCells) return Fail(Issue::GridLimit);
			}
			Mix(Result.Revision, Body.Revision);
			++Result.Count;
		}
		return Result;
	}

	bool ValidPoint(glm::vec3 Position) {
		return glm::dot(Position, Position) <= 1.0e12f;
	}

	Sample Evaluate(const Frame &State, glm::vec3 Position) {
		if (State.Failure != Issue::None || State.Count > MaximumBodies || !ValidPoint(Position)) return {};
		for (std::size_t Index = 0; Index < State.Count; ++Index) {
			const auto &Body = State.Bodies[Index];
			const Bounds Area(Body);
			if (Position.x < Area.Low.x || Position.x > Area.High.x ||
				Position.z < Area.Low.y || Position.z > Area.High.y) continue;
			if (Body.ModeCount > MaximumModes) return {};
			// Keep the original bedless wave loop free of finite-depth branches.
			if (Body.Depth.Mode == DepthMode::Unbounded)
				return EvaluateBody<DepthMode::Unbounded>(Body, Index, Position);
			if (Body.Depth.Mode == DepthMode::Fixed)
				return EvaluateBody<DepthMode::Fixed>(Body, Index, Position);
			if (Body.Depth.WaveAttenuationDepth > 0)
				return EvaluateBody<DepthMode::Terrain, true>(Body, Index, Position);
			return EvaluateBody<DepthMode::Terrain>(Body, Index, Position);
		}
		return {};
	}

	bool ValidForRendering(const Frame &State) {
		if (!State.Visible() || !std::isfinite(State.SimulationTime) || State.SimulationTime < 0) return false;
		std::uint64_t Cells = 0;
		std::size_t Tiles = 0;
		for (std::size_t I = 0; I < State.Count; ++I) {
			const auto &Body = State.Bodies[I];
			if (!Body.Id || !ValidAppearance(Body) || Body.ModeCount > MaximumModes || !Body.CellsX || !Body.CellsZ ||
				Body.CellsX > MaximumCells || Body.CellsZ > MaximumCells) return false;
			if (Body.Depth.TerrainBed) {
				const auto &Bed = *Body.Depth.TerrainBed;
				Tiles += Bed.Tiles.size();
				if (Tiles > MaximumBedTiles) return false;
				const Bounds Extent(Body);
				const auto Low = Extent.Low / Bed.Spacing - glm::vec2(Bed.First);
				const auto High = Extent.High / Bed.Spacing - glm::vec2(Bed.First);
				if (Low.x < 0 || Low.y < 0 || High.x >= Bed.TileCount.x * TileSide - 1 ||
					High.y >= Bed.TileCount.y * TileSide - 1) return false;
			}
			if (Body.Wakes) {
				if (Body.Wakes->Count > MaximumWakeSegments || Body.Wakes->ContactCount > MaximumHullContacts) return false;
				for (std::size_t J = 0; J < Body.Wakes->ContactCount; ++J)
					if (!Body.Wakes->Contacts[J].IsValid()) return false;
				for (std::size_t J = 0; J < Body.Wakes->Count; ++J) {
					const auto &S = Body.Wakes->Segments[J];
					if (!InRange(S.Start.x, -1e6f, 1e6f) || !InRange(S.Start.y, -1e6f, 1e6f) ||
						!InRange(S.End.x, -1e6f, 1e6f) || !InRange(S.End.y, -1e6f, 1e6f) ||
						glm::length(S.End - S.Start) < 0.01f || !InRange(S.Width, 0.15f, 16) ||
						!InRange(S.Strength, 0, 1) ||
						!InRange(S.StartAge, 0, 4) || !InRange(S.EndAge, 0, S.StartAge)) return false;
				}
			}
			for (std::size_t J = 0; J < Body.Modes.size(); ++J) {
				const auto &Mode = Body.Modes[J];
				if (!InRange(Mode.Amplitude, 0, 16) || !InRange(Mode.WaveVector.x, -1, 1) ||
					!InRange(Mode.WaveVector.y, -1, 1) || !InRange(Mode.Phase, -3.142f, 3.142f)) return false;
				if (J >= Body.ModeCount && Mode.Amplitude != 0) return false;
				if (J < Body.ModeCount && !(glm::dot(Mode.WaveVector, Mode.WaveVector) > 0)) return false;
			}
			Cells += static_cast<std::uint64_t>(Body.CellsX) * Body.CellsZ;
		}
		return Cells <= MaximumCells;
	}
}
