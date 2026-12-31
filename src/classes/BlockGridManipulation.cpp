// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "BlockGridBinding.hpp"
#include "gargantuan/blockgrid/Edit.hpp"

namespace gargantuan {
	using namespace blockgrid;
	using namespace blockgrid::binding;

	namespace {
		// A cell coordinate is meaningful only on this live owner at this
		// revision. The admission gateway checks the same token again.
		std::shared_ptr<EditRequest> Guard(lua_State *L, const BlockGrid &Grid, int Expected) {
			const auto Token = StringAt(L, Expected);
			if (Token != Grid.GetBlockRevision())
				throw std::domain_error("[BlockGrid:Conflict] Target revision changed");
			auto Edit = std::make_shared<EditRequest>();
			Edit->ExpectedRevision = std::string(Token);
			return Edit;
		}

		enum class Action { Place, Break, Replace };

		int Modify(lua_State *L, Instance *Object, Action Kind) {
			auto &Grid = ReadTarget(L, Object, true);
			const auto Position = ReadCell(L, 2);
			auto Edit = Guard(L, Grid, Kind == Action::Break ? 3 : 4);
			const auto &Source = Grid.GetField();
			const bool Occupied = Source.Get(Position).Definition != Air;
			if (Occupied == (Kind == Action::Place))
				throw std::domain_error(Occupied ? "[BlockGrid:Occupied] Placement needs air"
												: "[BlockGrid:Empty] Target is empty");
			const auto Value = Kind == Action::Break ? Block{} : ReadBlock(L, Source, 3, 5);
			Edit->Writes.push_back({SingleCell(Position), Value});
			return SubmitRequest(L, Grid, std::move(Edit));
		}
	}

	int BlockGrid::PlaceBlock(lua_State *L, Instance *Object) { return Modify(L, Object, Action::Place); }
	int BlockGrid::BreakBlock(lua_State *L, Instance *Object) { return Modify(L, Object, Action::Break); }
	int BlockGrid::ReplaceBlock(lua_State *L, Instance *Object) { return Modify(L, Object, Action::Replace); }

	int BlockGrid::ReplaceRegion(lua_State *L, Instance *Object) {
		auto &Grid = ReadTarget(L, Object, true);
		const Region Bounds{ReadCell(L, 2), ReadCell(L, 3, true)};
		const auto Count = Volume(Bounds);
		auto Edit = Guard(L, Grid, 6);
		const auto &Source = Grid.GetField();
		const auto Match = lua_isnil(L, 4) ? Air : Source.GetDefinitionId(StringAt(L, 4));
		const auto Replacement = lua_isnil(L, 5) ? Block{} : ReadBlock(L, Source, 5, 7);
		if (Replacement.Definition == Air && (Match == Air || !lua_isnoneornil(L, 7)))
			throw std::invalid_argument("[BlockGrid:Argument] Erasure needs a material match and no rotation");

		PackedWrite Image{Bounds, {}};
		Image.Values.reserve(Count);
		int Changed = 0;
		for (int Z = Bounds.Min.Z; Z < Bounds.MaxExclusive.Z; ++Z)
			for (int Y = Bounds.Min.Y; Y < Bounds.MaxExclusive.Y; ++Y)
				for (int X = Bounds.Min.X; X < Bounds.MaxExclusive.X; ++X) {
					const auto Before = Source.Get({X, Y, Z});
					const auto After = Before.Definition == Match ? Replacement : Before;
					Changed += Before != After;
					Image.Values.push_back(After);
				}
		Edit->Commands.emplace_back(std::move(Image));
		SubmitRequest(L, Grid, std::move(Edit));
		lua_pushinteger(L, Changed);
		return 2;
	}
}
