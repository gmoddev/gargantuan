#include "gargantuan/blockgrid/Assets.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/runtime/WorldVisualPolicy.hpp"
#include "BlockGridVisualAggregation.hpp"
#include "BlockGridFaceMaterial.hpp"
#include "BlockGridVisualClipping.hpp"
#include "LogicalDrawOrder.hpp"
#include "gargantuan/blockgrid/VisualSource.hpp"
#include "terrain/ThroughputTrace.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <glm/ext/matrix_transform.hpp>
#include <cmath>
#include <limits>
#include <memory>
#include <set>

namespace gargantuan {
	namespace {
		constexpr std::size_t FaceBytes = 4 * sizeof(RenderVertex) + 6 * sizeof(std::uint32_t);
		constexpr std::size_t MeshRecordBytes = sizeof(RenderMeshCreate) + sizeof(RenderObjectCreate) +
			sizeof(RenderMeshRemove) + sizeof(RenderObjectUpdate);
		using CubeSlots = std::map<std::array<std::int32_t, 3>, std::uint32_t>;
		constexpr std::size_t CubeVertices = 24;

		std::array<std::uint8_t, 4> VertexTint(const blockgrid::Definition &Definition) {
			std::array<std::uint8_t, 4> Tint{0, 0, 0, 255};
			for (unsigned C = 0; C < 3; ++C) Tint[C] = static_cast<std::uint8_t>(std::lround(Definition.Color[C] * 255.0f));
			return Tint;
		}

		glm::vec3 Vector(const blockgrid::Point &Point) {
			return {Point[0], Point[1], Point[2]};
		}

		unsigned MaterialFace(glm::vec3 Normal) {
			unsigned Axis=1;
			if (std::abs(Normal.x)>std::abs(Normal.y)) Axis=0;
			if (std::abs(Normal.z)>std::abs(Normal[Axis])) Axis=2;
			return 2*Axis+unsigned(Normal[Axis]<0);
		}

		void PrimitiveUV(RenderVertex &Vertex, blockgrid::Cell Cell, std::uint8_t Orientation,
			const blockgrid::Definition &Definition, unsigned Face) {
			const auto &Basis=blockgrid::Basis(Orientation);
			const glm::mat3 Rotation(Vector(Basis[0]),Vector(Basis[1]),Vector(Basis[2]));
			const auto Local=glm::transpose(Rotation)*(Vertex.Position-glm::vec3(Cell.X,Cell.Y,Cell.Z)-glm::vec3(.5f));
			glm::vec3 U,V;
			switch (Face) {
			case 0: U={0,0,-1}; V={0,1,0}; break;
			case 1: U={0,0,1}; V={0,1,0}; break;
			case 2: U={1,0,0}; V={0,0,-1}; break;
			case 3: U={1,0,0}; V={0,0,1}; break;
			case 4: U={1,0,0}; V={0,1,0}; break;
			default: U={-1,0,0}; V={0,1,0}; break;
			}
			glm::vec2 UV(glm::dot(Local,U),glm::dot(Local,V));
			const auto Options=Definition.Assets?Definition.Assets->FaceUV[Face]:blockgrid::AssetBinding::UV{};
			for (unsigned I=0;I<Options.QuarterTurns;++I) { UV={-UV.y,UV.x}; const auto Old=U; U=-V; V=Old; }
			Vertex.TextureCoordinate=(UV+glm::vec2(.5f))*Options.Scale;
			auto Tangent=Rotation*U;
			Tangent-=Vertex.Normal*glm::dot(Tangent,Vertex.Normal);
			if (glm::length(Tangent)>1e-6f) Vertex.Tangent=glm::vec4(glm::normalize(Tangent),1.f);
		}

		blockgrid::Cell FaceNeighbor(blockgrid::Cell Position, unsigned Face, int Distance) {
			glm::ivec3 Neighbor(Position.X, Position.Y, Position.Z);
			Neighbor[Face / 2] += (Face & 1) ? -Distance : Distance;
			return {Neighbor.x, Neighbor.y, Neighbor.z};
		}

		bool Covered(const blockgrid::Field &Field, blockgrid::Cell Position, unsigned Face) {
			const auto Adjacent = FaceNeighbor(Position, Face, 1);
			if (!blockgrid::ValidCell(Adjacent)) return false;
			const auto Block = Field.Get(Adjacent);
			if (Block.Definition <= blockgrid::Brick) return Block.Definition != blockgrid::Air;
			const auto &Definition = Field.GetDefinition(Block.Definition);
			if (Definition.Assets) {
				const auto &View = Definition.Assets->Resolved;
				if (!View || View->VisualMesh || !View->FullyOpaque) return false;
			}
			return (blockgrid::GetGeometry(Definition.Geometry, Block.Orientation).FullFaces & (1u << (Face ^ 1))) != 0;
		}
		std::optional<bool> ClipNativeDescriptor(RenderMeshCreate &Mesh,std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> &Primitives,
			const blockgrid::Definition &Definition,std::uint8_t Orientation,const blockgrid_visual::Box &Clip,std::size_t Budget){
			const auto *View=Definition.Assets?Definition.Assets->Resolved.get():nullptr;
			if(Definition.Geometry==blockgrid::Shape::Mesh||(View&&View->VisualMesh))return {};
			auto Vertices=std::make_shared<std::vector<RenderVertex>>();auto Indices=std::make_shared<std::vector<std::uint32_t>>();
			std::vector<RenderPrimitiveMaterialState> Ranges;bool Within=true;
			const auto Emit=[&](const blockgrid_visual::Polygon &P,const RenderMaterialState &Material){
				if(P.size()<3||!Within)return;const auto N=(P.size()-2)*3;
				const auto Bytes=P.size()*sizeof(RenderVertex)+N*sizeof(std::uint32_t)+sizeof(RenderPrimitiveMaterialState);
				if(Bytes>Budget){Within=false;return;}Budget-=Bytes;
				const auto First=static_cast<std::uint32_t>(Vertices->size()),Start=static_cast<std::uint32_t>(Indices->size());
				Vertices->insert(Vertices->end(),P.begin(),P.end());for(std::uint32_t I=1;I+1<P.size();++I)Indices->insert(Indices->end(),{First,First+I,First+I+1});
				if(!Ranges.empty()&&Ranges.back().Material==Material)Ranges.back().IndexCount+=static_cast<std::uint32_t>(N);
				else Ranges.push_back({Start,static_cast<std::uint32_t>(N),Material});
			};
			for(std::size_t I=0;I<Mesh.Indices->size();I+=3){
				blockgrid_visual::Polygon P{(*Mesh.Vertices)[(*Mesh.Indices)[I]],(*Mesh.Vertices)[(*Mesh.Indices)[I+1]],(*Mesh.Vertices)[(*Mesh.Indices)[I+2]]};
				bool Coplanar=false;for(unsigned A=0;A<3;++A)for(auto B:{Clip.Minimum[A],Clip.Maximum[A]})if(B>0&&B<1)
					Coplanar|=std::ranges::all_of(P,[&](const auto &V){return std::abs(V.Position[A]-B)<1e-6f;});
				if(Coplanar)continue;RenderMaterialState Material;
				if(Primitives)for(const auto &R:*Primitives)if(I>=R.FirstIndex&&I<R.FirstIndex+R.IndexCount){Material=R.Material;break;}
				Emit(blockgrid_visual::Intersect(std::move(P),Clip),Material);
			}
			std::vector<std::vector<blockgrid_visual::Polygon>> Pieces;
			const auto ShapeFaces=[&](blockgrid::Shape Shape,std::uint8_t Rotation,glm::vec3 Center,glm::vec3 Size){
				std::vector<blockgrid_visual::Polygon> Faces;for(const auto &F:blockgrid::GetGeometry(Shape,Rotation).Faces){blockgrid_visual::Polygon P;
					for(unsigned I=0;I<F.Count;++I){RenderVertex V;V.Position=Center+(Vector(F.Corners[I])-glm::vec3(.5f))*Size;P.push_back(V);}Faces.push_back(std::move(P));}return Faces;};
			if(Definition.Geometry==blockgrid::Shape::Stairs||Definition.Geometry==blockgrid::Shape::Slab){
				for(const auto &P:blockgrid::GetGeometry(Definition.Geometry,Orientation).Collision){const auto &B=blockgrid::Basis(P.Orientation);
					const glm::mat3 Rotation(Vector(B[0]),Vector(B[1]),Vector(B[2]));
					const auto S=glm::abs(Rotation[0])*P.Size[0]+glm::abs(Rotation[1])*P.Size[1]+glm::abs(Rotation[2])*P.Size[2];
					Pieces.push_back(ShapeFaces(blockgrid::Shape::Cube,0,Vector(P.Center),S));}
			}else Pieces.push_back(ShapeFaces(Definition.Geometry,Orientation,glm::vec3(.5f),glm::vec3(1)));
			const auto &B=blockgrid::Basis(Orientation);const glm::mat3 Rotation(Vector(B[0]),Vector(B[1]),Vector(B[2]));
			for(unsigned A=0;A<3;++A)for(unsigned Side=0;Side<2;++Side){const float Boundary=Side?Clip.Maximum[A]:Clip.Minimum[A];if(Boundary<=0||Boundary>=1)continue;
				for(const auto &Piece:Pieces){auto P=blockgrid_visual::ConvexSection(Piece,A,Boundary,!Side);P=blockgrid_visual::Intersect(std::move(P),Clip);
					if(P.size()<3)continue;const auto Face=MaterialFace(glm::transpose(Rotation)*P.front().Normal);
					for(auto &V:P){V.Tint=VertexTint(Definition);PrimitiveUV(V,{0,0,0},Orientation,Definition,Face);}
					Emit(P,View?View->FaceMaterials[Face].value_or(View->Material.value_or(RenderMaterialState{})):RenderMaterialState{});
				}}
			if(!Within)return {};if(Indices->empty())return false;Mesh.Vertices=std::move(Vertices);Mesh.Indices=std::move(Indices);
			Primitives=std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(std::move(Ranges));return true;
		}

		std::size_t UploadBytes(const RenderMeshCreate &Mesh) {
			return Mesh.Vertices->size() * sizeof(RenderVertex) + Mesh.Indices->size() * sizeof(std::uint32_t);
		}

		constexpr std::int32_t PageStart(std::int32_t Value, std::int32_t Side) noexcept {
			const auto Remainder = Value % Side;
			return Value - Remainder - (Remainder < 0 ? Side : 0);
		}

		std::optional<RenderMeshCreate> MakeGridMesh(const blockgrid::Field &Field, std::size_t Budget,
			std::shared_ptr<CubeSlots> &Slots, std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> &Primitives,
			const std::vector<std::pair<blockgrid::Cell, const blockgrid::Leaf *>> *Leaves = nullptr,
			const blockgrid::Cell *AggregatePage = nullptr,
			const std::vector<blockgrid::VisualFeature> *LogicalFeatures=nullptr) {
			// Keep retained vertex ranges only for sparse fields. Rebuilds of compact solids use the surface path.
			if (!Leaves && !Field.HasAssetBindings() && Field.GetOccupiedCount() >= 64 && Field.GetOccupiedCount() <= Field.GetLeafCount() * blockgrid::LeafVolume / 8)
				Slots = std::make_shared<CubeSlots>();
			auto Vertices = std::make_shared<std::vector<RenderVertex>>();
			auto Indices = std::make_shared<std::vector<std::uint32_t>>();
			RenderBounds Bounds{glm::vec3(std::numeric_limits<float>::max()), glm::vec3(std::numeric_limits<float>::lowest())};
			bool WithinBudget = true;
			std::vector<RenderPrimitiveMaterialState> Ranges;
			std::vector<BlockGridFaceRectangle> Rectangles;
			if (AggregatePage) {
				Slots.reset();
				// Reordering opaque merged ranges around alpha primitives would change
				// blending. Keep the entire original page when any source is uncertain.
				bool Opaque=true;
				if (!Leaves) return std::nullopt;
				auto Max = *AggregatePage;
				constexpr int Side = int(BlockGridVisualPageSize);
				blockgrid::Cell Min{Max.X + Side, Max.Y + Side, Max.Z + Side};
				for (const auto &[Origin,Leaf]:*Leaves) Leaf->ForEachOccupied([&](unsigned X,unsigned Y,unsigned Z,blockgrid::Block Value) {
					const blockgrid::Cell P{Origin.X + int(X), Origin.Y + int(Y), Origin.Z + int(Z)};
					Min = {std::min(Min.X, P.X), std::min(Min.Y, P.Y), std::min(Min.Z, P.Z)};
					Max = {std::max(Max.X, P.X + 1), std::max(Max.Y, P.Y + 1), std::max(Max.Z, P.Z + 1)};
					const auto &Definition=Field.GetDefinition(Value.Definition);
					// Partial/custom surfaces can have authored coplanar overlaps and
					// double-sided ranges. Retain the entire original draw ordering.
					if (Definition.Geometry!=blockgrid::Shape::Cube) Opaque=false;
					if (Definition.Assets && (!Definition.Assets->Resolved || !Definition.Assets->Resolved->FullyOpaque)) Opaque=false;
					if (Definition.Assets && Definition.Assets->Resolved && Definition.Assets->Resolved->VisualMesh) Opaque=false;
				});
				if (!Opaque) return std::nullopt;
				if (!BuildBlockGridFaceRectangles(Field, *AggregatePage, Budget / FaceBytes, Rectangles,
												 blockgrid::Region{Min, Max})) return std::nullopt;
			}
			const auto AddRange = [&](std::size_t First, std::size_t Count, const RenderMaterialState &Material) {
				if (!Count || !WithinBudget) return;
				if (!Ranges.empty() && Ranges.back().Material == Material &&
					Ranges.back().FirstIndex + Ranges.back().IndexCount == First) {
					Ranges.back().IndexCount += static_cast<std::uint32_t>(Count);
					return;
				}
				if (Budget < sizeof(RenderPrimitiveMaterialState)) { WithinBudget = false; return; }
				Budget -= sizeof(RenderPrimitiveMaterialState);
				Ranges.push_back({static_cast<std::uint32_t>(First), static_cast<std::uint32_t>(Count), Material});
			};
			const auto Visit = [&](blockgrid::Cell Cell, blockgrid::Block Value, unsigned Hidden = 0, unsigned Known = 0) {
				if (!WithinBudget) return;
				const glm::ivec3 Position(Cell.X, Cell.Y, Cell.Z);
				const auto &Definition = Field.GetDefinition(Value.Definition);
				const auto Tint = VertexTint(Definition);
				const auto *View = Definition.Assets ? Definition.Assets->Resolved.get() : nullptr;
				const auto FirstIndex = Indices->size();
				if (View && View->VisualMesh) {
					const auto &Mesh = *View->VisualMesh;
					const auto Bytes = Mesh.Vertices->size() * sizeof(RenderVertex) + Mesh.Indices->size() * sizeof(std::uint32_t);
					if (Budget < Bytes || !View->Primitives) { WithinBudget = false; return; }
					Budget -= Bytes;
					const auto FirstVertex = static_cast<std::uint32_t>(Vertices->size());
					const auto &Basis = blockgrid::Basis(Value.Orientation);
					const glm::mat3 Rotation(Vector(Basis[0]), Vector(Basis[1]), Vector(Basis[2]));
					const auto Center = glm::vec3(Position) + glm::vec3(0.5f);
					for (auto Vertex : *Mesh.Vertices) {
						Vertex.Position = Center + Rotation * Vertex.Position;
						Vertex.Normal = Rotation * Vertex.Normal;
						Vertex.Tangent = glm::vec4(Rotation * glm::vec3(Vertex.Tangent),Vertex.Tangent.w);
						for (unsigned C=0; C<3; ++C)
							Vertex.Tint[C] = static_cast<std::uint8_t>((unsigned(Vertex.Tint[C]) * Tint[C] + 127) / 255);
						Bounds.Minimum = glm::min(Bounds.Minimum,Vertex.Position);
						Bounds.Maximum = glm::max(Bounds.Maximum,Vertex.Position);
						Vertices->push_back(Vertex);
					}
					for (const auto Index : *Mesh.Indices) Indices->push_back(FirstVertex + Index);
					for (const auto &Range : *View->Primitives)
						AddRange(FirstIndex + Range.FirstIndex,Range.IndexCount,Range.Material);
					return;
				}
				if (Definition.Geometry != blockgrid::Shape::Cube) {
					for (const auto &Face : blockgrid::GetGeometry(Definition.Geometry, Value.Orientation).Faces) {
						if (Face.Boundary >= 0 && Covered(Field, Cell, static_cast<unsigned>(Face.Boundary))) continue;
						const auto Bytes = Face.Count * sizeof(RenderVertex) + (Face.Count - 2) * 3 * sizeof(std::uint32_t);
						if (Bytes > Budget) { WithinBudget = false; return; }
						Budget -= Bytes;
						const auto First = static_cast<std::uint32_t>(Vertices->size());
						const auto Origin = Vector(Face.Corners[0]);
						const auto Normal = Vector(Face.Normal);
						const auto &Basis=blockgrid::Basis(Value.Orientation);
						const glm::mat3 Rotation(Vector(Basis[0]),Vector(Basis[1]),Vector(Basis[2]));
						const auto LocalFace=MaterialFace(glm::transpose(Rotation)*Normal);
						const auto FaceFirst=Indices->size();
						const auto Tangent = glm::normalize(Vector(Face.Corners[1]) - Origin);
						const auto Bitangent = glm::cross(Normal, Tangent);
						for (unsigned I = 0; I < Face.Count; ++I) {
							const auto Offset = Vector(Face.Corners[I]);
							RenderVertex Vertex;
							Vertex.Position = glm::vec3(Position) + Offset;
							Vertex.Normal = Normal;
							Vertex.Tangent = glm::vec4(Tangent, 1.0f);
							Vertex.TextureCoordinate = {glm::dot(Offset - Origin, Tangent), glm::dot(Offset - Origin, Bitangent)};
							Vertex.Tint = Tint;
							if (Definition.Assets) PrimitiveUV(Vertex,Cell,Value.Orientation,Definition,LocalFace);
							Vertices->push_back(Vertex);
							Bounds.Minimum = glm::min(Bounds.Minimum, Vertex.Position);
							Bounds.Maximum = glm::max(Bounds.Maximum, Vertex.Position);
						}
						Indices->insert(Indices->end(), {First, First + 1, First + 2});
						if (Face.Count == 4) Indices->insert(Indices->end(), {First, First + 2, First + 3});
						if (Field.HasAssetBindings()) AddRange(FaceFirst,Indices->size()-FaceFirst,
							View?View->FaceMaterials[LocalFace].value_or(View->Material.value_or(RenderMaterialState{})):RenderMaterialState{});
					}
					return;
				}
				const auto Start = static_cast<std::uint32_t>(Vertices->size());
				for (unsigned Axis = 0; Axis < 3; ++Axis) {
					glm::ivec3 Normal(0), U(0), V(0);
					U[(Axis + 1) % 3] = 1;
					V[(Axis + 2) % 3] = 1;
					for (int Sign : {-1, 1}) {
						Normal[Axis] = Sign;
						const unsigned Face = 2 * Axis + (Sign < 0);
						if (Hidden & (1u << Face)) continue;
						if (!(Known & (1u << Face)) && Covered(Field, Cell, Face)) continue;
						if (AggregatePage && BlockGridFaceAggregatable(Field,Value,2*Axis+(Sign<0))) continue;
						if (Budget < FaceBytes) { WithinBudget = false; return; }
						Budget -= FaceBytes;
						const auto Origin = Position + (Sign > 0 ? Normal : glm::ivec3(0));
						const auto First = static_cast<std::uint32_t>(Vertices->size());
						unsigned LocalFace = 0;
						if (Definition.Assets) {
							const auto &Basis = blockgrid::Basis(Value.Orientation);
							const glm::mat3 Rotation(Vector(Basis[0]), Vector(Basis[1]), Vector(Basis[2]));
							LocalFace = MaterialFace(glm::transpose(Rotation) * glm::vec3(Normal));
						}
						const auto FaceFirst=Indices->size();
						for (const auto &Offset : {glm::ivec3(0), U, U + V, V}) {
							RenderVertex Vertex;
							Vertex.Position = glm::vec3(Origin + Offset);
							Vertex.Normal = glm::vec3(Normal);
							Vertex.Tangent = glm::vec4(glm::vec3(U), float(Sign));
							Vertex.TextureCoordinate = {float(Offset[(Axis+1)%3]), float(Offset[(Axis+2)%3])};
							Vertex.Tint = Tint;
							if (Definition.Assets) PrimitiveUV(Vertex,Cell,Value.Orientation,Definition,LocalFace);
							Vertices->push_back(Vertex);
							Bounds.Minimum = glm::min(Bounds.Minimum, Vertex.Position);
							Bounds.Maximum = glm::max(Bounds.Maximum, Vertex.Position);
						}
						if (Sign > 0) Indices->insert(Indices->end(), {First, First+1, First+2, First, First+2, First+3});
						else Indices->insert(Indices->end(), {First, First+2, First+1, First, First+3, First+2});
						if (Field.HasAssetBindings()) AddRange(FaceFirst,Indices->size()-FaceFirst,
							BlockGridCubeFaceMaterial(Field,Cell,2*Axis+(Sign<0),View?View->FaceMaterials[LocalFace].value_or(View->Material.value_or(RenderMaterialState{})):RenderMaterialState{}));
					}
				}
				if (Slots && Vertices->size() - Start == CubeVertices)
					Slots->emplace(std::array{Cell.X, Cell.Y, Cell.Z}, Start);
			};
			if(LogicalFeatures){
				Slots.reset();
				for(const auto &Feature:*LogicalFeatures){
					const auto First=Vertices->size();Visit({0,0,0},Feature.Value);
					const auto Scale=Feature.Maximum-Feature.Minimum;
					const auto &D=Field.GetDefinition(Feature.Value.Definition);
					const bool Cube=D.Geometry==blockgrid::Shape::Cube&&(!D.Assets||!D.Assets->Resolved||!D.Assets->Resolved->VisualMesh);
					for(auto I=First;I<Vertices->size();++I){auto &V=(*Vertices)[I];
						const auto Tangent=glm::vec3(V.Tangent);const auto Bitangent=glm::cross(V.Normal,Tangent)*V.Tangent.w;
						if(Cube){V.TextureCoordinate*=glm::vec2(glm::dot(glm::abs(Tangent),Scale),glm::dot(glm::abs(Bitangent),Scale));
						const auto &Basis=blockgrid::Basis(Feature.Value.Orientation);const glm::mat3 Rotation(Vector(Basis[0]),Vector(Basis[1]),Vector(Basis[2]));
						const auto Face=MaterialFace(glm::transpose(Rotation)*V.Normal);const float UVScale=D.Assets?D.Assets->FaceUV[Face].Scale:1.f;
						V.TextureCoordinate+=glm::vec2(glm::dot(Tangent,Feature.Minimum),glm::dot(Bitangent,Feature.Minimum))*UVScale;}
						V.Position=Feature.Minimum+V.Position*Scale;V.Normal=glm::normalize(V.Normal/Scale);
						V.Tangent=glm::vec4(glm::normalize(Tangent*Scale),V.Tangent.w);
					}
					if(!WithinBudget)break;
				}
				Bounds={glm::vec3(std::numeric_limits<float>::max()),glm::vec3(std::numeric_limits<float>::lowest())};
				for(const auto &V:*Vertices){Bounds.Minimum=glm::min(Bounds.Minimum,V.Position);Bounds.Maximum=glm::max(Bounds.Maximum,V.Position);}
			} else if (!AggregatePage || Field.HasAssetBindings()) {
				// Same leaf order as Field::ForEachOccupied. Both fine paths can
				// prove local coverage without looking up six global neighbors per
				// cube. Unresolved leaf edges and custom content use Covered.
				const auto EachLeaf = [&](const auto &Process) {
					if (Leaves) for (const auto &[Origin, Leaf] : *Leaves) Process(Origin, *Leaf);
					else Field.ForEachLeaf(Process);
				};
				// For a page of built-in cubes the exposed-face mask determines
				// the exact output size. Keep one byte per occupied cell, including
				// enclosed cells, in the same immutable leaf and cell order.
				constexpr auto MaxCells = BlockGridVisualPageSize * BlockGridVisualPageSize * BlockGridVisualPageSize;
				std::size_t Cells = 0;
				if (!AggregatePage && !Slots && !Field.GetDefinitionCount()) {
					if (Leaves) for (const auto &[Origin, Leaf] : *Leaves) Cells += Leaf->GetOccupiedCount();
					else Cells = Field.GetOccupiedCount();
				}
				const bool Plan = Cells >= blockgrid::LeafVolume && Cells <= MaxCells;
				std::vector<std::uint8_t> Masks;
				std::size_t FaceCount = 0;
				if (Plan) Masks.reserve(Cells);
				const auto VisitLeaf = [&](blockgrid::Cell Origin, const blockgrid::Leaf &Leaf) {
					static constexpr unsigned Side = blockgrid::LeafSide;
					const auto Index = [](unsigned X, unsigned Y, unsigned Z) { return X + Side * (Y + Side * Z); };
					const bool BuiltIn = !Leaf.HasCustomCells();
					const bool Solid = Leaf.GetOccupiedCount() == blockgrid::LeafVolume;
					// At a leaf edge, an absent neighbor proves air for the
					// entire side. A present neighbor may be partially filled.
					unsigned Missing = 0;
					if (Plan && BuiltIn && Leaf.GetOccupiedCount() >= Side) {
						for (unsigned Face = 0; Face < 6; ++Face)
							if (!Field.HasOccupiedPage(FaceNeighbor(Origin, Face, Side))) Missing |= 1u << Face;
					}
					std::array<bool, blockgrid::LeafVolume> Occupied;
					if (BuiltIn && !Solid) {
						Occupied.fill(false);
						Leaf.ForEachOccupied([&](unsigned X, unsigned Y, unsigned Z, blockgrid::Block) {
							Occupied[Index(X,Y,Z)] = true;
						});
					}
					Leaf.ForEachOccupied([&](unsigned X, unsigned Y, unsigned Z, blockgrid::Block Value) {
						unsigned Known = 0, Hidden = 0;
						if (BuiltIn) {
							const auto Pair = [](unsigned I) { return unsigned(I + 1 < Side) | (unsigned(I != 0) << 1); };
							Known = Pair(X) | (Pair(Y) << 2) | (Pair(Z) << 4);
							if (Solid) Hidden = Known;
							else {
								const auto I = Index(X,Y,Z);
								const auto Neighbors = [&](unsigned Offset, unsigned Stride) {
									if ((Known & (1u << Offset)) && Occupied[I + Stride]) Hidden |= 1u << Offset;
									if ((Known & (2u << Offset)) && Occupied[I - Stride]) Hidden |= 2u << Offset;
								};
								Neighbors(0, 1);
								Neighbors(2, Side);
								Neighbors(4, Side * Side);
							}
						}
						const blockgrid::Cell Position{Origin.X + int(X), Origin.Y + int(Y), Origin.Z + int(Z)};
						if (Plan) {
							for (unsigned Face = 0; Face < 6; ++Face)
								if (!((Known | Missing) & (1u << Face)) && Covered(Field, Position, Face)) Hidden |= 1u << Face;
							Masks.push_back(static_cast<std::uint8_t>(Hidden));
							FaceCount += 6 - std::popcount(Hidden);
						} else if (Hidden != 63) Visit(Position, Value, Hidden, Known);
					});
				};
				EachLeaf(VisitLeaf);
				if (Plan) {
					if (!FaceCount || FaceCount > Budget / FaceBytes) return std::nullopt;
					Vertices->reserve(4 * FaceCount);
					Indices->reserve(6 * FaceCount);
					std::size_t Index = 0;
					EachLeaf([&](blockgrid::Cell Origin, const blockgrid::Leaf &Leaf) {
						Leaf.ForEachOccupied([&](unsigned X, unsigned Y, unsigned Z, blockgrid::Block Value) {
							const auto Hidden = Masks[Index++];
							if (Hidden != 63) Visit({Origin.X + int(X), Origin.Y + int(Y), Origin.Z + int(Z)}, Value, Hidden, 63);
						});
					});
				}
			}
			for (const auto &Rectangle:Rectangles) {
				if (Budget<FaceBytes) { WithinBudget=false; break; }
				Budget-=FaceBytes;
				const auto Cell=Rectangle.Anchor;
				const auto Value=Rectangle.Value;
				const auto &Definition=Field.GetDefinition(Value.Definition);
				const auto *View=Definition.Assets?Definition.Assets->Resolved.get():nullptr;
				const auto Axis=Rectangle.Face/2;
				const int Sign=(Rectangle.Face&1)?-1:1;
				glm::ivec3 Normal(0),U(0),V(0);
				Normal[Axis]=Sign; U[(Axis+1)%3]=static_cast<int>(Rectangle.Width); V[(Axis+2)%3]=static_cast<int>(Rectangle.Height);
				const auto Origin=glm::ivec3(Cell.X,Cell.Y,Cell.Z)+(Sign>0?Normal:glm::ivec3(0));
				const auto First=static_cast<std::uint32_t>(Vertices->size());
				const auto FaceFirst=Indices->size();
				const auto &Basis=blockgrid::Basis(Value.Orientation);
				const glm::mat3 Rotation(Vector(Basis[0]),Vector(Basis[1]),Vector(Basis[2]));
				const auto LocalFace=MaterialFace(glm::transpose(Rotation)*glm::vec3(Normal));
				for (const auto &Offset:{glm::ivec3(0),U,U+V,V}) {
					RenderVertex Vertex;
					Vertex.Position=glm::vec3(Origin+Offset); Vertex.Normal=glm::vec3(Normal);
					glm::vec3 Tangent(0); Tangent[(Axis+1)%3]=1;
					Vertex.Tangent=glm::vec4(Tangent,float(Sign));
					Vertex.TextureCoordinate={float(Offset[(Axis+1)%3]),float(Offset[(Axis+2)%3])};
					Vertex.Tint=VertexTint(Definition);
					if (Definition.Assets) PrimitiveUV(Vertex,Cell,Value.Orientation,Definition,LocalFace);
					Vertices->push_back(Vertex);
					Bounds.Minimum=glm::min(Bounds.Minimum,Vertex.Position); Bounds.Maximum=glm::max(Bounds.Maximum,Vertex.Position);
				}
				if (Sign>0) Indices->insert(Indices->end(),{First,First+1,First+2,First,First+2,First+3});
				else Indices->insert(Indices->end(),{First,First+2,First+1,First,First+3,First+2});
				if (Field.HasAssetBindings()) AddRange(FaceFirst,6,
					View?View->FaceMaterials[LocalFace].value_or(View->Material.value_or(RenderMaterialState{})):RenderMaterialState{});
			}
			if (Slots && Slots->size() < Field.GetOccupiedCount() / 2) Slots.reset();
			if (!WithinBudget || Indices->empty()) return std::nullopt;
			if (!Ranges.empty())
				Primitives = std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(std::move(Ranges));
			static std::atomic<std::uint64_t> NextMesh{1};
			const RenderMeshIdentity Identity{NextMesh.fetch_add(1, std::memory_order_relaxed), 1, RenderMeshDomain::BlockGrid};
			return RenderMeshCreate{Identity, 1, 1, std::move(Vertices), std::move(Indices), Bounds};
		}

		bool HasFaceNeighbor(const blockgrid::Field &Field, blockgrid::Cell Cell) {
			for (unsigned Axis = 0; Axis < 3; ++Axis) {
				for (int Sign : {-1, 1}) {
					glm::ivec3 Position(Cell.X, Cell.Y, Cell.Z);
					Position[Axis] += Sign;
					const blockgrid::Cell Adjacent{Position.x, Position.y, Position.z};
					if (blockgrid::ValidCell(Adjacent) && Field.Get(Adjacent).Definition != blockgrid::Air) return true;
				}
			}
			return false;
		}
		bool Overlaps(const blockgrid::VisualFeature &A,const blockgrid_visual::Box &B){
			return glm::all(glm::lessThan(A.Minimum,B.Maximum))&&glm::all(glm::greaterThan(A.Maximum,B.Minimum));
		}
		void SubtractBox(const blockgrid::VisualFeature &Source,const blockgrid_visual::Box &Box,std::vector<blockgrid::VisualFeature> &Out){
			if(!Overlaps(Source,Box)){Out.push_back(Source);return;}
			auto Rest=Source;
			for(unsigned Axis=0;Axis<3;++Axis){
				if(Rest.Minimum[Axis]<Box.Minimum[Axis]){auto Piece=Rest;Piece.Maximum[Axis]=Box.Minimum[Axis];Out.push_back(Piece);Rest.Minimum[Axis]=Box.Minimum[Axis];}
				if(Rest.Maximum[Axis]>Box.Maximum[Axis]){auto Piece=Rest;Piece.Minimum[Axis]=Box.Maximum[Axis];Out.push_back(Piece);Rest.Maximum[Axis]=Box.Maximum[Axis];}
			}
		}
		bool CoveredCube(const blockgrid::Field &Field,blockgrid::Block Value){
			if(Value.Definition==blockgrid::Air)return true;
			const auto &D=Field.GetDefinition(Value.Definition);if(D.Geometry!=blockgrid::Shape::Cube)return false;
			return !D.Assets||(D.Assets->Resolved&&!D.Assets->Resolved->VisualMesh&&
				(D.Assets->Resolved->FullyOpaque||std::ranges::all_of(D.Assets->Resolved->FullPixelCoverage,[](bool V){return V;})));
		}
		bool CubePrimitive(const blockgrid::Field &Field,blockgrid::Block Value){
			const auto &D=Field.GetDefinition(Value.Definition);return D.Geometry==blockgrid::Shape::Cube&&(!D.Assets||!D.Assets->Resolved||!D.Assets->Resolved->VisualMesh);
		}
		std::optional<std::vector<blockgrid::VisualFeature>> LogicalParts(const blockgrid::Field &Definitions,
			const blockgrid::VisualSourceTile &Tile,const std::vector<blockgrid::Region> &Residents,std::size_t MaximumParts){
			std::vector<blockgrid::VisualFeature> Parts;
			const auto TileMin=glm::vec3(Tile.Key.Minimum(1)),TileMax=TileMin+glm::vec3(Tile.Key.Span());
			if(Tile.Recipe)Parts=*Tile.Recipe;
			else for(const auto &Batch:Tile.Batches)for(const auto &Feature:Batch->Features){
				const blockgrid_visual::Box B{Feature.Minimum,Feature.Maximum};
				if(CoveredCube(Definitions,Feature.Value)){
					std::vector<blockgrid::VisualFeature> Next;
					for(const auto &Prior:Parts){
						auto P=Prior;if(Overlaps(P,B)&&!CubePrimitive(Definitions,P.Value)&&!P.Clipped){P.Clipped=true;P.GeometryMinimum=P.Minimum;P.GeometryMaximum=P.Maximum;}
						SubtractBox(P,B,Next);if(Next.size()>MaximumParts)return {};
					}Parts=std::move(Next);
				}
				if(Feature.Value.Definition!=blockgrid::Air){Parts.push_back(Feature);if(Parts.size()>MaximumParts)return {};}
			}
			for(const auto &Region:Residents){
				const blockgrid_visual::Box B{{Region.Min.X,Region.Min.Y,Region.Min.Z},{Region.MaxExclusive.X,Region.MaxExclusive.Y,Region.MaxExclusive.Z}};
				if(glm::any(glm::greaterThanEqual(B.Minimum,TileMax))||glm::any(glm::lessThanEqual(B.Maximum,TileMin)))continue;
				std::vector<blockgrid::VisualFeature> Next;
				for(auto Part:Parts){
					if(Overlaps(Part,B)&&!CubePrimitive(Definitions,Part.Value)&&!Part.Clipped){Part.Clipped=true;Part.GeometryMinimum=Part.Minimum;Part.GeometryMaximum=Part.Maximum;}
					SubtractBox(Part,B,Next);if(Next.size()>MaximumParts)return {};
				}Parts=std::move(Next);
			}
			// Cube features clip as exact solid pieces, including clear-created
			// jambs. Noncube/custom triangles keep their original transform.
			for(auto &Part:Parts){
				if(!CubePrimitive(Definitions,Part.Value)&&!Part.Clipped&&(glm::any(glm::lessThan(Part.Minimum,TileMin))||glm::any(glm::greaterThan(Part.Maximum,TileMax)))){Part.Clipped=true;Part.GeometryMinimum=Part.Minimum;Part.GeometryMaximum=Part.Maximum;}
				Part.Minimum=glm::max(Part.Minimum,TileMin);Part.Maximum=glm::min(Part.Maximum,TileMax);
			}
			std::erase_if(Parts,[](const auto &P){return glm::any(glm::greaterThanEqual(P.Minimum,P.Maximum));});
			return Parts;
		}
	}

	bool RenderPublisher::HasLogicalCapacityDenial(std::span<const RenderExtractionDiagnostic> Denials,ObjectId Owner){
		return std::ranges::any_of(Denials,[&](const auto&D){return D.Issue==RenderExtractionIssue::PublicationOverflow&&(!D.Object.IsValid()||D.Object==Owner);});
	}
	bool RenderPublisher::PrepareLogicalBlockGrids(const WorldRoot &World,const GridMeshes &Grids,RenderPublication &Result,std::size_t Budget,
		LogicalTiles &Next,LogicalDescriptors &Descriptors,LogicalReuseState &Reuse)const {
		if(!World.HasLogicalVisualSourceParticipants&&PublishedLogicalTiles.empty())return false;
		terrain::trace::Scope PreparationTrace("LogicalSceneryPrepare");
		const auto InitialBudget=Budget,DiagnosticStart=Result.Diagnostics.size();
		const auto Policy=World.GetVisualPolicy();
		std::size_t ExistingLodBytes{},PreparedLodBytes{};
		for(const auto &[Id,Grid]:Grids)if(Grid.Pages&&Grid.LodWorld==World.GetObjectId()&&Grid.LodWorldActivation==World.GetSpatialActivation())for(const auto &[Key,Page]:*Grid.Pages)if(Page.LodResource){
			const auto Bytes=UploadBytes(*Page.LodResource)+MeshRecordBytes+sizeof(RenderGeometryVariant)+(Page.LodPrimitives?Page.LodPrimitives->size()*sizeof(RenderPrimitiveMaterialState):0);
			ExistingLodBytes+=Bytes;const auto Prior=PublishedGrids.find(Id);bool Existing=false;
			if(Prior!=PublishedGrids.end()&&Prior->second.Pages)if(const auto P=Prior->second.Pages->find(Key);P!=Prior->second.Pages->end())Existing=P->second.LodResource&&P->second.LodResource->Mesh==Page.LodResource->Mesh;
			if(!Existing)PreparedLodBytes+=Bytes;
		}
		const auto ResidentBudget=Policy&&Policy->Enabled?Policy->GetBlockGridResidentGeometryBudget():0;
		const auto PreparedBudget=Policy&&Policy->Enabled?Policy->GetBlockGridPreparedGeometryBudget():0;
		const auto RetainedBudget=ResidentBudget-std::min(ResidentBudget,ExistingLodBytes);
		auto PreparationBudget=PreparedBudget-std::min(PreparedBudget,PreparedLodBytes);
		auto &Dependencies=Reuse.Dependencies;Dependencies.World=World.GetObjectId();Dependencies.Activation=World.GetSpatialActivation();Dependencies.PolicyRevision=World.GetVisualPolicyRevision();
		if(Policy)Dependencies.Policy=*Policy;Dependencies.RetainedBudget=RetainedBudget;Dependencies.PreparationBudget=PreparationBudget;
		const auto Ownership=[&](LogicalDependencies::Source &Source,const BlockGrid *Grid,const LogicalTiles &Tiles){
			Source.Ownership.fill(0);Source.Revisions[2]=Source.Revisions[3]=0;
			for(const auto &[Key,T]:Tiles)if(std::get<0>(Key)==Source.Object){const auto Index=Source.Revisions[2]++;
				if(Index<256&&Grid&&Grid->OwnsVisualSourceTile({std::get<1>(Key),std::get<2>(Key),std::get<3>(Key),std::get<4>(Key)},T.SourceIdentity))Source.Ownership[Index/64]|=std::uint64_t(1)<<(Index%64);
			}
		};
		World.ForEachBlockGrid([&](const BlockGrid &Grid){
			if(!Grid.HasVisualSource())return;const auto Info=Grid.InspectVisualSource();LogicalDependencies::Source Source;Source.Object=Grid.GetObjectId();
			Source.Eligible=Policy&&Policy->Enabled&&Policy->BlockGridLod&&Grid.GetVisible()&&Grid.EnsureAssetBindings();
			Source.Revisions={Info.Lifetime,Info.Revision,0,0,Grid.GetDomainMembershipRevision(),Grid.GetConfigurationRevision(),Grid.GetAssetPublicationRevision(),Grid.GetVisualDefinitions().GetPublicRevision()};
			Ownership(Source,&Grid,PublishedLogicalTiles);
			if(Source.Eligible){for(const auto &Tile:Grid.CaptureVisualSource())Source.Tiles.emplace_back(Tile->Key.X,Tile->Key.Y,Tile->Key.Z,Tile->Key.Level,Tile->Identity);
				for(const auto &Key:Grid.CaptureVisualSourceDemand())Source.Demand.emplace_back(Key.X,Key.Y,Key.Z,Key.Level);
				for(const auto &R:Grid.CaptureVisualResidents())Source.Residents.push_back({R.Min.X,R.Min.Y,R.Min.Z,R.MaxExclusive.X,R.MaxExclusive.Y,R.MaxExclusive.Z});}
			// Camera-priority order can change within an unchanged complete set.
			// It is scheduling metadata, not a display dependency.
			std::ranges::sort(Source.Tiles);std::ranges::sort(Source.Residents);
			Dependencies.Sources.push_back(std::move(Source));
		});
		std::ranges::sort(Dependencies.Sources,{},&LogicalDependencies::Source::Object);
		// Compare bounded source/tile metadata, never the instance closure. Commit
		// this dependency state only with the publication that owns its maps.
		const bool RetryForPublication=PublishedLogicalReuse&&PublishedLogicalReuse->RequiredPublicationBudget&&Budget>=PublishedLogicalReuse->RequiredPublicationBudget;
		if(!Result.FullResync&&PublishedLogicalReuse&&std::ranges::all_of(Dependencies.Sources,[](const auto &S){return S.Revisions[2]<=256;})&&(PublishedLogicalReuse->Complete||(!PublishedLogicalReuse->RetryWithoutChange&&!RetryForPublication))&&PublishedLogicalReuse->Dependencies==Dependencies){
			Result.LogicalBlockGridCoverage=PublishedLogicalReuse->Coverage;
			for(std::size_t I=0;I<PublishedLogicalReuse->DenialCount;++I)Result.Diagnostics.push_back(PublishedLogicalReuse->Denials[I]);
			if(!Result.BlockGridDraws)return false;
			if(PublishedLogicalReuse->BindingBytes<=Budget){
				const auto First=std::partition_point(LastBlockGridDraws->begin(),LastBlockGridDraws->end(),[](const auto &D){return !D.LogicalInstance;});
				if(First!=LastBlockGridDraws->end()){
					auto Draws=std::make_shared<RenderTerrainDraws>(*Result.BlockGridDraws);
					Draws->insert(Draws->end(),First,LastBlockGridDraws->end());Result.BlockGridDraws=std::move(Draws);
				}
				return false;
			}
		}
		// Fixed diagnostic/string allowance keeps a denied cohort observable
		// without unbounded retained diagnostics or a new authority/service.
		std::size_t DependencyBytes=sizeof(LogicalReuseState)+8*256+Dependencies.Sources.capacity()*sizeof(LogicalDependencies::Source);
		for(const auto &Source:Dependencies.Sources)DependencyBytes+=Source.Tiles.capacity()*sizeof(Source.Tiles.front())+Source.Demand.capacity()*sizeof(Source.Demand.front())+Source.Residents.capacity()*sizeof(Source.Residents.front());
		std::size_t RetainedBytes=DependencyBytes,Preparations{},Instances{},DescriptorPreparations{};
		std::set<RenderMeshIdentity> UsedMeshes;
		std::set<LogicalDescriptorKey> UsedEmptyProofs;
		// Main-only proof keys (bounded by the same four256-tile owners) for
		// retaining an unchanged published closure under temporary backpressure.
		std::set<LogicalTileIdentity> ValidPriorTiles;
		bool UnsupportedDescriptor{};
		Descriptors=PublishedLogicalDescriptors;
		const auto CurrentDescriptor=[&](const auto&Entry){
			const auto Owner=std::ranges::find(Dependencies.Sources,std::get<0>(Entry.first),&LogicalDependencies::Source::Object);
			return Owner!=Dependencies.Sources.end()&&Owner->Eligible&&std::get<1>(Entry.first)==Owner->Revisions[7]&&std::get<2>(Entry.first)==Owner->Revisions[1]&&
				Entry.second.OwnerStamp==std::array<std::uint64_t,5>{Owner->Revisions[0],Dependencies.Activation,Owner->Revisions[4],Owner->Revisions[5],Owner->Revisions[6]};
		};
		std::erase_if(Descriptors,[&](const auto&Entry){return !CurrentDescriptor(Entry);});
		const auto DescriptorFor=[&](const BlockGrid &Grid,const blockgrid::VisualFeature &Part,const blockgrid::VisualSourceInfo &SourceInfo)->std::optional<LogicalDescriptorKey>{
			const auto &Definitions=Grid.GetVisualDefinitions();const auto &D=Definitions.GetDefinition(Part.Value.Definition);
			if(Part.Clipped&&(D.Geometry==blockgrid::Shape::Mesh||(D.Assets&&D.Assets->Resolved&&D.Assets->Resolved->VisualMesh))){UnsupportedDescriptor=true;return {};}
			const bool Cube=D.Geometry==blockgrid::Shape::Cube&&(!D.Assets||!D.Assets->Resolved->VisualMesh);
			const auto Size=Cube?Part.Maximum-Part.Minimum:glm::vec3(1);
			bool Periodic=true;float Period=1;
			if(D.Assets){for(const auto &UV:D.Assets->FaceUV)Periodic&=std::trunc(UV.Scale)==UV.Scale;
				const auto Inspect=[&](const RenderMaterialState &M){
					const std::array<bool,5> Active{bool(M.BaseColorTexture),bool(M.NormalTexture),bool(M.MetallicRoughnessTexture),bool(M.EmissiveTexture),bool(M.OcclusionTexture)};
					for(unsigned I=0;I<Active.size();++I)if(Active[I])for(auto Wrap:{M.TextureSamplers[I].WrapU,M.TextureSamplers[I].WrapV}){
						if(Wrap==RenderTextureWrap::ClampToEdge)Periodic=false;
						else if(Wrap==RenderTextureWrap::MirroredRepeat)Period=2;
					}
				};const auto &V=*D.Assets->Resolved;if(V.Material)Inspect(*V.Material);for(const auto &M:V.FaceMaterials)if(M)Inspect(*M);
			}
			const auto Phase=Cube?(Periodic?glm::fract(Part.Minimum/Period)*Period:Part.Minimum):glm::vec3(0);
			std::array<std::uint32_t,14> Bits{Part.Value.Definition,Part.Value.Orientation};
			for(unsigned I=0;I<3;++I){Bits[I+2]=std::bit_cast<std::uint32_t>(Size[I]);Bits[I+5]=std::bit_cast<std::uint32_t>(Phase[I]);}
			blockgrid_visual::Box Clip{glm::vec3(0),glm::vec3(1)};
			if(Part.Clipped){const auto Span=Part.GeometryMaximum-Part.GeometryMinimum;Clip={(Part.Minimum-Part.GeometryMinimum)/Span,(Part.Maximum-Part.GeometryMinimum)/Span};}
			for(unsigned I=0;I<3;++I){Bits[I+8]=std::bit_cast<std::uint32_t>(Clip.Minimum[I]);Bits[I+11]=std::bit_cast<std::uint32_t>(Clip.Maximum[I]);}
			// Main owns this entire synchronous preparation. The per-grid source
			// snapshot remains current through its part loop; querying it here
			// would rescan the complete source/coverage graph for every instance,
			// including hits in the immutable descriptor cache.
			LogicalDescriptorKey Key{Grid.GetObjectId(),Definitions.GetPublicRevision(),SourceInfo.Revision,Bits};
			if(Descriptors.contains(Key))return Key;
			if(DescriptorPreparations>=32)return {};
			++DescriptorPreparations; // every expensive attempt, including an empty section
			const std::array<std::uint64_t,5> OwnerStamp{SourceInfo.Lifetime,Dependencies.Activation,Grid.GetDomainMembershipRevision(),Grid.GetConfigurationRevision(),Grid.GetAssetPublicationRevision()};
			std::shared_ptr<CubeSlots> Slots;std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> Ranges;
			const std::vector<blockgrid::VisualFeature> Feature{{Phase,Phase+Size,Part.Value}};
			auto Mesh=MakeGridMesh(Definitions,std::min(RetainedBudget,PreparationBudget),Slots,Ranges,nullptr,nullptr,&Feature);
			if(!Mesh)return {};
			if(Part.Clipped){const auto Clipped=ClipNativeDescriptor(*Mesh,Ranges,D,Part.Value.Orientation,Clip,std::min(RetainedBudget,PreparationBudget));
				if(!Clipped)return {};if(!*Clipped){
					const auto Bytes=sizeof(LogicalDescriptorKey)+sizeof(PublishedLogicalDescriptor)+3*sizeof(void*);
					if(Bytes>PreparationBudget)return {};PreparationBudget-=Bytes;
					Descriptors.emplace(Key,PublishedLogicalDescriptor{.Bytes=Bytes,.Empty=true,.OwnerStamp=OwnerStamp});return Key;
				}}
			auto Vertices=std::make_shared<std::vector<RenderVertex>>(*Mesh->Vertices);
			for(auto &V:*Vertices){V.Position=(V.Position-Phase)/Size;V.Normal=glm::normalize(V.Normal*Size);V.Tangent=glm::vec4(glm::normalize(glm::vec3(V.Tangent)/Size),V.Tangent.w);}
			Mesh->Bounds={glm::vec3(std::numeric_limits<float>::max()),glm::vec3(std::numeric_limits<float>::lowest())};
			for(const auto &V:*Vertices){Mesh->Bounds.Minimum=glm::min(Mesh->Bounds.Minimum,V.Position);Mesh->Bounds.Maximum=glm::max(Mesh->Bounds.Maximum,V.Position);}Mesh->Vertices=std::move(Vertices);
			if(Ranges&&!Ranges->empty()&&std::ranges::all_of(*Ranges,[&](const auto &R){return R.Material==Ranges->front().Material;}))
				Ranges=std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(std::vector<RenderPrimitiveMaterialState>{{0,static_cast<std::uint32_t>(Mesh->GetIndexCount()),Ranges->front().Material}});
			const auto Bytes=Mesh->Vertices->capacity()*sizeof(RenderVertex)+Mesh->Indices->capacity()*sizeof(std::uint32_t)+MeshRecordBytes+
				sizeof(LogicalDescriptorKey)+sizeof(PublishedLogicalDescriptor)+3*sizeof(void*)+(Ranges?Ranges->capacity()*sizeof(RenderPrimitiveMaterialState):0);
			if(Bytes>PreparationBudget)return {};PreparationBudget-=Bytes;
			if(Bytes>Budget){Reuse.RequiredPublicationBudget=std::max(Reuse.RequiredPublicationBudget,InitialBudget-Budget+Bytes);return {};}Budget-=Bytes;
			Descriptors.emplace(Key,PublishedLogicalDescriptor{*Mesh,Ranges,Bytes,false,OwnerStamp});return Key;
		};
		World.ForEachBlockGrid([&](const BlockGrid &Grid){
			if(!RetainedBudget||!Policy||!Policy->Enabled||!Policy->BlockGridLod||!Grid.HasVisualSource()||!Grid.GetVisible()||!Grid.EnsureAssetBindings())return;
			const auto Tiles=Grid.CaptureVisualSource();if(Tiles.empty())return;
			const auto SourceInfo=Grid.InspectVisualSource();
			const auto Residents=Grid.CaptureVisualResidents();
			const auto ClipsFor=[&](VisualTileKey K){
				std::vector<std::array<std::int32_t,6>> Clips;const auto Min=K.Minimum(1),Max=Min+glm::dvec3(K.Span());
				for(const auto &R:Residents)if(R.Min.X<Max.x&&R.MaxExclusive.X>Min.x&&R.Min.Y<Max.y&&R.MaxExclusive.Y>Min.y&&R.Min.Z<Max.z&&R.MaxExclusive.Z>Min.z)
					Clips.push_back({R.Min.X,R.Min.Y,R.Min.Z,R.MaxExclusive.X,R.MaxExclusive.Y,R.MaxExclusive.Z});
				return Clips;
			};
			for(const auto &[Key,Prior]:PublishedLogicalTiles)if(std::get<0>(Key)==Grid.GetObjectId()&&Prior.SourceLifetime==SourceInfo.Lifetime&&
				Prior.SourceRevision==SourceInfo.Revision&&Grid.OwnsVisualSourceTile({std::get<1>(Key),std::get<2>(Key),std::get<3>(Key),std::get<4>(Key)},Prior.SourceIdentity)&&Prior.Clips==ClipsFor({std::get<1>(Key),std::get<2>(Key),std::get<3>(Key),std::get<4>(Key)})){
				Next.emplace(Key,Prior);ValidPriorTiles.insert(Key);RetainedBytes+=Prior.Bytes;Instances+=Prior.GetInstances().size();
			}
			const auto Pose=Grid.GetCFrame();auto Base=glm::mat4(Pose.Rotation*static_cast<float>(Grid.GetCellSize()));Base[3]=glm::vec4(Pose.Position,1);
			for(const auto &Tile:Tiles){
				const auto &K=Tile->Key;const LogicalTileIdentity Key{Grid.GetObjectId(),K.X,K.Y,K.Z,K.Level};
				const auto Clips=ClipsFor(K);
				const auto Old=PublishedLogicalTiles.find(Key);
				if(Old!=PublishedLogicalTiles.end()&&Old->second.Prepared&&Old->second.SourceIdentity==Tile->Identity&&Old->second.Clips==Clips){
					if(Old->second.Bytes>RetainedBudget-std::min(RetainedBytes,RetainedBudget))continue;
					continue;
				}
				// Optional geometry never blocks exact near publication. At most one
				// new immutable tile recipe is constructed per publication opportunity.
				if(Preparations++>=1)continue;
				const auto Parts=LogicalParts(Grid.GetVisualDefinitions(),*Tile,Residents,MaximumRenderLogicalBlockGridTileParts);
				if(!Parts){Result.Diagnostics.push_back({RenderExtractionIssue::PublicationOverflow,Grid.GetObjectId(),"[BlockGrid:VisualSource] Logical Boolean piece capacity unavailable; tile remains incomplete"});continue;}
				PublishedLogicalTile Candidate;Candidate.SourceIdentity=Tile->Identity;Candidate.SourceLifetime=SourceInfo.Lifetime;Candidate.SourceRevision=SourceInfo.Revision;Candidate.Clips=Clips;
				RenderTerrainDraws PreparedInstances;
				// Primitive cube parts are known nonempty. Avoid geometric vector
				// growth charging up to twice their actual fixed-budget residency.
				if(Parts->size()<=RetainedBudget/sizeof(RenderObjectCreate)&&std::ranges::all_of(*Parts,[&](const auto &P){return CubePrimitive(Grid.GetVisualDefinitions(),P.Value);}))PreparedInstances.reserve(Parts->size());
				const auto Prior=Next.find(Key);const auto PriorInstances=Prior==Next.end()?0:Prior->second.GetInstances().size();
				bool Accepted=true;
				for(const auto &Part:*Parts){
					if(Instances-PriorInstances+PreparedInstances.size()>=MaximumRenderLogicalBlockGridInstances){Result.Diagnostics.push_back({RenderExtractionIssue::PublicationOverflow,Grid.GetObjectId(),"[BlockGrid:VisualSource] Logical instance capacity exceeded; tile remains incomplete"});Accepted=false;break;}
					UnsupportedDescriptor=false;const auto Descriptor=DescriptorFor(Grid,Part,SourceInfo);if(!Descriptor){Result.Diagnostics.push_back({UnsupportedDescriptor?RenderExtractionIssue::UnsupportedGeometry:RenderExtractionIssue::PublicationOverflow,Grid.GetObjectId(),UnsupportedDescriptor?"[BlockGrid:VisualSource] Imported mesh Boolean caps are unsupported; tile remains incomplete":"[BlockGrid:VisualSource] Logical descriptor preparation allowance unavailable; tile remains incomplete"});Accepted=false;break;}
					if(Descriptors.at(*Descriptor).Empty){Candidate.EmptyDescriptorProofs.insert(*Descriptor);continue;}
					Candidate.DescriptorMeshes.insert(Descriptors.at(*Descriptor).Resource.Mesh);
					static std::atomic_uint64_t NextInstance{1};auto Identity=NextInstance.load();
					while(Identity!=std::numeric_limits<std::uint64_t>::max()&&!NextInstance.compare_exchange_weak(Identity,Identity+1)){}
					if(Identity==std::numeric_limits<std::uint64_t>::max()){Accepted=false;break;}
					const auto &D=Descriptors.at(*Descriptor);RenderItem Item;Item.Object=Grid.GetObjectId();
					const auto Minimum=Part.Clipped?Part.GeometryMinimum:Part.Minimum,Maximum=Part.Clipped?Part.GeometryMaximum:Part.Maximum;
					Item.ModelMatrix=glm::scale(glm::translate(Base,Minimum),Maximum-Minimum);Item.InverseModelMatrix=glm::inverse(Item.ModelMatrix);
					PreparedInstances.push_back({Item,D.Resource.Mesh,{},true,D.Primitives,{},Identity});
				}
				// Incomplete candidates retain descriptor progress, not discarded
				// instance-vector high-water capacity that could prevent finishing.
				if(Accepted&&!PreparedInstances.empty())Candidate.Instances=std::make_shared<const RenderTerrainDraws>(std::move(PreparedInstances));
				else RenderTerrainDraws{}.swap(PreparedInstances);
				Candidate.Prepared=Accepted;
				if(Prior!=Next.end()&&Prior->second.Selected&&Prior->second.Prepared){
					if(Accepted)Candidate.Selected=true;
					else{
						// Keep the still-owned GPU representation and bounded new
						// descriptor/proof progress until its replacement is ready.
						auto Meshes=std::move(Candidate.DescriptorMeshes);auto Proofs=std::move(Candidate.EmptyDescriptorProofs);
						Candidate=Prior->second;Candidate.DescriptorMeshes.insert(Meshes.begin(),Meshes.end());Candidate.EmptyDescriptorProofs.insert(Proofs.begin(),Proofs.end());
					}
				}
			Candidate.Bytes=sizeof(PublishedLogicalTile)+sizeof(LogicalTileIdentity)+3*sizeof(void*)+(Candidate.Instances?sizeof(RenderTerrainDraws)+2*sizeof(void*)+Candidate.Instances->capacity()*sizeof(RenderObjectCreate):0)+Candidate.Clips.capacity()*sizeof(Candidate.Clips.front())+Candidate.DescriptorMeshes.size()*(sizeof(RenderMeshIdentity)+3*sizeof(void*))+Candidate.EmptyDescriptorProofs.size()*(sizeof(LogicalDescriptorKey)+3*sizeof(void*));
				const auto PriorBytes=Prior==Next.end()?0:Prior->second.Bytes;
				if(Candidate.Bytes>RetainedBudget-std::min(RetainedBytes-PriorBytes,RetainedBudget)){Result.Diagnostics.push_back({RenderExtractionIssue::PublicationOverflow,Grid.GetObjectId(),"[BlockGrid:VisualSource] Logical tile retained capacity exceeded; tile remains incomplete"});continue;}
				if(const auto Prior=Next.find(Key);Prior!=Next.end()){RetainedBytes-=Prior->second.Bytes;Instances-=Prior->second.GetInstances().size();Next.erase(Prior);}
				RetainedBytes+=Candidate.Bytes;Instances+=Candidate.GetInstances().size();Next.emplace(Key,std::move(Candidate));
			}
			bool Complete=true;std::set<LogicalTileIdentity> Desired;
			for(const auto &Tile:Tiles){const auto &K=Tile->Key;const LogicalTileIdentity Key{Grid.GetObjectId(),K.X,K.Y,K.Z,K.Level};Desired.insert(Key);const auto Found=Next.find(Key);Complete&=Found!=Next.end()&&Found->second.Prepared&&Found->second.SourceIdentity==Tile->Identity;}
			if(Complete){
				for(auto It=Next.begin();It!=Next.end();)if(std::get<0>(It->first)==Grid.GetObjectId()){
					if(!Desired.contains(It->first)){RetainedBytes-=It->second.Bytes;Instances-=It->second.GetInstances().size();It=Next.erase(It);}else{It->second.Selected=true;++It;}
				}else ++It;
			}
		});
		for(const auto &[Key,T]:Next){
			// Every instance is created from one of this immutable tile's
			// descriptor entries; the set also retains bounded partial progress.
			UsedMeshes.insert(T.DescriptorMeshes.begin(),T.DescriptorMeshes.end());
			UsedEmptyProofs.insert(T.EmptyDescriptorProofs.begin(),T.EmptyDescriptorProofs.end());
		}
		// Source descriptors and instance closures share the same retained half.
		for(auto It=Descriptors.begin();It!=Descriptors.end();)if(It->second.Empty?!UsedEmptyProofs.contains(It->first):!UsedMeshes.contains(It->second.Resource.Mesh))It=Descriptors.erase(It);else{RetainedBytes+=It->second.Bytes;++It;}
		if(RetainedBytes>RetainedBudget){
			// Restore still-owned published representations and bounded prior
			// progress. A failed same-key replacement must not erase its valid
			// fallback or cycle an unselected preparation cohort under capacity.
			Next.clear();for(const auto &[Key,T]:PublishedLogicalTiles)if(ValidPriorTiles.contains(Key))Next.emplace(Key,T);
			UsedMeshes.clear();UsedEmptyProofs.clear();RetainedBytes=DependencyBytes;for(const auto &[Key,T]:Next){RetainedBytes+=T.Bytes;UsedMeshes.insert(T.DescriptorMeshes.begin(),T.DescriptorMeshes.end());UsedEmptyProofs.insert(T.EmptyDescriptorProofs.begin(),T.EmptyDescriptorProofs.end());}
			Descriptors=PublishedLogicalDescriptors;for(auto It=Descriptors.begin();It!=Descriptors.end();)if(!CurrentDescriptor(*It)||(It->second.Empty?!UsedEmptyProofs.contains(It->first):!UsedMeshes.contains(It->second.Resource.Mesh)))It=Descriptors.erase(It);else{RetainedBytes+=It->second.Bytes;++It;}
			if(RetainedBytes>RetainedBudget){Next.clear();Descriptors.clear();}
			Result.Diagnostics.push_back({RenderExtractionIssue::PublicationOverflow,{},"[BlockGrid:VisualSource] Logical retained geometry capacity exceeded; replacement was not admitted"});
		}
		const auto Complete=[&](){
			for(const auto &Source:Dependencies.Sources)if(Source.Eligible)for(const auto &[X,Y,Z,Level,Identity]:Source.Tiles){const auto Found=Next.find({Source.Object,X,Y,Z,Level});
				if(Found==Next.end()||!Found->second.Prepared||!Found->second.Selected||Found->second.SourceIdentity!=Identity)return false;}
			return true;
		};
		const auto FinishReuse=[&](){
			terrain::trace::Event("LogicalSceneryResourceEnvelope",0,ResidentBudget,ExistingLodBytes,PreparedLodBytes,PreparationBudget,RetainedBytes);
			// Commit the witness against Next, the map this publication owns.
			// Optional source admissions and unused historical tier expiry are
			// not visual changes; an actually retained fallback expiry is.
			for(auto &Source:Dependencies.Sources){const auto Grid=std::dynamic_pointer_cast<BlockGrid>(ObjectRegistry::Get().Lookup(Source.Object));Ownership(Source,Grid.get(),Next);}
			Reuse.Complete=Complete();
			const auto SameTile=[](const auto &A,const auto &B){return A.first==B.first&&A.second.SourceIdentity==B.second.SourceIdentity&&A.second.Prepared==B.second.Prepared&&A.second.Selected==B.second.Selected&&A.second.Bytes==B.second.Bytes&&A.second.Clips==B.second.Clips&&A.second.DescriptorMeshes==B.second.DescriptorMeshes&&A.second.EmptyDescriptorProofs==B.second.EmptyDescriptorProofs;};
			const auto SameDescriptor=[](const auto &A,const auto &B){return A.first==B.first&&A.second.Resource.Mesh==B.second.Resource.Mesh&&A.second.Empty==B.second.Empty&&A.second.OwnerStamp==B.second.OwnerStamp;};
			Reuse.DescriptorPreparations=DescriptorPreparations;
			Reuse.RetryWithoutChange=!Reuse.Complete&&(!std::ranges::equal(Next,PublishedLogicalTiles,SameTile)||!std::ranges::equal(Descriptors,PublishedLogicalDescriptors,SameDescriptor));
			if(!Reuse.Complete)for(std::size_t I=DiagnosticStart;I<Result.Diagnostics.size()&&Reuse.DenialCount<Reuse.Denials.size();++I)Reuse.Denials[Reuse.DenialCount++]=Result.Diagnostics[I];
			auto &Coverage=Reuse.Coverage;Coverage.World=Dependencies.World;Coverage.Activation=Dependencies.Activation;Coverage.PolicyRevision=Dependencies.PolicyRevision;
			Coverage.Enabled=Policy&&Policy->Enabled&&Policy->BlockGridLod;
			Coverage.SourceCount=Dependencies.Sources.size();
			if(Policy){Coverage.MaximumDistance=Policy->MaximumDistance;Coverage.ResidentBudget=Policy->ResidentGeometryBudget;Coverage.PreparedBudget=Policy->PreparedGeometryBudget;}
			for(const auto &Source:Dependencies.Sources){
				const bool Blocked=!Reuse.RetryWithoutChange&&HasLogicalCapacityDenial(std::span(Reuse.Denials).first(Reuse.DenialCount),Source.Object);
				RenderLogicalBlockGridSourceCoverage Owner;Owner.Source=Source.Object;Owner.Lifetime=Source.Revisions[0];Owner.Revision=Source.Revisions[1];Owner.Eligible=Source.Eligible;
				std::set<std::tuple<std::int64_t,std::int64_t,std::int64_t,std::uint8_t>> Ready;
				for(const auto &[X,Y,Z,Level,Identity]:Source.Tiles)Ready.emplace(X,Y,Z,Level);
				for(const auto &[X,Y,Z,Level]:Source.Demand){
					++Owner.Required;VisualTileKey Key{X,Y,Z,Level};bool Held=false,SourceReady=false;
					for(;;){
						SourceReady|=Ready.contains({Key.X,Key.Y,Key.Z,Key.Level});
						if(const auto Found=Next.find({Source.Object,Key.X,Key.Y,Key.Z,Key.Level});Found!=Next.end()){
							const auto &Tile=Found->second;const bool Empty=Tile.GetInstances().empty()&&Tile.DescriptorMeshes.empty();
							Held|=Tile.Prepared&&(Tile.Selected||Empty)&&Tile.SourceLifetime==Owner.Lifetime&&Tile.SourceRevision==Owner.Revision;
						}
						if(Key.Level==VisualTileKey::MaximumLevel)break;
						const auto Floor=[](auto N){return N/2-(N%2<0);};Key={Floor(Key.X),Floor(Key.Y),Floor(Key.Z),std::uint8_t(Key.Level+1)};
					}
					if(Held)++Owner.Held;else if(Blocked&&SourceReady)++Owner.CapacityBlocked;
				}
				Owner.Incomplete=Owner.Required-Owner.Held;Coverage.Required+=Owner.Required;Coverage.Held+=Owner.Held;Coverage.Incomplete+=Owner.Incomplete;Coverage.CapacityBlocked+=Owner.CapacityBlocked;
				if(Coverage.OwnerCount<Coverage.Owners.size())Coverage.Owners[Coverage.OwnerCount++]=Owner;
			}
			Result.LogicalBlockGridCoverage=Coverage;
		};
		if(PublishedLogicalTiles.empty()&&Next.empty()){FinishReuse();return true;}
		const auto PublishDescriptors=[&](){
			if(!Result.FullResync)for(const auto &[Key,D]:PublishedLogicalDescriptors)if(!D.Empty&&std::ranges::none_of(Descriptors,[&](const auto &P){return !P.second.Empty&&P.second.Resource.Mesh==D.Resource.Mesh;}))Result.MeshRemoves.push_back({D.Resource.Mesh});
			for(const auto &[Key,D]:Descriptors)if(!D.Empty&&(Result.FullResync||!PublishedLogicalDescriptors.contains(Key)||PublishedLogicalDescriptors.at(Key).Resource.Mesh!=D.Resource.Mesh))Result.MeshCreates.push_back(D.Resource);
		};
		const auto SameDisplayContext=[&](){
			if(!PublishedLogicalReuse)return false;
			const auto &Old=PublishedLogicalReuse->Dependencies;
			if(Old.World!=Dependencies.World||Old.Activation!=Dependencies.Activation||Old.PolicyRevision!=Dependencies.PolicyRevision||Old.Policy!=Dependencies.Policy||Old.Sources.size()!=Dependencies.Sources.size())return false;
			for(std::size_t I=0;I<Dependencies.Sources.size();++I){const auto &A=Old.Sources[I],&B=Dependencies.Sources[I];
				if(A.Object!=B.Object||A.Eligible!=B.Eligible||A.Residents!=B.Residents)return false;
				for(const auto R:{0u,1u,4u,5u,6u,7u})if(A.Revisions[R]!=B.Revisions[R])return false;
			}
			return true;
		};
		const auto SameSelectedInstances=[&](){
			const auto Displayed=[](const auto &Entry){return Entry.second.Selected&&!Entry.second.GetInstances().empty();};
			auto A=PublishedLogicalTiles.begin();auto B=Next.begin();
			for(;;){
				while(A!=PublishedLogicalTiles.end()&&!Displayed(*A))++A;
				while(B!=Next.end()&&!Displayed(*B))++B;
				if(A==PublishedLogicalTiles.end()||B==Next.end())return A==PublishedLogicalTiles.end()&&B==Next.end();
				if(A->first!=B->first||A->second.Instances!=B->second.Instances)return false;
				++A;++B;
			}
		};
		// Source/descriptor progress can change without changing displayed
		// instances. Retain that exact owned closure instead of copying, sorting
		// and comparing it merely to discover that no draw publication is needed.
		if(!Result.FullResync&&!Result.BlockGridDraws&&SameDisplayContext()&&SameSelectedInstances()){
			Reuse.BindingBytes=PublishedLogicalReuse->BindingBytes;
			PublishDescriptors();FinishReuse();
			terrain::trace::Event("LogicalSceneryDrawClosureReused",0,0,0,0,0,Next.size());
			return true;
		}
		terrain::trace::Scope DrawClosureTrace("LogicalSceneryDrawClosure");
		const auto Before = LogicalDrawOrder::Before;
		const auto Visit = [&](auto &&Read) {
			if (Result.BlockGridDraws)
				for (const auto &Draw : *Result.BlockGridDraws)
					Read(Draw);
			else
				for (const auto &Draw : *LastBlockGridDraws)
					if (!Draw.LogicalInstance) Read(Draw);
			for (const auto &[Key, T] : Next)
				if (T.Selected)
					for (const auto &Draw : T.GetInstances())
						Read(Draw);
		};
		std::size_t BindingBytes{}, DrawCount{}, OrderingBytes{}, RunCount{};
		const RenderObjectCreate *PreviousDraw{};
		bool Overflow{};
		const auto Add = [&](std::size_t &A, std::size_t B) {
			if (B > std::numeric_limits<std::size_t>::max() - A) {
				A = std::numeric_limits<std::size_t>::max();
				Overflow = true;
			} else
				A += B;
		};
		{
			terrain::trace::Scope CountTrace("LogicalSceneryDrawClosureCount");
			Visit([&](const auto &Draw) {
				if (!PreviousDraw || Before(Draw, *PreviousDraw)) ++RunCount;
				PreviousDraw = &Draw;
				Add(DrawCount, 1);
				const auto Count = Draw.Primitives ? Draw.Primitives->size() : 0;
				std::size_t Bytes = sizeof(RenderObjectCreate);
				if (Count > (std::numeric_limits<std::size_t>::max() - Bytes) / sizeof(RenderPrimitiveMaterialState)) {
					Overflow = true;
					Bytes = std::numeric_limits<std::size_t>::max();
				} else
					Bytes += Count * sizeof(RenderPrimitiveMaterialState);
				if (Draw.LogicalInstance) Add(Reuse.BindingBytes, Bytes);
				if (Draw.LogicalInstance || !Result.BlockGridDraws) Add(BindingBytes, Bytes);
			});
			if (Result.FullResync)
				for (const auto &[Key, D] : Descriptors)
					if (!D.Empty && PublishedLogicalDescriptors.contains(Key)) Add(BindingBytes, D.Bytes);
			// The temporary raw-reference array is operation-local and cannot
			// escape. Charge its exact count plus a small control allowance under
			// the existing publication budget BEFORE allocating it; no new pool,
			// capacity grant or unmetered sorting scratch is introduced.
			constexpr auto ControlBytes = 2 * sizeof(void *);
			if (DrawCount >
				(std::numeric_limits<std::size_t>::max() - ControlBytes) / sizeof(const RenderObjectCreate *))
				Overflow = true;
			else if (DrawCount)
				OrderingBytes = ControlBytes + DrawCount * sizeof(const RenderObjectCreate *);
			if (RunCount > (std::numeric_limits<std::size_t>::max() - ControlBytes) / sizeof(LogicalDrawOrder::Run))
				Overflow = true;
			else if (RunCount) Add(OrderingBytes, ControlBytes + RunCount * sizeof(LogicalDrawOrder::Run));
			Add(BindingBytes, OrderingBytes);
		}
		auto Draws = std::make_shared<RenderTerrainDraws>();
		if (Overflow || BindingBytes > Budget) {
			auto Required = InitialBudget - Budget;
			Add(Required, BindingBytes);
			Reuse.RequiredPublicationBudget = std::max(Reuse.RequiredPublicationBudget, Required);
			if (!Result.FullResync && !Result.BlockGridDraws &&
				ValidPriorTiles.size() == PublishedLogicalTiles.size()) {
				Next = PublishedLogicalTiles;
				Descriptors = PublishedLogicalDescriptors;
				Reuse.BindingBytes = PublishedLogicalReuse ? PublishedLogicalReuse->BindingBytes : 0;
				Result.Diagnostics.push_back(
					{RenderExtractionIssue::PublicationOverflow,
					 {},
					 "[BlockGrid:VisualSource] Replacement publication deferred; valid owned logical closure retained"}
				);
				FinishReuse();
				return true;
			}
			// The ordinary producer already admitted these bindings. Preserve
			// their prior comparator/order even when optional logical work fails.
			if (Result.BlockGridDraws) {
				for (const auto &Draw : *Result.BlockGridDraws)
					if (!Draw.LogicalInstance) Draws->push_back(Draw);
			} else {
				for (const auto &Draw : *LastBlockGridDraws)
					if (!Draw.LogicalInstance) Draws->push_back(Draw);
			}
			std::ranges::sort(*Draws, Before);
			Next.clear();
			Descriptors.clear();
			Reuse.BindingBytes = 0;
			Result.Diagnostics.push_back(
				{RenderExtractionIssue::PublicationOverflow,
				 {},
				 "[BlockGrid:VisualSource] Optional logical draw closure exceeds publication budget"}
			);
		} else {
			std::unique_ptr<const RenderObjectCreate *[]> Order;
			std::unique_ptr<LogicalDrawOrder::Run[]> Runs;
			{
				terrain::trace::Scope AssemblyTrace("LogicalSceneryDrawClosureAssembly");
				if (DrawCount) Order = std::make_unique_for_overwrite<const RenderObjectCreate *[]>(DrawCount);
				if (RunCount) Runs = std::make_unique_for_overwrite<LogicalDrawOrder::Run[]>(RunCount);
				std::size_t At{};
				Visit([&](const auto &Draw) { Order[At++] = &Draw; });
			}
			{
				terrain::trace::Scope CopyTrace("LogicalSceneryDrawClosureCopy");
				Draws->reserve(DrawCount);
				LogicalDrawOrder::Copy(std::span(Order.get(), DrawCount), std::span(Runs.get(), RunCount), *Draws);
			}
			Order.reset(); // all source arrays remain pinned by Next/old packet
		}
		PublishDescriptors();
		const auto Same=[](const auto &A,const auto &B){return A.LogicalInstance==B.LogicalInstance&&A.Item==B.Item&&A.Mesh==B.Mesh&&A.Primitives==B.Primitives&&A.Material==B.Material&&A.Visible==B.Visible&&A.GeometryVariants==B.GeometryVariants;};
		if(Result.FullResync||Result.BlockGridDraws||!std::ranges::equal(*Draws,*LastBlockGridDraws,Same))Result.BlockGridDraws=std::move(Draws);
		FinishReuse();
		return true;
	}

	void RenderPublisher::PrepareBlockGrids(const WorldRoot &World, RenderPublication &Result,
		std::size_t Budget, GridMeshes &Next) const {
		using Key = std::array<std::int32_t,3>;
		using Page = PublishedGrid::Page;
		using PageMap = std::map<Key,Page>;
		bool PageBindingsChanged = Result.FullResync;
		std::size_t PageCount = 0;
		std::size_t ReservedPages = 0;
		// Limit bursts on first visibility, including a restored automatic profile.
		// An occupied leaf fits wholly in one fine page. Charge the upper bound
		// for a whole owner or leave it at the canonical size without a second walk.
		std::size_t AutomaticLeavesLeft = 16;
		const auto RequiredPages = [](const PublishedGrid &Prior) -> std::size_t {
			return Prior.Pages && Prior.FieldSnapshot->HasAssetBindings() ? Prior.Pages->size() : 0;
		};
		for (const auto &[Id,Prior] : PublishedGrids) ReservedPages += RequiredPages(Prior);
		const auto *Visuals = World.GetVisualPolicy();
		const bool TintLod = Visuals && Visuals->Enabled && Visuals->BlockGridLod;
		// One occupied 8-cell leaf can touch only one aligned 16- or 32-cell page.
		// Reserve growth for required asset pages before offering spare slots
		// to tint-only grids. Sparse owners can retain their original mesh.
		std::size_t Spare = MaximumRenderBlockGridPages - std::min(ReservedPages, MaximumRenderBlockGridPages);
		if (TintLod) World.ForEachBlockGrid([&](const BlockGrid &Grid) {
			if (!Grid.GetVisible() || !Grid.GetField().HasAssetBindings()) return;
			const auto Prior = PublishedGrids.find(Grid.GetObjectId());
			const auto Used = Prior != PublishedGrids.end() ? RequiredPages(Prior->second) : 0;
			const auto Leaves = Grid.GetField().GetLeafCount();
			Spare -= std::min(Spare, Leaves - std::min(Leaves, Used));
		});
		World.ForEachBlockGrid([&](const BlockGrid &Grid) {
			const auto &Field = Grid.GetField();
			if (!Grid.GetVisible() || !Field.GetOccupiedCount()) return;
			const auto Id = Grid.GetObjectId();
			if (Field.HasAssetBindings() && !Grid.EnsureAssetBindings()) {
				Result.Diagnostics.push_back({RenderExtractionIssue::UnsupportedGeometry,Id,"[BlockGrid:Render] Required asset pins are unavailable"});
				return;
			}
			const auto Old = PublishedGrids.find(Id);
			const auto Pose = Grid.GetCFrame();
			RenderItem Item;
			Item.Object = Id;
			Item.ModelMatrix = glm::mat4(Pose.Rotation * static_cast<float>(Grid.GetCellSize()));
			Item.ModelMatrix[3] = glm::vec4(Pose.Position, 1);
			Item.InverseModelMatrix = glm::inverse(Item.ModelMatrix);
			const auto GeometryRevision = Field.GetGeometryRevision();
			const bool Changed = Old == PublishedGrids.end() || Old->second.Revision != GeometryRevision;
			const bool PageTint = TintLod && !Field.HasAssetBindings() && Field.GetLeafCount() <= Spare;
			if (PageTint) Spare -= Field.GetLeafCount();
			if (Field.HasAssetBindings() || PageTint) {
				auto State = Old == PublishedGrids.end() ? PublishedGrid{} : Old->second;
				const auto Domain=WorldRoot::GetEffectiveWorld(Grid);
				const auto *Policy=Domain?Domain->GetVisualPolicy():nullptr;
				State.LodEnabled=Policy && Policy->Enabled && Policy->BlockGridLod;
				State.LodWorld=Domain?Domain->GetObjectId():ObjectId{};
				State.LodWorldActivation=Domain?Domain->GetSpatialActivation():0;
				if (State.LodEnabled) {
					State.LodEnterDistance=Policy->LodEnterDistance; State.LodExitDistance=Policy->LodExitDistance;
					// The other fixed half belongs to Terrain visual residency. Exact
					// canonical/fine geometry and physical storage are outside this budget.
					State.LodCacheBudget=Policy->GetBlockGridResidentGeometryBudget(); State.LodPreparationBudget=Policy->GetBlockGridPreparedGeometryBudget();
				}
				ReservedPages -= RequiredPages(State);
				const bool Fresh = !State.Pages;
				// Only built-in, opaque, bounded grids can opt into smaller visual pages.
				// Never repartition on a timing signal. A later authored binding or a
				// larger field returns to the canonical grouping as one transaction.
				const bool Compact = PageTint && !Field.GetDefinitionCount() && Field.GetLeafCount() <= 256;
				const bool Repartition = !Fresh && State.PageCells != 32 && !Compact;
				if (Fresh || Repartition) {
					State.PageCells = Compact ? static_cast<std::int32_t>(GridBudget.PageCells) : 32;
					if (AutomaticGridPages && State.PageCells == 16) {
						const auto Leaves = Field.GetLeafCount();
						if (Leaves <= AutomaticLeavesLeft)
							AutomaticLeavesLeft -= Leaves;
						else
							State.PageCells = 32;
					}
				}
				PageBindingsChanged |= Changed || Fresh || Repartition || Item != State.Item;
				if (Changed || Fresh || Repartition) {
					const auto Side = State.PageCells;
					const auto PageKey = [Side](Key Position) {
						for (auto &Axis : Position) Axis = PageStart(Axis, Side);
						return Position;
					};
					std::map<Key,std::vector<std::pair<blockgrid::Cell,const blockgrid::Leaf *>>> Groups;
					std::map<Key,const blockgrid::Leaf *> CurrentLeaves;
					const std::map<Key,const blockgrid::Leaf *> EmptyLeaves;
					const auto &PriorLeaves=State.SourceLeaves?*State.SourceLeaves:EmptyLeaves;
					Field.ForEachLeaf([&](blockgrid::Cell Origin,const blockgrid::Leaf &Leaf) {
						const Key Position{Origin.X,Origin.Y,Origin.Z};
						Groups[PageKey(Position)].push_back({Origin,&Leaf}); CurrentLeaves.emplace(Position,&Leaf);
					});
					std::set<Key> DirtyPages;
					const auto &Edit = Grid.GetLastCellEdit();
					const bool Point = Edit && !Fresh && !Repartition && GeometryRevision - State.Revision == 1;
					const auto Mark = [&](Key Origin) {
						const auto Page = PageKey(Origin); DirtyPages.insert(Page);
						// Only a change on the actual face can uncover a neighbor.
						// Coalesced and bulk revisions conservatively use the full leaf.
						const bool Exact = Point && blockgrid::LeafOrigin(Edit->Position) ==
							blockgrid::Cell{Origin[0], Origin[1], Origin[2]};
						const auto First = Exact ? Key{Edit->Position.X, Edit->Position.Y, Edit->Position.Z} : Origin;
						for (unsigned Axis=0;Axis<3;++Axis) {
							if (First[Axis] == Page[Axis]) { auto Neighbor=Page; Neighbor[Axis]-=Side; DirtyPages.insert(Neighbor); }
							if (First[Axis] == Page[Axis]+Side-(Exact ? 1 : 8)) { auto Neighbor=Page; Neighbor[Axis]+=Side; DirtyPages.insert(Neighbor); }
						}
					};
					for (const auto &[Origin,Leaf] : CurrentLeaves) {
						const auto Prior=PriorLeaves.find(Origin);
						if (Prior==PriorLeaves.end() || Prior->second!=Leaf) Mark(Origin);
					}
					for (const auto &[Origin,Leaf] : PriorLeaves) if (!CurrentLeaves.contains(Origin)) Mark(Origin);
					bool DefinitionsChanged = !State.FieldSnapshot || State.FieldSnapshot->GetDefinitionCount()!=Field.GetDefinitionCount();
					if (!DefinitionsChanged) for (std::size_t Index=0;Index<Field.GetDefinitionCount();++Index) {
						const auto &Before=State.FieldSnapshot->GetDefinition(static_cast<std::uint16_t>(Index+3));
						const auto &After=Field.GetDefinition(static_cast<std::uint16_t>(Index+3));
						if (!(Before==After) || (Before.Assets && After.Assets && Before.Assets->Resolved!=After.Assets->Resolved)) {
							DefinitionsChanged=true; break;
						}
					}
					if (DefinitionsChanged || Repartition)
						for (const auto &[Key,Leaves] : Groups) DirtyPages.insert(Key);
					if (Repartition)
						for (const auto &[Key,Page] : *State.Pages) DirtyPages.insert(Key);
					auto Pages=std::make_shared<PageMap>();
					if (State.Pages) *Pages=*State.Pages;
					std::size_t LocalBudget=Budget;
					std::vector<RenderMeshCreate> Creates;
					std::vector<RenderMeshRemove> Removes;
					bool Admitted=Groups.size()<=MaximumRenderBlockGridPages-std::min(PageCount+ReservedPages,MaximumRenderBlockGridPages);
					for (const auto &Key : DirtyPages) {
						if (!Admitted) break;
						if (const auto Prior=Pages->find(Key);Prior!=Pages->end()) {
							Removes.push_back({Prior->second.Resource.Mesh});
							if (Prior->second.LodResource) Removes.push_back({Prior->second.LodResource->Mesh});
							Pages->erase(Prior);
						}
						const auto Group=Groups.find(Key); if (Group==Groups.end()) continue;
						std::shared_ptr<CubeSlots> Slots;
						std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> Primitives;
						// A fully enclosed page has no exposed faces and intentionally owns no mesh.
						const auto Mesh=LocalBudget>=MeshRecordBytes ? MakeGridMesh(Field,LocalBudget-MeshRecordBytes,Slots,Primitives,&Group->second) : std::nullopt;
						if (!Mesh) {
							// Distinguish a truly enclosed page from failed geometry admission.
							bool Exposed=false;
							for (const auto &[Origin,Leaf] : Group->second) Leaf->ForEachOccupied([&](unsigned X,unsigned Y,unsigned Z,blockgrid::Block Value) {
								const blockgrid::Cell Cell{Origin.X+static_cast<int>(X),Origin.Y+static_cast<int>(Y),Origin.Z+static_cast<int>(Z)};
								const auto &Definition=Field.GetDefinition(Value.Definition);
								if (Definition.Assets && Definition.Assets->Resolved && Definition.Assets->Resolved->VisualMesh) Exposed=true;
								else for (const auto &Face : blockgrid::GetGeometry(Definition.Geometry,Value.Orientation).Faces)
									Exposed|=Face.Boundary<0 || !Covered(Field,Cell,static_cast<unsigned>(Face.Boundary));
							});
							if (Exposed) Admitted=false;
							continue;
						}
						const auto Bytes=UploadBytes(*Mesh)+MeshRecordBytes+(Primitives?Primitives->size()*sizeof(RenderPrimitiveMaterialState):0);
						if (Bytes>LocalBudget) { Admitted=false; break; }
						LocalBudget-=Bytes; Creates.push_back(*Mesh);
						Page PageState{*Mesh,Primitives};
						Pages->emplace(Key,std::move(PageState));
					}
					if (!Admitted) {
						Result.Diagnostics.push_back({RenderExtractionIssue::PublicationOverflow,Id,"[BlockGrid:Render] Page geometry exceeds publication or page capacity; retaining prior revision"});
						if (Result.FullResync)
							throw std::length_error("[BlockGrid:Render] Full resync page geometry exceeds publication or page capacity");
						if (!Result.FullResync && Old!=PublishedGrids.end()) { Next.emplace(Id,Old->second); PageCount+=Old->second.Pages?Old->second.Pages->size():0; }
						return;
					}
					Budget=LocalBudget;
					Result.MeshCreates.insert(Result.MeshCreates.end(),Creates.begin(),Creates.end());
					if (!Result.FullResync) Result.MeshRemoves.insert(Result.MeshRemoves.end(),Removes.begin(),Removes.end());
					State.Pages=std::move(Pages); State.FieldSnapshot=std::make_shared<const blockgrid::Field>(Field);
					State.SourceLeaves=std::make_shared<const std::map<Key,const blockgrid::Leaf *>>(std::move(CurrentLeaves));
					State.Revision=GeometryRevision;
				}
				if (Result.FullResync) for (const auto &[Key,Page] : *State.Pages) {
					if (std::ranges::none_of(Result.MeshCreates,[&](const auto &Mesh) { return Mesh.Mesh==Page.Resource.Mesh; })) {
						const auto Bytes=UploadBytes(Page.Resource)+MeshRecordBytes+(Page.Primitives?Page.Primitives->size()*sizeof(RenderPrimitiveMaterialState):0);
						if (Bytes>Budget) throw std::length_error("[BlockGrid:Render] Full resync page resources exceed publication capacity");
						Budget-=Bytes; Result.MeshCreates.push_back(Page.Resource);
					}
				}
				PageCount+=State.Pages->size();
				if (Old==PublishedGrids.end() || Result.FullResync) Result.Creates.push_back({Item,std::nullopt,{},false,{}});
				else if (Fresh || Item!=State.Item) {
					Result.Updates.push_back({Id,RenderUpdateDomain::Transform|RenderUpdateDomain::Geometry|RenderUpdateDomain::Material,Item,std::nullopt,{},false,{}});
					if (Fresh && State.Resource.Mesh.IsValid()) Result.MeshRemoves.push_back({State.Resource.Mesh});
				}
				State.Resource={}; State.IsolatedCubeSlots.reset(); State.Patched=false;
				State.Item=Item; Next.emplace(Id,std::move(State)); return;
			}
			const auto &Edit = Grid.GetLastCellEdit();
			constexpr auto PatchBytes = CubeVertices * sizeof(RenderVertex) + sizeof(RenderMeshVertexUpdate) + sizeof(RenderObjectUpdate);
			if (Changed && !Field.HasAssetBindings() && !Result.FullResync && Old != PublishedGrids.end() && Old->second.IsolatedCubeSlots && Edit &&
				GeometryRevision - Old->second.Revision == 1 && Budget >= PatchBytes &&
				(Edit->After.Definition == blockgrid::Air || Field.GetDefinition(Edit->After.Definition).Geometry == blockgrid::Shape::Cube) &&
				!HasFaceNeighbor(Field, Edit->Position)) {
				auto GridState = Old->second;
				const auto Slot = GridState.IsolatedCubeSlots->find({Edit->Position.X, Edit->Position.Y, Edit->Position.Z});
				// Compact once more than one eighth of the retained cube ranges would be empty.
				const bool Removing = Edit->After.Definition == blockgrid::Air;
				if (Slot != GridState.IsolatedCubeSlots->end() &&
					(!Removing || GridState.VacantSlots + 1 <= GridState.IsolatedCubeSlots->size() / 8)) {
					const auto Start = GridState.Resource.Vertices->begin() + Slot->second;
					auto Vertices = std::make_shared<std::vector<RenderVertex>>(Start, Start + CubeVertices);
					if (Removing) {
						for (auto &Vertex : *Vertices) Vertex.Position = Start->Position;
						++GridState.VacantSlots;
					} else {
						const auto Tint = VertexTint(Field.GetDefinition(Edit->After.Definition));
						for (auto &Vertex : *Vertices) Vertex.Tint = Tint;
						if (Edit->Before.Definition == blockgrid::Air) --GridState.VacantSlots;
					}
					Result.MeshVertexUpdates.push_back({GridState.Resource.Mesh, ++GridState.Resource.VertexRevision,
						Slot->second, std::move(Vertices), GridState.Resource.Bounds});
					Result.Updates.push_back({Id, RenderUpdateDomain::Geometry | RenderUpdateDomain::Transform, Item, GridState.Resource.Mesh, {}});
					GridState.Item = Item;
					GridState.Patched = true;
					GridState.Revision = GeometryRevision;
					Next.emplace(Id, std::move(GridState));
					Budget -= PatchBytes;
					return;
				}
			}
			const bool Build = Changed || (Old != PublishedGrids.end() &&
				(Old->second.Pages || (Result.FullResync && Old->second.Patched)));
			const bool Upload = Build || Result.FullResync;
			std::optional<RenderMeshCreate> Mesh;
			std::shared_ptr<CubeSlots> Slots;
			std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> Ranges;
			if (Build && Budget >= MeshRecordBytes) Mesh = MakeGridMesh(Field, Budget - MeshRecordBytes, Slots,Ranges);
			else if (!Build) { Mesh = Old->second.Resource; Ranges = Old->second.Primitives; }
			const auto RangeBytes = Ranges ? Ranges->size() * sizeof(RenderPrimitiveMaterialState) : 0;
			if (!Mesh || (Upload && (Budget < MeshRecordBytes + RangeBytes || UploadBytes(*Mesh) > Budget - MeshRecordBytes - RangeBytes))) {
				Result.Diagnostics.push_back({RenderExtractionIssue::PublicationOverflow, Id,
					"[BlockGrid:Render] Grid surface exceeds the available publication budget"});
				return;
			}
			if (Upload) {
				Budget -= UploadBytes(*Mesh) + MeshRecordBytes + RangeBytes;
				Result.MeshCreates.push_back(*Mesh);
			}
			if (Old == PublishedGrids.end() || Result.FullResync) {
				Result.Creates.push_back({Item, Mesh->Mesh, {}, true, Ranges});
			} else if (Build || Item != Old->second.Item) {
				auto Domains = RenderUpdateDomain::Transform;
				if (Build) {
					Domains = Domains | RenderUpdateDomain::Geometry | RenderUpdateDomain::Material;
					if (Old->second.Pages) {
						for (const auto &[Key,Page] : *Old->second.Pages) {
							Result.MeshRemoves.push_back({Page.Resource.Mesh});
							if (Page.LodResource) Result.MeshRemoves.push_back({Page.LodResource->Mesh});
						}
						PageBindingsChanged=true;
					} else Result.MeshRemoves.push_back({Old->second.Resource.Mesh});
				}
				Result.Updates.push_back({Id, Domains, Item, Mesh->Mesh, {}, true, Ranges});
			}
			if (Build) Next.emplace(Id, PublishedGrid{std::move(*Mesh), Item, GeometryRevision, std::move(Slots),0,false,std::move(Ranges)});
			else {
				auto State = Old->second;
				State.Item = Item;
				Next.emplace(Id, std::move(State));
			}
		});
		if (!Result.FullResync) {
			for (const auto &[Id, Prior] : PublishedGrids) {
				if (Next.contains(Id)) continue;
				if (Prior.Pages) {
					for (const auto &[Key,Page] : *Prior.Pages) {
						Result.MeshRemoves.push_back({Page.Resource.Mesh});
						if (Page.LodResource) Result.MeshRemoves.push_back({Page.LodResource->Mesh});
					}
					PageBindingsChanged=true;
				}
				else Result.MeshRemoves.push_back({Prior.Resource.Mesh});
				Result.Removes.push_back({Id});
			}
		}
		if (PageBindingsChanged) {
			auto Draws=std::make_shared<std::vector<RenderObjectCreate>>();
			for (const auto &[Id,State] : Next) if (State.Pages)
				for (const auto &[Key,Page] : *State.Pages) Draws->push_back({State.Item,Page.Resource.Mesh,{},true,Page.Primitives,Page.GeometryVariants});
			std::ranges::sort(*Draws,{},[](const auto &Draw) { return *Draw.Mesh; });
			Result.BlockGridDraws=std::move(Draws);
		}
	}

	void RenderPublisher::PrepareBlockGridLods(RenderPublication &Result,std::size_t Budget,GridMeshes &Next) const {
		if (std::ranges::none_of(Next,[](const auto &Entry){
			return Entry.second.Pages && (Entry.second.LodEnabled || Entry.second.LodActive);
		})) return;
		using Key=std::array<std::int32_t,3>;
		using Page=PublishedGrid::Page;
		using PageMap=std::map<Key,Page>;
		bool PageBindingsChanged=false;
		constexpr std::size_t MaximumDerivedBytes=32*1024*1024;
		std::size_t DerivedPreparations=0,DerivedBytes=0;
		using Scope=std::pair<ObjectId,std::uint64_t>;
		std::map<Scope,std::size_t> WorldBytes,PreparedBytes;
		const auto DerivedPageBytes=[](const Page &Value) -> std::size_t {
			return Value.LodResource ? UploadBytes(*Value.LodResource)+MeshRecordBytes+sizeof(RenderGeometryVariant)+
				(Value.LodPrimitives?Value.LodPrimitives->size()*sizeof(RenderPrimitiveMaterialState):0) : 0;
		};
		const auto DerivedGridBytes=[&](const PublishedGrid &Value) {
			std::size_t Bytes=0;
			if (Value.Pages) for (const auto &[Key,Page]:*Value.Pages) Bytes+=DerivedPageBytes(Page);
			return Bytes;
		};
		// A quiet publication has no page binding vector yet. Optional changes
		// must also reserve that complete immutable association closure, rather
		// than counting only the two new mesh payloads.
		if (!Result.BlockGridDraws) {
			std::size_t BindingBytes=0;
			for (const auto &[Id,State]:Next) if (State.Pages) for (const auto &[Key,Page]:*State.Pages) {
				BindingBytes+=sizeof(RenderObjectCreate)+(Page.Primitives?Page.Primitives->size()*sizeof(RenderPrimitiveMaterialState):0);
				if (Page.GeometryVariants) for (const auto &Variant:*Page.GeometryVariants)
					BindingBytes+=sizeof(RenderGeometryVariant)+(Variant.Primitives?Variant.Primitives->size()*sizeof(RenderPrimitiveMaterialState):0);
			}
			if (BindingBytes>Budget) return;
			Budget-=BindingBytes;
		}
		// Required fine geometry for all grids has consumed its budget first.
		for (const auto &[Id,State]:Next) if (State.Pages && (State.LodEnabled || State.LodActive)) {
			const auto Bytes=DerivedGridBytes(State); DerivedBytes+=Bytes;
			WorldBytes[{State.LodWorld,State.LodWorldActivation}]+=Bytes;
		}
		for (auto &[Id,State]:Next) if (State.Pages && (State.LodEnabled || State.LodActive)) {
			// Optional resident derived cache. At most two page preparations per
			// publication and 32 MiB retained across all grids. Fine publication and
			// traversal never wait for this representation.
			std::shared_ptr<PageMap> DerivedPages;
			const Scope Scope{State.LodWorld,State.LodWorldActivation};
			const auto MutablePage=[&](const Key &Key) -> Page & {
				if (!DerivedPages) DerivedPages=std::make_shared<PageMap>(*State.Pages);
				return DerivedPages->at(Key);
			};
			for (const auto &[Key,PriorPage]:*State.Pages) {
				if (!State.LodEnabled) {
					if (PriorPage.LodResource || PriorPage.LodAttempted) {
						auto &Page=MutablePage(Key);
						const auto Bytes=DerivedPageBytes(Page); DerivedBytes-=Bytes; WorldBytes[Scope]-=Bytes;
						if (Page.LodResource && !Result.FullResync) Result.MeshRemoves.push_back({Page.LodResource->Mesh});
						Page.LodResource.reset(); Page.LodPrimitives.reset(); Page.GeometryVariants.reset(); Page.LodAttempted=false;
						PageBindingsChanged=true;
					}
					continue;
				}
				if (PriorPage.LodResource) {
					if (WorldBytes[Scope]>State.LodCacheBudget || DerivedBytes>MaximumDerivedBytes) {
						auto &Page=MutablePage(Key); const auto Bytes=DerivedPageBytes(Page);
						DerivedBytes-=Bytes; WorldBytes[Scope]-=Bytes;
						if (!Result.FullResync) Result.MeshRemoves.push_back({Page.LodResource->Mesh});
						Page.LodResource.reset(); Page.LodPrimitives.reset(); Page.GeometryVariants.reset(); Page.LodAttempted=false;
						PageBindingsChanged=true; continue;
					}
					if (Result.FullResync) {
						const auto Bytes=DerivedPageBytes(PriorPage);
						if (Bytes>Budget) {
							auto &Page=MutablePage(Key); DerivedBytes-=Bytes; WorldBytes[Scope]-=Bytes;
							Page.LodResource.reset(); Page.LodPrimitives.reset(); Page.GeometryVariants.reset(); Page.LodAttempted=false;
							PageBindingsChanged=true; continue;
						}
						Budget-=Bytes; Result.MeshCreates.push_back(*PriorPage.LodResource);
					}
					const auto &Variant=PriorPage.GeometryVariants->front();
					if (Variant.EnterDistance!=State.LodEnterDistance || Variant.ExitDistance!=State.LodExitDistance) {
						auto &Page=MutablePage(Key);
						Page.GeometryVariants=std::make_shared<const std::vector<RenderGeometryVariant>>(std::vector<RenderGeometryVariant>{
							{Page.LodResource->Mesh,Page.LodResource->TopologyRevision,Page.LodResource->VertexRevision,
							Page.LodPrimitives,State.LodEnterDistance,State.LodExitDistance}});
						PageBindingsChanged=true;
					}
					continue;
				}
				if (PriorPage.LodAttempted || DerivedPreparations>=GridBudget.LodPreparations || DerivedBytes>=MaximumDerivedBytes ||
					WorldBytes[Scope]>=State.LodCacheBudget || PreparedBytes[Scope]>=State.LodPreparationBudget || Budget<=MeshRecordBytes+FaceBytes) continue;
				++DerivedPreparations;
				auto &Page=MutablePage(Key); Page.LodAttempted=true;
				std::vector<std::pair<blockgrid::Cell,const blockgrid::Leaf *>> Leaves;
				// Only the page's at-most-64 existing 8³ leaves are enumerated.
				const auto Side = State.PageCells;
				for (int Z=0;Z<Side;Z+=8) for (int Y=0;Y<Side;Y+=8) for (int X=0;X<Side;X+=8) {
					const std::array<std::int32_t,3> Origin{Key[0]+X,Key[1]+Y,Key[2]+Z};
					if (const auto Found=State.SourceLeaves->find(Origin);Found!=State.SourceLeaves->end())
						Leaves.push_back({{Origin[0],Origin[1],Origin[2]},Found->second});
				}
				// The rectangle builder uses a canonical 32-cell halo. MakeGridMesh
				// clips its exact occupied region to these leaves, including at negatives.
				constexpr auto Halo = static_cast<std::int32_t>(BlockGridVisualPageSize);
				const blockgrid::Cell Origin{PageStart(Key[0], Halo), PageStart(Key[1], Halo), PageStart(Key[2], Halo)};
				std::shared_ptr<CubeSlots> Slots;
				std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> Primitives;
				const auto Capacity=std::min({Budget,MaximumDerivedBytes-DerivedBytes,State.LodCacheBudget-WorldBytes[Scope],State.LodPreparationBudget-PreparedBytes[Scope]});
				if (Capacity<=MeshRecordBytes+sizeof(RenderGeometryVariant)) continue;
				const auto Mesh=MakeGridMesh(*State.FieldSnapshot,Capacity-MeshRecordBytes-sizeof(RenderGeometryVariant),Slots,Primitives,&Leaves,&Origin);
				if (!Mesh || UploadBytes(*Mesh)>=UploadBytes(Page.Resource)) continue;
				const auto Bytes=UploadBytes(*Mesh)+MeshRecordBytes+sizeof(RenderGeometryVariant)+
					(Primitives?Primitives->size()*sizeof(RenderPrimitiveMaterialState):0);
				if (Bytes>Capacity) continue;
				Page.LodResource=*Mesh; Page.LodPrimitives=Primitives;
				Page.GeometryVariants=std::make_shared<const std::vector<RenderGeometryVariant>>(std::vector<RenderGeometryVariant>{
					{Mesh->Mesh,Mesh->TopologyRevision,Mesh->VertexRevision,Primitives,State.LodEnterDistance,State.LodExitDistance}});
				Result.MeshCreates.push_back(*Mesh); Budget-=Bytes; DerivedBytes+=Bytes; WorldBytes[Scope]+=Bytes; PreparedBytes[Scope]+=Bytes; PageBindingsChanged=true;
			}
			if (DerivedPages) State.Pages=std::move(DerivedPages);
			State.LodActive=State.LodEnabled;
		}
		if (PageBindingsChanged) {
			auto Draws=std::make_shared<std::vector<RenderObjectCreate>>();
			for (const auto &[Id,State] : Next) if (State.Pages)
				for (const auto &[Key,Page] : *State.Pages) Draws->push_back({State.Item,Page.Resource.Mesh,{},true,Page.Primitives,Page.GeometryVariants});
			std::ranges::sort(*Draws,{},[](const auto &Draw) { return *Draw.Mesh; });
			Result.BlockGridDraws=std::move(Draws);
		}
	}
}
