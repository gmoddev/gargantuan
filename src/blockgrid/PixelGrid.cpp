// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "PixelGrid.hpp"

#include <algorithm>
#include <cstdlib>
#include <stdexcept>

namespace gargantuan::blockgrid {
	PixelLayout::PixelLayout(Cell Origin, Pixel Size, PixelPlane Plane) : Origin(Origin), Size(Size), Plane(Plane) {
		if (!ValidCell(Origin) || Size.X <= 0 || Size.Y <= 0 ||
			Size.X > 2 * CoordinateLimit || Size.Y > 2 * CoordinateLimit || !ValidCell(Map({Size.X - 1, Size.Y - 1})))
			throw std::invalid_argument("[PixelGrid:Bounds] Expected a supported origin and positive size");
	}

	PixelGrid::PixelGrid(Cell Origin, Pixel Size, PixelPlane Plane) : PixelLayout(Origin, Size, Plane) {
		(void)Volume(Bounds());
	}

	PixelTiles::PixelTiles(Cell Origin, Pixel Size, Pixel TileSize, PixelPlane Plane)
		: PixelLayout(Origin, Size, Plane), TileSize(TileSize) {
		if (TileSize.X <= 0 || TileSize.Y <= 0 ||
			static_cast<std::size_t>(TileSize.X) > MaximumEditVisits / TileSize.Y)
			throw std::invalid_argument("[PixelGrid:Bounds] Expected a positive tile within the edit limit");
	}

	Pixel PixelTiles::GetTileCount() const {
		return {1 + (Size.X - 1) / TileSize.X, 1 + (Size.Y - 1) / TileSize.Y};
	}

	PixelGrid PixelTiles::GetTile(Pixel Index) const {
		const auto Count = GetTileCount();
		if (Index.X < 0 || Index.Y < 0 || Index.X >= Count.X || Index.Y >= Count.Y)
			throw std::out_of_range("[PixelGrid:Bounds] Tile outside logical view");
		const Pixel Offset{Index.X * TileSize.X, Index.Y * TileSize.Y};
		return {Map(Offset), {std::min(Size.X - Offset.X, TileSize.X), std::min(Size.Y - Offset.Y, TileSize.Y)}, Plane};
	}

	PixelGrid PixelTiles::GetWindow(Pixel Min, Pixel End) const {
		if (!Contains(Min) || End.X <= Min.X || End.Y <= Min.Y || End.X > Size.X || End.Y > Size.Y)
			throw std::out_of_range("[PixelGrid:Bounds] Expected a nonempty window inside the logical view");
		return {Map(Min), {End.X - Min.X, End.Y - Min.Y}, Plane};
	}

	Pixel PixelTiles::TileIndex(Pixel Point) const {
		if (!Contains(Point)) throw std::out_of_range("[PixelGrid:Bounds] Pixel outside logical view");
		return {Point.X / TileSize.X, Point.Y / TileSize.Y};
	}

	Pixel PixelTiles::WithinTile(Pixel Point) const {
		if (!Contains(Point)) throw std::out_of_range("[PixelGrid:Bounds] Pixel outside logical view");
		return {Point.X % TileSize.X, Point.Y % TileSize.Y};
	}

	bool PixelLayout::Contains(Pixel P) const { return P.X >= 0 && P.Y >= 0 && P.X < Size.X && P.Y < Size.Y; }

	Cell PixelLayout::Map(Pixel P) const {
		switch (Plane) {
		case PixelPlane::XY: return {Origin.X + P.X, Origin.Y + P.Y, Origin.Z};
		case PixelPlane::XZ: return {Origin.X + P.X, Origin.Y, Origin.Z + P.Y};
		case PixelPlane::YZ: return {Origin.X, Origin.Y + P.X, Origin.Z + P.Y};
		}
		throw std::invalid_argument("[PixelGrid:Plane] Expected XY, XZ or YZ");
	}

	Cell PixelLayout::ToCell(Pixel P) const {
		if (!Contains(P)) throw std::out_of_range("[PixelGrid:Bounds] Pixel outside the view");
		return Map(P);
	}

	std::optional<Pixel> PixelLayout::FromCell(Cell P) const {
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

	PixelFlood::PixelFlood(PixelGrid Layer, Pixel Seed, Block Ink, bool Diagonal)
		: Layer(Layer), First(Seed), Ink(Ink),
		  Diagonal(Diagonal), Area(Volume(Layer.Bounds())) {
		static_assert(MaximumEditVisits <= 65536);
		(void)Layer.ToCell(Seed);
		Last = {Seed.X + 1, Seed.Y + 1};
		Queue.reserve(Area);
		Enqueue(Seed.Y * Layer.GetSize().X + Seed.X);
	}

	void PixelFlood::Enqueue(int Index) {
		if (!Seen[Index]) {
			Seen.set(Index);
			Queue.push_back(static_cast<std::uint16_t>(Index));
		}
	}

	std::size_t PixelFlood::Step(const Field &Source, std::size_t Budget) {
		if (!Budget || Budget > 1024) throw std::invalid_argument("[PixelGrid:Budget] Expected 1 through 1024");
		const auto Size = Layer.GetSize();
		std::size_t Work = 0;
		while (!Ready() && Work < Budget) {
			++Work;
			if (State == Phase::Sparse) {
				// Sparse stage. The queue contains the boundary too. Only
				// matched entries produce writes, one per distinct pixel.
				const int I = Queue[Head++];
				if (Matched[I]) Commands.emplace_back(Write{
					SingleCell(Layer.ToCell({I % Size.X, I / Size.X})), Ink});
				if (Head == Queue.size()) State = Phase::Ready;
				continue;
			}
			if (State == Phase::Pack) {
				const auto I = static_cast<int>(Patch->Values.size());
				const auto Width = Last.X - First.X;
				const Pixel P{First.X + I % Width, First.Y + I / Width};
				Patch->Values.push_back(Matched[P.Y * Size.X + P.X] ? Ink : Source.Get(Layer.ToCell(P)));
				if (Patch->Values.size() == PatchSize) State = Phase::Ready;
				continue;
			}

			const int I = Queue[Head++];
			const Pixel P{I % Size.X, I / Size.X};
			const auto Value = Source.Get(Layer.ToCell(P));
			if (Head == 1) Target = Value;
			if (Value == Target && Value != Ink) {
				Matched.set(I);
				++Count;
				First = {std::min(First.X, P.X), std::min(First.Y, P.Y)};
				Last = {std::max(Last.X, P.X + 1), std::max(Last.Y, P.Y + 1)};
				if (P.X) Enqueue(I - 1);
				if (P.X + 1 < Size.X) Enqueue(I + 1);
				const auto Row = [&](int Center) {
					Enqueue(Center);
					if (Diagonal && P.X) Enqueue(Center - 1);
					if (Diagonal && P.X + 1 < Size.X) Enqueue(Center + 1);
				};
				if (P.Y) Row(I - Size.X);
				if (P.Y + 1 < Size.Y) Row(I + Size.X);
			}
			if (Head == Queue.size()) {
				const auto Box = Layer.Bounds(First, Last);
				PatchSize = Volume(Box);
				// Even an identical seed goes through the guarded gateway, as a
				// single unchanged cell. A solid rectangle needs no packed buffer.
				if (!Count || Count == PatchSize) {
					State = Phase::Ready;
				} else if (Count <= MaximumCommands && !Source.GetOverrideCount() &&
					Queue.size() < PatchSize && Count * sizeof(Operation) < PatchSize * sizeof(Block)) {
					// A thin perimeter can enclose the entire view. Prefer the
					// sparse form only when both work and storage decrease.
					Commands.reserve(Count);
					Head = 0;
					State = Phase::Sparse;
				} else {
					Patch.emplace(PackedWrite{Box});
					Patch->Values.reserve(PatchSize);
					State = Phase::Pack;
				}
			}
		}
		return Work;
	}

	std::vector<Operation> PixelFlood::Finish() && {
		if (!Ready()) throw std::logic_error("[PixelGrid:Pending] Finish stepping the fill before committing");
		if (Patch) Commands.emplace_back(std::move(*Patch));
		else if (Commands.empty()) Commands.emplace_back(Write{Layer.Bounds(First, Last), Ink});
		return std::move(Commands);
	}
}
