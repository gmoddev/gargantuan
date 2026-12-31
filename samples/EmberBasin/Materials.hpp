// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "Basin.hpp"
#include <algorithm>

namespace basin {
	// Volumetric materials use ordinary named cube definitions. The relay uses
	// a separate PixelGrid view, backed by its own ordinary BlockGrid.
	constexpr std::array<Site, Houses> Lots{
		{{-11, -11}, {11, -11}, {26, -11}, {-10, 15}, {10, 15}, {26, 15}, {12, -36}, {27, -36}}
	};
	enum Ink : unsigned short {
		Air,
		Rock,
		Brick,
		Moss,
		Heather,
		Clay,
		Cedar,
		Pine,
		Fern,
		Tip,
		Plum,
		Gold,
		Chalk,
		Copper,
		TileRed,
		TileBlue,
		Soot,
		Canvas,
		Lumen,
		Quartz,
		Iron,
		Bark
	};
	struct Paint {
		const char *Name;
		blockgrid::Point Tint;
	};
	constexpr std::array<Paint, 19> Paints{{
		{"project:moss", {.215f, .339f, .113f}},	  {"project:heather", {.305f, .430f, .152f}},
		{"project:clay", {.27f, .154f, .092f}},		  {"project:cedar", {.34f, .153f, .07f}},
		{"project:pine", {.018f, .104f, .075f}},	  {"project:fern", {.035f, .214f, .125f}},
		{"project:tip", {.144f, .369f, .186f}},		  {"project:plum", {.424f, .094f, .052f}},
		{"project:gold", {.94f, .466f, .057f}},		  {"project:chalk", {.74f, .584f, .392f}},
		{"project:copper", {.739f, .271f, .077f}},	  {"project:tile-red", {.421f, .067f, .034f}},
		{"project:tile-blue", {.036f, .159f, .193f}}, {"project:soot", {.041f, .033f, .037f}},
		{"project:canvas", {.848f, .789f, .553f}},	  {"project:lumen", {1.f, .707f, .188f}},
		{"project:quartz", {.23f, .784f, .723f}},	  {"project:iron", {.124f, .148f, .18f}},
		{"project:bark", {.122f, .052f, .028f}},
	}};

	struct Builder {
		blockgrid::Field Field;
		std::vector<blockgrid::Write> Buffer;
		std::size_t Visits{};
		Builder() {
			unsigned Id = Moss;
			for (const auto &[Name, Tint] : Paints) {
				Require(Field.Define({Name, blockgrid::Shape::Cube, Tint}), "palette registration");
				Require(Field.GetDefinitionId(Name) == Id++, "unexpected material index");
			}
		}
		void Flush() {
			if (!Buffer.empty()) (void)Field.Apply(Buffer);
			Buffer.clear();
			Visits = 0;
		}
		void Box(int X, int Y, int Z, int W, int H, int D, Ink Color) {
			Require(W > 0 && H > 0 && D > 0, "invalid recipe extent");
			const auto Volume = std::size_t(W) * H * D;
			if (Visits + Volume > blockgrid::MaximumEditVisits || Buffer.size() >= blockgrid::MaximumCommands) Flush();
			Buffer.push_back({{{X, Y, Z}, {X + W, Y + H, Z + D}}, {Color, 0}});
			Visits += Volume;
		}
		blockgrid::Field Finish() {
			Flush();
			return std::move(Field);
		}
	};
}
