// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "blockgrid/PixelGrid.hpp"
#include "gargantuan/blockgrid/Edit.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/PointLight.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <chrono>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string_view>

namespace gridbench {
	using namespace gargantuan;
	using Clock = std::chrono::steady_clock;

	inline void Check(bool Value, const char *Error) {
		if (!Value) throw std::runtime_error(Error);
	}

	struct Scene {
		std::shared_ptr<DataModel> Game = std::make_shared<DataModel>();
		std::shared_ptr<Workspace> Space = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		RenderPublisher Publisher;
		int Side, Columns, CenterPanel;
		float Span;
		blockgrid::PixelTiles Pixels;
		std::shared_ptr<BlockGrid> Board, Quarry;

		Scene(int Size, std::string_view Kind, bool Lod, int Across, int Lights)
			: Side(Size), Columns(Across), CenterPanel((Across / 2) * Across + Across / 2),
			  Span(float(Across * Size)), Pixels({0, 0, -1}, {Size, Size}, {32, 32}, blockgrid::PixelPlane::XY) {
			WorldVisualPolicy Policy;
			Policy.Enabled = Lod;
			Policy.BlockGridLod = true;
			Policy.LodEnterDistance = 2.35f * Span;
			Policy.LodExitDistance = 1.9f * Span;
			Policy.MaximumDistance = std::max(Policy.MaximumDistance, 2.5 * Span);
			const auto Result = MutationGateway{}.Apply(ConfigureWorldVisualsCommand{
				Space->GetObjectId(), Game->GetObjectId(), Policy}, ScriptSecurityContext::ServerRuntime());
			if (!Result.Succeeded()) throw std::runtime_error(Result.Message);
			if (Kind != "volume") Board = Build(true, CenterPanel);
			if (Kind != "flat") Quarry = Build(false, CenterPanel);
			for (int I = 0; I < Lights; ++I) {
				auto Lamp = std::make_shared<PointLight>();
				Lamp->SetLightRange(std::min(1.5f * Span, 1024.f));
				Lamp->SetLightIntensity(std::min(.03f * Span * Span / Lights, 4096.f));
				Lamp->SetLightCFrame(CFrame((I % 6 - 2.5f) * .28f * Span, (I / 6 - 1.5f) * .2f * Span, .3f * Span));
				Lamp->SetParent(Space);
			}
		}

		static blockgrid::Block Ink(bool Flat, int X, int Y) {
			// Contrasting 8-cell checks expose tint swaps and prevent a trivial
			// single-color impostor. Both grids face +Z, front surface at zero.
			bool Alternate = ((X / 8 + Y / 8) % 2) != 0;
			return {Flat == Alternate ? blockgrid::Brick : blockgrid::Stone, 0};
		}

		std::shared_ptr<BlockGrid> Build(bool Flat, int Panel) {
			auto Grid = std::make_shared<BlockGrid>();
			Grid->SetName(Flat ? "PixelBoard" : "BlockQuarry");
			Grid->SetCellSize(1.f);
			Grid->SetCanCollide(false);
			const float OffsetX = (Panel % Columns - .5f * (Columns - 1)) * 2.12f;
			const float OffsetY = (Panel / Columns - .5f * (Columns - 1)) * 1.04f;
			Grid->SetCFrame(CFrame((OffsetX + (Flat ? -1.04f : .04f)) * Side, (OffsetY - .5f) * Side, 0));
			blockgrid::Field Field;
			const auto Tiles = Pixels.GetTileCount();
			for (int J = 0; J < Tiles.Y; ++J) for (int I = 0; I < Tiles.X; ++I) {
				const auto Tile = Pixels.GetTile({I, J});
				std::vector<blockgrid::Write> Writes;
				for (int Y = 0; Y < Tile.GetSize().Y; Y += 8) for (int X = 0; X < Tile.GetSize().X; X += 8) {
					auto Region = Tile.Bounds({X, Y}, {X + 8, Y + 8});
					Writes.push_back({Region, Ink(Flat, X, Y)});
					if (!Flat) {
						Region.Min.Z = -8;
						Region.MaxExclusive.Z = -1;
						Writes.push_back({Region, Ink(true, X, Y)});
					}
				}
				Check(Field.Apply(Writes), "fixture tile rejected");
			}
			Grid->RestoreField(std::move(Field));
			Grid->SetParent(Space);
			Check(Grid->GetField().GetOccupiedCount() == Cells(Flat), "incomplete grid");
			return Grid;
		}

		std::size_t Cells(bool Flat) const { return std::size_t(Side) * Side * (Flat ? 1 : 8); }
		std::size_t Occupied() const {
			return ((Board ? Cells(true) : 0) + (Quarry ? Cells(false) : 0)) * Columns * Columns;
		}

		void Edit(const BlockGrid &Grid, bool Flat, bool Remove, int CenterX, int CenterY) {
			auto Request = std::make_shared<blockgrid::EditRequest>();
			Request->ExpectedRevision = Grid.GetBlockRevision();
			for (int Y : {CenterY - 4, CenterY}) for (int X : {CenterX - 4, CenterX}) {
				const auto Bounds = Flat ? Pixels.GetWindow({X, Y}, {X + 4, Y + 4}).Bounds()
					: blockgrid::Region{{X, Y, -1}, {X + 4, Y + 4, 0}};
				Request->Writes.push_back({Bounds, Remove ? blockgrid::Block{} : Ink(Flat, X, Y)});
			}
			const auto Status = MutationGateway{}.Apply(SubmitBlockGridEditCommand{
				Grid.GetObjectId(), Game->GetObjectId(), Request}, ScriptSecurityContext::CoreTrusted());
			if (!Status.Succeeded()) throw std::runtime_error(Status.Message);
			Check(Grid.GetField().GetOccupiedCount() == Cells(Flat) - (Remove ? 64 : 0)
				&& Grid.GetBlockRevision() != *Request->ExpectedRevision, "edit did not commit exactly 64 cells");
		}

		// Two single-cell transactions. Exercise exposure of the neighboring
		// pages without using the four-rectangle brush at the same junction.
		int Point(int Phase) {
			if (Phase % 8) return 0;
			const bool Remove = Phase % 16 == 0;
			const blockgrid::Cell Cell{31, 31, -1};
			for (bool Flat : {true, false}) {
				const auto &Grid = Flat ? *Board : *Quarry;
				auto Request = std::make_shared<blockgrid::EditRequest>();
				Request->ExpectedRevision = Grid.GetBlockRevision();
				const auto Bounds = Flat ? Pixels.GetWindow({31, 31}, {32, 32}).Bounds() : blockgrid::SingleCell(Cell);
				const auto Value = Remove ? blockgrid::Block{} : Ink(Flat, Cell.X, Cell.Y);
				Request->Writes.push_back({Bounds, Value});
				const auto Status = MutationGateway{}.Apply(SubmitBlockGridEditCommand{
					Grid.GetObjectId(), Game->GetObjectId(), Request}, ScriptSecurityContext::CoreTrusted());
				if (!Status.Succeeded()) throw std::runtime_error(Status.Message);
				Check(Grid.GetField().Get(Cell) == Value && Grid.GetField().GetOccupiedCount() == Cells(Flat) - unsigned(Remove)
					&& Grid.GetBlockRevision() != *Request->ExpectedRevision, "wrong point operation");
			}
			return Remove ? -2 : 2;
		}

		// One 128-frame round trip with eight matched mine/replace pairs.
		// Align every other cut to a four-page junction where the panel is
		// large enough. Merely using Side/2 confounds density with seam cost.
		bool CrossesPages(int Phase, std::string_view Mode) const {
			return Side >= 48 && (Mode == "seam" || (Mode == "burst" && Phase / 16 % 2 == 0));
		}

		int Burst(int Phase, std::string_view Mode) {
			if (Phase % 8 != 0) return 0;
			const bool Remove = Phase % 16 == 0;
			const int Center = Side < 48 ? Side / 2 : std::max(1, Side / 64) * 32;
			// Keep even the edited 8-cell leaves clear of outer page faces.
			const int Radius = CrossesPages(Phase, Mode) || Side < 48 ? 0 : 16;
			const int X = Center + (Side == 48 || (Phase / 32) % 2 ? -Radius : Radius);
			const int Y = Center + (Side == 48 || Phase / 64 ? -Radius : Radius);
			if (Board) Edit(*Board, true, Remove, X, Y);
			if (Quarry) Edit(*Quarry, false, Remove, X, Y);
			return (Remove ? -64 : 64) * (bool(Board) + bool(Quarry));
		}

		RenderPublicationPtr Publish(int Width, int Height, float Offset, float Elevation, float Distance) {
			const auto Camera = MakeLookAtRenderCameraInput(
				{Offset * Span, Elevation * Span, Distance * Span}, {0, 0, 0}, {0, 1, 0}, 70);
			auto Result = Publisher.Publish(*Space, Camera, Width, Height);
			Check(Result && Result->VisualAttachmentsComplete && Result->Diagnostics.empty(), "incomplete grid publication");
			return Result;
		}
	};
}
