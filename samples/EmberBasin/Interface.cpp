// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "Basin.hpp"
#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace basin {
	Input Controls(bool &Quit, bool &SaveGame) {
		Input Keys;
		SDL_Event Event;
		while (SDL_PollEvent(&Event)) {
			if (Event.type == SDL_EVENT_QUIT || Event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) Quit = true;
			if (Event.type == SDL_EVENT_MOUSE_MOTION) {
				Keys.Turn += .0024f * Event.motion.xrel;
				Keys.Tilt -= .0024f * Event.motion.yrel;
			}
			if (Event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
				if (Event.button.button == SDL_BUTTON_LEFT) Keys.Action = Tool::Mine;
				if (Event.button.button == SDL_BUTTON_RIGHT) Keys.Action = Tool::Place;
			}
			if (Event.type == SDL_EVENT_KEY_DOWN && !Event.key.repeat) switch (Event.key.scancode) {
				case SDL_SCANCODE_ESCAPE:
					Quit = true;
					break;
				case SDL_SCANCODE_F5:
					SaveGame = true;
					break;
				case SDL_SCANCODE_SPACE:
					Keys.Jump = true;
					break;
				case SDL_SCANCODE_R:
					Keys.Respawn = true;
					break;
				case SDL_SCANCODE_B:
					Keys.Action = Tool::Blast;
					break;
				case SDL_SCANCODE_F:
					Keys.Action = Tool::Ignite;
					break;
				default:
					break;
				}
		}
		const auto Down = SDL_GetKeyboardState(nullptr);
		Keys.Forward = float(Down[SDL_SCANCODE_W]) - float(Down[SDL_SCANCODE_S]);
		Keys.Right = float(Down[SDL_SCANCODE_D]) - float(Down[SDL_SCANCODE_A]);
		Keys.Sprint = Down[SDL_SCANCODE_LSHIFT] || Down[SDL_SCANCODE_RSHIFT];
		return Keys;
	}

	namespace {
		using Color = glm::vec4;
		const Color Parchment(1, .95f, .79f, 1), Coal(.018f, .035f, .048f, .89f), Flame(1, .56f, .165f, 1),
			Green(.35f, .95f, .74f, 1), Dim(.72f, .81f, .79f, 1);
		// Five-bit rows. A run of illuminated pixels needs a single quad.
		using Glyph = std::array<unsigned char, 7>;
		constexpr std::string_view Letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-:+/";
		constexpr Glyph Font[] = {
			{14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30}, {15, 16, 16, 16, 16, 16, 15},
			{30, 17, 17, 17, 17, 17, 30}, {31, 16, 16, 30, 16, 16, 31}, {31, 16, 16, 30, 16, 16, 16},
			{15, 16, 16, 23, 17, 17, 15}, {17, 17, 17, 31, 17, 17, 17}, {31, 4, 4, 4, 4, 4, 31},
			{7, 2, 2, 2, 2, 18, 12},	  {17, 18, 20, 24, 20, 18, 17}, {16, 16, 16, 16, 16, 16, 31},
			{17, 27, 21, 21, 17, 17, 17}, {17, 25, 21, 21, 19, 17, 17}, {14, 17, 17, 17, 17, 17, 14},
			{30, 17, 17, 30, 16, 16, 16}, {14, 17, 17, 17, 21, 18, 13}, {30, 17, 17, 30, 20, 18, 17},
			{15, 16, 16, 14, 1, 1, 30},	  {31, 4, 4, 4, 4, 4, 4},		{17, 17, 17, 17, 17, 17, 14},
			{17, 17, 17, 17, 17, 10, 4},  {17, 17, 17, 21, 21, 27, 17}, {17, 17, 10, 4, 10, 17, 17},
			{17, 17, 10, 4, 4, 4, 4},	  {31, 1, 2, 4, 8, 16, 31},		{14, 17, 19, 21, 25, 17, 14},
			{4, 12, 4, 4, 4, 4, 14},	  {14, 17, 1, 2, 4, 8, 31},		{30, 1, 1, 14, 1, 1, 30},
			{2, 6, 10, 18, 31, 2, 2},	  {31, 16, 16, 30, 1, 1, 30},	{14, 16, 16, 30, 17, 17, 14},
			{31, 1, 2, 4, 8, 8, 8},		  {14, 17, 17, 14, 17, 17, 14}, {14, 17, 17, 15, 1, 1, 14},
			{0, 0, 0, 31, 0, 0, 0},		  {0, 4, 4, 0, 4, 4, 0},		{0, 4, 4, 31, 4, 4, 0},
			{1, 1, 2, 4, 8, 16, 16}
		};
		static_assert(std::size(Font) == Letters.size());

		struct Display {
			RenderUiBatch &Batch;
			float Scale;
			glm::vec2 Offset;
			void Box(float X, float Y, float W, float H, Color Tint) {
				auto Start = std::uint32_t(Batch.Vertices.size());
				for (auto Corner : {glm::vec2(X, Y), glm::vec2(X + W, Y), glm::vec2(X + W, Y + H), glm::vec2(X, Y + H)})
					Batch.Vertices.push_back({glm::round(Corner * Scale + Offset), {}, Tint});
				for (auto K : {0, 1, 2, 0, 2, 3})
					Batch.Indices.push_back(Start + K);
			}
			void Text(float X, float Y, std::string_view Line, Color Tint, float Pixels = 1.5f) {
				for (char C : Line) {
					if (C >= 'a' && C <= 'z') C -= 32;
					const auto I = Letters.find(C);
					if (I != Letters.npos)
						for (int Row = 0; Row < 7; ++Row) {
							const auto On = [&](int Col) { return Col < 5 && (Font[I][Row] & (16 >> Col)); };
							for (int Col = 0; Col < 5;) {
								if (!On(Col)) {
									++Col;
									continue;
								}
								const int Start = Col;
								while (On(Col))
									++Col;
								Box(X + Pixels * Start, Y + Pixels * Row, Pixels * (Col - Start), Pixels, Tint);
							}
						}
					X += 6 * Pixels;
				}
			}
		};
	}

	RenderPublicationPtr Overlay(
		const World &W, RenderPublicationPtr Packet, int Width, int Height, std::string_view Zone, Vec Eye, float Hour
	) {
		const Player &P = W.State.Actor;
		auto Panel = std::make_shared<RenderUiFrame>();
		Panel->ViewportWidth = Width;
		Panel->ViewportHeight = Height;
		const auto Scale = std::min(Width / 1280.f, Height / 720.f);
		Display D{Panel->Batches.emplace_back(), Scale, {Width * .5f - 640 * Scale, Height * .5f - 360 * Scale}};
		D.Batch.Vertices.reserve(7600);
		D.Batch.Indices.reserve(11400);
		D.Box(24, 24, 221, 55, Coal);
		D.Box(24, 24, 3, 55, Flame);
		for (int J = 0; J < 5; ++J) {
			const float Wedge = float(2 + std::min(J, 4 - J) * 4);
			D.Box(48 - Wedge, 36 + J * 5, 2 * Wedge, 5, J < 3 ? Flame : Parchment);
		}
		D.Text(70, 35, "EMBER BASIN", Parchment, 2.25f);
		D.Text(70, 59, Zone, Green);
		char Reading[120];
		std::snprintf(
			Reading, sizeof(Reading), "%02d:%02d   X %d  Z %d", int(Hour), int(Hour * 60) % 60, int(Eye.x), int(Eye.z)
		);
		D.Box(1010, 24, 246, 35, Coal);
		D.Text(1024, 36, Reading, Dim);

		if (W.MessageSeconds > 0) {
			D.Box(640 - 4.5f * W.Message.size() - 14, 86, W.Message.size() * 9.f + 28, 30, Coal);
			D.Text(640 - 4.5f * W.Message.size(), 96, W.Message, Flame);
		}
		for (float Side : {-1.f, 1.f}) {
			D.Box(636 + Side * 10, 358, 8, 4, Coal);
			D.Box(638, 356 + Side * 10, 4, 8, Coal);
			D.Box(637 + Side * 10, 359, 6, 2, Parchment);
			D.Box(639, 357 + Side * 10, 2, 6, Parchment);
		}
		D.Box(24, 628, 244, 68, Coal);
		D.Text(40, 642, "HEAT", Parchment);
		D.Box(90, 642, 158, 10, Color(.15f, .22f, .23f, 1));
		D.Box(90, 642, 1.58f * P.Warmth, 10, P.Warmth > 30 ? Flame : Color(1, .21f, .14f, 1));
		std::snprintf(Reading, sizeof(Reading), "ORE %d   TIMBER %d", P.Cores, P.Stock);
		D.Text(40, 669, Reading, Green);
		D.Box(432, 654, 416, 42, Coal);
		D.Text(450, 670, "LMB MINE    RMB PLACE    B BLAST    F LIGHT", Parchment);
		D.Box(1032, 628, 224, 68, Coal);
		std::snprintf(Reading, sizeof(Reading), "CHARGES %d   FIRES %d", P.Blasts, P.Fires);
		D.Text(1048, 642, Reading, Flame);
		D.Text(1048, 669, "R CAMP    F5 SAVE", Dim);
		auto Copy = std::make_shared<RenderPublication>(*Packet);
		Copy->UiChanged = true;
		Copy->SharedUi = std::move(Panel);
		return Copy;
	}
}
