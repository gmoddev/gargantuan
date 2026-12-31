#pragma once
#include "../blockgrid/PixelGrid.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/blockgrid/Traversal.hpp"

namespace gargantuan::blockgrid::binding {
	BlockGrid& ReadTarget(lua_State* L,Instance* Object,bool Edit=false,bool AllowMissing=false);
	Cell ReadCell(lua_State* L,int Index,bool Exclusive=false);
	std::string_view StringAt(lua_State* L,int Index);
	Block ReadBlock(lua_State* L,const Field& Source,int Key,int Orientation);
	void PushBlock(lua_State* L,const Field& Source,Block B);
	void PushText(lua_State* L,std::string_view S);
	int SubmitRequest(lua_State* L,BlockGrid& Grid,std::shared_ptr<EditRequest> Edit);
	Filter ReadFilter(lua_State* L,int Index,const Field& Source);

	Pixel ReadPixel(lua_State *L, int Index);
	int PushPixel(lua_State *L, std::optional<Pixel> P);
	int OpenConnected(lua_State *L, Instance *Object, const PixelGrid *View);
	int OpenActive(lua_State *L, Instance *Object, const PixelGrid *View);

	// Both Luau edit types share one owner, pin budget, revision check and commit path.
	struct Handle;
	std::shared_ptr<Handle> OpenEdit(lua_State *L, Instance *Object, int ExpectedRevision);
	int PushFlood(lua_State *L, std::shared_ptr<Handle> Edit, const PixelGrid &Layer, Pixel Seed, Block Ink, bool Diagonal);
	void CancelEdit(Handle &Edit);
	int CommitEdit(lua_State *L, Handle &Edit);

	class EditWriter {
	  public:
		enum class Mode { Batch, Immediate };
		EditWriter(lua_State *L, Handle &Edit, Mode Use = Mode::Batch);
		const Field &Source() const;
		std::size_t Remaining() const;
		Block Material(int Key, int Orientation);
		void SetValue(Cell Position);
		void WritePacked(Region Bounds);
		void Append(Operation Op, std::size_t Visits);
		void Append(PixelFlood &&Fill);
		void Draw(std::span<const Write> Runs);

	  private:
		lua_State *L;
		Handle &Session;
		Mode Use;
		std::shared_ptr<BlockGrid> Grid;
		void Stage(std::span<Operation> Commands, std::size_t Visits);
	};
}
