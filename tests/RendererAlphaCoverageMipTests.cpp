#include "render/sdl/SDLAlphaCoverageMips.hpp"

#include <iostream>
#include <stdexcept>

namespace {
	using namespace gargantuan;
	void Check(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); }

	std::vector<std::uint8_t> Source() {
		std::vector<std::uint8_t> Pixels(8 * 8 * 4);
		for (unsigned Pixel = 0; Pixel < 64; ++Pixel) {
			Pixels[Pixel * 4] = static_cast<std::uint8_t>(Pixel * 3);
			Pixels[Pixel * 4 + 1] = 117;
			Pixels[Pixel * 4 + 2] = 201;
		}
		// Thin antialiased support: every source-covered sample passes .5 but
		// averaging reduces every occupied 2x2 block below the cutoff.
		for (unsigned Block = 0; Block < 6; ++Block) {
			const auto X = (Block % 4) * 2, Y = (Block / 4) * 2;
			const auto Count = Block < 4 ? 2u : 3u;
			for (unsigned At = 0; At < Count; ++At) Pixels[((Y + At / 2) * 8 + X + At % 2) * 4 + 3] = 129;
		}
		return Pixels;
	}

	std::vector<std::uint8_t> Derive(const std::vector<std::uint8_t> &Source, const SDLMaterialMipLayout &Layout,
		const SDLAlphaCoverageKey &Key, std::uint32_t Chunk, SDLAlphaCoveragePreparation &Work) {
		std::vector<std::uint8_t> Pixels(Layout.Bytes);
		Check(BuildMaterialMipPixels(Pixels, Source, Layout, Key.Srgb), "ordinary reference must build");
		std::uint32_t Visits = 0;
		while (Work.Stage != SDLAlphaCoveragePreparation::Phase::Complete) {
			auto Budget = Chunk;
			Check(AdvanceAlphaCoverageMips(Pixels, Layout, Key, Work, Budget), "coverage preparation must advance");
			Visits += Chunk - Budget;
		}
		const auto BasePixels = Layout.Levels[0].Width * Layout.Levels[0].Height;
		std::uint32_t AdjustedPixels = 0;
		for (unsigned Level = 1; Level <= Work.AdjustedLevels; ++Level)
			AdjustedPixels += Layout.Levels[Level].Width * Layout.Levels[Level].Height;
		Check(Visits == BasePixels + AdjustedPixels * 2 + Work.BilinearSamples * 4,
			"every histogram/application visit and each of four bilinear texel reads must be charged");
		return Pixels;
	}

	unsigned Passing(const std::vector<std::uint8_t> &Pixels, const SDLMaterialMipLevel &Level, unsigned Threshold) {
		unsigned Count = 0;
		for (unsigned At = 0; At < Level.Width * Level.Height; ++At) Count += Pixels[Level.Offset + At * 4 + 3] >= Threshold;
		return Count;
	}

	void CheckCoverageAndImmutability() {
		const auto Input = Source(), Original = Input;
		const auto Layout = *GetMaterialMipLayout(8, 8, 1024);
		const auto Key = *SDLAlphaCoverageKey::Make(.5f, 1.0f, true);
		Check(Key.MinimumPassingByte() == 128, ".5 threshold byte must match the actual >= alpha predicate");
		std::vector<std::uint8_t> Ordinary(Layout.Bytes);
		Check(BuildMaterialMipPixels(Ordinary, Input, Layout, true), "ordinary source chain must build");
		Check(Passing(Ordinary, Layout.Levels[1], 128) == 0, "fixture must reproduce naive alpha coverage loss");
		SDLAlphaCoveragePreparation Work;
		const auto Result = Derive(Input, Layout, Key, 7, Work);
		std::array<std::uint32_t,256> Histogram{};
		for (unsigned At = 0; At < 16; ++At) ++Histogram[Ordinary[Layout.Levels[1].Offset + At*4 + 3]];
		const auto Scale = SelectCoverageScale(Histogram, 128, 14, 64, 16);
		unsigned Count = 0;
		for (unsigned Byte = 0; Byte < 256; ++Byte) if (ScaleCoverageAlpha(Byte, Scale) >= 128) Count += Histogram[Byte];
		Check(Count == 2, "coverage must choose two attainable samples over the farther six-sample threshold group");
		Check(Work.ValidLevels == 1,
			"antialiased support missed by the finite bilinear reference must conservatively retain base sampling");
		Check(Passing(Result, Layout.Levels[Layout.Count - 1], 128) == 0,
			"a final one-texel level must prefer zero to unjustified full coverage for a sparse source");
		Check(Input == Original && std::ranges::equal(Input, std::span(Result).first(Input.size())),
			"source and level-zero bytes must stay exact");
		for (std::size_t At = 0; At < Result.size(); ++At) {
			if (At % 4 != 3) Check(Result[At] == Ordinary[At], "coverage must never rewrite RGB");
			else if (Ordinary[At] == 0) Check(Result[At] == 0, "coverage must never resurrect zero alpha");
		}
		for (unsigned Level = 1; Level < Layout.Count; ++Level)
			Check(Work.LevelScales[Level] <= 255u * 65536u, "coverage scale must remain finite and bounded");
	}

	void CheckBudgetAndTint() {
		const auto Input = Source();
		const auto Layout = *GetMaterialMipLayout(8, 8, 1024);
		const auto Key = *SDLAlphaCoverageKey::Make(.5f, 1.0f, false);
		SDLAlphaCoveragePreparation WholeWork;
		const auto Whole = Derive(Input, Layout, Key, UINT32_MAX, WholeWork);
		for (const auto Chunk : {1u, 3u, 17u, 64u}) {
			SDLAlphaCoveragePreparation Work;
			Check(Derive(Input, Layout, Key, Chunk, Work) == Whole,
				"incremental coverage work must equal complete work across stage/level boundaries");
		}
		const auto Tinted = *SDLAlphaCoverageKey::Make(.5f, .5f, false);
		Check(Tinted != Key && Tinted.MinimumPassingByte() == 255,
			"final constant alpha must distinguish derivative identities and threshold targets");
		SDLAlphaCoveragePreparation Work;
		const auto TintResult = Derive(Input, Layout, Tinted, 13, Work);
		for (unsigned Level = 1; Level < Layout.Count; ++Level)
			Check(Passing(TintResult, Layout.Levels[Level], 255) == 0, "tinted all-discard source must remain discarded");
		std::vector<std::uint8_t> Pixels(Layout.Bytes);
		Check(BuildMaterialMipPixels(Pixels, Input, Layout, false), "zero-budget reference must build");
		const auto Before = Pixels; SDLAlphaCoveragePreparation Waiting; std::uint32_t None = 0;
		Check(AdvanceAlphaCoverageMips(Pixels, Layout, Key, Waiting, None) && Pixels == Before && Waiting.Cursor == 0,
			"zero opportunity must not scan or apply pixels");
	}

	void CheckBoundsAndExtents() {
		Check(!SDLAlphaCoverageKey::Make(0, 1, true) && !SDLAlphaCoverageKey::Make(.5f, 0, true) &&
			!SDLAlphaCoverageKey::Make(.8f, .7f, true) &&
			!SDLAlphaCoverageKey::Make(std::numeric_limits<float>::quiet_NaN(), 1, true),
			"trivial/invalid coverage requests must stay on the inexpensive fallback");
		for (const auto Extent : {std::array{5u, 3u}, std::array{1u, 7u}, std::array{1u, 1u}}) {
			const auto Layout = *GetMaterialMipLayout(Extent[0], Extent[1], 1024);
			for (const auto Alpha : {std::uint8_t{0}, std::uint8_t{255}}) {
				std::vector<std::uint8_t> Input(Extent[0] * Extent[1] * 4, Alpha);
				SDLAlphaCoveragePreparation Work;
				const auto Result = Derive(Input, Layout, *SDLAlphaCoverageKey::Make(.37f, .8f, true), 2, Work);
				for (unsigned At = 3; At < Result.size(); At += 4) Check(Result[At] == Alpha, "uniform empty/solid alpha must remain exact");
			}
		}
		SDLAlphaCoveragePreparation Work; std::uint32_t Budget = 12;
		std::array<std::uint8_t, 3> Truncated{};
		Check(!AdvanceAlphaCoverageMips(Truncated, *GetMaterialMipLayout(1, 1, 4),
			*SDLAlphaCoverageKey::Make(.5f, 1, true), Work, Budget), "truncated candidate must be rejected");
	}

	void CheckFilteredTail() {
		Check(IsFilteredCoverageValid(24,100,25,100) && !IsFilteredCoverageValid(21,100,25,100) &&
			!IsFilteredCoverageValid(1,100,2,100) && !IsFilteredCoverageValid(0,100,1,100),
			"absolute .03 and relative20% budgets and nonzero-reference collapse must all be enforced");
		std::vector<std::uint8_t> Input(64*64*4, 0);
		for (unsigned Y=16; Y<48; ++Y) for (unsigned X=16; X<48; ++X) Input[(Y*64+X)*4+3]=255;
		const auto Layout = *GetMaterialMipLayout(64,64,65536);
		const auto Key = *SDLAlphaCoverageKey::Make(.5f,1,true);
		SDLAlphaCoveragePreparation Work;
		const auto Result = Derive(Input,Layout,Key,UINT32_MAX,Work);
		Check(Work.ValidLevels > 1 && Work.ValidLevels < Layout.Count && Work.ReferenceSamples <= 16384,
			"coarse coverage loss must produce a strict, bounded valid mip prefix");
		for (const auto Chunk : {1u,3u,127u}) {
			SDLAlphaCoveragePreparation Incremental;
			Check(Derive(Input,Layout,Key,Chunk,Incremental)==Result && Incremental.ValidLevels==Work.ValidLevels &&
				Incremental.ReferencePassing==Work.ReferencePassing && Incremental.SampleRead==0,
				"four-read sampling must resume deterministically across sub-sample opportunity boundaries");
		}
		Check(SDLAlphaCoverageKey::Make(.5f,1,true,0,0)!=SDLAlphaCoverageKey::Make(.5f,1,true,2,0) &&
			!SDLAlphaCoverageKey::Make(.5f,1,true,3,0), "authored wrap policy must distinguish filtered-view identity");
	}
}

int main() {
	try {
		CheckCoverageAndImmutability(); CheckBudgetAndTint(); CheckBoundsAndExtents(); CheckFilteredTail();
		std::cout << "[Renderer:AlphaCoverageMips] Coverage, identities, immutable base/RGB and bounded incremental work passed\n";
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Renderer:AlphaCoverageMips] " << Error.what() << '\n';
		return 1;
	}
}
