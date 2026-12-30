// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "PixelGrid.hpp"

#include <algorithm>
#include <cstdlib>
#include <stdexcept>

namespace gargantuan::blockgrid {
	PixelGrid::PixelGrid(Cell Origin, Pixel Size, PixelPlane Plane) : Origin(Origin), Size(Size), Plane(Plane) {
		if (!ValidCell(Origin) || Size.X <= 0 || Size.Y <= 0 ||
			Size.X > static_cast<int>(MaximumEditVisits) || Size.Y > static_cast<int>(MaximumEditVisits))
			throw std::invalid_argument("[PixelGrid:Bounds] Expected a supported origin and positive size");
		(void)Volume(Bounds());
	}

	bool PixelGrid::Contains(Pixel P) const { return P.X >= 0 && P.Y >= 0 && P.X < Size.X && P.Y < Size.Y; }

	Cell PixelGrid::Map(Pixel P) const {
		switch (Plane) {
		case PixelPlane::XY: return {Origin.X + P.X, Origin.Y + P.Y, Origin.Z};
		case PixelPlane::XZ: return {Origin.X + P.X, Origin.Y, Origin.Z + P.Y};
		case PixelPlane::YZ: return {Origin.X, Origin.Y + P.X, Origin.Z + P.Y};
		}
		throw std::invalid_argument("[PixelGrid:Plane] Expected XY, XZ or YZ");
	}

	Cell PixelGrid::ToCell(Pixel P) const {
		if (!Contains(P)) throw std::out_of_range("[PixelGrid:Bounds] Pixel outside the view");
		return Map(P);
	}

	std::optional<Pixel> PixelGrid::FromCell(Cell P) const {
		if (!ValidCell(P)) return {};
		const Pixel Local{Plane == PixelPlane::YZ ? P.Y - Origin.Y : P.X - Origin.X,
						  Plane == PixelPlane::XY ? P.Y - Origin.Y : P.Z - Origin.Z};
		if (!Contains(Local) || Map(Local) != P) return {};
		return Local;
	}

	Region PixelGrid::Bounds(Pixel Min, Pixel End) const {
		if (!Contains(Min) || End.X <= Min.X || End.Y <= Min.Y || End.X > Size.X || End.Y > Size.Y)
			throw std::out_of_range("[PixelGrid:Bounds] Expected a nonempty half-open rectangle inside the view");
		const auto Last = Map({End.X - 1, End.Y - 1});
		return {Map(Min), {Last.X + 1, Last.Y + 1, Last.Z + 1}};
	}

	Transfer PixelGrid::TransferRegion(Pixel Min, Pixel End, Pixel Destination, bool Move) const {
		const auto Source = Bounds(Min, End);
		const auto Target = ToCell(Destination);
		if (End.X - Min.X > Size.X - Destination.X || End.Y - Min.Y > Size.Y - Destination.Y)
			throw std::out_of_range("[PixelGrid:Bounds] Transfer destination extends outside the view");
		return {Source, Target, Move};
	}

	std::vector<Write> PixelGrid::Line(Pixel A, Pixel B, Block Ink) const {
		(void)ToCell(A);
		(void)ToCell(B);
		const bool Steep = std::abs(B.Y - A.Y) > std::abs(B.X - A.X);
		if (Steep) {
			std::swap(A.X, A.Y);
			std::swap(B.X, B.Y);
		}
		if (A.X > B.X) std::swap(A, B);
		const auto Length = B.X - A.X;
		const auto Point = [Steep](int X, int Y) { return Steep ? Pixel{Y, X} : Pixel{X, Y}; };

		// Interpolate in canonical major-axis order, rounding exact halves toward
		// the larger minor coordinate. A stroke and its reverse cover identical cells.
		std::vector<Write> Runs;
		int Start = A.X, Row = A.Y;
		for (int I = 1; I <= Length; ++I) {
			const auto Numerator = std::int64_t(Length - I) * A.Y + std::int64_t(I) * B.Y;
			const int Next = static_cast<int>((Numerator + Length / 2) / Length);
			if (Next == Row) continue;
			Runs.push_back({Bounds(Point(Start, Row), Point(A.X + I, Row + 1)), Ink});
			Start = A.X + I;
			Row = Next;
		}
		Runs.push_back({Bounds(Point(Start, Row), Point(B.X + 1, Row + 1)), Ink});
		return Runs;
	}

	std::vector<Write> PixelGrid::Outline(Pixel Min, Pixel End, Block Ink) const {
		const auto Whole = Bounds(Min, End);
		if (End.X - Min.X <= 2 || End.Y - Min.Y <= 2) return {{Whole, Ink}};
		return {{Bounds(Min, {End.X, Min.Y + 1}), Ink},
				{Bounds({Min.X, End.Y - 1}, End), Ink},
				{Bounds({Min.X, Min.Y + 1}, {Min.X + 1, End.Y - 1}), Ink},
				{Bounds({End.X - 1, Min.Y + 1}, {End.X, End.Y - 1}), Ink}};
	}

	std::vector<Write> PixelGrid::Circle(Pixel Center, int Radius, Block Ink, bool Filled) const {
		if (!Contains(Center) || Radius < 0 || Radius > Center.X || Radius > Center.Y ||
			Radius >= Size.X - Center.X || Radius >= Size.Y - Center.Y)
			throw std::out_of_range("[PixelGrid:Bounds] Circle must fit inside the view");

		// The area limit bounds Radius to 90. Trace one quadrant using integer
		// distances. The outline contains disk pixels with an outside face neighbor.
		std::vector<Write> Runs;
		const auto Span = [&](int Left, int Right, int Y) {
			Runs.push_back({Bounds({Center.X + Left, Y}, {Center.X + Right + 1, Y + 1}), Ink});
		};
		int Width = Radius;
		for (int Y = 0; Y <= Radius; ++Y) {
			int Next = Width;
			while (Next >= 0 && Next * Next + (Y + 1) * (Y + 1) > Radius * Radius) --Next;
			const int Inner = std::min(Width - 1, Next);
			const auto Row = [&](int V) {
				if (Filled || Inner < 0) Span(-Width, Width, V);
				else {
					Span(-Width, -Inner - 1, V);
					Span(Inner + 1, Width, V);
				}
			};
			Row(Center.Y + Y);
			if (Y) Row(Center.Y - Y);
			Width = Next;
		}
		return Runs;
	}

	PackedWrite PixelGrid::Flood(const Field &Source, Pixel Seed, Block Ink, bool Diagonal) const {
		(void)ToCell(Seed);
		PackedWrite Patch{Bounds()};
		Patch.Values.reserve(Volume(Patch.Destination));
		for (int Y = 0; Y < Size.Y; ++Y)
			for (int X = 0; X < Size.X; ++X) Patch.Values.push_back(Source.Get(Map({X, Y})));
		const auto At = [&](int X, int Y) -> Block & { return Patch.Values[Y * Size.X + X]; };
		const auto Target = At(Seed.X, Seed.Y);
		if (Target == Ink) return Patch;

		// Mark horizontal spans as soon as they are discovered. Even checkerboards
		// enqueue each filled pixel at most once. The field stays immutable.
		struct Span { int First, Last, Y; };
		std::vector<Span> Pending;
		const auto Paint = [&](int X, int Y) {
			int First = X, Last = X;
			while (First && At(First - 1, Y) == Target) --First;
			while (Last + 1 < Size.X && At(Last + 1, Y) == Target) ++Last;
			std::fill_n(&At(First, Y), Last - First + 1, Ink);
			Pending.push_back({First, Last, Y});
			return Last;
		};
		Paint(Seed.X, Seed.Y);
		while (!Pending.empty()) {
			const auto Row = Pending.back();
			Pending.pop_back();
			for (int Y : {Row.Y - 1, Row.Y + 1}) {
				if (Y < 0 || Y >= Size.Y) continue;
				const auto Last = std::min(Size.X - 1, Row.Last + int(Diagonal));
				for (int X = std::max(0, Row.First - int(Diagonal)); X <= Last; ++X)
					if (At(X, Y) == Target) X = Paint(X, Y);
			}
		}
		return Patch;
	}
}
