// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "../../src/blockgrid/PixelGrid.hpp"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <random>
#include <stdexcept>

namespace {
	using namespace gargantuan::blockgrid;
	constexpr Block Ink{Brick, 7};

	void Check(bool Condition, const char *Message) {
		if (!Condition) throw std::runtime_error(Message);
	}

	// Inspect the actual cells in every emitted 3D rectangle. No shape may
	// charge twice for the same pixel or touch a neighboring layer.
	std::vector<bool> Covered(const PixelGrid &Canvas, const std::vector<Write> &Runs) {
		const auto Size = Canvas.GetSize();
		std::vector<bool> Result(Size.X * Size.Y);
		Check(Runs.size() <= MaximumCommands, "too many commands");
		std::size_t Visits = 0;
		for (const auto &[R, Value] : Runs) {
			Check(Value == Ink, "ink or orientation changed");
			Visits += Volume(R, MaximumEditVisits - Visits);
			for (int Z = R.Min.Z; Z < R.MaxExclusive.Z; ++Z)
				for (int Y = R.Min.Y; Y < R.MaxExclusive.Y; ++Y)
					for (int X = R.Min.X; X < R.MaxExclusive.X; ++X) {
						const auto P = Canvas.FromCell({X, Y, Z});
						Check(P.has_value(), "off-plane write");
						const auto I = P->Y * Size.X + P->X;
						Check(!Result[I], "duplicate coverage");
						Result[I] = true;
					}
		}
		return Result;
	}

	void TileCoverage(PixelPlane Plane) {
		const Pixel Size{523, 263}, Extent{127, 65};
		const PixelTiles Map({-832, -567, -317}, Size, Extent, Plane);
		const auto Count = Map.GetTileCount();
		Check(Count == Pixel{5, 5}, "rounded tile count");
		std::size_t Total = 0;
		for (int Y = 0; Y < Count.Y; ++Y) for (int X = 0; X < Count.X; ++X) {
			const auto Tile = Map.GetTile({X, Y});
			Total += Volume(Tile.Bounds());
			for (int V = 0; V < Tile.GetSize().Y; ++V) for (int U = 0; U < Tile.GetSize().X; ++U) {
				const Pixel P{X * Extent.X + U, Y * Extent.Y + V};
				const auto Cell = Tile.ToCell({U,V});
				Check(Map.TileIndex(P) == Pixel{X,Y} && Map.WithinTile(P) == Pixel{U,V}, "wrong tile address");
				Check(Map.ToCell(P) == Cell && Map.FromCell(Cell) == P, "tile and layout disagree");
			}
		}
		Check(Total == std::size_t(Size.X * Size.Y), "tile coverage has gaps or overlaps");
	}

	void Lines(PixelPlane Plane) {
		constexpr int Width = 11, Height = 9, Count = Width * Height;
		const PixelGrid Canvas({-8, -1, -7}, {Width, Height}, Plane);
		for (int I = 0; I < Count; ++I) for (int J = 0; J < Count; ++J) {
			const Pixel A{I % Width, I / Width}, B{J % Width, J / Width};
			const auto Actual = Covered(Canvas, Canvas.Line(A, B, Ink));
			const auto Reverse = Covered(Canvas, Canvas.Line(B, A, Ink));
			Check(Actual == Reverse, "line reversal changed coverage");
			const int DX = B.X - A.X, DY = B.Y - A.Y;
			const int Length = std::max(std::abs(DX), std::abs(DY));
			// Independent point test using signed distance to the infinite line in
			// minor-axis units, restricted to the endpoint bounding rectangle.
			for (int K = 0; K < Count; ++K) {
				const int X = K % Width, Y = K / Width;
				const int Cross = DX * (Y - A.Y) - DY * (X - A.X);
				const int Signed = std::abs(DX) >= std::abs(DY) ? (DX < 0 ? -Cross : Cross) : (DY < 0 ? Cross : -Cross);
				const bool Inside = (X - A.X) * (X - B.X) <= 0 && (Y - A.Y) * (Y - B.Y) <= 0;
				const bool Expected = Length ? Inside && -Length < 2 * Signed && 2 * Signed <= Length : K == I;
				Check(Actual[K] == Expected, "line disagrees with distance oracle");
			}
		}
		const PixelGrid Long({-16000, -16000, -16000}, {32768, 1}, Plane);
		const auto Edge = Long.Line({32767, 0}, {}, Ink);
		Check(Edge.size() == 1 && Volume(Edge[0].Bounds) == MaximumEditVisits, "long stroke was not coalesced");
	}

	void Shapes(PixelPlane Plane) {
		const PixelGrid Canvas({-7, -12, -1}, {181, 181}, Plane);
		for (int R = 0; R <= 90; ++R) {
			const auto Solid = Covered(Canvas, Canvas.Circle({90, 90}, R, Ink, true));
			const auto Ring = Covered(Canvas, Canvas.Circle({90, 90}, R, Ink, false));
			for (int Y = -90; Y <= 90; ++Y) for (int X = -90; X <= 90; ++X) {
				const int I = (Y + 90) * 181 + X + 90;
				const int D = X * X + Y * Y;
				const int Furthest = D + 2 * std::max(std::abs(X), std::abs(Y)) + 1;
				Check(Solid[I] == (D <= R * R), "incorrect disk");
				Check(Ring[I] == (D <= R * R && Furthest > R * R), "incorrect outline");
			}
		}
		const PixelGrid Small({-9, 1, -1}, {10, 7}, Plane);
		for (int W = 1; W <= 9; ++W) for (int H = 1; H <= 5; ++H) {
			const auto Actual = Covered(Small, Small.Outline({1, 2}, {1 + W, 2 + H}, Ink));
			for (int Y = 0; Y < 7; ++Y) for (int X = 0; X < 10; ++X) {
				const bool Inside = X >= 1 && X <= W && Y >= 2 && Y <= 1 + H;
				Check(Actual[Y * 10 + X] == (Inside && (X == 1 || X == W || Y == 2 || Y == 1 + H)), "incorrect rectangle");
			}
		}
	}

	// A dense test-only model uses a queue of individual pixels, independent of
	// horizontal spans, BlockGrid leaf layout and its semantic patch planner.
	void ReferenceFill(std::vector<Block> &Image, Pixel Size, int Seed, Block Replacement, bool Diagonal) {
		const auto Target = Image[Seed];
		if (Replacement == Target) return;
		std::vector<int> Queue{Seed};
		Image[Seed] = Replacement;
		for (std::size_t I = 0; I < Queue.size(); ++I) {
			const int X = Queue[I] % Size.X, Y = Queue[I] / Size.X;
			for (int V = -1; V <= 1; ++V) for (int U = -1; U <= 1; ++U) {
				if (!Diagonal && U && V) continue;
				if (X + U < 0 || X + U >= Size.X || Y + V < 0 || Y + V >= Size.Y) continue;
				const int Next = (Y + V) * Size.X + X + U;
				if (Image[Next] != Target) continue;
				Image[Next] = Replacement;
				Queue.push_back(Next);
			}
		}
	}

	void Incremental(const Field &Source, const PixelGrid &Canvas, Pixel Seed, Block Brush, bool Diagonal,
					 const std::vector<Block> &Expected, unsigned Budget) {
		const auto Size = Canvas.GetSize();
		PixelFlood Job(Canvas, Seed, Brush, Diagonal);
		std::size_t Work = 0, Changed = 0;
		while (!Job.Ready()) {
			const auto Slice = Job.Step(Source, Budget);
			Work += Slice;
			Check(Slice && Slice <= Budget && Work <= 2 * Expected.size(), "fill exceeded bounded work");
		}
		Check(Job.Step(Source, 1) == 0 && Job.Visits() == Expected.size(), "ready job did additional work");
		Field Result = Source;
		const auto Reported = Job.Changed();
		const auto OperationList = std::move(Job).Finish();
		Check(!OperationList.empty() && OperationList.size() <= MaximumCommands, "invalid flood command count");
		const auto Applied = Result.ApplyOperations(OperationList);
		for (int I = 0; I < Size.X * Size.Y; ++I) {
			const auto Cell = Canvas.ToCell({I % Size.X, I / Size.X});
			Changed += Source.Get(Cell) != Expected[I];
			Check(Result.Get(Cell) == Expected[I], "incremental fill differs from queue oracle");
		}
		Check(Changed == Reported && Applied == bool(Changed), "incremental fill count or no-op");
	}

	void Fills(PixelPlane Plane) {
		constexpr Pixel Size{23, 15};
		const PixelGrid Canvas({-13, -9, -17}, Size, Plane);
		std::mt19937 Random(0x5049584c);
		constexpr Block Palette[]{{}, {Stone}, {Stone, 1}, {Brick, 2}, Ink};
		auto Color = [&] { return Palette[Random() % std::size(Palette)]; };
		std::vector<Block> Model(Size.X * Size.Y);
		Field Live;
		for (int Step = 0; Step < 240; ++Step) {
			if (Step % 12 == 0) {
				std::generate(Model.begin(), Model.end(), Color);
				const Operation Reset[]{PackedWrite{Canvas.Bounds(), Model}};
				(void)Live.ApplyOperations(Reset);
			}
			const int Seed = int(Random() % Model.size());
			const auto Brush = Color();
			const bool Diagonal = Random() % 2;
			auto Patch = Canvas.Flood(Live, {Seed % Size.X, Seed / Size.X}, Brush, Diagonal);
			const auto Before = Model;
			ReferenceFill(Model, Size, Seed, Brush, Diagonal);
			Check(Patch.Values == Model && Patch.Destination == Canvas.Bounds(), "fill disagrees with queue oracle");
			Incremental(Live, Canvas, {Seed % Size.X, Seed / Size.X}, Brush, Diagonal, Model, 1 + Step % 37);
			const Operation Paint[]{std::move(Patch)};
			Check(Live.ApplyOperations(Paint) == (Before != Model), "incorrect no-op result");
			for (int I = 0; I < Size.X * Size.Y; ++I)
				Check(Live.Get(Canvas.ToCell({I % Size.X, I / Size.X})) == Model[I], "wrong packed axis order");
		}
		const PixelGrid Large({-1, -1, -1}, {256, 128}, Plane);
		std::vector<Block> Checker(MaximumEditVisits);
		for (int I = 0; I < 32768; ++I) if ((I + I / 256) % 2) Checker[I] = {Stone};
		const Operation Seed[]{PackedWrite{Large.Bounds(), Checker}};
		Field Full;
		Check(Full.ApplyOperations(Seed), "checkerboard setup");
		ReferenceFill(Checker, Large.GetSize(), 0, Ink, true);
		Check(Large.Flood(Full, {}, Ink, true).Values == Checker, "maximum diagonal fill");
		Incremental(Full, Large, {}, Ink, true, Checker, 113);
		const PixelGrid Long({-1024, 9, 17}, {32768, 1}, Plane);
		Incremental({}, Long, {32767, 0}, Ink, false, std::vector<Block>(32768, Ink), 1);
		Field Ring;
		const auto Outline = Large.Outline({}, Large.GetSize(), {Brick});
		Check(Ring.Apply(Outline), "sparse perimeter setup");
		std::vector<Block> Perimeter(32768);
		for (int I = 0; I < 32768; ++I)
			if (!(I % 256) || I % 256 == 255 || I < 256 || I >= 32768 - 256) Perimeter[I] = Ink;
		Incremental(Ring, Large, {}, Ink, false, Perimeter, 127);
	}
}

int main() try {
	for (const auto Plane : {PixelPlane::XY, PixelPlane::XZ, PixelPlane::YZ}) {
		TileCoverage(Plane);
		Lines(Plane);
		Shapes(Plane);
		Fills(Plane);
	}
	std::cout << "[PixelGrid:Raster] All planes, 9801 endpoint pairs, 91 radii and 240 seeded edits per plane passed\n";
	return 0;
} catch (const std::exception &Error) {
	std::cerr << "[PixelGrid:Raster] " << Error.what() << '\n';
	return 1;
}
