#pragma once

#include "render/sdl/SDLMaterialMips.hpp"

#include <bit>
#include <cmath>
#include <optional>

namespace gargantuan {

	struct SDLAlphaCoverageKey {
		std::uint32_t CutoffBits = 0;
		std::uint32_t FactorBits = 0;
		bool Srgb = false;
		std::uint8_t WrapU = 0, WrapV = 0;
		bool operator==(const SDLAlphaCoverageKey &) const = default;

		static std::optional<SDLAlphaCoverageKey> Make(float Cutoff, float Factor, bool Color,
			std::uint8_t WrapU = 0, std::uint8_t WrapV = 0) {
			if (!std::isfinite(Cutoff) || !std::isfinite(Factor) || Cutoff <= 0.0f || Cutoff > 1.0f ||
				Factor <= 0.0f || Factor > 1.0f || Factor < Cutoff || WrapU > 2 || WrapV > 2) return std::nullopt;
			return SDLAlphaCoverageKey{std::bit_cast<std::uint32_t>(Cutoff), std::bit_cast<std::uint32_t>(Factor), Color, WrapU, WrapV};
		}

		[[nodiscard]] std::uint32_t MinimumPassingByte() const {
			const auto Cutoff = std::bit_cast<float>(CutoffBits), Factor = std::bit_cast<float>(FactorBits);
			for (std::uint32_t Byte = 0; Byte < 256; ++Byte)
				if (static_cast<float>(Byte) / 255.0f * Factor >= Cutoff) return Byte;
			return 256;
		}
	};

	struct SDLAlphaCoveragePreparation {
		enum class Phase { BaseHistogram, Reference, LevelHistogram, Apply, Validate, Complete };
		Phase Stage = Phase::BaseHistogram;
		std::uint32_t Cursor = 0;
		std::uint32_t Level = 1;
		std::uint32_t BasePassing = 0;
		std::uint32_t Scale = 65536;
		std::uint32_t ValidLevels = 1, AdjustedLevels = 0;
		std::uint32_t ReferenceSamples = 0, ReferencePassing = 0, ValidationPassing = 0;
		std::uint32_t BilinearSamples = 0, SampleRead = 0;
		double SampleAlpha = 0;
		std::array<std::uint32_t, 256> Histogram{};
		std::array<std::uint32_t, 32> LevelScales{};
	};

	inline bool IsFilteredCoverageValid(std::uint32_t Passing, std::uint32_t Samples,
		std::uint32_t ReferencePassing, std::uint32_t ReferenceSamples) {
		if (!Samples || !ReferenceSamples || (ReferencePassing && !Passing)) return false;
		const auto Actual = static_cast<std::uint64_t>(Passing) * ReferenceSamples;
		const auto Target = static_cast<std::uint64_t>(ReferencePassing) * Samples;
		const auto Error = Actual > Target ? Actual - Target : Target - Actual;
		// Both declared error budgets must hold: <=.03 absolute and <=20% relative.
		return Error * 100 <= static_cast<std::uint64_t>(Samples) * ReferenceSamples * 3 && Error * 5 <= Target;
	}

	inline std::uint32_t CoverageStratumHash(std::uint32_t Value) {
		Value ^= Value >> 16; Value *= 0x7feb352du;
		Value ^= Value >> 15; Value *= 0x846ca68bu;
		return Value ^ (Value >> 16);
	}

	// Resumable four-read bilinear sample. Stratify large references into at most
	//128x128 cells; coarse validation uses a dense4x4 subtexel grid per texel.
	inline bool AdvanceCoverageSample(std::span<const std::uint8_t> Pixels, const SDLMaterialMipLevel &Level,
		const SDLAlphaCoverageKey &Key, SDLAlphaCoveragePreparation &Work, bool Reference, std::uint32_t &Visits) {
		const auto GridX = std::min(128u, Level.Width * 4), GridY = std::min(128u, Level.Height * 4);
		const auto X = Work.Cursor % GridX, Y = Work.Cursor / GridX;
		const bool Stratified = Reference && (Level.Width > 32 || Level.Height > 32);
		const auto Hash = CoverageStratumHash((X + 1) * 0x9e3779b9u ^ (Y + 1) * 0x85ebca6bu);
		const auto JitterX = Stratified ? ((Hash & 65535u) + .5) / 65536.0 : .5;
		const auto JitterY = Stratified ? ((CoverageStratumHash(Hash ^ 0x68bc21ebu) & 65535u) + .5) / 65536.0 : .5;
		const auto PixelX = (X + JitterX) * Level.Width / GridX - .5;
		const auto PixelY = (Y + JitterY) * Level.Height / GridY - .5;
		const auto LowX = static_cast<int>(std::floor(PixelX)), LowY = static_cast<int>(std::floor(PixelY));
		const auto WeightX = PixelX - LowX, WeightY = PixelY - LowY;
		const auto Address = [](int Pixel, std::uint32_t Size, std::uint8_t Wrap) {
			const auto Extent = static_cast<int>(Size);
			if (Wrap == 2) return std::clamp(Pixel, 0, Extent - 1);
			if (Wrap == 1) {
				const auto P = (Pixel % (Extent * 2) + Extent * 2) % (Extent * 2);
				return P < Extent ? P : Extent * 2 - 1 - P;
			}
			return (Pixel % Extent + Extent) % Extent;
		};
		while (Work.SampleRead < 4 && Visits) {
			const bool Right = (Work.SampleRead & 1) != 0, Bottom = Work.SampleRead >= 2;
			const auto AtX = Address(LowX + Right, Level.Width, Key.WrapU);
			const auto AtY = Address(LowY + Bottom, Level.Height, Key.WrapV);
			Work.SampleAlpha += Pixels[Level.Offset + (AtY * Level.Width + AtX) * 4 + 3] *
				(Right ? WeightX : 1 - WeightX) * (Bottom ? WeightY : 1 - WeightY);
			++Work.SampleRead; --Visits;
		}
		if (Work.SampleRead < 4) return false;
		const bool Passing = static_cast<float>(Work.SampleAlpha / 255.0) * std::bit_cast<float>(Key.FactorBits) >=
			std::bit_cast<float>(Key.CutoffBits);
		if (Reference) Work.ReferencePassing += Passing; else Work.ValidationPassing += Passing;
		Work.SampleRead = 0; Work.SampleAlpha = 0; ++Work.Cursor; ++Work.BilinearSamples;
		return true;
	}

	inline std::uint8_t ScaleCoverageAlpha(std::uint8_t Alpha, std::uint32_t Scale) {
		return static_cast<std::uint8_t>(std::min<std::uint64_t>(255,
			(static_cast<std::uint64_t>(Alpha) * Scale + 32768) >> 16));
	}

	inline std::uint32_t SelectCoverageScale(const std::array<std::uint32_t, 256> &Histogram,
		std::uint32_t PassingByte, std::uint32_t BasePassing, std::uint32_t BasePixels, std::uint32_t Pixels) {
		std::array<std::uint32_t, 257> Suffix{};
		for (unsigned Byte = 256; Byte-- > 0;) Suffix[Byte] = Suffix[Byte + 1] + Histogram[Byte];
		const auto Target = static_cast<std::uint64_t>(BasePassing) * Pixels;
		std::uint64_t BestError = UINT64_MAX;
		std::uint32_t BestCount = UINT32_MAX, Best = 65536;
		const auto Consider = [&](std::uint32_t Scale) {
			const auto Numerator = PassingByte * 65536u - 32768u;
			const auto First = Scale ? std::min(256u, (Numerator + Scale - 1) / Scale) : 256u;
			const auto Count = Suffix[First];
			const auto Value = static_cast<std::uint64_t>(Count) * BasePixels;
			const auto Error = Value > Target ? Value - Target : Target - Value;
			const auto Distance = Scale > 65536 ? Scale - 65536 : 65536 - Scale;
			const auto BestDistance = Best > 65536 ? Best - 65536 : 65536 - Best;
			if (Error < BestError || (Error == BestError && (Count < BestCount ||
				(Count == BestCount && Distance < BestDistance)))) {
				BestError = Error; BestCount = Count; Best = Scale;
			}
		};
		Consider(65536); Consider(0);
		const auto Numerator = PassingByte * 65536u - 32768u;
		for (std::uint32_t Byte = 1; Byte < 256; ++Byte) Consider((Numerator + Byte - 1) / Byte);
		return Best;
	}

	// The ordinary chain must be fully built first. Each visit is budgeted; no
	// upload may observe this candidate until the complete adjustment succeeds.
	inline bool AdvanceAlphaCoverageMips(std::span<std::uint8_t> Pixels, const SDLMaterialMipLayout &Layout,
		const SDLAlphaCoverageKey &Key, SDLAlphaCoveragePreparation &Work, std::uint32_t &Visits) {
		if (!Layout.Count || Pixels.size() != Layout.Bytes) return false;
		const auto PassingByte = Key.MinimumPassingByte();
		if (PassingByte == 0 || PassingByte > 255) return false;
		const auto BasePixels = Layout.Levels[0].Width * Layout.Levels[0].Height;
		while (Work.Stage != SDLAlphaCoveragePreparation::Phase::Complete) {
			if (Work.Stage != SDLAlphaCoveragePreparation::Phase::BaseHistogram &&
				Work.Stage != SDLAlphaCoveragePreparation::Phase::Reference && Work.Level >= Layout.Count) {
				Work.Stage = SDLAlphaCoveragePreparation::Phase::Complete;
				break;
			}
			if (Work.Stage == SDLAlphaCoveragePreparation::Phase::Reference || Work.Stage == SDLAlphaCoveragePreparation::Phase::Validate) {
				const bool Reference = Work.Stage == SDLAlphaCoveragePreparation::Phase::Reference;
				const auto &Level = Layout.Levels[Reference ? 0 : Work.Level];
				const auto Samples = std::min(128u, Level.Width * 4) * std::min(128u, Level.Height * 4);
				if (Work.Cursor > Samples) return false;
				while (Work.Cursor < Samples)
					if (!AdvanceCoverageSample(Pixels, Level, Key, Work, Reference, Visits)) return true;
				Work.Cursor = 0;
				if (Reference) {
					Work.ReferenceSamples = Samples;
					// A stratified reference can miss exceptionally sparse support.
					// Retain base sampling instead of declaring that support empty.
					if (Work.BasePassing && !Work.ReferencePassing) { Work.Stage = SDLAlphaCoveragePreparation::Phase::Complete; break; }
				} else {
					if (!IsFilteredCoverageValid(Work.ValidationPassing, Samples, Work.ReferencePassing, Work.ReferenceSamples)) {
						Work.Stage = SDLAlphaCoveragePreparation::Phase::Complete; break;
					}
					Work.ValidLevels = ++Work.Level;
					Work.Histogram.fill(0); Work.ValidationPassing = 0;
				}
				Work.Stage = SDLAlphaCoveragePreparation::Phase::LevelHistogram;
				continue;
			}
			const bool Base = Work.Stage == SDLAlphaCoveragePreparation::Phase::BaseHistogram;
			const auto &Level = Layout.Levels[Base ? 0 : Work.Level];
			const auto Count = Level.Width * Level.Height;
			if (Work.Cursor > Count) return false;
			const auto End = Work.Cursor + std::min(Visits, Count - Work.Cursor);
			for (; Work.Cursor < End; ++Work.Cursor) {
				auto &Alpha = Pixels[Level.Offset + Work.Cursor * 4 + 3];
				if (Base) Work.BasePassing += Alpha >= PassingByte;
				else if (Work.Stage == SDLAlphaCoveragePreparation::Phase::LevelHistogram) ++Work.Histogram[Alpha];
				else Alpha = ScaleCoverageAlpha(Alpha, Work.Scale);
				--Visits;
			}
			if (Work.Cursor != Count) return true;
			Work.Cursor = 0;
			if (Base) Work.Stage = Layout.Count == 1 ? SDLAlphaCoveragePreparation::Phase::Complete : SDLAlphaCoveragePreparation::Phase::Reference;
			else if (Work.Stage == SDLAlphaCoveragePreparation::Phase::LevelHistogram) {
				Work.Scale = SelectCoverageScale(Work.Histogram, PassingByte, Work.BasePassing, BasePixels, Count);
				Work.LevelScales[Work.Level] = Work.Scale;
				Work.Stage = SDLAlphaCoveragePreparation::Phase::Apply;
			} else {
				Work.AdjustedLevels = Work.Level;
				if (Level.Width <= 32 && Level.Height <= 32) Work.Stage = SDLAlphaCoveragePreparation::Phase::Validate;
				else {
					Work.ValidLevels = ++Work.Level; Work.Histogram.fill(0);
					Work.Stage = SDLAlphaCoveragePreparation::Phase::LevelHistogram;
				}
			}
			if (!Visits) break;
		}
		return true;
	}
}
