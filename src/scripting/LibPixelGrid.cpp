// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "LibPixelGrid.hpp"
#include "../blockgrid/PixelGrid.hpp"
#include "../classes/BlockGridBinding.hpp"
#include "gargantuan/datatypes/Vector2.hpp"
#include "gargantuan/datatypes/Vector3.hpp"
#include "gargantuan/scripting/NativeCallback.hpp"

#include <cmath>
#include <new>
#include <stdexcept>
#include <type_traits>

namespace gargantuan {
	namespace {
		using namespace blockgrid;
		using namespace blockgrid::binding;

		constexpr char ViewName[] = "Gargantuan.PixelGrid";
		constexpr char EditName[] = "Gargantuan.PixelGridEdit";
		constexpr char TileName[] = "Gargantuan.PixelTiles";

		template<class Layout> struct PixelView {
			Layout Pixels;
			std::weak_ptr<BlockGrid> Owner;
			std::shared_ptr<Handle> Edit;

			std::shared_ptr<BlockGrid> Lock() const {
				auto Grid = Owner.lock();
				if (!Grid) throw std::runtime_error("[PixelGrid:Expired] BlockGrid no longer exists");
				return Grid;
			}
		};

		template<bool Tiled> using ViewType = PixelView<std::conditional_t<Tiled, PixelTiles, PixelGrid>>;

		int Integer(double N, int Limit = MaximumEditVisits) {
			if (!std::isfinite(N) || std::trunc(N) != N || N < 0 || N > Limit)
				throw std::invalid_argument("[PixelGrid:Bounds] Expected a nonnegative integer in range");
			return static_cast<int>(N);
		}

		template<bool Tiled> Pixel ReadViewPoint(lua_State *L, int Index) {
			constexpr int Limit = Tiled ? 2 * CoordinateLimit : MaximumEditVisits;
			if (!StackValue<Vector2>::Is(L, Index)) throw std::invalid_argument("[PixelGrid:Argument] Expected a Vector2");
			const auto V = StackValue<Vector2>::From(L, Index).Value;
			return {Integer(V.x, Limit), Integer(V.y, Limit)};
		}
	}

	namespace blockgrid::binding {
		Pixel ReadPixel(lua_State *L, int Index) { return ReadViewPoint<false>(L, Index); }

		int PushPixel(lua_State *L, std::optional<Pixel> P) {
			if (!P) lua_pushnil(L);
			else StackValue<Vector2>::Push(L, Vector2(static_cast<float>(P->X), static_cast<float>(P->Y)));
			return 1;
		}
	}

	namespace {
		void PushCell(lua_State *L, Cell P) {
			StackValue<glm::vec3>::Push(L, glm::vec3(P.X, P.Y, P.Z));
		}

		PixelPlane Plane(lua_State *L, int Index) {
			if (lua_isnoneornil(L, Index)) return PixelPlane::XY;
			const auto Key = StringAt(L, Index);
			if (Key == "XY") return PixelPlane::XY;
			if (Key == "XZ") return PixelPlane::XZ;
			if (Key == "YZ") return PixelPlane::YZ;
			throw std::invalid_argument("[PixelGrid:Plane] Expected XY, XZ or YZ");
		}

		template<bool Editing, bool Tiled = false> int PushView(lua_State *L, ViewType<Tiled> Value);

		template<bool Tiled> int New(lua_State *L) {
			return InvokeNativeCallback(L, [&] {
				auto Grid = std::dynamic_pointer_cast<BlockGrid>(CheckStackValue<std::shared_ptr<Instance>>(L, 1));
				if (!Grid) throw std::invalid_argument("[PixelGrid:Argument] Expected a BlockGrid");
				(void)ReadTarget(L, Grid.get(), false, true);
				const auto Origin = ReadCell(L, 2);
				const auto Size = ReadViewPoint<Tiled>(L, 3);
				if constexpr (Tiled)
					return PushView<false, true>(L, {PixelTiles(Origin, Size, ReadPixel(L, 4), Plane(L, 5)), Grid, {}});
				else
					return PushView<false>(L, {PixelGrid(Origin, Size, Plane(L, 4)), Grid, {}});
			});
		}

		template<bool Editing, bool Tiled = false> ViewType<Tiled> &Self(lua_State *L) {
			return *static_cast<ViewType<Tiled> *>(luaL_checkudata(L, 1, Tiled ? TileName : Editing ? EditName : ViewName));
		}

		// Geometric picking works even on an empty board. A shape-aware hit or
		// occlusion check still belongs to the owning BlockGrid or WorldRoot.
		int PickPixel(lua_State *L, const PixelLayout &Pixels, const BlockGrid &Grid) {
			const glm::dvec3 Start = CheckStackValue<glm::vec3>(L, 2);
			const glm::dvec3 Direction = CheckStackValue<glm::vec3>(L, 3);
			const auto Length = glm::length(Direction);
			if (!std::isfinite(Length) || Length < 0.0001 || Length > 100000 ||
				!std::isfinite(Start.x) || !std::isfinite(Start.y) || !std::isfinite(Start.z))
				throw std::invalid_argument("[PixelGrid:Pick] Expected a finite segment of length 0.0001 through 100000");
			const auto Frame = Grid.GetCFrame();
			const auto Inverse = glm::transpose(glm::dmat3(Frame.Rotation));
			const auto Scale = static_cast<double>(Grid.GetCellSize());
			const auto Local = Inverse * (Start - glm::dvec3(Frame.Position)) / Scale;
			const auto Delta = Inverse * Direction / Scale;
			const int Axis = Pixels.NormalAxis();
			const auto Base = Pixels.ToCell({});
			const glm::dvec3 Origin(Base.X, Base.Y, Base.Z);
			if (Delta[Axis] == 0) return PushPixel(L, {});
			const auto T = (Origin[Axis] + 0.5 - Local[Axis]) / Delta[Axis];
			if (T < 0 || T > 1) return PushPixel(L, {});
			const auto Hit = glm::floor(Local + T * Delta);
			for (int I = 0; I < 3; ++I)
				if (!std::isfinite(Hit[I]) || Hit[I] < -CoordinateLimit || Hit[I] >= CoordinateLimit)
					return PushPixel(L, {});
			return PushPixel(L, Pixels.FromCell({int(Hit.x), int(Hit.y), int(Hit.z)}));
		}

		void MapRectangle(lua_State *L, Region R) {
			PushCell(L, R.Min);
			lua_replace(L, 2);
			PushCell(L, R.MaxExclusive);
			lua_replace(L, 3);
		}

		// ReadRegion keeps the native row (including its grid position) and adds
		// the pixel used by callers of this view.
		void AddPixelPositions(lua_State *L, const PixelGrid &Pixels) {
			lua_rawgetfield(L, -1, "Cells");
			const int Count = lua_objlen(L, -1);
			for (int I = 1; I <= Count; ++I) {
				lua_rawgeti(L, -1, I);
				lua_rawgetfield(L, -1, "Position");
				const auto P = Pixels.FromCell(ReadCell(L, -1));
				lua_pop(L, 1);
				PushPixel(L, P);
				lua_rawsetfield(L, -2, "Pixel");
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}

		// Project the owner's first occupied hit only. Never ray through a
		// nearer layer to reach a requested pixel. Other owners require a world ray.
		template<bool Tiled> int Raycast(lua_State *L) {
			return InvokeNativeCallback(L, [&] {
				const auto &View = Self<false, Tiled>(L);
				const auto Grid = View.Lock();
				BlockGrid::Raycast(L, Grid.get());
				if (lua_isnil(L, -1)) return 1;
				const auto Hit = lua_gettop(L);
				lua_rawgetfield(L, Hit, "Cell");
				const auto Point = View.Pixels.FromCell(ReadCell(L, -1));
				lua_pop(L, 1);
				if (!Point) return PushPixel(L, {});
				lua_createtable(L, 0, 9);
				for (const auto *Name : {"Cell", "Block", "Position", "Normal", "FaceNormal", "Revision", "AdjacentCell"}) {
					lua_rawgetfield(L, Hit, Name);
					lua_rawsetfield(L, -2, Name);
				}
				PushPixel(L, Point);
				lua_rawsetfield(L, -2, "Pixel");
				lua_rawgetfield(L, Hit, "AdjacentCell");
				if (!lua_isnil(L, -1)) {
					PushPixel(L, View.Pixels.FromCell(ReadCell(L, -1)));
					lua_rawsetfield(L, -3, "AdjacentPixel");
				}
				lua_pop(L, 1);
				lua_setreadonly(L, -1, true);
				return 1;
			});
		}

		template<int (*Method)(lua_State *, Instance *), bool Tiled = false> int Modify(lua_State *L) {
			return InvokeNativeCallback(L, [&] {
				const auto &V = Self<false, Tiled>(L);
				const auto Grid = V.Lock();
				if constexpr (Method == BlockGrid::ReplaceRegion) {
					MapRectangle(L, V.Pixels.Bounds(ReadPixel(L, 2), ReadPixel(L, 3)));
				} else {
					PushCell(L, V.Pixels.ToCell(ReadViewPoint<Tiled>(L, 2)));
					lua_replace(L, 2);
				}
				return Method(L, Grid.get());
			});
		}

		enum class Query {
			Size, Revision, Cell, Pixel, World, WorldPixel, Pick, Get, Value,
			Available, PixelAvailable, Packed, Region, Connected, Active, Begin, TileCount, TileSize, Tile, Window, Locate
		};

		template<Query Q, bool Tiled = false> int Read(lua_State *L) {
			return InvokeNativeCallback(L, [&] {
				const auto &V = Self<false, Tiled>(L);
				const auto Grid = V.Lock();
				const auto &Pixels = V.Pixels;
				if constexpr (Tiled && (Q == Query::TileCount || Q == Query::TileSize || Q == Query::Tile ||
										Q == Query::Window || Q == Query::Locate)) {
					(void)ReadTarget(L, Grid.get(), false, true);
					if constexpr (Q == Query::TileCount) return PushPixel(L, Pixels.GetTileCount());
					if constexpr (Q == Query::TileSize) return PushPixel(L, Pixels.GetTileSize());
					const auto P = ReadViewPoint<true>(L, 2);
					if constexpr (Q == Query::Tile) return PushView<false>(L, {Pixels.GetTile(P), Grid, {}});
					if constexpr (Q == Query::Window)
						return PushView<false>(L, {Pixels.GetWindow(P, ReadViewPoint<true>(L, 3)), Grid, {}});
					PushPixel(L, Pixels.TileIndex(P));
					PushPixel(L, Pixels.WithinTile(P));
					return 2;
				} else if constexpr (Q == Query::PixelAvailable) {
					const auto Cell = Pixels.ToCell(ReadViewPoint<Tiled>(L, 2));
					lua_settop(L, 3);
					MapRectangle(L, SingleCell(Cell));
					return BlockGrid::IsRegionAvailable(L, Grid.get());
				} else if constexpr (Q == Query::Begin) {
					return PushView<true>(L, {Pixels, Grid, OpenEdit(L, Grid.get(), 2)});
				} else if constexpr (Q == Query::Connected) {
					return OpenConnected(L, Grid.get(), &Pixels);
				} else if constexpr (Q == Query::Active) {
					return OpenActive(L, Grid.get(), &Pixels);
				} else if constexpr (Q == Query::Revision) {
					return BlockGrid::GetRevision(L, Grid.get());
				} else if constexpr (Q == Query::WorldPixel) {
					BlockGrid::WorldToCell(L, Grid.get());
					return PushPixel(L, Pixels.FromCell(ReadCell(L, -1)));
				} else if constexpr (Q == Query::Packed || Q == Query::Available || Q == Query::Region) {
					if (lua_gettop(L) == 1) {
						lua_settop(L, 3);
						MapRectangle(L, Pixels.Bounds());
					} else {
						MapRectangle(L, Pixels.Bounds(ReadPixel(L, 2), ReadPixel(L, 3)));
					}
					if constexpr (Q == Query::Available) return BlockGrid::IsRegionAvailable(L, Grid.get());
					if constexpr (Q == Query::Packed) return BlockGrid::ReadPacked(L, Grid.get());
					BlockGrid::ReadRegion(L, Grid.get());
					AddPixelPositions(L, Pixels);
					return 1;
				} else if constexpr (Q == Query::World || Q == Query::Get || Q == Query::Value) {
					PushCell(L, Pixels.ToCell(ReadViewPoint<Tiled>(L, 2)));
					lua_replace(L, 2);
					if constexpr (Q == Query::World) return BlockGrid::CellToWorld(L, Grid.get());
					if constexpr (Q == Query::Get) return BlockGrid::GetBlock(L, Grid.get());
					return BlockGrid::GetValue(L, Grid.get());
				} else {
					// These four queries need only the live owner and its coordinate system.
					static_assert(Q == Query::Pick || Q == Query::Size || Q == Query::Pixel || Q == Query::Cell);
					(void)ReadTarget(L, Grid.get(), false, true);
					if constexpr (Q == Query::Pick) return PickPixel(L, Pixels, *Grid);
					if constexpr (Q == Query::Size) return PushPixel(L, Pixels.GetSize());
					if constexpr (Q == Query::Pixel) return PushPixel(L, Pixels.FromCell(ReadCell(L, 2)));
					PushCell(L, Pixels.ToCell(ReadViewPoint<Tiled>(L, 2)));
					return 1;
				}
			});
		}

		enum class Tool { Set, Remove, Value, Fill, Clear, Copy, Move, Packed, Line, Rect, Circle, Disk, Flood };

		// An explicit nil erases. Missing ink is a call error so a missing argument
		// never silently clears a drawing.
		Block Ink(lua_State *L, EditWriter &Writer, int Index) {
			if (lua_isnil(L, Index)) {
				if (!lua_isnoneornil(L, Index + 1))
					throw std::invalid_argument("[PixelGrid:Argument] Air has no orientation");
				return {};
			}
			return Writer.Material(Index, Index + 1);
		}

		bool Diagonal(lua_State *L) {
			if (!lua_isnoneornil(L, 5) && !lua_isboolean(L, 5))
				throw std::invalid_argument("[PixelGrid:Argument] Expected a diagonal boolean");
			return lua_toboolean(L, 5);
		}

		int BeginFloodFill(lua_State *L) {
			return InvokeNativeCallback(L, [&] {
				const auto &V = Self<false>(L);
				const auto Grid = V.Lock();
				auto H = OpenEdit(L, Grid.get(), 6);
				EditWriter Writer(L, *H, EditWriter::Mode::Immediate);
				const auto Seed = ReadPixel(L, 2);
				const auto Adjacent = Diagonal(L);
				const auto Replacement = Ink(L, Writer, 3);
				return PushFlood(L, std::move(H), V.Pixels, Seed, Replacement, Adjacent);
			});
		}

		void Paint(lua_State *L, const PixelGrid &Pixels, EditWriter &Writer, Tool Action) {
			const auto A = ReadPixel(L, 2);
			switch (Action) {
			case Tool::Set: Writer.Append(Write{SingleCell(Pixels.ToCell(A)), Writer.Material(3, 4)}, 1); break;
			case Tool::Remove: Writer.Append(Write{SingleCell(Pixels.ToCell(A)), {}}, 1); break;
			case Tool::Value: Writer.SetValue(Pixels.ToCell(A)); break;
			case Tool::Fill:
			case Tool::Clear: {
				const auto R = Pixels.Bounds(A, ReadPixel(L, 3));
				const auto Visits = Volume(R, Writer.Remaining());
				Writer.Append(Write{R, Action == Tool::Fill ? Writer.Material(4, 5) : Block{}}, Visits);
				break;
			}
			case Tool::Copy:
			case Tool::Move: {
				const auto T = Pixels.TransferRegion(A, ReadPixel(L, 3), ReadPixel(L, 4), Action == Tool::Move);
				Writer.Append(T, 2 * Volume(T.Source, Writer.Remaining() / 2));
				break;
			}
			case Tool::Packed: Writer.WritePacked(Pixels.Bounds(A, ReadPixel(L, 3))); break;
			case Tool::Line: Writer.Draw(Pixels.Line(A, ReadPixel(L, 3), Ink(L, Writer, 4))); break;
			case Tool::Rect: Writer.Draw(Pixels.Outline(A, ReadPixel(L, 3), Ink(L, Writer, 4))); break;
			case Tool::Circle:
			case Tool::Disk: {
				if (lua_type(L, 3) != LUA_TNUMBER) throw std::invalid_argument("[PixelGrid:Argument] Expected an integer radius");
				Writer.Draw(Pixels.Circle(A, Integer(lua_tonumber(L, 3)), Ink(L, Writer, 4), Action == Tool::Disk));
				break;
			}
			case Tool::Flood: {
				const auto Visits = Volume(Pixels.Bounds(), Writer.Remaining());
				const auto Adjacent = Diagonal(L);
				const auto Replacement = Ink(L, Writer, 3);
				Writer.Append(Pixels.Flood(Writer.Source(), A, Replacement, Adjacent), Visits);
				break;
			}
			}
		}

		template<bool Editing, Tool Action, bool Tiled = false> int WritePixels(lua_State *L) {
			return InvokeNativeCallback(L, [&] {
				const auto &V = Self<Editing, Tiled>(L);
				// Forward one-shot placements without pinning a copy of the entire
				// field. The underlying methods retain capability and admission checks.
				if constexpr (!Editing && (Action == Tool::Set || Action == Tool::Remove)) {
					const auto Grid = V.Lock();
					PushCell(L, V.Pixels.ToCell(ReadViewPoint<Tiled>(L, 2)));
					lua_replace(L, 2);
					if constexpr (Action == Tool::Set) return BlockGrid::SetBlock(L, Grid.get());
					return BlockGrid::RemoveBlock(L, Grid.get());
				}
				if constexpr (!Editing && (Action == Tool::Fill || Action == Tool::Clear)) {
					const auto Grid = V.Lock();
					MapRectangle(L, V.Pixels.Bounds(ReadPixel(L, 2), ReadPixel(L, 3)));
					if constexpr (Action == Tool::Fill) return BlockGrid::Fill(L, Grid.get());
					return BlockGrid::Clear(L, Grid.get());
				}
				auto Edit = Editing ? V.Edit : OpenEdit(L, V.Lock().get(), 0);
				try {
					EditWriter Writer(L, *Edit, Editing ? EditWriter::Mode::Batch : EditWriter::Mode::Immediate);
					if constexpr (Tiled) {
						static_assert(!Editing && Action == Tool::Value);
						Writer.SetValue(V.Pixels.ToCell(ReadViewPoint<true>(L, 2)));
					} else {
						Paint(L, V.Pixels, Writer, Action);
					}
					if constexpr (Editing) return 0;
					return CommitEdit(L, *Edit);
				} catch (...) {
					CancelEdit(*Edit);
					throw;
				}
			});
		}

		int Commit(lua_State *L) {
			return InvokeNativeCallback(L, [&] { return CommitEdit(L, *Self<true>(L).Edit); });
		}

		int Cancel(lua_State *L) {
			return InvokeNativeCallback(L, [&] {
				CancelEdit(*Self<true>(L).Edit);
				return 0;
			});
		}

		template<bool Editing, bool Tiled> int PushView(lua_State *L, ViewType<Tiled> Value) {
			using View = ViewType<Tiled>;
			const auto *Name = Tiled ? TileName : Editing ? EditName : ViewName;
			new (lua_newuserdatadtor(L, sizeof(View), [](void *P) { std::destroy_at(static_cast<View *>(P)); }))
				View(std::move(Value));
			if (luaL_newmetatable(L, Name)) {
				const luaL_Reg Writes[] = {
					{"SetPixel", WritePixels<Editing, Tool::Set>}, {"RemovePixel", WritePixels<Editing, Tool::Remove>},
					{"SetValue", WritePixels<Editing, Tool::Value>}, {"Fill", WritePixels<Editing, Tool::Fill>},
					{"Clear", WritePixels<Editing, Tool::Clear>}, {"CopyRegion", WritePixels<Editing, Tool::Copy>},
					{"MoveRegion", WritePixels<Editing, Tool::Move>}, {"WritePacked", WritePixels<Editing, Tool::Packed>},
					{"DrawLine", WritePixels<Editing, Tool::Line>}, {"DrawRect", WritePixels<Editing, Tool::Rect>},
					{"DrawCircle", WritePixels<Editing, Tool::Circle>}, {"FillCircle", WritePixels<Editing, Tool::Disk>},
					{"FloodFill", WritePixels<Editing, Tool::Flood>}, {nullptr, nullptr}};
				const luaL_Reg Points[] = {
					{"Raycast", Raycast<Tiled>}, {"PlacePixel", Modify<BlockGrid::PlaceBlock, Tiled>},
					{"BreakPixel", Modify<BlockGrid::BreakBlock, Tiled>}, {"ReplacePixel", Modify<BlockGrid::ReplaceBlock, Tiled>},
					{"GetSize", Read<Query::Size, Tiled>}, {"GetRevision", Read<Query::Revision, Tiled>},
					{"PixelToCell", Read<Query::Cell, Tiled>}, {"CellToPixel", Read<Query::Pixel, Tiled>},
					{"PixelToWorld", Read<Query::World, Tiled>}, {"WorldToPixel", Read<Query::WorldPixel, Tiled>},
					{"PickPixel", Read<Query::Pick, Tiled>}, {"IsPixelAvailable", Read<Query::PixelAvailable, Tiled>},
					{"GetPixel", Read<Query::Get, Tiled>}, {"GetValue", Read<Query::Value, Tiled>}, {nullptr, nullptr}};
				const luaL_Reg Tiles[] = {
					{"SetPixel", Modify<BlockGrid::SetBlock, true>}, {"RemovePixel", Modify<BlockGrid::RemoveBlock, true>},
					{"SetValue", WritePixels<false, Tool::Value, true>},
					{"GetTileCount", Read<Query::TileCount, true>}, {"GetTileSize", Read<Query::TileSize, true>},
					{"GetTile", Read<Query::Tile, true>}, {"GetWindow", Read<Query::Window, true>},
					{"Locate", Read<Query::Locate, true>}, {nullptr, nullptr}};
				const luaL_Reg Direct[] = {
					{"BeginFloodFill", BeginFloodFill},
					{"ReplaceRegion", Modify<BlockGrid::ReplaceRegion>},
					{"IsRegionAvailable", Read<Query::Available>}, {"ReadPacked", Read<Query::Packed>},
					{"ReadRegion", Read<Query::Region>},
					{"FindConnected", Read<Query::Connected>}, {"FindActive", Read<Query::Active>},
					{"BeginEdit", Read<Query::Begin>}, {nullptr, nullptr}};
				const luaL_Reg Finish[] = {{"Commit", Commit}, {"Cancel", Cancel}, {nullptr, nullptr}};
				lua_newtable(L);
				const auto Register = [&](const luaL_Reg *Methods) {
					for (auto *M = Methods; M->name; ++M) {
						lua_pushcfunction(L, M->func, M->name);
						lua_setfield(L, -2, M->name);
					}
				};
				if constexpr (!Editing) Register(Points);
				if constexpr (Tiled) Register(Tiles);
				else {
					Register(Writes);
					Register(Editing ? Finish : Direct);
				}
				lua_setreadonly(L, -1, true);
				lua_setfield(L, -2, "__index");
				lua_pushstring(L, Name);
				lua_setfield(L, -2, "__metatable");
				lua_setreadonly(L, -1, true);
			}
			lua_setmetatable(L, -2);
			return 1;
		}
	}

	int OpenLibPixelGrid(lua_State *L) {
		const luaL_Reg Library[] = {{"new", New<false>}, {"tiled", New<true>}, {nullptr, nullptr}};
		luaL_register(L, "PixelGrid", Library);
		lua_setreadonly(L, -1, true);
		lua_pop(L, 1);
		return 0;
	}
}
