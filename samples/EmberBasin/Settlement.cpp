// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "Materials.hpp"
#include "blockgrid/PixelGrid.hpp"
#include "gargantuan/services/Lighting.hpp"
#include <cmath>

namespace basin {
	namespace {
		// All doors open to the lane. Z is the threshold and positive depth goes inside.
		void Cottage(Builder &B, int X, int Z, int Facing, int Style) {
			const auto Put = [&](int U, int Y, int V, int W, int H, int D, Ink Color) {
				B.Box(X + U, Y, Facing > 0 ? Z + V : Z - V - D + 1, W, H, D, Color);
			};
			const Ink Plaster = Style % 3 == 0 ? Canvas : Chalk;
			const Ink Roof = Style % 2 == 0 ? TileBlue : TileRed;
			Put(-5, -1, 0, 11, 1, 9, Cedar);
			Put(-5, 0, 0, 11, 6, 9, Plaster);
			Put(-4, 0, 1, 9, 6, 7, Air);
			Put(-1, 0, 0, 3, 4, 1, Air);
			for (int U : {-5, 5}) {
				for (int V : {0, 4, 8})
					Put(U, 0, V, 1, 6, 1, Bark);
				for (int V : {2, 6})
					Put(U, 2, V, 1, 2, 1, Air);
			}
			for (int U : {-4, 2}) {
				Put(U, 2, 0, 3, 2, 1, Air);
				Put(U, 1, -1, 3, 1, 1, Copper);
				Put(U, 2, 8, 3, 2, 1, Air);
			}
			Put(-5, 5, 0, 11, 1, 9, Bark);
			for (int J = 0; J <= 5; ++J) {
				for (int Side : {-1, 1})
					Put(Side * (6 - J), 5 + J, -1, 1, 1, 11, Roof);
				Put(-5 + J, 6 + J, 0, 11 - 2 * J, 1, 1, Plaster);
				Put(-5 + J, 6 + J, 8, 11 - 2 * J, 1, 1, Plaster);
			}
			Put(0, 11, -1, 1, 1, 11, Roof);
			Put(-2, 7, 0, 5, 1, 1, Bark);
			Put(0, 6, 0, 1, 5, 1, Bark);
			Put(3, 7, 6, 1, 4, 1, Brick);
			Put(3, 11, 6, 1, 1, 1, Soot);
			// Bunks, contrasting quilts, a workbench, stools, shelves and a brass ingot.
			Put(-4, 0, 3, 2, 1, 4, Cedar);
			Put(-4, 1, 3, 2, 1, 3, Roof);
			Put(-4, 1, 6, 2, 1, 1, Canvas);
			Put(2, 0, 4, 1, 1, 1, Bark);
			Put(2, 0, 6, 1, 1, 1, Bark);
			Put(2, 1, 4, 3, 1, 3, Cedar);
			Put(3, 2, 5, 1, 1, 1, Gold);
			Put(1, 0, 4, 1, 1, 1, Copper);
			Put(-1, 0, 7, 3, 1, 1, Bark);
			Put(-1, 2, 7, 3, 1, 1, Cedar);
			Put(-1, 3, 7, 1, 1, 1, TileBlue);
			Put(0, 3, 7, 1, 1, 1, Plum);
			Put(2, 4, -1, 1, 1, 1, Lumen);
			Put(-4, 4, 6, 9, 1, 1, Bark);
			Put(-4, 4, 2, 9, 1, 1, Bark);
			Put(0, 3, 6, 1, 1, 1, Lumen);
			Put(-4, 0, 1, 2, 1, 1, Iron);
			Put(-4, 1, 1, 1, 1, 1, Copper);
			Put(-2, 0, 6, 1, 4, 1, Bark);
			Put(2, 0, 7, 1, 4, 1, Bark);
			Put(1, 3, 7, 1, 1, 1, Pine);
		}

		void RelayTower(Builder &B) {
			for (int X : {-3, 3})
				for (int Z : {-27, -21}) {
					B.Box(X, 0, Z, 1, 17, 1, Bark);
					B.Box(X, 0, Z, 1, 3, 1, Iron);
				}
			for (int Y : {5, 10, 15}) {
				B.Box(-3, Y, -27, 7, 1, 7, Cedar);
				B.Box(-2, Y, -26, 5, 1, 5, Air);
			}
			for (int J = 0; J < 5; ++J)
				B.Box(-4 + J, 17 + J, -28 + J, 9 - 2 * J, 1, 9 - 2 * J, TileBlue);
			B.Box(0, 14, -24, 1, 3, 1, Gold);
			B.Box(-1, 13, -25, 3, 1, 3, Copper);
			B.Box(0, 22, -24, 1, 4, 1, Bark);
			B.Box(1, 24, -24, 5, 2, 1, TileRed);
			B.Box(1, 23, -24, 3, 1, 1, Plum);
			B.Box(-3, 2, -20, 7, 1, 1, Copper);
		}
	}

	void World::Decorate() {
		Builder Kiln;
		Kiln.Box(0, 0, 0, 8, 5, 4, Iron);
		Kiln.Box(1, 1, 2, 6, 4, 2, Copper);
		Kiln.Box(2, 2, 3, 4, 2, 1, Gold);
		Kiln.Box(0, 5, 0, 8, 1, 4, Bark);
		Kiln.Box(3, 6, 0, 2, 2, 2, Brick);
		Mount(Forge, Kiln.Finish(), {-1, 0, 3.5f}, .5f);
		Builder Aspen;
		Aspen.Box(5, 0, 5, 2, 13, 2, Cedar);
		Aspen.Box(2, 9, 2, 8, 4, 8, Plum);
		Aspen.Box(1, 11, 3, 10, 4, 6, Copper);
		Aspen.Box(3, 11, 1, 6, 4, 10, Copper);
		Aspen.Box(3, 15, 3, 6, 2, 6, Gold);
		Mount(Grove, Aspen.Finish(), {-8.5f, 0, 1.5f}, .5f);

		// Two crossed picks in a framed, destructible 12 x 8 pixel register.
		blockgrid::Field Panel;
		blockgrid::PixelGrid View({0, 0, 0}, {12, 8}, blockgrid::PixelPlane::XY);
		const blockgrid::Write Base{View.Bounds(), {blockgrid::Stone, 0}};
		Require(Panel.Apply(std::span(&Base, 1)), "relay bed");
		(void)Panel.Apply(View.Outline({0, 0}, {12, 8}, {blockgrid::Brick, 0}));
		for (int I = 0; I < 2; ++I)
			(void)Panel.Apply(View.Line({3 + I * 5, 2}, {8 - I * 5, 6}, {blockgrid::Brick, 0}));
		Mount(Signal, std::move(Panel), {3, 1, 3}, .5f);

		Builder B;
		int Index = 0;
		for (auto Lot : Lots)
			Cottage(B, Lot.X, Lot.Z, Lot.Z > 0 ? 1 : -1, Index++);
		RelayTower(B);

		// Timber braces, blue quartz and an old haul rail along the west gallery.
		for (int Z : {-2, -8, -14}) {
			const int Y = int(std::floor(2.5 - (8 - Z) * .38 - 3.1));
			B.Box(-37, Y, Z, 1, 6, 1, Bark);
			B.Box(-32, Y, Z, 1, 6, 1, Bark);
			B.Box(-37, Y + 5, Z, 6, 1, 1, Cedar);
		}
		// Hoist frames and guide rails mark the two distinct seams at the fork.
		for (int I = 0; I < 4; ++I) {
			int X = -40 - I * 2, Z = -21 - I * 3;
			B.Box(X, -11, Z + 1, 1, 6, 1, Bark);
			B.Box(X, -6, Z - 1, 6, 1, 1, Cedar);
			B.Box(X, -6, Z, 1, 1, 2, Cedar);
			B.Box(X + 5, -11, Z - 2, 1, 6, 1, Bark);
			B.Box(X, -8, Z, 1, 1, 1, Quartz);
			B.Box(-29 + I, -9, Z, 1, 3, 1, Iron);
			B.Box(-29 + I, -6, Z, 1, 1, 1, Gold);
		}
		for (int I = 0; I < 12; ++I) {
			const int X = -35 - I * 3 / 4, Z = -17 - I;
			B.Box(X, -11, Z, 4, 1, 1, I % 3 == 0 ? Cedar : Iron);
			if (I % 3 == 0) {
				B.Box(X - 3, -10, Z, 2, 2 + I % 4, 1, Soot);
				B.Box(X + 4, -10, Z, 1, 2 + I % 3, 1, Iron);
			}
		}
		for (int K = 0; K < 6; ++K) {
			const int H = 2 + (5 * K + 3) % 6;
			B.Box(-51 + K, -11, -37 + K % 2, 1, H, 1, TileBlue);
			B.Box(-51 + K, -11 + H, -37 + K % 2, 1, 1 + K % 2, 1, Quartz);
			B.Box(-25 + K, -9, -44, 1, 3 + K % 2, 1, Gold);
		}
		B.Box(-48, -11, -34, 4, 1, 3, Iron);
		B.Box(-47, -10, -34, 3, 1, 2, Copper);
		B.Box(-46, -9, -34, 1, 2, 1, Quartz);
		for (int X : {3, 8})
			B.Box(X, 0, 2, 1, 5, 1, Cedar);
		B.Box(3, 5, 2, 6, 1, 1, Bark);
		for (int Z : {-5, 3, 12})
			for (int X : {-17, 18}) {
				B.Box(X, 0, Z, 1, 5, 1, Bark);
				B.Box(X - 1, 4, Z, 3, 1, 1, Cedar);
				B.Box(X + (X < 0 ? 1 : -1), 3, Z, 1, 1, 1, Lumen);
			}
		for (int X = 33; X < 46; X += 3) {
			B.Box(X, 0, -4, 1, 2, 1, Cedar);
			B.Box(X, 1, -4, 3, 1, 1, Bark);
		}
		Mount(Village, B.Finish(), {0, 0, 0}, 1);
		Builder Kit;
		Mount(Construction, Kit.Finish(), {0, 0, 0}, 1);

		const std::array<Vec, 7> At{
			{{.5f, 4, 5}, {0, 12, -23}, {-34, 0, -2}, {-47, -5, -35}, {-22, -5, -42}, {-11, 3, -15}, {11, 3, -15}}
		};
		for (std::size_t I = 0; I < Lights.size(); ++I) {
			auto Lamp = std::make_shared<PointLight>();
			Lamp->SetLightCFrame(CFrame(At[I].x, At[I].y, At[I].z));
			Lamp->SetLightColor(I == 3 ? Color3(.24f, .8f, 1) : Color3(1, .52f, .19f));
			Lamp->SetLightRange(I == 1 ? 32.f : 16.f);
			Lamp->SetLightIntensity(I < 2 ? 80 : I == 3 ? 18 : I == 4 ? 22 : 46);
			Lamp->SetParent(Space);
			Lights[I] = std::move(Lamp);
		}
		auto Sky = std::dynamic_pointer_cast<Lighting>(Game->GetService("Lighting"));
		Sky->SetFogStart(78);
		Sky->SetFogEnd(127);
		Sky->SetFogEnabled(true);
		Sky->SetFogSkyEnabled(true);
		Sky->SetFogColor({.38f, .58f, .63f});
		Sky->SetSunColor({1, .84f, .61f});
	}

	void World::Light(Vec Eye, float Hour) {
		auto Sky = std::dynamic_pointer_cast<Lighting>(Game->GetService("Lighting"));
		const float Day = std::clamp(.5f + .75f * std::sin((Hour - 6) * .2617994f), 0.f, 1.f);
		Sky->SetClockTime(Hour);
		Sky->SetBrightness(.14f + 1.85f * Day);
		Sky->SetAmbient({.088f + Day * .22f, .106f + Day * .20f, .154f + Day * .17f});
		Sky->SetFogColor({.022f + Day * .35f, .043f + Day * .49f, .085f + Day * .54f});
		Sky->SetEnvironmentColor({.018f + Day * .28f, .038f + Day * .43f, .082f + Day * .59f});
		Lights[0]->SetLightCFrame(CFrame(Eye.x, Eye.y + .2f, Eye.z));
		Lights[0]->SetLightIntensity(Eye.y < 0 ? 15.f : 9.f + 21.f * (1 - Day));
		Lights[1]->SetLightIntensity((State.Actor.Fires ? 240.f : 42.f) + 16.f * std::sin(Hour * 29));
	}
}
