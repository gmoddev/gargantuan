// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#include "gargantuan/water/Surface.hpp"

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
			return Hash;
		}

		bool ValidAppearance(const Surface &Body) {
			return InRange(Body.Center, -30000, 30000) && InRange(Body.Size.x, 1, 4096) &&
				InRange(Body.Size.y, 1, 4096) && InRange(Body.Color, 0, 1) &&
				InRange(Body.Transparency, 0, 0.9f) && InRange(Body.RippleStrength, 0, 1);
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

		Issue PrepareBody(const Description &Source, float Gravity, double Time, Surface &Body) {
			if (!ValidAppearance(Body) || !InRange(Body.Current, -100, 100) || Body.Current.y != 0 ||
				Body.Id == 0) return Issue::InvalidDescription;
			if (!InRange(Source.WaveSpread, 0, 1)) return Issue::InvalidDescription;
			double Slope = 0, XX = 0, ZZ = 0, XZ = 0;
			const auto Add = [&](const Wave &Input, float Weight, double Scale, double AngleOffset) {
				const double Angle = (Input.Direction + AngleOffset) * (Tau / 360.0);
				const double K = Tau / (Input.Length * Scale);
				auto &Mode = Body.Modes[Body.ModeCount++];
				Mode.Amplitude = Input.Amplitude * Weight;
				Mode.WaveNumber = static_cast<float>(K);
				const double Kx = K * std::cos(Angle), Kz = K * std::sin(Angle);
				Mode.WaveVector = {static_cast<float>(Kx), static_cast<float>(Kz)};
				const double Sigma = std::sqrt(Gravity * K);
				const double Omega = Sigma + Kx * Body.Current.x + Kz * Body.Current.z;
				Mode.IntrinsicFrequency = static_cast<float>(Sigma);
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
				.RippleStrength = Input.RippleStrength};
			if (!InRange(Body.Density, 0.000001f, 1000) || !ValidPoint(Body.Current))
				return Fail(Issue::InvalidDescription);
			if (LegacyFlat) {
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
			const glm::vec2 Local(Position.x - Body.Center.x, Position.z - Body.Center.z);
			Sample Result{.InInfluence = true, .Index = Index, .Height = Body.Center.y, .Velocity = Body.Current};
			if (!Body.ModeCount) return Result;
			std::array<glm::vec3, MaximumModes> Orbital;
			float Offset = 0;
			for (std::size_t I = 0; I < Body.ModeCount; ++I) {
				const auto &Mode = Body.Modes[I];
				const auto K = Mode.WaveVector;
				const float Phase = glm::dot(K, Local) + Mode.Phase;
				const float S = Mode.Amplitude * std::sin(Phase);
				const float C = Mode.Amplitude * std::cos(Phase);
				Offset += C;
				Result.Normal.x += K.x * S;
				Result.Normal.z += K.y * S;
				Result.VerticalRate += Mode.AngularFrequency * S;
				// Particle motion uses the intrinsic frequency. The height derivative
				// also includes advection. Neither is the horizontal crest speed.
				const float Horizontal = C / Mode.WaveNumber;
				Orbital[I] = glm::vec3(K.x * Horizontal, S, K.y * Horizontal) * Mode.IntrinsicFrequency;
			}
			Result.Height += Offset;
			// A query in air reports the velocity just at the actual interface,
			// including a trough below mean level. Limit linear theory at datum.
			const float Depth = std::min(0.0f, std::min(Position.y, Result.Height) - Body.Center.y);
			for (std::size_t I = 0; I < Body.ModeCount; ++I)
				Result.Velocity += Orbital[I] * std::exp(Body.Modes[I].WaveNumber * Depth);
			Result.Normal = glm::normalize(Result.Normal);
			return Result;
		}
		return {};
	}

	bool ValidForRendering(const Frame &State) {
		if (!State.Visible() || !std::isfinite(State.SimulationTime) || State.SimulationTime < 0) return false;
		std::uint64_t Cells = 0;
		for (std::size_t I = 0; I < State.Count; ++I) {
			const auto &Body = State.Bodies[I];
			if (!Body.Id || !ValidAppearance(Body) || Body.ModeCount > MaximumModes || !Body.CellsX || !Body.CellsZ ||
				Body.CellsX > MaximumCells || Body.CellsZ > MaximumCells) return false;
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
