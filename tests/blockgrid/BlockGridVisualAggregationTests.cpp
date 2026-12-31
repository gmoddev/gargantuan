// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "render/BlockGridVisualAggregation.hpp"
#include "render/RenderGeometrySelection.hpp"
#include "gargantuan/blockgrid/Assets.hpp"
#include "gargantuan/blockgrid/Edit.hpp"

#include <iostream>
#include <set>
#include <stdexcept>
#include <tuple>

using namespace gargantuan;
namespace {
	void Require(bool Value,const char *Message) { if (!Value) throw std::runtime_error(Message); }
	using UnitFace=std::tuple<int,int,int,unsigned,std::uint16_t,std::uint8_t>;
	void Exact(const blockgrid::Field &Field,blockgrid::Cell Page, std::optional<blockgrid::Region> Occupied = {}) {
		std::set<UnitFace> Expected,Actual;
		for (int Z=Page.Z;Z<Page.Z+32;++Z) for (int Y=Page.Y;Y<Page.Y+32;++Y) for (int X=Page.X;X<Page.X+32;++X) {
			const blockgrid::Cell Cell{X,Y,Z}; const auto Value=Field.Get(Cell);
			for (unsigned Face=0;Face<6;++Face)
				if (BlockGridFaceAggregatable(Field,Value,Face) && !BlockGridFaceCovered(Field,Cell,Face))
					Expected.emplace(X,Y,Z,Face,Value.Definition,Value.Orientation);
		}
		std::vector<BlockGridFaceRectangle> Rectangles;
		const auto Before=Field.GetGeometryRevision();
		Require(BuildBlockGridFaceRectangles(Field,Page,196'608,Rectangles,Occupied),"exact candidate failed");
		Require(Field.GetGeometryRevision()==Before,"visual preparation mutated the source");
		for (const auto &Rectangle:Rectangles) {
			Require(Rectangle.Width && Rectangle.Height,"empty rectangle");
			const auto Axis=Rectangle.Face/2,U=(Axis+1)%3,V=(Axis+2)%3;
			for (unsigned Y=0;Y<Rectangle.Height;++Y) for (unsigned X=0;X<Rectangle.Width;++X) {
				std::array<int,3> Position{Rectangle.Anchor.X,Rectangle.Anchor.Y,Rectangle.Anchor.Z};
				Position[U]+=X; Position[V]+=Y;
				Require(Actual.emplace(Position[0],Position[1],Position[2],Rectangle.Face,
					Rectangle.Value.Definition,Rectangle.Value.Orientation).second,"duplicate face coverage");
			}
		}
		Require(Expected==Actual,"greedy rectangles changed exposed face coverage/material/orientation");
	}
	void Fill(blockgrid::Field &Field,blockgrid::Region Bounds,blockgrid::Block Value) {
		const blockgrid::Write Write{Bounds,Value}; Require(Field.Apply(std::span(&Write,1)),"seed/edit unchanged");
	}
	void SelectionAndProjection() {
		RenderProjectedObject Object;
		Object.Item.Object={11,7}; Object.Mesh=RenderMeshIdentity{20,3,RenderMeshDomain::BlockGrid};
		auto Variants=std::make_shared<std::vector<RenderGeometryVariant>>();
		Variants->push_back({{21,3,RenderMeshDomain::BlockGrid},1,1,{},100,80});
		Object.GeometryVariants=Variants;
		RenderGeometrySelectionState State;
		const auto Ready=[](const auto &){return true;};
		Require(!SelectRenderGeometryVariant(Object,9,90,true,Ready,State),"variant entered before threshold");
		Require(SelectRenderGeometryVariant(Object,9,101,true,Ready,State),"distant variant not selected");
		Require(SelectRenderGeometryVariant(Object,9,90,true,Ready,State),"hysteresis did not retain variant");
		Require(!SelectRenderGeometryVariant(Object,9,79,true,Ready,State),"near variant did not return to fine");
		Require(!SelectRenderGeometryVariant(Object,9,101,true,[](const auto &){return false;},State),"unready mesh selected");
		Require(!SelectRenderGeometryVariant(Object,10,90,true,Ready,State),"view lifetime inherited old hysteresis");
		Require(!SelectRenderGeometryVariant(Object,10,101,false,Ready,State),"disabled view selected variant");
		const auto Vertices=std::make_shared<const std::vector<RenderVertex>>(std::vector<RenderVertex>{
			{{0,0,0}},{{1,0,0}},{{0,1,0}}});
		const auto Indices=std::make_shared<const std::vector<std::uint32_t>>(std::vector<std::uint32_t>{0,1,2});
		RenderPublication Initial; Initial.Id=1; Initial.FullResync=true;
		Initial.Frame.ViewportWidth=Initial.Frame.ViewportHeight=100;
		Initial.MeshCreates.push_back({*Object.Mesh,1,1,Vertices,Indices,{{0,0,0},{1,1,0}}});
		Initial.MeshCreates.push_back({Variants->front().Mesh,1,1,Vertices,Indices,{{0,0,0},{1,1,0}}});
		Initial.Creates.push_back({Object.Item,Object.Mesh,{},true,{},Variants});
		RenderProjection Projection;
		(void)Projection.Apply(Initial);
		Require(Projection.GetObjects().at(Object.Item.Object).GeometryVariants==Variants,"projection discarded variant association");
		RenderPublication Removal; Removal.Id=2; Removal.BaseId=1; Removal.Frame=Initial.Frame;
		Removal.MeshRemoves.push_back({Variants->front().Mesh});
		bool Denied=false;
		try { (void)Projection.Apply(Removal); } catch (const std::invalid_argument &) { Denied=true; }
		Require(Denied && Projection.GetLastPublicationId()==1 && Projection.GetMeshCount()==2,"retained variant removal was not atomic");
		const auto Reject=[&](const std::function<void(RenderGeometryVariant&)> &Mutate) {
			auto Bad=std::make_shared<std::vector<RenderGeometryVariant>>(*Variants); Mutate(Bad->front());
			auto Packet=Initial; Packet.Creates.front().GeometryVariants=Bad;
			RenderProjection Test; bool Rejected=false;
			try { (void)Test.Apply(Packet); } catch (const std::invalid_argument &) { Rejected=true; }
			Require(Rejected && Test.GetSize()==0 && Test.GetMeshCount()==0,"invalid variant mutated projection");
		};
		Reject([](auto &Variant){Variant.VertexRevision=2;});
		Reject([](auto &Variant){Variant.TopologyRevision=2;});
		Reject([](auto &Variant){Variant.ExitDistance=Variant.EnterDistance;});
		Reject([](auto &Variant){Variant.Mesh.Domain=RenderMeshDomain::Terrain;});
		Reject([](auto &Variant){Variant.Primitives=std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(
			std::vector<RenderPrimitiveMaterialState>{{0,6,{}}});});
	}
	void Run() {
		SelectionAndProjection();
		blockgrid::Field Solid;
		Fill(Solid,{{0,0,0},{32,32,32}},{blockgrid::Stone,0});
		std::vector<BlockGridFaceRectangle> Rectangles;
		Require(BuildBlockGridFaceRectangles(Solid,{0,0,0},6,Rectangles) && Rectangles.size()==6,"solid did not reduce to six faces");
		Require(!BuildBlockGridFaceRectangles(Solid,{0,0,0},5,Rectangles) && Rectangles.empty(),"budget did not reject atomically");
		// Logical tiles consume a complete halo without materializing a live grid.
		blockgrid::Field DefinitionsOnly;
		std::vector<blockgrid::Block> Logical(34*34*34);
		for (int Z=1;Z<=32;++Z) for (int Y=1;Y<=32;++Y) for (int X=1;X<=32;++X)
			Logical[Z*34*34+Y*34+X]={blockgrid::Stone,0};
		Require(BuildLogicalBlockGridFaceRectangles(DefinitionsOnly,{0,0,0},Logical,6,Rectangles) && Rectangles.size()==6,
			"logical solid without resident cells must aggregate to six faces");
		Require(DefinitionsOnly.GetOccupiedCount()==0,"logical visual preparation materialized authoritative cells");
		Require(!BuildLogicalBlockGridFaceRectangles(DefinitionsOnly,{0,0,0},std::span(Logical).first(100),6,Rectangles) && Rectangles.empty(),
			"missing logical halo must fail atomically, never become air");
		Logical[0]={999,0};
		Require(!BuildLogicalBlockGridFaceRectangles(DefinitionsOnly,{0,0,0},Logical,6,Rectangles) && Rectangles.empty(),
			"unresolved logical definition must fail before geometry preparation");
		Exact(Solid,{0,0,0});
		Fill(Solid,{{15,0,15},{17,32,17}},{}); Exact(Solid,{0,0,0});
		Fill(Solid,{{31,0,0},{33,1,32}},{blockgrid::Stone,0}); Exact(Solid,{0,0,0}); Exact(Solid,{32,0,0});
		Fill(Solid,{{31,0,0},{32,1,32}},{}); Exact(Solid,{0,0,0}); Exact(Solid,{32,0,0});
		blockgrid::Field Negative;
		Fill(Negative,{{-32,-1,-32},{0,0,0}},{blockgrid::Brick,0}); Exact(Negative,{-32,-32,-32});
		Require(!BuildBlockGridFaceRectangles(Negative,{-1,0,0},100,Rectangles),"unaligned page accepted");
		// XY, XZ and YZ layers with negative origins, a hole and a wall
		// crossing the page. The oracle always scans the entire page.
		for (unsigned Axis = 0; Axis < 3; ++Axis) {
			const auto Cell = [Axis](int U, int V, int Depth) {
				const std::array<int, 3> P{Depth, U, V};
				return blockgrid::Cell{P[Axis], P[(Axis + 1) % 3], P[(Axis + 2) % 3]};
			};
			const blockgrid::Region Plane{Cell(-23,-19,-1), Cell(0,-2,0)};
			blockgrid::Field Layer;
			Fill(Layer, Plane, {blockgrid::Stone,0});
			Fill(Layer, {Cell(-21,-5,-1), Cell(-15,-4,0)}, {});
			Fill(Layer, {Cell(-3,-6,0), Cell(-1,-2,1)}, {blockgrid::Brick,0});
			Fill(Layer, {Cell(0,-12,-1), Cell(1,-8,0)}, {blockgrid::Stone,0});
			Exact(Layer, {-32,-32,-32}, Plane);
		}
		constexpr int Edge = blockgrid::CoordinateLimit;
		blockgrid::Field Border;
		const blockgrid::Region Strip{{-Edge,Edge-1,-2},{-Edge+5,Edge,0}};
		Fill(Border, Strip, {blockgrid::Brick,0});
		Exact(Border, {-Edge,Edge-32,-32}, Strip);
		for (const auto Box : {blockgrid::Region{{-1,0,0},{1,1,1}}, blockgrid::Region{{0,0,0},{33,1,1}},
							   blockgrid::Region{{1,1,1},{2,1,2}}})
			Require(!BuildBlockGridFaceRectangles(Solid,{0,0,0},16,Rectangles,Box) && Rectangles.empty(),
				"invalid clip accepted");
		for (unsigned Orientation=0;Orientation<24;++Orientation) {
			blockgrid::Field Mixed;
			for (auto Shape:{blockgrid::Shape::Slab,blockgrid::Shape::Wedge,blockgrid::Shape::Stairs}) {
				blockgrid::Definition Definition; Definition.Key="project:partial"; Definition.Geometry=Shape;
				Require(Mixed.Define(Definition,Mixed.GetDefinitionCount()!=0),"partial definition unchanged");
				if (Mixed.GetOccupiedCount()) Fill(Mixed,{{0,0,0},{3,1,1}},{});
				Fill(Mixed,{{0,0,0},{1,1,1}},{Mixed.GetDefinitionId("project:partial"),static_cast<std::uint8_t>(Orientation)});
				Fill(Mixed,{{1,0,0},{3,1,1}},{blockgrid::Stone,static_cast<std::uint8_t>(Orientation)});
				Require(!BlockGridFaceAggregatable(Mixed,Mixed.Get({0,0,0}),0),"partial shape merged as cube");
				Exact(Mixed,{0,0,0});
			}
		}
		// Resolved pinned cube faces: sampler period must preserve per-cell UV resets.
		const auto TextureCase=[](float Scale,RenderTextureWrap Wrap,RenderOpacityMode Opacity,bool FullyOpaque) {
			blockgrid::Field Field;
			auto Binding=std::make_shared<blockgrid::AssetBinding>();
			Binding->Material=std::string(32,'1');
			Binding->Pins.push_back({Binding->Material,std::string(64,'2'),static_cast<std::uint8_t>(AssetKind::Material)});
			for (auto &UV:Binding->FaceUV) { UV.Scale=Scale; UV.QuarterTurns=1; }
			auto Resolved=std::make_shared<blockgrid::ResolvedBlockAssets>();
			RenderMaterialState Material; Material.BaseColorTexture=RenderTextureIdentity{1,1}; Material.OpacityMode=Opacity;
			Material.TextureSamplers[0].WrapU=Wrap; Material.TextureSamplers[0].WrapV=Wrap;
			Resolved->Material=Material; Resolved->FullyOpaque=FullyOpaque; Binding->Resolved=Resolved;
			blockgrid::Definition Definition; Definition.Key="project:textured"; Definition.Assets=Binding;
			Require(Field.Define(Definition),"textured definition unchanged");
			Fill(Field,{{0,0,0},{3,2,4}},{Field.GetDefinitionId(Definition.Key),7});
			Exact(Field,{0,0,0});
			return BlockGridFaceAggregatable(Field,Field.Get({0,0,0}),0);
		};
		Require(TextureCase(1,RenderTextureWrap::Repeat,RenderOpacityMode::Opaque,true),"repeat period denied");
		Require(TextureCase(2,RenderTextureWrap::MirroredRepeat,RenderOpacityMode::Opaque,true),"even mirror period denied");
		Require(!TextureCase(1,RenderTextureWrap::MirroredRepeat,RenderOpacityMode::Opaque,true),"odd mirror phase accepted");
		Require(!TextureCase(.5f,RenderTextureWrap::Repeat,RenderOpacityMode::Opaque,true),"fractional reset accepted");
		Require(!TextureCase(1,RenderTextureWrap::ClampToEdge,RenderOpacityMode::Opaque,true),"clamp reset accepted");
		Require(!TextureCase(1,RenderTextureWrap::Repeat,RenderOpacityMode::Masked,false),"cutout merged");
		Require(!TextureCase(1,RenderTextureWrap::Repeat,RenderOpacityMode::Transparent,false),"transparent merged");
	}
}
int main() {
	try { Run(); return 0; }
	catch (const std::exception &Error) { std::cerr<<"[BlockGrid:VisualAggregationTest] "<<Error.what()<<'\n'; return 1; }
}
