// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "Materials.hpp"

#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>

namespace basin {
	namespace {
		constexpr std::uintmax_t MaxBytes = 4u << 20;

		bool Valid(Address At, int Id) {
			if (At.Y < -32 || At.Y >= 96 || Id < 0 || Id > Bark) return false;
			const auto Inside = [&](int X, int Z) { return At.X >= 0 && At.Z >= 0 && At.X < X && At.Z < Z; };
			if (At.Layer == Signal) return Id <= Brick && Inside(12, 1) && At.Y >= 0 && At.Y < 8;
			if (At.Layer >= Village && At.Layer <= Construction)
				return At.X >= -1024 && At.X < 1024 && At.Z >= -1024 && At.Z < 1024;
			if (At.Layer < Ground || At.Layer >= Forest + Count * Count) return false;
			const int Index = (At.Layer - Ground) % (Count * Count);
			const int X = Index % Count - 16, Z = Index / Count - 16;
			const bool Soil = At.Layer < Forest;
			if (Center(X, Z) && Soil) return false;
			const auto Length = [&](int K) {
				return (std::min(Edge, (K + 1) * Tile) - std::max(-Edge, K * Tile)) / (Soil ? 2 : 1);
			};
			return Inside(Length(X), Length(Z));
		}
	}

	Save Save::Read(const fs::path &Path) {
		Require(fs::is_regular_file(Path) && fs::file_size(Path) <= MaxBytes, "save size or location");
		std::ifstream In(Path);
		In.imbue(std::locale::classic());
		Save Copy;
		auto &P = Copy.Actor;
		std::string Tag;
		std::size_t Blocks = 0, Samples = 0;
		In >> Tag >> Copy.WorldSeed >> P.Eye.x >> P.Eye.y >> P.Eye.z >> P.Yaw >> P.Pitch >> P.SpeedY >> P.Warmth >>
			P.Hour >> P.Stock >> P.Cores >> P.Fires >> P.Blasts >> Blocks >> Samples;
		Require(
			In && Tag == "EmberBasin-2" && std::abs(P.Eye.x) < Edge && std::abs(P.Eye.z) < Edge && P.Eye.y >= -25 &&
				P.Eye.y < 201 && P.SpeedY >= -25 && P.SpeedY <= 10 && std::abs(P.Yaw) < 3.2f &&
				std::abs(P.Pitch) <= 1.48f && P.Hour >= 0 && P.Hour < 24 && P.Warmth >= 0 && P.Warmth <= 100 &&
				P.Stock >= 0 && P.Stock <= 999 && P.Cores >= 0 && P.Cores <= 999 && P.Fires >= 0 && P.Fires <= 999 &&
				P.Blasts >= 0 && P.Blasts <= 9 && Blocks <= MaxRecords && Samples <= MaxRecords,
			"save header"
		);
		for (std::size_t K = 0; K < Blocks; ++K) {
			Address At{};
			int Id{};
			In >> At.Layer >> At.X >> At.Y >> At.Z >> Id;
			Require(In && Valid(At, Id) && Copy.Blocks.emplace(At, std::uint16_t(Id)).second, "save grid record");
		}
		for (std::size_t K = 0; K < Samples; ++K) {
			terrain::SamplePoint Pos;
			terrain::Sample V;
			In >> Pos.X >> Pos.Y >> Pos.Z >> V.Density >> V.Material;
			Require(
				In && Pos.X >= -65 && Pos.X <= 65 && Pos.Z >= -65 && Pos.Z <= 65 && Pos.Y >= -15 && Pos.Y <= 15 &&
					V == terrain::Sample{2000, 0} && Copy.Density.emplace(Pos, V).second,
				"save terrain record"
			);
		}
		In >> Tag;
		Require(In && Tag == "End" && !(In >> Tag), "incomplete save");
		return Copy;
	}

	void Save::Write(const fs::path &Path) const {
		auto Temp = Path;
		Temp += ".next";
		Require(!fs::exists(Temp), "review prior incomplete save before writing");
		if (fs::exists(Path)) (void)Read(Path);
		std::ofstream Out(Temp, std::ios::binary);
		Out.imbue(std::locale::classic());
		Out << std::setprecision(std::numeric_limits<float>::max_digits10);
		Out << "EmberBasin-2 " << WorldSeed << ' ' << Actor.Eye.x << ' ' << Actor.Eye.y << ' ' << Actor.Eye.z << ' '
			<< Actor.Yaw << ' ' << Actor.Pitch << ' ' << Actor.SpeedY << ' ' << Actor.Warmth << ' ' << Actor.Hour << ' '
			<< Actor.Stock << ' ' << Actor.Cores << ' ' << Actor.Fires << ' ' << Actor.Blasts << ' ' << Blocks.size()
			<< ' ' << Density.size() << '\n';
		for (const auto &[At, Id] : Blocks)
			Out << At.Layer << ' ' << At.X << ' ' << At.Y << ' ' << At.Z << ' ' << Id << '\n';
		for (const auto &[P, S] : Density)
			Out << P.X << ' ' << P.Y << ' ' << P.Z << ' ' << S.Density << ' ' << S.Material << '\n';
		Out << "End\n";
		Out.close();
		Require(Out.good(), "failed to write save");
		const auto Check = Read(Temp);
		Require(
			Check.WorldSeed == WorldSeed && Check.Actor == Actor && Check.Blocks == Blocks && Check.Density == Density,
			"save replay"
		);
		fs::rename(Temp, Path);
	}
}
